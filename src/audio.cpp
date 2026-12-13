#include "audio.hpp"
#include "smuta_mixer.hpp"
#include "audio_codecs.h"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>

#include <limits>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;
namespace smutard {
namespace {

using Samples = std::vector<std::int16_t>;

std::shared_ptr<const Samples> decodeEffect(const std::string &data) {
    if (data.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return {};
    SDL_AudioSpec format{};
    Uint8 *input = nullptr;
    Uint32 length = 0;
    SDL_RWops *stream = SDL_RWFromConstMem(data.data(), static_cast<int>(data.size()));
    if (!stream || !SDL_LoadWAV_RW(stream, 1, &format, &input, &length))
        return {};
    std::unique_ptr<Uint8, decltype(&SDL_FreeWAV)> wave(input, SDL_FreeWAV);
    SDL_AudioCVT cvt{};
    if (SDL_BuildAudioCVT(&cvt, format.format, format.channels, format.freq, AUDIO_S16SYS, 2, 44100) < 0 ||
        cvt.len_mult <= 0 || length > std::numeric_limits<int>::max() / unsigned(cvt.len_mult))
        return {};
    cvt.len = static_cast<int>(length);
    auto result = std::make_shared<Samples>((std::size_t(length) * cvt.len_mult + 1) / 2);
    if (length == 0)
        return result;
    cvt.buf = reinterpret_cast<Uint8 *>(result->data());
    std::copy_n(input, length, cvt.buf);
    if (SDL_ConvertAudio(&cvt) < 0)
        return {};
    result->resize(cvt.len_cvt / 2);
    return result;
}

class Track {
  public:
    bool compressed(const fs::path &path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        auto n = file.tellg();
        if (n <= 0 || n > 256 * 1024 * 1024)
            return false;
        bytes_.resize(static_cast<std::size_t>(n));
        file.seekg(0);
        if (!file.read(bytes_.data(), n))
            return false;
        decoder_.reset(track_open(bytes_.data(), bytes_.size()));
        return decoder_ != nullptr;
    }

    bool raw(const fs::path &bin, std::int64_t start, std::int64_t end) {
        file_.open(bin, std::ios::binary | std::ios::ate);
        auto size = static_cast<std::int64_t>(file_.tellg());
        begin_ = start * 2352;
        end_ = end >= 0 ? end * 2352 : size;
        if (begin_ < 0 || begin_ >= end_ || end_ > size || (end_ - begin_) % 2352)
            return false;
        file_.seekg(begin_);
        cursor_ = begin_;
        return bool(file_);
    }

    void render(std::int16_t *out, int frames) {
        int position = 0;
        bool rewound = false;
        while (position < frames) {
            std::size_t n = 0;
            if (decoder_) {
                n = track_read(decoder_.get(), out + 2 * position, frames - position);
            } else if (file_ && cursor_ < end_) {
                const auto bytes = std::min<std::int64_t>((frames - position) * 4, end_ - cursor_);
                file_.read(reinterpret_cast<char *>(out + 2 * position), bytes);
                n = static_cast<std::size_t>(file_.gcount()) / 4;
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
                for (std::size_t i = 0; i < n * 2; ++i)
                    out[2 * position + i] = SDL_SwapLE16(out[2 * position + i]);
#endif
                cursor_ += n * 4;
            }
            position += static_cast<int>(n);
            if (n) {
                rewound = false;
                continue;
            }
            if (rewound)
                break;
            rewound = true;
            if (decoder_) {
                if (!track_rewind(decoder_.get()))
                    break;
            } else {
                file_.clear();
                file_.seekg(begin_);
                cursor_ = begin_;
                if (!file_)
                    break;
            }
        }
        std::fill(out + position * 2, out + frames * 2, 0);
    }

  private:
    std::vector<char> bytes_;
    std::unique_ptr<TrackDecoder, decltype(&track_close)> decoder_{nullptr, track_close};
    std::ifstream file_;
    std::int64_t begin_ = 0, end_ = 0, cursor_ = 0;
};

struct CueEntry {
    int number = 0;
    fs::path file;
    bool audio = false;
    std::int64_t start = -1, pregap = -1;
};

bool cueTrack(Track &out, const fs::path &path, int number) {
    std::ifstream input(path);
    std::vector<CueEntry> tracks;
    fs::path file;
    std::string line;
    while (std::getline(input, line)) {
        std::istringstream row(line);
        std::string key;
        row >> key;
        if (key == "FILE") {
            std::string name, type;
            row >> std::ws;
            if (row.peek() == '"') {
                row.get();
                if (!std::getline(row, name, '"'))
                    return false;
            } else if (!(row >> name))
                return false;
            if (!(row >> type) || type != "BINARY")
                return false;
            std::replace(name.begin(), name.end(), '\\', '/');
            const auto relative = fs::u8path(name).lexically_normal();
            if (relative.empty() || relative.has_root_path() || *relative.begin() == "..")
                return false;
            file = path.parent_path() / relative;
        } else if (key == "TRACK") {
            int id;
            std::string type;
            if (!(row >> id >> type) || file.empty() ||
                (type != "AUDIO" && type != "MODE1/2352" && type != "MODE2/2352"))
                return false;
            tracks.push_back({id, file, type == "AUDIO"});
        } else if (key == "INDEX" && !tracks.empty()) {
            int index, mins, secs, frames;
            char colon, nextColon;
            if (!(row >> index >> mins >> colon >> secs >> nextColon >> frames) || colon != ':' ||
                nextColon != ':' || mins < 0 || secs < 0 || secs >= 60 || frames < 0 || frames >= 75)
                return false;
            auto at = (std::int64_t(mins) * 60 + secs) * 75 + frames;
            if (index == 1)
                tracks.back().start = at;
            if (index == 0)
                tracks.back().pregap = at;
        }
    }
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        const auto &t = tracks[i];
        if (t.number != number || !t.audio || t.start < 0)
            continue;
        std::int64_t end = -1;
        if (i + 1 < tracks.size() && tracks[i + 1].file == t.file) {
            const auto &next = tracks[i + 1];
            end = next.pregap >= 0 ? next.pregap : next.start;
            if (end < 0)
                return false;
        }
        return out.raw(t.file, t.start, end);
    }
    return false;
}

std::unique_ptr<Track> musicTrack(const fs::path &dir, int level) {
    if (level < 0 || level > 10)
        return {};
    std::ifstream list(dir / "CD.DAT");
    int id, m0, s0, next, m1, s1;
    for (int i = 0; i <= level; ++i)
        if (!(list >> id >> m0 >> s0 >> next >> m1 >> s1) || id < 2 || id > 99 || next != id + 1 || m0 ||
            s0 || m1 || s1)
            return {};
    char name[16];
    std::snprintf(name, sizeof(name), "track%02d", id);
    for (auto extension : {".ogg", ".flac"}) {
        const auto path = dir / "CD" / (std::string(name) + extension);
        auto track = std::make_unique<Track>();
        if (track->compressed(path))
            return track;
    }
    std::vector<fs::path> cues;
    for (const auto &folder : {dir, dir / "CD"}) {
        std::error_code ec;
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            auto ext = it->path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; });
            if (ext == ".cue")
                cues.push_back(it->path());
        }
    }
    std::sort(cues.begin(), cues.end());
    for (const auto &cue : cues) {
        auto track = std::make_unique<Track>();
        if (cueTrack(*track, cue, id))
            return track;
    }
    return {};
}
} // namespace

