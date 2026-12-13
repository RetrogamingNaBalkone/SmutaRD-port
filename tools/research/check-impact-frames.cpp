#include "../../src/gameplay.hpp"
#include "../../src/input.hpp"
#include "../../src/render.hpp"
#include "../../src/scene.hpp"
#include <iostream>
#include <iomanip>
#include <stdexcept>

using namespace smutard;

static void printSprite(const ObjectSet &objects,int index,char kind,int first) {
    const auto &image = objects.frames.at(index);
    uint32_t fingerprint = 2166136261u;
    for (int value : {image.width,image.height}) fingerprint = (fingerprint ^ value) * 16777619u;
    for (auto color : image.pixels) fingerprint = (fingerprint ^ color) * 16777619u;
    std::cout << ' ' << kind << index-first << '.' << std::hex << std::setfill('0') << std::setw(8)
              << fingerprint << std::dec;
}

static void trace(const char *path, bool rd, int type, int contact, bool actor) {
    const int level = rd ? 1 : type==9 ? 4 : type==8 ? 10 : 1;
    auto world = World::load(path,rd,level,1);
    const auto &objects = *world.objects;
    const auto &projectile = objects.projectiles[type];
    const int flight = objects.clips.at(projectile.clip).firstFrame;
    const int clip = actor ? projectile.actorImpact : projectile.wallImpact;
    const int hit = objects.clips.at(clip).firstFrame;
    world.objects->items.clear();
    auto &cell = world.cells.at(2 * world.width + 2);
    cell = {};
    world.doors = {};
    Gameplay game(world);
    // Fix the angle at zero, as in the PE trace. The contact is staged
    // without advancing the projectile out of the selected cell.
    View camera{2.5f,2.5f,world.eyeHeight,0,0};
    world.cells.at(2 * world.width + 3) = {};
    game.shots.push_back({2.5f,2.5f,.5f,0,0,0,type});
    std::cout << (rd ? "rd" : "smuta") << " " << type << " " << contact << " " << actor;
    printSprite(objects,game.shots.front().frame(objects,camera),'F',flight);
    for (int tick=0; tick<100; ++tick) {
        cell.solid = !actor && tick >= contact;
        if (actor && tick==contact) game.shots.at(0).hostile=true;
        cell.sightFlags = cell.solid ? 2 : 16;
        game.update(world,camera,{},.05501f);
        if (game.impacts.empty() && game.shots.empty()) {
            if (tick <= contact) throw std::runtime_error("Missing contact");
            std::cout << '\n';
            return;
        }
        if (tick >= contact && (game.impacts.size()!=1 || game.impacts[0].clip!=clip))
            throw std::runtime_error("Wrong impact clip");
        const int sprite = game.impacts.empty() ? game.shots.front().frame(objects,camera) : game.impacts.front().frame;
        if (sprite >= flight && sprite < flight + objects.clips[projectile.clip].count)
            printSprite(objects,sprite,'F',flight);
        else if (sprite >= hit && sprite < hit + objects.clips[clip].count)
            printSprite(objects,sprite,'I',hit);
        else throw std::runtime_error("Unexpected impact image");
    }
    throw std::runtime_error("Impact never ended");
}
static void checkPosition(const char *path, bool rd) {
    auto world = World::load(path,rd);
    auto &set = *world.objects;
    set.items.clear();
    set.initialEnemyAliases.clear();
    set.projectiles[2].step = 1500.f/world.cellSide;
    world.doors = {};
    for (int y=0; y<world.height; ++y)
        for (int x=0; x<world.width; ++x) {
            auto &cell = world.cells[y*world.width+x];
            cell = {};
            cell.ceiling = (x>=19 && x<=21 && y>=19 && y<=21) ? 2 : 0;
        }
    auto scene = makeScene(world);
    scene.scale = rd ? 26.f/32.f : 1.f;
    const int height = rd ? 480 : 768;
    const int width = height*4/3;
    using Rect = std::array<int,4>;
    const Rect expected[] = {
        rd ? Rect{300,231,337,267} : Rect{438,338,583,438},
        rd ? Rect{303,234,340,271} : Rect{443,343,590,446},
        rd ? Rect{293,224,330,261} : Rect{424,324,571,426},
        {}, {}, {},
        rd ? Rect{98,316,132,351} : Rect{41,507,179,604},
        {},
        rd ? Rect{433,93,470,130} : Rect{699,67,845,168}
    };
    int index = 0;
    // Last free position in original units from trace-impact-position.py.
    struct Case { int yaw, pitch, x, y, z; };
    for (auto c : {Case{0,0,11228,10496,401}, {-1,-1,11216,10485,390},
                   {1,1,11216,10519,424}, {90,0,10496,11228,401},
                   {179,-1,9764,10519,390}, {270,1,10496,9776,424},
                   {44,-17,11263,11246,87}, {211,13,9770,10066,603}, {327,28,11221,10033,880}}) {
        Gameplay game(world);
        View camera{20.5f,20.5f,501.f/world.cellSide,0,0};
        const float yaw = c.yaw*.01745329252f, pitch = c.pitch*.01745329252f;
        game.shots.push_back({camera.x,camera.y,401.f/world.cellSide,
            std::cos(yaw)*std::cos(pitch),std::sin(yaw)*std::cos(pitch),std::sin(pitch),2});
        game.update(world,camera,{},.05501f);
        const auto &hit = game.impacts.at(0);
        if (hit.x*world.cellSide != c.x || hit.y*world.cellSide != c.y || hit.z*world.cellSide != c.z)
            throw std::runtime_error("Impact position differs from native trace at yaw "+std::to_string(c.yaw));
        beginSprites(scene);
        const int frame = set.clips.at(hit.clip).firstFrame;
        addBillboard(scene,camera,height,frame,hit.x,hit.y,hit.z,hit.pixelSize);
        const auto &verts = scene.materials.at(scene.spriteStart+frame).triangles;
        Rect bounds{};
        if (!verts.empty()) {
            for (int n : {0,2}) {
                const auto &v = verts.at(n);
                float zoom = width*.4f*scene.scale/(v.x-camera.x);
                bounds[n] = int(std::lround(width*.5f+(camera.y-v.y)*zoom));
                bounds[n+1] = int(std::lround(height*.5f+(camera.z-v.z)*zoom));
            }
        }
        if (bounds != expected[index++])
            throw std::runtime_error("Impact bounds differ from native trace at yaw "+std::to_string(c.yaw));
    }
}

int main(int argc,char **argv) {
    if (argc != 3) return 2;
    for (bool rd : {false,true}) {
        checkPosition(argv[rd+1],rd);
        for(int type=1; type<=9; ++type) {
            if(!rd && type==7) continue;
            for(int contact:{0,4}) {
                if(contact && (type==1 || type==6)) continue;
                for(bool actor:{false,true}) trace(argv[rd+1],rd,type,contact,actor);
            }
        }
    }
}
