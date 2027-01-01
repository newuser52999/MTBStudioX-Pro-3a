#pragma once
// H2.5 compression/memory admission contract, not a codec or model runtime.
#include <array>
#include <cstddef>
#include <cstdint>
namespace mtbx::h25::efficiency {
enum class Data : std::uint8_t {
    Oracle, Manifest, History, License, OwnerWeight, Learning, AudioMaster,
    VideoMaster, ColorTexture, DataTexture, StaticMesh, AnimatedMesh, Animation,
    AudioPreview, VideoPreview, SceneBuffer, IrArchive, DerivedModel
};
enum class Encoding : std::uint8_t {
    Identity, LosslessArchive, Flac, Etc1s, UastcZstd, Draco, Meshopt,
    Opus, Av1, PackedFp16, QuantizedWeights
};
enum class Decision : std::uint8_t {
    AllowIdentity, AllowVerifiedLosslessCopy, AllowValidatedDerivative,
    RejectClass, RejectOriginalMutation, NeedsVerification, NeedsPermission
};
struct Evidence {
    bool derivative=false; // original byte identity and reference retained
    bool original_preserved=false;
    bool owner_approved=false;
    bool lossless_roundtrip=false;
    bool task_holdout_passed=false;
    bool backend_supported=false;
};
[[nodiscard]] inline Decision compression(Data d,Encoding e,const Evidence& x) noexcept {
    if(static_cast<unsigned>(d)>static_cast<unsigned>(Data::DerivedModel)||
       static_cast<unsigned>(e)>static_cast<unsigned>(Encoding::QuantizedWeights))return Decision::RejectClass;
    if(e==Encoding::Identity)return Decision::AllowIdentity;
    if(!x.derivative||!x.original_preserved)return Decision::RejectOriginalMutation;
    if(e==Encoding::LosslessArchive || (e==Encoding::Flac&&d==Data::AudioMaster))
        return x.lossless_roundtrip?Decision::AllowVerifiedLosslessCopy:Decision::NeedsVerification;
    // Preserve original personal weights, oracles, ledgers, licenses, history
    // and master media. Only a separately authorized derivative is quantizable.
    bool allowed=false;
    switch(d){
        case Data::ColorTexture:allowed=e==Encoding::Etc1s||e==Encoding::UastcZstd;break;
        case Data::DataTexture:allowed=e==Encoding::UastcZstd;break;
        case Data::StaticMesh:allowed=e==Encoding::Draco||e==Encoding::Meshopt;break;
        case Data::AnimatedMesh:case Data::Animation:allowed=e==Encoding::Meshopt;break;
        case Data::AudioPreview:allowed=e==Encoding::Opus;break;
        case Data::VideoPreview:allowed=e==Encoding::Av1;break;
        case Data::SceneBuffer:allowed=e==Encoding::PackedFp16;break;
        case Data::DerivedModel:allowed=e==Encoding::QuantizedWeights;break;
        default:break;
    }
    if(!allowed)return Decision::RejectClass;
    if(d==Data::DerivedModel&&!x.owner_approved)return Decision::NeedsPermission;
    if(!x.task_holdout_passed||!x.backend_supported)return Decision::NeedsVerification;
    return Decision::AllowValidatedDerivative;
}
inline constexpr std::uint64_t compact_budget=3700000000ULL; // decimal bytes, owner approved H2.6 (+200 MB)
inline constexpr std::uint64_t advanced_budget=6000000000ULL; // only with explicit approval
inline constexpr std::uint64_t max_uma=32ULL*1024ULL*1024ULL*1024ULL;
struct MemoryRequest {
    // Mutually exclusive estimates: count a shared CPU/GPU mapping only once.
    std::uint64_t weights=0,kv_cache=0,workspace=0,sidecar_host=0,other_uma=0;
    std::uint8_t active_weight_banks=0;
    bool advanced_approved=false;
    // Explicit available owner-approved budget after other engine/OS reservations.
    std::uint64_t available_uma=compact_budget;
};
enum class MemoryStatus : std::uint8_t { Admitted, Invalid, MultipleBanks, BudgetExceeded };
struct MemoryResult { MemoryStatus status=MemoryStatus::Invalid;std::uint64_t total=0,limit=0; };
[[nodiscard]] inline MemoryResult admit(const MemoryRequest& r) noexcept {
    MemoryResult o{};
    const auto cap=r.advanced_approved?advanced_budget:compact_budget;
    if(r.available_uma>max_uma)return o;
    o.limit=r.available_uma<cap?r.available_uma:cap;
    if(r.active_weight_banks>1){o.status=MemoryStatus::MultipleBanks;return o;}
    if((r.weights==0)!=(r.active_weight_banks==0)||(r.active_weight_banks==0&&r.kv_cache!=0))return o;
    for(auto n:{r.weights,r.kv_cache,r.workspace,r.sidecar_host,r.other_uma}){
        if(n>o.limit-o.total){o.status=MemoryStatus::BudgetExceeded;return o;}
        o.total+=n;
    }
    o.status=MemoryStatus::Admitted;return o;
}
struct BlobReceipt {
    std::array<std::uint8_t,32> sha256{};
    std::uint64_t bytes=0;
    bool verified=false;
};
// Only a candidate for shared physical storage. Never delete/merge logical
// records, identity, license, history or checkpoints based on this result.
[[nodiscard]] inline bool same_content_candidate(const BlobReceipt& a,const BlobReceipt& b) noexcept {
    if(!a.verified||!b.verified||a.bytes!=b.bytes||a.sha256!=b.sha256)return false;
    for(auto x:a.sha256)if(x!=0)return true;
    return false;
}
}
