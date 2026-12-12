#include "gameplay.hpp"
#include "scene.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <tuple>

namespace fs = std::filesystem;
using namespace smutard;

static void encounter(const char *dir, bool rd, int api, const fs::path &root) {
    auto w = World::load(dir, rd, rd ? 3 : 1, 1);
    Gameplay game(w);
    const auto actor = std::find_if(game.actors.begin(), game.actors.end(), [&](const auto &a) {
        return a.kind == 9 && !(a.sightFlags & 1) && game.spriteFrame[&a - game.actors.data()] >= 0;
    });
    if (actor == game.actors.end())
        throw std::runtime_error("No opaque enemy");
    const int frame = game.spriteFrame[actor - game.actors.begin()];
    auto scene = makeScene(w);
    scene.scale = rd ? 26.f / 32 : 1;
    const int width = 320, height = 240;
    SDL_GL_ResetAttributes();
    if (api) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, api == 2 ? 0 : 1);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, api == 2 ? SDL_GL_CONTEXT_PROFILE_ES : 0);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    }
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("door", 0, 0, width, height, SDL_WINDOW_HIDDEN | (api ? SDL_WINDOW_OPENGL : 0)),
        SDL_DestroyWindow);
    if (!window)
        throw std::runtime_error(SDL_GetError());
    auto renderer = api ? opengl(window.get(), scene, api == 2) : software(window.get(), width, height);
    int samples = 0;
    for (auto &d : w.doors.panels) {
        if (rd ? d.symbol != 41 || d.y != 56
               : !((d.symbol == 85 && d.y == 61) || (d.symbol == 36 && d.x == 36)))
            continue;
        const std::string prefix = (root / (std::to_string(d.symbol) + "-" + std::to_string(api))).string();
        for (int sign : {-1, 1}) {
            float dx = d.vertical ? sign : 0, dy = d.vertical ? 0 : sign;
            auto &state = w.doors.states[d.symbol];
            state = {};
            w.doors.useAt(d.x, d.y, 15);
            if (state.phase != DoorState::Opening)
                throw std::runtime_error("Cannot activate panel");
            for (int phase = 0; phase <= (d.mode == 1 ? 25 : 12); ++phase) {
                const bool closing = phase > 12;
                const int tick = closing ? 25 - phase : phase;
                if (phase == 13) {
                    int timeout = 1000;
                    while (state.phase != DoorState::Closing && timeout-- > 0)
                        w.doors.advance(d.symbol, false);
                    if (state.phase != DoorState::Closing)
                        throw std::runtime_error("Closing timer");
                } else if (phase)
                    w.doors.advance(d.symbol, false);
                if (state.frame != tick)
                    throw std::runtime_error("Unexpected door step");
                const float distance = (710 - tick * 11) / 512.f;
                const float cx = d.x + .5f, cy = d.y + .5f;
                View view{cx - dx * distance, cy - dy * distance, d.bottom + 501 / 512.f, std::atan2(dy, dx)};
                const auto name = prefix + "-" + std::to_string(sign) + "-" + std::to_string(tick);
                // The same enemy crosses the plane, one sprite width clear of the second panel.
                const float offset = (16 - tick * 4) / 512.f;
                auto draw = [&](bool enemy, const std::string &suffix) {
                    beginSprites(scene);
                    addDoors(scene, w);
                    if (enemy)
                        addBillboard(scene, view, height, frame, cx + dx * offset, cy + dy * offset, d.bottom,
                                     actor->unitsPerPixel);
                    renderer->draw(scene, view, name + suffix + ".bmp");
                };
                if (closing) {
                    draw(true, "-closing");
                    std::ifstream opening(name + "-enemy.bmp", std::ios::binary);
                    std::ifstream reverse(name + "-closing.bmp", std::ios::binary);
                    using Bytes = std::istreambuf_iterator<char>;
                    if (!opening || !reverse || !std::equal(Bytes(opening), Bytes(), Bytes(reverse), Bytes()))
                        throw std::runtime_error("Unequal door images on closing");
                    continue;
                }
                ++samples;
                draw(false, "-base");
                draw(true, "-enemy");
                const auto current = state;
                state.phase = DoorState::Open;
                draw(true, "-clear");
                draw(false, "-empty");
                state = current;
            }
            state = {};
        }
    }
    // Keep an installed panel and a live sprite, remove unrelated world
    // geometry to distinguish panel sampling from wall/floor occlusion.
    renderer.reset();
    for (auto &mat : scene.materials) mat.triangles.clear();
    scene.floor=scene.ceiling=0xff000000;
    renderer = api ? opengl(window.get(), scene, api == 2) : software(window.get(), width, height);
    const auto panels=w.doors.panels;
    for (const auto &d:panels) {
        if (rd ? d.symbol != 41 || d.y != 56
               : !((d.symbol == 85 && d.y == 61) || (d.symbol == 36 && d.x == 36)))
            continue;
        // Preserve the installed draw order on a two-leaf door. Centre the
        // camera on the shared endpoint and vary the subpixel depth slope.
        w.doors.panels.clear();
        for (const auto &other:panels)
            if (other.symbol==d.symbol && std::abs(d.x-other.x)+std::abs(d.y-other.y)<=1)
                w.doors.panels.push_back(other);
        if(w.doors.panels.size()!=2) throw std::runtime_error("Missing adjacent panel");
        const auto &a=w.doors.panels[0], &b=w.doors.panels[1];
        const float midX=(a.x+b.x+1)*.5f, midY=(a.y+b.y+1)*.5f;
        w.doors.states[d.symbol]={};
        beginSprites(scene);
        addDoors(scene,w);
        for(int angle:{-58,-31,17,31,58,133,211,237}) for(int distance:{630,873,1318}) {
            const float yaw=(angle+(d.vertical?0:90))*.01745329252f;
            View eye{midX-std::cos(yaw)*distance/512,midY-std::sin(yaw)*distance/512,
                     d.bottom+501/512.f,yaw};
            const auto file=std::to_string(d.symbol)+"-pair-"+std::to_string(angle)+"-"+
                            std::to_string(distance)+"-"+std::to_string(api)+".bmp";
            renderer->draw(scene,eye,(root/file).string());
        }
        w.doors.panels={d};
        const auto cx=d.x+d.width*.5f, cy=d.y+d.width*.5f;
        for (int angle:{-58,31,133,211}) for (int distance:{300,845}) {
            const float yaw=(angle+(d.vertical?0:90))*.01745329252f;
            const float dx=std::cos(yaw),dy=std::sin(yaw);
            View view{cx-dx*distance/512,cy-dy*distance/512,d.bottom+501/512.f,yaw};
            for (int step:{0,6,12}) {
                w.doors.states[d.symbol].frame=step;
                beginSprites(scene);
                addDoors(scene,w);
                addBillboard(scene,view,height,frame,cx+dx*.5f,cy+dy*.5f,d.bottom,actor->unitsPerPixel);
                const auto file=std::to_string(d.symbol)+"-angle-"+std::to_string(angle)+"-"+
                    std::to_string(distance)+"-"+std::to_string(step)+"-"+std::to_string(api)+".bmp";
                renderer->draw(scene,view,(root/file).string());
            }
        }
        w.doors.states[d.symbol]={};
    }
    if (samples != (rd ? 26 : 52))
        throw std::runtime_error("Incomplete encounters");
}

