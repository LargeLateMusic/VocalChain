#pragma once
#include <JuceHeader.h>

class VocalChainAudioProcessor : public juce::AudioProcessor
{
public:
    VocalChainAudioProcessor();
    ~VocalChainAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Late Reactz Vocal Chain"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Meter values read by the editor
    std::atomic<float> inputLevel { 0.0f };
    std::atomic<float> outputLevel { 0.0f };
    // TRUE gain reduction (dB) from the compressor gain computer, not RMS.
    std::atomic<float> gainReductionDb { 0.0f };

    // Global bypass (editor toggle, not a parameter — v1 sessions unaffected)
    std::atomic<bool> bypassed { false };
    // Per-section bypass, index 0..5 = Clean Up, Tone, De-Esser, Warm Glow,
    // Compressor, Air. Editor toggles, not parameters.
    std::atomic<bool> sectionBypassed[6];

    void applyPreset (int presetIndex);

private:
    using Filter = juce::dsp::IIR::Filter<float>;
    using Coeffs = juce::dsp::IIR::Coefficients<float>;
    using Duplicator = juce::dsp::ProcessorDuplicator<Filter, Coeffs>;

    Duplicator highPass, lowShelf, midBell, highBell, airShelf;
    Duplicator deEssBand;

    juce::AudioBuffer<float> dryBuffer, sibBuffer;
    int bufferCapacitySamples = 0;

    double currentSampleRate = 44100.0;
    float deEssEnvelope = 0.0f;
    float deEssGainSmooth = 1.0f;

    // --- Custom compressor (soft knee, true GR) state ---
    // Level detector (dBFS, smoothed) and smoothed gain reduction (dB).
    float compLevelDb = -60.0f;
    float compSmoothedGR = 0.0f;
    float compAutoMakeupDb = 0.0f;
    float compDisplayGR = 0.0f;

    // --- Cached filter parameters: rebuild coefficients only on change ---
    struct FilterCache
    {
        float hpf = -1.0f, warmth = -999.0f, mud = -999.0f, presence = -999.0f;
        float deEssFreq = -1.0f, air = -999.0f, airFreq = -1.0f;
        bool valid = false;
    } filterCache;

    void updateFilters();
    // Soft-knee gain computer: returns gain reduction in dB for a level in dB.
    static float kneeGainReduction (float levelDb, float thresholdDb,
                                    float ratio, float kneeDb);
    static float softClip (float x);

    void ensureBufferCapacity (juce::AudioBuffer<float>& buf, int numCh, int numSamples);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalChainAudioProcessor)
};
