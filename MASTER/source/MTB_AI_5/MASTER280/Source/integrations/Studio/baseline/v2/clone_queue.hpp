#pragma once
#include "clone_workspace.hpp"
#include <map>
#include <chrono>
namespace mtb::clone {
struct QueueItem { fs::path relative; std::uintmax_t bytes; fs::file_time_type modified; };
struct QueuePoll { WorkspaceError workspace_error=WorkspaceError::none; std::error_code error; bool truncated=false; std::vector<QueueItem> ready; };
// Single-threaded polling; caller schedules polls and owns execution.
class FolderQueue {
 using Clock=std::chrono::steady_clock;
 struct Seen { QueueItem item; Clock::time_point since; bool emitted=false; };
 Workspace workspace_; std::map<fs::path,Seen> seen_;
public:
 explicit FolderQueue(Workspace w):workspace_(std::move(w)) {}
 QueuePoll poll(bool enabled, Clock::time_point now, Clock::duration settle=std::chrono::seconds(2), std::size_t limit=10000) {
  QueuePoll result;
  if(!enabled){seen_.clear();result.ready.clear();return result;}
  auto preview=preview_workspace(workspace_,limit);
  result.workspace_error=preview.error; result.error=preview.scan.error; result.truncated=preview.scan.truncated;
  if(result.workspace_error!=WorkspaceError::none||result.error||result.truncated){seen_.clear();result.ready.clear();return result;}
  std::map<fs::path,Seen> next;
  for(const auto& entry:preview.scan.entries){
   if(entry.kind==AssetKind::unknown) continue;
   auto path=workspace_.input/entry.relative;
   auto status=fs::symlink_status(path,result.error);
   if(result.error||!fs::is_regular_file(status)){seen_.clear();result.ready.clear();return result;}
   auto modified=fs::last_write_time(path,result.error);
   if(result.error){seen_.clear();result.ready.clear();return result;}
   QueueItem item{entry.relative,entry.bytes,modified};
   Seen state{item,now,false};
   auto old=seen_.find(entry.relative);
   if(old!=seen_.end()&&old->second.item.bytes==item.bytes&&old->second.item.modified==item.modified&&now>=old->second.since){
    state=old->second;
    if(!state.emitted&&now-state.since>=settle){result.ready.push_back(item);state.emitted=true;}
   }
   next.emplace(entry.relative,std::move(state));
  }
  seen_=std::move(next);return result;
 }
};
}