struct Audio::State {
    struct Voice {
        std::shared_ptr<const Samples> samples;
        std::size_t cursor = 0;
        int doorChannel = -1;
        SoundSource source{};
    };
    SDL_AudioDeviceID device = 0;
    SmutaMixer smuta;
    // RD duplicates the sound buffer per source, even on a cache hit.
    // Grow on the game thread only, reusing finished channels.
    std::vector<Voice> voices;
    std::unique_ptr<Track> track;
    bool initialized = false;
    int volume = 100;
    bool musicEnabled = true;
    bool effectsPaused = false;

    static void callback(void *ptr, Uint8 *stream, int length) {
        auto &self = *static_cast<State *>(ptr);
        auto out = reinterpret_cast<std::int16_t *>(stream);
        const int count = length / 2;
        if (self.track && self.musicEnabled)
            self.track->render(out, count / 2);
        else
            std::fill_n(out, count, 0);
        for (int i = 0; i < count; ++i)
            out[i] /= 2;
        if (!self.effectsPaused) {
            self.smuta.mix(out, count / 2);
            for (auto &v : self.voices) {
                if (!v.samples || v.cursor >= v.samples->size())
                    continue;
                for (int i = 0; i < count; ++i) {
                    int mix = out[i] + (*v.samples)[v.cursor++];
                    out[i] = static_cast<std::int16_t>(std::clamp(mix, -32768, 32767));
                    if (v.cursor == v.samples->size()) break;
                }
            }
        }
        if (self.volume != 100)
            for (int i = 0; i < count; ++i)
                out[i] = static_cast<std::int16_t>(out[i] * self.volume / 100);
    }
};

