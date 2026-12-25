#include "app/assets.h"
#include "app/embedded_assets.h"

namespace app {

void Assets::load(ID3D11Device* dev) {
    gfx::loadImageMemory(dev, kCs2IconPng, kCs2IconPng_size, cs2Icon);
}

void Assets::unload() {
    gfx::releaseImage(cs2Icon);
}

}
