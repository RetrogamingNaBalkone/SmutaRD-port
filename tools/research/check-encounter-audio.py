"""Identify the voices in the actual menu loop's SDL disk output.

Run after check-fight-audio with SMUTARD_ENTRY_AUDIO=1 and check-menu
--encounter-audio. No gameplay events or mixer timestamps are used to place
the voices. Require an exact reconstruction of both channels.
"""
from collections import Counter
from pathlib import Path
import sys
import wave

import numpy as np

bank = Path("build/windows/voice-trace")


def sample(game, number):
    stem = f"{game}-entry-165-{number}"
    if game == "rd":
        return np.fromfile(bank / (stem + ".raw"), "<i2").reshape(-1, 2).astype(np.int32)
    with wave.open(str(bank / (stem + ".wav"))) as source:
        assert source.getparams()[:3] == (1, 1, 11025)
        raw = source.readframes(source.getnframes())
    mono = (np.frombuffer(raw, np.uint8).astype(np.int32) - 128) * 64
    return np.repeat(mono, 8).reshape(-1, 2)


def verify(folder, game):
    pcm = np.fromfile(folder / (game + "-fight.pcm"), "<i2").reshape(-1, 2)
    # Smuta has four wake voices, a pickup, one attack and three hits.
    # RD duplicates AMAM for two actors. Hits 2 and 4 arrive while the
    # player's previous damage sample is still playing.
    counts = Counter([0, 1, 2, 3, 4, 5, 6, 6, 6] if game == "smuta" else [2, 2, 4, 4])
    tracks = {i: sample(game, i) for i in counts}
    size = 1 << (len(pcm) + max(map(len, tracks.values())) - 1).bit_length()
    spectra = {}
    for i, stereo in tracks.items():
        mono = stereo[:, 0].astype(float)
        spectra[i] = np.fft.rfft(mono, size).conj() / np.linalg.norm(mono)

    residual = pcm[:, 0].astype(float)
    events = []
    for _ in range(sum(counts.values())):
        # Locate the strongest remaining waveform in the left channel.
        signal = np.fft.rfft(residual, size)
        def peak(i):
            scores = np.fft.irfft(signal * spectra[i], size)[:len(pcm)-len(tracks[i])+1]
            t = int(scores.argmax())
            return scores[t], t, i
        _, t, i = max(peak(i) for i in spectra)
        residual[t:t+len(tracks[i])] -= tracks[i][:, 0]
        events.append((t, i))

    assert Counter(i for t, i in events) == counts, (game, events)
    expected = np.zeros(pcm.shape, np.int32)
    for t, i in sorted(events):
        chunk = expected[t:t+len(tracks[i])]
        chunk[:] = np.clip(chunk + tracks[i], -32768, 32767)
    errors = np.count_nonzero(expected != pcm)
    assert not errors, (game, events, errors)
    attack = [t for t, i in sorted(events) if i == (5 if game == "smuta" else 2)]
    if game == "rd":
        assert abs(attack[1] - attack[0] - 44100 * .55) <= 3 * 1024, attack
    print(game, len(pcm), "frames, all samples match, attack positions", attack)


if __name__ == "__main__":
    if not __debug__ or len(sys.argv) != 2:
        raise SystemExit("Run check-encounter-audio.py MENU_QA without -O")
    for title in ("smuta", "rd"):
        verify(Path(sys.argv[1]), title)
