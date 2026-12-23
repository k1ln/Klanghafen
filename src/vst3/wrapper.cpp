// VST3 wrapper: maps a hafen::Processor onto a single-component VST3 effect.
#include <hafen/hafen.h>

#include <algorithm>
#include <cstring>

#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

constexpr uint32 stateMagic = 0x4841464E; // "HAFN"

class Wrapper : public SingleComponentEffect {
public:
    static FUnknown* create(void*) { return static_cast<IAudioProcessor*>(new Wrapper); }

    tresult PLUGIN_API initialize(FUnknown* context) SMTG_OVERRIDE
    {
        const tresult result = SingleComponentEffect::initialize(context);
        if (result != kResultOk)
            return result;

        processor_ = hafen::pluginInfo().create();
        const auto params = processor_->parameters();
        if (params.size() > hafen::maxParameters)
            return kResultFalse;

        addAudioInput(STR16("Input"), SpeakerArr::kStereo);
        addAudioOutput(STR16("Output"), SpeakerArr::kStereo);

        for (std::size_t i = 0; i < params.size(); ++i) {
            const auto& p = params[i];
            String128 title, unit;
            UString(title, 128).fromAscii(p.name);
            UString(unit, 128).fromAscii(p.unit);
            auto* rp = new RangeParameter(title, p.id, unit, p.min, p.max, p.def);
            parameters.addParameter(rp);
            processor_->setValue(i, p.def);
        }
        return kResultOk;
    }

    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* in, int32 numIns,
                                          SpeakerArrangement* out, int32 numOuts) SMTG_OVERRIDE
    {
        if (numIns != 1 || numOuts != 1 || in[0] != SpeakerArr::kStereo || out[0] != SpeakerArr::kStereo)
            return kResultFalse;
        return SingleComponentEffect::setBusArrangements(in, numIns, out, numOuts);
    }

    tresult PLUGIN_API setupProcessing(ProcessSetup& setup) SMTG_OVERRIDE
    {
        const tresult result = SingleComponentEffect::setupProcessing(setup);
        if (result == kResultOk)
            processor_->prepare(setup.sampleRate, setup.maxSamplesPerBlock);
        return result;
    }

    tresult PLUGIN_API process(ProcessData& data) SMTG_OVERRIDE
    {
        readChanges(data.inputParameterChanges);

        if (data.numSamples <= 0 || data.numInputs < 1 || data.numOutputs < 1)
            return kResultOk;

        auto& in = data.inputs[0];
        auto& out = data.outputs[0];
        const int channels = std::min(in.numChannels, out.numChannels);

        for (int c = 0; c < channels; ++c)
            if (out.channelBuffers32[c] != in.channelBuffers32[c])
                std::memcpy(out.channelBuffers32[c], in.channelBuffers32[c],
                            sizeof(float) * static_cast<std::size_t>(data.numSamples));

        processor_->process(out.channelBuffers32, channels, data.numSamples);
        out.silenceFlags = 0;
        return kResultOk;
    }

    tresult PLUGIN_API setState(IBStream* stream) SMTG_OVERRIDE
    {
        IBStreamer s(stream, kLittleEndian);
        uint32 magic = 0, count = 0;
        if (!s.readInt32u(magic) || magic != stateMagic || !s.readInt32u(count)
            || count > hafen::maxParameters)
            return kResultFalse;

        for (uint32 i = 0; i < count; ++i) {
            uint32 id = 0;
            float plain = 0;
            if (!s.readInt32u(id) || !s.readFloat(plain))
                return kResultFalse;
            if (auto* p = parameters.getParameter(id))
                apply(id, p->toNormalized(plain), true);
        }
        return kResultOk;
    }

    tresult PLUGIN_API getState(IBStream* stream) SMTG_OVERRIDE
    {
        IBStreamer s(stream, kLittleEndian);
        const auto params = processor_->parameters();
        s.writeInt32u(stateMagic);
        s.writeInt32u(static_cast<uint32>(params.size()));
        for (std::size_t i = 0; i < params.size(); ++i) {
            s.writeInt32u(params[i].id);
            s.writeFloat(processor_->value(i));
        }
        return kResultOk;
    }

    tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue v) SMTG_OVERRIDE
    {
        apply(id, v, true);
        return kResultOk;
    }

private:
    // Takes the last point of each queue; sample-accurate automation is not done yet.
    void readChanges(IParameterChanges* changes)
    {
        if (!changes)
            return;
        for (int32 q = 0; q < changes->getParameterCount(); ++q) {
            auto* queue = changes->getParameterData(q);
            if (!queue || queue->getPointCount() <= 0)
                continue;
            int32 offset = 0;
            ParamValue v = 0;
            if (queue->getPoint(queue->getPointCount() - 1, offset, v) == kResultOk)
                apply(queue->getParameterId(), v, false);
        }
    }

    void apply(ParamID id, ParamValue normalised, bool updateController)
    {
        const auto params = processor_->parameters();
        for (std::size_t i = 0; i < params.size(); ++i) {
            if (params[i].id != id)
                continue;
            const double n = std::clamp(normalised, 0.0, 1.0);
            processor_->setValue(i, static_cast<float>(params[i].min + n * (params[i].max - params[i].min)));
            if (updateController)
                SingleComponentEffect::setParamNormalized(id, n);
        }
    }

    std::unique_ptr<hafen::Processor> processor_;
};

} // namespace

bool InitModule() { return true; }
bool DeinitModule() { return true; }

extern "C" SMTG_EXPORT_SYMBOL IPluginFactory* PLUGIN_API GetPluginFactory()
{
    const auto& info = hafen::pluginInfo();
    if (!gPluginFactory) {
        static PFactoryInfo factory(info.vendor, "", "", Vst::kDefaultFactoryFlags);
        gPluginFactory = new CPluginFactory(factory);

        const TUID cid = INLINE_UID(info.uid[0], info.uid[1], info.uid[2], info.uid[3]);
        static PClassInfo2 componentClass(cid, PClassInfo::kManyInstances, kVstAudioEffectClass,
                                          info.name, 0, "Fx", info.vendor, info.version, kVstVersionString);
        gPluginFactory->registerClass(&componentClass, Wrapper::create);
    } else {
        gPluginFactory->addRef();
    }
    return gPluginFactory;
}
