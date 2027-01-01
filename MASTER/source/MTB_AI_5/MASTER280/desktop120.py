"""Resolve missing legacy shell contracts in a private, generated header tree."""
from pathlib import Path
import shutil,re

def stage(host,out):
    source=host.parent/'Core'
    original=(source/'hybrid_engine.hpp').read_text(encoding='utf8')
    session=(source/'hybrid_project_session.hpp').read_text(encoding='utf8')
    def inject(text,anchor,body):
        if text.count(anchor)!=1:raise ValueError('Unsupported desktop hook '+anchor)
        return text.replace(anchor,body+'\n'+anchor)
    engine=original
    if 'ai_runtime(' not in engine:
        engine=inject(engine,'#include "engine_services.hpp"','#include "local_ai_runtime.hpp"')
        engine=inject(engine,' Activation start_graphics() {',''' mtb::ai::LocalAiRuntime& ai_runtime(){return ai120_;}
private:
 mtb::ai::LocalAiRuntime ai120_{};
public:''')
    if 'restart_graphics(' not in engine:
        engine=inject(engine,' Activation start_graphics() {',''' Activation restart_graphics(){
  if(!project_.open())return Activation::Invalid;
  const bool resume=renderer_started_;
  if(resume&&!services_.rendering().deactivate())return Activation::Failed;
  renderer_started_=false;
  if(graphics_started_&&!services_.graphics().deactivate()){
   if(resume)start_renderer();
   return Activation::Failed;
  }
  graphics_started_=false;
  auto state=start_graphics();
  if(!graphics_started_||!resume)return state;
  return start_renderer();
 }''')
    new=session
    if 'set_connectivity(' not in session:
        new=inject(session,' bool configure_ai(AiProvider provider,bool enabled,bool online) {',''' bool set_connectivity(bool online){
  if(!open_)return false;
  if(!online && ai_.online_enabled()){
   if(ai_.provider()==AiProvider::Remote && ai_.enabled())return false;
   if(!ai_.configure(ai_.provider(),ai_.enabled(),false))return false;
  }
  setup_.online_enabled=online;
  return true;
 }''')
    if new==session and original==engine:return source
    # Use one header tree for the whole generated TU, preserving relative includes.
    base=host.parents[2]
    tmp=out/'Headers'
    for tree in (host.parent,host.parents[1]/'HM_AML_V10',base/'integrations'):
        if not tree.is_dir():continue
        for file in tree.rglob('*'):
            if file.is_file() and file.suffix.lower() in ('.hpp','.h','.inc','.inl','.hxx','.ipp','.tpp'):
                dest=tmp/file.relative_to(base)
                dest.parent.mkdir(parents=True,exist_ok=True)
                shutil.copyfile(file,dest)
    space=base/'packages/character_generation/patch38/include/mtbx/character/game_space.hpp'
    if (source/'game_ai_live.hpp').exists():
        dest=tmp/space.relative_to(base)
        dest.parent.mkdir(parents=True,exist_ok=True)
        shutil.copyfile(space,dest)
    core=tmp/source.relative_to(base)
    (core/'hybrid_engine.hpp').write_text(engine,encoding='utf8')
    (core/'hybrid_project_session.hpp').write_text(new,encoding='utf8')
    deps=core/'project_dependencies.hpp'
    if deps.exists():
        deps.write_text(deps.read_text(encoding='utf8').replace('for (auto &component : path)','for (const auto &component : path)'),encoding='utf8')
    ai=core/'mtb_ai_intelligence.hpp'
    if ai.exists():
        data=ai.read_text(encoding="utf8")
        if "case sim_make::EngineId::Racing:" not in data and "case sim_make::EngineId::FPS:" not in data:
            data=inject(data,'  case sim_make::EngineId::Fighting:',"  case sim_make::EngineId::Racing:\n  case sim_make::EngineId::FPS:")
            ai.write_text(data,encoding="utf8")
    return core
