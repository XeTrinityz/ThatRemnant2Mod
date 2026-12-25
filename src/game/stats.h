#pragma once

#include "trm.h"

// Adds to the character's own stats, the ones on the game's character sheet. The game works them out again whenever gear
// or a buff changes, which drops what was added, and it never saves them.
namespace trm::stats
{
    // Game thread, every tick the feature is on. `name` is one of the game's, like "RangedDamageMod".
    void Hold(const Feature* feature, const char* name, float amount);
    // Game thread.
    void Release(const Feature* feature);

    // Game thread, every tick.
    void Update();
}
