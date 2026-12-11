// SPDX-License-Identifier: GPL-2.0-or-later
#include "PagedFeatureAttributes.h"
#include "FailureArtifacts.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <iostream>
using namespace alis;
static int checks=0;
static void check(bool b,const char* why){++checks;checkpointCheck(b,why);}
template<class F> void refuses(F f){bool caught=false;try{f();}catch(const std::exception&){caught=true;}check(caught,"Unsafe paged operation accepted");}
static void save(const QString& path,const QJsonObject& o){QSaveFile f(path);check(f.open(QIODevice::WriteOnly),"fixture open");f.write(QJsonDocument(o).toJson());check(f.commit(),"fixture commit");}
int main(int argc,char** argv){QCoreApplication app(argc,argv);try{
    if(argc==3&&QString::fromLocal8Bit(argv[1])=="--audit-real"){
        PagedFeatureAttributes store(QString::fromLocal8Bit(argv[2]));quint64 rows=0;double sum=0;
        for(const auto& b:store.blocks())store.streamBlock(b,{store.keys().front()},2*1024*1024,[&](const PagedFeatureAttributes::Page& p){rows+=p.ids.size();for(float v:p.values)if(std::isfinite(v))sum+=v;});
        check(rows==store.pointCount(),"Real paged coverage count");std::cout<<"PAGED_REAL_PASS rows="<<rows<<" fields="<<store.keys().size()<<" page_budget=2097152 sum="<<sum<<std::endl;return 0;
    }
    QTemporaryDir dir;QString retained,removed;
    refuses([&](){QTemporaryDir d(dir.path()+"/failure_XXXXXX");retained=d.path();RetainFailedScratch guard(d,QJsonObject{{"stage","test"}});throw std::runtime_error("intentional failure");});
    check(QFileInfo::exists(QDir(retained).filePath("FAILURE_CONTEXT.json")),"Failure context survives scratch unwinding");
    {QTemporaryDir d(dir.path()+"/success_XXXXXX");removed=d.path();RetainFailedScratch guard(d,{});}check(!QFileInfo::exists(removed),"Successful scratch still cleaned normally");
    const QStringList keys{"planarity@0.25","planarity@1","roughness@1"};const QString id="source-job",geometry="ordered-xyz";
    const QString payload=dir.filePath("B0001.alsf");const quint32 n=100003;FeatureCheckpointWriter w(payload,checkpointMetadata(id,"B0001",keys),n,3);
    for(quint32 i=0;i<n;++i){const float v[]={float(i),i%7?float(i)*2:std::numeric_limits<float>::quiet_NaN(),float(i)*3};w.append(i==n-1?755437173:i,reinterpret_cast<const char*>(v));}w.finish();
    QFile file(payload);check(file.open(QIODevice::ReadOnly),"fixture hash");QCryptographicHash h(QCryptographicHash::Sha256);h.addData(&file);file.close();const auto hash=QString::fromLatin1(h.result().toHex());
    const QJsonObject entry{{"id","B0001"},{"status","Completed"},{"core_points",int(n)},{"file",payload}};
    const QJsonObject progress{{"blocks",QJsonObject{{"B0001",QJsonObject{{"sha256",hash}}}}}};
    QJsonObject manifest{{"schema","alis-spatial-blocks-2"},{"source_points",755437174},{"identity",id},
        {"config",QJsonObject{{"coordinate_sha256",geometry},{"features",QJsonArray::fromStringList(keys)}}},
        {"blocks",QJsonArray{entry}},{"progress",progress}};
    save(dir.filePath("blocks.json"),manifest);PagedFeatureAttributes store(dir.path());check(store.keys()==keys&&store.coveredRows()==n,"Full catalog without full source allocation");store.requireSource(755437174,geometry);refuses([&](){store.requireSource(755437174,"changed");});
    quint64 seen=0;int pages=0,maxRows=0;store.streamBlock(store.blocks().front(),{keys[2],keys[0]},262144,[&](const PagedFeatureAttributes::Page& page){++pages;maxRows=std::max(maxRows,page.ids.size());check(page.columns==2,"Selected columns only");for(int i=0;i<page.ids.size();++i){check(page.values[i*2]==float(seen)*3&&page.values[i*2+1]==float(seen),"Exact paged field projection/order");++seen;}});
    check(seen==n&&pages>1&&maxRows<10000,"Bounded pages, not N x K matrix");
    refuses([&](){store.streamBlock(store.blocks().front(),{"absent"},262144,{});});refuses([&](){store.streamBlock(store.blocks().front(),{keys[0],keys[0]},262144,{});});refuses([&](){store.streamBlock(store.blocks().front(),keys,1,{});});
    refuses([&](){store.streamBlock(store.blocks().front(),keys,262144,{},[](){throw std::runtime_error("cancel");});});
    auto corrupt=store.blocks().front();corrupt.sha256=QString(64,'0');refuses([&](){store.streamBlock(corrupt,{keys[1]},262144,{});});
    QFile change(payload);check(change.open(QIODevice::ReadWrite)&&change.resize(change.size()-1),"truncate fixture");change.close();refuses([&](){store.streamBlock(store.blocks().front(),keys,262144,{});});
    std::cout<<"PAGED_ATTRIBUTES_PASS checks="<<checks<<" virtual_source_points=755437174 page_budget=262144"<<std::endl;return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}}