Audio::Audio() : state_(std::make_unique<State>()) {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
        return;
    state_->initialized = true;
    SDL_AudioSpec format{};
    format.freq = 44100;
    format.format = AUDIO_S16SYS;
    format.channels = 2;
    format.samples = 1024;
    format.callback = State::callback;
    format.userdata = state_.get();
    state_->device = SDL_OpenAudioDevice(nullptr, 0, &format, nullptr, 0);
    if (available())
        SDL_PauseAudioDevice(state_->device, 0);
}
Audio::~Audio() {
    if (available())
        SDL_CloseAudioDevice(state_->device);
    if (state_->initialized)
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
}
bool Audio::available() const { return state_->device != 0; }
void Audio::pause(bool paused) {
    if (available())
        SDL_PauseAudioDevice(state_->device, paused);
}

void Audio::setEffectsPaused(bool paused) {
    if (!available()) return;
    SDL_LockAudioDevice(state_->device);
    state_->effectsPaused = paused;
    SDL_UnlockAudioDevice(state_->device);
}

void Audio::setVolume(int percent) {
    if (available())
        SDL_LockAudioDevice(state_->device);
    state_->volume = std::clamp(percent, 0, 100);
    if (available())
        SDL_UnlockAudioDevice(state_->device);
}

void Audio::setMusicEnabled(bool enabled) {
    if (available())
        SDL_LockAudioDevice(state_->device);
    state_->musicEnabled = enabled;
    if (available())
        SDL_UnlockAudioDevice(state_->device);
}

bool Audio::music(const fs::path &dir, bool rd, int level) {
    if (!available())
        return false;
    auto track = rd ? nullptr : musicTrack(dir, level);
    if (rd && level == 0) {
        for (const auto *name : {"menu.ogg", "menu.flac"}) {
            auto candidate = std::make_unique<Track>();
            if (candidate->compressed(dir / "CD" / name)) {
                track = std::move(candidate);
                break;
            }
        }
    }
    const bool playing = track != nullptr;
    SDL_LockAudioDevice(state_->device);
    state_->track.swap(track);
    state_->effectsPaused = false;
    state_->smuta.reset();
    state_->voices.clear();
    SDL_UnlockAudioDevice(state_->device);
    return playing;
}

void Audio::dispatch(const SoundBank &bank, const SoundEvent &event) {
    switch (event.action) {
    case SoundEvent::Play:
        sound(bank, event.name, -1, event.source);
        break;
    case SoundEvent::Continue:
        sound(bank, event.name, int(event.source.id), event.source);
        break;
    case SoundEvent::Stop:
        if (event.source.role == SoundSource::Door)
            stopDoorSound(int(event.source.id));
        else
            stopEffect(bank, event.name, event.source);
        break;
    case SoundEvent::RestartExit:
        restartExitSound(bank, event.name);
        break;
    }
}

