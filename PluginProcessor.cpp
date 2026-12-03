#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

//==============================================================================
VocalChainAudioProcessor::VocalChainAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    for (auto& b : sectionBypassed)
        b.store (false);
}

//==============================================================================
// Every knob in the plugin is defined here: id, name, min, max, default.
// v2: all 15 v1 parameters keep their id, order and (except where noted)
// range. New parameters are appended only: compKnee, airFreq, compAutoMakeup.
juce::AudioProcessorValueTreeState::ParameterLayout VocalChainAudioProcessor::createParameterLayout()
{
    using FloatParam = juce::AudioParameterFloat;
    using Range = juce::NormalisableRange<float>;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    auto add = [&params] (const char* id, const char* name,
                          float lo, float hi, float def, float skew = 1.0f)
    {
        params.push_back (std::make_unique<FloatParam> (juce::ParameterID { id, 1 }, name,
                                                         Range (lo, hi, 0.01f, skew), def));
    };

    add ("hpf",           "Rumble Cut (Hz)",     20.0f,  300.0f,   90.0f, 0.5f);
    add ("warmth",        "Warmth (dB)",         -6.0f,    6.0f,    0.0f);
    add ("mud",           "Mud Cleaner (dB)",     0.0f,    8.0f,    0.0f);
    add ("presence",      "Presence (dB)",       -6.0f,    6.0f,    0.0f);
    add ("deEssAmount",   "De-Esser Amount",      0.0f,  100.0f,   30.0f);
    add ("deEssFreq",     "De-Esser Pitch (Hz)", 4000.0f, 9000.0f, 6500.0f);
    add ("saturation",    "Warm Glow",            0.0f,  100.0f,   10.0f);
    // v2: threshold range widened -50..0 (was -40..0), default -20 (was -18),
    // so a normal vocal actually crosses the threshold and compresses.
    add ("compThreshold", "Comp Threshold (dB)", -50.0f,    0.0f,  -20.0f);
    add ("compRatio",     "Comp Ratio",           1.0f,   10.0f,    3.0f);
    add ("compAttack",    "Comp Attack (ms)",     1.0f,  100.0f,   10.0f, 0.5f);
    add ("compRelease",   "Comp Release (ms)",   20.0f,  500.0f,  120.0f, 0.5f);
    add ("compMix",       "Comp Mix",             0.0f,  100.0f,   100.0f);
    add ("compMakeup",    "Comp Makeup (dB)",     0.0f,   12.0f,    2.0f);
    // v2: air range widened 0..12 dB (was 0..10), default still 2 dB.
    add ("air",           "Air (dB)",             0.0f,   12.0f,    2.0f);
    add ("output",        "Output Volume (dB)", -12.0f,   12.0f,    0.0f);

    // --- v2 additions (appended, v1 ids/order untouched) ---
    add ("compKnee",      "Comp Knee (dB)",       0.0f,   10.0f,    6.0f);
    add ("airFreq",       "Air Frequency (Hz)", 8000.0f, 16000.0f, 10000.0f, 0.5f);
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "compAutoMakeup", 1 }, "Comp Auto Makeup", false));

    return { params.begin(), params.end() };
}

//==============================================================================
void VocalChainAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;

    juce::dsp::ProcessSpec spec { sampleRate,
                                  (juce::uint32) samplesPerBlock,
                                  (juce::uint32) getTotalNumOutputChannels() };

    highPass.prepare (spec);
    lowShelf.prepare (spec);
    midBell.prepare (spec);
    highBell.prepare (spec);
    airShelf.prepare (spec);
    deEssBand.prepare (spec);

    highPass.reset();   lowShelf.reset();  midBell.reset();
    highBell.reset();   airShelf.reset();  deEssBand.reset();

    // Pre-size work buffers once; processBlock only grows them if a larger
    // block ever arrives (no per-block audio-thread allocation in v2).
    const int numCh = juce::jmax (1, (int) spec.numChannels);
    dryBuffer.setSize (numCh, samplesPerBlock);
    sibBuffer.setSize (numCh, samplesPerBlock);
    bufferCapacitySamples = samplesPerBlock;

    deEssEnvelope = 0.0f;
    deEssGainSmooth = 1.0f;
    compLevelDb = -60.0f;
    compSmoothedGR = 0.0f;
    compAutoMakeupDb = 0.0f;
    compDisplayGR = 0.0f;
    gainReductionDb = 0.0f;

    filterCache.valid = false;
    updateFilters();
}

bool VocalChainAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

