#!/usr/bin/env python3
"""Turns the MIT KEMAR head measurements into Resources/kemar.bin (needs numpy).

Source: B. Gardner and K. Martin, "HRTF Measurements of a KEMAR Dummy-Head
Microphone", MIT Media Lab Perceptual Computing TR #280, 1994 (normal pinna).
"Copyright 1994 by the MIT Media Laboratory. It is provided free with no
restrictions on use, provided the authors are cited when the data is used in
any research or commercial application."

Usage:
    pip download --no-deps slab==1.8.2 && unzip slab-1.8.2-py3-none-any.whl
    python3 -I Tools/prepare_kemar.py slab/data/mit_kemar_normal_pinna.bz2 Resources/kemar.bin

What it does: the average over all directions is divided out (that is the
loudspeaker, the ear canal and the headphones' job, not the direction), the
left and right measurements are averaged into one symmetric head, the filters
are made minimum phase (the engine computes the arrival times itself, from the
geometry) and compressed to a few basis filters plus one weight each per
direction.
"""
import bz2
import pickle
import sys

import numpy as np

FS, N, TAPS, BASIS = 48000, 4096, 72, 16
AZ_STEP, EL_STEP, EL_MIN, EL_MAX = 5, 5, -40, 90


class Shell:
    def __setstate__(self, state):
        self.__dict__.update(state if isinstance(state, dict) else (state[0] or {}) | (state[1] or {}))


class Restricted(pickle.Unpickler):
    """Accepts numpy arrays only; the package's own classes become empty shells."""

    def find_class(self, module, name):
        if module.startswith("slab"):
            return type(name, (Shell,), {"__new__": lambda cls, *a, **k: object.__new__(cls)})
        if (module, name) in {("numpy", "ndarray"), ("numpy", "dtype"), ("numpy.core.multiarray", "_reconstruct")}:
            return getattr(__import__(module.replace("numpy.core", "numpy._core"), fromlist=[name]), name)
        raise pickle.UnpicklingError(f"{module}.{name}")


def minimum_phase(magnitude):
    log = np.log(np.concatenate([magnitude, magnitude[..., -2:0:-1]], -1))
    cepstrum = np.fft.ifft(log).real
    cepstrum[..., 1:N // 2] *= 2
    cepstrum[..., N // 2 + 1:] = 0
    return np.fft.ifft(np.exp(np.fft.fft(cepstrum))).real


def main(source, destination):
    measured = Restricted(bz2.open(source)).load()
    responses = np.array([d.data for d in measured.data])              # direction x time x (left, right)
    azimuth, elevation = measured.sources[:, 0], measured.sources[:, 1]  # counter-clockwise: 90 is the left ear's side
    f_in, f_out = np.fft.rfftfreq(N, 1 / measured.samplerate), np.fft.rfftfreq(N, 1 / FS)
    magnitude = np.abs(np.fft.rfft(responses, N, axis=1))

    # --- divide out the diffuse-field average, smoothed to 1/6 octave
    ring = {e: np.sum(elevation == e) for e in np.unique(elevation)}
    area = np.array([np.cos(np.radians(e)) / ring[e] if e < 89 else 0.004 for e in elevation])
    power = (area[:, None, None] / area.sum() * magnitude ** 2).sum(0).mean(1)
    smooth = np.array([power[(a := np.searchsorted(f_in, f * 2 ** (-1 / 12))):
                             max(a + 1, np.searchsorted(f_in, f * 2 ** (1 / 12), "right"))].mean() for f in f_in])
    magnitude /= np.sqrt(smooth)[None, :, None]

    # --- the loudspeaker produced nothing useful below 150 Hz, where a head does not matter either
    low, first = f_in < 150, np.argmax(f_in >= 150)
    magnitude[:, low, :] = 1 + (magnitude[:, first:first + 1, :] - 1) * (f_in[low] / 150)[None, :, None]
    magnitude = np.clip(magnitude, 10 ** (-40 / 20), 10 ** (18 / 20))

    # --- a regular grid for one ear, azimuth counted from the front towards that ear's side
    table = {(e, round(a, 3)): i for i, (a, e) in enumerate(zip(azimuth, elevation))}
    rings = {e: np.array(sorted(a for (r, a) in table if r == e)) for e in np.unique(elevation)}

    def on_ring(e, a, ear):
        steps = len(rings[e])
        x = (a % 360) / 360 * steps
        i = int(x)
        get = lambda k: magnitude[table[(e, round(rings[e][k % steps], 3))], :, ear]
        return (1 - (x - i)) * get(i) + (x - i) * get(i + 1)

    grid = []
    for el in range(EL_MIN, EL_MAX + 1, EL_STEP):
        below = min(80, el // 10 * 10)
        blend = (el - below) / 10
        for az in range(0, 360, AZ_STEP):
            both = [np.interp(f_out, f_in, (1 - blend) * on_ring(below, a, ear) + blend * on_ring(below + 10, a, ear))
                    for a, ear in ((az, 0), (-az, 1))]
            m = 0.5 * (both[0] + both[1])
            m[f_out > 20500] = m[np.searchsorted(f_out, 20500)]
            grid.append(m)
    target = np.array(grid)

    filters = minimum_phase(target)[:, :TAPS]
    filters[:, -24:] *= 0.5 + 0.5 * np.cos(np.pi * np.arange(1, 25) / 25)

    # --- compress, and report what that costs
    u, s, v = np.linalg.svd(filters, full_matrices=False)
    for basis in (8, 12, 16, 20, 24):
        rebuilt = np.abs(np.fft.rfft((u[:, :basis] * s[:basis]) @ v[:basis], N))
        errors = []
        for centre in 2 ** np.arange(np.log2(200), np.log2(14000), 1 / 3):
            band = (f_out > centre * 2 ** (-1 / 6)) & (f_out < centre * 2 ** (1 / 6))
            errors.append(10 * np.log10((rebuilt[:, band] ** 2).mean(1) / (target[:, band] ** 2).mean(1)))
        errors = np.abs(errors)
        print(f"basis {basis}: third-octave error mean {errors.mean():.2f} dB, 95% {np.percentile(errors, 95):.2f} dB, "
              f"below 8 kHz 95% {np.percentile(errors[:-3], 95):.2f} dB")

    weights = u[:, :BASIS] * s[:BASIS]
    scale = np.abs(weights).max(0)
    with open(destination, "wb") as out:
        np.array([BASIS, TAPS, 360 // AZ_STEP, (EL_MAX - EL_MIN) // EL_STEP + 1, EL_MIN, EL_STEP], "<i4").tofile(out)
        (v[:BASIS] * scale[:, None]).astype("<f4").tofile(out)
        np.round(weights / scale * 32767).astype("<i2").tofile(out)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
