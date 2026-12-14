#include "Renderer.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>

namespace inverso
{

//==============================================================================
void Peaks::build (const juce::AudioBuffer<float>& audio, int numSamples)
{
    const int numBins = (numSamples + binSize - 1) / binSize;
    values.assign ((size_t) juce::jmax (0, numBins), 0.0f);

    const int numCh = audio.getNumChannels();
    if (numCh == 0)
        return;

    const float* l = audio.getReadPointer (0);
    const float* r = audio.getReadPointer (juce::jmin (1, numCh - 1));

    for (int b = 0; b < numBins; ++b)
    {
        const int s0 = b * binSize;
        const int s1 = juce::jmin (numSamples, s0 + binSize);
        float m = 0.0f;

        for (int i = s0; i < s1; ++i)
            m = juce::jmax (m, std::abs (0.5f * (l[i] + r[i])));

        values[(size_t) b] = m;
    }
}

//==============================================================================
bool fftConvolve (const float* x, int N, const float* h, int K, float* y,
                  const std::function<bool()>& shouldAbort,
                  const std::function<void (float)>& onProgress)
{
    const int outLen = N + K - 1;
    std::fill (y, y + outLen, 0.0f);

    if (N <= 0 || K <= 0)
        return true;

    // FFT size: at least twice the IR so each block does useful work.
    int order = 12;
    while ((1 << order) < 2 * K)
        ++order;

    const int size = 1 << order;
    const int blockLen = size - K + 1;

    juce::dsp::FFT fft (order);

    std::vector<float> H ((size_t) size * 2, 0.0f);
    std::copy (h, h + K, H.begin());
    fft.performRealOnlyForwardTransform (H.data());

    std::vector<float> buf ((size_t) size * 2, 0.0f);

    for (int start = 0; start < N; start += blockLen)
    {
        if (shouldAbort && shouldAbort())
            return false;

        const int n = juce::jmin (blockLen, N - start);
        std::fill (buf.begin(), buf.end(), 0.0f);
        std::copy (x + start, x + start + n, buf.begin());

        fft.performRealOnlyForwardTransform (buf.data());

        // complex multiply (interleaved re/im), all bins
        for (int i = 0; i < size; ++i)
        {
            const float a = buf[(size_t) (2 * i)],  b = buf[(size_t) (2 * i + 1)];
            const float c = H  [(size_t) (2 * i)],  d = H  [(size_t) (2 * i + 1)];
            buf[(size_t) (2 * i)]     = a * c - b * d;
            buf[(size_t) (2 * i + 1)] = a * d + b * c;
        }

        fft.performRealOnlyInverseTransform (buf.data());

        const int count = juce::jmin (n + K - 1, outLen - start);
        for (int i = 0; i < count; ++i)
            y[start + i] += buf[(size_t) i];

        if (onProgress)
            onProgress ((float) (start + n) / (float) N);
    }

    return true;
}

//==============================================================================
void buildImpulseResponse (const RenderParams& p, double sr,
                           std::vector<float>& left, std::vector<float>& right)
{
    const int pre  = (int) std::round (p.gapMs * 0.001 * sr);
    const int tail = juce::jmax (16, (int) std::round (p.decaySeconds * sr));
    const int K = pre + tail;

    left.assign ((size_t) K, 0.0f);
    right.assign ((size_t) K, 0.0f);

    juce::Random rng (0x1A2B3C4D); // fixed seed: same settings -> same sound

    const double decay = juce::jmax (0.05, (double) p.decaySeconds);
    const double fadeInLen = 0.004 * sr;
    double lpL = 0.0, lpR = 0.0;

    for (int k = 0; k < tail; ++k)
    {
        const double t = (double) k / sr;
        const double env = std::exp (-6.907755 * t / decay); // -60 dB at t = decay

        // high frequencies die faster: a lowpass whose cutoff falls over time
        double fc = 16000.0 * std::exp (-(double) p.damping * 5.0 * t / decay);
        fc = juce::jlimit (300.0, 0.45 * sr, fc);
        const double a = std::exp (-juce::MathConstants<double>::twoPi * fc / sr);

        const double nL = rng.nextDouble() * 2.0 - 1.0;
        const double nR = rng.nextDouble() * 2.0 - 1.0;
        lpL = (1.0 - a) * nL + a * lpL;
        lpR = (1.0 - a) * nR + a * lpR;

        // compensate the level loss of the lowpass so damping doesn't change loudness much
        const double comp = 1.0 / std::sqrt ((1.0 - a) / (1.0 + a));
        const double fade = juce::jmin (1.0, (double) k / fadeInLen);

        const double l = lpL * comp * env * fade;
        const double r = (p.width * lpR + (1.0 - p.width) * lpL) * comp * env * fade;

        left [(size_t) (pre + k)] = (float) l;
        right[(size_t) (pre + k)] = (float) r;
    }

    // tone shaping
    auto filter = [&] (std::vector<float>& v)
    {
        juce::IIRFilter hp, lp;
        hp.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, juce::jlimit (10.0, 0.45 * sr, (double) p.lowCutHz)));
        lp.setCoefficients (juce::IIRCoefficients::makeLowPass  (sr, juce::jlimit (200.0, 0.45 * sr, (double) p.highCutHz)));
        hp.processSamples (v.data(), (int) v.size());
        lp.processSamples (v.data(), (int) v.size());
    };

    filter (left);
    filter (right);

    // normalise energy so the wet level is roughly the dry level
    double eL = 0.0, eR = 0.0;
    for (int i = 0; i < K; ++i)
    {
        eL += (double) left [(size_t) i] * left [(size_t) i];
        eR += (double) right[(size_t) i] * right[(size_t) i];
    }

    const double e = juce::jmax (1.0e-12, 0.5 * (eL + eR));
    const float g = (float) (1.0 / std::sqrt (e));

    for (int i = 0; i < K; ++i)
    {
        left [(size_t) i] *= g;
        right[(size_t) i] *= g;
    }
}

