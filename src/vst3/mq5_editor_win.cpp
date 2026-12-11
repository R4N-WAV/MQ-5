// MQ-5 editor for Windows.
//
// The panel is the black-and-white hardware scene rendered in Blender (ui/blender/export_assets.py --look mono):
//   bg.png            static hardware, no moving parts (asset scale R px per design unit)
//   knob_*.png        dial filmstrips, 181 frames over -135..+135 degrees, square cells centred on the dial
//   sel.png           mode selector, 4 frames;  lever.png  shape toggle, 2 frames
// The PNGs are embedded as RCDATA, decoded with GDI+ and rescaled lazily to the current size.
// Everything that changes is drawn live on top: the numbered dial scales (they change with each band's mode),
// the white-phosphor display (input and output spectrum, EQ curve, one coloured curve per dynamic module, live
// from the processor through vst3/mq5_live.h), lamps and the band bar. The panel is black and white: the module
// curves are the only colour.
//
// Every control is bound to a parameter by its stable ParamID; edits go through beginEdit/performEdit/
// endEdit (automation, undo, project state). Host-side changes are picked up by a 30 Hz poll.
// A/B banks, the spectrum-section visibility, display range and panel scale live in the controller's
// project-only state (D10.2).
#include "vst3/mq5_editor.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>

#include <algorithm>
namespace Gdiplus { using std::max; using std::min; }
#include <gdiplus.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "engine/param_text.h"
#include "engine/params.h"
#include "engine/state.h"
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

// ------------------------------------------------------------------ design geometry (ui/blender/mq5_scene.py)
constexpr double kDesignW = 1200, kHw = 680, kTop = 370;           // design units (1 unit = 1 px at "100 %")
constexpr double kAssetScale = 1.25;                                 // export_assets.py R
constexpr double kBaseScale = 0.75;                                  // design units -> logical px at view.scale 1
constexpr double kCols[5] = {168, 384, 600, 816, 1032};                // "airy" layout (mq5_scene.set_layout)
constexpr double kRowName = 16, kRowSel = 60, kRowAmt = 172, kRowFrq = 332, kRowQ = 468, kRowBtn = 550, kRowGlobal = 626;
constexpr double kLeverDx = 54, kInX = 188, kOutX = 268;
constexpr double kDAmt = 100, kDFrq = 86, kDQ = 78, kDIo = 40;
constexpr double kScrX0 = 76, kScrY0 = 23, kScrX1 = 1124, kScrY1 = 347;  // analyzer glass (expanded view)
constexpr double kUserScales[4] = {0.8, 1.0, 1.2, 1.4};
constexpr UINT_PTR kTimerId = 1;
constexpr double kPi = 3.14159265358979323846;
constexpr double kDragFull = 600.0;   // px of vertical travel for a full knob sweep at the default size
constexpr const wchar_t* kClassName = L"R4N_MQ5_EditorWindow";

// Panel print (matched to the rendered screen print), phosphor white, and the module colours (display only).
const G::Color kIvory(255, 152, 152, 155), kDimIvory(255, 78, 78, 81), kWhite(255, 240, 244, 250);
const G::Color kPump(255, 255, 170, 60), kComp(255, 96, 182, 255), kExpand(255, 125, 220, 140);
const G::Color kClip(255, 255, 92, 84), kDeclip(255, 200, 150, 255), kLamp(255, 236, 238, 242), kRed(255, 236, 238, 242);
const wchar_t* const kModeNames[4] = {L"EQ", L"PUMP", L"COMP", L"CLIP"};

double sqr(double x) { return x * x; }
std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }

// ------------------------------------------------------------------ shared assets (one decode per process)
struct Strip { std::unique_ptr<G::Bitmap> src; int cell = 0, frames = 0; };
struct Assets {
    ULONG_PTR token = 0; int users = 0; bool ok = false;
    std::unique_ptr<G::Bitmap> bg;
    Strip amt, frq, q, io, sel, lever;
} gA;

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
        // Copy into an owned PARGB bitmap (FromStream keeps the stream alive and decodes lazily).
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
    gA.bg = loadPng(IDR_MQ5_BG);
    gA.ok = gA.bg && loadStrip(gA.amt, IDR_MQ5_KNOB_AMT) && loadStrip(gA.frq, IDR_MQ5_KNOB_FRQ) && loadStrip(gA.q, IDR_MQ5_KNOB_Q) &&
            loadStrip(gA.io, IDR_MQ5_KNOB_IO) && loadStrip(gA.sel, IDR_MQ5_SEL) && loadStrip(gA.lever, IDR_MQ5_LEVER);
    return gA.ok;
}
void releaseAssets() {
    if (gA.users <= 0 || --gA.users > 0) return;
    gA.bg.reset();
    for (Strip* s : {&gA.amt, &gA.frq, &gA.q, &gA.io, &gA.sel, &gA.lever}) { s->src.reset(); s->cell = s->frames = 0; }
    if (gA.token) G::GdiplusShutdown(gA.token);
    gA.token = 0; gA.ok = false;
}

// Per-editor cache of a strip rescaled to the current size (frames scaled on first use).
struct ScaledStrip {
    const Strip* s = nullptr; int cell = 0; std::vector<std::unique_ptr<G::Bitmap>> f;
    void reset(const Strip* src, double factor) {
        s = src; cell = std::max(1, int(std::lround(src->cell * factor))); f.clear(); f.resize(size_t(src->frames));
    }
    G::Bitmap* frame(int i) {
        i = std::clamp(i, 0, s->frames - 1);
        auto& b = f[size_t(i)];
        if (!b) {
            b = std::make_unique<G::Bitmap>(cell, cell, PixelFormat32bppPARGB);
            G::Graphics g(b.get());
            g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
            g.SetPixelOffsetMode(G::PixelOffsetModeHighQuality);
            g.SetCompositingMode(G::CompositingModeSourceCopy);
            G::ImageAttributes ia; ia.SetWrapMode(G::WrapModeTileFlipXY);   // no dark fringe at cell edges
            g.DrawImage(s->src.get(), G::Rect(0, 0, cell, cell), 0, i * s->cell, s->cell, s->cell, G::UnitPixel, &ia);
        }
        return b.get();
    }
};

// ------------------------------------------------------------------ editor
enum class Hit { None, Dial, Selector, SelectorLabel, Lever, Settings, Button, Preset, Range, OvSeg, OvToggle, OvKnob, OvClose, OvPanel, OvDrop, OvMenu, OvPrev, OvNext };
enum class Btn { AutoGain, Bypass, A, B, Copy, Scale, Spectrum };
struct StripBtn { Btn b; double x, w; };
constexpr StripBtn kStripBtns[] = {{Btn::AutoGain, 356, 70}, {Btn::Bypass, 444, 70}, {Btn::A, 500, 26}, {Btn::B, 536, 26},
                                   {Btn::Copy, 584, 44}, {Btn::Scale, 1012, 52}, {Btn::Spectrum, 1104, 92}};
double stripX(Btn b) { for (const auto& s : kStripBtns) if (s.b == b) return s.x; return 0; }
double stripW(Btn b) { for (const auto& s : kStripBtns) if (s.b == b) return s.w; return 0; }
struct Target { Hit kind = Hit::None; ParamID id = 0; int band = -1; int index = 0; int count = 0; Btn btn = Btn::AutoGain; int item = -1; };
struct OvItem { Hit kind; ParamID id; double x, y, w, h; int index, count; std::wstring label; };

