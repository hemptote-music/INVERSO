#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace inverso
{

//==============================================================================
/** Multi-resolution waveform summary (min / max / RMS of the mono mix), used to draw quickly. */
struct Peaks
{
    static constexpr int baseBin = 16;
    static constexpr int numLevels = 5;      // bins of 16, 64, 256, 1024, 4096 samples

    struct Level
    {
        int binSize = baseBin;
        std::vector<float> mn, mx, rms;
    };

    std::vector<Level> levels;
    float maxAbs = 0.0f;

    void build (const juce::AudioBuffer<float>& audio, int numSamples);
};

//==============================================================================
/** Audio the plugin captured from the channel, placed on the host timeline. */
struct Capture
{
    juce::int64 start = 0;          // timeline position (samples) of audio[0]
    double sampleRate = 44100.0;
    double bpm = 0.0;               // tempo at capture time (0 = unknown)
    int timeSigNumerator = 4;
    juce::AudioBuffer<float> audio; // always 2 channels
    Peaks peaks;

    juce::int64 end() const noexcept { return start + audio.getNumSamples(); }
};

//==============================================================================
/** The rendered reverse reverb, placed on the host timeline. */
struct Render
{
    juce::int64 start = 0;
    double sampleRate = 44100.0;
    juce::AudioBuffer<float> audio; // 2 channels
    Peaks peaks;

    juce::int64 end() const noexcept { return start + audio.getNumSamples(); }
};

//==============================================================================
struct RenderParams
{
    float decaySeconds   = 2.5f;  // RT60 of the reverb
    float gapMs          = 20.0f; // silence between the end of the swell and the word
    float damping        = 0.5f;  // 0..1, how fast highs die compared to lows
    float lowCutHz       = 150.0f;
    float highCutHz      = 9000.0f;
    float width          = 1.0f;  // 0 = mono, 1 = fully decorrelated
    float duck           = 0.6f;  // 0..1, how much the swell is lowered while the voice sings
    float duckReleaseMs  = 120.0f;
};

/** Builds the reverse reverb for a capture.
    Returns nullptr if shouldAbort() returned true while working. */
std::unique_ptr<Render> renderReverseReverb (const Capture& capture,
                                             const RenderParams& params,
                                             const std::function<bool()>& shouldAbort,
                                             std::atomic<float>* progress);

/** Exposed for tests: y must hold N + K - 1 samples. */
bool fftConvolve (const float* x, int N, const float* h, int K, float* y,
                  const std::function<bool()>& shouldAbort,
                  const std::function<void (float)>& onProgress);

/** Builds the impulse response for one channel pair (exposed for tests). */
void buildImpulseResponse (const RenderParams& p, double sampleRate,
                           std::vector<float>& left, std::vector<float>& right);

} // namespace inverso
