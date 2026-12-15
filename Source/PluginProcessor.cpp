#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    const juce::StringArray renderParamIds { "decay", "gap", "damping", "lowcut", "highcut", "width", "duck", "release" };
}

//==============================================================================
InversoProcessor::InversoProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      juce::Thread ("INVERSO render"),
      apvts (*this, nullptr, "INVERSO", createLayout())
{
    for (auto& id : renderParamIds)
        apvts.addParameterListener (id, this);

    dryParam = apvts.getRawParameterValue ("dry");
    wetParam = apvts.getRawParameterValue ("wet");

    startThread();
    startTimerHz (20);
}

InversoProcessor::~InversoProcessor()
{
    stopTimer();
    for (auto& id : renderParamIds)
        apvts.removeParameterListener (id, this);

    signalThreadShouldExit();
    notify();
    stopThread (5000);
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout InversoProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    auto pct = [] (float v, int) { return String (juce::roundToInt (v * 100.0f)) + " %"; };
    auto hz  = [] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 1) + " kHz" : String (juce::roundToInt (v)) + " Hz"; };
    auto ms  = [] (float v, int) { return String (juce::roundToInt (v)) + " ms"; };
    auto sec = [] (float v, int) { return String (v, 2) + " s"; };

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "decay", 1 }, "Decay",
        NormalisableRange<float> (0.2f, 10.0f, 0.01f, 0.45f), 2.5f,
        AudioParameterFloatAttributes().withStringFromValueFunction (sec)));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "gap", 1 }, "Gap",
        NormalisableRange<float> (0.0f, 400.0f, 1.0f, 0.6f), 15.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (ms)));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "damping", 1 }, "Damping",
        NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f,
        AudioParameterFloatAttributes().withStringFromValueFunction (pct)));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "lowcut", 1 }, "Low Cut",
        NormalisableRange<float> (20.0f, 2000.0f, 1.0f, 0.35f), 180.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (hz)));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "highcut", 1 }, "High Cut",
        NormalisableRange<float> (1000.0f, 20000.0f, 1.0f, 0.4f), 9000.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (hz)));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "width", 1 }, "Width",
        NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (pct)));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "duck", 1 }, "Duck",
        NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.7f,
        AudioParameterFloatAttributes().withStringFromValueFunction (pct)));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "release", 1 }, "Duck Release",
        NormalisableRange<float> (10.0f, 1000.0f, 1.0f, 0.5f), 120.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (ms)));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "dry", 1 }, "Dry",
        NormalisableRange<float> (0.0f, 1.5f, 0.01f), 1.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (pct)));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "wet", 1 }, "Reverse",
        NormalisableRange<float> (0.0f, 2.0f, 0.01f), 0.8f,
        AudioParameterFloatAttributes().withStringFromValueFunction (pct)));

    return { p.begin(), p.end() };
}

//==============================================================================
void InversoProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate.store (sampleRate);
    dryGain.reset (sampleRate, 0.05);
    wetGain.reset (sampleRate, 0.05);
    dryGain.setCurrentAndTargetValue (dryParam->load());
    wetGain.setCurrentAndTargetValue (wetParam->load());
}

bool InversoProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

