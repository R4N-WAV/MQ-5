// MQ-5 editor for Windows (0.3.0): one landscape panel, resizable from its corner.
//
// Layout (design units; 1 unit = 1 logical px at the default 1260-px width, the width of beta.2's largest Scale):
//   top strip      MQ-5, Input, Output, Auto Gain, Bypass, one A/B bank toggle, Copy, preset browser, meters,
//                  display range, Spectrum (all globals live here, in both views)
//   display        wide passive plot: gray output spectrum and ONE EQ stroke whose colour follows the creative
//                  bands' selected regions (no hit targets on the plot)
//   hardware       five equal band groups: four-detent mode lever and a white square settings key in a header lane,
//                  then Amount (upper left), Frequency (middle right) and Q (lower left) as equal dials with readouts
//
// Rendering: cached GDI DIB layers (static panel, top strip, one per band) composed by BitBlt; only the layers whose
// parameters changed are redrawn, and repaints are coalesced to a ~60 Hz timer. The spectrum analysis runs on a
// worker thread and hands finished frames to the UI thread; the audio thread only writes the live rings.
// Every control is bound to a parameter by its stable ParamID; edits go through beginEdit/performEdit/endEdit.
#include "vst3/mq5_editor.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <shlobj.h>

#include <algorithm>
namespace Gdiplus { using std::max; using std::min; }
#include <gdiplus.h>

#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "engine/param_text.h"
#include "engine/params.h"
#include "engine/state.h"
#include "math/transfer.h"
#include "pluginterfaces/base/keycodes.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "public.sdk/source/common/pluginview.h"
#include "view/analyzer.h"
#include "view/response.h"
#include "vst3/mq5_controller.h"
#include "vst3/mq5_ui_resources.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
namespace G = Gdiplus;

namespace mq5vst {
namespace {

// ------------------------------------------------------------------ design geometry
constexpr double kW = 1260;                       // design width (old maximum Scale: 900 x 1.4)
constexpr double kTopH = 64;                      // top strip
constexpr double kDispY0 = 72, kDispY1 = 432;     // display plane (expanded view)
constexpr double kHwH = 330;                      // hardware section
constexpr double kHExpanded = kDispY1 + 8 + kHwH; // 770
constexpr double kHCompact = kTopH + 8 + kHwH;    // 402
constexpr double kCellW = kW / 5;
constexpr double kHeaderH = 78;                   // header lane (lever + settings key)
constexpr double kKnobD = 76;                     // equal visible dial diameter (matches the rendered dial)
constexpr double kLeverX = 80, kLeverY = 54, kKeyX = 214, kKeyY = 44, kKeyS = 30;
constexpr double kAmtX = 72, kAmtY = kHeaderH + 0.23 * (kHwH - kHeaderH);
constexpr double kFrqX = 178, kFrqY = kHeaderH + 0.48 * (kHwH - kHeaderH);
constexpr double kQX = 72, kQY = kHeaderH + 0.73 * (kHwH - kHeaderH);
constexpr double kMinW = 1000, kMaxW = 2520;      // logical width limits (text never below ~16 px values)
constexpr double kOvS = 288;                      // square settings panel (D10)
constexpr double kPi = 3.14159265358979323846;
constexpr double kDragFull = 600.0;               // px of vertical travel for a full sweep at the default size
constexpr double kDetentPx = 18.0, kDetentHyst = 2.5;
constexpr double kLeverAngles[4] = {-80, -28, 28, 80};   // EQ PUMP COMP CLIP, degrees from straight up
constexpr double kLabelRX = 60, kLabelRY = 44;            // detent label ellipse
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kMsgLocate = WM_APP + 7;           // test hook: centre of a control, (x | y << 16) in client px
constexpr UINT kMsgStats = WM_APP + 8;            // test hook: pointer to FrameStats
constexpr UINT kMsgCapSize = WM_APP + 9;          // deferred: fit a first-launch size to the monitor work area
constexpr UINT kMsgFrame = WM_APP + 10;           // frame clock tick
constexpr const wchar_t* kClassName = L"R4N_MQ5_EditorWindow_030";

// ------------------------------------------------------------------ colours
const G::Color kPanel(255, 13, 13, 14), kPlate(255, 19, 19, 21), kHair(255, 44, 44, 48), kDispBg(255, 7, 7, 8);
const G::Color kInk(255, 214, 216, 220), kInkDim(255, 128, 130, 136), kInkFaint(255, 78, 80, 86), kWhite(255, 244, 246, 250);
const G::Color kPump(255, 255, 170, 60), kComp(255, 96, 182, 255), kExpand(255, 125, 220, 140);
const G::Color kClip(255, 255, 92, 84), kDeclip(255, 200, 150, 255), kNeutral(255, 236, 238, 242);
// live "hardware" light: LCD characters behind smoked glass, LEDs, legends lit on caps
const G::Color kLcd(255, 236, 234, 224), kLcdDim(255, 132, 132, 128), kLcdFaint(255, 70, 70, 68), kLegend(255, 214, 212, 204);
const G::Color kLedWhite(255, 244, 246, 255), kLedRed(255, 255, 72, 56), kLedDim(255, 90, 90, 92);
// the screen: an emissive panel on true black
const G::Color kScrBlack(255, 1, 1, 2), kScrText(255, 150, 156, 168), kScrTextDim(255, 92, 97, 108);
const wchar_t* const kModeNames[4] = {L"EQ", L"PUMP", L"COMP", L"CLIP"};

double sqr(double x) { return x * x; }
std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(std::max(0, n)), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(std::max(0, n)), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::wstring minusSign(std::wstring s) { for (auto& c : s) if (c == L'-') c = 0x2212; return s; }
G::Color withA(const G::Color& c, int a) { return G::Color(BYTE(std::clamp(a, 0, 255)), c.GetR(), c.GetG(), c.GetB()); }
double toLin(double c) { c /= 255.0; return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }
BYTE toSrgb(double l) { l = std::clamp(l, 0.0, 1.0); const double c = l <= 0.0031308 ? 12.92 * l : 1.055 * std::pow(l, 1 / 2.4) - 0.055; return BYTE(std::lround(c * 255)); }
double smooth3(double t) { t = std::clamp(t, 0.0, 1.0); return t * t * (3 - 2 * t); }

// ------------------------------------------------------------------ GDI DIB layer
struct Dib {
    HDC dc = nullptr; HBITMAP bmp = nullptr; HGDIOBJ old = nullptr; void* bits = nullptr; int w = 0, h = 0;
    bool create(int W, int H) {
        destroy();
        if (W <= 0 || H <= 0) return false;
        BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        dc = CreateCompatibleDC(nullptr);
        bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bmp) { DeleteDC(dc); dc = nullptr; return false; }
        old = SelectObject(dc, bmp); w = W; h = H;
        return true;
    }
    void destroy() {
        if (dc) { SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc); }
        dc = nullptr; bmp = nullptr; bits = nullptr; w = h = 0;
    }
    ~Dib() { destroy(); }
};

// ------------------------------------------------------------------ shared assets (one decode per process)
struct Strip { std::unique_ptr<G::Bitmap> src; int cell = 0, frames = 0; };
struct Assets { ULONG_PTR token = 0; int users = 0; bool ok = false; std::unique_ptr<G::Bitmap> panel, glass; Strip knob, io, lever, key, toggle; } gA;

HINSTANCE moduleInstance() {
    HMODULE h = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&moduleInstance), &h);
    return h;
}
std::unique_ptr<G::Bitmap> loadPng(int id) {
    HINSTANCE inst = moduleInstance();
    HRSRC r = FindResourceW(inst, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10) /*RT_RCDATA*/);
    if (!r) return nullptr;
    const DWORD n = SizeofResource(inst, r);
    const void* p = LockResource(LoadResource(inst, r));
    if (!p || !n) return nullptr;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, n);
    if (!mem) return nullptr;
    std::memcpy(GlobalLock(mem), p, n); GlobalUnlock(mem);
    IStream* stream = nullptr;
    if (CreateStreamOnHGlobal(mem, TRUE, &stream) != S_OK) { GlobalFree(mem); return nullptr; }
    std::unique_ptr<G::Bitmap> raw(G::Bitmap::FromStream(stream));
    std::unique_ptr<G::Bitmap> out;
    if (raw && raw->GetLastStatus() == G::Ok) {
        out = std::make_unique<G::Bitmap>(int(raw->GetWidth()), int(raw->GetHeight()), PixelFormat32bppPARGB);
        G::Graphics g(out.get());
        g.SetCompositingMode(G::CompositingModeSourceCopy);
        g.DrawImage(raw.get(), 0, 0, int(raw->GetWidth()), int(raw->GetHeight()));
    }
    raw.reset();
    stream->Release();
    return out && out->GetLastStatus() == G::Ok ? std::move(out) : nullptr;
}
bool loadStrip(Strip& s, int id) {
    s.src = loadPng(id);
    if (!s.src) return false;
    s.cell = int(s.src->GetWidth());
    s.frames = s.cell > 0 ? int(s.src->GetHeight()) / s.cell : 0;
    return s.frames > 0;
}
bool acquireAssets() {
    if (gA.users++ > 0) return gA.ok;
    G::GdiplusStartupInput in;
    if (G::GdiplusStartup(&gA.token, &in, nullptr) != G::Ok) { gA.token = 0; gA.ok = false; return false; }
    // the original faceted dark dial (one strip for all three band dials: equal size) and the trim dial
    gA.panel = loadPng(IDR_MQ5_PANEL); gA.glass = loadPng(IDR_MQ5_GLASS);
    gA.ok = gA.panel && loadStrip(gA.knob, IDR_MQ5_KNOB) && loadStrip(gA.io, IDR_MQ5_IO) && loadStrip(gA.lever, IDR_MQ5_LEVER) &&
            loadStrip(gA.key, IDR_MQ5_KEY) && loadStrip(gA.toggle, IDR_MQ5_TOGGLE);
    return gA.ok;
}
void releaseAssets() {
    if (gA.users <= 0 || --gA.users > 0) return;
    gA.panel.reset(); gA.glass.reset();
    for (Strip* s : {&gA.knob, &gA.io, &gA.lever, &gA.key, &gA.toggle}) { s->src.reset(); s->cell = s->frames = 0; }
    if (gA.token) G::GdiplusShutdown(gA.token);
    gA.token = 0; gA.ok = false;
}
// Visible dial diameter as a fraction of a strip cell (the cells carry shadow margin).
constexpr double kStripDialFrac = 0.42;   // rendered dial cells leave room for soft contact shadows

struct ScaledStrip {
    const Strip* s = nullptr; int cell = 0; std::vector<std::unique_ptr<G::Bitmap>> f;
    void reset(const Strip* src, int px) { s = src; cell = std::max(1, px); f.clear(); f.resize(size_t(src->frames)); }
    G::Bitmap* frame(int i) {
        i = std::clamp(i, 0, s->frames - 1);
        auto& b = f[size_t(i)];
        if (!b) {
            b = std::make_unique<G::Bitmap>(cell, cell, PixelFormat32bppPARGB);
            G::Graphics g(b.get());
            g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
            g.SetPixelOffsetMode(G::PixelOffsetModeHighQuality);
            g.SetCompositingMode(G::CompositingModeSourceCopy);
            G::ImageAttributes ia; ia.SetWrapMode(G::WrapModeTileFlipXY);
            g.DrawImage(s->src.get(), G::Rect(0, 0, cell, cell), 0, i * s->cell, s->cell, s->cell, G::UnitPixel, &ia);
        }
        return b.get();
    }
};

