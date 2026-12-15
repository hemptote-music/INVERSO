#include "PluginEditor.h"

using namespace inverso;

//==============================================================================
InversoLookAndFeel::InversoLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, Colours::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, Colours::text);
    setColour (juce::TextButton::textColourOffId, Colours::text);
    setColour (juce::TextButton::textColourOnId, Colours::background);
    setColour (juce::ToggleButton::textColourId, Colours::dimText);
}

void InversoLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                           float startAngle, float endAngle, juce::Slider& s)
{
    auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (4.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float angle = startAngle + pos * (endAngle - startAngle);
    const float track = 3.5f;

    juce::Path bg;
    bg.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f, startAngle, endAngle, true);
    g.setColour (Colours::outline);
    g.strokePath (bg, juce::PathStrokeType (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path val;
    val.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f, startAngle, angle, true);
    g.setColour (s.isMouseOverOrDragging() ? Colours::reverse.brighter (0.2f) : Colours::reverse);
    g.strokePath (val, juce::PathStrokeType (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float inner = radius - track * 2.8f;
    g.setColour (Colours::background);
    g.fillEllipse (juce::Rectangle<float> (inner * 2.0f, inner * 2.0f).withCentre (centre));

    juce::Path pointer;
    pointer.addRoundedRectangle (-1.5f, -inner + 3.0f, 3.0f, inner * 0.45f, 1.5f);
    pointer.applyTransform (juce::AffineTransform::rotation (angle).translated (centre));
    g.setColour (Colours::text);
    g.fillPath (pointer);
}

void InversoLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& colour,
                                               bool highlighted, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto c = colour;
    if (down) c = c.darker (0.2f);
    else if (highlighted) c = c.brighter (0.1f);
    g.setColour (c);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (Colours::outline);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
}

void InversoLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    g.setColour (on ? Colours::panel.brighter (0.08f) : Colours::panel);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (on ? Colours::reverse : Colours::outline);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    g.setColour (on ? Colours::reverse : (highlighted ? Colours::text : Colours::dimText));
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
}

juce::Label* InversoLookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (juce::FontOptions (12.0f));
    l->setColour (juce::Label::textColourId, Colours::dimText);
    l->setColour (juce::Label::outlineWhenEditingColourId, Colours::reverse);
    l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    return l;
}

//==============================================================================
InversoEditor::InversoEditor (InversoProcessor& p)
    : AudioProcessorEditor (p), proc (p), waveform (p)
{
    setLookAndFeel (&lnf);

    addAndMakeVisible (waveform);

    captureButton.setColour (juce::TextButton::buttonColourId, Colours::panel);
    captureButton.onClick = [this] { proc.toggleCapture(); updateStatus(); };
    addAndMakeVisible (captureButton);

    clearButton.setColour (juce::TextButton::buttonColourId, Colours::panel);
    clearButton.onClick = [this] { proc.clearCapture(); updateStatus(); };
    addAndMakeVisible (clearButton);

    fitButton.setColour (juce::TextButton::buttonColourId, Colours::panel);
    fitButton.setTooltip ("Show everything. On the waveform: wheel = zoom, drag = scroll, Option + wheel = vertical zoom, double-click = show all");
    fitButton.onClick = [this] { waveform.zoomToFit(); };
    addAndMakeVisible (fitButton);

    followButton.setToggleState (true, juce::dontSendNotification);
    followButton.onClick = [this] { waveform.setFollowPlayhead (followButton.getToggleState()); };
    addAndMakeVisible (followButton);

    splitButton.setToggleState (true, juce::dontSendNotification);
    splitButton.setTooltip ("Vocal and reverse reverb in two lanes (on) or on top of each other (off)");
    splitButton.onClick = [this] { waveform.setSplitView (splitButton.getToggleState()); };
    addAndMakeVisible (splitButton);

    status.setFont (juce::FontOptions (13.0f));
    status.setColour (juce::Label::textColourId, Colours::dimText);
    addAndMakeVisible (status);

    addKnob (decay,   "decay",   "DECAY");
    addKnob (gap,     "gap",     "GAP");
    addKnob (damping, "damping", "DAMPING");
    addKnob (lowCut,  "lowcut",  "LOW CUT");
    addKnob (highCut, "highcut", "HIGH CUT");
    addKnob (width,   "width",   "WIDTH");
    addKnob (duck,    "duck",    "DUCK");
    addKnob (release, "release", "RELEASE");
    addKnob (dry,     "dry",     "DRY");
    addKnob (wet,     "wet",     "REVERSE");

    decay.slider.setTooltip ("Length of the reverb, so how long each swell grows before a word");
    gap.slider.setTooltip ("Short silence between the end of the swell and the word");
    duck.slider.setTooltip ("Lowers the swell while the voice is singing, so it fills the gaps between words");
    release.slider.setTooltip ("How fast the swell comes back after the voice stops");

    setResizable (true, true);
    setResizeLimits (820, 500, 2400, 1400);
    setSize (980, 600);
    startTimerHz (60);
    updateStatus();
}

