#include "Modules.h"
#include "SequencerModules.h"
#include "MidiToolModules.h"
#include "SampleLauncher.h"
#include "Metering.h"
#include "../App/Translation.h"
#include "../UI/Theme.h"

namespace rc::modules
{
    namespace
    {
        juce::String utf8 (const char* text)   { return rc::tr (text); }   // texte visible, traduit

        float dbToGain (float db)              { return juce::Decibels::decibelsToGain (db, -60.0f); }

        juce::AudioParameterBool* makeBool (const juce::String& id, const juce::String& name, bool initial)
        {
            return new juce::AudioParameterBool (juce::ParameterID { id, 1 }, name, initial);
        }

        juce::AudioParameterInt* makeInt (const juce::String& id, const juce::String& name, int min, int max, int initial)
        {
            return new juce::AudioParameterInt (juce::ParameterID { id, 1 }, name, min, max, initial);
        }
    }

    //==========================================================================
    std::unique_ptr<juce::AudioProcessor> create (ShowGraph& graph, const juce::String& nodeId, const juce::String& type,
                                                  int inputs, int outputs, bool stereo, int midiInputs)
    {
        outputs = juce::jlimit (1, 32, outputs);

        if (type == recorder)
            return metering::makeMetered<RecorderModule> (graph, nodeId, juce::jlimit (0, 32, inputs), stereo,
                                                          juce::jlimit (0, (int) RecorderModule::maxMidiInputs, midiInputs));

        inputs = juce::jlimit (1, 32, inputs);

        if (type == level)       return metering::makeMetered<LevelModule> (graph, nodeId, stereo);
        if (type == mixer)       return metering::makeMetered<MixerModule> (graph, nodeId, inputs, outputs, stereo);
        if (type == router)      return metering::makeMetered<RouterModule> (graph, nodeId, outputs, stereo);
        if (type == midiFilter)  return metering::makeMetered<MidiFilterModule> (graph, nodeId);
        if (type == macro)       return metering::makeMetered<MacroModule> (graph, nodeId);
        if (type == stepSequencer) return metering::makeMetered<StepSequencerModule> (graph, nodeId);
        if (type == euclidean)   return metering::makeMetered<EuclideanModule> (graph, nodeId, outputs);
        if (type == volumeToCc)  return metering::makeMetered<VolumeToCcModule> (graph, nodeId);
        if (type == velocityToCc) return metering::makeMetered<VelocityToCcModule> (graph, nodeId);
        if (type == midiComp)    return metering::makeMetered<MidiCompModule> (graph, nodeId);
        if (type == sampleLauncher) return metering::makeMetered<SampleLauncherModule> (graph, nodeId);
        return {};
    }

    juce::String displayName (const juce::String& type)
    {
        if (type == level)       return "Level";
        if (type == mixer)       return "Mixer";
        if (type == router)      return "Router";
        if (type == midiFilter)  return "Filter";
        if (type == recorder)    return rc::tr ("Enregistreur");
        if (type == macro)       return "Macro";
        if (type == stepSequencer) return "Sequencer";
        if (type == euclidean)   return "Euclidean generator";
        if (type == volumeToCc)  return "Volume to CC";
        if (type == velocityToCc) return "Velocity to CC";
        if (type == midiComp)    return "Comp";
        if (type == sampleLauncher) return "Sample launcher";
        if (type == hwAudioIn)   return rc::tr ("Entrée audio");
        if (type == hwAudioOut)  return rc::tr ("Sortie audio");
        if (type == hwMidiIn)    return rc::tr ("Entrée MIDI");
        if (type == hwMidiOut)   return rc::tr ("Sortie MIDI");
        return type;
    }

    juce::StringArray audioModuleTypes()
    {
        return { level, mixer, router, recorder, sampleLauncher, macro };
    }

    juce::StringArray midiModuleTypes()
    {
        return { midiFilter, stepSequencer, euclidean, velocityToCc, volumeToCc, midiComp };
    }

    bool isMidiModule (const juce::String& type)
    {
        return midiModuleTypes().contains (type);
    }

    juce::StringArray hardwareModuleTypes()
    {
        return { hwAudioIn, hwAudioOut, hwMidiIn, hwMidiOut };
    }

    bool isHardwareModule (const juce::String& type)   { return hardwareModuleTypes().contains (type); }
    bool isHardwareInput (const juce::String& type)    { return type == hwAudioIn || type == hwMidiIn; }
    bool isHardwareMidi (const juce::String& type)     { return type == hwMidiIn || type == hwMidiOut; }

    //==========================================================================
    ModuleNode::ModuleNode (ShowGraph& g, const juce::String& nodeId, const juce::String& name,
                            int numInputs, int numOutputs, bool midiIn, bool midiOut)
        : BasicNode (name, numInputs, numOutputs, midiIn, midiOut), graph (g), snapshot (nodeId)
    {
    }

