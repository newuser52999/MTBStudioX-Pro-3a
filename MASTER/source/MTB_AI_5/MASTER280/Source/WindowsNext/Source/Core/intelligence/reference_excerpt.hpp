#pragma once
#include "local_learning_context.hpp"
namespace mtb::ai::local_llm_detail {
// Keep original byte offsets while matching the same ASCII tokens and stems as BM25.
// Track only the most recent occurrence of each query term in a 512-byte window.
inline std::string reference_excerpt(const std::string& text,const std::string& prompt) {
 constexpr std::size_t budget=768,span=512;
 if(text.size()<=budget)return text;
 std::vector<std::string> wanted;
 std::istringstream words(v2::learning_detail::normalize(prompt));
 std::string word;
 while(wanted.size()<32&&words>>word){
  if(word.size()<2||intelligence_detail::is_stopword(word))continue;
  const auto stem=v2::learning_detail::terms(word);
  if(!stem.empty()&&std::find(wanted.begin(),wanted.end(),stem.front())==wanted.end())
   wanted.push_back(stem.front());
 }
 std::vector<std::size_t> last(wanted.size(),std::string::npos);
 constexpr std::string_view letters="abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
 std::size_t start=0,best=0,pos=0;
 while(best<wanted.size()&&(pos=text.find_first_of(letters,pos))!=std::string::npos){
  const auto begin=pos;
  pos=std::min(text.size(),text.find_first_not_of(letters,begin));
  if(pos-begin<2||pos-begin>99)continue;
  const auto token=v2::learning_detail::terms(std::string_view(text).substr(begin,pos-begin));
  if(token.empty())continue;
  const auto it=std::find(wanted.begin(),wanted.end(),token.front());
  if(it==wanted.end())continue;
  last[static_cast<std::size_t>(it-wanted.begin())]=begin;
  std::size_t count=0,first=begin;
  for(auto offset:last)if(offset<=begin&&pos-offset<=span){
   ++count;
   first=std::min(first,offset);
  }
  if(count<=best)continue;
  best=count;
  const auto margin=(budget-(pos-first))/2;
  start=std::min(text.size()-budget,first>margin?first-margin:0);
 }
 while(start<text.size()&&(static_cast<unsigned char>(text[start])&0xc0)==0x80)++start;
 auto end=std::min(text.size(),start+budget);
 while(end<text.size()&&(static_cast<unsigned char>(text[end])&0xc0)==0x80)--end;
 // Long separator runs at the edges can bury the passage for small models.
 // Shorten only the displayed edges, leaving internal text and storage intact.
 auto excerpt=text.substr(start,end-start);
 constexpr std::string_view separators=".-=_*";
 if(!excerpt.empty()&&separators.find(excerpt.front())!=std::string_view::npos){
  const auto first=excerpt.find_first_not_of(excerpt.front());
  if(first!=std::string::npos&&first>=16)excerpt.replace(0,first," ... ");
 }
 if(!excerpt.empty()&&separators.find(excerpt.back())!=std::string_view::npos){
  const auto last=excerpt.find_last_not_of(excerpt.back());
  if(last!=std::string::npos&&excerpt.size()-last>16)excerpt.replace(last+1,std::string::npos," ... ");
 }
 return excerpt;
}

// The v1 direct record appends summary and evidence to its original body.
// Metadata hits must not displace the opening of a body that fits in full.
inline std::string saved_excerpt(const v2::KnowledgeEntry& e,const std::string& prompt){
 if(e.content.size()>768&&e.id.rfind("direct:",0)==0&&!e.tags.empty()){
  std::istringstream meta(e.tags.back());
  std::string marker,kind;
  std::size_t body=0,summary=0;
  if((meta>>marker>>kind>>body>>summary)&&marker=="mtb.direct.1"&&body&&body<=768&&summary<=4096&&
     body+summary+4<=e.content.size()&&e.content.compare(body,2,"\n\n")==0&&
     e.content.compare(body+2+summary,2,"\n\n")==0)
   return e.content.substr(0,body);
 }
 return reference_excerpt(e.content,prompt);
}
}