//==============================================================================
void InversoProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int n = buffer.getNumSamples();
    const int numCh = juce::jmin (2, buffer.getNumChannels());
    if (numCh == 0 || n == 0)
        return;

    for (int ch = getTotalNumInputChannels(); ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, n);

    // --- where is the host? ---------------------------------------------------
    juce::int64 pos = -1;
    bool playing = false;
    double bpm = 0.0;
    int timeSig = 4;

    if (auto* ph = getPlayHead())
    {
        if (auto info = ph->getPosition())
        {
            playing = info->getIsPlaying();
            if (auto t = info->getTimeInSamples())   pos = *t;
            if (auto b = info->getBpm())             bpm = *b;
            if (auto ts = info->getTimeSignature())  timeSig = ts->numerator;
            if (auto q = info->getPpqPosition())     ppqPosition.store (*q);
        }
    }

    if (bpm > 0.0)
        hostBpm.store (bpm);
    transportPlaying.store (playing);
    playPosition.store (pos);

    // --- capture --------------------------------------------------------------
    int st = captureState.load();

    if (st == (int) CaptureState::armed && playing && pos >= 0)
    {
        int expected = (int) CaptureState::armed;
        if (captureState.compare_exchange_strong (expected, (int) CaptureState::recording))
        {
            recOrigin = pos;
            recMin = pos;
            recMax = pos;
            recBpm = bpm;
            recTimeSig = timeSig;
            recLengthForUI.store (0);
            liveOrigin.store (pos);
            liveMin.store (pos);
            liveMax.store (pos);
            stopRequested.store (false);
            st = (int) CaptureState::recording;
        }
    }

    if (st == (int) CaptureState::recording)
    {
        if (stopRequested.exchange (false) || ! playing)
        {
            captureState.store ((int) CaptureState::finishing);
            st = (int) CaptureState::finishing;
        }
        else if (pos >= 0)
        {
            const juce::int64 capLen = recBuffer.getNumSamples();
            const juce::int64 off = pos - recOrigin;
            const juce::int64 s0 = juce::jmax ((juce::int64) 0, off);
            const juce::int64 s1 = juce::jmin (capLen, off + n);

            if (s1 > s0)
            {
                for (int ch = 0; ch < 2; ++ch)
                    recBuffer.copyFrom (ch, (int) s0,
                                        buffer.getReadPointer (juce::jmin (ch, numCh - 1)) + (s0 - off),
                                        (int) (s1 - s0));

                recMin = juce::jmin (recMin, recOrigin + s0);
                recMax = juce::jmax (recMax, recOrigin + s1);
                recLengthForUI.store (recMax - recMin);

                // peaks for the live waveform in the UI
                if (livePeaks != nullptr)
                {
                    const float* l = recBuffer.getReadPointer (0);
                    const float* r = recBuffer.getReadPointer (1);
                    for (auto j = s0; j < s1; ++j)
                    {
                        const auto bin = (int) (j / inverso::Peaks::binSize);
                        if (bin >= livePeakBins)
                            break;
                        const float v = std::abs (0.5f * (l[j] + r[j]));
                        if (v > livePeaks[(size_t) bin].load (std::memory_order_relaxed))
                            livePeaks[(size_t) bin].store (v, std::memory_order_relaxed);
                    }
                }
                liveMin.store (recMin);
                liveMax.store (recMax);
            }

            if (off + n >= capLen) // buffer full
            {
                captureState.store ((int) CaptureState::finishing);
                st = (int) CaptureState::finishing;
            }
        }
    }

    // --- output: dry + rendered reverse reverb aligned to the timeline --------
    dryGain.setTargetValue (dryParam->load());
    wetGain.setTargetValue (wetParam->load());

    const bool wantRender = playing && pos >= 0 && st != (int) CaptureState::recording;

    juce::SpinLock::ScopedTryLockType lock (renderLock);
    const inverso::Render* r = (wantRender && lock.isLocked()) ? renderForAudio.get() : nullptr;

    if (r != nullptr && std::abs (r->sampleRate - currentSampleRate.load()) > 1.0)
        r = nullptr; // captured at another sample rate: needs a new capture

    float* out[2] = { buffer.getWritePointer (0), buffer.getWritePointer (numCh > 1 ? 1 : 0) };
    const float* wl = r != nullptr ? r->audio.getReadPointer (0) : nullptr;
    const float* wr = r != nullptr ? r->audio.getReadPointer (1) : nullptr;
    const juce::int64 rLen = r != nullptr ? r->audio.getNumSamples() : 0;

    for (int i = 0; i < n; ++i)
    {
        const float dg = dryGain.getNextValue();
        const float wg = wetGain.getNextValue();

        float l = 0.0f, rr = 0.0f;
        if (r != nullptr)
        {
            const juce::int64 idx = pos + i - r->start;
            if (idx >= 0 && idx < rLen)
            {
                l = wl[idx];
                rr = wr[idx];
            }
        }

        if (numCh > 1)
        {
            out[0][i] = out[0][i] * dg + l * wg;
            out[1][i] = out[1][i] * dg + rr * wg;
        }
        else
        {
            out[0][i] = out[0][i] * dg + 0.5f * (l + rr) * wg;
        }
    }
}

