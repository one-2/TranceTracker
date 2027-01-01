#!/usr/bin/env python3
"""Loudness and peak of a 16-bit or float32 stereo signal. Standard library only.

    python3 tools/demo/meter.py <file.wav> [...]     integrated loudness and sample peak
    python3 tools/demo/meter.py --test               the meter against signals of known loudness

Integrated loudness is ITU-R BS.1770-4: K-weighting, 400 ms blocks every 100 ms, a gate at -70 LUFS and
then one 10 LU under the mean of what is left. The peak is the highest sample, not the true peak.
"""
import array
import math
import sys
import wave


def k_weighting(rate):
    """The two biquads of BS.1770 for any sample rate: (b0, b1, b2, a1, a2)."""
    # The shelf for the head, +4 dB above 1.7 kHz.
    k = math.tan(math.pi * 1681.974450955533 / rate)
    q = 0.7071752369554196
    vh = 10 ** (3.999843853973347 / 20)
    vb = vh ** 0.4996667741545416
    a0 = 1 + k / q + k * k
    shelf = ((vh + vb * k / q + k * k) / a0, 2 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
             2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0)
    # The 38 Hz low cut.
    k = math.tan(math.pi * 38.13547087602444 / rate)
    q = 0.5003270373238773
    a0 = 1 + k / q + k * k
    return shelf, (1.0, -2.0, 1.0, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0)


def biquad(x, coefficients):
    b0, b1, b2, a1, a2 = coefficients
    z1 = z2 = 0.0
    out = array.array("d", bytes(8 * len(x)))
    for i, v in enumerate(x):
        y = b0 * v + z1
        z1 = b1 * v - a1 * y + z2
        z2 = b2 * v - a2 * y
        out[i] = y
    return out


def block_powers(channels, rate):
    """The K-weighted mean square of each 400 ms block, the channels summed."""
    step, shelf_cut = rate // 10, k_weighting(rate)
    tenths = None
    for x in channels:
        for coefficients in shelf_cut:
            x = biquad(x, coefficients)
        sums = [sum(v * v for v in x[i:i + step]) for i in range(0, len(x) - step + 1, step)]
        tenths = sums if tenths is None else [a + b for a, b in zip(tenths, sums)]
    return [sum(tenths[i:i + 4]) / (4 * step) for i in range(len(tenths) - 3)]


def lufs(power):
    return -0.691 + 10 * math.log10(power) if power > 0 else -math.inf


def integrated(powers):
    loud = [p for p in powers if lufs(p) > -70]
    if not loud:
        return -math.inf
    gate = lufs(sum(loud) / len(loud)) - 10
    loud = [p for p in loud if lufs(p) > gate]
    return lufs(sum(loud) / len(loud))


def read_wav(path):
    """[channel][frame] at full scale 1.0, and the rate."""
    with wave.open(path, "rb") as w:
        if w.getsampwidth() != 2:
            sys.exit(f"{path}: not 16-bit")
        n, rate = w.getnchannels(), w.getframerate()
        samples = array.array("h", w.readframes(w.getnframes()))
    if sys.byteorder == "big":
        samples.byteswap()
    return [array.array("d", (v / 32768 for v in samples[c::n])) for c in range(n)], rate


def measure(channels, rate):
    """(integrated LUFS, sample peak in dBFS)."""
    peak = max(max(max(x), -min(x)) for x in channels)
    return integrated(block_powers(channels, rate)), 20 * math.log10(peak) if peak else -math.inf


def self_test():
    rate = 48000

    def sine(db, seconds, hz=997):
        a = 10 ** (db / 20)
        return array.array("d", (a * math.sin(2 * math.pi * hz * i / rate) for i in range(int(seconds * rate))))

    def expect(what, got, want, tolerance=0.1):
        print(f"{what}: {got:.2f}, expected {want}")
        if not abs(got - want) <= tolerance:
            sys.exit(f"FAIL {what}")

    silence = sine(-200, 4)
    # BS.1770: a 0 dBFS 997 Hz sine in one front channel reads -3.01 LKFS.
    expect("0 dBFS sine, left only", integrated(block_powers([sine(0, 4), silence], rate)), -3.01)
    # EBU Tech 3341 cases 1 and 3: stereo sines at -23 dBFS; quiet parts around a loud one are gated.
    tone = sine(-23, 20, 1000)
    expect("-23 dBFS stereo sine", integrated(block_powers([tone, tone], rate)), -23.0)
    parts = sine(-36, 10, 1000) + sine(-23, 60, 1000) + sine(-36, 10, 1000)
    expect("-36/-23/-36 dBFS, gated", integrated(block_powers([parts, parts], rate)), -23.0)
    expect("sample peak of a -6 dBFS sine", measure([sine(-6, 1)], rate)[1], -6.0, 0.01)
    print("meter: ok")


def main():
    if sys.argv[1:] == ["--test"]:
        return self_test()
    for path in sys.argv[1:]:
        loudness, peak = measure(*read_wav(path))
        print(f"{path}: {loudness:.2f} LUFS integrated, sample peak {peak:.2f} dBFS")


if __name__ == "__main__":
    main()
