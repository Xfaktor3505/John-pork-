#include <juce_audio_utils/juce_audio_utils.h>

class PhoneVerb : public juce::AudioProcessor
{
public:
    PhoneVerb() : AudioProcessor (BusesProperties()
                      .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
                  params (*this, nullptr, "STATE", layout()) {}

    static juce::AudioProcessorValueTreeState::ParameterLayout layout()
    {
        using P = juce::AudioParameterFloat;
        return { std::make_unique<P> (juce::ParameterID { "wet", 1 }, "Wet", 0.0f, 1.0f, 0.0f),
                 std::make_unique<P> (juce::ParameterID { "dry", 1 }, "Dry", 0.0f, 1.0f, 1.0f) };
    }

    void prepareToPlay (double rate, int) override { reverb.setSampleRate (rate); update(); reverb.reset(); }
    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        auto out = l.getMainOutputChannelSet();
        return out == l.getMainInputChannelSet()
            && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        update();
        if (buffer.getNumChannels() > 1)
            reverb.processStereo (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples());
        else
            reverb.processMono (buffer.getWritePointer (0), buffer.getNumSamples());
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "PhoneVerb"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& data) override
    {
        if (auto xml = params.copyState().createXml())
            copyXmlToBinary (*xml, data);
    }
    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
            params.replaceState (juce::ValueTree::fromXml (*xml));
    }

    juce::AudioProcessorValueTreeState params;

private:
    void update()
    {
        juce::Reverb::Parameters p;
        p.roomSize = 0.75f;
        p.damping  = 0.4f;
        p.width    = 1.0f;
        p.wetLevel = params.getRawParameterValue ("wet")->load() * 0.6f;
        p.dryLevel = params.getRawParameterValue ("dry")->load() * 0.5f; // 0.5 = unity in juce::Reverb
        reverb.setParameters (p);
    }
    juce::Reverb reverb;
};

class PhoneEditor : public juce::AudioProcessorEditor, private juce::Timer
{
    enum Screen { ringing = 0, answered = 1, declined = 2 };

public:
    explicit PhoneEditor (PhoneVerb& p) : AudioProcessorEditor (p), proc (p)
    {
        style (answer, juce::Colour (0xff34c759), "Answer");
        style (decline, juce::Colour (0xffff3b30), "Decline");
        style (hangUp, juce::Colour (0xffff3b30), "Hang up");
        style (photo, juce::Colour (0xff3a3a3c), "Choose caller photo");

        answer.onClick = [this]
        {
            auto* wet = proc.params.getParameter ("wet");
            if (wet->getValue() < 0.01f)
            {
                wet->beginChangeGesture();
                wet->setValueNotifyingHost (0.35f);
                wet->endChangeGesture();
            }
            setScreen (answered);
        };
        decline.onClick = [this] { setScreen (declined); };
        hangUp.onClick  = [this] { setScreen (ringing); };
        photo.onClick   = [this] { choosePhoto(); };

        for (auto* s : { &wetKnob, &dryKnob })
        {
            s->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 24);
            addChildComponent (*s);
        }
        wetAttach = std::make_unique<Attach> (proc.params, "wet", wetKnob);
        dryAttach = std::make_unique<Attach> (proc.params, "dry", dryKnob);
        for (auto* s : { &wetKnob, &dryKnob })
        {
            s->textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100)) + "%"; };
            s->updateText();
        }

        name.setEditable (true);
        name.setJustificationType (juce::Justification::centred);
        name.setFont (juce::FontOptions (30.0f));
        name.onTextChange = [this] { proc.params.state.setProperty ("caller", name.getText(), nullptr); };
        addAndMakeVisible (name);

        setSize (320, 560);
        refresh();
        startTimerHz (30);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff1c1c1e));
        g.setColour (juce::Colours::lightgrey);
        g.setFont (juce::FontOptions (16.0f));
        const char* status[] = { "incoming call...", "on call: WET", "call declined: DRY" };
        g.drawText (status[screen], 0, 70, getWidth(), 24, juce::Justification::centred);

        if (screen == ringing)
        {
            juce::Rectangle<float> circle (70.0f, 130.0f, 180.0f, 180.0f);
            float pulse = 6.0f + 6.0f * std::sin (phase);
            g.setColour (juce::Colours::white.withAlpha (0.15f));
            g.fillEllipse (circle.expanded (pulse));
            g.setColour (juce::Colour (0xff636366));
            g.fillEllipse (circle);

            if (image.isValid())
            {
                juce::Graphics::ScopedSaveState save (g);
                juce::Path clip;
                clip.addEllipse (circle);
                g.reduceClipRegion (clip);
                g.drawImage (image, circle, juce::RectanglePlacement::fillDestination);
            }
        }
    }

    void resized() override
    {
        name.setBounds (20, 28, 280, 40);
        photo.setBounds (80, 340, 160, 30);
        decline.setBounds (35, 440, 100, 60);
        answer.setBounds (185, 440, 100, 60);
        wetKnob.setBounds (60, 160, 200, 220);
        dryKnob.setBounds (60, 160, 200, 220);
        hangUp.setBounds (90, 440, 140, 60);
    }

private:
    using Attach = juce::AudioProcessorValueTreeState::SliderAttachment;

    void style (juce::TextButton& b, juce::Colour c, const juce::String& text)
    {
        b.setButtonText (text);
        b.setColour (juce::TextButton::buttonColourId, c);
        addChildComponent (b);
    }

    void setScreen (Screen s) { proc.params.state.setProperty ("screen", (int) s, nullptr); refresh(); }

    void refresh()
    {
        auto& state = proc.params.state;
        screen = juce::jlimit (0, 2, (int) state.getProperty ("screen", 0));
        answer.setVisible (screen == ringing);
        decline.setVisible (screen == ringing);
        photo.setVisible (screen == ringing);
        hangUp.setVisible (screen != ringing);
        wetKnob.setVisible (screen == answered);
        dryKnob.setVisible (screen == declined);

        if (! name.isBeingEdited())
            name.setText (state.getProperty ("caller", "Mystery Caller").toString(), juce::dontSendNotification);

        auto path = state.getProperty ("photo", "").toString();
        if (path != loadedPath)
        {
            loadedPath = path;
            image = path.isEmpty() ? juce::Image() : juce::ImageFileFormat::loadFrom (juce::File (path));
        }
        repaint();
    }

    void choosePhoto()
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose a picture", juce::File(), "*.png;*.jpg;*.jpeg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc)
            {
                if (fc.getResult().existsAsFile())
                {
                    proc.params.state.setProperty ("photo", fc.getResult().getFullPathName(), nullptr);
                    refresh();
                }
            });
    }

    void timerCallback() override { phase += 0.2f; refresh(); }

    PhoneVerb& proc;
    juce::TextButton answer, decline, hangUp, photo;
    juce::Slider wetKnob, dryKnob;
    std::unique_ptr<Attach> wetAttach, dryAttach;
    juce::Label name;
    juce::Image image;
    juce::String loadedPath;
    std::unique_ptr<juce::FileChooser> chooser;
    int screen = ringing;
    float phase = 0.0f;
};

juce::AudioProcessorEditor* PhoneVerb::createEditor() { return new PhoneEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PhoneVerb(); }
