#include "game/items.h"

#include <algorithm>
#include <array>
#include <optional>
#include <windows.h>

#include "game/game.h"
#include "game/pictures.h"
#include "xt/core/log.h"
#include "xt/unreal/engine.h"

namespace trm::items
{
    namespace
    {
        // The worlds' own folders. An enemy's gun is in its character's.
        constexpr std::array Folders{L"/Game/World_Base/Items", L"/Game/World_Fae/Items", L"/Game/World_Jungle/Items", L"/Game/World_Nerud/Items",
            L"/Game/World_Root/Items", L"/Game/World_Labyrinth/Items", L"/Game/World_DLC1/Items", L"/Game/World_DLC2/Items",
            L"/Game/World_DLC3/Items", L"/Game/World_Fae/Quests", L"/Game/World_Jungle/Quests", L"/Game/World_Nerud/Quests",
            L"/Game/World_DLC1/Quests", L"/Game/World_DLC2/Quests", L"/Game/World_DLC3/Quests",
            L"/Game/Events/Paragon/PrismStone/UniquePrisms"};
        constexpr std::array<std::string_view, 14> Starts{"Ring_", "Weapon_", "Armor_", "Material_", "Amulet_", "Quest_Item_", "Mod_", "Relic_",
            "RelicFragment_", "MetaGem_", "Consumable_", "Prism", "Engram_", "Concoction_"};
        // Pieces of an item, and what the developers left in.
        constexpr std::array<std::string_view, 17> Pieces{"_Inspect", "_Inpsect", "Projectile", "_Action", "Actor", "Nude",
            "Unarmed", "Profile", "_Test", "TEST_", "_Proj", "Debug", "Template", "_Buff", "_DOT", "_Base", "_Aura"};
        // The game's item types. The first one the type's name starts with wins.
        constexpr std::array<std::pair<std::string_view, Kind>, 21> Types{{
            {"ItemType_LongGun", Kind::LongGun},
            {"ItemType_HandGun", Kind::HandGun},
            {"ItemType_Melee", Kind::Melee},
            {"ItemType_Helmet", Kind::Armor},
            {"ItemType_Body", Kind::Armor},
            {"ItemType_Gloves", Kind::Armor},
            {"ItemType_Legs", Kind::Armor},
            {"ItemType_Ring", Kind::Ring},
            {"ItemType_Amulet", Kind::Amulet},
            {"ItemType_DragonHeart", Kind::Relic},
            {"ItemType_Relic", Kind::Relic},
            {"ItemType_Gem", Kind::Fragment},
            {"ItemType_RangedWeaponMod", Kind::Mod},
            {"ItemType_MetaGem", Kind::Mutator},
            {"ItemType_Consumable", Kind::Consumable},
            {"ItemType_Usable", Kind::Consumable},
            {"ItemType_AmmoBox", Kind::Consumable},
            {"ItemType_Materials", Kind::Material},
            {"ItemType_Engram", Kind::Engram},
            {"ItemType_PrismStone", Kind::Prism},
            {"ItemType_Quest", Kind::Quest},
        }};
        // The empty mutator slot is an item too.
        constexpr std::string_view Nothing = "None";

        struct Waiting
        {
            std::string package;
            std::string className;
            bool read = false;
        };
        std::vector<Waiting> waiting;
        std::unordered_map<std::string, size_t> byClass;
        size_t next = 0;
        bool listed = false;
        std::vector<Item> all;
        std::unordered_map<uint64_t, size_t> byKey;

        // GunfireRuntime.InventoryItem.
        struct Held
        {
            int32_t id;
            ue::UObject* type;
            uint8_t flags[4];
            // -1 when it isn't on.
            int32_t slot;
            ue::UObject* instance;
            ue::UObject* equipped;
        };
        static_assert(sizeof(Held) == 0x28 && offsetof(Held, slot) == 0x14);

        // GunfireRuntime.EquipmentModData.
        struct ModOn
        {
            uint8_t slot;
            ue::UObject* type;
            int32_t id;
            uint8_t level;
            bool saved;
            ue::UObject* instance;
        };
        static_assert(sizeof(ModOn) == 0x20 && offsetof(ModOn, type) == 0x8);

