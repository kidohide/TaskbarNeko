#pragma once

#include <windows.h>
#include "Animation.h"

namespace cat {
inline Library embeddedClips(HMODULE module) {
    const auto resource = FindResourceW(module, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
    if (!resource) throw std::runtime_error("Missing animation resource");
    const auto loaded = LoadResource(module, resource);
    if (!loaded) throw std::runtime_error("Cannot load animation resource");
    const auto data = static_cast<const Byte*>(LockResource(loaded));
    if (!data) throw std::runtime_error("Cannot load animation resource");
    return readPack(data, SizeofResource(module, resource));
}
} // namespace cat
