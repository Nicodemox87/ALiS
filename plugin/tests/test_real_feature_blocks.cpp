// SPDX-License-Identifier: GPL-2.0-or-later
#include "SpatialBlocksDialog.h"
#include "FeatureSpeedProfiles.h"
#include "FeatureGeometryIdentity.h"
#include "ProgressiveFeatureStore.h"
#include <ccPointCloud.h>
#include <ccScalarField.h>
#include <ccIOPluginInterface.h>
#include <BinFilter.h>
#include <QApplication>
#include <QPluginLoader>
#include <QDialog>
#include <QTimer>
#include <QPushButton>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QLineEdit>
#include <QComboBox>
#include <QProgressBar>
#include <QBitArray>
#include <QDir>
#include <QSaveFile>
#include <QElapsedTimer>
#include <iostream>
#include <cmath>
#include <cstring>
namespace {
void need(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
void json(const QString& path,const QJsonObject& value){QSaveFile f(path);const auto bytes=QJsonDocument(value).toJson();need(f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size()&&f.commit(),"Cannot save real block audit");}
QJsonObject payloadIdentity(const ccPointCloud& cloud){
    QJsonArray fields;
    for(unsigned f=0;f<cloud.getNumberOfScalarFields();++f){QCryptographicHash hash(QCryptographicHash::Sha256);QByteArray bytes;bytes.reserve(1048576);const auto* sf=cloud.getScalarField(f);
        for(unsigned i=0;i<cloud.size();++i){const float v=sf->getValue(i);quint32 bits=0;if(std::isnan(v))bits=0x7fc00000;else if(v!=0)std::memcpy(&bits,&v,4);bytes.append(reinterpret_cast<const char*>(&bits),4);if(bytes.size()>=1048576){hash.addData(bytes);bytes.clear();}}
        hash.addData(bytes);fields.append(QJsonObject{{"name",QString::fromUtf8(sf->getName())},{"sha256",QString::fromLatin1(hash.result().toHex())}});
    }
    QCryptographicHash colors(QCryptographicHash::Sha256);QByteArray bytes;bytes.reserve(1048576);
    if(cloud.hasColors())for(unsigned i=0;i<cloud.size();++i){const auto c=cloud.getPointColor(i);bytes.append(char(c.r));bytes.append(char(c.g));bytes.append(char(c.b));if(bytes.size()>=1048576){colors.addData(bytes);bytes.clear();}}
    colors.addData(bytes);return {{"points",double(cloud.size())},{"geometry_sha256",alis::featureGeometryIdentity(cloud)},{"has_colors",cloud.hasColors()},{"rgb_sha256",QString::fromLatin1(colors.result().toHex())},{"fields",fields}};
}
}
int realSpatialFeatureRegression(const QString& input,const QString& output,const QString& pluginPath){
    need(QDir().mkpath(output),"Cannot create real block output directory");
    QPluginLoader loader(pluginPath);auto* plugin=qobject_cast<ccIOPluginInterface*>(loader.instance());need(plugin,"Cannot load LAS IO plugin");
    const auto filters=plugin->getFilters();need(!filters.empty(),"LAS filter absent");
    ccHObject root;FileIOFilter::LoadParameters lp;lp.alwaysDisplayLoadDialog=false;lp.shiftHandlingMode=ccGlobalShiftManager::NO_DIALOG_AUTO_SHIFT;
    QElapsedTimer total;total.start();need(filters.front()->loadFile(input,root,lp)==CC_FERR_NO_ERROR,"Cannot load real derived LAS");
    ccHObject::Container clouds;root.filterChildren(clouds,true,CC_TYPES::POINT_CLOUD);need(clouds.size()==1,"Expected one real cloud");auto* cloud=static_cast<ccPointCloud*>(clouds.front());
    const auto sourceFields=cloud->getNumberOfScalarFields();const double loadSeconds=total.elapsed()/1000.;
    QStringList keys;for(const auto& name:alis::automaticAnalysisFeatures())for(double r:alis::automaticAnalysisRadii())keys<<name+"@"+QString::number(r,'g',12);
    const QString folder=QDir(output).filePath("feature_blocks");QString failure;int publications=0;
    auto run=[&](bool pilot){
        QTimer driver;driver.setInterval(50);QObject::connect(&driver,&QTimer::timeout,[&](){
            auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d||d->objectName()!="ALiS.SpatialBlocks")return;driver.stop();
            try{
                auto button=[&](QString text){for(auto* b:d->findChildren<QPushButton*>())if(b->text()==text)return b;throw std::runtime_error("Missing spatial action");};
                d->findChild<QCheckBox*>("ALiS.SpatialBlocks.AutoEstimate")->setChecked(false);
                d->findChild<QLineEdit*>("ALiS.SpatialBlocks.Output")->setText(folder);
                d->findChild<QComboBox*>("ALiS.SpatialBlocks.Destination")->setCurrentIndex(0);
                d->findChild<QCheckBox*>("ALiS.SpatialBlocks.AutoRAM")->setChecked(false);
                const auto spins=d->findChildren<QDoubleSpinBox*>();need(spins.size()==2,"Expected grid and memory controls");
                spins[0]->setValue(50);spins[1]->setValue(1.0);
                d->findChild<QSpinBox*>("ALiS.SpatialBlocks.CPUThreads")->setValue(4);
                if(pilot)button("Rebuild grid")->click();
                button("Select all")->click();
                QTimer telemetry;telemetry.setInterval(5000);QObject::connect(&telemetry,&QTimer::timeout,[&](){const auto state=alis::ProgressiveFeatureStore::state(*cloud);std::cout<<"REAL_BLOCKS "<<state.value("blocks").toObject().size()<<" completed"<<std::endl;});telemetry.start();
                button(pilot?"Benchmark 1 selected block":"Compute SFs on selected blocks")->click();telemetry.stop();
                need(cloud->getNumberOfScalarFields()==sourceFields+unsigned(keys.size()),"Current-cloud destination lost or duplicated fields");
                button("Close")->click();
            }catch(const std::exception& e){failure=QString::fromUtf8(e.what());d->reject();}
        });driver.start();
        alis::showSpatialBlocks(cloud,keys,alis::automaticAnalysisRadii(),nullptr,[&](ccPointCloud*){++publications;},{},true);
        need(failure.isEmpty(),qPrintable(failure));need(publications==0,"Unexpected geometry copy");
    };
    QElapsedTimer processing;processing.start();run(true);
    const double pilotSeconds=processing.elapsed()/1000.;
    const auto pilot=alis::ProgressiveFeatureStore::state(*cloud).value("blocks").toObject();need(pilot.size()==1,"Real pilot did not complete exactly one parent");
    const auto pilotFile=pilot.begin().value().toObject().value("checkpoint").toString();
    auto fileHash=[](const QString& path){QFile f(path);QCryptographicHash h(QCryptographicHash::Sha256);need(f.open(QIODevice::ReadOnly)&&h.addData(&f),"Cannot hash preserved pilot");return QString::fromLatin1(h.result().toHex());};
    const auto pilotHash=fileHash(pilotFile);
    run(false);
    const double processingSeconds=processing.elapsed()/1000.;const auto state=alis::ProgressiveFeatureStore::state(*cloud);const auto blocks=state.value("blocks").toObject();
    need(fileHash(pilotFile)==pilotHash,"Resume rewrote completed pilot");
    QElapsedTimer auditTimer;auditTimer.start();
    QBitArray seen(int(cloud->size()),false);quint64 rows=0;QJsonObject hashes,nans;
    QVector<const CCCoreLib::ScalarField*> fields;QVector<quint64> nanCounts(keys.size(),0);const auto names=state.value("fields").toObject();
    for(const auto& key:keys){const int i=cloud->getScalarFieldIndexByName(names.value(key).toString().toUtf8());need(i>=0,"Missing current-cloud scalar field");fields<<cloud->getScalarField(i);}
    for(auto it=blocks.begin();it!=blocks.end();++it){const auto entry=it.value().toObject();const auto path=entry.value("checkpoint").toString();
        hashes.insert(it.key(),alis::validateFeatureCheckpoint(path,alis::checkpointMetadata(state.value("identity").toString(),it.key(),keys),quint64(entry.value("points").toDouble()),cloud->size()));
        alis::FeatureCheckpointReader reader(path);while(reader.valid){need(!seen.testBit(int(reader.row)),"Duplicate real core ID across checkpoints");seen.setBit(int(reader.row));++rows;
            for(int f=0;f<keys.size();++f){float value;std::memcpy(&value,reader.record.constData()+4+f*4,4);const auto actual=fields[f]->getValue(reader.row);need(!std::isinf(value)&&(value==actual||(std::isnan(value)&&std::isnan(actual))),"Checkpoint scalar scatter mismatch");if(std::isnan(value))++nanCounts[f];}
            reader.advance();
        }
    }
    need(rows==cloud->size(),"Real blocks missing source IDs");for(int f=0;f<keys.size();++f)nans.insert(keys[f],double(nanCounts[f]));
    const double checkpointAuditSeconds=auditTimer.elapsed()/1000.;auditTimer.restart();
    const auto binPath=QDir(output).filePath("PzArmerina_10cm_24SF.bin");BinFilter bin;FileIOFilter::SaveParameters sp;sp.alwaysDisplaySaveDialog=false;
    need(bin.saveToFile(cloud,binPath,sp)==CC_FERR_NO_ERROR,"Real full-cloud BIN save failed");
    const double binSaveSeconds=auditTimer.elapsed()/1000.;auditTimer.restart();
    const unsigned pointCount=cloud->size();const auto beforeSave=payloadIdentity(*cloud);
    const double originalHashSeconds=auditTimer.elapsed()/1000.;auditTimer.restart();
    fields.clear();root.removeAllChildren();cloud=nullptr; // Never keep two full real-cloud matrices merely to audit a BIN.
    ccHObject loadedRoot;need(bin.loadFile(binPath,loadedRoot,lp)==CC_FERR_NO_ERROR,"Real BIN reopen failed");ccHObject::Container reopened;loadedRoot.filterChildren(reopened,true,CC_TYPES::POINT_CLOUD);need(reopened.size()==1,"One real reopened cloud required");const auto* other=static_cast<ccPointCloud*>(reopened.front());
    const double binReopenSeconds=auditTimer.elapsed()/1000.;auditTimer.restart();
    need(payloadIdentity(*other)==beforeSave,"BIN changed real point/field/color payload hashes");
    const double reopenedHashSeconds=auditTimer.elapsed()/1000.;
    QJsonObject report{{"passed",true},{"source",input},{"points",double(pointCount)},{"feature_fields",keys.size()},{"parents",blocks.size()},{"worker_budget_gib",1},{"worker_threads",4},{"destination","current_cloud"},{"source_rows_unique_complete",true},{"pilot_skipped_on_resume",true},{"checkpoint_values_equal_scalars",true},{"all_bin_points_rgb_scalars_readback_compared",true},{"readback_method","full payload SHA256, NaNs/zero canonicalized; original released before reopening"},{"payload_identity",beforeSave},{"load_seconds",loadSeconds},{"processing_seconds",processingSeconds},{"total_seconds",total.elapsed()/1000.},{"bin",binPath},{"checkpoint_sha256",hashes},{"nan_counts",nans}};
    report.insert("stage_timings",QJsonObject{{"las_load_seconds",loadSeconds},{"pilot_including_setup_and_publication_seconds",pilotSeconds},{"resume_including_setup_and_publication_seconds",processingSeconds-pilotSeconds},{"checkpoint_full_audit_seconds",checkpointAuditSeconds},{"bin_save_seconds",binSaveSeconds},{"pre_reopen_payload_hash_seconds",originalHashSeconds},{"release_and_bin_reopen_seconds",binReopenSeconds},{"reopened_payload_hash_seconds",reopenedHashSeconds}});
    report.insert("timing_scope","Monotonic wall time; production processing includes pilot/resume setup, workers, checkpoints, SF publication and range finalization. Audit, hashes and BIN I/O are separate.");
    json(QDir(output).filePath("LARGE_BLOCK_AUDIT.json"),report);std::cout<<QJsonDocument(report).toJson(QJsonDocument::Compact).constData()<<std::endl;return 0;
}
