// SPDX-License-Identifier: GPL-2.0-or-later
// One full-resolution geometry, all computed fields and separate result channels.
// Predictions never become trusted/manual labels; saved source Working is retained.
#include <BinFilter.h>
#include <ccPointCloud.h>
#include <ccScalarField.h>
#include <ccColorScale.h>
#include <ccPolyline.h>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSaveFile>
#include <QVector>
#include <memory>
#include <iostream>
#include <cstring>
#include <cmath>
#include <limits>
#include <cstdint>
#include <algorithm>
static void check(bool ok,const QString& message){if(!ok)throw std::runtime_error(message.toStdString());}
static QJsonObject readJson(const QString& path){QFile f(path);check(f.open(QIODevice::ReadOnly),"Read "+path);QJsonParseError e;auto doc=QJsonDocument::fromJson(f.readAll(),&e);check(e.error==QJsonParseError::NoError&&doc.isObject(),"JSON "+path);return doc.object();}
struct Mapping {QFile file;uchar* data=nullptr;Mapping(const QString& path,qint64 expected):file(path){check(file.open(QIODevice::ReadOnly)&&file.size()==expected,"Payload shape "+path);data=file.map(0,file.size());check(data,"Map "+path);}~Mapping(){if(data)file.unmap(data);}template<class T>T get(quint64 index)const{T value;std::memcpy(&value,data+index*sizeof(T),sizeof(T));return value;}};
static ccColorScale::Shared labelScale(bool clusters){auto scale=ccColorScale::Create(clusters?"ALiS exploratory groups NOT ASPRS":"ALiS comparison semantic classes");scale->clear();scale->setAbsolute(clusters?-1:0,clusters?8:255);
    const QColor other("#a5a5a5"),ground("#a47b4b");const QVector<QColor> groups{ground,QColor("#1f77b4"),QColor("#ff7f0e"),QColor("#2ca02c"),QColor("#d62728"),QColor("#9467bd"),QColor("#8c564b"),QColor("#e377c2"),QColor("#7f7f7f")};
    for(int i=clusters?-1:0;i<=(clusters?8:255);++i){QColor c=other;if(clusters){if(i>=0)c=groups[i];}else{switch(i){case 2:c=ground;break;case 3:c=QColor("#a9db75");break;case 4:c=QColor("#4bac55");break;case 5:c=QColor("#145632");break;case 6:case 128:c=QColor("#da4a4b");break;case 7:c=QColor("#615577");break;case 129:c=QColor("#f39b35");break;case 130:c=QColor("#289fe8");break;case 131:c=QColor("#d147cf");break;}}
        scale->insert(ccColorScaleElement(clusters?(i+1)/9.:i/255.,c),false);}scale->update();return scale;}
