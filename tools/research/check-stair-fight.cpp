// Compare stair fights and door occlusion in both games, starting at real spawns.
#include "gameplay.hpp"
#include "input.hpp"
#include "scene.hpp"
#include <iostream>
#include <stdexcept>
using namespace smutard;

static void encounter(const char *dir, int api, int level, int height, int stop=0) {
    const bool rd=level!=2;
    const int duration=rd?(level==6?124:196):260;
    auto world = World::load(dir,rd,level,1);
    auto camera = spawnView(world);
    auto scene = makeScene(world);
    if(rd) scene.scale=26.f/32;
    Gameplay game(world);
    const int width = height*4/3;
    SDL_GL_ResetAttributes();
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,api==2?0:1);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,api==2?SDL_GL_CONTEXT_PROFILE_ES:0);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,24);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE,8);
    using Window = std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)>;
    Window cpu(SDL_CreateWindow("CPU",0,0,width,height,SDL_WINDOW_HIDDEN),SDL_DestroyWindow);
    Window hw(SDL_CreateWindow("GL",0,0,width,height,SDL_WINDOW_HIDDEN|SDL_WINDOW_OPENGL),SDL_DestroyWindow);
    if (!cpu || !hw) throw std::runtime_error(SDL_GetError());
    auto sw = software(cpu.get(),width,height);
    auto gl = opengl(hw.get(),scene,api==2);
    SDL_GL_SetSwapInterval(0);
    std::vector<unsigned char> expected, actual;
    sw->captureRGB=&expected;
    gl->captureRGB=&actual;
    int peak=0, enemyPixels=0, effectPixels=0, mismatches=0, shots=0, impacts=0, flashes=0, frames=0;
    for (int k=0;k<duration;++k) {
        InputFrame input{};
        input.keyboardMovement=true;
        input.run=true;
        input.forward=rd || k<stop;
        if(!rd && k==169) input.yawDelta=-1.35f;
        if(!rd && k>=169) input.horizon=-height/3;
        if(!rd && k>=172 && k<182) input.forward=-1;
        game.playFrame(world,camera,input,1.f/60,height,false);
        for (auto &shot:game.shotEvents)
            if (!shot.hostile || (rd ? level!=6 || k!=98 || shot.owner!=104 : k!=168 || shot.type!=2))
                throw std::runtime_error("Unexpected attack");
        shots+=int(game.shotEvents.size());
        if (!rd && !game.impacts.empty()) {
            const auto &p=world.objects->projectiles[2];
            if ((!impacts && k!=171) || game.impacts.front().clip!=(stop==44?p.actorImpact:p.wallImpact))
                throw std::runtime_error("Wrong impact");
        }
        game.shotEvents.clear();
        if (!rd && (k<15 || (k>=75 && game.impacts.empty() && !game.damageFlash() && game.shots.empty()))) continue;
        auto view=game.renderView(world,camera);
        beginSprites(scene);
        addDoors(scene,world);
        addActors(scene,view,height,world,game);
        scene.sortBillboards();
        scene.damageFlash=game.damageFlash();
        sw->draw(scene,view,"");
        gl->draw(scene,view,"");
        ++frames;
        impacts+=!game.impacts.empty();
        flashes+=scene.damageFlash;
        if(expected.size()!=width*height*3 || expected.size()!=actual.size())
            throw std::runtime_error("Missing scene");
        // Compare any differing pixel against the same scene without
        // actors and effects. A depth tie at an unrelated corner must
        // never hide a change to the visible enemy, shot or impact.
        if (expected!=actual) {
            auto cpuScene=expected, glScene=actual;
            beginSprites(scene);
            addDoors(scene,world);
            sw->draw(scene,view,"");
            gl->draw(scene,view,"");
            int diff=0;
            for (size_t i=0;i<actual.size();i+=3) {
                if (std::equal(cpuScene.begin()+i,cpuScene.begin()+i+3,glScene.begin()+i)) continue;
                if (!std::equal(cpuScene.begin()+i,cpuScene.begin()+i+3,expected.begin()+i) ||
                    !std::equal(glScene.begin()+i,glScene.begin()+i+3,actual.begin()+i))
                    throw std::runtime_error("Actor or impact pixel differs at "+std::to_string(k));
                ++diff;
            }
            peak=std::max(peak,diff);
            ++mismatches;
            beginSprites(scene);
            addDoors(scene,world);
            addActors(scene,view,height,world,game);
            scene.sortBillboards();
            expected.swap(cpuScene);
        }
        auto visiblePixels=[&](int frame) {
            auto full=expected;
            auto id=scene.spriteStart+frame;
            auto &list=scene.billboards;
            list.erase(std::remove_if(list.begin(),list.end(),[&](const auto &b) {
                return b.material==id;
            }),list.end());
            // With an empty list the renderer can fall back to triangles.
            scene.materials.at(id).triangles.clear();
            sw->draw(scene,view,"");
            int count=0;
            for (size_t i=0;i<full.size();i+=3)
                count+=!std::equal(full.begin()+i,full.begin()+i+3,expected.begin()+i);
            return count;
        };
        if(!rd && k==48) enemyPixels=visiblePixels(game.spriteFrame.at(34));
        if(!rd && k==200) effectPixels=visiblePixels(game.impacts.at(0).frame);
        if((level==6 && (k==50 || k==55)) || (level==9 && k==165) || (level==10 && k==95)) {
            int actor=level==6?104:level==9?256:119;
            std::vector<Gameplay::CellPose> scratch;
            const auto &poses=game.posesForView(world,view,scratch);
            auto it=std::find_if(poses.begin(),poses.end(),[&](auto &p){return p.actor==actor;});
            if(it==poses.end() || std::count_if(poses.begin(),poses.end(),
                [&](auto &p){return p.frame==it->frame;})!=1)
                throw std::runtime_error("Missing or ambiguous enemy pose");
            enemyPixels=visiblePixels(it->frame);
            if((enemyPixels>0)!=(k!=50)) throw std::runtime_error("Unexpected visibility");
        }
        if(level==6 && ((k==35 && world.doors.states[60].frame!=0) ||
                        (k==50 && world.doors.states[60].frame!=4) ||
                        (k==55 && world.doors.states[60].frame!=5)))
            throw std::runtime_error("Door timing mismatch");
        if((level==9 && ((k==140 && camera.z>3.3) || (k==180 && camera.z<4.5))) ||
           (level==10 && k==181 && (camera.z>2.1 || world.doors.states[45].frame!=13)))
            throw std::runtime_error("Stair route mismatch");
    }
    std::cout<<"profile "<<api<<" height "<<height<<" level "<<level<<" stop "<<stop<<" HP "<<game.health
             <<" shots "<<shots<<" impacts "<<impacts<<" flashes "<<flashes<<" frames "<<frames
             <<" static differences "<<mismatches<<" peak "<<peak
             <<" enemy pixels "<<enemyPixels<<" impact pixels "<<effectPixels<<std::endl;
    if(rd) {
        bool hit=level==6;
        if(frames!=duration || !enemyPixels || peak>(level==9 && height==720?6:4) || game.health!=(hit?94:100) ||
           shots!=int(hit) || impacts!=(hit?26:0) || flashes!=(hit?4:0))
            throw std::runtime_error("RD encounter mismatch");
        return;
    }
    if (frames!=(stop==44?126:152) || peak>(height==240?3:1) ||
        game.health!=(stop==44?80:100) || shots!=1 || impacts!=(stop==44?63:89) ||
        flashes!=(stop==44?3:0) || !enemyPixels || !effectPixels)
        throw std::runtime_error("Stair encounter mismatch");
}

int main(int argc,char **argv) try {
    if(argc!=3)return 2;
    SDL_SetMainReady();
    if(SDL_Init(SDL_INIT_VIDEO)<0) throw std::runtime_error(SDL_GetError());
    for(int api:{1,2}) for(int stop:{44,50}) for(int height:{240,720})
        encounter(argv[1],api,2,height,stop);
    for(int api:{1,2}) for(int level:{6,9,10}) for(int height:{480,720})
        encounter(argv[2],api,level,height);
    SDL_Quit();
} catch(const std::exception &error) {
    std::cerr << error.what() << '\n';
    SDL_Quit();
    return 1;
}
