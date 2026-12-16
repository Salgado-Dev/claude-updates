// src/config/config.cpp
#include "config.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "nlohmann/json.hpp"

#include "../core/log.hpp"

#include "../features/aimbot.hpp"
#include "../features/esp.hpp"
#include "../features/movement.hpp"
#include "../features/ragebot.hpp"
#include "../features/skinchanger.hpp"
#include "../features/triggerbot.hpp"

#include "../game/wallcheck.hpp"

#include "../overlay/binds.hpp"
#include "../overlay/ui.hpp"
#include <mutex>

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

constexpr const char* kExtension = ".json";
constexpr size_t      kMaxNameLen = 48;

unsigned long long steady_ms() {
    using namespace std::chrono;
    return static_cast<unsigned long long>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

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

std::string Config::backup_for(const std::string& name) {
    return path_for(name) + ".bak";
}

// FNV-1a over the live settings. A save can only be skipped when the hash is
// unchanged, so this has to see every field that Config::save writes - including
// the per-weapon kit map, whose contents are hashed pair by pair (its raw bytes
// carry node pointers that move on rebalance).
uint64_t Config::fingerprint() {
    uint64_t h = 1469598103934665603ull;

    const auto mix = [&h](const void* data, size_t n) {
        const auto* b = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < n; ++i) {
            h ^= b[i];
            h *= 1099511628211ull;
        }
    };

    mix(&g_aimcfg,  sizeof(g_aimcfg));
    mix(&g_ragecfg, sizeof(g_ragecfg));
    mix(&g_espcfg,  sizeof(g_espcfg));
    mix(&g_movcfg,  sizeof(g_movcfg));
    mix(&g_trigcfg, sizeof(g_trigcfg));

    // SkinConfig holds a std::map, so its scalars and its entries are hashed
    // separately instead of as one object.
    SkinConfig skin_snap;
    { std::lock_guard<std::mutex> lk(g_skincfg_mtx); skin_snap = g_skincfg; }
    mix(&skin_snap.enabled,        sizeof(skin_snap.enabled));
    mix(&skin_snap.paint_kit,      sizeof(skin_snap.paint_kit));
    mix(&skin_snap.seed,           sizeof(skin_snap.seed));
    mix(&skin_snap.wear,           sizeof(skin_snap.wear));
    mix(&skin_snap.stat_trak,      sizeof(skin_snap.stat_trak));
    mix(&skin_snap.entity_quality, sizeof(skin_snap.entity_quality));

    for (const auto& entry : skin_snap.per_weapon) {
        mix(&entry.first,  sizeof(entry.first));
        mix(&entry.second, sizeof(entry.second));
    }

    for (int i = 0; i < binds::count(); ++i) {
        const int key = binds::key_at(i);
        mix(&key, sizeof(key));
    }

    // The menu's own mode is not a feature setting, but an autosave that skipped
    // a flip of it would drop the mode on the next start.
    mix(&ui::g_donkey, sizeof(ui::g_donkey));

    return h;
}

