"""S1 analysis of R4N's three FL renders (piano dry / MQ-5 / Pro-Q 4, -18 dB 200 Hz Q .7).
Usage: python3 -I analyze_owner_renders.py DRY MQ5 PROQ [outdir]"""
import sys, numpy as np, soundfile as sf
from scipy import signal

def load(p):
    x, fs = sf.read(p, always_2d=True, dtype='float64'); return x, fs

def xcorr_delay(a, b, maxlag=20000):
    # delay of b relative to a (samples, integer + parabolic fraction), mono sum
    n = 1 << int(np.ceil(np.log2(len(a) + len(b))))
    A = np.fft.rfft(a, n); B = np.fft.rfft(b, n)
    r = np.fft.irfft(np.conj(A) * B / (np.abs(A * B) + 1e-20), n)  # PHAT
    r = np.concatenate([r[-maxlag:], r[:maxlag + 1]]); lags = np.arange(-maxlag, maxlag + 1)
    i = int(np.argmax(r)); f = 0.0
    if 0 < i < len(r) - 1:
        y0, y1, y2 = r[i - 1], r[i], r[i + 1]; f = 0.5 * (y0 - y2) / (y0 - 2 * y1 + y2)
    return lags[i] + f, r[i]

def db(x): return 20 * np.log10(np.maximum(np.abs(x), 1e-12))

def main():
    dry, fs = load(sys.argv[1]); mq, fs2 = load(sys.argv[2]); pq, fs3 = load(sys.argv[3])
    out = sys.argv[4] if len(sys.argv) > 4 else '.'
    print(f"rate {fs}/{fs2}/{fs3}; lengths {len(dry)}/{len(mq)}/{len(pq)} samples; channels {dry.shape[1]}/{mq.shape[1]}/{pq.shape[1]}")
    for name, x in (('dry', dry), ('MQ-5', mq), ('Pro-Q4', pq)):
        nz = np.nonzero(np.abs(x).max(1) > 1e-6)[0]
        rms = np.sqrt(np.mean(x ** 2, 0))
        print(f"{name:7s} first>-120dB @{nz[0] if len(nz) else -1:7d} last @{nz[-1] if len(nz) else -1:7d} peak {db(np.abs(x).max()):6.2f} dBFS "
              f"rms L/R {db(rms[0]):6.2f}/{db(rms[1]):6.2f} dBFS  L-R corr {np.corrcoef(x[:,0],x[:,1])[0,1]:.6f}")
    res = {}
    for name, y in (('MQ-5', mq), ('Pro-Q4', pq)):
        n = min(len(dry), len(y))
        d, pk = xcorr_delay(dry[:n].mean(1), y[:n].mean(1))
        res[name] = d
        print(f"{name}: delay vs dry {d:+.3f} samples ({d / fs * 1e3:+.3f} ms), PHAT peak {pk:.3f}")
    return dry, mq, pq, fs, res

if __name__ == '__main__':
    main()
