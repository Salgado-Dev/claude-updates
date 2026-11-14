// src/config/config.cpp
#include "config.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "nlohmann/json.hpp"

#include "../features/aimbot.hpp"
#include "../features/antiaim.hpp"
#include "../features/esp.hpp"
#include "../features/movement.hpp"
#include "../features/ragebot.hpp"
#include "../features/skinchanger.hpp"
#include "../features/triggerbot.hpp"

#include "../overlay/binds.hpp"

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

constexpr const char* kExtension = ".json";
constexpr size_t      kMaxNameLen = 48;

template <typename T>
T get_or(const json& j, const char* key, const T& fallback) {
    if (!j.is_object()) return fallback;
    auto it = j.find(key);
    if (it == j.end() || it->is_null()) return fallback;
    try {
        return it->get<T>();
    } catch (const json::exception&) {
        return fallback;
    }
}

// Array-of-4 colours round-trip through std::array<float,4>.
void read_color(const json& j, const char* key, std::array<float, 4>& out) {
    if (!j.is_object()) return;
    auto it = j.find(key);
    if (it == j.end() || !it->is_array() || it->size() != 4) return;
    for (size_t i = 0; i < 4; ++i) {
        if ((*it)[i].is_number())
            out[i] = (*it)[i].get<float>();
    }
}

} // namespace

std::string Config::directory() {
    return "configs";
}

bool Config::name_ok(const std::string& name) {
    if (name.empty() || name.size() > kMaxNameLen) return false;

    for (char c : name) {
        const bool allowed =
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-' || c == ' ';
        if (!allowed) return false;
    }
    return true;
}

std::string Config::path_for(const std::string& name) {
    return (fs::path(directory()) / (name + kExtension)).string();
}

