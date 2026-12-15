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
    samplesPerPixel = juce::jlimit (0.05, maxSpp, samplesPerPixel);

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
    const float vocalMax = capture != nullptr ? juce::jmax (1.0e-6f, capture->peaks.maxAbs) : 1.0f;
    const Source vocalSrc { capture != nullptr ? &capture->peaks : nullptr,
                            capture != nullptr ? &capture->audio : nullptr,
                            capture != nullptr ? capture->start : 0 };

    for (auto& p : particles)
    {
        p.x += p.vx * dt;
        p.y *= (float) std::pow (0.35, dt); // they converge on the centre line: into the word
        p.life += (float) dt;

        // a particle that reaches the voice disappears into the word
        const auto st = columnStats (vocalSrc, p.x, p.x + Peaks::baseBin * 2);
        if (st.valid && juce::jmax (-st.mn, st.mx) > 0.12f * vocalMax)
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

    const float revMax = juce::jmax (1.0e-6f, render->peaks.maxAbs);
    const Source revSrc { &render->peaks, &render->audio, render->start };
    const double visible = samplesPerPixel * getWidth();
    const bool playing = proc.isTransportPlaying();
    const double pos = (double) proc.getPlayPosition();

    auto trySpawn = [&] (double x)
    {
        const auto st = columnStats (revSrc, x, x + juce::jmax (samplesPerPixel, 64.0));
        if (! st.valid)
            return;

        const float v = juce::jmax (-st.mn, st.mx) / revMax;
        if (rng.nextFloat() > std::pow (v, 1.2f) * 1.6f)
            return;

        Particle p;
        p.x = x;
        p.y = (rng.nextFloat() * 2.0f - 1.0f) * juce::jmin (1.0f, st.rms / revMax * 1.6f);
        p.vx = visible * (0.06 + rng.nextDouble() * 0.10);
        p.life = 0.0f;
        p.maxLife = 0.6f + rng.nextFloat() * 1.0f;
        p.size = 1.8f + rng.nextFloat() * 2.4f;
        particles.push_back (p);
    };

    const int attempts = (int) std::ceil (dt * (playing ? 320.0 : 160.0));
    for (int i = 0; i < attempts && particles.size() < 550; ++i)
        trySpawn (viewStart + rng.nextDouble() * visible);

    if (playing && pos >= 0.0)
        for (int i = 0; i < attempts && particles.size() < 550; ++i)
            trySpawn (pos + rng.nextDouble() * visible * 0.25);
}

//==============================================================================
float WaveformView::sampleAt (const Source& src, double pos) const
{
    if (src.audio == nullptr)
        return 0.0f;

    const int n = src.audio->getNumSamples();
    const double rel = pos - (double) src.start;
    const int i = (int) std::floor (rel);
    if (i < 0 || i + 1 >= n)
        return 0.0f;

    const float* l = src.audio->getReadPointer (0);
    const float* r = src.audio->getReadPointer (juce::jmin (1, src.audio->getNumChannels() - 1));
    const float frac = (float) (rel - i);
    const float a = 0.5f * (l[i] + r[i]);
    const float b = 0.5f * (l[i + 1] + r[i + 1]);
    return a + (b - a) * frac;
}

