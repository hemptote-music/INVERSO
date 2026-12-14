#include "WaveformView.h"

using namespace inverso;

namespace
{
    constexpr int rulerHeight = 20;

    juce::String formatTime (double seconds)
    {
        const int total = (int) std::floor (seconds);
        return juce::String (total / 60) + ":" + juce::String (total % 60).paddedLeft ('0', 2);
    }
}

WaveformView::WaveformView (InversoProcessor& p) : proc (p)
{
    setOpaque (true);
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
}

void WaveformView::resized()
{
    clampView();
}

juce::Range<double> WaveformView::contentRange() const
{
    if (capture == nullptr)
        return {};

    double s = (double) capture->start, e = (double) capture->end();
    if (render != nullptr)
    {
        s = juce::jmin (s, (double) render->start);
        e = juce::jmax (e, (double) render->end());
    }
    return { s, e };
}

void WaveformView::zoomToFit()
{
    const auto r = contentRange();
    if (r.isEmpty() || getWidth() <= 0)
        return;

    const double pad = r.getLength() * 0.02;
    samplesPerPixel = (r.getLength() + 2.0 * pad) / (double) getWidth();
    viewStart = r.getStart() - pad;
    needsFit = false;
}

void WaveformView::clampView()
{
    if (capture == nullptr || getWidth() <= 0)
        return;

    const auto r = contentRange();
    const double maxSpp = juce::jmax (1.0, r.getLength() * 1.2 / (double) getWidth());
    samplesPerPixel = juce::jlimit (0.5, maxSpp, samplesPerPixel);

    const double visible = samplesPerPixel * getWidth();
    viewStart = juce::jlimit (r.getStart() - visible * 0.5, r.getEnd() - visible * 0.5, viewStart);
}

void WaveformView::tick()
{
    auto c = proc.getCaptureForUI();
    auto r = proc.getRenderForUI();

    if (c != capture)
        needsFit = true;

    capture = std::move (c);
    render = std::move (r);

    if (needsFit && capture != nullptr && getWidth() > 0)
        zoomToFit();

    if (follow && proc.isTransportPlaying() && capture != nullptr && ! isMouseButtonDown())
    {
        const double pos = (double) proc.getPlayPosition();
        const double visible = samplesPerPixel * getWidth();
        if (pos >= 0.0 && (pos < viewStart || pos > viewStart + visible * 0.92))
            viewStart = pos - visible * 0.08;
    }

    repaint();
}

float WaveformView::peakAt (const Peaks& peaks, juce::int64 bufferStart, double s0, double s1) const
{
    if (peaks.values.empty())
        return 0.0f;

    const auto numBins = (juce::int64) peaks.values.size();
    juce::int64 b0 = (juce::int64) std::floor ((s0 - (double) bufferStart) / Peaks::binSize);
    juce::int64 b1 = (juce::int64) std::floor ((s1 - (double) bufferStart) / Peaks::binSize);

    if (b1 < 0 || b0 >= numBins)
        return 0.0f;

    b0 = juce::jlimit ((juce::int64) 0, numBins - 1, b0);
    b1 = juce::jlimit ((juce::int64) 0, numBins - 1, b1);

    float m = 0.0f;
    for (auto b = b0; b <= b1; ++b)
        m = juce::jmax (m, peaks.values[(size_t) b]);
    return m;
}

