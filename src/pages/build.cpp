#include "pages/pages.h"

#include <algorithm>
#include <array>
#include <limits>
#include <vector>

#include "game/items.h"
#include "game/pictures.h"
#include "game/traits.h"
#include "pages/common.h"
#include "xt/core/log.h"

namespace trm::pages
{
    namespace
    {
        enum Sort
        {
            Archetype,
            Character,
            Class,
        };
        enum State
        {
            Unlocked,
            NotOwned,
            Locked,
            Prime,
            Sub,
        };

        struct Trait
        {
            uint64_t key;
            std::string package;
            std::string className;
            std::string name;
            std::string about;
            Sort sort;
            int most;
            bool licensed;
        };
        std::vector<Trait> traits;

        using traits::Learned;

        ue::UObject* Traits()
        {
            return traits::Of(game::Pawn());
        }

        void ReadTrait(const game::Shipped& asset)
        {
            if (game::Cut(asset.name))
                return;
            const auto type = game::LoadBlueprint(asset.package);
            const auto traitType = engine::FindClass("Trait");
            const auto defaults = type ? ue::Read<ue::UObject*>(type, xt::unreal::off::ClassDefaultObject) : nullptr;
            if (!defaults || !traitType || !engine::IsA(defaults, traitType))
                return;
            const auto sort = game::Read<ue::UObject*>(defaults, "Trait", "Type").value_or(nullptr);
            const auto sortName = sort ? engine::Name(sort) : std::string{};
            // Perks and skills are traits to the game too.
            if (sortName != "TraitType_Archetype_C" && sortName != "TraitType_Character_C")
                return;
            const auto text = [defaults](const char* property) {
                const auto value = game::Read<ue::FText>(defaults, "ActorModifier", property);
                return value ? game::TextString(*value) : std::string{};
            };
            Trait trait;
            trait.name = text("Label");
            if (trait.name.empty())
                return;
            trait.key = std::hash<std::string>{}(asset.name) | 1;
            trait.package = asset.package;
            trait.className = asset.name;
            if (asset.name.starts_with("Archetype_"))
            {
                // What the archetype itself says is a placeholder. The game shows the one kept for its menu.
                const auto menu = game::LoadBlueprint(asset.package + "_UI");
                const auto page = menu ? ue::Read<ue::UObject*>(menu, xt::unreal::off::ClassDefaultObject) : nullptr;
                const auto about = page ? game::Read<ue::FText>(page, "RemnantArchetype", "Description") : std::nullopt;
                trait.about = about ? game::TextString(*about) : std::string{};
            }
            else
                trait.about = text("Description");
            trait.sort = asset.name.starts_with("Archetype_") ? Class
                       : asset.package.find("/Archetype") != std::string::npos ? Archetype : Character;
            trait.most = game::Read<int32_t>(defaults, "Trait", "MaxLevel").value_or(10);
            trait.licensed = game::Return<bool>(game::Defaults("EntitlementType"), "IsLicensedClass", [type](game::Params& params) {
                return params.Set<ue::UObject*>("WorldContextObject", engine::World()) && params.Set<ue::UObject*>("Class", type);
            }).value_or(true);
            pictures::Want(trait.key, trait.package, "ActorModifier", "Icon");
            traits.push_back(std::move(trait));
        }

        // Game thread. One a tick, since each stalls the game for a moment.
        void ReadTraits()
        {
            static std::vector<game::Shipped> waiting;
            static bool listed = false;
            if (!listed)
            {
                listed = true;
                for (const auto folder : {L"/Game/World_Base/Items", L"/Game/World_DLC1/Items", L"/Game/World_DLC2/Items", L"/Game/World_DLC3/Items"})
                    for (auto& asset : game::ShippedUnder(folder))
                        if (asset.type.ends_with("BlueprintGeneratedClass") &&
                            (asset.name.starts_with("Trait_") || asset.name.starts_with("Archetype_")) &&
                            asset.name.find("_Base") == std::string::npos && !asset.name.ends_with("_UI_C"))
                            waiting.push_back(std::move(asset));
                std::ranges::reverse(waiting);
            }
            if (waiting.empty())
                return;
            const auto one = std::move(waiting.back());
            waiting.pop_back();
            ReadTrait(one);
        }

