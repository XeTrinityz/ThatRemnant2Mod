#include "game/markers.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <mutex>
#include <numbers>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <windows.h>

#include <imgui.h>

#include "xt/unreal/engine.h"
#include "xt/unreal/reflect.h"
#include "game/game.h"
#include "game/players.h"
#include "game/world.h"
#include "xt/core/log.h"
#include "xt/features/feature.h"
#include "xt/ui/markers.h"

namespace trm::markers
{
    namespace
    {
        constexpr const char* Name = "world";
        // The game has hundreds of thousands of objects, so each tick looks through this many.
        constexpr int32_t SearchStep = 4096;
        constexpr ULONGLONG SearchRest = 2000;
        constexpr ULONGLONG DrawStep = 30;
        // A list on screen is waiting for these, so they're looked for faster.
        constexpr int32_t AskedStep = 16384;
        constexpr ULONGLONG AskedFor = 3000;

        struct Type
        {
            const char* className;
            ImU32 colour;
            const char* glyph;
        };
        constexpr std::array<Type, Kinds> Types{{
            {"CharacterGunfire", IM_COL32(255, 92, 122, 255), "skull"},
            // Told apart from the enemies once they're found.
            {nullptr, IM_COL32(110, 231, 150, 255), "user"},
            {nullptr, IM_COL32(94, 234, 212, 255), "users"},
            {"Item", IM_COL32(255, 196, 84, 255), "ring"},
            {nullptr, IM_COL32(93, 217, 255, 255), "backpack"},
            {"LootContainer", IM_COL32(200, 120, 255, 255), "chest"},
            {"Checkpoint", IM_COL32(255, 120, 90, 255), "monolith"},
            {"ZoneLinkComponent", IM_COL32(120, 160, 255, 255), "door"},
        }};

        struct Point
        {
            engine::Weak actor;
            Kind kind;
            ue::FVector at;
            std::string label;
        };

        struct View
        {
            ue::FVector location;
            ue::FRotator rotation;
            float fov = 90;
        };

        std::array<Rows, Kinds> rows{};

        // Game thread. What the last whole search found, and what the one going on has so far.
        std::vector<Point> points;
        std::vector<Point> next;
        std::unordered_map<const void*, int> kindOf;
        int32_t searchAt = 0;
        ULONGLONG searchAgain = 0;
        engine::Weak searchedWorld;
        ULONGLONG drawnAt = 0;
        ULONGLONG askedUntil = 0;

        std::mutex lock;
        engine::Weak camera;
        int32_t povLocation = -1;
        int32_t povRotation = -1;
        int32_t povFov = -1;
        bool shown = false;

        bool Asked()
        {
            return GetTickCount64() < askedUntil;
        }

        float Metres(const ue::FVector& a, const ue::FVector& b)
        {
            const double x = a.X - b.X, y = a.Y - b.Y, z = a.Z - b.Z;
            return static_cast<float>(std::sqrt(x * x + y * y + z * z) / 100);
        }

        std::optional<ue::FVector> PlayerAt()
        {
            return game::Where(game::Pawn());
        }

        const Rows& RowsOf(Kind kind)
        {
            return rows[static_cast<size_t>(kind)];
        }

        bool Alive(ue::UObject* character)
        {
            return game::Return<bool>(character, "IsAlive").value_or(false);
        }

        bool Foe(ue::UObject* character)
        {
            const auto library = game::Defaults("CombatUtil");
            return library && game::Return<bool>(library, "IsEnemy", [character](game::Params& params) {
                return params.Set<ue::UObject*>("Actor1", game::Pawn()) && params.Set("Actor2", character);
            }).value_or(false);
        }

        // Loot and doors are found by one of their parts, and their marker stands where the actor does.
        ue::UObject* ActorOf(ue::UObject* object)
        {
            const auto part = engine::FindClass("ActorComponent");
            return part && engine::IsA(object, part) ? ue::OuterOf(object) : object;
        }

        // The class says who it is, like Char_Dran_F_Nurse_C.
        std::string ClassWords(std::string name)
        {
            for (const std::string_view start : {"Character_", "Char_", "NPC_", "BP_"})
                if (name.starts_with(start))
                    name.erase(0, start.size());
            for (const std::string_view middle : {"_F_", "_M_", "_NPC_", "_POI_"})
                if (const auto at = name.find(middle); at != std::string::npos)
                    name.replace(at, middle.size(), "_");
            return game::Words(name);
        }

