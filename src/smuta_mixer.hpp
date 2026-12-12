#pragma once
#include "sound_bank.hpp"
#include <algorithm>
#include <array>

namespace smutard {

// SMUTA.EXE 0x4282d6, 0x428499. The first WAV sets the output rate until
// both waveOut buffers drain. A voice is free once its last block is mixed.
class SmutaMixer {
    struct Voice {
        std::shared_ptr<const SmutaWave> wave;
        SoundSource source{};
        int door = -1;
        size_t pos = 0;
    };
    struct Block {
        std::array<std::int16_t, 22050 / 8> mono{};
        int frames = 0;
    };
    std::array<Voice, 4> voices{};
    std::array<Block, 2> blocks{};
    int head = 0, queued = 0, cursor = 0, rate = 0;

    void fill() {
        while (queued < 2) {
            auto &b = blocks[(head + queued) % 2];
            const int count = rate / 8;
            std::fill_n(b.mono.begin(), count, 0);
            b.frames = 0;
            for (auto &v : voices) {
                if (!v.wave) continue;
                int n = 0;
                for (; n < count; ++n) {
                    if (v.pos == v.wave->mono.size()) {
                        if (v.door < 0) {
                            v = {};
                            break;
                        }
                        v.pos = 0;
                    }
                    b.mono[n] += (int(v.wave->mono[v.pos++]) - 128) * 64;
                }
                b.frames = std::max(b.frames, n);
            }
            if (!b.frames) break;
            ++queued;
        }
    }

  public:
    bool play(const WaveFile &file, SoundSource source, int door = -1) {
        const auto &wave = file.smuta;
        if (!wave || wave->mono.empty()) return false;
        Voice *slot = nullptr;
        for (auto &v : voices) {
            if (!v.wave) {
                if (!slot) slot = &v;
            } else if (v.door == door && v.source == source && (door >= 0 || v.wave == wave)) {
                return door >= 0;
            }
        }
        if (!slot) return false;
        *slot = {wave, source, door, 0};
        if (!queued) {
            rate = wave->rate;
            fill();
        }
        return true;
    }

    void stop(const WaveFile &file, SoundSource source) {
        for (auto &v : voices)
            if (v.door < 0 && v.source == source && v.wave == file.smuta) v = {};
    }

    void stopDoors(int door = -1) {
        for (auto &v : voices)
            if (v.door >= 0 && (door < 0 || v.door == door)) v = {};
    }

    void reset() {
        voices = {};
        head = queued = cursor = 0;
    }

    // SDL requests stereo frames at 44100 Hz. Keep partial source samples
    // across callbacks, including callbacks that end on a buffer boundary.
    void mix(std::int16_t *out, int frames) {
        if (!queued) return;
        const int copies = 44100 / rate;
        for (int i = 0; i < frames && queued; ++i) {
            const auto &b = blocks[head];
            int value = b.mono[cursor / copies];
            for (int j = 0; j < 2; ++j, ++out)
                *out = static_cast<std::int16_t>(std::clamp(*out + value, -32768, 32767));
            if (++cursor == b.frames * copies) {
                cursor = 0;
                head ^= 1;
                --queued;
                fill();
            }
        }
    }
};
} // namespace smutard
