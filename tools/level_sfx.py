"""Trims and levels a sound effect for the game.

    python tools/level_sfx.py <downloaded file> assets/sounds/sfx_<name>.ogg [from to]

Cuts the silence off both ends (so the sound starts the moment the game
plays it) and brings it to the same loudness as the others. How loud each
one is next to the rest is then set in client/src/audio/sfx.c.

from and to (seconds) take just that part of the file, for a recording
with two sounds in it.

Needs numpy, and ffmpeg on the PATH.
"""
import subprocess
import sys

import numpy as np

RATE = 48000
TARGET = -14.0     # loudness of the loudest 100 ms, dB
PEAK = -1.0        # never louder than this at any instant, dBFS
START_DB = -35.0   # the sound starts / ends this far under its loudest moment
END_DB = -45.0


def db(v):
    return 20.0 * np.log10(np.maximum(v, 1e-9))


def rms(x, n):
    """Level of each n-sample block, both channels together."""
    blocks = [x[i:i + n] for i in range(0, len(x), n)]
    return np.sqrt(np.array([np.mean(b ** 2) for b in blocks]))


def biquad(x, b, a):
    y = np.zeros_like(x)
    x1 = x2 = y1 = y2 = np.zeros(x.shape[1])
    for i, v in enumerate(x):
        y[i] = b[0] * v + b[1] * x1 + b[2] * x2 - a[1] * y1 - a[2] * y2
        x2, x1, y2, y1 = x1, v, y1, y[i]
    return y


def loudness(x):
    """Loudest 100 ms as the ear hears it (the BS.1770 weighting, 48 kHz)."""
    w = biquad(x, (1.53512485958697, -2.69169618940638, 1.19839281085285), (1, -1.69065929318241, 0.73248077421585))
    w = biquad(w, (1.0, -2.0, 1.0), (1, -1.99004745483398, 0.99007225036621))
    hop = RATE // 100
    p = rms(w, hop) ** 2
    p = np.concatenate([p, np.zeros(10)])
    return float(db(np.sqrt(max(np.mean(p[i:i + 10]) for i in range(len(p) - 10)))))


def main(src, dst, cut_from=0.0, cut_to=None):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", src, "-ac", "2", "-ar", str(RATE), "-f", "f32le", "-"],
                         capture_output=True, check=True).stdout
    x = np.frombuffer(raw, "<f4").reshape(-1, 2).astype(np.float64)
    x = x[int(float(cut_from) * RATE):int(float(cut_to) * RATE) if cut_to else None]

    hop = RATE // 200   # 5 ms
    level = db(rms(x, hop))
    start = max(0, np.flatnonzero(level > level.max() + START_DB)[0] - 1) * hop
    end = min(len(x), (np.flatnonzero(level > level.max() + END_DB)[-1] + 4) * hop)
    x = x[start:end].copy()
    x[:96] *= np.linspace(0, 1, 96)[:, None]                     # 2 ms in, so it doesn't click
    tail = min(len(x), RATE // 25)
    x[-tail:] *= np.linspace(1, 0, tail)[:, None]

    before = loudness(x)
    gain = min(TARGET - before, PEAK - float(db(np.abs(x).max())))
    x *= 10 ** (gain / 20)
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "f32le", "-ar", str(RATE), "-ac", "2", "-i", "-",
                    "-map_metadata", "-1", "-c:a", "libvorbis", "-q:a", "6", dst],
                   input=x.astype("<f4").tobytes(), check=True)
    print(f"{dst}: cut {start / RATE:.2f} s off the start, {len(x) / RATE:.2f} s long, "
          f"{gain:+.1f} dB, loudness {before:.1f} -> {before + gain:.1f}, peak {db(np.abs(x).max()):.1f}")


if __name__ == "__main__":
    if len(sys.argv) not in (3, 5):
        sys.exit(__doc__)
    main(*sys.argv[1:])
