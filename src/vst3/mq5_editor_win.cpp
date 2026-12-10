// MQ-5 editor for Windows: a Win32 child window drawn with GDI (double-buffered).
// Every control is bound to a controller parameter by its stable ParamID; edits go through
// beginEdit/performEdit/endEdit so host automation, undo and project state all work.
// Host-side changes (automation, presets, state load) are picked up by a 30 Hz poll.
#include "vst3/mq5_editor.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "engine/params.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "public.sdk/source/common/pluginview.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace mq5vst {
namespace {

constexpr int kW = 1060, kH = 520;           // logical size (scale 1.0)
constexpr int kBandX0 = 10, kBandW = 200, kBandGap = 8, kBandY = 96;
constexpr UINT_PTR kTimerId = 1;
constexpr const wchar_t* kClassName = L"R4N_MQ5_EditorWindow";

// Palette
constexpr COLORREF kBg = RGB(28, 30, 34), kPanel = RGB(38, 41, 47), kPanelHi = RGB(48, 52, 60);
constexpr COLORREF kText = RGB(222, 224, 228), kDim = RGB(140, 146, 156), kTrack = RGB(64, 68, 77);
constexpr COLORREF kAccent = RGB(255, 152, 48), kOff = RGB(90, 94, 102), kOn = RGB(120, 220, 110), kWarn = RGB(235, 90, 80);
constexpr COLORREF kModeCol[4] = {RGB(255, 152, 48), RGB(90, 180, 255), RGB(170, 130, 255), RGB(255, 96, 110)};
const wchar_t* const kModeNames[4] = {L"EQ", L"PUMP", L"COMP", L"CLIP"};

enum class Kind { Knob, Choice, Toggle, Segment };
struct Ctl {
    Kind kind; ParamID id; RECT r; const wchar_t* label;
    int band;        // -1 global, else 0..4
    int modeMask;    // visible when (1 << band mode) & mask
    int seg;         // Segment: index this segment selects
    bool bipolar;
};

int gClassUsers = 0;
HINSTANCE moduleInstance() {
    HMODULE h = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&moduleInstance), &h);
    return h;
}

class Editor final : public CPluginView, public IPlugViewContentScaleSupport {
public:
    explicit Editor(EditController* c) : controller_(c) {
        ViewRect r(0, 0, kW, kH); setRect(r);
        buildLayout();
        values_.assign(ctls_.size(), -1.0);
    }