    juce::AudioProcessorEditor* ModuleNode::createEditor()
    {
        return new juce::GenericAudioProcessorEditor (*this);
    }

    void ModuleNode::getStateInformation (juce::MemoryBlock& data)
    {
        juce::XmlElement xml ("MODULE");

        for (auto* p : getParameters())
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                xml.setAttribute (withId->paramID, (double) p->getValue());

        copyXmlToBinary (xml, data);
    }

    void ModuleNode::setStateInformation (const void* data, int size)
    {
        auto xml = getXmlFromBinary (data, size);
        if (xml == nullptr)
            return;

        for (auto* p : getParameters())
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                if (xml->hasAttribute (withId->paramID))
                    p->setValueNotifyingHost ((float) xml->getDoubleAttribute (withId->paramID));
    }

    void ModuleNode::applySnapshot()
    {
        snapshot.apply (graph.getBlockContext(), [this] (int i)
        {
            return juce::isPositiveAndBelow (i, getParameters().size()) ? getParameters()[i] : nullptr;
        });
    }

    //==========================================================================
    // Level
    //==========================================================================
    LevelModule::LevelModule (ShowGraph& g, const juce::String& nodeId, bool stereo)
        : ModuleNode (g, nodeId, "Level", stereo ? 2 : 1, stereo ? 2 : 1, false, false)
    {
        volume = nodes::makeVolumeParameter ("volume", "Volume");
        mute   = makeBool ("mute", "Mute", false);
        addParameter (volume);
        addParameter (mute);
    }

    void LevelModule::prepareToPlay (double sampleRate, int)
    {
        gain.reset (sampleRate, 0.02);
        gain.setCurrentAndTargetValue (mute->get() ? 0.0f : dbToGain (volume->get()));
    }

    void LevelModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        midi.clear();
        applySnapshot();