//==============================================================================
void InversoProcessor::toggleCapture()
{
    int st = captureState.load();

    if (st == (int) CaptureState::idle)
    {
        const double sr = currentSampleRate.load();
        const int len = (int) juce::jmin (2147483000.0, maxCaptureSeconds * sr);

        recBuffer.setSize (2, len, false, false, false);
        recBuffer.clear();
        livePeakBins = len / inverso::Peaks::binSize + 1;
        livePeaks.reset (new std::atomic<float>[(size_t) livePeakBins]);
        for (int i = 0; i < livePeakBins; ++i)
            livePeaks[(size_t) i].store (0.0f);
        recLengthForUI.store (0);
        stopRequested.store (false);
        setError ({});
        captureState.store ((int) CaptureState::armed);
    }
    else if (st == (int) CaptureState::armed)
    {
        int expected = (int) CaptureState::armed;
        if (captureState.compare_exchange_strong (expected, (int) CaptureState::idle))
            recBuffer.setSize (0, 0);
        else
            stopRequested.store (true); // recording just started: stop it
    }
    else if (st == (int) CaptureState::recording)
    {
        stopRequested.store (true);
    }
}

void InversoProcessor::clearCapture()
{
    if (captureState.load() != (int) CaptureState::idle)
        return;

    {
        std::lock_guard<std::mutex> l (captureInfoMutex);
        captureFilePath = {};
        captureStart = 0;
    }

    installCapture (nullptr);
    installRender (nullptr);
    setError ({});
}

InversoProcessor::LiveRecording InversoProcessor::getLiveRecording() const noexcept
{
    LiveRecording lr;
    lr.peaks = livePeaks.get();
    lr.numBins = livePeaks != nullptr ? livePeakBins : 0;
    lr.origin = liveOrigin.load();
    lr.minPos = liveMin.load();
    lr.maxPos = liveMax.load();
    return lr;
}

juce::int64 InversoProcessor::getRecordedLength() const noexcept
{
    return recLengthForUI.load();
}

//==============================================================================
void InversoProcessor::timerCallback()
{
    // a capture just finished: hand the recording to the render thread
    if (captureState.load() == (int) CaptureState::finishing)
    {
        const juce::int64 len = recMax - recMin;

        if (len > 0)
        {
            std::lock_guard<std::mutex> l (jobMutex);
            jobRecording = std::make_unique<juce::AudioBuffer<float>> (std::move (recBuffer));
            jobRecStart = recMin;
            jobRecOffset = recMin - recOrigin;
            jobRecLength = len;
            jobRecSampleRate = currentSampleRate.load();
            jobRecBpm = recBpm;
            jobRecTimeSig = recTimeSig;
            processingCapture.store (true);
        }
        else
        {
            setError ("Nothing was recorded. Press CAPTURE, then play the vocal part in your DAW.");
        }

        recBuffer = juce::AudioBuffer<float>();
        captureState.store ((int) CaptureState::idle);
        notify();
    }

    // settings changed: re-render after a short pause
    if (paramsDirty.load() && juce::Time::getMillisecondCounter() - lastParamChangeMs.load() > 250)
    {
        paramsDirty.store (false);
        requestRender();
    }
}

void InversoProcessor::parameterChanged (const juce::String&, float)
{
    lastParamChangeMs.store (juce::Time::getMillisecondCounter());
    paramsDirty.store (true);
}

void InversoProcessor::requestRender()
{
    {
        std::lock_guard<std::mutex> l (jobMutex);
        jobRender = true;
    }
    restartRender.store (true);
    notify();
}

