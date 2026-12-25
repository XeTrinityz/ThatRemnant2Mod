#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "xt/unreal/ue.h"
#include "trm.h"

// The world the game rolled for this campaign or adventure. Every place and event in it is there from the start, whether
// the player has been there or not. Game thread.
namespace trm::world
{
    struct Zone
    {
        int id = 0;
        std::string name;
        // Like "Losomn".
        std::string land;
        // What sort of place it is, like "Side Dungeon". Empty for the open parts.
        std::string sort;
        bool visited = false;
        ue::FName arrival{};
        bool reachable = false;
    };

    struct Event
    {
        uint64_t key = 0;
        std::string className;
        std::string land;
        int zone = 0;
        bool done = false;
    };

    // Both look the world over again every few seconds while they're asked.
    const std::vector<Zone>& Zones();
    const std::vector<Event>& Events();
    const Zone* Find(int id);

    // The zone's name for a zone object.
    std::string NameOf(ue::UObject* zone);

    // False when the game won't travel now.
    bool TravelTo(const Zone& zone);
}
