#!/usr/bin/env python3
"""Checks the recordings of the sound test (ps3/hwtest/sound_test.cpp).

  soundcheck.py folder    the folder with the sound_*.raw files

Needs numpy. Prints one line per test; the exit code is the number of failures.
"""
import sys
import os
import numpy as np

RATE = 48000
failures = 0


def load(folder, name):
    data = np.fromfile(os.path.join(folder, 'sound_%s.raw' % name), dtype='>f4').astype(np.float64)
    return data.reshape(-1, 2)


def report(name, good, text):
    global failures
    failures += not good
    print('%-8s %-4s %s' % (name, 'ok' if good else 'BAD', text))


def played(rate, frequency):
    """The frequency that comes out with a step of 12.20 bits."""
    return frequency * ((rate << 20) // RATE) / (1 << 20) * RATE / rate


def fit(signal, frequency):
    """Amplitude of a sine and the level of everything else in dB below it."""
    t = np.arange(len(signal)) / RATE
    basis = np.stack([np.sin(2 * np.pi * frequency * t), np.cos(2 * np.pi * frequency * t),
                      np.ones(len(signal))], 1)
    solution = np.linalg.lstsq(basis, signal, rcond=None)[0]
    rest = signal - basis @ solution
    amplitude = np.hypot(solution[0], solution[1])
    return amplitude, 20 * np.log10(max(amplitude, 1e-9) / np.sqrt(2) / max(np.sqrt(np.mean(rest ** 2)), 1e-12))


def main():
    folder = sys.argv[1]

    s = load(folder, 'loop')
    first = np.argmax(np.abs(s[:, 0]) > 1e-4)
    a, snr = fit(s[first + 300:, 0], played(22050, 1000))
    report('loop', abs(a - 0.5) < 0.005 and snr > 60 and not s[:, 1].any(),
           'amplitude %.4f (0.5), noise -%.0f dB, right %g' % (a, snr, np.abs(s[:, 1]).max()))

    s = load(folder, 'once')
    loud = np.nonzero(np.abs(s[:, 0]) > 1e-3)[0]
    first, last = loud[0], loud[-1]
    a, snr = fit(s[first + 100:last - 100, 0], played(11025, 500))
    b, snr2 = fit(s[first + 100:last - 100, 1], played(11025, 1500))
    length = (last - first) / RATE
    report('once', abs(a - 0.4922) < 0.01 and abs(b - 0.2422) < 0.01 and snr > 35 and snr2 > 30 and
           abs(length - 0.49995) < 0.001 and not s[last + 50:].any(),
           'left %.3f -%.0f dB, right %.3f -%.0f dB, %.4f s (0.5)' % (a, snr, b, snr2, length))

    s = load(folder, 'ring')
    first = np.argmax(np.abs(s[:, 1]) > 1e-3)
    a, snr = fit(s[first + 100:, 1], played(44100, 700))
    report('ring', abs(a - 0.72) < 0.005 and snr > 60, 'amplitude %.4f (0.72), noise -%.0f dB' % (a, snr))

    s = load(folder, 'changes')
    # 300 Hz at 0.72: the steepest place of the sine moves by 0.0283 per frame.
    steepest = np.abs(np.diff(s[:, 1])).max()
    silent = np.abs(s[:, 1]) < 1e-7
    run = longest = 0
    for value in silent:
        run = run + 1 if value else 0
        longest = max(longest, run)
    report('changes', steepest < 0.05 and longest > 0.19 * RATE,
           'largest step %.4f (0.028 for the sine), pause %.3f s' % (steepest, longest / RATE))

    s = load(folder, 'reverb')
    first = np.argmax(np.abs(s[:, 0]) > 1e-6)
    power = s[first:, 0] ** 2 + s[first:, 1] ** 2
    decay = 10 * np.log10(np.cumsum(power[::-1])[::-1] + 1e-20)
    decay -= decay[0]
    at5, at20 = np.argmax(decay < -5), np.argmax(decay < -20)
    rt = (at20 - at5) / RATE * 4 if at20 > at5 else 0
    both = s[first:first + RATE // 2]
    correlation = np.corrcoef(both[:, 0], both[:, 1])[0, 1]
    report('reverb', 0.9 < rt < 1.8 and abs(correlation) < 0.3 and np.isfinite(s).all(),
           'decay %.2f s to -60 dB (1.5 for low frequencies), left/right correlation %.2f, energy %.4f' %
           (rt, correlation, power.sum()))

    s = load(folder, 'lowpass')
    first = np.argmax(np.abs(s[:, 0]) > 1e-6)
    x = s[first + 1000:first + 1000 + 40960, 0]
    seed, noise = 1, np.empty(48000)
    for i in range(48000):
        seed = (seed * 1664525 + 1013904223) & 0xffffffff
        noise[i] = int(((seed >> 16) - 32768) / 4) / 32768
    y = np.empty(48000)
    state = 0.0
    for i in range(48000):
        state += (noise[i] - state) * 0.2
        y[i] = state
    # The recording starts 1000 frames into the noise.
    rest = x - y[1000:1000 + 40960]
    level = 20 * np.log10(np.sqrt(np.mean(y ** 2)) / max(np.sqrt(np.mean(rest ** 2)), 1e-12))
    report('lowpass', level > 60, 'difference to the calculated signal -%.0f dB' % level)

    s = load(folder, 'many')
    report('many', len(s) == RATE and not s.any(), 'loudest sample %g (0)' % np.abs(s).max())
    return failures


sys.exit(main())