void VocalChainAudioProcessor::ensureBufferCapacity (juce::AudioBuffer<float>& buf,
                                                     int numCh, int numSamples)
{
    if (numSamples > bufferCapacitySamples || buf.getNumChannels() < numCh)
    {
        const int newSize = juce::jmax (numSamples, bufferCapacitySamples);
        buf.setSize (juce::jmax (numCh, buf.getNumChannels()), newSize, false, false, true);
        bufferCapacitySamples = newSize;
    }
}

//==============================================================================
// Soft-knee gain computer (standard textbook knee). Returns GR in dB.
float VocalChainAudioProcessor::kneeGainReduction (float levelDb, float thresholdDb,
                                                   float ratio, float kneeDb)
{
    if (ratio <= 1.0f)
        return 0.0f;

    const float diff = levelDb - thresholdDb;
    const float slope = 1.0f - 1.0f / ratio;

    if (kneeDb <= 0.001f)
        return diff > 0.0f ? diff * slope : 0.0f;

    if (2.0f * diff < -kneeDb)
        return 0.0f;
    if (2.0f * diff > kneeDb)
        return diff * slope;

    const float x = diff + kneeDb * 0.5f;
    return slope * (x * x) / (2.0f * kneeDb);
}

// C1-continuous soft clip above 0.95, bounded at 1.0.
float VocalChainAudioProcessor::softClip (float x)
{
    if (x > 0.95f)
        return 0.95f + 0.05f * std::tanh ((x - 0.95f) / 0.05f);
    if (x < -0.95f)
        return -0.95f + 0.05f * std::tanh ((x + 0.95f) / 0.05f);
    return x;
}

//==============================================================================
// Reads the knobs and rebuilds the EQ filters — but only when a relevant
// parameter actually changed (v1 rebuilt every processBlock).
void VocalChainAudioProcessor::updateFilters()
{
    auto get = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };

    const float hpf = get ("hpf"), warmth = get ("warmth"), mud = get ("mud");
    const float presence = get ("presence"), deEssFreqRaw = get ("deEssFreq");
    const float air = get ("air"), airFreqRaw = get ("airFreq");

    if (filterCache.valid
        && hpf == filterCache.hpf && warmth == filterCache.warmth
        && mud == filterCache.mud && presence == filterCache.presence
        && deEssFreqRaw == filterCache.deEssFreq && air == filterCache.air
        && airFreqRaw == filterCache.airFreq)
        return;

    filterCache = { hpf, warmth, mud, presence, deEssFreqRaw, air, airFreqRaw, true };

    const double sr = currentSampleRate;
    auto dbToGain = [] (float db) { return juce::Decibels::decibelsToGain (db); };

    // v2: air shelf now sits at the user-chosen airFreq (default 10 kHz),
    // not fixed at 12 kHz — that is why air is audible now.
    const float airFreq = (float) juce::jmin ((double) airFreqRaw, sr * 0.45);
    const float deEssFreq = (float) juce::jmin ((double) deEssFreqRaw, sr * 0.45);

    *highPass.state  = *Coeffs::makeHighPass   (sr, hpf, 0.707f);
    *lowShelf.state  = *Coeffs::makeLowShelf   (sr, 150.0f,  0.707f, dbToGain (warmth));
    *midBell.state   = *Coeffs::makePeakFilter (sr, 350.0f,  1.0f,   dbToGain (-mud));
    *highBell.state  = *Coeffs::makePeakFilter (sr, 3500.0f, 0.8f,   dbToGain (presence));
    *airShelf.state  = *Coeffs::makeHighShelf  (sr, airFreq, 0.707f, dbToGain (air));
    *deEssBand.state = *Coeffs::makeBandPass   (sr, deEssFreq, 2.0f);
}

