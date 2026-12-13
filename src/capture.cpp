#include "render.hpp"
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../third_party/stb_image_write.h"

// SDL surfaces from the two backends have different byte orders.
int saveCapture(SDL_Surface *surface, const std::string &path, std::vector<unsigned char> *rgb) {
    const int w = surface->w, h = surface->h;
    if (rgb) {
        rgb->resize(size_t(w) * h * 3);
        if (SDL_ConvertPixels(w, h, surface->format->format, surface->pixels, surface->pitch,
                              SDL_PIXELFORMAT_RGB24, rgb->data(), w * 3) < 0)
            return -1;
    }
    if (path.empty()) return 0;
    if (path.size() >= 4 && SDL_strcasecmp(path.c_str() + path.size() - 4, ".bmp") == 0)
        return SDL_SaveBMP(surface, path.c_str());
    std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)> rgba(
        SDL_ConvertSurfaceFormat(surface, SDL_PIXELFORMAT_RGBA32, 0), SDL_FreeSurface);
    if (!rgba) return -1;
    struct Output {
        SDL_RWops *file;
        bool ok = true;
    } output{SDL_RWFromFile(path.c_str(), "wb")};
    if (!output.file) return -1;
    auto write = [](void *user, void *bytes, int count) {
        auto &out = *static_cast<Output *>(user);
        if (SDL_RWwrite(out.file, bytes, 1, count) != size_t(count)) out.ok = false;
    };
    const int encoded = stbi_write_png_to_func(write, &output, w, h, 4, rgba->pixels, rgba->pitch);
    if (SDL_RWclose(output.file) < 0 || !encoded || !output.ok)
        return SDL_SetError("Cannot write PNG: %s", path.c_str());
    return 0;
}
