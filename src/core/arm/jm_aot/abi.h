// SPDX-License-Identifier: GPL-3.0-or-later
// Downstream ABI declarations matching 3dsrecomp ABI 7 (recompiler/abi/recomp.h).
// The layout is a binary contract, not an Azahar-owned format.
#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace Core::JmAot {

inline constexpr std::uint32_t AbiVersion = 7;
struct Context;
using Code = void (*)(Context*);

struct Host {
    std::uint8_t (*read8)(Context*, std::uint32_t);
    std::uint16_t (*read16)(Context*, std::uint32_t);
    std::uint32_t (*read32)(Context*, std::uint32_t);
    void (*write8)(Context*, std::uint32_t, std::uint8_t);
    void (*write16)(Context*, std::uint32_t, std::uint16_t);
    void (*write32)(Context*, std::uint32_t, std::uint32_t);
    void (*interpret)(Context*, std::uint32_t, std::uint32_t);
    Code (*lookup)(Context*, std::uint32_t);
    void (*svc)(Context*, std::uint32_t);
};

enum Exit : std::uint32_t {
    None = 0,
    Svc = 1,
    Budget = 2,
    Unwind = 3,
};

struct Context {
    std::uint32_t r[16];
    std::uint8_t n, z, c, v, q, thumb, ge, exclusive;
    std::int32_t budget;
    std::uint32_t exit, svc, depth, exclusive_address, tls;
    std::uint8_t* const* read_pages;
    std::uint8_t* const* write_pages;
    std::uint32_t* vfp;
    std::uint32_t* fpscr;
    const Host* host;
    void* user;
    std::uint8_t* fastmem;
};

struct Entry {
    std::uint32_t address;
    Code code;
};

struct Module {
    const char* name;
    std::uint32_t* base;
    std::uint32_t size;
    std::uint32_t count;
    const Entry* entries;
};

static_assert(std::is_standard_layout_v<Context>);
static_assert(sizeof(void*) == 8, "JM AOT requires a 64-bit host");
static_assert(sizeof(Host) == 72);
static_assert(sizeof(Context) == 152);
static_assert(offsetof(Context, budget) == 72);
static_assert(offsetof(Context, tls) == 92);
static_assert(offsetof(Context, read_pages) == 96);
static_assert(offsetof(Context, fastmem) == 144);
static_assert(sizeof(Entry) == 16);
static_assert(sizeof(Module) == 32);

} // namespace Core::JmAot
