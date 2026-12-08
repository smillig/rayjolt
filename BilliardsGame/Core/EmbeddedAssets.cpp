#include "EmbeddedAssets.h"
#include <raylib.h>
#include <cstdio>
#include <cstring>
#include <string>

#if defined(EMBED_ASSETS)
struct EmbeddedAssetRecord
{
    const char* path;
    const unsigned char* data;
    size_t size;
};

// Defined in the CMake-generated EmbeddedAssetsTable.cpp
extern const EmbeddedAssetRecord g_embeddedAssetTable[];
extern const size_t g_embeddedAssetTableCount;
#endif

namespace
{
    std::string NormalizeAssetPath(const char* rawPath)
    {
        if (!rawPath) return {};
        std::string s(rawPath);
        for (char& c : s)
        {
            if (c == '\\') c = '/';
        }
        while (s.size() >= 2 && s[0] == '.' && s[1] == '/')
        {
            s.erase(0, 2);
        }
        return s;
    }

#if defined(EMBED_ASSETS)
    unsigned char* EmbeddedLoadFileDataCallback(const char* fileName, int* dataSize)
    {
        if (dataSize) *dataSize = 0;
        if (!fileName) return nullptr;

        EmbeddedAssetView view{};
        if (EmbeddedAssets::Find(fileName, view))
        {
            unsigned char* buf = static_cast<unsigned char*>(RL_MALLOC(view.size));
            if (!buf) return nullptr;
            std::memcpy(buf, view.data, view.size);
            if (dataSize) *dataSize = static_cast<int>(view.size);
            return buf;
        }

        // Fallback to disk for non-embedded files (e.g., imgui.ini or user overrides)
        FILE* f = std::fopen(fileName, "rb");
        if (!f) return nullptr;
        std::fseek(f, 0, SEEK_END);
        long len = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (len <= 0)
        {
            std::fclose(f);
            return nullptr;
        }

        unsigned char* buf = static_cast<unsigned char*>(RL_MALLOC(static_cast<size_t>(len)));
        if (!buf)
        {
            std::fclose(f);
            return nullptr;
        }

        size_t readBytes = std::fread(buf, 1, static_cast<size_t>(len), f);
        std::fclose(f);
        if (dataSize) *dataSize = static_cast<int>(readBytes);
        return buf;
    }

    char* EmbeddedLoadFileTextCallback(const char* fileName)
    {
        if (!fileName) return nullptr;

        EmbeddedAssetView view{};
        if (EmbeddedAssets::Find(fileName, view))
        {
            char* text = static_cast<char*>(RL_MALLOC(view.size + 1));
            if (!text) return nullptr;
            std::memcpy(text, view.data, view.size);
            text[view.size] = '\0';
            return text;
        }

        // Fallback to disk for non-embedded text files
        FILE* f = std::fopen(fileName, "rb");
        if (!f) return nullptr;
        std::fseek(f, 0, SEEK_END);
        long len = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (len < 0)
        {
            std::fclose(f);
            return nullptr;
        }

        char* text = static_cast<char*>(RL_MALLOC(static_cast<size_t>(len) + 1));
        if (!text)
        {
            std::fclose(f);
            return nullptr;
        }

        size_t readBytes = (len > 0) ? std::fread(text, 1, static_cast<size_t>(len), f) : 0;
        std::fclose(f);
        text[readBytes] = '\0';
        return text;
    }
#endif
}

namespace EmbeddedAssets
{
    bool IsEnabled()
    {
#if defined(EMBED_ASSETS)
        return true;
#else
        return false;
#endif
    }

    bool Find(const char* path, EmbeddedAssetView& outView)
    {
#if defined(EMBED_ASSETS)
        std::string normalized = NormalizeAssetPath(path);
        for (size_t i = 0; i < g_embeddedAssetTableCount; ++i)
        {
            if (normalized == g_embeddedAssetTable[i].path)
            {
                outView.data = g_embeddedAssetTable[i].data;
                outView.size = g_embeddedAssetTable[i].size;
                return true;
            }
        }
#else
        (void)path;
        (void)outView;
#endif
        return false;
    }

    bool Exists(const char* path)
    {
        EmbeddedAssetView dummy{};
        return Find(path, dummy);
    }

    void RegisterRaylibCallbacks()
    {
#if defined(EMBED_ASSETS)
        SetLoadFileDataCallback(EmbeddedLoadFileDataCallback);
        SetLoadFileTextCallback(EmbeddedLoadFileTextCallback);
#endif
    }
}