        // GunfireRuntime.EquipmentSlot.
        struct Slot
        {
            uint8_t name[0x20];
            ue::UObject* type;
            uint8_t rest[0x40];
        };
        static_assert(sizeof(Slot) == 0x68);

        // One without a count is one.
        int CountOf(const Held& held)
        {
            const auto offset = reflect::Offset("ItemInstanceData", "Quantity");
            return held.instance && offset ? std::max(ue::Read<int32_t>(held.instance, static_cast<size_t>(*offset)), 1) : 1;
        }

        std::vector<ModOn> ModsOn(const Held& held)
        {
            const auto type = engine::FindClass("EquipmentInstanceData");
            return held.instance && type && engine::IsA(held.instance, type) ? game::List<ModOn>(held.instance, "EquipmentInstanceData", "Mods")
                                                                             : std::vector<ModOn>{};
        }

        uint64_t KeyOf(std::string_view text)
        {
            uint64_t hash = 14695981039346656037u;
            for (const char c : text)
                hash = (hash ^ static_cast<uint8_t>(c)) * 1099511628211u;
            return hash | 1;
        }

        // The events spell some items' names in another case.
        std::string Folded(std::string_view name)
        {
            std::string out(name);
            for (char& c : out)
                if (c >= 'A' && c <= 'Z')
                    c += 'a' - 'A';
            return out;
        }

        void ListAll()
        {
            if (listed)
                return;
            listed = true;
            for (const auto folder : Folders)
                for (const auto& asset : game::ShippedUnder(folder))
                {
                    if (!asset.type.ends_with("BlueprintGeneratedClass") ||
                        std::ranges::none_of(Starts, [&asset](std::string_view start) { return asset.name.starts_with(start); }) ||
                        std::ranges::any_of(Pieces, [&asset](std::string_view piece) { return asset.name.find(piece) != std::string::npos; }))
                        continue;
                    if (byClass.emplace(Folded(asset.name), waiting.size()).second)
                        waiting.push_back({asset.package, asset.name});
                }
            log::Info("items to read {}", waiting.size());
        }

        std::string Text(const ue::UObject* defaults, const char* property)
        {
            const auto text = game::Read<ue::FText>(defaults, "Item", property);
            return text ? game::TextString(*text) : std::string{};
        }

        bool Licensed(ue::UObject* type)
        {
            const auto library = game::Defaults("EntitlementType");
            return game::Return<bool>(library, "IsLicensedClass", [&](game::Params& params) {
                return params.Set<ue::UObject*>("WorldContextObject", engine::World()) && params.Set<ue::UObject*>("Class", type);
            }).value_or(true);
        }

        // The game's upgrade recipes go by these tags.
        int TopLevel(const ue::UObject* defaults, Kind kind)
        {
            if (kind == Kind::Mutator)
                return 10;
            for (const auto& tag : game::List<ue::FName>(defaults, "Actor", "Tags"))
            {
                const auto name = engine::Name(tag);
                if (name == "BasicWeapon")
                    return 20;
                if (name == "BossWeapon")
                    return 10;
            }
            return 0;
        }

        void ReadOne(Waiting& one)
        {
            one.read = true;
            if (game::Cut(one.className))
                return;
            const auto type = game::LoadBlueprint(one.package);
            const auto itemType = engine::FindClass("Item");
            const auto defaults = type ? ue::Read<ue::UObject*>(type, xt::unreal::off::ClassDefaultObject) : nullptr;
            if (!defaults || !itemType || !engine::IsA(defaults, itemType))
                return;
            const auto sort = game::Read<ue::UObject*>(defaults, "Item", "Type").value_or(nullptr);
            const auto sortName = sort ? engine::Name(sort) : std::string{};
            const auto kind = std::ranges::find_if(Types, [&sortName](const auto& entry) { return sortName.starts_with(entry.first); });
            Item item;
            item.name = Text(defaults, "Label");
            item.name.erase(0, item.name.find_first_not_of(' '));
            if (kind == Types.end() || item.name.empty() || item.name == Nothing)
                return;
            item.kind = kind->second;
            // Fragments share the mods' types.
            if (one.className.starts_with("RelicFragment_"))
                item.kind = Kind::Fragment;
            item.key = KeyOf(one.className);
            item.package = one.package;
            item.className = one.className;
            item.about = Text(defaults, "Description");
            if (item.about.empty())
                item.about = Text(defaults, "PickupDescription");
            item.unique = game::Read<bool>(defaults, "Item", "Unique").value_or(false);
            item.licensed = Licensed(type);
            item.topLevel = TopLevel(defaults, item.kind);
            pictures::Want(item.key, item.package, "Item", "Icon");
            byKey[item.key] = all.size();
            all.push_back(std::move(item));
        }

