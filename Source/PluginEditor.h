#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "WaveformView.h"

class InversoLookAndFeel : public juce::LookAndFeel_V4
{
public:
    InversoLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&,
                               bool highlighted, bool down) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
};

class InversoEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit InversoEditor (InversoProcessor&);
    ~InversoEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void updateStatus();

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void addKnob (Knob&, const juce::String& paramId, const juce::String& name);

    InversoProcessor& proc;
    InversoLookAndFeel lnf;

    juce::TooltipWindow tooltips { this, 600 };
    WaveformView waveform;
    juce::TextButton captureButton { "CAPTURE" }, clearButton { "CLEAR" }, fitButton { "FIT" };
    juce::ToggleButton followButton { "FOLLOW" }, splitButton { "SPLIT" };
    juce::Label status;
    juce::Rectangle<int> reelsArea;
    double startTime = 0.0, lastFrame = 0.0, now = 0.0;
    float pulse = 0.0f, reelAngle = 0.0f;

    Knob decay, gap, damping, lowCut, highCut, width, duck, release, dry, wet;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InversoEditor)
};
