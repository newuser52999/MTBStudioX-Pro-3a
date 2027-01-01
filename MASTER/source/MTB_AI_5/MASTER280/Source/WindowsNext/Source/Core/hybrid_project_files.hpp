#pragma once
#include "project_save_checks.hpp"
#include "save_control.hpp"
#include "utf8_path.hpp"
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <algorithm>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include <streambuf>
#include <memory>
#include <set>
#include <utility>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace mtb::sim_make {
namespace project_file_detail {
inline std::filesystem::path suffixed_path(const std::filesystem::path& base,const std::string& suffix) {
 auto result=base;
 result+=suffix;
 return result;
}
// Both save and manual recovery can rename the same staging and journal files.
// Acquire before inspecting them and release only after commit or rollback.
class ProjectWriteGuard {
#ifdef _WIN32
 HANDLE handle_=INVALID_HANDLE_VALUE;
#elif defined(__linux__)
 std::filesystem::path path_;
 int fd_=-1;
 bool created_=false;
#endif
 bool held_=false;
public:
 explicit ProjectWriteGuard(const std::filesystem::path& target) {
#ifdef _WIN32
  const auto path=suffixed_path(target,".saving");
  handle_=CreateFileW(path.c_str(),GENERIC_WRITE|DELETE,0,nullptr,CREATE_NEW,
                      FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
  held_=handle_!=INVALID_HANDLE_VALUE;
#elif defined(__linux__)
  // The kernel releases flock on process exit. A crash may leave the name,
  // so never treat the existence of a sidecar as proof of a live writer.
  path_=suffixed_path(target,".saving.linux");
  constexpr int flags=O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK;
  fd_=::open(path_.c_str(),flags|O_CREAT|O_EXCL,0600);
  created_=fd_>=0;
  if(!created_&&errno==EEXIST)fd_=::open(path_.c_str(),flags);
  if(fd_<0||::flock(fd_,LOCK_EX|LOCK_NB)!=0)return;
  // The previous owner may have unlinked the name between open and flock.
  // A lock on an old inode cannot serialize access through the new name.
  struct stat opened{},named{};
  held_=::fstat(fd_,&opened)==0&&S_ISREG(opened.st_mode)&&
        ::lstat(path_.c_str(),&named)==0&&opened.st_dev==named.st_dev&&opened.st_ino==named.st_ino;
#else
  (void)target;
  held_=true;
#endif
 }
 ProjectWriteGuard(const ProjectWriteGuard&)=delete;
 ProjectWriteGuard& operator=(const ProjectWriteGuard&)=delete;
 bool acquired()const{return held_;}
 ~ProjectWriteGuard(){
#ifdef _WIN32
  if(held_)CloseHandle(handle_);
#elif defined(__linux__)
  if(created_&&held_)::unlink(path_.c_str());
  if(fd_>=0)::close(fd_);
#endif
 }
};

// Saving and replaying an interrupted save both mutate these paths. Check
// them together before the first cleanup, even when backups are disabled.
struct StorageNameLess {
 bool operator()(const std::filesystem::path& a,const std::filesystem::path& b)const{
#ifdef _WIN32
  return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_LESS_THAN;
#else
  return a.native()<b.native();
#endif
 }
};
inline bool project_storage_available(const std::filesystem::path& target,unsigned depth,
                                      const HybridProjectSession* session){
 namespace fs=std::filesystem;
 std::set<fs::path,StorageNameLess> names;
 const bool check_assets=session&&!session->assets().records().empty();
 const auto check=[&](const fs::path& path,bool scratch,bool& present){
  if(check_assets)names.insert(path.filename());
  std::error_code ec;
  const auto st=fs::symlink_status(path,ec);
  present=st.type()!=fs::file_type::not_found;
  if(!present)return true;
  if(ec||fs::is_symlink(st))return false;
  // Cleanup may make a staging file writable. It must not change
  // permissions on a second name for the same file.
  return !scratch||!fs::is_regular_file(st)||(fs::hard_link_count(path,ec)==1&&!ec);
 };
 bool journal=false,evicted=false,exists=false;
 if(!check(target,false,exists)||
    !check(suffixed_path(target,".tmp"),true,exists)||
    !check(suffixed_path(target,".bak.tmp"),true,exists)||
    !check(suffixed_path(target,".bak.evicting"),true,evicted)||
    !check(suffixed_path(target,".bak.journal"),true,journal))return false;
 if((depth||journal)&&!check(suffixed_path(target,".bak.journal.tmp"),true,exists))return false;
 // A previous save may have used a different backup depth.
 const unsigned slots=journal||(evicted&&!depth)?20u:depth;
 for(unsigned i=1;i<=slots;++i)
  if(!check(suffixed_path(target,".bak"+std::to_string(i)),true,exists))return false;
 if(!check_assets)return true;
 // Guard both the destination layout and the currently bound directory.
 // Save As can target a source in a subdirectory of the open project.
 const auto& root=session->media_timeline().audio_root();
 const auto parent=target.has_parent_path()?target.parent_path():fs::path(".");
 for(const auto& item:session->assets().records()){
  try{
   const auto relative=mtb::utf8_path(item.relative_source);
   auto name=relative.filename();
#ifdef _WIN32
   auto native=name.native();
   while(!native.empty()&&(native.back()==L'.'||native.back()==L' '))native.pop_back();
   name=std::move(native);
#endif
   if(!names.count(name))continue;
   if(!relative.has_parent_path())return false;
   if(!root.empty()){
    std::error_code ec;
    if(fs::equivalent(root/relative.parent_path(),parent,ec))return false;
    if(ec&&ec!=std::errc::no_such_file_or_directory)return false;
   }
  }catch(const fs::filesystem_error&){return false;}
 }
 return true;
}


inline bool is_valid_journal_suffix(const std::string& suffix) {
 if(suffix==".bak.tmp"||suffix==".bak.evicting")return true;
 if(suffix.rfind(".bak",0)!=0||suffix.size()<=4||suffix[4]=='0')return false;
 unsigned index=0;
 for(std::size_t i=4;i<suffix.size();++i){
  if(suffix[i]<'0'||suffix[i]>'9')return false;
  index=index*10+static_cast<unsigned>(suffix[i]-'0');
  if(index>20)return false;
 }
 return index>=1&&index<=20;
}
inline bool check_regular_file(const std::filesystem::path& path,bool& exists_out) {
 std::error_code ec;
 const bool found=std::filesystem::exists(path,ec);
 if(ec)return false;
 if(!found){exists_out=false;return true;}
 const bool regular=std::filesystem::is_regular_file(path,ec);
 if(ec||!regular)return false;
 exists_out=true;
 return true;
}
inline bool remove_staging_file(const std::filesystem::path& path) {
 bool exists=false;
 if(!check_regular_file(path,exists))return false;
 if(!exists)return true;
 std::error_code ec;
 std::filesystem::permissions(path,std::filesystem::perms::owner_write,std::filesystem::perm_options::add,ec);
 ec.clear();
 std::filesystem::remove(path,ec);
 return !ec;
}
inline bool replace_file(const std::filesystem::path& from,const std::filesystem::path& to) {
#ifdef _WIN32
 return MoveFileExW(from.c_str(),to.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
#else
 std::error_code ec;std::filesystem::rename(from,to,ec);return !ec;
#endif
}
inline bool write_verified_text_file(const std::filesystem::path& path,const std::string& contents) {
 if(contents.empty()||!remove_staging_file(path))return false;
 {
  std::ofstream out(path,std::ios::binary|std::ios::trunc);
  if(!out||!out.is_open())return false;
  out.write(contents.data(),static_cast<std::streamsize>(contents.size()));
  out.flush();
  const bool flushed=static_cast<bool>(out);
  out.close();
  if(!flushed||out.fail()){
   remove_staging_file(path);
   return false;
  }
 }
 std::error_code ec;
 if(!std::filesystem::is_regular_file(path,ec)||ec){
  remove_staging_file(path);
  return false;
 }
 const auto file_sz=std::filesystem::file_size(path,ec);
 if(ec||file_sz!=contents.size()){
  remove_staging_file(path);
  return false;
 }
 return true;
}
inline bool write_verified_temp(const std::filesystem::path& temp,const HybridProjectSession& session) {
 if(!remove_staging_file(temp))return false;
 {
  std::ofstream out(temp,std::ios::binary|std::ios::trunc);
  if(!out||!out.is_open())return false;
  if(!save_project(out,session)){
   out.close();
   remove_staging_file(temp);
   return false;
  }
  out.flush();
  const bool flushed=static_cast<bool>(out);
  out.close();
  if(!flushed||out.fail()){
   remove_staging_file(temp);
   return false;
  }
 }
 std::error_code ec;
 if(!std::filesystem::is_regular_file(temp,ec)||ec){
  remove_staging_file(temp);
  return false;
 }
 const auto temp_size=std::filesystem::file_size(temp,ec);
 if(ec||temp_size==0||!readable_snapshot(temp)){
  remove_staging_file(temp);
  return false;
 }
 return true;
}

struct BackupMove {
 std::string from_suffix;
 std::string to_suffix;
};

enum class JournalPhase {
 Rotating,
 RollbackPending,
 Committed
};

inline std::string format_journal(JournalPhase phase,const std::vector<BackupMove>& moves) {
 std::ostringstream out;
 const char* phase_name="ROTATING";
 if(phase==JournalPhase::RollbackPending)phase_name="ROLLBACK_PENDING";
 else if(phase==JournalPhase::Committed)phase_name="COMMITTED";
 out<<"MTBBACKUP_JOURNAL 1\n"<<phase_name<<' '<<moves.size()<<'\n';
 for(const auto& move:moves){
  out<<std::quoted(move.from_suffix)<<' '<<std::quoted(move.to_suffix)<<'\n';
 }
 return out.str();
}

inline bool write_journal(const std::filesystem::path& journal_path,JournalPhase phase,
                          const std::vector<BackupMove>& moves) {
 const auto tmp_journal=suffixed_path(journal_path,".tmp");
 const std::string payload=format_journal(phase,moves);
 if(!write_verified_text_file(tmp_journal,payload)||!save::io::flush(tmp_journal))return false;
 if(!replace_file(tmp_journal,journal_path)||!save::io::flush(journal_path.parent_path(),true)){
  remove_staging_file(tmp_journal);
  return false;
 }
 return true;
}

inline bool read_journal(const std::filesystem::path& journal_path,JournalPhase& phase_out,
                         std::vector<BackupMove>& moves_out) {
 bool exists=false;
 if(!check_regular_file(journal_path,exists)||!exists)return false;
 std::error_code ec;
 const auto sz=std::filesystem::file_size(journal_path,ec);
 if(ec||sz==0||sz>65536)return false;
 std::ifstream in(journal_path,std::ios::binary);
 if(!in||!in.is_open())return false;
 std::string magic,phase_text;
 unsigned version=0;
 std::size_t count=0;
 if(!(in>>magic>>version>>phase_text>>count)||magic!="MTBBACKUP_JOURNAL"||version!=1||count>25)return false;
 if(phase_text=="ROTATING")phase_out=JournalPhase::Rotating;
 else if(phase_text=="ROLLBACK_PENDING")phase_out=JournalPhase::RollbackPending;
 else if(phase_text=="COMMITTED")phase_out=JournalPhase::Committed;
 else return false;
 std::vector<BackupMove> parsed;
 parsed.reserve(count);
 for(std::size_t i=0;i<count;++i){
  BackupMove move;
  if(!(in>>std::quoted(move.from_suffix)>>std::quoted(move.to_suffix)))return false;
  if(!is_valid_journal_suffix(move.from_suffix)||!is_valid_journal_suffix(move.to_suffix)||
     move.from_suffix==move.to_suffix)return false;
  parsed.push_back(std::move(move));
 }
 in>>std::ws;
 if(!in.eof())return false;
 moves_out=std::move(parsed);
 return true;
}

// The journal precedes the first rename. Each source exists initially and
// each destination is either empty or vacated by an earlier move. Match the
// observed slots before undoing anything, including for sparse backup sets.
inline bool retain_completed_moves(const std::filesystem::path& target,std::vector<BackupMove>& moves) {
 std::set<std::string> expected,slots,observed;
 for(const auto& move:moves){
  if(!expected.insert(move.from_suffix).second)return false;
  slots.insert(move.from_suffix);
  slots.insert(move.to_suffix);
 }
 for(const auto& suffix:slots){
  bool exists=false;
  if(!check_regular_file(suffixed_path(target,suffix),exists))return false;
  if(exists)observed.insert(suffix);
 }
 std::size_t completed=0;
 bool matched=false;
 for(std::size_t i=0;;++i){
  if(expected==observed){
   if(matched)return false;
   matched=true;
   completed=i;
  }
  if(i==moves.size())break;
  if(!expected.erase(moves[i].from_suffix)||!expected.insert(moves[i].to_suffix).second)return false;
 }
 if(!matched)return false;
 moves.resize(completed);
 return true;
}

inline bool undo_moves_checked(const std::filesystem::path& target,const std::vector<BackupMove>& executed,
                               std::vector<BackupMove>& remaining_out) {
 remaining_out.clear();
 std::size_t un_reverted=executed.size();
 while(un_reverted>0){
  const auto& move=executed[un_reverted-1];
  const auto from=suffixed_path(target,move.from_suffix);
  const auto to=suffixed_path(target,move.to_suffix);
  bool to_exists=false,from_exists=false;
  if(!check_regular_file(to,to_exists)||!check_regular_file(from,from_exists))break;
  if(to_exists&&!from_exists){
   std::error_code ec;
   std::filesystem::rename(to,from,ec);
   if(ec)break;
  } else if(to_exists&&from_exists){
   break;
  } else if(!to_exists&&!from_exists&&move.from_suffix!=".bak.tmp"){
   break;
  }
  --un_reverted;
 }
 if(un_reverted>0){
  remaining_out.assign(executed.begin(),executed.begin()+static_cast<std::ptrdiff_t>(un_reverted));
  return false;
 }
 return true;
}

template<class Destination>
inline bool retain_unique_snapshot(const std::filesystem::path& source,Destination destination){
 // Search through gaps before using a free slot. A previous attempt may
 // have verified the copy but stopped before removing the original.
 std::filesystem::path available;
 for(unsigned i=1;i<=preserved_slots;++i){
  const auto copy=destination(i);
  std::error_code ec;
  const auto status=std::filesystem::symlink_status(copy,ec);
  if(status.type()==std::filesystem::file_type::not_found){
   if(available.empty())available=copy;
  }else if(!ec&&std::filesystem::is_regular_file(status)&&identical_files(source,copy)){
   return true;
  }
 }
 if(available.empty())return false;
 std::error_code ec;
 if(!std::filesystem::copy_file(source,available,std::filesystem::copy_options::none,ec)||
    ec||!identical_files(source,available))return false;
 // Retain chronology for the recovery list when the filesystem permits.
 const auto modified=std::filesystem::last_write_time(source,ec);
 if(!ec)std::filesystem::last_write_time(available,modified,ec);
 return true;
}

inline bool retain_damaged_snapshot(const std::filesystem::path& source){
 return retain_unique_snapshot(source,[&](unsigned i){
  return suffixed_path(source,".damaged."+std::to_string(i));
 });
}

// A stranded backup may be the last readable revision after a missing
// or damaged primary. Use the existing recovery picker namespace rather
// than inventing a second owner for ".bak.tmp" or ".bak.evicting".
inline bool retire_stranded_backup(const std::filesystem::path& target,
                                   const std::filesystem::path& source){
 bool exists=false;
 if(!check_regular_file(source,exists))return false;
 if(!exists)return true;
 if(identical_files(source,target)||!readable_snapshot(source))return remove_staging_file(source);

 const auto temp=suffixed_path(target,".tmp");
 return retain_unique_snapshot(source,[&](unsigned i){return interrupted_path(temp,i);})&&
        remove_staging_file(source);
}

inline bool recover_evicted_without_journal(const std::filesystem::path& target,unsigned count) {
 const auto evicted=suffixed_path(target,".bak.evicting");
 bool evicted_exists=false;
 if(!check_regular_file(evicted,evicted_exists))return false;
 if(!evicted_exists)return true;
 const unsigned scan_limit=(count>0&&count<=20)?count:20u;
 std::vector<bool> slot_exists(scan_limit+1,false);
 for(unsigned i=1;i<=scan_limit;++i){
  bool exists=false;
  if(!check_regular_file(suffixed_path(target,".bak"+std::to_string(i)),exists))return false;
  slot_exists[i]=exists;
 }
 unsigned gap=0;
 for(unsigned i=1;i<=scan_limit;++i){
  if(!slot_exists[i]){gap=i;break;}
 }
 if(gap==0){
  return retire_stranded_backup(target,evicted);
 }
 unsigned tail=gap;
 while(tail<scan_limit&&slot_exists[tail+1])++tail;
 std::vector<BackupMove> recovery_moves;
 for(unsigned i=gap;i<tail;++i){
  recovery_moves.push_back({".bak"+std::to_string(i+1),".bak"+std::to_string(i)});
 }
 recovery_moves.push_back({".bak.evicting",".bak"+std::to_string(tail)});
 std::vector<BackupMove> done;
 for(const auto& move:recovery_moves){
  std::error_code ec;
  std::filesystem::rename(suffixed_path(target,move.from_suffix),suffixed_path(target,move.to_suffix),ec);
  if(ec){
   std::vector<BackupMove> ignored;
   undo_moves_checked(target,done,ignored);
   return false;
  }
  done.push_back(move);
 }
 return true;
}

// A complete unpublished V9 save can be the user's only copy of an edit.
// Keep it outside backup rotation before either recovery or save removes it.
inline bool keep_unpublished_project(const std::filesystem::path& temp,const std::filesystem::path& target) {
 // A link back to temp stops being a recovery copy as soon as temp is removed.
 return !readable_snapshot(temp)||identical_files(temp,target)||
        retain_unique_snapshot(temp,[&](unsigned i){return interrupted_path(temp,i);});
}

inline bool recover_interrupted_backups(const std::filesystem::path& target,unsigned count) {
 if(target.empty()||count>20)return false;
 const auto journal_path=suffixed_path(target,".bak.journal");
 const auto staged_copy=suffixed_path(target,".bak.tmp");
 const auto evicted_backup=suffixed_path(target,".bak.evicting");
 const auto temp_project=suffixed_path(target,".tmp");
 bool journal_exists=false;
 if(!check_regular_file(journal_path,journal_exists))return false;
 if(journal_exists){
  JournalPhase phase=JournalPhase::Rotating;
  std::vector<BackupMove> moves;
  if(!read_journal(journal_path,phase,moves))return false;
  bool temp_exists=false;
  if(!check_regular_file(temp_project,temp_exists))return false;
  // A cleanup between the crash and reopen can remove the unpublished
  // temp. Locate the old primary in the rotation before retiring history.
  // In a completed rotation its copy has moved from .bak.tmp to .bak1.
  bool published=phase==JournalPhase::Committed;
  if(phase==JournalPhase::Rotating&&!temp_exists){
   bool staged=false;
   if(!check_regular_file(staged_copy,staged))return false;
   const bool planned_copy=!moves.empty()&&moves.back().from_suffix==".bak.tmp"&&
                           moves.back().to_suffix==".bak1";
   const auto previous=staged?staged_copy:suffixed_path(target,".bak1");
   published=!planned_copy||!readable_snapshot(target)||!identical_files(previous,target);
   // When the primary still matches, run the normal checked rollback.
   // The observed layout must match exactly one prefix of the plan.
  }
  if(published){
   // A missing temp alone does not prove the primary survived publication.
   if(readable_snapshot(target)){
    if(!remove_staging_file(evicted_backup))return false;
   }else if(!retire_stranded_backup(target,evicted_backup))return false;
   if(!retire_stranded_backup(target,staged_copy))return false;
   return remove_staging_file(journal_path);
  }
  std::vector<BackupMove> remaining;
  if(!retain_completed_moves(target,moves))return false;
  if(temp_exists&&!keep_unpublished_project(temp_project,target))return false;
  if(!undo_moves_checked(target,moves,remaining)){
   write_journal(journal_path,JournalPhase::RollbackPending,remaining);
   return false;
  }
  // Retire the plan while its original slot layout is still recognizable.
  // A crash after this point leaves only ordinary staging files.
  if(!remove_staging_file(journal_path))return false;
  return retire_stranded_backup(target,staged_copy)&&remove_staging_file(temp_project);
 }
 if(!recover_evicted_without_journal(target,count))return false;
 return retire_stranded_backup(target,staged_copy);
}

// V9 stores skeletons and animation states by character ID. Their iteration
// order can change after loading, even on a project with no edits. Compare
// what a fresh reopen would write with the verified temp. Keep the original
// bytes if they already load as the requested state. Never use this weaker
// comparison to verify a copy, a rollback or a damaged file.
class SnapshotComparison final:public std::streambuf {
 std::ifstream& expected_;
 char written_[8192];
 bool compare(){
  const auto count=pptr()-pbase();
  char bytes[sizeof written_];
  if(count&&(!expected_.read(bytes,count)||!std::equal(pbase(),pptr(),bytes)))return false;
  setp(written_,written_+sizeof written_);
  return true;
 }
 int_type overflow(int_type ch)override{
  if(!compare())return traits_type::eof();
  if(!traits_type::eq_int_type(ch,traits_type::eof())){
   *pptr()=traits_type::to_char_type(ch);
   pbump(1);
  }
  return traits_type::not_eof(ch);
 }
public:
 explicit SnapshotComparison(std::ifstream& input):expected_(input){
  setp(written_,written_+sizeof written_);
 }
 bool complete(){
  return compare()&&expected_.peek()==traits_type::eof()&&expected_.eof()&&!expected_.bad();
 }
};

inline bool same_reopened_scene(const std::filesystem::path& target,
                                const std::filesystem::path& temp,
                                const HybridProjectSession& session){
 if(session.character_skeletons().size()<2&&session.stored_character_animations().size()<2)return false;
 std::error_code ec;
 const auto length=std::filesystem::file_size(target,ec);
 if(ec||length>project_limit||std::filesystem::file_size(temp,ec)!=length||ec)return false;
 std::ifstream source(target,std::ios::binary),expected(temp,std::ios::binary);
 constexpr char header[]="MTBHYBRID 9\n";
 char prefix[sizeof header-1];
 if(!expected||!source.read(prefix,sizeof prefix)||
    !std::equal(prefix,prefix+sizeof prefix,header)||!source.seekg(0))return false;
 auto previous=std::make_unique<HybridProjectSession>();
 if(!load_project(source,*previous)||source.bad())return false;
 SnapshotComparison match(expected);
 std::ostream out(&match);
 return save_project(out,*previous)&&match.complete();
}

// A full chain may contain duplicate checkpoints from an earlier writer
// or a manual restore. Ignore the final slot here as it's already the default
// eviction. Use file size only to skip comparisons, never as proof of identity.
inline unsigned redundant_backup(const std::filesystem::path& target,unsigned count){
 struct Snapshot {std::filesystem::path path;std::uintmax_t size;};
 std::vector<Snapshot> earlier;
 for(unsigned i=1;i<count;++i){
  auto file=suffixed_path(target,".bak"+std::to_string(i));
  std::error_code ec;
  const auto size=std::filesystem::file_size(file,ec);
  if(ec)continue;
  for(const auto& previous:earlier)
   if(previous.size==size&&identical_files(previous.path,file))return i;
  earlier.push_back({std::move(file),size});
 }
 return count;
}


struct BackupRotationTransaction {
 std::filesystem::path target;
 unsigned count=0;
 std::filesystem::path staged_copy{};
 std::filesystem::path evicted_backup{};
 std::filesystem::path journal_path{};
 std::vector<BackupMove> executed_moves{};
 bool has_staged_copy=false;
 bool has_evicted=false;
 bool has_journal=false;
 bool rollback_succeeded=true;

 bool plan_moves(std::vector<BackupMove>& planned,std::filesystem::path* damaged=nullptr) {
  if(damaged)damaged->clear();
  planned.clear();
  if(!count)return true;
  std::error_code ec;
  const auto target_size=std::filesystem::file_size(target,ec);
  if(ec)return false;
  unsigned used=0;
  while(used<count){
   const auto suffix=".bak"+std::to_string(used+1);
   const auto slot=suffixed_path(target,suffix);
   bool exists=false;
   if(!check_regular_file(slot,exists))return false;
   if(!exists)break; // Leave older files beyond a gap in place.
   // After a restore the primary can already be in the backup chain.
   // Reuse that slot through the normal journal instead of discarding
   // a distinct older scene. Equal sizes alone do not identify a copy.
   if(std::filesystem::file_size(slot,ec)==target_size&&!ec&&identical_files(target,slot)){
    planned.push_back({suffix,".bak.evicting"});
    break;
   }
   if(ec)return false;
   if(used+1==count){
    // Only parse the chain if a distinct revision would be discarded.
    // The journal still records exactly one eviction and a prefix shift.
    bool all_readable=true;
    for(unsigned i=1;i<=count;++i){
     const auto path=suffixed_path(target,".bak"+std::to_string(i));
     if(readable_snapshot(path))continue;
     all_readable=false;
     if(damaged)*damaged=path;
     used=i-1;
     break;
    }
    if(all_readable&&count>2)used=redundant_backup(target,count)-1;
    planned.push_back({".bak"+std::to_string(used+1),".bak.evicting"});
    break;
   }
   ++used;
  }
  for(unsigned i=used;i>0;--i){
   planned.push_back({".bak"+std::to_string(i),".bak"+std::to_string(i+1)});
  }
  planned.push_back({".bak.tmp",".bak1"});
  return true;
 }

 bool stage_and_rotate() {
  if(!recover_interrupted_backups(target,count))return false;
  if(!count)return true;
  bool target_exists=false;
  if(!check_regular_file(target,target_exists))return false;
  if(!target_exists)return true;
  staged_copy=suffixed_path(target,".bak.tmp");
  evicted_backup=suffixed_path(target,".bak.evicting");
  journal_path=suffixed_path(target,".bak.journal");
  std::vector<BackupMove> planned;
  std::filesystem::path damaged;
  if(!plan_moves(planned,&damaged))return false;
  // Finish and verify the rescue before the first rename. A retry after
  // rollback can reuse the same copy even if earlier slots became free.
  if(!damaged.empty()&&!retain_damaged_snapshot(damaged))return false;
  std::error_code ec;
  const auto expected_size=std::filesystem::file_size(target,ec);
  if(ec)return false;
  if(!std::filesystem::copy_file(target,staged_copy,std::filesystem::copy_options::overwrite_existing,ec)||ec){
   remove_staging_file(staged_copy);
   return false;
  }
  has_staged_copy=true;
  const auto copied_size=std::filesystem::file_size(staged_copy,ec);
  if(ec||copied_size!=expected_size||!identical_files(target,staged_copy)||!save::io::flush(staged_copy)){
   remove_staging_file(staged_copy);
   has_staged_copy=false;
   return false;
  }
  if(!write_journal(journal_path,JournalPhase::Rotating,planned)){
   remove_staging_file(staged_copy);
   has_staged_copy=false;
   return false;
  }
  has_journal=true;
  for(const auto& move:planned){
   std::filesystem::rename(suffixed_path(target,move.from_suffix),suffixed_path(target,move.to_suffix),ec);
   if(ec){
    rollback();
    return false;
   }
   if(move.to_suffix==".bak.evicting")has_evicted=true;
   executed_moves.push_back(move);
  }
  return true;
 }
 bool rollback() {
  std::vector<BackupMove> remaining;
  rollback_succeeded=undo_moves_checked(target,executed_moves,remaining);
  if(!rollback_succeeded){
   if(has_journal&&!remaining.empty()){
    write_journal(journal_path,JournalPhase::RollbackPending,remaining);
   }
   executed_moves=std::move(remaining);
   return false;
  }
  executed_moves.clear();
  bool cleanup_ok=true;
  if(has_staged_copy){
   cleanup_ok=remove_staging_file(staged_copy)&&cleanup_ok;
   has_staged_copy=false;
  }
  if(has_journal){
   cleanup_ok=remove_staging_file(journal_path)&&cleanup_ok;
   has_journal=false;
  }
  has_evicted=false;
  rollback_succeeded=cleanup_ok;
  return cleanup_ok;
 }
 bool commit() {
  executed_moves.clear();
  has_staged_copy=false;
  bool ok=true;
  if(has_journal&&has_evicted){
   write_journal(journal_path,JournalPhase::Committed,{});
  }
  if(has_evicted){
   ok=remove_staging_file(evicted_backup)&&ok;
   if(ok)has_evicted=false;
  }
  if(has_journal&&!has_evicted){
   ok=remove_staging_file(journal_path)&&ok;
   if(ok)has_journal=false;
  }
  return ok;
 }
};

inline bool rotate_backups(const std::filesystem::path& target,unsigned count) {
 BackupRotationTransaction tx{target,count};
 if(!tx.stage_and_rotate())return false;
 return tx.commit();
}
}

inline bool recover_project_backups(const std::filesystem::path& target,unsigned backup_count=3) {
 if(target.empty()||backup_count>20)return false;
 project_file_detail::ProjectWriteGuard guard(target);
 return guard.acquired()&&project_file_detail::project_storage_available(target,backup_count,nullptr)&&
        project_file_detail::recover_interrupted_backups(target,backup_count);
}

inline bool save_project_file_locked(const std::filesystem::path& target,
                              const HybridProjectSession& session,unsigned backup_count,
                              const project_file_detail::ProjectWriteGuard& guard,save::Control* progress=nullptr) {
 if(target.empty()||!session.open()||backup_count>20)return false;
 auto saved=[&](){
  session.media_timeline().bind_audio_root(target.has_parent_path()?target.parent_path():std::filesystem::path("."));
  return true;
 };
 bool target_exists=false;
 std::error_code ec;
 const auto parent=target.parent_path();
 if(!parent.empty()){
  std::filesystem::create_directories(parent,ec);
  if(ec)return false;
 }
 if(!guard.acquired()||!project_file_detail::project_storage_available(target,backup_count,&session))return false;
 if(!project_file_detail::check_regular_file(target,target_exists))return false;
#ifndef _WIN32
 // POSIX rename can replace a read-only file in a writable directory.
 // Respect explicit read-only project permissions before rotating backups.
 if(target_exists){
  using P=std::filesystem::perms;
  auto permissions=std::filesystem::status(target,ec).permissions();
  if(ec||(permissions&(P::owner_write|P::group_write|P::others_write))==P::none)return false;
 }
#endif
 const auto temp=project_file_detail::suffixed_path(target,".tmp");
 if(!project_file_detail::recover_interrupted_backups(target,backup_count))return false;
 if(!project_file_detail::keep_unpublished_project(temp,target))return false;
 if(!project_file_detail::write_verified_temp(temp,session))return false;
 if(!save::io::flush(temp)||!save::io::flush(parent,true)){
  project_file_detail::remove_staging_file(temp);
  if(progress)progress->fail(save::Fault::Sync);
  return false;
 }
 if(target_exists&&backup_count){
  const auto first=project_file_detail::suffixed_path(target,".bak1");
  // Keep the first redundant safety copy, then retain distinct checkpoints.
  if((project_file_detail::identical_files(temp,target)||
      project_file_detail::same_reopened_scene(target,temp,session))&&
     project_file_detail::readable_snapshot(first))
   return project_file_detail::remove_staging_file(temp)&&saved();
  if(!project_file_detail::readable_snapshot(target)){
   if(!project_file_detail::retain_damaged_snapshot(target)){
    project_file_detail::remove_staging_file(temp);
    return false;
   }
   backup_count=0;
  }
 }
 project_file_detail::BackupRotationTransaction backup_tx{target,backup_count};
 if(!backup_tx.stage_and_rotate()){
  project_file_detail::remove_staging_file(temp);
  return false;
 }
 if(!save::io::flush(parent,true)||!project_file_detail::replace_file(temp,target)){
  const bool rolled_back=backup_tx.rollback();
  project_file_detail::remove_staging_file(temp);
  (void)rolled_back;
  return false;
 }
 // Once the rename succeeds a rollback of copied assets would break the
 // published manifest. Report durability separately from publication.
 if(progress)progress->published=true;
 bool synced=save::io::flush(parent,true);
 if(synced)synced=backup_tx.commit()&&save::io::flush(parent,true);
 if(!synced&&progress)progress->fail(save::Fault::Sync);
 return saved();
}

inline bool save_project_file(const std::filesystem::path& target,
                              const HybridProjectSession& session,unsigned backup_count=3) {
 if(target.empty()||!session.open()||backup_count>20)return false;
 std::error_code ec;
 if(target.has_parent_path())std::filesystem::create_directories(target.parent_path(),ec);
 if(ec)return false;
 project_file_detail::ProjectWriteGuard guard(target);
 return save_project_file_locked(target,session,backup_count,guard);
}

inline bool load_project_file(const std::filesystem::path& source,HybridProjectSession& destination,
                              std::uintmax_t max_bytes=64ull*1024ull*1024ull) {
 if(source.empty()||!max_bytes)return false;
 bool source_exists=false;
 if(!project_file_detail::check_regular_file(source,source_exists)||!source_exists)return false;
 std::error_code ec;
 const auto size=std::filesystem::file_size(source,ec);
 if(ec||size==0||size>max_bytes)return false;
 std::ifstream in(source,std::ios::binary);
 if(!in||!in.is_open())return false;
 if(!load_project(in,destination))return false;
 destination.media_timeline().bind_audio_root(source.has_parent_path()?source.parent_path():std::filesystem::path("."));
 return true;
}

inline std::vector<std::filesystem::path> collect_project_recovery_candidates(
    const std::filesystem::path& primary,unsigned max_backups=3,bool include_autosave=true) {
 std::vector<std::filesystem::path> candidates;
 if(primary.empty()||max_backups>20)return candidates;
 // Keep the existing primary/backup preference. Add complete interrupted
 // writes as fallbacks within their respective autosave or manual chain.
 auto add_interrupted=[&](const auto& path){
  project_file_detail::visit_interrupted(path,[&](const auto& copy){
   std::error_code ec;
   if(std::filesystem::is_regular_file(std::filesystem::symlink_status(copy,ec))&&!ec)
    candidates.push_back(copy);
  });
 };
 if(include_autosave){
  const auto autosave=project_file_detail::suffixed_path(primary,".autosave.mtbx");
  candidates.push_back(autosave);
  for(unsigned i=1;i<=max_backups;++i){
   candidates.push_back(project_file_detail::suffixed_path(autosave,".bak"+std::to_string(i)));
  }
  add_interrupted(autosave);
 }
 candidates.push_back(primary);
 for(unsigned i=1;i<=max_backups;++i){
  candidates.push_back(project_file_detail::suffixed_path(primary,".bak"+std::to_string(i)));
 }
 add_interrupted(primary);
 return candidates;
}

inline bool load_first_valid_project_file(
    const std::vector<std::filesystem::path>& candidates,HybridProjectSession& destination,
    std::filesystem::path* loaded_path_out=nullptr,std::uintmax_t max_bytes=64ull*1024ull*1024ull) {
 if(loaded_path_out)loaded_path_out->clear();
 if(candidates.empty()||!max_bytes)return false;
 for(const auto& candidate:candidates){
  HybridProjectSession staged;
  if(load_project_file(candidate,staged,max_bytes)){
   destination=std::move(staged);
   if(loaded_path_out)*loaded_path_out=candidate;
   return true;
  }
 }
 return false;
}

} // namespace mtb::sim_make