        // Bosses and most people have a proper name, the one on their health bar. Everyone else is named by class.
        std::string PersonName(ue::UObject* character)
        {
            // Reading a text leaves a few bytes behind, so each class is only read once.
            static std::unordered_map<std::string, std::string> known;
            const auto [it, added] = known.try_emplace(game::ClassName(character));
            if (added)
            {
                for (const auto info : game::ComponentsOf(character, "DisplayInfoComponent_C"))
                    if (const auto label = game::Read<ue::FText>(info, "DisplayInfoComponent_C", "Label"))
                        it->second = game::TextString(*label);
                if (it->second.empty())
                    it->second = ClassWords(it->first);
            }
            return it->second;
        }

        // Townsfolk have no name of their own. Their class is one like Town Earl or Child Jerome Old Ward.
        std::string FirstName(std::string name)
        {
            for (const std::string_view start : {"Town ", "Child "})
                if (name.starts_with(start))
                    name.erase(0, start.size());
            if (constexpr std::string_view End = " Old Ward"; name.ends_with(End))
                name.erase(name.size() - End.size());
            return name;
        }

        bool OnGround(ue::UObject* item)
        {
            return game::Read<bool>(item, "Item", "bOnGround").value_or(false) &&
                   !game::Read<ue::UObject*>(item, "Actor", "Owner").value_or(nullptr) && !game::Flag(item, "bHidden").value_or(false);
        }

        bool Gear(ue::UObject* item)
        {
            const auto sort = game::Read<ue::UObject*>(item, "Item", "Type").value_or(nullptr);
            const auto name = sort ? engine::Name(sort) : std::string{};
            return !name.starts_with("ItemType_Materials") && !name.starts_with("ItemType_Consumable") && !name.starts_with("ItemType_AmmoBox");
        }

        std::string ItemName(ue::UObject* item)
        {
            // Reading a text leaves a few bytes behind, so each class is only read once.
            static std::unordered_map<std::string, std::string> known;
            const auto [it, added] = known.try_emplace(game::ClassName(item));
            if (added)
            {
                const auto label = game::Read<ue::FText>(item, "Item", "Label");
                it->second = label ? game::TextString(*label) : std::string{};
                if (it->second.empty())
                    it->second = game::Words(it->first);
            }
            return it->second;
        }

        bool Opened(ue::UObject* chest)
        {
            const auto type = game::ClassName(chest);
            return game::Read<bool>(chest, type, "Open").value_or(false);
        }

        // Which kind an object is and what to call it, or nothing when it isn't worth a marker now.
        std::optional<std::pair<Kind, std::string>> Judge(int type, ue::UObject* object)
        {
            switch (static_cast<Kind>(type))
            {
            case Kind::Enemy:
            {
                if (object == game::Pawn() || !Alive(object))
                    return std::nullopt;
                if (auto name = players::NameOf(object); !name.empty())
                    return std::pair{Kind::Friend, std::move(name)};
                if (Foe(object))
                    return std::pair{Kind::Enemy, PersonName(object)};
                if (game::ComponentsOf(object, "NPCDialogueComponent_C").empty())
                    return std::nullopt;
                return std::pair{Kind::Person, FirstName(PersonName(object))};
            }
            case Kind::Gear:
                if (!OnGround(object))
                    return std::nullopt;
                return std::pair{Gear(object) ? Kind::Gear : Kind::Supply, ItemName(object)};
            case Kind::Chest:
            {
                if (Opened(object))
                    return std::nullopt;
                const bool rare = game::ClassName(object).find("Rare") != std::string::npos;
                return std::pair{Kind::Chest, std::string(rare ? "Rare Chest" : "Chest")};
            }
            case Kind::Stone:
                return std::pair{Kind::Stone, std::string("World Stone")};
            case Kind::Exit:
            {
                const auto stone = engine::FindClass("Checkpoint");
                if (stone && engine::IsA(ActorOf(object), stone))
                    return std::nullopt;
                const auto to = game::Return<ue::UObject*>(object, "GetDestinationZone").value_or(nullptr);
                const auto name = to ? world::NameOf(to) : std::string{};
                return name.empty() ? std::nullopt : std::optional(std::pair{Kind::Exit, "To " + name});
            }
            default:
                return std::nullopt;
            }
        }

        // Someone who moves, so where they were found is soon wrong.
        bool Moves(Kind kind)
        {
            return kind == Kind::Enemy || kind == Kind::Person || kind == Kind::Friend;
        }

        // Taken, dead or opened since the last search.
        bool Gone(const Point& point, ue::UObject* object)
        {
            switch (point.kind)
            {
            case Kind::Enemy:
            case Kind::Person:
            case Kind::Friend:
                return !Alive(object);
            case Kind::Gear:
            case Kind::Supply:
                return !OnGround(object);
            case Kind::Chest:
                return Opened(object);
            default:
                return false;
            }
        }

