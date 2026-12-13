// Record normalized commands on a continuous route, then replay them through
// main.cpp. No position, inventory or level state is injected during playback.
#include "../../src/audio.hpp"
#include "../../src/frontend.hpp"
#include "../../src/preferences.hpp"
#define main routeEntry
#include "check-level-routes.cpp"
#undef main
#include "route-devices.hpp"
#include <map>
#include "../../src/gl_metrics.hpp"
#include "../../src/frame_stages.hpp"
#include "../../src/static_geometry.hpp"
#include "campaign-coverage.hpp"

namespace {
// Compare gameplay as well as input. A missed pickup or a delayed shot can
// leave the camera unchanged for many frames.
using Status=std::array<int,10>;
Status status(const Gameplay &g) {
    return {g.health,g.lives,g.keys,g.kills,g.weapon,g.ammo[g.weapon],int(g.shots.size()),
            int(g.impacts.size()),int(g.soundEvents.size()),int(g.damageFlash())};
}
struct Step {
    InputFrame input;
    View camera;
    std::vector<int> slots;
    bool exit;
    Status state;
};
std::vector<Step> tape;
std::vector<int> pending;
size_t cursor, slotIndex;
int results, loads, rendered, difficulty, levels, last;
std::string testLanguage="auto", expectedRenderer="software";
int noticeChecks=0;
bool russianUI(bool rd) { return testLanguage=="ru" || (testLanguage=="auto" && !rd); }
std::filesystem::path saveFile;
std::vector<Checkpoint> expectedSaves;
std::vector<Texture> panels;
Texture finalMenu;
bool confirm, menu, quit, renderAll;
Uint64 timeBase;
std::filesystem::path captures;
std::map<size_t,std::string> marks;

void markRoute(const Gameplay &game,const View &view,const World &world) {
    const auto index=tape.size();
    auto mark=[&](const char *name,int before,int after) {
        for (size_t i=index-std::min(index,size_t(before));i<=index+after;++i) {
            if (i==index) marks[i]+=std::string(name)+",";
            else marks.try_emplace(i);
        }
    };
    static int previousFloor=0;
    static size_t spawned=0,opened=0;
    const auto &cell=world.cells.at(int(view.y)*world.width+int(view.x));
    const int floor=std::lround(cell.floor*world.cellSide);
    if (index && previousFloor>floor && game.health) mark("drop",2,4);
    if (devices::spawns.size()!=spawned) mark("group",1,2);
    if (devices::doors.size()!=opened) mark("door",1,2);
    if (game.exitReached) mark("exit",2,0);
    previousFloor=floor;
    spawned=devices::spawns.size();
    opened=devices::doors.size();
}

void remember(const InputFrame &input, const Gameplay &game, const View &view, const World &world) {
    if (devices::enabled) devices::observe(game,world);
    if (!captures.empty()) markRoute(game,view,world);
    if (game.exitReached) {
        const bool rd = world.objects->raisingDead;
        const int next = int(panels.size()) + 2;
        auto &ui = *world.frontend;
        ui.setLanguage(testLanguage);
        auto panel = ui.hud(game.health, game.ammo[game.weapon], rd ? 640 : 320, rd ? 480 : 200, game.notice);
        ui.drawResult(panel, next > levels, game.elapsedMinutes(), game.kills, world.objects->totalEnemies);
        panels.push_back(std::move(panel));
        if (next <= levels) {
            expectedSaves.push_back({next,rd ? 100 : game.health,game.maxHealth,game.weapon,game.ammo,
                                     game.capacity,game.owned,difficulty,5});
        } else {
            auto rows = menuRows(Page::Menu,russianUI(rd),{}, {},true,false,0,rd,true);
            finalMenu = ui.options(menuTitle(Page::Menu,russianUI(rd)),rows,0);
        }
    }
    tape.push_back({input,game.renderView(world,view),std::move(pending),game.exitReached,status(game)});
    pending.clear();
}
// Wall time stays independent of the fixed simulation clock.
std::ofstream timings;
std::ofstream graphics, cullingTimes, stages;
void recordGraphics(const char *phase) {
    if (!graphics.is_open()) return;
    auto &g = smutard::glMetrics;
    graphics << phase << ',' << loads << ',' << cursor << ',' << g.calls << ','
             << g.textureBytes << ',' << g.bufferBytes << ',' << g.copiedPixels << '\n';
    g = {};
}
Uint64 frameStart, loadStart;
Uint64 replayTime() {
    if (renderAll) frameStart = SDL_GetPerformanceCounter();
    return timeBase += SDL_GetPerformanceFrequency()*41/1000;
}

// Copy the live first-level state after the second visit. No probe feeds
// back into the device route or its checkpoint.
void crossingContacts(const Gameplay &game,const World &world,const View &view,int index,std::ostream &out) {
    auto probeWorld=world;
    probeWorld.objects=std::make_shared<ObjectSet>(*world.objects);
    auto &set=*probeWorld.objects;
    const auto &actor=game.actors.at(index);
    const auto &clip=set.clips.at(actor.clip);
    out<<cursor<<" actor "<<world.objects->items.at(index).yawDegrees<<" "<<actor.yawDegrees
       <<" "<<actor.sightHeight<<" "<<actor.moveStep*512<<" "<<actor.unitsPerPixel*512<<" "
       <<actor.patrolTicks<<" "<<clip.firstFrame<<" "<<clip.angleStep<<" "<<clip.framesPerDirection<<"\n";
    for (int i=0;i<clip.count;++i) {
        const auto &frame=set.frames.at(clip.firstFrame+i);
        out<<cursor<<" size "<<i<<" "<<frame.width<<" "<<frame.height<<"\n";
    }
    out<<cursor<<" map "<<set.traceLength<<" ";
    for (const auto &tile:world.cells) out<<int(bool(tile.sightFlags & 2));
    out<<"\n";
    auto &type=set.projectiles.at(2);
    type.clip=type.actorImpact=actor.clip;
    type.step=150.f/512;
    type.damage=3;
    type.singleStep=false;
    const bool rd=set.raisingDead;
    const int top=set.frames.at(game.enemyContactFrame(index)).height*int(std::lround(512*actor.unitsPerPixel));
    const int floor=rd ? 192 : 768;
    const int oldCell=rd ? 3849 : 3231, newCell=rd ? 3850 : 3295;
    for (int cell:{oldCell,newCell}) for(int height:{100,top-1,top,top+34,top+35}) {
        auto simulation=game;
        auto map=probeWorld;
        simulation.shots.push_back({cell%64+.5f,(cell/64*512+140)/512.f,(floor+height)/512.f,0,1,0,2});
        simulation.update(map,view,{},.055f);
        if (simulation.shotEvents.size()!=1) throw std::runtime_error("Expected one crossing probe");
        const auto id=simulation.shotEvents.front().flightId;
        auto matches=[id](const auto &event){return event.flightId==id;};
        const auto impacts=std::count_if(simulation.impacts.begin(),simulation.impacts.end(),matches);
        const auto airborne=std::count_if(simulation.shots.begin(),simulation.shots.end(),matches);
        if (!id || airborne+impacts!=1) throw std::runtime_error("Lost or duplicated crossing probe");
        out<<cursor<<" contact "<<cell<<" "<<height<<" "<<simulation.enemyHealth.at(index)
           <<" "<<impacts<<" "<<airborne<<"\n";
    }
}
// Keep the live inputs only until draw() in the same iteration of main.cpp.
const Gameplay *renderGame;
const World *renderWorld;
CampaignCoverage coverage;
void recordActors(Scene &scene, const View &view, int height, const World &world, const Gameplay &game) {
    if (loads<=last) coverage.sample(loads,world,game);
    renderWorld = &world;
    renderGame = &game;
    if (devices::enabled && loads==6) {
        static int plate40=0,plate43=0,door41=0,door45=0;
        if (!world.objects->raisingDead) {
            for(const auto &event:game.soundEvents) {
                if(event.source.role!=SoundSource::Plate) continue;
                if(!plate40 && event.source.id==40) plate40=int(cursor);
                if(!plate43 && event.source.id==43) plate43=int(cursor);
            }
            if(!door41 && world.doors.states[41].phase==DoorState::Open) door41=int(cursor);
            if(!door45 && world.doors.states[45].phase==DoorState::Open) door45=int(cursor);
        }
        if(game.exitReached) {
            if(game.keys!=7) throw std::runtime_error("Missing level 6 key");
            if(!world.objects->raisingDead) {
                std::cout<<"Smuta 6 plates "<<plate40<<" "<<plate43<<" doors "<<door41<<" "<<door45
                         <<" exit "<<world.floors.pickupCell<<" active "<<world.floors.actionActive<<std::endl;
                if(!plate40 || plate40>=door41 || door41>=plate43 || plate43>=door45 ||
                   world.floors.pickupCell!=12*world.width+39 || !world.floors.actionActive)
                    throw std::runtime_error("Missing plate, door or water exit on Smuta 6");
            }
        }
    }
    if (devices::enabled && loads==5 && !world.objects->raisingDead && game.exitReached) {
        bool defeated=false;
        for(std::size_t n=0;n<game.actors.size();++n)
            if(game.actors[n].kind==9 && game.actors[n].symbol==133 && game.enemyHealth[n]==0)
                defeated=true;
        if(!defeated) throw std::runtime_error("Missing Smuta level 5 exit guard defeat");
    }
    if (devices::enabled && loads==4 && !world.objects->raisingDead) {
        static int plate=0,opened=0,carrier=0,deathTick=0,plateTick=0,blue=0,passage=0,landing=0;
        for(const auto &event:game.soundEvents) {
            if (event.source.role==SoundSource::Plate && event.source.id==86) { ++plate; plateTick=int(cursor); }
            if (event.source.role==SoundSource::Death && event.source.id==238) { ++carrier; deathTick=int(cursor); }
        }
        if (!blue && (game.keys&2)) blue=int(cursor);
        if (!opened && world.doors.states[66].phase==DoorState::Open) opened=int(cursor);
        if (!passage && int(view.x)==37 && (int(view.y)==33 || int(view.y)==34)) passage=int(cursor);
        if (!landing && int(view.x)==39 && int(view.y)==14) landing=int(cursor);
        if (game.exitReached) {
            std::cout<<"Smuta 4 carrier "<<carrier<<" blue "<<blue<<" plate "<<plate
                     <<" open "<<opened<<" passage "<<passage<<" landing "<<landing<<std::endl;
            if (carrier!=1 || plate!=1 || !deathTick || deathTick>blue || blue>=plateTick || plateTick>=opened || opened>=passage || passage>=landing)
                throw std::runtime_error("Missing key, supply room or water crossing");
        }
    }
    if (SDL_getenv("SMUTARD_ROUTE_POSES")) {
        std::vector<Gameplay::CellPose> scratch;
        std::ofstream out(saveFile.parent_path()/"poses.txt",std::ios::app);
        for (auto &p:game.posesForView(world,view,scratch)) {
            const auto &a=game.actors.at(p.actor);
            if (a.kind!=9) continue;
            if ((world.objects->raisingDead && cursor==64 && a.symbol==62 && p.cell==3849 && p.frame==209) ||
                (!world.objects->raisingDead && cursor==60 && a.symbol==218 && p.cell==3231 && p.frame==196))
                crossingContacts(game,world,view,p.actor,out);
            out<<cursor<<" pose "<<int(a.symbol)<<" "<<p.actor<<" "<<p.cell<<" "<<p.frame<<" "
               <<std::lround(512*p.x)<<" "<<std::lround(512*p.y)<<" "<<std::lround(512*p.baseZ)<<" "
               <<game.enemyHealth.at(p.actor)<<" "<<game.enemyContactFrame(p.actor)<<" "<<game.enemyRadius(p.actor)<<"\n";
        }
        for (const auto &event:game.soundEvents)
            out<<cursor<<" sound "<<event.source.id<<" "<<event.source.role<<" "<<event.action<<" "<<event.name<<"\n";
        for (const auto &shot:game.shotEvents)
            out<<cursor<<" launch "<<shot.flightId<<" "<<shot.owner<<" "<<shot.damage<<"\n";
        for (const auto &hit:game.impacts)
            out<<cursor<<" impact "<<hit.flightId<<" "<<hit.frame<<" "<<hit.phase<<"\n";
    }
    addActors(scene, view, height, world, game);
}

struct CampaignBackend : Backend {
    std::unique_ptr<Backend> real;
    std::string lastNotice;
#ifdef SMUTARD_PROFILE_GL
    const bool compare = SDL_getenv("SMUTARD_VERIFY_CULLING") != nullptr;
    std::vector<unsigned char> indexed, full;
    const bool wallsOnly = expectedRenderer == "software" && [] {
        const char *mode = SDL_getenv("SMUTARD_TIME_CULLING");
        if (!mode) mode = SDL_getenv("SMUTARD_VERIFY_CULLING");
        return mode && SDL_strcmp(mode, "walls") == 0;
    }();
    void referencePass(bool reference) const {
        smutard::forceFullTraversal = reference && !wallsOnly;
        smutard::immediateWalls = reference;
    }
#endif
    CampaignBackend(SDL_Window *w, std::unique_ptr<Backend> backend) : real(std::move(backend)) {
        if (real->height()!=frameHeight) throw std::runtime_error("Unexpected viewport height");
        const bool softwareMode=expectedRenderer=="software";
        if (bool(SDL_GL_GetCurrentContext())==softwareMode)
            throw std::runtime_error("Unexpected GL context state");
        if (!softwareMode) {
            int mask=0;
            if (SDL_GL_GetCurrentWindow()!=w || SDL_GL_GetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,&mask) ||
                bool(mask&SDL_GL_CONTEXT_PROFILE_ES)!=(expectedRenderer=="gles2"))
                throw std::runtime_error("Wrong hardware profile");
        }
        ++loads;
        if (timings.is_open()) {
            timings << "load," << loads << ',' << cursor << ','
                    << SDL_GetPerformanceCounter()-loadStart << ",0\n" << std::flush;
            recordGraphics("load");
        }
        if (devices::enabled && loads==1) devices::open(w);
        if (loads > levels) return;
        auto saved = readCheckpoint(saveFile,levels);
        if (!saved || saved->level != loads || saved->difficulty != difficulty)
            throw std::runtime_error("Checkpoint missing or wrong level");
        if (loads > 1) {
            const auto &prior = expectedSaves.at(loads-2);
            if (saved->health != prior.health || saved->maxHealth != prior.maxHealth ||
                saved->lives != prior.lives || saved->weapon != prior.weapon || saved->ammo != prior.ammo ||
                saved->capacity != prior.capacity || saved->owned != prior.owned)
                throw std::runtime_error("Inventory changed during level transition");
            if (loads == last+1) quit = true;
        }
    }
    int height() const override { return frameHeight; }
    void present(const Scene &scene,const View &camera,const std::string &image,bool frozen) {
        const auto start = renderAll ? SDL_GetPerformanceCounter() : 0;
#ifdef SMUTARD_PROFILE_GL
        if (stages.is_open()) smutard::frameStages.begin(start);
        if (cullingTimes.is_open()) {
            // Alternate order to distribute texture updates and swap waits.
            const bool firstFull = cursor % 2;
            referencePass(firstFull);
            real->draw(scene,camera,{});
            const auto middle = SDL_GetPerformanceCounter();
            referencePass(!firstFull);
            real->draw(scene,camera,{});
            const auto end = SDL_GetPerformanceCounter();
            referencePass(false);
            if (!frozen && !menu && !confirm)
                cullingTimes << loads << ',' << cursor << ',' << (firstFull ? middle-start : end-middle)
                             << ',' << (firstFull ? end-middle : middle-start) << '\n';
        } else if (compare) {
            real->captureRGB = &indexed;
            real->draw(scene,camera,image);
            real->captureRGB = &full;
            referencePass(true);
            real->draw(scene,camera,{});
            referencePass(false);
            real->captureRGB = nullptr;
            if (indexed.empty() || indexed != full)
                throw std::runtime_error("Culling changed the frame");
        } else
#endif
            real->draw(scene,camera,image);
        if (timings.is_open()) {
            const auto stop = SDL_GetPerformanceCounter();
            const char *phase = frozen ? "flash" : menu ? "menu" : confirm ? "result" : "play";
            timings << phase
                    << ',' << loads << ',' << cursor << ',' << start-frameStart << ',' << stop-start << '\n';
#ifdef SMUTARD_PROFILE_GL
            if (stages.is_open()) {
                auto &frame = smutard::frameStages;
                frame.finish(stop);
                stages << phase << ',' << loads << ',' << cursor;
                for (auto ticks : frame.elapsed) stages << ',' << ticks;
                stages << ',' << frame.planePixels << ',' << frame.wallPixels;
#ifdef SMUTARD_COUNT_WRITES
                stages << ',' << frame.planeRejected << ',' << frame.wallRejected
                       << ',' << frame.writes << ',' << frame.overwrites;
#endif
                stages << '\n';
            }
#endif
            recordGraphics(phase);
        }
    }
    void draw(const Scene &scene,const View &camera,const std::string &) override {
        if (!scene.overlay) throw std::runtime_error("Missing HUD or menu");
        if (menu) {
            if (scene.sight || cursor != tape.size() || scene.overlay->pixels != finalMenu.pixels) throw std::runtime_error("Missing final menu");
            quit = true;
        } else {
            const auto &step = tape.at(cursor);
            if (testLanguage!="auto" && !step.exit) {
                const auto &ui=*renderWorld->frontend;
                const bool rd=renderWorld->objects->raisingDead;
                if (ui.translated!=(rd==russianUI(rd))) throw std::runtime_error("Wrong language after load");
                const auto &game=*renderGame;
                if (game.notice!=lastNotice) {
                    lastNotice=game.notice;
                    auto expected=ui.hud(game.health,game.ammo[game.weapon],640,480,game.lives?game.notice:"");
                    if (expected.pixels!=scene.overlay->pixels)
                        throw std::runtime_error("Wrong localized gameplay notice");
                    ++noticeChecks;
                }
            }
            const auto &v = step.camera;
            if (status(*renderGame)!=step.state) {
                std::cerr<<"observed";
                for (auto v:status(*renderGame)) std::cerr<<" "<<v;
                std::cerr<<" expected";
                for (auto v:step.state) std::cerr<<" "<<v;
                std::cerr<<"\n";
                throw std::runtime_error("Gameplay state mismatch at input "+std::to_string(cursor));
            }
            if (v.pitchHalfDegrees!=camera.pitchHalfDegrees || v.x != camera.x || v.y != camera.y || v.z != camera.z ||
                v.yaw != camera.yaw || v.horizon != camera.horizon)
                throw std::runtime_error("Camera mismatch at input " + std::to_string(cursor));
            if (step.exit && scene.damageFlash && scene.sight) {
                // A frozen presentation frame has no corresponding input.
                present(scene,camera,{},true);
                return;
            }
            if (step.exit == bool(scene.sight))
                throw std::runtime_error("Unexpected game screen at input " + std::to_string(cursor));
            if (step.exit) {
                if (scene.overlay->pixels != panels.at(results).pixels)
                    throw std::runtime_error("Wrong level results");
                ++results;
                confirm = true;
            }
            ++cursor;
            slotIndex = 0;
        }
        // Exercise the real renderer periodically, on every exit and on return to menu.
        if (renderAll || loads == 1 || menu || confirm || cursor % 500 == 0 || marks.count(cursor-1)) {
            std::string image;
            if (!captures.empty() && marks.count(cursor-1)) {
                image=(captures/(std::to_string(cursor-1)+".png")).string();
                std::ofstream(captures/"frames.txt",std::ios::app)
                    <<cursor-1<<" "<<camera.x<<" "<<camera.y<<" "<<camera.z<<" "<<camera.yaw<<" "
                    <<camera.horizon<<" "<<scene.damageFlash<<" "<<marks.at(cursor-1)<<"\n";
            }
            present(scene,camera,image,false);
            if (!image.empty() && SDL_getenv("SMUTARD_ROUTE_LAYERS")) {
                // Preserve doors, HUD, flash, camera and the actual moving floor.
                // Rebuild only the sprite list, without changing the live simulation.
                const auto base = (captures/std::to_string(cursor-1)).string();
                Scene probe = scene;
                probe.billboards.clear();
                probe.hasBlends = false;
                for (size_t i = probe.spriteStart; i < probe.materials.size(); ++i)
                    probe.materials[i].triangles.clear();
                real->draw(probe,camera,base+"-world.png");
                std::ofstream depths(captures/"sprites.txt",std::ios::app);
                for (const auto &sprite : scene.billboards) {
                    const auto rect = sprite.raster(scene.lighting->indexed);
                    depths<<cursor-1<<" "<<sprite.material-scene.spriteStart<<" "<<sprite.depth<<" "
                          <<rect.x<<" "<<rect.y<<" "<<rect.w<<" "<<rect.h<<"\n";
                }
                Gameplay actors = *renderGame;
                actors.shots.clear();
                actors.impacts.clear();
                addActors(probe,camera,frameHeight,*renderWorld,actors);
                probe.sortBillboards();
                real->draw(probe,camera,base+"-actors.png");
            }
            ++rendered;
        }
    }
};
std::unique_ptr<Backend> campaignBackend(SDL_Window *w,int,int) {
    return std::make_unique<CampaignBackend>(w,software(w,640,frameHeight));
}
std::unique_ptr<Backend> campaignGL(SDL_Window *w,const Scene &scene,bool es) {
    auto backend=opengl(w,scene,es);
    SDL_GL_SetSwapInterval(0);
    return std::make_unique<CampaignBackend>(w,std::move(backend));
}
int nextEvent(SDL_Event *event) {
    *event = {};
    if (quit) { if (devices::enabled) devices::close(); event->type = SDL_QUIT; return 1; }
    if (confirm) {
        if (renderAll) loadStart = SDL_GetPerformanceCounter();
        confirm = false;
        menu = cursor == tape.size() && last == levels;
        event->type = SDL_KEYDOWN;
        event->key.keysym.sym = SDLK_RETURN;
        event->key.keysym.scancode = SDL_SCANCODE_RETURN;
        return 1;
    }
    if (menu) return 0;
    if (devices::enabled) return devices::poll(event,cursor);
    const auto &slots = tape.at(cursor).slots;
    if (slotIndex == slots.size()) return 0;
    event->type = SDL_KEYDOWN;
    event->key.keysym.scancode = SDL_Scancode(SDL_SCANCODE_1 + slots[slotIndex++] - 1);
    event->key.keysym.sym = SDL_GetKeyFromScancode(event->key.keysym.scancode);
    return 1;
}
} // namespace

