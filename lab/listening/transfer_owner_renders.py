"""Transfer-function analysis of owner renders vs dry (H1 = Sxy/Sxx, coherence-weighted)."""
import sys, numpy as np, soundfile as sf
from scipy import signal
U = sys.argv[1]
dry, fs = sf.read(U + '/97d2783d-piano_dry.wav', always_2d=True)
mq, _ = sf.read(U + '/6c4e607d-piano_-18dB__200hz__0.7q_MQ-5.wav', always_2d=True)
pq, _ = sf.read(U + '/3574fb85-piano_-18dB__200hz__0.7q_PRO-Q4.wav', always_2d=True)
nper = 1 << 15
def H1(x, y):
    n = min(len(x), len(y)); x, y = x[:n], y[:n]
    f, Sxy = signal.csd(x, y, fs, nperseg=nper, noverlap=nper * 3 // 4, window='hann')
    _, Sxx = signal.welch(x, fs, nperseg=nper, noverlap=nper * 3 // 4, window='hann')
    _, C = signal.coherence(x, y, fs, nperseg=nper, noverlap=nper * 3 // 4, window='hann')
    return f, Sxy / Sxx, C
def analog_bell(f, f0, q, d):
    A = 10 ** (d / 40); s = 1j * f / f0
    return (1 + s * A / q + s * s) / (1 + s / (A * q) + s * s)
pts = [30, 50, 70, 100, 120, 150, 175, 200, 225, 250, 300, 350, 400, 500, 700, 1000, 2000, 5000, 10000, 15000, 20000]
res = {}
for ch in (0, 1):
    for name, y in (('MQ5', mq), ('PQ4', pq)):
        f, H, C = H1(dry[:, ch], y[:, ch]); res[(name, ch)] = (f, H, C)
f = res[('MQ5', 0)][0]
print("freq   | MQ-5 L dB  ph°   coh | ProQ L dB  ph°   coh | MQ-5 R dB | ProQ R dB | MQ-PQ (L) dB | ideal Q.7 dB / Qe.9007")
for p in pts:
    i = np.argmin(abs(f - p)); row = f"{f[i]:7.1f}"
    for name in ('MQ5', 'PQ4'):
        _, H, C = res[(name, 0)]
        row += f" | {20*np.log10(abs(H[i])):7.2f} {np.degrees(np.angle(H[i])):6.1f} {C[i]:.3f}"
    for name in ('MQ5', 'PQ4'):
        row += f" | {20*np.log10(abs(res[(name,1)][1][i])):7.2f}"
    row += f" | {20*np.log10(abs(res[('MQ5',0)][1][i]))-20*np.log10(abs(res[('PQ4',0)][1][i])):+7.2f}"
    row += f" | {20*np.log10(abs(analog_bell(f[i],200,.7,-18))):7.2f} / {20*np.log10(abs(analog_bell(f[i],200,.9007,-18))):7.2f}"
    print(row)
# -9 dB crossings and min, on a fine log interpolated (coherent bins only, smoothed)
print()
for name in ('MQ5', 'PQ4'):
    for ch in (0, 1):
        f, H, C = res[(name, ch)]
        m = (f > 30) & (f < 2000)
        g = 20 * np.log10(np.abs(H[m])); ff = f[m]
        k = np.argmin(g); fmin, gmin = ff[k], g[k]
        lo = ff[:k][np.argmin(abs(g[:k] - gmin / 2))]; hi = ff[k:][np.argmin(abs(g[k:] - gmin / 2))]
        print(f"{name} ch{ch}: min {gmin:6.2f} dB @ {fmin:6.1f} Hz; half-depth ({gmin/2:.2f} dB) at {lo:6.1f} / {hi:6.1f} Hz -> Qe={np.sqrt(lo*hi)/(hi-lo):.3f}; mean coh 30-2k {C[(f>30)&(f<2000)].mean():.3f}")
# fit: best analog bell (f0,Q,gain) per plugin, 40-2000 Hz, coherence weighted
from scipy.optimize import least_squares
for name in ('MQ5', 'PQ4'):
    f, H, C = res[(name, 0)]; f2, H2, C2 = res[(name, 1)]
    m = (f > 40) & (f < 2000)
    def r(p):
        tgt = 20 * np.log10(np.abs(analog_bell(f[m], p[0], p[1], p[2]))) + p[3]
        return np.concatenate([(20*np.log10(np.abs(H[m])) - tgt) * C[m], (20*np.log10(np.abs(H2[m])) - tgt) * C2[m]])
    s = least_squares(r, [200, .7, -18, 0])
    print(f"{name}: best-fit analog RBJ-type bell f0={s.x[0]:.1f} Hz Q={s.x[1]:.3f} gain={s.x[2]:.2f} dB offset={s.x[3]:+.2f} dB, rms resid {np.sqrt(np.mean(s.fun**2)):.3f} dB")
np.savez('/tmp/claude-0/s/602840668772/scratchpad/owner_tf.npz', **{f"{k[0]}_{k[1]}": np.stack([v[0], v[1].real, v[1].imag, v[2]]) for k, v in res.items()})
