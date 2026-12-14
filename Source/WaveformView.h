#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

namespace inverso
{
namespace Colours
{
    const juce::Colour background { 0xff0f1014 };
    const juce::Colour panel      { 0xff17181e };
    const juce::Colour outline    { 0xff2a2c35 };
    const juce::Colour text       { 0xffe8e8ee };
    const juce::Colour dimText    { 0xff8a8c99 };
    const juce::Colour vocal      { 0xffeef0f6 };
    const juce::Colour reverse    { 0xffb18cff }; // lilac
    const juce::Colour record     { 0xffff4d5e };
}
}

/** Shows the captured vocal with the reverse reverb on top, aligned to the song timeline. */
class WaveformView : public juce::Component
{
public:
    explicit WaveformView (InversoProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    /** Called by the editor ~30 times a second. */
    void tick();

    void setFollowPlayhead (bool f) { follow = f; }
    void zoomToFit();

private:
    float peakAt (const inverso::Peaks&, juce::int64 bufferStart, double s0, double s1) const;
    void clampView();
    juce::Range<double> contentRange() const;

    InversoProcessor& proc;
    std::shared_ptr<const inverso::Capture> capture;
    std::shared_ptr<const inverso::Render> render;

    double viewStart = 0.0;     // timeline samples at x = 0
    double samplesPerPixel = 512.0;
    double dragStartView = 0.0;
    bool follow = true;
    bool needsFit = true;
};
