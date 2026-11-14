// src/process/signatures.cpp
#include "signatures.hpp"
#include "memory.hpp"

#include <cstring>

namespace sig {

namespace {

int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

} // namespace

Pattern Pattern::parse(std::string_view text) {
    Pattern out;

    size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
        if (i >= text.size()) break;

        // token = up to the next whitespace
        size_t start = i;
        while (i < text.size() && text[i] != ' ' && text[i] != '\t') ++i;
        std::string_view tok = text.substr(start, i - start);

        if (tok == "?" || tok == "??") {
            out.bytes.push_back(0);
            out.wildcard.push_back(true);
            continue;
        }

        if (tok.size() != 2) continue;
        int hi = hex_nibble(tok[0]);
        int lo = hex_nibble(tok[1]);
        if (hi < 0 || lo < 0) continue;

        out.bytes.push_back(static_cast<uint8_t>((hi << 4) | lo));
        out.wildcard.push_back(false);
    }

    // A trailing wildcard run is meaningless and costs scan time.
    while (!out.wildcard.empty() && out.wildcard.back()) {
        out.wildcard.pop_back();
        out.bytes.pop_back();
    }
    return out;
}

Match find(uintptr_t module_base, size_t module_size, const Pattern& pattern) {
    Match result;
    if (module_base == 0 || module_size == 0 || pattern.empty()) return result;

    const size_t plen = pattern.bytes.size();
    if (plen > module_size) return result;

    // Chunked scan so we never allocate the whole .text section.
    constexpr size_t kChunk = 0x10000;
    std::vector<uint8_t> buf(kChunk + plen);
    std::vector<uint8_t> live(plen, 0);

    for (size_t off = 0; off + plen <= module_size; off += kChunk) {
        const size_t want = (std::min)(kChunk + plen, module_size - off);
        if (!g_mem.read_raw(module_base + off, buf.data(), want)) continue;

        const size_t scan_end = (want >= plen) ? (want - plen) : 0;
        for (size_t j = 0; j <= scan_end; ++j) {
            bool hit = true;
            for (size_t k = 0; k < plen; ++k) {
                if (pattern.wildcard[k]) continue;
                if (buf[j + k] != pattern.bytes[k]) { hit = false; break; }
            }
            if (hit) {
                result.address = module_base + off + j;
                result.ok = true;
                return result;
            }
        }
    }
    return result;
}

Match find_rip_relative(uintptr_t module_base, size_t module_size,
                        const Pattern& pattern, size_t disp_offset) {
    Match hit = find(module_base, module_size, pattern);
    if (!hit.ok) return hit;

    int32_t disp = 0;
    if (!g_mem.read(hit.address + disp_offset, disp)) {
        return {};
    }

    Match out;
    out.address = hit.address + disp_offset + sizeof(int32_t) + static_cast<intptr_t>(disp);
    out.ok = out.address != 0;
    return out;
}

Match find(uintptr_t module_base, size_t module_size, std::string_view pattern_text) {
    return find(module_base, module_size, Pattern::parse(pattern_text));
}

Match find_rip_relative(uintptr_t module_base, size_t module_size,
                        std::string_view pattern_text, size_t disp_offset) {
    return find_rip_relative(module_base, module_size,
                             Pattern::parse(pattern_text), disp_offset);
}

} // namespace sig
