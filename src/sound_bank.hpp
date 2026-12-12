#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace smutard {
struct SmutaWave {
    int rate;
    std::vector<std::uint8_t> mono;
};
// Owns compressed/PCM WAV records independently of the level archive.
struct WaveFile {
    std::string bytes;
    mutable std::shared_ptr<const std::vector<std::int16_t>> stereo44100;
    std::shared_ptr<const SmutaWave> smuta;
};
// Enemy voices belong to a symbol and role. Each projectile gets a separate sound object.
struct SoundSource {
    enum Role { Effect, Wake, Attack, Death, Impact, Plate, Door } role = Effect;
    std::size_t id = 0;
    bool operator==(SoundSource other) const { return role == other.role && id == other.id; }
};
struct SoundEvent {
    std::string name;
    SoundSource source{};
    enum Action { Play, Continue, Stop, RestartExit } action = Play;
};
struct SoundBank {
    bool raisingDead = false;
    std::map<std::string, WaveFile> waves;
    void add(const std::string &name, std::string_view bytes);
    const WaveFile *find(const std::string &name) const;
};
} // namespace smutard