WaveformView::Stats WaveformView::columnStats (const Source& src, double s0, double s1) const
{
    Stats st;
    if (src.peaks == nullptr || src.peaks->levels.empty())
        return st;

    const double rel0 = s0 - (double) src.start;
    const double rel1 = s1 - (double) src.start;
    const auto n = src.audio != nullptr ? (double) src.audio->getNumSamples()
                                        : (double) src.peaks->levels[0].mn.size() * Peaks::baseBin;

    if (rel1 <= 0.0 || rel0 >= n)
        return st;

    const double span = s1 - s0;

    // zoomed in: read the real samples
    if (span <= 64.0 && src.audio != nullptr)
    {
        const int i0 = juce::jmax (0, (int) std::ceil (rel0));
        const int i1 = juce::jmin ((int) n, (int) std::ceil (rel1));

        if (i1 <= i0)
        {
            const float v = sampleAt (src, 0.5 * (s0 + s1));
            return { v, v, std::abs (v), true };
        }

        const float* l = src.audio->getReadPointer (0);
        const float* r = src.audio->getReadPointer (juce::jmin (1, src.audio->getNumChannels() - 1));
        float mn = 1.0e9f, mx = -1.0e9f;
        double sq = 0.0;
        for (int i = i0; i < i1; ++i)
        {
            const float v = 0.5f * (l[i] + r[i]);
            mn = juce::jmin (mn, v);
            mx = juce::jmax (mx, v);
            sq += (double) v * v;
        }
        return { mn, mx, (float) std::sqrt (sq / (i1 - i0)), true };
    }

    // pick the coarsest level that still has at least one bin per pixel
    const Peaks::Level* level = &src.peaks->levels[0];
    for (const auto& lv : src.peaks->levels)
        if ((double) lv.binSize <= span)
            level = &lv;

    const auto numBins = (juce::int64) level->mn.size();
    auto b0 = (juce::int64) std::floor (rel0 / level->binSize);
    auto b1 = (juce::int64) std::ceil (rel1 / level->binSize) - 1;
    b0 = juce::jlimit ((juce::int64) 0, numBins - 1, b0);
    b1 = juce::jlimit (b0, numBins - 1, b1);

    float mn = 0.0f, mx = 0.0f;
    double sq = 0.0;
    for (auto b = b0; b <= b1; ++b)
    {
        mn = juce::jmin (mn, level->mn[(size_t) b]);
        mx = juce::jmax (mx, level->mx[(size_t) b]);
        sq += (double) level->rms[(size_t) b] * level->rms[(size_t) b];
    }
    return { mn, mx, (float) std::sqrt (sq / (double) (b1 - b0 + 1)), true };
}

void WaveformView::drawLane (juce::Graphics& g, const Source& src, juce::Rectangle<float> area, float scale,
                             juce::Colour colour, float alpha) const
{
    if (src.peaks == nullptr || alpha <= 0.0f)
        return;

    const float mid = area.getCentreY();
    const float half = area.getHeight() * 0.5f;
    const int w = getWidth();
    auto toY = [&] (float v) { return juce::jlimit (area.getY(), area.getBottom(), mid - v * scale * half); };

    // very close: draw the actual signal as a line, with dots on the samples
    if (samplesPerPixel < 1.5 && src.audio != nullptr)
    {
        juce::Path p;
        bool started = false;
        for (int x = 0; x <= w; ++x)
        {
            const double s = viewStart + x * samplesPerPixel;
            const double rel = s - (double) src.start;
            if (rel < 0.0 || rel >= src.audio->getNumSamples() - 1)
            {
                started = false;
                continue;
            }
            const float y = toY (sampleAt (src, s));
            if (! started) { p.startNewSubPath ((float) x, y); started = true; }
            else           p.lineTo ((float) x, y);
        }
        g.setColour (colour.withAlpha (alpha));
        g.strokePath (p, juce::PathStrokeType (1.6f));

        if (samplesPerPixel < 0.25)
        {
            const auto first = (juce::int64) std::ceil (viewStart);
            const auto last = (juce::int64) (viewStart + w * samplesPerPixel);
            for (auto k = first; k <= last; ++k)
            {
                const double rel = (double) (k - src.start);
                if (rel < 0.0 || rel >= src.audio->getNumSamples())
                    continue;
                const float x = (float) (((double) k - viewStart) / samplesPerPixel);
                const float y = toY (sampleAt (src, (double) k));
                g.fillEllipse (x - 2.5f, y - 2.5f, 5.0f, 5.0f);
            }
        }
        return;
    }

    const auto peakColour = colour.withAlpha (alpha * 0.45f);
    const auto rmsColour = colour.withAlpha (alpha);

    for (int x = 0; x < w; ++x)
    {
        const double s0 = viewStart + x * samplesPerPixel;
        const auto st = columnStats (src, s0, s0 + samplesPerPixel);
        if (! st.valid)
            continue;

        const float yTop = toY (st.mx);
        const float yBot = toY (st.mn);
        g.setColour (peakColour);
        g.fillRect ((float) x, yTop, 1.0f, juce::jmax (1.0f, yBot - yTop));

        const float rTop = juce::jmax (yTop, toY (st.rms));
        const float rBot = juce::jmin (yBot, toY (-st.rms));
        if (rBot > rTop)
        {
            g.setColour (rmsColour);
            g.fillRect ((float) x, rTop, 1.0f, rBot - rTop);
        }
    }
}

