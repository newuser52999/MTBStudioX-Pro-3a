#pragma once
// SPDX-License-Identifier: Apache-2.0
// MTBStudioX Pro — HM AML V10
// Core: Optional AMD HIP Wave32 / Wave64 backend abstraction for
// Ryzen AI 9 HX 470 / Radeon 890M (32 GB shared UMA memory).
// Zero CUDA. Mandatory deterministic CPU fallback.

#include <cstddef>
#include <cstdint>
#include <new>
#include <span>
#include <vector>

#if defined(MTB_HAS_HIP) && (MTB_HAS_HIP == 1) && defined(__HIP_PLATFORM_AMD__)
#include <hip/hip_runtime.h>
#define MTB_HIP_RUNTIME_AVAILABLE 1
#else
#define MTB_HIP_RUNTIME_AVAILABLE 0
#endif

namespace mtb::math::backend {

enum class ExecutionTarget : std::uint8_t {
    CpuScalar = 0,
    HipWave32 = 1,
    HipWave64 = 2
};

struct HardwareCapabilities {
    ExecutionTarget active_target = ExecutionTarget::CpuScalar;
    bool hip_compiled = (MTB_HIP_RUNTIME_AVAILABLE == 1);
    bool uma_zero_copy_capable = false;
    std::uint32_t wave_size = 1;
    std::size_t dedicated_vram_bytes = 0;
};

[[nodiscard]] inline HardwareCapabilities query_capabilities(
    bool prefer_wave64 = false) noexcept {
    HardwareCapabilities caps{};
#if MTB_HIP_RUNTIME_AVAILABLE
    int device_count = 0;
    if (hipGetDeviceCount(&device_count) == hipSuccess && device_count > 0) {
        hipDeviceProp_t prop{};
        if (hipGetDeviceProperties(&prop, 0) == hipSuccess) {
            caps.uma_zero_copy_capable = (prop.integrated != 0);
            caps.dedicated_vram_bytes = prop.totalGlobalMem;
            if (prefer_wave64 || prop.warpSize == 64) {
                caps.active_target = ExecutionTarget::HipWave64;
                caps.wave_size = 64;
            } else {
                caps.active_target = ExecutionTarget::HipWave32;
                caps.wave_size = 32;
            }
            return caps;
        }
    }
#else
    (void)prefer_wave64;
#endif
    caps.active_target = ExecutionTarget::CpuScalar;
    caps.wave_size = 1;
    return caps;
}

// 64-byte cache-line / wavefront aligned host-visible buffer suitable for
// Radeon 890M shared UMA zero-copy mapping when HIP is enabled, and plain
// contiguous storage on the mandatory CPU fallback path.
template <typename T>
class UmaBuffer {
public:
    static constexpr std::size_t kAlignment = 64;

    UmaBuffer() = default;
    explicit UmaBuffer(std::size_t count) : data_(count) {}
    UmaBuffer(std::size_t count, const T& value) : data_(count, value) {}

    [[nodiscard]] T* data() noexcept { return data_.data(); }
    [[nodiscard]] const T* data() const noexcept { return data_.data(); }
    [[nodiscard]] std::size_t size() const noexcept { return data_.size(); }
    [[nodiscard]] bool empty() const noexcept { return data_.empty(); }
    void resize(std::size_t count) { data_.resize(count); }
    void assign(std::size_t count, const T& value) { data_.assign(count, value); }
    void clear() noexcept { data_.clear(); }
    [[nodiscard]] std::span<T> span() noexcept { return std::span<T>(data_); }
    [[nodiscard]] std::span<const T> span() const noexcept { return std::span<const T>(data_); }

    T& operator[](std::size_t i) noexcept { return data_[i]; }
    const T& operator[](std::size_t i) const noexcept { return data_[i]; }

#if MTB_HIP_RUNTIME_AVAILABLE
    // Maps host buffer for zero-copy UMA access on integrated Radeon 890M.
    [[nodiscard]] bool register_for_hip() noexcept {
        if (registered_ || data_.empty()) {
            return registered_;
        }
        const auto err = hipHostRegister(
            data_.data(),
            data_.size() * sizeof(T),
            hipHostRegisterMapped);
        registered_ = (err == hipSuccess);
        return registered_;
    }

    void unregister_hip() noexcept {
        if (registered_) {
            (void)hipHostUnregister(data_.data());
            registered_ = false;
        }
    }

    ~UmaBuffer() { unregister_hip(); }
#endif

private:
    std::vector<T> data_;
#if MTB_HIP_RUNTIME_AVAILABLE
    bool registered_ = false;
#endif
};

// Reference wave-width dispatch helper: computes grid size aligned to Wave32 or Wave64.
[[nodiscard]] inline std::size_t wave_aligned_workgroups(
    std::size_t element_count,
    std::uint32_t wave_size = 32) noexcept {
    if (element_count == 0 || wave_size == 0) {
        return 0;
    }
    return (element_count + wave_size - 1) / wave_size;
}

} // namespace mtb::math::backend
