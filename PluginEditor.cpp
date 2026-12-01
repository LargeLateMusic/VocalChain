#include "PluginEditor.h"

//==============================================================================
VocalChainAudioProcessorEditor::VocalChainAudioProcessorEditor (VocalChainAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    // Row 1: cleaning and tone
    beginSection ("1  Clean Up", juce::Colour (0xff4fc3f7));
    addKnob ("hpf",  "Rumble Cut", "Removes low rumble, desk bumps and mic handling noise. Higher = thinner sound.", " Hz");
    addKnob ("mud",  "Mud Cleaner", "Clears a boxy or cloudy sound. Turn up if the voice sounds muffled.", " dB");

    beginSection ("2  Tone", juce::Colour (0xffba68c8));
    addKnob ("warmth",   "Warmth",   "Adds body and weight to the voice (turn down for thinner).", " dB");
    addKnob ("presence", "Presence", "Pushes the voice forward so it cuts through the music.", " dB");

    beginSection ("3  Smooth S Sounds", juce::Colour (0xff4db6ac));
    addKnob ("deEssAmount", "Amount", "De-esser. Softens harsh S and T sounds. Turn up if S sounds hurt your ears.", " %");
    addKnob ("deEssFreq",   "Pitch",  "Where the harsh S sounds live. Higher voices usually need a higher number.", " Hz");

    beginSection ("4  Warm Glow", juce::Colour (0xffffb74d));
    addKnob ("saturation", "Glow", "Saturation. Adds gentle warmth and edge so the voice sits forward in a busy mix.", " %");

    // Row 2: compressor, air, volume
    beginSection ("5  Level Control (Compressor)", juce::Colour (0xff81c784));
    addKnob ("compThreshold", "Threshold", "Compressor threshold. The volume where the squeezing starts. Lower = more squeezing.", " dB");
    addKnob ("compRatio",     "Strength",  "Compressor ratio. How hard loud parts get pushed down.", " : 1");
    addKnob ("compAttack",    "Attack",    "How fast the compressor reacts. Slower lets the punch of each word through.", " ms");
    addKnob ("compRelease",   "Release",   "How fast it lets go after a loud part. Faster = more energetic.", " ms");
    addKnob ("compMix",       "Blend",     "Parallel compression. Under 100% mixes the natural voice back in for a more open sound.", " %");
    addKnob ("compMakeup",    "Boost",     "Makeup gain. Brings the level back up after the squeezing.", " dB");

    beginSection ("6  Air and Volume", juce::Colour (0xffe57373));
    addKnob ("air",    "Air",    "Adds sparkle and openness to the top end. A little goes a long way.", " dB");
    addKnob ("output", "Volume", "Final output volume. Use it to match the level of your original recording.", " dB");

    // Preset buttons
    const char* presetNames[5] = { "Starting Point", "Clean & Natural", "Warm & Smooth",
                                   "Bright & Airy", "Punchy Rap" };
    for (int i = 0; i < 5; ++i)
    {
        auto* b = presetButtons.add (new juce::TextButton (presetNames[i]));
        b->onClick = [this, i] { audioProcessor.applyPreset (i); };
        addAndMakeVisible (b);
    }

    setSize (820, 660);
    startTimerHz (30);
}

VocalChainAudioProcessorEditor::~VocalChainAudioProcessorEditor()
{
    stopTimer();
}

//==============================================================================
void VocalChainAudioProcessorEditor::beginSection (const juce::String& title, juce::Colour colour)
{
    sections.push_back ({ title, colour, {}, {} });
}

void VocalChainAudioProcessorEditor::addKnob (const juce::String& paramId, const juce::String& label,
                                              const juce::String& tip, const juce::String& suffix)
{
    auto* k = knobs.add (new Knob());
    sections.back().knobs.push_back (k);

    k->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 20);
    k->slider.setTextValueSuffix (suffix);
    k->slider.setTooltip (tip);
    k->slider.setColour (juce::Slider::rotarySliderFillColourId, sections.back().colour);
    k->slider.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
    k->slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);

    k->name.setText (label, juce::dontSendNotification);
    k->name.setJustificationType (juce::Justification::centred);
    k->name.setColour (juce::Label::textColourId, juce::Colours::white);
    k->name.setTooltip (tip);

    k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        audioProcessor.apvts, paramId, k->slider);

    addAndMakeVisible (k->slider);
    addAndMakeVisible (k->name);
}

