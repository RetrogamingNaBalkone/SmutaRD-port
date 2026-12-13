#pragma once

namespace smutard {
enum class VerticalAim { Original, Unlimited, Off };

struct GameRules {
    bool poleaxeCharge = true;
    VerticalAim verticalAim = VerticalAim::Original;
    bool freePoleaxe(int slot) const { return slot == 1 && !poleaxeCharge; }
};
} // namespace smutard
