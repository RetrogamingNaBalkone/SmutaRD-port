#pragma once
#include "gameplay.hpp"
#include <algorithm>
#include <string_view>

inline int soundCount(const smutard::Gameplay &game, std::string_view name) {
    return int(std::count_if(game.soundEvents.begin(), game.soundEvents.end(),
                             [&](const auto &event) { return event.action == smutard::SoundEvent::Play && event.name == name; }));
}

inline std::vector<std::string> soundNames(const smutard::Gameplay &game) {
    std::vector<std::string> names;
    for (const auto &event : game.soundEvents) names.push_back(event.name);
    return names;
}

inline const smutard::SoundEvent *exitSoundEvent(const smutard::Gameplay &game) {
    for (const auto &event : game.soundEvents)
        if (event.action == smutard::SoundEvent::RestartExit) return &event;
    return nullptr;
}
