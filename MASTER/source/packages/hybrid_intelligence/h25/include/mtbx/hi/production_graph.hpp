#pragma once
// H2.5 Production Graph IR v1. Pure data: no executable commands, paths, or I/O.
// A versioned V9 companion record; NOT a new native V9 project-file serializer.
#include <cstdint>
#include <cstddef>
#include <vector>
#include <optional>
namespace mtbx::h25::production {
inline constexpr std::uint16_t project_version=9, schema_version=1;
inline constexpr std::size_t max_nodes=512, max_dependencies=64, max_serialized_bytes=1024U*1024U;
inline constexpr std::uint64_t max_uma_bytes=32ULL*1024ULL*1024ULL*1024ULL;
enum class Mode:std::uint8_t { Native, AI, Hybrid };
enum class Generator:std::uint8_t { Character, Shape, Text3D, Stage, Asset, Video, Movie, Music };
enum class Profile:std::uint8_t { None, Racing, SurvivalHorror, Platformer, Fighting, SimMake, Fps };
enum class Origin:std::uint8_t { Native, ModelProposal, HybridProposal, Manual };
struct Rational {
    std::uint64_t num=0;
    std::uint32_t den=1;
};
struct Node {
    std::uint64_t id=0, identity=0, seed=0;
    std::uint32_t revision=1;
    Generator generator=Generator::Asset;
    Origin origin=Origin::Native;
    bool locked=false; // ReEdit must not alter or regenerate a locked node.
    std::uint64_t reserved_bytes=0;
    std::uint32_t scale_milli=1000; // positive bounded typed proposal parameter
    Rational start{}, duration{}; // canonical seconds, zero duration = untimed
    std::vector<std::uint64_t> dependencies;
    // Source receipt binding, not a file path or authorization.
    // All zero = no source receipt; nonzero = SHA-256 bytes as provided.
    std::uint8_t receipt[32]{};
};
struct Graph {
    std::uint16_t project=project_version, schema=schema_version;
    Mode mode=Mode::Native;
    Profile profile=Profile::None;
    std::uint8_t local_players=0, human_players=0;
    std::uint64_t seed=0, budget_bytes=512ULL*1024ULL*1024ULL;
    std::vector<Node> nodes;
};
enum class Error:std::uint8_t {
    None, Version, InvalidEnum, Limit, PlayerLimit, Budget, BadId, DuplicateId,
    BadParameter, BadTimeline, BadOrigin, DuplicateDependency, MissingDependency,
    Cycle, Malformed, NonCanonical, LockConflict, RevisionConflict
};
struct Validation {
    Error error=Error::None;
    std::uint64_t node=0;
    [[nodiscard]] bool ok() const noexcept{return error==Error::None;}
};
struct Schedule {
    Validation validation{};
    std::vector<std::uint64_t> order;
};
struct Diff {
    Validation validation{};
    bool graph_metadata_changed=false;
    std::vector<std::uint64_t> added,removed,changed,invalidated;
};
[[nodiscard]] Validation validate(const Graph&);
[[nodiscard]] Schedule schedule(const Graph&);
[[nodiscard]] Validation serialize(const Graph&,std::vector<std::uint8_t>&);
[[nodiscard]] Validation deserialize(const std::vector<std::uint8_t>&,Graph&);
[[nodiscard]] Diff plan_reedit(const Graph& current,const Graph& proposed);
struct NodeEdit {
    std::uint64_t id=0;
    std::uint32_t expected_revision=0;
    std::optional<std::uint32_t> scale_milli;
    std::optional<std::uint64_t> seed;
    std::optional<Rational> start, duration;
};
// Pure staging operation: no project write, no arbitrary path, no execution.
// On any rejected edit, proposed output is left unchanged.
[[nodiscard]] Diff stage_reedit(const Graph& current,const std::vector<NodeEdit>&,Graph& proposed);
// Explicit factory for fixture/proposal seeds. Existing node seeds are preserved
// when root seed is unchanged; seeds are stored, not regenerated during decoding.
[[nodiscard]] std::uint64_t derive_seed(std::uint64_t root,std::uint64_t id) noexcept;
}
