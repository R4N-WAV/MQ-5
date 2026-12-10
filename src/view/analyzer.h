#pragma once
// D13.1 spectrum analysis and display mapping. View-side only (worker thread); never touches audio.
// Allocation in configure(); analyze() is allocation-free.
#include <complex>
#include <vector>

namespace mq5::view {
/// In-place radix-2 complex FFT (N power of two). Twiddles precomputed.
class Fft {
public:
    void configure(int n);
    void forward(std::complex<double>* x) const noexcept;
    int size() const noexcept { return n_; }
private:
    int n_{0}; std::vector<std::complex<double>> tw_; std::vector<int> rev_;
};

/// Periodic Hann w[n]=.5-.5cos(2 pi n/N).
std::vector<double> hann(int n);

/// One analysis resolution: stereo powers averaged (never complex channels).
struct Band {
    int N{0}; double hopMs{8};
    Fft fft; std::vector<double> win; double sumW{0}, sumW2{0};
    std::vector<std::complex<double>> bufL, bufR;
    std::vector<double> pk;       // peak-calibrated amplitude^2 per bin (coherent tone): (2|X|/sum w)^2 averaged L/R
};

class SpectrumAnalyzer {
public:
    /// rate: host rate F. Window lengths 8192/2048/1024 at 48 kHz scaled by F/48000 to a power of two (cap 32768).
    void configure(double rate, int pixelWidth);
    /// Feed interleaved L/R frames (from the engine tap).
    void push(const float* lr, int frames);
    /// Recompute all resolutions from the latest history and update display levels (dBFS, peak-calibrated).
    void analyze(double elapsedSeconds);
    const std::vector<double>& displayDb() const noexcept { return disp_; }
    /// Pixel column x -> frequency on the log grid 10 Hz .. min(24 kHz, .475F).
    double freqAt(int x) const noexcept;
    int windowLength(int k) const noexcept { return bands_[size_t(k)].N; }
    /// Direct (non-display) single-band peak amplitude at bin k for tests.
    double binAmplitude(int band, int k) const noexcept;
    double rate() const noexcept { return F_; }
private:
    double F_{48000}; int W_{1024}; double fmax_{24000};
    Band bands_[3];
    std::vector<float> histL_, histR_; int histPos_{0}; int histLen_{0};
    std::vector<double> disp_, target_;
};

/// EQ display mapping (D13.1): y/H = .5 - dB/(2 range), x/W = ln(f/10)/ln(fmax/10).
inline double eqY(double db, double range) noexcept { return 0.5 - db / (2.0 * range); }
double eqX(double f, double fmax) noexcept;
} // namespace mq5::view
