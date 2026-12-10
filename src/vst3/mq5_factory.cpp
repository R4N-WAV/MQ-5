#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "vst3/mq5_controller.h"
#include "vst3/mq5_ids.h"
#include "vst3/mq5_processor.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

// Vendor R4N, product MQ-5, version from the VERSION file, category Fx|EQ (D12.1). No contact e-mail embedded.
BEGIN_FACTORY_DEF("R4N", "", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(mq5vst::kProcessorUID), PClassInfo::kManyInstances, kVstAudioEffectClass, "MQ-5",
           Vst::kDistributable, "Fx|EQ", MQ5_VERSION_STRING, kVstVersionString, mq5vst::Processor::createInstance)
DEF_CLASS2(INLINE_UID_FROM_FUID(mq5vst::kControllerUID), PClassInfo::kManyInstances, kVstComponentControllerClass,
           "MQ-5 Controller", 0, "", MQ5_VERSION_STRING, kVstVersionString, mq5vst::Controller::createInstance)
END_FACTORY
