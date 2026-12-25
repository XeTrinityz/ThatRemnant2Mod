#include "pages/pages.h"

#include <algorithm>
#include <unordered_map>
#include <vector>

#include "game/items.h"
#include "game/pictures.h"
#include "pages/common.h"
#include "xt/core/log.h"

namespace trm::pages
{
    namespace
    {
        enum State
        {
            Owned,
            NotOwned,
            Locked,
        };

        // Game thread, in the time a tick can spare.
        constexpr int ReadFor = 12;

        Choice* levels = nullptr;

        void Refill(Browser* browser)
        {
            const auto carried = items::Carried();
            const auto upgrades = items::Levels();
            std::unordered_map<std::string_view, int> named;
            for (const auto& item : items::All())
                ++named[item.name];
            std::vector<xt::browse::Entry> entries;
            entries.reserve(items::All().size());
            for (const auto& item : items::All())
            {
                xt::browse::Entry entry;
                entry.key = item.key;
                entry.name = item.name;
                entry.about = item.about;
                entry.tags = item.className;
                // Some share a name, like the keys that fit different doors.
                if (named[item.name] > 1)
                    entry.detail = game::Words(item.className.substr(item.className.find('_') + 1));
                entry.category = static_cast<int>(item.kind);
                const auto held = carried.find(item.className);
                const int count = held == carried.end() ? 0 : held->second;
                entry.values[0] = static_cast<float>(count);
                const auto upgrade = upgrades.find(item.className);
                entry.values[1] = item.topLevel && upgrade != upgrades.end() ? static_cast<float>(upgrade->second) : -1.0f;
                entry.state = !item.licensed ? Locked : count ? Owned : NotOwned;
                entries.push_back(std::move(entry));
            }
            browser->Set(std::move(entries));
        }

        int Level()
        {
            return levels->Index() * 5;
        }

        xt::browse::Outcome Give(const items::Item& item, int count)
        {
            if (!item.licensed)
                return {"You don't own its DLC", true};
            int added = 0;
            switch (items::Give(item, count, Level(), added))
            {
            case items::Gave::Yes:
                log::Info("gave {} {}", added, item.className);
                return {added > 1 ? std::format("Added {}", added) : "Added"};
            case items::Gave::Full:
                if (items::Upgrade(item, Level()))
                    return {std::format("Upgraded to +{}", std::min(Level(), item.topLevel))};
                return {item.unique ? "You already have it, or what it makes" : "You can't carry more", true};
            default:
                return {"The game wouldn't add it", true};
            }
        }
    }

    void AddItems()
    {
        auto& page = catalog::AddPage("Items", "backpack");
        auto* browser = catalog::Make<Browser>("items.all.list", "Items", "Everything in the game");
        browser->categories = {{"Long Guns", "rifle", "rose"}, {"Hand Guns", "pistol", "rose"}, {"Melee", "swords", "rose"},
            {"Armor", "helmet", "blue"}, {"Rings", "ring", "amber"}, {"Amulets", "amulet", "amber"}, {"Relics", "relic", "emerald"},
            {"Relic Fragments", "shard", "emerald"}, {"Weapon Mods", "zap", "purple"}, {"Mutators", "dna", "purple"},
            {"Consumables", "flask", "cyan"}, {"Materials", "cog", "cyan"}, {"Engrams", "mask", "teal"}, {"Prisms", "prism", "teal"},
            {"Quest Items", "scroll", "blue"}};
        browser->art = &pictures::Art;
        browser->columns = {{"Carried", "", {}}, {"Upgrade", "", [](float level) {
            return level < 0 ? std::string{} : std::format("+{:.0f}", level);
        }}};
        browser->states = {"Owned", "Missing", "DLC Needed"};
        browser->primary.label = "Give or Upgrade";
        browser->primary.help = "Upgrades the one you have";
        browser->primary.most = 100;
        browser->primary.many = true;
        browser->primary.run = [browser](const xt::browse::Entry& entry, int count) -> xt::browse::Outcome {
            const auto item = items::Find(entry.key);
            if (!item)
                return {"It's gone", true};
            const auto said = Give(*item, count);
            Refill(browser);
            return said;
        };
        browser->secondary.label = "Remove";
        browser->secondary.help = "Takes it out of your bags";
        browser->secondary.confirm = "It's gone for good, with its upgrades.";
        browser->secondary.most = 100;
        browser->secondary.many = true;
        browser->secondary.run = [browser](const xt::browse::Entry& entry, int count) -> xt::browse::Outcome {
            const auto item = items::Find(entry.key);
            // The archetype stays on without its engram, and then nothing puts it right.
            if (item && item->kind == items::Kind::Engram && items::Worn(*item))
                return {"Put on another archetype first", true};
            const bool removed = item && items::Remove(*item, count);
            Refill(browser);
            return removed ? xt::browse::Outcome{"Removed"} : xt::browse::Outcome{"The game wouldn't remove it", true};
        };
        browser->bulk = {{"Give Missing", [browser](const std::vector<xt::browse::Entry>& shown, int) -> xt::browse::Outcome {
                              int given = 0;
                              for (const auto& entry : shown)
                                  if (const auto item = entry.state == NotOwned ? items::Find(entry.key) : nullptr; item && !Give(*item, 1).failed)
                                      ++given;
                              Refill(browser);
                              return given ? xt::browse::Outcome{std::format("Added {}", given)} : xt::browse::Outcome{"Nothing here is missing", true};
                          },
            "One of each missing item in this list. It stays in your save.", "One of each missing item in the list"},
            {"Upgrade Owned", [browser](const std::vector<xt::browse::Entry>& shown, int) -> xt::browse::Outcome {
                 if (Level() == 0)
                     return {"Pick an upgrade level first", true};
                 int raised = 0;
                 bool any = false;
                 for (const auto& entry : shown)
                 {
                     const auto item = entry.state == Owned ? items::Find(entry.key) : nullptr;
                     if (!item || !item->topLevel)
                         continue;
                     any = true;
                     raised += items::Upgrade(*item, Level());
                 }
                 Refill(browser);
                 if (!any)
                     return {"Only weapons and mutators have upgrades", true};
                 return raised ? xt::browse::Outcome{std::format("Upgraded {}", raised)} : xt::browse::Outcome{"Already at that level or higher", true};
             },
                "Everything you own in this list goes up to the upgrade level you picked. It stays in your save.", "To the upgrade level you picked"}};
        browser->wait = NeedsGame();
        browser->block = []() -> std::string { return game::Joined() ? "Only the host can use this" : ""; };
        browser->lock = [](const xt::browse::Entry& entry) -> std::string { return entry.state == Locked ? "You don't own its DLC" : ""; };
        levels = catalog::Make<Choice>("items.all.level", "Upgrade Level", "For weapons and mutators",
            std::vector<std::string>{"+0", "+5", "+10", "+15", "+20"});
        browser->picks = {levels};
        catalog::AddBrowser(page, "All Items", browser);
        browser->view->Pick(0);
        browser->runSecond->danger = true;
        browser->runSecond->block = Also(browser->runSecond->block, [browser]() -> std::string {
            const auto entry = browser->SelectedEntry();
            return entry && entry->state != Owned ? "You don't have one" : "";
        });
        ticker::WhileMenuOpen([browser, pace = Pace(1000)]() mutable {
            if (!browser->Listed() || !game::HasSave())
                return;
            items::Read(ReadFor);
            if (pace.Due())
                Refill(browser);
        });
    }
}
