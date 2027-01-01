#pragma once
#include "sprite_quad.hpp"
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>
namespace mtb::sprites {
struct DrawRange {std::uint64_t texture_id;std::uint32_t first,count;};
struct VertexBatch {std::vector<Vertex> vertices;std::vector<DrawRange> ranges;};
inline void append_quad(VertexBatch& next,const Quad& q){
 auto first=static_cast<std::uint32_t>(next.vertices.size());
 next.vertices.insert(next.vertices.end(),q.vertices.begin(),q.vertices.end());
 if(!next.ranges.empty()&&next.ranges.back().texture_id==q.texture_id)next.ranges.back().count+=6;
 else next.ranges.push_back({q.texture_id,first,6});
}
// Stream straight into the batch. Reject over-budget frames atomically.
inline bool prepare_world_batch(const std::vector<RenderSprite>& commands,double w,double h,
 world::Point camera,VertexBatch& result,std::size_t max_vertices=600000){
 if(!world::finite(camera)||!std::isfinite(w)||!std::isfinite(h)||w<=0||h<=0)return false;
 const auto limit=(std::min)(max_vertices/6,std::size_t((std::numeric_limits<std::uint32_t>::max)()/6));
 VertexBatch next;
 next.vertices.reserve((std::min)(commands.size(),limit)*6);
 bool overflow=false;
 emit_quads(commands,w,h,camera,[&](const Quad& q){
   if(next.vertices.size()>=limit*6)overflow=true;
   else append_quad(next,q);
 });
 if(overflow)return false;
 result=std::move(next);
 return true;
}
inline bool prepare_batch(const std::vector<Quad>& quads,VertexBatch& result,std::size_t max_vertices=600000){
 if(quads.size()>max_vertices/6||quads.size()>std::numeric_limits<std::uint32_t>::max()/6)return false;
 VertexBatch next;
 next.vertices.reserve(quads.size()*6);
 for(const auto& q:quads){
 if(!q.texture_id)return false;
 append_quad(next,q);
 }
 result=std::move(next);return true;
}
}
