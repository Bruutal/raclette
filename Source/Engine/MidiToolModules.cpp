#include "MidiToolModules.h"
#include "../App/Translation.h"
#include "../UI/Theme.h"

namespace rc::modules
{
    namespace
    {
        juce::String utf8 (const char* text)   { return rc::tr (text); }   // texte visible, traduit

        juce::AudioParameterInt* makeInt (const juce::String& id, const juce::String& name, int min, int max, int initial)
        {
            return new juce::AudioParameterInt (juce::ParameterID { id, 1 }, name, min, max, initial);
        }

        juce::AudioParameterFloat* makeFloat (const juce::String& id, const juce::String& name, float min, float max,
                                              float initial, const juce::String& unit, float skewCentre = 0.0f)
        {
            juce::NormalisableRange<float> range (min, max, 0.0f);
            if (skewCentre > min && skewCentre < max)
                range.setSkewForCentre (skewCentre);

            return new juce::AudioParameterFloat (juce::ParameterID { id, 1 }, name, range, initial,
                                                  juce::AudioParameterFloatAttributes().withLabel (unit));
        }

        //======================================================================
        /** Éditeur simple : une ligne par paramètre (curseur, ou case pour un booléen), et un
            visuel facultatif au-dessus. */
        class ParamsEditor : public juce::AudioProcessorEditor,
                             private juce::Timer
        {
        public:
            ParamsEditor (juce::AudioProcessor& p, std::unique_ptr<juce::Component> visualToShow, int visualHeight)
                : AudioProcessorEditor (p), visual (std::move (visualToShow)), visualSize (visualHeight)
            {
                if (visual != nullptr)
                    addAndMakeVisible (*visual);

                for (auto* parameter : p.getParameters())
                {
                    auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter);
                    if (ranged == nullptr)
                        continue;

                    auto* label = labels.add (new juce::Label ({}, ranged->getName (64)));
                    addAndMakeVisible (label);

                    if (dynamic_cast<juce::AudioParameterBool*> (ranged) != nullptr)
                    {
                        auto* toggle = toggles.add (new juce::ToggleButton());
                        buttonAttachments.add (new juce::ButtonParameterAttachment (*ranged, *toggle));
                        addAndMakeVisible (toggle);
                        controls.add (toggle);
                    }
                    else
                    {
                        auto* slider = sliders.add (new juce::Slider (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight));
                        slider->setTextBoxStyle (juce::Slider::TextBoxRight, false, 80, 20);
                        sliderAttachments.add (new juce::SliderParameterAttachment (*ranged, *slider));
                        addAndMakeVisible (slider);
                        controls.add (slider);
                    }
                }

                setSize (520, 20 + (visual != nullptr ? visualSize + 10 : 0) + controls.size() * 32);
                startTimerHz (30);
            }

            ~ParamsEditor() override
            {
                sliderAttachments.clear();
                buttonAttachments.clear();
            }

            void paint (juce::Graphics& g) override   { ui::theme::paintPanel (g, getLocalBounds()); }

            void resized() override
            {
                auto r = getLocalBounds().reduced (10);

                if (visual != nullptr)
                {
                    visual->setBounds (r.removeFromTop (visualSize));
                    r.removeFromTop (10);
                }

                for (int i = 0; i < controls.size(); ++i)
                {
                    auto row = r.removeFromTop (28);
                    r.removeFromTop (4);
                    labels[i]->setBounds (row.removeFromLeft (170));
                    controls[i]->setBounds (row);
                }
            }

        private:
            void timerCallback() override
            {
                if (visual != nullptr)
                    visual->repaint();
            }

