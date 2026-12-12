// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "SpatialBlockGrid.h"
#include <vector>
#include <queue>
#include <cstdint>
#include <limits>
namespace alis {
// Compact CSR: one u32 per source row, no duplicated geometry or halo rows.
// Buckets are source-ID ordered; a heap merges relevant buckets in source order.
class SpatialRowIndex {
    std::vector<std::uint64_t> offsets,cursor;
    std::vector<std::uint32_t> ids;
public:
    void clear(){offsets.clear();cursor.clear();std::vector<std::uint32_t>().swap(ids);}
    bool ready()const{return !offsets.empty();}
    void reset(const std::vector<std::uint64_t>& counts){
        clear();offsets.assign(counts.size()+1,0);
        for(std::size_t i=0;i<counts.size();++i)offsets[i+1]=offsets[i]+counts[i];
        if(offsets.back()>std::numeric_limits<std::uint32_t>::max())throw std::runtime_error("Spatial index exceeds source ID range");
        ids.resize(std::size_t(offsets.back()));cursor=offsets;
    }
    void add(int cell,std::uint32_t id){if(cell<0)return;if(std::size_t(cell)+1>=offsets.size()||cursor[cell]>=offsets[cell+1])throw std::runtime_error("Spatial index membership changed");ids[std::size_t(cursor[cell]++)]=id;}
    void finish(){for(std::size_t i=0;i+1<offsets.size();++i)if(cursor[i]!=offsets[i+1])throw std::runtime_error("Incomplete spatial row index");}
    template<class Visit> void context(const SpatialBlockGrid& grid,int tile,double halo,Visit visit)const{
        if(offsets.size()!=std::size_t(grid.size()+1))throw std::runtime_error("Spatial row index grid mismatch");
        struct Node{std::uint32_t id;std::uint64_t pos,end;bool operator<(const Node& b)const{return id>b.id;}};
        std::priority_queue<Node> heap;
        auto bounded=[](double v,int n){return std::max(0,std::min(n-1,int(v)));};
        const int x0=bounded(std::floor((grid.left(tile)-halo-grid.x0)/grid.side)-1,grid.cols),x1=bounded(std::floor((grid.right(tile)+halo-grid.x0)/grid.side),grid.cols);
        const int y0=bounded(std::floor((grid.bottom(tile)-halo-grid.y0)/grid.side)-1,grid.rows),y1=bounded(std::floor((grid.top(tile)+halo-grid.y0)/grid.side),grid.rows);
        for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){const int c=y*grid.cols+x;auto p=offsets[c],end=offsets[c+1];if(p<end)heap.push({ids[std::size_t(p)],p,end});}
        while(!heap.empty()){auto next=heap.top();heap.pop();visit(next.id);if(++next.pos<next.end){next.id=ids[std::size_t(next.pos)];heap.push(next);}}
    }
};
}