        const Learned* Find(const std::vector<Learned>& learned, const Trait& trait)
        {
            const auto it = std::ranges::find_if(learned, [&trait](const Learned& one) { return one.type && engine::Name(one.type) == trait.className; });
            return it == learned.end() ? nullptr : &*it;
        }

        std::vector<Learned> AllLearned()
        {
            return traits::All(game::Pawn());
        }

        // The level the game shows, with what archetypes and gear add.
        int LevelOf(const Learned* mine, const Trait& trait)
        {
            int level = mine ? mine->level : 0;
            for (int i = 0; mine && i < mine->bonuses.Num; ++i)
                level += mine->bonuses.Data[i].level;
            return std::min(level, trait.most);
        }

        bool Has(const Trait& trait)
        {
            const auto learned = AllLearned();
            const auto mine = Find(learned, trait);
            return mine && !mine->onLoan;
        }

        // What's put on to wear an archetype. Its levels are in the trait.
        std::string EngramOf(const Trait& trait)
        {
            return "Engram_" + trait.className.substr(std::string_view("Archetype_").size());
        }

        void Refill(Browser* browser, bool classes)
        {
            const auto learned = AllLearned();
            const auto carried = classes ? items::Carried() : std::unordered_map<std::string, int>{};
            std::vector<xt::browse::Entry> entries;
            for (const auto& trait : traits)
            {
                if ((trait.sort == Class) != classes)
                    continue;
                const auto mine = Find(learned, trait);
                // Not every character gets to have one of these, so it's only listed once it's there.
                if (!mine && trait.package.find("/Traits/Extra/") != std::string::npos)
                    continue;
                xt::browse::Entry entry;
                entry.key = trait.key;
                entry.name = trait.name;
                entry.about = trait.about;
                entry.category = classes ? 0 : trait.sort;
                entry.values = {static_cast<float>(LevelOf(mine, trait)), static_cast<float>(trait.most)};
                const bool wearable = !classes || carried.contains(EngramOf(trait));
                entry.state = !trait.licensed ? Locked : !mine || mine->onLoan || !wearable ? NotOwned : classes && mine->slot >= 0 ? mine->slot == 0 ? Prime : Sub : Unlocked;
                entries.push_back(std::move(entry));
            }
            browser->Set(std::move(entries));
        }

        int Points()
        {
            return game::Return<int32_t>(Traits(), "GetAvailableTraitPoints").value_or(0);
        }

        // The points for `level` come with it.
        bool Unlock(const Trait& trait, int level)
        {
            // The game's own unlock takes a class that isn't loaded yet, laid out as a soft pointer.
            const auto type = game::LoadBlueprint(trait.package);
            const auto soft = type ? game::SoftClassOf(trait.package) : std::nullopt;
            return soft && game::Call(Traits(), "K2_UnlockTraitSoft", [&](game::Params& params) {
                return params.Set("TraitBP", *soft) && params.Set("StartingLevel", static_cast<int32_t>(level));
            }) && Has(trait);
        }

        xt::browse::Outcome Raise(const Trait& trait, int count)
        {
            if (!trait.licensed)
                return {"You don't own its DLC", true};
            const auto type = game::LoadBlueprint(trait.package);
            if (!type)
                return {"The game doesn't have it", true};
            if (!Has(trait))
                return Unlock(trait, 0) ? xt::browse::Outcome{"Unlocked"} : xt::browse::Outcome{"The game wouldn't unlock it", true};
            const auto level = [&trait] {
                const auto learned = AllLearned();
                return LevelOf(Find(learned, trait), trait);
            };
            const int before = level();
            if (before >= trait.most)
                return {"Already at its highest", true};
            if (Points() <= 0)
                return {"No trait points left", true};
            for (int i = 0; i < count && Points() > 0 && level() < trait.most; ++i)
                game::Call(Traits(), "Purchase", [type](game::Params& params) { return params.Set<ue::UObject*>("TraitBP", type); });
            const int now = level();
            return now > before ? xt::browse::Outcome{std::format("Level {}", now)} : xt::browse::Outcome{"It can't go higher yet", true};
        }

