#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

namespace inverso
{
namespace Colours
{
    const juce::Colour background { 0xff0e0d13 };
    const juce::Colour panel      { 0xff16141d };
    const juce::Colour outline    { 0xff2a2735 };
    const juce::Colour text       { 0xffeceaf4 };
    const juce::Colour dimText    { 0xff8b879c };
    const juce::Colour vocal      { 0xfff1eff8 };
    const juce::Colour reverse    { 0xffb18cff }; // lilac
    const juce::Colour reverseHot { 0xffd9c6ff };
    const juce::Colour record     { 0xffff4d6d };
}

/** Beat pulse shared by every animated part: 1 on the beat, decays to 0. */
float beatPulse (const InversoProcessor&, double timeSeconds);

/** Draws "INVERSO" with the E mirrored. */
void drawLogo (juce::Graphics&, juce::Rectangle<float> area, float height, float glow);
}

/** Shows the captured vocal with the reverse reverb on top, aligned to the song timeline,
    with the live recording, the reverse particle trail and the rewind animation. */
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

    /** Called by the editor on every screen refresh. */
    void tick (double nowSeconds, double dt);

    void setFollowPlayhead (bool f) { follow = f; }
    void zoomToFit();

private:
    struct Particle
    {
        double x;       // timeline sample
        float y;        // -1..1 relative to the half height
        double vx;      // samples per second
        float life, maxLife, size;
    };

    float peakAt (const inverso::Peaks&, juce::int64 bufferStart, double s0, double s1) const;
    float livePeakAt (const InversoProcessor::LiveRecording&, double s0, double s1) const;
    void clampView();
    juce::Range<double> contentRange() const;
    void updateParticles (double dt);

    void paintRecording (juce::Graphics&, juce::Rectangle<int>);
    void paintEmpty (juce::Graphics&, juce::Rectangle<int>);

    InversoProcessor& proc;
    std::shared_ptr<const inverso::Capture> capture;
    std::shared_ptr<const inverso::Render> render;

    double viewStart = 0.0;     // timeline samples at x = 0
    double samplesPerPixel = 512.0;
    double dragStartView = 0.0;
    bool follow = true;
    bool needsFit = true;

    double now = 0.0;
    float pulse = 0.0f;
    float renderSweep = 0.0f;   // smoothed render progress for the rewind animation
    float fadeIn = 1.0f;        // waveform fade after a new render
    std::vector<Particle> particles;
    juce::Random rng;
};
