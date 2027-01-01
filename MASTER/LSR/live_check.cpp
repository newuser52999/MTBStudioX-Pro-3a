#include "live_stage_view.hpp"
#include "stage_physics_basic.hpp"
#include "sprite_character_set.hpp"
#include <iostream>
#include <stdexcept>
using namespace mtb;
static void check(bool ok){if(!ok)throw std::runtime_error("live frame regression");}
int main(){
    stage::BasicPhysics sim;
    stage::PhysicsBridge bridge;
    check(bridge.select(stage::PhysicsProvider::External,sim.callbacks()));
    check(bridge.add_body({1,1e9,-1e9,15,-30}));
    stage::LiveStageView a,b;
    check(b.begin({-1e9,0,0}));
    stage::Background bg;
    check(bg.add({{1,1,1e9,-1e9,true},1,8,8}));
    check(bg.add({{2,0,16,17,true},1,8,8}));
    std::vector<sprites::RenderSprite> objects{{{1,{},{}},1,0,0,1,1}};
    sprites::VertexBatch batch;
    for(int i=1;i<=12000;i++){
        check(bridge.advance(1./120));
        check(a.follow(bridge,1,32,64));
        stage::PhysicsBodyState body;
        check(bridge.read(1,body));
        check(body.x==1e9+i*.125 && body.y==-1e9-i*.25 && body.vx==15 && body.vy==-30);
        const auto& frame=a.frame();
        const auto delta=frame.motion(frame.current(),frame.previous());
        check(delta.x==(i==1?0:.125) && delta.y==(i==1?0:-.25));
        check(frame.previous_local({body.x-(i>1?.125:0),body.y+(i>1?.25:0),0}).x==32);
        objects[0].sprite.bounds={body.x,body.y,8,8};
        check(a.batch(objects,128,128,batch) && batch.vertices.size()==6);
        check(batch.vertices[0].x==-.5f && batch.vertices[0].y==0);
        auto layers=a.background(bg);
        check(layers.size()==2 && layers[0].sprite.bounds.x==16 &&
              layers[1].sprite.bounds.x==32-i*.125 && layers[1].sprite.bounds.y==64+i*.25);
    }
    check(b.frame().current().x==-1e9);
    auto saved=a.frame().current();
    check(!a.begin({NAN,0,0})&&!a.follow(bridge,99,0,0)&&a.frame().current().x==saved.x);
    check(a.begin({-1e9,0,0},true)&&a.frame().previous().x==-1e9);
    check(a.frame().local({-1e9+1./4096,0,0}).x==1./4096);
    std::cout<<"12000 live ticks at 120 Hz, two views, physics, parallax, sprite batch and cut PASS\n";
}
