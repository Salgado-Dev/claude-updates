// src/game/bone.hpp
// Skeleton topology used by the ESP renderer and the hitscan resolver.
#pragma once

#include <array>
#include <cstdint>

#include "../process/offsets.hpp"

namespace skeleton {

struct Link {
    int from;
    int to;
};

// Draw order matters: torso first, then limbs, so limbs paint over the chest line.
inline constexpr std::array<Link, 17> kLinks{ {
    { bone_id::head,       bone_id::neck       },
    { bone_id::neck,       bone_id::spine_3    },
    { bone_id::spine_3,    bone_id::spine_2    },
    { bone_id::spine_2,    bone_id::spine_1    },
    { bone_id::spine_1,    bone_id::pelvis     },
    { bone_id::spine_3,    bone_id::l_clavicle },
    { bone_id::l_clavicle, bone_id::l_upperarm },
    { bone_id::l_upperarm, bone_id::l_forearm  },
    { bone_id::l_forearm,  bone_id::l_hand     },
    { bone_id::spine_3,    bone_id::r_clavicle },
    { bone_id::r_clavicle, bone_id::r_upperarm },
    { bone_id::r_upperarm, bone_id::r_forearm  },
    { bone_id::r_forearm,  bone_id::r_hand     },
    { bone_id::pelvis,     bone_id::l_thigh    },
    { bone_id::l_thigh,    bone_id::l_calf     },
    { bone_id::pelvis,     bone_id::r_thigh    },
    { bone_id::r_thigh,    bone_id::r_calf     },
} };

// Hitbox candidates in priority order, used by the ragebot.
inline constexpr std::array<int, 6> kHitScan{ {
    bone_id::head,
    bone_id::neck,
    bone_id::spine_3,
    bone_id::spine_1,
    bone_id::pelvis,
    bone_id::spine_2,
} };

} // namespace skeleton
