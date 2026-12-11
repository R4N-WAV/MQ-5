"""Score bell-law candidates at the owner's setting (-18 dB, 200 Hz, Q .7) against the measured renders."""
import numpy as np
d = np.load('/tmp/claude-0/s/602840668772/scratchpad/owner_tf.npz')
def bell(f, f0, Qe, g):
    A = 10 ** (g / 40); s = 1j * f / f0
    return (1 + s * A / Qe + s * s) / (1 + s / (A * Qe) + s * s)
def Qe_law(q, dB, beta, c=1.0):
    w = (q - .2) / 4.8; return c * (q + beta * q * (1 - w) * (dB / 18) ** 2)
f, Hr, Hi, C = d['PQ4_0']; f2, H2r, H2i, _ = d['PQ4_1']
m = (f >= 60) & (f <= 700)
pq = 0.5 * (20 * np.log10(np.abs(Hr + 1j * Hi)) + 20 * np.log10(np.abs(H2r + 1j * H2i)))
off = 0.56  # Pro-Q Warm broadband level offset measured by the fit (removed so only shape is compared)
f_, Mr, Mi, _ = d['MQ5_0']; mq = 20 * np.log10(np.abs(Mr + 1j * Mi))
print(f"measured MQ-5 (beta.2) vs Pro-Q (offset removed): rms {np.sqrt(np.mean((mq[m]-(pq[m]-off))**2)):.3f} dB")
for name, Qe in [("beta.2 law (beta=.32)", Qe_law(.7, -18, .32)), ("beta=.16", Qe_law(.7, -18, .16)),
                 ("beta=0 (fixed physical Q)", Qe_law(.7, -18, 0)), ("beta=0, Qe=q/sqrt2", Qe_law(.7, -18, 0, 1/np.sqrt(2)))]:
    g = 20 * np.log10(np.abs(bell(f[m], 200, Qe, -18)))
    e = g - (pq[m] - off)
    fl = 200 * (np.sqrt(4 + 1 / Qe**2) - 1 / Qe) / 2; fh = 200 * (np.sqrt(4 + 1 / Qe**2) + 1 / Qe) / 2
    print(f"{name:28s} Qe={Qe:.4f}  rms {np.sqrt(np.mean(e**2)):.3f} dB, max {abs(e).max():.3f} dB; -9 dB edges {fl:6.1f}/{fh:6.1f} Hz; "
          f"gain @100/400 {20*np.log10(abs(bell(100,200,Qe,-18))):.2f}/{20*np.log10(abs(bell(400,200,Qe,-18))):.2f} dB")
