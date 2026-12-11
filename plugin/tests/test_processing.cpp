// SPDX-License-Identifier: GPL-2.0-or-later
#include "ProcessingPreset.h"
#include "CloudProfile.h"
#include "WorkspaceController.h"
#include "WorkspaceDock.h"
#include "FeatureSpeedProfiles.h"
#include "SemanticFeatureInputs.h"
#include "SemanticFeatureDialog.h"
#include "FeatureGeometryIdentity.h"
#include "ModelCatalog.h"
#include "MlInputFields.h"
#include "VegetationRules.h"
#include "FeatureRangeRules.h"
#include "VegetationScoreIdentity.h"
#include "PointSelection.h"
#include "NativeCrashTrace.h"
#include <QLineEdit>
#include <QProcess>
#include <QEventLoop>
#include <QTimer>
#include <QProgressDialog>
#include <ccIOPluginInterface.h>
#include <QElapsedTimer>
#include <ccPointCloud.h>
#include <ccScalarField.h>
#include <ccStdPluginInterface.h>
#include <BinFilter.h>
#include <QApplication>
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QFile>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTreeWidget>
#include <QDir>
#include <QFontDatabase>
#include <QPluginLoader>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <cstring>
using namespace alis;
int benchmarkGround(const QString&,const QString&);
int spatialDialogRegression();
int realSpatialFeatureRegression(const QString&,const QString&,const QString&);
namespace {
int checks=0;
void check(bool ok,const char* why){++checks;if(!ok)throw std::runtime_error(why);}
void vegetationRulesTests(){
    using namespace alis::vegetation;
    Observation plane;plane.count=30;plane.planarity=.85;plane.scattering=.01;plane.variation=.005;plane.roughnessRatio=.005;
    Observation volume;volume.count=30;volume.planarity=.1;volume.scattering=.5;volume.variation=.15;volume.roughnessRatio=.2;
    Thresholds t;std::array<Observation,3> leaves{{volume,volume,volume}},wall{{plane,plane,volume}};
    check(decide(leaves,t,true,2,3,true).category==Ground,"ground protected regardless of canopy geometry");
    check(decide(leaves,t,false,1,3,false).category==Vegetation,"multiscale volume vegetation proposal");
    check(decide(wall,t,false,1,1,true).category==OtherSurface,"wall under canopy retained even with multiple returns");
    wall[1]=volume;check(decide(wall,t,false,1,1,true).category==Uncertain,"fine planar surface vetoes coarse canopy");
    check(decide(leaves,t,false,1,.1,true).category==Uncertain,"near-ground archaeological protection");
    check(decide(leaves,t,false,1,NAN,true).category==Vegetation,"binary geometry separation does not require HAG");
    check(decide(leaves,t,false,1,-1,true).category==Uncertain,"negative HAG retained as terrain inconsistency");
    check(decide(leaves,t,false,7,3,true).category==Excluded,"existing noise not reclassified as vegetation");
    for(auto& o:leaves)o.count=5;
    check(decide(leaves,t,false,1,3,true).category==Uncertain,"sparse unsupported points retained");
    auto a=radii(.02,1000,1),b=radii(.2,10,1);
    check(a[0]<b[0]&&a[0]<a[1]&&a[1]<a[2]&&b[2]<=1,"radii adapt to density and cap");
    auto fallback=adapt({},0,12);check(std::isfinite(fallback.planar),"empty calibration bounded fallback");
    auto highSupport=radii(.02,1000,2,64,.5);check(highSupport[0]>a[0]&&highSupport[2]<=2,"explicit support target affects bounded scales");
    check(withinFeatureRange(.5,.5,1)&&withinFeatureRange(1,.5,1),"range boundaries inclusive");
    check(!withinFeatureRange(std::numeric_limits<double>::quiet_NaN(),0,1),"missing feature goes To validate");
    check(!withinFeatureRange(.5,1,0),"inverted range rejected");
}
int vegetationModelRegression(const QString& input,const QString& output,const QString& pluginPath,const QString& model,const QString& python,const QString& worker){
    QPluginLoader loader(pluginPath);auto* plugin=qobject_cast<ccIOPluginInterface*>(loader.instance());check(plugin!=nullptr,qPrintable(loader.errorString()));
    ccHObject root;FileIOFilter::LoadParameters lp;lp.alwaysDisplayLoadDialog=false;lp.shiftHandlingMode=ccGlobalShiftManager::NO_DIALOG_AUTO_SHIFT;
    check(plugin->getFilters().front()->loadFile(input,root,lp)==CC_FERR_NO_ERROR,"load full certified LAS for model pipeline");
    ccHObject::Container clouds;root.filterChildren(clouds,true,CC_TYPES::POINT_CLOUD);check(clouds.size()==1,"one certified cloud");auto* cloud=static_cast<ccPointCloud*>(clouds.front());
    WorkspaceDock dock;WorkspaceController controller(nullptr,&dock);controller.selectCloud(cloud);dock.metricUnitsConfirmationChanged(true);auto* s=controller.session();
    auto* working=cloud->getScalarField(cloud->getScalarFieldIndexByName(field::WorkingAsprs));std::vector<float> original(cloud->size());std::vector<bool> ground(cloud->size());
    for(unsigned i=0;i<cloud->size();++i){original[i]=working->getValue(i);ground[i]=original[i]==2;}
    QString error;check(s->setGroundPreview(ground,error)&&s->applyGroundPreview(error),"preserve certified Ground");
    int ticks=0;QTimer heartbeat;QObject::connect(&heartbeat,&QTimer::timeout,[&](){++ticks;});heartbeat.start(20);
    dock.vegetationModelRequested(model,output,python,worker,true);
    auto* process=controller.findChild<QProcess*>();check(process!=nullptr,"model process exists");
    if(process->state()!=QProcess::NotRunning){QEventLoop loop;QObject::connect(process,QOverload<int,QProcess::ExitStatus>::of(&QProcess::finished),&loop,&QEventLoop::quit);loop.exec();}
    const int scoreIndex=cloud->getScalarFieldIndexByName("qAL_VegetationScore");const int reviewIndex=cloud->getScalarFieldIndexByName("qAL_VegetationReview");
    check(scoreIndex>=0&&reviewIndex>=0,"model score and review published through native pipeline");check(ticks>2,"GUI heartbeat during model preparation/inference");
    for(unsigned i=0;i<cloud->size();++i){check(working->getValue(i)==original[i],"model preserved Working");if(ground[i])check(cloud->getScalarField(reviewIndex)->getValue(i)==3,"model protected Ground");}
    dock.vegetationThresholdRequested(1.000001);const int updated=cloud->getScalarFieldIndexByName("qAL_VegetationReview");
    for(unsigned i=0;i<cloud->size();++i)check(cloud->getScalarField(updated)->getValue(i)!=1,"threshold >1 fully abstains without new worker");
    check(process->state()==QProcess::NotRunning,"threshold filter does not launch inference");
    dock.vegetationThresholdRequested(.9864730834960938);
    BinFilter bin;FileIOFilter::SaveParameters sp;sp.alwaysDisplaySaveDialog=false;
    check(bin.saveToFile(cloud,QDir(output).filePath("native_vegetation_model.bin"),sp)==CC_FERR_NO_ERROR,"save native model result");
    std::cout<<"Native vegetation model regression passed, points="<<cloud->size()<<", heartbeat="<<ticks<<std::endl;return 0;
}
int vegetationRegression(const QString& input,const QString& output,const QString& pluginPath){
    QPluginLoader loader(pluginPath);auto* plugin=qobject_cast<ccIOPluginInterface*>(loader.instance());
    check(plugin!=nullptr,qPrintable(loader.errorString()));auto filters=plugin->getFilters();
    ccHObject root;FileIOFilter::LoadParameters lp;lp.alwaysDisplayLoadDialog=false;lp.shiftHandlingMode=ccGlobalShiftManager::NO_DIALOG_AUTO_SHIFT;
    check(filters.front()->loadFile(input,root,lp)==CC_FERR_NO_ERROR,"load complete certified LAS");
    ccHObject::Container clouds;root.filterChildren(clouds,true,CC_TYPES::POINT_CLOUD);check(clouds.size()==1,"one certified cloud");auto* cloud=static_cast<ccPointCloud*>(clouds.front());
    std::cerr<<"[vegetation] Loaded "<<cloud->size()<<" points"<<std::endl;
    WorkspaceDock dock;WorkspaceController controller(nullptr,&dock);controller.selectCloud(cloud);dock.metricUnitsConfirmationChanged(true);
    auto* s=controller.session();check(s!=nullptr,"certified session initialized");
    auto* working=cloud->getScalarField(cloud->getScalarFieldIndexByName(field::WorkingAsprs));
    auto* trusted=cloud->getScalarField(cloud->getScalarFieldIndexByName(field::AsprsTrainingClass));
    // Only this explicit certified-data regression marks imported labels trusted.
    // Production preview never trusts LAS labels automatically.
    std::vector<float> original(cloud->size());for(unsigned i=0;i<cloud->size();++i){original[i]=working->getValue(i);trusted->setValue(i,original[i]);}
    std::vector<bool> groundMask(cloud->size());unsigned groundCount=0;
    for(unsigned i=0;i<cloud->size();++i){groundMask[i]=original[i]==2;groundCount+=groundMask[i];}
    check(groundCount==1969683,"certified Ground label histogram matches certification manifest");
    QString groundError;check(s->setGroundPreview(groundMask,groundError)&&s->applyGroundPreview(groundError),"accept existing certified Ground without running another filter");
    std::cerr<<"[vegetation] DTM / HAG using existing Ground"<<std::endl;
    dock.computeDtmRequested(.25,true,2.0);dock.computeHagRequested();
    int ticks=0;QTimer timer;QObject::connect(&timer,&QTimer::timeout,[&](){++ticks;});timer.start(10);
    check(QDir().mkpath(output),"vegetation output directory");
    for(int preset=0;preset<3;++preset){std::cerr<<"[vegetation] Preset "<<preset<<std::endl;
        dock.vegetationPreviewRequested(preset,1.,12,.5,2.,output);
        int sf=cloud->getScalarFieldIndexByName("qAL_VegetationReview");check(sf>=0,"vegetation output published");
        const auto report=QJsonDocument::fromJson(cloud->getMetaData("ALiS.vegetationPreview").toByteArray()).object();
        check(report["preset"].toInt(-1)==preset,"fresh preset report");
        for(unsigned i=0;i<cloud->size();++i){check(working->getValue(i)==original[i],"Working labels preserved");if(original[i]==2)check(cloud->getScalarField(sf)->getValue(i)==3,"all certified Ground protected");}
        std::cout<<QJsonDocument(report).toJson(QJsonDocument::Compact).constData()<<std::endl;
        if(preset==0){BinFilter bin;FileIOFilter::SaveParameters sp;sp.alwaysDisplaySaveDialog=false;check(bin.saveToFile(cloud,QDir(output).filePath("vegetation_preserve_structures.bin"),sp)==CC_FERR_NO_ERROR,"save full certified cloud with preview");}
    }
    timer.stop();check(ticks>0,"vegetation processing leaves GUI responsive");return 0;
}
int featureRegression(const QString& input,const QString& output,const QString& pluginPath){
    QPluginLoader loader(pluginPath);auto* plugin=qobject_cast<ccIOPluginInterface*>(loader.instance());
    check(plugin!=nullptr,qPrintable(loader.errorString()));auto filters=plugin->getFilters();check(!filters.empty(),"LAS filter available");
    ccHObject root;FileIOFilter::LoadParameters lp;lp.alwaysDisplayLoadDialog=false;lp.shiftHandlingMode=ccGlobalShiftManager::NO_DIALOG_AUTO_SHIFT;
    check(filters.front()->loadFile(input,root,lp)==CC_FERR_NO_ERROR,"load complete LAS");
    ccHObject::Container clouds;root.filterChildren(clouds,true,CC_TYPES::POINT_CLOUD);check(clouds.size()==1,"one cloud");auto* cloud=static_cast<ccPointCloud*>(clouds.front());
    WorkspaceDock dock;WorkspaceController controller(nullptr,&dock);controller.selectCloud(cloud);dock.metricUnitsConfirmationChanged(true);
    int ticks=0;QTimer timer;QObject::connect(&timer,&QTimer::timeout,[&](){++ticks;});timer.start(10);
    const unsigned before=cloud->getNumberOfScalarFields();QElapsedTimer elapsed;elapsed.start();
    const bool standard=qEnvironmentVariableIntValue("ALIS_TEST_AUTOMATIC_STANDARD")==1;
    const QStringList names=standard?alis::automaticAnalysisFeatures():QStringList{"planarity","roughness","verticality"};const QVector<double> radii=standard?alis::automaticAnalysisRadii():QVector<double>{.1,.25,.5};const unsigned expected=unsigned(names.size()*radii.size());
    dock.computeFeaturesRequested(names,radii);
    const qint64 computeMs=elapsed.elapsed();timer.stop();
    check(cloud->getNumberOfScalarFields()==before+expected,"all requested feature SF published for every LAS point");check(ticks>0,"GUI heartbeat during real-cloud calculation");
    elapsed.restart();dock.computeFeaturesRequested(names,radii);const qint64 reusedMs=elapsed.elapsed();
    check(cloud->getNumberOfScalarFields()==before+expected,"repeat computation reuses fields");
    check(QDir().mkpath(output),"output folder");BinFilter bin;FileIOFilter::SaveParameters sp;sp.alwaysDisplaySaveDialog=false;
    check(bin.saveToFile(cloud,QDir(output).filePath("feature_regression.bin"),sp)==CC_FERR_NO_ERROR,"save full cloud and computed SF");
      ccHObject reloaded;check(bin.loadFile(QDir(output).filePath("feature_regression.bin"),reloaded,lp)==CC_FERR_NO_ERROR,"reopen real cloud feature BIN");
      ccHObject::Container reopenedClouds;reloaded.filterChildren(reopenedClouds,true,CC_TYPES::POINT_CLOUD);check(reopenedClouds.size()==1,"one real cloud reopened");auto* loaded=static_cast<ccPointCloud*>(reopenedClouds.front());
      check(loaded->size()==cloud->size()&&loaded->getNumberOfScalarFields()==cloud->getNumberOfScalarFields()&&loaded->hasColors()==cloud->hasColors(),"real BIN preserves point/field/color counts");
      for(unsigned i=0;i<cloud->size();++i){const auto a=cloud->getPoint(i),b=loaded->getPoint(i);check(a->x==b->x&&a->y==b->y&&a->z==b->z,"real BIN geometry/source order exact");if(cloud->hasColors()){const auto ca=cloud->getPointColor(i),cb=loaded->getPointColor(i);check(ca.r==cb.r&&ca.g==cb.g&&ca.b==cb.b,"real BIN RGB exact");}}
      for(unsigned f=0;f<cloud->getNumberOfScalarFields();++f){check(QString(cloud->getScalarFieldName(f))==QString(loaded->getScalarFieldName(f)),"real BIN field name/order exact");for(unsigned i=0;i<cloud->size();++i){const auto a=cloud->getScalarField(f)->getValue(i),b=loaded->getScalarField(f)->getValue(i);check(a==b||(std::isnan(a)&&std::isnan(b)),"real BIN all original and computed scalar values exact");}}
      WorkspaceDock reopenedDock;WorkspaceController reopenedController(nullptr,&reopenedDock);reopenedController.selectCloud(loaded);reopenedDock.metricUnitsConfirmationChanged(true);
      elapsed.restart();reopenedDock.computeFeaturesRequested(names,radii);const auto reopenReuseMs=elapsed.elapsed();
      const auto status=reopenedDock.findChild<QLabel*>("ALiS.Workspace.Status");check(status&&status->text().contains("already exist")&&loaded->getNumberOfScalarFields()==cloud->getNumberOfScalarFields(),"real reopened BIN reuses persisted SFs without calculation/allocation");
      QJsonObject report{{"source",input},{"points",double(cloud->size())},{"subsampled",false},{"computed_fields",int(expected)},{"automatic_standard",standard},{"compute_ms",double(computeMs)},{"cached_ms",double(reusedMs)},{"gui_heartbeats",ticks},{"bin_all_points_and_scalar_values_compared",true},{"reopened_reuse_ms",double(reopenReuseMs)}};
      if(standard){std::vector<bool> ground(cloud->size());auto* working=cloud->getScalarField(cloud->getScalarFieldIndexByName(field::WorkingAsprs));for(unsigned i=0;i<cloud->size();++i)ground[i]=working->getValue(i)==2;QString error;check(controller.session()->setGroundPreview(ground,error)&&controller.session()->applyGroundPreview(error),"test uses existing certified Ground, no ground filter recalculation");const auto mapping=cloud->getMetaData("ALiS.featureFields").toByteArray();elapsed.restart();dock.vegetationPreviewRequested(0,1.,12,.5,2.,QDir(output).filePath("vegetation"));const auto vegetation=QJsonDocument::fromJson(cloud->getMetaData("ALiS.vegetationPreview").toByteArray()).object();check(vegetation.value("scale_policy").toObject().value("mode").toString()=="shared_prepared"&&cloud->getMetaData("ALiS.featureFields").toByteArray()==mapping,"real default vegetation reuses all prepared geometry without new scalar feature schema");report.insert("shared_vegetation_preview_ms",double(elapsed.elapsed()));report.insert("shared_vegetation_preview_passed",true);}
    QFile file(QDir(output).filePath("feature_regression.json"));check(file.open(QIODevice::WriteOnly),"report");file.write(QJsonDocument(report).toJson());std::cout<<QJsonDocument(report).toJson().constData()<<std::endl;return 0;
}
void featureRangeIntegrationTests(){
    ccPointCloud cloud("range test");check(cloud.reserve(5),"range points allocation");for(int i=0;i<5;++i)cloud.addPoint(CCVector3(float(i),0,0));
    int cls=cloud.addScalarField("Classification"),feature=cloud.addScalarField("test geometry");
    const float values[]={NAN,.25f,.5f,.75f,NAN};for(int i=0;i<5;++i){cloud.getScalarField(cls)->setValue(i,i==0?2.f:6.f);cloud.getScalarField(feature)->setValue(i,values[i]);}
    WorkspaceDock dock;WorkspaceController controller(nullptr,&dock);controller.selectCloud(&cloud);QString error;auto* s=controller.session();
    check(s->setGroundPreview({true,false,false,false,false},error)&&s->applyGroundPreview(error),"range ground setup");
    QTemporaryDir out;const QJsonArray rules{QJsonObject{{"field","test geometry"},{"minimum",.25},{"maximum",.5},{"enabled",true}}};
    check(controller.applyFeatureRanges(rules,out.path(),error),qPrintable(error));
    auto* review=cloud.getScalarField(cloud.getScalarFieldIndexByName("qAL_ReviewStatus"));
    check(review&&review->getValue(0)==0&&review->getValue(1)==0&&review->getValue(2)==0&&review->getValue(3)==1&&review->getValue(4)==1,"inclusive ranges, missing values and Ground protection on every point");
    check(QDir(out.path()).entryList({"*.json"},QDir::Files).size()==1,"range report saved");
    check(!controller.applyFeatureRanges({QJsonObject{{"field","missing"},{"minimum",0},{"maximum",1}}},out.path(),error)&&review->getValue(3)==1,"invalid range preserves previous review");
    int veg=cloud.addScalarField("qAL_VegetationReview");for(int i=0;i<5;++i)cloud.getScalarField(veg)->setValue(i,i==0?3.f:1.f);
    cloud.setMetaData("ALiS.vegetationPreview",QJsonDocument(QJsonObject{{"source_uid",QString::number(cloud.getUniqueID())},{"source_revision",QString::number(s->sourceRevision())}}).toJson());
    check(controller.refineVegetationWithRanges(out.path(),error),qPrintable(error));
    auto* refined=cloud.getScalarField(cloud.getScalarFieldIndexByName("qAL_VegetationReview"));
    check(refined->getValue(0)==3&&refined->getValue(1)==1&&refined->getValue(2)==1&&refined->getValue(3)==0&&refined->getValue(4)==0,"existing SF ranges refine vegetation while protecting Ground");
    cloud.getScalarField(feature)->setValue(2,.9f);
    check(controller.refineVegetationWithRanges(out.path(),error)&&refined->getValue(2)==0,"refinement reads edited SF values rather than cached mask");
    check(controller.applyFeatureRanges({},out.path(),error),"reset review");review=cloud.getScalarField(cloud.getScalarFieldIndexByName("qAL_ReviewStatus"));
    check(!controller.refineVegetationWithRanges(out.path(),error),"no silent refinement without enabled ranges");
    auto* working=cloud.getScalarField(cloud.getScalarFieldIndexByName(field::WorkingAsprs));
    for(int i=0;i<5;++i)check(review->getValue(i)==0&&working->getValue(i)==(i==0?2.f:6.f),"reset preserves ASPRS");
}
void portableScoreTests(){
    ccPointCloud cloud("portable scores");check(cloud.reserve(5),"score fixture points");
    for(int i=0;i<5;++i)cloud.addPoint(CCVector3(float(i),0,0));
    const int cls=cloud.addScalarField("Classification");for(int i=0;i<5;++i)cloud.getScalarField(cls)->setValue(i,i==0?2.f:6.f);
    WorkspaceDock dock;WorkspaceController controller(nullptr,&dock);controller.selectCloud(&cloud);QString error;
    auto* session=controller.session();check(session->setGroundPreview({true,false,false,false,false},error)&&session->applyGroundPreview(error),"score Ground setup");
    const int score=cloud.addScalarField("qAL_VegetationScore");
    const float values[]{NAN,.9f,.2f,.8f,NAN};for(int i=0;i<5;++i)cloud.getScalarField(score)->setValue(i,values[i]);
    QStringList fields{QString::fromUtf8(field::WorkingAsprs),"qAL_VegetationScore"};
    for(int k=0;k<26;++k){QString name=QStringLiteral("model_feature_%1").arg(k);fields<<name;
        int sf=cloud.addScalarField(name.toUtf8().constData());for(int i=0;i<5;++i)cloud.getScalarField(sf)->setValue(i,float(i+k));}
    const auto digest=vegetationScoreFingerprint(cloud,fields,error);check(digest.size()==64,"full score fingerprint");
    check(vegetationScoreFingerprint(cloud,fields,error,[](int){return false;}).isEmpty(),"fingerprint cancellation");
    QTemporaryDir directory;
    cloud.setMetaData("ALiS.vegetationScores",QJsonDocument(QJsonObject{
        {"source_uid",QString::number(cloud.getUniqueID())},{"source_revision",QString::number(session->sourceRevision())},
        {"output_directory","Z:/missing-original-computer"},{"model_threshold",.5},
        {"content_identity",QJsonObject{{"schema","alis-vegetation-score-content/1"},{"sha256",digest},{"fields",QJsonArray::fromStringList(fields)}}}
        }).toJson());
    BinFilter bin;FileIOFilter::SaveParameters sp;sp.alwaysDisplaySaveDialog=false;
    const auto path=directory.filePath("scores.bin");check(bin.saveToFile(&cloud,path,sp)==CC_FERR_NO_ERROR,"save portable score BIN");
    ccHObject root;FileIOFilter::LoadParameters lp;lp.alwaysDisplayLoadDialog=false;lp.shiftHandlingMode=ccGlobalShiftManager::NO_DIALOG_AUTO_SHIFT;
    check(bin.loadFile(path,root,lp)==CC_FERR_NO_ERROR,"reopen portable score BIN");ccHObject::Container objects;root.filterChildren(objects,true,CC_TYPES::POINT_CLOUD);
    check(objects.size()==1,"one score cloud");auto* loaded=static_cast<ccPointCloud*>(objects.front());
    check(loaded->getUniqueID()!=cloud.getUniqueID(),"reopen changes UID");
    check(vegetationScoreFingerprint(*loaded,fields,error)==digest,"BIN preserves exact content identity including NaNs");
    WorkspaceDock reopened;WorkspaceController other(nullptr,&reopened);other.selectCloud(loaded);
    reopened.findChild<QLineEdit*>("ALiS.Workspace.Terrain.Vegetation.Output")->setText(directory.path());
    reopened.vegetationThresholdRequested(.5);
    int reviewIndex=loaded->getScalarFieldIndexByName("qAL_VegetationReview");check(reviewIndex>=0,"threshold reuses scores after reopen without inference");
    auto* review=loaded->getScalarField(reviewIndex);check(review->getValue(0)==3&&review->getValue(1)==1&&review->getValue(2)==0&&review->getValue(4)==0,"Ground protected and unsupported retained");
    const auto before=loaded->getMetaData("ALiS.vegetationPreview").toByteArray();
    auto* input=loaded->getScalarField(loaded->getScalarFieldIndexByName("model_feature_0"));input->setValue(1,123.f);
    reopened.vegetationThresholdRequested(.99);check(before==loaded->getMetaData("ALiS.vegetationPreview").toByteArray(),"edited feature vetoes reuse and preserves review");input->setValue(1,1.f);
    auto* scores=loaded->getScalarField(loaded->getScalarFieldIndexByName("qAL_VegetationScore"));scores->setValue(1,.3f);
    check(vegetationScoreFingerprint(*loaded,fields,error)!=digest,"score edit invalidates identity");scores->setValue(1,.9f);
    auto* labels=loaded->getScalarField(loaded->getScalarFieldIndexByName(field::WorkingAsprs));const auto label=labels->getValue(1);labels->setValue(1,2.f);
    check(vegetationScoreFingerprint(*loaded,fields,error)!=digest,"label edit invalidates identity");labels->setValue(1,label);
    loaded->translate(CCVector3(1,0,0));check(vegetationScoreFingerprint(*loaded,fields,error)!=digest,"geometry edit invalidates identity");
    loaded->translate(CCVector3(-1,0,0));loaded->deleteScalarField(loaded->getScalarFieldIndexByName("model_feature_0"));
    check(vegetationScoreFingerprint(*loaded,fields,error).isEmpty(),"missing feature rejects identity");
}
void sharedAutomaticFeatureTests(){
    ccPointCloud cloud("Shared automatic feature fixture");check(cloud.reserve(441),"shared fixture allocation");
    std::vector<bool> ground;for(int y=0;y<21;++y)for(int x=0;x<21;++x){cloud.addPoint(CCVector3(x*.1f,y*.1f,x<4?0.f:float(1+.15*std::sin(x*.6)*std::cos(y*.4))));ground.push_back(x<4);}
    int cls=cloud.addScalarField("Classification");for(unsigned i=0;i<cloud.size();++i)cloud.getScalarField(cls)->setValue(i,ground[i]?2.f:6.f);cloud.getScalarField(cls)->computeMinAndMax();
    std::cerr<<"[shared-feature-tests] creating workspace"<<std::endl;
    WorkspaceDock dock;WorkspaceController controller(nullptr,&dock);controller.selectCloud(&cloud);dock.metricUnitsConfirmationChanged(true);
    check(dock.scaleRadii()==alis::automaticAnalysisRadii()&&dock.selectedFeatureIds().size()==8,"new default has eight common descriptors and three bounded radii, no hidden 5/10 m");
    auto* shared=dock.findChild<QCheckBox*>("ALiS.Workspace.Terrain.Vegetation.SharedScales");check(shared&&shared->isChecked(),"vegetation shares prepared scales by default");
    QString error;check(controller.session()->setGroundPreview(ground,error)&&controller.session()->applyGroundPreview(error),"reuse applied synthetic Ground");
    std::cerr<<"[shared-feature-tests] calculating native standard fields"<<std::endl;
    dock.computeFeaturesRequested(alis::automaticAnalysisFeatures(),alis::automaticAnalysisRadii());
    std::cerr<<"[shared-feature-tests] native standard fields completed"<<std::endl;
    const auto fields=QJsonDocument::fromJson(cloud.getMetaData("ALiS.featureFields").toByteArray()).object();check(fields.size()==24,"24 computed standard fields");
    cloud.setMetaData("ALiS.featureGeometry.v1",QByteArray());
    cloud.setMetaData(alis::ProgressiveFeatureStore::metadataKey(),QJsonDocument(QJsonObject{{"fields",fields},{"config",QJsonObject{{"coordinate_sha256",alis::featureGeometryIdentity(cloud)}}},{"blocks",QJsonObject{{"B0001",QJsonObject{{"points",double(cloud.size())}}}}}}).toJson(QJsonDocument::Compact));
    dock.computeFeaturesRequested(alis::automaticAnalysisFeatures(),alis::automaticAnalysisRadii());
    const auto* reuseStatus=dock.findChild<QLabel*>("ALiS.Workspace.Status");check(reuseStatus&&reuseStatus->text().contains("already exist"),"completed in-cloud block fields reused without copying into a new feature cache");
    const auto needs=alis::semanticFeatureNeeds(QSet<int>{3,4,5,6,128,129,130,131},.25,1.);
    check(alis::missingSemanticFeatures(cloud,needs.required+needs.secondary).isEmpty(),"standard inputs cover every default semantic geometric class including poles/wires");
    for(const char* name:{"planarity@10","sphericity@10"}){int i=cloud.addScalarField(name);cloud.getScalarField(i)->fill(NAN);cloud.getScalarField(i)->computeMinAndMax();}
    check(alis::resolvedSemanticRadii(cloud,0,-1)==QVector<double>({.25,1.}),"automatic defaults ignore empty larger-radius placeholders");
    QTemporaryDir output;check(output.isValid(),"shared vegetation report directory");
    dock.vegetationPreviewRequested(0,1.,12,.5,2.,output.path());
    const auto report=QJsonDocument::fromJson(cloud.getMetaData("ALiS.vegetationPreview").toByteArray()).object();
    check(report.value("scale_policy").toObject().value("mode").toString()=="shared_prepared","vegetation succeeds after feature cache release using saved scalar fields");
    check(report.value("radii_metres").toArray()==QJsonArray({.25,.5,1.}),"vegetation uses exact prepared scale triplet");
    check(QJsonDocument::fromJson(cloud.getMetaData("ALiS.featureFields").toByteArray()).object()==fields,"vegetation creates no second feature schema");
    const auto count=cloud.getNumberOfScalarFields();dock.vegetationPreviewRequested(1,1.,12,.5,2.,output.path());check(cloud.getNumberOfScalarFields()==count,"second vegetation preset reuses geometry and preview fields");
    shared->setChecked(false);dock.vegetationPreviewRequested(0,1.,12,.5,2.,output.path());
    const auto adaptive=QJsonDocument::fromJson(cloud.getMetaData("ALiS.vegetationPreview").toByteArray()).object();check(adaptive.value("scale_policy").toObject().value("schema").toString()=="alis-vegetation-scale-policy/2","explicit adaptive-scale mode still works using published scalars");
}
int semanticDialogRegression(){
    ccPointCloud cloud("Missing semantic input dialog fixture");
    check(cloud.reserve(1),"semantic dialog fixture allocation");
    cloud.addPoint(CCVector3(0,0,0));
    SemanticParameters parameters;parameters.primaryRadius=.5;parameters.secondaryRadius=0;
    QStringList missing;
    QTimer::singleShot(0,[&](){
        auto* modal=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        check(modal!=nullptr,"semantic requirements dialog opens");
        auto* prepare=modal->findChild<QPushButton*>("ALiS.Automatic.PrepareMissing");
        check(prepare&&prepare->isEnabled(),"prepare missing button available");
        prepare->click();
    });
    const auto decision=semanticFeatureDialog(cloud,{3,4,5,128,129,130,131},{.25,.5,1.},true,true,parameters,missing,nullptr);
    check(decision==SemanticFeatureDecision::PrepareMissing,"prepare missing decision survives dialog close");
    check(missing==QStringList({"planarity@0.5","sphericity@0.5","normal_z_absolute@0.5","linearity@0.5","z_range@0.5"}),"exact missing inputs survive dialog destruction");
    std::cout<<"Semantic dialog regression passed: "<<checks<<" checks\n";
    return 0;
}
void tests(){
    std::cerr<<"[processing-tests] shared automatic feature integration"<<std::endl;
    sharedAutomaticFeatureTests();
    std::cerr<<"[processing-tests] portable score integration"<<std::endl;
    portableScoreTests();
    std::cerr<<"[processing-tests] vegetation rules"<<std::endl;
	vegetationRulesTests();
    std::cerr<<"[processing-tests] feature range integration"<<std::endl;
	featureRangeIntegrationTests();
	std::cerr<<"[processing-tests] logic and first workspace"<<std::endl;
    ProcessingPreset p;p.name="Test recipe";p.base=groundPresetParameters(GroundPreset::CloudCompareReference,.01);p.features=QStringList{"planarity","roughness"};p.radii={1.5,2.5};
    ProcessingPreset restored;QString error;
    check(processingPresetFromJson(processingPresetToJson(p),restored,error),"preset roundtrip");
    check(restored.radii==p.radii&&restored.features==p.features&&restored.base.classificationThreshold==.5,"preset values retained");
    const QString profileDirectory=qEnvironmentVariable("QAL_TEST_PROFILE_DIRECTORY");
    if(!profileDirectory.isEmpty()){QDir dir(profileDirectory);auto files=dir.entryList({"ground_*.json"},QDir::Files);check(files.size()==8,"eight importable shipped presets");for(const auto& name:files){QFile json(dir.filePath(name));check(json.open(QIODevice::ReadOnly),"open shipped preset");ProcessingPreset shipped;check(processingPresetFromJson(QJsonDocument::fromJson(json.readAll()).object(),shipped,error),"validate shipped recipe");}}
    const QString pluginPath=qEnvironmentVariable("QAL_TEST_PLUGIN");if(!pluginPath.isEmpty()){QPluginLoader plugin(pluginPath);QObject* instance=plugin.instance();check(instance!=nullptr,qPrintable(plugin.errorString()));auto* standard=qobject_cast<ccStdPluginInterface*>(instance);auto actions=standard?standard->getActions():QList<QAction*>();check(actions.size()==3,"workspace, standalone Annotator and Settings actions exposed");check(!actions[0]->icon().isNull()&&!actions[1]->icon().isNull()&&!actions[2]->icon().isNull()&&actions[0]->icon().cacheKey()!=actions[1]->icon().cacheKey()&&actions[1]->icon().cacheKey()!=actions[2]->icon().cacheKey(),"coordinated but distinct action icons");check(plugin.unload(),"unload compiled plugin");}
    auto bad=processingPresetToJson(p);bad.insert("radiiMetres",QJsonArray{1,1});check(!processingPresetFromJson(bad,restored,error),"reject duplicate radii");
    bad=processingPresetToJson(p);bad.insert("schema","future");check(!processingPresetFromJson(bad,restored,error),"reject unknown schema");
    bad=processingPresetToJson(p);bad.insert("controls",QJsonArray{1.5,1,1});check(!processingPresetFromJson(bad,restored,error),"reject fractional levels");
    auto neutral=applySimpleGroundControls(p.base,SimpleLevel::Medium,SimpleLevel::Medium,SimpleLevel::Medium,.01);
    check(neutral.clothResolution==2&&neutral.classificationThreshold==.5,"neutral controls preserve native reference");
    auto vegetated=applySimpleGroundControls(p.base,SimpleLevel::High,SimpleLevel::High,SimpleLevel::High,.01);
    check(vegetated.slopeProcessing&&vegetated.rigidness==1&&vegetated.classificationThreshold==.5,"vegetation must not disable slope recovery or tighten threshold");
    check(groundPresetParameters(GroundPreset::Forest,.01).classificationThreshold==groundPresetParameters(GroundPreset::Forest,1.).classificationThreshold,"vertical tolerance independent of density");
    QJsonObject profile{{"metricConfirmed",true},{"nnMedian",.1},{"nnDensity2D",50.},{"validReturnFraction",.5},{"lastReturnFraction",.1},{"extentX",100.},{"extentY",100.}};
    auto a=p,b=p;check(suggestProcessingPreset(a,profile,error),"suggest from cloud");profile.insert("lastReturnFraction",.9);check(suggestProcessingPreset(b,profile,error)&&a.radii==b.radii,"ignore unreliable returns");
    profile.insert("metricConfirmed",false);check(!suggestProcessingPreset(b,profile,error),"refuse metric guesses");
    ccPointCloud cloud("UI test ground cloud");check(cloud.reserve(225),"cloud allocation");for(int y=0;y<15;++y)for(int x=0;x<15;++x)cloud.addPoint(CCVector3(float(x),float(y),float(.1*x)));
    int cls=cloud.addScalarField("Classification"),rn=cloud.addScalarField("Return Number"),nr=cloud.addScalarField("Number Of Returns");
    check(cls>=0&&rn>=0&&nr>=0,"scalar allocation");for(unsigned i=0;i<cloud.size();++i){cloud.getScalarField(cls)->setValue(i,i<100?2.f:4.f);cloud.getScalarField(rn)->setValue(i,1);cloud.getScalarField(nr)->setValue(i,i%2?2.f:0.f);}
    auto info=cloudProfile(cloud,true);check(info["originalClasses"].toObject()["2"].toInt()==100,"class histogram scans full cloud");check(info["validReturnFraction"].toDouble()<.51,"invalid echo counts excluded");
    check(cloudProfileText(info).contains("points/m²")&&!cloudProfileText(info).contains("%4"),"density units render correctly");
    QTemporaryDir temporary;check(temporary.isValid(),"temporary directory");QString saved=temporary.filePath("preset.json");QFile file(saved);check(file.open(QIODevice::WriteOnly),"preset test write");file.write(QJsonDocument(processingPresetToJson(p)).toJson());file.close();
    {
        WorkspaceDock dock;WorkspaceController controller(nullptr,&dock);controller.selectCloud(&cloud);
        dock.metricUnitsConfirmationChanged(true);
        check(!dock.findChild<QComboBox*>("ALiS.Workspace.Features.InspectorFeature"),"inspector removed");
		auto* displayGroup=dock.findChild<QGroupBox*>("ALiS.Workspace.Visualization.Group");
		auto* legend=dock.findChild<QCheckBox*>("ALiS.Display.ShowLegend");
		check(displayGroup&&displayGroup->title()=="Display"&&legend,"Display has a concise title and legend control");
        auto* threshold=dock.findChild<QDoubleSpinBox*>("ALiS.Workspace.Terrain.ClassificationThreshold");
        auto* resolution=dock.findChild<QDoubleSpinBox*>("ALiS.Workspace.Terrain.ClothResolution");
        auto* vegetation=dock.findChild<QComboBox*>("ALiS.Workspace.Terrain.VegetationDensity");
        auto* preset=dock.findChild<QComboBox*>("ALiS.Workspace.Terrain.Preset");
        check(threshold&&resolution&&vegetation&&preset,"ground controls present");
        dock.setBusy(true);check(!preset->isEnabled()&&!vegetation->isEnabled(),"parameters locked during processing");dock.setBusy(false);
        preset->setCurrentIndex(1);preset->setCurrentIndex(7);
        vegetation->setCurrentIndex(2);double first=resolution->value();vegetation->setCurrentIndex(0);vegetation->setCurrentIndex(2);
        check(resolution->value()==first&&threshold->value()==.5,"context changes are non-cumulative");
        vegetation->setCurrentIndex(1);check(resolution->value()==2,"neutral returns to same base");
        dock.loadProcessingPresetRequested(saved);check(dock.scaleRadii()==p.radii,"import exact multiscale radii");
        auto precise=p;precise.cellSize=.1234567;precise.dtmStep=.2345678;precise.base.classificationThreshold=.3456789;precise.minimumRadius=.1234567;
        dock.setProcessingPreset(precise);auto ui=dock.processingPreset();check(std::abs(ui.cellSize-precise.cellSize)<1e-12&&std::abs(ui.dtmStep-precise.dtmStep)<1e-12&&std::abs(ui.base.classificationThreshold-precise.base.classificationThreshold)<1e-12,"UI retains imported sub-millimetre precision");
        dock.loadProcessingPresetRequested(saved);
        check(dock.selectedFeatureIds().size()==2,"import selected features");
        int heartbeats=0; QTimer heartbeat; QObject::connect(&heartbeat,&QTimer::timeout,[&](){++heartbeats;controller.selectCloud(nullptr);}); heartbeat.start(5);
        unsigned before=cloud.getNumberOfScalarFields();dock.computeFeaturesRequested(p.features,p.radii);heartbeat.stop();
        check(heartbeats>0&&controller.selectedCloud()==&cloud,"feature computation pumps GUI while guarding selection reentrancy");
        check(cloud.getNumberOfScalarFields()==before+4,"automatic publication of every feature/radius");
        auto mapping=QJsonDocument::fromJson(cloud.getMetaData("ALiS.featureFields").toString().toUtf8()).object();check(mapping.size()==4,"persistent feature identity map");
        heartbeat.start(0);dock.computeFeaturesRequested(p.features,p.radii);heartbeat.stop();check(controller.selectedCloud()==&cloud,"geometry validation guards timer-driven selection reentrancy");check(cloud.getNumberOfScalarFields()==before+4,"recompute reuses owned fields without duplicates");
        check(QJsonDocument::fromJson(cloud.getMetaData("ALiS.featureGeometry.v1").toByteArray()).object().size()==4,"full geometry identities persisted per published field");
        auto* reuseStatus=dock.findChild<QLabel*>("ALiS.Workspace.Status");check(reuseStatus&&reuseStatus->text().contains("already exist"),"published scalar reuse does not recompute discarded cache");
        QTimer::singleShot(0,[&](){auto dialogs=dock.findChildren<QProgressDialog*>();for(auto* dialog:dialogs){dialog->cancel();QMetaObject::invokeMethod(dialog,"canceled",Qt::DirectConnection);}});
        dock.computeFeaturesRequested({"planarity"},{3.5});check(cloud.getNumberOfScalarFields()==before+4,"canceled computation never publishes partial scalar fields");
        check(cloud.reserveTheRGBTable(),"RGB allocation");for(unsigned i=0;i<cloud.size();++i)cloud.addColor(ccColor::Rgb(10,20,30));
        dock.displayRefreshRequested();
        auto* inputs=dock.findChild<QListWidget*>("ALiS.Workspace.Models.Bootstrap.FeatureList");
        bool hasRed=false,hasReturn=false,classUnchecked=false;
        if(inputs)for(int i=0;i<inputs->count();++i){auto* item=inputs->item(i);auto key=item->data(Qt::UserRole).toString();hasRed|=key=="rgb:red";hasReturn|=key==scalarInputKey("Return Number");classUnchecked|=key==scalarInputKey("Classification")&&item->checkState()==Qt::Unchecked;}
        check(hasRed&&hasReturn&&classUnchecked,"clustering exposes RGB and existing SF; prior classes are opt-in");
        CloudAttributeInput input;check(resolveCloudAttribute(cloud,scalarInputKey("Return Number"),input,error)&&input.value(cloud,0)==1,"exact SF values resolve without geometry");
        check(resolveCloudAttribute(cloud,"rgb:green",input,error)&&input.value(cloud,0)==20,"exact RGB channel resolves without geometry");
        auto* display=dock.findChild<QComboBox*>("ALiS.Workspace.Visualization.Mode");check(display&&display->findData(QString("sf:%1").arg(mapping.begin().value().toString()))>=0,"published features in Display");
		legend->setChecked(true);check(cloud.sfColorScaleShown(),"Display legend control shows CloudCompare scale");
		legend->setChecked(false);check(!cloud.sfColorScaleShown(),"Display legend control hides CloudCompare scale");
		auto* profileText=dock.findChild<QLabel*>("ALiS.Workspace.CloudInfo.Text");check(profileText,"cloud profile text present");
		const QString cachedText=profileText->text();
		controller.selectCloud(nullptr);
		auto* original=cloud.getScalarField(cloud.getScalarFieldIndexByName("qAL_ASPRS_Original"));check(original,"session original class field present");
		original->setValue(0,7.f);
		controller.selectCloud(&cloud);check(profileText->text()==cachedText,"reselection reuses cached cloud statistics");
		const auto fieldsBeforeAnalysis=cloud.getNumberOfScalarFields();dock.cloudProfileRequested();check(profileText->text()!=cachedText&&profileText->text().contains("7 Low point (noise)"),"explicit refresh rescans changed classes");check(cloud.getNumberOfScalarFields()==fieldsBeforeAnalysis,"Analyse / refresh does not compute or append scalar fields");
		original->setValue(0,2.f);dock.cloudProfileRequested();
		int prediction=cloud.addScalarField(field::AsprsPrediction),confidence=cloud.addScalarField(field::AsprsConfidence);
		check(prediction>=0&&confidence>=0,"prediction fixture fields");
		for(unsigned i=0;i<cloud.size();++i){cloud.getScalarField(prediction)->setValue(i,2.f);cloud.getScalarField(confidence)->setValue(i,i%2?.8f:.4f);}
		dock.predictionConfidenceFilterRequested(true,.5);const auto& filtered=cloud.getTheVisibilityArray();quint64 visible=0;for(unsigned char value:filtered)if(value==CCCoreLib::POINT_VISIBLE)++visible;
		check(filtered.size()==cloud.size()&&visible==cloud.size()/2,"downstream confidence threshold filters view without prediction");
		dock.predictionConfidenceFilterRequested(false,0.);check(cloud.getTheVisibilityArray().empty(),"confidence filter can be disabled without predicting again");
    }
    cloud.removeMetaData("ALiS.metricUnitsConfirmed");
	std::cerr<<"[processing-tests] persistence"<<std::endl;
    {WorkspaceDock remembered;WorkspaceController controller(nullptr,&remembered);controller.selectCloud(&cloud);auto* metric=remembered.findChild<QCheckBox*>("ALiS.Workspace.Session.MetricUnitsConfirmed");auto* units=remembered.findChild<QLabel*>("ALiS.Workspace.Session.Units");check(metric&&metric->isChecked()&&units&&units->text().contains("remembered"),"metric confirmation remembered by stable cloud identity");}
    cloud.setMetaData("ALiS.metricUnitsConfirmed",true);
    BinFilter bin;FileIOFilter::SaveParameters sp;sp.alwaysDisplaySaveDialog=false;
    QString binPath=temporary.filePath("features.bin");check(bin.saveToFile(&cloud,binPath,sp)==CC_FERR_NO_ERROR,"save published features to BIN");
    ccHObject root;FileIOFilter::LoadParameters lp;lp.alwaysDisplayLoadDialog=false;lp.shiftHandlingMode=ccGlobalShiftManager::NO_DIALOG_AUTO_SHIFT;
    check(bin.loadFile(binPath,root,lp)==CC_FERR_NO_ERROR,"reopen feature BIN");
    ccHObject::Container objects;root.filterChildren(objects,true,CC_TYPES::POINT_CLOUD);check(objects.size()==1,"one reopened cloud");
    auto* loaded=static_cast<ccPointCloud*>(objects.front());
    check(loaded->size()==cloud.size()&&loaded->getNumberOfScalarFields()==cloud.getNumberOfScalarFields(),"BIN preserves point and SF counts");
    for(unsigned f=0;f<cloud.getNumberOfScalarFields();++f)for(unsigned i=0;i<cloud.size();++i){double a=cloud.getScalarField(f)->getValue(i),b=loaded->getScalarField(f)->getValue(i);if(!(a==b||(std::isnan(a)&&std::isnan(b))))throw std::runtime_error("BIN scalar value mismatch");}
    {
		std::cerr<<"[processing-tests] reopened workspace and catalogs"<<std::endl;
        WorkspaceDock reopened;WorkspaceController controller(nullptr,&reopened);controller.selectCloud(loaded);auto* persistedMetric=reopened.findChild<QCheckBox*>("ALiS.Workspace.Session.MetricUnitsConfirmed");check(persistedMetric&&persistedMetric->isChecked(),"BIN preserves metric confirmation metadata");
        auto* mainTabs=reopened.findChild<QTabWidget*>("ALiS.Workspace.Tabs");auto* prepareTabs=reopened.findChild<QTabWidget*>("ALiS.Workspace.Prepare.Tabs");auto* annotationTabs=reopened.findChild<QTabWidget*>("ALiS.Workspace.Annotate.Tabs");
		auto* modelTabs=reopened.findChild<QTabWidget*>("ALiS.Workspace.Models.Tabs");
        check(mainTabs&&mainTabs->count()==5&&mainTabs->tabText(0)=="Session"&&mainTabs->tabText(1)=="Prepare"&&mainTabs->tabText(2)=="Annotate"&&mainTabs->tabText(3)=="Classification"&&mainTabs->tabText(4)=="History","five conceptual workspace areas with Classification");
		check(prepareTabs&&prepareTabs->count()==3&&prepareTabs->tabText(0)=="Pre-processing"&&prepareTabs->tabText(1)=="Terrain"&&prepareTabs->tabText(2)=="Features","Prepare contains only preparation workflows");
		check(modelTabs&&modelTabs->count()==3&&modelTabs->tabText(0)=="Vegetation / structures"&&modelTabs->currentIndex()==0,"separation is the first and default Classification panel");
		auto* separation=modelTabs->widget(0);
		check(separation->findChild<QComboBox*>("ALiS.Workspace.Terrain.Vegetation.Mode")
			&&separation->findChild<QPushButton*>("ALiS.Workspace.Terrain.Vegetation.RunModel")
			&&separation->findChild<QPushButton*>("ALiS.Workspace.Terrain.Vegetation.FilterScore")
			&&separation->findChild<QPushButton*>("ALiS.Workspace.Terrain.Vegetation.Extract")
			&&separation->findChild<QPushButton*>("ALiS.Workspace.Vegetation.RefineFeatures")
			&&separation->findChild<QPushButton*>("ALiS.Workspace.Features.RangeReview"),"all separation and interval controls share dedicated panel");
		check(!prepareTabs->widget(1)->findChild<QGroupBox*>("ALiS.Workspace.Terrain.Vegetation")
			&&!prepareTabs->widget(2)->findChild<QPushButton*>("ALiS.Workspace.Features.RangeReview")
			&&prepareTabs->widget(1)->findChild<QGroupBox*>("ALiS.Workspace.Presets"),"no duplicate controls; terrain recipes stay in Terrain");
		check(reopened.findChild<QPushButton*>("ALiS.Workspace.Preprocessing.SOR")
			&& reopened.findChild<QPushButton*>("ALiS.Workspace.Preprocessing.Noise")
			&& reopened.findChild<QPushButton*>("ALiS.Workspace.Preprocessing.Subsample"),"native CloudCompare preprocessing launchers present");
		check(reopened.findChild<QCheckBox*>("ALiS.Workspace.Terrain.DtmFillEmpty")
			&& reopened.findChild<QDoubleSpinBox*>("ALiS.Workspace.Terrain.DtmMaxEdge")
			&& reopened.findChild<QPushButton*>("ALiS.Workspace.Terrain.OpenDem"),"DTM void fill and native DEM/DSM controls present");
		check(annotationTabs&&annotationTabs->count()==2&&annotationTabs->tabText(0)=="Studio"&&annotationTabs->tabText(1)=="Quick labels","Annotate groups studio and labels");
		check(modelTabs&&modelTabs->count()==3&&modelTabs->tabText(1)=="Supervised workflow"&&modelTabs->tabText(2)=="Automatic classes / exploration","supervised and semantic/exploration workflows retained after separation panel");
		check(reopened.findChild<QPushButton*>("ALiS.Workspace.Models.Bootstrap.ShowClasses")&&reopened.findChild<QPushButton*>("ALiS.Workspace.Models.Bootstrap.ShowClusters"),"separate class-result and exploration-cluster display commands");
		check(!reopened.findChild<QComboBox*>("ALiS.Workspace.Models.Unsupervised.Mode"),"deferred pre-trained selector removed");
		reopened.showPrepareFeatures();check(mainTabs->currentIndex()==1&&prepareTabs->currentIndex()==2,"Features workflow navigation");
        reopened.showAnnotationWorkspace();check(mainTabs->currentIndex()==2&&annotationTabs->currentIndex()==0,"Annotator workflow navigation");
        check(reopened.findChild<QLabel*>("ALiS.Workspace.Models.Tutorial.Text")!=nullptr,"Models tutorial present");
		check(reopened.findChild<QGroupBox*>("ALiS.Workspace.Models.WorkflowStatus")!=nullptr,"guided Models workflow present");
		check(reopened.findChild<QPushButton*>("ALiS.Workspace.Models.ViewResults")!=nullptr,"model report action present");
		check(reopened.findChild<QPushButton*>("ALiS.Workspace.Models.SelectClassificationCloud")!=nullptr,"explicit classification target action present");
		check(reopened.findChild<QPushButton*>("ALiS.Workspace.Models.PrepareBlocks")!=nullptr,"model preparation entry point present");
        QTimer::singleShot(20,[&](){auto* modal=qobject_cast<QDialog*>(QApplication::activeModalWidget());check(modal&&modal->windowTitle().contains("Prepare data for this model"),"preparation dialog opens");if(modal){check(modal->findChildren<QComboBox*>().size()>=1,"CC / disk source selector present");const QString folder=qEnvironmentVariable("QAL_TEST_SCREENSHOTS");if(!folder.isEmpty()){QDir().mkpath(folder);check(modal->grab().save(QDir(folder).filePath("model_preparation.png")),"preparation dialog screenshot");}modal->reject();}});
        reopened.prepareModelDataRequested("python","qal_ml_worker.py",QString());
        auto* list=reopened.findChild<QListWidget*>("ALiS.Workspace.Models.FeatureList");check(list&&list->count()==4,"new controller reuses persisted SF schema without cache");
		auto* rfProfile=reopened.findChild<QComboBox*>("ALiS.Workspace.Models.Card.random_forest.Profile");
		auto* rfDepth=reopened.findChild<QSpinBox*>("ALiS.Workspace.Models.Card.random_forest.MaxDepth");
		auto* rfImpute=reopened.findChild<QCheckBox*>("ALiS.Workspace.Models.Card.random_forest.ImputeMissing");
		auto* confidenceFilter=reopened.findChild<QCheckBox*>("ALiS.Workspace.Models.ConfidenceViewFilter");
		auto* confidenceThreshold=reopened.findChild<QDoubleSpinBox*>("ALiS.Workspace.Models.ConfidenceThreshold");
		check(rfProfile&&rfProfile->count()==5&&rfProfile->itemText(0).contains("Ultra low")&&rfProfile->itemText(4)=="Ultra high"&&rfDepth&&rfImpute&&rfImpute->isChecked(),"five classifier tuning levels, advanced RF controls and robust missing-value handling present");
		check(confidenceFilter&&confidenceThreshold&&confidenceThreshold->value()==0.0,"prediction is unthresholded by default with downstream confidence filter");
		auto* pointnetEnabled = reopened.findChild<QCheckBox*>("ALiS.Workspace.Models.Card.pointnet.Enabled");
		auto* pointnetRadius = reopened.findChild<QDoubleSpinBox*>("ALiS.Workspace.Models.PointNet.Radius");
		auto* pointnetNeighbors = reopened.findChild<QSpinBox*>("ALiS.Workspace.Models.PointNet.Neighbors");
		check(pointnetEnabled && pointnetRadius && pointnetNeighbors && pointnetRadius->value()==0.5 && pointnetNeighbors->value()==64,"PointNet raw-XYZ card and patch controls present");
		pointnetEnabled->setChecked(true);
		const auto pointnetSpec = reopened.selectedModelSpecifications().last().split('|');
		check(pointnetSpec.size()==15 && pointnetSpec[0]=="pointnet" && pointnetSpec[2]=="30" && pointnetSpec[3]=="128" && pointnetSpec[12]=="0", "PointNet uses epochs, bounded patch batches and no feature imputation");
		pointnetEnabled->setChecked(false);
		check(reopened.findChild<QPushButton*>("ALiS.Workspace.Models.ComparePredictions")&&reopened.findChild<QPushButton*>("ALiS.Workspace.Models.ViewPredictionStatistics"),"target-cloud model comparison and prediction statistics actions present");
		reopened.trainModelRequested({},"","","","",{"random_forest|cpu|100|32|0.001|0|1|sqrt|balanced_subsample|gini|0.9|0.9|1"},20,.2,42,"internal_spatial");
        auto* status=reopened.findChild<QLabel*>("ALiS.Workspace.Status");check(status&&status->text().contains("Manual/Trusted"),"Train signal reaches validation");
        reopened.predictModelRequested({},"","",temporary.filePath("missing.joblib"),"",1000);check(status->text().contains("does not exist"),"Predict signal reaches validation");
        QStringList keys;for(int i=0;i<list->count();++i)keys<<list->item(i)->data(Qt::UserRole).toString();
        QString repository=temporary.filePath("repository");reopened.exportModelDatasetRequested(keys,repository);
        auto datasets=QDir(repository+"/datasets").entryList(QDir::Dirs|QDir::NoDotAndDotDot);check(datasets.size()==1,"export dataset from reopened SF without cache");
        QDir dataset(repository+"/datasets/"+datasets.front());QFile matrix(dataset.filePath("features.f32"));check(matrix.open(QIODevice::ReadOnly)&&matrix.size()==qint64(loaded->size())*keys.size()*4,"full aligned exported feature matrix");
        const auto bytes=matrix.readAll();auto mapping=QJsonDocument::fromJson(loaded->getMetaData("ALiS.featureFields").toString().toUtf8()).object();
        for(int k=0;k<keys.size();++k){auto* sf=loaded->getScalarField(loaded->getScalarFieldIndexByName(mapping[keys[k]].toString().toUtf8().constData()));for(unsigned i=0;i<loaded->size();++i){float value;std::memcpy(&value,bytes.constData()+4*(i*keys.size()+k),4);double expected=sf->getValue(i);if(!(value==expected||(std::isnan(value)&&std::isnan(expected))))throw std::runtime_error("Exported saved SF value mismatch");}}
        QFile manifest(dataset.filePath("manifest.json"));check(manifest.open(QIODevice::ReadOnly),"reopened export manifest");auto data=QJsonDocument::fromJson(manifest.readAll()).object();check(data["source"].toObject()["cloud_profile"].toObject()["points"].toInt()==225,"cloud info accompanies ML dataset");
		QString modelDir=repository+"/models/random_forest/test";check(QDir().mkpath(modelDir),"catalog model folder");QFile modelFile(modelDir+"/model.joblib");check(modelFile.open(QIODevice::WriteOnly),"catalog model file");modelFile.write("fixture");modelFile.close();
		QJsonObject modelManifest{{"schema","qal-model-entry/1.0"},{"artifact_id","fixture-model"},{"classifier_id","random_forest"},{"model",QDir::toNativeSeparators(modelDir+"/model.joblib")},{"target_domain","asprs_working"},{"feature_names",QJsonArray::fromStringList(keys)},{"balanced_accuracy",.91},{"validation_strategy","external_cloud"},{"training_profile",data["source"].toObject()["cloud_profile"]}};
		QFile modelManifestFile(modelDir+"/manifest.json");check(modelManifestFile.open(QIODevice::WriteOnly),"catalog manifest file");modelManifestFile.write(QJsonDocument(modelManifest).toJson());modelManifestFile.close();
		auto catalog=ModelCatalog::refresh(repository,data["source"].toObject()["cloud_profile"].toObject(),keys);check(catalog.modelCount==1&&catalog.datasetCount==1&&catalog.recommendations.front().compatible&&catalog.recommendations.front().status=="Ready","intelligent catalog indexes and ranks compatible model");
		reopened.setModelRepositoryPath(repository);auto* catalogTree=reopened.findChild<QTreeWidget*>("ALiS.Workspace.Models.SmartCatalog");check(catalogTree!=nullptr,"smart catalog visible in Models");reopened.refreshModelCatalog();check(catalogTree->topLevelItemCount()==1,"smart catalog recommendation rendered");check(reopened.selectedCatalogModelPaths().size()==1,"compatible catalog selection available for target-cloud comparison");
		check(!reopened.findChild<QTreeWidget*>("ALiS.Workspace.Models.Pretrained.Catalog"),"pretrained library removed from current release");
		check(ModelCatalog::pretrainedModels(repository).isEmpty(),"no shipped pretrained model catalog");
		QString rgbRepository=temporary.filePath("rgb_repository");reopened.exportModelDatasetRequested({"rgb:red",scalarInputKey("Return Number")},rgbRepository);
		auto rgbDatasets=QDir(rgbRepository+"/datasets").entryList(QDir::Dirs|QDir::NoDotAndDotDot);check(rgbDatasets.size()==1,"export existing RGB and SF only");
		QFile rgbMatrix(rgbRepository+"/datasets/"+rgbDatasets.front()+"/features.f32");check(rgbMatrix.open(QIODevice::ReadOnly)&&rgbMatrix.size()==qint64(loaded->size())*8,"RGB and SF aligned export size");
		auto rgbBytes=rgbMatrix.readAll();for(unsigned i=0;i<loaded->size();++i){float values[2];std::memcpy(values,rgbBytes.constData()+i*8,8);check(values[0]==10&&values[1]==1,"RGB/SF exported without geometry calculation");}
		std::cerr<<"[processing-tests] catalogs complete"<<std::endl;
		QString xyzRepository=temporary.filePath("xyz_repository"); reopened.exportModelDatasetRequested({"xyz:x","xyz:y","xyz:z"},xyzRepository);
		auto xyzDatasets=QDir(xyzRepository+"/datasets").entryList(QDir::Dirs|QDir::NoDotAndDotDot);
		check(xyzDatasets.size()==1,"PointNet XYZ-only dataset exports without feature computation");
		QFile xyzMatrix(xyzRepository+"/datasets/"+xyzDatasets.front()+"/features.f32");
		check(xyzMatrix.open(QIODevice::ReadOnly) && xyzMatrix.size()==qint64(loaded->size())*12,"PointNet XYZ export preserves all rows");
		auto xyzBytes=xyzMatrix.readAll();
		for(unsigned i=0;i<loaded->size();++i){float xyz[3];std::memcpy(xyz,xyzBytes.constData()+i*12,12);for(int d=0;d<3;++d)if(xyz[d]!=loaded->getPoint(i)->u[d])throw std::runtime_error("XYZ export mismatch");}
		const QString screenshots=qEnvironmentVariable("QAL_TEST_SCREENSHOTS");
		if(!screenshots.isEmpty()){QDir().mkpath(screenshots);reopened.resize(700,1100);reopened.show();auto save=[&](const QString& name){QApplication::processEvents();check(reopened.grab().save(QDir(screenshots).filePath(name)),"save UI screenshot");};mainTabs->setCurrentIndex(0);save("session.png");mainTabs->setCurrentIndex(1);prepareTabs->setCurrentIndex(0);save("prepare_preprocessing.png");prepareTabs->setCurrentIndex(1);save("prepare_terrain.png");prepareTabs->setCurrentIndex(2);save("prepare_features.png");mainTabs->setCurrentIndex(2);annotationTabs->setCurrentIndex(0);save("annotate_studio.png");mainTabs->setCurrentIndex(3);save("models.png");modelTabs->setCurrentIndex(2);reopened.resize(480,900);save("automatic_classes_narrow.png");}
    }
    {
        std::cerr<<"[processing-tests] selection fixture"<<std::endl;ccPointCloud selectedCloud;check(selectedCloud.reserve(6),"selection fixture reserve");for(unsigned i=0;i<6;++i)selectedCloud.addPoint(CCVector3(float(i),0,0));int h=selectedCloud.addScalarField("Test HAG");for(unsigned i=0;i<6;++i)selectedCloud.getScalarField(h)->setValue(i,float(i));
        WorkspaceDock dock;WorkspaceController controller(nullptr,&dock);controller.selectCloud(&selectedCloud);std::cerr<<"[processing-tests] selection metric"<<std::endl;dock.metricUnitsConfirmationChanged(true);QString error;auto* session=controller.session();std::cerr<<"[processing-tests] selection apply"<<std::endl;
        QJsonObject rule;check(parsePointSelectionRule("Test HAG","range","1;3",rule,error),"selection parse");check(controller.applyPointSelection(QJsonArray{rule},true,error),"apply frozen working selection");check(session->hasWorkingSelection()&&!session->inWorkingSelection(0)&&session->inWorkingSelection(1)&&!session->inWorkingSelection(4),"working selection alignment");
        const auto fieldCount=selectedCloud.getNumberOfScalarFields();dock.visualizationRequested("rgb");check(selectedCloud.getTheVisibilityArray()[0]==CCCoreLib::POINT_HIDDEN&&selectedCloud.getTheVisibilityArray()[1]==CCCoreLib::POINT_VISIBLE,"RGB switching preserves point filters");
        check(session->applyManualAsprs({0,1,2,3,4,5},6,error),"scoped manual class edit");auto* working=selectedCloud.getScalarField(selectedCloud.getScalarFieldIndexByName(field::WorkingAsprs));check(working->getValue(1)==6&&working->getValue(3)==6&&working->getValue(0)!=6&&working->getValue(4)!=6,"manual edits preserve all outside points");
        check(parsePointSelectionRule("Test HAG","=","5",rule,error)&&controller.applyPointSelection(QJsonArray{rule},true,error),"replace filter against original visibility, not previous filter");check(session->undo(error)&&working->getValue(1)!=6,"Undo restores original transaction even outside current selection");
        check(selectedCloud.getNumberOfScalarFields()==fieldCount,"view and manual working selection create no geometry or SF copies");controller.clearPointSelection();check(!session->hasWorkingSelection()&&selectedCloud.getTheVisibilityArray().empty(),"reset restores original visibility and full processing scope");
        check(session->setGroundPreview({true,true,false,false,false,false},error)&&session->applyGroundPreview(error),"applied Ground fixture");
        std::vector<unsigned char> mask{1,0,1,0,0,0};check(session->setWorkingSelection(mask,error),"frozen prediction scope");
        check(session->setAsprsPredictions(std::vector<std::int16_t>(6,6),std::vector<float>(6,1),QJsonObject{{"ground_locked",true}},0,error),"automatic prediction with locked Ground");
        check(session->applyAsprsPredictions(.5,error)&&working->getValue(0)==2&&working->getValue(1)==2&&working->getValue(2)==6&&working->getValue(3)!=6,"Apply predictions retains exact Ground and all outside working selection");
        session->clearWorkingSelection();check(session->applyManualAsprs({1},1,error),"edit Ground revision");check(!session->applyAsprsPredictions(.5,error)&&error.contains("Ground changed"),"stale automatic proposals refuse Apply after Ground change");
        for(const auto& key:QStringList{"planarity@2","planarity@4","sphericity@2","sphericity@4","normal_z_absolute@2"}){int index=selectedCloud.addScalarField(QString("ALiS %1 m [cleaning fixture]").arg(key).toUtf8());selectedCloud.getScalarField(index)->fill(key.startsWith("sphericity")?.3f:.1f);}
        for(const char* name:{"Return Number","Number of Returns"}){const int index=selectedCloud.addScalarField(name);selectedCloud.getScalarField(index)->fill(1);}
        std::cerr<<"[processing-tests] building cleaning preview"<<std::endl;const auto trustedBefore=session->trustedTrainingCount();check(controller.previewBuildingCleaning(false,true,error),qPrintable("cleaning preview: "+error));std::cerr<<"[processing-tests] building cleaning apply"<<std::endl;check(working->getValue(2)==6,"Cleaning preview leaves Working unchanged");check(controller.applyBuildingCleaning(error),qPrintable("cleaning apply: "+error));check(working->getValue(2)==1&&working->getValue(0)==2&&session->trustedTrainingCount()==trustedBefore,"Cleaning removes canopy from building, preserves Ground and creates no Trusted labels");check(session->undo(error)&&working->getValue(2)==6,"Building cleaning Apply is undoable");std::cerr<<"[processing-tests] building cleaning complete"<<std::endl;
        dock.computeFeaturesRequested({"neighbor_count"},{2});const auto fullMap=selectedCloud.getMetaData("ALiS.featureFields").toByteArray();const auto fullName=QJsonDocument::fromJson(fullMap).object().value("neighbor_count@2").toString();check(!fullName.isEmpty(),"full feature map fixture");auto* fullField=selectedCloud.getScalarField(selectedCloud.getScalarFieldIndexByName(fullName.toUtf8()));const auto fullValue=fullField->getValue(2);const auto fieldsBeforePartial=selectedCloud.getNumberOfScalarFields();check(session->setWorkingSelection({0,0,1,0,0,0},error),"partial query fixture");dock.computeFeaturesRequested({"neighbor_count"},{2});check(selectedCloud.getNumberOfScalarFields()==fieldsBeforePartial+1&&selectedCloud.getMetaData("ALiS.featureFields").toByteArray()==fullMap&&fullField->getValue(2)==fullValue,"scoped features never overwrite full fields or identity map");auto* partial=selectedCloud.getScalarField(selectedCloud.getNumberOfScalarFields()-1);check(std::isfinite(partial->getValue(2))&&!std::isfinite(partial->getValue(0))&&QString::fromUtf8(partial->getName()).contains("[selection]"),"partial feature values are NaN outside selection, retain full neighbour support");session->clearWorkingSelection();
        const QString shots=qEnvironmentVariable("QAL_TEST_SCREENSHOTS");if(!shots.isEmpty()){dock.resize(480,900);dock.show();QApplication::processEvents();check(dock.grab().save(QDir(shots).filePath("selection_controls.png")),"render selection control");QTimer::singleShot(0,[&](){auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!dialog)return;dialog->resize(540,650);QApplication::processEvents();check(dialog->grab().save(QDir(shots).filePath("building_cleaning_dialog.png")),"render building cleaning control");dialog->reject();});dock.buildingCleaningRequested();}
    }
    {
        ccPointCloud source;check(source.reserve(50),"surface fixture reserve");for(int x=0;x<5;++x)for(int y=0;y<5;++y){source.addPoint(CCVector3(float(x),float(y),0));source.addPoint(CCVector3(float(x),float(y),3));}
        TerrainEngine engine;TerrainParameters p;p.gridStep=1;std::vector<bool> mask(source.size(),true);auto dtm=engine.run(source,mask,p);check(dtm.succeeded(),"minimum surface fixture");p.surfaceMaximum=true;std::vector<bool> building(source.size(),false);for(unsigned i=0;i<source.size();++i)building[i]=i%2&&source.getPoint(i)->x>=2;TerrainContext context;context.surfaceBuildingMask=&building;auto dfm=engine.run(source,mask,p,context);check(dfm.succeeded()&&dfm.heightAboveGround.empty()&&dfm.dtmCloud->getName().contains("DFM"),"DFM produces separate hybrid surface without HAG");check(dtm.grid.bilinearHeightLocal(2,2)==0&&dfm.grid.bilinearHeightLocal(2,2)==3&&dfm.grid.bilinearHeightLocal(0,2)==0,"DFM MAX Building takes precedence; other cells retain MIN Ground not MAX Ground");check(dfm.dtmCloud->getScalarFieldIndexByName("qAL DFM source (1 Ground, 2 Building, 3 interpolated)")>=0,"DFM source quality retained");check(!engine.run(source,mask,p).succeeded(),"DFM refuses missing class mask rather than using maximum of all points");
        p.dfmMinimumMerge=true;auto staged=engine.run(source,mask,p,context);check(staged.succeeded()&&staged.grid.heightsLocal[12]==0&&staged.provenance.effectiveParameters.value("groundWinsOverlap").toDouble()==15,"Staged merged MIN chooses Ground in all 15 overlap cells");p.requireConflictReview=true;check(!engine.run(source,mask,p,context).succeeded(),"Required overlap map cannot be silently skipped");
        context.conflictReview=[&](DfmConflictGrid& review){check(review.conflicts==15,"Review occurs after no-fill stages with exact overlap count");review.addRegion({2,0,2,4,2});return true;};auto reviewed=engine.run(source,mask,p,context);check(reviewed.succeeded()&&reviewed.grid.heightsLocal[12]==3&&reviewed.grid.heightsLocal[13]==0&&reviewed.provenance.effectiveParameters.value("overlapReview").toObject().value("regions").toArray().size()==1,"Rectangle Building preference changes only selected conflicts and persists");context.conflictReview=[](DfmConflictGrid&){return false;};auto canceled=engine.run(source,mask,p,context);check(!canceled.succeeded()&&!canceled.dtmCloud,"Cancel overlap review creates no definitive surface");
    }
    {
        ccPointCloud ring;check(ring.reserve(24),"interpolation ring reserve");for(int y=0;y<5;++y)for(int x=0;x<5;++x)if(x!=2||y!=2)ring.addPoint(CCVector3(float(x),float(y),float(10+.1*x+.2*y)));std::vector<bool> mask(ring.size(),true),building(ring.size(),false);building[0]=true;TerrainContext context;context.surfaceBuildingMask=&building;TerrainEngine engine;TerrainParameters p;p.surfaceMaximum=true;p.dfmMinimumMerge=true;p.gridStep=1;p.interpolateEmptyCells=true;p.dfmFill.radius=3;p.dfmFill.maximumLocalRange=2;p.dfmFill.maximumMeanDeviation=1;p.dfmFill.minimumSupport=8;
        for(auto method:{DfmFillMethod::LocalMean,DfmFillMethod::InverseDistance,DfmFillMethod::Delaunay,DfmFillMethod::Kriging}){p.dfmFill.method=method;p.maximumInterpolationEdgeLength=4;p.krigingAutoParameters=false;p.krigingRange=10;p.krigingSill=1;p.krigingNugget=0;auto result=engine.run(ring,mask,p,context);check(result.succeeded(),qPrintable("native interpolation: "+result.message));check(result.statistics.interpolatedCellCount==1&&std::abs(result.grid.heightsLocal[12]-10.6)<.15,"Selected method fills supported centre void with local consistency");for(unsigned i=0;i<ring.size();++i){auto* point=ring.getPoint(i);const auto index=unsigned(point->y)*5+unsigned(point->x);check(result.grid.heightsLocal[index]==double(point->z),"Observed elevations remain bit-exact through all interpolation methods");}}
    }
    std::cout<<"Processing tests passed: "<<checks<<" checks\n";
}
}
int main(int argc,char** argv){
    installAlisTestCrashTrace();
    QApplication app(argc,argv);QFontDatabase::addApplicationFont("C:/Windows/Fonts/segoeui.ttf");app.setFont(QFont("Segoe UI",9));QStandardPaths::setTestModeEnabled(true);app.setOrganizationName("ALiSTests");app.setApplicationName("ProcessingTests");
    try{
        const auto arg=[&](int i){return QString::fromLocal8Bit(argv[i]);};
        if(argc==2&&arg(1)=="--semantic-dialog-regression")return semanticDialogRegression();
        if(argc==2&&arg(1)=="--spatial-blocks-regression")return spatialDialogRegression();
        if(argc==5&&arg(1)=="--real-spatial-feature-regression")return realSpatialFeatureRegression(arg(2),arg(3),arg(4));
        if(argc==8&&arg(1)=="--vegetation-model-regression")return vegetationModelRegression(arg(2),arg(3),arg(4),arg(5),arg(6),arg(7));
        if(argc==5&&arg(1)=="--vegetation-regression")return vegetationRegression(arg(2),arg(3),arg(4));
        if(argc==5&&arg(1)=="--feature-regression")return featureRegression(arg(2),arg(3),arg(4));
        if(argc==4&&arg(1)=="--benchmark")return benchmarkGround(arg(2),arg(3));
        tests();return 0;
    }catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<std::endl;return 1;}
}
