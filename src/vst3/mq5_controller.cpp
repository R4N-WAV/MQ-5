#include "vst3/mq5_controller.h"

#include <string>
#include "engine/param_text.h"
#include "pluginterfaces/gui/iplugview.h"
#include "vst3/mq5_editor.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstmessage.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace mq5vst {
namespace {
bool readAll(IBStream* s, std::vector<uint8_t>& out) {
    out.clear();
    uint8_t buf[4096]; int32 got = 0;
    while (s->read(buf, sizeof buf, &got) == kResultTrue && got > 0) {
        out.insert(out.end(), buf, buf + got);
        if (out.size() > (1u << 20) + 64) return false;
        if (got < int32(sizeof buf)) break;
    }
    return !out.empty();
}
void toString128(const std::string& s, String128 out) {
    UString128 u(""); u.fromAscii(s.c_str()); u.copyTo(out, 128);
}
} // namespace

tresult PLUGIN_API Controller::initialize(FUnknown* context) {
    const tresult r = EditController::initialize(context);
    if (r != kResultOk) return r;
    for (const auto& p : mq5::paramTable()) {
        int32 flags = ParameterInfo::kCanAutomate;
        if (p.id == mq5::pid::Bypass) flags |= ParameterInfo::kIsBypass;
        int32 steps = 0;
        if (p.map == mq5::MapKind::Discrete) steps = int32(p.a) - 1;
        if (p.map == mq5::MapKind::Bool) steps = 1;
        UString128 title(""), units("");
        title.fromAscii(p.name); units.fromAscii(p.unit);
        parameters.addParameter(title, units, steps, mq5::toNormalized(p, p.def), flags, p.id);
    }
    return kResultOk;
}

void Controller::sendRevision(int rev) {
    local.bank[size_t(local.activeBank)].rev = rev;
    if (IPtr<IMessage> msg = owned(allocateMessage())) {
        msg->setMessageID(kRevMessage);
        msg->getAttributes()->setInt("rev", rev);
        sendMessage(msg);
    }
}

tresult PLUGIN_API Controller::setComponentState(IBStream* state) {
    if (!state) return kResultFalse;
    std::vector<uint8_t> blob;
    if (!readAll(state, blob)) return kResultFalse;
    mq5::PluginState ps;
    if (!mq5::deserializeState(blob.data(), blob.size(), ps)) return kResultFalse;
    const auto& T = mq5::paramTable();
    for (int i = 0; i < mq5::kParamCount; ++i) setParamNormalized(T[size_t(i)].id, ps.bank[0].norm[size_t(i)]);
    local.bank[size_t(local.activeBank)].rev = ps.bank[0].rev;   // the processor's sound is authoritative
    return kResultOk;
}

tresult PLUGIN_API Controller::setState(IBStream* state) {
    if (!state) return kResultFalse;
    std::vector<uint8_t> blob;
    if (!readAll(state, blob)) return kResultFalse;
    mq5::PluginState ps;
    if (!mq5::deserializeState(blob.data(), blob.size(), ps)) return kResultFalse;
    local = ps;   // restored instance keeps its own (possibly compact) view; never a global preference
    restoredFromProject = true;
    return kResultOk;
}
tresult PLUGIN_API Controller::getState(IBStream* state) {
    if (!state) return kResultFalse;
    const auto blob = mq5::serializeState(local, true);
    int32 written = 0;
    return state->write(const_cast<uint8_t*>(blob.data()), int32(blob.size()), &written) == kResultTrue ? kResultOk : kResultFalse;
}

tresult PLUGIN_API Controller::getParamStringByValue(ParamID id, ParamValue v, String128 out) {
    const int i = mq5::paramIndex(id);
    if (i < 0) return EditController::getParamStringByValue(id, v, out);
    toString128(mq5::formatParam(mq5::paramTable()[size_t(i)], v), out);
    return kResultTrue;
}
tresult PLUGIN_API Controller::getParamValueByString(ParamID id, TChar* text, ParamValue& v) {
    const int i = mq5::paramIndex(id);
    if (i < 0) return EditController::getParamValueByString(id, text, v);
    String128 copy{}; for (int k = 0; k < 127 && text[k]; ++k) copy[k] = text[k];
    char ascii[256]; UString(copy, 128).toAscii(ascii, 256);
    double n;
    if (!mq5::parseParam(mq5::paramTable()[size_t(i)], ascii, n)) return kResultFalse;
    v = n;
    return kResultTrue;
}
IPlugView* PLUGIN_API Controller::createView(FIDString name) {
    // Without a view FL Studio shows only its wrapper bar and the plug-in looks dead.
    if (!name || FIDStringsEqual(name, ViewType::kEditor) == false) return nullptr;
    return createEditorView(this);
}
ParamValue PLUGIN_API Controller::normalizedParamToPlain(ParamID id, ParamValue v) {
    const int i = mq5::paramIndex(id);
    return i < 0 ? v : mq5::toPhysical(mq5::paramTable()[size_t(i)], v);
}
ParamValue PLUGIN_API Controller::plainParamToNormalized(ParamID id, ParamValue v) {
    const int i = mq5::paramIndex(id);
    return i < 0 ? v : mq5::toNormalized(mq5::paramTable()[size_t(i)], v);
}
tresult PLUGIN_API Controller::notify(IMessage* message) {
    if (message && message->getMessageID() && std::string(message->getMessageID()) == kLiveMessage) {
        int64 id = 0;
        if (message->getAttributes() && message->getAttributes()->getInt("id", id) == kResultOk) live = liveLookup(id);
        return kResultOk;
    }
    return EditController::notify(message);
}
} // namespace mq5vst
