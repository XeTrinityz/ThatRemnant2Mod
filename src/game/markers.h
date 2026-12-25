#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "xt/unreal/ue.h"
#include "trm.h"

namespace xt
{
    class Choice;
    class Slider;
    class Toggle;
}

// Enemies, people, loot and places in the area, drawn over the game by the kit.
namespace trm::markers
{
    enum class Kind
    {
        Enemy,
        Person,
        Friend,
        Gear,
        Supply,
        Chest,
        Stone,
        Exit,
        Count,
    };
    inline constexpr size_t Kinds = static_cast<size_t>(Kind::Count);

    // The rows of one kind. `range` is in metres and null for a kind that shows at any distance.
    struct Rows
    {
        xt::Toggle* shown = nullptr;
        xt::Slider* range = nullptr;
        xt::Choice* style = nullptr;
        // Only for enemies and friends.
        xt::Toggle* health = nullptr;
    };

    // Before the first frame. In the order of Kind.
    void Use(const std::array<Rows, Kinds>& rows);

    struct Place
    {
        uint64_t key = 0;
        Kind kind{};
        std::string label;
        ue::FVector at;
        float metres = 0;
    };

    // Game thread. Everything in the area that isn't used up, whether its row is on or not. Asking keeps the search going
    // for a moment, so the first answers are short.
    std::vector<Place> Places();
    // Game thread. The enemies alive in the area. Asking keeps the search going like it does for Places.
    std::vector<ue::UObject*> Enemies();

    // Game thread, every tick. Does nothing while every row is off and nobody asked for the places.
    void Update();
}
