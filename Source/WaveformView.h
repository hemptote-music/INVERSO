#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

namespace inverso
{
namespace Colours
{
    const juce::Colour background { 0xff0e0d13 };
    const juce::Colour panel      { 0xff16141d };
    const juce::Colour lane       { 0xff121018 };
    const juce::Colour outline    { 0xff2a2735 };
    const juce::Colour grid       { 0xff221f2c };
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

/** Shows the captured vocal and the reverse reverb on the song timeline:
    detailed min/max/RMS waveforms down to single samples, split or overlaid,
    dB grid, vertical zoom, a hover readout, plus the animations. */
class WaveformView : public juce::Component
{
public:
    explicit WaveformView (InversoProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    /** Called by the editor on every screen refresh. */
    void tick (double nowSeconds, double dt);

    void setFollowPlayhead (bool f) { follow = f; }
    void setSplitView (bool s)      { split = s; repaint(); }
    void zoomToFit();

    /** For tests and presets of the view. */
    void setVisibleRange (double startSample, double newSamplesPerPixel) { viewStart = startSample; samplesPerPixel = newSamplesPerPixel; needsFit = false; }
    void setHover (float x) { hoverX = x; }
    void setVerticalZoom (float z) { verticalZoom = z; }

private:
    struct Particle
    {
        double x;       // timeline sample
        float y;        // -1..1 relative to the lane half height
        double vx;      // samples per second
        float life, maxLife, size;
    };

    /** Something to draw: its peak summary, its raw audio and where it sits on the timeline. */
    struct Source
    {
        const inverso::Peaks* peaks = nullptr;
        const juce::AudioBuffer<float>* audio = nullptr;
        juce::int64 start = 0;
    };

    struct Stats { float mn = 0, mx = 0, rms = 0; bool valid = false; };

    Stats columnStats (const Source&, double s0, double s1) const;
    float sampleAt (const Source&, double pos) const;
    void drawLane (juce::Graphics&, const Source&, juce::Rectangle<float> area, float scale,
                   juce::Colour colour, float alpha) const;
    void drawDbGrid (juce::Graphics&, juce::Rectangle<float> area, float scale) const;
    void drawReadout (juce::Graphics&, juce::Rectangle<int> area, float playX);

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
    bool split = true;
    float verticalZoom = 1.0f;
    float hoverX = -1.0f;

    // lane geometry from the last paint (particles use it)
    juce::Rectangle<float> reverseLane;

    double now = 0.0;
    float pulse = 0.0f;
    float renderSweep = 0.0f;
    float fadeIn = 1.0f;
    std::vector<Particle> particles;
    juce::Random rng;
};
