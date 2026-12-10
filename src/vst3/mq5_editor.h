#pragma once
// MQ-5 editor (Windows): the rendered "midnight" hardware panel (ui/blender, Q2 decision) composited with
// GDI+ and bound to the controller's parameters. Without an editor FL Studio shows only its wrapper bar.
#include "pluginterfaces/gui/iplugview.h"

namespace mq5vst {
class Controller;
/// Returns a new editor view (refcount 1) or nullptr on platforms without one.
Steinberg::IPlugView* createEditorView(Controller* controller);
} // namespace mq5vst
