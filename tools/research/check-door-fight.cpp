#include "scene.hpp"
#include "gameplay.hpp"
#include "input.hpp"
#include <iostream>
#include <filesystem>
#include <fstream>
using namespace smutard;
namespace fs = std::filesystem;
static void dodge(World &w, View view, bool rd, int who) {
    // At the center of the Smuta doorway even running takes longer than the flight.
    if (!rd) view.y -= 0.35f;
    const int launch=rd ? 57 : 42, travel=rd ? 7 : 3;
    Gameplay game(w);
    for (int tick=0;tick<=launch;++tick) {
        game.playFrame(w,view,{},.055f,240,false);
        if (game.shotEvents.size()!=size_t(tick==launch))
            throw std::runtime_error("Unexpected launch tick");
    }
    if (game.shots.size()!=1 || game.shots.front().owner!=who || game.health!=100)
        throw std::runtime_error("Missing incoming shot");
    const auto doors=w.doors;
    const auto floors=w.floors;
    int hits=0, misses=0;
    for (int direction:{-1,1}) for (bool run:{false,true}) for (int delay=0;delay<=travel;++delay) {
        const bool evade=direction==1 && delay<=int(rd)+int(run);
        std::vector<long> atContact, afterContact;
        for (bool continuous:{false,true}) for (int fps:{0,10,15,20,24,30,50,60,75,90,120,144}) {
            w.doors=doors;
            w.floors=floors;
            auto camera=view;
            auto replay=game;
            InputFrame input;
            int launches=0;
            bool hitInLastFrame=false;
            auto advance=[&](int ticks) {
                const int duration=55*ticks;
                const int rate=fps ? fps : 1000;
                for (int time=0;time<duration*rate;) {
                    int step=std::min(fps ? 1000 : 55000,duration*rate-time);
                    const int hp=replay.health;
                    replay.playFrame(w,camera,input,float(step)/(rate*1000),240,false);
                    hitInLastFrame=replay.health<hp;
                    launches+=int(replay.shotEvents.size());
                    if (replay.shieldedDamage) throw std::runtime_error("Wall absorbed damage");
                    time+=step;
                }
            };
            advance(delay);
            input.right=float(direction);
            input.run=run;
            advance(travel-delay+int(continuous));
            auto state=[&] {
                std::vector<long> row{std::lround(camera.x*512),std::lround(camera.y*512),
                    replay.health,long(replay.shots.size()),long(replay.impacts.size())};
                for (const auto &p:replay.shots)
                    row.insert(row.end(),{long(p.flightId),std::lround(p.x*512),std::lround(p.y*512),p.phase});
                for (const auto &h:replay.impacts)
                    row.insert(row.end(),{long(h.flightId),std::lround(h.x*512),std::lround(h.y*512),h.frame});
                return row;
            };
            auto result=state();
            const bool valid=replay.health==(evade ? 100 : rd ? 97 : 87) && replay.damageFlash()==(continuous ? hitInLastFrame : !evade) &&
                replay.shots.size()==size_t(evade) && replay.impacts.size()==size_t(!evade);
            if (!fps && !continuous) atContact=result;
            const bool contactMatches=continuous || result==atContact;
            if (!continuous) advance(1);
            const auto next=state();
            if (!fps && !continuous) afterContact=next;
            if (!valid || launches || replay.damageFlash()!=hitInLastFrame || !contactMatches || next!=afterContact) {
                std::cerr<<rd<<" side "<<direction<<" run "<<run<<" delay "<<delay<<" fps "<<fps<<" continuous "<<continuous<<"\n";
                for (auto v:result) std::cerr<<v<<" ";
                std::cerr<<"\n";
                for (auto v:next) std::cerr<<v<<" ";
                throw std::runtime_error("Inconsistent dodge");
            }
            if (evade) ++misses; else ++hits;
        }
    }
    // A single frame can contain contact and the entire flash lifetime.
    w.doors=doors;
    w.floors=floors;
    game.playFrame(w,view,{},.055f*(travel+1),240,false);
    if (!game.damageFlash() || game.health!=(rd ? 97 : 87))
        throw std::runtime_error("Missed flash in slow frame");
    game.playFrame(w,view,{},.001f,240,false);
    if (game.damageFlash()) throw std::runtime_error("Flash repeated after slow frame");
    std::cout<<"dodge "<<rd<<" hits "<<hits<<" misses "<<misses<<"\n";
}

