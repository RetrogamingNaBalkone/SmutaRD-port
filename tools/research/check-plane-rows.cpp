#include "plane_rows.hpp"
#include <iostream>

int main() {
    smutard::PlaneRows rows;
    int down, focus, extent, size;
    while (std::cin >> down >> focus >> extent >> size) {
        std::array<smutard::PlanePoint, 4> p;
        for (auto &point : p)
            if (!(std::cin >> point.side >> point.forward))
                return 1;
        if (!rows.project(p, down, focus, extent, size)) {
            std::cout << "0\n";
            continue;
        }
        std::cout << rows.left.size() << ' ' << rows.start;
        for (auto &chain : {&rows.left, &rows.right})
            for (auto &e : *chain)
                std::cout << ' ' << e.x << ' ' << e.u << ' ' << e.v;
        std::cout << '\n';
    }
}
