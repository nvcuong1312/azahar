// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <dlfcn.h>
#include "core/arm/jm_aot/title_library.h"

namespace Core::JmAot {
namespace {

constexpr std::uint32_t MaxEntries = 1u << 26;
constexpr std::uint32_t MaxModules = 1u << 16;

bool ValidEntries(std::span<const Entry> entries) {
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (!entries[i].code || (i && entries[i - 1].address >= entries[i].address)) {
            return false;
        }
    }
    return true;
}

} // namespace

std::unique_ptr<TitleLibrary> TitleLibrary::Open(const std::filesystem::path& path,
                                                 std::string& error) {
    void* handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
        const char* message = dlerror();
        error = message ? message : "dlopen failed";
        return {};
    }
    auto result = std::unique_ptr<TitleLibrary>(new TitleLibrary(handle));
    const auto* abi = static_cast<const std::uint32_t*>(dlsym(handle, "recomp_abi"));
    if (!abi || *abi != AbiVersion) {
        error = "unsupported or missing recomp_abi (expected 7)";
        return {};
    }
    const auto* count = static_cast<const std::uint32_t*>(dlsym(handle, "recomp_entry_count"));
    const auto* entries = static_cast<const Entry*>(dlsym(handle, "recomp_entries"));
    const auto* module_count = static_cast<const std::uint32_t*>(dlsym(handle, "recomp_module_count"));
    const auto* modules = static_cast<const Module*>(dlsym(handle, "recomp_modules"));
    if (!count || !*count || *count > MaxEntries || !entries ||
        !module_count || *module_count > MaxModules || (*module_count && !modules)) {
        error = "missing or invalid recompiler tables";
        return {};
    }
    result->entries = {entries, *count};
    if (!ValidEntries(result->entries)) {
        error = "invalid or unsorted executable entries";
        return {};
    }
    if (*module_count) {
        result->modules = {modules, *module_count};
        for (const auto& module : result->modules) {
            if (!module.name || !module.base || !module.size || module.count > MaxEntries ||
                (module.count && !module.entries)) {
                error = "invalid CRO module metadata";
                return {};
            }
            if (module.count && !ValidEntries({module.entries, module.count})) {
                error = "invalid or unsorted CRO entries";
                return {};
            }
        }
    }
    result->fastmem = dlsym(handle, "recomp_fastmem") != nullptr;
    error.clear();
    return result;
}

TitleLibrary::~TitleLibrary() {
    dlclose(handle);
}

Code TitleLibrary::Find(std::uint32_t pc_with_thumb) const {
    const auto it = std::lower_bound(entries.begin(), entries.end(), pc_with_thumb,
                                     [](const Entry& entry, std::uint32_t address) {
                                         return entry.address < address;
                                     });
    return it != entries.end() && it->address == pc_with_thumb ? it->code : nullptr;
}

} // namespace Core::JmAot