namespace smutard {
struct ReplayInput : Input {
    using Input::Input;
    InputFrame sample(float elapsed,int height,bool allow) {
        if (elapsed != dt || height != frameHeight) throw std::runtime_error("Unexpected playback time or height");
        if (devices::enabled) {
            auto a=Input::sample(elapsed,height,allow),b=tape.at(cursor).input;
            if (a.yawDelta!=b.yawDelta || a.forward!=b.forward || a.right!=b.right || a.fire!=b.fire ||
                a.horizon!=b.horizon || a.yawRate!=b.yawRate || a.run!=b.run || a.use!=b.use ||
                a.keyboardMovement!=b.keyboardMovement || a.aimHalfDegrees!=b.aimHalfDegrees) {
                std::cerr<<cursor<<" observed "<<a.forward<<" "<<a.right<<" "<<a.yawDelta<<" "<<a.horizon<<" expected "<<b.forward<<" "<<b.right<<" "<<b.yawDelta<<" "<<b.horizon<<"\n";
                throw std::runtime_error("Input mismatch");
            }
            return a;
        }
        return tape.at(cursor).input;
    }
};
}
#define SDL_ShowWindow(w) ((void)0)
#define main campaignAppEntry
#define SDL_GetPerformanceCounter replayTime
#define SDL_PollEvent nextEvent
#define SDL_Delay(ms) ((void)0)
#define Input ReplayInput
#define opengl campaignGL
#define software campaignBackend
#define addActors recordActors
#include "../../src/main.cpp"
#undef addActors
#undef SDL_ShowWindow
#undef opengl
#undef software
#undef Input
#undef SDL_Delay
#undef SDL_PollEvent
#undef SDL_GetPerformanceCounter
#undef main