            std::unique_ptr<juce::Component> visual;
            int visualSize = 0;
            juce::OwnedArray<juce::Label> labels;
            juce::OwnedArray<juce::Slider> sliders;
            juce::OwnedArray<juce::ToggleButton> toggles;
            juce::Array<juce::Component*> controls;
            juce::OwnedArray<juce::SliderParameterAttachment> sliderAttachments;
            juce::OwnedArray<juce::ButtonParameterAttachment> buttonAttachments;
        };
    }

    //==========================================================================
    // Volume vers CC
    //==========================================================================
    VolumeToCcModule::VolumeToCcModule (ShowGraph& g, const juce::String& nodeId)
        : ModuleNode (g, nodeId, "Volume to CC", 1, 0, false, true)
    {
        cc        = makeInt ("cc", utf8 ("CC (numéro)"), 0, 127, 11);
        channel   = makeInt ("channel", rc::tr ("Canal"), 1, 16, 1);
        outMin    = makeInt ("outMin", rc::tr ("Sortie min"), 0, 127, 0);
        outMax    = makeInt ("outMax", rc::tr ("Sortie max"), 0, 127, 127);
        rate      = makeFloat ("rate", utf8 ("Envois / s (max)"), 1.0f, 100.0f, 10.0f, "Hz", 15.0f);
        smoothing = makeFloat ("smoothing", rc::tr ("Lissage"), 0.0f, 2000.0f, 100.0f, "ms", 200.0f);
        threshold = makeFloat ("threshold", rc::tr ("Seuil de variation"), 0.0f, 25.0f, 2.0f, "%");
        inputGain = makeFloat ("gain", utf8 ("Gain d'entrée"), -24.0f, 24.0f, 0.0f, "dB");
        floorDb   = makeFloat ("floor", rc::tr ("Plancher"), -72.0f, -6.0f, -48.0f, "dB");

        for (auto* p : std::initializer_list<juce::AudioProcessorParameter*> { cc, channel, outMin, outMax, rate,
                                                                                smoothing, threshold, inputGain, floorDb })
            addParameter (p);
    }

    void VolumeToCcModule::prepareToPlay (double newSampleRate, int)
    {
        sampleRate = newSampleRate;
    }

    void VolumeToCcModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        applySnapshot();
        midi.clear();

        auto n = buffer.getNumSamples();
        auto blockSeconds = n / sampleRate;

        // Crête du bloc, lissée (montée et descente au même rythme)
        auto peak = buffer.getNumChannels() > 0 ? buffer.getMagnitude (0, 0, n) : 0.0f;
        auto tau = smoothing->get() / 1000.0;
        auto alpha = tau > 0.0 ? (float) std::exp (-blockSeconds / tau) : 0.0f;
        envelope = alpha * envelope + (1.0f - alpha) * peak;

        // En dB, ramené à 0..1 entre le plancher et 0 dB
        auto db = juce::Decibels::gainToDecibels (envelope, -100.0f) + inputGain->get();
        auto floorValue = floorDb->get();
        auto value = juce::jlimit (0.0f, 1.0f, (db - floorValue) / -floorValue);
        level = value;

        buffer.clear();

        // Cadence : pas plus de « Envois / s » messages par seconde
        sinceLastSend += blockSeconds;
        if (sinceLastSend < 1.0 / juce::jmax (0.1f, rate->get()))
            return;

        // Seuil : une variation trop petite ne change pas la sortie
        if (lastSentLevel >= 0.0f && std::abs (value - lastSentLevel) * 100.0f < threshold->get())
            return;

        auto ccValue = juce::jlimit (0, 127, juce::roundToInt ((float) outMin->get() + (float) (outMax->get() - outMin->get()) * value));

        if (ccValue != lastValue.load())
        {
            midi.addEvent (juce::MidiMessage::controllerEvent (channel->get(), cc->get(), ccValue), 0);
            lastValue = ccValue;
            sinceLastSend = 0.0;
        }

        lastSentLevel = value;
    }

    namespace
    {
        /** Niveau d'entrée, seuil autour du dernier envoi, valeur du CC. */
        class LevelMeter : public juce::Component
        {
        public:
            explicit LevelMeter (VolumeToCcModule& m) : module (m) {}

            void paint (juce::Graphics& g) override
            {
                auto r = getLocalBounds().toFloat();
                auto bar = r.removeFromTop (22.0f);

                g.setColour (juce::Colours::black.withAlpha (0.4f));
                g.fillRoundedRectangle (bar, 4.0f);

                auto value = module.level.load();
                g.setColour (ui::theme::palette().play);
                g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * value), 4.0f);

                g.setColour (juce::Colours::white);
                g.setFont (juce::Font (juce::FontOptions (13.0f)));
                g.drawText (utf8 ("Niveau ") + juce::String (juce::roundToInt (value * 100.0f)) + " %   ->   CC "
                              + juce::String (module.cc->get()) + " = "
                              + (module.lastValue.load() >= 0 ? juce::String (module.lastValue.load()) : juce::String ("-")),
                            r, juce::Justification::centredLeft);
            }

        private:
            VolumeToCcModule& module;
        };
    }

    juce::AudioProcessorEditor* VolumeToCcModule::createEditor()
    {
        return new ParamsEditor (*this, std::make_unique<LevelMeter> (*this), 50);
    }

    //==========================================================================
    // Vélocité vers CC
    //==========================================================================
    VelocityToCcModule::VelocityToCcModule (ShowGraph& g, const juce::String& nodeId)
        : ModuleNode (g, nodeId, "Velocity to CC", 0, 0, true, true)
    {
        cc = makeInt ("cc", utf8 ("CC (numéro)"), 0, 127, 1);
        channel = makeInt ("channel", rc::tr ("Canal (0 = celui de la note)"), 0, 16, 0);
        addParameter (cc);
        addParameter (channel);
    }

    void VelocityToCcModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        buffer.clear();
        applySnapshot();
        output.clear();

        for (const auto metadata : midi)
        {
            auto message = metadata.getMessage();

            if (message.isNoteOn())
            {
                auto ch = channel->get() > 0 ? channel->get() : message.getChannel();
                output.addEvent (juce::MidiMessage::controllerEvent (ch, cc->get(), message.getVelocity()), metadata.samplePosition);
            }
            else if (! message.isNoteOff())
            {
                output.addEvent (message, metadata.samplePosition);   // le reste passe
            }
        }

        midi.swapWith (output);
    }

    //==========================================================================
    // MIDI comp
    //==========================================================================
    MidiCompModule::MidiCompModule (ShowGraph& g, const juce::String& nodeId)
        : ModuleNode (g, nodeId, "Comp", 0, 0, true, true)
    {
        curve = makeFloat ("curve", rc::tr ("Courbe"), -100.0f, 100.0f, 0.0f, {});
        floorVelocity = makeInt ("floor", rc::tr ("Plancher"), 1, 127, 1);
        ceilingVelocity = makeInt ("ceiling", rc::tr ("Plafond"), 1, 127, 127);
        addParameter (curve);
        addParameter (floorVelocity);
        addParameter (ceilingVelocity);
    }

    int MidiCompModule::map (int velocity) const
    {
        auto x = juce::jlimit (0.0f, 1.0f, (float) velocity / 127.0f);
        auto shaped = std::pow (x, std::pow (4.0f, -curve->get() / 100.0f));
        auto low = (float) floorVelocity->get(), high = (float) ceilingVelocity->get();
        return juce::jlimit (1, 127, juce::roundToInt (low + (high - low) * shaped));
    }

    void MidiCompModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        buffer.clear();
        applySnapshot();
        output.clear();

        for (const auto metadata : midi)
        {
            auto message = metadata.getMessage();

            if (message.isNoteOn())
            {
                auto in = (int) message.getVelocity();
                auto out = map (in);
                message.setVelocity ((float) out / 127.0f);
                lastIn = in;
                lastOut = out;
            }

            output.addEvent (message, metadata.samplePosition);
        }

        midi.swapWith (output);
    }

    namespace
    {
        /** La courbe : vélocité d'entrée (X) -> de sortie (Y), et la dernière note jouée. */
        class CurveView : public juce::Component
        {
        public:
            explicit CurveView (MidiCompModule& m) : module (m) {}

            void paint (juce::Graphics& g) override
            {
                auto r = getLocalBounds().toFloat().reduced (4.0f);
                auto plot = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()), juce::jmin (r.getWidth(), r.getHeight()));

                g.setColour (juce::Colours::black.withAlpha (0.4f));
                g.fillRoundedRectangle (plot, 4.0f);

                auto toPoint = [&plot] (int in, int out)
                {
                    return juce::Point<float> (plot.getX() + plot.getWidth() * (float) in / 127.0f,
                                               plot.getBottom() - plot.getHeight() * (float) out / 127.0f);
                };

                // Diagonale : sans effet
                g.setColour (juce::Colours::white.withAlpha (0.15f));
                g.drawLine ({ toPoint (0, 0), toPoint (127, 127) }, 1.0f);

                juce::Path path;
                for (int v = 1; v <= 127; ++v)
                {
                    auto p = toPoint (v, module.map (v));
                    if (v == 1) path.startNewSubPath (p);
                    else        path.lineTo (p);
                }

                g.setColour (ui::theme::palette().warn);
                g.strokePath (path, juce::PathStrokeType (2.0f));

                if (module.lastIn.load() > 0)
                {
                    g.setColour (juce::Colours::white);
                    g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (toPoint (module.lastIn.load(), module.lastOut.load())));
                }

                g.setColour (juce::Colours::white.withAlpha (0.6f));
                g.setFont (juce::Font (juce::FontOptions (11.0f)));
                g.drawText (utf8 ("entrée →"), plot.reduced (6.0f), juce::Justification::bottomRight);
                g.drawText (utf8 ("↑ sortie"), plot.reduced (6.0f), juce::Justification::topLeft);
            }

        private:
            MidiCompModule& module;
        };
    }

    juce::AudioProcessorEditor* MidiCompModule::createEditor()
    {
        return new ParamsEditor (*this, std::make_unique<CurveView> (*this), 240);
    }
}
