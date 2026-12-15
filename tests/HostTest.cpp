// Simulates a DAW: plays a fake vocal through the processor, captures, renders,
// plays back, reloads the state and draws the editor to a PNG.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "WaveformView.h"
#include <cstdio>

struct FakePlayHead : juce::AudioPlayHead
{
    juce::int64 time = 0;
    bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (playing);
        p.setTimeInSamples (time);
        p.setBpm (128.0);
        p.setTimeSignature (TimeSignature { 4, 4 });
        return p;
    }
};

static int failures = 0;
#define CHECK(cond, ...) do { std::printf ((cond) ? "ok:   " : "FAIL: "); std::printf (__VA_ARGS__); std::printf ("\n"); if (!(cond)) ++failures; } while (0)

static const double sr = 48000.0;
static const int block = 512;

// fake vocal: words (harmonic tone bursts) on the timeline
static float vocalAt (juce::int64 t, int ch)
{
    const double s = (double) t / sr;
    const double words[][2] = { { 5.0, 5.35 }, { 5.6, 5.9 }, { 6.5, 7.1 }, { 7.4, 7.7 }, { 8.6, 9.3 } };
    for (auto& w : words)
        if (s >= w[0] && s < w[1])
        {
            const double u = (s - w[0]) / (w[1] - w[0]);
            const double env = std::pow (std::sin (juce::MathConstants<double>::pi * u), 0.6)
                              * (0.65 + 0.35 * std::sin (2 * juce::MathConstants<double>::pi * 7.0 * s))
                              * (u < 0.12 ? 0.6 + 3.0 * u : 1.0);
            double v = 0;
            const double f0 = 200.0 + 30.0 * std::sin (2 * juce::MathConstants<double>::pi * 1.3 * s);
            for (int h = 1; h <= 8; ++h) v += std::sin (2 * juce::MathConstants<double>::pi * f0 * h * s + h) / (h * 0.9);
            const double noise = std::sin (t * 12.9898 + ch) * 43758.5453;
            v += (u < 0.1 ? 0.9 : 0.12) * (2.0 * (noise - std::floor (noise)) - 1.0);
            return (float) (0.22 * env * v) * (ch == 0 ? 1.0f : 0.98f);
        }
    return 0.0f;
}

static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

static void snap (juce::Component& c, const juce::String& name)
{
    auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
    juce::File png ("/home/claude/INVERSO/build/ui-" + name + ".png");
    png.deleteFile();
    juce::FileOutputStream os (png);
    juce::PNGImageFormat().writeImageToStream (img, os);
}

static void play (InversoProcessor& p, FakePlayHead& ph, double from, double to, juce::AudioBuffer<float>* record = nullptr)
{
    ph.playing = true;
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buf (2, block);
    for (juce::int64 t = (juce::int64) (from * sr); t < (juce::int64) (to * sr); t += block)
    {
        ph.time = t;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i)
                buf.setSample (ch, i, vocalAt (t + i, ch));
        p.processBlock (buf, midi);
        if (record != nullptr)
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                    if (t + i < record->getNumSamples())
                        record->setSample (ch, (int) (t + i), buf.getSample (ch, i));
    }
}

static void stop (InversoProcessor& p, FakePlayHead& ph)
{
    ph.playing = false;
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buf (2, block);
    buf.clear();
    p.processBlock (buf, midi);
}

static bool waitForRender (InversoProcessor& p, int timeoutMs)
{
    const auto start = juce::Time::getMillisecondCounter();
    while (juce::Time::getMillisecondCounter() - start < (juce::uint32) timeoutMs)
    {
        pump (50);
        if (p.getRenderForUI() != nullptr && ! p.isRendering())
            return true;
    }
    return false;
}