int main(int argc,char **argv) {
    if (argc>10 && std::string(argv[argc-2])=="--language") {
        testLanguage=argv[argc-1];
        if (testLanguage!="ru" && testLanguage!="en" && testLanguage!="auto") return 2;
        argc-=2;
    }
    const bool planOnly = argc > 8 && std::string(argv[argc-1]) == "--plan-only";
    if (planOnly) --argc;
    const bool profile=argc>8 && std::string(argv[argc-1])=="--profile";
    if (profile) --argc;
    renderAll = argc == 9 && std::string(argv[8]) == "--all-frames";
    const bool devicesMode=(argc==9 || argc==10) && (std::string(argv[8])=="--keyboard" || std::string(argv[8])=="--twin");
    if ((planOnly && !devicesMode) || (argc != 8 && !renderAll && !devicesMode)) {
        std::cerr << "usage: check-campaign smuta-dir rd-dir smuta|rd routes-dir|renderer last-level difficulty campaign-qa [--all-frames|--keyboard|--twin] [device-routes-dir] [--profile|--plan-only] [--language auto|ru|en]\n";
        return 2;
    }
    if (!devicesMode) SDL_setenv("SDL_VIDEODRIVER","dummy",1);
    SDL_setenv("SDL_AUDIODRIVER","dummy",1);
    try {
        difficulty = std::stoi(argv[6]);
        levels = std::string(argv[3]) == "smuta" ? 10 : 11;
        last = std::stoi(argv[5]);
        recordSlot = [](int slot) { pending.push_back(slot); };
        recordFrame = remember;
        frameMode = true;
        if (devicesMode) {
            if (last<1 || last>levels || difficulty!=1 || (last>1 && argc!=10)) throw std::runtime_error("Device routes require difficulty 1 and a route directory after map 1");
            const bool rd=std::string(argv[3])=="rd";
            if (SDL_getenv("SMUTARD_ROUTE_CAPTURES")) {
                captures=std::filesystem::path(argv[7])/"captures";
                if (!std::filesystem::create_directory(captures))
                    throw std::runtime_error("Need a fresh capture directory");
            }
            devices::plan(argv[rd?2:1],rd,std::string(argv[8])=="--twin",last,argc==10?argv[9]:nullptr);
            if (planOnly) {
                std::cout << "Planned SDL input through level " << last << " without replay\n";
                return 0;
            }
        } else if (routeEntry(7,argv)) return 1;
        Options o;
        o.data = std::filesystem::absolute(argv[7]);
        o.game = argv[3];
        if (o.data.filename() != "campaign-qa") throw std::runtime_error("Use an isolated campaign-qa root");
        saveFile = o.data / "user-data" / o.game / "checkpoint.txt";
        o.difficulty = difficulty;
        if (devicesMode) {
            o.renderer=argv[4];
            if (o.renderer!="software" && o.renderer!="opengl" && o.renderer!="gles2")
                throw std::runtime_error("Expected a renderer name instead of a routes directory in device mode");
            smutard::Preferences prefs;
            prefs.resolution=1;
            prefs.language=testLanguage;
            expectedRenderer=prefs.renderer=o.renderer;
            std::filesystem::create_directories(saveFile.parent_path());
            prefs.save(o.data / "user-data" / "settings.ini");
        }
        o.direct = o.choseRenderer = true;
        if (!profile && !renderAll) coverage.start(o.data);
        if (profile) {
            renderAll=true;
            timings.open(o.data/"timings.csv");
            if (!timings) throw std::runtime_error("Cannot write timings.csv");
            timings << "frequency," << SDL_GetPerformanceFrequency() << ",0,0,0\n";
#ifdef SMUTARD_PROFILE_GL
            if (SDL_getenv("SMUTARD_FRAME_STAGES")) {
                if (SDL_getenv("SMUTARD_TIME_CULLING") || SDL_getenv("SMUTARD_VERIFY_CULLING") || !captures.empty())
                    throw std::runtime_error("Profile stages without captures and dual passes");
                stages.open(o.data/"stages.csv");
                if (!stages) throw std::runtime_error("Cannot write stages.csv");
                stages << "phase,level,cursor,clear,geometry,planes,walls,triangles,submit,sprites,overlay,"
                          "present,sync,planePixels,wallPixels";
#ifdef SMUTARD_COUNT_WRITES
                stages << ",planeRejected,wallRejected,writes,overwrites";
#endif
                stages << '\n';
            }
            if (SDL_getenv("SMUTARD_TIME_CULLING")) {
                if (SDL_getenv("SMUTARD_VERIFY_CULLING") || !captures.empty())
                    throw std::runtime_error("Time culling separately from pixel checks");
                cullingTimes.open(o.data/"culling.csv");
                if (!cullingTimes) throw std::runtime_error("Cannot write culling.csv");
                cullingTimes << "level,cursor,fullTicks,indexedTicks\n";
            }
            if (o.renderer != "software") {
                graphics.open(o.data/"graphics.csv");
                if (!graphics) throw std::runtime_error("Cannot write graphics.csv");
                graphics << "phase,level,cursor,calls,textures,buffers,copiedPixels\n";
            }
#endif
            loadStart=SDL_GetPerformanceCounter();
        }
        if (int(panels.size()) != last) throw std::runtime_error("Wrong number of exits");
        if (run(o) || !quit || results != last || loads != last+1 || cursor != tape.size() ||
            (renderAll && rendered != int(cursor)+int(last == levels)))
            throw std::runtime_error("Incomplete playback");
#ifdef SMUTARD_PROFILE_GL
        if (smutard::totalFaces)
            std::cout << "Selected static faces " << smutard::selectedFaces << "/" << smutard::totalFaces << "\n";
#endif
        if (testLanguage!="auto")
            std::cout << "verified " << testLanguage << " " << expectedRenderer << " loads " << loads
                      << " notice changes " << noticeChecks << "\n";
        std::cout << o.game << " difficulty " << o.difficulty << " replayed " << cursor
                  << " inputs, " << results << " results, " << rendered << " rendered frames"
                  << (last == levels ? " and final menu" : " and next checkpoint") << "\n";
    } catch (const std::exception &error) {
        std::cerr << "Replay at " << cursor << " level " << loads << ": " << error.what() << '\n';
        return 1;
    }
}
