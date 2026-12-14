// Command-line checks for the render engine (not part of the plugin).
#include "Renderer.h"
#include <cstdio>
#include <cmath>

using namespace inverso;

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++failures; std::printf ("FAIL: " __VA_ARGS__); std::printf ("\n"); } else { std::printf ("ok:   " __VA_ARGS__); std::printf ("\n"); } } while (0)

int main()
{
    // 1) FFT convolution equals direct convolution
    {
        juce::Random r (7);
        const int N = 5000, K = 3001;
        std::vector<float> x (N), h (K), y (N + K - 1), ref (N + K - 1, 0.0f);
        for (auto& v : x) v = r.nextFloat() * 2 - 1;
        for (auto& v : h) v = r.nextFloat() * 2 - 1;
        for (int i = 0; i < N; ++i)
            for (int k = 0; k < K; ++k)
                ref[(size_t) (i + k)] += x[(size_t) i] * h[(size_t) k];

        fftConvolve (x.data(), N, h.data(), K, y.data(), {}, {});
        double maxErr = 0, maxRef = 0;
        for (size_t i = 0; i < y.size(); ++i) { maxErr = std::max (maxErr, (double) std::abs (y[i] - ref[i])); maxRef = std::max (maxRef, (double) std::abs (ref[i])); }
        CHECK (maxErr < 1e-3 * maxRef, "fft convolution matches direct (rel err %.2e)", maxErr / maxRef);
    }

    // 2) Reverse reverb: a word at t = 3 s, swell must grow up to the word and stay silent after
    {
        const double sr = 48000;
        Capture cap;
        cap.sampleRate = sr;
        cap.start = (juce::int64) (10 * sr);   // capture begins at 10 s on the timeline
        cap.audio.setSize (2, (int) (6 * sr));
        cap.audio.clear();
        const int word = (int) (3 * sr);
        juce::Random r (3);
        for (int i = word; i < word + (int) (0.3 * sr); ++i)  // 300 ms "word" of noise
            for (int ch = 0; ch < 2; ++ch)
                cap.audio.setSample (ch, i, 0.5f * (r.nextFloat() * 2 - 1));

        RenderParams p;
        p.decaySeconds = 2.0f;
        p.gapMs = 0.0f;
        p.duck = 0.0f;
        auto res = renderReverseReverb (cap, p, {}, nullptr);
        CHECK (res != nullptr, "render produced output");

        auto rmsAt = [&] (double tFromWord, double len)
        {
            const juce::int64 tl = cap.start + word + (juce::int64) (tFromWord * sr);
            const int idx = (int) (tl - res->start);
            double s = 0; const int n = (int) (len * sr);
            for (int i = 0; i < n; ++i) { float v = res->audio.getSample (0, idx + i); s += v * v; }
            return std::sqrt (s / n);
        };

        const double before15 = rmsAt (-1.5, 0.1);
        const double before05 = rmsAt (-0.5, 0.1);
        const double justBefore = rmsAt (-0.1, 0.1);
        const double after = rmsAt (0.5, 0.1);   // after the word ends (word is 0.3 s long)
        std::printf ("      rms -1.5s %.4f  -0.5s %.4f  -0.1s %.4f  +0.5s %.6f\n", before15, before05, justBefore, after);
        CHECK (before15 < before05 && before05 < justBefore, "swell grows towards the word");
        CHECK (after < justBefore * 0.01, "nothing after the word");
        CHECK (res->start == cap.start - (juce::int64) (p.decaySeconds * sr) + 1, "render starts before the capture by the IR length");

        // 3) ducking removes the swell under the voice
        p.duck = 1.0f;
        auto ducked = renderReverseReverb (cap, p, {}, nullptr);
        const juce::int64 tlMid = cap.start + word + (juce::int64) (0.15 * sr);
        const float a = std::abs (res->audio.getSample (0, (int) (tlMid - res->start)));
        double sA = 0, sB = 0;
        for (int i = 0; i < 2000; ++i)
        {
            const int ia = (int) (tlMid - res->start) + i;
            sA += std::pow (res->audio.getSample (0, ia), 2);
            sB += std::pow (ducked->audio.getSample (0, ia), 2);
        }
        juce::ignoreUnused (a);
        std::printf ("      under-voice rms: no duck %.5f, duck %.5f\n", std::sqrt (sA / 2000), std::sqrt (sB / 2000));
        CHECK (sB < sA * 0.01, "duck silences the swell under the voice");
    }

    std::printf (failures == 0 ? "ALL TESTS PASSED\n" : "%d FAILURES\n", failures);
    return failures == 0 ? 0 : 1;
}