bool Config::save(const std::string& name) {
    if (!name_ok(name)) return false;

    std::error_code ec;
    fs::create_directories(directory(), ec);

    SkinConfig skin_snap;
    { std::lock_guard<std::mutex> lk(g_skincfg_mtx); skin_snap = g_skincfg; }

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
    aim["fire_tolerance"] = g_aimcfg.fire_tolerance;
    aim["stick_bonus"]   = g_aimcfg.stick_bonus;
    aim["visible_bonus"] = g_aimcfg.visible_bonus;
    aim["priority"]      = g_aimcfg.priority;

    json& rage = root["rage"];
    rage["enabled"]       = g_ragecfg.enabled;
    rage["team_check"]    = g_ragecfg.team_check;
    rage["visible_only"]  = g_ragecfg.visible_only;
    rage["auto_fire"]     = g_ragecfg.auto_fire;
    rage["prefer_head"]   = g_ragecfg.prefer_head;
    rage["psilent"]       = g_ragecfg.psilent;
    rage["fov"]           = g_ragecfg.fov;
    rage["min_hitchance"] = g_ragecfg.min_hitchance;
    rage["smooth"]        = g_ragecfg.smooth;
    rage["on_key"]        = g_ragecfg.on_key;
    rage["key"]           = g_ragecfg.key;
    rage["force_safe"]    = g_ragecfg.force_safe;
    rage["safe_radius"]   = g_ragecfg.safe_radius;
    rage["max_distance"]  = g_ragecfg.max_distance;

    json& bwall = rage["brockall"];
    bwall["enabled"]      = g_ragecfg.brockall;
    bwall["open"]         = g_ragecfg.brockall_open;
    bwall["power"]        = g_ragecfg.brockall_power;
    bwall["max_distance"] = g_ragecfg.brockall_max_distance;
    bwall["min_damage"]   = g_ragecfg.brockall_min_damage;
    rage["perfect_only"]  = g_ragecfg.perfect_only;

    json& esp = root["esp"];
    esp["enabled"]       = g_espcfg.enabled;
    esp["boxes"]         = g_espcfg.boxes;
    esp["box_corner"]    = g_espcfg.box_corner;
    esp["box_filled"]    = g_espcfg.box_filled;
    esp["skeleton"]      = g_espcfg.skeleton;
    esp["head_dot"]      = g_espcfg.head_dot;
    esp["health_bar"]    = g_espcfg.health_bar;
    esp["health_text"]   = g_espcfg.health_text;
    esp["armor_bar"]     = g_espcfg.armor_bar;
    esp["name"]          = g_espcfg.name;
    esp["weapon"]        = g_espcfg.weapon;
    esp["distance"]      = g_espcfg.distance;
    esp["flags"]         = g_espcfg.flags;
    esp["offscreen"]     = g_espcfg.offscreen;
    esp["fov_circle"]    = g_espcfg.fov_circle;
    esp["damage_crosshair"] = g_espcfg.damage_crosshair;
    esp["max_distance"]  = g_espcfg.max_distance;
    esp["box_padding"]   = g_espcfg.box_padding;
    esp["color_enemy"]   = g_espcfg.color_enemy;
    esp["color_team"]    = g_espcfg.color_team;
    esp["color_downed"]  = g_espcfg.color_downed;
    esp["color_skel"]    = g_espcfg.color_skeleton;
    esp["color_visible"] = g_espcfg.color_visible;
    esp["color_aim"]     = g_espcfg.color_aim;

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
    skin["enabled"]        = skin_snap.enabled;
    skin["paint_kit"]      = skin_snap.paint_kit;
    skin["seed"]           = skin_snap.seed;
    skin["wear"]           = skin_snap.wear;
    skin["stat_trak"]      = skin_snap.stat_trak;
    skin["entity_quality"] = skin_snap.entity_quality;

    // Per-weapon overrides. Keys are item definition indices as decimal strings;
    // JSON object keys are strings either way, so this keeps the file readable.
    json& kits = skin["kits"];
    kits = json::object();
    for (const auto& entry : skin_snap.per_weapon) {
        kits[std::to_string(entry.first)] = entry.second;
    }

    // Interface mode travels with the profile: a config that leaves every label
    // as "?" is a config for someone learning the menu, and loading it should
    // bring that with it.
    json& gui = root["ui"];
    gui["donkey"] = ui::g_donkey;

    root["version"] = 7;

    // Key binds are saved by registry id, so a config stays valid when a
    // feature is added or reordered.
    json& bnd = root["binds"];
    for (int i = 0; i < binds::count(); ++i) {
        bnd[binds::id_at(i)] = binds::key_at(i);
    }

    const std::string target = path_for(name);
    const std::string temp   = target + ".tmp";
    const std::string backup = backup_for(name);

    // The previous good file becomes the fallback before it is replaced. A save
    // that dies between the write and the rename then costs nothing: load() reads
    // the backup when the main file is missing or unparseable.
    std::error_code bec;
    if (fs::exists(target, bec) && !bec) {
        fs::copy_file(target, backup, fs::copy_options::overwrite_existing, bec);
    }

    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out << root.dump(2);
        if (!out.good()) return false;
    }

    ec.clear();
    fs::rename(temp, target, ec);
    if (ec) {
        fs::remove(target, ec);
        fs::rename(temp, target, ec);
    }
    if (ec) return false;

    m_active     = name;
    m_saved_hash = fingerprint();
    m_armed      = true;
    return true;
}

