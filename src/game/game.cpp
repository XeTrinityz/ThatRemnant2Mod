#include "game/game.h"

#include <algorithm>
#include <atomic>
#include <format>
#include <map>
#include <regex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <windows.h>

#include "xt/unreal/engine.h"
#include "xt/unreal/gamethread.h"
#include "trm.h"
#include "xt/core/log.h"

namespace trm::game
{
    namespace
    {
        std::atomic<bool> inSave = false;
        std::atomic<bool> joined = false;

        // Game thread. A broken name would otherwise log on every tick that runs into it.
        void WarnOnce(std::string text)
        {
            static std::unordered_set<std::string> said;
            if (said.insert(text).second)
                log::Warn("{}", text);
        }

        void NoFunction(const ue::UObject* object, std::string_view function)
        {
            WarnOnce(std::format("{} has no function {}",
                object ? engine::Name(reinterpret_cast<const ue::UObject*>(ue::ClassOf(object))) : "null", function));
        }

        // Looks for every class Assets was asked for in one walk over the objects, a little each tick. A whole walk takes
        // long enough to drop frames, and there were as many as there are classes.
        struct Search
        {
            std::vector<engine::Weak> found;
            std::vector<engine::Weak> next;
            ue::UObject* type = nullptr;
            // In the walk going on now.
            bool looking = false;
            ULONGLONG asked = 0;
            ULONGLONG searched = 0;
        };
        constexpr ULONGLONG SearchFor = 1;
        constexpr ULONGLONG SearchRest = 1000;
        // What nobody asked for in this long isn't looked for, and what wasn't looked for in this long is out of date.
        constexpr ULONGLONG SearchKept = 10000;
        std::map<std::pair<std::string, bool>, Search> searches;
        // The searches an object of this class is for. A class can be unloaded, so this only lasts one walk.
        std::unordered_map<const void*, std::vector<std::pair<Search*, bool>>> wanted;
        int32_t searchAt = 0;
        ULONGLONG searchAgain = 0;

        // Game thread.
        void SearchAssets(bool whole)
        {
            const ULONGLONG now = GetTickCount64();
            if (whole)
                searchAt = 0;
            if (searchAt == 0)
            {
                wanted.clear();
                for (auto& [key, search] : searches)
                {
                    search.next.clear();
                    search.looking = whole || now - search.asked < SearchKept;
                    search.type = search.looking ? engine::FindClass(key.first) : nullptr;
                }
            }
            while (searchAt < engine::ObjectCount())
            {
                const auto object = engine::ObjectAt(searchAt++);
                if (object)
                {
                    const auto [it, added] = wanted.try_emplace(ue::ClassOf(object));
                    if (added)
                        for (auto& [key, search] : searches)
                            if (search.type && engine::IsA(object, search.type))
                                it->second.emplace_back(&search, key.second);
                    for (const auto& [search, defaults] : it->second)
                        if (engine::IsTemplate(object) == defaults && engine::IsA(object, search->type))
                            search->next.push_back(engine::MakeWeak(object));
                }
                if (!whole && searchAt % 256 == 0 && GetTickCount64() - now >= SearchFor)
                    return;
            }
            searchAt = 0;
            searchAgain = GetTickCount64() + SearchRest;
            for (auto& [key, search] : searches)
                if (search.looking)
                {
                    search.found = std::exchange(search.next, {});
                    search.searched = GetTickCount64();
                }
        }

        ue::UObject* Follow(ue::UObject* object, std::string_view className, std::string_view property)
        {
            return object ? Read<ue::UObject*>(object, className, property).value_or(nullptr) : nullptr;
        }
    }

    ue::UObject* GameMode()
    {
        return Follow(engine::World(), "World", "AuthorityGameMode");
    }

    ue::UObject* Instance()
    {
        return Follow(engine::World(), "World", "OwningGameInstance");
    }

    ue::UObject* Controller()
    {
        const auto instance = Instance();
        const auto players = instance ? Read<ue::TArray<ue::UObject*>>(instance, "GameInstance", "LocalPlayers") : std::nullopt;
        if (!players || !players->Data || players->Num < 1)
            return nullptr;
        return Follow(players->Data[0], "LocalPlayer", "PlayerController");
    }

