// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <functional>
#include <stdexcept>
namespace alis {
// Staging is created beside the chosen project, hence on the same filesystem.
// New targets need only an atomic rename, not a second 50+ GB read/write pass.
inline void commitProjectStaging(const QString& staging,const QString& target,const std::function<void()>& tick={}) {
    const auto expected=QFileInfo(staging).size();
    if(expected<8)throw std::runtime_error("Incomplete project staging; previous project retained");
    if(!QFileInfo::exists(target)) {
        if(!QFile::rename(staging,target))throw std::runtime_error("Cannot atomically publish project; CloudCompare remains open");
    } else {
        QFile input(staging);QSaveFile output(target);
        if(!input.open(QIODevice::ReadOnly)||!output.open(QIODevice::WriteOnly))throw std::runtime_error("Cannot commit project; previous project retained");
        while(!input.atEnd()) {
            const auto bytes=input.read(1048576);
            if(bytes.isEmpty()||output.write(bytes)!=bytes.size())throw std::runtime_error("Project copy failed; previous project retained");
            if(tick)tick();
        }
        if(!output.commit())throw std::runtime_error("Project was not committed; previous project retained");
    }
    if(QFileInfo(target).size()!=expected)throw std::runtime_error("Committed project size mismatch; CloudCompare remains open");
}
}
