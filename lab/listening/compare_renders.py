"""Compare headless renders with the owner's FL renders: null depth vs FL MQ-5, transfer vs dry, shape vs Pro-Q."""
import sys, numpy as np, soundfile as sf
from scipy import signal
U, S = sys.argv[1], sys.argv[2]
dry, fs = sf.read(U + '/97d2783d-piano_dry.wav', always_2d=True)
flmq, _ = sf.read(U + '/6c4e607d-piano_-18dB__200hz__0.7q_MQ-5.wav', always_2d=True)
pq, _ = sf.read(U + '/3574fb85-piano_-18dB__200hz__0.7q_PRO-Q4.wav', always_2d=True)
def tf(x, y, nper=1 << 15):
    n = min(len(x), len(y)); x, y = x[:n], y[:n]
    f, Sxy = signal.csd(x, y, fs, nperseg=nper); _, Sxx = signal.welch(x, fs, nperseg=nper); return f, Sxy / Sxx
for name in sys.argv[3:]:
    y, _ = sf.read(f"{S}/piano_{name}.wav", always_2d=True)
    n = min(len(y), len(flmq))
    e = y[:n] - flmq[:n]
    print(f"[{name}] residual vs owner's FL MQ-5 render: {10*np.log10(np.sum(e**2)/np.sum(flmq[:n]**2)):7.2f} dB rel. (peak diff {20*np.log10(np.abs(e).max()):.1f} dBFS)")
    f, H = tf(dry[:, 0], y[:, 0]); _, Hp = tf(dry[:, 0], pq[:, 0])
    m = (f >= 60) & (f <= 700)
    g, gp = 20 * np.log10(np.abs(H)), 20 * np.log10(np.abs(Hp)) - 0.56
    print(f"[{name}] gain @100/200/400 Hz: " + " / ".join(f"{g[np.argmin(abs(f-p))]:.2f}" for p in (100, 200, 400)) +
          f" dB;  shape vs Pro-Q (Warm offset removed) 60-700 Hz rms {np.sqrt(np.mean((g[m]-gp[m])**2)):.3f} dB, max {np.abs(g[m]-gp[m]).max():.3f} dB")
