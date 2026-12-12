// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "FeatureCheckpoint.h"
#include <QFileInfo>
#include <QDir>
#include <QSet>
#include <QVector>
#include <algorithm>

namespace alis {
// Durable attributes, not resident ccScalarFields. Memory is independent of the
// cloud's point count: selected columns are delivered in bounded, disposable pages.
// Consumers must not retain all pages, and must commit their output only after
// streamBlock returns (an integrity failure can be detected on the final page).
class PagedFeatureAttributes {
public:
    struct Block {QString id,path,sha256;quint64 rows=0;};
    struct Page {QVector<quint32> ids;QVector<float> values;int columns=0;};
private:
    QString folder_,identity_,geometry_;
    QJsonObject geometryDescriptor_;
    QStringList keys_;
    QVector<Block> blocks_;
    quint64 points_=0;
    static quint64 integer(const QJsonValue& value,const char* why){
        const double n=value.toDouble(-1);checkpointCheck(std::isfinite(n)&&n>=0&&n<=4294967295.&&std::floor(n)==n,why);return quint64(n);
    }
public:
    explicit PagedFeatureAttributes(const QString& folder):folder_(QDir(folder).canonicalPath()){
        checkpointCheck(!folder_.isEmpty(),"Attribute archive folder does not exist");
        QFile file(QDir(folder_).filePath("blocks.json"));checkpointCheck(file.open(QIODevice::ReadOnly)&&file.size()<=16*1024*1024,"Cannot read bounded attribute manifest");
        QJsonParseError error;const auto manifest=QJsonDocument::fromJson(file.readAll(),&error).object();
        checkpointCheck(error.error==QJsonParseError::NoError&&manifest.value("schema").toString()=="alis-spatial-blocks-2","Unknown attribute manifest");
        identity_=manifest.value("identity").toString();const auto config=manifest.value("config").toObject();geometry_=config.value("coordinate_sha256").toString();
        if(manifest.contains("identity_config_utf8")){
            const auto encoded=manifest.value("identity_config_utf8").toString().toUtf8();
            checkpointCheck(QJsonDocument::fromJson(encoded).object()==config&&QString::fromLatin1(QCryptographicHash::hash(encoded,QCryptographicHash::Sha256).toHex())==identity_,"Attribute configuration identity mismatch");
        }
        geometryDescriptor_=config.value("source_geometry").toObject();
        if(!geometryDescriptor_.isEmpty()){
            const auto kind=geometryDescriptor_.value("kind").toString();checkpointCheck((kind=="world-f64/1"||kind=="las-i64-le/1")&&geometryDescriptor_.value("sha256").toString()==geometry_,"Invalid ordered geometry descriptor");
            if(kind=="las-i64-le/1"){
                const auto scales=geometryDescriptor_.value("scales").toArray(),offsets=geometryDescriptor_.value("offsets").toArray();checkpointCheck(scales.size()==3&&offsets.size()==3,"Invalid LAS geometry grid dimensions");
                for(int a=0;a<3;++a)checkpointCheck(std::isfinite(scales[a].toDouble())&&scales[a].toDouble()>0&&std::isfinite(offsets[a].toDouble()),"Invalid LAS geometry grid values");
            }
        }
        points_=integer(manifest.value("source_points"),"Invalid attribute point count");checkpointCheck(points_>0&&!identity_.isEmpty()&&!geometry_.isEmpty(),"Missing attribute source identity");
        QSet<QString> unique;for(auto value:config.value("features").toArray()){const auto key=value.toString();checkpointCheck(!key.isEmpty()&&!unique.contains(key),"Invalid/duplicated attribute name");unique.insert(key);keys_<<key;}
        checkpointCheck(!keys_.isEmpty()&&keys_.size()<=4096,"Invalid attribute schema size");
        const auto entries=manifest.value("progress").toObject().value("blocks").toObject();QSet<QString> ids,paths;
        for(auto value:manifest.value("blocks").toArray()){
            const auto b=value.toObject();if(b.value("status").toString()!="Completed")continue;
            Block block;block.id=b.value("id").toString();block.rows=integer(b.value("core_points"),"Invalid attribute core count");block.path=QFileInfo(b.value("file").toString()).canonicalFilePath();
            checkpointCheck(!block.id.isEmpty()&&block.rows>0&&block.rows<=points_&&!ids.contains(block.id)&&!paths.contains(block.path),"Invalid/duplicated attribute block");
            checkpointCheck(!block.path.isEmpty()&&QFileInfo(block.path).absolutePath()==folder_,"Attribute payload missing or outside its archive");
            block.sha256=entries.value(block.id).toObject().value("sha256").toString();
            ids.insert(block.id);paths.insert(block.path);blocks_<<block;
        }
        checkpointCheck(coveredRows()<=points_,"Attribute archive claims more core rows than source points");
    }
    const QStringList& keys()const{return keys_;}
    const QVector<Block>& blocks()const{return blocks_;}
    quint64 pointCount()const{return points_;}
    QString geometryIdentity()const{return geometry_;}
    QJsonObject geometryDescriptor()const{return geometryDescriptor_;}
    quint64 coveredRows()const{quint64 n=0;for(const auto& block:blocks_)n+=block.rows;return n;}
    void requireSource(quint64 points,const QString& geometry)const{checkpointCheck(points==points_&&geometry==geometry_,"Attribute source geometry/order does not match the loaded cloud");}
    QString streamBlock(const Block& block,const QStringList& selected,quint64 budgetBytes,
                        const std::function<void(const Page&)>& consume,const std::function<void()>& tick={},quint64 maxPageRows=65536)const{
        checkpointCheck(budgetBytes>=262144&&budgetBytes<=quint64(1024)*1024*1024&&maxPageRows>0,"Invalid bounded attribute page budget");
        QVector<int> columns;QSet<QString> requested;for(const auto& key:selected){const int col=keys_.indexOf(key);checkpointCheck(col>=0&&!requested.contains(key),"Unknown/duplicated requested attribute");requested.insert(key);columns<<col;}
        QFile file(block.path);checkpointCheck(file.open(QIODevice::ReadOnly),"Cannot open persistent attribute payload");
        const auto first=file.read(11);checkpointCheck(first.size()==11&&first.left(7)=="ALISF02","Invalid attribute payload signature");
        quint32 length;std::memcpy(&length,first.constData()+7,4);
        checkpointCheck(length>0&&length<=std::min<quint64>(65536,budgetBytes/8),"Attribute metadata exceeds bounded reader allowance");
        const auto rest=file.read(length+8);checkpointCheck(rest.size()==qint64(length+8),"Truncated attribute header");
        QJsonParseError error;const auto meta=QJsonDocument::fromJson(rest.left(length),&error).object();quint32 rows,count;
        std::memcpy(&rows,rest.constData()+length,4);std::memcpy(&count,rest.constData()+length+4,4);
        checkpointCheck(error.error==QJsonParseError::NoError&&meta==checkpointMetadata(identity_,block.id,keys_)&&rows==block.rows&&count==quint32(keys_.size()),"Attribute payload source/schema/count mismatch");
        const quint64 stride=4+quint64(count)*4;
        checkpointCheck(quint64(file.size()-file.pos())==quint64(rows)*stride,"Truncated/oversized attribute payload");
        // Account simultaneously for raw rows, decoded IDs and selected float32
        // values; reserve half the allowance for Qt/metadata/container overhead.
        const quint64 perRow=stride+4+quint64(columns.size())*4;
        const quint64 batch=std::min<quint64>(std::min<quint64>(maxPageRows,quint64(std::numeric_limits<int>::max())/std::max(1,columns.size())),budgetBytes/2/perRow);
        checkpointCheck(batch>0,"Attribute page cannot fit the requested schema");
        QCryptographicHash hash(QCryptographicHash::Sha256);hash.addData(first);hash.addData(rest);quint64 done=0;quint32 last=0;
        while(done<rows){
            if(tick)tick();const auto n=std::min<quint64>(batch,rows-done);const auto raw=file.read(qint64(n*stride));checkpointCheck(quint64(raw.size())==n*stride,"Truncated attribute page");hash.addData(raw);
            Page page;page.columns=columns.size();page.ids.resize(int(n));page.values.resize(int(n)*columns.size());
            for(quint64 i=0;i<n;++i){const char* record=raw.constData()+i*stride;quint32 id;std::memcpy(&id,record,4);checkpointCheck(id<points_&&(done+i==0||id>last),"Attribute IDs are out of range, duplicated or unsorted");page.ids[int(i)]=id;last=id;
                for(quint32 j=0;j<count;++j){float v;std::memcpy(&v,record+4+j*4,4);checkpointCheck(!std::isinf(v),"Infinite attribute value");}
                for(int j=0;j<columns.size();++j)std::memcpy(page.values.data()+int(i)*columns.size()+j,record+4+columns[j]*4,4);
            }
            if(consume)consume(page);done+=n;
        }
        const auto digest=QString::fromLatin1(hash.result().toHex());checkpointCheck(block.sha256.isEmpty()||digest==block.sha256,"Persistent attribute checksum mismatch");return digest;
    }
};
}
