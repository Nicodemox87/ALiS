// SPDX-License-Identifier: GPL-2.0-or-later
#include "PagedAttributesDialog.h"
#include <QTemporaryDir>
#include <QTimer>
#include <QFontDatabase>
#include <QPluginLoader>
#include <ccIOPluginInterface.h>
#include <iostream>
using namespace alis;
static int checks=0;
static void check(bool b,const char* s){++checks;checkpointCheck(b,s);}
template<class F> void refuses(F f){bool caught=false;try{f();}catch(const std::exception&){caught=true;}check(caught,"Unsafe display action accepted");}
int main(int argc,char** argv){QApplication app(argc,argv);try{
    if(argc==5&&QString::fromLocal8Bit(argv[1])=="--audit-real"){
        QPluginLoader loader(QString::fromLocal8Bit(argv[4]));auto* plugin=qobject_cast<ccIOPluginInterface*>(loader.instance());check(plugin&&!plugin->getFilters().empty(),"Real LAS importer available");
        ccHObject root;FileIOFilter::LoadParameters lp;lp.alwaysDisplayLoadDialog=false;lp.shiftHandlingMode=ccGlobalShiftManager::NO_DIALOG_AUTO_SHIFT;
        check(plugin->getFilters().front()->loadFile(QString::fromLocal8Bit(argv[2]),root,lp)==CC_FERR_NO_ERROR,"Real LAS load");ccHObject::Container clouds;root.filterChildren(clouds,true,CC_TYPES::POINT_CLOUD);check(clouds.size()==1,"One real source cloud");auto* data=static_cast<ccPointCloud*>(clouds.front());
        const auto fields=data->getNumberOfScalarFields();PagedFeatureAttributes store(QString::fromLocal8Bit(argv[3]));
        const auto before=featureGeometryIdentity(*data);displayPagedAttribute(*data,store,store.keys().front(),quint64(8)*1024*1024*1024);
        check(data->getNumberOfScalarFields()==fields+1,"Real source plus one display scalar, not whole catalog");
        displayPagedAttribute(*data,store,store.keys().last(),quint64(8)*1024*1024*1024);
        check(data->getNumberOfScalarFields()==fields+1&&featureGeometryIdentity(*data)==before,"Real cache switch preserves geometry and one-field residency");
        std::cout<<"PAGED_DISPLAY_REAL_PASS points="<<data->size()<<" saved_attributes="<<store.keys().size()<<" original_fields="<<fields<<" resident_cached_attributes=1"<<std::endl;return 0;
    }
    QTemporaryDir dir;ccPointCloud cloud("paged display fixture");check(cloud.reserve(1024),"geometry reserve");for(int i=0;i<1024;++i)cloud.addPoint(CCVector3(float(i),float(i%7),0));
    const int manual=cloud.addScalarField("OriginalClassification");cloud.getScalarField(manual)->fill(2);
    const QStringList keys{"planarity@1","roughness@2"};const QString identity="paged-ui",geometry=featureGeometryIdentity(cloud),path=dir.filePath("B0001.alsf");
    FeatureCheckpointWriter w(path,checkpointMetadata(identity,"B0001",keys),cloud.size(),2);for(unsigned i=0;i<cloud.size();++i){float v[]={float(i),float(i)*2};w.append(i,reinterpret_cast<const char*>(v));}w.finish();
    const QJsonObject manifest{{"schema","alis-spatial-blocks-2"},{"identity",identity},{"source_points",double(cloud.size())},{"config",QJsonObject{{"coordinate_sha256",geometry},{"features",QJsonArray::fromStringList(keys)}}},{"blocks",QJsonArray{QJsonObject{{"id","B0001"},{"status","Completed"},{"core_points",double(cloud.size())},{"file",path}}}}};
    QSaveFile file(dir.filePath("blocks.json"));check(file.open(QIODevice::WriteOnly),"manifest open");file.write(QJsonDocument(manifest).toJson());check(file.commit(),"manifest commit");PagedFeatureAttributes store(dir.path());
    const quint64 free=quint64(8)*1024*1024*1024;int index=displayPagedAttribute(cloud,store,keys[0],free);check(cloud.getNumberOfScalarFields()==2&&cloud.getScalarField(index)->getValue(123)==123,"One exact native display field");
    index=displayPagedAttribute(cloud,store,keys[1],free);check(cloud.getNumberOfScalarFields()==2&&cloud.getScalarField(index)->getValue(123)==246,"Switch evicts only previous display cache");
    refuses([&](){displayPagedAttribute(cloud,store,keys[0],1024);});check(cloud.getNumberOfScalarFields()==2,"Low-RAM refusal allocates no new scalar");
    refuses([&](){displayPagedAttribute(cloud,store,keys[0],free,[](){throw std::runtime_error("cancel");});});check(cloud.getNumberOfScalarFields()==2&&cloud.getScalarField(index)->getValue(123)==246,"Cancellation retains previous display and deletes incomplete cache");
    for(unsigned i=0;i<cloud.size();++i)check(cloud.getScalarField(0)->getValue(i)==2,"Original manual classification preserved");
    bool tested=false;QString failure;QTimer driver;driver.setInterval(20);QObject::connect(&driver,&QTimer::timeout,[&](){auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d||d->objectName()!="ALiS.PagedAttributes")return;driver.stop();try{auto* list=d->findChild<QListWidget*>();check(list&&list->count()==2,"Catalog shows all attributes");check(cloud.getNumberOfScalarFields()==2,"Opening catalog creates no new full arrays");list->setCurrentRow(0);auto* button=d->findChild<QPushButton*>("ALiS.PagedAttributes.Display");check(button!=nullptr,"Display action available");button->click();check(cloud.getNumberOfScalarFields()==2,"UI switch keeps one native cache");tested=true;d->accept();}catch(const std::exception& e){failure=e.what();d->reject();}});driver.start();showPagedAttributes(cloud,dir.path(),nullptr,[&](){return free;});check(tested&&failure.isEmpty(),qPrintable(failure));
    std::cout<<"PAGED_DISPLAY_PASS checks="<<checks<<" original_fields_preserved=true resident_display_fields=1"<<std::endl;return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}}
