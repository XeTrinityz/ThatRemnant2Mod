#include "game/stats.h"

#include <map>
#include <string>
#include <utility>

#include "game/game.h"
#include "xt/unreal/engine.h"
#include "xt/unreal/gamethread.h"

namespace trm::stats
{
    namespace
    {
        // The game keeps any name it's given until it works the stats out again, so this one going missing says it did.
        constexpr const wchar_t* Mark = L"ThatModStats";

        std::map<std::pair<const Feature*, std::string>, float> held;
        bool changed = false;
        ue::UFunction* watched = nullptr;
        engine::Weak maker;

        std::optional<ue::FName> NameOf(const std::wstring& text)
        {
            static std::map<std::wstring, ue::FName> known;
            if (const auto it = known.find(text); it != known.end())
                return it->second;
            const auto name = game::MakeName(text);
            if (name)
                known.emplace(text, *name);
            return name;
        }

        // `nameField` is what the function calls the stat's name.
        void Add(ue::UObject* to, const char* nameField, const std::wstring& stat, float amount)
        {
            if (const auto name = NameOf(stat))
                game::Call(to, "ModifyStat", [&](game::Params& params) { return params.Set(nameField, *name) && params.Set("Value", amount); });
        }

        bool Marked(ue::UObject* stats)
        {
            const auto name = NameOf(Mark);
            return name && game::Return<bool>(stats, "HasStat", [&name](game::Params& params) {
                return params.Set("Name", *name) && params.Set("ApplyMod", false);
            }).value_or(false);
        }

        ue::UObject* Mine()
        {
            return game::Read<ue::UObject*>(game::Pawn(), "Character_Master_Player_C", "StatsComp").value_or(nullptr);
        }

        void AddHeld(ue::UObject* to, const char* nameField)
        {
            Add(to, nameField, Mark, 1);
            for (const auto& [key, amount] : held)
                Add(to, nameField, std::wstring(key.second.begin(), key.second.end()), amount);
        }

        // The game is about to work someone's stats out from what their gear and traits give. Many of them only count
        // through others it makes here, like the damage you take from your armor and reduction. Asking the stats
        // themselves for anything now would start them over, so this goes through the maker the way the game does.
        void Working()
        {
            const auto object = held.empty() ? nullptr : maker.Get();
            const auto stats = object ? game::Read<ue::UObject*>(object, "ComputedStats", "StatsComponent").value_or(nullptr) : nullptr;
            if (stats && stats == Mine())
                AddHeld(object, "Stat");
        }

        void Watch(ue::UObject* stats)
        {
            const auto type = game::Return<ue::UObject*>(stats, "GetComputedStats").value_or(nullptr);
            const auto object = type ? ue::Read<ue::UObject*>(type, xt::unreal::off::ClassDefaultObject) : nullptr;
            const auto function = object ? engine::FindFunction(object, "OnComputeStats") : nullptr;
            if (function && function != watched)
            {
                watched = function;
                maker = engine::MakeWeak(object);
                gamethread::Watch(function, &Working);
            }
        }
    }

    void Hold(const Feature* feature, const char* name, float amount)
    {
        const auto [it, added] = held.try_emplace({feature, name}, amount);
        if (added || it->second != amount)
        {
            it->second = amount;
            changed = true;
        }
    }

    void Release(const Feature* feature)
    {
        changed |= std::erase_if(held, [feature](const auto& entry) { return entry.first.first == feature; }) > 0;
    }

    void Update()
    {
        if (held.empty() && !changed)
            return;
        const auto stats = Mine();
        if (!stats)
            return;
        if (!changed && Marked(stats))
            return;
        changed = false;
        Watch(stats);
        game::Call(stats, "Invalidate");
        game::Call(stats, "ComputeStatsIfDirty");
        if (!held.empty() && !Marked(stats))
            AddHeld(stats, "Name");
    }
}
