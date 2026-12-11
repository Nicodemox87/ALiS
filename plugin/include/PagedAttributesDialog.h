// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "PagedAttributeDisplay.h"
#include <QDialog>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QProgressDialog>
#include <QMessageBox>
#include <QApplication>
#include <ccGenericGLDisplay.h>
namespace alis {
inline void showPagedAttributes(ccPointCloud& cloud,const QString& archive,QWidget* parent,const std::function<quint64()>& freeRam){
    try{
        QStringList archives{archive};const auto linked=QJsonDocument::fromJson(cloud.getMetaData("ALiS.attributeArchives.v1").toByteArray()).object();
        for(auto value:linked){const auto folder=value.toObject().value("folder").toString();if(!folder.isEmpty()&&!archives.contains(folder))archives<<folder;}
        QString first;for(const auto& folder:archives)if(QFileInfo::exists(QDir(folder).filePath("blocks.json"))){first=folder;break;}
        checkpointCheck(!first.isEmpty(),"No persistent attributes saved yet; compute blocks or recover a linked archive first");
        PagedFeatureAttributes store(first);QDialog dialog(parent);dialog.setObjectName("ALiS.PagedAttributes");dialog.setWindowTitle("ALiS - Persistent cloud attributes");dialog.resize(640,520);auto* layout=new QVBoxLayout(&dialog);
        auto* summary=new QLabel(QString("Requested schema: %1 attributes; %2 / %3 rows committed in the first archive.\nThe catalog allocates no full-cloud scalar arrays. Values are read in 2 MiB pages.\nNative display loads only the chosen field and replaces its previous display cache.\nUndefined/pending values remain NaN. Save the BIN and keep its linked archive folder.").arg(store.keys().size()).arg(store.coveredRows()).arg(store.pointCount()));summary->setWordWrap(true);layout->addWidget(summary);
        auto* search=new QLineEdit;search->setPlaceholderText("Find an attribute or radius...");layout->addWidget(search);auto* list=new QListWidget;layout->addWidget(list,1);
        QSet<QString> opened;int sets=0;QStringList unavailable;
        for(const auto& folder:archives){const auto canonical=QDir(folder).canonicalPath();if(canonical.isEmpty()||opened.contains(canonical))continue;opened.insert(canonical);
            try{PagedFeatureAttributes data(canonical);if(data.pointCount()!=cloud.size()||data.blocks().isEmpty())continue;++sets;
                for(const auto& key:data.keys()){auto* item=new QListWidgetItem(key+"  ["+QFileInfo(canonical).fileName()+"]",list);item->setData(Qt::UserRole,key);item->setData(Qt::UserRole+1,canonical);item->setToolTip(canonical+"\nSource geometry/order verified before display.");}
            }catch(const std::exception&){unavailable<<folder;}
        }
        summary->setText(summary->text()+QString("\nCatalog: %1 field entries across %2 saved feature sets; existing scales are retained.").arg(list->count()).arg(sets)+(unavailable.isEmpty()?QString():QString("\nWarning: %1 linked archives unavailable; original references retained.").arg(unavailable.size())));
        auto* bytes=new QLabel(QString("One native display field requires %1 GiB + an ID mask; not the entire catalog.").arg(double(cloud.size())*4/1073741824.,0,'f',2));bytes->setWordWrap(true);layout->addWidget(bytes);
        auto* actions=new QHBoxLayout;layout->addLayout(actions);auto* display=new QPushButton("Display selected attribute");display->setObjectName("ALiS.PagedAttributes.Display");auto* close=new QPushButton("Close");actions->addWidget(display);actions->addWidget(close);
        display->setEnabled(list->count()>0);
        QObject::connect(search,&QLineEdit::textChanged,&dialog,[&](const QString& text){for(int i=0;i<list->count();++i)list->item(i)->setHidden(!list->item(i)->text().contains(text,Qt::CaseInsensitive));});QObject::connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);
        QObject::connect(display,&QPushButton::clicked,&dialog,[&](){if(!list->currentItem())return;try{
            const auto key=list->currentItem()->data(Qt::UserRole).toString();PagedFeatureAttributes selected(list->currentItem()->data(Qt::UserRole+1).toString());QProgressDialog progress("Reading saved attribute - no feature calculation", "Cancel",0,0,&dialog);progress.setWindowModality(Qt::WindowModal);progress.setMinimumDuration(0);
            auto tick=[&](){QApplication::processEvents();checkpointCheck(!progress.wasCanceled(),"Display loading canceled; archive retained");checkpointCheck(freeRam()>quint64(2)*1024*1024*1024,"RAM pressure: loading canceled; archive retained");};
            displayPagedAttribute(cloud,selected,key,freeRam(),tick);if(cloud.getDisplay())cloud.getDisplay()->redraw();
        }catch(const std::exception& e){QMessageBox::warning(&dialog,"Attribute display",QString::fromUtf8(e.what()));}});dialog.exec();
    }catch(const std::exception& e){QMessageBox::warning(parent,"Persistent attributes",QString::fromUtf8(e.what()));}
}
}
