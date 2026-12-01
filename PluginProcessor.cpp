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
}

//==============================================================================
// Every knob in the plugin is defined here: id, name, min, max, default.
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
    add ("compThreshold", "Comp Threshold (dB)", -40.0f,    0.0f,  -18.0f);
    add ("compRatio",     "Comp Ratio",           1.0f,   10.0f,    3.0f);
    add ("compAttack",    "Comp Attack (ms)",     1.0f,  100.0f,   10.0f, 0.5f);
    add ("compRelease",   "Comp Release (ms)",   20.0f,  500.0f,  120.0f, 0.5f);
    add ("compMix",       "Comp Mix",             0.0f,  100.0f,  100.0f);
    add ("compMakeup",    "Comp Makeup (dB)",     0.0f,   12.0f,    2.0f);
    add ("air",           "Air (dB)",             0.0f,   10.0f,    2.0f);
    add ("output",        "Output Volume (dB)", -12.0f,   12.0f,    0.0f);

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
    compressor.prepare (spec);

    highPass.reset();   lowShelf.reset();  midBell.reset();
    highBell.reset();   airShelf.reset();  deEssBand.reset();
    compressor.reset();

    dryBuffer.setSize (juce::jmax (1, (int) spec.numChannels), samplesPerBlock);
    sibBuffer.setSize (juce::jmax (1, (int) spec.numChannels), samplesPerBlock);
    deEssEnvelope = 0.0f;

    updateFilters();
}

bool VocalChainAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

//==============================================================================
// Reads the knobs and rebuilds the EQ filters.
void VocalChainAudioProcessor::updateFilters()
{
    auto get = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    const double sr = currentSampleRate;
    auto dbToGain = [] (float db) { return juce::Decibels::decibelsToGain (db); };

    const float airFreq = (float) juce::jmin (12000.0, sr * 0.45);
    const float deEssFreq = (float) juce::jmin ((double) get ("deEssFreq"), sr * 0.45);

    *highPass.state  = *Coeffs::makeHighPass   (sr, get ("hpf"), 0.707f);
    *lowShelf.state  = *Coeffs::makeLowShelf   (sr, 150.0f,  0.707f, dbToGain (get ("warmth")));
    *midBell.state   = *Coeffs::makePeakFilter (sr, 350.0f,  1.0f,   dbToGain (-get ("mud")));
    *highBell.state  = *Coeffs::makePeakFilter (sr, 3500.0f, 0.8f,   dbToGain (get ("presence")));
    *airShelf.state  = *Coeffs::makeHighShelf  (sr, airFreq, 0.707f, dbToGain (get ("air")));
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

    auto get = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };

    inputLevel = buffer.getMagnitude (0, numSamples);
    updateFilters();

    juce::dsp::AudioBlock<float> block (buffer);
    juce::dsp::ProcessContextReplacing<float> ctx (block);

    // 1. Rumble cut (high-pass)
    highPass.process (ctx);

    // 2. EQ: warmth, mud cleaner, presence
    lowShelf.process (ctx);
    midBell.process (ctx);
    highBell.process (ctx);

    // 3. De-esser: find the harsh S band, turn it down only when it gets loud
    const float deEssAmt = get ("deEssAmount") * 0.01f;
    if (deEssAmt > 0.0f)
    {
        sibBuffer.setSize (numCh, numSamples, false, false, true);
        for (int ch = 0; ch < numCh; ++ch)
            sibBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

        juce::dsp::AudioBlock<float> sibBlock (sibBuffer);
        deEssBand.process (juce::dsp::ProcessContextReplacing<float> (sibBlock));

        const float threshold = juce::Decibels::decibelsToGain (-10.0f - 25.0f * deEssAmt);
        const float atk = std::exp (-1.0f / (0.001f * (float) currentSampleRate));
        const float rel = std::exp (-1.0f / (0.050f * (float) currentSampleRate));

        for (int i = 0; i < numSamples; ++i)
        {
            float level = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
                level = std::max (level, std::abs (sibBuffer.getSample (ch, i)));

            const float coeff = level > deEssEnvelope ? atk : rel;
            deEssEnvelope = coeff * deEssEnvelope + (1.0f - coeff) * level;

            float gain = 1.0f;
            if (deEssEnvelope > threshold)
                gain = std::pow (threshold / deEssEnvelope, 0.7f);

            for (int ch = 0; ch < numCh; ++ch)
                buffer.getWritePointer (ch)[i] -= sibBuffer.getSample (ch, i) * (1.0f - gain);
        }
    }

    // 4. Warm Glow (soft saturation)
    const float sat = get ("saturation") * 0.01f;
    if (sat > 0.0f)
    {
        const float drive = 1.0f + sat * 5.0f;
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* d = buffer.getWritePointer (ch);
            for (int i = 0; i < numSamples; ++i)
                d[i] = std::tanh (drive * d[i]) / drive;
        }
    }

    // 5. Compressor with a Mix knob for parallel compression
    const float mix = get ("compMix") * 0.01f;
    dryBuffer.setSize (numCh, numSamples, false, false, true);
    for (int ch = 0; ch < numCh; ++ch)
        dryBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

    compressor.setThreshold (get ("compThreshold"));
    compressor.setRatio     (get ("compRatio"));
    compressor.setAttack    (get ("compAttack"));
    compressor.setRelease   (get ("compRelease"));

    const float preRms = buffer.getRMSLevel (0, 0, numSamples);
    compressor.process (ctx);
    const float postRms = buffer.getRMSLevel (0, 0, numSamples);

    float reduction = 0.0f;
    if (preRms > 1.0e-5f && postRms > 1.0e-5f)
        reduction = juce::jmax (0.0f, juce::Decibels::gainToDecibels (preRms)
                                       - juce::Decibels::gainToDecibels (postRms));
    gainReductionDb = reduction;

    buffer.applyGain (juce::Decibels::decibelsToGain (get ("compMakeup")));

    for (int ch = 0; ch < numCh; ++ch)
    {
        auto* wet = buffer.getWritePointer (ch);
        auto* dry = dryBuffer.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
            wet[i] = dry[i] * (1.0f - mix) + wet[i] * mix;
    }

    // 6. Air (high shelf at 12 kHz)
    airShelf.process (ctx);

    // 7. Output volume and meter
    buffer.applyGain (juce::Decibels::decibelsToGain (get ("output")));
    outputLevel = buffer.getMagnitude (0, numSamples);
}