InversoEditor::~InversoEditor()
{
    setLookAndFeel (nullptr);
}

void InversoEditor::addKnob (Knob& k, const juce::String& paramId, const juce::String& name)
{
    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    k.slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
    k.slider.setRotaryParameters (juce::degreesToRadians (225.0f), juce::degreesToRadians (495.0f), true);
    addAndMakeVisible (k.slider);
    k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, paramId, k.slider);

    k.label.setText (name, juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    k.label.setColour (juce::Label::textColourId, Colours::text);
    addAndMakeVisible (k.label);
}

//==============================================================================
void InversoEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colours::background);

    // subtle top light, breathing with the beat
    g.setGradientFill (juce::ColourGradient (Colours::reverse.withAlpha (0.05f + 0.06f * pulse), 0.0f, 0.0f,
                                             Colours::background.withAlpha (0.0f), 0.0f, 120.0f, false));
    g.fillRect (getLocalBounds().removeFromTop (120));

    auto header = getLocalBounds().removeFromTop (56).reduced (20, 0);
    drawLogo (g, header.removeFromLeft (170).toFloat(), 26.0f, pulse);
    g.setColour (Colours::dimText);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("REVERSE REVERB  /  by HEMPTOTE", header.removeFromLeft (260), juce::Justification::centredLeft);

    // tape reels: spin backwards while the reverse reverb is being built
    if (! reelsArea.isEmpty())
    {
        const bool active = proc.isRendering();
        auto drawReel = [&] (juce::Rectangle<float> r, float angle)
        {
            const auto c = r.getCentre();
            const float rad = r.getWidth() * 0.5f;
            g.setColour (active ? Colours::reverse : Colours::outline);
            g.drawEllipse (r.reduced (0.5f), 1.4f);
            g.fillEllipse (r.withSizeKeepingCentre (rad * 0.5f, rad * 0.5f));
            for (int k = 0; k < 3; ++k)
            {
                const float a = angle + (float) k * juce::MathConstants<float>::twoPi / 3.0f;
                g.drawLine (c.x + std::sin (a) * rad * 0.3f, c.y - std::cos (a) * rad * 0.3f,
                            c.x + std::sin (a) * rad * 0.8f, c.y - std::cos (a) * rad * 0.8f, 1.4f);
            }
        };
        auto ra = reelsArea.toFloat();
        const float d = ra.getHeight();
        drawReel (ra.removeFromLeft (d), reelAngle);
        ra.removeFromLeft (4.0f);
        drawReel (ra.removeFromLeft (d), reelAngle * 1.3f);
    }

    // section titles over the knobs
    auto knobs = getLocalBounds().removeFromBottom (150).reduced (20, 0);
    const int unit = knobs.getWidth() / 10;
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    auto drawSection = [&] (int firstKnob, int count, const juce::String& title)
    {
        auto r = juce::Rectangle<int> (knobs.getX() + firstKnob * unit + 6, knobs.getY() + 4, count * unit - 12, 14);
        g.setColour (Colours::outline);
        g.drawHorizontalLine (r.getCentreY(), (float) r.getX(), (float) r.getRight());
        g.setColour (Colours::background);
        const int tw = 12 + title.length() * 7;
        g.fillRect (r.withSizeKeepingCentre (tw, 14));
        g.setColour (Colours::dimText);
        g.drawText (title, r, juce::Justification::centred);
    };
    drawSection (0, 6, "REVERB");
    drawSection (6, 2, "FILL THE GAPS");
    drawSection (8, 2, "MIX");
}