bool Audio::sound(const SoundBank &bank, const std::string &name, int doorChannel, SoundSource source) {
    if (!available())
        return false;
    const auto *file = bank.find(name);
    if (!file)
        return false;
    if (!bank.raisingDead) {
        SDL_LockAudioDevice(state_->device);
        bool played = state_->smuta.play(*file, source, doorChannel);
        SDL_UnlockAudioDevice(state_->device);
        return played;
    }
    if (!file->stereo44100)
        file->stereo44100 = decodeEffect(file->bytes);
    if (!file->stereo44100 || file->stereo44100->empty())
        return false;
    struct DeviceLock {
        SDL_AudioDeviceID device;
        explicit DeviceLock(SDL_AudioDeviceID id) : device(id) { SDL_LockAudioDevice(device); }
        ~DeviceLock() { SDL_UnlockAudioDevice(device); }
    } lock(state_->device);
    for (const auto &voice : state_->voices) {
        if (voice.doorChannel != doorChannel || !(voice.source == source) ||
            !voice.samples || voice.cursor >= voice.samples->size())
            continue;
        // A door owns its channel. Ordinary effects share the bank's sample.
        if (doorChannel >= 0 || voice.samples == file->stereo44100)
            return doorChannel >= 0;
    }
    auto end = state_->voices.end();
    auto it = std::find_if(state_->voices.begin(), end, [](const State::Voice &voice) {
        return !voice.samples || voice.cursor == voice.samples->size();
    });
    State::Voice voice{file->stereo44100, 0, doorChannel, source};
    if (it == end)
        state_->voices.push_back(std::move(voice));
    else
        *it = std::move(voice);
    return true;
}
void Audio::stopEffect(const SoundBank &bank, const std::string &name, SoundSource source) {
    if (!available()) return;
    const auto *file = bank.find(name);
    if (!file) return;
    SDL_LockAudioDevice(state_->device);
    if (!bank.raisingDead) state_->smuta.stop(*file, source);
    for (auto &voice : state_->voices)
        if (voice.doorChannel < 0 && voice.source == source && voice.samples == file->stereo44100) voice = {};
    SDL_UnlockAudioDevice(state_->device);
}

void Audio::restartExitSound(const SoundBank &bank, const std::string &name) {
    if (!available()) return;
    const auto *file = bank.find(name);
    // Keep reset and restart together so SDL cannot render a gap between them.
    SDL_LockAudioDevice(state_->device);
    if (!bank.raisingDead) {
        // Even the empty 0.WAV on levels 1-9 flushes the waveOut queue.
        state_->smuta.reset();
        if (file) state_->smuta.play(*file, {});
        SDL_UnlockAudioDevice(state_->device);
        return;
    }
    // RD rewinds only the exit's DirectSound buffer. Leave other sources
    // using the same sample (including door channels) at their current cursor.
    if (file && file->stereo44100) {
        for (auto &voice : state_->voices) {
            if (voice.doorChannel < 0 && voice.source == SoundSource{} && voice.samples == file->stereo44100) {
                voice.cursor = 0;
                SDL_UnlockAudioDevice(state_->device);
                return;
            }
        }
    }
    SDL_UnlockAudioDevice(state_->device);
    sound(bank, name);
}

void Audio::stopDoorLoops() {
    if (!available()) return;
    SDL_LockAudioDevice(state_->device);
    state_->smuta.stopDoors();
    SDL_UnlockAudioDevice(state_->device);
}

void Audio::stopDoorSound(int doorChannel) {
    if (!available() || doorChannel < 0) return;
    SDL_LockAudioDevice(state_->device);
    state_->smuta.stopDoors(doorChannel);
    for (auto &voice : state_->voices)
        if (voice.doorChannel == doorChannel) voice = {};
    SDL_UnlockAudioDevice(state_->device);
}
} // namespace smutard