bool Config::save(const std::string& name) const {
    if (!name_ok(name)) return false;

    std::error_code ec;
    fs::create_directories(directory(), ec);

    json root;
    json& aim = root["aim"];
    aim["enabled"]       = g_aimcfg.enabled;
    aim["team_check"]    = g_aimcfg.team_check;
    aim["visible_only"]  = g_aimcfg.visible_only;
    aim["on_key"]        = g_aimcfg.on_key;
    aim["key"]           = g_aimcfg.key;
    aim["bone"]          = g_aimcfg.bone;
    aim["fov"]           = g_aimcfg.fov;
    aim["smooth"]        = g_aimcfg.smooth;
    aim["rcs_x"]         = g_aimcfg.rcs_x;
    aim["rcs_y"]         = g_aimcfg.rcs_y;
    aim["auto_fire"]     = g_aimcfg.auto_fire;
    aim["max_distance"]  = g_aimcfg.max_distance;
    aim["min_health"]    = g_aimcfg.min_health;
    aim["wall_mode"]     = g_aimcfg.wall_mode;
    aim["wall_check"]    = g_aimcfg.wall_check;
    aim["wallbang"]      = g_aimcfg.wallbang;

    json& rage = root["rage"];
    rage["enabled"]       = g_ragecfg.enabled;
    rage["team_check"]    = g_ragecfg.team_check;
    rage["visible_only"]  = g_ragecfg.visible_only;
    rage["auto_fire"]     = g_ragecfg.auto_fire;
    rage["prefer_head"]   = g_ragecfg.prefer_head;
    rage["fov"]           = g_ragecfg.fov;
    rage["min_hitchance"] = g_ragecfg.min_hitchance;
    rage["min_damage"]    = g_ragecfg.min_damage;
    rage["smooth"]        = g_ragecfg.smooth;
    rage["on_key"]        = g_ragecfg.on_key;
    rage["key"]           = g_ragecfg.key;
    rage["force_safe"]    = g_ragecfg.force_safe;
    rage["safe_radius"]   = g_ragecfg.safe_radius;
    rage["max_distance"]  = g_ragecfg.max_distance;

    json& aa = root["antiaim"];
    aa["enabled"]      = g_aacfg.enabled;
    aa["pitch_mode"]   = g_aacfg.pitch_mode;
    aa["yaw_base"]     = g_aacfg.yaw_base;
    aa["yaw_add"]      = g_aacfg.yaw_add;
    aa["jitter"]       = g_aacfg.jitter;
    aa["jitter_range"] = g_aacfg.jitter_range;
    aa["desync"]       = g_aacfg.desync;
    aa["desync_flip_key"] = g_aacfg.desync_flip_key;
    aa["extend"]       = g_aacfg.extend;
    aa["fakelag"]      = g_aacfg.fakelag_ticks;
    aa["fakelag_on_move"]  = g_aacfg.fakelag_on_move;
    aa["fakelag_on_shoot"] = g_aacfg.fakelag_on_shoot;

    json& esp = root["esp"];
    esp["enabled"]       = g_espcfg.enabled;
    esp["boxes"]         = g_espcfg.boxes;
    esp["box_corner"]    = g_espcfg.box_corner;
    esp["box_filled"]    = g_espcfg.box_filled;
    esp["skeleton"]      = g_espcfg.skeleton;
    esp["head_dot"]      = g_espcfg.head_dot;
    esp["health_bar"]    = g_espcfg.health_bar;
    esp["armor_bar"]     = g_espcfg.armor_bar;
    esp["name"]          = g_espcfg.name;
    esp["weapon"]        = g_espcfg.weapon;
    esp["distance"]      = g_espcfg.distance;
    esp["flags"]         = g_espcfg.flags;
    esp["offscreen"]     = g_espcfg.offscreen;
    esp["max_distance"]  = g_espcfg.max_distance;
    esp["box_padding"]   = g_espcfg.box_padding;
    esp["color_enemy"]   = g_espcfg.color_enemy;
    esp["color_team"]    = g_espcfg.color_team;
    esp["color_downed"]  = g_espcfg.color_downed;
    esp["color_skel"]    = g_espcfg.color_skeleton;
    esp["color_visible"] = g_espcfg.color_visible;

    json& misc = root["misc"];
    misc["bunny_hop"]     = g_movcfg.bunny_hop;
    misc["auto_strafe"]   = g_movcfg.auto_strafe;
    misc["edge_jump"]     = g_movcfg.edge_jump;
    misc["jump_key_hold"] = g_movcfg.jump_key_hold;
    misc["bhop_key"]      = g_movcfg.bhop_key;
    misc["strafe_gain"]   = g_movcfg.strafe_gain;

    json& trig = root["trigger"];
    trig["enabled"]      = g_trigcfg.enabled;
    trig["on_key"]       = g_trigcfg.on_key;
    trig["key"]          = g_trigcfg.key;
    trig["team_check"]   = g_trigcfg.team_check;
    trig["head_only"]    = g_trigcfg.head_only;
    trig["delay_ms"]     = g_trigcfg.delay_ms;
    trig["jitter_ms"]    = g_trigcfg.jitter_ms;
    trig["max_distance"] = g_trigcfg.max_distance;
    trig["wall_mode"]    = g_trigcfg.wall_mode;
    trig["wall_check"]   = g_trigcfg.wall_check;

    json& skin = root["skin"];
    skin["enabled"]        = g_skincfg.enabled;
    skin["paint_kit"]      = g_skincfg.paint_kit;
    skin["seed"]           = g_skincfg.seed;
    skin["wear"]           = g_skincfg.wear;
    skin["stat_trak"]      = g_skincfg.stat_trak;
    skin["entity_quality"] = g_skincfg.entity_quality;

    // Per-weapon overrides. Keys are item definition indices as decimal strings;
    // JSON object keys are strings either way, so this keeps the file readable.
    json& kits = skin["kits"];
    kits = json::object();
    for (const auto& entry : g_skincfg.per_weapon) {
        kits[std::to_string(entry.first)] = entry.second;
    }

    root["version"] = 1;

    // Key binds are saved by registry id, so a config stays valid when a
    // feature is added or reordered.
    json& bnd = root["binds"];
    for (int i = 0; i < binds::count(); ++i) {
        bnd[binds::id_at(i)] = binds::key_at(i);
    }

    const std::string target = path_for(name);
    const std::string temp   = target + ".tmp";

    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out << root.dump(2);
        if (!out.good()) return false;
    }

    fs::rename(temp, target, ec);
    if (ec) {
        fs::remove(target, ec);
        fs::rename(temp, target, ec);
    }
    return !ec;
}