        void Search()
        {
            const auto world = engine::World();
            if (searchedWorld.Get() != world)
            {
                searchedWorld = engine::MakeWeak(world);
                points.clear();
                next.clear();
                searchAt = 0;
                searchAgain = 0;
            }
            if (searchAt == 0)
            {
                if (GetTickCount64() < searchAgain)
                    return;
                // A class can be unloaded and its memory used by another, so this only lasts one search.
                kindOf.clear();
            }
            std::array<const ue::UObject*, Kinds> classes{};
            for (size_t i = 0; i < Kinds; ++i)
                classes[i] = Types[i].className ? engine::FindClass(Types[i].className) : nullptr;

            const int32_t count = engine::ObjectCount();
            const int32_t end = std::min(count, searchAt + (Asked() ? AskedStep : SearchStep));
            for (; searchAt < end; ++searchAt)
            {
                const auto object = engine::ObjectAt(searchAt);
                if (!object)
                    continue;
                const auto [it, added] = kindOf.try_emplace(ue::ClassOf(object), -1);
                if (added)
                {
                    for (size_t i = 0; i < Kinds; ++i)
                        if (classes[i] && engine::IsA(object, classes[i]))
                            it->second = static_cast<int>(i);
                }
                if (it->second < 0 || engine::IsTemplate(object))
                    continue;
                auto found = Judge(it->second, object);
                if (!found || !(Asked() || RowsOf(found->first).shown->On()))
                    continue;
                Point point{engine::MakeWeak(object), found->first, {}, std::move(found->second)};
                const auto at = game::Where(ActorOf(object));
                if (!at)
                    continue;
                point.at = *at;
                next.push_back(std::move(point));
            }
            if (searchAt < count)
                return;

            static size_t logged = 0;
            if (next.size() != logged)
                log::Info("markers found {}", logged = next.size());
            points = std::exchange(next, {});
            searchAt = 0;
            searchAgain = GetTickCount64() + SearchRest;
        }

        void Hide()
        {
            if (!shown)
                return;
            xt::markers::Set(Name, {});
            std::scoped_lock guard(lock);
            shown = false;
            camera = {};
        }

        // Render thread. The camera is read as each frame is drawn, since one from the last tick makes the markers shake.
        bool OnScreen(const float* position, float& x, float& y)
        {
            static int readAt = -1;
            static std::optional<View> view;
            if (const int frame = ImGui::GetFrameCount(); frame != readAt)
            {
                readAt = frame;
                view.reset();
                std::scoped_lock guard(lock);
                if (const auto manager = shown ? camera.Get() : nullptr)
                    view = View{ue::Read<ue::FVector>(manager, static_cast<size_t>(povLocation)),
                        ue::Read<ue::FRotator>(manager, static_cast<size_t>(povRotation)),
                        ue::Read<float>(manager, static_cast<size_t>(povFov))};
            }
            const ImVec2 screen = ImGui::GetIO().DisplaySize;
            if (!view || screen.x < 1 || screen.y < 1)
                return false;

            constexpr double Radians = std::numbers::pi / 180.0;
            const double cp = std::cos(view->rotation.Pitch * Radians), sp = std::sin(view->rotation.Pitch * Radians);
            const double cy = std::cos(view->rotation.Yaw * Radians), sy = std::sin(view->rotation.Yaw * Radians);
            const double cr = std::cos(view->rotation.Roll * Radians), sr = std::sin(view->rotation.Roll * Radians);
            const double dx = position[0] - view->location.X, dy = position[1] - view->location.Y, dz = position[2] - view->location.Z;
            const double depth = dx * cp * cy + dy * cp * sy + dz * sp;
            if (depth < 1)
                return false;
            const double right = dx * (sr * sp * cy - cr * sy) + dy * (sr * sp * sy + cr * cy) - dz * sr * cp;
            const double up = -dx * (cr * sp * cy + sr * sy) + dy * (cy * sr - cr * sp * sy) + dz * cr * cp;
            const double wide = std::tan(view->fov * Radians / 2) * depth;
            x = static_cast<float>(0.5 + right / wide / 2);
            y = static_cast<float>(0.5 - up / wide / 2 * screen.x / screen.y);
            return x >= 0 && x <= 1 && y >= 0 && y <= 1;
        }

