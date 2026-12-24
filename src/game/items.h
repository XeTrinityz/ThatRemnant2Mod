#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "xt/unreal/ue.h"
#include "trm.h"

// Everything the game can put in a player's bags, by its real name. Game thread.
namespace trm::items
{
    enum class Kind
    {
        LongGun,
        HandGun,
        Melee,
        Armor,
        Ring,
        Amulet,
        Relic,
        Fragment,
        Mod,
        Mutator,
        Consumable,
        Material,
        Engram,
        Prism,
        Quest,
        Count,
    };

    struct Item
    {
        // Stays the same between sessions.
        uint64_t key = 0;
        std::string package;
        // Like "Ring_SoulShard_C".
        std::string className;
        Kind kind{};
        std::string name;
        std::string about;
        bool unique = false;
        // False for an item from a DLC the player doesn't own.
        bool licensed = true;
        // The highest upgrade the game has for it.
        int topLevel = 0;
    };

    // Reads more of the items for up to `milliseconds`. Loading one takes the game a few, so the list grows while someone
    // looks at it. False once they're all read.
    bool Read(int milliseconds);
    const std::vector<Item>& All();
    const Item* Find(uint64_t key);
    // Reads the one item when it isn't yet. Null for a name the game doesn't have.
    const Item* Named(std::string_view className);

    // How many of each the player carries, by class name. The mods built into their guns count too.
    std::unordered_map<std::string, int> Carried();

    enum class Gave
    {
        Yes,
        Full,
        Failed,
    };
    // `added` gets how many fitted.
    Gave Give(const Item& item, int count, int level, int& added);
    bool Remove(const Item& item, int count);
    bool Worn(const Item& item);
    // Puts on one that's carried, in the `place`th slot of its kind, from 0. False when the game won't.
    bool PutOn(const Item& item, int place);

    // The upgrade of the best one carried, by class name.
    std::unordered_map<std::string, int> Levels();
    // Upgrades every one carried. It never goes down or past the highest. False when nothing changed.
    bool Upgrade(const Item& item, int level);
}
