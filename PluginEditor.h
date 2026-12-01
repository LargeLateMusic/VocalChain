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
    };

    void timerCallback() override;
    void beginSection (const juce::String& title, juce::Colour colour);
    void addKnob (const juce::String& paramId, const juce::String& label,
                  const juce::String& tip, const juce::String& suffix);
    void layoutRow (juce::Rectangle<int> row, size_t first, size_t last);

    VocalChainAudioProcessor& audioProcessor;
    juce::OwnedArray<Knob> knobs;
    std::vector<Section> sections;
    juce::OwnedArray<juce::TextButton> presetButtons;
    juce::TooltipWindow tooltip { this, 400 };
    juce::Rectangle<int> meterArea;
    float smoothIn = 0.0f, smoothOut = 0.0f, smoothGR = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalChainAudioProcessorEditor)
};
