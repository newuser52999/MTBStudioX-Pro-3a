#pragma once
// MTBStudioX Pro V22 — guarded filesystem executor for validated clone plans.
// Hashing is injected so the host can use its approved SHA-256 implementation.
#include "mtb/ai/clone_workflow.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <system_error>

namespace mtb::clone {

namespace fs = std::filesystem;
using HashFile = std::function<bool(const fs::path&, std::string&, std::string&)>;

enum class ExecuteCode : std::uint8_t {
    Ok, InvalidPlan, InvalidRoots, DestinationExists, SourceEscape,
    SourceSymlink, SourceMissing, SourceHashMismatch, StageExists,
    CopyFailed, StagedHashMismatch, ManifestFailed, CommitFailed
};

struct ExecuteResult {
    ExecuteCode code{ExecuteCode::Ok};
    std::string message;
    fs::path destination;
    std::size_t filesCopied{0};
    explicit operator bool() const noexcept { return code == ExecuteCode::Ok; }
};

inline std::string lowerHex(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

inline bool pathWithin(const fs::path& child, const fs::path& parent) {
    auto c = child.begin();
    auto p = parent.begin();
    for (; p != parent.end(); ++p, ++c)
        if (c == child.end() || *c != *p) return false;
    return true;
}

inline bool hasSymlinkComponent(const fs::path& root, const fs::path& relative,
                                std::string& error) {
    fs::path current = root;
    for (const auto& component : relative) {
        current /= component;
        std::error_code ec;
        const auto status = fs::symlink_status(current, ec);
        if (ec == std::errc::no_such_file_or_directory) continue;
        if (ec) {
            error = "Unable to inspect source path component: " + current.string();
            return true;
        }
        if (fs::is_symlink(status)) {
            error = "Symbolic links are not allowed in clone source paths: " + current.string();
            return true;
        }
    }
    return false;
}

inline ExecuteResult executeClonePlan(const ClonePlan& plan,
                                      const fs::path& sourceRootInput,
                                      const fs::path& destinationInput,
                                      const HashFile& hashFile) {
    auto fail = [](ExecuteCode code, std::string message,
                   const fs::path& dest = fs::path{}) {
        return ExecuteResult{code, std::move(message), dest, 0};
    };
    if (!plan || plan.items.empty() || !plan.originalPreserved ||
        plan.sourceProjectId.empty() || plan.sourceRevision.empty() ||
        plan.destinationProjectId.empty() || !hashFile)
        return fail(ExecuteCode::InvalidPlan, "Clone plan or hash verifier is invalid.");

    std::error_code ec;
    const auto sourceRoot = fs::canonical(sourceRootInput, ec);
    if (ec || !fs::is_directory(sourceRoot))
        return fail(ExecuteCode::InvalidRoots, "Source root must be an existing directory.");

    auto destParentInput = destinationInput.parent_path();
    if (destParentInput.empty()) destParentInput = fs::current_path();
    fs::create_directories(destParentInput, ec);
    if (ec) return fail(ExecuteCode::InvalidRoots, "Cannot create destination parent directory.");
    const auto destParent = fs::canonical(destParentInput, ec);
    if (ec || !fs::is_directory(destParent))
        return fail(ExecuteCode::InvalidRoots, "Destination parent is not accessible.");

    const auto destination = destParent / destinationInput.filename();
    if (destinationInput.filename().empty() || destination == sourceRoot ||
        pathWithin(destination, sourceRoot) || pathWithin(sourceRoot, destination))
        return fail(ExecuteCode::InvalidRoots,
                    "Source and destination project roots must be separate.", destination);
    if (fs::exists(destination, ec) || ec)
        return fail(ExecuteCode::DestinationExists,
                    "Destination already exists or cannot be inspected; no overwrite is allowed.",
                    destination);

    auto stage = destination;
    stage += ".mtb-staging";
    if (fs::exists(stage, ec) || ec)
        return fail(ExecuteCode::StageExists,
                    "A staging path already exists; manual inspection is required.", destination);

    // Preflight every source before creating the staging tree.
    for (const auto& item : plan.items) {
        if (!safeRelativePath(item.sourcePath) || !safeRelativePath(item.destinationPath) ||
            !validSha256(item.sourceSha256))
            return fail(ExecuteCode::InvalidPlan, "Plan contains an unsafe path or invalid hash.", destination);

        std::string pathError;
        if (hasSymlinkComponent(sourceRoot, fs::path(item.sourcePath), pathError))
            return fail(ExecuteCode::SourceSymlink, pathError, destination);

        const auto source = sourceRoot / fs::path(item.sourcePath);
        const auto canonicalSource = fs::canonical(source, ec);
        if (ec || !pathWithin(canonicalSource, sourceRoot) || !fs::is_regular_file(canonicalSource))
            return fail(ExecuteCode::SourceEscape,
                        "Source item is missing, non-regular or escapes the source root: " + item.sourceId,
                        destination);

        std::string actualHash, hashError;
        if (!hashFile(canonicalSource, actualHash, hashError))
            return fail(ExecuteCode::SourceMissing,
                        "Could not hash source item " + item.sourceId + ": " + hashError, destination);
        if (lowerHex(actualHash) != lowerHex(item.sourceSha256))
            return fail(ExecuteCode::SourceHashMismatch,
                        "Source changed after planning: " + item.sourceId, destination);
    }

    if (!fs::create_directory(stage, ec) || ec)
        return fail(ExecuteCode::CopyFailed, "Could not create isolated staging directory.", destination);

    auto cleanup = [&]() {
        std::error_code ignored;
        fs::remove_all(stage, ignored);
    };

    std::size_t copied = 0;
    for (const auto& item : plan.items) {
        const auto source = sourceRoot / fs::path(item.sourcePath);
        const auto target = stage / fs::path(item.destinationPath);
        fs::create_directories(target.parent_path(), ec);
        if (ec) {
            cleanup();
            return fail(ExecuteCode::CopyFailed, "Could not create staged directory tree.", destination);
        }
        if (!fs::copy_file(source, target, fs::copy_options::none, ec) || ec) {
            cleanup();
            return fail(ExecuteCode::CopyFailed, "Could not copy source item: " + item.sourceId, destination);
        }
        std::string stagedHash, hashError;
        if (!hashFile(target, stagedHash, hashError) ||
            lowerHex(stagedHash) != lowerHex(item.sourceSha256)) {
            cleanup();
            return fail(ExecuteCode::StagedHashMismatch,
                        "Staged copy failed SHA-256 verification: " + item.sourceId, destination);
        }
        ++copied;
    }

    const auto manifest = stage / "MTB_CLONE_MANIFEST.txt";
    {
        std::ofstream out(manifest, std::ios::binary | std::ios::trunc);
        if (!out) {
            cleanup();
            return fail(ExecuteCode::ManifestFailed, "Could not create clone provenance manifest.", destination);
        }
        out << "MTBStudioX Pro Clone Manifest V22\n"
            << "source_project=" << plan.sourceProjectId << '\n'
            << "source_revision=" << plan.sourceRevision << '\n'
            << "destination_project=" << plan.destinationProjectId << '\n'
            << "mode=" << (plan.mode == Mode::ReCreateFull ? "ReCreateFull" : "ReEditSelective") << '\n'
            << "source_preserved=true\n"
            << "files=" << copied << '\n';
        for (const auto& item : plan.items)
            out << item.sourceId << '\t' << item.sourceSha256 << '\t'
                << item.sourcePath << '\t' << item.destinationPath << '\n';
        out.flush();
        if (!out) {
            cleanup();
            return fail(ExecuteCode::ManifestFailed, "Could not flush clone provenance manifest.", destination);
        }
    }

    // Same-parent rename is the commit point. Existing destinations are never replaced.
    fs::rename(stage, destination, ec);
    if (ec) {
        cleanup();
        return fail(ExecuteCode::CommitFailed,
                    "Atomic destination rename failed; source remains untouched.", destination);
    }
    return {ExecuteCode::Ok,
            "Clone staged, re-hashed, manifested and committed. Source project was not modified.",
            destination, copied};
}

} // namespace mtb::clone