        gain.setTargetValue (mute->get() ? 0.0f : dbToGain (volume->get()));
        gain.applyGain (buffer, buffer.getNumSamples());
    }

    //==========================================================================
    // Mixer : console de retours
    //==========================================================================
    MixerModule::MixerModule (ShowGraph& g, const juce::String& nodeId, int numIns, int numOuts, bool stereo)
        : ModuleNode (g, nodeId, "Mixer", numIns * (stereo ? 2 : 1), numOuts * (stereo ? 2 : 1), false, false),
          numInputs (numIns), numOutputs (numOuts), channelsPerStrip (stereo ? 2 : 1),
          sends ((size_t) (numIns * numOuts)), inputMutes ((size_t) numIns), masters ((size_t) numOuts)
    {
        // Ordre des paramètres : par entrée (mute, puis départs), puis les masters.
        for (int i = 0; i < numInputs; ++i)
        {
            auto in = juce::String (i + 1);
            inputMutes[(size_t) i] = makeBool ("in" + in + "_mute", utf8 ("Entrée ") + in + " mute", false);
            addParameter (inputMutes[(size_t) i]);

            for (int o = 0; o < numOutputs; ++o)
            {
                auto out = juce::String (o + 1);
                auto& send = sends[(size_t) (i * numOutputs + o)];
                send.level = nodes::makeVolumeParameter ("in" + in + "_to" + out,
                                                         utf8 ("Entrée ") + in + utf8 (" → mix ") + out);
                addParameter (send.level);
            }
        }

        for (int o = 0; o < numOutputs; ++o)
        {
            auto out = juce::String (o + 1);
            masters[(size_t) o].level = nodes::makeVolumeParameter ("out" + out + "_volume", "Mix " + out + " volume");
            masters[(size_t) o].mute  = makeBool ("out" + out + "_mute", "Mix " + out + " mute", false);
            addParameter (masters[(size_t) o].level);
            addParameter (masters[(size_t) o].mute);
        }
    }

    void MixerModule::prepareToPlay (double sampleRate, int blockSize)
    {
        mixes.setSize (numOutputs * channelsPerStrip, juce::jmax (1, blockSize));

        for (int i = 0; i < numInputs; ++i)
            for (int o = 0; o < numOutputs; ++o)
            {
                auto& send = sends[(size_t) (i * numOutputs + o)];
                send.gain.reset (sampleRate, 0.02);
                send.gain.setCurrentAndTargetValue (inputMutes[(size_t) i]->get() ? 0.0f : dbToGain (send.level->get()));
            }

        for (auto& m : masters)
        {
            m.gain.reset (sampleRate, 0.02);
            m.gain.setCurrentAndTargetValue (m.mute->get() ? 0.0f : dbToGain (m.level->get()));
        }
    }

    void MixerModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        midi.clear();
        applySnapshot();

        auto n = buffer.getNumSamples();
        mixes.setSize (numOutputs * channelsPerStrip, n, false, false, true);   // ne réalloue que si nécessaire
        mixes.clear();

        // 1. Chaque mix = somme des entrées, chacune à son niveau de départ (lissé)
        for (int i = 0; i < numInputs; ++i)
        {
            auto muted = inputMutes[(size_t) i]->get();

            for (int o = 0; o < numOutputs; ++o)
            {
                auto& send = sends[(size_t) (i * numOutputs + o)];
                send.gain.setTargetValue (muted ? 0.0f : dbToGain (send.level->get()));
                auto start = send.gain.getCurrentValue();
                auto end = send.gain.skip (n);

                if (start == 0.0f && end == 0.0f)
                    continue;

                for (int c = 0; c < channelsPerStrip; ++c)
                {
                    auto source = i * channelsPerStrip + c;
                    if (source < buffer.getNumChannels())
                        mixes.addFromWithRamp (o * channelsPerStrip + c, 0, buffer.getReadPointer (source), n, start, end);
                }
            }
        }

        // 2. Chaque sortie : son mix, à son volume général
        for (int o = 0; o < numOutputs; ++o)
        {
            auto& m = masters[(size_t) o];
            m.gain.setTargetValue (m.mute->get() ? 0.0f : dbToGain (m.level->get()));
            auto start = m.gain.getCurrentValue();
            auto end = m.gain.skip (n);

            for (int c = 0; c < channelsPerStrip; ++c)
            {
                auto dest = o * channelsPerStrip + c;
                if (dest < buffer.getNumChannels())
                    buffer.copyFromWithRamp (dest, 0, mixes.getReadPointer (dest), n, start, end);
            }
        }

        for (int c = numOutputs * channelsPerStrip; c < buffer.getNumChannels(); ++c)
            buffer.clear (c, 0, n);
    }

    void MixerModule::setStripNames (const juce::StringArray& ins, const juce::StringArray& outs)
    {
        const juce::ScopedLock sl (namesLock);
        inputNames = ins;
        outputNames = outs;
    }

    juce::String MixerModule::getInputName (int i) const
    {
        const juce::ScopedLock sl (namesLock);
        return inputNames[i].isNotEmpty() ? inputNames[i] : utf8 ("Entrée ") + juce::String (i + 1);
    }

    juce::String MixerModule::getOutputName (int o) const
    {
        const juce::ScopedLock sl (namesLock);
        return outputNames[o].isNotEmpty() ? outputNames[o] : "Mix " + juce::String (o + 1);
    }

    //==========================================================================
    /** Éditeur du Mixer : une ligne par entrée (mute + un potentiomètre par mix),
        une rangée de masters en bas (volume + mute par mix). */
    class MixerEditor : public juce::AudioProcessorEditor,
                        private juce::Timer
    {
    public:
        explicit MixerEditor (MixerModule& m) : AudioProcessorEditor (m), mixer (m)
        {
            auto numIns = mixer.getNumInputs(), numOuts = mixer.getNumOutputs();

            for (int o = 0; o < numOuts; ++o)
                content.addAndMakeVisible (outputLabels.add (new juce::Label()));

            for (int i = 0; i < numIns; ++i)
            {
                content.addAndMakeVisible (inputLabels.add (new juce::Label()));

                auto* mute = inputMutes.add (new juce::TextButton ("M"));
                mute->setClickingTogglesState (true);
                mute->setColour (juce::TextButton::buttonOnColourId, ui::theme::palette().mute);
                content.addAndMakeVisible (mute);
                attachments.add (new juce::ButtonParameterAttachment (mixer.getInputMute (i), *mute));

                for (int o = 0; o < numOuts; ++o)
                {
                    auto* knob = knobs.add (new juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow));
                    knob->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 16);
                    knob->setDoubleClickReturnValue (true, 0.0);
                    content.addAndMakeVisible (knob);
                    sliderAttachments.add (new juce::SliderParameterAttachment (mixer.getSend (i, o), *knob));
                }
            }

            masterLabel.setText ("Master", juce::dontSendNotification);
            masterLabel.setFont (juce::Font (juce::FontOptions (13.0f).withStyle ("Bold")));
            content.addAndMakeVisible (masterLabel);

            for (int o = 0; o < numOuts; ++o)
            {
                auto* fader = masterFaders.add (new juce::Slider (juce::Slider::LinearBar, juce::Slider::TextBoxLeft));
                fader->setDoubleClickReturnValue (true, 0.0);
                content.addAndMakeVisible (fader);
                sliderAttachments.add (new juce::SliderParameterAttachment (mixer.getOutputVolume (o), *fader));

                auto* mute = masterMutes.add (new juce::TextButton ("M"));
                mute->setClickingTogglesState (true);
                mute->setColour (juce::TextButton::buttonOnColourId, ui::theme::palette().mute);
                content.addAndMakeVisible (mute);
                attachments.add (new juce::ButtonParameterAttachment (mixer.getOutputMute (o), *mute));
            }

            viewport.setViewedComponent (&content, false);
            addAndMakeVisible (viewport);

            refreshNames();
            startTimerHz (2);   // les noms peuvent changer dans le rack

            auto contentWidth = nameWidth + muteWidth + numOuts * cellWidth + 20;
            auto contentHeight = headerHeight + numIns * rowHeight + masterHeight + 20;
            content.setSize (contentWidth, contentHeight);
            setResizable (true, false);
            setSize (juce::jmin (1200, contentWidth + 16), juce::jmin (800, contentHeight + 16));
        }

        ~MixerEditor() override
        {
            // Les liaisons avant les contrôles qu'elles pilotent.
            attachments.clear();
            sliderAttachments.clear();
            viewport.setViewedComponent (nullptr, false);
        }

        void paint (juce::Graphics& g) override
        {
            ui::theme::paintPanel (g, getLocalBounds());
        }

        void resized() override
        {
            viewport.setBounds (getLocalBounds());

            auto numIns = mixer.getNumInputs(), numOuts = mixer.getNumOutputs();
            auto x0 = nameWidth + muteWidth;

            for (int o = 0; o < numOuts; ++o)
                outputLabels[o]->setBounds (x0 + o * cellWidth, 6, cellWidth, headerHeight - 10);

            for (int i = 0; i < numIns; ++i)
            {
                auto y = headerHeight + i * rowHeight;
                inputLabels[i]->setBounds (8, y, nameWidth - 12, rowHeight);
                inputMutes[i]->setBounds (nameWidth, y + rowHeight / 2 - 12, muteWidth - 10, 24);

                for (int o = 0; o < numOuts; ++o)
                    knobs[i * numOuts + o]->setBounds (x0 + o * cellWidth + 6, y + 2, cellWidth - 12, rowHeight - 4);
            }

            auto y = headerHeight + numIns * rowHeight + 10;
            masterLabel.setBounds (8, y, nameWidth - 12, 28);

            for (int o = 0; o < numOuts; ++o)
            {
                auto cell = juce::Rectangle<int> (x0 + o * cellWidth + 6, y, cellWidth - 12, masterHeight - 20);
                masterMutes[o]->setBounds (cell.removeFromBottom (24).withSizeKeepingCentre (40, 24));
                cell.removeFromBottom (4);
                masterFaders[o]->setBounds (cell.removeFromTop (28));
            }
        }

    private:
        void timerCallback() override   { refreshNames(); }

        void refreshNames()
        {
            for (int o = 0; o < outputLabels.size(); ++o)
            {
                outputLabels[o]->setText (mixer.getOutputName (o), juce::dontSendNotification);
                outputLabels[o]->setJustificationType (juce::Justification::centred);
                outputLabels[o]->setFont (juce::Font (juce::FontOptions (13.0f).withStyle ("Bold")));
            }

            for (int i = 0; i < inputLabels.size(); ++i)
                inputLabels[i]->setText (mixer.getInputName (i), juce::dontSendNotification);
        }

        static constexpr int nameWidth = 150, muteWidth = 50, cellWidth = 96;
        static constexpr int headerHeight = 34, rowHeight = 86, masterHeight = 90;

        MixerModule& mixer;
        juce::Viewport viewport;
        juce::Component content;
        juce::Label masterLabel;
        juce::OwnedArray<juce::Label> inputLabels, outputLabels;
        juce::OwnedArray<juce::TextButton> inputMutes, masterMutes;
        juce::OwnedArray<juce::Slider> knobs, masterFaders;
        juce::OwnedArray<juce::ButtonParameterAttachment> attachments;
        juce::OwnedArray<juce::SliderParameterAttachment> sliderAttachments;
    };

    juce::AudioProcessorEditor* MixerModule::createEditor()
    {
        return new MixerEditor (*this);
    }

    //==========================================================================
    // Router
    //==========================================================================
    RouterModule::RouterModule (ShowGraph& g, const juce::String& nodeId, int numOuts, bool stereo)
        : ModuleNode (g, nodeId, "Router", stereo ? 2 : 1, numOuts * (stereo ? 2 : 1), false, false),
          numOutputs (numOuts), channelsPerStrip (stereo ? 2 : 1), outs ((size_t) numOuts)
    {
        for (int o = 0; o < numOutputs; ++o)
        {
            auto n = juce::String (o + 1);
            outs[(size_t) o].on = makeBool ("out" + n + "_on", rc::tr ("Sortie ") + n, o == 0);   // seule la 1re est ouverte
            addParameter (outs[(size_t) o].on);
        }
    }

    void RouterModule::prepareToPlay (double sampleRate, int blockSize)
    {
        input.setSize (channelsPerStrip, juce::jmax (1, blockSize));

        for (auto& o : outs)
        {
            o.gain.reset (sampleRate, 0.01);
            o.gain.setCurrentAndTargetValue (o.on->get() ? 1.0f : 0.0f);
        }
    }

    void RouterModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        midi.clear();
        applySnapshot();

        auto n = buffer.getNumSamples();
        input.setSize (channelsPerStrip, n, false, false, true);

        // L'entrée occupe les mêmes canaux que la 1re sortie : on la met de côté.
        for (int c = 0; c < channelsPerStrip; ++c)
        {
            if (c < buffer.getNumChannels())
                input.copyFrom (c, 0, buffer, c, 0, n);
            else
                input.clear (c, 0, n);
        }

        for (int o = 0; o < numOutputs; ++o)
        {
            auto& out = outs[(size_t) o];
            out.gain.setTargetValue (out.on->get() ? 1.0f : 0.0f);
            auto start = out.gain.getCurrentValue();
            auto end = out.gain.skip (n);

            for (int c = 0; c < channelsPerStrip; ++c)
            {
                auto dest = o * channelsPerStrip + c;
                if (dest < buffer.getNumChannels())
                    buffer.copyFromWithRamp (dest, 0, input.getReadPointer (c), n, start, end);
            }
        }
    }

    //==========================================================================
    // MIDI Filter
    //==========================================================================
    MidiFilterModule::MidiFilterModule (ShowGraph& g, const juce::String& nodeId)
        : ModuleNode (g, nodeId, "Filter", 0, 0, true, true)
    {
        channel        = makeInt  ("channel", rc::tr ("Canal (0 = tous)"), 0, 16, 0);
        passNotes      = makeBool ("notes", "Notes", true);
        noteLow        = makeInt  ("noteLow", "Note min", 0, 127, 0);
        noteHigh       = makeInt  ("noteHigh", "Note max", 0, 127, 127);
        passCC         = makeBool ("cc", "CC", true);
        ccLow          = makeInt  ("ccLow", "CC min", 0, 127, 0);
        ccHigh         = makeInt  ("ccHigh", "CC max", 0, 127, 127);
        passPC         = makeBool ("pc", "Program Change", true);
        pcLow          = makeInt  ("pcLow", "PC min", 0, 127, 0);
        pcHigh         = makeInt  ("pcHigh", "PC max", 0, 127, 127);
        passPitchBend  = makeBool ("pitchBend", "Pitch bend", true);
        passAftertouch = makeBool ("aftertouch", "Aftertouch", true);
        passOther      = makeBool ("other", utf8 ("Autres (SysEx, horloge…)"), true);

        for (auto* p : std::initializer_list<juce::AudioProcessorParameter*> {
                 channel, passNotes, noteLow, noteHigh, passCC, ccLow, ccHigh,
                 passPC, pcLow, pcHigh, passPitchBend, passAftertouch, passOther })
            addParameter (p);
    }

    bool MidiFilterModule::passes (const juce::MidiMessage& m) const
    {
        auto inRange = [] (int value, juce::AudioParameterInt* low, juce::AudioParameterInt* high)
        {
            auto a = low->get(), b = high->get();
            return value >= juce::jmin (a, b) && value <= juce::jmax (a, b);
        };

        // Messages de canal : filtre de canal d'abord
        if (m.getChannel() > 0 && channel->get() != 0 && m.getChannel() != channel->get())
            return false;

        if (m.isNoteOnOrOff())                           return passNotes->get() && inRange (m.getNoteNumber(), noteLow, noteHigh);
        if (m.isController())                            return passCC->get() && inRange (m.getControllerNumber(), ccLow, ccHigh);
        if (m.isProgramChange())                         return passPC->get() && inRange (m.getProgramChangeNumber(), pcLow, pcHigh);
        if (m.isPitchWheel())                            return passPitchBend->get();
        if (m.isAftertouch() || m.isChannelPressure())   return passAftertouch->get();

        return passOther->get();
    }

    void MidiFilterModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        buffer.clear();
        applySnapshot();

        filtered.clear();

        for (const auto metadata : midi)
        {
            auto message = metadata.getMessage();
            if (passes (message))
                filtered.addEvent (message, metadata.samplePosition);
        }

        midi.swapWith (filtered);
    }

    //==========================================================================
    // Console
    //==========================================================================
    ConsoleModule::ConsoleModule (ShowGraph& g, const juce::String& nodeId)
        : ModuleNode (g, nodeId, "Console", 0, 0, false, false)
    {
        for (int i = 0; i < numChannels; ++i)
        {
            auto n = juce::String (i + 1);

            inGain[(size_t) i] = nodes::makeVolumeParameter (inputId (i, "gain"), utf8 ("Entrée ") + n + " gain");
            inMute[(size_t) i] = makeBool (inputId (i, "mute"), utf8 ("Entrée ") + n + " mute", false);
            inSolo[(size_t) i] = makeBool (inputId (i, "solo"), utf8 ("Entrée ") + n + " solo", false);
            addParameter (inGain[(size_t) i]);
            addParameter (inMute[(size_t) i]);
            addParameter (inSolo[(size_t) i]);
        }

        for (int i = 0; i < numChannels; ++i)
        {
            auto n = juce::String (i + 1);

            outVolume[(size_t) i] = nodes::makeVolumeParameter (outputId (i, "volume"), rc::tr ("Sortie ") + n + " volume");
            outMute[(size_t) i]   = makeBool (outputId (i, "mute"), rc::tr ("Sortie ") + n + " mute", false);
            addParameter (outVolume[(size_t) i]);
            addParameter (outMute[(size_t) i]);
        }
    }

    ConsoleModule::~ConsoleModule()
    {
        // Plus de console : gain unitaire partout.
        for (int i = 0; i < numChannels; ++i)
        {
            graph.console.inputGain[i] = 1.0f;
            graph.console.outputGain[i] = 1.0f;
        }
    }

    void ConsoleModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        buffer.clear();
        midi.clear();
        applySnapshot();   // snapshots et automation

        auto anySolo = false;
        for (auto* solo : inSolo)
            anySolo = anySolo || solo->get();

        for (int i = 0; i < numChannels; ++i)
        {
            auto audible = ! inMute[(size_t) i]->get() && (! anySolo || inSolo[(size_t) i]->get());
            graph.console.inputGain[i] = audible ? dbToGain (inGain[(size_t) i]->get()) : 0.0f;
            graph.console.outputGain[i] = outMute[(size_t) i]->get() ? 0.0f : dbToGain (outVolume[(size_t) i]->get());
        }
    }

    //==========================================================================
    // Enregistreur multipiste
    //==========================================================================
    RecorderModule::RecorderModule (ShowGraph& g, const juce::String& id, int inputs, bool isStereo, int midiInputs)
        : ModuleNode (g, id, rc::tr ("Enregistreur"), juce::jlimit (0, maxInputs, inputs) * (isStereo ? 2 : 1), 1,
                      midiInputs > 0, midiInputs > 0),
          nodeId (id), numInputs (juce::jlimit (0, maxInputs, inputs)), stereo (isStereo),
          numMidi (juce::jlimit (0, maxMidiInputs, midiInputs))
    {
        recordParam = makeBool ("rec", rc::tr ("Enregistrement"), false);   // « Enregistrer » = Save (menu)
        addParameter (recordParam);

        for (int k = 0; k < numInputs; ++k)
        {
            volumes[(size_t) k] = nodes::makeVolumeParameter ("vol" + juce::String (k + 1), rc::tr ("Relecture ") + juce::String (k + 1));
            addParameter (volumes[(size_t) k]);
        }

        midiEvents.resize ((size_t) midiCapacity);
    }

    RecorderModule::~RecorderModule()
    {
        stopReplay();
    }

    void RecorderModule::prepareToPlay (double, int blockSize)
    {
        pair.setSize (2, juce::jmax (blockSize, 512));

        for (auto& b : extraIn)    b.ensureSize (4096);
        for (auto& b : replayOut)  b.ensureSize (4096);
    }

    void RecorderModule::setTakes (const std::vector<recording::TakeWriter*>& newTakes, bool recordMidi, juce::int64 midiStartFrame)
    {
        const juce::SpinLock::ScopedLockType lock (takeLock);
        takes.fill (nullptr);

        for (size_t i = 0; i < newTakes.size() && i < takes.size(); ++i)
            takes[i] = newTakes[i];

        midiRecording = recordMidi && numMidi > 0;
        if (midiRecording)
            midiClock = midiStartFrame;
    }

    void RecorderModule::collectMidi (std::vector<recording::MidiEventAt>& destination)
    {
        midiFifo.read (midiFifo.getNumReady()).forEach ([this, &destination] (int index)
        {
            destination.push_back (midiEvents[(size_t) index]);
        });
    }

    void RecorderModule::receiveExtraMidi (int index, const juce::MidiBuffer& messages)
    {
        if (juce::isPositiveAndBelow (index + 1, maxMidiInputs))
            extraIn[(size_t) (index + 1)].addEvents (messages, 0, -1, 0);
    }

    void RecorderModule::recordMidiInput (int track, const juce::MidiBuffer& messages)
    {
        auto clock = midiClock.load();

        for (const auto metadata : messages)
        {
            auto size = metadata.numBytes;
            if (size < 1 || size > 3)
                continue;   // SysEx : non enregistré

            midiFifo.write (1).forEach ([&] (int index)
            {
                auto& e = midiEvents[(size_t) index];
                e.frame = clock + metadata.samplePosition;
                e.size = size;
                e.track = track;
                std::memcpy (e.bytes, metadata.data, (size_t) size);
            });
        }
    }

    void RecorderModule::startReplay (std::vector<std::unique_ptr<juce::AudioFormatReader>>&& newReaders,
                                      std::vector<MidiTrack>&& newMidiTracks, juce::int64 length)
    {
        {
            const juce::SpinLock::ScopedLockType lock (replayLock);
            std::swap (readers, newReaders);
            std::swap (replayTracks, newMidiTracks);
            replayLength = length;
            expectedPosition = -1;   // les curseurs MIDI seront recalés

            for (int k = 0; k < maxInputs; ++k)
                appliedGain[k] = k < numInputs ? juce::Decibels::decibelsToGain (volumes[(size_t) k]->get(), -60.0f) : 1.0f;

            if (replayPosition.load() >= length)
                replayPosition = 0;   // à la fin : on repart du début

            replaying = true;
        }
        // newReaders, newMidiTracks (les anciens) sont détruits ici, sur le thread de l'interface.
    }

    void RecorderModule::stopReplay()
    {
        std::vector<std::unique_ptr<juce::AudioFormatReader>> old;
        std::vector<MidiTrack> oldTracks;
        {
            const juce::SpinLock::ScopedLockType lock (replayLock);
            replaying = false;
            std::swap (readers, old);
            std::swap (replayTracks, oldTracks);
        }
    }

    juce::MidiBuffer& RecorderModule::replayOutput (int track, juce::MidiBuffer& mainOut)
    {
        // Plus de pistes que de sorties (dossier chargé) : les dernières sur la dernière sortie
        auto output = juce::jlimit (0, juce::jmax (0, numMidi - 1), track);
        return output == 0 ? mainOut : replayOut[(size_t) output];
    }

    void RecorderModule::releaseReplayNotes (juce::MidiBuffer& mainOut)
    {
        for (int k = 0; k < maxMidiInputs; ++k)
            for (int note = 0; note < 128; ++note)
            {
                auto& bits = heldNotes[(size_t) k][(size_t) note];
                if (bits == 0)
                    continue;

                for (int channel = 1; channel <= 16; ++channel)
                    if ((bits & (1u << (unsigned) (channel - 1))) != 0)
                        replayOutput (k, mainOut).addEvent (juce::MidiMessage::noteOff (channel, note), 0);

                bits = 0;
            }
    }

    void RecorderModule::replayMidi (juce::int64 position, int count, juce::MidiBuffer& mainOut)
    {
        // Saut (clic dans la timeline, reprise) : notes relâchées, curseurs recalés
        if (position != expectedPosition)
        {
            releaseReplayNotes (mainOut);

            for (size_t k = 0; k < replayTracks.size() && k < (size_t) maxMidiInputs; ++k)
            {
                auto& track = replayTracks[k];
                auto first = std::lower_bound (track.begin(), track.end(), position,
                                               [] (const recording::MidiEventAt& e, juce::int64 p) { return e.frame < p; });
                replayCursor[k] = (size_t) (first - track.begin());
            }
        }

        expectedPosition = position + count;

        for (size_t k = 0; k < replayTracks.size() && k < (size_t) maxMidiInputs; ++k)
        {
            auto& track = replayTracks[k];
            auto& cursor = replayCursor[k];
            auto& out = replayOutput ((int) k, mainOut);

            for (; cursor < track.size() && track[cursor].frame < position + count; ++cursor)
            {
                auto& e = track[cursor];
                auto message = juce::MidiMessage (e.bytes, e.size);
                out.addEvent (message, (int) juce::jlimit ((juce::int64) 0, (juce::int64) count - 1, e.frame - position));

                // Notes tenues : relâchées à l'arrêt ou au saut suivant
                if (message.isNoteOnOrOff() && message.getChannel() >= 1)
                {
                    auto& bits = heldNotes[k][(size_t) message.getNoteNumber()];
                    auto bit = (juce::uint16) (1u << (unsigned) (message.getChannel() - 1));
                    bits = message.isNoteOn() ? (juce::uint16) (bits | bit) : (juce::uint16) (bits & ~bit);
                }
            }
        }
    }

    void RecorderModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        applySnapshot();   // snapshots et automation (« Enregistrer », volumes)

        auto n = buffer.getNumSamples();
        if (pair.getNumSamples() < n)
            pair.setSize (2, n, false, false, true);

        // --- Enregistrement : les entrées, avant que le tampon serve à la sortie -------
        {
            const juce::SpinLock::ScopedTryLockType lock (takeLock);

            if (lock.isLocked())
            {
                for (int i = 0; i < numInputs; ++i)
                {
                    auto* take = takes[(size_t) i];
                    if (take == nullptr)
                        continue;

                    auto first = i * (stereo ? 2 : 1);
                    if (first >= buffer.getNumChannels())
                        break;

                    auto second = stereo && first + 1 < buffer.getNumChannels() ? first + 1 : first;
                    pair.copyFrom (0, 0, buffer, first, 0, n);
                    pair.copyFrom (1, 0, buffer, second, 0, n);
                    take->write (pair, 0, n);
                }

                if (midiRecording)
                {
                    recordMidiInput (0, midi);
                    for (int k = 1; k < numMidi; ++k)
                        recordMidiInput (k, extraIn[(size_t) k]);

                    midiClock = midiClock.load() + n;
                }
            }
        }

        buffer.clear();
        midi.clear();

        for (auto& b : extraIn)
            b.clear();

        for (auto& b : replayOut)
            b.clear();

        // --- Relecture, sur la sortie mono (audio) et les sorties MIDI -----------------
        if (! replaying.load())
        {
            if (midiWasReplaying)
            {
                releaseReplayNotes (midi);   // arrêt : plus de note bloquée
                midiWasReplaying = false;
                expectedPosition = -1;
            }
            return;
        }

        // Le projet démarre : la relecture s'arrête (les deux ne jouent jamais ensemble).
        if (graph.getBlockContext().numSegments > 0)
        {
            replaying = false;
            return;
        }

        const juce::SpinLock::ScopedTryLockType lock (replayLock);
        if (! lock.isLocked())
            return;

        auto position = replayPosition.load();
        auto count = (int) juce::jmin ((juce::int64) n, juce::jmax ((juce::int64) 0, replayLength - position));

        if (count > 0)
        {
            replayMidi (position, count, midi);
            midiWasReplaying = true;
        }

        for (size_t k = 0; buffer.getNumChannels() > 0 && k < readers.size() && k < (size_t) maxInputs; ++k)
        {
            // Un dossier chargé peut avoir plus de pistes que le module n'a d'entrées : 0 dB
            auto gain = k < (size_t) numInputs ? juce::Decibels::decibelsToGain (volumes[k]->get(), -60.0f) : 1.0f;
            auto* reader = readers[k].get();

            if (reader == nullptr || count <= 0 || position >= reader->lengthInSamples)
            {
                appliedGain[k] = gain;
                continue;
            }

            pair.clear (0, n);
            pair.clear (1, n);
            reader->read (&pair, 0, count, position, true, true);

            // Stéréo ramené au mono : moyenne des deux canaux (un fichier mono les remplit tous les deux)
            auto stereoFile = reader->numChannels > 1;
            buffer.addFromWithRamp (0, 0, pair.getReadPointer (0), count, appliedGain[k] * (stereoFile ? 0.5f : 1.0f), gain * (stereoFile ? 0.5f : 1.0f));
            if (stereoFile)
                buffer.addFromWithRamp (0, 0, pair.getReadPointer (1), count, appliedGain[k] * 0.5f, gain * 0.5f);

            appliedGain[k] = gain;
        }

        replayPosition = position + count;

        if (position + count >= replayLength)
            replaying = false;   // fin de la session (les notes tenues sont relâchées au bloc suivant)
    }

    //==========================================================================
    // Macro
    //==========================================================================
    MacroModule::MacroModule (ShowGraph& g, const juce::String& id)
        : ModuleNode (g, id, "Macro", 0, 0, true, true), nodeId (id)
    {
        triggerParam = makeBool ("trigger", utf8 ("Déclencher"), false);
        addParameter (triggerParam);
    }

    void MacroModule::setMidiTrigger (MidiTrigger type, int number, int channel)
    {
        triggerType = (int) type;
        triggerNumber = juce::jlimit (0, 127, number);
        triggerChannel = juce::jlimit (0, 16, channel);
    }

    void MacroModule::sendMidi (const juce::MidiMessage& message)
    {
        if (message.getRawDataSize() > 3)
            return;

        fifo.write (1).forEach ([this, &message] (int index)
        {
            outgoing[index].size = message.getRawDataSize();
            std::memcpy (outgoing[index].bytes, message.getRawData(), (size_t) outgoing[index].size);
        });
    }

    void MacroModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        buffer.clear();
        applySnapshot();   // snapshots et automation

        // Paramètre « Déclencher » : chaque passage à « on » déclenche (MIDI learn, automation…)
        auto value = triggerParam->get();
        if (value && ! lastTriggerValue)
            ++triggers;
        lastTriggerValue = value;

        // Entrée MIDI
        auto type = (MidiTrigger) triggerType.load();
        auto number = triggerNumber.load();
        auto channel = triggerChannel.load();

        if (type != MidiTrigger::none)
        {
            for (const auto metadata : midi)
            {
                auto m = metadata.getMessage();
                if (channel != 0 && m.getChannel() != channel)
                    continue;

                if (type == MidiTrigger::note && m.isNoteOn() && m.getNoteNumber() == number)
                    ++triggers;
                else if (type == MidiTrigger::pc && m.isProgramChange() && m.getProgramChangeNumber() == number)
                    ++triggers;
                else if (type == MidiTrigger::cc && m.isController() && m.getControllerNumber() == number)
                {
                    auto v = (juce::uint8) m.getControllerValue();
                    if (v >= 64 && lastCC < 64)
                        ++triggers;   // appui (pédale, bouton) : pas à chaque valeur
                    lastCC = v;
                }
            }
        }

        // Sortie : les messages des actions
        midi.clear();
        fifo.read (fifo.getNumReady()).forEach ([this, &midi] (int index)
        {
            midi.addEvent (outgoing[index].bytes, outgoing[index].size, 0);
        });
    }
}
