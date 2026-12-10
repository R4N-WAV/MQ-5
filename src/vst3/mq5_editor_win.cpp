// MQ-5 editor for Windows.
//
// The panel is the D14 "midnight" hardware scene rendered in Blender (ui/blender/export_assets.py):
//   bg.png            static hardware, no moving parts (asset scale R px per design unit)
//   knob_*.png        dial filmstrips, 181 frames over -135..+135 degrees, square cells centred on the dial
//   sel.png           mode selector, 4 frames;  lever.png  shape toggle, 2 frames
// The PNGs are embedded as RCDATA, decoded with GDI+ and rescaled lazily to the current size.
// Everything that changes is drawn live on top: readouts, EQ display, lamps, settings overlay.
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
#include "view/response.h"
#include "vst3/mq5_controller.h"
#include "vst3/mq5_ui_resources.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
namespace G = Gdiplus;

namespace mq5vst {
namespace {

// ------------------------------------------------------------------ design geometry (ui/blender/mq5_scene.py)
constexpr double kDesignW = 1200, kHw = 560, kTop = 370;           // design units (1 unit = 1 px at "100 %")
constexpr double kAssetScale = 1.25;                                 // export_assets.py R
constexpr double kBaseScale = 0.75;                                  // design units -> logical px at view.scale 1
constexpr double kCols[5] = {136, 368, 600, 832, 1064};
constexpr double kRowSel = 34, kRowAmt = 121, kRowFrq = 253, kRowQ = 369, kRowBtn = 447, kRowGlobal = 516;
constexpr double kDAmt = 100, kDFrq = 86, kDQ = 78, kDIo = 40;
constexpr double kScrX0 = 76, kScrY0 = 23, kScrX1 = 1124, kScrY1 = 347;  // analyzer glass (expanded view)
constexpr double kUserScales[4] = {0.8, 1.0, 1.2, 1.4};
constexpr UINT_PTR kTimerId = 1;
constexpr const wchar_t* kClassName = L"R4N_MQ5_EditorWindow";

const G::Color kIvory(255, 236, 226, 205), kDimIvory(255, 150, 144, 132), kWhite(255, 240, 242, 245);
const G::Color kPump(255, 255, 170, 60), kComp(255, 96, 182, 255), kExpand(255, 125, 220, 140);
const G::Color kClip(255, 255, 104, 104), kDeclip(255, 190, 140, 255), kLamp(255, 255, 168, 64), kRed(255, 240, 80, 70);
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
enum class Hit { None, Dial, Selector, SelectorLabel, Lever, Settings, Button, Preset, Range, OvSeg, OvToggle, OvKnob, OvClose, OvPanel };
enum class Btn { AutoGain, Bypass, A, B, Copy, Scale, Spectrum };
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
        SetTimer(hwnd_, kTimerId, 33, nullptr);
        return CPluginView::attached(parent, type);
    }
    tresult PLUGIN_API removed() SMTG_OVERRIDE {
        if (hwnd_) {
            KillTimer(hwnd_, kTimerId);
            if (gesture_) endGesture();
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
    ~Editor() override = default;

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
        fSmall_.reset(); fRead_.reset(); fBold_.reset(); fTitle_.reset(); oLabel_.reset(); oValue_.reset(); oTitle_.reset();
    }
    void fonts() {
        G::FontFamily fam(L"Segoe UI");
        const G::FontFamily* use = fam.GetLastStatus() == G::Ok ? &fam : G::FontFamily::GenericSansSerif();
        auto mk = [&](double px, int style) { return std::make_unique<G::Font>(use, G::REAL(std::max(5.0, px * k())), style, G::UnitPixel); };
        fSmall_ = mk(9.0, G::FontStyleRegular); fRead_ = mk(9.5, G::FontStyleBold);
        fBold_ = mk(11.0, G::FontStyleBold); fTitle_ = mk(13.0, G::FontStyleBold);
        oLabel_ = mk(12.5, G::FontStyleRegular); oValue_ = mk(12.5, G::FontStyleBold); oTitle_ = mk(17.0, G::FontStyleBold);
    }
    void invalidate() { if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }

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
        case 2: if (v == 0.0) swprintf(t, 48, L"Idle"); else swprintf(t, 48, v < 0 ? L"COMP %.0f%%" : L"EXP %.0f%%", std::fabs(v)); break;
        default: if (v == 0.0) swprintf(t, 48, L"Idle"); else swprintf(t, 48, v < 0 ? L"CLIP %.0f%%" : L"DECLIP %.0f%%", std::fabs(v)); break;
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

    // ---------------------------------------------------------------- overlay layout (design units, hardware coords)
    // A floating panel anchored above the band's SETTINGS button: header (band, mode, power, close), pill selectors
    // for discrete settings, then a row of small rotary knobs for continuous ones.
    static constexpr double kOvW = 372, kOvPad = 16, kOvRow = 36, kOvKnobCell = 96, kOvPointer = 10;
    std::vector<OvItem> overlayItems(double& ox, double& oy, double& ow, double& oh) const {
        using namespace mq5::pid;
        std::vector<OvItem> v;
        const int b = overlay_;
        ow = kOvW; ox = std::clamp(kCols[b] - ow / 2, 16.0, kDesignW - 16 - ow);
        // lay out relative to oy = 0, then move the whole panel so it ends just above the SETTINGS button
        double y = 52;
        const double tx = ox + 96, tw = ow - 96 - kOvPad;
        auto seg = [&](const wchar_t* label, ParamID id, int count) {
            v.push_back({Hit::None, id, ox + kOvPad, y, 76, 26, 0, 0, label});
            for (int i = 0; i < count; ++i) v.push_back({Hit::OvSeg, id, tx + tw * i / count, y, tw / count, 26, i, count, L""});
            y += kOvRow;
        };
        seg(L"Channel", bp(b, Channel), 5);
        if (mq5::bandHasShape(b)) { seg(L"Shape", bp(b, Shape), 2); seg(L"Slope", bp(b, Slope), 4); }
        std::vector<std::pair<const wchar_t*, ParamID>> knobs;
        switch (mode(b)) {
        case 1: seg(L"Rate", bp(b, Rate), 7); seg(L"Timing", bp(b, Timing), 3);
                knobs = {{L"Attack", bp(b, Attack)}, {L"Release", bp(b, Release)}, {L"Offset", bp(b, Offset)}}; break;
        case 2: knobs = {{L"Makeup", bp(b, Makeup)}}; break;
        case 3: knobs = {{L"Softness", bp(b, Softness)}, {L"Containment", bp(b, Containment)}}; break;
        default: break;
        }
        if (!knobs.empty()) {
            y += 4;
            const double x0 = ox + (ow - kOvKnobCell * double(knobs.size())) / 2;
            for (size_t i = 0; i < knobs.size(); ++i)
                v.push_back({Hit::OvKnob, knobs[i].second, x0 + kOvKnobCell * double(i), y, kOvKnobCell, 96, 0, 0, knobs[i].first});
            y += 100;
        }
        oh = y + 6;
        oy = kRowBtn - 12 - kOvPointer - oh;
        for (auto& it : v) it.y += oy;
        v.push_back({Hit::OvToggle, bp(b, BandBypass), ox + ow - 76, oy + 10, 26, 26, 0, 0, L"power"});
        v.push_back({Hit::OvClose, 0, ox + ow - 42, oy + 10, 26, 26, 0, 0, L"close"});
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
            for (size_t i = 0; i < items.size(); ++i) {
                const auto& it = items[i];
                if (it.kind != Hit::None && x >= it.x && x < it.x + it.w && y >= it.y && y < it.y + it.h) {
                    t.kind = it.kind; t.id = it.id; t.index = it.index; t.count = it.count; t.item = int(i); return t;
                }
            }
            if (x >= ox && x < ox + ow && y >= oy && y < oy + oh + kOvPointer) { t.kind = Hit::OvPanel; return t; }
            t.kind = Hit::OvClose; return t;   // click outside closes the overlay
        }
        if (expanded() && yAbs >= kScrY0 && yAbs < kScrY0 + 22 && x >= kScrX0 && x < kScrX0 + 70) { t.kind = Hit::Range; return t; }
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
            if (mq5::bandHasShape(b) && std::fabs(x - (cx + 46)) < 10 && std::fabs(y - kRowSel) < 26) { t.kind = Hit::Lever; t.band = b; t.id = bp(b, Shape); return t; }
            if (std::fabs(x - cx) < 64 && std::fabs(y - kRowBtn) < 12) { t.kind = Hit::Settings; t.band = b; return t; }
        }
        const double gy = kRowGlobal;
        if (sqr(x - 188) + sqr(y - gy) <= sqr(26)) { t.kind = Hit::Dial; t.id = Input; return t; }
        if (sqr(x - 252) + sqr(y - gy) <= sqr(26)) { t.kind = Hit::Dial; t.id = Output; return t; }
        struct B { Btn b; double x, w; } btns[] = {{Btn::AutoGain, 340, 70}, {Btn::Bypass, 420, 70}, {Btn::A, 474, 26}, {Btn::B, 506, 26},
                                                    {Btn::Copy, 548, 44}, {Btn::Scale, 1012, 52}, {Btn::Spectrum, 1104, 92}};
        for (const auto& bb : btns)
            if (std::fabs(x - bb.x) < bb.w / 2 && std::fabs(y - gy) < 11) { t.kind = Hit::Button; t.btn = bb.b; return t; }
        if (std::fabs(x - 840) < 90 && std::fabs(y - gy) < 11) { t.kind = Hit::Preset; t.index = x < 840 ? -1 : 1; return t; }
        return t;
    }

    // ---------------------------------------------------------------- input
    void onDown(int px, int py, WPARAM keys, bool dbl) {
        SetFocus(hwnd_);
        const Target t = hit(px, py);
        switch (t.kind) {
        case Hit::Dial: case Hit::OvKnob:
            if (dbl || (keys & MK_CONTROL)) { setOnce(t.id, defaultNorm(t.id)); return; }
            beginGesture(t.id); dragHorizontal_ = false;
            dragStart_ = dragHorizontal_ ? px : py; dragValue_ = norm(t.id);
            SetCapture(hwnd_);
            return;
        case Hit::Selector: setOnce(t.id, double((mode(t.band) + 1) % 4) / 3.0); return;
        case Hit::SelectorLabel: setOnce(t.id, double(t.index) / 3.0); return;
        case Hit::Lever: case Hit::OvToggle: setOnce(t.id, norm(t.id) >= 0.5 ? 0.0 : 1.0); return;
        case Hit::OvSeg: setOnce(t.id, t.count > 1 ? double(t.index) / (t.count - 1) : 0.0); return;
        case Hit::Settings: overlay_ = overlay_ == t.band ? -1 : t.band; ovAnim_ = 0; invalidate(); return;
        case Hit::OvClose: overlay_ = -1; invalidate(); return;
        case Hit::Range: view().rangeIdx = (view().rangeIdx + 1) % 5; invalidate(); return;
        case Hit::Preset: stepPreset(t.index); return;
        case Hit::Button: pressButton(t.btn); return;
        default: return;
        }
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
        const double perPx = ((keys & MK_SHIFT) ? 1.0 / 1500.0 : 1.0 / 240.0) / (k() / kBaseScale);
        const double d = dragHorizontal_ ? (px - dragStart_) * 1.4 : (dragStart_ - py);
        perform(gestureId_, dragValue_ + d * perPx);
    }
    void onUp() { if (gesture_) { ReleaseCapture(); endGesture(); } }
    void onWheel(int px, int py, int delta, WPARAM keys) {
        const Target t = hit(px, py);
        const int notches = delta / WHEEL_DELTA != 0 ? delta / WHEEL_DELTA : (delta > 0 ? 1 : -1);
        if (t.kind == Hit::Dial || t.kind == Hit::OvKnob) {
            const int s = steps(t.id);
            setOnce(t.id, norm(t.id) + notches * (s > 0 ? 1.0 / s : ((keys & MK_SHIFT) ? 0.002 : 0.02)));
        } else if (t.kind == Hit::Selector || t.kind == Hit::SelectorLabel) {
            setOnce(t.id, double(std::clamp(mode(t.band) + (notches > 0 ? 1 : -1), 0, 3)) / 3.0);
        }
    }

    // ---------------------------------------------------------------- painting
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
        G::SolidBrush tint(G::Color(46, c.GetR(), c.GetG(), c.GetB())); g.FillPath(&tint, &p);
        G::Pen edge(G::Color(170, c.GetR(), c.GetG(), c.GetB()), float(std::max(1.0, 1.2 * k()))); g.DrawPath(&edge, &p);
        G::SolidBrush dot(c);
        const float d = float(4.5 * k());
        g.FillEllipse(&dot, r.X + float(5 * k()), r.Y + r.Height / 2 - d / 2, d, d);
    }
    void drawAnalyzer(G::Graphics& g) {
        const float x0 = X(kScrX0 + 6), x1 = X(kScrX1 - 6), y0 = YA(kScrY0 + 8), y1 = YA(kScrY1 - 22);
        const double range = mq5::kRangeList[std::clamp(controller_->local.view.rangeIdx, 0, 4)];
        auto fx = [&](double f) { return x0 + float((std::log10(f) - std::log10(20.0)) / 3.0) * (x1 - x0); };
        auto dy = [&](double db) { return y0 + (y1 - y0) * float(0.5 - std::clamp(db, -range * 1.08, range * 1.08) / (2 * range)); };
        G::Pen grid(G::Color(34, 200, 210, 230), 1.0f), zero(G::Color(70, 200, 210, 230), 1.0f);
        const wchar_t* fl[] = {L"20", L"50", L"100", L"200", L"500", L"1k", L"2k", L"5k", L"10k", L"20k"};
        const double fv[] = {20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000};
        for (int i = 0; i < 10; ++i) {
            const float x = fx(fv[i]);
            g.DrawLine(&grid, x, y0, x, y1);
            textAt(g, fl[i], {x - float(20 * k()), y1 + float(2 * k()), float(40 * k()), float(16 * k())}, fSmall_.get(), kDimIvory);
        }
        for (int j = -2; j <= 2; ++j) {
            const double db = range * j / 2;
            g.DrawLine(j == 0 ? &zero : &grid, x0, dy(db), x1, dy(db));
            wchar_t t[16]; swprintf(t, 16, j == 0 ? L"0" : L"%+g", db);
            textAt(g, t, {x1 - float(40 * k()), dy(db) - float(16 * k()), float(38 * k()), float(14 * k())}, fSmall_.get(), kDimIvory, G::StringAlignmentFar);
        }
        wchar_t rl[16]; swprintf(rl, 16, L"±%g dB", range);
        textAt(g, rl, {X(kScrX0 + 8), YA(kScrY0 + 4), float(70 * k()), float(16 * k())}, fBold_.get(), kWhite, G::StringAlignmentNear);
        g.SetClip(G::RectF(x0, y0, x1 - x0, y1 - y0));
        // EQ response from the actual coefficients (D13.1); dynamic stages are drawn as labels.
        const auto snap = snapshot();
        if (snap != curveFor_) { curveFor_ = snap; traces_ = mq5::view::eqResponse(snap, 48000.0, 360); }
        const auto& T = traces_;
        const bool split = T.crossfeed || [&] { for (size_t i = 0; i < T.dbL.size(); ++i) if (std::fabs(T.dbL[i] - T.dbR[i]) > 1e-3) return true; return false; }();
        auto drawTrace = [&](const std::vector<double>& db, const G::Color& c, bool fill) {
            std::vector<G::PointF> pts;
            for (size_t i = 0; i < T.f.size(); ++i) if (T.f[i] >= 20 && T.f[i] <= 20000) pts.push_back({fx(T.f[i]), dy(db[i])});
            if (pts.size() < 2) return;
            if (fill) {
                std::vector<G::PointF> poly = pts;
                poly.push_back({pts.back().X, dy(0)}); poly.push_back({pts.front().X, dy(0)});
                G::SolidBrush fb(G::Color(40, c.GetR(), c.GetG(), c.GetB()));
                g.FillPolygon(&fb, poly.data(), int(poly.size()));
            }
            G::Pen p(c, float(std::max(1.0, 2.0 * k()))); p.SetLineJoin(G::LineJoinRound);
            g.DrawLines(&p, pts.data(), int(pts.size()));
        };
        if (!T.f.empty()) {
            if (split) { drawTrace(T.dbL, G::Color(230, 255, 214, 150), false); drawTrace(T.dbR, G::Color(230, 150, 214, 255), false); }
            else drawTrace(T.dbL, kWhite, true);
        }
        g.ResetClip();
        // creative bands: marker at the band frequency in the mode colour
        for (int b = 0; b < 5; ++b) {
            if (mode(b) == 0 || phys(amountId(b)) == 0.0) continue;
            const float x = fx(std::clamp(phys(bp(b, mq5::pid::Freq)), 20.0, 20000.0));
            const G::Color c = amountColor(b);
            G::Pen p(G::Color(150, c.GetR(), c.GetG(), c.GetB()), float(std::max(1.0, 1.5 * k()))); p.SetDashStyle(G::DashStyleDash);
            g.DrawLine(&p, x, y0 + float(18 * k()), x, y1);
            wchar_t t[64]; swprintf(t, 64, L"B%d %ls", b + 1, amountText(b).c_str());
            textAt(g, t, {x - float(60 * k()), y0 + float(2 * k()), float(120 * k()), float(16 * k())}, fBold_.get(), c);
        }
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
    void pill(G::GraphicsPath& p, const G::RectF& r) { roundRect(p, r, std::min(r.Height, r.Width) / 2); }
    void ovKnob(G::Graphics& g, const OvItem& it, const G::Color& ac, bool hov) {
        const float kk = float(k());
        const float cx = X(it.x + it.w / 2), cy = Y(it.y + 16 + 26), rad = 22 * kk;
        textAt(g, it.label, {X(it.x), Y(it.y - 2), float(it.w * kk), 18 * kk}, oLabel_.get(), hov ? kIvory : kDimIvory);
        const double v = norm(it.id);
        const bool bip = it.id % 100 == mq5::pid::Offset;
        // track and value ring
        G::Pen track(G::Color(255, 8, 11, 18), 4.5f * kk); track.SetStartCap(G::LineCapRound); track.SetEndCap(G::LineCapRound);
        g.DrawArc(&track, cx - rad, cy - rad, 2 * rad, 2 * rad, 135.0f, 270.0f);
        const float a0 = bip ? 270.0f : 135.0f, a1 = 135.0f + 270.0f * float(v);
        if (std::fabs(a1 - a0) > 0.5f) {
            G::Pen glow(withA(ac, 60), 9.0f * kk); glow.SetStartCap(G::LineCapRound); glow.SetEndCap(G::LineCapRound);
            G::Pen val(ac, 4.5f * kk); val.SetStartCap(G::LineCapRound); val.SetEndCap(G::LineCapRound);
            g.DrawArc(&glow, cx - rad, cy - rad, 2 * rad, 2 * rad, std::min(a0, a1), std::fabs(a1 - a0));
            g.DrawArc(&val, cx - rad, cy - rad, 2 * rad, 2 * rad, std::min(a0, a1), std::fabs(a1 - a0));
        }
        // cap: shadow, body gradient, rim light, pointer
        const float cr = 15.5f * kk;
        G::SolidBrush sh(G::Color(110, 0, 0, 0)); g.FillEllipse(&sh, cx - cr, cy - cr + 2.5f * kk, 2 * cr, 2 * cr);
        G::LinearGradientBrush body(G::PointF(cx, cy - cr), G::PointF(cx, cy + cr),
                                    hov ? G::Color(255, 92, 102, 124) : G::Color(255, 78, 87, 107), G::Color(255, 30, 35, 48));
        g.FillEllipse(&body, cx - cr, cy - cr, 2 * cr, 2 * cr);
        G::LinearGradientBrush rimB(G::PointF(cx, cy - cr), G::PointF(cx, cy + cr), G::Color(150, 255, 255, 255), G::Color(10, 255, 255, 255));
        G::Pen rim(&rimB, std::max(1.0f, 1.0f * kk)); g.DrawEllipse(&rim, cx - cr, cy - cr, 2 * cr, 2 * cr);
        const double ang = (135.0 + 270.0 * v) * 3.14159265358979 / 180.0;
        G::Pen ptr(kIvory, 2.2f * kk); ptr.SetStartCap(G::LineCapRound); ptr.SetEndCap(G::LineCapRound);
        g.DrawLine(&ptr, cx + float(std::cos(ang)) * cr * 0.35f, cy + float(std::sin(ang)) * cr * 0.35f,
                   cx + float(std::cos(ang)) * cr * 0.85f, cy + float(std::sin(ang)) * cr * 0.85f);
        textAt(g, paramText(it.id), {X(it.x), Y(it.y + 74), float(it.w * kk), 20 * kk}, oValue_.get(), kIvory);
    }
    void drawOverlay(G::Graphics& g) {
        double ox, oy, ow, oh;
        const auto items = overlayItems(ox, oy, ow, oh);
        const float kk = float(k());
        const G::Color ac = accent(overlay_);
        const G::RectF pr(X(ox), Y(oy), float(ow) * kk, float(oh) * kk);
        const float rad = 11 * kk;
        // focus scrim over the hardware, then a layered soft shadow
        {
            G::SolidBrush scrim(G::Color(70, 4, 7, 14));
            g.FillRectangle(&scrim, 0.0f, Y(0), X(kDesignW), float(kHw * kk));
        }
        for (int i = 6; i >= 1; --i) {
            const float gr = float(i) * 3.0f * kk;
            G::RectF sr(pr.X - gr, pr.Y - gr + 8 * kk, pr.Width + 2 * gr, pr.Height + 2 * gr);
            G::GraphicsPath sp; roundRect(sp, sr, rad + gr);
            G::SolidBrush sb(G::Color(BYTE(16 - 2 * i), 0, 0, 0)); g.FillPath(&sb, &sp);
        }
        // body with pointer towards the SETTINGS button
        G::GraphicsPath body; roundRect(body, pr, rad);
        const float px = std::clamp(X(kCols[overlay_]), pr.X + 2 * rad, pr.X + pr.Width - 2 * rad), pb = pr.Y + pr.Height;
        G::PointF tri[3] = {{px - 11 * kk, pb - 1}, {px + 11 * kk, pb - 1}, {px, pb + float(kOvPointer) * kk}};
        G::GraphicsPath tp; tp.AddPolygon(tri, 3);
        G::Region reg(&body); reg.Union(&tp);
        G::LinearGradientBrush fillB(G::PointF(0, pr.Y), G::PointF(0, pb + float(kOvPointer) * kk), G::Color(255, 50, 60, 86), G::Color(255, 19, 24, 37));
        g.FillRegion(&fillB, &reg);
        // mode-coloured sheen along the top, fine light edge, dark outer edge
        {
            G::RectF top(pr.X, pr.Y, pr.Width, 56 * kk);
            G::LinearGradientBrush sheen(G::PointF(0, top.Y), G::PointF(0, top.Y + top.Height), withA(ac, 34), withA(ac, 0));
            G::GraphicsPath tpth; roundRect(tpth, top, rad); g.FillPath(&sheen, &tpth);
        }
        G::Pen outer(G::Color(200, 0, 0, 0), std::max(1.0f, 1.0f * kk)); g.DrawPath(&outer, &body);
        {   // pointer edges: dark outline with a faint light rim so the tip reads against the panel below
            G::Pen pe(G::Color(200, 0, 0, 0), std::max(1.0f, 1.0f * kk));
            g.DrawLine(&pe, tri[0], tri[2]); g.DrawLine(&pe, tri[1], tri[2]);
            G::Pen pl(withA(ac, 90), std::max(1.0f, 1.0f * kk));
            g.DrawLine(&pl, G::PointF(tri[0].X + 1.2f * kk, tri[0].Y), G::PointF(tri[2].X, tri[2].Y - 1.6f * kk));
            g.DrawLine(&pl, G::PointF(tri[1].X - 1.2f * kk, tri[1].Y), G::PointF(tri[2].X, tri[2].Y - 1.6f * kk));
        }
        G::RectF in(pr.X + 0.5f * kk, pr.Y + 0.5f * kk, pr.Width - kk, pr.Height - kk);
        G::GraphicsPath inner; roundRect(inner, in, rad - 0.5f * kk);
        G::LinearGradientBrush edgeB(G::PointF(0, in.Y), G::PointF(0, in.Y + in.Height), G::Color(120, 255, 255, 255), G::Color(14, 255, 255, 255));
        G::Pen edge(&edgeB, std::max(1.0f, 1.0f * kk)); g.DrawPath(&edge, &inner);
        // header: lamp, band, mode
        const float hy = Y(oy + 23);
        G::SolidBrush halo(withA(ac, 70)), lampB(ac);
        const float lx = X(ox + kOvPad + 4);
        g.FillEllipse(&halo, lx - 7 * kk, hy - 7 * kk, 14 * kk, 14 * kk);
        g.FillEllipse(&lampB, lx - 4 * kk, hy - 4 * kk, 8 * kk, 8 * kk);
        wchar_t band[16]; swprintf(band, 16, L"Band %d", overlay_ + 1);
        textAt(g, band, {X(ox + kOvPad + 16), hy - 12 * kk, 80 * kk, 24 * kk}, oTitle_.get(), kWhite, G::StringAlignmentNear);
        std::wstring mname = kModeNames[mode(overlay_)];
        if (mode(overlay_) == 2 && phys(amountId(overlay_)) > 0) mname = L"EXPAND";
        if (mode(overlay_) == 3 && phys(amountId(overlay_)) > 0) mname = L"DECLIP";
        textAt(g, mname, {X(ox + kOvPad + 92), hy - 12 * kk, 130 * kk, 24 * kk}, oTitle_.get(), ac, G::StringAlignmentNear);
        {   // hairline under the header, fading at both ends
            const float ly = Y(oy + 44);
            G::LinearGradientBrush lb(G::PointF(pr.X, ly), G::PointF(pr.X + pr.Width, ly), G::Color(0, 255, 255, 255), G::Color(0, 255, 255, 255));
            G::Color cs[3] = {G::Color(0, 255, 255, 255), G::Color(46, 255, 255, 255), G::Color(0, 255, 255, 255)};
            G::REAL ps[3] = {0.0f, 0.5f, 1.0f}; lb.SetInterpolationColors(cs, ps, 3);
            G::Pen lp(&lb, std::max(1.0f, 1.0f * kk)); g.DrawLine(&lp, pr.X + 10 * kk, ly, pr.X + pr.Width - 10 * kk, ly);
        }
        // discrete rows: one inset track per parameter, pills inside
        ParamID trackDone = 0;
        for (size_t i = 0; i < items.size(); ++i) {
            const auto& it = items[i];
            const bool hov = int(i) == ovHover_;
            const G::RectF r(X(it.x), Y(it.y), float(it.w) * kk, float(it.h) * kk);
            switch (it.kind) {
            case Hit::None: textAt(g, it.label, r, oLabel_.get(), kDimIvory, G::StringAlignmentNear); break;
            case Hit::OvSeg: {
                if (trackDone != it.id) {
                    trackDone = it.id;
                    const G::RectF tr(r.X, r.Y, float(kOvW - 96 - kOvPad) * kk, r.Height);
                    G::GraphicsPath tpth; pill(tpth, tr);
                    G::SolidBrush tb(G::Color(150, 4, 6, 12)); g.FillPath(&tb, &tpth);
                    G::LinearGradientBrush tlb(G::PointF(0, tr.Y), G::PointF(0, tr.Y + tr.Height), G::Color(130, 0, 0, 0), G::Color(36, 255, 255, 255));
                    G::Pen tpen(&tlb, std::max(1.0f, 1.0f * kk)); g.DrawPath(&tpen, &tpth);
                }
                const bool on = mq5::maps::discrete(norm(it.id), it.count) == it.index;
                const G::RectF pr2(r.X + 2.5f * kk, r.Y + 2.5f * kk, r.Width - 5 * kk, r.Height - 5 * kk);
                if (on) {
                    G::RectF gl(pr2.X - 2 * kk, pr2.Y - 2 * kk, pr2.Width + 4 * kk, pr2.Height + 4 * kk);
                    G::GraphicsPath gp; pill(gp, gl); G::SolidBrush gb(withA(ac, 50)); g.FillPath(&gb, &gp);
                    G::GraphicsPath pp; pill(pp, pr2);
                    G::LinearGradientBrush pb2(G::PointF(0, pr2.Y), G::PointF(0, pr2.Y + pr2.Height), mix(ac, G::Color(255, 255, 255, 255), 0.25), mix(ac, G::Color(255, 0, 0, 0), 0.18));
                    g.FillPath(&pb2, &pp);
                    G::Pen hl(G::Color(110, 255, 255, 255), std::max(1.0f, 0.8f * kk)); g.DrawLine(&hl, pr2.X + pr2.Height / 2, pr2.Y + 0.8f * kk, pr2.X + pr2.Width - pr2.Height / 2, pr2.Y + 0.8f * kk);
                } else if (hov) {
                    G::GraphicsPath pp; pill(pp, pr2); G::SolidBrush hb(G::Color(30, 255, 255, 255)); g.FillPath(&hb, &pp);
                }
                textAt(g, segLabel(it.id, it.index, it.count), pr2, on ? oValue_.get() : oLabel_.get(),
                       on ? G::Color(255, 14, 18, 28) : (hov ? kIvory : kDimIvory));
                break;
            }
            case Hit::OvKnob: ovKnob(g, it, ac, hov); break;
            case Hit::OvToggle: {   // band power: lit while the band is active
                const bool active = norm(it.id) < 0.5;
                const float cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2, rr = r.Width / 2;
                G::SolidBrush bg2(hov ? G::Color(60, 255, 255, 255) : G::Color(34, 255, 255, 255)); g.FillEllipse(&bg2, cx - rr, cy - rr, 2 * rr, 2 * rr);
                const G::Color pc = active ? ac : kDimIvory;
                if (active) { G::SolidBrush gw(withA(ac, 40)); g.FillEllipse(&gw, cx - rr - 2 * kk, cy - rr - 2 * kk, 2 * rr + 4 * kk, 2 * rr + 4 * kk); }
                G::Pen pp(pc, 1.8f * kk); pp.SetStartCap(G::LineCapRound); pp.SetEndCap(G::LineCapRound);
                const float ir = rr * 0.5f;
                g.DrawArc(&pp, cx - ir, cy - ir, 2 * ir, 2 * ir, -60.0f, 300.0f);
                g.DrawLine(&pp, cx, cy - ir - 1.5f * kk, cx, cy - 0.5f * kk);
                break;
            }
            case Hit::OvClose: {
                const float cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2, rr = r.Width / 2, x = rr * 0.36f;
                G::SolidBrush bg2(hov ? G::Color(60, 255, 255, 255) : G::Color(34, 255, 255, 255)); g.FillEllipse(&bg2, cx - rr, cy - rr, 2 * rr, 2 * rr);
                G::Pen xp(hov ? kWhite : kDimIvory, 1.8f * kk); xp.SetStartCap(G::LineCapRound); xp.SetEndCap(G::LineCapRound);
                g.DrawLine(&xp, cx - x, cy - x, cx + x, cy + x); g.DrawLine(&xp, cx - x, cy + x, cx + x, cy - x);
                break;
            }
            default: break;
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
            lg.TranslateTransform(0.0f, float((1.0 - e) * 6.0 * k()));
            drawOverlay(lg);
        }
        G::ColorMatrix cm = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, G::REAL(e), 0}, {0, 0, 0, 0, 1}}};
        G::ImageAttributes ia; ia.SetColorMatrix(&cm);
        g.DrawImage(&layer, G::Rect(0, 0, w, h), 0, 0, w, h, G::UnitPixel, &ia);
    }
    void paint(G::Graphics& g, int w, int h) {
        g.SetSmoothingMode(G::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(G::TextRenderingHintAntiAliasGridFit);
        g.SetInterpolationMode(G::InterpolationModeNearestNeighbor);
        if (bg_) {
            const int sy = expanded() ? 0 : int(std::lround(kTop * k()));
            g.DrawImage(bg_.get(), G::Rect(0, 0, w, h), 0, sy, w, h, G::UnitPixel);
        } else {
            G::SolidBrush b(G::Color(255, 18, 22, 32)); g.FillRectangle(&b, 0, 0, w, h);
            textAt(g, L"MQ-5: interface images could not be loaded", G::RectF(0, 0, float(w), float(h)), fBold_.get(), kIvory);
            return;
        }
        if (expanded()) drawAnalyzer(g);
        using namespace mq5::pid;
        for (int b = 0; b < 5; ++b) {
            const double cx = kCols[b];
            const bool byp = norm(bp(b, BandBypass)) >= 0.5;
            drawStrip(g, amt_, norm(amountId(b)), cx, kRowAmt);
            drawStrip(g, frq_, norm(bp(b, Freq)), cx, kRowFrq);
            drawStrip(g, q_, norm(bp(b, Q)), cx, kRowQ);
            drawStrip(g, sel_, mode(b) / 3.0, cx - (mq5::bandHasShape(b) ? 26 : 0), kRowSel);
            if (mq5::bandHasShape(b)) drawStrip(g, lever_, norm(bp(b, Shape)), cx + 46, kRowSel);
            const G::Color dim = byp ? kDimIvory : kIvory;
            textAt(g, amountText(b), RH(cx, kRowAmt + kDAmt / 2 + 9, 64, 13), fRead_.get(), byp ? kDimIvory : amountColor(b));
            textAt(g, paramText(bp(b, Freq)), RH(cx, kRowFrq + kDFrq / 2 + 9, 64, 13), fRead_.get(), dim);
            textAt(g, paramText(bp(b, Q)), RH(cx, kRowQ + kDQ / 2 + 9, 64, 13), fRead_.get(), dim);
            if (byp) textAt(g, L"BYPASSED", RH(cx + 30, kRowAmt - 44, 80, 14), fSmall_.get(), kRed);
            if (overlay_ == b) {
                const G::RectF r = RH(cx, kRowBtn, 128, 24);
                G::Pen p(G::Color(200, 96, 182, 255), float(std::max(1.0, 1.5 * k()))); g.DrawRectangle(&p, r);
            }
            // mode lamp on the active selector label
            const double sx = cx - (mq5::bandHasShape(b) ? 26 : 0);
            const double a = (-60 + 40 * mode(b)) * 3.14159265358979 / 180.0;
            const double lx = sx + 30 * std::sin(a) * 1.6, ly = kRowSel - (22 * std::cos(a) - 2);
            const G::Color mc = mode(b) == 0 ? kWhite : mode(b) == 1 ? kPump : mode(b) == 2 ? kComp : kClip;
            G::Pen u(mc, float(std::max(1.0, 1.4 * k())));
            g.DrawLine(&u, X(lx - 9), Y(ly + 6), X(lx + 9), Y(ly + 6));
        }
        drawStrip(g, io_, norm(Input), 188, kRowGlobal);
        drawStrip(g, io_, norm(Output), 252, kRowGlobal);
        // Input/Output have no readout window: a value tag floats above the dial while hovered or dragged.
        for (auto [id, x] : {std::pair<ParamID, double>{Input, 188}, {Output, 252}})
            if ((gesture_ && gestureId_ == id) || hover_ == id) {
                const G::RectF r = RH(x, kRowGlobal - 36, 62, 16);
                G::GraphicsPath p; roundRect(p, r, float(4 * k()));
                G::SolidBrush b(G::Color(235, 10, 12, 18)); g.FillPath(&b, &p);
                textAt(g, paramText(id), r, fRead_.get(), kLamp);
            }
        const auto& L = controller_->local;
        lamp(g, 340, 70, kExpand, norm(AutoGain) >= 0.5);
        lamp(g, 420, 70, kRed, norm(Bypass) >= 0.5);
        lamp(g, 474, 26, kLamp, L.activeBank == 0);
        lamp(g, 506, 26, kLamp, L.activeBank == 1);
        lamp(g, 548, 44, kLamp, copiedFlash_ > 0);
        lamp(g, 1104, 92, kLamp, expanded());
        // preset window
        std::wstring pname = L"Init (neutral)";
        if (preset_ > 0 && preset_ <= int(presets_.size())) pname = widen(presets_[size_t(preset_ - 1)].name);
        const auto snap = snapshot();
        const auto& ref = preset_ == 0 ? mq5::defaultSound().norm : presets_[size_t(preset_ - 1)].sound.norm;
        if (snap != ref) pname += L" *";
        textAt(g, L"‹", RH(762, kRowGlobal, 14, 20), fBold_.get(), kDimIvory);
        textAt(g, L"›", RH(918, kRowGlobal, 14, 20), fBold_.get(), kDimIvory);
        textAt(g, pname, RH(840, kRowGlobal, 150, 20), fRead_.get(), kIvory);
        if (overlay_ >= 0) drawOverlayAnimated(g, w, h);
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
        if (overlay_ >= 0 && ovAnim_ < 1.0) { ovAnim_ = std::min(1.0, ovAnim_ + 0.2); changed = true; }
        if (changed) invalidate();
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
        case WM_MOUSEMOVE: self->onMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), wp); return 0;
        case WM_LBUTTONUP: self->onUp(); return 0;
        case WM_MOUSELEAVE: if (self->hover_) { self->hover_ = 0; self->invalidate(); } return 0;
        case WM_CAPTURECHANGED: self->endGesture(); return 0;
        case WM_MOUSEWHEEL: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}; ScreenToClient(h, &p);
            self->onWheel(p.x, p.y, GET_WHEEL_DELTA_WPARAM(wp), GET_KEYSTATE_WPARAM(wp));
            return 0;
        }
        case WM_KEYDOWN: if (wp == VK_ESCAPE && self->overlay_ >= 0) { self->overlay_ = -1; self->invalidate(); return 0; } break;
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
    std::unique_ptr<G::Font> fSmall_, fRead_, fBold_, fTitle_, oLabel_, oValue_, oTitle_;
    ParamID hover_ = 0;
    int ovHover_ = -1;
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