        ue::UObject* Bags()
        {
            return game::Read<ue::UObject*>(game::Pawn(), "Character_Master_Player_C", "Inventory").value_or(nullptr);
        }

        // Quest items go to the campaign's own bags instead of the player's.
        std::vector<ue::UObject*> AllBags()
        {
            std::vector<ue::UObject*> bags{Bags()};
            for (const auto quest : game::Assets("RemnantQuest"))
                if (game::Read<int32_t>(quest, "Quest", "ParentQuestID").value_or(0) < 0)
                    if (const auto kept = game::Return<ue::UObject*>(quest, "GetQuestInventory").value_or(nullptr);
                        kept && std::ranges::find(bags, kept) == bags.end())
                        bags.push_back(kept);
            return bags;
        }

        bool RemoveNamed(std::string_view className, int count)
        {
            int left = count;
            bool removed = false;
            for (const auto bags : AllBags())
                for (const auto& held : game::List<Held>(bags, "InventoryComponent", "Items"))
                {
                    if (left <= 0 || !held.type || engine::Name(held.type) != className)
                        continue;
                    const int take = std::min(left, CountOf(held));
                    constexpr int32_t AnyLevel = -1;
                    if (game::Return<bool>(bags, "RemoveItemByID", [&](game::Params& params) {
                            return params.Set("ID", held.id) && params.Set("Quantity", static_cast<int32_t>(take)) && params.Set("ItemLevel", AnyLevel);
                        }).value_or(false))
                    {
                        removed = true;
                        left -= take;
                    }
                }
            return removed;
        }
    }

    bool Read(int milliseconds)
    {
        ListAll();
        const ULONGLONG until = GetTickCount64() + static_cast<ULONGLONG>(milliseconds);
        for (; next < waiting.size() && GetTickCount64() < until; ++next)
            if (!waiting[next].read)
                ReadOne(waiting[next]);
        static bool said = false;
        if (next == waiting.size() && !said)
        {
            said = true;
            log::Info("items read {}", all.size());
        }
        return next < waiting.size();
    }

    const std::vector<Item>& All()
    {
        return all;
    }

    const Item* Find(uint64_t key)
    {
        const auto it = byKey.find(key);
        return it == byKey.end() ? nullptr : &all[it->second];
    }

    const Item* Named(std::string_view className)
    {
        ListAll();
        const auto it = byClass.find(Folded(className));
        if (it == byClass.end())
            return nullptr;
        if (auto& one = waiting[it->second]; !one.read)
            ReadOne(one);
        return Find(KeyOf(waiting[it->second].className));
    }

    std::unordered_map<std::string, int> Carried()
    {
        std::unordered_map<std::string, int> carried;
        for (const auto bags : AllBags())
            for (const auto& held : game::List<Held>(bags, "InventoryComponent", "Items"))
                if (held.type)
                    carried[engine::Name(held.type)] += CountOf(held);
        // A mod built into a gun isn't in the bags, but the game won't give another.
        for (const auto& held : game::List<Held>(Bags(), "InventoryComponent", "Items"))
            for (const auto& mod : ModsOn(held))
                if (mod.type)
                    carried.try_emplace(engine::Name(mod.type), 1);
        return carried;
    }

