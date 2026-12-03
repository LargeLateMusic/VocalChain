#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

class VocalChainAudioProcessorEditor : public juce::AudioProcessorEditor,
                                       private juce::Timer
{
public:
    explicit VocalChainAudioProcessorEditor (VocalChainAudioProcessor&);
    ~VocalChainAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        juce::Slider slider;
        juce::Label name;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    struct Section
    {
        juce::String title;
        juce::Colour colour;
        juce::Rectangle<int> area;
        std::vector<Knob*> knobs;
        // Per-section bypass toggle (editor state, not a parameter)
        std::unique_ptr<juce::TextButton> bypassButton;
        int bypassIndex = -1;
    };

    void timerCallback() override;
    void beginSection (const juce::String& title, juce::Colour colour, int bypassIndex);
    void addKnob (const juce::String& paramId, const juce::String& label,
                  const juce::String& tip, const juce::String& suffix);
    void layoutRow (juce::Rectangle<int> row, size_t first, size_t last);
    void snapshotTo (std::array<float, 18>& slot);
    void recallFrom (const std::array<float, 18>& slot);

    static constexpr const char* paramIds[18] = {
        "hpf", "warmth", "mud", "presence", "deEssAmount", "deEssFreq",
        "saturation", "compThreshold", "compRatio", "compAttack",
        "compRelease", "compMix", "compMakeup", "air", "output",
        "compKnee", "airFreq", "compAutoMakeup"
    };

    VocalChainAudioProcessor& audioProcessor;
    juce::OwnedArray<Knob> knobs;
    std::vector<Section> sections;
    juce::OwnedArray<juce::TextButton> presetButtons;
    juce::TextButton bypassButton { "Bypass" };
    juce::TextButton buttonA { "A" };
    juce::TextButton buttonB { "B" };
    juce::ToggleButton autoMakeupButton { "Auto Makeup" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoMakeupAttachment;
    juce::TooltipWindow tooltip { this, 400 };
    juce::Rectangle<int> meterArea;
    juce::Rectangle<int> grMeterArea; // vertical GR meter inside the compressor card
    float smoothIn = 0.0f, smoothOut = 0.0f, smoothGR = 0.0f;

    // A/B snapshots (all 18 parameters)
    std::array<float, 18> slotA {}, slotB {};
    bool slotBValid = false;
    int activeSlot = 0; // 0 = A, 1 = B

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalChainAudioProcessorEditor)
};
