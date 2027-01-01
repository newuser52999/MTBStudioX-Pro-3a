#include "clone_prompt.hpp"
#include <cassert>
using namespace mtb::clone;
int main() {
 PromptPlan p; p.request.source="input"; p.request.destination="output";
 ProviderRequest c{Mode::AI,true,true,true,true};
 assert(prepare_prompt(p,c).provider==Provider::native);
 p.instructions.push_back({Intent::redesign,"stage","new layout"});
 assert(prepare_prompt(p,c).error==PromptError::none);
 p.request.mode=Mode::AI;
 assert(prepare_prompt(p,c).provider==Provider::local_ai);
 c.local_ai_ready=false;
 assert(prepare_prompt(p,c).error==PromptError::unavailable_provider);
 p.request.allow_online=true;
 assert(prepare_prompt(p,c).provider==Provider::online_ai);
 c.online_allowed=false;
 assert(prepare_prompt(p,c).provider==Provider::none);
 p.request.mode=Mode::Hybrid;
 assert(prepare_prompt(p,c).provider==Provider::native);
 p.instructions[0].target.clear();
 assert(prepare_prompt(p,c).error==PromptError::invalid_instruction);
 p.instructions[0].target="stage";
 p.instructions[0].intent=static_cast<Intent>(99);
 assert(prepare_prompt(p,c).error==PromptError::invalid_instruction);
 p.instructions.clear(); p.request.prompt.assign(16385,'x');
 assert(prepare_prompt(p,c).error==PromptError::too_large);
 p.request.prompt.clear(); p.request.scope=Scope::Selective;
 assert(prepare_prompt(p,c).error==PromptError::invalid_request);
 p.request.selection.push_back("stage");
 assert(prepare_prompt(p,c).error==PromptError::none);
}