    Gave Give(const Item& item, int count, int level, int& added)
    {
        added = 0;
        const auto type = game::LoadBlueprint(item.package);
        const auto bags = Bags();
        if (!type || !bags)
            return Gave::Failed;
        const auto bagsBefore = Carried();
        const auto held = bagsBefore.find(item.className);
        const int before = held == bagsBefore.end() ? 0 : held->second;
        // The game takes a second one and pays for it with scrap or a free upgrade.
        if (item.unique && before > 0)
            return Gave::Full;
        const bool called = game::Call(bags, "K2_AddItem", [&](game::Params& params) {
            return params.Set<ue::UObject*>("ItemBP", type) && params.Set("Quantity", static_cast<int32_t>(count)) &&
                   params.Set("ItemLevel", static_cast<int32_t>(std::min(level, item.topLevel))) && params.Set("bAllowAutoEquip", false);
        });
        if (!called)
            return Gave::Failed;
        const auto after = Carried();
        const auto now = after.find(item.className);
        added = (now == after.end() ? 0 : now->second) - before;
        if (added > 0)
            return Gave::Yes;
        // It pays for a boss's material too when the player has what it makes. That goes back.
        for (const auto& [name, total] : after)
        {
            const auto was = bagsBefore.find(name);
            const int paid = total - (was == bagsBefore.end() ? 0 : was->second);
            if (paid > 0)
                RemoveNamed(name, paid);
        }
        return Gave::Full;
    }

    bool Remove(const Item& item, int count)
    {
        return RemoveNamed(item.className, count);
    }

    bool Worn(const Item& item)
    {
        return std::ranges::any_of(game::List<Held>(Bags(), "InventoryComponent", "Items"),
            [&item](const Held& held) { return held.slot >= 0 && held.type && engine::Name(held.type) == item.className; });
    }

    bool PutOn(const Item& item, int place)
    {
        const auto bags = Bags();
        const auto type = game::LoadBlueprint(item.package);
        const auto defaults = type ? ue::Read<ue::UObject*>(type, xt::unreal::off::ClassDefaultObject) : nullptr;
        const auto sort = game::Read<ue::UObject*>(defaults, "Item", "Type").value_or(nullptr);
        const auto held = game::List<Held>(bags, "InventoryComponent", "Items");
        const auto mine = std::ranges::find(held, type, &Held::type);
        if (!type || !sort || mine == held.end())
            return false;
        const auto slots = game::List<Slot>(bags, "InventoryComponent", "EquipmentSlots");
        for (int32_t i = 0; i < static_cast<int32_t>(slots.size()); ++i)
        {
            if (slots[static_cast<size_t>(i)].type != sort || place-- > 0)
                continue;
            if (mine->slot == i)
                return true;
            const auto equip = [bags](int32_t id, int32_t slot) {
                const auto where = [&](game::Params& params) { return params.Set("ItemId", id) && params.Set("SlotIndex", slot); };
                return game::Return<bool>(bags, "CanEquipItemByID", where).value_or(false) &&
                       game::Return<bool>(bags, "EquipItemByID", where).value_or(false);
            };
            if (mine->slot < 0)
                return equip(mine->id, i);
            // The game won't move one that's on, so it comes off and the two trade places.
            const auto other = std::ranges::find(held, i, &Held::slot);
            if (other == held.end())
                return false;
            game::Call(bags, "UnequipItemByID", [&](game::Params& params) { return params.Set("ItemId", mine->id); });
            if (!equip(mine->id, i))
            {
                equip(mine->id, mine->slot);
                return false;
            }
            return equip(other->id, mine->slot);
        }
        return false;
    }

    std::unordered_map<std::string, int> Levels()
    {
        std::unordered_map<std::string, int> levels;
        for (const auto& held : game::List<Held>(Bags(), "InventoryComponent", "Items"))
            if (held.type && held.instance)
            {
                auto& best = levels[engine::Name(held.type)];
                best = std::max(best, static_cast<int>(game::Read<uint8_t>(held.instance, "ItemInstanceData", "Level").value_or(0)));
            }
        return levels;
    }

    bool Upgrade(const Item& item, int level)
    {
        const auto type = game::LoadBlueprint(item.package);
        const int before = Levels()[item.className];
        const int to = std::min(level, item.topLevel);
        if (!type || to <= before)
            return false;
        // This one counts a new item as level 1.
        game::Call(Bags(), "SetItemLevel", [&](game::Params& params) {
            return params.Set<ue::UObject*>("ItemBP", type) && params.Set("LevelToSet", static_cast<int32_t>(to + 1));
        });
        return Levels()[item.className] == to;
    }
}
