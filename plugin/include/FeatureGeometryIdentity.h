// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <ccPointCloud.h>
#include <QCryptographicHash>
#include <QByteArray>
#include <QString>
#include <functional>
namespace alis {
// Full source-order identity, not only bounds/name/count. Matches block geometry.
inline QString featureGeometryIdentity(const ccPointCloud& cloud,const std::function<void()>& tick={}){
    QCryptographicHash hash(QCryptographicHash::Sha256);QByteArray bytes;bytes.reserve(65536*24);
    for(unsigned i=0;i<cloud.size();++i){
        const auto p=cloud.toGlobal3d(*cloud.getPoint(i));const double v[]={p.x,p.y,p.z};
        bytes.append(reinterpret_cast<const char*>(v),24);
        if(bytes.size()>=65536*24){hash.addData(bytes);bytes.clear();if(tick)tick();}
    }
    hash.addData(bytes);return QString::fromLatin1(hash.result().toHex());
}
}