bool Config::load(const std::string& name) {
    if (!name_ok(name)) return false;

    json root;
    bool parsed = false;

    for (int attempt = 0; attempt < 2 && !parsed; ++attempt) {
        const std::string path = (attempt == 0) ? path_for(name) : backup_for(name);

        std::ifstream in(path, std::ios::binary);
        if (!in.is_open()) continue;

        try {
            in >> root;
            parsed = root.is_object();
        } catch (const json::exception&) {
            parsed = false;
        }

        if (parsed && attempt == 1) {
            logx::warn("config: %s was unreadable, restored the backup", path.c_str());
        }
    }

    if (!parsed) return false;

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
    g_aimcfg.fire_tolerance = get_or(aim, "fire_tolerance", g_aimcfg.fire_tolerance);
    g_aimcfg.stick_bonus  = get_or(aim, "stick_bonus",  g_aimcfg.stick_bonus);
    g_aimcfg.visible_bonus = get_or(aim, "visible_bonus", g_aimcfg.visible_bonus);
    g_aimcfg.priority     = get_or(aim, "priority",     g_aimcfg.priority);

    const json rage = root.value("rage", json::object());
    g_ragecfg.enabled       = get_or(rage, "enabled",       g_ragecfg.enabled);
    g_ragecfg.team_check    = get_or(rage, "team_check",    g_ragecfg.team_check);
    g_ragecfg.auto_fire     = get_or(rage, "auto_fire",     g_ragecfg.auto_fire);
    g_ragecfg.prefer_head   = get_or(rage, "prefer_head",   g_ragecfg.prefer_head);
    g_ragecfg.psilent       = get_or(rage, "psilent", get_or(rage, "silent",
                                                              g_ragecfg.psilent));
    g_ragecfg.visible_only  = get_or(rage, "visible_only",  g_ragecfg.visible_only);
    g_ragecfg.fov           = get_or(rage, "fov",           g_ragecfg.fov);
    g_ragecfg.min_hitchance = get_or(rage, "min_hitchance", g_ragecfg.min_hitchance);
    g_ragecfg.smooth        = get_or(rage, "smooth",        g_ragecfg.smooth);
    g_ragecfg.on_key        = get_or(rage, "on_key",        g_ragecfg.on_key);
    g_ragecfg.key           = get_or(rage, "key",           g_ragecfg.key);
    g_ragecfg.force_safe    = get_or(rage, "force_safe",    g_ragecfg.force_safe);
    g_ragecfg.safe_radius   = get_or(rage, "safe_radius",   g_ragecfg.safe_radius);
    g_ragecfg.max_distance  = get_or(rage, "max_distance",  g_ragecfg.max_distance);

    const json bwall = rage.value("brockall", json::object());
    g_ragecfg.brockall              = get_or(bwall, "enabled",      g_ragecfg.brockall);
    g_ragecfg.brockall_open         = get_or(bwall, "open",         g_ragecfg.brockall_open);
    g_ragecfg.brockall_power        = get_or(bwall, "power",        g_ragecfg.brockall_power);
    g_ragecfg.brockall_max_distance = get_or(bwall, "max_distance", g_ragecfg.brockall_max_distance);
    g_ragecfg.brockall_min_damage   = get_or(bwall, "min_damage",   g_ragecfg.brockall_min_damage);
    g_ragecfg.perfect_only          = get_or(rage,  "perfect_only", g_ragecfg.perfect_only);

    const json esp = root.value("esp", json::object());
    g_espcfg.enabled      = get_or(esp, "enabled",      g_espcfg.enabled);
    g_espcfg.boxes        = get_or(esp, "boxes",        g_espcfg.boxes);
    g_espcfg.box_corner   = get_or(esp, "box_corner",   g_espcfg.box_corner);
    g_espcfg.box_filled   = get_or(esp, "box_filled",   g_espcfg.box_filled);
    g_espcfg.skeleton     = get_or(esp, "skeleton",     g_espcfg.skeleton);
    g_espcfg.head_dot     = get_or(esp, "head_dot",     g_espcfg.head_dot);
    g_espcfg.health_bar   = get_or(esp, "health_bar",   g_espcfg.health_bar);
    g_espcfg.health_text  = get_or(esp, "health_text",  g_espcfg.health_text);
    g_espcfg.armor_bar    = get_or(esp, "armor_bar",    g_espcfg.armor_bar);
    g_espcfg.name         = get_or(esp, "name",         g_espcfg.name);
    g_espcfg.weapon       = get_or(esp, "weapon",       g_espcfg.weapon);
    g_espcfg.distance     = get_or(esp, "distance",     g_espcfg.distance);
    g_espcfg.flags        = get_or(esp, "flags",        g_espcfg.flags);
    g_espcfg.offscreen    = get_or(esp, "offscreen",    g_espcfg.offscreen);
    g_espcfg.fov_circle   = get_or(esp, "fov_circle",   g_espcfg.fov_circle);
    g_espcfg.damage_crosshair = get_or(esp, "damage_crosshair", g_espcfg.damage_crosshair);
    g_espcfg.max_distance = get_or(esp, "max_distance", g_espcfg.max_distance);
    g_espcfg.box_padding  = get_or(esp, "box_padding",  g_espcfg.box_padding);
    read_color(esp, "color_enemy",   g_espcfg.color_enemy);
    read_color(esp, "color_team",    g_espcfg.color_team);
    read_color(esp, "color_downed",  g_espcfg.color_downed);
    read_color(esp, "color_skel",    g_espcfg.color_skeleton);
    read_color(esp, "color_visible", g_espcfg.color_visible);
    read_color(esp, "color_aim",     g_espcfg.color_aim);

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
    {
        std::lock_guard<std::mutex> lk(g_skincfg_mtx);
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

    const json gui = root.value("ui", json::object());
    ui::g_donkey = get_or(gui, "donkey", ui::g_donkey);

    // v1 -> v2. The aimbot's crosshair gate was circular: it required
    // m_iIDEntIndex to already name the target, which is the one thing an aim
    // assist cannot produce before it aims. Mode 1 therefore rejected every
    // candidate it was meant to reach, and a saved config kept it in that state.
    // The spotted mask is the filter that can answer before the crosshair
    // arrives, so migration moves the gate rather than disabling it.
    const int version = root.value("version", 1);
    if (version < 2 && g_aimcfg.wall_check && g_aimcfg.wall_mode == wall::crosshair) {
        g_aimcfg.wall_mode = wall::spotted;
        logx::info("config: aim gate migrated crosshair -> spotted (v1 had a "
                   "circular visibility gate)");
    }

    // v2 -> v3. `visible_only` is now the one thing that can veto a candidate, and
    // a profile saved while it was a scoring preference would arrive switched on
    // and quietly disarm the assist. Clear it once.
    if (version < 3 && g_aimcfg.visible_only) {
        g_aimcfg.visible_only = false;
        logx::info("config: aim visible_only cleared (v2 saved it as a veto)");
    }

    // v3 -> v4/v5. The FOV ring used to be skipped entirely whenever the radius
    // landed outside the frame - which is every value the ragebot can produce, so
    // a profile that had it on never drew it. It is drawn on the screen edge now,
    // so switch it on once and let the user decide after seeing it.
    if (version < 5) {
        g_espcfg.fov_circle = true;
        logx::info("config: FOV circle enabled (the old draw skipped huge radii)");
    }

    // v6 -> v7. AnimGraph 2 renumbered every bone: head moved 6 -> 7, neck 5 -> 6,
    // chest (spine_3) 4 -> 23, stomach (spine_1) 2 -> 3, pelvis 0 -> 1. A saved
    // aim bone kept the old number and would land on the wrong joint (6 is the
    // neck now). Map the five menu choices once, and turn the box on so the fixed
    // feet-to-head rectangle is visible right after the update.
    if (version < 7) {
        switch (g_aimcfg.bone) {
            case 6:  g_aimcfg.bone = bone_id::head;   break;   // old head
            case 5:  g_aimcfg.bone = bone_id::neck;   break;   // old neck
            case 4:  g_aimcfg.bone = bone_id::chest;  break;   // old spine_3
            case 2:  g_aimcfg.bone = bone_id::spine_1; break;  // old spine_1
            case 0:  g_aimcfg.bone = bone_id::pelvis; break;   // old pelvis
            default: g_aimcfg.bone = bone_id::head;   break;
        }
        g_espcfg.boxes = true;
        logx::info("config: aim bone remapped to AG2 id %d, box enabled",
                   g_aimcfg.bone);
    }

    m_active     = name;
    m_saved_hash = fingerprint();
    m_armed      = true;
    return true;
}

void Config::autosave_tick() {
    // Two seconds of quiet after the last change, then one write. Dragging a
    // slider through forty values is one save, not forty.
    constexpr unsigned long long kQuietMs = 2000;

    // The render loop runs at display rate. Fingerprinting every frame would be
    // a few hundred comparisons for an answer that cannot change that fast.
    constexpr unsigned long long kProbeMs = 200;

    const unsigned long long now = steady_ms();
    if (m_last_probe != 0 && now - m_last_probe < kProbeMs) return;
    m_last_probe = now;

    const uint64_t now_hash = fingerprint();

    if (!m_armed) {
        m_armed      = true;
        m_saved_hash = now_hash;
        return;
    }

    if (now_hash == m_saved_hash) {
        m_pending_at = 0;
        return;
    }

    if (m_pending_at == 0 || now_hash != m_pending_hash) {
        m_pending_hash = now_hash;
        m_pending_at   = now;
        // A settings change landed: nudge the skinchanger immediately so the
        // player sees it on the next tick instead of waiting for the 100ms poll.
        g_skinchanger.request_refresh();
        return;
    }

    if (now - m_pending_at < kQuietMs) return;

    if (save(m_active)) {
        logx::info("config: autosaved '%s'", m_active.c_str());
    }
    m_pending_at = 0;
}

void Config::reset_defaults() {
    g_aimcfg  = AimbotConfig{};
    g_ragecfg = RagebotConfig{};
    g_espcfg  = ESPConfig{};
    g_movcfg  = MovementConfig{};
    g_trigcfg = TriggerConfig{};
    {
        std::lock_guard<std::mutex> lk(g_skincfg_mtx);
        g_skincfg = SkinConfig{};
    }
    g_skinchanger.request_refresh();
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
