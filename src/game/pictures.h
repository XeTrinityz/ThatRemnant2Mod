#pragma once

#include <cstdint>

#include "xt/ui/icons.h"
#include "xt/unreal/ue.h"
#include "trm.h"

// The game's own icons for the lists. The engine draws them on a canvas nobody sees and the pixels are read back from it,
// so nothing has to be taken out of the paks.
namespace trm::pictures
{
    struct Tint
    {
        float red = 1;
        float green = 1;
        float blue = 1;
        float alpha = 1;
    };

    // Game thread. Has a Texture2D drawn for a list entry. Nothing happens for a null one.
    void Want(uint64_t key, ue::UObject* texture, const Tint& tint = {});
    // Shows the picture of `of` for `key` too.
    void Share(uint64_t key, uint64_t of);
    // Game thread, every tick.
    void Update();

    // For Browser::art. Waits for a picture that's about to be drawn.
    bool Art(uint64_t key, xt::ui::icons::Image& image);
}