static double rms (const juce::AudioBuffer<float>& b, double from, double to, bool subtractDry)
{
    double s = 0; int n = 0;
    for (auto t = (juce::int64) (from * sr); t < (juce::int64) (to * sr); ++t, ++n)
    {
        double v = b.getSample (0, (int) t) - (subtractDry ? vocalAt (t, 0) : 0.0f);
        s += v * v;
    }
    return std::sqrt (s / juce::jmax (1, n));
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    FakePlayHead ph;
    juce::MemoryBlock saved;

    {
        InversoProcessor proc;
        proc.setPlayHead (&ph);
        proc.prepareToPlay (sr, block);
        proc.apvts.getParameter ("dry")->setValueNotifyingHost (proc.apvts.getParameter ("dry")->convertTo0to1 (1.0f));
        proc.apvts.getParameter ("wet")->setValueNotifyingHost (proc.apvts.getParameter ("wet")->convertTo0to1 (1.0f));
        pump (400); // let the parameter-change render request expire (no capture yet)

        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        pump (200);
        snap (*ed, "1-empty");

        proc.toggleCapture();
        CHECK (proc.getCaptureState() == InversoProcessor::CaptureState::armed, "armed after CAPTURE");

        play (proc, ph, 4.0, 8.0);
        pump (120);
        snap (*ed, "2-recording");
        play (proc, ph, 8.0, 10.0);
        CHECK (proc.getCaptureState() == InversoProcessor::CaptureState::recording, "recording while the host plays");
        stop (proc, ph);
        CHECK (waitForRender (proc, 20000), "render finished after the transport stopped");

        auto cap = proc.getCaptureForUI();
        CHECK (cap != nullptr && cap->start == (juce::int64) (4.0 * sr), "capture starts where playback started (%lld)", cap ? (long long) cap->start : -1LL);
        CHECK (cap != nullptr && std::abs (cap->audio.getNumSamples() - 6.0 * sr) < block * 2, "capture length ~6 s");

        // play back from 2 s: the swell must appear before the first word at 5.0 s
        juce::AudioBuffer<float> out (2, (int) (11 * sr));
        out.clear();
        play (proc, ph, 2.0, 10.5, &out);

        const double silenceBefore = rms (out, 2.0, 3.0, true);
        const double swell = rms (out, 4.7, 5.0, true);
        const double gapBetween = rms (out, 7.75, 8.6, true);
        const double underWord = rms (out, 6.7, 6.9, true);
        std::printf ("      rms of reverse only: 2-3s %.5f | 4.7-5.0s %.5f | gap 7.75-8.6s %.5f | under word %.5f\n",
                     silenceBefore, swell, gapBetween, underWord);
        CHECK (swell > 0.01, "swell before the first word");
        CHECK (gapBetween > 0.01, "the gap between words is filled");
        CHECK (underWord < gapBetween, "ducked under the voice");

        // zero latency: the dry part is not delayed
        juce::AudioBuffer<float> dryOnly (2, (int) (11 * sr));
        proc.apvts.getParameter ("wet")->setValueNotifyingHost (0.0f);
        pump (100);
        play (proc, ph, 4.0, 10.0, &dryOnly);
        double err = 0;
        for (auto t = (juce::int64) (5.1 * sr); t < (juce::int64) (5.2 * sr); ++t)
            err = std::max (err, (double) std::abs (dryOnly.getSample (0, (int) t) - vocalAt (t, 0)));
        CHECK (err < 1e-4, "dry is in time (zero latency), max err %.2e", err);
        proc.apvts.getParameter ("wet")->setValueNotifyingHost (proc.apvts.getParameter ("wet")->convertTo0to1 (1.0f));
        stop (proc, ph);
        waitForRender (proc, 20000);

        // playing: particles + beat pulse
        play (proc, ph, 4.0, 6.1);
        pump (900);
        snap (*ed, "3-playing");

        WaveformView* wv = nullptr;
        for (auto* c : ed->getChildren())
            if (auto* w2 = dynamic_cast<WaveformView*> (c)) wv = w2;
        CHECK (wv != nullptr, "found the waveform view");
        if (wv != nullptr)
        {
            wv->setHover (300.0f);
            pump (100);
            snap (*ed, "5-hover");
            wv->setVisibleRange (5.55 * sr, 60.0);   // one word, close
            pump (100);
            snap (*ed, "6-zoom");
            wv->setVisibleRange (5.70 * sr, 0.2);    // single samples
            wv->setHover (-1.0f);
            pump (100);
            snap (*ed, "7-samples");
            wv->zoomToFit();
        }

        // rewind animation while re-rendering with a long decay
        proc.apvts.getParameter ("decay")->setValueNotifyingHost (1.0f);
        bool sawRender = false;
        for (int i = 0; i < 200 && ! sawRender; ++i)
        {
            pump (15);
            if (proc.isRendering() && proc.getRenderProgress() > 0.3f)
            {
                pump (40);
                snap (*ed, "4-rewinding");
                sawRender = true;
            }
        }
        CHECK (sawRender, "rewind animation captured");
        waitForRender (proc, 20000);
        stop (proc, ph);
        ed.reset();

        proc.getStateInformation (saved);
    }

    // reopen the "project": the capture comes back from disk
    {
        InversoProcessor proc2;
        proc2.setPlayHead (&ph);
        proc2.prepareToPlay (sr, block);
        proc2.setStateInformation (saved.getData(), (int) saved.getSize());
        CHECK (waitForRender (proc2, 20000), "state reload: capture loaded and rendered again");
        auto cap = proc2.getCaptureForUI();
        CHECK (cap != nullptr && cap->start == (juce::int64) (4.0 * sr), "reloaded capture is at the same timeline position");
    }

    std::printf (failures == 0 ? "ALL TESTS PASSED\n" : "%d FAILURES\n", failures);
    return failures == 0 ? 0 : 1;
}