class Editor final : public CPluginView, public IPlugViewContentScaleSupport {
public:
    explicit Editor(Controller* c) : controller_(c) { ViewRect r(0, 0, sizeW(), sizeH()); setRect(r); }

    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) SMTG_OVERRIDE {
        return (type && strcmp(type, kPlatformTypeHWND) == 0) ? kResultTrue : kResultFalse;
    }
    tresult PLUGIN_API attached(void* parent, FIDString type) SMTG_OVERRIDE {
        if (isPlatformTypeSupported(type) != kResultTrue || !parent) return kResultFalse;
        if (!acquireAssets()) { releaseAssets(); return kResultFalse; }
        haveAssets_ = true;
        if (!registerClass()) return kResultFalse;
        hwnd_ = CreateWindowExW(0, kClassName, L"MQ-5", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, sizeW(), sizeH(),
                                static_cast<HWND>(parent), nullptr, moduleInstance(), this);
        if (!hwnd_) { unregisterClass(); return kResultFalse; }
        rebuildScaled();
        setLiveView();
        SetTimer(hwnd_, kTimerId, 25, nullptr);
        return CPluginView::attached(parent, type);
    }
    tresult PLUGIN_API removed() SMTG_OVERRIDE {
        if (hwnd_) {
            KillTimer(hwnd_, kTimerId);
            if (controller_->live) controller_->live->viewOn.store(false);
            if (gesture_) endGesture();
            closeEdit(false);
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
            DestroyWindow(hwnd_); hwnd_ = nullptr;
            unregisterClass();
        }
        freeScaled();
        if (haveAssets_) { releaseAssets(); haveAssets_ = false; }
        return CPluginView::removed();
    }
    tresult PLUGIN_API onSize(ViewRect* r) SMTG_OVERRIDE {
        if (r && hwnd_) SetWindowPos(hwnd_, nullptr, 0, 0, r->getWidth(), r->getHeight(), SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
        return CPluginView::onSize(r);
    }
    tresult PLUGIN_API canResize() SMTG_OVERRIDE { return kResultFalse; }
    tresult PLUGIN_API onKeyDown(char16 key, int16 keyCode, int16) SMTG_OVERRIDE {
        if ((keyCode == KEY_ESCAPE || key == 27) && menuId_) { menuId_ = 0; invalidate(); return kResultTrue; }
        if ((keyCode == KEY_ESCAPE || key == 27) && overlay_ >= 0) { overlay_ = -1; invalidate(); return kResultTrue; }
        return kResultFalse;
    }
    tresult PLUGIN_API setContentScaleFactor(ScaleFactor f) SMTG_OVERRIDE {
        if (!(f > 0.5f && f < 4.0f)) return kResultFalse;
        if (std::fabs(f - hostScale_) < 1e-4f) return kResultTrue;
        hostScale_ = f;
        applySize();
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

    // ---------------------------------------------------------------- size / mapping
    mq5::ViewState& view() { return controller_->local.view; }
    double userScale() const {
        const double s = controller_->local.view.scale;
        return std::isfinite(s) ? std::clamp(s, 0.5, 2.0) : 1.0;
    }
    bool expanded() const { return controller_->local.view.spectrumVisible; }
    double k() const { return kBaseScale * userScale() * hostScale_; }   // design unit -> physical px
    double top() const { return expanded() ? kTop : 0.0; }              // hardware section offset
    int sizeW() const { return int(std::lround(kDesignW * k())); }
    int sizeH() const { return int(std::lround((expanded() ? kTop + kHw : kHw) * k())); }
    float X(double x) const { return float(x * k()); }
    float Y(double yHw) const { return float((top() + yHw) * k()); }   // hardware coordinates
    float YA(double y) const { return float(y * k()); }                 // absolute (analyzer) coordinates
    G::RectF RH(double cx, double cy, double w, double h) const { return {X(cx - w / 2), Y(cy - h / 2), float(w * k()), float(h * k())}; }

    void applySize() {
        polledView_ = controller_->local.view;   // our own change: the poll must not resize again
        ViewRect r(0, 0, sizeW(), sizeH());
        setRect(r);
        if (!hwnd_) return;
        rebuildScaled();
        if (plugFrame) plugFrame->resizeView(this, &r);
        setLiveView();
        SetWindowPos(hwnd_, nullptr, 0, 0, r.getWidth(), r.getHeight(), SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
        invalidate();
    }
    void rebuildScaled() {
        freeScaled();
        if (!gA.ok) return;
        const double f = k() / kAssetScale;
        bg_ = std::make_unique<G::Bitmap>(int(std::lround(kDesignW * k())), int(std::lround((kTop + kHw) * k())), PixelFormat32bppPARGB);
        {
            G::Graphics g(bg_.get());
            g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
            g.SetPixelOffsetMode(G::PixelOffsetModeHighQuality);
            g.SetCompositingMode(G::CompositingModeSourceCopy);
            G::ImageAttributes ia; ia.SetWrapMode(G::WrapModeTileFlipXY);
            g.DrawImage(gA.bg.get(), G::Rect(0, 0, int(bg_->GetWidth()), int(bg_->GetHeight())), 0, 0,
                        int(gA.bg->GetWidth()), int(gA.bg->GetHeight()), G::UnitPixel, &ia);
        }
        amt_.reset(&gA.amt, f); frq_.reset(&gA.frq, f); q_.reset(&gA.q, f); io_.reset(&gA.io, f);
        sel_.reset(&gA.sel, f); lever_.reset(&gA.lever, f);
        fonts();
    }
    void freeScaled() {
        bg_.reset();
        for (ScaledStrip* s : {&amt_, &frq_, &q_, &io_, &sel_, &lever_}) s->f.clear();
        fSmall_.reset(); fRead_.reset(); fBold_.reset(); fTitle_.reset(); oLabel_.reset(); oValue_.reset(); oTitle_.reset(); oSmall_.reset();
        fScale_.reset(); fEnd_.reset(); fIo_.reset(); fBtn_.reset(); fCrt_.reset(); fCrtB_.reset();
        tube_.reset(); panel_.reset(); panelDirty_ = true;
    }
    void fonts() {
        G::FontFamily fam(L"Segoe UI");
        const G::FontFamily* use = fam.GetLastStatus() == G::Ok ? &fam : G::FontFamily::GenericSansSerif();
        auto mk = [&](double px, int style) { return std::make_unique<G::Font>(use, G::REAL(std::max(5.0, px * k())), style, G::UnitPixel); };
        fSmall_ = mk(9.0, G::FontStyleRegular); fRead_ = mk(9.5, G::FontStyleBold);
        fBold_ = mk(11.0, G::FontStyleBold); fTitle_ = mk(13.0, G::FontStyleBold);
        oLabel_ = mk(12.5, G::FontStyleRegular); oValue_ = mk(13.0, G::FontStyleBold); oTitle_ = mk(17.0, G::FontStyleBold); oSmall_ = mk(10.5, G::FontStyleRegular);
        fScale_ = mk(8.5, G::FontStyleRegular); fEnd_ = mk(6.8, G::FontStyleBold); fIo_ = mk(7.5, G::FontStyleRegular);
        fBtn_ = mk(8.0, G::FontStyleRegular); fCrt_ = mk(7.5, G::FontStyleRegular); fCrtB_ = mk(8.5, G::FontStyleBold);
    }
    void invalidate() { panelDirty_ = true; if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }
    void invalidateLive() { if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }   // display only: panel cache stays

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
    void beginGesture(ParamID id) { endGesture(); controller_->beginEdit(id); gesture_ = true; gestureId_ = id; }
    void perform(ParamID id, double v) {
        v = quantize(id, v);
        if (v == norm(id)) return;
        controller_->setParamNormalized(id, v);
        controller_->performEdit(id, v);
        invalidate();
    }
    void endGesture() { if (gesture_) controller_->endEdit(gestureId_); gesture_ = false; }
    void setOnce(ParamID id, double v) {
        controller_->beginEdit(id);
        v = quantize(id, v);
        if (v != norm(id)) { controller_->setParamNormalized(id, v); controller_->performEdit(id, v); }
        controller_->endEdit(id);
        invalidate();
    }
    std::array<double, mq5::kParamCount> snapshot() const {
        std::array<double, mq5::kParamCount> s{};
        const auto& T = mq5::paramTable();
        for (int i = 0; i < mq5::kParamCount; ++i) s[size_t(i)] = norm(T[size_t(i)].id);
        return s;
    }
    void loadSound(const std::array<double, mq5::kParamCount>& s) {
        const auto& T = mq5::paramTable();
        for (int i = 0; i < mq5::kParamCount; ++i) setOnce(T[size_t(i)].id, s[size_t(i)]);
    }

    // ---------------------------------------------------------------- text helpers
    std::wstring amountText(int b) const {
        const double v = phys(amountId(b));
        wchar_t t[48];
        switch (mode(b)) {
        case 0: swprintf(t, 48, L"%+.1f dB", v); break;
        case 1: if (v == 0.0) swprintf(t, 48, L"Idle"); else swprintf(t, 48, L"%+.1f dB", v); break;
        case 2: if (v == 0.0) swprintf(t, 48, L"Idle"); else swprintf(t, 48, v < 0 ? L"COMP %.0f %%" : L"EXPAND %.0f %%", std::fabs(v)); break;
        default: if (v == 0.0) swprintf(t, 48, L"Idle"); else swprintf(t, 48, v < 0 ? L"CLIP %.0f %%" : L"DECLIP %.0f %%", std::fabs(v)); break;
        }
        return t;
    }
    G::Color amountColor(int b) const {
        const double v = phys(amountId(b));
        if (v == 0.0) return kIvory;
        switch (mode(b)) {
        case 1: return kPump;
        case 2: return v < 0 ? kComp : kExpand;
        case 3: return v < 0 ? kClip : kDeclip;
        default: return kIvory;
        }
    }
    std::wstring paramText(ParamID id) const { const auto* p = info(id); return p ? widen(mq5::formatParam(*p, norm(id))) : L""; }

    // ---------------------------------------------------------------- band bar (design units, hardware coords)
    // A flat, compact bar in the idiom of modern analyzer-EQ band panels. It sits on the display (the digital layer of
    // the hardware) just above the frequency scale; in the compact view it floats at the top of the hardware.
    // Left to right: band navigation, band power, dropdowns for discrete settings, knobs for continuous ones, close.
    static constexpr double kOvPad = 14, kOvH = 86, kDropW = 104, kDropStep = 112, kKnobCell = 78, kMenuRow = 24;
    std::vector<OvItem> overlayItems(double& ox, double& oy, double& ow, double& oh) const {
        using namespace mq5::pid;
        std::vector<OvItem> v;
        const int b = overlay_;
        std::vector<std::pair<const wchar_t*, ParamID>> drops{{L"Channel", bp(b, Channel)}}, knobs;
        if (mq5::bandHasShape(b)) { drops.push_back({L"Shape", bp(b, Shape)}); drops.push_back({L"Slope", bp(b, Slope)}); }
        switch (mode(b)) {
        case 1: drops.push_back({L"Rate", bp(b, Rate)}); drops.push_back({L"Timing", bp(b, Timing)});
                knobs = {{L"Attack", bp(b, Attack)}, {L"Release", bp(b, Release)}, {L"Offset", bp(b, Offset)}}; break;
        case 2: knobs = {{L"Makeup", bp(b, Makeup)}}; break;
        case 3: knobs = {{L"Softness", bp(b, Softness)}, {L"Containment", bp(b, Containment)}}; break;
        default: break;
        }
        ow = kOvPad + 156 + 14 + kDropStep * double(drops.size()) + (knobs.empty() ? 0 : 6 + kKnobCell * double(knobs.size())) + 8 + 26 + kOvPad;
        oh = kOvH;
        ox = std::clamp(600.0 - ow / 2, 16.0, kDesignW - 16 - ow);
        oy = expanded() ? (kScrY1 - 31 - oh) - kTop : 14.0;   // hardware coordinates
        double x = ox + kOvPad;
        v.push_back({Hit::OvPrev, 0, x, oy + 30, 24, 28, 0, 0, L""});
        v.push_back({Hit::None, 0, x + 24, oy + 30, 72, 28, 0, 0, L"band"});
        v.push_back({Hit::OvNext, 0, x + 96, oy + 30, 24, 28, 0, 0, L""});
        v.push_back({Hit::OvToggle, bp(b, BandBypass), x + 128, oy + 30, 28, 28, 0, 0, L"power"});
        x += 156 + 14;
        for (auto& d : drops) {
            const auto* p = info(d.second);
            v.push_back({Hit::OvDrop, d.second, x, oy + 30, kDropW, 28, 0, p ? int(p->a) : 0, d.first});
            x += kDropStep;
        }
        if (!knobs.empty()) {
            x += 6;
            for (auto& kn : knobs) { v.push_back({Hit::OvKnob, kn.second, x, oy + 6, kKnobCell, 76, 0, 0, kn.first}); x += kKnobCell; }
        }
        v.push_back({Hit::OvClose, 0, x + 8, oy + 31, 26, 26, 0, 0, L"close"});
        // open dropdown menu: one row per option, above the field when there is room (else below)
        for (const auto& it : std::vector<OvItem>(v))
            if (it.kind == Hit::OvDrop && it.id == menuId_) {
                const double mh = kMenuRow * it.count + 8, absTop = top() + it.y;
                const double my = absTop - 4 - mh >= 4 ? it.y - 4 - mh : it.y + it.h + 4;
                for (int i = 0; i < it.count; ++i) v.push_back({Hit::OvMenu, it.id, it.x, my + 4 + kMenuRow * i, std::max(kDropW, 120.0), kMenuRow, i, it.count, L""});
            }
        return v;
    }
    std::wstring segLabel(ParamID id, int i, int count) const {
        const auto* p = info(id);
        if (!p) return L"";
        std::wstring s = widen(mq5::formatParam(*p, count > 1 ? double(i) / (count - 1) : 0.0));
        const size_t sp = s.find(L" dB/oct");
        if (sp != std::wstring::npos) s = s.substr(0, sp);
        return s;
    }

    // ---------------------------------------------------------------- hit testing (physical px)
    Target hit(int px, int py) const {
        Target t;
        const double x = px / k(), yAbs = py / k(), y = yAbs - top();
        if (overlay_ >= 0) {
            double ox, oy, ow, oh;
            const auto items = overlayItems(ox, oy, ow, oh);
            for (int pass = 0; pass < 2; ++pass)   // an open menu sits on top of everything
                for (size_t i = 0; i < items.size(); ++i) {
                    const auto& it = items[i];
                    if ((it.kind == Hit::OvMenu) != (pass == 0)) continue;
                    if (it.kind != Hit::None && x >= it.x && x < it.x + it.w && y >= it.y && y < it.y + it.h) {
                        t.kind = it.kind; t.id = it.id; t.index = it.index; t.count = it.count; t.item = int(i); return t;
                    }
                }
            if (x >= ox && x < ox + ow && y >= oy && y < oy + oh) { t.kind = Hit::OvPanel; return t; }
            // outside the bar: fall through to the hardware (the bar stays open, like a selected band)
        }
        if (expanded() && yAbs >= kScrY0 + 4 && yAbs < kScrY0 + 22 && x >= kScrX0 + 30 && x < kScrX0 + 100) { t.kind = Hit::Range; return t; }
        using namespace mq5::pid;
        for (int b = 0; b < 5; ++b) {
            const double cx = kCols[b];
            struct D { double row, d; ParamID id; } dials[3] = {{kRowAmt, kDAmt, amountId(b)}, {kRowFrq, kDFrq, bp(b, Freq)}, {kRowQ, kDQ, bp(b, Q)}};
            for (const auto& d : dials)
                if (sqr(x - cx) + sqr(y - d.row) <= sqr(d.d / 2 + 6)) { t.kind = Hit::Dial; t.id = d.id; t.band = b; return t; }
            const double sx = cx - (mq5::bandHasShape(b) ? 26 : 0);
            for (int m = 0; m < 4; ++m) {
                const double a = (-60 + 40 * m) * 3.14159265358979 / 180.0;
                const double lx = sx + 30 * std::sin(a) * 1.6, ly = kRowSel - (22 * std::cos(a) - 2);
                if (std::fabs(x - lx) < 16 && std::fabs(y - ly) < 7) { t.kind = Hit::SelectorLabel; t.band = b; t.index = m; t.id = bp(b, Mode); return t; }
            }
            if (sqr(x - sx) + sqr(y - kRowSel) <= sqr(17)) { t.kind = Hit::Selector; t.band = b; t.id = bp(b, Mode); return t; }
            if (mq5::bandHasShape(b) && std::fabs(x - (cx + kLeverDx)) < 10 && std::fabs(y - kRowSel) < 26) { t.kind = Hit::Lever; t.band = b; t.id = bp(b, Shape); return t; }
            if (std::fabs(x - cx) < 64 && std::fabs(y - kRowBtn) < 12) { t.kind = Hit::Settings; t.band = b; return t; }
        }
        const double gy = kRowGlobal;
        if (sqr(x - kInX) + sqr(y - gy) <= sqr(26)) { t.kind = Hit::Dial; t.id = Input; return t; }
        if (sqr(x - kOutX) + sqr(y - gy) <= sqr(26)) { t.kind = Hit::Dial; t.id = Output; return t; }
        for (const auto& bb : kStripBtns)
            if (std::fabs(x - bb.x) < bb.w / 2 && std::fabs(y - gy) < 11) { t.kind = Hit::Button; t.btn = bb.b; return t; }
        if (std::fabs(x - 840) < 90 && std::fabs(y - gy) < 11) { t.kind = Hit::Preset; t.index = x < 840 ? -1 : 1; return t; }
        return t;
    }

    // ---------------------------------------------------------------- input
    void onDown(int px, int py, WPARAM keys, bool dbl) {
        if (edit_) closeEdit(false);
        SetFocus(hwnd_);
        const Target t = hit(px, py);
        if (menuId_ && t.kind != Hit::OvMenu && t.kind != Hit::OvDrop) { menuId_ = 0; invalidate(); if (t.kind == Hit::OvPanel || t.kind == Hit::None) return; }
        switch (t.kind) {
        case Hit::Dial: case Hit::OvKnob:
            if (dbl || (keys & MK_CONTROL)) { endGesture(); setOnce(t.id, defaultNorm(t.id)); return; }   // double-click / Ctrl-click: default
            beginGesture(t.id); dragHorizontal_ = false;
            dragStart_ = dragHorizontal_ ? px : py; dragValue_ = norm(t.id);
            SetCapture(hwnd_);
            return;
        case Hit::Selector: setOnce(t.id, double((mode(t.band) + 1) % 4) / 3.0); return;
        case Hit::SelectorLabel: setOnce(t.id, double(t.index) / 3.0); return;
        case Hit::Lever: case Hit::OvToggle: setOnce(t.id, norm(t.id) >= 0.5 ? 0.0 : 1.0); return;
        case Hit::OvSeg: setOnce(t.id, t.count > 1 ? double(t.index) / (t.count - 1) : 0.0); return;
        case Hit::Settings: if (overlay_ < 0) ovAnim_ = 0; overlay_ = overlay_ == t.band ? -1 : t.band; menuId_ = 0; invalidate(); return;
        case Hit::OvClose: overlay_ = -1; menuId_ = 0; invalidate(); return;
        case Hit::OvDrop: menuId_ = menuId_ == t.id ? 0 : t.id; invalidate(); return;
        case Hit::OvMenu: setOnce(t.id, t.count > 1 ? double(t.index) / (t.count - 1) : 0.0); menuId_ = 0; invalidate(); return;
        case Hit::OvPrev: case Hit::OvNext: overlay_ = (overlay_ + (t.kind == Hit::OvNext ? 1 : 4)) % 5; menuId_ = 0; invalidate(); return;
        case Hit::OvPanel: menuId_ = 0; invalidate(); return;
        case Hit::Range: view().rangeIdx = (view().rangeIdx + 1) % 5; invalidate(); return;
        case Hit::Preset: stepPreset(t.index); return;
        case Hit::Button: pressButton(t.btn); return;
        default: return;
        }
    }
    // ---------------------------------------------------------------- typed value entry (right-click on a knob)
    // A small edit field over the knob, prefilled with the current value. Enter applies (parsed by mq5::parseParam:
    // units optional, "k" for kHz, "comp"/"exp"/"clip"/"declip" words accepted), Esc or clicking elsewhere cancels.
    void onRightDown(int px, int py) {
        const Target t = hit(px, py);
        if (t.kind != Hit::Dial && t.kind != Hit::OvKnob) { closeEdit(false); return; }
        openEdit(t.id, px, py);
    }
    void openEdit(ParamID id, int px, int py) {
        closeEdit(false);
        endGesture();
        const int w = int(std::lround(96 * k())), h = int(std::lround(24 * k()));
        RECT cr; GetClientRect(hwnd_, &cr);
        const int x = std::clamp(px - w / 2, 2, std::max<int>(2, int(cr.right) - w - 2));
        const int y = std::clamp(py - h / 2, 2, std::max<int>(2, int(cr.bottom) - h - 2));
        edit_ = CreateWindowExW(0, L"EDIT", paramText(id).c_str(), WS_CHILD | WS_VISIBLE | WS_BORDER | ES_CENTER | ES_AUTOHSCROLL,
                                x, y, w, h, hwnd_, nullptr, moduleInstance(), nullptr);
        if (!edit_) return;
        editId_ = id;
        if (!editBrush_) editBrush_ = CreateSolidBrush(RGB(14, 14, 15));
        if (editFont_) DeleteObject(editFont_);
        editFont_ = CreateFontW(-std::max(8, int(std::lround(13 * k()))), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        SendMessageW(edit_, WM_SETFONT, WPARAM(editFont_), TRUE);
        SetPropW(edit_, L"MQ5Editor", this);
        editOrig_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(edit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&Editor::editProc)));
        SendMessageW(edit_, EM_SETSEL, 0, -1);
        SetFocus(edit_);
    }
    void closeEdit(bool commit) {
        if (!edit_) return;
        HWND e = edit_; edit_ = nullptr;   // re-entrancy: DestroyWindow sends WM_KILLFOCUS
        if (commit) {
            wchar_t buf[64] = {}; GetWindowTextW(e, buf, 63);
            std::string txt; for (const wchar_t* c = buf; *c; ++c) txt.push_back(*c < 128 ? char(*c) : (*c == 0x2212 ? '-' : ' '));
            double n = 0.0;
            if (const auto* p = info(editId_); p && mq5::parseParam(*p, txt, n)) setOnce(editId_, n);
            else MessageBeep(MB_ICONWARNING);
        }
        SetWindowLongPtrW(e, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(editOrig_));
        RemovePropW(e, L"MQ5Editor");
        DestroyWindow(e);
        if (hwnd_) SetFocus(hwnd_);
        invalidate();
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
        case WM_CHAR: if (wp == '\r' || wp == 27) return 0; break;   // no beep for Enter/Esc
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
        case Btn::A: case Btn::B: {
            const int want = b == Btn::A ? 0 : 1;
            if (want == L.activeBank) break;
            L.bank[size_t(L.activeBank)].norm = snapshot();
            L.activeBank = want;
            loadSound(L.bank[size_t(want)].norm);
            break;
        }
        case Btn::Copy: L.bank[size_t(1 - L.activeBank)].norm = snapshot(); copiedFlash_ = 12; break;
        case Btn::Scale: {
            int i = 0;
            for (int j = 0; j < 4; ++j) if (std::fabs(userScale() - kUserScales[j]) < 1e-3) i = j;
            L.view.scale = kUserScales[(i + 1) % 4];
            applySize();
            return;
        }
        case Btn::Spectrum: L.view.spectrumVisible = !L.view.spectrumVisible; overlay_ = -1; applySize(); return;
        }
        invalidate();
    }
    void stepPreset(int dir) {
        if (presets_.empty()) presets_ = mq5::factoryPresets();
        const int n = int(presets_.size()) + 1;   // index 0 = Init (neutral)
        preset_ = ((preset_ + dir) % n + n) % n;
        loadSound(preset_ == 0 ? mq5::defaultSound().norm : presets_[size_t(preset_ - 1)].sound.norm);
    }
    void onMove(int px, int py, WPARAM keys) {
        if (!gesture_ || GetCapture() != hwnd_) {
            const Target t = hit(px, py);
            const ParamID h = (t.kind == Hit::Dial && (t.id == mq5::pid::Input || t.id == mq5::pid::Output)) ? t.id : 0;
            const int hi = overlay_ >= 0 ? t.item : -1;
            if (hi != ovHover_) { ovHover_ = hi; invalidate(); }
            if (h != hover_) {
                hover_ = h; invalidate();
                if (h) { TRACKMOUSEEVENT tme{sizeof tme, TME_LEAVE, hwnd_, 0}; TrackMouseEvent(&tme); }
            }
            return;
        }
        // Low sensitivity for accurate dialling: a full sweep takes 600 px of mouse travel at the default editor size
        // (2.5x the old 240 px); Shift is 5x finer still. Scales with the editor so it feels the same at every size.
        const double perPx = ((keys & MK_SHIFT) ? 1.0 / (5.0 * kDragFull) : 1.0 / kDragFull) / (k() / kBaseScale);
        const double d = dragHorizontal_ ? (px - dragStart_) * 1.4 : (dragStart_ - py);
        perform(gestureId_, dragValue_ + d * perPx);
    }
    void onUp() { if (gesture_) { ReleaseCapture(); endGesture(); } }
    void onWheel(int px, int py, int delta, WPARAM keys) {
        const Target t = hit(px, py);
        const int notches = delta / WHEEL_DELTA != 0 ? delta / WHEEL_DELTA : (delta > 0 ? 1 : -1);
        if (t.kind == Hit::Dial || t.kind == Hit::OvKnob) {
            const int s = steps(t.id);
            setOnce(t.id, norm(t.id) + notches * (s > 0 ? 1.0 / s : ((keys & MK_SHIFT) ? 0.001 : 0.005)));
        } else if (t.kind == Hit::OvDrop) {
            const int s = steps(t.id);
            if (s > 0) setOnce(t.id, std::clamp(norm(t.id) + (notches > 0 ? -1.0 : 1.0) / s, 0.0, 1.0));
        } else if (t.kind == Hit::Selector || t.kind == Hit::SelectorLabel) {
            setOnce(t.id, double(std::clamp(mode(t.band) + (notches > 0 ? 1 : -1), 0, 3)) / 3.0);
        }
    }

    // ---------------------------------------------------------------- painting
    // ---------------------------------------------------------------- numbered dial scales (printed live, per mode)
    static double dialAngle(double n) { return (-135.0 + 270.0 * n) * kPi / 180.0; }
    void drawScale(G::Graphics& g, double cx, double cy, double D, const std::vector<std::pair<double, std::wstring>>& marks,
                   const std::vector<double>& minor, const G::Color& ink, const G::Font* font, double labelR = 0) {
        const double r0 = D / 2 + 4, lr = labelR > 0 ? labelR : D / 2 + 21;
        auto tick = [&](double n, double len, double w) {
            const double a = dialAngle(n);
            G::Pen p(ink, float(std::max(0.8, w * k()))); p.SetStartCap(G::LineCapRound); p.SetEndCap(G::LineCapRound);
            g.DrawLine(&p, X(cx + r0 * std::sin(a)), Y(cy - r0 * std::cos(a)), X(cx + (r0 + len) * std::sin(a)), Y(cy - (r0 + len) * std::cos(a)));
        };
        for (double n : minor) tick(n, 4, 1.0);
        for (const auto& m : marks) {
            tick(m.first, 7, 1.6);
            const double a = dialAngle(m.first);
            textAt(g, m.second, RH(cx + lr * std::sin(a), cy - lr * std::cos(a), 34, 12), font, ink);
        }
    }
    void drawScales(G::Graphics& g, int b, const G::Color& ink) {
        using namespace mq5::pid;
        const double cx = kCols[b];
        auto at = [&](ParamID id, double v) { const auto* p = info(id); return p ? mq5::toNormalized(*p, v) : 0.0; };
        auto signedLabel = [](double v) {
            wchar_t t[16]; swprintf(t, 16, L"%+g", v);
            if (v == 0) return std::wstring(L"0");
            if (t[0] == L'-') t[0] = 0x2212;
            return std::wstring(t);
        };
        std::vector<std::pair<double, std::wstring>> marks; std::vector<double> minor;
        const ParamID aid = amountId(b);
        const int m = mode(b);
        if (m <= 1) {
            for (double v : {-18.0, -12.0, -6.0, -3.0, 0.0, 3.0, 6.0, 12.0, 18.0}) marks.push_back({at(aid, v), signedLabel(v)});
            for (double v : {-15.0, -9.0, -4.5, -1.5, 1.5, 4.5, 9.0, 15.0}) minor.push_back(at(aid, v));
        } else {
            for (double v : {-100.0, -50.0, -25.0, 0.0, 25.0, 50.0, 100.0}) { wchar_t t[8]; swprintf(t, 8, L"%g", std::fabs(v)); marks.push_back({at(aid, v), t}); }
            for (double v : {-75.0, -37.5, -12.5, 12.5, 37.5, 75.0}) minor.push_back(at(aid, v));
        }
        drawScale(g, cx, kRowAmt, kDAmt, marks, minor, ink, fScale_.get());
        if (m >= 2) {   // which way is which
            const wchar_t* ends[2] = {m == 2 ? L"COMP" : L"CLIP", m == 2 ? L"EXP" : L"DECLIP"};
            for (int e = 0; e < 2; ++e) {
                const double a = dialAngle(e == 0 ? 0.0 : 1.0), r = kDAmt / 2 + 21;
                textAt(g, ends[e], RH(cx + r * std::sin(a), kRowAmt - r * std::cos(a) + 10, 44, 10), fEnd_.get(), ink);
            }
        }
        marks.clear(); minor.clear();
        const ParamID fid = bp(b, Freq);
        const std::pair<double, const wchar_t*> fm[] = {{20, L"20"}, {50, L"50"}, {100, L"100"}, {200, L"200"}, {500, L"500"}, {1000, L"1k"},
                                                        {2000, L"2k"}, {5000, L"5k"}, {10000, L"10k"}, {20000, L"20k"}};
        for (const auto& f : fm) marks.push_back({at(fid, f.first), f.second});
        for (double v : {30.0, 40.0, 70.0, 150.0, 300.0, 400.0, 700.0, 1500.0, 3000.0, 4000.0, 7000.0, 15000.0}) minor.push_back(at(fid, v));
        drawScale(g, cx, kRowFrq, kDFrq, marks, minor, ink, fScale_.get());
        marks.clear(); minor.clear();
        const ParamID qid = bp(b, Q);
        const std::pair<double, const wchar_t*> qm[] = {{0.2, L".2"}, {0.3, L".3"}, {0.5, L".5"}, {0.7, L".7"}, {1, L"1"}, {1.5, L"1.5"}, {2, L"2"}, {3, L"3"}, {5, L"5"}};
        for (const auto& q : qm) marks.push_back({at(qid, q.first), q.second});
        for (double v : {0.25, 0.4, 0.6, 0.85, 1.25, 1.75, 2.5, 4.0}) minor.push_back(at(qid, v));
        drawScale(g, cx, kRowQ, kDQ, marks, minor, ink, fScale_.get());
    }
    void drawStrip(G::Graphics& g, ScaledStrip& s, double v, double cx, double cy) {
        const int i = int(std::lround(std::clamp(v, 0.0, 1.0) * (s.s->frames - 1)));
        G::Bitmap* b = s.frame(i);
        g.DrawImage(b, int(std::lround(X(cx) - s.cell / 2.0)), int(std::lround(Y(cy) - s.cell / 2.0)), s.cell, s.cell);
    }
    void textAt(G::Graphics& g, const std::wstring& s, const G::RectF& r, const G::Font* f, const G::Color& c, G::StringAlignment h = G::StringAlignmentCenter) {
        G::SolidBrush br(c);
        G::StringFormat fmt; fmt.SetAlignment(h); fmt.SetLineAlignment(G::StringAlignmentCenter);
        fmt.SetFormatFlags(G::StringFormatFlagsNoWrap); fmt.SetTrimming(G::StringTrimmingEllipsisCharacter);
        g.DrawString(s.c_str(), int(s.size()), f, r, &fmt, &br);
    }
    void roundRect(G::GraphicsPath& p, const G::RectF& r, float rad) {
        const float d = rad * 2;
        p.AddArc(r.X, r.Y, d, d, 180, 90); p.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
        p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90); p.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
        p.CloseFigure();
    }
    void lamp(G::Graphics& g, double cx, double w, const G::Color& c, bool on) {
        if (!on) return;
        const G::RectF r = RH(cx, kRowGlobal, w, 22);
        G::GraphicsPath p; roundRect(p, r, float(3 * k()));
        G::SolidBrush tint(G::Color(26, c.GetR(), c.GetG(), c.GetB())); g.FillPath(&tint, &p);
        G::Pen edge(G::Color(120, c.GetR(), c.GetG(), c.GetB()), float(std::max(1.0, 1.0 * k()))); g.DrawPath(&edge, &p);
        G::SolidBrush dot(c);
        const float d = float(4.5 * k());
        g.FillEllipse(&dot, r.X + float(5 * k()), r.Y + r.Height / 2 - d / 2, d, d);
    }
    // ---------------------------------------------------------------- live data (processor -> editor)
    void setLiveView() {
        if (auto& l = controller_->live) l->viewOn.store(hwnd_ != nullptr && expanded(), std::memory_order_relaxed);
    }
    // Called on the timer: feeds the analyzers and the module curves. Returns true when the display changed.
    bool updateLive() {
        const DWORD now = GetTickCount();
        const double dt = lastTick_ ? std::clamp((now - lastTick_) / 1000.0, 0.001, 0.25) : 0.025;
        lastTick_ = now;
        auto l = controller_->live;
        if (!l || !expanded()) return false;
        l->viewOn.store(true, std::memory_order_relaxed);
        const double rate = l->rate.load();
        if (!anReady_ || rate != anRate_) {
            anPre_.configure(rate, kSpecCols); anPost_.configure(rate, kSpecCols);
            anRate_ = rate; anReady_ = true;
            rdPre_ = l->pre.w.load(); rdPost_ = l->post.w.load();
        }
        const uint32_t blocks = l->blocks.load(std::memory_order_relaxed);
        const bool running = blocks != lastBlocks_;
        lastBlocks_ = blocks;
        if (running) { lastAudio_ = now; haveAudio_ = true; }
        if (running) {
            if (int n = l->pre.read(rdPre_, rdBuf_)) anPre_.push(rdBuf_.data(), n);
            if (int n = l->post.read(rdPost_, rdBuf_)) anPost_.push(rdBuf_.data(), n);
        } else if (haveAudio_ && now - lastAudio_ > 150) {   // transport stopped: let the spectrum fall away
            rdBuf_.assign(size_t(std::lround(rate * dt)) * 2, 0.0f);
            anPre_.push(rdBuf_.data(), int(rdBuf_.size() / 2)); anPost_.push(rdBuf_.data(), int(rdBuf_.size() / 2));
            if (now - lastAudio_ > 3000) haveAudio_ = false;
        }
        if (!haveAudio_ && !running) return false;
        anPre_.analyze(dt); anPost_.analyze(dt);
        // module curves: instant on the way out, ~120 ms back (meter ballistics)
        for (int b = 0; b < 5; ++b) {
            double t = 0.0;
            const double amt = phys(amountId(b));
            if (amt != 0.0 && norm(bp(b, mq5::pid::BandBypass)) < 0.5) {
                switch (mode(b)) {
                case 1: case 2: t = l->dynDb[size_t(b)].load(std::memory_order_relaxed); break;
                case 3: t = amt < 0 ? l->clipDb[size_t(b)].load(std::memory_order_relaxed) : l->declipDb[size_t(b)].load(std::memory_order_relaxed); break;
                default: break;
                }
            }
            if (!std::isfinite(t)) t = 0.0;
            double& d = modDb_[size_t(b)];
            d = std::fabs(t) > std::fabs(d) ? t : d + (t - d) * (1.0 - std::exp(-dt / 0.12));
            if (std::fabs(d) < 1e-3 && t == 0.0) d = 0.0;
        }
        return true;
    }
    // Shape of band b's dynamic stage over frequency (0..1): a bell at the band, or its shelf on B1/B5.
    double moduleShape(int b, double f) const {
        const double f0 = std::max(10.0, phys(bp(b, mq5::pid::Freq))), q = std::max(0.2, phys(bp(b, mq5::pid::Q)));
        if (mq5::bandHasShape(b)) {
            const double r = f / f0;
            return b == 0 ? 1.0 / (1.0 + r * r * r * r) : 1.0 / (1.0 + 1.0 / (r * r * r * r));
        }
        const double x = std::log2(f / f0);
        return std::exp(-x * x * q * 1.4);
    }

    // ---------------------------------------------------------------- display (white-phosphor CRT)
    static constexpr int kSpecCols = 480;
    void crtPath(G::GraphicsPath& p) { roundRect(p, G::RectF(X(kScrX0), YA(kScrY0), float((kScrX1 - kScrX0) * k()), float((kScrY1 - kScrY0) * k())), float(30 * k())); }
    void buildTube() {
        const float ox = std::floor(X(kScrX0)), oy = std::floor(YA(kScrY0));
        const int w = int(std::ceil(X(kScrX1) - ox)) + 1, h = int(std::ceil(YA(kScrY1) - oy)) + 1;
        if (w <= 0 || h <= 0) return;
        tube_ = std::make_unique<G::Bitmap>(w, h, PixelFormat32bppPARGB);
        G::Graphics t(tube_.get());
        t.SetSmoothingMode(G::SmoothingModeAntiAlias);
        t.TranslateTransform(-ox, -oy);
        G::GraphicsPath crt; crtPath(crt);
        const float step = std::max(2.0f, std::round(2.0f * float(k())));
        G::Pen sl(G::Color(20, 0, 0, 0), 1.0f);
        for (float y = YA(kScrY0); y < YA(kScrY1); y += step) t.DrawLine(&sl, X(kScrX0), y, X(kScrX1), y);
        G::PathGradientBrush vg(&crt);
        vg.SetCenterColor(G::Color(0, 0, 0, 0));
        G::Color edge(150, 0, 0, 0); int n = 1; vg.SetSurroundColors(&edge, &n);
        vg.SetFocusScales(0.86f, 0.62f);
        t.FillPath(&vg, &crt);
    }
    void drawAnalyzer(G::Graphics& g) {
        const float kk = float(k());
        const float x0 = X(kScrX0 + 30), x1 = X(kScrX1 - 30), y0 = YA(kScrY0 + 22), y1 = YA(kScrY1 - 26);
        const double range = mq5::kRangeList[std::clamp(controller_->local.view.rangeIdx, 0, 4)];
        auto fx = [&](double f) { return x0 + float((std::log10(f) - std::log10(20.0)) / 3.0) * (x1 - x0); };
        auto dy = [&](double db) { return y0 + (y1 - y0) * float(0.5 - std::clamp(db, -range * 1.12, range * 1.12) / (2 * range)); };
        const G::Color P(255, 226, 232, 240);
        G::GraphicsPath crt; crtPath(crt);
        G::Region crtRegion(&crt);
        g.SetClip(&crtRegion);
        // grid and scale
        G::Pen grid(withA(P, 26), 1.0f), zero(withA(P, 56), 1.0f);
        const wchar_t* fl[] = {L"20", L"50", L"100", L"200", L"500", L"1k", L"2k", L"5k", L"10k", L"20k"};
        const double fv[] = {20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000};
        for (int i = 0; i < 10; ++i) {
            const float x = fx(fv[i]);
            g.DrawLine(&grid, x, y0, x, y1);
            textAt(g, fl[i], {x - 20 * kk, y1 + 4 * kk, 40 * kk, 14 * kk}, fCrt_.get(), withA(P, 110));
        }
        for (int j = -2; j <= 2; ++j) {
            const double db = range * j / 2;
            g.DrawLine(j == 0 ? &zero : &grid, x0, dy(db), x1, dy(db));
            wchar_t t[16]; swprintf(t, 16, j == 0 ? L"0" : L"%+g", db);
            if (t[0] == L'-') t[0] = 0x2212;
            textAt(g, t, {x1 + 5 * kk, dy(db) - 7 * kk, 30 * kk, 14 * kk}, fCrt_.get(), withA(P, 110), G::StringAlignmentNear);
        }
        wchar_t rl[16]; swprintf(rl, 16, L"±%g dB", range);
        textAt(g, rl, {X(kScrX0 + 34), YA(kScrY0 + 5), 70 * kk, 15 * kk}, fCrtB_.get(), withA(P, 170), G::StringAlignmentNear);
        // spectrum: input (pre) as a faint field, output (post) brighter, 4.5 dB/oct tilt about 1 kHz, 0..-84 dBFS
        if (anReady_ && haveAudio_) {
            auto sy = [&](double db, double f) {
                const double t = db + 4.5 * std::log2(f / 1000.0);
                return y0 + (y1 - y0) * float(std::clamp(-t / 84.0, 0.0, 1.02));
            };
            auto spec = [&](const mq5::view::SpectrumAnalyzer& a, int fillA, int lineA) {
                const auto& d = a.displayDb();
                std::vector<G::PointF> pts;
                for (int c = 0; c < int(d.size()); ++c) {
                    const double f = a.freqAt(c);
                    if (f < 18 || f > 22000) continue;
                    pts.push_back({fx(f), sy(d[size_t(c)], f)});
                }
                if (pts.size() < 2) return;
                std::vector<G::PointF> poly = pts;
                poly.push_back({pts.back().X, y1 + 30 * kk}); poly.push_back({pts.front().X, y1 + 30 * kk});
                G::SolidBrush fb(withA(P, fillA)); g.FillPolygon(&fb, poly.data(), int(poly.size()));
                if (lineA > 0) { G::Pen lp(withA(P, lineA), std::max(1.0f, 1.0f * kk)); lp.SetLineJoin(G::LineJoinRound); g.DrawLines(&lp, pts.data(), int(pts.size())); }
            };
            spec(anPre_, 16, 34);
            spec(anPost_, 22, 96);
        }
        // EQ response from the actual coefficients (D13.1), plus the live dynamic stages
        const auto snap = snapshot();
        if (snap != curveFor_) { curveFor_ = snap; traces_ = mq5::view::eqResponse(snap, 48000.0, 360); }
        const auto& T = traces_;
        const bool split = T.crossfeed || [&] { for (size_t i = 0; i < T.dbL.size(); ++i) if (std::fabs(T.dbL[i] - T.dbR[i]) > 1e-3) return true; return false; }();
        std::array<bool, 5> act{};
        for (int b = 0; b < 5; ++b) act[size_t(b)] = mode(b) != 0 && phys(amountId(b)) != 0.0 && norm(bp(b, mq5::pid::BandBypass)) < 0.5;
        auto dynAt = [&](double f) { double s = 0; for (int b = 0; b < 5; ++b) if (act[size_t(b)]) s += modDb_[size_t(b)] * moduleShape(b, f); return s; };
        auto drawTrace = [&](const std::vector<double>& db, const G::Color& c, bool glowOn) {
            std::vector<G::PointF> pts;
            for (size_t i = 0; i < T.f.size(); ++i) if (T.f[i] >= 20 && T.f[i] <= 20000) pts.push_back({fx(T.f[i]), dy(db[i] + dynAt(T.f[i]))});
            if (pts.size() < 2) return;
            if (glowOn) {   // phosphor bloom
                G::Pen g1(withA(c, 22), 7.0f * kk), g2(withA(c, 50), 3.6f * kk);
                g1.SetLineJoin(G::LineJoinRound); g2.SetLineJoin(G::LineJoinRound);
                g.DrawLines(&g1, pts.data(), int(pts.size())); g.DrawLines(&g2, pts.data(), int(pts.size()));
            }
            G::Pen p(c, std::max(1.0f, 1.3f * kk)); p.SetLineJoin(G::LineJoinRound);
            g.DrawLines(&p, pts.data(), int(pts.size()));
        };
        if (!T.f.empty()) {
            if (split) { drawTrace(T.dbR, G::Color(255, 150, 156, 166), false); drawTrace(T.dbL, G::Color(255, 246, 248, 252), true); }
            else drawTrace(T.dbL, G::Color(255, 246, 248, 252), true);
        }
        // module curves, on top of the EQ curve: each dynamic band is its own curve in its colour, flat at 0 dB until the module acts
        for (int b = 0; b < 5; ++b) {
            if (!act[size_t(b)]) continue;
            const G::Color c = amountColor(b);
            // over the band's own region only (where its shape is above 3 %), so curves of different bands never stack
            std::vector<G::PointF> pts;
            for (int i = 0; i <= 300; ++i) {
                const double f = 20.0 * std::pow(1000.0, i / 300.0), sh = moduleShape(b, f);
                if (sh < 0.03) continue;
                pts.push_back({fx(f), dy(modDb_[size_t(b)] * sh)});
            }
            if (pts.size() < 2) continue;
            std::vector<G::PointF> poly = pts;
            poly.push_back({pts.back().X, dy(0)}); poly.push_back({pts.front().X, dy(0)});
            G::SolidBrush fb(withA(c, 54)); g.FillPolygon(&fb, poly.data(), int(poly.size()));
            G::Pen glow(withA(c, 60), 4.0f * kk); glow.SetLineJoin(G::LineJoinRound); g.DrawLines(&glow, pts.data(), int(pts.size()));
            G::Pen pen(withA(c, 240), std::max(1.2f, 2.0f * kk)); pen.SetLineJoin(G::LineJoinRound); g.DrawLines(&pen, pts.data(), int(pts.size()));
            // label above the band: name, mode and setting, in the module colour
            const float x = fx(std::clamp(phys(bp(b, mq5::pid::Freq)), 20.0, 20000.0));
            wchar_t t[64];
            if (mode(b) == 1) swprintf(t, 64, L"B%d PUMP %ls", b + 1, amountText(b).c_str());
            else swprintf(t, 64, L"B%d %ls", b + 1, amountText(b).c_str());
            for (wchar_t* q = t; *q; ++q) if (*q == L'-') *q = 0x2212;
            const float tw = 120 * kk, tx = std::clamp(x - tw / 2, x0, x1 - tw);
            textAt(g, t, {tx, y0 + 3 * kk, tw, 14 * kk}, fCrtB_.get(), withA(c, 235));
        }
        // tube: faint scan lines and a vignette towards the curved edges of the glass (cached per size)
        if (!tube_) buildTube();
        if (tube_) {
            g.SetInterpolationMode(G::InterpolationModeNearestNeighbor);
            g.DrawImage(tube_.get(), int(std::floor(X(kScrX0))), int(std::floor(YA(kScrY0))));
        }
        g.ResetClip();
    }
    G::Color accent(int b) const {
        const double v = phys(amountId(b));
        switch (mode(b)) {
        case 1: return kPump;
        case 2: return v > 0 ? kExpand : kComp;
        case 3: return v > 0 ? kDeclip : kClip;
        default: return G::Color(255, 226, 214, 186);
        }
    }
    static G::Color withA(const G::Color& c, int a) { return G::Color(BYTE(std::clamp(a, 0, 255)), c.GetR(), c.GetG(), c.GetB()); }
    static G::Color mix(const G::Color& c, const G::Color& d, double t) {
        auto m = [&](int x, int y) { return BYTE(std::lround(x + (y - x) * t)); };
        return G::Color(m(c.GetA(), d.GetA()), m(c.GetR(), d.GetR()), m(c.GetG(), d.GetG()), m(c.GetB(), d.GetB()));
    }
    // Flat band-bar drawing: neutral graphite surfaces, 1 px edges, the band colour only as an accent.
    const G::Color kBarFill = G::Color(240, 16, 16, 17), kField = G::Color(255, 34, 34, 36), kFieldHov = G::Color(255, 46, 46, 49);
    const G::Color kBarEdge = G::Color(46, 255, 255, 255), kTextHi = G::Color(255, 232, 234, 238), kTextLo = G::Color(255, 138, 140, 145);
    void chevron(G::Graphics& g, float cx, float cy, float s, bool up, const G::Color& c) {
        G::Pen p(c, std::max(1.0f, 1.4f * float(k()))); p.SetStartCap(G::LineCapRound); p.SetEndCap(G::LineCapRound); p.SetLineJoin(G::LineJoinRound);
        const float d = up ? -s : s;
        G::PointF pts[3] = {{cx - s, cy - d / 2}, {cx, cy + d / 2}, {cx + s, cy - d / 2}};
        g.DrawLines(&p, pts, 3);
    }
    void ovKnob(G::Graphics& g, const OvItem& it, const G::Color& ac, bool hov) {
        const float kk = float(k());
        const float cx = X(it.x + it.w / 2), cy = Y(it.y + 38), rad = 16 * kk;
        textAt(g, it.label, {X(it.x), Y(it.y), float(it.w) * kk, 16 * kk}, oSmall_.get(), hov ? kTextHi : kTextLo);
        const double v = norm(it.id);
        const bool bip = it.id % 100 == mq5::pid::Offset;
        G::Pen track(G::Color(255, 58, 58, 62), 2.6f * kk); track.SetStartCap(G::LineCapRound); track.SetEndCap(G::LineCapRound);
        g.DrawArc(&track, cx - rad, cy - rad, 2 * rad, 2 * rad, 135.0f, 270.0f);
        const float a0 = bip ? 270.0f : 135.0f, a1 = 135.0f + 270.0f * float(v);
        if (std::fabs(a1 - a0) > 0.5f) {
            G::Pen val(ac, 2.6f * kk); val.SetStartCap(G::LineCapRound); val.SetEndCap(G::LineCapRound);
            g.DrawArc(&val, cx - rad, cy - rad, 2 * rad, 2 * rad, std::min(a0, a1), std::fabs(a1 - a0));
        }
        const float cr = 11.5f * kk;
        G::SolidBrush body(hov ? kFieldHov : kField); g.FillEllipse(&body, cx - cr, cy - cr, 2 * cr, 2 * cr);
        const double ang = (135.0 + 270.0 * v) * 3.14159265358979 / 180.0;
        G::Pen ptr(kTextHi, 1.8f * kk); ptr.SetStartCap(G::LineCapRound); ptr.SetEndCap(G::LineCapRound);
        g.DrawLine(&ptr, cx + float(std::cos(ang)) * cr * 0.25f, cy + float(std::sin(ang)) * cr * 0.25f,
                   cx + float(std::cos(ang)) * cr * 0.95f, cy + float(std::sin(ang)) * cr * 0.95f);
        textAt(g, paramText(it.id), {X(it.x), Y(it.y + 58), float(it.w) * kk, 18 * kk}, oLabel_.get(), kTextHi);
    }
    void drawOverlay(G::Graphics& g) {
        double ox, oy, ow, oh;
        const auto items = overlayItems(ox, oy, ow, oh);
        const float kk = float(k());
        const G::Color ac = kWhite;                            // the bar is black and white
        const G::Color dotC = mode(overlay_) == 0 ? kWhite : amountColor(overlay_);   // except the band's curve colour
        const G::RectF pr(X(ox), Y(oy), float(ow) * kk, float(oh) * kk);
        // one soft shadow, flat translucent body, hairline edge
        for (int i = 3; i >= 1; --i) {
            const float gr = float(i) * 2.5f * kk;
            G::RectF sr(pr.X - gr, pr.Y - gr + 4 * kk, pr.Width + 2 * gr, pr.Height + 2 * gr);
            G::GraphicsPath sp; roundRect(sp, sr, 8 * kk + gr); G::SolidBrush sb(G::Color(BYTE(22 - 6 * i), 0, 0, 0)); g.FillPath(&sb, &sp);
        }
        G::GraphicsPath body; roundRect(body, pr, 8 * kk);
        G::SolidBrush fill(kBarFill); g.FillPath(&fill, &body);
        G::Pen edge(kBarEdge, std::max(1.0f, 1.0f * kk)); g.DrawPath(&edge, &body);
        // dividers between groups
        auto divider = [&](double xd) { G::Pen dp(G::Color(30, 255, 255, 255), std::max(1.0f, 1.0f * kk)); g.DrawLine(&dp, X(xd), Y(oy + 16), X(xd), Y(oy + oh - 16)); };
        divider(ox + kOvPad + 156 + 7);
        double lastDrop = 0;
        for (const auto& it : items) if (it.kind == Hit::OvDrop) lastDrop = it.x + it.w;
        for (const auto& it : items) if (it.kind == Hit::OvKnob) { divider(lastDrop + 7); break; }
        const OvItem* menuField = nullptr;
        for (size_t i = 0; i < items.size(); ++i) {
            const auto& it = items[i];
            const bool hov = int(i) == ovHover_;
            const G::RectF r(X(it.x), Y(it.y), float(it.w) * kk, float(it.h) * kk);
            switch (it.kind) {
            case Hit::None: {   // band name with its colour dot
                G::SolidBrush dot(dotC); g.FillEllipse(&dot, r.X + 6 * kk, r.Y + r.Height / 2 - 3.5f * kk, 7 * kk, 7 * kk);
                wchar_t band[16]; swprintf(band, 16, L"Band %d", overlay_ + 1);
                textAt(g, band, {r.X + 16 * kk, r.Y, r.Width - 16 * kk, r.Height}, oValue_.get(), kTextHi, G::StringAlignmentNear);
                std::wstring mname = kModeNames[mode(overlay_)];
                if (mode(overlay_) == 2 && phys(amountId(overlay_)) > 0) mname = L"EXPAND";
                if (mode(overlay_) == 3 && phys(amountId(overlay_)) > 0) mname = L"DECLIP";
                textAt(g, mname, {r.X - 24 * kk, Y(oy + 10), r.Width + 48 * kk, 16 * kk}, oSmall_.get(), ac);
                break;
            }
            case Hit::OvPrev: case Hit::OvNext: {
                if (hov) { G::GraphicsPath hp; roundRect(hp, r, 5 * kk); G::SolidBrush hb(kFieldHov); g.FillPath(&hb, &hp); }
                G::Pen p(hov ? kTextHi : kTextLo, std::max(1.0f, 1.5f * kk)); p.SetStartCap(G::LineCapRound); p.SetEndCap(G::LineCapRound);
                const float cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2, s = 3.5f * kk, d = it.kind == Hit::OvPrev ? s : -s;
                G::PointF pts[3] = {{cx + d / 2, cy - s}, {cx - d / 2, cy}, {cx + d / 2, cy + s}};
                g.DrawLines(&p, pts, 3);
                break;
            }
            case Hit::OvToggle: {   // band power, lit in the band colour while the band is active
                const bool active = norm(it.id) < 0.5;
                G::GraphicsPath bpth; roundRect(bpth, r, 5 * kk); G::SolidBrush bb(hov ? kFieldHov : kField); g.FillPath(&bb, &bpth);
                const float cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2, ir = 6 * kk;
                G::Pen pp(active ? ac : kTextLo, std::max(1.0f, 1.6f * kk)); pp.SetStartCap(G::LineCapRound); pp.SetEndCap(G::LineCapRound);
                g.DrawArc(&pp, cx - ir, cy - ir + kk, 2 * ir, 2 * ir, -50.0f, 280.0f);
                g.DrawLine(&pp, cx, cy - ir - kk, cx, cy + kk);
                break;
            }
            case Hit::OvDrop: {
                textAt(g, it.label, {r.X + 2 * kk, Y(oy + 10), r.Width, 16 * kk}, oSmall_.get(), kTextLo, G::StringAlignmentNear);
                const bool open = menuId_ == it.id;
                G::GraphicsPath fp; roundRect(fp, r, 5 * kk);
                G::SolidBrush fb(hov || open ? kFieldHov : kField); g.FillPath(&fb, &fp);
                if (open) { G::Pen op(withA(ac, 200), std::max(1.0f, 1.0f * kk)); g.DrawPath(&op, &fp); }
                textAt(g, segLabel(it.id, mq5::maps::discrete(norm(it.id), it.count), it.count), {r.X + 9 * kk, r.Y, r.Width - 26 * kk, r.Height},
                       oLabel_.get(), kTextHi, G::StringAlignmentNear);
                chevron(g, r.X + r.Width - 12 * kk, r.Y + r.Height / 2, 3.2f * kk, open, kTextLo);
                if (open) menuField = &it;
                break;
            }
            case Hit::OvKnob: ovKnob(g, it, ac, hov); break;
            case Hit::OvClose: {
                if (hov) { G::GraphicsPath hp; roundRect(hp, r, 5 * kk); G::SolidBrush hb(kFieldHov); g.FillPath(&hb, &hp); }
                const float cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2, x = 4.2f * kk;
                G::Pen xp(hov ? kTextHi : kTextLo, std::max(1.0f, 1.5f * kk)); xp.SetStartCap(G::LineCapRound); xp.SetEndCap(G::LineCapRound);
                g.DrawLine(&xp, cx - x, cy - x, cx + x, cy + x); g.DrawLine(&xp, cx - x, cy + x, cx + x, cy - x);
                break;
            }
            default: break;
            }
        }
        // open menu, drawn last
        if (menuField) {
            double mx = 1e9, my = 1e9, mx2 = -1e9, my2 = -1e9;   // menu rows can sit above the hardware (negative y)
            for (const auto& it : items) if (it.kind == Hit::OvMenu) { mx = std::min(mx, it.x); my = std::min(my, it.y); mx2 = std::max(mx2, it.x + it.w); my2 = std::max(my2, it.y + it.h); }
            const G::RectF mr(X(mx), Y(my - 4), float(mx2 - mx) * kk, float(my2 - my + 8) * kk);
            for (int i = 3; i >= 1; --i) {
                const float gr = float(i) * 2.5f * kk;
                G::RectF sr(mr.X - gr, mr.Y - gr + 4 * kk, mr.Width + 2 * gr, mr.Height + 2 * gr);
                G::GraphicsPath sp; roundRect(sp, sr, 7 * kk + gr); G::SolidBrush sb(G::Color(BYTE(30 - 8 * i), 0, 0, 0)); g.FillPath(&sb, &sp);
            }
            G::GraphicsPath mp; roundRect(mp, mr, 7 * kk);
            G::SolidBrush mb(G::Color(250, 26, 26, 28)); g.FillPath(&mb, &mp);
            G::Pen me(kBarEdge, std::max(1.0f, 1.0f * kk)); g.DrawPath(&me, &mp);
            const int cur = mq5::maps::discrete(norm(menuField->id), menuField->count);
            for (size_t i = 0; i < items.size(); ++i) {
                const auto& it = items[i];
                if (it.kind != Hit::OvMenu) continue;
                const G::RectF r(X(it.x + 4), Y(it.y), float(it.w - 8) * kk, float(it.h) * kk);
                if (int(i) == ovHover_) { G::GraphicsPath hp; roundRect(hp, r, 4 * kk); G::SolidBrush hb(G::Color(255, 48, 48, 52)); g.FillPath(&hb, &hp); }
                const bool sel = it.index == cur;
                if (sel) {   // check mark in the band colour
                    G::Pen cp(ac, std::max(1.0f, 1.6f * kk)); cp.SetStartCap(G::LineCapRound); cp.SetEndCap(G::LineCapRound);
                    const float cx = r.X + 10 * kk, cy = r.Y + r.Height / 2;
                    G::PointF pts[3] = {{cx - 3.5f * kk, cy}, {cx - kk, cy + 2.8f * kk}, {cx + 4 * kk, cy - 3 * kk}};
                    g.DrawLines(&cp, pts, 3);
                }
                textAt(g, segLabel(it.id, it.index, it.count), {r.X + 22 * kk, r.Y, r.Width - 24 * kk, r.Height}, oLabel_.get(),
                       sel ? ac : kTextHi, G::StringAlignmentNear);
            }
        }
    }
    // Overlay with a short fade and 6-unit rise while it opens (ovAnim_ 0 -> 1 on the 30 Hz timer).
    void drawOverlayAnimated(G::Graphics& g, int w, int h) {
        if (ovAnim_ >= 1.0) { drawOverlay(g); return; }
        const double e = 1.0 - (1.0 - ovAnim_) * (1.0 - ovAnim_);
        G::Bitmap layer(w, h, PixelFormat32bppPARGB);
        {
            G::Graphics lg(&layer);
            lg.SetSmoothingMode(G::SmoothingModeAntiAlias);
            lg.SetTextRenderingHint(G::TextRenderingHintAntiAliasGridFit);
            lg.TranslateTransform(0.0f, float((1.0 - e) * 4.0 * k()));
            drawOverlay(lg);
        }
        G::ColorMatrix cm = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, G::REAL(e), 0}, {0, 0, 0, 0, 1}}};
        G::ImageAttributes ia; ia.SetColorMatrix(&cm);
        g.DrawImage(&layer, G::Rect(0, 0, w, h), 0, 0, w, h, G::UnitPixel, &ia);
    }
    // The hardware layer (background, knobs, scales, strip) is cached and redrawn only when something on it changes;
    // live display updates (spectrum, module curves) redraw just the display and the band bar on top of it.
    void paint(G::Graphics& g, int w, int h) {
        if (!panel_ || int(panel_->GetWidth()) != w || int(panel_->GetHeight()) != h) {
            panel_ = std::make_unique<G::Bitmap>(w, h, PixelFormat32bppPARGB); panelDirty_ = true;
        }
        if (panelDirty_) {
            G::Graphics pg(panel_.get());
            paintPanel(pg, w, h);
            panelDirty_ = false;
        }
        g.SetCompositingMode(G::CompositingModeSourceCopy);
        g.SetInterpolationMode(G::InterpolationModeNearestNeighbor);
        g.DrawImage(panel_.get(), 0, 0, w, h);
        g.SetCompositingMode(G::CompositingModeSourceOver);
        g.SetSmoothingMode(G::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(G::TextRenderingHintAntiAliasGridFit);
        if (!bg_) return;
        if (expanded()) drawAnalyzer(g);
        if (overlay_ >= 0) drawOverlayAnimated(g, w, h);
    }
    void paintPanel(G::Graphics& g, int w, int h) {
        g.SetSmoothingMode(G::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(G::TextRenderingHintAntiAliasGridFit);
        g.SetInterpolationMode(G::InterpolationModeNearestNeighbor);
        if (bg_) {
            const int sy = expanded() ? 0 : int(std::lround(kTop * k()));
            g.DrawImage(bg_.get(), G::Rect(0, 0, w, h), 0, sy, w, h, G::UnitPixel);
        } else {
            G::SolidBrush b(G::Color(255, 10, 10, 11)); g.FillRectangle(&b, 0, 0, w, h);
            textAt(g, L"MQ-5: interface images could not be loaded", G::RectF(0, 0, float(w), float(h)), fBold_.get(), kIvory);
            return;
        }
        using namespace mq5::pid;
        for (int b = 0; b < 5; ++b) {
            const double cx = kCols[b];
            const bool byp = norm(bp(b, BandBypass)) >= 0.5;
            const G::Color ink = byp ? kDimIvory : kIvory;
            drawScales(g, b, ink);
            drawStrip(g, amt_, norm(amountId(b)), cx, kRowAmt);
            drawStrip(g, frq_, norm(bp(b, Freq)), cx, kRowFrq);
            drawStrip(g, q_, norm(bp(b, Q)), cx, kRowQ);
            drawStrip(g, sel_, mode(b) / 3.0, cx - (mq5::bandHasShape(b) ? 26 : 0), kRowSel);
            if (mq5::bandHasShape(b)) drawStrip(g, lever_, norm(bp(b, Shape)), cx + kLeverDx, kRowSel);
            if (byp) textAt(g, L"OFF", RH(cx + 44, kRowName, 30, 12), fEnd_.get(), kIvory);
            // the settings button carries the band's mode
            wchar_t bl[32]; swprintf(bl, 32, L"%ls SETTINGS", kModeNames[mode(b)]);
            textAt(g, bl, RH(cx, kRowBtn, 124, 20), fBtn_.get(), overlay_ == b ? kWhite : ink);
            if (overlay_ == b) {
                G::GraphicsPath p; roundRect(p, RH(cx, kRowBtn, 128, 24), float(3 * k()));
                G::Pen pe(G::Color(150, 240, 244, 250), float(std::max(1.0, 1.2 * k()))); g.DrawPath(&pe, &p);
            }
            // active mode: a short printed bar under its selector label
            const double sx = cx - (mq5::bandHasShape(b) ? 26 : 0);
            const double a = (-60 + 40 * mode(b)) * kPi / 180.0;
            const double lx = sx + 30 * std::sin(a) * 1.6, ly = kRowSel - (22 * std::cos(a) - 2);
            G::Pen u(ink, float(std::max(1.0, 1.4 * k())));
            g.DrawLine(&u, X(lx - 9), Y(ly + 6), X(lx + 9), Y(ly + 6));
        }
        for (auto [id, x] : {std::pair<ParamID, double>{Input, kInX}, {Output, kOutX}}) {
            std::vector<std::pair<double, std::wstring>> m{{0.0, L"−"}, {0.5, L"0"}, {1.0, L"+"}};
            std::vector<double> minor; for (int j = 1; j < 8; ++j) if (j != 4) minor.push_back(j / 8.0);
            drawScale(g, x, kRowGlobal, kDIo, m, minor, kIvory, fIo_.get(), kDIo / 2 + 11);
            drawStrip(g, io_, norm(id), x, kRowGlobal);
        }
        // Input/Output: a value tag floats above the trim while hovered or dragged (they have no numbered scale).
        for (auto [id, x] : {std::pair<ParamID, double>{Input, kInX}, {Output, kOutX}})
            if ((gesture_ && gestureId_ == id) || hover_ == id) {
                const G::RectF r = RH(x, kRowGlobal - 40, 62, 16);
                G::GraphicsPath p; roundRect(p, r, float(4 * k()));
                G::SolidBrush b(G::Color(235, 8, 8, 9)); g.FillPath(&b, &p);
                textAt(g, paramText(id), r, fRead_.get(), kWhite);
            }
        const auto& L = controller_->local;
        lamp(g, stripX(Btn::AutoGain), stripW(Btn::AutoGain), kLamp, norm(AutoGain) >= 0.5);
        lamp(g, stripX(Btn::Bypass), stripW(Btn::Bypass), kLamp, norm(Bypass) >= 0.5);
        lamp(g, stripX(Btn::A), stripW(Btn::A), kLamp, L.activeBank == 0);
        lamp(g, stripX(Btn::B), stripW(Btn::B), kLamp, L.activeBank == 1);
        lamp(g, stripX(Btn::Copy), stripW(Btn::Copy), kLamp, copiedFlash_ > 0);
        lamp(g, stripX(Btn::Spectrum), stripW(Btn::Spectrum), kLamp, expanded());
        // preset window
        std::wstring pname = L"Init (neutral)";
        if (preset_ > 0 && preset_ <= int(presets_.size())) pname = widen(presets_[size_t(preset_ - 1)].name);
        const auto snap = snapshot();
        const auto& ref = preset_ == 0 ? mq5::defaultSound().norm : presets_[size_t(preset_ - 1)].sound.norm;
        if (snap != ref) pname += L" *";
        textAt(g, L"‹", RH(762, kRowGlobal, 14, 20), fBold_.get(), kDimIvory);
        textAt(g, L"›", RH(918, kRowGlobal, 14, 20), fBold_.get(), kDimIvory);
        textAt(g, pname, RH(840, kRowGlobal, 150, 20), fRead_.get(), kIvory);
    }
    void onPaint() {
        PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd_, &ps);
        RECT cr; GetClientRect(hwnd_, &cr);
        const int w = std::max<LONG>(1, cr.right), h = std::max<LONG>(1, cr.bottom);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
        HGDIOBJ ob = SelectObject(mem, bmp);
        { G::Graphics g(mem); paint(g, w, h); }
        BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(hwnd_, &ps);
    }
    void onTimer() {
        bool changed = false;
        const auto s = snapshot();
        if (s != polled_) { polled_ = s; changed = true; }
        const auto& L = controller_->local;
        if (L.view.spectrumVisible != polledView_.spectrumVisible || L.view.scale != polledView_.scale) {
            polledView_ = L.view; applySize();   // project state reloaded with another view
            return;
        }
        if (L.view.rangeIdx != polledView_.rangeIdx || L.activeBank != polledBank_) { polledView_ = L.view; polledBank_ = L.activeBank; changed = true; }
        if (copiedFlash_ > 0 && --copiedFlash_ == 0) changed = true;
        if (overlay_ >= 0 && ovAnim_ < 1.0) { ovAnim_ = std::min(1.0, ovAnim_ + 0.16); changed = true; }
        const bool live = updateLive();
        if (changed) invalidate();
        else if (live) invalidateLive();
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
    static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto* self = reinterpret_cast<Editor*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (!self) return DefWindowProcW(h, msg, wp, lp);
        switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: self->onPaint(); return 0;
        case WM_TIMER: if (wp == kTimerId) self->onTimer(); return 0;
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
        case WM_MOUSEMOVE: self->onMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), wp); return 0;
        case WM_LBUTTONUP: self->onUp(); return 0;
        case WM_MOUSELEAVE: if (self->hover_) { self->hover_ = 0; self->invalidate(); } return 0;
        case WM_CAPTURECHANGED: self->endGesture(); return 0;
        case WM_MOUSEWHEEL: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}; ScreenToClient(h, &p);
            self->onWheel(p.x, p.y, GET_WHEEL_DELTA_WPARAM(wp), GET_KEYSTATE_WPARAM(wp));
            return 0;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE && self->menuId_) { self->menuId_ = 0; self->invalidate(); return 0; }
            if (wp == VK_ESCAPE && self->overlay_ >= 0) { self->overlay_ = -1; self->invalidate(); return 0; }
            break;
        case WM_GETDLGCODE: return DLGC_WANTALLKEYS;
        default: break;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }

    IPtr<Controller> controller_;
    HWND hwnd_ = nullptr;
    float hostScale_ = 1.0f;
    bool haveAssets_ = false;
    std::unique_ptr<G::Bitmap> bg_;
    ScaledStrip amt_, frq_, q_, io_, sel_, lever_;
    std::unique_ptr<G::Font> fSmall_, fRead_, fBold_, fTitle_, oLabel_, oValue_, oTitle_, oSmall_;
    std::unique_ptr<G::Font> fScale_, fEnd_, fIo_, fBtn_, fCrt_, fCrtB_;
    std::unique_ptr<G::Bitmap> tube_, panel_;
    bool panelDirty_ = true;   // scan lines + vignette of the display at the current size
    // live display (spectrum and module curves)
    mq5::view::SpectrumAnalyzer anPre_, anPost_;
    bool anReady_ = false; double anRate_ = 0; uint32_t rdPre_ = 0, rdPost_ = 0, lastBlocks_ = 0;
    DWORD lastTick_ = 0, lastAudio_ = 0; bool haveAudio_ = false;
    std::vector<float> rdBuf_;
    std::array<double, 5> modDb_{};
    ParamID hover_ = 0;
    int ovHover_ = -1;
    ParamID menuId_ = 0;
    HWND edit_ = nullptr; ParamID editId_ = 0; WNDPROC editOrig_ = nullptr; HFONT editFont_ = nullptr; HBRUSH editBrush_ = nullptr;
    double ovAnim_ = 1.0;
    bool gesture_ = false, dragHorizontal_ = false; ParamID gestureId_ = 0; int dragStart_ = 0; double dragValue_ = 0;
    int overlay_ = -1, preset_ = 0, copiedFlash_ = 0, polledBank_ = 0;
    std::vector<mq5::Preset> presets_ = mq5::factoryPresets();
    std::array<double, mq5::kParamCount> curveFor_{}, polled_{};
    mq5::view::Traces traces_;
    mq5::ViewState polledView_ = controller_->local.view;
};
} // namespace

IPlugView* createEditorView(Controller* controller) { return controller ? new Editor(controller) : nullptr; }
} // namespace mq5vst

#else
namespace mq5vst {
Steinberg::IPlugView* createEditorView(Controller*) { return nullptr; }
} // namespace mq5vst
#endif
