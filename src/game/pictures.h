#pragma once

#include <cstdint>
#include <string>

#include "xt/ui/icons.h"
#include "trm.h"

// The game's own icons for the lists. The engine draws them on a canvas nobody sees and the pixels are read back from it,
// so nothing has to be taken out of the paks.
namespace trm::pictures
{
    // Game thread. Has the icon of the Blueprint in `package` drawn for a list entry. `property` is the class's field that
    // holds it. Nothing happens for one without an icon.
    void Want(uint64_t key, const std::string& package, const char* className, const char* property);
    // Shows the picture of `of` for `key` too.
    void Share(uint64_t key, uint64_t of);
    // Game thread, every tick.
    void Update();

    // For Browser::art. Waits for a picture that's about to be drawn.
    bool Art(uint64_t key, xt::ui::icons::Image& image);
}