inverso::RenderParams InversoProcessor::readRenderParams() const
{
    inverso::RenderParams p;
    auto get = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    p.decaySeconds  = get ("decay");
    p.gapMs         = get ("gap");
    p.damping       = get ("damping");
    p.lowCutHz      = get ("lowcut");
    p.highCutHz     = get ("highcut");
    p.width         = get ("width");
    p.duck          = get ("duck");
    p.duckReleaseMs = get ("release");
    return p;
}

//==============================================================================
void InversoProcessor::run()
{
    while (! threadShouldExit())
    {
        wait (500);

        std::unique_ptr<juce::AudioBuffer<float>> rec;
        juce::int64 recStart = 0, recOffset = 0, recLength = 0;
        double recSr = 44100.0, bpm = 0.0;
        int timeSig = 4;
        juce::File loadFile;
        juce::int64 loadStart = 0;
        bool doRender = false;

        {
            std::lock_guard<std::mutex> l (jobMutex);
            rec = std::move (jobRecording);
            recStart = jobRecStart;  recOffset = jobRecOffset;  recLength = jobRecLength;
            recSr = jobRecSampleRate;
            if (rec != nullptr) { bpm = jobRecBpm; timeSig = jobRecTimeSig; }
            loadFile = jobLoadFile;
            jobLoadFile = juce::File();
            loadStart = jobLoadStart;
            if (rec == nullptr && loadFile != juce::File()) { bpm = jobLoadBpm; timeSig = jobLoadTimeSig; }
            doRender = jobRender;
            jobRender = false;
        }

        if (rec != nullptr)
        {
            // keep only the part that was actually played
            auto cap = std::make_shared<inverso::Capture>();
            cap->start = recStart;
            cap->sampleRate = recSr;
            cap->bpm = bpm;
            cap->timeSigNumerator = timeSig;
            cap->audio.setSize (2, (int) recLength);
            for (int ch = 0; ch < 2; ++ch)
                cap->audio.copyFrom (ch, 0, *rec, ch, (int) recOffset, (int) recLength);
            rec.reset();
            cap->peaks.build (cap->audio, cap->audio.getNumSamples());

            // save it next to the plugin's data so the project reopens with it
            auto file = getCaptureFolder().getChildFile (juce::Uuid().toString() + ".flac");
            if (saveCaptureToFile (*cap, file))
            {
                std::lock_guard<std::mutex> l (captureInfoMutex);
                captureFilePath = file.getFullPathName();
                captureStart = cap->start;
                captureBpm = cap->bpm;
                captureTimeSig = cap->timeSigNumerator;
            }
            else
            {
                setError ("Captured, but could not save the audio to disk: it will be lost when the project is closed.");
            }

            installCapture (cap);
            processingCapture.store (false);
            doRender = true;
        }
        else if (loadFile != juce::File())
        {
            if (auto cap = loadCaptureFromFile (loadFile, loadStart, bpm, timeSig))
            {
                installCapture (cap);
                doRender = true;
            }
            else
            {
                setError ("Could not find the captured audio (" + loadFile.getFileName() + "). Please capture again.");
            }
        }

        if (! doRender || threadShouldExit())
            continue;

        do
        {
            restartRender.store (false);
            auto cap = getCaptureForUI();

            if (cap == nullptr)
            {
                installRender (nullptr);
                break;
            }

            rendering.store (true);
            renderProgress.store (0.0f);

            auto result = inverso::renderReverseReverb (*cap, readRenderParams(),
                [this] { return threadShouldExit() || restartRender.load(); },
                &renderProgress);

            if (result != nullptr)
                installRender (std::shared_ptr<const inverso::Render> (std::move (result)));
        }
        while (restartRender.load() && ! threadShouldExit());

        rendering.store (false);
    }
}

void InversoProcessor::installCapture (std::shared_ptr<const inverso::Capture> c)
{
    std::lock_guard<std::mutex> l (uiMutex);
    captureForUI = std::move (c);
}

void InversoProcessor::installRender (std::shared_ptr<const inverso::Render> r)
{
    auto old = r;
    {
        const juce::SpinLock::ScopedLockType sl (renderLock);
        std::swap (renderForAudio, old);
    }
    {
        std::lock_guard<std::mutex> l (uiMutex);
        renderForUI = std::move (r);
    }
    // 'old' is released here, never on the audio thread
}