//==============================================================================
// One-click presets. Order of numbers in each row:
// rumble, warmth, mud, presence, deEss, deEssPitch, glow,
// threshold, ratio, attack, release, mix, makeup, air, output
void VocalChainAudioProcessor::applyPreset (int presetIndex)
{
    static const char* ids[15] = { "hpf", "warmth", "mud", "presence", "deEssAmount", "deEssFreq",
                                   "saturation", "compThreshold", "compRatio", "compAttack",
                                   "compRelease", "compMix", "compMakeup", "air", "output" };

    static const float presets[5][15] = {
        {  90.0f,  0.0f, 0.0f, 0.0f, 30.0f, 6500.0f, 10.0f, -18.0f, 3.0f, 10.0f, 120.0f, 100.0f, 2.0f, 2.0f,  0.0f }, // Starting Point
        {  90.0f,  0.0f, 1.5f, 1.5f, 40.0f, 6500.0f,  5.0f, -16.0f, 2.5f, 15.0f, 150.0f, 100.0f, 2.0f, 2.0f,  0.0f }, // Clean and Natural
        {  80.0f,  2.5f, 2.0f, 0.5f, 50.0f, 6000.0f, 25.0f, -20.0f, 3.0f, 20.0f, 180.0f, 100.0f, 3.0f, 1.0f,  0.0f }, // Warm and Smooth
        { 100.0f, -1.0f, 1.5f, 3.0f, 50.0f, 7000.0f, 10.0f, -18.0f, 3.0f, 10.0f, 120.0f,  80.0f, 2.0f, 5.0f,  0.0f }, // Bright and Airy
        { 100.0f,  1.0f, 2.5f, 3.0f, 45.0f, 6500.0f, 30.0f, -22.0f, 4.0f,  5.0f, 100.0f,  70.0f, 4.0f, 3.0f, -1.0f }  // Punchy Rap
    };

    presetIndex = juce::jlimit (0, 4, presetIndex);

    for (int i = 0; i < 15; ++i)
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