void InversoEditor::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop (56).reduced (20, 12);

    followButton.setBounds (header.removeFromRight (80));
    header.removeFromRight (8);
    splitButton.setBounds (header.removeFromRight (64));
    header.removeFromRight (8);
    fitButton.setBounds (header.removeFromRight (56));
    header.removeFromRight (8);
    clearButton.setBounds (header.removeFromRight (80));
    header.removeFromRight (8);
    captureButton.setBounds (header.removeFromRight (150));

    auto knobs = area.removeFromBottom (150).reduced (20, 0);
    {
        auto statusRow = area.removeFromBottom (28).reduced (20, 0);
        reelsArea = statusRow.removeFromLeft (40).withSizeKeepingCentre (40, 18);
        statusRow.removeFromLeft (8);
        status.setBounds (statusRow);
    }
    waveform.setBounds (area.reduced (20, 0));

    knobs.removeFromTop (22);
    const int unit = knobs.getWidth() / 10;
    Knob* all[] = { &decay, &gap, &damping, &lowCut, &highCut, &width, &duck, &release, &dry, &wet };
    for (auto* k : all)
    {
        auto r = knobs.removeFromLeft (unit);
        k->label.setBounds (r.removeFromTop (16));
        k->slider.setBounds (r.reduced (6, 2));
    }
}

//==============================================================================
void InversoEditor::timerCallback()
{
    const double t = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (startTime == 0.0) { startTime = t; lastFrame = t; }
    const double dt = juce::jlimit (0.0, 0.1, t - lastFrame);
    lastFrame = t;
    now = t - startTime;

    pulse = beatPulse (proc, now);
    if (proc.isRendering())
        reelAngle -= (float) (dt * 9.0); // backwards

    waveform.tick (now, dt);
    updateStatus();
    repaint (0, 0, getWidth(), 60);
    repaint (reelsArea);
}

void InversoEditor::updateStatus()
{
    using CS = InversoProcessor::CaptureState;
    const auto st = proc.getCaptureState();

    switch (st)
    {
        case CS::idle:
            captureButton.setButtonText (proc.getCaptureForUI() != nullptr ? "CAPTURE AGAIN" : "CAPTURE");
            captureButton.setColour (juce::TextButton::buttonColourId, Colours::panel);
            captureButton.setColour (juce::TextButton::textColourOffId, Colours::text);
            break;
        case CS::armed:
            captureButton.setButtonText ("ARMED (cancel)");
            captureButton.setColour (juce::TextButton::buttonColourId, Colours::record.withAlpha (0.12f + 0.25f * pulse));
            captureButton.setColour (juce::TextButton::textColourOffId, Colours::record);
            break;
        case CS::recording:
        case CS::finishing:
            captureButton.setButtonText (juce::String::fromUTF8 ("\xe2\x96\xa0 STOP"));
            captureButton.setColour (juce::TextButton::buttonColourId, Colours::record.withAlpha (0.75f + 0.25f * pulse));
            captureButton.setColour (juce::TextButton::textColourOffId, Colours::background);
            break;
    }

    clearButton.setEnabled (st == CS::idle && proc.getCaptureForUI() != nullptr);

    juce::String text;
    const auto err = proc.getLastError();

    if (err.isNotEmpty())
        text = err;
    else if (st == CS::armed)
        text = "Waiting for your DAW to play...";
    else if (st == CS::recording)
        text = "Recording the channel. It plays dry while capturing.";
    else if (proc.isRendering())
        text = "Rewinding the vocal through the reverb...  " + juce::String (juce::roundToInt (proc.getRenderProgress() * 100.0f)) + " %";
    else if (auto cap = proc.getCaptureForUI())
    {
        const double secs = cap->audio.getNumSamples() / cap->sampleRate;
        text = "Ready. " + juce::String (secs, 1) + " s captured. Play the song: the reverse reverb plays in sync. "
               "Edited the vocal? Capture again.";
    }
    else
        text = "Put INVERSO on the vocal channel, press CAPTURE and play the part.";

    if (status.getText() != text)
        status.setText (text, juce::dontSendNotification);
}
