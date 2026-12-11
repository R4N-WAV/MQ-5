"""Figure: owner's -18 dB/200 Hz/Q .7 case. Transfer vs dry of the FL renders and the headless candidate."""
import sys, numpy as np, soundfile as sf, matplotlib
matplotlib.use('Agg'); import matplotlib.pyplot as plt
from scipy import signal
U, S, out = sys.argv[1], sys.argv[2], sys.argv[3]
dry, fs = sf.read(U + '/97d2783d-piano_dry.wav', always_2d=True)
def tf(y):
    n = min(len(y), len(dry)); f, Sxy = signal.csd(dry[:n, 0], y[:n, 0], fs, nperseg=1 << 15); _, Sxx = signal.welch(dry[:n, 0], fs, nperseg=1 << 15)
    return f, Sxy / Sxx
curves = [('MQ-5 beta.2 (R4N FL render)', sf.read(U + '/6c4e607d-piano_-18dB__200hz__0.7q_MQ-5.wav', always_2d=True)[0], '#e0e0e0', '-'),
          ('Pro-Q 4 Warm / Zero Latency (R4N render)', sf.read(U + '/3574fb85-piano_-18dB__200hz__0.7q_PRO-Q4.wav', always_2d=True)[0], '#ff9a3c', '-'),
          ('MQ-5 0.3.0-beta.1 (headless render, same dry file)', sf.read(S + '/piano_cand.wav', always_2d=True)[0], '#5ab4ff', '--')]
fig, ax = plt.subplots(2, 1, figsize=(11, 7.5), sharex=True, gridspec_kw={'height_ratios': [2, 1]})
fig.patch.set_facecolor('#111214')
for a in ax:
    a.set_facecolor('#0b0b0c'); a.tick_params(colors='#b8bac0'); a.grid(True, which='both', color='#2a2b2f', lw=.6)
    for s in a.spines.values(): s.set_color('#3a3b40')
for name, y, c, ls in curves:
    f, H = tf(y); m = (f > 20) & (f < 20000)
    off = 0.56 if 'Pro-Q' in name else 0.0
    ax[0].semilogx(f[m], 20 * np.log10(np.abs(H[m])) - off, color=c, ls=ls, lw=1.8, label=name + (' (Warm level offset -0.56 dB removed)' if off else ''))
    ax[1].semilogx(f[m], np.degrees(np.angle(H[m] * np.exp(2j * np.pi * f[m] * 0.4 / fs))), color=c, ls=ls, lw=1.5)
ax[0].set_ylim(-20, 2); ax[0].set_ylabel('gain vs dry (dB)', color='#d0d2d8')
ax[1].set_ylabel('phase (deg)', color='#d0d2d8'); ax[1].set_xlabel('frequency (Hz)', color='#d0d2d8'); ax[1].set_ylim(-80, 80)
ax[0].axhline(-9, color='#555', lw=.8, ls=':'); ax[0].text(25, -8.6, '-9 dB (half depth)', color='#888', fontsize=9)
ax[0].legend(facecolor='#18191c', edgecolor='#333', labelcolor='#e0e0e0', fontsize=9, loc='lower right')
ax[0].set_title('R4N case: piano, bell -18 dB / 200 Hz / Q 0.7', color='#f0f0f0')
plt.tight_layout(); plt.savefig(out, dpi=110, facecolor=fig.get_facecolor())
print('wrote', out)
