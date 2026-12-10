#pragma once
// MQ-5 editor (Windows): native Win32 child window, GDI-drawn controls bound to the controller's
// parameters. Without an editor FL Studio shows only its wrapper bar, so the plug-in looked dead.
#include "pluginterfaces/gui/iplugview.h"

namespace Steinberg { namespace Vst { class EditController; } }

namespace mq5vst {
/// Returns a new editor view (refcount 1) or nullptr on platforms without one.
Steinberg::IPlugView* createEditorView(Steinberg::Vst::EditController* controller);
} // namespace mq5vst
