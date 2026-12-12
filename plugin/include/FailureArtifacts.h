// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QTemporaryDir>
#include <QSaveFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <exception>
namespace alis {
// Normal successful jobs still remove scratch data. On an unhandled leaf/parent
// failure retain the exact request and inputs for diagnosis, never auto-retry.
class RetainFailedScratch {
    QTemporaryDir& directory;QJsonObject context;
public:
    RetainFailedScratch(QTemporaryDir& d,const QJsonObject& c):directory(d),context(c){}
    ~RetainFailedScratch()noexcept{
        if(!std::uncaught_exception())return;
        directory.setAutoRemove(false);
        try{context.insert("reason","Unhandled processing failure; see parent ledger diagnostics. Preserve these files before retrying.");context.insert("path",directory.path());QSaveFile f(directory.filePath("FAILURE_CONTEXT.json"));if(f.open(QIODevice::WriteOnly)){f.write(QJsonDocument(context).toJson());f.commit();}}catch(...){}
    }
};
}