//==============================================================================
void VocalChainAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    inputLevel = buffer.getMagnitude (0, numSamples);

    if (bypassed.load())
    {
        gainReductionDb = 0.0f;
        outputLevel = inputLevel.load();
        return;
    }

    auto get = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };

    updateFilters();

    juce::dsp::AudioBlock<float> block (buffer);
    juce::dsp::ProcessContextReplacing<float> ctx (block);

    // 1. Rumble cut (high-pass)
    if (! sectionBypassed[0].load())
        highPass.process (ctx);

    // 2. EQ: warmth, mud cleaner, presence
    if (! sectionBypassed[1].load())
    {
        lowShelf.process (ctx);
        midBell.process (ctx);
        highBell.process (ctx);
    }

    // 3. De-esser: find the harsh S band, turn it down only when it gets loud.
    // v2: softer gain law (exponent 0.5, was 0.7), 30 ms release (was 50 ms),
    // and the reduction gain itself is smoothed, so it no longer pumps.
    const float deEssAmt = get ("deEssAmount") * 0.01f;
    if (deEssAmt > 0.0f && ! sectionBypassed[2].load())
    {
        ensureBufferCapacity (sibBuffer, numCh, numSamples);
        for (int ch = 0; ch < numCh; ++ch)
            sibBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

        juce::dsp::AudioBlock<float> sibBlock (sibBuffer);
        deEssBand.process (juce::dsp::ProcessContextReplacing<float> (sibBlock));

        const float threshold = juce::Decibels::decibelsToGain (-10.0f - 25.0f * deEssAmt);
        const float atk = std::exp (-1.0f / (0.001f * (float) currentSampleRate));
        const float rel = std::exp (-1.0f / (0.030f * (float) currentSampleRate));
        const float gainAtk = std::exp (-1.0f / (0.0005f * (float) currentSampleRate));
        const float gainRel = std::exp (-1.0f / (0.030f * (float) currentSampleRate));

        for (int i = 0; i < numSamples; ++i)
        {
            float level = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
                level = std::max (level, std::abs (sibBuffer.getSample (ch, i)));

            const float coeff = level > deEssEnvelope ? atk : rel;
            deEssEnvelope = coeff * deEssEnvelope + (1.0f - coeff) * level;

            float targetGain = 1.0f;
            if (deEssEnvelope > threshold)
                targetGain = std::pow (threshold / deEssEnvelope, 0.5f);

            const float gCoeff = targetGain < deEssGainSmooth ? gainAtk : gainRel;
            deEssGainSmooth = gCoeff * deEssGainSmooth + (1.0f - gCoeff) * targetGain;

            const float cut = 1.0f - deEssGainSmooth;
            if (cut > 0.0f)
                for (int ch = 0; ch < numCh; ++ch)
                    buffer.getWritePointer (ch)[i] -= sibBuffer.getSample (ch, i) * cut;
        }
    }

    // 4. Warm Glow (soft saturation) — v2 drive softened (1 + sat*3.2, was *5)
    // so loud vocals do not harden after the compressor.
    const float sat = get ("saturation") * 0.01f;
    if (sat > 0.0f && ! sectionBypassed[3].load())
    {
        const float drive = 1.0f + sat * 3.2f;
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* d = buffer.getWritePointer (ch);
            for (int i = 0; i < numSamples; ++i)
                d[i] = std::tanh (drive * d[i]) / drive;
        }
    }

    // 5. Compressor — v2 custom soft-knee gain computer with TRUE gain
    // reduction, replacing JUCE dsp::Compressor (hard knee, no GR readout).
    // Stereo-linked: one detector, one gain for both channels.
    if (! sectionBypassed[4].load())
    {
        const float mix = get ("compMix") * 0.01f;
        ensureBufferCapacity (dryBuffer, numCh, numSamples);
        for (int ch = 0; ch < numCh; ++ch)
            dryBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

        const float thr = get ("compThreshold");
        const float ratio = get ("compRatio");
        const float knee = get ("compKnee");
        const float atkC = std::exp (-1.0f / (get ("compAttack") * 0.001f * (float) currentSampleRate));
        const float relC = std::exp (-1.0f / (get ("compRelease") * 0.001f * (float) currentSampleRate));
        const bool autoMakeup = get ("compAutoMakeup") > 0.5f;

        for (int i = 0; i < numSamples; ++i)
        {
            float level = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
                level = std::max (level, std::abs (buffer.getSample (ch, i)));

            const float levelDb = juce::Decibels::gainToDecibels (level, -60.0f);

            const float detCoeff = levelDb > compLevelDb ? atkC : relC;
            compLevelDb = detCoeff * compLevelDb + (1.0f - detCoeff) * levelDb;

            const float targetGR = kneeGainReduction (compLevelDb, thr, ratio, knee);
            const float grCoeff = targetGR > compSmoothedGR ? atkC : relC;
            compSmoothedGR = grCoeff * compSmoothedGR + (1.0f - grCoeff) * targetGR;

            // Peak-hold display GR with a slow decay, so the meter is readable.
            if (compSmoothedGR > compDisplayGR)
                compDisplayGR = compSmoothedGR;
            else
                compDisplayGR *= 0.9995f;

            const float gain = juce::Decibels::decibelsToGain (-compSmoothedGR);
            for (int ch = 0; ch < numCh; ++ch)
                buffer.getWritePointer (ch)[i] *= gain;
        }

        gainReductionDb = compDisplayGR;

        // Auto-makeup: slow follower (~0.6 s) tracking the smoothed GR, so
        // the vocal stays at the same loudness as you compress more.
        compAutoMakeupDb += 0.02f * (compSmoothedGR - compAutoMakeupDb);
        compAutoMakeupDb = juce::jlimit (0.0f, 12.0f, compAutoMakeupDb);
        const float makeup = get ("compMakeup") + (autoMakeup ? compAutoMakeupDb : 0.0f);
        buffer.applyGain (juce::Decibels::decibelsToGain (makeup));

        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* wet = buffer.getWritePointer (ch);
            auto* dry = dryBuffer.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i)
                wet[i] = dry[i] * (1.0f - mix) + wet[i] * mix;
        }
    }
    else
    {
        compDisplayGR *= 0.9f;
        gainReductionDb = compDisplayGR;
    }

    // 6. Air (high shelf at the user-chosen airFreq, default 10 kHz)
    if (! sectionBypassed[5].load())
        airShelf.process (ctx);

    // 7. Output volume, soft-clip above 0.95, and meter
    buffer.applyGain (juce::Decibels::decibelsToGain (get ("output")));
    for (int ch = 0; ch < numCh; ++ch)
    {
        auto* d = buffer.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i)
            d[i] = softClip (d[i]);
    }
    outputLevel = buffer.getMagnitude (0, numSamples);
}