static ccScalarField* addField(ccPointCloud& cloud,const QString& name){check(cloud.getScalarFieldIndexByName(name.toUtf8())<0,"Duplicate field "+name);int i=cloud.addScalarField(name.toUtf8());check(i>=0,"Allocate "+name);return static_cast<ccScalarField*>(cloud.getScalarField(i));}
static std::unique_ptr<ccPointCloud> assemble(const QJsonObject& config){
    const quint64 count=quint64(config.value("point_count").toDouble());check(count>0&&count<=std::numeric_limits<unsigned>::max(),"Population");const unsigned n=unsigned(count);auto origin=config.value("origin").toArray();check(origin.size()==3,"Origin");auto meta=readJson(config.value("snapshot_json").toString());auto columns=meta.value("columns").toArray();check(meta.value("point_count").toDouble()==n,"Snapshot population");const qint64 stride=24+4*columns.size();Mapping snapshot(config.value("snapshot").toString(),count*stride);
    auto cloud=std::unique_ptr<ccPointCloud>(new ccPointCloud("Piazza Armerina complete comparison - choose result Scalar Field"));check(cloud->reserve(n)&&cloud->reserveTheRGBTable(),"Geometry/RGB memory");cloud->setGlobalShift(CCVector3d(-origin[0].toDouble(),-origin[1].toDouble(),-origin[2].toDouble()));cloud->setGlobalScale(1.);
    int rgb[3]={-1,-1,-1};for(int c=0;c<columns.size();++c){auto field=columns[c].toObject();if(field.value("kind").toString()=="rgb"){const auto name=field.value("name").toString();if(name=="red")rgb[0]=c;if(name=="green")rgb[1]=c;if(name=="blue")rgb[2]=c;}}check(rgb[0]>=0&&rgb[1]>=0&&rgb[2]>=0,"Snapshot RGB");
    for(unsigned i=0;i<n;++i){const auto* row=snapshot.data+quint64(i)*stride;double xyz[3];std::memcpy(xyz,row,24);for(double value:xyz)check(std::isfinite(value),"Finite geometry");cloud->addPoint(CCVector3(PointCoordinateType(xyz[0]-origin[0].toDouble()),PointCoordinateType(xyz[1]-origin[1].toDouble()),PointCoordinateType(xyz[2]-origin[2].toDouble())));unsigned char values[3];for(int c=0;c<3;++c){float v;std::memcpy(&v,row+24+4*rgb[c],4);check(std::isfinite(v)&&v>=0&&v<=255&&v==std::floor(v),"RGB byte");values[c]=static_cast<unsigned char>(v);}cloud->addColor(ccColor::Rgb(values[0],values[1],values[2]));}
    for(int c=0;c<columns.size();++c){auto field=columns[c].toObject();if(field.value("kind").toString()!="sf")continue;const auto name=field.value("name").toString();auto* sf=addField(*cloud,name);for(unsigned i=0;i<n;++i){float value;std::memcpy(&value,snapshot.data+quint64(i)*stride+24+c*4,4);sf->setValue(i,value);}sf->computeMinAndMax();std::cout<<"SOURCE_FIELD "<<name.toStdString()<<std::endl;}
    auto featureMeta=readJson(config.value("features_manifest").toString());auto names=featureMeta.value("feature_names").toArray();check(featureMeta.value("point_count").toDouble()==n&&names.size()==40,"Feature matrix identity");Mapping features(config.value("features").toString(),count*40*4);QJsonObject featureFields;
    for(int c=0;c<names.size();++c){const auto key=names[c].toString();auto name=key;const int at=name.indexOf('@');if(at>0)name=name.left(at+1)+QString::number(name.mid(at+1).toDouble(),'g',12);auto* sf=addField(*cloud,name);for(unsigned i=0;i<n;++i)sf->setValue(i,features.get<float>(quint64(i)*40+c));sf->computeMinAndMax();featureFields[key]=name;std::cout<<"FEATURE_FIELD "<<name.toStdString()<<std::endl;}
    auto semanticColors=labelScale(false),clusterColors=labelScale(true);auto channels=config.value("channels").toArray();check(!channels.isEmpty(),"Result channels");
    for(const auto& item:channels){auto channel=item.toObject();const auto name=channel.value("name").toString(),type=channel.value("dtype").toString(),kind=channel.value("kind").toString();const int size=type=="i16"?2:(type=="i32"||type=="f32")?4:0;check(size,"Channel dtype");Mapping file(channel.value("path").toString(),count*size);auto* sf=addField(*cloud,name);
        for(unsigned i=0;i<n;++i){float value=type=="i16"?float(file.get<std::int16_t>(i)):type=="i32"?float(file.get<std::int32_t>(i)):file.get<float>(i);check(std::isfinite(value),"Finite result "+name);if(kind=="confidence")check(value>=0&&value<=1,"Confidence range");else check(value==std::floor(value)&&value>=-1&&value<=255,"Label range");sf->setValue(i,value);}sf->computeMinAndMax();if(kind!="confidence")sf->setColorScale(kind=="clusters"?clusterColors:semanticColors);std::cout<<"RESULT_FIELD "<<name.toStdString()<<std::endl;}
    auto metadata=meta.value("cc_metadata").toObject();for(auto it=metadata.begin();it!=metadata.end();++it){if(it.key()=="ALiS.Session.v1")cloud->setMetaData(it.key(),it.value().toString().toUtf8());else cloud->setMetaData(it.key(),it.value().toVariant());}
    cloud->setMetaData("ALiS.featureFields",QString::fromUtf8(QJsonDocument(featureFields).toJson(QJsonDocument::Compact)));cloud->setMetaData("ALiS.Comparison.channels.v1",QJsonDocument(channels).toJson(QJsonDocument::Compact));cloud->setMetaData("ALiS.Comparison.manual_or_trusted",false);cloud->setMetaData("ALiS.Comparison.source",config.value("provenance").toObject().toVariantMap());
    const int active=cloud->getScalarFieldIndexByName(config.value("display_field").toString().toUtf8());check(active>=0,"Default display result");cloud->setCurrentDisplayedScalarField(active);cloud->showSF(true);cloud->showColors(false);return cloud;
}
static QString digest(const ccPointCloud& cloud,int index=-1,bool rgb=false){
    QCryptographicHash hash(QCryptographicHash::Sha256);QByteArray data;const unsigned width=rgb?3:index<0?3*sizeof(PointCoordinateType):4;
    for(unsigned start=0;start<cloud.size();start+=262144){const unsigned count=std::min(262144u,cloud.size()-start);data.resize(int(count*width));
        for(unsigned j=0;j<count;++j){char* target=data.data()+j*width;const unsigned i=start+j;
            if(rgb){const auto& c=cloud.getPointColor(i);target[0]=char(c.r);target[1]=char(c.g);target[2]=char(c.b);}
            else if(index<0)std::memcpy(target,cloud.getPoint(i)->u,width);
            else{float value=cloud.getScalarField(index)->getValue(i);if(std::isnan(value)){quint32 bits=0x7fc00000;std::memcpy(target,&bits,4);}else std::memcpy(target,&value,4);}}
        hash.addData(data);
    }return QString::fromLatin1(hash.result().toHex());
}
static QJsonObject inspect(const ccPointCloud& cloud){
    QJsonArray fields;for(unsigned i=0;i<cloud.getNumberOfScalarFields();++i){auto* sf=static_cast<ccScalarField*>(cloud.getScalarField(i));fields.append(QJsonObject{{"name",QString::fromUtf8(sf->getName())},{"sha256",digest(cloud,int(i))},{"color_scale",sf->getColorScale()?sf->getColorScale()->getUuid():QString()}});}
    auto shift=cloud.getGlobalShift();return {{"point_count",double(cloud.size())},{"geometry_sha256",digest(cloud)},{"RGB_sha256",digest(cloud,-1,true)},{"fields",fields},{"displayed_SF_index",cloud.getCurrentDisplayedScalarFieldIndex()},{"shift",QJsonArray{shift.x,shift.y,shift.z}},{"scale",cloud.getGlobalScale()},{"session",QString::fromUtf8(cloud.getMetaData("ALiS.Session.v1").toByteArray())},{"feature_fields",cloud.getMetaData("ALiS.featureFields").toString()},{"channels",QString::fromUtf8(cloud.getMetaData("ALiS.Comparison.channels.v1").toByteArray())}};
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);std::cout<<std::unitbuf;
    try{
        check(app.arguments().size()==3,"Usage: comparison-project config.json output-directory");auto config=readJson(app.arguments()[1]);QDir out(app.arguments()[2]);check(QDir().mkpath(out.path()),"Output folder");
        const auto final=out.filePath("Piazza_Armerina_all_classifications_and_features.bin"),partial=out.filePath("comparison_unverified.partial.bin");check(!QFileInfo::exists(final)&&!QFileInfo::exists(partial),"No overwrite");
        auto cloud=assemble(config);std::cout<<"HASHING_ALL_FIELDS_BEFORE_SAVE"<<std::endl;auto before=inspect(*cloud);
        auto scene=std::unique_ptr<ccHObject>(new ccHObject("ALiS comparison - one full cloud and separate result Scalar Fields"));scene->addChild(cloud.release());
        QString outlineHash;auto bbox=config.value("reference_bbox_world").toArray();if(bbox.isEmpty())bbox=config.value("provenance").toObject().value("reference_bbox_world").toArray();
        if(!bbox.isEmpty()){
            check(bbox.size()==4&&bbox[0].toDouble()<bbox[2].toDouble()&&bbox[1].toDouble()<bbox[3].toDouble(),"Reference XY bounding box");
            auto origin=config.value("origin").toArray();auto maximum=readJson(config.value("snapshot_json").toString()).value("maxs").toArray();const double defaultHeight=maximum.size()==3?maximum[2].toDouble()+1:std::numeric_limits<double>::quiet_NaN();const double z=config.value("reference_outline_height_world").toDouble(defaultHeight);check(std::isfinite(z),"Reference display height");
            auto* vertices=new ccPointCloud("Reference footprint annotation only - 4 vertices, not analytical points");check(vertices->reserve(4),"Footprint vertices");
            vertices->setGlobalShift(CCVector3d(-origin[0].toDouble(),-origin[1].toDouble(),-origin[2].toDouble()));
            for(int i:{0,1,2,3}){const double x=bbox[(i==1||i==2)?2:0].toDouble(),y=bbox[i>=2?3:1].toDouble();vertices->addPoint(CCVector3(PointCoordinateType(x-origin[0].toDouble()),PointCoordinateType(y-origin[1].toDouble()),PointCoordinateType(z-origin[2].toDouble())));}
            vertices->setMetaData("ALiS.DisplayOnlyReferenceFootprint",true);vertices->setEnabled(false);outlineHash=digest(*vertices);
            auto* line=new ccPolyline(vertices);check(line->addPointIndex(0,4),"Reference outline");line->setClosed(true);line->setColor(ccColor::Rgb(255,0,255));line->showColors(true);line->setWidth(3);line->setVisible(true);line->setName("Certified small reference XY bounding box - DISPLAY ONLY");line->addChild(vertices);scene->addChild(line);
        }
        BinFilter bin;FileIOFilter::SaveParameters save;save.alwaysDisplaySaveDialog=false;check(bin.saveToFile(scene.get(),partial,save)==CC_FERR_NO_ERROR,"Save BIN");scene.reset();
        std::cout<<"REOPENING_AFTER_RELEASING_ORIGINAL_MEMORY"<<std::endl;ccHObject reopened;FileIOFilter::LoadParameters load;load.alwaysDisplayLoadDialog=false;load.shiftHandlingMode=ccGlobalShiftManager::NO_DIALOG_AUTO_SHIFT;
        check(bin.loadFile(partial,reopened,load)==CC_FERR_NO_ERROR,"Reopen BIN");ccHObject::Container children;reopened.filterChildren(children,true,CC_TYPES::POINT_CLOUD);ccPointCloud* result=nullptr;ccPointCloud* annotation=nullptr;
        for(auto* item:children){auto* points=static_cast<ccPointCloud*>(item);if(points->getMetaData("ALiS.DisplayOnlyReferenceFootprint").toBool())annotation=points;else{check(!result,"One full analytical geometry");result=points;}}
        check(result&&inspect(*result)==before,"Full BIN readback geometry RGB SF and metadata");
        if(!outlineHash.isEmpty()){check(annotation&&annotation->size()==4&&digest(*annotation)==outlineHash,"Reference annotation readback");ccHObject::Container lines;reopened.filterChildren(lines,true,CC_TYPES::POLY_LINE);check(lines.size()==1&&static_cast<ccPolyline*>(lines.front())->isClosed(),"Reference closed line readback");}
        check(QFile::rename(partial,final),"Promote validated BIN");auto audit=QJsonObject{{"status","all_points_all_fields_BIN_roundtrip_passed"},{"bin",final},{"one_shared_geometry",true},{"source_and_Working_labels_preserved",true},{"predictions_marked_manual_or_trusted",false},{"reopened_after_releasing_original_RAM",true},{"reference_display_annotation_vertices",outlineHash.isEmpty()?0:4},{"reference_outline_geometry_sha256",outlineHash},{"payload",before},{"config",config},{"GUI_open_verified",false}};
        QSaveFile report(out.filePath("COMPARISON_BIN_AUDIT.json"));auto bytes=QJsonDocument(audit).toJson();check(report.open(QIODevice::WriteOnly)&&report.write(bytes)==bytes.size()&&report.commit(),"Audit report");std::cout<<"COMPARISON_BIN_COMPLETE "<<result->size()<<" points"<<std::endl;return 0;
    }catch(const std::exception& e){std::cerr<<"COMPARISON_BIN_ERROR "<<e.what()<<std::endl;return 2;}
}
