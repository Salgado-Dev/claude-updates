// src/game/paintkits.cpp
#include "paintkits.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <windows.h>

namespace paintkits {
namespace {

struct Entry {
    int              id{ 0 };
    std::string      name;
    std::string      rarity;
    uint32_t         colour{ 0 };   // 0xRRGGBB, 0 when the file does not carry it
    std::vector<int> defs;          // empty = matches every weapon
};

std::vector<Entry> g_entry;
bool               g_loaded = false;

// Rotating fallback storage for "kit #N". Eight slots is enough for a page of
// rows; the menu copies what it draws within the same frame.
char g_fallback[8][24]{};
int  g_fallback_slot = 0;

std::string trim(std::string s) {
    const auto not_space = [](unsigned char c) { return !std::isspace(c); };

    s.erase(s.begin(), std::find_if(s.begin(), s.end(), not_space));
    s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());

    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') {
        s = s.substr(1, s.size() - 2);
    }

    return s;
}

std::string lower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

// "7;9;60" -> {7, 9, 60}. Bad numbers are dropped, not fatal.
std::vector<int> parse_defs(const std::string& field) {
    std::vector<int> out;

    std::size_t start = 0;
    while (start <= field.size()) {
        const std::size_t end = field.find_first_of("; ", start);
        const std::string part = trim(field.substr(
            start, end == std::string::npos ? std::string::npos : end - start));

        if (!part.empty()) {
            char* tail = nullptr;
            const long v = std::strtol(part.c_str(), &tail, 10);
            if (tail != part.c_str() && v > 0 && v <= 0xFFFF) {
                out.push_back(static_cast<int>(v));
            }
        }

        if (end == std::string::npos) break;
        start = end + 1;
    }

    return out;
}

// "eb4b4b" -> 0xeb4b4b. Anything that is not a clean hex triple is 0, which the
// menu reads as "no colour given".
uint32_t parse_colour(const std::string& field) {
    std::string hex = trim(field);
    if (hex.size() == 7 && hex.front() == '#') hex.erase(hex.begin());
    if (hex.size() != 6) return 0;

    char* tail = nullptr;
    const unsigned long v = std::strtoul(hex.c_str(), &tail, 16);
    if (tail != hex.c_str() && *tail == '\0') return static_cast<uint32_t>(v & 0xFFFFFFu);

    return 0;
}

std::vector<std::string> split_fields(const std::string& line) {
    std::vector<std::string> out;

    std::size_t start = 0;
    for (;;) {
        const std::size_t comma = line.find(',', start);
        out.push_back(trim(line.substr(
            start, comma == std::string::npos ? std::string::npos : comma - start)));

        if (comma == std::string::npos) break;
        start = comma + 1;
    }

    return out;
}

std::filesystem::path file_path() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);

    return std::filesystem::path(exe).parent_path() / "res" / "paintkits.txt";
}

} // namespace

void load() {
    if (g_loaded) return;
    g_loaded = true;

    std::ifstream in(file_path());
    if (!in) return;

    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line.front() == '#') continue;

        const std::vector<std::string> fields = split_fields(line);
        if (fields.size() < 2 || fields[0].empty() || fields[1].empty()) continue;

        char* end = nullptr;
        const long id = std::strtol(fields[0].c_str(), &end, 10);
        if (end == fields[0].c_str() || *end != '\0' || id <= 0 || id > 0xFFFF) continue;

        Entry entry;
        entry.id     = static_cast<int>(id);
        entry.name   = fields[1];
        entry.defs   = fields.size() > 2 ? parse_defs(fields[2]) : std::vector<int>{};
        entry.rarity = fields.size() > 3 ? fields[3] : std::string{};
        entry.colour = fields.size() > 4 ? parse_colour(fields[4]) : 0u;

        g_entry.push_back(std::move(entry));
    }

    // Same id twice is a file mistake — the last line wins. Two kits may share a
    // display name ("asiimov" ships for several weapons), so id is the key.
    std::stable_sort(g_entry.begin(), g_entry.end(),
                     [](const Entry& a, const Entry& b) { return a.id < b.id; });

    g_entry.erase(std::unique(g_entry.begin(), g_entry.end(),
                              [](const Entry& a, const Entry& b) { return a.id == b.id; }),
                  g_entry.end());

    std::sort(g_entry.begin(), g_entry.end(), [](const Entry& a, const Entry& b) {
        const std::string la = lower(a.name);
        const std::string lb = lower(b.name);
        return la == lb ? a.id < b.id : la < lb;
    });
}

int count() { return static_cast<int>(g_entry.size()); }

int id_at(int index) {
    if (index < 0 || index >= count()) return 0;
    return g_entry[static_cast<std::size_t>(index)].id;
}

const char* name_at(int index) {
    if (index < 0 || index >= count()) return "";
    return g_entry[static_cast<std::size_t>(index)].name.c_str();
}

const char* rarity_at(int index) {
    if (index < 0 || index >= count()) return "";
    return g_entry[static_cast<std::size_t>(index)].rarity.c_str();
}

uint32_t colour_at(int index) {
    if (index < 0 || index >= count()) return 0;
    return g_entry[static_cast<std::size_t>(index)].colour;
}

bool matches(int index, int def_index) {
    if (index < 0 || index >= count()) return false;

    const auto& defs = g_entry[static_cast<std::size_t>(index)].defs;
    if (defs.empty()) return true;

    return std::find(defs.begin(), defs.end(), def_index) != defs.end();
}

const char* name_of(int id) {
    for (const Entry& e : g_entry) {
        if (e.id == id) return e.name.c_str();
    }

    char* slot = g_fallback[g_fallback_slot];
    g_fallback_slot = (g_fallback_slot + 1) % 8;

    std::snprintf(slot, sizeof(g_fallback[0]), "kit #%d", id);
    return slot;
}

} // namespace paintkits
