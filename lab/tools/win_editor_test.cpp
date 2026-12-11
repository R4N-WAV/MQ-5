// Windows host test for the MQ-5 editor and processor (runs natively or under Wine).
// Loads the built .vst3 DLL, instantiates processor + controller, opens the editor in a real
// window, captures screenshots (BMP), drives it with synthetic mouse input and checks that the
// edits reach the controller, the component handler and the audio output.
// Usage: mq5_win_editor_test <path-to-MQ-5.vst3 dll> <out-dir>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "pluginterfaces/vst/ivstmessage.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

static int gFail = 0;
#define CHECK(c, ...) do { if (c) { std::printf("PASS  " __VA_ARGS__); std::printf("\n"); } else { std::printf("FAIL  " __VA_ARGS__); std::printf("\n"); ++gFail; } } while (0)

struct Handler : IComponentHandler {
    int begins = 0, performs = 0, ends = 0; ParamID lastId = 0; ParamValue lastV = -1;
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (FUnknownPrivate::iidEqual(iid, IComponentHandler::iid) || FUnknownPrivate::iidEqual(iid, FUnknown::iid)) { *obj = this; return kResultOk; }
        *obj = nullptr; return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    tresult PLUGIN_API beginEdit(ParamID) override { ++begins; return kResultOk; }
    tresult PLUGIN_API performEdit(ParamID id, ParamValue v) override { ++performs; lastId = id; lastV = v; return kResultOk; }
    tresult PLUGIN_API endEdit(ParamID) override { ++ends; return kResultOk; }
    tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }
};

struct Frame : IPlugFrame {
    HWND top = nullptr; int resizes = 0;
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (FUnknownPrivate::iidEqual(iid, IPlugFrame::iid) || FUnknownPrivate::iidEqual(iid, FUnknown::iid)) { *obj = this; return kResultOk; }
        *obj = nullptr; return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    tresult PLUGIN_API resizeView(IPlugView* v, ViewRect* r) override {
        ++resizes;
        RECT wr{0, 0, r->getWidth(), r->getHeight()};
        AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
        SetWindowPos(top, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER);
        v->onSize(r);
        return kResultTrue;
    }
};

static void pump(int ms) {
    const DWORD end = GetTickCount() + DWORD(ms);
    while (GetTickCount() < end) {
        MSG m;
        while (GetTickCount() < end && PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        Sleep(5);
    }
}

static bool saveBmp(HWND w, const std::string& path) {
    RECT r; GetClientRect(w, &r);
    const int W = r.right, H = r.bottom;
    if (W <= 0 || H <= 0) return false;
    HDC wdc = GetDC(w), mem = CreateCompatibleDC(wdc);
    HBITMAP bmp = CreateCompatibleBitmap(wdc, W, H);
    HGDIOBJ ob = SelectObject(mem, bmp);
    SendMessageW(w, WM_PRINTCLIENT, WPARAM(mem), PRF_CLIENT);
    // The editor paints in WM_PAINT; render it via a forced paint into the window then copy.
    RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    BitBlt(mem, 0, 0, W, H, wdc, 0, 0, SRCCOPY);
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = H; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 24;
    const int stride = (W * 3 + 3) & ~3;
    std::vector<unsigned char> px(size_t(stride) * H);
    GetDIBits(mem, bmp, 0, H, px.data(), &bi, DIB_RGB_COLORS);
    SelectObject(mem, ob); DeleteObject(bmp); DeleteDC(mem); ReleaseDC(w, wdc);
    BITMAPFILEHEADER fh{}; fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof(BITMAPINFOHEADER);
    fh.bfSize = DWORD(fh.bfOffBits + px.size());
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fwrite(&fh, sizeof fh, 1, f); std::fwrite(&bi.bmiHeader, sizeof(BITMAPINFOHEADER), 1, f);
    std::fwrite(px.data(), 1, px.size(), f); std::fclose(f);
    // non-uniform content check: count distinct colours on a coarse grid
    int distinct = 0; unsigned last = 0xFFFFFFFF;
    for (size_t i = 0; i + 2 < px.size(); i += 97) { unsigned c = px[i] | (px[i + 1] << 8) | (px[i + 2] << 16); if (c != last) ++distinct; last = c; }
    return distinct > 50;
}

// Client pixels as 24-bit BGR rows (top-down).
static std::vector<unsigned char> grab(HWND w, int& W, int& H) {
    RECT r; GetClientRect(w, &r); W = r.right; H = r.bottom;
    RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    HDC wdc = GetDC(w), mem = CreateCompatibleDC(wdc);
    HBITMAP bmp = CreateCompatibleBitmap(wdc, W, H); HGDIOBJ ob = SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, W, H, wdc, 0, 0, SRCCOPY);
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 24;
    std::vector<unsigned char> px(size_t((W * 3 + 3) & ~3) * H);
    GetDIBits(mem, bmp, 0, H, px.data(), &bi, DIB_RGB_COLORS);
    SelectObject(mem, ob); DeleteObject(bmp); DeleteDC(mem); ReleaseDC(w, wdc);
    return px;
}
static double regionMean(HWND w, int x0, int y0, int x1, int y1) {
    int W, H; auto px = grab(w, W, H); const int st = (W * 3 + 3) & ~3; double s = 0; long n = 0;
    for (int y = y0; y < y1 && y < H; ++y) for (int x = x0; x < x1 && x < W; ++x) { const unsigned char* p = &px[size_t(y) * st + x * 3]; s += (p[0] + p[1] + p[2]) / 3.0; ++n; }
    return n ? s / n : 0;
}
static int countPump(HWND w, int x0, int y0, int x1, int y1) {   // orange pixels (PUMP colour)
    int W, H; auto px = grab(w, W, H); const int st = (W * 3 + 3) & ~3; int n = 0;
    for (int y = y0; y < y1 && y < H; ++y) for (int x = x0; x < x1 && x < W; ++x) {
        const unsigned char* p = &px[size_t(y) * st + x * 3];
        if (p[2] > 110 && p[2] > p[1] + 40 && p[1] > p[0] + 25) ++n;
    }
    return n;
}

