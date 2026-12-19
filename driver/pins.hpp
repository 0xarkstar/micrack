#pragma once

namespace pins {
// Wave filter: host render -> DAC -> bridge, bridge -> ADC -> host capture.
// Topology filter: bridge -> speaker, microphone -> bridge.
enum WavePin : ULONG { send, toSpeaker, fromMic, record };
enum TopologyPin : ULONG { fromWave, speaker, mic, toWave };

static KSDATARANGE_AUDIO pcm = {
    {{sizeof(KSDATARANGE_AUDIO), 0, 0, 0, KSDATAFORMAT_TYPE_AUDIO,
      KSDATAFORMAT_SUBTYPE_PCM, KSDATAFORMAT_SPECIFIER_WAVEFORMATEX}},
    2, 16, 16, cable::rate, cable::rate
};
static KSDATARANGE analog = {{
    sizeof(KSDATARANGE), 0, 0, 0, KSDATAFORMAT_TYPE_AUDIO,
    KSDATAFORMAT_SUBTYPE_ANALOG, KSDATAFORMAT_SPECIFIER_NONE
}};
static PKSDATARANGE audioRanges[] = {&pcm.DataRange};
static PKSDATARANGE bridgeRanges[] = {&analog};

constexpr PCPIN_DESCRIPTOR host(KSPIN_DATAFLOW direction) {
    return {1, 1, 0, nullptr, {0, nullptr, 0, nullptr, 1, audioRanges, direction,
            KSPIN_COMMUNICATION_SINK, &KSCATEGORY_AUDIO, nullptr, {0}}};
}
constexpr PCPIN_DESCRIPTOR bridge(KSPIN_DATAFLOW direction, const GUID* kind = &KSCATEGORY_AUDIO) {
    return {0, 0, 0, nullptr, {0, nullptr, 0, nullptr, 1, bridgeRanges, direction,
            KSPIN_COMMUNICATION_NONE, kind, nullptr, {0}}};
}

static constexpr PCPIN_DESCRIPTOR wavePins[] = {
    host(KSPIN_DATAFLOW_IN), bridge(KSPIN_DATAFLOW_OUT),
    bridge(KSPIN_DATAFLOW_IN), host(KSPIN_DATAFLOW_OUT)
};
static constexpr PCPIN_DESCRIPTOR topoPins[] = {
    bridge(KSPIN_DATAFLOW_IN), bridge(KSPIN_DATAFLOW_OUT, &KSNODETYPE_SPEAKER),
    bridge(KSPIN_DATAFLOW_IN, &KSNODETYPE_MICROPHONE), bridge(KSPIN_DATAFLOW_OUT)
};
static PCNODE_DESCRIPTOR converters[] = {
    {0, nullptr, &KSNODETYPE_DAC, nullptr},
    {0, nullptr, &KSNODETYPE_ADC, nullptr}
};
static PCCONNECTION_DESCRIPTOR waveLinks[] = {
    {PCFILTER_NODE, send, 0, 1}, {0, 0, PCFILTER_NODE, toSpeaker},
    {PCFILTER_NODE, fromMic, 1, 1}, {1, 0, PCFILTER_NODE, record}
};
static PCCONNECTION_DESCRIPTOR topoLinks[] = {
    {PCFILTER_NODE, fromWave, PCFILTER_NODE, speaker},
    {PCFILTER_NODE, mic, PCFILTER_NODE, toWave}
};
static PCFILTER_DESCRIPTOR wave = {
    0, nullptr, sizeof(PCPIN_DESCRIPTOR), RTL_NUMBER_OF(wavePins), wavePins,
    sizeof(PCNODE_DESCRIPTOR), RTL_NUMBER_OF(converters), converters,
    RTL_NUMBER_OF(waveLinks), waveLinks, 0, nullptr
};
static PCFILTER_DESCRIPTOR topology = {
    0, nullptr, sizeof(PCPIN_DESCRIPTOR), RTL_NUMBER_OF(topoPins), topoPins,
    sizeof(PCNODE_DESCRIPTOR), 0, nullptr, RTL_NUMBER_OF(topoLinks), topoLinks, 0, nullptr
};

inline bool supported(PKSDATAFORMAT format) {
    if (!format || format->FormatSize < sizeof(KSDATAFORMAT) + sizeof(WAVEFORMATEX) ||
        !IsEqualGUID(format->MajorFormat, KSDATAFORMAT_TYPE_AUDIO) ||
        !IsEqualGUID(format->SubFormat, KSDATAFORMAT_SUBTYPE_PCM) ||
        !IsEqualGUID(format->Specifier, KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)) return false;
    auto& w = reinterpret_cast<PKSDATAFORMAT_WAVEFORMATEX>(format)->WaveFormatEx;
    if (w.nChannels != 2 || w.wBitsPerSample != 16 || w.nSamplesPerSec != cable::rate ||
        w.nBlockAlign != cable::bytes || w.nAvgBytesPerSec != cable::rate * cable::bytes)
        return false;
    if (w.wFormatTag == WAVE_FORMAT_PCM) return true;
    if (w.wFormatTag != WAVE_FORMAT_EXTENSIBLE || w.cbSize < 22 ||
        format->FormatSize < sizeof(KSDATAFORMAT_WAVEFORMATEXTENSIBLE)) return false;
    auto& x = reinterpret_cast<PKSDATAFORMAT_WAVEFORMATEXTENSIBLE>(format)->WaveFormatExt;
    return IsEqualGUID(x.SubFormat, KSDATAFORMAT_SUBTYPE_PCM) && x.Samples.wValidBitsPerSample == 16;
}
} // namespace pins
