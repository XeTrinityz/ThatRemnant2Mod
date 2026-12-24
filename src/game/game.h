#pragma once

#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>
#include <optional>
#include <string>
#include <string_view>

#include "xt/unreal/reflect.h"
#include "xt/unreal/ue.h"
#include "trm.h"

// The game's own objects. Everything here except HasSave runs on the game thread.
namespace trm::game
{
    void Refresh();

    ue::UObject* GameMode();
    ue::UObject* Instance();
    ue::UObject* Controller();
    // The player's character. Null in the main menu, where the pawn is a plain one without its fields.
    ue::UObject* Pawn();
    ue::UObject* Movement();
    // The game's settings, the ones its options screen writes.
    ue::UObject* Settings();

    std::optional<ue::FVector> Where(ue::UObject* actor);
    // One of the engine's flags that share a byte, like an actor's bHidden.
    std::optional<bool> Flag(const ue::UObject* object, std::string_view property);

    // For row locks on the render thread.
    bool HasSave();
    // In someone else's game, where only their copy of the game decides.
    bool Joined();

    // Every loaded object of a class, like the config assets the game reads its numbers from. Looked for again every ten
    // seconds, since some only load later.
    // `defaults` looks at class defaults instead, for classes the game reads its numbers from without making one.
    std::vector<ue::UObject*> Assets(std::string_view className, bool defaults = false);

    // Calls a function with no parameters, like the game's debug actions. Takes the real name, which can have
    // spaces where the dump shows underscores. False when it doesn't exist.
    bool Call(ue::UObject* object, std::string_view function);

    // A function's parameters, set by name. Starts zeroed.
    class Params
    {
    public:
        explicit Params(ue::UFunction* function);

        template <class T>
        bool Set(std::string_view name, T value)
        {
            const auto offset = reflect::FieldOffset(function, name);
            if (!offset || *offset + sizeof(T) > buffer.size())
                return Missing(name);
            std::memcpy(buffer.data() + *offset, &value, sizeof(T));
            return true;
        }

        template <class T>
        std::optional<T> Get(std::string_view name)
        {
            const auto offset = reflect::FieldOffset(function, name);
            if (!offset || *offset + sizeof(T) > buffer.size())
            {
                Missing(name);
                return std::nullopt;
            }
            T value;
            std::memcpy(&value, buffer.data() + *offset, sizeof(T));
            return value;
        }

        // Copies an array the function filled in. The engine allocated it with its own allocator, which we
        // can't reach, so the array's few bytes are left behind on purpose.
        template <class T>
        std::vector<T> Array(std::string_view name)
        {
            const auto array = Get<ue::TArray<T>>(name);
            if (!array || !array->Data || array->Num <= 0)
                return {};
            return std::vector<T>(array->Data, array->Data + array->Num);
        }

        void* Data();

    private:
        bool Missing(std::string_view name) const;
        ue::UFunction* function;
        std::vector<uint8_t> buffer;
    };

    // For functions that take parameters. `fill` sets them and returns false to cancel the call. `after`
    // reads what the function wrote back.
    bool Call(ue::UObject* object, std::string_view function, const std::function<bool(Params&)>& fill,
        const std::function<void(Params&)>& after = {});

    // Calls a function and reads the one value it hands back. Empty when the function or the value is missing.
    template <class T>
    std::optional<T> Return(ue::UObject* object, std::string_view function, const std::function<bool(Params&)>& fill = {},
        std::string_view out = "ReturnValue")
    {
        std::optional<T> value;
        Call(object, function, fill, [&value, out](Params& params) { value = params.Get<T>(out); });
        return value;
    }

    // The class default object, which static functions like GameplayStatics' are called on.
    ue::UObject* Defaults(std::string_view className);

    // One asset the game shipped with, loaded or not, like a class in /Game/World_Base/Items.
    struct Shipped
    {
        std::string package;
        std::string name;
        std::string type;
    };

    // Every asset under a folder, from the game's own asset registry.
    std::vector<Shipped> ShippedUnder(std::wstring_view folder);

    // CoreUObject.SoftClassPtr.
    struct SoftClass
    {
        int32_t weak[2];
        int32_t tag;
        int32_t padding;
        ue::FName package;
        ue::FName name;
        ue::FString inside;
    };
    static_assert(sizeof(SoftClass) == 0x30);
    std::optional<SoftClass> SoftClassOf(const std::string& package);

    // Loads a Blueprint class from its package, like "/Game/A/Thing" for Thing_C. Stalls the game while it reads.
    ue::UObject* LoadBlueprint(const std::string& package);

    // Whether the game takes this item or trait off every character it loads. It cut them, but still has them.
    bool Cut(std::string_view className);

    // An FName the engine finds or adds, through the game's own string library.
    std::optional<ue::FName> MakeName(std::wstring_view text);

    // An FText as UTF-8, through the game's own text library. Every call leaves the engine's string behind, since its
    // buffer came from the engine's allocator, so cache what's read often.
    std::string TextString(const ue::FText& text);
    std::string Utf8(const ue::FString& text);

    // A class or object name as words, like "Bone Harvester Lair" for BoneHarvesterLair_C.
    std::string Words(std::string_view name);
    std::string ClassName(const ue::UObject* object);

    // The actor's components of one class, by its short name.
    std::vector<ue::UObject*> ComponentsOf(ue::UObject* actor, std::string_view className);

    // A list property's elements, copied.
    template <class T>
    std::vector<T> List(const ue::UObject* object, std::string_view className, std::string_view property);

    template <class T>
    std::optional<T> Read(const ue::UObject* object, std::string_view className, std::string_view property)
    {
        const auto offset = reflect::Offset(className, property);
        if (!object || !offset)
            return std::nullopt;
        return ue::Read<T>(object, static_cast<size_t>(*offset));
    }

    template <class T>
    std::vector<T> List(const ue::UObject* object, std::string_view className, std::string_view property)
    {
        const auto array = Read<ue::TArray<T>>(object, className, property);
        if (!array || !array->Data || array->Num <= 0)
            return {};
        return std::vector<T>(array->Data, array->Data + array->Num);
    }
}