    ue::UObject* Pawn()
    {
        const auto pawn = Follow(Controller(), "Controller", "Pawn");
        const auto type = pawn ? engine::FindClass("Character_Master_Player_C") : nullptr;
        return type && engine::IsA(pawn, type) ? pawn : nullptr;
    }

    ue::UObject* Movement()
    {
        return Follow(Pawn(), "Character", "CharacterMovement");
    }

    ue::UObject* Settings()
    {
        const auto type = engine::FindClass("GameUserSettings");
        const auto defaults = type ? Defaults("GameUserSettings") : nullptr;
        return defaults ? Return<ue::UObject*>(defaults, "GetGameUserSettings").value_or(nullptr) : nullptr;
    }

    std::optional<bool> Flag(const ue::UObject* object, std::string_view property)
    {
        for (auto type = object ? reinterpret_cast<const ue::UStruct*>(ue::ClassOf(object)) : nullptr; type; type = ue::SuperOf(type))
            for (auto field = ue::ChildPropertiesOf(type); field; field = ue::NextOf(field))
                if (engine::NameEquals(ue::NameOf(field), property))
                {
                    const auto byte = static_cast<size_t>(ue::OffsetOf(reinterpret_cast<const ue::FProperty*>(field))) +
                                      ue::Read<uint8_t>(field, xt::unreal::off::BoolPropertyByteOffset);
                    return (ue::Read<uint8_t>(object, byte) & ue::Read<uint8_t>(field, xt::unreal::off::BoolPropertyFieldMask)) != 0;
                }
        return std::nullopt;
    }

    std::optional<ue::FVector> Where(ue::UObject* actor)
    {
        return actor ? Return<ue::FVector>(actor, "K2_GetActorLocation") : std::nullopt;
    }

    void Refresh()
    {
        inSave = Pawn() != nullptr;
        joined = inSave && !GameMode();
        if (!searches.empty() && GetTickCount64() >= searchAgain)
            SearchAssets(false);
    }

    bool Joined()
    {
        return joined;
    }

    bool HasSave()
    {
        return inSave;
    }

    std::vector<ue::UObject*> Assets(std::string_view className, bool defaults)
    {
        auto& search = searches[{std::string(className), defaults}];
        search.asked = GetTickCount64();
        if (!search.searched || search.asked - search.searched >= SearchKept)
            SearchAssets(true);
        std::vector<ue::UObject*> live;
        for (const auto& weak : search.found)
            if (const auto object = weak.Get())
                live.push_back(object);
        return live;
    }

    ue::UObject* Defaults(std::string_view className)
    {
        const auto type = engine::FindClass(className);
        return type ? ue::Read<ue::UObject*>(type, xt::unreal::off::ClassDefaultObject) : nullptr;
    }

    std::vector<Shipped> ShippedUnder(std::wstring_view folder)
    {
        struct AssetData
        {
            ue::FName package;
            ue::FName path;
            ue::FName name;
            ue::FName oldType;
            ue::FName typePackage;
            ue::FName type;
            uint8_t rest[0x38];
        };
        static_assert(sizeof(AssetData) == 0x68);

        // The functions belong to an interface, so they aren't on the object's own class.
        const auto registry = Defaults("AssetRegistryImpl");
        const auto declared = Defaults("AssetRegistry");
        const auto function = declared ? engine::FindFunction(declared, "GetAssetsByPath") : nullptr;
        const auto path = MakeName(folder);
        if (!registry || !function || !path)
        {
            WarnOnce("the asset registry isn't there");
            return {};
        }
        Params params(function);
        if (!params.Set("PackagePath", *path) || !params.Set("bRecursive", true))
            return {};
        gamethread::ProcessEvent(registry, function, params.Data());
        std::vector<Shipped> shipped;
        for (const auto& asset : params.Array<AssetData>("OutAssetData"))
            shipped.push_back({engine::Name(asset.package), engine::Name(asset.name), engine::Name(asset.type)});
        return shipped;
    }

    std::optional<SoftClass> SoftClassOf(const std::string& package)
    {
        const std::wstring wide(package.begin(), package.end());
        const auto packageName = MakeName(wide);
        const auto name = MakeName(wide.substr(wide.rfind(L'/') + 1) + L"_C");
        if (!packageName || !name)
            return std::nullopt;
        return SoftClass{{-1, 0}, 0, 0, *packageName, *name, {}};
    }

