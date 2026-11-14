// src/process/signatures.hpp
// IDA-style signature scanner over a module's .text segment.
// Pattern grammar: "48 8B 05 ? ? ? ? 48 85 C0" — '?' or '??' is a wildcard.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sig {

struct Pattern {
    std::vector<uint8_t> bytes;
    std::vector<bool>    wildcard;

    static Pattern parse(std::string_view text);
    bool           empty() const { return bytes.empty(); }
};

struct Match {
    uintptr_t address{ 0 };
    bool      ok{ false };
};

// Resolve a signature inside [module_base, module_base + module_size).
// Reads through g_mem, so the whole range is already validated.
Match find(uintptr_t module_base, size_t module_size, const Pattern& pattern);

// Same, but follows a RIP-relative displacement at `disp_offset`
// and returns the absolute target: addr + 4 + disp32.
Match find_rip_relative(uintptr_t module_base, size_t module_size,
                        const Pattern& pattern, size_t disp_offset);

// Convenience overloads taking a string so call sites stay one line.
Match find(uintptr_t module_base, size_t module_size, std::string_view pattern_text);
Match find_rip_relative(uintptr_t module_base, size_t module_size,
                        std::string_view pattern_text, size_t disp_offset);

} // namespace sig
