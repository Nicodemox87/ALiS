// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDateTime>
namespace alis {
inline bool appendFeatureTelemetry(const QString& folder,QJsonObject event){
    event.insert("timestamp_utc",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    event.insert("schema","alis-feature-performance-1");
    QFile file(QDir(folder).filePath("performance.jsonl"));const QByteArray bytes=QJsonDocument(event).toJson(QJsonDocument::Compact)+'\n';
    return file.open(QIODevice::WriteOnly|QIODevice::Append)&&file.write(bytes)==bytes.size()&&file.flush();
}
}