std::shared_ptr<const inverso::Capture> InversoProcessor::getCaptureForUI() const
{
    std::lock_guard<std::mutex> l (uiMutex);
    return captureForUI;
}

std::shared_ptr<const inverso::Render> InversoProcessor::getRenderForUI() const
{
    std::lock_guard<std::mutex> l (uiMutex);
    return renderForUI;
}

void InversoProcessor::setError (const juce::String& e)
{
    std::lock_guard<std::mutex> l (uiMutex);
    lastError = e;
}

juce::String InversoProcessor::getLastError() const
{
    std::lock_guard<std::mutex> l (uiMutex);
    return lastError;
}

//==============================================================================
juce::File InversoProcessor::getCaptureFolder()
{
   #if JUCE_MAC
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support");
   #else
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #endif
    auto dir = base.getChildFile ("HEMPTOTE").getChildFile ("INVERSO").getChildFile ("Captures");
    dir.createDirectory();
    return dir;
}

bool InversoProcessor::saveCaptureToFile (const inverso::Capture& cap, const juce::File& file)
{
    file.deleteFile();
    std::unique_ptr<juce::FileOutputStream> stream (file.createOutputStream());
    if (stream == nullptr)
        return false;

    juce::FlacAudioFormat flac;
    std::unique_ptr<juce::AudioFormatWriter> writer (
        flac.createWriterFor (stream.get(), cap.sampleRate, 2, 24, {}, 0));

    if (writer == nullptr)
        return false;

    stream.release(); // the writer owns it now
    return writer->writeFromAudioSampleBuffer (cap.audio, 0, cap.audio.getNumSamples());
}

std::shared_ptr<inverso::Capture> InversoProcessor::loadCaptureFromFile (const juce::File& file, juce::int64 start,
                                                                         double bpm, int timeSigNum)
{
    if (! file.existsAsFile())
        return nullptr;

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return nullptr;

    auto cap = std::make_shared<inverso::Capture>();
    cap->start = start;
    cap->sampleRate = reader->sampleRate;
    cap->bpm = bpm;
    cap->timeSigNumerator = timeSigNum;
    cap->audio.setSize (2, (int) reader->lengthInSamples);
    reader->read (&cap->audio, 0, (int) reader->lengthInSamples, 0, true, true);
    if (reader->numChannels == 1)
        cap->audio.copyFrom (1, 0, cap->audio, 0, 0, cap->audio.getNumSamples());
    cap->peaks.build (cap->audio, cap->audio.getNumSamples());
    return cap;
}

//==============================================================================
void InversoProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    {
        std::lock_guard<std::mutex> l (captureInfoMutex);
        state.setProperty ("captureFile",    captureFilePath, nullptr);
        state.setProperty ("captureStart",   juce::String (captureStart), nullptr);
        state.setProperty ("captureBpm",     captureBpm, nullptr);
        state.setProperty ("captureTimeSig", captureTimeSig, nullptr);
    }

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void InversoProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;

    auto state = juce::ValueTree::fromXml (*xml);
    const juce::String path = state.getProperty ("captureFile").toString();
    const juce::int64 start = state.getProperty ("captureStart").toString().getLargeIntValue();
    const double bpm = (double) state.getProperty ("captureBpm", 0.0);
    const int ts = (int) state.getProperty ("captureTimeSig", 4);

    apvts.replaceState (state);

    if (path.isNotEmpty())
    {
        {
            std::lock_guard<std::mutex> l (captureInfoMutex);
            captureFilePath = path;
            captureStart = start;
            captureBpm = bpm;
            captureTimeSig = ts;
        }
        {
            std::lock_guard<std::mutex> l (jobMutex);
            jobLoadFile = juce::File (path);
            jobLoadStart = start;
            jobLoadBpm = bpm;
            jobLoadTimeSig = ts;
        }
        notify();
    }
}

//==============================================================================
juce::AudioProcessorEditor* InversoProcessor::createEditor()
{
    return new InversoEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new InversoProcessor();
}
