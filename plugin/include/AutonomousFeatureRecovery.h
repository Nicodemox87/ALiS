// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "FeatureRecovery.h"
namespace alis {
// Detached archives can contain adaptive leaves, not the native dialog's grid
// parents. Import validated source IDs without retiling or rewriting the archive.
inline QJsonObject restoreAutonomousFeatureFields(ccPointCloud& cloud,const QString& folder,
    const QJsonObject& audit,quint64 availableBytes,const std::function<void()>& tick={}) {
    const auto manifest=audit.value("manifest").toObject();const auto config=manifest.value("config").toObject();
    checkpointCheck(manifest.contains("identity_config_utf8")&&audit.value("covered").toDouble()==cloud.size(),"Autonomous archive must have complete validated source ownership");
    QStringList keys;for(auto key:config.value("features").toArray())keys<<key.toString();
    const auto identity=manifest.value("identity").toString();
    const quint64 bytes=ProgressiveFeatureStore::compatible(cloud,identity,keys)?0:quint64(cloud.size())*keys.size()*sizeof(ScalarType);
    checkpointCheck(availableBytes>bytes+quint64(2)*1024*1024*1024,"Insufficient RAM to attach full native scalars; persistent archive retained");
    ProgressiveFeatureStore store(&cloud,identity,keys,config);store.setOutputFolder(folder);
    for(auto value:audit.value("validated").toArray()) {
        const auto block=value.toObject();const auto id=block.value("id").toString();
        if(!store.completed().contains(id))store.commitFile(id,block.value("file").toString(),quint64(block.value("rows").toDouble()),keys,tick,true);
    }
    store.finalizeRanges(tick);
    auto trusted=QJsonDocument::fromJson(cloud.getMetaData("ALiS.featureGeometry.v1").toByteArray()).object();
    for(const auto& key:keys)trusted[key]=config.value("coordinate_sha256");
    cloud.setMetaData("ALiS.featureGeometry.v1",QJsonDocument(trusted).toJson(QJsonDocument::Compact));
    cloud.prepareDisplayForRefresh();cloud.showSF(true);
    return store.metadata();
}
}
