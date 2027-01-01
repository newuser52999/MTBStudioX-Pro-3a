#pragma once
#include "mtbx.hpp"
#include <map>
#include <cstdint>
#include <limits>
namespace mtbx::core {
class ContactCache {
 using Key=std::pair<std::uint64_t,std::uint64_t>;
 struct Entry { std::uint64_t age; bool seen; };
 std::map<Key,Entry> entries;
 bool active=false;
public:
 void begin(){if(active)throw std::logic_error("frame active"); for(auto& [key,e]:entries)e.seen=false;active=true;}
 std::uint64_t touch(std::uint64_t a,std::uint64_t b){
 if(!active||a==b)throw std::invalid_argument("invalid contact");
 Key k{std::min(a,b),std::max(a,b)};
 auto& e=entries[k]; if(!e.seen){if(e.age<std::numeric_limits<std::uint64_t>::max())++e.age;e.seen=true;}return e.age;
 }
 void end(){if(!active)throw std::logic_error("no frame");for(auto i=entries.begin();i!=entries.end();)if(!i->second.seen)i=entries.erase(i);else ++i;active=false;}
 template<class F> void visit_ages(F f)const{
  if(active)throw std::logic_error("contact frame active");
  for(const auto& kv:entries)f(kv.first.first,kv.first.second,kv.second.age);
 }
 void restore_age(std::uint64_t a,std::uint64_t b,std::uint64_t age){
  if(active||!a||a>=b||!age||!entries.emplace(Key{a,b},Entry{age,true}).second)
    throw std::invalid_argument("contact checkpoint");
 }
 bool frame_active()const noexcept{return active;}
 std::size_t size()const noexcept{return entries.size();}
};
}
