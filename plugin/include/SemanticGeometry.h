// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ProgressiveFeatureStore.h"
#include "SemanticFeatureInputs.h"
#include <QSet>
#include <QRegularExpression>
#include <unordered_map>
#include <queue>
#include <array>
#include <climits>

namespace alis {
// Conservative, reviewable rules, NOT a trained classifier or calibrated probabilities.
// Existing multiscale measurements are reused; only previously applied Ground is locked.
struct SemanticParameters {
    double primaryRadius=0,secondaryRadius=-1;
    double planarFine=.65,planarCoarse=.45,structureSphericity=.12,coarseSphericity=.20;
    double vegetationSphericity=.18,vegetationPlanarityMax=.60;
    double wallNormalMax=.25,roofNormalMin=.35,lowHeight=2.,mediumHeight=5.;
    double minimumWallHeight=2.,minimumWallSpan=2.,minimumRoofWidth=2.;
    int minimumComponentCells=12,minimumWallCells=3,minimumRoofCells=6;
    QJsonObject toJson() const {return {{"primaryRadius",primaryRadius},{"secondaryRadius",secondaryRadius},{"planarFine",planarFine},{"planarCoarse",planarCoarse},{"structureSphericity",structureSphericity},{"coarseSphericity",coarseSphericity},{"vegetationSphericity",vegetationSphericity},{"vegetationPlanarityMax",vegetationPlanarityMax},{"wallNormalMax",wallNormalMax},{"roofNormalMin",roofNormalMin},{"lowHeight",lowHeight},{"mediumHeight",mediumHeight},{"minimumWallHeight",minimumWallHeight},{"minimumWallSpan",minimumWallSpan},{"minimumRoofWidth",minimumRoofWidth},{"minimumComponentCells",minimumComponentCells},{"minimumWallCells",minimumWallCells},{"minimumRoofCells",minimumRoofCells}};}
    void validate() const {for(double v:{planarFine,planarCoarse,structureSphericity,coarseSphericity,vegetationSphericity,vegetationPlanarityMax,wallNormalMax,roofNormalMin})checkpointCheck(std::isfinite(v)&&v>=0&&v<=1,"Geometry thresholds must be in 0..1");checkpointCheck(wallNormalMax<roofNormalMin&&std::isfinite(lowHeight)&&std::isfinite(mediumHeight)&&lowHeight>=.15&&mediumHeight>lowHeight&&minimumComponentCells>=1&&minimumWallCells>=1&&minimumRoofCells>=1,"Invalid class height bands, normal separation or component support");}
};
struct SemanticResult {
    std::vector<std::int16_t> labels;
    std::vector<float> scores;
    QJsonObject provenance;
    std::vector<unsigned char> reasons;
};
struct SemanticCell {
    int x,y,z;
    bool operator==(const SemanticCell& b) const { return x==b.x&&y==b.y&&z==b.z; }
};
struct SemanticCellHash { size_t operator()(const SemanticCell& c) const {
    return size_t(c.x)*73856093u ^ size_t(c.y)*19349663u ^ size_t(c.z)*83492791u;
}};
struct SemanticPatch { unsigned wall=0,roof=0; bool visited=false,accepted=false; };
struct SemanticLinearPatch { bool visited=false,accepted=false; double low=1e30,high=-1e30; };
inline SemanticResult classifySemanticGeometry(const ccPointCloud& cloud,
 const std::vector<bool>& ground,const QSet<int>& requested,const std::function<void()>& tick={},const SemanticParameters& parameters=SemanticParameters(),const std::vector<unsigned char>* selection=nullptr) {
    parameters.validate();for(double v:{parameters.minimumWallHeight,parameters.minimumWallSpan,parameters.minimumRoofWidth})checkpointCheck(std::isfinite(v)&&v>=0,"Structure dimensions must be finite and non-negative");checkpointCheck(!selection||selection->size()==cloud.size(),"Classification selection is not point-aligned");
    checkpointCheck(std::isfinite(cloud.getGlobalScale())&&cloud.getGlobalScale()>0,"Invalid coordinate scale");
    checkpointCheck(ground.size()==cloud.size(),"Apply Ground before semantic classification");
    const auto requestedNeeds=semanticFeatureNeeds(requested,1,0);
    const bool geometryRequested=requestedNeeds.structures||requestedNeeds.vegetation||requestedNeeds.linear;
    const auto resolved=geometryRequested?resolvedSemanticRadii(cloud,parameters.primaryRadius,parameters.secondaryRadius):QVector<double>{1,0};
    checkpointCheck(!resolved.isEmpty(),"No feature radius chosen. Select your physical radii in Prepare > Features, then check automatic-class requirements. No fixed 2 or 4 m scale is required.");
    const double primaryRadius=resolved[0],secondaryRadius=resolved[1];const bool multiscale=secondaryRadius>0;
    const auto needs=semanticFeatureNeeds(requested,primaryRadius,secondaryRadius);
    const auto missing=missingSemanticFeatures(cloud,needs.required+needs.secondary,tick);
    if(!missing.isEmpty())throw std::runtime_error(QString("Required fields missing, partial or entirely empty on the CHOSEN scales: %1. Check automatic-class feature requirements, recover saved blocks or explicitly calculate only the missing fields. Disable the optional secondary scale to use one scale. No feature calculation or allocation was started.").arg(missing.join(", ")).toStdString());
    auto field=[&](const char* descriptor,double radius){return semanticFeatureField(cloud,QString::fromLatin1(descriptor),radius,tick);};
    // These aliases are primary/secondary measurements, never fixed 2/4 m inputs.
    const auto p2=geometryRequested?field("planarity",primaryRadius):nullptr,s2=geometryRequested?field("sphericity",primaryRadius):nullptr,n2=needs.structures?field("normal_z_absolute",primaryRadius):nullptr;
    const auto p4=multiscale&&(needs.structures||needs.vegetation)?field("planarity",secondaryRadius):p2;
    const auto s4=multiscale?field("sphericity",secondaryRadius):s2;
    auto named=[&](std::initializer_list<const char*> names)->const CCCoreLib::ScalarField* {
        auto normalize=[](QString value){return value.toLower().remove(' ').remove('_');};
        for(auto name:names)for(unsigned i=0;i<cloud.getNumberOfScalarFields();++i)
            if(normalize(QString::fromUtf8(cloud.getScalarField(i)->getName()))==normalize(QString::fromLatin1(name)))return cloud.getScalarField(i);
        return nullptr;
    };
    const auto returns=named({"Return Number","ReturnNumber","Return number"});
    const auto totals=named({"Number of Returns","NumberOfReturns","Number of returns"});
    const auto hag=named({"qAL_HAG"});
    const bool linearRequested=requested.contains(130)||requested.contains(131);
    const auto l2=linearRequested?field("linearity",primaryRadius):nullptr,l4=linearRequested?(multiscale?field("linearity",secondaryRadius):l2):nullptr;
    const auto z2=linearRequested?field("z_range",primaryRadius):nullptr,z4=linearRequested?(multiscale?field("z_range",secondaryRadius):z2):nullptr;
    checkpointCheck(!needs.needsHag()||(hag&&hag->currentSize()==cloud.size()),"Requested vegetation, poles/wires require point-aligned HAG from the applied Ground");
    checkpointCheck(!needs.structures||(returns&&totals&&returns->currentSize()==cloud.size()&&totals->currentSize()==cloud.size()),"Roofs/walls need Return Number and Number of Returns; missing return metadata cannot confirm structures");
    checkpointCheck(!needs.structures||semanticTerminalReturnInputs(cloud,tick),"No valid single/last-return measurements. Reload original return attributes; these are not geometric features and must not be invented.");
    const double wireFineRange=.5*primaryRadius,wireCoarseRange=.5*(multiscale?secondaryRadius:primaryRadius);
    const double poleFineRange=1.25*primaryRadius,poleCoarseRange=multiscale?.75*secondaryRadius:poleFineRange;
    auto lastReturn=[&](unsigned i){if(!returns||!totals||returns->currentSize()!=cloud.size()||totals->currentSize()!=cloud.size())return false;const double r=returns->getValue(i),n=totals->getValue(i);return std::isfinite(r)&&std::isfinite(n)&&n>=1&&r>=1&&r==std::floor(r)&&n==std::floor(n)&&r==n;};
    // One-metre physical cells, independent from CloudCompare Global Scale.
    auto cell=[&](unsigned i){const auto& p=*cloud.getPoint(i);const double scale=cloud.getGlobalScale();return SemanticCell{int(std::floor(p.x/scale)),int(std::floor(p.y/scale)),int(std::floor(p.z/scale))};};
    std::unordered_map<SemanticCell,SemanticPatch,SemanticCellHash> patches;
    quint64 groundRejectedReturns=0;
    for(unsigned i=0;i<cloud.size();++i){
        if(ground[i]){if(!lastReturn(i))++groundRejectedReturns;continue;}
        if(!needs.structures||!lastReturn(i))continue;
        const double p=p2->getValue(i),s=s2->getValue(i),normal=n2->getValue(i),large=p4->getValue(i);
        if(!(p>=parameters.planarFine&&s<=parameters.structureSphericity&&(!multiscale||(large>=parameters.planarCoarse&&s4->getValue(i)<=parameters.coarseSphericity))&&normal>=0&&normal<=1))continue;
        // Connected roof+wall evidence is required. A local plane or a vertical stem alone is insufficient.
        if(normal<=parameters.wallNormalMax)++patches[cell(i)].wall;
        else if(normal>=parameters.roofNormalMin)++patches[cell(i)].roof;
        checkpointCheck(patches.size()<=2000000,"Geometry patch budget exceeded; run on spatial tiles rather than exhausting RAM");
        if(tick&&i%32768==0)tick();
    }
    for(auto& entry:patches){
        if(entry.second.visited)continue;
        std::vector<SemanticCell> component;std::queue<SemanticCell> todo;todo.push(entry.first);entry.second.visited=true;
        quint64 walls=0,roofs=0;
        SemanticCell wallLow{INT_MAX,INT_MAX,INT_MAX},wallHigh{INT_MIN,INT_MIN,INT_MIN},roofLow=wallLow,roofHigh=wallHigh;
        auto bounds=[](const SemanticCell& k,SemanticCell& low,SemanticCell& high){low.x=std::min(low.x,k.x);low.y=std::min(low.y,k.y);low.z=std::min(low.z,k.z);high.x=std::max(high.x,k.x);high.y=std::max(high.y,k.y);high.z=std::max(high.z,k.z);};
        while(!todo.empty()){
            const auto key=todo.front();todo.pop();component.push_back(key);auto& patch=patches.at(key);
            walls+=patch.wall>=3;roofs+=patch.roof>=3;
            if(patch.wall>=3)bounds(key,wallLow,wallHigh);if(patch.roof>=3)bounds(key,roofLow,roofHigh);
            for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y)for(int z=-1;z<=1;++z){
                auto it=patches.find({key.x+x,key.y+y,key.z+z});if(it!=patches.end()&&!it->second.visited){it->second.visited=true;todo.push(it->first);}
            }
            if(tick&&component.size()%1024==0)tick();
        }
        // A trunk or random leaf planes must not satisfy a wall+roof component merely by count.
        const bool supported=walls>=unsigned(parameters.minimumWallCells)&&roofs>=unsigned(parameters.minimumRoofCells);
        const bool accepted=supported&&component.size()>=unsigned(parameters.minimumComponentCells)&&
            double(wallHigh.z)-wallLow.z>=parameters.minimumWallHeight&&std::max(double(wallHigh.x)-wallLow.x,double(wallHigh.y)-wallLow.y)>=parameters.minimumWallSpan&&
            std::min(double(roofHigh.x)-roofLow.x,double(roofHigh.y)-roofLow.y)>=parameters.minimumRoofWidth;
        for(const auto& key:component)patches.at(key).accepted=accepted;
    }
    // Linear objects need continuity and context; linearity alone also describes tree branches.
    std::unordered_map<SemanticCell,SemanticLinearPatch,SemanticCellHash> wires,poles;
    if(linearRequested){
        for(unsigned i=0;i<cloud.size();++i){
            if(tick&&i%32768==0)tick();if(ground[i])continue;
            const double h=hag->getValue(i);
            if(!(std::isfinite(h)&&h>=.15&&l2->getValue(i)>=.85&&l4->getValue(i)>=.75&&s2->getValue(i)<=.08&&s4->getValue(i)<=.10&&p2->getValue(i)<.25))continue;
            if(h>=2&&z2->getValue(i)>=0&&z2->getValue(i)<=wireFineRange&&z4->getValue(i)>=0&&z4->getValue(i)<=wireCoarseRange){auto& patch=wires[cell(i)];patch.low=std::min(patch.low,h);patch.high=std::max(patch.high,h);}
            else if(z2->getValue(i)>=poleFineRange&&z4->getValue(i)>=poleCoarseRange){auto& patch=poles[cell(i)];patch.low=std::min(patch.low,h);patch.high=std::max(patch.high,h);}
            checkpointCheck(wires.size()+poles.size()<=2000000,"Linear-object patch budget exceeded; use spatial tiles");
        }
        auto components=[&](auto& cells,bool wire){for(auto& entry:cells){
            if(entry.second.visited)continue;std::queue<SemanticCell> todo;std::vector<SemanticCell> component;todo.push(entry.first);entry.second.visited=true;
            auto low=entry.first,high=entry.first;double minHeight=1e30,maxHeight=-1e30;
            while(!todo.empty()){
                const auto key=todo.front();todo.pop();component.push_back(key);const auto& patch=cells.at(key);minHeight=std::min(minHeight,patch.low);maxHeight=std::max(maxHeight,patch.high);
                low.x=std::min(low.x,key.x);low.y=std::min(low.y,key.y);low.z=std::min(low.z,key.z);high.x=std::max(high.x,key.x);high.y=std::max(high.y,key.y);high.z=std::max(high.z,key.z);
                for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y)for(int z=-1;z<=1;++z){auto it=cells.find({key.x+x,key.y+y,key.z+z});if(it!=cells.end()&&!it->second.visited){it->second.visited=true;todo.push(it->first);}}
                if(tick&&component.size()%1024==0)tick();
            }
            const int major=std::max(high.x-low.x,high.y-low.y),minor=std::min(high.x-low.x,high.y-low.y);
            bool accepted=wire?(component.size()>=12&&major>=12&&minor<=std::max(4.,major*.2)&&high.z-low.z<=major*.25+1):
                (component.size()>=4&&high.z-low.z>=3&&high.x-low.x<=1&&high.y-low.y<=1&&minHeight<=.75&&maxHeight>=3);
            if(!wire&&accepted){bool connectedCable=false;for(const auto& key:component)if(key.z>=high.z-1)for(int x=-2;x<=2;++x)for(int y=-2;y<=2;++y)for(int z=-2;z<=2;++z){const auto it=wires.find({key.x+x,key.y+y,key.z+z});if(it!=wires.end()&&it->second.accepted)connectedCable=true;}accepted=connectedCable;}
            for(const auto& key:component)cells.at(key).accepted=accepted;
        }};components(wires,true);components(poles,false);
    }
    SemanticResult result;result.labels.assign(cloud.size(),1);result.scores.assign(cloud.size(),0);
    result.reasons.assign(cloud.size(),0);QJsonObject counts,reasonCounts;quint64 missingHeight=0,unknownReturns=0;
    for(unsigned i=0;i<cloud.size();++i){
        if(selection&&!(*selection)[i]){result.labels[i]=-1;continue;}
        int label=1;float score=0;unsigned char reason=8;
        if(ground[i]){label=2;score=1;reason=1;} // Reuse EXACT Ground, even if return metadata is missing/nonterminal.
        else {
            const auto patch=patches.find(cell(i));
            if(needs.structures&&lastReturn(i)&&patch!=patches.end()&&patch->second.accepted&&n2->getValue(i)>=0&&n2->getValue(i)<=1&&p2->getValue(i)>=parameters.planarFine&&s2->getValue(i)<=parameters.structureSphericity&&(!multiscale||(p4->getValue(i)>=parameters.planarCoarse&&s4->getValue(i)<=parameters.coarseSphericity))){
                const int surface=n2->getValue(i)<=parameters.wallNormalMax?129:n2->getValue(i)>=parameters.roofNormalMin?128:1;
                if(requested.contains(surface)){label=surface;score=.8f;reason=surface==129?3:2;}else if(surface!=1&&requested.contains(6)){label=6;score=.8f;reason=surface==129?3:2;}else reason=9;
            }
            if(label==1&&linearRequested&&l2->getValue(i)>=.85&&l4->getValue(i)>=.75&&s2->getValue(i)<=.08&&s4->getValue(i)<=.10&&p2->getValue(i)<.25){const auto wire=wires.find(cell(i)),pole=poles.find(cell(i));const double h=hag->getValue(i);if(requested.contains(131)&&std::isfinite(h)&&h>=2&&z2->getValue(i)>=0&&z2->getValue(i)<=wireFineRange&&z4->getValue(i)>=0&&z4->getValue(i)<=wireCoarseRange&&wire!=wires.end()&&wire->second.accepted){label=131;score=.75f;}else if(requested.contains(130)&&std::isfinite(h)&&h>=.15&&z2->getValue(i)>=poleFineRange&&z4->getValue(i)>=poleCoarseRange&&pole!=poles.end()&&pole->second.accepted){label=130;score=.75f;}}
            // Dispersed at the primary and any explicitly enabled secondary scale.
            if(label==1&&needs.vegetation&&s2->getValue(i)>=parameters.vegetationSphericity&&s4->getValue(i)>=parameters.vegetationSphericity&&p2->getValue(i)<parameters.vegetationPlanarityMax&&p4->getValue(i)<parameters.vegetationPlanarityMax){
                const double h=hag?hag->getValue(i):std::numeric_limits<double>::quiet_NaN();
                if(std::isfinite(h)&&h>=.15){int vegetation=h<=parameters.lowHeight?3:h<=parameters.mediumHeight?4:5;if(requested.contains(vegetation)){label=vegetation;score=.7f;reason=4;}else reason=9;}
                else {++missingHeight;reason=5;}
            }
            if(label==131)reason=6;else if(label==130)reason=7;
            if(label==1&&reason==8&&p2&&p2->getValue(i)>=parameters.planarFine)reason=!lastReturn(i)?10:11;
            if(!lastReturn(i))++unknownReturns;
            auto valid=[&](const CCCoreLib::ScalarField* f){return f&&std::isfinite(f->getValue(i));};
            const bool missingCommon=!valid(p2)||!valid(s2)||(multiscale&&(!valid(p4)||!valid(s4)));
            const bool missingStructure=needs.structures&&!valid(n2);
            const bool missingLinear=needs.linear&&(!valid(l2)||!valid(l4)||!valid(z2)||!valid(z4));
            if(label==1&&geometryRequested&&(missingCommon||missingStructure||missingLinear)){score=0;reason=12;}
        }
        result.labels[i]=std::int16_t(label);result.scores[i]=score;
        result.reasons[i]=reason;const auto reasonKey=QString::number(reason);reasonCounts[reasonKey]=reasonCounts.value(reasonKey).toDouble()+1;
        const auto key=QString::number(label);counts[key]=counts.value(key).toDouble()+1;
        if(tick&&i%32768==0)tick();
    }
    QJsonArray classes;for(int c:requested)classes.append(c);
    result.provenance={{"algorithm","geometry_semantic_v3_reviewable"},{"requested_classes",classes},{"parameters",parameters.toJson()},{"ground_locked",true},{"reason_counts",reasonCounts},
        {"reason_codes","0 outside working selection; 1 exact applied Ground; 2 connected roof; 3 connected wall; 4 dispersed vegetation at enabled radii; 5 vegetation missing/invalid HAG; 6 continuous wire; 7 cable-supported pole; 8 ambiguous/insufficient geometry; 9 class not requested; 10 return issue; 11 unsupported plane; 12 missing per-point geometry"},
        {"counts",counts},{"ground_reused",true},{"ground_nonterminal_or_missing_returns",double(groundRejectedReturns)},
        {"non_ground_nonterminal_or_unknown_returns",double(unknownReturns)},{"vegetation_without_valid_hag",double(missingHeight)},
        {"score_calibrated",false},{"manual_labels_used",false},{"feature_scales_m",geometryRequested?(multiscale?QJsonArray{primaryRadius,secondaryRadius}:QJsonArray{primaryRadius}):QJsonArray{}},
        {"secondary_scale_enabled",multiscale},{"wire_z_range_max_m",QJsonArray{wireFineRange,wireCoarseRange}},{"pole_z_range_min_m",QJsonArray{poleFineRange,poleCoarseRange}},
        {"building_rule","valid single/last returns, planar connected wall+roof components at chosen primary and optional secondary radius"},
        {"custom_class_mapping",QJsonObject{{"128","Roof"},{"129","Vertical wall"},{"130","Utility pole"},{"131","Wire / cable (type not inferred)"}}},
        {"wire_rule","linear at enabled radii, elevated, continuous span >=12 m; bounded transverse / vertical spread; local z-range thresholds scale with chosen radii"},
        {"pole_rule","slender vertical continuity >=3 m, near-ground support and accepted cable connection at upper end"},
        {"vegetation_heights_m",QString("0.15..%1 low; >%1..%2 medium; >%2 high; missing height Other").arg(parameters.lowHeight).arg(parameters.mediumHeight)},
        {"limits","Experimental rules; no accuracy claimed. Isolated poles, trunks, short/disconnected cables, towers and ambiguous branches may remain Other; roofs without observed wall support may abstain. Geometry cannot infer electrical function of a cable. Requires visual validation; custom codes128..131 need LAS1.4 point-format6+ or BIN."}};
    return result;
}
}
