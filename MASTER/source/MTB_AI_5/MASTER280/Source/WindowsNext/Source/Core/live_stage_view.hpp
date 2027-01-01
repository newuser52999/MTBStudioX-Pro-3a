#pragma once
#include "floating_origin.hpp"
#include "stage_background.hpp"
#include "stage_physics_bridge.hpp"
#include "sprite_vertex_batch.hpp"
namespace mtb::stage {
// The camera is the world's top-left viewport corner. World sprites and
// backgrounds use different transforms and must never be rebased twice.
class LiveStageView {
    world::FloatingOrigin frame_;
public:
    bool begin(world::Point camera,bool cut=false) noexcept { return frame_.advance(camera,cut); }
    const world::FloatingOrigin& frame() const noexcept { return frame_; }
    bool follow(const PhysicsBridge& physics,std::uint64_t id,double x,double y,bool cut=false){
        PhysicsBodyState body;
        if(!physics.read(id,body))return false;
        return begin({body.x-x,body.y-y,0},cut);
    }
    std::vector<sprites::RenderSprite> background(const Background& bg,double zoom=1,parallax::Position pivot={})const{
        const auto p=frame_.current();
        return bg.commands({p.x,p.y},zoom,pivot);
    }
    bool batch(const std::vector<sprites::RenderSprite>& world_commands,double w,double h,
               sprites::VertexBatch& output)const {
        if(!std::isfinite(w)||!std::isfinite(h)||w<=0||h<=0)return false;
        return sprites::prepare_world_batch(world_commands,w,h,frame_.current(),output);
    }
};
}