        // Adds points past the game's limit. It only checks the limit here, so it goes back right after.
        void AddPointsPastLimit(int count)
        {
            const auto component = Traits();
            const auto offset = reflect::Offset("TraitsComponent", "MaxTraitPoints");
            if (!component || !offset || count <= 0)
                return;
            auto* limit = reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(component) + *offset);
            const int32_t before = *limit;
            *limit = std::numeric_limits<int16_t>::max();
            game::Call(component, "AddTraitPoints",
                [count](game::Params& params) { return params.Set("Points", static_cast<int32_t>(count)); });
            *limit = before;
        }

        // True when it went up. The points it's short of are added.
        bool Max(const Trait& trait)
        {
            if (!trait.licensed)
                return false;
            const auto learned = AllLearned();
            // The game sells no levels past the ones archetypes and gear add.
            const int missing = trait.most - LevelOf(Find(learned, trait), trait);
            if (!Has(trait))
                return Unlock(trait, missing);
            if (missing <= 0)
                return false;
            AddPointsPastLimit(missing - Points());
            return !Raise(trait, missing).failed;
        }

        // The four every character starts with.
        bool Core(const Trait& trait)
        {
            constexpr std::array<std::string_view, 4> Names{"Trait_Vigor_C", "Trait_Endurance_C", "Trait_Spirit_C", "Trait_Expertise_C"};
            return std::ranges::find(Names, trait.className) != Names.end();
        }

        xt::browse::Outcome Remove(const Trait& trait)
        {
            const auto soft = game::SoftClassOf(trait.package);
            // It answers false even when it worked.
            if (soft)
                game::Call(Traits(), "RemoveTrait", [&](game::Params& params) { return params.Set("TraitBP", *soft); });
            const bool gone = !Has(trait);
            return gone ? xt::browse::Outcome{"Removed"} : xt::browse::Outcome{"The game wouldn't remove it", true};
        }

        // Fills up the experience an archetype needs, so the game levels it the way it does in play.
        xt::browse::Outcome LevelUp(const Trait& trait, int count)
        {
            if (!trait.licensed)
                return {"You don't own its DLC", true};
            const auto learnedNow = AllLearned();
            if (!Find(learnedNow, trait) || !items::Carried().contains(EngramOf(trait)))
            {
                const auto engram = items::Named(EngramOf(trait));
                int added = 0;
                const bool learned = Find(learnedNow, trait) || Unlock(trait, 0);
                const bool given = engram && (items::Carried().contains(engram->className) || items::Give(*engram, 1, 0, added) == items::Gave::Yes);
                return learned && given ? xt::browse::Outcome{"Unlocked"} : xt::browse::Outcome{"The game wouldn't unlock it", true};
            }
            const int before = Find(learnedNow, trait)->level;
            if (before >= trait.most)
                return {"Already at its highest", true};
            const int to = std::min(before + count, trait.most);
            int now = before;
            // With two worn the game splits what each one gets, so a level can take several goes.
            for (int goes = 0; goes < 40 * count; ++goes)
            {
                const auto learned = AllLearned();
                const auto mine = Find(learned, trait);
                if (!mine || !mine->live)
                    return {"Put it on to level it up", true};
                now = mine->level;
                if (now >= to)
                    break;
                const auto needed = game::Return<int32_t>(mine->live, "GetRequiredExperienceForLevel", [now](game::Params& params) {
                    return params.Set<ue::UObject*>("Actor", game::Pawn()) && params.Set("TargetLevel", static_cast<int32_t>(now));
                });
                if (!needed)
                    return {"Not in this game version. Check for an update", true};
                game::Call(mine->live, "OnExperience",
                    [&](game::Params& params) { return params.Set("Experience", std::max(*needed - mine->data, 2)); });
            }
            return now > before ? xt::browse::Outcome{std::format("Level {}", now)} : xt::browse::Outcome{"The game wouldn't level it", true};
        }

        xt::browse::Outcome Wear(const Trait& trait, bool prime)
        {
            const auto engram = items::Named(EngramOf(trait));
            return engram && items::PutOn(*engram, prime ? 0 : 1)
                     ? xt::browse::Outcome{prime ? "It's your prime archetype now" : "It's your sub archetype now"}
                     : xt::browse::Outcome{"The game won't let you put it on now", true};
        }

