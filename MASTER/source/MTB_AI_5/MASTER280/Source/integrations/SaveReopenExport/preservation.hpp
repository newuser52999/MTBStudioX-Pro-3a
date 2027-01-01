// © 2026 MTBSTUDIOX
#pragma once
#include "generators.hpp"
#include "history.hpp"
#include <map>
#include <string_view>

namespace mtb::save::preserve {
using Id = std::uint64_t;
// Stable on disk. Schema 1 has no dependency on host struct layout.
// Ordered doubles are defined by the schema below. Preserve vendor extensions
// in opaque. Keep large resources in the ordinary V9 asset catalogue.
enum class Kind : unsigned {
Scene=11,Transform,World,Layer,Stage,
Terrain,Deformation,Weather,Water,Vegetation,
Anatomy,Skeleton,Rig,Face,Morph,
Hair,Skin,Cloth,Accessory,Groom,
Geometry,Topology,UV,Material,LOD,
Animation,Motion,IK,Movement,Blend,
Light,Camera,Render,Colour,Effects,
Physics,Body,Constraint,Contact,Replay,
Logic,Input,Behaviour,Checkpoint,Players,
Audio,Music,Dialogue,Spatial,Bus,
Video,Movie,Timeline,Sync,Transition,
Generation,AI,Knowledge,Recipe,Origin,
Studio,Generator,ReCreate,ReEdit,Clone
};
struct Node {
 Kind kind=Kind::Scene;
 std::string name;
 Id parent=0, tick=0, seed=0;
 std::vector<double> values;
 std::vector<Id> links, assets;
 std::string opaque;
 bool operator==(const Node&)const=default;
};
struct Document {
 std::map<Id,Node> nodes;
 bool operator==(const Document&)const=default;
};
struct Project {
 std::unique_ptr<Engine> engine;
 Document edits;
 bool sealed=false;
};
struct Error : std::runtime_error {using std::runtime_error::runtime_error;};
constexpr Id indexId=0x4d54425044503031ull;
constexpr size_t maxBytes=64u<<20;
// Throws Error on invalid state. Call on the owner thread between imports.
// Open validates in a fresh engine. A failed open never mutates the caller.
Project open(const fs::path&,bool requireSeal=true);
// Attach an explicit, already project-relative resource. Repeated paths
// resolve to the original asset ID. Never enumerates the AI profile.
Id attach(Engine&,const fs::path&);
void seal(Engine&,const Document&);
Document read(const Engine&,bool requireSeal=true);
// Create a new editable V9 folder without modifying the source directory.
void publish(const Engine&,const Document&,const fs::path&);
// Commit a fully verified, exclusively owned staging directory.
void publish_directory(const fs::path& work,const fs::path& target);
namespace codec {
using Pins=std::map<std::string,std::string>;
std::string encode(const Document&, const Pins&);
Document decode(std::string_view,const Pins&);
}
}
