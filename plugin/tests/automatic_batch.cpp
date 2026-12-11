// SPDX-License-Identifier: GPL-2.0-or-later
// Batch adapter for the SAME native semantic/cleaning/terrain engines as ALiS UI.
// It consumes verified stored scalars, never computes new features or reference labels.
#include "SemanticGeometry.h"
#include "BuildingCleaning.h"
#include "TerrainEngine.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QSaveFile>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <iostream>
#include <cstring>
using namespace alis;
static void check(bool ok,const QString& error){if(!ok)throw std::runtime_error(error.toStdString());}
static QJsonObject readJson(const QString& path){QFile f(path);check(f.open(QIODevice::ReadOnly),"Read "+path);QJsonParseError e;auto doc=QJsonDocument::fromJson(f.readAll(),&e);check(e.error==QJsonParseError::NoError&&doc.isObject(),"JSON "+path);return doc.object();}
static void writeBytes(const QString& path,const char* data,qint64 bytes){check(!QFileInfo::exists(path),"No overwrite "+path);QSaveFile f(path);check(f.open(QIODevice::WriteOnly),"Write "+path);check(f.write(data,bytes)==bytes&&f.commit(),"Commit "+path);}
static void writeJson(const QString& path,const QJsonObject& value){auto data=QJsonDocument(value).toJson();writeBytes(path,data.constData(),data.size());}
int main(int argc,char** argv){std::cout<<std::unitbuf<<"ALIS_BATCH_START"<<std::endl;QCoreApplication app(argc,argv);std::cout<<"ALIS_QT_READY"<<std::endl;try{
    auto args=app.arguments();check(args.size()==4,"Usage: ALiS_automatic_batch input.json output-dir semantic|clean-dfm");
    const auto input=readJson(args[1]);QDir base(QFileInfo(args[1]).absolutePath()),out(args[2]);check(QDir().mkpath(out.path()),"Output folder");
    const auto n64=quint64(input.value("point_count").toDouble());check(n64>0&&n64<=std::numeric_limits<unsigned>::max(),"Point count");const unsigned n=unsigned(n64);
    std::cout<<"ALIS_LOADING "<<n<<" points"<<std::endl;ccPointCloud cloud("ALiS full working cloud stored attributes");check(cloud.reserve(n),"Point allocation");auto origin=input.value("origin").toArray();check(origin.size()==3,"Origin");
    cloud.setGlobalShift(CCVector3d(-origin[0].toDouble(),-origin[1].toDouble(),-origin[2].toDouble()));cloud.setGlobalScale(1.);
    QFile xyz(base.filePath(input.value("xyz").toString()));check(xyz.open(QIODevice::ReadOnly)&&xyz.size()==qint64(n)*12,"XYZ shape");
    while(!xyz.atEnd()){auto bytes=xyz.read(65536*12);check(bytes.size()%12==0,"XYZ alignment");for(int offset=0;offset<bytes.size();offset+=12){float v[3];std::memcpy(v,bytes.constData()+offset,12);check(std::isfinite(v[0])&&std::isfinite(v[1])&&std::isfinite(v[2]),"Finite XYZ");cloud.addPoint(CCVector3(v[0],v[1],v[2]));}}
    check(cloud.size()==n,"XYZ population");
    for(auto item:input.value("fields").toArray()){auto field=item.toObject();const auto name=field.value("name").toString();check(cloud.getScalarFieldIndexByName(name.toUtf8())<0,"Duplicate field");int index=cloud.addScalarField(name.toUtf8());check(index>=0,"Scalar allocation");auto* sf=cloud.getScalarField(index);QFile f(base.filePath(field.value("file").toString()));check(f.open(QIODevice::ReadOnly)&&f.size()==qint64(n)*4,"Field shape "+name);unsigned row=0;while(!f.atEnd()){auto bytes=f.read(65536*4);check(bytes.size()%4==0,"Scalar alignment");for(int i=0;i<bytes.size();i+=4){float value;std::memcpy(&value,bytes.constData()+i,4);sf->setValue(row++,value);}}check(row==n,"Field rows");sf->computeMinAndMax();}
    int groundIndex=cloud.getScalarFieldIndexByName("qAL_GroundMask");check(groundIndex>=0,"Ground mask required");auto* mask=cloud.getScalarField(groundIndex);std::vector<bool> ground(n);for(unsigned i=0;i<n;++i)ground[i]=mask->getValue(i)==1;
    SemanticParameters parameters;auto setup=input.value("parameters").toObject();parameters.primaryRadius=setup.value("primary_radius").toDouble(1);parameters.secondaryRadius=setup.value("secondary_radius").toDouble(4);parameters.lowHeight=2;parameters.mediumHeight=5;
    QElapsedTimer clock;clock.start();qint64 last=0;auto tick=[&](){if(clock.elapsed()-last>2000){last=clock.elapsed();std::cout<<"ALIS_NATIVE_ACTIVE "<<last<<" ms"<<std::endl;}};
    if(args[3]=="semantic"){
        std::cout<<"Classifying all "<<n<<" points with native ALiS SemanticGeometry"<<std::endl;
        auto result=classifySemanticGeometry(cloud,ground,QSet<int>{1,2,3,4,5,6,128,129,130,131},tick,parameters);
        writeBytes(out.filePath("predictions.i16"),reinterpret_cast<const char*>(result.labels.data()),qint64(n)*2);
        writeBytes(out.filePath("confidence.f32"),reinterpret_cast<const char*>(result.scores.data()),qint64(n)*4);
        writeBytes(out.filePath("reasons.u8"),reinterpret_cast<const char*>(result.reasons.data()),n);
        auto provenance=result.provenance;provenance["point_count"]=double(n);provenance["elapsed_ms"]=double(clock.elapsed());provenance["adapter"]="Same ALiS C++ engine as CloudCompare UI, headless adapter; not a GUI verification";writeJson(out.filePath("native_result.json"),provenance);
    }else if(args[3]=="clean-dfm"){
        const auto labelPath=base.filePath(input.value("working_labels").toString());QFile f(labelPath);check(f.open(QIODevice::ReadOnly)&&f.size()==qint64(n)*2,"Working class payload");int index=cloud.addScalarField("qAL_ASPRS_Working");check(index>=0,"Working field");auto* working=cloud.getScalarField(index);unsigned row=0;
        while(!f.atEnd()){auto bytes=f.read(65536*2);for(int offset=0;offset<bytes.size();offset+=2){std::int16_t value;std::memcpy(&value,bytes.constData()+offset,2);working->setValue(row++,value);}}check(row==n,"Working rows");working->computeMinAndMax();
        auto cleaned=cleanBuildingClasses(cloud,ground,parameters,true,false,false,nullptr,tick);
        std::vector<std::int16_t> labels(n);for(unsigned i=0;i<n;++i)labels[i]=cleaned.proposals[i]>=0?cleaned.proposals[i]:std::int16_t(working->getValue(i));
        writeBytes(out.filePath("cleaned_classes.i16"),reinterpret_cast<const char*>(labels.data()),qint64(n)*2);writeBytes(out.filePath("cleaning_status.u8"),reinterpret_cast<const char*>(cleaned.status.data()),n);writeJson(out.filePath("cleaning_provenance.json"),cleaned.provenance);
        for(int variant=0;variant<2;++variant){QDir gridOut(out.filePath(variant?"DFM_cleaned":"DFM_raw"));check(QDir().mkpath(gridOut.path()),"DFM folder");std::vector<bool> building(n),combined=ground;for(unsigned i=0;i<n;++i){const int code=variant?labels[i]:int(working->getValue(i));building[i]=!ground[i]&&(code==6||code==128||code==129);combined[i]=combined[i]||building[i];}
            TerrainParameters tp;tp.gridStep=.5;tp.surfaceMaximum=true;tp.dfmMinimumMerge=true;tp.interpolateEmptyCells=true;tp.maximumInterpolationEdgeLength=30;tp.dfmFill.method=DfmFillMethod::Delaunay;tp.dfmFill.radius=2;tp.dfmFill.maximumLocalRange=2;tp.dfmFill.maximumMeanDeviation=.5;
            TerrainContext context;context.surfaceBuildingMask=&building;context.conflictReview=[&](DfmConflictGrid& grid){writeBytes(gridOut.filePath("ground_minimum.f64"),reinterpret_cast<const char*>(grid.ground->data()),qint64(grid.ground->size())*8);writeBytes(gridOut.filePath("building_minimum.f64"),reinterpret_cast<const char*>(grid.building->data()),qint64(grid.building->size())*8);auto map=grid.toJson();map["manual_review_performed"]=false;map["policy"]="Unmarked minimum-merge recipe only; no invented manual region choices";writeJson(gridOut.filePath("conflicts.json"),map);return true;};
            auto result=TerrainEngine().run(cloud,combined,tp,context);check(result.succeeded(),result.message);auto& grid=result.grid;
            writeBytes(gridOut.filePath("heights_local.f64"),reinterpret_cast<const char*>(grid.heightsLocal.data()),qint64(grid.heightsLocal.size())*8);writeBytes(gridOut.filePath("cell_states.u8"),reinterpret_cast<const char*>(grid.cellStates.data()),qint64(grid.cellStates.size()));
            auto summary=result.provenance.effectiveParameters;summary["width"]=int(grid.width);summary["height"]=int(grid.height);summary["step"]=grid.step;summary["minimum_center_x_local"]=grid.minimumCenterX;summary["minimum_center_y_local"]=grid.minimumCenterY;summary["origin"]=origin;summary["manual_conflict_review_performed"]=false;summary["valid_cells"]=double(result.statistics.dtmElevation.validCount);summary["nodata_cells"]=double(result.statistics.nodataCellCount);summary["algorithm"]=result.provenance.algorithmId;writeJson(gridOut.filePath("grid.json"),summary);
        }
    }else check(false,"Unsupported action");
    std::cout<<"ALIS_BATCH_COMPLETE "<<n<<" points "<<clock.elapsed()<<" ms"<<std::endl;return 0;
}catch(const std::exception& e){std::cerr<<"ALIS_BATCH_ERROR "<<e.what()<<std::endl;return 2;}}