    ue::UObject* LoadBlueprint(const std::string& package)
    {
        const auto library = Defaults("KismetSystemLibrary");
        const auto soft = SoftClassOf(package);
        if (!library || !soft)
            return nullptr;
        return Return<ue::UObject*>(library, "LoadClassAsset_Blocking", [&soft](Params& params) {
            return params.Set("AssetClass", *soft);
        }).value_or(nullptr);
    }

    bool Cut(std::string_view className)
    {
        static std::unordered_set<std::string> cut;
        if (cut.empty())
            for (const auto list : {"TraitsToRemove", "ItemsToRemove"})
                for (const auto& one : List<SoftClass>(Defaults("Character_Master_Player_C"), "Character_Master_Player_C", list))
                    cut.insert(engine::Name(one.name));
        return cut.contains(std::string(className));
    }

    std::optional<ue::FName> MakeName(std::wstring_view text)
    {
        const auto library = Defaults("KismetStringLibrary");
        if (!library)
            return std::nullopt;
        const std::wstring terminated(text);
        const auto size = static_cast<int32_t>(terminated.size() + 1);
        const ue::FString string{terminated.c_str(), size, size};
        return Return<ue::FName>(library, "Conv_StringToName", [&string](Params& params) { return params.Set("inString", string); });
    }

    std::string Utf8(const ue::FString& text)
    {
        int length = 0;
        while (text.Data && length < text.Num && text.Data[length])
            ++length;
        const int size = length ? WideCharToMultiByte(CP_UTF8, 0, text.Data, length, nullptr, 0, nullptr, nullptr) : 0;
        std::string out(static_cast<size_t>(std::max(size, 0)), '\0');
        if (size > 0)
            WideCharToMultiByte(CP_UTF8, 0, text.Data, length, out.data(), size, nullptr, nullptr);
        return out;
    }

    std::string TextString(const ue::FText& text)
    {
        const auto library = Defaults("KismetTextLibrary");
        const auto string = library ? Return<ue::FString>(library, "Conv_TextToString",
                                          [&text](Params& params) { return params.Set("InText", text); })
                                    : std::nullopt;
        if (!string)
            return {};
        // The game colours words with tags like <span color="..."> and </>.
        static const std::regex tags("<[A-Za-z/][^<>]*>");
        return std::regex_replace(Utf8(*string), tags, "");
    }

    std::string ClassName(const ue::UObject* object)
    {
        return object ? engine::Name(reinterpret_cast<const ue::UObject*>(ue::ClassOf(object))) : std::string{};
    }

    std::vector<ue::UObject*> ComponentsOf(ue::UObject* actor, std::string_view className)
    {
        const auto type = engine::FindClass(className);
        std::vector<ue::UObject*> components;
        Call(
            actor, "K2_GetComponentsByClass", [type](Params& params) { return type && params.Set<ue::UObject*>("ComponentClass", type); },
            [&components](Params& params) { components = params.Array<ue::UObject*>("ReturnValue"); });
        return components;
    }

    Params::Params(ue::UFunction* target)
        // The game reads the parameters buffer even for functions that take none.
        : function(target), buffer(static_cast<size_t>(std::max(ue::Read<int32_t>(target, xt::unreal::off::StructSize), 1)))
    {
    }

    void* Params::Data()
    {
        return buffer.data();
    }

    bool Params::Missing(std::string_view name) const
    {
        WarnOnce(std::format("{} has no parameter {}", engine::Name(reinterpret_cast<const ue::UObject*>(function)), name));
        return false;
    }

    bool Call(ue::UObject* object, std::string_view function, const std::function<bool(Params&)>& fill,
        const std::function<void(Params&)>& after)
    {
        const auto target = engine::FindFunction(object, function);
        if (!target)
        {
            NoFunction(object, function);
            return false;
        }
        Params params(target);
        if (fill && !fill(params))
            return false;
        gamethread::ProcessEvent(object, target, params.Data());
        if (after)
            after(params);
        return true;
    }

    bool Call(ue::UObject* object, std::string_view function)
    {
        return Call(object, function, {}, {});
    }
}
