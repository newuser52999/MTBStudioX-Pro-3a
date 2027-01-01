// © 2026 MTBSTUDIOX
#include "preservation.hpp"
#include <charconv>
#include <set>
#include <iomanip>
#include <iostream>
namespace p = mtb::save::preserve;
namespace fs = std::filesystem;
namespace {
template <class T> T number(const std::string &x) {
  T result{};
  auto end = x.data() + x.size();
  auto r = std::from_chars(x.data(), end, result);
  if (r.ec != std::errc{} || r.ptr != end)
    throw p::Error("invalid number");
  return result;
}
} // namespace
#ifdef _WIN32
int wmain(int argc, wchar_t **argv)
#else
int main(int argc, char **argv)
#endif
    try {

  auto arg = [&](int i) { return mtb::path_utf8(fs::path(argv[i])); };
  // Rebase only into a new folder from a verified V9 source and a private
  // ReEdit result. The original index and source are never rewritten.
  if(argc>=7 && fs::path(argv[1])=="studio-revision"){
    auto src=p::open(fs::absolute(argv[2]),false);
    auto next=std::make_unique<mtb::save::Engine>();
    if(!next->load_project_file(fs::absolute(argv[3])))throw p::Error("V9 edit rejected");
    auto& a=src.engine->project().assets();
    auto& b=next->project().assets();
    if(a.records().size()!=b.records().size())throw p::Error("catalogue drift");
    std::set<std::string> allowed;
    for(int i=6;i<argc;++i)allowed.insert(arg(i));
    auto& nodes=src.edits.nodes;
    p::Id id=1;
    while(nodes.count(id))++id;
    auto& event=nodes[id];
    event.kind=p::Kind::ReEdit;
    event.name=arg(5);
    event.values={1.0};
    for(auto& r:a.records()){
      auto item=b.find(r.id);
      if(!item || item->relative_source!=r.relative_source || item->kind!=r.kind ||
         item->engine!=r.engine || item->state!=r.state || item->logical_name!=r.logical_name)
        throw p::Error("catalogue identity changed");
      if(r.content_hash!=item->content_hash){
        if(r.id==p::indexId || !allowed.erase(r.relative_source) || item->content_hash.rfind("sha256:",0)!=0)
          throw p::Error("selection mismatch");
        event.assets.push_back(r.id);
      }
    }
    if(!allowed.empty() || event.assets.empty())throw p::Error("selection not applied");
    if(src.sealed && !b.remove(p::indexId))throw p::Error("index detach failed");
    p::publish(*next,src.edits,argv[4]);
    return 0;
  }
  if (argc == 3 && fs::path(argv[1]) == "list") {
    auto project = p::open(argv[2]);
    std::cout << std::setprecision(17);
    for (auto &[id, n] : project.edits.nodes) {
      std::cout << id << " " << unsigned(n.kind) << " " << n.parent << " "
                << n.tick << " " << n.seed << " " << std::quoted(n.name);
      for (auto x : n.values)
        std::cout << " " << x;
      for (auto x : n.assets)
        std::cout << " asset=" << x;
      for (auto x : n.links)
        std::cout << " link=" << x;
      std::cout << " opaque-bytes=" << n.opaque.size() << "\n";
    }
    return 0;
  }
  if (argc >= 10 && fs::path(argv[1]) == "set") {
    auto project = p::open(argv[2], false);
    auto id = number<p::Id>(arg(4));
    auto kind = p::Kind(number<unsigned>(arg(5)));
    auto &nodes = project.edits.nodes;
    if (nodes.count(id) && nodes.at(id).kind != kind)
      throw p::Error(
          "changing the type of an existing record is not supported");
    auto &n = nodes[id];
    n.kind = kind;
    n.parent = number<p::Id>(arg(6));
    n.tick = number<p::Id>(arg(7));
    n.seed = number<p::Id>(arg(8));
    n.name = arg(9);
    n.values.clear();
    // Omitted reference lists and opaque fields survive an edit.
    bool assets = false, links = false;
    for (int i = 10; i < argc; i++) {
      auto s = arg(i);
      if (s.starts_with("asset=")) {
        if (!assets)
          n.assets.clear();
        assets = true;
        n.assets.push_back(number<p::Id>(s.substr(6)));
      } else if (s.starts_with("link=")) {
        if (!links)
          n.links.clear();
        links = true;
        n.links.push_back(number<p::Id>(s.substr(5)));
      } else
        n.values.push_back(number<double>(s));
    }
    p::publish(*project.engine, project.edits, argv[3]);
    std::cout << "Published revision with record " << id << "\n";
    return 0;
  }
  if (argc == 3 && fs::path(argv[1]) == "verify") {
    auto project = p::open(argv[2]);
    std::cout << "Verified V9 index, " << project.edits.nodes.size()
              << " edit records, "
              << project.engine->project().assets().records().size() - 1
              << " other catalogue records\n";
    return 0;
  }
  if (argc >= 4 && fs::path(argv[1]) == "pack") {
    auto project = p::open(argv[2], false);
    for (int i = 4; i < argc; i++)
      p::attach(*project.engine, argv[i]);
    p::publish(*project.engine, project.edits, argv[3]);
    std::cout << "Published editable V9 project\n";
    return 0;
  }
  std::cerr << "mtb_preserve verify FILE\nmtb_preserve list FILE\nmtb_preserve "
               "set FILE NEW_DIRECTORY ID KIND PARENT TICK SEED NAME [NUMBER "
               "...] [asset=ID ...] [link=ID ...]\nmtb_preserve pack FILE "
               "NEW_DIRECTORY [PROJECT_RELATIVE_RESOURCE ...]\n";
  return 2;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