        xt::browse::Outcome Lower(const Trait& trait, int count)
        {
            const auto type = game::LoadBlueprint(trait.package);
            const auto learned = AllLearned();
            const auto mine = Find(learned, trait);
            if (!type || !mine)
                return {"You don't have it", true};
            if (mine->onLoan)
                return {"It comes from an archetype or item you have on", true};
            if (mine->level <= 0)
                return Core(trait) ? xt::browse::Outcome{"No levels to take back", true} : Remove(trait);
            const int before = mine->level;
            game::Call(Traits(), "Refund", [&](game::Params& params) {
                return params.Set<ue::UObject*>("TraitBP", type) && params.Set("Amount", static_cast<int32_t>(std::min(count, before)));
            });
            const auto after = AllLearned();
            const auto still = Find(after, trait);
            return !still || still->level < before ? xt::browse::Outcome{std::format("Level {}", LevelOf(still, trait))} : xt::browse::Outcome{"Set by your archetype", true};
        }

        void AddTraits(catalog::Page& page)
        {
            auto* browser = catalog::Make<Browser>("build.traits.list", "Traits", "Unlock, raise and lower");
            browser->categories = {{"Archetype", "mask", "purple"}, {"Core and Found", "star", "amber"}};
            browser->art = &pictures::Art;
            browser->columns = {{"Level", "", {}}, {"Highest", "", {}}};
            browser->states = {"Unlocked", "Missing", "DLC Needed"};
            const auto find = [](uint64_t key) -> const Trait* {
                const auto it = std::ranges::find(traits, key, &Trait::key);
                return it == traits.end() ? nullptr : &*it;
            };
            browser->primary.label = "Unlock or Raise";
            browser->primary.help = "A level costs a trait point";
            browser->primary.most = 10;
            browser->primary.many = true;
            browser->primary.run = [browser, find](const xt::browse::Entry& entry, int count) -> xt::browse::Outcome {
                const auto trait = find(entry.key);
                const auto said = trait ? Raise(*trait, count) : xt::browse::Outcome{"It's gone", true};
                Refill(browser, false);
                return said;
            };
            browser->secondary.label = "Lower or Remove";
            browser->secondary.help = "Gives the points back, for free";
            browser->secondary.most = 10;
            browser->secondary.many = true;
            browser->secondary.run = [browser, find](const xt::browse::Entry& entry, int count) -> xt::browse::Outcome {
                const auto trait = find(entry.key);
                const auto said = trait ? Lower(*trait, count) : xt::browse::Outcome{"It's gone", true};
                Refill(browser, false);
                return said;
            };
            browser->bulk = {{"Unlock Missing", [browser, find](const std::vector<xt::browse::Entry>& shown, int) -> xt::browse::Outcome {
                                  int given = 0;
                                  for (const auto& entry : shown)
                                      if (const auto trait = entry.state == NotOwned ? find(entry.key) : nullptr; trait && Unlock(*trait, 0))
                                          ++given;
                                  Refill(browser, false);
                                  return given ? xt::browse::Outcome{std::format("Unlocked {}", given)}
                                               : xt::browse::Outcome{"Nothing here is missing", true};
                              },
                "Unlocks every missing trait in this list. It stays in your save.", "Every missing trait in the list"},
                {"Max All", [browser, find](const std::vector<xt::browse::Entry>& shown, int) -> xt::browse::Outcome {
                     int maxed = 0;
                     for (const auto& entry : shown)
                         if (const auto trait = find(entry.key); trait && Max(*trait))
                             ++maxed;
                     Refill(browser, false);
                     return maxed ? xt::browse::Outcome{std::format("Raised {}", maxed)} : xt::browse::Outcome{"Nothing here can go higher", true};
                 },
                    "Unlocks and maxes every trait in this list. It spends your trait points and adds the ones you're short, past the game's limit. It stays in your save.",
                    "Every trait here, past the point limit"}};
            browser->lock = [](const xt::browse::Entry& entry) -> std::string { return entry.state == Locked ? "You don't own its DLC" : ""; };
            browser->wait = NeedsGame();
            browser->block = []() -> std::string { return game::Joined() ? "Only the host can use this" : ""; };
            catalog::AddBrowser(page, "Traits", browser);
            browser->view->Pick(0);
            ticker::WhileMenuOpen([browser, pace = Pace(1000)]() mutable {
                if (!browser->Listed() || !game::HasSave())
                    return;
                ReadTraits();
                if (pace.Due())
                    Refill(browser, false);
            });
        }

