// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <ccHObject.h>
#include <QDir>
#include <QFileInfo>
namespace alis {
inline QString cloudSourceDirectory(const ccHObject& cloud){
    for(auto* item=&cloud;item;item=item->getParent()){
        const QString source=item->getMetaData("ALiS.sourceFile").toString();
        if(!source.isEmpty()&&QFileInfo(source).isFile())return QFileInfo(source).absolutePath();
        const auto name=item->getName();const int at=name.lastIndexOf(" (");
        if(at>=0&&name.endsWith(')')){const auto dir=name.mid(at+2,name.size()-at-3);if(QDir::isAbsolutePath(dir)&&QFileInfo(dir).isDir())return QDir(dir).absolutePath();}
    }
    return {};
}
inline QString defaultCloudJobDirectory(const ccHObject& cloud,const QString& token){
    const auto root=cloudSourceDirectory(cloud);if(root.isEmpty())return {};
    return QDir(root).filePath("ALiS/"+QFileInfo(cloud.getName()).completeBaseName()+"/features_"+token);
}
}
