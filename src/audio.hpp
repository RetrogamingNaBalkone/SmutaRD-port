#pragma once
#include "sound_bank.hpp"
#include <filesystem>
#include <memory>

namespace smutard {

class Audio {
  public:
    Audio();
    ~Audio();
    Audio(const Audio &) = delete;
    Audio &operator=(const Audio &) = delete;
    bool available() const;
    void dispatch(const SoundBank &bank, const SoundEvent &event);
    bool sound(const SoundBank &bank, const std::string &name, int doorChannel = -1,
               SoundSource source = {});
    void stopEffect(const SoundBank &bank, const std::string &name, SoundSource source = {});
    void stopDoorSound(int doorChannel);
    void stopDoorLoops();
    // For Smuta, 0 selects menu music, 1..10 select the matching level.
    bool music(const std::filesystem::path &gameDir, bool raisingDead, int level);
    void pause(bool paused);
    void setEffectsPaused(bool paused);
    void setVolume(int percent);
    void setMusicEnabled(bool enabled);

  private:
    void restartExitSound(const SoundBank &bank, const std::string &name);
    struct State;
    std::unique_ptr<State> state_;
};
} // namespace smutard