//==============================================================================
// One-click presets. Order of numbers in each row:
// rumble, warmth, mud, presence, deEss, deEssPitch, glow,
// threshold, ratio, attack, release, mix, makeup, air, output,
// knee, airFreq, autoMakeup
// v2 retune: thresholds are lower and mixes below 100% so a normal vocal
// hits 3–6 dB of true GR on Clean/Warm (more on Punchy), and Bright & Airy
// is obviously brighter (air 7 dB at 11 kHz vs 3 dB at 10 kHz on Clean).
void VocalChainAudioProcessor::applyPreset (int presetIndex)
{
    static const char* ids[18] = { "hpf", "warmth", "mud", "presence", "deEssAmount", "deEssFreq",
                                   "saturation", "compThreshold", "compRatio", "compAttack",
                                   "compRelease", "compMix", "compMakeup", "air", "output",
                                   "compKnee", "airFreq", "compAutoMakeup" };

    static const float presets[5][18] = {
        {  90.0f,  0.0f, 0.0f, 0.0f, 30.0f, 6500.0f, 10.0f, -20.0f, 3.0f, 10.0f, 120.0f,  90.0f, 2.0f, 3.0f,  0.0f, 6.0f, 10000.0f, 1.0f }, // Starting Point
        {  90.0f,  0.0f, 1.5f, 1.5f, 40.0f, 6500.0f,  5.0f, -22.0f, 2.5f, 15.0f, 150.0f,  85.0f, 2.0f, 3.0f,  0.0f, 6.0f, 10000.0f, 1.0f }, // Clean and Natural
        {  80.0f,  2.5f, 2.0f, 0.5f, 50.0f, 6000.0f, 25.0f, -24.0f, 3.0f, 20.0f, 180.0f,  85.0f, 3.0f, 1.0f,  0.0f, 8.0f,  9000.0f, 1.0f }, // Warm and Smooth
        { 100.0f, -1.0f, 1.5f, 3.0f, 50.0f, 7000.0f, 10.0f, -20.0f, 3.0f, 10.0f, 120.0f,  80.0f, 2.0f, 7.0f,  0.0f, 6.0f, 11000.0f, 1.0f }, // Bright and Airy
        { 100.0f,  1.0f, 2.5f, 3.0f, 45.0f, 6500.0f, 30.0f, -26.0f, 4.0f,  5.0f, 100.0f,  70.0f, 4.0f, 3.0f, -1.0f, 4.0f, 10000.0f, 1.0f }  // Punchy Rap
    };

    presetIndex = juce::jlimit (0, 4, presetIndex);

    for (int i = 0; i < 18; ++i)
        if (auto* p = apvts.getParameter (ids[i]))
            p->setValueNotifyingHost (p->convertTo0to1 (presets[presetIndex][i]));
}

//==============================================================================
juce::AudioProcessorEditor* VocalChainAudioProcessor::createEditor()
{
    return new VocalChainAudioProcessorEditor (*this);
}

void VocalChainAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void VocalChainAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml != nullptr && xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

// Required by JUCE: creates the plugin
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VocalChainAudioProcessor();
}
