#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Renderer.h"
#include <atomic>
#include <memory>
#include <mutex>

class InversoProcessor : public juce::AudioProcessor,
                         private juce::Timer,
                         private juce::Thread,
                         private juce::AudioProcessorValueTreeState::Listener
{
public:
    InversoProcessor();
    ~InversoProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "INVERSO"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==============================================================================
    enum class CaptureState { idle, armed, recording, finishing };

    /** Called by the UI. */
    void toggleCapture();
    void clearCapture();

    CaptureState getCaptureState() const noexcept { return (CaptureState) captureState.load(); }
    bool isRendering() const noexcept            { return rendering.load(); }
    float getRenderProgress() const noexcept     { return renderProgress.load(); }
    bool isTransportPlaying() const noexcept     { return transportPlaying.load(); }
    juce::int64 getPlayPosition() const noexcept { return playPosition.load(); }
    double getCurrentSampleRate() const noexcept { return currentSampleRate.load(); }
    juce::int64 getRecordedLength() const noexcept;
    juce::String getLastError() const;

    double getPpqPosition() const noexcept       { return ppqPosition.load(); }
    double getBpm() const noexcept               { return hostBpm.load(); }

    /** Live peaks of the recording in progress (message thread only).
        Bin i covers timeline samples [origin + i*liveBinSize, origin + (i+1)*liveBinSize). */
    struct LiveRecording
    {
        const std::atomic<float>* peaks = nullptr;
        int numBins = 0;
        juce::int64 origin = 0, minPos = 0, maxPos = 0;
    };
    LiveRecording getLiveRecording() const noexcept;
    bool isProcessingCapture() const noexcept    { return processingCapture.load(); }

    std::shared_ptr<const inverso::Capture> getCaptureForUI() const;
    std::shared_ptr<const inverso::Render>  getRenderForUI() const;

    juce::AudioProcessorValueTreeState apvts;

    static constexpr int liveBinSize = 32;           // resolution of the live recording waveform
    static constexpr double maxCaptureSeconds = 480.0; // 8 minutes

private:
    //==============================================================================
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void parameterChanged (const juce::String& id, float) override;
    void timerCallback() override;
    void run() override;

    inverso::RenderParams readRenderParams() const;
    void installCapture (std::shared_ptr<const inverso::Capture>);
    void installRender (std::shared_ptr<const inverso::Render>);
    void requestRender();
    void setError (const juce::String&);

    static juce::File getCaptureFolder();
    static bool saveCaptureToFile (const inverso::Capture&, const juce::File&);
    static std::shared_ptr<inverso::Capture> loadCaptureFromFile (const juce::File&, juce::int64 start,
                                                                  double bpm, int timeSigNum);

    //==============================================================================
    // recording (written by the audio thread while state == recording)
    std::atomic<int> captureState { (int) CaptureState::idle };
    juce::AudioBuffer<float> recBuffer;
    juce::int64 recOrigin = 0, recMin = 0, recMax = 0;
    double recBpm = 0.0;
    int recTimeSig = 4;
    std::atomic<juce::int64> recLengthForUI { 0 };
    std::unique_ptr<std::atomic<float>[]> livePeaks;
    int livePeakBins = 0;
    std::atomic<juce::int64> liveOrigin { 0 }, liveMin { 0 }, liveMax { 0 };
    std::atomic<bool> processingCapture { false };
    std::atomic<double> ppqPosition { 0.0 }, hostBpm { 120.0 };

    // playback (audio thread reads under try-lock)
    juce::SpinLock renderLock;
    std::shared_ptr<const inverso::Render> renderForAudio;

    // UI copies
    mutable std::mutex uiMutex;
    std::shared_ptr<const inverso::Capture> captureForUI;
    std::shared_ptr<const inverso::Render>  renderForUI;
    juce::String lastError;

    // render thread jobs
    std::mutex jobMutex;
    std::unique_ptr<juce::AudioBuffer<float>> jobRecording;
    juce::int64 jobRecStart = 0;
    double jobRecSampleRate = 44100.0, jobRecBpm = 0.0;
    int jobRecTimeSig = 4;
    juce::File jobLoadFile;
    juce::int64 jobLoadStart = 0;
    double jobLoadBpm = 0.0;
    int jobLoadTimeSig = 4;
    bool jobRender = false;
    std::atomic<bool> restartRender { false };

    juce::int64 jobRecOffset = 0, jobRecLength = 0;
    std::atomic<bool> stopRequested { false };
    std::mutex captureInfoMutex;
    juce::String captureFilePath;
    juce::int64 captureStart = 0;
    double captureBpm = 0.0;
    int captureTimeSig = 4;

    std::atomic<bool> rendering { false };
    std::atomic<float> renderProgress { 0.0f };
    std::atomic<bool> paramsDirty { false };
    std::atomic<juce::uint32> lastParamChangeMs { 0 };

    std::atomic<bool> transportPlaying { false };
    std::atomic<juce::int64> playPosition { -1 };
    std::atomic<double> currentSampleRate { 44100.0 };

    juce::SmoothedValue<float> dryGain, wetGain;
    std::atomic<float>* dryParam = nullptr;
    std::atomic<float>* wetParam = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InversoProcessor)
};
