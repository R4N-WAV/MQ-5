"""Minimum-phase check (measured phase vs fitted analog bell after delay removal) and nonlinear/noise residual."""
import sys, numpy as np, soundfile as sf
from scipy import signal
d = np.load('/tmp/claude-0/s/602840668772/scratchpad/owner_tf.npz')
def bell(f, f0, q, g):
    A = 10 ** (g / 40); s = 1j * f / f0
    return (1 + s * A / q + s * s) / (1 + s / (A * q) + s * s)
fits = {'MQ5': (199.8, .900, -18.01), 'PQ4': (199.9, .493, -18.00)}
for name in ('MQ5', 'PQ4'):
    f, Hr, Hi, C = d[f'{name}_0']; H = Hr + 1j * Hi
    m = (f > 40) & (f < 3000) & (C > .99)
    ref = bell(f, *fits[name])
    ph = np.unwrap(np.angle(H[m] / ref[m]))
    # residual phase = pure delay (linear in f) + const; fit
    A = np.vstack([-2 * np.pi * f[m], np.ones(m.sum())]).T
    (tau, c0), *_ = np.linalg.lstsq(A, ph, rcond=None)
    rr = ph - A @ np.array([tau, c0])
    print(f"{name}: phase vs its own min-phase fit, 40 Hz-3 kHz: delay {tau*48000:+.3f} smp, const {np.degrees(c0):+.2f} deg, rms excess {np.degrees(np.sqrt(np.mean(rr**2))):.2f} deg, max {np.degrees(abs(rr).max()):.2f} deg")
    for p in (100, 150, 200, 300, 400):
        i = np.argmin(abs(f - p)); print(f"   {p:4d} Hz  measured {np.degrees(np.angle(H[i]*np.exp(2j*np.pi*f[i]*tau))):6.1f} deg, fitted bell {np.degrees(np.angle(ref[i])):6.1f} deg")
# nonlinear residual: y - h*x with h from H1 (per channel), in bands
U = sys.argv[1]
dry, fs = sf.read(U + '/97d2783d-piano_dry.wav', always_2d=True)
for name, fn in (('MQ5', '6c4e607d-piano_-18dB__200hz__0.7q_MQ-5.wav'), ('PQ4', '3574fb85-piano_-18dB__200hz__0.7q_PRO-Q4.wav')):
    y, _ = sf.read(U + '/' + fn, always_2d=True); n = min(len(y), len(dry))
    for ch in (0,):
        x = dry[:n, ch]; yy = y[:n, ch]
        N = 1 << int(np.ceil(np.log2(n)))
        X = np.fft.rfft(x, N); Y = np.fft.rfft(yy, N)
        # smooth linear H by fitting from Welch estimate then interpolating
        f, Hr, Hi, C = d[f'{name}_{ch}']; fN = np.fft.rfftfreq(N, 1 / fs)
        H = np.interp(fN, f, Hr) + 1j * np.interp(fN, f, Hi)
        e = np.fft.irfft(Y - H * X, N)[:n]
        lin = np.fft.irfft(H * X, N)[:n]
        sos_bands = [(20, 500), (500, 4000), (4000, 12000), (12000, 23000)]
        out = []
        for lo, hi in sos_bands:
            sos = signal.butter(4, [lo, hi], 'band', fs=fs, output='sos')
            out.append(10 * np.log10(np.mean(signal.sosfilt(sos, e) ** 2) / np.mean(signal.sosfilt(sos, lin) ** 2)))
        print(f"{name} L: residual (non-LTI) relative to linear output: total {10*np.log10(np.mean(e**2)/np.mean(lin**2)):6.1f} dB; bands " + ", ".join(f"{lo}-{hi}: {v:6.1f}" for (lo, hi), v in zip(sos_bands, out)))
