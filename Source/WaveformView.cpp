#include "WaveformView.h"

using namespace inverso;

namespace
{
    constexpr int rulerHeight = 20;

    juce::String formatTime (double seconds)
    {
        const int total = (int) std::floor (juce::jmax (0.0, seconds));
        return juce::String (total / 60) + ":" + juce::String (total % 60).paddedLeft ('0', 2);
    }
}

//==============================================================================
float inverso::beatPulse (const InversoProcessor& p, double t)
{
    if (p.isTransportPlaying())
    {
        const double ppq = p.getPpqPosition();
        const double phase = ppq - std::floor (ppq);
        return (float) std::exp (-phase * 5.0);
    }
    // idle: slow breathing
    return (float) (0.15 + 0.15 * std::sin (t * juce::MathConstants<double>::twoPi * 0.35));
}

void inverso::drawLogo (juce::Graphics& g, juce::Rectangle<float> area, float height, float glow)
{
    juce::Font font (juce::FontOptions (height, juce::Font::bold));
    font.setExtraKerningFactor (0.12f);

    juce::GlyphArrangement ga;
    ga.addLineOfText (font, "INVERSO", 0.0f, 0.0f);

    const auto bb = ga.getBoundingBox (0, -1, true);
    const float dx = area.getX() - bb.getX();
    const float dy = area.getCentreY() - bb.getCentreY();

    for (int i = 0; i < ga.getNumGlyphs(); ++i)
    {
        juce::Path p;
        ga.getGlyph (i).createPath (p);
        p.applyTransform (juce::AffineTransform::translation (dx, dy));

        if (i == 3) // the E, mirrored
        {
            const auto b = p.getBounds();
            p.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f, b.getCentreX(), b.getCentreY()));

            if (glow > 0.01f)
                juce::DropShadow (Colours::reverse.withAlpha (juce::jlimit (0.0f, 1.0f, 0.35f + 0.65f * glow)),
                                  (int) (4 + 10 * glow), {}).drawForPath (g, p);

            g.setColour (Colours::reverse.interpolatedWith (Colours::reverseHot, glow));
        }
        else
        {
            g.setColour (Colours::text);
        }

        g.fillPath (p);
    }
}