        void AddArchetypes(catalog::Page& page)
        {
            auto* browser = catalog::Make<Browser>("build.archetypes.list", "Archetypes", "Unlock any and level the ones you wear");
            browser->categories = {{"Archetypes", "mask", "purple"}};
            browser->art = &pictures::Art;
            browser->columns = {{"Level", "", {}}, {"Highest", "", {}}};
            browser->states = {"Unlocked", "Missing", "DLC Needed", "Prime", "Sub"};
            browser->primary.label = "Unlock or Level Up";
            browser->primary.help = "Only the ones you have on level up";
            browser->primary.confirm = "Missing ones unlock. Only the ones you have on level up. It stays in your save.";
            browser->primary.most = 10;
            browser->primary.many = true;
            browser->primary.run = [browser](const xt::browse::Entry& entry, int count) -> xt::browse::Outcome {
                const auto it = std::ranges::find(traits, entry.key, &Trait::key);
                const auto said = it != traits.end() ? LevelUp(*it, count) : xt::browse::Outcome{"It's gone", true};
                Refill(browser, true);
                return said;
            };
            auto* place = catalog::Make<Choice>("build.archetypes.place", "Put On As", "The one there now comes off",
                std::vector<std::string>{"Sub", "Prime"});
            browser->picks = {place};
            browser->secondary.label = "Put On";
            browser->secondary.help = "In place of your sub or prime one";
            browser->secondary.run = [browser, place](const xt::browse::Entry& entry, int) -> xt::browse::Outcome {
                const auto it = std::ranges::find(traits, entry.key, &Trait::key);
                const auto said = it != traits.end() ? Wear(*it, place->Index() == 1) : xt::browse::Outcome{"It's gone", true};
                Refill(browser, true);
                return said;
            };
            browser->lock = [](const xt::browse::Entry& entry) -> std::string { return entry.state == Locked ? "You don't own its DLC" : ""; };
            browser->wait = NeedsGame();
            browser->block = []() -> std::string { return game::Joined() ? "Only the host can use this" : ""; };
            catalog::AddBrowser(page, "Archetypes", browser);
            const auto state = [browser] {
                const auto entry = browser->SelectedEntry();
                return entry ? entry->state : -1;
            };
            browser->run->block = Also(browser->run->block, [state]() -> std::string { return state() == Unlocked ? "Put it on to level it up" : ""; });
            browser->runSecond->block = Also(browser->runSecond->block, [state, place]() -> std::string {
                return state() == NotOwned ? "Unlock it first" : state() == (place->Index() == 1 ? Prime : Sub) ? "You're wearing it" : "";
            });
            browser->view->Pick(0);
            ticker::WhileMenuOpen([browser, pace = Pace(1000)]() mutable {
                if (!browser->Listed() || !game::HasSave())
                    return;
                ReadTraits();
                if (pace.Due())
                    Refill(browser, true);
            });
        }

        Slider* SummonLimit()
        {
            auto* row = catalog::Make<Slider>("build.skills.summons", "Summon Limit", "Extra creatures for the Summoner", 0.0f, 10.0f, 1.0f, 0.0f, "");
            row->text = [](float value) { return std::format("{}{:g}", value > 0 ? "+" : "", value); };
            Hold(row, {{"Skill_SummonMinion_C", "MaxSummons"}},
                [](Slider* slider, double original) { return original + slider->Value(); });
            return row;
        }