//==============================================================================
std::unique_ptr<Render> renderReverseReverb (const Capture& cap,
                                             const RenderParams& p,
                                             const std::function<bool()>& shouldAbort,
                                             std::atomic<float>* progress)
{
    const int N = cap.audio.getNumSamples();
    if (N <= 0)
        return nullptr;

    const double sr = cap.sampleRate;

    std::vector<float> irL, irR;
    buildImpulseResponse (p, sr, irL, irR);
    const int K = (int) irL.size();
    const int outLen = N + K - 1;

    auto result = std::make_unique<Render>();
    result->sampleRate = sr;
    // the swell of the first word starts up to K-1 samples before the capture
    result->start = cap.start - (K - 1);
    result->audio.setSize (2, outLen);

    std::vector<float> xr ((size_t) N), y ((size_t) outLen);

    for (int ch = 0; ch < 2; ++ch)
    {
        const float* src = cap.audio.getReadPointer (juce::jmin (ch, cap.audio.getNumChannels() - 1));

        // reverse the dry
        for (int i = 0; i < N; ++i)
            xr[(size_t) i] = src[N - 1 - i];

        auto onProgress = [progress, ch] (float f)
        {
            if (progress != nullptr)
                progress->store (0.05f + 0.85f * (0.5f * (float) ch + 0.5f * f));
        };

        if (! fftConvolve (xr.data(), N, ch == 0 ? irL.data() : irR.data(), K, y.data(), shouldAbort, onProgress))
            return nullptr;

        // reverse back: the tail now grows *into* each word
        float* dst = result->audio.getWritePointer (ch);
        for (int j = 0; j < outLen; ++j)
            dst[j] = y[(size_t) (outLen - 1 - j)];
    }

    if (shouldAbort && shouldAbort())
        return nullptr;

    // --- duck the swell while the voice is singing, so it fills the gaps -----
    if (p.duck > 0.0f)
    {
        const float* l = cap.audio.getReadPointer (0);
        const float* r = cap.audio.getReadPointer (juce::jmin (1, cap.audio.getNumChannels() - 1));

        const double att = std::exp (-1.0 / (0.002 * sr));
        const double rel = std::exp (-1.0 / (juce::jmax (1.0f, p.duckReleaseMs) * 0.001 * sr));

        std::vector<float> env ((size_t) outLen);
        double e = 0.0, maxEnv = 1.0e-9;

        for (int j = 0; j < outLen; ++j)
        {
            const int c = j - (K - 1); // index into the capture
            const double v = (c >= 0 && c < N) ? std::abs (0.5 * (l[c] + r[c])) : 0.0;
            const double coeff = v > e ? att : rel;
            e = coeff * e + (1.0 - coeff) * v;
            env[(size_t) j] = (float) e;
            maxEnv = juce::jmax (maxEnv, e);
        }

        const double thr = maxEnv * 0.1; // -20 dB under the loudest part = fully ducked

        for (int j = 0; j < outLen; ++j)
        {
            double a = juce::jlimit (0.0, 1.0, (double) env[(size_t) j] / thr);
            a = a * a * (3.0 - 2.0 * a); // smoothstep
            const float g = (float) (1.0 - p.duck * a);
            result->audio.getWritePointer (0)[j] *= g;
            result->audio.getWritePointer (1)[j] *= g;
        }
    }

    result->peaks.build (result->audio, outLen);

    if (progress != nullptr)
        progress->store (1.0f);

    return result;
}

} // namespace inverso