bool Config::load(const std::string& name) {
    if (!name_ok(name)) return false;

    std::ifstream in(path_for(name), std::ios::binary);
    if (!in.is_open()) return false;

    json root;
    try {
        in >> root;
    } catch (const json::exception&) {
        return false;
    }
    if (!root.is_object()) return false;

    const json aim = root.value("aim", json::object());
    g_aimcfg.enabled      = get_or(aim, "enabled",      g_aimcfg.enabled);
    g_aimcfg.team_check   = get_or(aim, "team_check",   g_aimcfg.team_check);
    g_aimcfg.visible_only = get_or(aim, "visible_only", g_aimcfg.visible_only);
    g_aimcfg.on_key       = get_or(aim, "on_key",       g_aimcfg.on_key);
    g_aimcfg.key          = get_or(aim, "key",          g_aimcfg.key);
    g_aimcfg.bone         = get_or(aim, "bone",         g_aimcfg.bone);
    g_aimcfg.fov          = get_or(aim, "fov",          g_aimcfg.fov);
    g_aimcfg.smooth       = get_or(aim, "smooth",       g_aimcfg.smooth);
    g_aimcfg.rcs_x        = get_or(aim, "rcs_x",        g_aimcfg.rcs_x);
    g_aimcfg.rcs_y        = get_or(aim, "rcs_y",        g_aimcfg.rcs_y);
    g_aimcfg.auto_fire    = get_or(aim, "auto_fire",    g_aimcfg.auto_fire);
    g_aimcfg.max_distance = get_or(aim, "max_distance", g_aimcfg.max_distance);
    g_aimcfg.min_health   = get_or(aim, "min_health",   g_aimcfg.min_health);
    g_aimcfg.wall_mode    = get_or(aim, "wall_mode",   g_aimcfg.wall_mode);
    g_aimcfg.wall_check   = get_or(aim, "wall_check",  g_aimcfg.wall_check);
    g_aimcfg.wallbang     = get_or(aim, "wallbang",    g_aimcfg.wallbang);

    const json rage = root.value("rage", json::object());
    g_ragecfg.enabled       = get_or(rage, "enabled",       g_ragecfg.enabled);
    g_ragecfg.team_check    = get_or(rage, "team_check",    g_ragecfg.team_check);
    g_ragecfg.auto_fire     = get_or(rage, "auto_fire",     g_ragecfg.auto_fire);
    g_ragecfg.prefer_head   = get_or(rage, "prefer_head",   g_ragecfg.prefer_head);
    g_ragecfg.visible_only  = get_or(rage, "visible_only",  g_ragecfg.visible_only);
    g_ragecfg.fov           = get_or(rage, "fov",           g_ragecfg.fov);
    g_ragecfg.min_hitchance = get_or(rage, "min_hitchance", g_ragecfg.min_hitchance);
    g_ragecfg.min_damage    = get_or(rage, "min_damage",    g_ragecfg.min_damage);
    g_ragecfg.smooth        = get_or(rage, "smooth",        g_ragecfg.smooth);
    g_ragecfg.on_key        = get_or(rage, "on_key",        g_ragecfg.on_key);
    g_ragecfg.key           = get_or(rage, "key",           g_ragecfg.key);
    g_ragecfg.force_safe    = get_or(rage, "force_safe",    g_ragecfg.force_safe);
    g_ragecfg.safe_radius   = get_or(rage, "safe_radius",   g_ragecfg.safe_radius);
    g_ragecfg.max_distance  = get_or(rage, "max_distance",  g_ragecfg.max_distance);

    const json aa = root.value("antiaim", json::object());
    g_aacfg.enabled      = get_or(aa, "enabled",      g_aacfg.enabled);
    g_aacfg.pitch_mode   = get_or(aa, "pitch_mode",   g_aacfg.pitch_mode);
    g_aacfg.yaw_base     = get_or(aa, "yaw_base",     g_aacfg.yaw_base);
    g_aacfg.yaw_add      = get_or(aa, "yaw_add",      g_aacfg.yaw_add);
    g_aacfg.jitter       = get_or(aa, "jitter",       g_aacfg.jitter);
    g_aacfg.jitter_range = get_or(aa, "jitter_range", g_aacfg.jitter_range);
    g_aacfg.desync       = get_or(aa, "desync",       g_aacfg.desync);
    g_aacfg.desync_flip_key = get_or(aa, "desync_flip_key", g_aacfg.desync_flip_key);
    g_aacfg.extend       = get_or(aa, "extend",       g_aacfg.extend);
    g_aacfg.fakelag_ticks = get_or(aa, "fakelag",     g_aacfg.fakelag_ticks);
    g_aacfg.fakelag_on_move  = get_or(aa, "fakelag_on_move",  g_aacfg.fakelag_on_move);
    g_aacfg.fakelag_on_shoot = get_or(aa, "fakelag_on_shoot", g_aacfg.fakelag_on_shoot);

    const json esp = root.value("esp", json::object());
    g_espcfg.enabled      = get_or(esp, "enabled",      g_espcfg.enabled);
    g_espcfg.boxes        = get_or(esp, "boxes",        g_espcfg.boxes);
    g_espcfg.box_corner   = get_or(esp, "box_corner",   g_espcfg.box_corner);
    g_espcfg.box_filled   = get_or(esp, "box_filled",   g_espcfg.box_filled);
    g_espcfg.skeleton     = get_or(esp, "skeleton",     g_espcfg.skeleton);
    g_espcfg.head_dot     = get_or(esp, "head_dot",     g_espcfg.head_dot);
    g_espcfg.health_bar   = get_or(esp, "health_bar",   g_espcfg.health_bar);
    g_espcfg.armor_bar    = get_or(esp, "armor_bar",    g_espcfg.armor_bar);
    g_espcfg.name         = get_or(esp, "name",         g_espcfg.name);
    g_espcfg.weapon       = get_or(esp, "weapon",       g_espcfg.weapon);
    g_espcfg.distance     = get_or(esp, "distance",     g_espcfg.distance);
    g_espcfg.flags        = get_or(esp, "flags",        g_espcfg.flags);
    g_espcfg.offscreen    = get_or(esp, "offscreen",    g_espcfg.offscreen);
    g_espcfg.max_distance = get_or(esp, "max_distance", g_espcfg.max_distance);
    g_espcfg.box_padding  = get_or(esp, "box_padding",  g_espcfg.box_padding);
    read_color(esp, "color_enemy",   g_espcfg.color_enemy);
    read_color(esp, "color_team",    g_espcfg.color_team);
    read_color(esp, "color_downed",  g_espcfg.color_downed);
    read_color(esp, "color_skel",    g_espcfg.color_skeleton);
    read_color(esp, "color_visible", g_espcfg.color_visible);

    const json misc = root.value("misc", json::object());
    g_movcfg.bunny_hop     = get_or(misc, "bunny_hop",     g_movcfg.bunny_hop);
    g_movcfg.auto_strafe   = get_or(misc, "auto_strafe",   g_movcfg.auto_strafe);
    g_movcfg.edge_jump     = get_or(misc, "edge_jump",     g_movcfg.edge_jump);
    g_movcfg.jump_key_hold = get_or(misc, "jump_key_hold", g_movcfg.jump_key_hold);
    g_movcfg.bhop_key      = get_or(misc, "bhop_key",      g_movcfg.bhop_key);
    g_movcfg.strafe_gain   = get_or(misc, "strafe_gain",   g_movcfg.strafe_gain);

    const json trig = root.value("trigger", json::object());
    g_trigcfg.enabled    = get_or(trig, "enabled",    g_trigcfg.enabled);
    g_trigcfg.on_key     = get_or(trig, "on_key",     g_trigcfg.on_key);
    g_trigcfg.key        = get_or(trig, "key",        g_trigcfg.key);
    g_trigcfg.team_check = get_or(trig, "team_check", g_trigcfg.team_check);
    g_trigcfg.head_only  = get_or(trig, "head_only",  g_trigcfg.head_only);
    g_trigcfg.delay_ms   = get_or(trig, "delay_ms",   g_trigcfg.delay_ms);
    g_trigcfg.jitter_ms  = get_or(trig, "jitter_ms",  g_trigcfg.jitter_ms);
    g_trigcfg.max_distance = get_or(trig, "max_distance", g_trigcfg.max_distance);
    g_trigcfg.wall_mode  = get_or(trig, "wall_mode",  g_trigcfg.wall_mode);
    g_trigcfg.wall_check = get_or(trig, "wall_check", g_trigcfg.wall_check);

    const json skin = root.value("skin", json::object());
    g_skincfg.enabled        = get_or(skin, "enabled",        g_skincfg.enabled);
    g_skincfg.paint_kit      = get_or(skin, "paint_kit",      g_skincfg.paint_kit);
    g_skincfg.seed           = get_or(skin, "seed",           g_skincfg.seed);
    g_skincfg.wear           = get_or(skin, "wear",           g_skincfg.wear);
    g_skincfg.stat_trak      = get_or(skin, "stat_trak",      g_skincfg.stat_trak);
    g_skincfg.entity_quality = get_or(skin, "entity_quality", g_skincfg.entity_quality);

    g_skincfg.per_weapon.clear();
    if (const auto kits = skin.find("kits"); kits != skin.end() && kits->is_object()) {
        for (auto it = kits->begin(); it != kits->end(); ++it) {
            if (!it.value().is_number_integer()) continue;

            const int def = std::atoi(it.key().c_str());
            if (def > 0) g_skincfg.per_weapon[def] = it.value().get<int>();
        }
    }

    // A loaded profile is a full replacement: force the next tick to clear every
    // weapon and repaint from the new map, so nothing from the old profile
    // survives on a gun that the new one does not mention.
    g_skinchanger.request_refresh();

    const json bnd = root.value("binds", json::object());
    for (int i = 0; i < binds::count(); ++i) {
        const char* id = binds::id_at(i);
        binds::set_key(id, get_or(bnd, id, binds::key_at(i)));
    }

    return true;
}

void Config::reset_defaults() {
    g_aimcfg  = AimbotConfig{};
    g_ragecfg = RagebotConfig{};
    g_aacfg   = AntiAimConfig{};
    g_espcfg  = ESPConfig{};
    g_movcfg  = MovementConfig{};
    g_trigcfg = TriggerConfig{};
    g_skincfg = SkinConfig{};
}

std::vector<std::string> Config::list() const {
    std::vector<std::string> out;

    std::error_code ec;
    if (!fs::is_directory(directory(), ec)) return out;

    for (const auto& entry : fs::directory_iterator(directory(), ec)) {
        if (!entry.is_regular_file(ec)) continue;
        if (entry.path().extension() != kExtension) continue;
        out.push_back(entry.path().stem().string());
    }

    std::sort(out.begin(), out.end());
    return out;
}