        Button* PointsButton(const char* id, int count)
        {
            auto* row = JobButton(id, std::format("Add {} Trait Point{}", count, count == 1 ? "" : "s").c_str(), "Yours to spend on traits", [count] {
                PostJob([count] {
                    const int before = Points();
                    game::Call(Traits(), "AddTraitPoints",
                        [count](game::Params& params) { return params.Set("Points", static_cast<int32_t>(count)) && params.Set("BroadcastNotify", true); });
                    const int now = Points();
                    if (now <= before)
                        return Alert(L"The game's limit is reached");
                    Tell(std::format(L"{} to spend", now));
                });
            });
            Lock(*row);
            row->confirm = "It stays in your save.";
            return row;
        }
    }

    void AddBuild()
    {
        auto& page = catalog::AddPage("Build", "skill-tree");
        auto& tab = catalog::AddTab(page, "Bonuses");
        catalog::Add(tab, "Damage",
            {StatSlider("build.damage.all", "All Damage", "On top of your gear", "DamageMod", 0, 1000, 10),
                StatSlider("build.damage.ranged", "Ranged Damage", "Guns and bows", "RangedDamageMod", 0, 1000, 10),
                StatSlider("build.damage.melee", "Melee Damage", "Blades and fists", "MeleeDamageMod", 0, 1000, 10),
                StatSlider("build.damage.mod", "Mod Damage", "What your weapon mods do", "ModDamageMod", 0, 1000, 10),
                StatSlider("build.damage.skill", "Skill Damage", "What your archetype skills do", "SkillDamageMod", 0, 1000, 10),
                StatSlider("build.damage.chance", "Critical Chance", "Added to every hit", "CritChance", 0, 100, 5),
                StatSlider("build.damage.critical", "Critical Damage", "Added to critical hits", "CritDamageMod", 0, 1000, 10),
                StatSlider("build.damage.weakspot", "Weakspot Damage", "Added to weakspot hits", "WeakSpotDamageMod", 0, 1000, 10)})
            .Look("crosshair", "rose");
        catalog::Add(tab, "Defense",
            {StatSlider("build.defense.reduction", "Damage Reduction", "The game stops at its own limit", "DamageReductionMod", 0, 80, 5),
                StatSlider("build.defense.regen", "Health Regeneration", "Health back every second", "HealthRegen", 0, 50, 1, "/s"),
                StatSlider("build.defense.lifesteal", "Lifesteal", "Damage you do heals you", "HealthStealMod", 0, 50, 1),
                StatSlider("build.defense.stamina", "Stamina Regeneration", "Stamina back every second", "StaminaRegen", 0, 200, 5, "/s")})
            .Look("shield", "blue");
        catalog::Add(tab, "Skills and Mods",
            {StatSlider("build.skills.cooldown", "Skill Cooldown", "Less is faster", "SkillCooldownMod", -80, 0, 5),
                StatSlider("build.skills.duration", "Skill Duration", "How long skills last", "SkillDurationMod", 0, 500, 10),
                SummonLimit(),
                StatSlider("build.skills.cast", "Cast Speed", "How fast you use skills", "SkillCastingSpeedMod", 0, 200, 10),
                StatSlider("build.skills.power", "Mod Power Generation", "Power from the damage you do", "WeaponPowerBuildUpMod", 0, 1000, 25),
                StatSlider("build.skills.area", "Area Size", "How far blasts reach", "AOERangeMod", 0, 200, 10),
                StatSlider("build.skills.aura", "Aura Range", "How far your auras reach", "AuraRangeMod", 0, 200, 10)})
            .Look("sparkles", "purple");
        catalog::Add(tab, "Everything Else",
            {StatSlider("build.other.use", "Item Use Speed", "Relics and consumables", "ConsumableUseSpeedMod", 0, 200, 10),
                StatSlider("build.other.revive", "Revive Speed", "Getting friends back up", "WoundedReviveSpeedMod", 0, 500, 25),
                StatSlider("build.other.experience", "XP", "Extra for your archetypes", "ExperienceMod", 0, 1000, 25),
                StatSlider("build.other.scrap", "Scrap", "Extra when you pick it up", "CurrencyMod", 0, 1000, 25)})
            .Look("star", "amber");
        AddArchetypes(page);
        AddTraits(page);
        auto& grow = catalog::AddTab(page, "Points");
        auto* left = catalog::Make<Readout>("build.points.left", "Trait Points", "Ready to spend", [] { return std::to_string(Points()); });
        LockView(*left);
        catalog::Add(grow, "Trait Points", {left, PointsButton("build.points.one", 1), PointsButton("build.points.ten", 10)}).Look("star", "amber");
    }
}