//==============================================================================
void VocalChainAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff15171c));

    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (26.0f, juce::Font::bold));
    g.drawText ("LATE REACTZ VOCAL CHAIN", 16, 10, getWidth() - 32, 32, juce::Justification::centredLeft);

    g.setColour (juce::Colours::grey);
    g.setFont (14.0f);
    g.drawText ("Pick a starting sound, then fine-tune with the knobs. Hover over any knob for a tip.",
                16, 42, getWidth() - 32, 20, juce::Justification::centredLeft);

    for (auto& s : sections)
    {
        g.setColour (juce::Colour (0xff1f2229));
        g.fillRoundedRectangle (s.area.toFloat(), 10.0f);

        auto a = s.area;
        auto titleBar = a.removeFromTop (28);
        g.setColour (s.colour);
        g.setFont (juce::Font (15.0f, juce::Font::bold));
        g.drawText (s.title, titleBar.reduced (10, 0), juce::Justification::centredLeft);
    }

    // Meters
    auto m = meterArea;
    auto drawMeter = [&] (const juce::String& label, float frac, juce::Colour colour)
    {
        auto row = m.removeFromTop (26);
        g.setColour (juce::Colours::white);
        g.setFont (14.0f);
        g.drawText (label, row.removeFromLeft (190), juce::Justification::centredLeft);
        auto bar = row.reduced (0, 6).toFloat();
        g.setColour (juce::Colour (0xff2a2d35));
        g.fillRoundedRectangle (bar, 4.0f);
        g.setColour (colour);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * frac), 4.0f);
    };

    drawMeter ("Input Level", smoothIn, juce::Colour (0xff66bb6a));
    drawMeter ("Squeeze (Gain Reduction)", smoothGR, juce::Colour (0xffffa726));
    drawMeter ("Output Level", smoothOut,
               smoothOut > 0.95f ? juce::Colour (0xffef5350) : juce::Colour (0xff66bb6a));

    g.setColour (juce::Colours::grey);
    g.setFont (13.0f);
    g.drawText ("Tip: keep Output Level in the green. If it turns red, turn Volume down.",
                m, juce::Justification::centredLeft);
}

//==============================================================================
void VocalChainAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (16);
    area.removeFromTop (64);

    auto presetRow = area.removeFromTop (36);
    const int bw = presetRow.getWidth() / presetButtons.size();
    for (auto* b : presetButtons)
        b->setBounds (presetRow.removeFromLeft (bw).reduced (4, 0));

    area.removeFromTop (10);
    auto rowA = area.removeFromTop (200);
    area.removeFromTop (10);
    auto rowB = area.removeFromTop (200);
    area.removeFromTop (10);
    meterArea = area;

    layoutRow (rowA, 0, 4);
    layoutRow (rowB, 4, 6);
}

void VocalChainAudioProcessorEditor::layoutRow (juce::Rectangle<int> row, size_t first, size_t last)
{
    int totalKnobs = 0;
    for (auto i = first; i < last; ++i)
        totalKnobs += (int) sections[i].knobs.size();

    const int gap = 8;
    const int cell = (row.getWidth() - gap * (int) (last - first - 1)) / totalKnobs;

    for (auto i = first; i < last; ++i)
    {
        auto& s = sections[i];
        s.area = row.removeFromLeft (cell * (int) s.knobs.size());
        row.removeFromLeft (gap);

        auto inner = s.area.withTrimmedTop (30);
        for (auto* k : s.knobs)
        {
            auto c = inner.removeFromLeft (cell).reduced (4, 2);
            k->name.setBounds (c.removeFromTop (20));
            k->slider.setBounds (c);
        }
    }
}

//==============================================================================
void VocalChainAudioProcessorEditor::timerCallback()
{
    auto toFraction = [] (float linear)
    {
        const float db = juce::Decibels::gainToDecibels (linear, -60.0f);
        return juce::jlimit (0.0f, 1.0f, juce::jmap (db, -60.0f, 0.0f, 0.0f, 1.0f));
    };

    smoothIn  = juce::jmax (toFraction (audioProcessor.inputLevel.load()),  smoothIn  * 0.9f);
    smoothOut = juce::jmax (toFraction (audioProcessor.outputLevel.load()), smoothOut * 0.9f);
    smoothGR  = juce::jmax (juce::jlimit (0.0f, 1.0f, audioProcessor.gainReductionDb.load() / 12.0f),
                            smoothGR * 0.9f);
    repaint (meterArea);
}
