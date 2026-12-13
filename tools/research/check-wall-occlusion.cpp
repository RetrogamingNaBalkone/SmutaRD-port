// Exercise the software renderer with and without opaque column batching.
#include "render.hpp"
#include <iostream>
#include <stdexcept>

namespace {
constexpr int width = 320, height = 240;
constexpr unsigned red = 0xffff0000, green = 0xff00ff00, blue = 0xff0000ff;
using Pixels = std::vector<unsigned char>;

Material wall(float distance, float top, float bottom, unsigned color, int size = 8) {
    Material m{size, size, std::vector<std::uint32_t>(size * size, color)};
    m.opaqueWall = true;
    const Vertex a{distance,-3,top,1,0}, b{distance,3,top,0,0};
    const Vertex c{distance,3,bottom,0,1}, d{distance,-3,bottom,1,1};
    m.triangles = {a,b,c,a,c,d};
    return m;
}

unsigned center(const Pixels &pixels, int y) {
    const auto i = (width * y + width / 2) * 3;
    return 0xff000000u | pixels.at(i) << 16 | pixels.at(i+1) << 8 | pixels.at(i+2);
}

void check(Backend &renderer) {
    smutard::Lighting light;
    light.edge = 8192;
    smutard::FloorState floors;
    floors.surfaceFrame = 7;
    Scene scene{};
    scene.lighting = &light;
    scene.floors = &floors;
    scene.ceiling = scene.floor = 0xff000000;
    int frames = 0;
    auto compare = [&](View camera = {}) {
        scene.dynamicStart = scene.spriteStart = scene.materials.size();
        auto reference = scene;
        for (auto &m : reference.materials) m.opaqueWall = false;
        Pixels actual, expected;
        renderer.captureRGB = &actual;
        renderer.draw(scene,camera,{});
        renderer.captureRGB = &expected;
        renderer.draw(reference,camera,{});
        renderer.captureRGB = nullptr;
        if (actual.empty() || actual != expected)
            throw std::runtime_error("Wall mismatch at frame " + std::to_string(frames));
        ++frames;
        return actual;
    };

    // The nearer strip splits a tall column. Equal depth must keep the first colour.
    auto far = wall(2,2,-2,red);
    auto nearWall = wall(1,.25f,-.25f,green);
    auto tie = wall(1,.25f,-.25f,blue);
    scene.materials = {far,nearWall,tie};
    auto pixels = compare();
    if (center(pixels,30)!=red || center(pixels,120)!=green || center(pixels,210)!=red)
        throw std::runtime_error("Wrong split or depth tie");
    scene.materials = {nearWall,far};
    compare();

    // A transparent texture must not hide the solid wall behind its holes.
    auto cutout = wall(1,1,-1,blue);
    cutout.opaqueWall = false;
    for (int i=0; i<32; ++i) cutout.pixels[i] = 0;
    scene.materials = {cutout,far};
    pixels = compare();
    if (center(pixels,40)!=red || center(pixels,200)!=blue)
        throw std::runtime_error("Wrong cutout");

    // Force a flush within one frame. Exercise repeated, clipped and scrolling
    // columns, a non-power-of-two texture and the panel path between batches.
    auto panel = cutout;
    for (auto &v : panel.triangles) v.horizontal = -.05f;
    auto scroll = wall(1.5f,.8f,-.9f,red,13);
    scroll.scrollFlags = 0x1000;
    for (size_t i=0; i<scroll.pixels.size(); ++i)
        if ((i/13)%2) scroll.pixels[i] = blue;
    scene.materials.assign(12,far);
    scene.materials.insert(scene.materials.end(), {scroll,nearWall,panel,tie,far});
    for (float scale : {1.f, .8125f}) {
        scene.scale = scale;
        for (float yaw : {-.5f, 0.f, .25f, 1.f})
            for (int horizon : {-80,0,90})
                compare({0,0,0,yaw,horizon});
    }
    std::cout << frames << " wall comparisons passed\n";
}
} // namespace

int main() try {
    SDL_SetMainReady();
    SDL_setenv("SDL_VIDEODRIVER","dummy",1);
    if (SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
    {
        std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> window(
            SDL_CreateWindow("walls",0,0,width,height,SDL_WINDOW_HIDDEN),SDL_DestroyWindow);
        if (!window) throw std::runtime_error(SDL_GetError());
        check(*software(window.get(),width,height));
    }
    SDL_Quit();
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