//==============================================================================
WaveformView::WaveformView (InversoProcessor& p) : proc (p)
{
    setOpaque (true);
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    particles.reserve (600);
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

//==============================================================================
void WaveformView::tick (double nowSeconds, double dt)
{
    now = nowSeconds;
    pulse = beatPulse (proc, now);

    auto c = proc.getCaptureForUI();
    auto r = proc.getRenderForUI();

    if (c != capture)
    {
        needsFit = true;
        particles.clear();
    }

    if (r != render && r != nullptr)
        fadeIn = 0.0f; // a fresh render grows in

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

    fadeIn = juce::jmin (1.0f, fadeIn + (float) dt * 1.6f);

    if (proc.isRendering())
        renderSweep += (proc.getRenderProgress() - renderSweep) * (float) juce::jmin (1.0, dt * 6.0);
    else
        renderSweep = 0.0f;

    updateParticles (dt);
    repaint();
}

void WaveformView::updateParticles (double dt)
{
    for (auto& p : particles)
    {
        p.x += p.vx * dt;
        p.y *= (float) std::pow (0.35, dt); // they converge on the centre line: into the word
        p.life += (float) dt;

        // a particle that reaches the voice disappears into the word
        if (capture != nullptr && peakAt (capture->peaks, capture->start, p.x, p.x + Peaks::binSize) > 0.08f)
            p.life = juce::jmax (p.life, p.maxLife - 0.12f);
    }

    particles.erase (std::remove_if (particles.begin(), particles.end(),
                                     [] (const Particle& p) { return p.life >= p.maxLife; }),
                     particles.end());

    if (render == nullptr || proc.isRendering() || getWidth() <= 0 || capture == nullptr)
        return;

    const float wet = proc.apvts.getRawParameterValue ("wet")->load();
    if (wet <= 0.001f)
        return;

    float maxRev = 1.0e-6f;
    for (auto v : render->peaks.values) maxRev = juce::jmax (maxRev, v);

    const double visible = samplesPerPixel * getWidth();
    const bool playing = proc.isTransportPlaying();
    const double pos = (double) proc.getPlayPosition();

    auto trySpawn = [&] (double x)
    {
        const float v = peakAt (render->peaks, render->start, x, x + samplesPerPixel) / maxRev;
        if (rng.nextFloat() > std::pow (v, 1.2f) * 1.6f)
            return;

        Particle p;
        p.x = x;
        p.y = (rng.nextFloat() * 2.0f - 1.0f) * v * 0.85f;
        p.vx = visible * (0.06 + rng.nextDouble() * 0.10);
        p.life = 0.0f;
        p.maxLife = 0.6f + rng.nextFloat() * 1.0f;
        p.size = 1.8f + rng.nextFloat() * 2.4f;
        particles.push_back (p);
    };

    const int attempts = (int) std::ceil (dt * (playing ? 320.0 : 160.0));
    for (int i = 0; i < attempts && particles.size() < 550; ++i)
        trySpawn (viewStart + rng.nextDouble() * visible);

    // more just ahead of the playhead, where the swells are about to play
    if (playing && pos >= 0.0)
        for (int i = 0; i < attempts && particles.size() < 550; ++i)
            trySpawn (pos + rng.nextDouble() * visible * 0.25);
}

//==============================================================================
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

float WaveformView::livePeakAt (const InversoProcessor::LiveRecording& lr, double s0, double s1) const
{
    if (lr.peaks == nullptr || lr.numBins <= 0)
        return 0.0f;

    const juce::int64 lastBin = juce::jmin ((juce::int64) lr.numBins - 1, (lr.maxPos - lr.origin) / Peaks::binSize);
    juce::int64 b0 = (juce::int64) std::floor ((s0 - (double) lr.origin) / Peaks::binSize);
    juce::int64 b1 = (juce::int64) std::floor ((s1 - (double) lr.origin) / Peaks::binSize);

    if (b1 < 0 || b0 > lastBin)
        return 0.0f;

    b0 = juce::jlimit ((juce::int64) 0, lastBin, b0);
    b1 = juce::jlimit ((juce::int64) 0, lastBin, b1);

    float m = 0.0f;
    for (auto b = b0; b <= b1; ++b)
        m = juce::jmax (m, lr.peaks[(size_t) b].load (std::memory_order_relaxed));
    return m;
}

//==============================================================================
void WaveformView::paintEmpty (juce::Graphics& g, juce::Rectangle<int> bounds)
{
    // a big, faint, breathing logo
    const float logoH = 64.0f;
    juce::GlyphArrangement ga;
    ga.addLineOfText (juce::Font (juce::FontOptions (logoH, juce::Font::bold)), "INVERSO", 0, 0);
    const float w = ga.getBoundingBox (0, -1, true).getWidth() * 1.12f;

    g.saveState();
    g.setOpacity (0.10f + 0.08f * pulse);
    drawLogo (g, bounds.toFloat().withSizeKeepingCentre (w, 90.0f).translated (0, -24), logoH, pulse);
    g.restoreState();

    const auto state = proc.getCaptureState();
    const juce::String msg = state == InversoProcessor::CaptureState::armed
        ? "Armed. Press play in your DAW: INVERSO will read the vocal on this channel."
        : "Press CAPTURE, then play the vocal part. The reverse reverb is built from what it hears.";

    g.setColour (state == InversoProcessor::CaptureState::armed
                    ? Colours::record.withAlpha (0.6f + 0.4f * pulse) : Colours::dimText);
    g.setFont (juce::FontOptions (15.0f));
    g.drawFittedText (msg, bounds.reduced (30).withTrimmedTop (bounds.getHeight() / 2), juce::Justification::centredTop, 2);
}

void WaveformView::paintRecording (juce::Graphics& g, juce::Rectangle<int> bounds)
{
    const auto lr = proc.getLiveRecording();
    const double sr = juce::jmax (1.0, proc.getCurrentSampleRate());
    const double start = (double) lr.origin;
    const double end = juce::jmax ((double) lr.maxPos + sr * 2.0, start + sr * 15.0);
    const double spp = (end - start) / juce::jmax (1, getWidth());
    const float midY = (float) bounds.getCentreY() + 12.0f;
    const float halfH = (float) bounds.getHeight() * 0.38f;
    const float headX = (float) (((double) lr.maxPos - start) / spp);

    float maxV = 0.05f;
    for (int x = 0; x < (int) headX && x < getWidth(); x += 3)
        maxV = juce::jmax (maxV, livePeakAt (lr, start + x * spp, start + (x + 3) * spp));

    for (int x = 0; x < (int) headX && x < getWidth(); ++x)
    {
        const float v = juce::jmin (1.0f, livePeakAt (lr, start + x * spp, start + (x + 1) * spp) / maxV);
        const float nearHead = juce::jlimit (0.0f, 1.0f, 1.0f - (headX - (float) x) / 60.0f);
        g.setColour (Colours::vocal.interpolatedWith (Colours::reverseHot, nearHead).withAlpha (0.55f + 0.4f * nearHead));
        if (v > 0.003f)
            g.drawVerticalLine (x, midY - v * halfH, midY + v * halfH + 1.0f);
    }

    // write head
    g.setGradientFill (juce::ColourGradient (Colours::record.withAlpha (0.35f), headX, midY,
                                             Colours::record.withAlpha (0.0f), headX + 40.0f, midY, true));
    g.fillRect (juce::Rectangle<float> (headX - 40.0f, (float) bounds.getY(), 80.0f, (float) bounds.getHeight()));
    g.setColour (Colours::record);
    g.fillRect (juce::Rectangle<float> (headX - 1.0f, (float) bounds.getY(), 2.0f, (float) bounds.getHeight()));

    // REC badge
    const double secs = (double) proc.getRecordedLength() / sr;
    auto badge = bounds.reduced (14).removeFromTop (26).removeFromLeft (150).toFloat();
    g.setColour (Colours::record.withAlpha (0.5f + 0.5f * pulse));
    g.fillEllipse (badge.removeFromLeft (12).withSizeKeepingCentre (12, 12));
    g.setColour (Colours::text);
    g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    g.drawText ("REC  " + formatTime (secs), badge.withTrimmedLeft (8), juce::Justification::centredLeft);

    g.setColour (Colours::dimText);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (proc.isProcessingCapture() ? "Reading the take..."
                                           : "Let the whole vocal play, then stop the transport (or press STOP).",
                bounds.reduced (14).removeFromTop (26), juce::Justification::centredRight);
}

void WaveformView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds();
    g.fillAll (Colours::panel);

    const auto state = proc.getCaptureState();

    if (state == InversoProcessor::CaptureState::recording
        || state == InversoProcessor::CaptureState::finishing
        || proc.isProcessingCapture())
    {
        paintRecording (g, bounds);
    }
    else if (capture == nullptr)
    {
        paintEmpty (g, bounds);
    }
    else
    {
        const double sr = capture->sampleRate;
        const int w = getWidth();

        // ---- ruler & grid -----------------------------------------------------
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

        // ---- waveforms --------------------------------------------------------
        const float midY = (float) bounds.getCentreY();
        const float halfH = (float) bounds.getHeight() * 0.46f;
        const float wetGain = proc.apvts.getRawParameterValue ("wet")->load();
        const float dryGain = proc.apvts.getRawParameterValue ("dry")->load();

        float maxVocal = 0.0f, maxRev = 0.0f;
        for (auto v : capture->peaks.values) maxVocal = juce::jmax (maxVocal, v);
        if (render != nullptr)
            for (auto v : render->peaks.values) maxRev = juce::jmax (maxRev, v);

        const float norm = 1.0f / juce::jmax (1.0e-6f, juce::jmax (maxVocal * juce::jmax (0.25f, dryGain), maxRev * wetGain));

        const auto pos = proc.getPlayPosition();
        const bool playing = proc.isTransportPlaying();
        const float playX = (float) (((double) pos - viewStart) / samplesPerPixel);

        if (render != nullptr && ! proc.isRendering())
        {
            juce::Path p;
            std::vector<float> top ((size_t) w);
            p.startNewSubPath (0.0f, midY);
            for (int x = 0; x < w; ++x)
            {
                const double s0 = viewStart + x * samplesPerPixel;
                const float v = peakAt (render->peaks, render->start, s0, s0 + samplesPerPixel) * wetGain * norm * fadeIn;
                top[(size_t) x] = midY - juce::jmin (1.0f, v) * halfH;
                p.lineTo ((float) x, top[(size_t) x]);
            }
            for (int x = w - 1; x >= 0; --x)
                p.lineTo ((float) x, midY + (midY - top[(size_t) x]));
            p.closeSubPath();

            juce::ColourGradient grad (Colours::reverse.withAlpha (0.20f), 0.0f, midY - halfH,
                                       Colours::reverse.withAlpha (0.20f), 0.0f, midY + halfH, false);
            grad.addColour (0.5, Colours::reverse.withAlpha (0.65f));
            g.setGradientFill (grad);
            g.fillPath (p);
            g.setColour (Colours::reverse.withAlpha (0.85f * fadeIn));
            g.strokePath (p, juce::PathStrokeType (1.0f));
        }

        // glow around the playhead, pulsing on the beat
        if (pos >= 0 && playing && playX > -200.0f && playX < (float) w + 200.0f)
        {
            const float radius = 110.0f + 70.0f * pulse;
            juce::ColourGradient glow (Colours::reverse.withAlpha (0.10f + 0.18f * pulse), playX, midY,
                                       Colours::reverse.withAlpha (0.0f), playX + radius, midY, true);
            g.setGradientFill (glow);
            g.fillEllipse (playX - radius, midY - radius, radius * 2.0f, radius * 2.0f);
        }

        // reverse trail particles
        for (const auto& pt : particles)
        {
            const float x = (float) ((pt.x - viewStart) / samplesPerPixel);
            if (x < -10.0f || x > (float) w + 10.0f)
                continue;

            float a = std::sin (juce::MathConstants<float>::pi * pt.life / pt.maxLife) * 0.95f;
            if (playing && pos >= 0)
                a *= 1.0f + 1.2f * std::exp (-std::abs (x - playX) / 120.0f);
            a = juce::jlimit (0.0f, 1.0f, a);

            const float y = midY + pt.y * halfH;
            g.setColour (Colours::reverse.withAlpha (a * 0.18f));
            g.fillEllipse (x - pt.size * 2.5f, y - pt.size * 2.5f, pt.size * 5.0f, pt.size * 5.0f);
            // short trail behind it: it comes from the past and flows into the word
            g.setColour (Colours::reverseHot.withAlpha (a * 0.35f));
            g.drawLine (x - pt.size * 5.0f, y, x, y, pt.size * 0.6f);
            g.setColour (Colours::reverseHot.withAlpha (a));
            g.fillEllipse (x - pt.size * 0.5f, y - pt.size * 0.5f, pt.size, pt.size);
        }

        // vocal on top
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

        // ---- rewind animation while building ----------------------------------
        if (proc.isRendering())
        {
            const float headX = (float) w * (1.0f - renderSweep);
            auto done = juce::Rectangle<float> (headX, (float) bounds.getY(), (float) w - headX, (float) bounds.getHeight());

            g.saveState();
            g.reduceClipRegion (done.toNearestInt());
            g.setColour (Colours::reverse.withAlpha (0.10f));
            g.fillRect (done);
            // tape stripes running backwards
            const float offset = (float) std::fmod (now * 160.0, 24.0);
            for (float x = headX - 48.0f + (24.0f - offset); x < (float) w + 24.0f; x += 24.0f)
            {
                juce::Path stripe;
                stripe.addQuadrilateral (x, (float) bounds.getBottom(), x + 10.0f, (float) bounds.getBottom(),
                                         x + 50.0f, (float) bounds.getY(), x + 40.0f, (float) bounds.getY());
                g.fillPath (stripe);
            }
            g.restoreState();

            g.setGradientFill (juce::ColourGradient (Colours::reverseHot.withAlpha (0.45f), headX, midY,
                                                     Colours::reverse.withAlpha (0.0f), headX + 50.0f, midY, true));
            g.fillRect (juce::Rectangle<float> (headX - 50.0f, (float) bounds.getY(), 100.0f, (float) bounds.getHeight()));
            g.setColour (Colours::reverseHot);
            g.fillRect (juce::Rectangle<float> (headX - 1.0f, (float) bounds.getY(), 2.0f, (float) bounds.getHeight()));

            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (juce::String::fromUTF8 ("\xe2\x97\x80\xe2\x97\x80 REWINDING  ")
                            + juce::String (juce::roundToInt (proc.getRenderProgress() * 100.0f)) + "%",
                        juce::Rectangle<int> ((int) headX - 160, bounds.getY() + 8, 150, 18), juce::Justification::centredRight);
        }

        // ---- playhead -----------------------------------------------------------
        if (pos >= 0 && playX >= 0 && playX < (float) w)
        {
            g.setColour (Colours::text.withAlpha (playing ? 0.75f + 0.25f * pulse : 0.4f));
            const float thick = playing ? 1.0f + 2.0f * pulse : 1.0f;
            g.fillRect (juce::Rectangle<float> (playX - thick * 0.5f, (float) rulerHeight, thick, (float) getHeight()));
        }

        // ---- legend -------------------------------------------------------------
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

    // frame, breathing with the beat
    g.setColour (Colours::outline.interpolatedWith (Colours::reverse, 0.15f + 0.45f * pulse));
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 6.0f, 1.0f);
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