// ------------------------------------------------------------------ spectrum worker (UI side; never the audio thread)
struct SpecFrame {
    std::vector<float> pre, post, freq;   // display dBFS per analyzer column and its frequency
    float peak[4]{};                      // in L/R, out L/R since the previous frame (linear)
    uint32_t gen = 0;
    bool audio = false;
};
class SpectrumWorker {
public:
    void start(std::shared_ptr<LiveLink> l) {
        stop();
        link_ = std::move(l);
        if (!link_) return;
        run_.store(true);
        th_ = std::thread([this] { loop(); });
    }
    void stop() {
        run_.store(false);
        if (th_.joinable()) th_.join();
        link_.reset();
    }
    ~SpectrumWorker() { stop(); }
    void setColumns(int c) { cols_.store(std::clamp(c, 64, 4096)); }
    void setAnalyze(bool on) { analyze_.store(on); }
    /// UI thread: copy the newest finished frame if there is one.
    bool take(SpecFrame& out, uint32_t have) {
        std::lock_guard<std::mutex> g(m_);
        if (frame_.gen == have) return false;
        out.pre = frame_.pre; out.post = frame_.post; out.freq = frame_.freq; out.gen = frame_.gen; out.audio = frame_.audio;
        for (int i = 0; i < 4; ++i) { out.peak[i] = frame_.peak[i]; frame_.peak[i] = 0; }
        return true;
    }
    std::atomic<uint64_t> analyses{0};
private:
    void loop() {
        mq5::view::SpectrumAnalyzer pre, post;
        double rate = 0; int cols = 0;
        uint32_t rdPre = link_->pre.w.load(), rdPost = link_->post.w.load(), lastBlocks = link_->blocks.load();
        std::vector<float> buf;
        LARGE_INTEGER fq, t0, t1; QueryPerformanceFrequency(&fq); QueryPerformanceCounter(&t0);
        double silentFor = 10.0;
        HANDLE tmr = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /*high resolution*/, TIMER_ALL_ACCESS);
        while (run_.load()) {
            LARGE_INTEGER due; due.QuadPart = -100000;   // 10 ms
            if (tmr && SetWaitableTimer(tmr, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(tmr, 50); else Sleep(10);
            QueryPerformanceCounter(&t1);
            const double dt = std::clamp(double(t1.QuadPart - t0.QuadPart) / double(fq.QuadPart), 0.001, 0.25);
            t0 = t1;
            const double r = link_->rate.load();
            const int c = cols_.load();
            if (r != rate || c != cols) { pre.configure(r, c); post.configure(r, c); rate = r; cols = c; }
            const uint32_t blocks = link_->blocks.load(std::memory_order_relaxed);
            const bool running = blocks != lastBlocks;
            lastBlocks = blocks;
            float pk[4] = {0, 0, 0, 0};
            auto feed = [&](LiveRing& ring, uint32_t& rd, mq5::view::SpectrumAnalyzer& an, int o) {
                const int n = ring.read(rd, buf);
                for (int i = 0; i < n; ++i) { pk[o] = std::max(pk[o], std::fabs(buf[size_t(2 * i)])); pk[o + 1] = std::max(pk[o + 1], std::fabs(buf[size_t(2 * i + 1)])); }
                if (n > 0 && analyze_.load()) an.push(buf.data(), n);
                return n;
            };
            int got = 0;
            if (running) { got += feed(link_->pre, rdPre, pre, 0); got += feed(link_->post, rdPost, post, 2); silentFor = 0; }
            else silentFor += dt;
            const bool doFft = analyze_.load() && silentFor < 3.0;
            if (doFft && !running) {   // transport stopped: let the display fall away smoothly
                buf.assign(size_t(std::lround(rate * dt)) * 2, 0.0f);
                pre.push(buf.data(), int(buf.size() / 2)); post.push(buf.data(), int(buf.size() / 2));
            }
            if (doFft) { pre.analyze(dt); post.analyze(dt); analyses.fetch_add(1, std::memory_order_relaxed); }
            std::lock_guard<std::mutex> g(m_);
            for (int i = 0; i < 4; ++i) frame_.peak[i] = std::max(frame_.peak[i], pk[i]);
            if (doFft) {
                const auto& a = pre.displayDb(); const auto& b = post.displayDb();
                frame_.pre.assign(a.begin(), a.end()); frame_.post.assign(b.begin(), b.end());
                frame_.freq.resize(a.size());
                for (size_t i = 0; i < a.size(); ++i) frame_.freq[i] = float(pre.freqAt(int(i)));
            } else if (!frame_.pre.empty() && silentFor >= 3.0) { frame_.pre.clear(); frame_.post.clear(); }
            frame_.audio = silentFor < 3.0;
            ++frame_.gen;
            (void)got;
        }
        if (tmr) CloseHandle(tmr);
    }
    std::shared_ptr<LiveLink> link_;
    std::thread th_;
    std::atomic<bool> run_{false}, analyze_{true};
    std::atomic<int> cols_{1024};
    std::mutex m_;
    SpecFrame frame_;
};

// ------------------------------------------------------------------ frame clock (S4): one tick per display refresh
// A small thread waits for the compositor (DwmFlush, i.e. the next vblank) and posts one tick to the editor; without
// composition it falls back to a high-resolution 60 Hz waitable timer. At most one tick is ever queued.
class FrameClock {
public:
    void start(HWND target, UINT msg) {
        stop();
        target_ = target; msg_ = msg; run_.store(true); queued_.store(false);
        th_ = std::thread([this] { loop(); });
    }
    void stop() { run_.store(false); if (th_.joinable()) th_.join(); }
    void ack() { queued_.store(false); }
    ~FrameClock() { stop(); }
    std::atomic<int> usingDwm{-1};
private:
    void loop() {
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        using FlushFn = HRESULT(WINAPI*)();
        auto flush = dwm ? reinterpret_cast<FlushFn>(reinterpret_cast<void*>(GetProcAddress(dwm, "DwmFlush"))) : nullptr;
        HANDLE tmr = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /*CREATE_WAITABLE_TIMER_HIGH_RESOLUTION*/, TIMER_ALL_ACCESS);
        if (!tmr) tmr = CreateWaitableTimerW(nullptr, FALSE, nullptr);
        LARGE_INTEGER fq, t0, t1; QueryPerformanceFrequency(&fq);
        int fastFlushes = 0;
        while (run_.load()) {
            bool waited = false;
            if (flush && fastFlushes < 8) {
                QueryPerformanceCounter(&t0);
                const HRESULT hr = flush();
                QueryPerformanceCounter(&t1);
                const double ms = double(t1.QuadPart - t0.QuadPart) * 1000.0 / double(fq.QuadPart);
                if (SUCCEEDED(hr) && ms > 2.0) { waited = true; fastFlushes = 0; usingDwm.store(1); }
                else ++fastFlushes;   // composition off or not pacing: use the timer
            }
            if (!waited) {
                usingDwm.store(0);
                LARGE_INTEGER due; due.QuadPart = -166667;   // 16.67 ms in 100 ns units
                if (tmr && SetWaitableTimer(tmr, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(tmr, 100); else Sleep(16);
            }
            if (!queued_.exchange(true)) PostMessageW(target_, msg_, 0, 0);
        }
        if (tmr) CloseHandle(tmr);
        if (dwm) FreeLibrary(dwm);
    }
    HWND target_ = nullptr; UINT msg_ = 0;
    std::thread th_;
    std::atomic<bool> run_{false}, queued_{false};
};

// ------------------------------------------------------------------ presets (non-RT, UI thread on demand)
struct PresetEntry { mq5::Preset p; std::wstring path; bool user = false; };
std::wstring userPresetDir() {
    PWSTR docs = nullptr;
    std::wstring d;
    if (SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs) == S_OK && docs) d = docs;
    if (docs) CoTaskMemFree(docs);
    if (d.empty()) return {};
    return d + L"\\R4N\\MQ-5\\Presets";
}
bool ensureDir(const std::wstring& path) {
    size_t pos = 0;
    while ((pos = path.find(L'\\', pos + 1)) != std::wstring::npos) CreateDirectoryW(path.substr(0, pos).c_str(), nullptr);
    CreateDirectoryW(path.c_str(), nullptr);
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
bool readAllW(const std::wstring& path, std::vector<uint8_t>& out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{}; GetFileSizeEx(f, &sz);
    bool ok = sz.QuadPart > 0 && sz.QuadPart < (1 << 21);
    if (ok) {
        out.resize(size_t(sz.QuadPart));
        DWORD got = 0;
        ok = ReadFile(f, out.data(), DWORD(out.size()), &got, nullptr) && got == out.size();
    }
    CloseHandle(f);
    return ok;
}
bool writeAllW(const std::wstring& path, const std::vector<uint8_t>& bytes) {
    const std::wstring tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const bool ok = WriteFile(f, bytes.data(), DWORD(bytes.size()), &put, nullptr) && put == bytes.size() && FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok) { DeleteFileW(tmp.c_str()); return false; }
    return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

// ------------------------------------------------------------------ frame statistics (S4 instrumentation)
struct FrameStats {
    static constexpr int kN = 4096;
    int count = 0;                    // paints recorded (ring index = count % kN)
    double intervalMs[kN]{};          // time since the previous paint
    double paintMs[kN]{};             // paint duration
    int layerRedraws = 0, fullRedraws = 0, displayFrames = 0;
    int ticks = 0;                    // frame-clock ticks handled (ring index = ticks % kN)
    double tickMs[kN]{};              // interval between frame-clock ticks
    int clockMode = -1;               // 1 = compositor (DwmFlush), 0 = high-resolution timer
    int clippedText = 0;              // readouts/legends whose text did not fit their window (must stay 0)
    wchar_t clippedWhat[4][64]{};     // the last few that did not fit: "text (needed/available px)"
};

// ------------------------------------------------------------------ editor
enum class Hit { None, Dial, Lever, LeverLabel, Key, ShapePill, Button, PresetField, PresetPrev, PresetNext, Grip,
                 OvKeySpot, OvClose, OvPower, OvDrop, OvMenu, OvKnob, OvPanel, PbGroup, PbItem, PbFav, PbSave, PbPanel };
enum class Btn { AutoGain, Bypass, AB, Copy, Range, Spectrum };
struct Target { Hit kind = Hit::None; ParamID id = 0; int band = -1; int index = 0; int count = 0; Btn btn = Btn::AutoGain; };
struct RectD { double x, y, w, h; bool in(double px, double py) const { return px >= x && px < x + w && py >= y && py < y + h; } };
struct OvItem { Hit kind; ParamID id; RectD r; int count; std::wstring label; };

constexpr struct { Btn b; double x, w; const wchar_t* label; } kTopBtns[] = {
    {Btn::AutoGain, 394, 108, L"AUTO GAIN"}, {Btn::Bypass, 508, 88, L"BYPASS"}, {Btn::AB, 602, 50, L""},
    {Btn::Copy, 658, 72, L"COPY"}, {Btn::Range, 1060, 72, L""}, {Btn::Spectrum, 1138, 114, L"SPECTRUM"}};
constexpr double kInKnobX = 128, kOutKnobX = 276, kIoD = 38;
constexpr RectD kIoWin[2] = {{160, 28, 78, 26}, {306, 28, 80, 26}};   // recessed LCD windows of the trims
constexpr RectD kPresetR{738, 16, 230, 32};
constexpr RectD kMeterR{976, 19, 80, 34};
// rendered hardware (ui/blender/panel030.py): readout windows and sprite cells, design units, cell-local
constexpr RectD kAmtWin{124, kAmtY - 34, 116, 46}, kFrqWin{12, 180, 112, 28}, kQWin{124, kQY - 14, 116, 28};
constexpr double kToggleX = 197, kToggleY = kHeaderH + 12;
constexpr double kLeverCell = 110, kKeyCell = 70, kToggleCell = 64, kLedDY = 11;

class Editor final : public CPluginView, public IPlugViewContentScaleSupport {
public:
    explicit Editor(Controller* c) : controller_(c) {
        auto& v = controller_->local.view;
        double w = 0;
        if (v.width > 0) w = v.width;                                       // saved 0.3.0 size of this instance
        else if (controller_->restoredFromProject) w = 900.0 * std::clamp(v.scale, 0.5, 2.0);   // beta.2 project: its Scale, once
        else w = kW;                                                        // fresh instance: old maximum
        logicalW_ = std::clamp(w, kMinW, kMaxW);
        ViewRect r(0, 0, physW(), physH()); setRect(r);
    }

    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) SMTG_OVERRIDE {
        return (type && strcmp(type, kPlatformTypeHWND) == 0) ? kResultTrue : kResultFalse;
    }
    tresult PLUGIN_API attached(void* parent, FIDString type) SMTG_OVERRIDE {
        if (isPlatformTypeSupported(type) != kResultTrue || !parent) return kResultFalse;
        if (!acquireAssets()) { releaseAssets(); return kResultFalse; }
        haveAssets_ = true;
        if (!registerClass()) return kResultFalse;
        hwnd_ = CreateWindowExW(0, kClassName, L"MQ-5", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_TABSTOP, 0, 0, physW(), physH(),
                                static_cast<HWND>(parent), nullptr, moduleInstance(), this);
        if (!hwnd_) { unregisterClass(); return kResultFalse; }
        relayout();
        if (controller_->live) { controller_->live->viewOn.store(true); worker_.start(controller_->live); liveLink_ = controller_->live; }
        worker_.setAnalyze(expanded());
        SetTimer(hwnd_, kTimerId, 250, nullptr);   // watchdog only; frames come from the frame clock
        clock_.start(hwnd_, kMsgFrame);
        if (controller_->local.view.width <= 0) PostMessageW(hwnd_, kMsgCapSize, 0, 0);
        return CPluginView::attached(parent, type);
    }
    tresult PLUGIN_API removed() SMTG_OVERRIDE {
        if (hwnd_) {
            KillTimer(hwnd_, kTimerId);
            clock_.stop();
            worker_.stop();
            if (controller_->live) controller_->live->viewOn.store(false);
            if (gesture_) endGesture();
            closeEdit(false);
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
            DestroyWindow(hwnd_); hwnd_ = nullptr;
            unregisterClass();
        }
        freeLayers();
        if (haveAssets_) { releaseAssets(); haveAssets_ = false; }
        return CPluginView::removed();
    }
    tresult PLUGIN_API canResize() SMTG_OVERRIDE { return kResultTrue; }
    tresult PLUGIN_API checkSizeConstraint(ViewRect* r) SMTG_OVERRIDE {
        if (!r) return kResultFalse;
        const double hs = hostScale_;
        double w = std::clamp(double(r->getWidth()) / hs, kMinW, kMaxW);
        // aspect is fixed per view: the larger of the proposed width and the width implied by the proposed height
        const double wFromH = double(r->getHeight()) / hs * kW / designH();
        if (std::fabs(wFromH - w) > 2.0 && std::fabs(double(r->getWidth()) / hs - logicalW_) < 1.0) w = std::clamp(wFromH, kMinW, kMaxW);
        r->right = r->left + int(std::lround(w * hs));
        r->bottom = r->top + int(std::lround(w * hs * designH() / kW));
        return kResultTrue;
    }
    tresult PLUGIN_API onSize(ViewRect* r) SMTG_OVERRIDE {
        if (r && r->getWidth() > 0) {
            const double w = std::clamp(double(r->getWidth()) / hostScale_, kMinW, kMaxW);
            if (std::fabs(w - logicalW_) > 0.25) { logicalW_ = w; rememberSize(); }
            if (hwnd_) {
                SetWindowPos(hwnd_, nullptr, 0, 0, r->getWidth(), r->getHeight(), SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
                relayout();
            }
        }
        return CPluginView::onSize(r);
    }
    tresult PLUGIN_API onKeyDown(char16 key, int16 keyCode, int16 mods) SMTG_OVERRIDE {
        return handleKey(keyCode, key, mods) ? kResultTrue : kResultFalse;
    }
    tresult PLUGIN_API setContentScaleFactor(ScaleFactor f) SMTG_OVERRIDE {
        if (!(f > 0.5f && f < 4.0f)) return kResultFalse;
        if (std::fabs(f - hostScale_) < 1e-4f) return kResultTrue;
        hostScale_ = f;
        requestSize(logicalW_);
        return kResultTrue;
    }

    DEFINE_INTERFACES
        DEF_INTERFACE(IPlugViewContentScaleSupport)
    END_DEFINE_INTERFACES(CPluginView)
    REFCOUNT_METHODS(CPluginView)

private:
    ~Editor() override {
        if (editFont_) DeleteObject(editFont_);
        if (editBrush_) DeleteObject(editBrush_);
    }

    // ---------------------------------------------------------------- size and mapping
    mq5::ViewState& view() { return controller_->local.view; }
    bool expanded() const { return controller_->local.view.spectrumVisible; }
    double designH() const { return expanded() ? kHExpanded : kHCompact; }
    int physW() const { return int(std::lround(logicalW_ * hostScale_)); }
    int physH() const { return int(std::lround(logicalW_ * hostScale_ * designH() / kW)); }
    double k() const { return k_; }
    double hwTop() const { return expanded() ? kDispY1 + 8 : kTopH + 8; }
    float X(double x) const { return float(x * k_); }
    float Y(double y) const { return float(y * k_); }
    G::RectF RF(const RectD& r) const { return {X(r.x), Y(r.y), float(r.w * k_), float(r.h * k_)}; }
    G::RectF RC(double cx, double cy, double w, double h) const { return {X(cx - w / 2), Y(cy - h / 2), float(w * k_), float(h * k_)}; }
    double cellX(int b) const { return kCellW * b; }
    RectD cellRect(int b) const { return {cellX(b), hwTop(), kCellW, kHwH}; }
    // the screen's active area: display window inset by the bezel lip (5) and the panel's inactive border (4)
    RectD dispRect() const { return {12 + 9, kDispY0 + 9, kW - 24 - 18, kDispY1 - kDispY0 - 18}; }
    RectD plotRect() const { const auto d = dispRect(); return {d.x + 44, d.y + 18, d.w - 44 - 46, d.h - 18 - 28}; }

    void rememberSize() { view().width = int(std::lround(logicalW_)); view().height = int(std::lround(logicalW_ * kHExpanded / kW)); }
    /// Ask the host for a new size; layout follows the acknowledged size in onSize().
    void requestSize(double w) {
        w = std::clamp(w, kMinW, kMaxW);
        ViewRect r(0, 0, int(std::lround(w * hostScale_)), int(std::lround(w * hostScale_ * designH() / kW)));
        if (!hwnd_ || !plugFrame) { logicalW_ = w; setRect(r); return; }
        if (inResize_) return;
        inResize_ = true;
        const tresult res = plugFrame->resizeView(this, &r);
        inResize_ = false;
        if (res != kResultTrue) {   // host refused: keep painting the last acknowledged bounds
            RECT cr; GetClientRect(hwnd_, &cr);
            if (cr.right > 0) logicalW_ = std::clamp(double(cr.right) / hostScale_, kMinW, kMaxW);
            relayout();
        } else {
            // some hosts resize without calling onSize: follow the actual client size
            RECT cr; GetClientRect(hwnd_, &cr);
            if (cr.right != r.getWidth() || cr.bottom != r.getHeight()) {
                SetWindowPos(hwnd_, nullptr, 0, 0, r.getWidth(), r.getHeight(), SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
                logicalW_ = w; rememberSize(); relayout();
            }
        }
    }
    void capToWorkArea() {
        HWND top = GetAncestor(hwnd_, GA_ROOT);
        MONITORINFO mi{sizeof mi};
        if (!GetMonitorInfoW(MonitorFromWindow(top ? top : hwnd_, MONITOR_DEFAULTTONEAREST), &mi)) return;
        const double aw = double(mi.rcWork.right - mi.rcWork.left) - 40, ah = double(mi.rcWork.bottom - mi.rcWork.top) - 120;   // host chrome
        double w = logicalW_;
        if (w * hostScale_ > aw) w = aw / hostScale_;
        if (w * hostScale_ * designH() / kW > ah) w = ah / hostScale_ * kW / designH();
        if (w < logicalW_ - 0.5) requestSize(std::max(kMinW, w));
    }

    void relayout() {
        if (!hwnd_) return;
        RECT cr; GetClientRect(hwnd_, &cr);
        const int w = std::max<LONG>(1, cr.right), h = std::max<LONG>(1, cr.bottom);
        k_ = double(w) / kW;
        if (back_.w != w || back_.h != h || !fonts_ || fontK_ != k_) {
            freeLayers();
            back_.create(w, h); panel_.create(w, h);
            const int cw = int(std::ceil(kCellW * k_)) + 1, ch = int(std::ceil(kHwH * k_)) + 1;
            for (auto& d : band_) d.create(cw, ch);
            top_.create(w, int(std::ceil(kTopH * k_)) + 1);
            const auto dr = dispRect();
            disp_.create(int(std::ceil(dr.w * k_)) + 2, int(std::ceil(dr.h * k_)) + 2);
            knob_.reset(&gA.knob, int(std::lround(kKnobD * k_ / kStripDialFrac)));
            io_.reset(&gA.io, int(std::lround(kIoD * k_ / kStripDialFrac)));
            lever_.reset(&gA.lever, int(std::lround(kLeverCell * k_)));
            key_.reset(&gA.key, int(std::lround(kKeyCell * k_)));
            toggle_.reset(&gA.toggle, int(std::lround(kToggleCell * k_)));
            glassScaled_.reset(); glassDib_.destroy();
            makeFonts();
            fontK_ = k_;
        }
        worker_.setColumns(int(plotRect().w * k_));
        staticDirty_ = topDirty_ = dispStaticDirty_ = true;
        bandDirty_.fill(true);
        curveDirty_ = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    void freeLayers() {
        back_.destroy(); panel_.destroy(); top_.destroy(); disp_.destroy(); glassDib_.destroy();
        for (auto& d : band_) d.destroy();
        knob_.f.clear(); io_.f.clear(); lever_.f.clear(); key_.f.clear(); toggle_.f.clear(); glassScaled_.reset();
        // every GDI+ object must be gone before releaseAssets() may shut GDI+ down (removed() -> destructor order)
        for (auto* f : {&fLabel_, &fValue_, &fBtn_, &fBig_, &fAxis_, &fLever_, &fMenu_, &fMenuB_, &fSmall_, &fValueS_, &fValueIO_}) f->reset();
        fonts_ = false;
    }
    void makeFonts() {
        G::FontFamily fam(L"Segoe UI");
        const G::FontFamily* use = fam.GetLastStatus() == G::Ok ? &fam : G::FontFamily::GenericSansSerif();
        auto mk = [&](double px, int style) { return std::make_unique<G::Font>(use, G::REAL(std::max(6.0, px * k_)), style, G::UnitPixel); };
        fLabel_ = mk(14.5, G::FontStyleBold);      // dial and group labels (uppercase, letter-spaced look)
        fValue_ = mk(20.0, G::FontStyleBold);      // tabular value readouts
        fBtn_ = mk(14.5, G::FontStyleBold);        // top-strip buttons
        fBig_ = mk(22.0, G::FontStyleBold);        // A/B bank letter, MQ-5 mark
        fAxis_ = mk(13.5, G::FontStyleRegular);    // display axes
        fLever_ = mk(13.0, G::FontStyleBold);      // detent labels
        fMenu_ = mk(15.5, G::FontStyleRegular);    // overlays and browser
        fMenuB_ = mk(16.0, G::FontStyleBold);
        fSmall_ = mk(12.0, G::FontStyleRegular);
        fValueS_ = mk(17.5, G::FontStyleBold);     // single-line LCD windows
        fValueIO_ = mk(15.0, G::FontStyleBold);    // trim windows: "-24.0 dB" must fit with margin
        fonts_ = true;
    }

    // ---------------------------------------------------------------- parameters
    static ParamID bp(int b, uint32_t off) { return mq5::pid::band(b + 1) + off; }
    double norm(ParamID id) const { return controller_->getParamNormalized(id); }
    const mq5::ParamInfo* info(ParamID id) const { const int i = mq5::paramIndex(id); return i < 0 ? nullptr : &mq5::paramTable()[size_t(i)]; }
    double phys(ParamID id) const { const auto* p = info(id); return p ? mq5::toPhysical(*p, norm(id)) : 0.0; }
    int steps(ParamID id) const {
        const auto* p = info(id);
        if (!p) return 0;
        if (p->map == mq5::MapKind::Discrete) return int(p->a) - 1;
        if (p->map == mq5::MapKind::Bool) return 1;
        return 0;
    }
    int mode(int b) const { return mq5::maps::discrete(norm(bp(b, mq5::pid::Mode)), 4); }
    ParamID amountId(int b) const {
        static constexpr uint32_t off[4] = {mq5::pid::EqGain, mq5::pid::PumpDepth, mq5::pid::CompExpand, mq5::pid::ClipDeclip};
        return bp(b, off[mode(b)]);
    }
    double defaultNorm(ParamID id) const {
        if (auto* p = controller_->getParameterObject(id)) return p->getInfo().defaultNormalizedValue;
        return 0.0;
    }
    double quantize(ParamID id, double v) const {
        v = std::clamp(v, 0.0, 1.0);
        const int s = steps(id);
        return s > 0 ? std::round(v * s) / s : v;
    }
    void markParam(ParamID id) {
        if (id >= 1000) { const int b = int(id / 100) - 11; if (b >= 0 && b < 5) bandDirty_[size_t(b)] = true; }
        else topDirty_ = true;
        curveDirty_ = true;
    }
    void beginGesture(ParamID id) { endGesture(); controller_->beginEdit(id); gesture_ = true; gestureId_ = id; }
    void perform(ParamID id, double v) {
        v = quantize(id, v);
        if (v == norm(id)) return;
        controller_->setParamNormalized(id, v);
        controller_->performEdit(id, v);
        markParam(id);
        pending_ = true;   // drawn on the next timer tick (coalesced)
    }
    void endGesture() { if (gesture_) controller_->endEdit(gestureId_); gesture_ = false; }
    void setOnce(ParamID id, double v) {
        v = quantize(id, v);
        if (v == norm(id)) return;
        controller_->beginEdit(id);
        controller_->setParamNormalized(id, v); controller_->performEdit(id, v);
        controller_->endEdit(id);
        markParam(id); pending_ = true;
    }
    std::array<double, mq5::kParamCount> snapshot() const {
        std::array<double, mq5::kParamCount> s{};
        const auto& T = mq5::paramTable();
        for (int i = 0; i < mq5::kParamCount; ++i) s[size_t(i)] = norm(T[size_t(i)].id);
        return s;
    }
    int activeRev() const { return controller_->local.bank[size_t(controller_->local.activeBank)].rev; }
    /// Load a complete sound into the active bank (A/B, Init, presets): parameters through the normal edit path,
    /// the sound revision by message.
    void loadSound(const mq5::SoundSnapshot& s) {
        const auto& T = mq5::paramTable();
        for (int i = 0; i < mq5::kParamCount; ++i) {
            const ParamID id = T[size_t(i)].id;
            if (id == mq5::pid::Bypass && s.norm[size_t(i)] == norm(id)) continue;
            setOnce(id, s.norm[size_t(i)]);
        }
        controller_->sendRevision(s.rev);
        staticDirty_ = topDirty_ = true; bandDirty_.fill(true); curveDirty_ = true; pending_ = true;
    }
    mq5::SoundSnapshot currentSound() const { mq5::SoundSnapshot s; s.norm = snapshot(); s.rev = activeRev(); return s; }

    // ---------------------------------------------------------------- text
    std::wstring amountLabel(int b) const {
        const double v = phys(amountId(b));
        switch (mode(b)) {
        case 0: return L"GAIN"; case 1: return L"DEPTH";
        case 2: return v < 0 ? L"COMP" : (v > 0 ? L"EXPAND" : L"COMP • EXPAND");
        default: return v < 0 ? L"CLIP" : (v > 0 ? L"DECLIP" : L"CLIP • DECLIP");
        }
    }
    std::wstring amountText(int b) const {
        const double v = phys(amountId(b));
        wchar_t t[48];
        switch (mode(b)) {
        case 0: case 1: swprintf(t, 48, L"%+.1f dB", v); if (v == 0.0) swprintf(t, 48, L"0.0 dB"); break;
        default: swprintf(t, 48, L"%.0f %%", std::fabs(v)); break;   // the legend above names COMP/EXPAND or CLIP/DECLIP
        }
        return minusSign(t);
    }
    std::wstring paramText(ParamID id) const { const auto* p = info(id); return p ? minusSign(widen(mq5::formatParam(*p, norm(id)))) : L""; }
    G::Color accent(int b) const {
        const double v = phys(amountId(b));
        switch (mode(b)) {
        case 1: return kPump;
        case 2: return v > 0 ? kExpand : kComp;
        case 3: return v > 0 ? kDeclip : kClip;
        default: return kNeutral;
        }
    }
    bool creativeActive(int b) const { return mode(b) != 0 && phys(amountId(b)) != 0.0 && norm(bp(b, mq5::pid::BandBypass)) < 0.5; }

    // ---------------------------------------------------------------- settings panel (square, anchored to the key)
    // D10: an upright square (288 at 100 %) whose lower edge overlaps its settings key, so the key's centre lies
    // inside the panel and the same spot closes it again; clamped to the editor with an 8-unit inset.
    RectD keyRect(int b) const { return {cellX(b) + kKeyX - kKeyS / 2, hwTop() + kKeyY - kKeyS / 2, kKeyS, kKeyS}; }
    std::vector<OvItem> overlayItems(RectD& panel) const {
        using namespace mq5::pid;
        std::vector<OvItem> v;
        const int b = overlay_;
        const RectD B = keyRect(b);
        const double side = std::min({kOvS, kW - 16, designH() - 16});
        const double px = std::clamp(B.x + B.w / 2 - side / 2, 8.0, kW - 8 - side);
        const double py = std::clamp(B.y + B.h - side, 8.0, designH() - 8 - side);
        panel = {px, py, side, side};
        v.push_back({Hit::OvPower, bp(b, BandBypass), {px + 10, py + 8, 30, 30}, 0, L"power"});
        v.push_back({Hit::OvClose, 0, {px + side - 40, py + 8, 30, 30}, 0, L"close"});
        v.push_back({Hit::OvKeySpot, 0, B, 0, L"key"});
        std::vector<std::pair<const wchar_t*, ParamID>> drops{{L"CHANNEL", bp(b, Channel)}}, knobs;
        if (mq5::bandHasShape(b)) { drops.push_back({L"SHAPE", bp(b, Shape)}); drops.push_back({L"SLOPE", bp(b, Slope)}); }
        switch (mode(b)) {
        case 1: drops.push_back({L"RATE", bp(b, Rate)}); drops.push_back({L"TIMING", bp(b, Timing)});
                knobs = {{L"ATTACK", bp(b, Attack)}, {L"RELEASE", bp(b, Release)}, {L"OFFSET", bp(b, Offset)}}; break;
        case 2: knobs = {{L"MAKEUP", bp(b, Makeup)}}; break;
        case 3: knobs = {{L"SOFTNESS", bp(b, Softness)}, {L"CONTAIN", bp(b, Containment)}}; break;
        default: break;
        }
        double y = py + 44;
        if (!knobs.empty()) {
            const double cw = (side - 24) / 3.0;
            double x = px + 12 + (3 - double(knobs.size())) * cw / 2;
            for (auto& kn : knobs) { v.push_back({Hit::OvKnob, kn.second, {x, y, cw, 84}, 0, kn.first}); x += cw; }
            y += 88;
        }
        const double fw = (side - 36) / 2;
        for (size_t i = 0; i < drops.size(); ++i) {   // two columns: label above each field
            const auto* p = info(drops[i].second);
            const double fx0 = px + 12 + double(i % 2) * (fw + 12), fy0 = y + 18 + 44.0 * double(i / 2);
            v.push_back({Hit::OvDrop, drops[i].second, {fx0, fy0, fw, 26}, p ? int(p->a) : 0, drops[i].first});
        }
        for (const auto& it : std::vector<OvItem>(v))   // open dropdown: rows below its field (above when no room)
            if (it.kind == Hit::OvDrop && it.id == menuId_) {
                const double rowH = 28, mh = rowH * it.count;
                const double my = it.r.y + it.r.h + mh + 4 <= designH() - 4 ? it.r.y + it.r.h + 2 : it.r.y - mh - 2;
                for (int i = 0; i < it.count; ++i) v.push_back({Hit::OvMenu, it.id, {it.r.x, my + rowH * i, std::max(it.r.w, 140.0), rowH}, i, L""});
            }
        return v;
    }
    std::wstring segLabel(ParamID id, int i, int count) const {
        const auto* p = info(id);
        if (!p) return L"";
        std::wstring s = widen(mq5::formatParam(*p, count > 1 ? double(i) / (count - 1) : 0.0));
        if (id % 100 == mq5::pid::Shape) s = i == 0 ? L"Shelf" : (id / 100 == 11 ? L"High-pass" : L"Low-pass");
        return s;
    }

    // ---------------------------------------------------------------- preset browser
    RectD browserRect() const { return {kPresetR.x - 40, kPresetR.y + kPresetR.h + 6, 520, 390}; }
    void openBrowser() {
        browserOpen_ = true; menuId_ = 0; overlay_ = -1;
        reloadPresets();
        // focus the loaded preset if it is in the current group
        pbFocus_ = 0;
        const auto list = visibleList();
        for (size_t i = 0; i < list.size(); ++i) if (list[i]->p.uuid == loadedUuid_) pbFocus_ = int(i);
        pbScroll_ = std::max(0, pbFocus_ - 6);
        staticDirty_ = true; pending_ = true;
    }
    void reloadPresets() {
        factory_.clear(); user_.clear(); favorites_.clear(); pbError_.clear();
        for (auto& p : mq5::factoryPresets()) factory_.push_back({p, L"", false});
        const std::wstring dir = userPresetDir();
        if (!dir.empty()) {
            WIN32_FIND_DATAW fd;
            HANDLE h = FindFirstFileW((dir + L"\\*.mq5p").c_str(), &fd);
            if (h != INVALID_HANDLE_VALUE) {
                int bad = 0;
                do {
                    std::vector<uint8_t> bytes; mq5::Preset p;
                    const std::wstring path = dir + L"\\" + fd.cFileName;
                    if (readAllW(path, bytes) && mq5::deserializePreset(bytes.data(), bytes.size(), p)) user_.push_back({p, path, true});
                    else ++bad;
                } while (FindNextFileW(h, &fd));
                FindClose(h);
                if (bad) pbError_ = std::to_wstring(bad) + L" preset file(s) could not be read";
            }
            std::sort(user_.begin(), user_.end(), [](const PresetEntry& a, const PresetEntry& b) { return a.p.name < b.p.name; });
            std::vector<uint8_t> fav;
            if (readAllW(dir + L"\\favorites.txt", fav)) {
                std::string s(fav.begin(), fav.end()), line;
                for (char c : s) { if (c == '\n' || c == '\r') { if (!line.empty()) favorites_.insert(line); line.clear(); } else line.push_back(c); }
                if (!line.empty()) favorites_.insert(line);
            }
        }
    }
    void saveFavorites() {
        const std::wstring dir = userPresetDir();
        if (dir.empty() || !ensureDir(dir)) { pbError_ = L"Favorites could not be saved"; return; }
        std::string s; for (auto& u : favorites_) s += u + "\n";
        if (!writeAllW(dir + L"\\favorites.txt", std::vector<uint8_t>(s.begin(), s.end()))) pbError_ = L"Favorites could not be saved";
    }
    std::vector<const PresetEntry*> visibleList() const {
        std::vector<const PresetEntry*> v;
        if (pbGroup_ == 0) for (auto& e : factory_) v.push_back(&e);
        else if (pbGroup_ == 1) for (auto& e : user_) v.push_back(&e);
        else { for (auto& e : factory_) if (favorites_.count(e.p.uuid)) v.push_back(&e); for (auto& e : user_) if (favorites_.count(e.p.uuid)) v.push_back(&e); }
        return v;
    }
    static constexpr double kPbRow = 30, kPbNavW = 136;
    int pbRows() const { return int((browserRect().h - 54 - 48) / kPbRow); }
    void loadPreset(const PresetEntry& e) {
        loadSound(e.p.sound);
        loadedUuid_ = e.p.uuid; loadedName_ = widen(e.p.name); loadedSound_ = e.p.sound.norm; haveLoaded_ = true;
        topDirty_ = true;
    }
    void stepPreset(int dir) {
        reloadPresets();
        auto list = visibleList();
        if (list.empty()) { pbGroup_ = 0; list = visibleList(); }
        int cur = -1;
        for (size_t i = 0; i < list.size(); ++i) if (list[i]->p.uuid == loadedUuid_) cur = int(i);
        const int n = int(list.size());
        if (n == 0) return;
        const int nxt = cur < 0 ? (dir > 0 ? 0 : n - 1) : ((cur + dir) % n + n) % n;
        loadPreset(*list[size_t(nxt)]);
    }
    void savePresetAs(const std::wstring& rawName) {
        std::wstring name;
        for (wchar_t c : rawName) if (c >= 32 && !wcschr(L"\\/:*?\"<>|", c)) name.push_back(c);
        while (!name.empty() && name.back() == L' ') name.pop_back();
        if (name.empty()) { pbError_ = L"Enter a name"; return; }
        const std::wstring dir = userPresetDir();
        if (dir.empty() || !ensureDir(dir)) { pbError_ = L"The preset folder could not be created"; return; }
        std::wstring path = dir + L"\\" + name + L".mq5p";
        for (int n = 2; GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES && n < 100; ++n)
            path = dir + L"\\" + name + L" (" + std::to_wstring(n) + L").mq5p";
        mq5::Preset p; p.uuid = mq5::makeUuid(); p.name = narrow(name); p.factory = false; p.sound = currentSound();
        if (!writeAllW(path, mq5::serializePreset(p))) { pbError_ = L"The preset could not be written"; return; }
        reloadPresets();
        pbGroup_ = 1;
        loadedUuid_ = p.uuid; loadedName_ = name; loadedSound_ = p.sound.norm; haveLoaded_ = true;
        const auto list = visibleList();
        for (size_t i = 0; i < list.size(); ++i) if (list[i]->p.uuid == p.uuid) pbFocus_ = int(i);
        topDirty_ = true;
    }

    // ---------------------------------------------------------------- hit testing (design units)
    Target hit(int px, int py) const {
        Target t;
        const double x = px / k_, y = py / k_;
        if (x >= kW - 20 && y >= designH() - 20) { t.kind = Hit::Grip; return t; }
        if (browserOpen_) {
            const RectD br = browserRect();
            if (br.in(x, y)) {
                for (int g = 0; g < 3; ++g) if (RectD{br.x + 8, br.y + 48 + 34.0 * g, kPbNavW - 16, 30}.in(x, y)) { t.kind = Hit::PbGroup; t.index = g; return t; }
                if (RectD{br.x + 12, br.y + br.h - 42, 120, 30}.in(x, y)) { t.kind = Hit::PbSave; return t; }
                const auto list = visibleList();
                for (int r = 0; r < pbRows() && pbScroll_ + r < int(list.size()); ++r) {
                    const RectD rr{br.x + kPbNavW, br.y + 48 + kPbRow * r, br.w - kPbNavW - 12, kPbRow};
                    if (rr.in(x, y)) { t.kind = x > rr.x + rr.w - 34 ? Hit::PbFav : Hit::PbItem; t.index = pbScroll_ + r; return t; }
                }
                t.kind = Hit::PbPanel; return t;
            }
        }
        if (overlay_ >= 0) {
            RectD pr{};
            const auto items = overlayItems(pr);
            for (int pass = 0; pass < 2; ++pass)
                for (const auto& it : items) {
                    if ((it.kind == Hit::OvMenu) != (pass == 0)) continue;
                    if (it.r.in(x, y)) {   // menu rows carry their row index in `count`
                        t.kind = it.kind; t.id = it.id;
                        if (it.kind == Hit::OvMenu) t.index = it.count; else t.count = it.count;
                        return t;
                    }
                }
            if (pr.in(x, y)) { t.kind = Hit::OvPanel; return t; }
        }
        using namespace mq5::pid;
        if (y < kTopH) {
            for (const auto& b : kTopBtns) if (RectD{b.x, 16, b.w, 32}.in(x, y)) { t.kind = Hit::Button; t.btn = b.b; return t; }
            if (sqr(x - kInKnobX) + sqr(y - 32) <= sqr(kIoD / 2 + 6)) { t.kind = Hit::Dial; t.id = Input; return t; }
            if (sqr(x - kOutKnobX) + sqr(y - 32) <= sqr(kIoD / 2 + 6)) { t.kind = Hit::Dial; t.id = Output; return t; }
            if (kPresetR.in(x, y)) {
                if (x < kPresetR.x + 30) t.kind = Hit::PresetPrev;
                else if (x > kPresetR.x + kPresetR.w - 30) t.kind = Hit::PresetNext;
                else t.kind = Hit::PresetField;
                return t;
            }
            return t;
        }
        const double ht = hwTop();
        if (y < ht) return t;   // the display is passive: no hit targets
        const int b = std::clamp(int(x / kCellW), 0, 4);
        const double lx = x - cellX(b), ly = y - ht;
        struct D { double cx, cy; ParamID id; } dials[3] = {{kAmtX, kAmtY, amountId(b)}, {kFrqX, kFrqY, bp(b, Freq)}, {kQX, kQY, bp(b, Q)}};
        for (const auto& d : dials)
            if (sqr(lx - d.cx) + sqr(ly - d.cy) <= sqr(kKnobD / 2 + 8)) { t.kind = Hit::Dial; t.id = d.id; t.band = b; return t; }
        for (int m = 0; m < 4; ++m) {
            const double a = kLeverAngles[m] * kPi / 180.0;
            const double tx = kLeverX + kLabelRX * std::sin(a), ty = kLeverY - kLabelRY * std::cos(a) - 4;
            if (std::fabs(lx - tx) < 22 && std::fabs(ly - ty) < 9) { t.kind = Hit::LeverLabel; t.band = b; t.index = m; t.id = bp(b, Mode); return t; }
        }
        if (sqr(lx - kLeverX) + sqr(ly - kLeverY) <= sqr(26)) { t.kind = Hit::Lever; t.band = b; t.id = bp(b, Mode); return t; }
        if (std::fabs(lx - kKeyX) <= 20 && std::fabs(ly - kKeyY) <= 20) { t.kind = Hit::Key; t.band = b; return t; }
        if (mq5::bandHasShape(b) && RectD{150, kHeaderH + 2, 94, 20}.in(lx, ly)) { t.kind = Hit::ShapePill; t.band = b; t.id = bp(b, Shape); return t; }
        return t;
    }
    // Test hook: centre of a control in client px. code = kind << 12 | band << 4 | index.
    LRESULT locate(WPARAM code) const {
        const int kind = int(code >> 12), b = int((code >> 4) & 0xF), i = int(code & 0xF);
        double x = -1, y = -1;
        const double ht = hwTop();
        switch (kind) {
        case 1: { const double cx[3] = {kAmtX, kFrqX, kQX}, cy[3] = {kAmtY, kFrqY, kQY}; x = cellX(b) + cx[i % 3]; y = ht + cy[i % 3]; break; }
        case 2: if (i == 15) { x = cellX(b) + kLeverX; y = ht + kLeverY; }
                else { const double a = kLeverAngles[i & 3] * kPi / 180.0; x = cellX(b) + kLeverX + kLabelRX * std::sin(a); y = ht + kLeverY - kLabelRY * std::cos(a) - 4; }
                break;
        case 3: x = cellX(b) + kKeyX; y = ht + kKeyY; break;
        case 4: { const auto& bt = kTopBtns[std::clamp(i, 0, 5)]; x = bt.x + bt.w / 2; y = 32; break; }
        case 5: x = kPresetR.x + kPresetR.w / 2 + (i == 1 ? -kPresetR.w / 2 + 14 : (i == 2 ? kPresetR.w / 2 - 14 : 0)); y = kPresetR.y + kPresetR.h / 2; break;
        case 6: x = kW - 8; y = designH() - 8; break;
        case 7: case 8: {
            if (overlay_ < 0) return -1;
            RectD pr{}; const auto items = overlayItems(pr);
            for (const auto& it : items) {
                if (kind == 8 && it.kind == Hit::OvClose) { x = it.r.x + it.r.w / 2; y = it.r.y + it.r.h / 2; }
                if (kind == 7 && (it.kind == Hit::OvDrop || it.kind == Hit::OvKnob || it.kind == Hit::OvPower) && int(it.id % 100) == int(code & 0xFF)) { x = it.r.x + it.r.w / 2; y = it.r.y + it.r.h / 2; }
                if (kind == 7 && it.kind == Hit::OvMenu && int(code & 0xFF) == 0xF0 + it.count) { x = it.r.x + it.r.w / 2; y = it.r.y + it.r.h / 2; }
            }
            break;
        }
        case 9: x = kInKnobX + (i == 1 ? kOutKnobX - kInKnobX : 0); y = 32; break;
        case 10: if (b == 0 && i == 15) { x = cellX(0) + 197; y = ht + kHeaderH + 12; } break;   // B1 shape pill
        case 11: { if (!browserOpen_) return -1; const auto br = browserRect();
                   if (i < 3) { x = br.x + kPbNavW / 2; y = br.y + 48 + 34.0 * i + 15; }
                   else if (i == 15) { x = br.x + 72; y = br.y + br.h - 27; }
                   else { x = br.x + (kPbNavW + br.w) / 2; y = br.y + 48 + kPbRow * (i - 4) + kPbRow / 2; }
                   break; }
        default: return -1;
        }
        if (x < 0) return -1;
        return LRESULT(std::lround(x * k_)) | (LRESULT(std::lround(y * k_)) << 16);
    }

    // ---------------------------------------------------------------- input
    void onDown(int px, int py, WPARAM keys, bool dbl) {
        if (edit_) closeEdit(editKind_ == 1);
        SetFocus(hwnd_);
        const Target t = hit(px, py);
        if (browserOpen_ && t.kind != Hit::PbGroup && t.kind != Hit::PbItem && t.kind != Hit::PbFav && t.kind != Hit::PbSave &&
            t.kind != Hit::PbPanel && t.kind != Hit::PresetField) {
            browserOpen_ = false; staticDirty_ = true; pending_ = true;   // click outside: close, load nothing
            if (t.kind == Hit::None) return;
        }
        if (menuId_ && t.kind != Hit::OvMenu && t.kind != Hit::OvDrop) { menuId_ = 0; pending_ = true; if (t.kind == Hit::OvPanel || t.kind == Hit::None) return; }
        switch (t.kind) {
        case Hit::Dial: case Hit::OvKnob:
            if (dbl || (keys & MK_CONTROL)) { endGesture(); setOnce(t.id, defaultNorm(t.id)); return; }
            beginGesture(t.id); dragKind_ = 0;
            dragStart_ = py; dragValue_ = norm(t.id);
            focus_ = t; focusVisible_ = false;
            SetCapture(hwnd_);
            return;
        case Hit::Lever:   // fixed detents: drag moves one stop per 18 px; a plain click changes nothing
            beginGesture(t.id); dragKind_ = 1; dragStart_ = py; dragDetent_ = mode(t.band); dragBand_ = t.band; dragCur_ = 0;
            focus_ = t; focusVisible_ = false;
            SetCapture(hwnd_);
            return;
        case Hit::LeverLabel: setOnce(t.id, double(t.index) / 3.0); return;
        case Hit::ShapePill: setOnce(t.id, norm(t.id) >= 0.5 ? 0.0 : 1.0); return;
        case Hit::OvPower: setOnce(t.id, norm(t.id) >= 0.5 ? 0.0 : 1.0); return;
        case Hit::Key: if (overlay_ < 0) ovAnim_ = 0; overlay_ = overlay_ == t.band ? -1 : t.band; menuId_ = 0; browserOpen_ = false; pending_ = true; staticDirty_ = true; return;
        case Hit::OvClose: case Hit::OvKeySpot: closeOverlay(); return;
        case Hit::OvDrop: menuId_ = menuId_ == t.id ? 0 : t.id; pending_ = true; return;
        case Hit::OvMenu: { const auto* p = info(t.id); const int c = p ? int(p->a) : 1; setOnce(t.id, c > 1 ? double(t.index) / (c - 1) : 0.0); menuId_ = 0; pending_ = true; return; }
        case Hit::OvPanel: menuId_ = 0; pending_ = true; return;
        case Hit::PresetField: if (browserOpen_) { browserOpen_ = false; staticDirty_ = true; pending_ = true; } else openBrowser(); return;
        case Hit::PresetPrev: stepPreset(-1); return;
        case Hit::PresetNext: stepPreset(1); return;
        case Hit::PbGroup: pbGroup_ = t.index; pbFocus_ = 0; pbScroll_ = 0; pending_ = true; return;
        case Hit::PbItem: { const auto list = visibleList(); if (t.index < int(list.size())) { pbFocus_ = t.index; if (dbl || true) loadPreset(*list[size_t(t.index)]); } pending_ = true; return; }
        case Hit::PbFav: { const auto list = visibleList();
            if (t.index < int(list.size())) { const auto& u = list[size_t(t.index)]->p.uuid; if (favorites_.count(u)) favorites_.erase(u); else favorites_.insert(u); saveFavorites(); }
            pending_ = true; return; }
        case Hit::PbSave: openNameEdit(); return;
        case Hit::PbPanel: return;
        case Hit::Button: pressButton(t.btn); return;
        case Hit::Grip: {
            gripping_ = true; RECT cr; GetClientRect(hwnd_, &cr);
            gripStartW_ = logicalW_; gripX_ = px; gripY_ = py; SetCapture(hwnd_);
            return;
        }
        default: return;
        }
    }
    void closeOverlay() { overlay_ = -1; menuId_ = 0; staticDirty_ = true; pending_ = true; }
    void onRightDown(int px, int py) {
        const Target t = hit(px, py);
        if (t.kind != Hit::Dial && t.kind != Hit::OvKnob) { closeEdit(false); return; }
        openEdit(t.id, px, py);
    }
    void makeEditWindow(const std::wstring& text, int x, int y, int w, int h) {
        edit_ = CreateWindowExW(0, L"EDIT", text.c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_CENTER | ES_AUTOHSCROLL, x, y, w, h, hwnd_, nullptr, moduleInstance(), nullptr);
        if (!edit_) return;
        if (!editBrush_) editBrush_ = CreateSolidBrush(RGB(14, 14, 15));
        if (editFont_) DeleteObject(editFont_);
        editFont_ = CreateFontW(-std::max(10, int(std::lround(17 * k_))), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        SendMessageW(edit_, WM_SETFONT, WPARAM(editFont_), TRUE);
        SetPropW(edit_, L"MQ5Editor", this);
        editOrig_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(edit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&Editor::editProc)));
        SendMessageW(edit_, EM_SETSEL, 0, -1);
        SetFocus(edit_);
    }
    void openEdit(ParamID id, int px, int py) {
        closeEdit(false); endGesture();
        const int w = int(std::lround(130 * k_)), h = int(std::lround(30 * k_));
        RECT cr; GetClientRect(hwnd_, &cr);
        makeEditWindow(paramText(id), std::clamp(px - w / 2, 2, std::max<int>(2, int(cr.right) - w - 2)),
                       std::clamp(py - h / 2, 2, std::max<int>(2, int(cr.bottom) - h - 2)), w, h);
        editId_ = id; editKind_ = 0;
    }
    void openNameEdit() {
        closeEdit(false);
        const auto br = browserRect();
        makeEditWindow(loadedName_.empty() ? L"My preset" : loadedName_, int(std::lround((br.x + 140) * k_)), int(std::lround((br.y + br.h - 42) * k_)),
                       int(std::lround(220 * k_)), int(std::lround(30 * k_)));
        editKind_ = 1;
    }
    void closeEdit(bool commit) {
        if (!edit_) return;
        HWND e = edit_; edit_ = nullptr;
        wchar_t buf[128] = {}; GetWindowTextW(e, buf, 127);
        if (commit && editKind_ == 0) {
            std::string txt; for (const wchar_t* c = buf; *c; ++c) txt.push_back(*c < 128 ? char(*c) : (*c == 0x2212 ? '-' : ' '));
            double n = 0.0;
            if (const auto* p = info(editId_); p && mq5::parseParam(*p, txt, n)) setOnce(editId_, n);
            else MessageBeep(MB_ICONWARNING);
        } else if (commit && editKind_ == 1) {
            savePresetAs(buf);
        }
        SetWindowLongPtrW(e, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(editOrig_));
        RemovePropW(e, L"MQ5Editor");
        DestroyWindow(e);
        if (hwnd_) SetFocus(hwnd_);
        pending_ = true; staticDirty_ = true;
    }
    static LRESULT CALLBACK editProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = static_cast<Editor*>(GetPropW(h, L"MQ5Editor"));
        if (!self) return DefWindowProcW(h, msg, wp, lp);
        const WNDPROC orig = self->editOrig_;
        switch (msg) {
        case WM_GETDLGCODE: return DLGC_WANTALLKEYS | CallWindowProcW(orig, h, msg, wp, lp);
        case WM_KEYDOWN:
            if (wp == VK_RETURN) { self->closeEdit(true); return 0; }
            if (wp == VK_ESCAPE) { self->closeEdit(false); return 0; }
            break;
        case WM_CHAR: if (wp == '\r' || wp == 27) return 0; break;
        case WM_KILLFOCUS: { LRESULT r = CallWindowProcW(orig, h, msg, wp, lp); if (self->edit_ == h) self->closeEdit(false); return r; }
        default: break;
        }
        return CallWindowProcW(orig, h, msg, wp, lp);
    }
    void pressButton(Btn b) {
        auto& L = controller_->local;
        switch (b) {
        case Btn::AutoGain: setOnce(mq5::pid::AutoGain, norm(mq5::pid::AutoGain) >= 0.5 ? 0.0 : 1.0); break;
        case Btn::Bypass: setOnce(mq5::pid::Bypass, norm(mq5::pid::Bypass) >= 0.5 ? 0.0 : 1.0); break;
        case Btn::AB: {   // one toggle: snapshot the departing bank, recall the other one
            L.bank[size_t(L.activeBank)] = currentSound();
            L.activeBank = 1 - L.activeBank;
            loadSound(L.bank[size_t(L.activeBank)]);
            break;
        }
        case Btn::Copy: L.bank[size_t(1 - L.activeBank)] = currentSound(); copiedFlash_ = 40; break;
        case Btn::Range: view().rangeIdx = (std::clamp(view().rangeIdx, 0, 4) + 1) % 5; dispStaticDirty_ = true; curveDirty_ = true; break;
        case Btn::Spectrum:
            L.view.spectrumVisible = !L.view.spectrumVisible; overlay_ = -1; browserOpen_ = false;
            polledView_ = L.view;
            worker_.setAnalyze(expanded());
            requestSize(logicalW_);
            break;
        }
        topDirty_ = true; pending_ = true;
    }
    void onMove(int px, int py, WPARAM keys) {
        if (gripping_) {
            const double dx = double(px - gripX_) / hostScale_, dy = double(py - gripY_) / hostScale_ * kW / designH();
            const double w = std::clamp(gripStartW_ + (std::fabs(dx) > std::fabs(dy) ? dx : dy), kMinW, kMaxW);
            if (std::fabs(w - logicalW_) >= 1.0) requestSize(std::round(w));
            return;
        }
        if (!gesture_ || GetCapture() != hwnd_) {
            const Target t = hit(px, py);
            const int code = int(t.kind) * 1000 + std::max(0, t.band) * 100 + t.index + int(t.btn) * 7 + int(t.id % 100);
            if (code != hoverCode_) {
                hoverCode_ = code; hover_ = t;
                staticDirty_ = true; topDirty_ = true; bandDirty_.fill(true); pending_ = true;
                TRACKMOUSEEVENT tme{sizeof tme, TME_LEAVE, hwnd_, 0}; TrackMouseEvent(&tme);
            }
            return;
        }
        if (dragKind_ == 1) {   // lever: one detent per 18 px with 2.5 px hysteresis, clamped at the ends (no wrap)
            const double st = double(dragStart_ - py) / (kDetentPx * k_), hy = kDetentHyst / kDetentPx;
            while (st > dragCur_ + 0.5 + hy && dragDetent_ + dragCur_ < 3) ++dragCur_;
            while (st < dragCur_ - 0.5 - hy && dragDetent_ + dragCur_ > 0) --dragCur_;
            perform(gestureId_, double(std::clamp(dragDetent_ + dragCur_, 0, 3)) / 3.0);
            return;
        }
        const double perPx = ((keys & MK_SHIFT) ? 1.0 / (5.0 * kDragFull) : 1.0 / kDragFull) / k_;
        perform(gestureId_, dragValue_ + double(dragStart_ - py) * perPx);
    }
    void onUp() {
        if (gripping_) { gripping_ = false; ReleaseCapture(); return; }
        if (gesture_) { ReleaseCapture(); endGesture(); }
    }
    void onWheel(int px, int py, int delta, WPARAM keys) {
        const Target t = hit(px, py);
        const int notches = delta / WHEEL_DELTA != 0 ? delta / WHEEL_DELTA : (delta > 0 ? 1 : -1);
        if (browserOpen_ && (t.kind == Hit::PbItem || t.kind == Hit::PbFav || t.kind == Hit::PbPanel)) {
            pbScroll_ = std::clamp(pbScroll_ - notches, 0, std::max(0, int(visibleList().size()) - pbRows())); pending_ = true; return;
        }
        if (t.kind == Hit::Dial || t.kind == Hit::OvKnob) {
            const int s = steps(t.id);
            setOnce(t.id, norm(t.id) + notches * (s > 0 ? 1.0 / s : ((keys & MK_SHIFT) ? 0.001 : 0.005)));
        } else if (t.kind == Hit::OvDrop) {
            const int s = steps(t.id);
            if (s > 0) setOnce(t.id, std::clamp(norm(t.id) + (notches > 0 ? -1.0 : 1.0) / s, 0.0, 1.0));
        } else if (t.kind == Hit::Lever || t.kind == Hit::LeverLabel) {
            setOnce(t.id, double(std::clamp(mode(t.band) + (notches > 0 ? 1 : -1), 0, 3)) / 3.0);
        }
    }
    // Keyboard: Tab / Shift-Tab move focus, arrows adjust, Home/End extremes, Enter/Space activate, Esc closes.
    std::vector<Target> focusOrder() const {
        std::vector<Target> v;
        using namespace mq5::pid;
        v.push_back({Hit::Dial, Input}); v.push_back({Hit::Dial, Output});
        for (const auto& b : kTopBtns) { Target t; t.kind = Hit::Button; t.btn = b.b; v.push_back(t); }
        { Target t; t.kind = Hit::PresetField; v.push_back(t); }
        for (int b = 0; b < 5; ++b) {
            Target l; l.kind = Hit::Lever; l.band = b; l.id = bp(b, Mode); v.push_back(l);
            Target a; a.kind = Hit::Dial; a.band = b; a.id = amountId(b); v.push_back(a);
            Target f; f.kind = Hit::Dial; f.band = b; f.id = bp(b, Freq); v.push_back(f);
            Target q; q.kind = Hit::Dial; q.band = b; q.id = bp(b, Q); v.push_back(q);
            Target s; s.kind = Hit::Key; s.band = b; v.push_back(s);
        }
        return v;
    }
    bool sameFocus(const Target& a, const Target& b) const {
        if (a.kind != b.kind || a.band != b.band) return false;
        if (a.kind == Hit::Button) return a.btn == b.btn;
        if (a.kind == Hit::Dial) return a.id == b.id || (a.band >= 0 && a.id % 100 >= 10 && b.id % 100 >= 10 && a.id % 100 <= 13 && b.id % 100 <= 13);
        return true;
    }
    bool handleKey(int16 code, char16 ch, int16 mods) {
        const bool shift = (mods & kShiftKey) != 0;
        if (code == KEY_ESCAPE || ch == 27) {
            if (menuId_) { menuId_ = 0; pending_ = true; return true; }
            if (browserOpen_) { browserOpen_ = false; staticDirty_ = true; pending_ = true; return true; }
            if (overlay_ >= 0) { const int b = overlay_; closeOverlay(); Target s; s.kind = Hit::Key; s.band = b; focus_ = s; focusVisible_ = true; return true; }
            return false;
        }
        if (browserOpen_) {
            const auto list = visibleList();
            const int n = int(list.size());
            if (code == KEY_UP || code == KEY_DOWN) { if (n) pbFocus_ = std::clamp(pbFocus_ + (code == KEY_DOWN ? 1 : -1), 0, n - 1);
                if (pbFocus_ < pbScroll_) pbScroll_ = pbFocus_; if (pbFocus_ >= pbScroll_ + pbRows()) pbScroll_ = pbFocus_ - pbRows() + 1; pending_ = true; return true; }
            if (code == KEY_LEFT || code == KEY_RIGHT) { pbGroup_ = (pbGroup_ + (code == KEY_RIGHT ? 1 : 2)) % 3; pbFocus_ = 0; pbScroll_ = 0; pending_ = true; return true; }
            if (code == KEY_RETURN || code == KEY_ENTER) { if (pbFocus_ < n) loadPreset(*list[size_t(pbFocus_)]); pending_ = true; return true; }
            if (code == KEY_TAB) { pbGroup_ = (pbGroup_ + (shift ? 2 : 1)) % 3; pbFocus_ = 0; pbScroll_ = 0; pending_ = true; return true; }
            return true;
        }
        const auto order = focusOrder();
        int idx = -1;
        for (size_t i = 0; i < order.size(); ++i) if (sameFocus(order[i], focus_)) idx = int(i);
        if (code == KEY_TAB) {
            idx = idx < 0 ? 0 : (idx + (shift ? int(order.size()) - 1 : 1)) % int(order.size());
            focus_ = order[size_t(idx)]; focusVisible_ = true;
            topDirty_ = true; bandDirty_.fill(true); pending_ = true;
            return true;
        }
        if (idx < 0) return false;
        Target f = order[size_t(idx)];
        const bool up = code == KEY_UP || code == KEY_RIGHT, down = code == KEY_DOWN || code == KEY_LEFT;
        if (f.kind == Hit::Dial) {
            const int s = steps(f.id);
            const double st = s > 0 ? 1.0 / s : (shift ? 0.001 : 0.005);
            if (up || down) { setOnce(f.id, norm(f.id) + (up ? st : -st)); return true; }
            if (code == KEY_PAGEUP || code == KEY_PAGEDOWN) { setOnce(f.id, norm(f.id) + (code == KEY_PAGEUP ? 0.05 : -0.05)); return true; }
            if (code == KEY_HOME) { setOnce(f.id, 0.0); return true; }
            if (code == KEY_END) { setOnce(f.id, 1.0); return true; }
            if (code == KEY_RETURN || code == KEY_ENTER || code == KEY_BACK || code == KEY_DELETE) { setOnce(f.id, defaultNorm(f.id)); return true; }
        } else if (f.kind == Hit::Lever) {
            const int m = mode(f.band);
            if (up || down) { setOnce(f.id, double(std::clamp(m + (up ? 1 : -1), 0, 3)) / 3.0); return true; }
            if (code == KEY_HOME) { setOnce(f.id, 0.0); return true; }
            if (code == KEY_END) { setOnce(f.id, 1.0); return true; }
        } else if (code == KEY_RETURN || code == KEY_ENTER || ch == ' ') {
            if (f.kind == Hit::Button) pressButton(f.btn);
            else if (f.kind == Hit::PresetField) openBrowser();
            else if (f.kind == Hit::Key) { overlay_ = overlay_ == f.band ? -1 : f.band; ovAnim_ = 0; staticDirty_ = true; pending_ = true; }
            return true;
        }
        return false;
    }

    // ---------------------------------------------------------------- drawing helpers
    void textAt(G::Graphics& g, const std::wstring& s, const G::RectF& r, const G::Font* f, const G::Color& c, G::StringAlignment h = G::StringAlignmentCenter) const {
        G::SolidBrush br(c);
        G::StringFormat fmt; fmt.SetAlignment(h); fmt.SetLineAlignment(G::StringAlignmentCenter);
        fmt.SetFormatFlags(G::StringFormatFlagsNoWrap | G::StringFormatFlagsNoClip);
        g.DrawString(s.c_str(), int(s.size()), f, r, &fmt, &br);
    }
    void textElided(G::Graphics& g, const std::wstring& s, const G::RectF& r, const G::Font* f, const G::Color& c, G::StringAlignment h) const {
        G::SolidBrush br(c);
        G::StringFormat fmt; fmt.SetAlignment(h); fmt.SetLineAlignment(G::StringAlignmentCenter);
        fmt.SetFormatFlags(G::StringFormatFlagsNoWrap); fmt.SetTrimming(G::StringTrimmingEllipsisCharacter);
        g.DrawString(s.c_str(), int(s.size()), f, r, &fmt, &br);
    }
    static void roundRect(G::GraphicsPath& p, const G::RectF& r, float rad) {
        const float d = std::max(0.5f, rad * 2);
        p.AddArc(r.X, r.Y, d, d, 180, 90); p.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
        p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90); p.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
        p.CloseFigure();
    }
    void setupG(G::Graphics& g) const {
        g.SetSmoothingMode(G::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(G::TextRenderingHintAntiAliasGridFit);
        g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
        g.SetInterpolationMode(G::InterpolationModeHighQualityBilinear);
    }
    void focusRing(G::Graphics& g, const G::RectF& r) const {
        G::GraphicsPath p; roundRect(p, r, float(6 * k_));
        G::Pen pen(G::Color(230, 140, 190, 255), float(std::max(1.5, 2.0 * k_)));
        g.DrawPath(&pen, &p);
    }
    bool isFocused(const Target& t) const { return focusVisible_ && sameFocus(t, focus_); }
    bool isHover(Hit kind, int band = -1, Btn btn = Btn::AutoGain) const {
        return hover_.kind == kind && hover_.band == band && (kind != Hit::Button || hover_.btn == btn);
    }

    // Static panel: the rendered faceplate (ui/blender/panel030.py), scaled once per size. The compact view is the
    // same plate without the display: the top strip and the hardware rows are stitched together.
    void paintStatic() {
        G::Graphics g(panel_.dc);
        const int w = panel_.w, h = panel_.h;
        G::SolidBrush bg(kPanel); g.FillRectangle(&bg, 0, 0, w, h);
        if (gA.panel) {
            g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
            g.SetPixelOffsetMode(G::PixelOffsetModeHighQuality);
            g.SetCompositingMode(G::CompositingModeSourceCopy);
            G::ImageAttributes ia; ia.SetWrapMode(G::WrapModeTileFlipXY);
            const double R = double(gA.panel->GetWidth()) / kW;
            auto blit = [&](double sy0, double sy1, double dy0) {
                const int dTop = int(std::lround(dy0 * k_)), dBot = int(std::lround((dy0 + sy1 - sy0) * k_));
                g.DrawImage(gA.panel.get(), G::Rect(0, dTop, w, std::max(1, dBot - dTop)), 0, int(std::lround(sy0 * R)),
                            int(gA.panel->GetWidth()), int(std::lround((sy1 - sy0) * R)), G::UnitPixel, &ia);
            };
            if (expanded()) blit(0, kHExpanded, 0);
            else { blit(0, kTopH + 8, 0); blit(kDispY1 + 8, kHExpanded, kTopH + 8); }
        }
        staticDirty_ = false;
        topDirty_ = true; bandDirty_.fill(true);
    }
    // Lit LED with a soft halo (the lenses are in the render, unlit).
    void ledLit(G::Graphics& g, double x, double y, const G::Color& c, double r = 1.9) const {
        const float cx = X(x), cy = Y(y), rr = float(r * k_), halo = rr * 4.0f;
        G::GraphicsPath hp; hp.AddEllipse(cx - halo, cy - halo, 2 * halo, 2 * halo);
        G::PathGradientBrush pb(&hp);
        pb.SetCenterColor(withA(c, 120)); G::Color edge(0, c.GetR(), c.GetG(), c.GetB()); int n = 1; pb.SetSurroundColors(&edge, &n);
        g.FillPath(&pb, &hp);
        G::SolidBrush core(c); g.FillEllipse(&core, cx - rr, cy - rr, 2 * rr, 2 * rr);
        G::SolidBrush hot(G::Color(220, 255, 255, 255)); g.FillEllipse(&hot, cx - rr * 0.45f, cy - rr * 0.55f, rr * 0.8f, rr * 0.7f);
    }
    // LCD text behind smoked glass: a faint bloom, then the characters.
    void lcd(G::Graphics& g, const std::wstring& t, const RectD& r, const G::Font* f, const G::Color& c, G::StringAlignment h, bool bloom = true) const {
        const G::RectF rf = RF(r);
        fits(g, t, rf, f);
        if (bloom) {
            G::FontFamily fam; f->GetFamily(&fam);
            G::StringFormat fmt; fmt.SetAlignment(h); fmt.SetLineAlignment(G::StringAlignmentCenter); fmt.SetFormatFlags(G::StringFormatFlagsNoWrap | G::StringFormatFlagsNoClip);
            G::GraphicsPath p; p.AddString(t.c_str(), int(t.size()), &fam, f->GetStyle(), f->GetSize(), rf, &fmt);
            G::Pen glow(withA(c, 34), float(3.4 * k_)); glow.SetLineJoin(G::LineJoinRound); g.DrawPath(&glow, &p);
        }
        textAt(g, t, rf, f, c, h);
    }
    // Every live text that sits in a window is measured; anything wider than its window is counted (test hook).
    void fits(G::Graphics& g, const std::wstring& t, const G::RectF& r, const G::Font* f) const {
        G::RectF box;
        // measured exactly as textAt() draws it (default format, with its padding: conservative). A local format:
        // GDI+'s GenericTypographic() is a cached global that goes stale when GDI+ restarts with the next editor.
        G::StringFormat fmt; fmt.SetFormatFlags(G::StringFormatFlagsNoWrap | G::StringFormatFlagsNoClip);
        g.MeasureString(t.c_str(), int(t.size()), f, G::PointF(0, 0), &fmt, &box);
        if (box.Width > r.Width + 0.5f || box.Height > r.Height * 1.35f) {
            auto& st = const_cast<FrameStats&>(stats_);
            const std::wstring w = t + L" (" + std::to_wstring(int(box.Width)) + L"/" + std::to_wstring(int(r.Width)) + L" px)";
            wcsncpy(st.clippedWhat[st.clippedText % 4], w.c_str(), 63); st.clippedWhat[st.clippedText % 4][63] = 0;
            ++st.clippedText;
        }
    }
    void drawSprite(G::Graphics& g, ScaledStrip& s, int frame, double cx, double cy) {
        if (!s.s || s.s->frames <= 0) return;
        G::Bitmap* b = s.frame(frame);
        g.DrawImage(b, float(X(cx) - s.cell / 2.0), float(Y(cy) - s.cell / 2.0), float(s.cell), float(s.cell));
    }
    void drawButton(G::Graphics& g, const RectD& r, const std::wstring& label, bool on, bool hov, bool focus) const {
        const G::RectF rf = RF(r);
        G::GraphicsPath p; roundRect(p, rf, float(5 * k_));
        G::LinearGradientBrush fb(G::PointF(0, rf.Y), G::PointF(0, rf.Y + rf.Height),
                                  on ? G::Color(255, 64, 66, 70) : (hov ? G::Color(255, 44, 45, 49) : G::Color(255, 34, 35, 38)),
                                  on ? G::Color(255, 48, 50, 54) : G::Color(255, 24, 25, 27));
        g.FillPath(&fb, &p);
        G::Pen e(on ? G::Color(255, 120, 122, 128) : G::Color(255, 56, 57, 61), 1.0f); g.DrawPath(&e, &p);
        if (on) {   // lamp
            const float d = float(6 * k_);
            G::SolidBrush lamp(kWhite); g.FillEllipse(&lamp, rf.X + float(8 * k_), rf.Y + rf.Height / 2 - d / 2, d, d);
        }
        textAt(g, label, {rf.X + (on ? float(8 * k_) : 0.0f), rf.Y, rf.Width - (on ? float(8 * k_) : 0.0f), rf.Height}, fBtn_.get(), on ? kWhite : kInk);
        if (focus) focusRing(g, {rf.X - 3, rf.Y - 3, rf.Width + 6, rf.Height + 6});
    }
    void drawDial(G::Graphics& g, ScaledStrip& s, double v, double cx, double cy) {
        if (!s.s || s.s->frames <= 0) return;
        drawSprite(g, s, int(std::lround(std::clamp(v, 0.0, 1.0) * (s.s->frames - 1))), cx, cy);
    }
    void capHover(G::Graphics& g, const RectD& r) const {
        G::GraphicsPath p; roundRect(p, RF({r.x + 1, r.y + 1, r.w - 2, r.h - 2}), float(4 * k_));
        G::SolidBrush hb(G::Color(16, 255, 255, 255)); g.FillPath(&hb, &p);
    }
    void paintTop() {
        if (!top_.dc) return;
        BitBlt(top_.dc, 0, 0, top_.w, top_.h, panel_.dc, 0, 0, SRCCOPY);
        G::Graphics g(top_.dc); setupG(g);
        using namespace mq5::pid;
        for (int i = 0; i < 2; ++i) {   // trims: rendered dials, values in their LCD windows
            const ParamID id = i == 0 ? Input : Output;
            const double cx = i == 0 ? kInKnobX : kOutKnobX;
            drawDial(g, io_, norm(id), cx, 32);
            const RectD w = kIoWin[i];
            lcd(g, paramText(id), {w.x + 1, w.y, w.w - 4, w.h}, fValueIO_.get(), kLcd, G::StringAlignmentFar);
            Target t; t.kind = Hit::Dial; t.id = id;
            if (isFocused(t)) focusRing(g, RC(cx, 32, kIoD + 14, kIoD + 14));
        }
        const auto& L = controller_->local;
        for (const auto& b : kTopBtns) {   // caps and legends are in the render; lamps and changing legends are live
            const RectD r{b.x, 16, b.w, 32};
            Target t; t.kind = Hit::Button; t.btn = b.b;
            if (isHover(Hit::Button, -1, b.b)) capHover(g, r);
            bool lamp = false;
            switch (b.b) {
            case Btn::AutoGain: lamp = norm(AutoGain) >= 0.5; break;
            case Btn::Bypass: lamp = norm(Bypass) >= 0.5; break;
            case Btn::Copy: lamp = copiedFlash_ > 0; break;
            case Btn::Spectrum: lamp = expanded(); break;
            case Btn::Range: {
                wchar_t t2[16]; swprintf(t2, 16, L"\u00B1%g dB", mq5::kRangeList[std::clamp(view().rangeIdx, 0, 4)]);
                fits(g, t2, RF({r.x + 4, r.y, r.w - 8, r.h}), fBtn_.get()); textAt(g, t2, RF(r), fBtn_.get(), kLegend); break;
            }
            case Btn::AB: textAt(g, L.activeBank == 0 ? L"A" : L"B", RF(r), fBig_.get(), kLegend); break;
            }
            if (lamp) ledLit(g, b.x + 13, 32, b.b == Btn::Bypass ? kLedRed : kLedWhite, 2.4);
            if (isFocused(t)) focusRing(g, {X(r.x) - 3, Y(r.y) - 3, float(r.w * k_) + 6, float(r.h * k_) + 6});
        }
        {   // preset LCD: < name (edited *) >
            const G::RectF r = RF(kPresetR);
            if (browserOpen_ || isHover(Hit::PresetField)) { G::SolidBrush hb(G::Color(14, 255, 255, 255)); g.FillRectangle(&hb, r); }
            std::wstring name = haveLoaded_ ? loadedName_ : L"Init";
            const auto snap = snapshot();
            const auto& ref = haveLoaded_ ? loadedSound_ : mq5::defaultSound().norm;
            if (snap != ref) name += L" *";
            textElided(g, name, {r.X + float(30 * k_), r.Y, r.Width - float(60 * k_), r.Height}, fMenuB_.get(), kLcd, G::StringAlignmentCenter);
            textAt(g, L"\u2039", {r.X, r.Y, float(28 * k_), r.Height}, fBig_.get(), isHover(Hit::PresetPrev) ? kLcd : kLcdDim);
            textAt(g, L"\u203A", {r.X + r.Width - float(28 * k_), r.Y, float(28 * k_), r.Height}, fBig_.get(), isHover(Hit::PresetNext) ? kLcd : kLcdDim);
            Target t; t.kind = Hit::PresetField;
            if (isFocused(t)) focusRing(g, {r.X - 3, r.Y - 3, r.Width + 6, r.Height + 6});
        }
        topDirty_ = false;
        ++stats_.layerRedraws;
    }
    void paintBand(int b) {
        auto& d = band_[size_t(b)];
        if (!d.dc) return;
        const RectD c = cellRect(b);
        BitBlt(d.dc, 0, 0, d.w, d.h, panel_.dc, int(std::lround(c.x * k_)), int(std::lround(c.y * k_)), SRCCOPY);
        G::Graphics g(d.dc); setupG(g);
        g.TranslateTransform(-float(std::lround(c.x * k_)), -float(std::lround(c.y * k_)));
        using namespace mq5::pid;
        const bool byp = norm(bp(b, BandBypass)) >= 0.5;
        const int m = mode(b);
        const G::Color ac = accent(b);
        const double x0 = c.x, y0 = c.y;
        // header lane: rendered lever at its detent; the selected mode's LED lit in the mode colour
        drawSprite(g, lever_, m, x0 + kLeverX, y0 + kLeverY);
        if (isHover(Hit::Lever, b)) { G::SolidBrush hb(G::Color(14, 255, 255, 255)); g.FillEllipse(&hb, RC(x0 + kLeverX, y0 + kLeverY, 46, 46)); }
        {
            const double a = kLeverAngles[m] * kPi / 180.0;
            const double tx = x0 + kLeverX + kLabelRX * std::sin(a), ty = y0 + kLeverY - kLabelRY * std::cos(a) - 4;
            ledLit(g, tx, ty + kLedDY, byp ? kLedDim : (m == 0 ? kLedWhite : ac), 1.8);
        }
        if (isHover(Hit::LeverLabel, b)) {
            const double a = kLeverAngles[hover_.index] * kPi / 180.0;
            const double tx = x0 + kLeverX + kLabelRX * std::sin(a), ty = y0 + kLeverY - kLabelRY * std::cos(a) - 4;
            G::SolidBrush hb(G::Color(18, 255, 255, 255)); g.FillRectangle(&hb, RC(tx, ty, 46, 16));
        }
        {   // the white square key: up, or pressed while its panel is open
            const bool open = overlay_ == b;
            drawSprite(g, key_, open ? 1 : 0, x0 + kKeyX, y0 + kKeyY);
            if (isHover(Hit::Key, b)) { G::SolidBrush hb(G::Color(30, 255, 255, 255)); g.FillRectangle(&hb, RC(x0 + kKeyX, y0 + kKeyY, kKeyS - 2, kKeyS - 2)); }
            Target t; t.kind = Hit::Key; t.band = b;
            if (isFocused(t)) focusRing(g, RC(x0 + kKeyX, y0 + kKeyY, kKeyS + 14, kKeyS + 14));
        }
        if (mq5::bandHasShape(b)) drawSprite(g, toggle_, norm(bp(b, Shape)) >= 0.5 ? 1 : 0, x0 + kToggleX, y0 + kToggleY);
        // the trio: rendered dials; readouts in the recessed LCD windows
        const ParamID aid = amountId(b);
        drawDial(g, knob_, norm(aid), x0 + kAmtX, y0 + kAmtY);
        drawDial(g, knob_, norm(bp(b, Freq)), x0 + kFrqX, y0 + kFrqY);
        drawDial(g, knob_, norm(bp(b, Q)), x0 + kQX, y0 + kQY);
        const G::Color val = byp ? kLcdDim : kLcd, leg = byp ? kLcdFaint : kLcdDim;
        auto win = [&](const RectD& r) { return RectD{x0 + r.x + 8, y0 + r.y, r.w - 16, r.h}; };
        {
            const RectD w = win(kAmtWin);
            lcd(g, byp ? std::wstring(L"OFF") : amountLabel(b), {w.x, w.y + 3, w.w, 14}, fSmall_.get(), byp ? kLcdDim : (m == 0 ? leg : ac), G::StringAlignmentNear, false);
            lcd(g, amountText(b), {w.x, w.y + 17, w.w, 26}, fValue_.get(), val, G::StringAlignmentNear, !byp);
        }
        {
            const RectD w = win(kFrqWin);
            lcd(g, paramText(bp(b, Freq)), w, fValueS_.get(), val, G::StringAlignmentFar, !byp);   // the unit names it
        }
        {
            const RectD w = win(kQWin);
            lcd(g, L"Q", w, fSmall_.get(), leg, G::StringAlignmentNear, false);
            wchar_t qt[16]; swprintf(qt, 16, L"%.2f", phys(bp(b, Q)));
            lcd(g, qt, w, fValueS_.get(), val, G::StringAlignmentFar, !byp);
        }
        for (int i = 0; i < 3; ++i) {
            const double cx[3] = {kAmtX, kFrqX, kQX}, cy[3] = {kAmtY, kFrqY, kQY};
            const ParamID ids[3] = {aid, bp(b, Freq), bp(b, Q)};
            Target t; t.kind = Hit::Dial; t.band = b; t.id = ids[i];
            if (isFocused(t)) focusRing(g, RC(x0 + cx[i], y0 + cy[i], kKnobD + 26, kKnobD + 26));
        }
        { Target t; t.kind = Hit::Lever; t.band = b; t.id = bp(b, Mode);
          if (isFocused(t)) focusRing(g, RC(x0 + kLeverX, y0 + kLeverY, 60, 60)); }
        bandDirty_[size_t(b)] = false;
        ++stats_.layerRedraws;
    }

    // ---------------------------------------------------------------- display
    double fx(double f) const { const auto p = plotRect(); return p.x + p.w * std::log(f / 20.0) / std::log(1000.0); }
    double range() const { return mq5::kRangeList[std::clamp(controller_->local.view.rangeIdx, 0, 4)]; }
    double dy(double db) const { const auto p = plotRect(); return p.y + p.h * (0.5 - db / (2 * range())); }
    void paintDispStatic() {   // the screen picture behind the live layers: true black, grid and axes (emitted light)
        if (!disp_.dc) return;
        const auto d = dispRect();
        const int ox = int(std::floor(d.x * k_)), oy = int(std::floor(d.y * k_));
        G::Graphics g(disp_.dc); setupG(g);
        { G::SolidBrush bk(kScrBlack); g.FillRectangle(&bk, 0, 0, disp_.w, disp_.h); }
        g.TranslateTransform(-float(ox), -float(oy));
        const auto p = plotRect();
        G::Pen grid(G::Color(255, 18, 20, 24), 1.0f), gridStrong(G::Color(255, 30, 33, 39), 1.0f), zero(G::Color(255, 52, 56, 64), 1.0f);
        const double fv[] = {20, 30, 40, 50, 60, 70, 80, 90, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000, 2000, 3000, 4000, 5000, 6000, 7000, 8000, 9000, 10000, 20000};
        for (double f : fv) {
            const bool major = f == 20 || f == 50 || f == 100 || f == 200 || f == 500 || f == 1000 || f == 2000 || f == 5000 || f == 10000 || f == 20000;
            g.DrawLine(major ? &gridStrong : &grid, X(fx(f)), Y(p.y), X(fx(f)), Y(p.y + p.h));
        }
        const std::pair<double, const wchar_t*> fl[] = {{20, L"20"}, {50, L"50"}, {100, L"100"}, {200, L"200"}, {500, L"500"}, {1000, L"1k"}, {2000, L"2k"}, {5000, L"5k"}, {10000, L"10k"}, {20000, L"20k"}};
        for (const auto& f : fl) textAt(g, f.second, RC(fx(f.first), p.y + p.h + 13, 44, 18), fAxis_.get(), kScrText);
        const double R = range();
        for (int j = -4; j <= 4; ++j) {
            const double db = R * j / 4;
            g.DrawLine(j == 0 ? &zero : ((j % 2) ? &grid : &gridStrong), X(p.x), Y(dy(db)), X(p.x + p.w), Y(dy(db)));
            if (j % 2 == 0) {
                wchar_t t[16]; swprintf(t, 16, j == 0 ? L"0" : L"%+g", db);
                textAt(g, minusSign(t), {X(p.x + p.w + 6), Y(dy(db) - 9), float(38 * k_), float(18 * k_)}, fAxis_.get(), kScrText, G::StringAlignmentNear);
            }
        }
        // spectrum level axis (left), its own scale: 0 .. -84 dBFS with a 4.5 dB/oct tilt about 1 kHz
        for (int j = 0; j <= 4; ++j) {
            const double lv = -21.0 * j;
            wchar_t t[16]; swprintf(t, 16, j == 0 ? L"0" : L"%g", lv);
            textAt(g, minusSign(t), {X(d.x + 2), Y(p.y + p.h * (j / 4.0) - 9), float(38 * k_), float(18 * k_)}, fAxis_.get(), kScrTextDim, G::StringAlignmentFar);
        }
        // units in the top margin, beside (not over) the axis numbers
        textAt(g, L"dBFS", {X(p.x + 4), Y(d.y + 2), float(60 * k_), float(14 * k_)}, fSmall_.get(), kScrTextDim, G::StringAlignmentNear);
        textAt(g, L"dB", {X(p.x + p.w - 64), Y(d.y + 2), float(60 * k_), float(14 * k_)}, fSmall_.get(), kScrText, G::StringAlignmentFar);
        dispStaticDirty_ = false;
    }
    // The cover glass over the picture: reflections, smudges and dust from the render, premultiplied for AlphaBlend.
    void buildGlass() {
        glassDib_.destroy();
        if (!gA.glass) return;
        const auto d = dispRect();
        const int gw = std::max(1, int(std::lround(d.w * k_))), gh = std::max(1, int(std::lround(d.h * k_)));
        G::Bitmap scaled(gw, gh, PixelFormat32bppPARGB);
        { G::Graphics gg(&scaled); gg.SetInterpolationMode(G::InterpolationModeHighQualityBicubic); gg.SetCompositingMode(G::CompositingModeSourceCopy);
          gg.DrawImage(gA.glass.get(), G::Rect(0, 0, gw, gh), 0, 0, int(gA.glass->GetWidth()), int(gA.glass->GetHeight()), G::UnitPixel); }
        if (!glassDib_.create(gw, gh)) return;
        G::BitmapData bd; G::Rect r(0, 0, gw, gh);
        if (scaled.LockBits(&r, G::ImageLockModeRead, PixelFormat32bppPARGB, &bd) != G::Ok) { glassDib_.destroy(); return; }
        for (int y = 0; y < gh; ++y)
            std::memcpy(static_cast<uint8_t*>(glassDib_.bits) + size_t(y) * gw * 4, static_cast<uint8_t*>(bd.Scan0) + size_t(y) * bd.Stride, size_t(gw) * 4);
        scaled.UnlockBits(&bd);
    }
    void paintGlass() {
        if (!expanded()) return;
        const auto d = dispRect();
        if (!glassDib_.dc || glassDib_.w != int(std::lround(d.w * k_))) buildGlass();
        if (!glassDib_.dc) return;
        BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        AlphaBlend(back_.dc, int(std::floor(d.x * k_)), int(std::floor(d.y * k_)), glassDib_.w, glassDib_.h, glassDib_.dc, 0, 0, glassDib_.w, glassDib_.h, bf);
    }
    // EQ response (exact, from the coefficient law actually loaded) plus the frozen live gain of PUMP/COMP/EXPAND.
    void computeCurve() {
        const auto snap = snapshot();
        const int rev = activeRev();
        const double F = liveLink_ ? liveLink_->rate.load() : 48000.0;
        if (snap != curveFor_ || rev != curveRev_ || F != curveRate_) {
            curveFor_ = snap; curveRev_ = rev; curveRate_ = F;
            traces_ = mq5::view::eqResponse(snap, F, 720, rev);
        }
        const double R = 2.0 * F;
        const size_t n = traces_.f.size();
        curveDb_.assign(n, 0.0);
        std::array<bool, 5> dyn{};
        for (int b = 0; b < 5; ++b) dyn[size_t(b)] = (mode(b) == 1 || mode(b) == 2) && creativeActive(b) && modDb_[size_t(b)] != 0.0;
        for (size_t i = 0; i < n; ++i) {
            double db = traces_.dbL[i];
            for (int b = 0; b < 5; ++b) {
                if (!dyn[size_t(b)]) continue;
                const double fc = std::min(phys(bp(b, mq5::pid::Freq)), 0.475 * F), q = phys(bp(b, mq5::pid::Q));
                const double G = std::pow(10.0, modDb_[size_t(b)] / 20.0);
                std::complex<double> H;
                const bool shelf = mq5::bandHasShape(b) && norm(bp(b, mq5::pid::Shape)) < 0.5;
                if (shelf) {
                    const double A = std::pow(10.0, modDb_[size_t(b)] / 40.0), K = std::clamp(std::sqrt(2.0) * std::pow(0.7 / q, 0.18), 1.18, 1.9);
                    H = b == 0 ? mq5::xfer::lowShelf(traces_.f[i], R, fc, K, A) : mq5::xfer::highShelf(traces_.f[i], R, fc, K, A);
                } else {
                    const auto s = mq5::xfer::svf(mq5::xfer::pAt(traces_.f[i], R, std::tan(mq5::kPi * fc / R)), 1.0 / q);
                    H = 1.0 + (G - 1.0) * (1.0 / q) * s.bp;
                }
                db += 20.0 * std::log10(std::max(std::abs(H), 1e-12));
            }
            curveDb_[i] = db;
        }
        // colour along frequency: neutral EQ, creative regions blended in linear light (S3)
        constexpr int kStops = 256;
        stopColors_.resize(kStops); stopPos_.resize(kStops);
        struct Act { double w; double fc, q; int b; bool shelf; double r, g, bl; };
        std::vector<Act> acts;
        for (int b = 0; b < 5; ++b) {
            if (!creativeActive(b)) continue;
            const double amt = phys(amountId(b));
            const double frac = mode(b) <= 1 ? std::fabs(amt) / 18.0 : std::fabs(amt) / 100.0;
            const G::Color c = accent(b);
            acts.push_back({smooth3(frac / 0.10), std::min(phys(bp(b, mq5::pid::Freq)), 0.475 * F), phys(bp(b, mq5::pid::Q)), b,
                            mq5::bandHasShape(b) && norm(bp(b, mq5::pid::Shape)) < 0.5, toLin(c.GetR()), toLin(c.GetG()), toLin(c.GetB())});
        }
        const auto p = plotRect();
        const double nr = toLin(kNeutral.GetR()), ng = toLin(kNeutral.GetG()), nb = toLin(kNeutral.GetB());
        for (int s = 0; s < kStops; ++s) {
            const double t = double(s) / (kStops - 1);
            const double f = 20.0 * std::pow(1000.0, t);
            double W = 0, P = 1, r = 0, gg = 0, bb = 0;
            for (const auto& a : acts) {
                double sel;
                const auto pv = mq5::xfer::pAt(f, R, std::tan(mq5::kPi * a.fc / R));
                if (a.shelf) { const auto h = a.b == 0 ? 1.0 / (1.0 + pv) : pv / (1.0 + pv); sel = std::norm(h); }
                else { const auto v = mq5::xfer::svf(pv, 1.0 / a.q); sel = std::norm((1.0 / a.q) * v.bp); }
                double u = a.w * std::clamp(sel, 0.0, 1.0);
                u *= smooth3(u / 0.08);
                W += u; P *= (1.0 - u);
                r += u * a.r; gg += u * a.g; bb += u * a.bl;
            }
            const double A = 1.0 - P;
            double cr = nr, cg = ng, cb = nb;
            if (W > 1e-9) { cr = (1 - A) * nr + A * r / W; cg = (1 - A) * ng + A * gg / W; cb = (1 - A) * nb + A * bb / W; }
            stopColors_[size_t(s)] = G::Color(255, toSrgb(cr), toSrgb(cg), toSrgb(cb));
            stopPos_[size_t(s)] = G::REAL(t);
        }
        (void)p;
        curveDirty_ = false;
    }
    void paintDisplay(G::Graphics& g) {
        const auto d = dispRect();
        const int ox = int(std::floor(d.x * k_)), oy = int(std::floor(d.y * k_));
        BitBlt(back_.dc, ox, oy, disp_.w, disp_.h, disp_.dc, 0, 0, SRCCOPY);
        const auto p = plotRect();
        G::RectF clip(X(p.x), Y(p.y - 6), float(p.w * k_), float((p.h + 12) * k_));
        g.SetClip(clip);
        // spectrum: input as a faint field, output as a restrained gray outline with low-opacity fill
        if (!spec_.post.empty() && spec_.freq.size() == spec_.post.size()) {
            auto sy = [&](double db, double f) { const double t = db + 4.5 * std::log2(f / 1000.0); return Y(p.y + p.h * std::clamp(-t / 84.0, 0.0, 1.03)); };
            auto draw = [&](const std::vector<float>& s, int fillA, int lineA) {
                pts_.clear();
                for (size_t i = 0; i < s.size();) {   // sparse low bins repeat over columns: one point per run, linear between
                    size_t j = i + 1;
                    while (j < s.size() && s[j] == s[i]) ++j;
                    const size_t m = (i + j - 1) / 2;
                    const double f = spec_.freq[m];
                    if (f >= 18 && f <= 22000) pts_.push_back({X(fx(f)), sy(s[m], f)});
                    i = j;
                }
                if (pts_.size() < 2) return;
                poly_ = pts_;
                poly_.push_back({pts_.back().X, Y(p.y + p.h + 8)}); poly_.push_back({pts_.front().X, Y(p.y + p.h + 8)});
                G::LinearGradientBrush fb(G::PointF(0, Y(p.y)), G::PointF(0, Y(p.y + p.h + 8)), G::Color(BYTE(fillA), 150, 162, 182), G::Color(BYTE(fillA / 5), 120, 130, 150));
                g.FillPolygon(&fb, poly_.data(), int(poly_.size()));
                if (lineA > 0) {
                    G::Pen glow(G::Color(BYTE(lineA / 6), 170, 182, 200), std::max(2.0f, float(3.0 * k_))); glow.SetLineJoin(G::LineJoinRound); g.DrawLines(&glow, pts_.data(), int(pts_.size()));
                    G::Pen lp(G::Color(BYTE(lineA), 176, 186, 202), std::max(1.0f, float(1.1 * k_))); lp.SetLineJoin(G::LineJoinRound); g.DrawLines(&lp, pts_.data(), int(pts_.size()));
                }
            };
            draw(spec_.pre, 14, 0);
            draw(spec_.post, 34, 120);
        }
        // the response: ONE path, coloured per pixel by frequency through a horizontal gradient brush
        if (!traces_.f.empty()) {
            pts_.clear();
            const double top = range() * 1.03;   // beyond the selected range the stroke rides the edge (marked below)
            for (size_t i = 0; i < traces_.f.size(); ++i) {
                const double f = traces_.f[i];
                if (f < 19 || f > 21000) continue;
                pts_.push_back({X(fx(f)), Y(dy(std::clamp(curveDb_[i], -top, top)))});
            }
            if (pts_.size() >= 2) {
                G::LinearGradientBrush lg(G::PointF(X(p.x) - 1.0f, 0.0f), G::PointF(X(p.x + p.w) + 1.0f, 0.0f), kNeutral, kNeutral);
                if (stopColors_.size() >= 2) lg.SetInterpolationColors(stopColors_.data(), stopPos_.data(), int(stopColors_.size()));
                G::Pen glow(&lg, float(5.0 * k_)); glow.SetLineJoin(G::LineJoinRound);
                G::ColorMatrix cm = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, 0.16f, 0}, {0, 0, 0, 0, 1}}};
                (void)cm;
                {   // bloom: the same gradient, wide and faint, under the stroke (an emissive line on an OLED panel)
                    std::vector<G::Color> soft(stopColors_.size());
                    for (size_t i = 0; i < soft.size(); ++i) soft[i] = withA(stopColors_[i], 38);
                    G::LinearGradientBrush lb(G::PointF(X(p.x) - 1.0f, 0.0f), G::PointF(X(p.x + p.w) + 1.0f, 0.0f), withA(kNeutral, 38), withA(kNeutral, 38));
                    if (soft.size() >= 2) lb.SetInterpolationColors(soft.data(), stopPos_.data(), int(soft.size()));
                    G::Pen bloom(&lb, std::max(3.0f, float(6.5 * k_))); bloom.SetLineJoin(G::LineJoinRound);
                    g.DrawLines(&bloom, pts_.data(), int(pts_.size()));
                }
                G::Pen pen(&lg, std::max(1.6f, float(2.0 * k_))); pen.SetLineJoin(G::LineJoinRound); pen.SetStartCap(G::LineCapRound); pen.SetEndCap(G::LineCapRound);
                g.DrawLines(&pen, pts_.data(), int(pts_.size()));
                if (traces_.crossfeed || splitLR()) {   // mixed routes: the other channel's actual response, labelled
                    std::vector<G::PointF> r;
                    for (size_t i = 0; i < traces_.f.size(); ++i) if (traces_.f[i] >= 19 && traces_.f[i] <= 21000) r.push_back({X(fx(traces_.f[i])), Y(dy(std::clamp(traces_.dbR[i], -top, top)))});
                    G::Pen rp(G::Color(160, 150, 154, 162), std::max(1.0f, float(1.4 * k_))); rp.SetDashStyle(G::DashStyleDash);
                    if (r.size() >= 2) g.DrawLines(&rp, r.data(), int(r.size()));
                    textAt(g, L"L solid  •  R dashed", {X(p.x + 8), Y(p.y + 4), float(200 * k_), float(16 * k_)}, fSmall_.get(), kInkDim, G::StringAlignmentNear);
                }
            }
        }
        g.ResetClip();
        // off-scale indication: where the actual response leaves the selected range, mark its extreme value
        if (!curveDb_.empty()) {
            size_t lo = 0, hi = 0;
            for (size_t i = 0; i < curveDb_.size(); ++i) {
                if (traces_.f[i] < 20 || traces_.f[i] > 20000) continue;
                if (curveDb_[i] < curveDb_[lo]) lo = i;
                if (curveDb_[i] > curveDb_[hi]) hi = i;
            }
            const double R = range();
            for (int k2 = 0; k2 < 2; ++k2) {
                const size_t i = k2 == 0 ? lo : hi;
                const double v = curveDb_[i];
                if ((k2 == 0 && v >= -R * 1.03) || (k2 == 1 && v <= R * 1.03)) continue;
                wchar_t t[32]; swprintf(t, 32, k2 == 0 ? L"\u25BC %.1f dB" : L"\u25B2 %+.1f dB", v);
                const double xx = fx(traces_.f[i]);
                textAt(g, minusSign(t), {X(xx - 60), Y(k2 == 0 ? p.y + p.h - 22 : p.y + 4), float(120 * k_), float(18 * k_)}, fSmall_.get(), kWhite);
            }
        }
        ++stats_.displayFrames;
    }
    bool splitLR() const { for (size_t i = 0; i < traces_.dbL.size(); ++i) if (std::fabs(traces_.dbL[i] - traces_.dbR[i]) > 1e-3) return true; return false; }
    void paintMeters(G::Graphics& g) {   // the rendered ladders, lit: 12 segments per channel, -48..0 dBFS
        static constexpr double th[12] = {-48, -42, -36, -30, -24, -18, -12, -9, -6, -3, -1, -0.1};
        for (int i = 0; i < 4; ++i) {
            const double x = kMeterR.x + 6 + (i / 2) * 42 + (i % 2) * 17;
            const double db = 20 * std::log10(std::max(1e-6, meter_[size_t(i)]));
            for (int j = 0; j < 12; ++j) {
                if (db < th[j]) break;
                const int s = 11 - j;
                const G::Color c = j == 11 ? kLedRed : (j >= 9 ? G::Color(255, 255, 190, 90) : G::Color(255, 226, 232, 236));
                const RectD seg{x + 0.5, kMeterR.y + 3 + s * 2.45, 10, 1.8};
                G::SolidBrush glow(withA(c, 50)); g.FillRectangle(&glow, RF({seg.x - 1, seg.y - 0.8, seg.w + 2, seg.h + 1.6}));
                G::SolidBrush sb(c); g.FillRectangle(&sb, RF(seg));
            }
        }
    }
    void paintOverlay(G::Graphics& g) {
        RectD pr{};
        const auto items = overlayItems(pr);
        const double e = 1.0 - (1.0 - ovAnim_) * (1.0 - ovAnim_);
        const BYTE A = BYTE(std::lround(255 * e));
        const G::RectF r = RF(pr);
        for (int i = 3; i >= 1; --i) {
            const float gr = float(i) * 3.0f * float(k_);
            G::GraphicsPath sp; roundRect(sp, {r.X - gr, r.Y - gr + float(4 * k_), r.Width + 2 * gr, r.Height + 2 * gr}, float(8 * k_) + gr);
            G::SolidBrush sb(G::Color(BYTE((30 - 8 * i) * e), 0, 0, 0)); g.FillPath(&sb, &sp);
        }
        G::GraphicsPath body; roundRect(body, r, float(8 * k_));
        G::SolidBrush fill(G::Color(BYTE(246 * e), 20, 20, 22)); g.FillPath(&fill, &body);
        G::Pen edge(G::Color(BYTE(70 * e), 255, 255, 255), 1.0f); g.DrawPath(&edge, &body);
        const int b = overlay_;
        const G::Color ac = mode(b) == 0 ? kWhite : accent(b);
        std::wstring title = kModeNames[mode(b)];
        if (mode(b) == 2 && phys(amountId(b)) > 0) title = L"EXPAND";
        if (mode(b) == 3 && phys(amountId(b)) > 0) title = L"DECLIP";
        title += L"  •  " + paramText(bp(b, mq5::pid::Freq));
        textAt(g, title, {r.X + float(46 * k_), r.Y + float(8 * k_), r.Width - float(92 * k_), float(30 * k_)}, fMenuB_.get(), withA(ac, A));
        { G::Pen u(withA(ac, int(A * 0.8)), std::max(1.0f, float(2 * k_))); g.DrawLine(&u, r.X + float(46 * k_), r.Y + float(40 * k_), r.X + r.Width - float(46 * k_), r.Y + float(40 * k_)); }
        const OvItem* menuField = nullptr;
        for (const auto& it : items) {
            const G::RectF ir = RF(it.r);
            const bool hov = hover_.kind == it.kind && hover_.id == it.id && (it.kind != Hit::OvMenu || hover_.index == it.count);
            switch (it.kind) {
            case Hit::OvPower: {
                const bool on = norm(it.id) < 0.5;
                G::GraphicsPath pp; roundRect(pp, ir, float(5 * k_)); G::SolidBrush pb(hov ? G::Color(A, 52, 53, 57) : G::Color(A, 36, 37, 40)); g.FillPath(&pb, &pp);
                const float cx = ir.X + ir.Width / 2, cy = ir.Y + ir.Height / 2, rr = float(7 * k_);
                G::Pen pen(on ? withA(ac, A) : G::Color(A, 120, 122, 128), std::max(1.2f, float(1.8 * k_))); pen.SetStartCap(G::LineCapRound); pen.SetEndCap(G::LineCapRound);
                g.DrawArc(&pen, cx - rr, cy - rr + float(k_), 2 * rr, 2 * rr, -50.0f, 280.0f);
                g.DrawLine(&pen, cx, cy - rr - float(k_), cx, cy + float(k_));
                break;
            }
            case Hit::OvClose: {
                if (hov) { G::GraphicsPath hp; roundRect(hp, ir, float(5 * k_)); G::SolidBrush hb(G::Color(A, 52, 53, 57)); g.FillPath(&hb, &hp); }
                const float cx = ir.X + ir.Width / 2, cy = ir.Y + ir.Height / 2, x = float(6 * k_);
                G::Pen xp(G::Color(A, 220, 222, 226), std::max(1.2f, float(1.8 * k_))); xp.SetStartCap(G::LineCapRound); xp.SetEndCap(G::LineCapRound);
                g.DrawLine(&xp, cx - x, cy - x, cx + x, cy + x); g.DrawLine(&xp, cx - x, cy + x, cx + x, cy - x);
                break;
            }
            case Hit::OvKeySpot: {   // the key, seen through the panel: the same spot closes it
                G::GraphicsPath kp; roundRect(kp, ir, float(3.5 * k_));
                G::Pen kpen(hov ? G::Color(A, 240, 242, 246) : G::Color(A, 150, 152, 158), std::max(1.0f, float(1.2 * k_))); g.DrawPath(&kpen, &kp);
                const float cx = ir.X + ir.Width / 2, cy = ir.Y + ir.Height / 2, x = float(5 * k_);
                g.DrawLine(&kpen, cx - x, cy - x, cx + x, cy + x); g.DrawLine(&kpen, cx - x, cy + x, cx + x, cy - x);
                break;
            }
            case Hit::OvDrop: {
                textAt(g, it.label, {ir.X + float(2 * k_), ir.Y - float(17 * k_), ir.Width, float(16 * k_)}, fSmall_.get(), G::Color(A, 160, 162, 168), G::StringAlignmentNear);
                const bool open = menuId_ == it.id;
                G::GraphicsPath fp; roundRect(fp, ir, float(5 * k_));
                G::SolidBrush fb(hov || open ? G::Color(A, 48, 49, 53) : G::Color(A, 34, 35, 38)); g.FillPath(&fb, &fp);
                textAt(g, segLabel(it.id, mq5::maps::discrete(norm(it.id), it.count), it.count), {ir.X + float(10 * k_), ir.Y, ir.Width - float(30 * k_), ir.Height},
                       fMenuB_.get(), G::Color(A, 240, 242, 246), G::StringAlignmentNear);
                const float cx = ir.X + ir.Width - float(14 * k_), cy = ir.Y + ir.Height / 2, s = float(4 * k_);
                G::Pen cp(G::Color(A, 160, 162, 168), std::max(1.0f, float(1.5 * k_)));
                G::PointF ch[3] = {{cx - s, cy - s / 2}, {cx, cy + s / 2}, {cx + s, cy - s / 2}}; g.DrawLines(&cp, ch, 3);
                if (open) menuField = &it;
                break;
            }
            case Hit::OvKnob: {
                const float cx = ir.X + ir.Width / 2, cy = ir.Y + float(38 * k_), rad = float(18 * k_);
                textAt(g, it.label, {ir.X, ir.Y, ir.Width, float(18 * k_)}, fSmall_.get(), G::Color(A, 160, 162, 168));
                const double v = norm(it.id);
                const bool bip = it.id % 100 == mq5::pid::Offset;
                G::Pen track(G::Color(A, 58, 58, 62), float(3 * k_)); track.SetStartCap(G::LineCapRound); track.SetEndCap(G::LineCapRound);
                g.DrawArc(&track, cx - rad, cy - rad, 2 * rad, 2 * rad, 135.0f, 270.0f);
                const float a0 = bip ? 270.0f : 135.0f, a1 = 135.0f + 270.0f * float(v);
                if (std::fabs(a1 - a0) > 0.5f) { G::Pen val(withA(ac, A), float(3 * k_)); val.SetStartCap(G::LineCapRound); val.SetEndCap(G::LineCapRound);
                    g.DrawArc(&val, cx - rad, cy - rad, 2 * rad, 2 * rad, std::min(a0, a1), std::fabs(a1 - a0)); }
                const float cr = float(13 * k_);
                G::SolidBrush bodyb(hov ? G::Color(A, 52, 53, 57) : G::Color(A, 36, 37, 40)); g.FillEllipse(&bodyb, cx - cr, cy - cr, 2 * cr, 2 * cr);
                const double ang = (135.0 + 270.0 * v) * kPi / 180.0;
                G::Pen ptr(G::Color(A, 240, 242, 246), float(2 * k_)); ptr.SetStartCap(G::LineCapRound); ptr.SetEndCap(G::LineCapRound);
                g.DrawLine(&ptr, cx + float(std::cos(ang)) * cr * 0.25f, cy + float(std::sin(ang)) * cr * 0.25f, cx + float(std::cos(ang)) * cr * 0.95f, cy + float(std::sin(ang)) * cr * 0.95f);
                textAt(g, paramText(it.id), {ir.X, ir.Y + float(60 * k_), ir.Width, float(22 * k_)}, fMenuB_.get(), G::Color(A, 240, 242, 246));
                break;
            }
            default: break;
            }
        }
        if (menuField) {
            double mx = 1e9, my = 1e9, mx2 = -1e9, my2 = -1e9;
            for (const auto& it : items) if (it.kind == Hit::OvMenu) { mx = std::min(mx, it.r.x); my = std::min(my, it.r.y); mx2 = std::max(mx2, it.r.x + it.r.w); my2 = std::max(my2, it.r.y + it.r.h); }
            const G::RectF mr(X(mx), Y(my - 3), float((mx2 - mx) * k_), float((my2 - my + 6) * k_));
            G::GraphicsPath mp; roundRect(mp, mr, float(6 * k_));
            G::SolidBrush mb(G::Color(252, 28, 28, 31)); g.FillPath(&mb, &mp);
            G::Pen me(G::Color(90, 255, 255, 255), 1.0f); g.DrawPath(&me, &mp);
            const int cur = mq5::maps::discrete(norm(menuField->id), menuField->count);
            for (const auto& it : items) {
                if (it.kind != Hit::OvMenu) continue;
                const G::RectF ir = RF(it.r);
                if (hover_.kind == Hit::OvMenu && hover_.index == it.count) { G::SolidBrush hb(G::Color(255, 52, 53, 58)); g.FillRectangle(&hb, ir); }
                textAt(g, segLabel(it.id, it.count, menuField->count), {ir.X + float(26 * k_), ir.Y, ir.Width - float(30 * k_), ir.Height}, fMenu_.get(),
                       it.count == cur ? withA(ac, 255) : kWhite, G::StringAlignmentNear);
                if (it.count == cur) textAt(g, L"✓", {ir.X + float(4 * k_), ir.Y, float(20 * k_), ir.Height}, fMenu_.get(), withA(ac, 255));
            }
        }
    }
    void paintBrowser(G::Graphics& g) {
        const RectD br = browserRect();
        const G::RectF r = RF(br);
        for (int i = 3; i >= 1; --i) {
            const float gr = float(i) * 3.0f * float(k_);
            G::GraphicsPath sp; roundRect(sp, {r.X - gr, r.Y - gr + float(4 * k_), r.Width + 2 * gr, r.Height + 2 * gr}, float(8 * k_) + gr);
            G::SolidBrush sb(G::Color(BYTE(30 - 8 * i), 0, 0, 0)); g.FillPath(&sb, &sp);
        }
        G::GraphicsPath body; roundRect(body, r, float(8 * k_));
        G::SolidBrush fill(G::Color(250, 20, 20, 22)); g.FillPath(&fill, &body);
        G::Pen edge(G::Color(70, 255, 255, 255), 1.0f); g.DrawPath(&edge, &body);
        textAt(g, L"PRESETS", {r.X + float(16 * k_), r.Y + float(10 * k_), float(200 * k_), float(28 * k_)}, fMenuB_.get(), kWhite, G::StringAlignmentNear);
        textAt(g, L"↑↓ browse  •  Enter load  •  Esc close", {r.X + r.Width - float(330 * k_), r.Y + float(10 * k_), float(316 * k_), float(28 * k_)},
               fSmall_.get(), kInkDim, G::StringAlignmentFar);
        const wchar_t* groups[3] = {L"Factory", L"User", L"Favorites"};
        for (int i = 0; i < 3; ++i) {
            const RectD gr{br.x + 8, br.y + 48 + 34.0 * i, kPbNavW - 16, 30};
            const G::RectF rf = RF(gr);
            if (pbGroup_ == i || (hover_.kind == Hit::PbGroup && hover_.index == i)) {
                G::GraphicsPath p; roundRect(p, rf, float(5 * k_)); G::SolidBrush hb(pbGroup_ == i ? G::Color(255, 52, 53, 58) : G::Color(255, 36, 37, 40)); g.FillPath(&hb, &p);
            }
            textAt(g, groups[i], {rf.X + float(10 * k_), rf.Y, rf.Width, rf.Height}, fMenu_.get(), pbGroup_ == i ? kWhite : kInk, G::StringAlignmentNear);
        }
        { G::Pen sep(G::Color(255, 44, 44, 48), 1.0f); g.DrawLine(&sep, X(br.x + kPbNavW - 2), Y(br.y + 46), X(br.x + kPbNavW - 2), Y(br.y + br.h - 52)); }
        const auto list = visibleList();
        if (list.empty())
            textAt(g, pbGroup_ == 1 ? L"No user presets yet: use Save As" : L"No favorites yet: click ☆ to add one",
                   {X(br.x + kPbNavW + 10), Y(br.y + 56), float((br.w - kPbNavW - 20) * k_), float(26 * k_)}, fMenu_.get(), kInkDim, G::StringAlignmentNear);
        for (int row = 0; row < pbRows() && pbScroll_ + row < int(list.size()); ++row) {
            const int i = pbScroll_ + row;
            const auto& e = *list[size_t(i)];
            const RectD rr{br.x + kPbNavW, br.y + 48 + kPbRow * row, br.w - kPbNavW - 12, kPbRow};
            const G::RectF rf = RF(rr);
            const bool loaded = e.p.uuid == loadedUuid_ || (!haveLoaded_ && e.p.name == "Init" && e.p.factory);
            if (i == pbFocus_) { G::SolidBrush fb(G::Color(255, 46, 47, 52)); g.FillRectangle(&fb, rf); }
            else if (hover_.kind == Hit::PbItem && hover_.index == i) { G::SolidBrush hb(G::Color(255, 32, 33, 36)); g.FillRectangle(&hb, rf); }
            if (loaded) { G::SolidBrush lb(kWhite); g.FillRectangle(&lb, rf.X, rf.Y + float(6 * k_), float(3 * k_), rf.Height - float(12 * k_)); }
            textElided(g, widen(e.p.name), {rf.X + float(12 * k_), rf.Y, rf.Width - float(48 * k_), rf.Height}, loaded ? fMenuB_.get() : fMenu_.get(),
                       loaded ? kWhite : kInk, G::StringAlignmentNear);
            const bool fav = favorites_.count(e.p.uuid) > 0;
            textAt(g, fav ? L"★" : L"☆", {rf.X + rf.Width - float(34 * k_), rf.Y, float(30 * k_), rf.Height}, fMenuB_.get(), fav ? G::Color(255, 255, 200, 90) : kInkDim);
        }
        const int n = int(list.size());
        if (n > pbRows()) {   // scroll position
            const double h = br.h - 54 - 48, t = double(pbScroll_) / std::max(1, n - pbRows()), sz = h * pbRows() / n;
            G::SolidBrush sbb(G::Color(255, 70, 72, 77));
            g.FillRectangle(&sbb, X(br.x + br.w - 7), Y(br.y + 48 + (h - sz) * t), float(3 * k_), float(sz * k_));
        }
        drawButton(g, {br.x + 12, br.y + br.h - 42, 120, 30}, L"SAVE AS…", false, hover_.kind == Hit::PbSave, false);
        if (!pbError_.empty()) textAt(g, pbError_, {X(br.x + 370), Y(br.y + br.h - 42), float(140 * k_), float(30 * k_)}, fSmall_.get(), G::Color(255, 255, 140, 120), G::StringAlignmentFar);
    }
    void paintGrip(G::Graphics& g) {
        G::Pen p(isHover(Hit::Grip) || gripping_ ? kInk : kInkFaint, std::max(1.0f, float(1.2 * k_)));
        const float x = X(kW - 4), y = Y(designH() - 4);
        for (int i = 1; i <= 3; ++i) g.DrawLine(&p, x - float(5 * i * k_), y, x, y - float(5 * i * k_));
    }
    void onPaint() {
        LARGE_INTEGER t0, fq; QueryPerformanceCounter(&t0); QueryPerformanceFrequency(&fq);
        PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd_, &ps);
        if (back_.dc && panel_.dc) {
            if (staticDirty_) { paintStatic(); dispStaticDirty_ = true; ++stats_.fullRedraws; }
            if (topDirty_) paintTop();
            for (int b = 0; b < 5; ++b) if (bandDirty_[size_t(b)]) paintBand(b);
            if (expanded() && dispStaticDirty_) paintDispStatic();
            if (curveDirty_) computeCurve();
            BitBlt(back_.dc, 0, 0, back_.w, back_.h, panel_.dc, 0, 0, SRCCOPY);
            BitBlt(back_.dc, 0, 0, top_.w, top_.h, top_.dc, 0, 0, SRCCOPY);
            for (int b = 0; b < 5; ++b) {
                const RectD c = cellRect(b);
                BitBlt(back_.dc, int(std::lround(c.x * k_)), int(std::lround(c.y * k_)), band_[size_t(b)].w, band_[size_t(b)].h, band_[size_t(b)].dc, 0, 0, SRCCOPY);
            }
            if (expanded()) { G::Graphics g(back_.dc); setupG(g); paintDisplay(g); }
            paintGlass();
            {
                G::Graphics g(back_.dc); setupG(g);
                paintMeters(g);
                paintGrip(g);
                if (overlay_ >= 0) paintOverlay(g);
                if (browserOpen_) paintBrowser(g);
            }
            BitBlt(dc, 0, 0, back_.w, back_.h, back_.dc, 0, 0, SRCCOPY);
        }
        EndPaint(hwnd_, &ps);
        LARGE_INTEGER t1; QueryPerformanceCounter(&t1);
        const int i = stats_.count % FrameStats::kN;
        stats_.paintMs[i] = double(t1.QuadPart - t0.QuadPart) * 1000.0 / double(fq.QuadPart);
        stats_.intervalMs[i] = lastPaint_.QuadPart ? double(t0.QuadPart - lastPaint_.QuadPart) * 1000.0 / double(fq.QuadPart) : 0.0;
        lastPaint_ = t0; ++stats_.count;
    }
    void onTimer(bool frameTick) {
        // host-side changes (automation, presets loaded by the host, undo): redraw only what changed
        const auto s = snapshot();
        if (s != polled_) {
            const auto& T = mq5::paramTable();
            for (int i = 0; i < mq5::kParamCount; ++i) if (s[size_t(i)] != polled_[size_t(i)]) markParam(T[size_t(i)].id);
            polled_ = s; pending_ = true;
        }
        const auto& L = controller_->local;
        if (L.view.spectrumVisible != polledView_.spectrumVisible) { polledView_ = L.view; worker_.setAnalyze(expanded()); requestSize(logicalW_); return; }
        (void)frameTick;
        if (L.view.rangeIdx != polledView_.rangeIdx || L.activeBank != polledBank_ || L.bank[size_t(L.activeBank)].rev != polledRev_) {
            polledView_ = L.view; polledBank_ = L.activeBank; polledRev_ = L.bank[size_t(L.activeBank)].rev;
            dispStaticDirty_ = curveDirty_ = topDirty_ = true; pending_ = true;
        }
        if (copiedFlash_ > 0 && --copiedFlash_ == 0) { topDirty_ = true; pending_ = true; }
        if (overlay_ >= 0 && ovAnim_ < 1.0) { ovAnim_ = std::min(1.0, ovAnim_ + 0.2); pending_ = true; }
        // live data from the worker: spectrum, meters, module gains
        bool live = false;
        if (worker_.take(specTmp_, spec_.gen)) {
            std::swap(spec_, specTmp_);
            for (int i = 0; i < 4; ++i) {   // meter ballistics: instant attack, 24 dB/s fall
                const double fall = std::pow(10.0, -24.0 * 0.015 / 20.0);
                meter_[size_t(i)] = std::max(double(spec_.peak[i]), meter_[size_t(i)] * fall);
                if (meter_[size_t(i)] < 1e-6) meter_[size_t(i)] = 0;
            }
            live = true;
        }
        if (auto l = liveLink_) {
            for (int b = 0; b < 5; ++b) {
                double t = 0.0;
                if ((mode(b) == 1 || mode(b) == 2) && creativeActive(b)) t = l->dynDb[size_t(b)].load(std::memory_order_relaxed);
                if (!std::isfinite(t)) t = 0.0;
                if (t != modDb_[size_t(b)]) { modDb_[size_t(b)] = t; curveDirty_ = true; live = true; }
            }
        }
        if (pending_ || live) {   // paint now, at the tick: a flood of mouse messages cannot starve WM_PAINT
            pending_ = false;
            if (frameTick) RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            else InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }

    // ---------------------------------------------------------------- window class
    static int& classUsers() { static int n = 0; return n; }
    static bool registerClass() {
        if (classUsers()++ > 0) return true;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof wc; wc.style = CS_DBLCLKS; wc.lpfnWndProc = &Editor::wndProc;
        wc.hInstance = moduleInstance(); wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = kClassName;
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) { --classUsers(); return false; }
        return true;
    }
    static void unregisterClass() { if (classUsers() > 0 && --classUsers() == 0) UnregisterClassW(kClassName, moduleInstance()); }
    static int16 vkToVst(WPARAM vk) {
        switch (vk) {
        case VK_TAB: return KEY_TAB; case VK_RETURN: return KEY_RETURN; case VK_ESCAPE: return KEY_ESCAPE; case VK_SPACE: return KEY_SPACE;
        case VK_UP: return KEY_UP; case VK_DOWN: return KEY_DOWN; case VK_LEFT: return KEY_LEFT; case VK_RIGHT: return KEY_RIGHT;
        case VK_HOME: return KEY_HOME; case VK_END: return KEY_END; case VK_PRIOR: return KEY_PAGEUP; case VK_NEXT: return KEY_PAGEDOWN;
        case VK_BACK: return KEY_BACK; case VK_DELETE: return KEY_DELETE;
        default: return 0;
        }
    }
    static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto* self = reinterpret_cast<Editor*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (!self) return DefWindowProcW(h, msg, wp, lp);
        switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: self->onPaint(); return 0;
        case WM_TIMER: if (wp == kTimerId) self->onTimer(false); return 0;
        case kMsgFrame: {
            self->clock_.ack();
            LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f);
            auto& st = self->stats_;
            st.tickMs[st.ticks % FrameStats::kN] = self->lastTick_.QuadPart ? double(t.QuadPart - self->lastTick_.QuadPart) * 1000.0 / double(f.QuadPart) : 0.0;
            self->lastTick_ = t; ++st.ticks; st.clockMode = self->clock_.usingDwm.load();
            self->onTimer(true);
            return 0;
        }
        case WM_SIZE: self->relayout(); return 0;
        case WM_LBUTTONDOWN: self->onDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), wp, false); return 0;
        case WM_LBUTTONDBLCLK: self->onDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), wp, true); return 0;
        case WM_RBUTTONDOWN: self->onRightDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); return 0;
        case WM_CTLCOLOREDIT:
            if (reinterpret_cast<HWND>(lp) == self->edit_) {
                HDC dc = reinterpret_cast<HDC>(wp);
                SetTextColor(dc, RGB(236, 238, 242)); SetBkColor(dc, RGB(14, 14, 15));
                return reinterpret_cast<LRESULT>(self->editBrush_);
            }
            break;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                POINT p; GetCursorPos(&p); ScreenToClient(h, &p);
                if (self->hit(p.x, p.y).kind == Hit::Grip || self->gripping_) { SetCursor(LoadCursor(nullptr, IDC_SIZENWSE)); return TRUE; }
            }
            break;
        case WM_MOUSEMOVE: self->onMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), wp); return 0;
        case WM_LBUTTONUP: self->onUp(); return 0;
        case WM_MOUSELEAVE: self->hover_ = Target{}; self->hoverCode_ = -1; self->staticDirty_ = self->topDirty_ = true; self->bandDirty_.fill(true); self->pending_ = true; return 0;
        case WM_CAPTURECHANGED: self->endGesture(); self->gripping_ = false; return 0;
        case WM_MOUSEWHEEL: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}; ScreenToClient(h, &p);
            self->onWheel(p.x, p.y, GET_WHEEL_DELTA_WPARAM(wp), GET_KEYSTATE_WPARAM(wp));
            return 0;
        }
        case WM_KEYDOWN: {
            const int16 code = vkToVst(wp);
            int16 mods = 0;
            if (GetKeyState(VK_SHIFT) & 0x8000) mods |= kShiftKey;
            if (code && self->handleKey(code, 0, mods)) return 0;
            break;
        }
        case WM_GETDLGCODE: return DLGC_WANTALLKEYS;
        case kMsgLocate: return self->locate(wp);
        case kMsgStats: return reinterpret_cast<LRESULT>(&self->stats_);
        case kMsgCapSize: self->capToWorkArea(); return 0;
        default: break;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }

    IPtr<Controller> controller_;
    std::shared_ptr<LiveLink> liveLink_;
    HWND hwnd_ = nullptr;
    float hostScale_ = 1.0f;
    double logicalW_ = kW, k_ = 1.0, fontK_ = -1;
    bool haveAssets_ = false, inResize_ = false;
    Dib back_, panel_, top_, disp_, glassDib_;
    std::array<Dib, 5> band_;
    ScaledStrip knob_, io_, lever_, key_, toggle_;
    std::unique_ptr<G::Bitmap> glassScaled_;
    std::unique_ptr<G::Font> fLabel_, fValue_, fBtn_, fBig_, fAxis_, fLever_, fMenu_, fMenuB_, fSmall_, fValueS_, fValueIO_;
    bool fonts_ = false;
    bool staticDirty_ = true, topDirty_ = true, dispStaticDirty_ = true, curveDirty_ = true, pending_ = true;
    std::array<bool, 5> bandDirty_{true, true, true, true, true};
    SpectrumWorker worker_;
    FrameClock clock_;
    SpecFrame spec_, specTmp_;
    std::array<double, 4> meter_{};
    std::array<double, 5> modDb_{};
    std::vector<G::PointF> pts_, poly_;
    std::vector<G::Color> stopColors_; std::vector<G::REAL> stopPos_;
    std::vector<double> curveDb_;
    Target hover_, focus_; int hoverCode_ = -1; bool focusVisible_ = false;
    ParamID menuId_ = 0;
    HWND edit_ = nullptr; ParamID editId_ = 0; int editKind_ = 0; WNDPROC editOrig_ = nullptr; HFONT editFont_ = nullptr; HBRUSH editBrush_ = nullptr;
    double ovAnim_ = 1.0;
    bool gesture_ = false; ParamID gestureId_ = 0; int dragKind_ = 0, dragStart_ = 0, dragDetent_ = 0, dragBand_ = -1, dragCur_ = 0; double dragValue_ = 0;
    bool gripping_ = false; double gripStartW_ = 0; int gripX_ = 0, gripY_ = 0;
    int overlay_ = -1, copiedFlash_ = 0, polledBank_ = 0, polledRev_ = -1;
    bool browserOpen_ = false; int pbGroup_ = 0, pbFocus_ = 0, pbScroll_ = 0;
    std::vector<PresetEntry> factory_, user_; std::set<std::string> favorites_; std::wstring pbError_;
    std::string loadedUuid_; std::wstring loadedName_; std::array<double, mq5::kParamCount> loadedSound_{}; bool haveLoaded_ = false;
    std::array<double, mq5::kParamCount> curveFor_{}, polled_{};
    int curveRev_ = -1; double curveRate_ = 0;
    mq5::view::Traces traces_;
    mq5::ViewState polledView_ = controller_->local.view;
    FrameStats stats_;
    LARGE_INTEGER lastPaint_{}, lastTick_{};
};
} // namespace

IPlugView* createEditorView(Controller* controller) { return controller ? new Editor(controller) : nullptr; }
} // namespace mq5vst

#else
namespace mq5vst {
Steinberg::IPlugView* createEditorView(Controller*) { return nullptr; }
} // namespace mq5vst
#endif
