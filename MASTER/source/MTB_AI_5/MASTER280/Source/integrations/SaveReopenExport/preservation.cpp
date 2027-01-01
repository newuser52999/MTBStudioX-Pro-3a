// © 2026 MTBSTUDIOX
#include "preservation.hpp"
#include <bit>
#include <cmath>
#include <openssl/evp.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif
#include <fstream>
#include <set>
#include <unordered_set>

namespace mtb::save::preserve {
namespace {
using namespace std::string_view_literals;
void check(bool ok, const char *msg) {
  if (!ok)
    throw Error(msg);
}
constexpr auto label = "MTB/Preservation/1";
constexpr auto signature = "MTBPD\x01\x09\0"sv;
constexpr size_t maxNodes = 100000, maxEdges = 1000000;
void validate(const Node &n) {
  auto &v = n.values;
  auto size = [&](size_t lo, size_t hi) {
    check(v.size() >= lo && v.size() <= hi, "bad channel count");
  };
  auto range = [&](size_t i, double lo, double hi) {
    check(v[i] >= lo && v[i] <= hi, "channel outside range");
  };
  auto integer = [&](size_t i, double lo, double hi) {
    range(i, lo, hi);
    check(std::trunc(v[i]) == v[i], "expected integer");
  };
  auto unit = [&](size_t i) { range(i, 0, 1); };
  auto positive = [&](size_t i) {
    check(v[i] > 0, "expected positive channel");
  };
  auto rotation = [&](size_t i) {
    double norm = 0;
    for (size_t j = i; j < i + 4; j++)
      norm += v[j] * v[j];
    check(std::abs(norm - 1) < 1e-5, "invalid rotation");
  };
  auto interval = [&] { check(v[0] >= 0 && v[1] > v[0], "invalid interval"); };
  check(!n.name.empty() && n.name.size() <= 1024 &&
            n.name.find('\0') == std::string::npos &&
            n.opaque.size() <= 16u << 20,
        "invalid name or extension");
  check(n.assets.size() <= 65536 && n.links.size() <= 65536, "reference limit");
  for (double x : v)
    check(std::isfinite(x), "nonfinite channel");
  using enum Kind;
  switch (n.kind) {
  case Scene:
    size(1, 1);
    integer(0, 20, 40);
    break; // dimension in tenths
  case Transform:
  case Skeleton:
  case Accessory:
    size(10, 10);
    rotation(3);
    break; // XYZ, XYZW, scale XYZ
  case World:
    size(4, 4);
    positive(3);
    break; // origin, unit scale
  case Layer:
    size(2, 2);
    integer(0, 0, 63);
    unit(1);
    break;
  case Stage:
    size(6, 6);
    for (int i = 0; i < 3; i++)
      check(v[i] <= v[i + 3], "inverted bounds");
    break;
  case Terrain:
    size(3, 3);
    integer(0, 1, 1048576);
    integer(1, 1, 1048576);
    positive(2);
    break;
  case Deformation:
    size(5, 5);
    positive(3);
    break; // centre, radius, signed displacement
  case Weather:
    size(4, 4);
    unit(3);
    break; // wind, precipitation
  case Water:
    size(3, 3);
    range(1, 0, 1e9);
    positive(2);
    break; // sea level, amplitude, wavelength
  case Vegetation:
    size(3, 3);
    range(0, 0, 1e9);
    positive(1);
    check(v[2] >= v[1], "scale range");
    break;
  case Anatomy:
    size(1, 256);
    for (auto x : v)
      check(x > 0, "body measure");
    break;
  case Rig:
  case Skin:
    size(1, 32);
    {
      double s = 0;
      for (auto w : v) {
        check(w >= 0, "negative weight");
        s += w;
      }
      check(std::abs(s - 1) < 1e-5, "skin weight sum");
    }
    break;
  case Face:
  case Morph:
  case Blend:
    size(1, 65536);
    for (auto x : v)
      check(std::abs(x) <= 16, "blend range");
    break;
  case Hair:
    size(3, 3);
    integer(0, 1, 1e9);
    positive(1);
    positive(2);
    break;
  case Cloth:
    size(3, 3);
    positive(0);
    unit(1);
    unit(2);
    break;
  case Groom:
  case Geometry:
  case Motion:
    size(3, 3000000);
    check(v.size() % 3 == 0, "XYZ triplets");
    break;
  case Topology:
    size(4, 3000001);
    integer(0, 1, 4294967295.);
    check(v.size() % 3 == 1, "triangles");
    for (size_t i = 1; i < v.size(); i++)
      integer(i, 0, v[0] - 1);
    break;
  case UV:
    size(2, 2000000);
    check(v.size() % 2 == 0, "UV pairs");
    break;
  case Material:
    size(6, 6);
    for (unsigned i = 0; i < 6; i++)
      unit(i);
    break; // RGBA, metallic, roughness
  case LOD:
    size(1, 64);
    for (size_t i = 0; i < v.size(); i++) {
      unit(i);
      if (i)
        check(v[i - 1] > v[i], "LOD order");
    }
    break;
  case Animation:
  case Timeline:
  case Dialogue:
  case Transition:
    size(2, 2);
    interval();
    break;
  case IK:
    size(4, 4);
    unit(3);
    break;
  case Movement:
    size(6, 6);
    break; // linear, angular velocity
  case Light:
    size(4, 4);
    for (auto x : v)
      check(x >= 0, "negative light");
    break;
  case Camera:
    size(3, 3);
    range(0, 0.001, 179.999);
    positive(1);
    check(v[2] > v[1], "clip planes");
    break;
  case Render:
    size(3, 3);
    integer(0, 0, 3);
    integer(1, 1, 65536);
    integer(2, 1, 65536);
    break;
  case Colour:
    size(2, 2);
    integer(0, 0, 1);
    positive(1);
    break;
  case Effects:
    size(2, 2);
    integer(0, 0, 1e9);
    positive(1);
    break;
  case Physics:
    size(2, 2);
    integer(0, 1, 3);
    integer(1, 120, 120);
    break;
  case Body:
    size(7, 7);
    range(0, 0, 1e30);
    break; // inverse mass and velocities
  case Constraint:
    size(3, 3);
    range(0, 0, 1e12);
    range(1, 0, 1e12);
    unit(2);
    break;
  case Contact:
    size(4, 4);
    range(3, 0, 1e30);
    break;
  case Replay:
    size(1, 1);
    integer(0, 0, 1e9);
    break;
  case Logic:
  case Behaviour:
  case Checkpoint:
    size(1, 1);
    integer(0, 0, 4294967295.);
    break;
  case Input:
    size(2, 2);
    integer(0, 0, 8);
    range(1, -1, 1);
    break;
  case Players:
    size(3, 3);
    integer(0, 0, 5);
    integer(1, 0, 4);
    integer(2, v[1], v[0] == 1 ? 2 : 9);
    break; // profile 1 survival horror
  case Audio:
    size(3, 3);
    integer(0, 1, 768000);
    integer(1, 1, 64);
    range(2, 0, 4);
    break;
  case Music:
    size(3, 3);
    positive(0);
    integer(1, 1, 128);
    integer(2, 1, 128);
    break;
  case Spatial:
    size(5, 5);
    positive(3);
    check(v[4] >= v[3], "attenuation");
    break;
  case Bus:
    size(2, 2);
    range(0, 0, 4);
    range(1, -1, 1);
    break;
  case Video:
    size(4, 4);
    for (int i = 0; i < 4; i++)
      integer(i, 1, 1e9);
    break; // width height fps numerator denominator
  case Movie:
    size(2, 2);
    integer(0, 1, 1e9);
    integer(1, 1, 1e9);
    break;
  case Sync:
    size(2, 2);
    integer(0, -9e15, 9e15);
    integer(1, 1, 1e9);
    break;
  case Generation:
  case AI:
    size(2, 2);
    integer(0, 0, 2);
    integer(1, 0, 1);
    break; // AssetCore mode and offline flag
  case Knowledge:
  case Origin:
    size(0, 0);
    check(n.opaque.empty() && n.name.size() == 64 &&
              n.name.find_first_not_of("0123456789abcdef") == std::string::npos,
          "expected reference digest");
    break;
  case Recipe:
    size(1, 4096);
    break;
  case Studio:
    size(1, 1);
    integer(0, 0, 4);
    break;
  case Generator:
    size(2, 2);
    integer(0, 0, 7);
    integer(1, 0, 2);
    break;
  case ReCreate:
  case ReEdit:
  case Clone:
    size(1, 1);
    integer(0, 0, 1);
    break;
  default:
    throw Error("unsupported node type");
  }
}
void graph(const Document &d) {
  check(d.nodes.size() <= maxNodes, "node budget");
  std::set<Id> done;
  size_t edges = 0;
  for (auto &[id, n] : d.nodes) {
    check(id != 0, "zero node ID");
    validate(n);
    edges += n.links.size() + n.assets.size();
    check(edges <= maxEdges, "edge budget");
    std::set<Id> unique;
    for (Id x : n.links)
      check(d.nodes.count(x) && unique.insert(x).second,
            "unresolved or repeated link");
    unique.clear();
    for (Id x : n.assets)
      check(x && x != indexId && unique.insert(x).second, "invalid asset link");
    // Only ownership is acyclic. Gameplay and constraint links may loop.
    std::vector<Id> chain;
    Id p = id;
    while (p && !done.count(p)) {
      auto it = d.nodes.find(p);
      check(it != d.nodes.end(), "unresolved owner");
      chain.push_back(p);
      check(chain.size() <= d.nodes.size(), "ownership cycle");
      p = it->second.parent;
    }
    done.insert(chain.begin(), chain.end());
  }
}
struct Writer {
  std::string s{signature};
  void room(size_t n) { check(n <= maxBytes - s.size(), "index too large"); }
  void put(Id x) {
    room(8);
    for (int i = 0; i < 8; ++i)
      s.push_back(char((x >> (i * 8)) & 255));
  }
  void text(std::string_view t) {
    put(t.size());
    room(t.size());
    s.append(t);
  }
  void list(const std::vector<Id> &v) {
    put(v.size());
    for (auto x : v)
      put(x);
  }
};
struct Reader {
  std::string_view s;
  std::string_view take(size_t n) {
    check(n <= s.size(), "truncated index");
    auto a = s.substr(0, n);
    s.remove_prefix(n);
    return a;
  }
  Id get() {
    Id x = 0;
    int bit = 0;
    for (unsigned char c : take(8)) {
      x |= Id(c) << bit;
      bit += 8;
    }
    return x;
  }
  size_t count(size_t limit) {
    auto x = get();
    check(x <= limit, "bad length");
    return size_t(x);
  }
  std::string text(size_t limit) { return std::string(take(count(limit))); }
  std::vector<Id> list() {
    std::vector<Id> v;
    for (auto n = count(65536); n; --n)
      v.push_back(get());
    return v;
  }
};
} // namespace
std::string codec::encode(const Document &d, const Pins &files) {
  graph(d);
  Writer w;
  w.put(files.size());
  for (auto &[path, hash] : files) {
    w.text(path);
    w.text(hash);
  }
  w.put(d.nodes.size());
  for (auto &[id, n] : d.nodes) {
    w.put(id);
    w.put(unsigned(n.kind));
    w.text(n.name);
    w.put(n.parent);
    w.put(n.tick);
    w.put(n.seed);
    w.put(n.values.size());
    for (double x : n.values)
      w.put(std::bit_cast<Id>(x));
    w.list(n.links);
    w.list(n.assets);
    w.text(n.opaque);
  }
  return std::move(w.s);
}
Document codec::decode(std::string_view bytes, const Pins &files) {
  Reader r{bytes};
  Document d;
  check(bytes.size() <= maxBytes && r.take(signature.size()) == signature,
        "unknown index");
  check(r.get() == files.size(), "dependency count changed");
  for (auto &[path, hash] : files)
    check(r.text(4096) == path && r.text(64) == hash, "dependency changed");
  Id prev = 0;
  for (auto left = r.count(maxNodes); left; --left) {
    Id id = r.get();
    check(id > prev, "duplicate or unsorted ID");
    prev = id;
    auto &n = d.nodes[id];
    n.kind = Kind(r.count(unsigned(Kind::Clone)));
    n.name = r.text(1024);
    n.parent = r.get();
    n.tick = r.get();
    n.seed = r.get();
    for (auto m = r.count(3000001); m; --m)
      n.values.push_back(std::bit_cast<double>(r.get()));
    n.links = r.list();
    n.assets = r.list();
    n.opaque = r.text(16u << 20);
  }
  check(r.s.empty(), "trailing bytes");
  graph(d);
  return d;
}
namespace {
struct Sha {
  std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx{EVP_MD_CTX_new(),
                                                              EVP_MD_CTX_free};
  Sha() {
    check(ctx && EVP_DigestInit_ex(ctx.get(), EVP_sha256(), nullptr) == 1,
          "digest unavailable");
  }
  void add(std::string_view s) {
    check(EVP_DigestUpdate(ctx.get(), s.data(), s.size()) == 1,
          "digest update");
  }
  std::string finish() {
    unsigned char bytes[32];
    unsigned count = 0;
    check(EVP_DigestFinal_ex(ctx.get(), bytes, &count) == 1 && count == 32,
          "digest final");
    std::string hash;
    for (auto c : bytes) {
      auto alphabet = "0123456789abcdef";
      hash += alphabet[c >> 4];
      hash += alphabet[c & 15];
    }
    return hash;
  }
};
std::string fingerprint(const fs::path &p) {
  Id hash = 0;
  check(data::file_hash(p, hash), "resource unreadable");
  char buf[32]{};
  std::snprintf(buf, sizeof buf, "fnv1a64:%016llx",
                static_cast<unsigned long long>(hash));
  return buf;
}
std::string digest(const fs::path &p) {
  check(data::directories(p.parent_path()) && data::plain(p, false, false),
        "resource path rejected");
  std::ifstream in(p, std::ios::binary);
  Sha sha;
  std::array<char, 65536> buf;
  while (in) {
    in.read(buf.data(), buf.size());
    sha.add({buf.data(), size_t(in.gcount())});
  }
  check(in.eof() && !in.bad(), "resource read failed");
  return sha.finish();
}
void policy(const fs::path &path) {
  check(data::relative(path), "unusable project path");
  for (auto &part : path) {
    auto k = ac::path_key(path_utf8(part));
    check(k != "verifiedweights" && k != "weights" && k != "learning" &&
              k != "ai" && k != ".git" && !k.ends_with(".bin") &&
              !k.ends_with(".jsonl") && !k.ends_with(".safetensors") &&
              !k.ends_with(".gguf") && !k.ends_with(".onnx") &&
              !k.ends_with(".pt") && !k.ends_with(".pth") &&
              !k.ends_with(".ckpt"),
          "private resource excluded");
  }
}
std::string sha256(std::string_view bytes) {
  Sha h;
  h.add(bytes);
  return h.finish();
}
std::string indexPath(std::string_view bytes) {
  return "Preservation/" + sha256(bytes) + ".mtbdata";
}
std::string oldIndex(const Engine &e) {
  auto &db = e.project().assets();
  auto r = db.find(indexId);
  for (auto &a : db.records()) {
    auto path = ac::path_key(a.relative_source);
    if (a.id != indexId)
      check(a.logical_name != label && !path.starts_with("preservation/"),
            "reserved catalogue path");
  }
  if (!r)
    return {};
  check(r->logical_name == label && r->state == sm::AssetState::Imported &&
            r->kind == sm::AssetKind::Effect &&
            r->engine == e.project().setup().engine,
        "reserved asset ID");
  auto path = utf8_path(r->relative_source);
  policy(path);
  auto p = e.project_asset_root() / path;
  check(data::directories(p.parent_path()) && data::plain(p, false, false),
        "missing index");
  auto length = fs::file_size(p);
  check(length <= maxBytes, "oversized index");
  std::ifstream f(p, std::ios::binary);
  std::string s(size_t(length), '\0');
  check(f.read(s.data(), s.size()) && f.peek() == EOF && !f.bad() &&
            indexPath(s) == r->relative_source &&
            fingerprint(p) == r->content_hash,
        "index damaged");
  return s;
}
codec::Pins inventory(const Engine &e) {
  data::Paths files;
  check(e.project().open() && !e.project_asset_root().empty() &&
            portable_inputs(e.project(), e.project_asset_root(), files),
        "invalid dependencies");
  auto index = e.project().assets().find(indexId);
  codec::Pins pins;
  for (auto &path : files) {
    auto key = path_generic_utf8(path);
    if (index && index->relative_source == key)
      continue;
    policy(path);
    check(key.size() <= 4096, "path too long");
    pins.emplace(key, digest(e.project_asset_root() / path));
  }
  for (auto &r : e.project().assets().records()) {
    if (r.id == indexId)
      continue;
    auto i = pins.find(r.relative_source);
    check(i != pins.end(), "alias or missing resource");
    // Bind stable asset IDs to paths as well as the paths to bytes.
    pins.emplace(":" + std::to_string(r.id), sha256(r.relative_source));
    if (r.content_hash.starts_with("sha256:"))
      check("sha256:" + i->second == r.content_hash, "SHA-256 mismatch");
  }
  return pins;
}
void references(const Engine &e, const Document &d) {
  std::unordered_set<Id> imported;
  for (auto &r : e.project().assets().records())
    if (r.state == sm::AssetState::Imported)
      imported.insert(r.id);
  for (auto &[id, n] : d.nodes)
    for (auto a : n.assets)
      check(imported.count(a), "dangling catalogue reference");
}
} // namespace
Id attach(Engine &e, const fs::path &path) {
  policy(path);
  auto name = path_generic_utf8(path), key = ac::path_key(name);
  static const std::set<std::string> allowed = {
      ".blend", ".wav", ".mtbscene",  ".gltf", ".glb",  ".obj", ".mtl",
      ".png",   ".pgm", ".ppm",       ".jpg",  ".bmp",  ".tga", ".exr",
      ".ktx2",  ".dds", ".mtbxstate", ".mtb",  ".json", ".csv", ".fbx",
      ".usd",   ".vtt", ".srt",       ".svg",  ".hdr",  ".pfm"};
  check((allowed.count(ac::path_key(path_utf8(path.extension()))) ||
         key == "notices.txt" || key == "license.txt") &&
            !key.starts_with("preservation/"),
        "unsupported resource");
  auto root = e.project_asset_root();
  auto p = root / path;
  check(e.project().open() && !root.empty() &&
            data::directories(p.parent_path()) &&
            data::plain(p, false, false) && fs::file_size(p) > 0 &&
            fs::file_size(p) <= 128ull << 20,
        "missing or oversized attachment");
  auto &db = e.project().assets();
  for (auto &r : db.records())
    if (ac::path_key(r.relative_source) == key) {
      check(name == r.relative_source && r.state == sm::AssetState::Imported,
            "asset path collision");
      return r.id;
    }
  Id id = ac::fingerprint(key);
  check(id != indexId &&
            db.add({id, e.project().setup().engine, sm::AssetKind::Effect,
                    "MTB/Resource/" + std::to_string(id), name, fingerprint(p),
                    sm::AssetState::Imported}),
        "catalogue registration failed");
  return id;
}
Document read(const Engine &e, bool required) {
  auto s = oldIndex(e);
  if (s.empty()) {
    check(!required, "project has no preservation index");
    inventory(e);
    return {};
  }
  auto d = codec::decode(s, inventory(e));
  references(e, d);
  return d;
}
Project open(const fs::path &file, bool required) {
  auto e = std::make_unique<Engine>();
  check(e->load_project_file(file), "V9 load rejected");
  auto d = read(*e, required);
  bool sealed = e->project().assets().find(indexId);
  return {std::move(e), std::move(d), sealed};
}
// Decode pins independently of the current media for repair.
static codec::Pins parse_pins(std::string_view old) {
  Reader reader{old};
  check(reader.take(signature.size()) == signature,
        "unknown preservation schema");
  codec::Pins previous;
  for (auto n = reader.count(1000000); n; --n) {
    auto key = reader.text(4096), value = reader.text(64);
    check(previous.emplace(key, value).second, "duplicate pin");
  }
  codec::decode(old, previous);
  return previous;
}
codec::Pins stored_pins(const Engine &e) {
  auto bytes = oldIndex(e);
  return bytes.empty() ? codec::Pins{} : parse_pins(bytes);
}
std::string resource_digest(const fs::path &path) { return digest(path); }
void check_resource(const fs::path &path) { policy(path); }
void seal(Engine &e, const Document &d) {
  references(e, d);
  auto old = oldIndex(e);
  auto files = inventory(e);
  // A prior pin may be retired by removing the resource from the project.
  // Require a new path for modified media so recovery points stay readable.
  if (!old.empty()) {
    for (auto &[key, value] : parse_pins(old)) {
      auto it = files.find(key);
      check(key.starts_with(":") || it == files.end() || it->second == value,
            "changed resource requires new path");
    }
  }
  auto bytes = codec::encode(d, files);
  if (bytes == old)
    return;
  auto name = indexPath(bytes);
  auto path = e.project_asset_root() / utf8_path(name);
  check(data::directories(path.parent_path()), "invalid index directory");
  fs::create_directories(path.parent_path());
  if (fs::symlink_status(path).type() == fs::file_type::not_found) {
    io::NewFile f(path);
    check(f.valid() && f.write(bytes.data(), bytes.size()) && f.close(true),
          "index write failed");
  }
  check(data::plain(path, false, false) &&
            fs::file_size(path) == bytes.size() &&
            digest(path) == name.substr(13, 64),
        "index conflict");
  auto db = e.project().assets();
  auto hash = fingerprint(path);
  if (db.find(indexId))
    check(db.rename(indexId, label, name) &&
              db.set_import_result(indexId, sm::AssetState::Imported, hash),
          "update index failed");
  else
    check(db.add({indexId, e.project().setup().engine, sm::AssetKind::Effect,
                  label, name, hash, sm::AssetState::Imported}),
          "index registration failed");
  e.project().assets() = std::move(db);
}
void publish(const Engine &e, const Document &d, const fs::path &dest) {
  check(!dest.empty() && data::relative(dest.filename()), "invalid output");
  auto target = fs::absolute(dest).lexically_normal();
  check(data::directories(target.parent_path()) && !fs::exists(target),
        "output exists or unsafe");
  auto work = detail::suffixed_path(target, ".preserving");
  fs::create_directories(target.parent_path());
  detail::ProjectWriteGuard guard(target);
  check(guard.acquired(), "destination busy");
  auto pins = inventory(e);
  references(e, d);
  graph(d);
  check(export_project(e, work) == Result::Ok, "V50 export failed");
  auto file = work / "Project.mtb";
  auto stage = std::make_unique<Engine>();
  check(stage->load_project_file(file), "staging load failed");
  auto prior = oldIndex(*stage);
  seal(*stage, d);
  auto current = stage->project().assets().find(indexId)->relative_source;
  check(stage->save_project_file(file, 0), "V9 save failed");
  auto verified = preserve::open(file);
  check(verified.edits == d && inventory(*verified.engine) == pins,
        "portable readback failed");
  if (!prior.empty() && indexPath(prior) != current)
    check(fs::remove(work / indexPath(prior)), "retired staging index");
  publish_directory(work,target);
}
void publish_directory(const fs::path &work, const fs::path &target) {
  check(data::directories(work) && data::directories(target.parent_path()) &&
            fs::symlink_status(target).type() == fs::file_type::not_found,
        "output conflict");
#ifdef _WIN32
  check(MoveFileExW(work.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH) != 0,
        "publish conflict");
#elif defined(__linux__)
  check(::syscall(SYS_renameat2, AT_FDCWD, work.c_str(), AT_FDCWD,
                  target.c_str(), 1u) == 0,
        "publish conflict");
#else
  throw Error("unsupported publication platform");
#endif
  check(io::flush(target.parent_path(), true),
        "published but directory sync uncertain");
}
} // namespace mtb::save::preserve
