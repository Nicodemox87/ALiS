// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ProgressiveFeatureStore.h"
#include <QRegularExpression>
#include <QSet>
namespace alis {
inline QString semanticFeatureKey(const QString& descriptor,double radius){return descriptor+"@"+QString::number(radius,'g',12);}
inline bool semanticFeatureName(QString name,QString& descriptor,double& radius){
    if(name.startsWith("ALiS ",Qt::CaseInsensitive))name=name.mid(5);
    auto match=QRegularExpression("^([A-Za-z0-9_]+)@([0-9.eE+-]+)(?:\\s.*)?$").match(name);
    if(!match.hasMatch())match=QRegularExpression("^qAL_(.+)_R([0-9.eE+-]+)m(?:_.*)?$",QRegularExpression::CaseInsensitiveOption).match(name);
    bool ok=false;if(!match.hasMatch())return false;descriptor=match.captured(1).toLower();radius=match.captured(2).toDouble(&ok);return ok&&std::isfinite(radius)&&radius>0;
}
inline const CCCoreLib::ScalarField* semanticFeatureField(const ccPointCloud& cloud,const QString& descriptor,double radius,const std::function<void()>& tick={}){
    if(!(radius>0))return nullptr;
    const auto progressive=ProgressiveFeatureStore::state(cloud);
    const auto owned=progressive.value("fields").toObject();
    quint64 covered=0;const auto blocks=progressive.value("blocks").toObject();for(auto it=blocks.begin();it!=blocks.end();++it)covered+=quint64(it.value().toObject().value("points").toDouble());
    auto usable=[&](int index)->const CCCoreLib::ScalarField*{
        if(index<0)return nullptr;const auto* sf=cloud.getScalarField(index);
        if(!sf||sf->currentSize()!=cloud.size()||cloud.hasMetaData("ALiS.partialFeature."+QString::fromUtf8(sf->getName())))return nullptr;
        if(covered<cloud.size())for(auto it=owned.begin();it!=owned.end();++it)if(it.value().toString()==QString::fromUtf8(sf->getName()))return nullptr;
        for(unsigned i=0;i<cloud.size();++i){if(std::isfinite(sf->getValue(i)))return sf;if(tick&&(i&65535)==0)tick();}return nullptr;
    };
    auto canonical=[](QString name){return name.toLower().remove(' ').remove('_');};
    const auto mapping=QJsonDocument::fromJson(cloud.getMetaData("ALiS.featureFields").toByteArray()).object();
    for(auto it=mapping.begin();it!=mapping.end();++it){QString id;double r;if(semanticFeatureName(it.key(),id,r)&&canonical(id)==canonical(descriptor)&&std::abs(r-radius)<=1e-9*std::max(1.,radius))if(auto* sf=usable(cloud.getScalarFieldIndexByName(it.value().toString().toUtf8())))return sf;}
    for(int i=int(cloud.getNumberOfScalarFields())-1;i>=0;--i){QString id;double r;if(semanticFeatureName(QString::fromUtf8(cloud.getScalarField(i)->getName()),id,r)&&canonical(id)==canonical(descriptor)&&std::abs(r-radius)<=1e-9*std::max(1.,radius))if(auto* sf=usable(i))return sf;}
    return nullptr;
}
inline QVector<double> semanticAvailableRadii(const ccPointCloud& cloud){
    QVector<double> radii;const auto mapping=QJsonDocument::fromJson(cloud.getMetaData("ALiS.featureFields").toByteArray()).object();
    auto add=[&](const QString& name){QString id;double radius;if(semanticFeatureName(name,id,radius))radii<<radius;};
    for(auto it=mapping.begin();it!=mapping.end();++it)add(it.key());for(unsigned i=0;i<cloud.getNumberOfScalarFields();++i)add(QString::fromUtf8(cloud.getScalarField(i)->getName()));
    std::sort(radii.begin(),radii.end());radii.erase(std::unique(radii.begin(),radii.end()),radii.end());return radii;
}
struct SemanticFeatureNeeds {
    QStringList required,secondary;
    bool structures=false,vegetation=false,linear=false;
    bool needsHag()const{return vegetation||linear;}
};
inline bool semanticTerminalReturnInputs(const ccPointCloud& cloud,const std::function<void()>& tick={}){
    const CCCoreLib::ScalarField *returns=nullptr,*totals=nullptr;
    for(unsigned i=0;i<cloud.getNumberOfScalarFields();++i){auto name=QString::fromUtf8(cloud.getScalarField(i)->getName()).toLower().remove(' ').remove('_');if(name=="returnnumber")returns=cloud.getScalarField(i);if(name=="numberofreturns")totals=cloud.getScalarField(i);}
    if(!returns||!totals||returns->currentSize()!=cloud.size()||totals->currentSize()!=cloud.size())return false;
    for(unsigned i=0;i<cloud.size();++i){const double r=returns->getValue(i),n=totals->getValue(i);if(std::isfinite(r)&&std::isfinite(n)&&r>=1&&r==n&&r==std::floor(r)&&n==std::floor(n))return true;if(tick&&(i&65535)==0)tick();}return false;
}
inline SemanticFeatureNeeds semanticFeatureNeeds(const QSet<int>& classes,double primary,double secondary){
    SemanticFeatureNeeds n;n.structures=classes.contains(6)||classes.contains(128)||classes.contains(129);n.vegetation=classes.contains(3)||classes.contains(4)||classes.contains(5);n.linear=classes.contains(130)||classes.contains(131);
    auto add=[&](QStringList& list,const char* id,double radius){const auto key=semanticFeatureKey(id,radius);if(!list.contains(key))list<<key;};
    if(n.structures||n.vegetation||n.linear){add(n.required,"planarity",primary);add(n.required,"sphericity",primary);}
    if(n.structures)add(n.required,"normal_z_absolute",primary);
    if(n.linear){add(n.required,"linearity",primary);add(n.required,"z_range",primary);}
    if(secondary>0){
        if(n.structures||n.vegetation){add(n.secondary,"planarity",secondary);add(n.secondary,"sphericity",secondary);}
        if(n.linear){add(n.secondary,"linearity",secondary);add(n.secondary,"sphericity",secondary);add(n.secondary,"z_range",secondary);}
    }
    return n;
}
inline QStringList missingSemanticFeatures(const ccPointCloud& cloud,const QStringList& keys,const std::function<void()>& tick={}){
    QStringList missing;for(const auto& key:keys){QString id;double radius;if(!semanticFeatureName(key,id,radius)||!semanticFeatureField(cloud,id,radius,tick))missing<<key;}return missing;
}
inline QVector<double> resolvedSemanticRadii(const ccPointCloud& cloud,double primary,double secondary){
    auto available=semanticAvailableRadii(cloud);
    // Automatic choices must not promote old empty/partial placeholders into
    // a mandatory large scale. Explicit user choices still report missing input.
    if(primary<=0||secondary<0){QVector<double> computed;for(double r:available)if(semanticFeatureField(cloud,"planarity",r)&&semanticFeatureField(cloud,"sphericity",r))computed<<r;available=computed;}
    if(primary<=0){if(available.isEmpty())return {};primary=available.front();}
    if(secondary<0)secondary=!available.isEmpty()&&available.back()>primary?available.back():0;
    checkpointCheck(std::isfinite(primary)&&primary>0&&std::isfinite(secondary)&&(secondary==0||secondary>primary),"Choose a positive primary radius and an optional larger secondary radius; no fixed radius is required");
    return {primary,secondary};
}
}
