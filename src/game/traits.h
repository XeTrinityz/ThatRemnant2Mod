#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "game/game.h"

namespace trm::traits
{
    // GunfireRuntime.TraitModLevel.
    struct Bonus
    {
        uint8_t from;
        uint8_t level;
    };

    // GunfireRuntime.TraitInfo.
    struct Learned
    {
        // From an archetype or item that's on, and gone with it. The game takes no points for it.
        bool onLoan;
        ue::TArray<Bonus> bonuses;
        ue::TArray<Bonus> higherMost;
        int32_t level;
        // -1 when it isn't worn.
        int32_t slot;
        int32_t data;
        ue::UObject* type;
        bool fresh;
        ue::UObject* live;
    };
    static_assert(sizeof(Learned) == 0x50 && offsetof(Learned, level) == 0x28 && offsetof(Learned, type) == 0x38 && offsetof(Learned, live) == 0x48);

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
