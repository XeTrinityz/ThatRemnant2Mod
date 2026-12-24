#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "game/game.h"

namespace trm::traits
{
    // GunfireRuntime.TraitInfo.
    struct Learned
    {
        uint8_t mods[0x28];
        int32_t level;
        // -1 when it isn't worn.
        int32_t slot;
        int32_t data;
        ue::UObject* type;
        bool fresh;
        ue::UObject* live;
    };
    static_assert(sizeof(Learned) == 0x50 && offsetof(Learned, type) == 0x38 && offsetof(Learned, live) == 0x48);

    // Game thread.
    inline ue::UObject* Of(ue::UObject* pawn)
    {
        return pawn ? game::Read<ue::UObject*>(pawn, "Character_Master_Player_C", "Traits").value_or(nullptr) : nullptr;
    }

    inline std::vector<Learned> All(ue::UObject* pawn)
    {
        return game::List<Learned>(Of(pawn), "TraitsComponent", "Traits");
    }
}