static HWND childOf(HWND top) { return GetWindow(top, GW_CHILD); }
static void click(HWND w, int x, int y, double s) {
    const LPARAM lp = MAKELPARAM(int(x * s), int(y * s));
    SendMessageW(w, WM_LBUTTONDOWN, MK_LBUTTON, lp);
    SendMessageW(w, WM_LBUTTONUP, 0, lp);
}
static void drag(HWND w, int x, int y, int dy, double s) {
    SendMessageW(w, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(int(x * s), int(y * s)));
    for (int k = 1; k <= 10; ++k) SendMessageW(w, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(int(x * s), int((y + dy * k / 10) * s)));
    SendMessageW(w, WM_LBUTTONUP, 0, MAKELPARAM(int(x * s), int((y + dy) * s)));
}

// Render a 1 kHz sine through the processor with the given parameter set; returns output RMS (dB).
static double renderRms(IAudioProcessor* proc, const std::vector<std::pair<ParamID, double>>& params) {
    const int N = 512, blocks = 200;
    std::vector<float> l(N), r(N), ol(N), orr(N);
    float* in[2] = {l.data(), r.data()}; float* out[2] = {ol.data(), orr.data()};
    AudioBusBuffers ib{}, ob{}; ib.numChannels = 2; ib.channelBuffers32 = in; ob.numChannels = 2; ob.channelBuffers32 = out;
    ProcessContext ctx{}; ctx.sampleRate = 48000; ctx.tempo = 120; ctx.state = ProcessContext::kTempoValid | ProcessContext::kPlaying | ProcessContext::kProjectTimeMusicValid;
    double acc = 0; long cnt = 0; long t = 0;
    for (int b = 0; b < blocks; ++b) {
        for (int i = 0; i < N; ++i, ++t) l[i] = r[i] = float(0.25 * std::sin(2 * 3.14159265358979 * 1000.0 * t / 48000.0));
        ParameterChanges pc;
        if (b == 0) for (auto& p : params) { int32 qi; if (auto* q = pc.addParameterData(p.first, qi)) { int32 pi; q->addPoint(0, p.second, pi); } }
        ProcessData d{}; d.processMode = kRealtime; d.symbolicSampleSize = kSample32; d.numSamples = N;
        d.numInputs = 1; d.numOutputs = 1; d.inputs = &ib; d.outputs = &ob; d.inputParameterChanges = &pc; d.processContext = &ctx;
        proc->process(d);
        ctx.projectTimeMusic += N / 48000.0 * 2.0;
        if (b >= blocks / 2) for (int i = 0; i < N; ++i) { acc += double(ol[i]) * ol[i]; ++cnt; }
    }
    return 10.0 * std::log10(acc / cnt + 1e-30);
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // progress is visible even if the run is stopped
    if (argc < 3) { std::printf("usage: %s <MQ-5.vst3 dll> <out-dir>\n", argv[0]); return 2; }
    const std::string out = argv[2];
    HMODULE mod = LoadLibraryA(argv[1]);
    CHECK(mod != nullptr, "LoadLibrary %s", argv[1]);
    if (!mod) return 1;
    using InitFn = bool (*)(); using GetFactory = IPluginFactory* (PLUGIN_API*)();
    if (auto init = reinterpret_cast<InitFn>(GetProcAddress(mod, "InitDll"))) init();
    auto getFactory = reinterpret_cast<GetFactory>(GetProcAddress(mod, "GetPluginFactory"));
    CHECK(getFactory != nullptr, "GetPluginFactory exported");
    IPluginFactory* factory = getFactory();
    PClassInfo ci0{}, ci1{};
    factory->getClassInfo(0, &ci0); factory->getClassInfo(1, &ci1);
    IComponent* comp = nullptr; IEditController* ctrl = nullptr;
    factory->createInstance(ci0.cid, IComponent::iid, reinterpret_cast<void**>(&comp));
    factory->createInstance(ci1.cid, IEditController::iid, reinterpret_cast<void**>(&ctrl));
    CHECK(comp && ctrl, "processor and controller instantiated (%s / %s)", ci0.name, ci1.name);
    if (!comp || !ctrl) return 1;
    // Like a DAW: a host context (for IMessage) and the processor/controller connection for the live view data.
    static HostApplication host;
    comp->initialize(static_cast<IHostApplication*>(&host)); ctrl->initialize(static_cast<IHostApplication*>(&host));
    IConnectionPoint* cpComp = nullptr; IConnectionPoint* cpCtrl = nullptr;
    comp->queryInterface(IConnectionPoint::iid, reinterpret_cast<void**>(&cpComp));
    ctrl->queryInterface(IConnectionPoint::iid, reinterpret_cast<void**>(&cpCtrl));
    CHECK(cpComp && cpCtrl && cpComp->connect(cpCtrl) == kResultTrue && cpCtrl->connect(cpComp) == kResultTrue, "processor and controller connected");
    Handler handler; ctrl->setComponentHandler(&handler);
    { MemoryStream ms; comp->getState(&ms); ms.seek(0, IBStream::kIBSeekSet, nullptr); CHECK(ctrl->setComponentState(&ms) == kResultOk, "controller accepts component state"); }

    // ---- audio: neutral vs +12 dB EQ on band 3 (400 Hz bell would barely touch 1 kHz; use band 4 at 1 kHz)
    IAudioProcessor* proc = nullptr; comp->queryInterface(IAudioProcessor::iid, reinterpret_cast<void**>(&proc));
    SpeakerArrangement st = SpeakerArr::kStereo; proc->setBusArrangements(&st, 1, &st, 1);
    ProcessSetup setup{kRealtime, kSample32, 512, 48000.0}; CHECK(proc->setupProcessing(setup) == kResultOk, "setupProcessing 48k/512");
    comp->activateBus(kAudio, kInput, 0, true); comp->activateBus(kAudio, kOutput, 0, true);
    comp->setActive(true); proc->setProcessing(true);
    const double inDb = 10.0 * std::log10(0.25 * 0.25 / 2);
    const double neutral = renderRms(proc, {});
    std::printf("INFO  input %.2f dB, neutral output %.2f dB, latency %u\n", inDb, neutral, proc->getLatencySamples());
    CHECK(std::fabs(neutral - inDb) < 0.5, "neutral passes audio (%.2f dB vs %.2f dB)", neutral, inDb);
    const ParamID b4 = 1400;
    const double boosted = renderRms(proc, {{b4 + 2, ctrl->plainParamToNormalized(b4 + 2, 1000.0)}, {b4 + 10, ctrl->plainParamToNormalized(b4 + 10, 12.0)}});
    CHECK(boosted - neutral > 6.0, "EQ +12 dB @1 kHz audibly changes output (%+.2f dB)", boosted - neutral);
    proc->setProcessing(false); comp->setActive(false);

    // ---- editor (0.3.0 layout). Control positions come from the editor's own test hook (WM_APP+7), so the test
    // follows the real geometry at any size: code = kind << 12 | band << 4 | index.
    IPlugView* view = ctrl->createView(ViewType::kEditor);
    CHECK(view != nullptr, "createView(editor) returns a view");
    if (!view) return 1;
    CHECK(view->isPlatformTypeSupported(kPlatformTypeHWND) == kResultTrue, "HWND platform supported");
    ViewRect vr; view->getSize(&vr);
    std::printf("INFO  requested editor size %d x %d\n", vr.getWidth(), vr.getHeight());
    CHECK(vr.getWidth() == 1260 && vr.getHeight() == 770, "fresh instance asks for 1260 x 770 (beta.2's largest Scale width, landscape)");
    CHECK(view->canResize() == kResultTrue, "editor is resizable");
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"MQ5TestHost";
    RegisterClassW(&wc);
    RECT wr{0, 0, vr.getWidth(), vr.getHeight()}; AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    HWND top = CreateWindowW(L"MQ5TestHost", L"MQ-5 test host", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, wr.right - wr.left, wr.bottom - wr.top, nullptr, nullptr, wc.hInstance, nullptr);
    Frame frame; frame.top = top; view->setFrame(&frame);
    CHECK(view->attached(top, kPlatformTypeHWND) == kResultOk, "attached to host window");
    HWND ed = childOf(top);
    CHECK(ed != nullptr, "editor child window exists");
    pump(400);
    RECT cc; GetClientRect(ed, &cc);
    { MONITORINFO mi{sizeof mi}; GetMonitorInfoW(MonitorFromWindow(top, MONITOR_DEFAULTTONEAREST), &mi);
      std::printf("INFO  work area %ld x %ld, editor client %ld x %ld\n", mi.rcWork.right - mi.rcWork.left, mi.rcWork.bottom - mi.rcWork.top, cc.right, cc.bottom);
      CHECK(std::labs(cc.bottom - std::lround(cc.right * 770.0 / 1260.0)) <= 1 && cc.right >= 1000, "landscape aspect kept (%ld x %ld), first launch fits the screen", cc.right, cc.bottom); }
    CHECK(saveBmp(ed, out + "/editor_default.bmp"), "editor renders (editor_default.bmp)");

    auto loc = [&](int code, int& x, int& y) {
        const LRESULT r = SendMessageW(ed, WM_APP + 7, WPARAM(code), 0);
        if (r == -1) { x = y = -1; return false; }
        x = int(r & 0xFFFF); y = int((r >> 16) & 0xFFFF); return true;
    };
    auto clickAt = [&](int code, WPARAM keys = 0) {
        int x, y; if (!loc(code, x, y)) return false;
        SendMessageW(ed, WM_LBUTTONDOWN, MK_LBUTTON | keys, MAKELPARAM(x, y)); SendMessageW(ed, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
        pump(40); return true;
    };
    auto dragPx = [&](int code, int dy, WPARAM keys = 0) {
        int x, y; if (!loc(code, x, y)) return false;
        SendMessageW(ed, WM_LBUTTONDOWN, MK_LBUTTON | keys, MAKELPARAM(x, y));
        for (int s = 1; s <= 10; ++s) SendMessageW(ed, WM_MOUSEMOVE, MK_LBUTTON | keys, MAKELPARAM(x, y + dy * s / 10));
        SendMessageW(ed, WM_LBUTTONUP, 0, MAKELPARAM(x, y + dy));
        pump(40); return true;
    };
    auto dial = [](int b, int i) { return (1 << 12) | (b << 4) | i; };
    auto leverLabel = [](int b, int m) { return (2 << 12) | (b << 4) | m; };
    auto lever = [](int b) { return (2 << 12) | (b << 4) | 15; };
    auto key = [](int b) { return (3 << 12) | (b << 4); };
    auto topBtn = [](int i) { return (4 << 12) | i; };   // 0 Auto Gain, 1 Bypass, 2 A/B, 3 Copy, 4 Range, 5 Spectrum
    const double kScale = double(cc.right) / 1260.0;    // physical px per design unit
    const ParamID b2 = 1200;
    auto modeOf = [&](ParamID base) { return int(std::lround(ctrl->getParamNormalized(base) * 3)); };

    // mode lever: labelled stop selects; plain click on the body changes nothing; drag moves by detents, no wrap
    handler.begins = handler.performs = handler.ends = 0;
    CHECK(clickAt(leverLabel(1, 1)) && modeOf(b2) == 1, "click the PUMP stop on band 2's lever selects PUMP");
    CHECK(handler.begins == 1 && handler.performs == 1 && handler.ends == 1 && handler.lastId == b2, "host gets begin/perform/end for mode");
    clickAt(lever(1));
    CHECK(modeOf(b2) == 1, "a plain click on the lever body does not cycle the mode");
    dragPx(lever(1), -int(2 * 18 * kScale + 6));
    CHECK(modeOf(b2) == 3, "dragging up two detents moves PUMP -> CLIP (%d)", modeOf(b2));
    dragPx(lever(1), -int(4 * 18 * kScale));
    CHECK(modeOf(b2) == 3, "no wrap past the last stop");
    handler.begins = handler.ends = 0;
    dragPx(lever(1), int(5 * 18 * kScale));
    CHECK(modeOf(b2) == 0 && handler.begins == 1 && handler.ends == 1, "dragging down clamps at EQ, one gesture");
    clickAt(leverLabel(1, 1));
    // the amount dial follows the mode
    dragPx(dial(1, 0), 50);
    CHECK(ctrl->getParamNormalized(b2 + 11) < 0.45, "band 2 amount dial drives Pump Depth in PUMP mode (%.3f)", ctrl->getParamNormalized(b2 + 11));
    // band 4 EQ gain: one gesture; 600 design units of travel for a full sweep; Shift 5x finer
    const double g0 = ctrl->getParamNormalized(b4 + 10);
    handler.begins = handler.performs = handler.ends = 0;
    dragPx(dial(3, 0), -45);
    const double g1 = ctrl->getParamNormalized(b4 + 10);
    CHECK(g1 > g0 + 0.03, "drag raises band 4 EQ gain (%.3f -> %.3f)", g0, g1);
    CHECK(handler.begins == 1 && handler.ends == 1 && handler.performs >= 5, "drag is one gesture (%d/%d/%d)", handler.begins, handler.performs, handler.ends);
    CHECK(std::fabs((g1 - g0) - 45.0 / (600.0 * kScale)) < 0.004, "sensitivity: 45 px move %.4f of the range (expect %.4f)", g1 - g0, 45.0 / (600.0 * kScale));
    { const double s0 = ctrl->getParamNormalized(b4 + 10); dragPx(dial(3, 0), -45, MK_SHIFT);
      CHECK(std::fabs((ctrl->getParamNormalized(b4 + 10) - s0) - 9.0 / (600.0 * kScale)) < 0.002, "Shift fine drag (%.4f)", ctrl->getParamNormalized(b4 + 10) - s0); }
    { int x, y; loc(dial(3, 0), x, y); const LPARAM lp = MAKELPARAM(x, y);
      SendMessageW(ed, WM_LBUTTONDOWN, MK_LBUTTON, lp); SendMessageW(ed, WM_LBUTTONUP, 0, lp);
      SendMessageW(ed, WM_LBUTTONDBLCLK, MK_LBUTTON, lp); SendMessageW(ed, WM_LBUTTONUP, 0, lp); pump(30);
      CHECK(std::fabs(ctrl->getParamNormalized(b4 + 10) - 0.5) < 1e-12, "double-click resets band 4 gain to 0 dB"); }
    auto typeInto = [&](int code, const wchar_t* text, WPARAM k) {
        int x, y; if (!loc(code, x, y)) return false;
        SendMessageW(ed, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(x, y)); pump(30);
        HWND e = FindWindowExW(ed, nullptr, L"Edit", nullptr);
        if (!e) return false;
        SetWindowTextW(e, text); SendMessageW(e, WM_KEYDOWN, k, 0); pump(30);
        return FindWindowExW(ed, nullptr, L"Edit", nullptr) == nullptr;
    };
    CHECK(typeInto(dial(3, 0), L"+6", VK_RETURN), "right-click opens a value field; Enter closes it");
    CHECK(std::fabs(ctrl->normalizedParamToPlain(b4 + 10, ctrl->getParamNormalized(b4 + 10)) - 6.0) < 1e-6, "typed +6 sets band 4 gain");
    CHECK(typeInto(dial(3, 1), L"2.5k", VK_RETURN) && std::fabs(ctrl->normalizedParamToPlain(b4 + 2, ctrl->getParamNormalized(b4 + 2)) - 2500.0) < 0.01, "typed 2.5k sets band 4 frequency");
    { const double before = ctrl->getParamNormalized(b4 + 2);
      CHECK(typeInto(dial(3, 1), L"abc", VK_RETURN) && ctrl->getParamNormalized(b4 + 2) == before, "invalid text is refused, value unchanged");
      CHECK(typeInto(dial(3, 1), L"100", VK_ESCAPE) && ctrl->getParamNormalized(b4 + 2) == before, "Esc cancels typed entry"); }
    CHECK(typeInto(dial(3, 2), L"5", VK_RETURN) && std::fabs(ctrl->normalizedParamToPlain(b4 + 3, ctrl->getParamNormalized(b4 + 3)) - 5.0) < 1e-6, "typed Q 5 on band 4");
    clickAt((10 << 12) | 15);
    CHECK(ctrl->getParamNormalized(1100 + 1) >= 0.5, "band 1 shape pill switches to the high-pass");
    clickAt((10 << 12) | 15);
    clickAt(topBtn(1));
    CHECK(ctrl->getParamNormalized(4) >= 0.5, "BYPASS button on");
    clickAt(topBtn(1));
    CHECK(ctrl->getParamNormalized(4) < 0.5, "BYPASS button off");
    // settings key -> square panel anchored above the key (band 2 is in PUMP)
    CHECK(clickAt(key(1)), "settings key found");
    pump(200);
    CHECK(saveBmp(ed, out + "/editor_overlay.bmp"), "settings panel renders (editor_overlay.bmp)");
    { const double a0 = ctrl->getParamNormalized(b2 + 22);
      dragPx((7 << 12) | 22, -45);
      CHECK(ctrl->getParamNormalized(b2 + 22) > a0 + 0.03, "panel Attack knob drag (%.3f -> %.3f)", a0, ctrl->getParamNormalized(b2 + 22)); }
    clickAt((7 << 12) | 20);
    CHECK(saveBmp(ed, out + "/editor_menu.bmp"), "Rate menu renders (editor_menu.bmp)");
    CHECK(clickAt((7 << 12) | (0xF0 + 3)) && std::lround(ctrl->getParamNormalized(b2 + 20) * 6) == 3, "Rate menu sets 1/8");
    clickAt((7 << 12) | 6);
    CHECK(ctrl->getParamNormalized(b2 + 6) >= 0.5, "panel power bypasses band 2");
    clickAt((7 << 12) | 6);
    CHECK(ctrl->getParamNormalized(b2 + 6) < 0.5, "panel power re-enables band 2");
    SendMessageW(ed, WM_KEYDOWN, VK_ESCAPE, 0); pump(50);
    { int x, y; CHECK(!loc(8 << 12, x, y), "Esc closes the settings panel"); }
    clickAt(key(1)); pump(100);
    clickAt(8 << 12);
    { int x, y; CHECK(!loc(8 << 12, x, y), "close button closes the settings panel"); }
    // A/B: one toggle; B keeps its own sound, A keeps its edits; Copy is explicit
    const double aGain = ctrl->getParamNormalized(b4 + 10);
    clickAt(topBtn(2));
    CHECK(std::fabs(ctrl->getParamNormalized(b4 + 10) - 0.5) < 1e-9, "toggle to B recalls B's own sound (band 4 gain %.3f)", ctrl->getParamNormalized(b4 + 10));
    clickAt(topBtn(2));
    CHECK(std::fabs(ctrl->getParamNormalized(b4 + 10) - aGain) < 1e-12, "toggle back to A restores the edited sound");
    clickAt(topBtn(3)); clickAt(topBtn(2));
    CHECK(std::fabs(ctrl->getParamNormalized(b4 + 10) - aGain) < 1e-12, "Copy then toggle: B holds A's sound");
    clickAt(topBtn(2));
    // preset browser: Factory -> Init through the normal loader; Esc closes without loading
    clickAt((5 << 12) | 0); pump(100);
    CHECK(saveBmp(ed, out + "/editor_browser.bmp"), "preset browser renders (editor_browser.bmp)");
    clickAt((11 << 12) | 0);
    clickAt((11 << 12) | 4);   // first row: Init
    CHECK(std::fabs(ctrl->getParamNormalized(b4 + 10) - 0.5) < 1e-12 && modeOf(b2) == 0, "Init loads a neutral sound into the active bank");
    SendMessageW(ed, WM_KEYDOWN, VK_DOWN, 0); SendMessageW(ed, WM_KEYDOWN, VK_RETURN, 0); pump(40);
    CHECK(std::fabs(ctrl->normalizedParamToPlain(1500 + 10, ctrl->getParamNormalized(1500 + 10)) - 1.5) < 1e-6, "keyboard Down + Enter loads the next factory preset");
    SendMessageW(ed, WM_KEYDOWN, VK_ESCAPE, 0); pump(40);
    { int x, y; CHECK(!loc((11 << 12) | 0, x, y), "Esc closes the preset browser"); }
    clickAt((5 << 12) | 2);
    CHECK(modeOf(1300) == 2, "preset > steps to the next factory preset (Low-Mid Optical)");
    clickAt((5 << 12) | 0); clickAt((11 << 12) | 0); clickAt((11 << 12) | 4); SendMessageW(ed, WM_KEYDOWN, VK_ESCAPE, 0); pump(40);
    // keyboard: click Input (focus), Up raises it; Tab moves focus to Output, Up raises Output
    { const double i0 = ctrl->getParamNormalized(1), o0 = ctrl->getParamNormalized(2);
      clickAt((9 << 12) | 0);
      SendMessageW(ed, WM_KEYDOWN, VK_UP, 0); pump(30);
      CHECK(ctrl->getParamNormalized(1) > i0, "focused Input: Up raises it (%.4f -> %.4f)", i0, ctrl->getParamNormalized(1));
      SendMessageW(ed, WM_KEYDOWN, VK_TAB, 0); SendMessageW(ed, WM_KEYDOWN, VK_UP, 0); pump(30);
      CHECK(ctrl->getParamNormalized(2) > o0, "Tab moves focus to Output, Up raises it (%.4f -> %.4f)", o0, ctrl->getParamNormalized(2));
      SendMessageW(ed, WM_KEYDOWN, VK_DOWN, 0); SendMessageW(ed, WM_KEYDOWN, VK_TAB, 0);
      SendMessageW(ed, WM_KEYDOWN, VK_TAB, VK_SHIFT); pump(20);
      clickAt((9 << 12) | 0); SendMessageW(ed, WM_KEYDOWN, VK_DOWN, 0); pump(20); }
    // high-Q registration case: band 4 bell at Q 5 with PUMP, band 3 COMP overlapping
    ctrl->setParamNormalized(1400 + 0, 1.0 / 3.0); ctrl->setParamNormalized(1400 + 3, 1.0);
    ctrl->setParamNormalized(1400 + 11, ctrl->plainParamToNormalized(1400 + 11, -9.0));
    ctrl->setParamNormalized(1400 + 2, ctrl->plainParamToNormalized(1400 + 2, 6000.0));
    ctrl->setParamNormalized(1300 + 0, 2.0 / 3.0); ctrl->setParamNormalized(1300 + 12, ctrl->plainParamToNormalized(1300 + 12, -40.0));
    ctrl->setParamNormalized(1200 + 10, ctrl->plainParamToNormalized(1200 + 10, -18.0));
    pump(200);
    CHECK(saveBmp(ed, out + "/editor_modes.bmp"), "creative colours on the response (editor_modes.bmp)");
    // longest values in every readout: nothing may overflow its window
    {
        struct StatsHead { int count; double a[4096]; double b[4096]; int lr, fr, df; int ticks; double c[4096]; int clockMode; int clippedText; wchar_t what[4][64]; };
        const StatsHead* sh = reinterpret_cast<const StatsHead*>(SendMessageW(ed, WM_APP + 8, 0, 0));
        auto P = [&](ParamID id, double plain) { ctrl->setParamNormalized(id, ctrl->plainParamToNormalized(id, plain)); };
        const int before = sh->clippedText;   // read before any longest value is painted
        P(1, -24.0); P(2, 24.0);
        P(1100 + 0, 2); P(1100 + 12, -100.0);    // COMP 100 %
        P(1200 + 0, 3); P(1200 + 13, 100.0);     // DECLIP 100 %
        P(1300 + 0, 0); P(1300 + 10, -18.0); P(1300 + 3, 0.2);
        P(1400 + 0, 1); P(1400 + 11, 18.0); P(1400 + 3, 5.0);
        P(1500 + 0, 3); P(1500 + 13, -100.0); P(1500 + 2, 24000.0); P(1100 + 2, 10.0);
        for (int i = 0; i < 3; ++i) clickAt(topBtn(4));   // range +-6 -> +-24 dB
        pump(300);
        RedrawWindow(ed, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW); pump(100);
        CHECK(saveBmp(ed, out + "/editor_extremes.bmp"), "longest values render (editor_extremes.bmp)");
        CHECK(sh->clippedText == before, "no readout or legend overflows its window at the longest values (%d overflow(s))", sh->clippedText - before);
        for (int i = 0; i < std::min(4, sh->clippedText - before); ++i) {
            char nb[160] = {}; WideCharToMultiByte(CP_UTF8, 0, sh->what[(sh->clippedText - 1 - i) % 4], -1, nb, 159, nullptr, nullptr);
            std::printf("INFO  overflow: %s\n", nb);
        }
        clickAt(topBtn(4)); clickAt(topBtn(4));   // back to +-6 dB
        P(1, 0.0); P(2, 0.0);
    }
    // SPECTRUM off: compact view through IPlugFrame, same width
    const int r0 = frame.resizes;
    const LONG wBefore = cc.right;
    clickAt(topBtn(5)); pump(150);
    GetClientRect(ed, &cc);
    CHECK(cc.right == wBefore && std::labs(cc.bottom - std::lround(wBefore * 402.0 / 1260.0)) <= 1 && frame.resizes == r0 + 1, "SPECTRUM off: compact %ld x %ld, one host resize (%d)", cc.right, cc.bottom, frame.resizes - r0);
    CHECK(saveBmp(ed, out + "/editor_compact.bmp"), "compact view renders");
    clickAt(topBtn(5)); pump(150);
    GetClientRect(ed, &cc);
    CHECK(std::labs(cc.bottom - std::lround(cc.right * 770.0 / 1260.0)) <= 1, "SPECTRUM on again");
    // corner grip: one-pixel-fine proposals, aspect kept
    { int x, y; loc(6 << 12, x, y);
      const LONG w0 = cc.right;
      SendMessageW(ed, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
      for (int s = 1; s <= 8; ++s) SendMessageW(ed, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x + 5 * s, y + 3 * s));
      SendMessageW(ed, WM_LBUTTONUP, 0, MAKELPARAM(x + 40, y + 24)); pump(100);
      GetClientRect(ed, &cc);
      std::printf("INFO  grip drag: %ld -> %ld x %ld\n", w0, cc.right, cc.bottom);
      CHECK(std::labs(cc.right - (w0 + 40)) <= 2, "corner grip resizes by the dragged amount (+40 px)");
      CHECK(std::labs(cc.bottom - std::lround(cc.right * 770.0 / 1260.0)) <= 1, "aspect kept while resizing"); }
    // content scale 1.5: same logical size, physical x1.5
    IPlugViewContentScaleSupport* scale = nullptr;
    view->queryInterface(IPlugViewContentScaleSupport::iid, reinterpret_cast<void**>(&scale));
    CHECK(scale != nullptr, "IPlugViewContentScaleSupport available");
    if (scale) {
        const LONG w1 = cc.right;
        scale->setContentScaleFactor(1.5f); pump(200);
        RECT cr; GetClientRect(ed, &cr);
        CHECK(std::labs(cr.right - std::lround(w1 * 1.5)) <= 2, "1.5x content scale: %ld -> %ld px", w1, cr.right);
        { const double s0 = ctrl->getParamNormalized(b4 + 3); dragPx(dial(3, 2), 40);
          CHECK(ctrl->getParamNormalized(b4 + 3) < s0, "hit testing tracks the scale"); }
        CHECK(saveBmp(ed, out + "/editor_scale150.bmp"), "scaled editor renders (editor_scale150.bmp)");
        scale->setContentScaleFactor(1.0f); pump(150);
        scale->release();
    }
    // ---- live: audio on its own thread while this thread drags a knob continuously (S4 frame pacing)
    {
        const double displayBefore = regionMean(ed, int(60 * kScale), int(90 * kScale), int(1200 * kScale), int(410 * kScale));
        const std::vector<std::pair<ParamID, double>> live = {
            {b2 + 0, 1.0 / 3.0}, {b2 + 2, ctrl->plainParamToNormalized(b2 + 2, 120.0)}, {b2 + 11, ctrl->plainParamToNormalized(b2 + 11, -9.0)}};
        for (auto& p : live) ctrl->setParamNormalized(p.first, p.second);
        comp->setActive(true); proc->setProcessing(true);
        struct Audio { IAudioProcessor* proc; const std::vector<std::pair<ParamID, double>>* params; volatile LONG stop; };
        Audio au{proc, &live, 0};
        auto audioThread = [](LPVOID arg) -> DWORD {
            Audio& A = *static_cast<Audio*>(arg);
            const int N = 512;
            std::vector<float> l(N), r(N), ol(N), orr(N);
            float* in[2] = {l.data(), r.data()}; float* outp[2] = {ol.data(), orr.data()};
            AudioBusBuffers ib{}, ob{}; ib.numChannels = 2; ib.channelBuffers32 = in; ob.numChannels = 2; ob.channelBuffers32 = outp;
            ProcessContext ctx{}; ctx.sampleRate = 48000; ctx.tempo = 120;
            ctx.state = ProcessContext::kTempoValid | ProcessContext::kPlaying | ProcessContext::kProjectTimeMusicValid;
            unsigned seed = 12345; double lp1 = 0, lp2 = 0; long t = 0;
            const DWORD start = GetTickCount();
            for (int blk = 0; !A.stop; ++blk) {
                for (int i = 0; i < N; ++i, ++t) {
                    seed = seed * 1664525u + 1013904223u;
                    const double wn = (double(seed >> 8) / double(1u << 24)) * 2.0 - 1.0;
                    lp1 += 0.05 * (wn - lp1); lp2 += 0.4 * (wn - lp2);
                    const double x = 0.5 * lp1 + 0.12 * lp2 + 0.25 * std::sin(2 * 3.14159265358979 * 55.0 * t / 48000.0) +
                                     0.05 * std::sin(2 * 3.14159265358979 * 2000.0 * t / 48000.0);
                    l[i] = r[i] = float(x);
                }
                ParameterChanges pc;
                if (blk == 0) for (auto& p : *A.params) { int32 qi; if (auto* q = pc.addParameterData(p.first, qi)) { int32 pi; q->addPoint(0, p.second, pi); } }
                ProcessData d{}; d.processMode = kRealtime; d.symbolicSampleSize = kSample32; d.numSamples = N;
                d.numInputs = 1; d.numOutputs = 1; d.inputs = &ib; d.outputs = &ob; d.inputParameterChanges = &pc; d.processContext = &ctx;
                A.proc->process(d);
                ctx.projectTimeMusic += N / 48000.0 * 2.0;
                const DWORD due = start + DWORD((blk + 1) * 1000.0 * N / 48000.0), now = GetTickCount();
                if (due > now) Sleep(due - now);
            }
            return 0;
        };
        HANDLE th = CreateThread(nullptr, 0, audioThread, &au, 0, nullptr);
        pump(1200);
        const double displayAfter = regionMean(ed, int(60 * kScale), int(90 * kScale), int(1200 * kScale), int(410 * kScale));
        CHECK(displayAfter > displayBefore + 0.5, "spectrum shows on the display while audio plays (mean %.2f -> %.2f)", displayBefore, displayAfter);
        // idle (audio playing, no input) vs continuous drag of band 4 frequency, both ~2.5 s
        struct Stats { int count; double intervalMs[4096]; double paintMs[4096]; int layerRedraws, fullRedraws, displayFrames; int ticks; double tickMs[4096]; int clockMode; int clippedText; };
        const Stats* st = reinterpret_cast<const Stats*>(SendMessageW(ed, WM_APP + 8, 0, 0));
        auto summarize = [&](int from, int to, const char* what) {
            std::vector<double> iv, pm;
            for (int i = from + 1; i < to; ++i) { iv.push_back(st->intervalMs[i % 4096]); pm.push_back(st->paintMs[i % 4096]); }
            if (iv.size() < 5) { std::printf("INFO  %s: %zu frames\n", what, iv.size()); return 1e9; }
            std::sort(iv.begin(), iv.end()); std::sort(pm.begin(), pm.end());
            auto q = [](const std::vector<double>& v, double p) { return v[std::min(v.size() - 1, size_t(p * (v.size() - 1)))]; };
            std::printf("INFO  %s: %zu frames, interval p50 %.1f p95 %.1f p99 %.1f max %.1f ms; paint p50 %.2f p95 %.2f max %.2f ms\n",
                        what, iv.size(), q(iv, .5), q(iv, .95), q(iv, .99), iv.back(), q(pm, .5), q(pm, .95), pm.back());
            return q(iv, .95);
        };
        auto tickSummary = [&](int from, int to, const char* what) {
            std::vector<double> iv;
            for (int i = from + 1; i < to; ++i) iv.push_back(st->tickMs[i % 4096]);
            if (iv.size() < 5) return;
            std::sort(iv.begin(), iv.end());
            auto q = [&](double p) { return iv[std::min(iv.size() - 1, size_t(p * (iv.size() - 1)))]; };
            std::printf("INFO  %s: frame clock (%s) tick p50 %.1f p95 %.1f p99 %.1f max %.1f ms\n", what, st->clockMode == 1 ? "DwmFlush" : "timer", q(.5), q(.95), q(.99), iv.back());
        };
        int c0 = st->count, k0 = st->ticks; pump(2500); int c1 = st->count, k1 = st->ticks;
        const double idle95 = summarize(c0, c1, "idle with live spectrum");
        tickSummary(k0, k1, "idle");
        int x, y; loc(dial(3, 1), x, y);
        SendMessageW(ed, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        const DWORD t0 = GetTickCount(); int k = 0;
        c0 = st->count; k0 = st->ticks;
        while (GetTickCount() - t0 < 2500) {   // mouse moves at ~1 kHz, like a gaming mouse
            ++k; const int dy = int(80 * std::sin(k * 0.01));
            PostMessageW(ed, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x, y + dy));
            MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
            Sleep(1);
        }
        SendMessageW(ed, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
        c1 = st->count;
        const double drag95 = summarize(c0, c1, "continuous frequency drag with live spectrum");
        tickSummary(k0, st->ticks, "drag");
        std::printf("INFO  layer redraws %d, full panel redraws %d, display frames %d\n", st->layerRedraws, st->fullRedraws, st->displayFrames);
        CHECK(drag95 < 50.0 && idle95 < 50.0, "frame interval p95 below 50 ms on this machine while idle and while dragging");
        CHECK(saveBmp(ed, out + "/editor_live.bmp"), "live display renders (editor_live.bmp)");
        InterlockedExchange(&au.stop, 1); WaitForSingleObject(th, 5000); CloseHandle(th);
        proc->setProcessing(false); comp->setActive(false);
    }
    // Close/reopen cycle twice (window class lifetime)
    for (int k = 0; k < 2; ++k) {
        view->removed(); view->release();
        view = ctrl->createView(ViewType::kEditor);
        view->setFrame(&frame);
        CHECK(view && view->attached(top, kPlatformTypeHWND) == kResultOk, "reopen editor #%d", k + 1);
        pump(80);
    }
    view->removed(); view->release();
    DestroyWindow(top);
    if (proc) proc->release();
    if (cpComp && cpCtrl) { cpComp->disconnect(cpCtrl); cpCtrl->disconnect(cpComp); }
    if (cpComp) cpComp->release();
    if (cpCtrl) cpCtrl->release();
    ctrl->terminate(); comp->terminate(); ctrl->release(); comp->release();
    factory->release();
    if (auto exitDll = reinterpret_cast<InitFn>(GetProcAddress(mod, "ExitDll"))) exitDll();
    FreeLibrary(mod);
    std::printf("%s  %d failure(s)\n", gFail ? "FAILED" : "ALL PASSED", gFail);
    return gFail ? 1 : 0;
}