    // IPlugView
    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) SMTG_OVERRIDE {
        return (type && strcmp(type, kPlatformTypeHWND) == 0) ? kResultTrue : kResultFalse;
    }
    tresult PLUGIN_API attached(void* parent, FIDString type) SMTG_OVERRIDE {
        if (isPlatformTypeSupported(type) != kResultTrue || !parent) return kResultFalse;
        if (!registerClass()) return kResultFalse;
        hwnd_ = CreateWindowExW(0, kClassName, L"MQ-5", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0,
                                rect.getWidth(), rect.getHeight(), static_cast<HWND>(parent), nullptr, moduleInstance(), this);
        if (!hwnd_) { unregisterClass(); return kResultFalse; }
        makeFonts();
        SetTimer(hwnd_, kTimerId, 33, nullptr);
        return CPluginView::attached(parent, type);
    }
    tresult PLUGIN_API removed() SMTG_OVERRIDE {
        if (hwnd_) {
            KillTimer(hwnd_, kTimerId);
            if (drag_ >= 0) endGesture();
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
            unregisterClass();
        }
        freeFonts();
        return CPluginView::removed();
    }
    tresult PLUGIN_API onSize(ViewRect* r) SMTG_OVERRIDE {
        if (r && hwnd_) SetWindowPos(hwnd_, nullptr, 0, 0, r->getWidth(), r->getHeight(), SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
        return CPluginView::onSize(r);
    }

    // IPlugViewContentScaleSupport
    tresult PLUGIN_API setContentScaleFactor(ScaleFactor f) SMTG_OVERRIDE {
        if (!(f > 0.5f && f < 4.0f)) return kResultFalse;
        if (std::fabs(f - scale_) < 1e-4f) return kResultTrue;
        scale_ = f;
        ViewRect r(0, 0, int32(std::lround(kW * f)), int32(std::lround(kH * f)));
        setRect(r);
        if (hwnd_) {
            makeFonts();
            if (plugFrame) plugFrame->resizeView(this, &r);
            SetWindowPos(hwnd_, nullptr, 0, 0, r.getWidth(), r.getHeight(), SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return kResultTrue;
    }

    DEFINE_INTERFACES
        DEF_INTERFACE(IPlugViewContentScaleSupport)
    END_DEFINE_INTERFACES(CPluginView)
    REFCOUNT_METHODS(CPluginView)

private:
    ~Editor() override { freeFonts(); }

    // ---------------------------------------------------------------- layout
    void add(Kind k, ParamID id, int x, int y, int w, int h, const wchar_t* label, int band, int mask = 0xF, int seg = 0) {
        const int i = mq5::paramIndex(id);
        const bool bip = i >= 0 && mq5::paramTable()[size_t(i)].map == mq5::MapKind::Bipolar;
        ctls_.push_back({k, id, {x, y, x + w, y + h}, label, band, mask, seg, bip});
    }
    void buildLayout() {
        using namespace mq5::pid;
        // Global strip
        add(Kind::Knob, Input, 250, 8, 70, 84, L"INPUT", -1);
        add(Kind::Knob, Output, 330, 8, 70, 84, L"OUTPUT", -1);
        add(Kind::Toggle, AutoGain, 420, 34, 110, 26, L"AUTO GAIN", -1);
        add(Kind::Toggle, Bypass, 540, 34, 110, 26, L"BYPASS", -1);
        constexpr int EQm = 1, PUMPm = 2, COMPm = 4, CLIPm = 8;
        for (int b = 0; b < mq5::kBands; ++b) {
            const ParamID base = band(b + 1);
            const int x = kBandX0 + b * (kBandW + kBandGap), y = kBandY;
            add(Kind::Toggle, base + BandBypass, x + kBandW - 62, y + 6, 54, 20, L"BYP", b);
            for (int m = 0; m < 4; ++m) add(Kind::Segment, base + Mode, x + 8 + m * 46, y + 34, 44, 24, kModeNames[m], b, 0xF, m);
            add(Kind::Choice, base + Channel, x + 8, y + 66, kBandW - 16, 22, L"CH", b);
            if (mq5::bandHasShape(b)) {
                add(Kind::Choice, base + Shape, x + 8, y + 94, kBandW - 16, 22, L"SHAPE", b);
                add(Kind::Choice, base + Slope, x + 8, y + 122, kBandW - 16, 22, L"SLOPE", b);
            }
            const int k1 = y + 152, k2 = y + 256, cw = (kBandW - 4) / 3;
            add(Kind::Knob, base + Freq, x + 2, k1, cw, 98, L"FREQ", b);
            add(Kind::Knob, base + Q, x + 2 + cw, k1, cw, 98, L"Q", b);
            add(Kind::Knob, base + EqGain, x + 2 + 2 * cw, k1, cw, 98, L"GAIN", b, EQm);
            add(Kind::Knob, base + PumpDepth, x + 2 + 2 * cw, k1, cw, 98, L"DEPTH", b, PUMPm);
            add(Kind::Knob, base + CompExpand, x + 2 + 2 * cw, k1, cw, 98, L"CMP/EXP", b, COMPm);
            add(Kind::Knob, base + ClipDeclip, x + 2 + 2 * cw, k1, cw, 98, L"CLP/DCL", b, CLIPm);
            add(Kind::Knob, base + Attack, x + 2, k2, cw, 98, L"ATTACK", b, PUMPm);
            add(Kind::Knob, base + Release, x + 2 + cw, k2, cw, 98, L"RELEASE", b, PUMPm);
            add(Kind::Knob, base + Offset, x + 2 + 2 * cw, k2, cw, 98, L"OFFSET", b, PUMPm);
            add(Kind::Choice, base + Rate, x + 8, k2 + 106, (kBandW - 20) / 2, 22, L"", b, PUMPm);
            add(Kind::Choice, base + Timing, x + 12 + (kBandW - 20) / 2, k2 + 106, (kBandW - 20) / 2, 22, L"", b, PUMPm);
            add(Kind::Knob, base + Makeup, x + 2 + cw, k2, cw, 98, L"MAKEUP", b, COMPm);
            add(Kind::Knob, base + Softness, x + 2 + cw / 2, k2, cw, 98, L"SOFT", b, CLIPm);
            add(Kind::Knob, base + Containment, x + 2 + cw + cw / 2, k2, cw, 98, L"CONTAIN", b, CLIPm);
        }
    }

    // ---------------------------------------------------------------- parameter helpers
    double norm(ParamID id) const { return controller_->getParamNormalized(id); }
    int steps(ParamID id) const {
        const int i = mq5::paramIndex(id);
        if (i < 0) return 0;
        const auto& p = mq5::paramTable()[size_t(i)];
        if (p.map == mq5::MapKind::Discrete) return int(p.a) - 1;
        if (p.map == mq5::MapKind::Bool) return 1;
        return 0;
    }
    int bandMode(int b) const { return mq5::maps::discrete(norm(mq5::pid::band(b + 1) + mq5::pid::Mode), 4); }
    bool visible(const Ctl& c) const { return c.band < 0 || (c.modeMask & (1 << bandMode(c.band))) != 0; }
    double defaultNorm(ParamID id) const {
        if (auto* p = controller_->getParameterObject(id)) return p->getInfo().defaultNormalizedValue;
        return 0.0;
    }
    void beginGesture(ParamID id) { controller_->beginEdit(id); }
    void perform(ParamID id, double v) {
        v = std::clamp(v, 0.0, 1.0);
        const int s = steps(id);
        if (s > 0) v = std::round(v * s) / s;
        if (v == norm(id)) return;
        controller_->setParamNormalized(id, v);
        controller_->performEdit(id, v);
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    }
    void endGesture() {
        if (drag_ >= 0) controller_->endEdit(ctls_[size_t(drag_)].id);
        drag_ = -1;
    }
    void setOnce(ParamID id, double v) { beginGesture(id); perform(id, v); controller_->endEdit(id); }
    std::wstring valueText(ParamID id) const {
        String128 s{};
        if (controller_->getParamStringByValue(id, norm(id), s) != kResultTrue) return L"";
        return std::wstring(reinterpret_cast<const wchar_t*>(s));
    }

    // ---------------------------------------------------------------- hit test (logical coords)
    int hit(int px, int py) const {
        const int x = int(px / scale_), y = int(py / scale_);
        for (size_t i = 0; i < ctls_.size(); ++i) {
            const RECT& r = ctls_[i].r;
            if (x >= r.left && x < r.right && y >= r.top && y < r.bottom && visible(ctls_[i])) return int(i);
        }
        return -1;
    }

    // ---------------------------------------------------------------- input
    void onLButtonDown(int px, int py, WPARAM keys, bool dbl) {
        const int i = hit(px, py);
        if (i < 0) return;
        const Ctl& c = ctls_[size_t(i)];
        SetFocus(hwnd_);
        switch (c.kind) {
        case Kind::Knob:
            if (dbl || (keys & MK_CONTROL)) { setOnce(c.id, defaultNorm(c.id)); return; }
            drag_ = i; dragY_ = py; dragV_ = norm(c.id);
            beginGesture(c.id);
            SetCapture(hwnd_);
            return;
        case Kind::Toggle: setOnce(c.id, norm(c.id) >= 0.5 ? 0.0 : 1.0); return;
        case Kind::Segment: setOnce(c.id, double(c.seg) / 3.0); return;
        case Kind::Choice: stepChoice(c.id, (px / scale_) < (c.r.left + c.r.right) / 2.0 ? -1 : 1); return;
        }
    }
    void stepChoice(ParamID id, int dir) {
        const int s = steps(id);
        if (s <= 0) return;
        int idx = int(std::lround(norm(id) * s)) + dir;
        idx = (idx % (s + 1) + (s + 1)) % (s + 1);
        setOnce(id, double(idx) / s);
    }
    void onMouseMove(int py, WPARAM keys) {
        if (drag_ < 0) return;
        const double perPx = (keys & MK_SHIFT) ? 1.0 / 1500.0 : 1.0 / 220.0;
        perform(ctls_[size_t(drag_)].id, dragV_ + (dragY_ - py) / scale_ * perPx);
    }
    void onWheel(int px, int py, int delta, WPARAM keys) {
        const int i = hit(px, py);
        if (i < 0) return;
        const Ctl& c = ctls_[size_t(i)];
        const int notches = delta / WHEEL_DELTA != 0 ? delta / WHEEL_DELTA : (delta > 0 ? 1 : -1);
        if (c.kind == Kind::Knob) {
            const int s = steps(c.id);
            const double step = s > 0 ? 1.0 / s : ((keys & MK_SHIFT) ? 0.002 : 0.02);
            setOnce(c.id, norm(c.id) + notches * step);
        } else if (c.kind == Kind::Choice || c.kind == Kind::Segment) {
            stepChoice(c.id, notches > 0 ? 1 : -1);
        }
    }

    // ---------------------------------------------------------------- painting
    int S(double v) const { return int(std::lround(v * scale_)); }
    RECT SR(const RECT& r) const { return {S(r.left), S(r.top), S(r.right), S(r.bottom)}; }
    void fill(HDC dc, const RECT& r, COLORREF c) { HBRUSH b = CreateSolidBrush(c); FillRect(dc, &r, b); DeleteObject(b); }
    void roundBox(HDC dc, const RECT& r, COLORREF fillC, COLORREF edge, int rad = 6) {
        HBRUSH b = CreateSolidBrush(fillC); HPEN p = CreatePen(PS_SOLID, std::max(1, S(1)), edge);
        HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
        RoundRect(dc, r.left, r.top, r.right, r.bottom, S(rad), S(rad));
        SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(b); DeleteObject(p);
    }
    void text(HDC dc, const std::wstring& s, RECT r, COLORREF c, HFONT f, UINT fmt = DT_CENTER | DT_VCENTER | DT_SINGLELINE) {
        SelectObject(dc, f); SetTextColor(dc, c); SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, s.c_str(), int(s.size()), &r, fmt | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    void arc(HDC dc, double cx, double cy, double rad, double a0, double a1, COLORREF c, double width) {
        // Angles in degrees, math convention (0 = +x, counter-clockwise), drawn from a0 to a1.
        const int n = std::max(2, int(std::fabs(a1 - a0) / 3.0) + 2);
        std::vector<POINT> pts(static_cast<size_t>(n));
        for (int k = 0; k < n; ++k) {
            const double a = (a0 + (a1 - a0) * k / (n - 1)) * 3.14159265358979 / 180.0;
            pts[size_t(k)] = {LONG(std::lround(cx + rad * std::cos(a))), LONG(std::lround(cy - rad * std::sin(a)))};
        }
        LOGBRUSH lb{BS_SOLID, c, 0};
        HPEN p = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, DWORD(std::max(1.0, width)), &lb, 0, nullptr);
        HGDIOBJ op = SelectObject(dc, p);
        Polyline(dc, pts.data(), n);
        SelectObject(dc, op); DeleteObject(p);
    }
    void drawKnob(HDC dc, const Ctl& c, COLORREF accent) {
        const RECT r = SR(c.r);
        text(dc, c.label, {r.left, r.top, r.right, r.top + S(16)}, kDim, fontSmall_);
        const double cx = (r.left + r.right) / 2.0, cy = r.top + S(16) + S(26), rad = S(21);
        const double v = norm(c.id);
        arc(dc, cx, cy, rad, 225, -45, kTrack, S(5));
        const double av = 225 - 270 * v;
        if (c.bipolar) { if (std::fabs(v - 0.5) > 1e-6) arc(dc, cx, cy, rad, 90, av, accent, S(5)); }
        else arc(dc, cx, cy, rad, 225, av, accent, S(5));
        HBRUSH b = CreateSolidBrush(kPanelHi); HPEN p = CreatePen(PS_SOLID, 1, kTrack);
        HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
        const int ir = S(14);
        Ellipse(dc, int(cx) - ir, int(cy) - ir, int(cx) + ir + 1, int(cy) + ir + 1);
        SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(b); DeleteObject(p);
        const double a = av * 3.14159265358979 / 180.0;
        POINT pts[2] = {{LONG(cx + S(4) * std::cos(a)), LONG(cy - S(4) * std::sin(a))},
                        {LONG(cx + S(12) * std::cos(a)), LONG(cy - S(12) * std::sin(a))}};
        LOGBRUSH lb{BS_SOLID, kText, 0};
        HPEN pp = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND, DWORD(std::max(1, S(2))), &lb, 0, nullptr);
        op = SelectObject(dc, pp); Polyline(dc, pts, 2); SelectObject(dc, op); DeleteObject(pp);
        text(dc, valueText(c.id), {r.left - S(4), r.bottom - S(22), r.right + S(4), r.bottom - S(4)}, kText, fontSmall_);
    }
    void drawToggle(HDC dc, const Ctl& c) {
        const RECT r = SR(c.r);
        const bool on = norm(c.id) >= 0.5;
        const bool isBypass = c.id == mq5::pid::Bypass || (c.band >= 0 && c.id == mq5::pid::band(c.band + 1) + mq5::pid::BandBypass);
        const COLORREF lamp = on ? (isBypass ? kWarn : kOn) : kOff;
        roundBox(dc, r, on ? kPanelHi : kPanel, on ? lamp : kTrack);
        const int d = S(8), cy = (r.top + r.bottom) / 2;
        HBRUSH b = CreateSolidBrush(lamp); HGDIOBJ ob = SelectObject(dc, b); HGDIOBJ op = SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, r.left + S(7), cy - d / 2, r.left + S(7) + d, cy + d / 2);
        SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(b);
        text(dc, c.label, {r.left + S(16), r.top, r.right, r.bottom}, on ? kText : kDim, fontSmall_);
    }
    void triangle(HDC dc, std::initializer_list<POINT> pts) {
        HBRUSH b = CreateSolidBrush(kDim);
        HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, GetStockObject(NULL_PEN));
        Polygon(dc, pts.begin(), int(pts.size()));
        SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(b);
    }
    void drawChoice(HDC dc, const Ctl& c) {
        const RECT r = SR(c.r);
        roundBox(dc, r, kPanel, kTrack, 4);
        // Arrows drawn as polygons: no dependence on font glyph coverage. Left half steps back, right half forward.
        const int cy = (r.top + r.bottom) / 2, a = std::max(2, S(4));
        triangle(dc, {{r.left + S(6), cy}, {r.left + S(6) + a, cy - a}, {r.left + S(6) + a, cy + a}});
        triangle(dc, {{r.right - S(6), cy}, {r.right - S(6) - a, cy - a}, {r.right - S(6) - a, cy + a}});
        const std::wstring label = c.label[0] ? std::wstring(c.label) + L"  " : std::wstring();
        text(dc, label + valueText(c.id), {r.left + S(14), r.top, r.right - S(14), r.bottom}, kText, fontSmall_);
    }
    void drawSegment(HDC dc, const Ctl& c) {
        const RECT r = SR(c.r);
        const bool sel = bandMode(c.band) == c.seg;
        roundBox(dc, r, sel ? kModeCol[c.seg] : kPanel, sel ? kModeCol[c.seg] : kTrack, 4);
        text(dc, c.label, r, sel ? RGB(20, 20, 24) : kDim, fontBold_);
    }
    void paint(HDC dc, int w, int h) {
        fill(dc, {0, 0, w, h}, kBg);
        // Header
        text(dc, L"MQ-5", {S(16), S(14), S(220), S(56)}, kText, fontTitle_, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        text(dc, L"R4N  ·  v0.1.1", {S(18), S(56), S(220), S(78)}, kDim, fontSmall_, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        text(dc, L"Drag knobs · Shift = fine · Wheel · Double-click/Ctrl-click = reset",
             {S(670), S(30), S(kW - 12), S(64)}, kDim, fontSmall_, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        // Band panels
        for (int b = 0; b < mq5::kBands; ++b) {
            const int x = kBandX0 + b * (kBandW + kBandGap);
            const RECT pr = SR({x, kBandY, x + kBandW, kH - 10});
            const int m = bandMode(b);
            roundBox(dc, pr, kPanel, kTrack, 10);
            fill(dc, {pr.left + S(8), pr.top + S(28), pr.right - S(8), pr.top + S(30)}, kModeCol[m]);
            wchar_t t[32]; swprintf(t, 32, L"BAND %d", b + 1);
            text(dc, t, SR({x + 10, kBandY + 4, x + 120, kBandY + 28}), kText, fontBold_, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        for (const Ctl& c : ctls_) {
            if (!visible(c)) continue;
            const COLORREF accent = c.band >= 0 ? kModeCol[bandMode(c.band)] : kAccent;
            switch (c.kind) {
            case Kind::Knob: drawKnob(dc, c, accent); break;
            case Kind::Toggle: drawToggle(dc, c); break;
            case Kind::Choice: drawChoice(dc, c); break;
            case Kind::Segment: drawSegment(dc, c); break;
            }
        }
    }
    void onPaint() {
        PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd_, &ps);
        RECT cr; GetClientRect(hwnd_, &cr);
        const int w = std::max<LONG>(1, cr.right), h = std::max<LONG>(1, cr.bottom);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
        HGDIOBJ ob = SelectObject(mem, bmp);
        paint(mem, w, h);
        BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(hwnd_, &ps);
    }
    void onTimer() {
        bool changed = false;
        for (size_t i = 0; i < ctls_.size(); ++i) {
            const double v = norm(ctls_[i].id);
            if (v != values_[i]) { values_[i] = v; changed = true; }
        }
        if (changed) InvalidateRect(hwnd_, nullptr, FALSE);
    }

    // ---------------------------------------------------------------- fonts / class
    HFONT font(int px, int weight) const {
        return CreateFontW(-std::max(6, S(px)), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    }
    void makeFonts() { freeFonts(); fontSmall_ = font(11, FW_NORMAL); fontBold_ = font(12, FW_SEMIBOLD); fontTitle_ = font(30, FW_BOLD); }
    void freeFonts() {
        for (HFONT* f : {&fontSmall_, &fontBold_, &fontTitle_}) if (*f) { DeleteObject(*f); *f = nullptr; }
    }
    static bool registerClass() {
        if (gClassUsers++ > 0) return true;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof wc;
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = &Editor::wndProc;
        wc.hInstance = moduleInstance();
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) { --gClassUsers; return false; }
        return true;
    }
    static void unregisterClass() {
        if (gClassUsers > 0 && --gClassUsers == 0) UnregisterClassW(kClassName, moduleInstance());
    }
    static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        }
        auto* self = reinterpret_cast<Editor*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (!self) return DefWindowProcW(h, msg, wp, lp);
        switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: self->onPaint(); return 0;
        case WM_TIMER: if (wp == kTimerId) self->onTimer(); return 0;
        case WM_LBUTTONDOWN: self->onLButtonDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), wp, false); return 0;
        case WM_LBUTTONDBLCLK: self->onLButtonDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), wp, true); return 0;
        case WM_RBUTTONDOWN: {
            const int i = self->hit(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (i >= 0 && self->ctls_[size_t(i)].kind == Kind::Choice) self->stepChoice(self->ctls_[size_t(i)].id, -1);
            return 0;
        }
        case WM_MOUSEMOVE: self->onMouseMove(GET_Y_LPARAM(lp), wp); return 0;
        case WM_LBUTTONUP: if (self->drag_ >= 0) { ReleaseCapture(); self->endGesture(); } return 0;
        case WM_CAPTURECHANGED: if (self->drag_ >= 0) self->endGesture(); return 0;
        case WM_MOUSEWHEEL: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}; ScreenToClient(h, &p);
            self->onWheel(p.x, p.y, GET_WHEEL_DELTA_WPARAM(wp), GET_KEYSTATE_WPARAM(wp));
            return 0;
        }
        case WM_GETDLGCODE: return DLGC_WANTALLKEYS;
        default: break;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }

    IPtr<EditController> controller_;
    HWND hwnd_ = nullptr;
    float scale_ = 1.0f;
    std::vector<Ctl> ctls_;
    std::vector<double> values_;
    int drag_ = -1; int dragY_ = 0; double dragV_ = 0.0;
    HFONT fontSmall_ = nullptr, fontBold_ = nullptr, fontTitle_ = nullptr;
};
} // namespace

IPlugView* createEditorView(EditController* controller) { return controller ? new Editor(controller) : nullptr; }
} // namespace mq5vst

#else
namespace mq5vst {
Steinberg::IPlugView* createEditorView(Steinberg::Vst::EditController*) { return nullptr; }
} // namespace mq5vst
#endif
