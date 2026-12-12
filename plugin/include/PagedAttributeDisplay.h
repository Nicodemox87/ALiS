// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "PagedFeatureAttributes.h"
#include "FeatureGeometryIdentity.h"
#include <ccScalarField.h>
#include <QBitArray>
#include <QUuid>
#include <QtEndian>
namespace alis {
inline QString pagedSourceIdentity(const ccPointCloud& cloud,const PagedFeatureAttributes& store,const std::function<void()>& tick={}){
    const auto descriptor=store.geometryDescriptor();if(descriptor.value("kind").toString()!="las-i64-le/1")return featureGeometryIdentity(cloud,tick);
    const auto scales=descriptor.value("scales").toArray(),offsets=descriptor.value("offsets").toArray();QCryptographicHash hash(QCryptographicHash::Sha256);QByteArray bytes;bytes.reserve(1048576+24);
    for(unsigned i=0;i<cloud.size();++i){const auto point=cloud.toGlobal3d(*cloud.getPoint(i));qint64 raw[3];
        for(int a=0;a<3;++a){const double integer=(point.u[a]-offsets[a].toDouble())/scales[a].toDouble(),rounded=std::round(integer);checkpointCheck(std::isfinite(integer)&&rounded>=-2147483648.&&rounded<=2147483647.&&std::abs(integer-rounded)<.499,"Loaded geometry cannot be verified on the original LAS integer grid");raw[a]=qToLittleEndian<qint64>(qint64(rounded));}
        bytes.append(reinterpret_cast<const char*>(raw),24);if(bytes.size()>=1048576){hash.addData(bytes);bytes.clear();if(tick)tick();}
    }hash.addData(bytes);return QString::fromLatin1(hash.result().toHex());
}
// CloudCompare's viewport still needs ONE native column. Never allocate the
// whole catalog, evict only our own display cache, preserve original fields.
inline int displayPagedAttribute(ccPointCloud& cloud,const PagedFeatureAttributes& store,const QString& key,
                                 quint64 availableBytes,const std::function<void()>& tick={}){
    checkpointCheck(store.keys().contains(key),"Unknown persistent attribute");
    checkpointCheck(!store.blocks().isEmpty(),"No committed attribute values yet; a schema alone is not a calculated scalar");
    store.requireSource(cloud.size(),pagedSourceIdentity(cloud,store,tick));
    checkpointCheck(cloud.size()<=unsigned(std::numeric_limits<int>::max()),"Native scalar display exceeds this adapter's point-ID range");
    const quint64 reserve=std::max<quint64>(quint64(4)*1024*1024*1024,availableBytes/3);
    const quint64 required=quint64(cloud.size())*4+(quint64(cloud.size())+7)/8+quint64(4)*1024*1024;
    checkpointCheck(availableBytes>reserve&&required<availableBytes-reserve,"Not enough RAM for one native display scalar. Persistent attributes remain safe; use a streamed viewer/subset instead of allocating blindly.");
    const auto previous=QJsonDocument::fromJson(cloud.getMetaData("ALiS.attributeDisplayCache.v1").toByteArray()).object();
    const QString name="ALiS display "+key+" ["+QUuid::createUuid().toString(QUuid::WithoutBraces).left(8)+"]";
    const int index=cloud.addScalarField(name.toUtf8().constData());checkpointCheck(index>=0,"Cannot allocate one native display scalar");quint64 covered=0;
    try{
        auto* sf=cloud.getScalarField(index);sf->fill(std::numeric_limits<ScalarType>::quiet_NaN());QBitArray seen(int(cloud.size()),false);
        for(const auto& block:store.blocks())store.streamBlock(block,{key},2*1024*1024,[&](const PagedFeatureAttributes::Page& page){
            for(int i=0;i<page.ids.size();++i){const int row=int(page.ids[i]);checkpointCheck(!seen.testBit(row),"Overlapping attribute core IDs");seen.setBit(row);sf->setValue(unsigned(row),page.values[i]);++covered;}
        },tick);sf->computeMinAndMax();
    }catch(...){cloud.deleteScalarField(index);throw;}
    const auto oldName=previous.value("name").toString();
    if(previous.value("owner").toString()=="alis-paged-display-v1"&&oldName.startsWith("ALiS display ")&&oldName!=name){const int old=cloud.getScalarFieldIndexByName(oldName.toUtf8().constData());if(old>=0)cloud.deleteScalarField(old);}
    const int result=cloud.getScalarFieldIndexByName(name.toUtf8().constData());checkpointCheck(result>=0,"Display field disappeared");
    cloud.setMetaData("ALiS.attributeDisplayCache.v1",QJsonDocument(QJsonObject{{"owner","alis-paged-display-v1"},{"name",name},{"key",key},{"covered",double(covered)},{"geometry",store.geometryIdentity()}}).toJson(QJsonDocument::Compact));
    cloud.setCurrentDisplayedScalarField(result);cloud.showSF(true);cloud.prepareDisplayForRefresh();return result;
}
}