static void fight(const char *dir, bool rd, int api, int side) {
    auto w = World::load(dir,rd,rd ? 6 : 2,1);
    Gameplay g(w);
    const int symbol = rd ? 62 : 75;
    const auto found = std::find_if(w.doors.panels.begin(),w.doors.panels.end(),[&](const Door &d){
        return d.symbol==symbol && d.y==(rd ? 43 : 55);
    });
    if (found==w.doors.panels.end()) throw std::runtime_error("Door missing");
    const auto door = *found;
    const int dx=door.vertical ? 1 : 0, dy=1-dx;
    const int x=door.x-dx, y=door.y-dy;
    View view{x+.5f,y+.5f,w.cells[y*w.width+x].floor+w.eyeHeight,std::atan2(float(dy),float(dx))};
    const auto enemy=std::find_if(g.actors.begin(),g.actors.end(),[&](const auto &a){
        return a.kind==9 && a.symbol==(rd ? 75 : 227);
    });
    if (enemy==g.actors.end()) throw std::runtime_error("Enemy missing");
    const int who=int(enemy-g.actors.begin());
    if (!api && !side) {
        const auto doors=w.doors;
        const auto floors=w.floors;
        dodge(w,view,rd,who);
        w.doors=doors;
        w.floors=floors;
    }
    auto &actor=g.actors.at(who);
    auto &state=w.doors.states[symbol];
    const auto initialDoors=w.doors;
    const auto initialFloors=w.floors;
    const View initialView=view;
    const auto snapshot=[&](const Gameplay &game){
        const auto &a=game.actors[who];
        std::vector<long> row{long(state.phase),state.frame,game.health,std::lround(a.x*512),std::lround(a.y*512),
                              a.yawDegrees,game.spriteFrame[who],long(game.shots.size()),long(game.impacts.size())};
        for (auto &p:game.shots)
            row.insert(row.end(),{std::lround(p.x*512),std::lround(p.y*512),std::lround(p.z*512),p.phase});
        for (auto &h:game.impacts) row.push_back(h.frame);
        return row;
    };
    g.playFrame(w,view,{},0.f,240,false); // Select the initial viewing angle.
    std::vector<std::vector<long>> history{snapshot(g)};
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
    auto out=fs::path("research/evidence/doors/fight")/(rd ? "rd" : "smuta")/std::to_string(api);
    if (side) out/=std::to_string(side);
    fs::create_directories(out);
    std::ofstream log(out/"ticks.txt");
    int opened=-1, fired=-1;
    for (int tick=0;tick<75;++tick) {
        auto check=w.doors;
        check.useByEnemy(actor.x,actor.y,actor.yawDegrees,0);
        InputFrame input;
        const int start=rd ? 34 : 14;
        if (tick>=start && tick<start+4) input.right=float(side);
        g.playFrame(w,view,input,.055f,240,false);
        history.push_back(snapshot(g));
        if (opened<0 && state.phase!=DoorState::Closed) {
            if (check.states[symbol].phase!=DoorState::Opening)
                throw std::runtime_error("Shooter out of door range");
            opened=tick;
        }
        for (const auto &p:g.shotEvents) {
            if (p.owner!=who || fired>=0) throw std::runtime_error("Unexpected shooter");
            fired=tick;
        }
        log << tick << " " << state.frame << " " << g.health << " " << opened << " " << fired
            << " " << actor.x << " " << actor.y << " " << g.shots.size() << " " << g.impacts.size() << " " << view.x << " " << view.y << "\n";
        const auto prefix=(out/std::to_string(tick)).string();
        auto draw=[&](const char *name){
            beginSprites(scene);
            addDoors(scene,w);
            addActors(scene,view,height,w,g);
            scene.sortBillboards();
            renderer->draw(scene,view,prefix+name+".png");
        };
        draw("-all");
        auto poses=g.cellPoses;
        g.cellPoses.erase(std::remove_if(g.cellPoses.begin(),g.cellPoses.end(),
                          [&](const auto &p){return p.actor==who;}),g.cellPoses.end());
        draw("-hidden");
        g.cellPoses.swap(poses);
        if (fired>=0) {
            auto shots=g.shots;
            auto impacts=g.impacts;
            g.shots.clear();
            g.impacts.clear();
            draw("-noeffect");
            g.shots.swap(shots);
            g.impacts.swap(impacts);
        }
        if (g.health<100) {
            if (opened<0 || fired<=opened || tick<=fired || g.impacts.size()!=1 ||
                g.impacts.front().flightId!=1 || !g.shots.empty())
                throw std::runtime_error("Unexpected first contact");
            std::cout<<rd<<" "<<api<<" "<<side<<" "<<opened<<" "<<fired<<" "<<tick<<" "<<g.health<<"\n";
            if (api!=0 || side) return;
            for (int fps:{10,15,20,24,30,50,60,75,90,120,144}) {
                w.doors=initialDoors;
                w.floors=initialFloors;
                auto camera=initialView;
                Gameplay replay(w);
                int launches=0;
                for (int frame=1;;++frame) {
                    const int steps=std::min(tick+1,frame*1000/(fps*55));
                    const double left=(tick+1)*.055-double(frame-1)/fps;
                    replay.playFrame(w,camera,{},float(std::min(left,1./fps)),height,false);
                    launches+=int(replay.shotEvents.size());
                    if (snapshot(replay)!=history.at(steps) || launches!=int(steps>fired)) {
                        std::cerr<<rd<<" fps "<<fps<<" frame "<<frame<<" steps "<<steps<<" clock "<<w.floors.playerClock<<"\n";
                        for(auto value:snapshot(replay)) std::cerr<<value<<" ";
                        std::cerr<<"\n";
                        for(auto value:history.at(steps)) std::cerr<<value<<" ";
                        std::cerr<<"\n";
                        throw std::runtime_error("Frame rate changed encounter");
                    }
                    if (steps==tick+1) break;
                }
            }
            return;
        }
    }
    throw std::runtime_error("No hit");
}

int main(int argc,char **argv) {
    if (argc!=3) return 2;
    if (SDL_Init(SDL_INIT_VIDEO)!=0) throw std::runtime_error(SDL_GetError());
    for (int rd=0;rd<2;++rd)
        for (int api=0;api<3;++api)
            for (int side:{0,-1,1}) fight(argv[rd+1],rd,api,side);
    SDL_Quit();
}