int main(int argc, char **argv) {
    if (argc != 3)
        return 2;
    if (SDL_Init(SDL_INIT_VIDEO) != 0)
        throw std::runtime_error(SDL_GetError());
    fs::path root = "research/evidence/doors/raster";
    fs::create_directories(root);
    std::set<std::tuple<int, int, int, int>> seen;
    int count = 0;
    std::set<std::tuple<int,int,int>> flags;
    for (int rd = 0; rd < 2; ++rd) {
        for (int d = 1; d <= (rd ? 1 : 3); ++d)
            for (int l = 1; l <= 10 + rd; ++l) {
                auto w = World::load(argv[rd + 1], rd, l, d);
                for (const auto &door : w.doors.panels) {
                    ++count;
                    if (door.type==7 && flags.emplace(rd,door.mode,door.objectFlags).second)
                        std::cerr << rd << " mode " << door.mode << " flags " << door.objectFlags << "\n";
                    auto &t = w.textures[door.texture];
                    if (door.mode == 10 || !seen.emplace(rd, door.graphicFlags, t.width, t.height).second)
                        continue;
                    auto &s = w.doors.states[door.symbol];
                    for (int step = 0; step <= 12; step++) {
                        s.frame = step;
                        bool found = false;
                        for (auto &face : w.doors.faces()) {
                            if (face.texture != door.texture || face.frame != step ||
                                face.flags != door.graphicFlags)
                                continue;
                            found = true;
                            auto offset = face.sourceOffset(t.width, t.height, rd);
                            std::cout << rd << " " << face.flags << " " << t.width << " " << t.height << " "
                                      << step << " " << offset[0] << " " << offset[1] << "\n";
                            break;
                        }
                        if (found != (step < 12))
                            throw std::runtime_error("Missing or retained panel");
                        if (!found)
                            std::cout << rd << " " << door.graphicFlags << " " << t.width << " " << t.height
                                      << " 12 0 0\n";
                    }
                    s = {};
                }
            }
        for (int api : {0, 1, 2})
            encounter(argv[rd + 1], rd, api, root);
    }
    std::cerr << count << " panels, " << seen.size() << " animated formats\n";
    SDL_Quit();
}