void WaveformView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds();
    g.fillAll (Colours::panel);

    const auto state = proc.getCaptureState();

    // ---- nothing captured yet -------------------------------------------------
    if (capture == nullptr || state == InversoProcessor::CaptureState::recording)
    {
        g.setColour (Colours::dimText);
        g.setFont (juce::FontOptions (15.0f));

        juce::String msg;
        if (state == InversoProcessor::CaptureState::recording)
        {
            const double secs = (double) proc.getRecordedLength() / juce::jmax (1.0, proc.getCurrentSampleRate());
            g.setColour (Colours::record);
            g.setFont (juce::FontOptions (28.0f, juce::Font::bold));
            g.drawText (juce::String::fromUTF8 ("\xe2\x97\x8f REC  ") + formatTime (secs),
                        bounds.withTrimmedBottom (40), juce::Justification::centred);
            g.setColour (Colours::dimText);
            g.setFont (juce::FontOptions (14.0f));
            msg = "Let the whole vocal play. Stop the transport (or press STOP) when it's done.";
            g.drawText (msg, bounds.withTrimmedTop (60), juce::Justification::centred);
            return;
        }

        if (state == InversoProcessor::CaptureState::armed)
            msg = "Armed. Press play in your DAW: INVERSO will read the vocal on this channel.";
        else
            msg = "Press CAPTURE, then play the vocal part. The reverse reverb is built from what it hears.";

        g.drawFittedText (msg, bounds.reduced (30), juce::Justification::centred, 3);
        return;
    }

    const double sr = capture->sampleRate;
    const int w = getWidth();

    // ---- ruler & grid ---------------------------------------------------------
    auto ruler = bounds.removeFromTop (rulerHeight);
    g.setColour (Colours::background);
    g.fillRect (ruler);

    g.setFont (juce::FontOptions (11.0f));
    const double visible = samplesPerPixel * w;

    if (capture->bpm > 0.0)
    {
        const double samplesPerBar = sr * 60.0 / capture->bpm * juce::jmax (1, capture->timeSigNumerator);
        int step = 1;
        while (samplesPerBar * step / samplesPerPixel < 60.0)
            step *= 2;

        const auto firstBar = (juce::int64) std::floor (viewStart / (samplesPerBar * step)) * step;
        for (auto bar = juce::jmax ((juce::int64) 0, firstBar); bar * samplesPerBar < viewStart + visible; bar += step)
        {
            const float x = (float) ((bar * samplesPerBar - viewStart) / samplesPerPixel);
            g.setColour (Colours::outline);
            g.drawVerticalLine ((int) x, (float) ruler.getBottom(), (float) getHeight());
            g.setColour (Colours::dimText);
            g.drawText (juce::String (bar + 1), (int) x + 4, 0, 50, rulerHeight, juce::Justification::centredLeft);
        }
    }
    else
    {
        const double steps[] = { 0.5, 1, 2, 5, 10, 15, 30, 60 };
        double step = 60;
        for (auto s : steps)
            if (s * sr / samplesPerPixel >= 70.0) { step = s; break; }

        const double firstT = std::floor (viewStart / sr / step) * step;
        for (double t = juce::jmax (0.0, firstT); t * sr < viewStart + visible; t += step)
        {
            const float x = (float) ((t * sr - viewStart) / samplesPerPixel);
            g.setColour (Colours::outline);
            g.drawVerticalLine ((int) x, (float) ruler.getBottom(), (float) getHeight());
            g.setColour (Colours::dimText);
            g.drawText (formatTime (t), (int) x + 4, 0, 50, rulerHeight, juce::Justification::centredLeft);
        }
    }

    // ---- waveforms ------------------------------------------------------------
    const float midY = (float) bounds.getCentreY();
    const float halfH = (float) bounds.getHeight() * 0.46f;

    const float wetGain = proc.apvts.getRawParameterValue ("wet")->load();
    const float dryGain = proc.apvts.getRawParameterValue ("dry")->load();

    float maxVocal = 0.0f, maxRev = 0.0f;
    for (auto v : capture->peaks.values) maxVocal = juce::jmax (maxVocal, v);
    if (render != nullptr)
        for (auto v : render->peaks.values) maxRev = juce::jmax (maxRev, v);

    const float norm = 1.0f / juce::jmax (1.0e-6f, juce::jmax (maxVocal * juce::jmax (0.25f, dryGain),
                                                                maxRev * wetGain));

    if (render != nullptr)
    {
        juce::Path p;
        p.startNewSubPath (0.0f, midY);
        std::vector<float> top ((size_t) w);
        for (int x = 0; x < w; ++x)
        {
            const double s0 = viewStart + x * samplesPerPixel;
            const float v = peakAt (render->peaks, render->start, s0, s0 + samplesPerPixel) * wetGain * norm;
            top[(size_t) x] = midY - juce::jmin (1.0f, v) * halfH;
            p.lineTo ((float) x, top[(size_t) x]);
        }
        for (int x = w - 1; x >= 0; --x)
            p.lineTo ((float) x, midY + (midY - top[(size_t) x]));
        p.closeSubPath();

        g.setColour (Colours::reverse.withAlpha (0.55f));
        g.fillPath (p);
        g.setColour (Colours::reverse.withAlpha (0.9f));
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }

    g.setColour (Colours::vocal.withAlpha (0.9f));
    for (int x = 0; x < w; ++x)
    {
        const double s0 = viewStart + x * samplesPerPixel;
        const float v = juce::jmin (1.0f, peakAt (capture->peaks, capture->start, s0, s0 + samplesPerPixel)
                                           * juce::jmax (0.25f, dryGain) * norm);
        if (v > 0.002f)
            g.drawVerticalLine (x, midY - v * halfH, midY + v * halfH + 1.0f);
    }

    g.setColour (Colours::outline);
    g.drawHorizontalLine ((int) midY, 0.0f, (float) w);

    // ---- playhead -------------------------------------------------------------
    const auto pos = proc.getPlayPosition();
    if (pos >= 0)
    {
        const float x = (float) (((double) pos - viewStart) / samplesPerPixel);
        if (x >= 0 && x < (float) w)
        {
            g.setColour (Colours::text.withAlpha (proc.isTransportPlaying() ? 0.9f : 0.4f));
            g.drawVerticalLine ((int) x, (float) rulerHeight, (float) getHeight());
        }
    }

    // ---- legend ---------------------------------------------------------------
    auto legend = getLocalBounds().removeFromTop (rulerHeight).removeFromRight (190);
    g.setColour (Colours::background);
    g.fillRect (legend);
    legend = legend.reduced (4, 4);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.setColour (Colours::vocal);
    g.fillEllipse (legend.removeFromLeft (10).toFloat().withSizeKeepingCentre (8, 8));
    g.drawText ("VOCAL", legend.removeFromLeft (60).withTrimmedLeft (4), juce::Justification::centredLeft);
    g.setColour (Colours::reverse);
    g.fillEllipse (legend.removeFromLeft (10).toFloat().withSizeKeepingCentre (8, 8));
    g.drawText ("REVERSE REVERB", legend.withTrimmedLeft (4), juce::Justification::centredLeft);

    if (std::abs (capture->sampleRate - proc.getCurrentSampleRate()) > 1.0)
    {
        g.setColour (Colours::record);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText ("Sample rate changed since the capture: press CAPTURE again.",
                    getLocalBounds().removeFromBottom (24), juce::Justification::centred);
    }
}

//==============================================================================
void WaveformView::mouseDown (const juce::MouseEvent&)
{
    dragStartView = viewStart;
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    viewStart = dragStartView - e.getDistanceFromDragStartX() * samplesPerPixel;
    clampView();
    repaint();
}

void WaveformView::mouseDoubleClick (const juce::MouseEvent&)
{
    zoomToFit();
    repaint();
}

void WaveformView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (capture == nullptr)
        return;

    if (std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
    {
        viewStart -= wheel.deltaX * getWidth() * samplesPerPixel * 0.5;
    }
    else
    {
        const double anchor = viewStart + e.position.x * samplesPerPixel;
        samplesPerPixel *= std::pow (2.0, -wheel.deltaY * 2.0);
        clampView();
        viewStart = anchor - e.position.x * samplesPerPixel;
    }

    clampView();
    repaint();
}