        // A cutscene, a loading screen or the full map.
        bool Covered()
        {
            constexpr uint8_t Idle = 0;
            const auto controller = game::Controller();
            if (game::Read<uint8_t>(controller, "RemnantPlayerController", "TravelState").value_or(Idle) != Idle ||
                game::Return<bool>(controller, "IsInCinematic").value_or(false))
                return true;
            // The map, the inventory, shops and the pause screen are all dialogs.
            const auto hud = game::Read<ue::UObject*>(controller, "PlayerController", "MyHUD").value_or(nullptr);
            return hud && game::Return<ue::UObject*>(hud, "GetCurrentDialog").value_or(nullptr);
        }

        void Show()
        {
            const ULONGLONG now = GetTickCount64();
            if (now - drawnAt < DrawStep)
                return;
            drawnAt = now;
            const auto manager = game::Read<ue::UObject*>(game::Controller(), "PlayerController", "PlayerCameraManager").value_or(nullptr);
            const auto me = manager ? PlayerAt() : std::nullopt;
            if (!me || Covered())
                return Hide();
            if (povLocation < 0)
            {
                const auto at = [](std::string_view field) {
                    return reflect::NestedOffset("PlayerCameraManager", {"CameraCachePrivate", "POV", field}).value_or(-1);
                };
                const auto rotation = at("Rotation"), fov = at("FOV"), location = at("Location");
                if (location < 0 || rotation < 0 || fov < 0)
                    return;
                std::scoped_lock guard(lock);
                povRotation = rotation;
                povFov = fov;
                povLocation = location;
            }

            std::vector<xt::markers::Marker> list;
            for (auto& point : points)
            {
                const auto actor = point.actor.Get();
                const auto& row = RowsOf(point.kind);
                if (!actor || !row.shown->On())
                    continue;
                if (Gone(point, actor))
                    continue;
                const bool person = Moves(point.kind);
                if (person)
                    point.at = game::Where(actor).value_or(point.at);
                const float metres = Metres(point.at, *me);
                if (row.range && metres > row.range->Value())
                    continue;
                xt::markers::Marker marker;
                marker.position[0] = static_cast<float>(point.at.X);
                marker.position[1] = static_cast<float>(point.at.Y);
                // A person is found by their middle, and a marker there covers them.
                constexpr double OverHead = 110;
                marker.position[2] = static_cast<float>(point.at.Z + (person ? OverHead : 0));
                const auto& type = Types[static_cast<size_t>(point.kind)];
                marker.colour = type.colour;
                marker.glyph = type.glyph;
                if (row.style)
                    marker.show = xt::markers::Picked(*row.style);
                if (row.health && row.health->On())
                    marker.bar = game::Return<float>(actor, "GetHealthPercentage").value_or(-1);
                marker.label = point.kind == Kind::Friend && players::Down(actor) ? point.label + " (down)" : point.label;
                marker.distance = metres;
                list.push_back(std::move(marker));
            }
            {
                std::scoped_lock guard(lock);
                camera = engine::MakeWeak(manager);
                shown = true;
            }
            xt::markers::Set(Name, std::move(list));
        }
    }

    void Use(const std::array<Rows, Kinds>& each)
    {
        rows = each;
        xt::markers::SetProjector(&OnScreen);
    }

    void Update()
    {
        bool any = false;
        for (const auto& row : rows)
            any |= row.shown && row.shown->On();
        if ((!any && !Asked()) || !game::HasSave())
            return Hide();
        Search();
        if (any)
            Show();
        else
            Hide();
    }

    std::vector<Place> Places()
    {
        const auto me = game::HasSave() ? PlayerAt() : std::nullopt;
        if (!me)
            return {};
        if (!Asked())
        {
            // The search going on may have left kinds out.
            next.clear();
            searchAt = 0;
            searchAgain = 0;
        }
        askedUntil = GetTickCount64() + AskedFor;
        std::vector<Place> places;
        for (const auto& point : points)
        {
            const auto actor = point.actor.Get();
            if (!actor || Gone(point, actor))
                continue;
            const auto at = Moves(point.kind) ? game::Where(actor).value_or(point.at) : point.at;
            places.push_back({reinterpret_cast<uint64_t>(actor), point.kind, point.label, at, Metres(at, *me)});
        }
        return places;
    }

    std::vector<ue::UObject*> Enemies()
    {
        askedUntil = GetTickCount64() + AskedFor;
        std::vector<ue::UObject*> enemies;
        for (const auto& point : points)
            if (const auto actor = point.kind == Kind::Enemy ? point.actor.Get() : nullptr; actor && Alive(actor))
                enemies.push_back(actor);
        return enemies;
    }
}
