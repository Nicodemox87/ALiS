// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "SemanticGeometry.h"
#include <QDialog>
#include <QComboBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
namespace alis {
enum class SemanticFeatureDecision {Cancel=0,Ready=1,PrepareMissing=2};
inline SemanticFeatureDecision semanticFeatureDialog(const ccPointCloud& cloud,const QSet<int>& classes,QVector<double> chosenRadii,bool groundApplied,bool currentHag,SemanticParameters& parameters,QStringList& missingKeys,QWidget* parent){
    QDialog dialog(parent);dialog.setObjectName("ALiS.Automatic.FeatureRequirements");dialog.setWindowTitle("ALiS — required / optional features on YOUR scales");dialog.resize(840,690);
    auto* root=new QVBoxLayout(&dialog);auto* note=new QLabel("No fixed 2 m / 4 m radius is required. Choose a primary radius from Prepare > Features. A larger secondary radius is OPTIONAL: choose None for a single-scale run. If enabled, its inputs must exist. Ground is reused, never recalculated. Ratios are geometric rules, not validated probabilities: changing radii can change the result; inspect Derived before Apply.");note->setWordWrap(true);root->addWidget(note);
    chosenRadii.erase(std::remove_if(chosenRadii.begin(),chosenRadii.end(),[](double v){return !std::isfinite(v)||v<=0;}),chosenRadii.end());std::sort(chosenRadii.begin(),chosenRadii.end());chosenRadii.erase(std::unique(chosenRadii.begin(),chosenRadii.end()),chosenRadii.end());
    auto* primary=new QComboBox;primary->setObjectName("ALiS.Automatic.PrimaryRadius");auto* secondary=new QComboBox;secondary->setObjectName("ALiS.Automatic.SecondaryRadius");
    for(double r:chosenRadii)primary->addItem(QString::number(r,'g',12)+" m",r);
    const int savedPrimary=primary->findData(parameters.primaryRadius);if(savedPrimary>=0)primary->setCurrentIndex(savedPrimary);
    auto* form=new QFormLayout;form->setRowWrapPolicy(QFormLayout::WrapLongRows);form->addRow("Primary radius (required for object geometry)",primary);form->addRow("Secondary radius (optional additional evidence)",secondary);root->addLayout(form);
    auto* table=new QTableWidget(0,4);table->setObjectName("ALiS.Automatic.RequirementTable");table->setHorizontalHeaderLabels({"Input","Use","Status","Reason / next step"});table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);table->horizontalHeader()->setSectionResizeMode(3,QHeaderView::Stretch);table->setWordWrap(true);table->setEditTriggers(QAbstractItemView::NoEditTriggers);root->addWidget(table,1);
    auto* optional=new QLabel("Optional diagnostic fields: roughness, neighbor_count and density on your chosen radii; RGB/intensity may help visual review. These are NOT consumed by Requested-classes rules and do not block classification. Absolute normal Z is required only for roofs/walls. Linearity and local Z range are required only for poles/wires. HAG is required only for vegetation/poles/wires and must be current relative to applied Ground.");optional->setWordWrap(true);root->addWidget(optional);
    auto* status=new QLabel;status->setObjectName("ALiS.Automatic.RequirementStatus");status->setWordWrap(true);root->addWidget(status);
    auto* prepare=new QPushButton("Calculate ONLY missing selected inputs in spatial blocks…");prepare->setObjectName("ALiS.Automatic.PrepareMissing");root->addWidget(prepare);
    auto* proceed=new QPushButton("Use these scales / continue");proceed->setObjectName("ALiS.Automatic.RequirementsContinue");root->addWidget(proceed);auto* cancel=new QPushButton("Cancel — change nothing");root->addWidget(cancel);
    bool updating=false;const auto classNeeds=semanticFeatureNeeds(classes,1,0);const bool objects=classNeeds.structures||classNeeds.vegetation||classNeeds.linear;
    auto add=[&](const QString& name,const QString& use,bool valid,const QString& why){const int row=table->rowCount();table->insertRow(row);const QStringList cols{name,use,valid?"Ready":"MISSING / EMPTY / PARTIAL",why};for(int col=0;col<4;++col)table->setItem(row,col,new QTableWidgetItem(cols[col]));};
    auto refresh=[&](){if(updating)return;table->setRowCount(0);missingKeys.clear();add("Applied Ground","Required",groundApplied,"Apply Ground in Terrain first; original mask stays locked.");const double r=primary->currentData().toDouble(),s=secondary->currentData().toDouble();const auto needs=semanticFeatureNeeds(classes,r,s);
        auto rows=[&](const QStringList& keys,const QString& role){for(const auto& key:keys){const auto missing=missingSemanticFeatures(cloud,{key});const bool valid=missing.isEmpty();add(key,role,valid,valid?"Existing finite, point-aligned SF; reused without recomputation.":"Recover saved blocks or explicitly calculate this field at this chosen radius.");if(!valid)missingKeys<<key;}};
        if(objects&&r>0){rows(needs.required,"Required — primary");rows(needs.secondary,"Optional scale ENABLED");}
        if(needs.needsHag())add("qAL_HAG","Required for chosen classes",currentHag,"Terrain > DTM/HAG using current applied Ground; legacy/stale heights must be recalculated.");
        bool returnsReady=true;if(needs.structures){returnsReady=semanticTerminalReturnInputs(cloud);add("Return Number + Number of Returns","Required for roofs/walls",returnsReady,"Original LAS attributes, not calculated features. At least one valid single/last return is needed; zero/NaN placeholders do not count.");}
        const bool prereqs=groundApplied&&(!objects||r>0)&&(!needs.needsHag()||currentHag)&&returnsReady;proceed->setEnabled(prereqs&&missingKeys.isEmpty());prepare->setEnabled(objects&&r>0&&!missingKeys.isEmpty());primary->setEnabled(objects);secondary->setEnabled(objects);
        status->setText(!objects?"Ground-only: NO geometric feature calculation is needed.":r<=0?"Add your radii in Prepare > Features; no preset radius will be silently substituted.":QString("%1 missing selected input(s). Missing fields are not calculated automatically. Choose None to disable optional secondary evidence. Empty or partially recovered columns are not considered complete. Changing radius changes local support; a very small radius may not resolve walls/crowns, while a large radius can mix objects.").arg(missingKeys.size()));table->resizeRowsToContents();};
    auto rebuildSecondary=[&](){updating=true;const double previous=secondary->count()?secondary->currentData().toDouble():std::max(0.,parameters.secondaryRadius);secondary->clear();secondary->addItem("None — primary scale only",0.);for(double r:chosenRadii)if(r>primary->currentData().toDouble())secondary->addItem(QString::number(r,'g',12)+" m",r);const int index=secondary->findData(previous);if(index>=0)secondary->setCurrentIndex(index);updating=false;refresh();};
    QObject::connect(primary,QOverload<int>::of(&QComboBox::currentIndexChanged),&dialog,[&](int){rebuildSecondary();});QObject::connect(secondary,QOverload<int>::of(&QComboBox::currentIndexChanged),&dialog,[&](int){refresh();});
    auto save=[&](){parameters.primaryRadius=primary->currentData().toDouble();parameters.secondaryRadius=secondary->currentData().toDouble();};
    QObject::connect(prepare,&QPushButton::clicked,&dialog,[&](){save();dialog.done(int(SemanticFeatureDecision::PrepareMissing));});QObject::connect(proceed,&QPushButton::clicked,&dialog,[&](){save();dialog.accept();});QObject::connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);rebuildSecondary();
    return SemanticFeatureDecision(dialog.exec());
}
}
