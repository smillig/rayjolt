#pragma once

#include <cstddef>

struct EmbeddedAssetView
{
    const unsigned char* data = nullptr;
    size_t size = 0;
};

namespace EmbeddedAssets
{
    bool IsEnabled();
    bool Find(const char* path, EmbeddedAssetView& outView);
    bool Exists(const char* path);
    void RegisterRaylibCallbacks();
}
