#include <mods/textures/MiTextureStorage.h>
#include <cstdio>

int wmain(int argc, wchar_t** argv)
{
    if (argc != 3)
    {
        std::fputs("Usage: F6TexturePacker <SDK native/bin/x64> <texture.dds>\n", stderr);
        return 2;
    }
    try
    {
        const std::filesystem::path source(argv[2]);
        auto destination = source;
        destination += L".f6ds";
        mi::textures::PackTexture(argv[1], source, destination);
        std::wprintf(L"%ls\n", destination.c_str());
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
