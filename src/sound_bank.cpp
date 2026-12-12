#include "sound_bank.hpp"

namespace smutard {
namespace {
std::string waveKey(std::string name) {
    for (char &ch : name) {
        const auto c = static_cast<unsigned char>(ch);
        if ((c >= 'a' && c <= 'z') || c >= 0xe0)
            ch = static_cast<char>(c - 32);
        if (c == 0xb8)
            ch = static_cast<char>(0xa8);
    }
    return name;
}
} // namespace
void SoundBank::add(const std::string &name, std::string_view bytes) {
    if (bytes.size() < 12 || bytes.substr(0, 4) != "RIFF" || bytes.substr(8, 4) != "WAVE")
        return;
    auto &file = waves.emplace(waveKey(name), WaveFile{std::string(bytes), {}, {}}).first->second;
    if (raisingDead || file.smuta) return;
    // The Smuta bank contains unsigned mono PCM with two sample rates.
    // 0x428733 locates the chunks by tag, including the longer fmt headers.
    auto fmt = bytes.find("fmt ", 12);
    if (fmt == bytes.npos || bytes.size() - fmt < 24) return;
    auto data = bytes.find("data", fmt + 24);
    if (data == bytes.npos || bytes.size() - data < 8) return;
    auto word = [&](size_t i) { return std::uint8_t(bytes[i]) + 256 * std::uint8_t(bytes[i+1]); };
    auto dword = [&](size_t i) { return word(i) + 65536u * word(i+2); };
    auto rate = dword(fmt+12), size = dword(data+4);
    if (word(fmt+8) != 1 || word(fmt+10) != 1 || word(fmt+22) != 8 ||
        (rate != 11025 && rate != 22050) || !size || size > bytes.size() - data - 8) return;
    auto wave = std::make_shared<SmutaWave>();
    wave->rate = int(rate);
    wave->mono.assign(bytes.data()+data+8, bytes.data()+data+8+size);
    file.smuta = std::move(wave);
}
const WaveFile *SoundBank::find(const std::string &name) const {
    auto entry = waves.find(waveKey(name));
    return entry == waves.end() ? nullptr : &entry->second;
}
} // namespace smutard