void WaveformView::drawDbGrid (juce::Graphics& g, juce::Rectangle<float> area, float scale) const
{
    const float mid = area.getCentreY();
    const float half = area.getHeight() * 0.5f;
    float lastH = 1.0e9f;

    g.setFont (juce::FontOptions (9.5f));
    for (int db : { 0, -6, -12, -18, -24, -36, -48 })
    {
        const float h = std::pow (10.0f, (float) db / 20.0f) * scale * half;
        if (h > half - 2.0f)
            continue;
        if (h < 10.0f || lastH - h < 14.0f)
            continue;
        lastH = h;

        g.setColour (Colours::grid);
        g.drawHorizontalLine ((int) (mid - h), area.getX(), area.getRight());
        g.drawHorizontalLine ((int) (mid + h), area.getX(), area.getRight());
        g.setColour (Colours::dimText.withAlpha (0.7f));
        g.drawText (juce::String (db), juce::Rectangle<float> (area.getRight() - 30.0f, mid - h - 11.0f, 26.0f, 10.0f),
                    juce::Justification::centredRight);
    }
}

void WaveformView::drawReadout (juce::Graphics& g, juce::Rectangle<int> body, float playX)
{
    juce::ignoreUnused (playX);
    if (hoverX < 0.0f || capture == nullptr)
        return;

    const double sr = capture->sampleRate;
    const double pos = viewStart + hoverX * samplesPerPixel;

    // crosshair
    g.setColour (Colours::text.withAlpha (0.35f));
    g.drawVerticalLine ((int) hoverX, (float) body.getY(), (float) body.getBottom());

    juce::String where = formatTime (pos / sr);
    {
        const double secs = pos / sr;
        const int ms = (int) std::floor ((secs - std::floor (secs)) * 1000.0);
        where << "." << juce::String (juce::jmax (0, ms)).paddedLeft ('0', 3);
    }

    if (capture->bpm > 0.0)
    {
        const int tsn = juce::jmax (1, capture->timeSigNumerator);
        const double beats = juce::jmax (0.0, pos / sr * capture->bpm / 60.0);
        const auto bar = (juce::int64) std::floor (beats / tsn) + 1;
        const int beat = (int) std::floor (std::fmod (beats, (double) tsn)) + 1;
        const int six = (int) std::floor ((beats - std::floor (beats)) * 4.0) + 1;
        where = "BAR " + juce::String (bar) + "." + juce::String (beat) + "." + juce::String (six) + "    " + where;
    }

    auto level = [&] (const Source& src, float gain)
    {
        const auto st = columnStats (src, pos - 2.0 * samplesPerPixel, pos + 2.0 * samplesPerPixel);
        const float a = st.valid ? juce::jmax (-st.mn, st.mx) * gain : 0.0f;
        return a < 1.0e-5f ? juce::String ("-inf dB")
                           : juce::String (juce::Decibels::gainToDecibels (a), 1) + " dB";
    };

    const float dryG = proc.apvts.getRawParameterValue ("dry")->load();
    const float wetG = proc.apvts.getRawParameterValue ("wet")->load();
    const juce::String vocal = "VOCAL " + level ({ &capture->peaks, &capture->audio, capture->start }, dryG);
    const juce::String rev = render != nullptr ? "REVERSE " + level ({ &render->peaks, &render->audio, render->start }, wetG)
                                               : juce::String ("REVERSE -");

    const float boxW = 250.0f, boxH = 40.0f;
    float bx = hoverX + 12.0f;
    if (bx + boxW > (float) body.getRight() - 4.0f)
        bx = hoverX - 12.0f - boxW;
    auto box = juce::Rectangle<float> (bx, (float) body.getY() + 6.0f, boxW, boxH);

    g.setColour (Colours::background.withAlpha (0.88f));
    g.fillRoundedRectangle (box, 5.0f);
    g.setColour (Colours::outline);
    g.drawRoundedRectangle (box, 5.0f, 1.0f);

    auto inner = box.reduced (8.0f, 4.0f);
    g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
    g.setColour (Colours::text);
    g.drawText (where, inner.removeFromTop (16.0f), juce::Justification::centredLeft);
    g.setFont (juce::FontOptions (11.5f));
    auto row = inner;
    g.setColour (Colours::vocal);
    g.drawText (vocal, row.removeFromLeft (boxW * 0.47f), juce::Justification::centredLeft);
    g.setColour (Colours::reverse);
    g.drawText (rev, row, juce::Justification::centredLeft);
}

