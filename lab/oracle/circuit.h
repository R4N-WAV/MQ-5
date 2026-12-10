#pragma once
// Independent dimensional circuit oracles (D03.4). Long double, generic Newton
// on the full unknown vector; no reuse of the normalized production algebra.
#include <cmath>

namespace mq5lab {
using ld = long double;

/// Magnetizing branch: unknowns (v, i, lambda); residuals
///  r1 = v + Rs i - V0 x
///  r2 = i - V0 phi(Rs lambda/(L V0))/Rs,  phi(u)=u+beta u^3
///  r3 = lambda - lambda_prev - (v+v_prev)/(2R)
struct MagneticMNA {
    ld Rs, L, V0, beta, R;
    ld v{}, i{}, lam{}, vlin{}, lamlin{}; // nonlinear branch and linear comparison
    ld xprev{};
    MagneticMNA(ld Rs_, ld L_, ld V0_, ld beta_, ld R_) : Rs(Rs_), L(L_), V0(V0_), beta(beta_), R(R_) {}
    ld phi(ld u) const { return u + beta * u * u * u; }
    ld dphi(ld u) const { return 1 + 3 * beta * u * u; }
    void solve(ld x, ld& vv, ld& ii, ld& ll, ld vprev, ld lprev, bool linear) {
        ld V = vv, I = ii, Lm = ll;
        for (int it = 0; it < 60; ++it) {
            const ld u = Rs * Lm / (L * V0);
            const ld ph = linear ? u : phi(u), dph = linear ? 1 : dphi(u);
            const ld r1 = V + Rs * I - V0 * x;
            const ld r2 = I - V0 * ph / Rs;
            const ld r3 = Lm - lprev - (V + vprev) / (2 * R);
            // Jacobian rows: [dV dI dL]
            const ld J11 = 1, J12 = Rs, J13 = 0;
            const ld J21 = 0, J22 = 1, J23 = -V0 * dph * (Rs / (L * V0)) / Rs;
            const ld J31 = -1 / (2 * R), J32 = 0, J33 = 1;
            // Solve 3x3 by Cramer
            const ld det = J11 * (J22 * J33 - J23 * J32) - J12 * (J21 * J33 - J23 * J31) + J13 * (J21 * J32 - J22 * J31);
            const ld b1 = -r1, b2 = -r2, b3 = -r3;
            const ld dV = (b1 * (J22 * J33 - J23 * J32) - J12 * (b2 * J33 - J23 * b3) + J13 * (b2 * J32 - J22 * b3)) / det;
            const ld dI = (J11 * (b2 * J33 - J23 * b3) - b1 * (J21 * J33 - J23 * J31) + J13 * (J21 * b3 - b2 * J31)) / det;
            const ld dL = (J11 * (J22 * b3 - b2 * J32) - J12 * (J21 * b3 - b2 * J31) + b1 * (J21 * J32 - J22 * J31)) / det;
            V += dV; I += dI; Lm += dL;
            if (std::fabs((double)dV) < 1e-18 * (1 + std::fabs((double)V)) && std::fabs((double)dL) < 1e-24 + 1e-18 * std::fabs((double)Lm)) break;
        }
        vv = V; ii = I; ll = Lm;
    }
    /// Returns normalized output y = x + m (z - phi(u)) expressed via terminal voltages:
    /// x - phi(u) = v/V0 and x - z = vlin/V0, so z - phi(u) = (v - vlin)/V0.
    ld tick(ld x, ld m) {
        ld v2 = v, i2 = i, l2 = lam;
        solve(x, v2, i2, l2, v, lam, false);
        ld vl = vlin, il = 0, ll = lamlin;
        solve(x, vl, il, ll, vlin, lamlin, true);
        v = v2; i = i2; lam = l2; vlin = vl; lamlin = ll;
        return x + m * (v - vlin) / V0;
    }
};

/// Triode stage: I = K [max(Vg + Vp/mu,0)]^1.5, Vp = B - Rp I. Solve (I, Vp) jointly.
struct TriodeStage {
    ld mu, Rp, B, K, E0, I0, Vg0, s, rho;
    TriodeStage(ld mu_, ld Rp_, ld I0_, ld E0_, ld B_, ld s_) : mu(mu_), Rp(Rp_), B(B_), E0(E0_), I0(I0_), s(s_) {
        K = I0 / std::pow(E0, (ld)1.5);
        rho = Rp * I0 / (mu * E0);
        // bias: E0 = Vg0 + (B - Rp I0)/mu
        Vg0 = E0 - (B - Rp * I0) / mu;
    }
    /// Returns normalized polarity-corrected current deviation T(x).
    ld T(ld x) const {
        const ld Vg = Vg0 + s * x * E0;
        ld I = I0, Vp = B - Rp * I0;
        for (int it = 0; it < 200; ++it) {
            const ld E = Vg + Vp / mu;
            const ld Ep = E > 0 ? E : 0;
            const ld f1 = I - K * std::pow(Ep, (ld)1.5);
            const ld f2 = Vp - B + Rp * I;
            const ld dE = E > 0 ? 1.5L * K * std::sqrt(E) / mu : 0;
            // J = [[1, -dE],[Rp, 1]]
            const ld det = 1 + dE * Rp;
            const ld dI = (-f1 + dE * -f2) / det;
            const ld dVp = (-f2 - Rp * dI);
            I += dI; Vp += dVp;
            if (std::fabs((double)dI) < 1e-22 && std::fabs((double)dVp) < 1e-15) break;
        }
        // p^1.5 = I/I0
        return (I / I0 - 1) * (1 + 1.5L * rho) / (1.5L * s);
    }
};
} // namespace mq5lab
