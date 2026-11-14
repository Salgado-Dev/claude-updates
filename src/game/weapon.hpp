// src/game/weapon.hpp
#pragma once

#include <cstdint>
#include <string_view>

namespace weapons {

constexpr int kInvalid = 0;

// CS2 item definition indices -> compact label. The ESP prints these next to a
// player, so they stay lowercase and short. display_name() is the menu's copy.
constexpr std::string_view name_of(int id) {
    switch (id) {
        case 1:   return "deagle";
        case 2:   return "elite";
        case 3:   return "fiveseven";
        case 4:   return "glock";
        case 7:   return "ak47";
        case 8:   return "aug";
        case 9:   return "awp";
        case 10:  return "famas";
        case 11:  return "g3sg1";
        case 13:  return "galil";
        case 14:  return "m249";
        case 16:  return "m4a4";
        case 17:  return "mac10";
        case 19:  return "p90";
        case 23:  return "mp5sd";
        case 24:  return "ump45";
        case 25:  return "xm1014";
        case 26:  return "bizon";
        case 27:  return "mag7";
        case 28:  return "negev";
        case 29:  return "sawedoff";
        case 30:  return "tec9";
        case 31:  return "zeus";
        case 32:  return "p2000";
        case 33:  return "mp7";
        case 34:  return "mp9";
        case 35:  return "nova";
        case 36:  return "p250";
        case 38:  return "scar20";
        case 39:  return "sg553";
        case 40:  return "ssg08";
        case 60:  return "m4a1-s";
        case 61:  return "usp-s";
        case 63:  return "cz75";
        case 64:  return "r8";
        case 500: return "bayonet";
        case 503: return "classic";
        case 505: return "flip";
        case 506: return "gut";
        case 507: return "karambit";
        case 508: return "m9";
        case 509: return "huntsman";
        case 512: return "falchion";
        case 514: return "bowie";
        case 515: return "butterfly";
        case 516: return "daggers";
        case 517: return "paracord";
        case 518: return "survival";
        case 519: return "ursus";
        case 520: return "navaja";
        case 521: return "nomad";
        case 522: return "stiletto";
        case 523: return "talon";
        case 525: return "skeleton";
        case 526: return "kukri";
        default:  break;
    }
    return "unknown";
}

// Proper name for the skin page cards.
constexpr std::string_view display_name(int id) {
    switch (id) {
        case 1:   return "Desert Eagle";
        case 2:   return "Dual Berettas";
        case 3:   return "Five-SeveN";
        case 4:   return "Glock-18";
        case 7:   return "AK-47";
        case 8:   return "AUG";
        case 9:   return "AWP";
        case 10:  return "FAMAS";
        case 11:  return "G3SG1";
        case 13:  return "Galil AR";
        case 14:  return "M249";
        case 16:  return "M4A4";
        case 17:  return "MAC-10";
        case 19:  return "P90";
        case 23:  return "MP5-SD";
        case 24:  return "UMP-45";
        case 25:  return "XM1014";
        case 26:  return "PP-Bizon";
        case 27:  return "MAG-7";
        case 28:  return "Negev";
        case 29:  return "Sawed-Off";
        case 30:  return "Tec-9";
        case 31:  return "Zeus x27";
        case 32:  return "P2000";
        case 33:  return "MP7";
        case 34:  return "MP9";
        case 35:  return "Nova";
        case 36:  return "P250";
        case 38:  return "SCAR-20";
        case 39:  return "SG 553";
        case 40:  return "SSG 08";
        case 60:  return "M4A1-S";
        case 61:  return "USP-S";
        case 63:  return "CZ75-Auto";
        case 64:  return "R8 Revolver";
        case 500: return "Bayonet";
        case 503: return "Classic Knife";
        case 505: return "Flip Knife";
        case 506: return "Gut Knife";
        case 507: return "Karambit";
        case 508: return "M9 Bayonet";
        case 509: return "Huntsman Knife";
        case 512: return "Falchion Knife";
        case 514: return "Bowie Knife";
        case 515: return "Butterfly Knife";
        case 516: return "Shadow Daggers";
        case 517: return "Paracord Knife";
        case 518: return "Survival Knife";
        case 519: return "Ursus Knife";
        case 520: return "Navaja Knife";
        case 521: return "Nomad Knife";
        case 522: return "Stiletto Knife";
        case 523: return "Talon Knife";
        case 525: return "Skeleton Knife";
        case 526: return "Kukri Knife";
        default:  break;
    }
    return "Unknown";
}

constexpr bool is_sniper(int id) {
    return id == 9 || id == 40 || id == 11 || id == 38;
}

constexpr bool is_pistol(int id) {
    return id >= 1 && id <= 6;
}

// Broad shape class. The skin page picks its vector stand-in from this when
// res/weapons/<def>.png is not on disk, so the grid is never blank.
enum class Class { rifle, smg, sniper, pistol, shotgun, machinegun, knife, other };

constexpr Class class_of(int id) {
    switch (id) {
        case 7:  case 8:  case 10: case 13: case 16: case 39: case 60:
            return Class::rifle;
        case 9:  case 11: case 38: case 40:
            return Class::sniper;
        case 17: case 19: case 23: case 24: case 26: case 33: case 34:
            return Class::smg;
        case 1:  case 2:  case 3:  case 4:  case 30: case 32:
        case 36: case 61: case 63: case 64:
            return Class::pistol;
        case 25: case 27: case 29: case 35:
            return Class::shotgun;
        case 14: case 28:
            return Class::machinegun;
        case 31:
            return Class::other;   // zeus
        default:
            break;
    }

    if (id >= 500 && id <= 526)   return Class::knife;
    if (id >= 5000 && id <= 6000) return Class::knife;
    return Class::other;
}

} // namespace weapons