//==============================================================================
float WaveformView::livePeakAt (const InversoProcessor::LiveRecording& lr, double s0, double s1) const
{
    if (lr.peaks == nullptr || lr.numBins <= 0)
        return 0.0f;

    const juce::int64 lastBin = juce::jmin ((juce::int64) lr.numBins - 1, (lr.maxPos - lr.origin) / InversoProcessor::liveBinSize);
    juce::int64 b0 = (juce::int64) std::floor ((s0 - (double) lr.origin) / InversoProcessor::liveBinSize);
    juce::int64 b1 = (juce::int64) std::floor ((s1 - (double) lr.origin) / InversoProcessor::liveBinSize);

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

//==============================================================================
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
        const double visible = samplesPerPixel * w;

        // ---- ruler ------------------------------------------------------------
        auto ruler = bounds.removeFromTop (rulerHeight);
        g.setColour (Colours::background);
        g.fillRect (ruler);
        auto body = bounds;

        // ---- lanes ------------------------------------------------------------
        juce::Rectangle<float> vocalLane, revLane;
        if (split)
        {
            auto b = body.toFloat();
            vocalLane = b.removeFromTop (b.getHeight() * 0.55f).reduced (0.0f, 2.0f);
            revLane = b.reduced (0.0f, 2.0f);
            g.setColour (Colours::lane);
            g.fillRect (vocalLane);
            g.fillRect (revLane);
        }
        else
        {
            vocalLane = revLane = body.toFloat().reduced (0.0f, 2.0f);
        }
        reverseLane = revLane;

        // ---- time grid: bars, and beats when there is room ----------------------
        g.setFont (juce::FontOptions (11.0f));
        if (capture->bpm > 0.0)
        {
            const int tsn = juce::jmax (1, capture->timeSigNumerator);
            const double samplesPerBeat = sr * 60.0 / capture->bpm;
            const double samplesPerBar = samplesPerBeat * tsn;

            if (samplesPerBeat / samplesPerPixel >= 28.0)
            {
                const auto firstBeat = (juce::int64) std::floor (viewStart / samplesPerBeat);
                for (auto b = juce::jmax ((juce::int64) 0, firstBeat); b * samplesPerBeat < viewStart + visible; ++b)
                {
                    const float x = (float) ((b * samplesPerBeat - viewStart) / samplesPerPixel);
                    g.setColour (Colours::grid);
                    g.drawVerticalLine ((int) x, (float) body.getY(), (float) body.getBottom());
                }
            }

            int step = 1;
            while (samplesPerBar * step / samplesPerPixel < 60.0)
                step *= 2;

            const auto firstBar = (juce::int64) std::floor (viewStart / (samplesPerBar * step)) * step;
            for (auto bar = juce::jmax ((juce::int64) 0, firstBar); bar * samplesPerBar < viewStart + visible; bar += step)
            {
                const float x = (float) ((bar * samplesPerBar - viewStart) / samplesPerPixel);
                g.setColour (Colours::outline);
                g.drawVerticalLine ((int) x, (float) ruler.getY() + 12.0f, (float) body.getBottom());
                g.setColour (Colours::dimText);
                g.drawText (juce::String (bar + 1), (int) x + 4, 0, 50, rulerHeight, juce::Justification::centredLeft);
            }
        }
        else
        {
            const double steps[] = { 0.05, 0.1, 0.25, 0.5, 1, 2, 5, 10, 15, 30, 60 };
            double step = 60;
            for (auto s : steps)
                if (s * sr / samplesPerPixel >= 70.0) { step = s; break; }

            const double firstT = std::floor (viewStart / sr / step) * step;
            for (double t = juce::jmax (0.0, firstT); t * sr < viewStart + visible; t += step)
            {
                const float x = (float) ((t * sr - viewStart) / samplesPerPixel);
                g.setColour (Colours::outline);
                g.drawVerticalLine ((int) x, (float) ruler.getY() + 12.0f, (float) body.getBottom());
                g.setColour (Colours::dimText);
                g.drawText (step < 1.0 ? juce::String (t, 2) + " s" : formatTime (t),
                            (int) x + 4, 0, 60, rulerHeight, juce::Justification::centredLeft);
            }
        }

        // ---- scales -------------------------------------------------------------
        const float wetGain = proc.apvts.getRawParameterValue ("wet")->load();
        const float dryGain = proc.apvts.getRawParameterValue ("dry")->load();
        const float vocalMax = juce::jmax (1.0e-6f, capture->peaks.maxAbs);
        const float revMax = render != nullptr ? juce::jmax (1.0e-6f, render->peaks.maxAbs) : 1.0f;

        float vocalScale, revScale;
        if (split)
        {
            vocalScale = verticalZoom * 0.92f / vocalMax;
            revScale = verticalZoom * 0.92f / revMax;
        }
        else
        {
            const float c = verticalZoom * 0.92f / juce::jmax (1.0e-6f, juce::jmax (vocalMax * juce::jmax (0.25f, dryGain),
                                                                                     revMax * wetGain));
            vocalScale = c * juce::jmax (0.25f, dryGain);
            revScale = c * wetGain;
        }

        drawDbGrid (g, vocalLane, vocalScale);
        if (split)
            drawDbGrid (g, revLane, revScale);

        const auto pos = proc.getPlayPosition();
        const bool playing = proc.isTransportPlaying();
        const float playX = (float) (((double) pos - viewStart) / samplesPerPixel);

        // ---- reverse reverb -------------------------------------------------------
        if (render != nullptr && ! proc.isRendering())
            drawLane (g, { &render->peaks, &render->audio, render->start }, revLane, revScale,
                      Colours::reverse, (split ? 1.0f : 0.85f) * fadeIn);

        // glow around the playhead, pulsing on the beat
        if (pos >= 0 && playing && playX > -200.0f && playX < (float) w + 200.0f)
        {
            const float radius = 110.0f + 70.0f * pulse;
            const float cy = revLane.getCentreY();
            juce::ColourGradient glow (Colours::reverse.withAlpha (0.08f + 0.16f * pulse), playX, cy,
                                       Colours::reverse.withAlpha (0.0f), playX + radius, cy, true);
            g.setGradientFill (glow);
            g.fillEllipse (playX - radius, cy - radius, radius * 2.0f, radius * 2.0f);
        }

        // reverse trail particles
        {
            g.saveState();
            g.reduceClipRegion (revLane.toNearestInt());
            const float midY = revLane.getCentreY();
            const float halfH = revLane.getHeight() * 0.5f;
            for (const auto& pt : particles)
            {
                const float x = (float) ((pt.x - viewStart) / samplesPerPixel);
                if (x < -10.0f || x > (float) w + 10.0f)
                    continue;

                float a = std::sin (juce::MathConstants<float>::pi * pt.life / pt.maxLife) * 0.9f;
                if (playing && pos >= 0)
                    a *= 1.0f + 1.2f * std::exp (-std::abs (x - playX) / 120.0f);
                a = juce::jlimit (0.0f, 1.0f, a);

                const float y = midY + pt.y * halfH * 0.9f;
                g.setColour (Colours::reverse.withAlpha (a * 0.16f));
                g.fillEllipse (x - pt.size * 2.5f, y - pt.size * 2.5f, pt.size * 5.0f, pt.size * 5.0f);
                g.setColour (Colours::reverseHot.withAlpha (a * 0.35f));
                g.drawLine (x - pt.size * 5.0f, y, x, y, pt.size * 0.6f);
                g.setColour (Colours::reverseHot.withAlpha (a));
                g.fillEllipse (x - pt.size * 0.5f, y - pt.size * 0.5f, pt.size, pt.size);
            }
            g.restoreState();
        }

        // ---- vocal ------------------------------------------------------------------
        drawLane (g, { &capture->peaks, &capture->audio, capture->start }, vocalLane, vocalScale,
                  Colours::vocal, split ? 0.95f : 0.8f);

        g.setColour (Colours::outline);
        g.drawHorizontalLine ((int) vocalLane.getCentreY(), 0.0f, (float) w);
        if (split)
            g.drawHorizontalLine ((int) revLane.getCentreY(), 0.0f, (float) w);

        // ---- lane labels / legend ---------------------------------------------------
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        if (split)
        {
            g.setColour (Colours::vocal.withAlpha (0.75f));
            g.drawText ("VOCAL", vocalLane.withTrimmedLeft (8).withHeight (16).translated (0, 4).toNearestInt(),
                        juce::Justification::centredLeft);
            g.setColour (Colours::reverse.withAlpha (0.9f));
            g.drawText ("REVERSE REVERB", revLane.withTrimmedLeft (8).withHeight (16).translated (0, 4).toNearestInt(),
                        juce::Justification::centredLeft);
        }
        else
        {
            auto legend = body.removeFromTop (20).removeFromLeft (200).translated (8, 4);
            g.setColour (Colours::vocal);
            g.fillEllipse (legend.removeFromLeft (10).toFloat().withSizeKeepingCentre (8, 8));
            g.drawText ("VOCAL", legend.removeFromLeft (60).withTrimmedLeft (4), juce::Justification::centredLeft);
            g.setColour (Colours::reverse);
            g.fillEllipse (legend.removeFromLeft (10).toFloat().withSizeKeepingCentre (8, 8));
            g.drawText ("REVERSE REVERB", legend.withTrimmedLeft (4), juce::Justification::centredLeft);
        }

        if (verticalZoom > 1.01f)
        {
            g.setColour (Colours::reverse.withAlpha (0.85f));
            g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            g.drawText (juce::String::fromUTF8 ("\xc3\x97") + juce::String (verticalZoom, 1) + " VERTICAL ZOOM",
                        juce::Rectangle<int> (w - 200, ruler.getBottom() + 4, 160, 16), juce::Justification::centredRight);
        }

        // ---- rewind animation while building ----------------------------------------
        if (proc.isRendering())
        {
            const float headX = (float) w * (1.0f - renderSweep);
            const auto area = revLane;
            auto done = juce::Rectangle<float> (headX, area.getY(), (float) w - headX, area.getHeight());

            g.saveState();
            g.reduceClipRegion (done.toNearestInt());
            g.setColour (Colours::reverse.withAlpha (0.10f));
            g.fillRect (done);
            const float offset = (float) std::fmod (now * 160.0, 24.0);
            for (float x = headX - 48.0f + (24.0f - offset); x < (float) w + 24.0f; x += 24.0f)
            {
                juce::Path stripe;
                stripe.addQuadrilateral (x, area.getBottom(), x + 10.0f, area.getBottom(),
                                         x + 50.0f, area.getY(), x + 40.0f, area.getY());
                g.fillPath (stripe);
            }
            g.restoreState();

            const float cy = area.getCentreY();
            g.setGradientFill (juce::ColourGradient (Colours::reverseHot.withAlpha (0.45f), headX, cy,
                                                     Colours::reverse.withAlpha (0.0f), headX + 50.0f, cy, true));
            g.fillRect (juce::Rectangle<float> (headX - 50.0f, area.getY(), 100.0f, area.getHeight()));
            g.setColour (Colours::reverseHot);
            g.fillRect (juce::Rectangle<float> (headX - 1.0f, area.getY(), 2.0f, area.getHeight()));

            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (juce::String::fromUTF8 ("\xe2\x97\x80\xe2\x97\x80 REWINDING  ")
                            + juce::String (juce::roundToInt (proc.getRenderProgress() * 100.0f)) + "%",
                        juce::Rectangle<int> ((int) headX - 160, (int) area.getY() + 8, 150, 18), juce::Justification::centredRight);
        }

        // ---- playhead -----------------------------------------------------------------
        if (pos >= 0 && playX >= 0 && playX < (float) w)
        {
            g.setColour (Colours::text.withAlpha (playing ? 0.75f + 0.25f * pulse : 0.4f));
            const float thick = playing ? 1.0f + 2.0f * pulse : 1.0f;
            g.fillRect (juce::Rectangle<float> (playX - thick * 0.5f, (float) rulerHeight, thick, (float) getHeight()));
        }

        drawReadout (g, bounds, playX);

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
    hoverX = e.position.x;
    clampView();
    repaint();
}

void WaveformView::mouseMove (const juce::MouseEvent& e)
{
    hoverX = e.position.x;
    repaint();
}

void WaveformView::mouseExit (const juce::MouseEvent&)
{
    hoverX = -1.0f;
    repaint();
}

void WaveformView::mouseDoubleClick (const juce::MouseEvent&)
{
    verticalZoom = 1.0f;
    zoomToFit();
    repaint();
}

void WaveformView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (capture == nullptr)
        return;

    if (e.mods.isAltDown()) // Option + wheel: vertical zoom
    {
        const float d = std::abs (wheel.deltaY) > std::abs (wheel.deltaX) ? wheel.deltaY : wheel.deltaX;
        verticalZoom = juce::jlimit (1.0f, 64.0f, verticalZoom * std::pow (2.0f, d * 2.0f));
    }
    else if (std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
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
