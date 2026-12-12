#include "scene.hpp"
#include <cmath>
#include <iostream>

int main() {
    Scene scene{};
    smutard::Lighting light;
    scene.lighting = &light;
    scene.materials.emplace_back();
    auto &m = scene.materials.front();
    int width, height, heading, window, horizon, dx, dy, down, wide, tall;
    while (std::cin >> width >> height >> heading >> window >> horizon >> dx >> dy >> down >> wide >> tall) {
        scene.scale = window/32.f;
        View v{20.5f,20.5f,501/512.f,heading*.01745329252f,horizon};
        m.width = wide;
        m.height = tall;
        m.triangles.clear();
        addBillboard(scene,v,height,0,v.x+dx/512.f,v.y+dy/512.f,v.z-down/512.f,1/512.f);
        if (m.triangles.empty()) {
            std::cout << "-\n";
            continue;
        }
        const float cs = std::cos(v.yaw), sn = std::sin(v.yaw);
        for (int i : {0,2}) {
            const auto &p = m.triangles.at(i);
            const float x=p.x-v.x, y=p.y-v.y;
            const float depth = x*cs + y*sn;
            const float focus = width*.4f*scene.scale;
            if (!i) std::cout << std::lround(depth*512) << ' ';
            std::cout << std::lround(width*.5f + (x*sn-y*cs)*focus/depth) << ' '
                      << std::lround(height*.5f + scene.horizonOffset(horizon) + (v.z-p.z)*focus/depth) << ' ';
        }
        std::cout << '\n';
    }
}

