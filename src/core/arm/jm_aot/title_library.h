// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include "core/arm/jm_aot/abi.h"

namespace Core::JmAot {

// A session owns one library. Its pointers are never valid past destruction.
// Exported tables are trusted native code from the user's own PC recompiler.
class TitleLibrary final {
public:
    static std::unique_ptr<TitleLibrary> Open(const std::filesystem::path& path,
                                               std::string& error);
    ~TitleLibrary();
    TitleLibrary(const TitleLibrary&) = delete;
    TitleLibrary& operator=(const TitleLibrary&) = delete;

    [[nodiscard]] Code Find(std::uint32_t pc_with_thumb) const;
    [[nodiscard]] std::size_t EntryCount() const { return entries.size(); }
    [[nodiscard]] std::size_t ModuleCount() const { return modules.size(); }
    [[nodiscard]] bool NeedsFastmem() const { return fastmem; }
    [[nodiscard]] std::span<const Module> Modules() const { return modules; }

private:
    explicit TitleLibrary(void* library) : handle(library) {}
    void* handle;
    std::span<const Entry> entries;
    std::span<const Module> modules;
    bool fastmem{};
};

} // namespace Core::JmAot
