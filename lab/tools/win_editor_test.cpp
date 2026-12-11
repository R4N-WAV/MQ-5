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

    // ---- editor
    IPlugView* view = ctrl->createView(ViewType::kEditor);
    CHECK(view != nullptr, "createView(editor) returns a view");
    if (!view) return 1;
    CHECK(view->isPlatformTypeSupported(kPlatformTypeHWND) == kResultTrue, "HWND platform supported");
    ViewRect vr; view->getSize(&vr);
    std::printf("INFO  editor size %d x %d\n", vr.getWidth(), vr.getHeight());
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"MQ5TestHost";
    RegisterClassW(&wc);
    RECT wr{0, 0, vr.getWidth(), vr.getHeight()}; AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    HWND top = CreateWindowW(L"MQ5TestHost", L"MQ-5 test host", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, wr.right - wr.left, wr.bottom - wr.top, nullptr, nullptr, wc.hInstance, nullptr);
    Frame frame; frame.top = top; view->setFrame(&frame);
    CHECK(view->attached(top, kPlatformTypeHWND) == kResultOk, "attached to host window");
    HWND ed = childOf(top);
    CHECK(ed != nullptr, "editor child window exists");
    pump(300);
    CHECK(saveBmp(ed, out + "/editor_default.bmp"), "editor renders (editor_default.bmp)");

    // Panel geometry in design units (ui/blender/mq5_scene.py, airy layout); editor default = 0.75 px per unit.
    // Columns 168/384/600/816/1032; rows: selector 60, amount 172, frequency 332, Q 468, settings 550, strip 626.
    double K = 0.75; double TOP = 370;
    auto at = [&](double x, double yHw, int keys = 0, bool up = true) {
        const LPARAM lp = MAKELPARAM(int(x * K), int((TOP + yHw) * K));
        SendMessageW(ed, WM_LBUTTONDOWN, MK_LBUTTON | keys, lp); if (up) SendMessageW(ed, WM_LBUTTONUP, 0, lp);
    };
    auto dragAt = [&](double x, double yHw, double dx, double dy) {
        SendMessageW(ed, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(int(x * K), int((TOP + yHw) * K)));
        for (int s = 1; s <= 10; ++s)
            SendMessageW(ed, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(int((x + dx * s / 10) * K), int((TOP + yHw + dy * s / 10) * K)));
        SendMessageW(ed, WM_LBUTTONUP, 0, MAKELPARAM(int((x + dx) * K), int((TOP + yHw + dy) * K)));
    };
    CHECK(vr.getWidth() == 900 && vr.getHeight() == 788, "default size 900 x 788 (rendered panel at 75 %%)");
    const ParamID b2 = 1200;
    // Band 2 mode selector label "PUMP" (-20 deg on the selector arc)
    handler.begins = handler.performs = handler.ends = 0;
    at(384 + 30 * std::sin(-20 * 3.14159265 / 180) * 1.6, 60 - (22 * std::cos(-20 * 3.14159265 / 180) - 2));
    pump(100);
    CHECK(std::fabs(ctrl->getParamNormalized(b2 + 0) - 1.0 / 3.0) < 1e-9, "click PUMP on band 2 selector sets mode (norm %.3f)", ctrl->getParamNormalized(b2 + 0));
    CHECK(handler.begins == 1 && handler.performs == 1 && handler.ends == 1 && handler.lastId == b2, "host gets begin/perform/end for mode");
    // Band 2 amount dial now drives PUMP depth
    dragAt(384, 172, 0, 50);
    pump(50);
    CHECK(ctrl->getParamNormalized(b2 + 11) < 0.45, "band 2 amount dial drives Pump Depth in PUMP mode (%.3f)", ctrl->getParamNormalized(b2 + 11));
    // Band 4 amount dial (EQ gain) dragged up as one gesture
    const double g0 = ctrl->getParamNormalized(b4 + 10);
    handler.begins = handler.performs = handler.ends = 0;
    dragAt(816, 172, 0, -60);
    pump(100);
    const double g1 = ctrl->getParamNormalized(b4 + 10);
    CHECK(g1 > g0 + 0.05, "drag raises band 4 EQ gain (%.3f -> %.3f)", g0, g1);
    CHECK(handler.begins == 1 && handler.ends == 1 && handler.performs >= 5, "drag is one gesture (%d/%d/%d)", handler.begins, handler.performs, handler.ends);
    // Sensitivity: 60 design units = 45 px at the default size; a full sweep is 600 px, so 0.075 of the range; Shift 5x finer
    CHECK(std::fabs((g1 - g0) - 0.075) < 0.005, "low sensitivity: 45 px of drag move %.3f of the range (expect 0.075)", g1 - g0);
    {
        const double s0 = ctrl->getParamNormalized(b4 + 10);
        SendMessageW(ed, WM_LBUTTONDOWN, MK_LBUTTON | MK_SHIFT, MAKELPARAM(int(816 * K), int((TOP + 200) * K)));
        for (int s = 1; s <= 10; ++s) SendMessageW(ed, WM_MOUSEMOVE, MK_LBUTTON | MK_SHIFT, MAKELPARAM(int(816 * K), int((TOP + 200 - 6 * s) * K)));
        SendMessageW(ed, WM_LBUTTONUP, 0, MAKELPARAM(int(816 * K), int((TOP + 140) * K)));
        const double s1 = ctrl->getParamNormalized(b4 + 10);
        CHECK(std::fabs((s1 - s0) - 0.015) < 0.002, "Shift fine drag: 45 px move %.4f (expect 0.015)", s1 - s0);
    }
    // Double-click resets to the default
    {
        const LPARAM lp = MAKELPARAM(int(816 * K), int((TOP + 172) * K));
        SendMessageW(ed, WM_LBUTTONDOWN, MK_LBUTTON, lp); SendMessageW(ed, WM_LBUTTONUP, 0, lp);
        SendMessageW(ed, WM_LBUTTONDBLCLK, MK_LBUTTON, lp); SendMessageW(ed, WM_LBUTTONUP, 0, lp);
        pump(30);
        CHECK(std::fabs(ctrl->getParamNormalized(b4 + 10) - 0.5) < 1e-12, "double-click resets band 4 gain to 0 dB");
    }
    // Right-click: type a value. Enter applies, Esc cancels, invalid text is refused.
    auto typeInto = [&](double x, double yHw, const wchar_t* text, WPARAM key) {
        SendMessageW(ed, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(int(x * K), int((TOP + yHw) * K)));
        pump(30);
        HWND e = FindWindowExW(ed, nullptr, L"Edit", nullptr);
        if (!e) return false;
        SetWindowTextW(e, text);
        SendMessageW(e, WM_KEYDOWN, key, 0);
        pump(30);
        return FindWindowExW(ed, nullptr, L"Edit", nullptr) == nullptr;   // field closed again
    };
    CHECK(typeInto(816, 172, L"+6", VK_RETURN), "right-click opens a value field; Enter closes it");
    CHECK(std::fabs(ctrl->normalizedParamToPlain(b4 + 10, ctrl->getParamNormalized(b4 + 10)) - 6.0) < 1e-6, "typed +6 sets band 4 gain to %.3f dB",
          ctrl->normalizedParamToPlain(b4 + 10, ctrl->getParamNormalized(b4 + 10)));
    CHECK(typeInto(816, 332, L"2.5k", VK_RETURN), "value field on the frequency knob");
    CHECK(std::fabs(ctrl->normalizedParamToPlain(b4 + 2, ctrl->getParamNormalized(b4 + 2)) - 2500.0) < 0.01, "typed 2.5k sets band 4 frequency to %.2f Hz",
          ctrl->normalizedParamToPlain(b4 + 2, ctrl->getParamNormalized(b4 + 2)));
    { const double before = ctrl->getParamNormalized(b4 + 2);
      CHECK(typeInto(816, 332, L"abc", VK_RETURN) && ctrl->getParamNormalized(b4 + 2) == before, "invalid text is refused, value unchanged");
      CHECK(typeInto(816, 332, L"100", VK_ESCAPE) && ctrl->getParamNormalized(b4 + 2) == before, "Esc cancels typed entry"); }
    // Band 5 shape lever
    at(1032 + 54, 60); pump(50);
    CHECK(ctrl->getParamNormalized(1500 + 1) >= 0.5, "band 5 lever switches shape to pass filter");
    // Global BYPASS button
    at(444, 626); pump(50);
    CHECK(ctrl->getParamNormalized(4) >= 0.5, "BYPASS button on");
    CHECK(saveBmp(ed, out + "/editor_bypass_on.bmp"), "editor renders with bypass lamp");
    at(444, 626); pump(50);
    CHECK(ctrl->getParamNormalized(4) < 0.5, "BYPASS button off");
    // Band bar for band 2 (PUMP), on the display. Layout in design units (absolute y = hardware y + 370):
    // bar x 196..1004, y 230..316; Rate dropdown centre (544, 274), its menu opens upward with 24-unit rows from y 84;
    // Attack knob centre (761, 274); power (352, 274); next band (322, 274); close (977, 274).
    auto abs = [&](double yAbs) { return yAbs - 370; };
    at(384, 550); pump(250);
    CHECK(saveBmp(ed, out + "/editor_overlay.bmp"), "band bar renders (editor_overlay.bmp)");
    const double a0 = ctrl->getParamNormalized(b2 + 22);
    dragAt(761, abs(274), 0, -60);
    pump(50);
    CHECK(ctrl->getParamNormalized(b2 + 22) > a0 + 0.05, "band bar Attack knob drag (%.3f -> %.3f)", a0, ctrl->getParamNormalized(b2 + 22));
    at(544, abs(274)); pump(80);
    CHECK(saveBmp(ed, out + "/editor_menu.bmp"), "Rate dropdown menu renders (editor_menu.bmp)");
    at(560, abs(84 + 24 * 3 + 12)); pump(50);   // 1/8
    CHECK(std::lround(ctrl->getParamNormalized(b2 + 20) * 6) == 3, "Rate dropdown menu sets 1/8");
    at(352, abs(274)); pump(50);
    CHECK(ctrl->getParamNormalized(b2 + 6) >= 0.5, "band power button bypasses band 2");
    at(352, abs(274)); pump(50);
    CHECK(ctrl->getParamNormalized(b2 + 6) < 0.5, "band power button re-enables band 2");
    at(322, abs(274)); pump(80);   // next band -> band 3 (EQ): bar x 428..772, no knobs
    { const double x0 = ctrl->getParamNormalized(b2 + 22); dragAt(761, abs(274), 0, -40);
      CHECK(ctrl->getParamNormalized(b2 + 22) == x0, "next-band arrow switches the bar to band 3"); }
    at(454, abs(274)); pump(80);   // band 3's prev arrow (x 442..466) -> back to band 2
    { const double x0 = ctrl->getParamNormalized(b2 + 22); dragAt(761, abs(274), 0, 40);
      CHECK(ctrl->getParamNormalized(b2 + 22) < x0, "prev-band arrow returns to band 2"); }
    SendMessageW(ed, WM_KEYDOWN, VK_ESCAPE, 0); pump(50);
    const double before = ctrl->getParamNormalized(b2 + 22);
    dragAt(761, abs(274), 0, -60);   // bar closed: nothing there
    CHECK(ctrl->getParamNormalized(b2 + 22) == before, "Esc closes the band bar");
    at(384, 550); pump(250);
    at(977, abs(274)); pump(50);
    const double before2 = ctrl->getParamNormalized(b2 + 22);
    dragAt(761, abs(274), 0, -60);
    CHECK(ctrl->getParamNormalized(b2 + 22) == before2, "close button closes the band bar");
    // A/B: B starts as a copy of the initial sound; edits on A survive a round trip
    const double aGain = ctrl->getParamNormalized(b4 + 10);
    at(536, 626); pump(50);
    CHECK(std::fabs(ctrl->getParamNormalized(b4 + 10) - 0.5) < 1e-9, "B recalls its own sound (band 4 gain %.3f)", ctrl->getParamNormalized(b4 + 10));
    at(500, 626); pump(50);
    CHECK(std::fabs(ctrl->getParamNormalized(b4 + 10) - aGain) < 1e-12, "A restores the edited sound");
    // Preset next
    at(880, 626); pump(50);
    CHECK(std::fabs(ctrl->getParamNormalized(b4 + 10) - aGain) > 1e-6 || ctrl->getParamNormalized(b2) != 1.0 / 3.0, "preset > loads factory preset 1");
    // Host-side automation reflected
    ctrl->setParamNormalized(1100 + 2, 0.8);
    pump(150);
    CHECK(saveBmp(ed, out + "/editor_edited.bmp"), "editor renders after edits (editor_edited.bmp)");
    // SPECTRUM button hides the display section (resize through IPlugFrame)
    const int r0 = frame.resizes;
    at(1104, 626); pump(150);
    RECT cc; GetClientRect(ed, &cc);
    CHECK(cc.right == 900 && cc.bottom == 510 && frame.resizes == r0 + 1, "SPECTRUM off: compact 900 x 510 (%ld x %ld)", cc.right, cc.bottom);
    TOP = 0;
    CHECK(saveBmp(ed, out + "/editor_compact.bmp"), "compact view renders");
    at(1104, 626); pump(150);
    TOP = 370;
    GetClientRect(ed, &cc);
    CHECK(cc.bottom == 788, "SPECTRUM on again");

    // Content scale 1.5
    IPlugViewContentScaleSupport* scale = nullptr;
    view->queryInterface(IPlugViewContentScaleSupport::iid, reinterpret_cast<void**>(&scale));
    CHECK(scale != nullptr, "IPlugViewContentScaleSupport available");
    if (scale) {
        scale->setContentScaleFactor(1.5f);
        pump(200);
        RECT cr; GetClientRect(ed, &cr);
        CHECK(cr.right == 1350 && cr.bottom == 1181, "1.5x scale resizes editor to %ld x %ld", cr.right, cr.bottom);
        K = 0.75 * 1.5;
        const double s0 = ctrl->getParamNormalized(b4 + 10);
        dragAt(816, 172, 0, 30);
        CHECK(ctrl->getParamNormalized(b4 + 10) < s0, "hit testing tracks scale");
        CHECK(saveBmp(ed, out + "/editor_scale150.bmp"), "scaled editor renders (editor_scale150.bmp)");
        scale->release();
    }
    // ---- live display: play audio with the editor open (input spectrum, pump curve moving with the beat)
    {
        IPlugViewContentScaleSupport* sc1 = nullptr;
        view->queryInterface(IPlugViewContentScaleSupport::iid, reinterpret_cast<void**>(&sc1));
        if (sc1) { sc1->setContentScaleFactor(1.0f); sc1->release(); }
        pump(150);
        const double displayBefore = regionMean(ed, 60, 40, 840, 230);
        // band 2: PUMP, -9 dB at 120 Hz, quarter notes; band 4: COMP 40 %
        const std::vector<std::pair<ParamID, double>> live = {
            {b2 + 0, 1.0 / 3.0}, {b2 + 2, ctrl->plainParamToNormalized(b2 + 2, 120.0)}, {b2 + 11, ctrl->plainParamToNormalized(b2 + 11, -9.0)},
            {b4 + 0, 2.0 / 3.0}, {b4 + 2, ctrl->plainParamToNormalized(b4 + 2, 3000.0)}, {b4 + 12, ctrl->plainParamToNormalized(b4 + 12, -40.0)}};
        for (auto& p : live) ctrl->setParamNormalized(p.first, p.second);
        comp->setActive(true); proc->setProcessing(true);
        // Audio runs on its own thread at real-time pace, as in a DAW, while this thread runs the editor's messages.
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
            for (int blk = 0; !A.stop; ++blk) {   // a pink-ish mix with a 55 Hz bass and a 2 kHz tone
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
        std::printf("INFO  audio thread started\n");
        pump(1600);   // ~1.6 s of playback; capture while it still plays
        std::printf("INFO  playback pumped\n");
        const double displayAfter = regionMean(ed, 60, 40, 840, 230);
        CHECK(displayAfter > displayBefore + 1.0, "input/output spectrum shows on the display while audio plays (mean %.1f -> %.1f)", displayBefore, displayAfter);
        const int warm = countPump(ed, 60, 40, 840, 250);
        CHECK(warm > 30, "PUMP curve drawn in its colour while pumping (%d px)", warm);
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
