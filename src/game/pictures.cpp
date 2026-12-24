#include "game/pictures.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <windows.h>

#include "game/game.h"
#include "xt/core/log.h"
#include "xt/unreal/engine.h"

namespace trm::pictures
{
    namespace
    {
        using xt::ui::icons::Image;

        // The kit shows art at most this big.
        constexpr int Cell = 128;
        constexpr int Across = 8;
        constexpr int Side = Cell * Across;
        constexpr size_t Batch = Across * Across;
        // Reading the canvas makes the game wait for the graphics card, so a batch fills up for a moment first.
        constexpr ULONGLONG Gather = 200;
        constexpr auto Patience = std::chrono::seconds(3);

        struct Vector2
        {
            double x;
            double y;
        };
        struct Pixel
        {
            uint8_t blue;
            uint8_t green;
            uint8_t red;
            uint8_t alpha;
        };
        struct Colour
        {
            float red;
            float green;
            float blue;
            float alpha;
        };
        constexpr Colour White{1, 1, 1, 1};
        constexpr Colour Clear{0, 0, 0, 0};
        struct Asked
        {
            uint64_t key;
            std::string package;
            const char* className;
            const char* property;
            engine::Weak texture;
            int width = 0;
            int height = 0;
        };

        // Game thread.
        std::vector<Asked> waiting;
        ULONGLONG since = 0;
        engine::Weak canvas;
        // The engine's own array, handed back to it each time so it fills the same memory again.
        ue::TArray<Pixel> pixels{};

        std::mutex lock;
        std::condition_variable drawn;
        // Empty until it's drawn.
        std::unordered_map<uint64_t, Image> images;
        std::unordered_map<uint64_t, uint64_t> shared;

        ue::UObject* Canvas(ue::UObject* library, ue::UObject* world)
        {
            if (!canvas.Get())
            {
                // ETextureRenderTargetFormat. Without sRGB the colours come back far too dark.
                constexpr uint8_t Rgba8Srgb = 3;
                canvas = engine::MakeWeak(game::Return<ue::UObject*>(library, "CreateRenderTarget2D", [world](game::Params& params) {
                    return params.Set<ue::UObject*>("WorldContextObject", world) && params.Set("Width", Side) && params.Set("Height", Side) &&
                           params.Set("Format", Rgba8Srgb) && params.Set("ClearColor", Clear);
                }).value_or(nullptr));
            }
            return canvas.Get();
        }

        ue::UObject* IconOf(const Asked& one)
        {
            const auto type = game::LoadBlueprint(one.package);
            const auto defaults = type ? ue::Read<ue::UObject*>(type, xt::unreal::off::ClassDefaultObject) : nullptr;
            return game::Read<ue::UObject*>(defaults, one.className, one.property).value_or(nullptr);
        }

        // Fits a texture in a cell and remembers how much of the cell it takes.
        bool DrawOne(ue::UObject* on, Asked& one, size_t cell)
        {
            const auto texture = one.texture.Get();
            if (!texture)
                return false;
            const int width = game::Return<int32_t>(texture, "Blueprint_GetSizeX").value_or(0);
            const int height = game::Return<int32_t>(texture, "Blueprint_GetSizeY").value_or(0);
            if (width <= 0 || height <= 0)
                return false;
            const double scale = std::min(1.0, static_cast<double>(Cell) / std::max(width, height));
            one.width = std::max(1, static_cast<int>(width * scale));
            one.height = std::max(1, static_cast<int>(height * scale));
            const Vector2 at{static_cast<double>(cell % Across * Cell), static_cast<double>(cell / Across * Cell)};
            const Vector2 size{static_cast<double>(one.width), static_cast<double>(one.height)};
            // EBlendMode. Copies the texture with its alpha, which blending on an empty canvas would lose.
            constexpr uint8_t Opaque = 0;
            return game::Call(on, "K2_DrawTexture", [&](game::Params& params) {
                return params.Set("RenderTexture", texture) && params.Set("ScreenPosition", at) && params.Set("ScreenSize", size) &&
                       params.Set("CoordinatePosition", Vector2{0, 0}) && params.Set("CoordinateSize", Vector2{1, 1}) &&
                       params.Set("RenderColor", White) && params.Set("BlendMode", Opaque) && params.Set("PivotPoint", Vector2{0.5, 0.5});
            });
        }

        bool ReadBack(ue::UObject* library, ue::UObject* world, ue::UObject* target)
        {
            bool worked = false;
            game::Call(library, "ReadRenderTarget", [&](game::Params& params) {
                return params.Set("WorldContextObject", world) && params.Set("TextureRenderTarget", target) && params.Set("OutSamples", pixels) &&
                       params.Set("bNormalize", true);
            }, [&](game::Params& params) {
                pixels = params.Get<ue::TArray<Pixel>>("OutSamples").value_or(pixels);
                worked = params.Get<bool>("ReturnValue").value_or(false) && pixels.Data && pixels.Num == Side * Side;
            });
            return worked;
        }

        Image Cut(const Asked& one, size_t cell)
        {
            Image image;
            image.width = one.width;
            image.height = one.height;
            const size_t count = static_cast<size_t>(one.width) * one.height;
            image.alpha.reserve(count);
            image.colour.reserve(count * 3);
            const size_t left = cell % Across * Cell, top = cell / Across * Cell;
            for (int y = 0; y < one.height; ++y)
                for (int x = 0; x < one.width; ++x)
                {
                    const auto& pixel = pixels.Data[(top + y) * Side + left + x];
                    image.colour.insert(image.colour.end(), {pixel.red, pixel.green, pixel.blue});
                    image.alpha.push_back(pixel.alpha);
                }
            return image;
        }
    }

    void Want(uint64_t key, const std::string& package, const char* className, const char* property)
    {
        Asked one{key, package, className, property, {}};
        const auto texture = IconOf(one);
        if (!texture)
            return;
        one.texture = engine::MakeWeak(texture);
        {
            std::scoped_lock guard(lock);
            if (!images.try_emplace(key).second)
                return;
        }
        if (waiting.empty())
            since = GetTickCount64();
        waiting.push_back(std::move(one));
    }

    void Share(uint64_t key, uint64_t of)
    {
        std::scoped_lock guard(lock);
        shared[key] = of;
    }

    void Update()
    {
        if (waiting.empty() || (waiting.size() < Batch && GetTickCount64() - since < Gather))
            return;
        const auto world = engine::World();
        const auto library = game::Defaults("KismetRenderingLibrary");
        const auto target = library && world ? Canvas(library, world) : nullptr;
        const size_t count = std::min(waiting.size(), Batch);
        std::vector<Asked> batch(waiting.begin(), waiting.begin() + static_cast<ptrdiff_t>(count));
        waiting.erase(waiting.begin(), waiting.begin() + static_cast<ptrdiff_t>(count));
        since = GetTickCount64();

        ue::UObject* on = nullptr;
        // Engine.DrawToRenderTargetContext, which is only its target in a shipped game.
        ue::UObject* context = nullptr;
        if (target)
        {
            // The game can drop an icon it isn't using while it waits here. Loading isn't allowed once drawing has begun.
            for (auto& one : batch)
                if (!one.texture.Get())
                    one.texture = engine::MakeWeak(IconOf(one));
            game::Call(library, "ClearRenderTarget2D", [&](game::Params& params) {
                return params.Set("WorldContextObject", world) && params.Set("TextureRenderTarget", target) && params.Set("ClearColor", Clear);
            });
            game::Call(library, "BeginDrawCanvasToRenderTarget", [&](game::Params& params) {
                return params.Set("WorldContextObject", world) && params.Set("TextureRenderTarget", target);
            }, [&](game::Params& params) {
                on = params.Get<ue::UObject*>("Canvas").value_or(nullptr);
                context = params.Get<ue::UObject*>("Context").value_or(nullptr);
            });
        }
        std::vector<bool> good(count);
        if (on)
        {
            for (size_t i = 0; i < count; ++i)
                good[i] = DrawOne(on, batch[i], i);
            game::Call(library, "EndDrawCanvasToRenderTarget",
                [&](game::Params& params) { return params.Set("WorldContextObject", world) && params.Set("Context", context); });
        }
        const bool read = on && ReadBack(library, world, target);
        if (!read)
        {
            static bool said = false;
            if (!std::exchange(said, true))
                log::Warn("the game's icons can't be drawn, so the lists show the menu's own");
        }
        {
            std::scoped_lock guard(lock);
            for (size_t i = 0; i < count; ++i)
                if (read && good[i])
                    images[batch[i].key] = Cut(batch[i], i);
                else
                    images.erase(batch[i].key);
        }
        drawn.notify_all();
    }

    bool Art(uint64_t key, Image& image)
    {
        std::unique_lock guard(lock);
        if (const auto other = shared.find(key); other != shared.end())
            key = other->second;
        const auto ready = [key] {
            const auto it = images.find(key);
            return it == images.end() || it->second.width;
        };
        if (!drawn.wait_for(guard, Patience, ready))
            return false;
        const auto it = images.find(key);
        if (it == images.end())
            return false;
        image = it->second;
        return true;
    }
}
