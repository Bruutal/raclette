#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "../Engine/ShowEngine.h"
#include "../Engine/Modules.h"
#include "MidiLearnView.h"
#include "Strings.h"
#include "Theme.h"

/**
    Onglet Console : une tranche par entrée et par sortie activée de l'interface audio.

      Entrées : gain (-60 à +12 dB), mute, solo (les autres entrées sont coupées).
      Sorties : volume, mute.
      Vumètres crête après le fader.

    Les noms sont ceux des broches du rack (renommables dans le rack). Les réglages
    sont des paramètres de la node « Console » : clic droit sur une tranche pour le
    MIDI learn, l'inclusion dans les snapshots, ou revenir à 0 dB ; ils sont aussi
    automatisables dans la timeline (« + Automation » > Console).
    Seuls les 32 premiers canaux physiques de chaque sens ont une tranche.
*/
class ConsoleView : public juce::Component,
                    private juce::Timer
{
public:
    explicit ConsoleView (ShowEngine& e) : engine (e)
    {
        title.setText ("Console", juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (18.0f).withStyle ("Bold")));

        hint.setText (ui::text ("Clic droit sur une tranche : MIDI learn, snapshots, 0 dB   ·   double-clic sur un fader : 0 dB   ·   "
                                "noms : renommez les broches dans le rack"),
                      juce::dontSendNotification);
        hint.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.6f));

        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (false, true);

        addAndMakeVisible (title);
        addAndMakeVisible (hint);
        addAndMakeVisible (viewport);

        // La node Console va être retirée (nouveau projet…) : on lâche ses paramètres avant.
        engine.addNodeRemovedCallback (this, [this] (const juce::String& nodeId)
        {
            if (nodeId == rc::rack::console)
            {
                content.strips.clear();
                signature = {};
            }
        });

        startTimerHz (30);
    }

    ~ConsoleView() override
    {
        engine.removeNodeRemovedCallback (this);
        content.strips.clear();
        viewport.setViewedComponent (nullptr, false);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (findColour (juce::ResizableWindow::backgroundColourId).darker (0.3f));
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto top = r.removeFromTop (40).reduced (10, 6);
        title.setBounds (top.removeFromLeft (120));
        hint.setBounds (top);
        viewport.setBounds (r.reduced (6, 0).withTrimmedBottom (4));
        layoutStrips();
    }

private:
    //==========================================================================
    class Strip : public juce::Component
    {
    public:
        Strip (ConsoleView& o, rc::modules::ConsoleModule& console, bool input, int physicalChannel, const juce::String& stripName)
            : owner (o), isInput (input), physical (physicalChannel)
        {
            name.setText (stripName, juce::dontSendNotification);
            name.setJustificationType (juce::Justification::centred);
            name.setFont (juce::Font (juce::FontOptions (12.0f).withStyle ("Bold")));
            name.setMinimumHorizontalScale (0.6f);
            name.setInterceptsMouseClicks (false, false);
            name.setTooltip (stripName);

            fader.setSliderStyle (juce::Slider::LinearVertical);
            fader.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 20);
            fader.setTextValueSuffix (" dB");
            fader.setNumDecimalPlacesToDisplay (1);

            auto* level = isInput ? console.getInputGain (physical) : console.getOutputVolume (physical);
            faderAttachment = std::make_unique<juce::SliderParameterAttachment> (*level, fader);
            fader.setDoubleClickReturnValue (true, 0.0);

            muteButton.setClickingTogglesState (true);
            muteButton.setColour (juce::TextButton::buttonOnColourId, ui::theme::palette().mute);
            muteAttachment = std::make_unique<juce::ButtonParameterAttachment> (
                *(isInput ? console.getInputMute (physical) : console.getOutputMute (physical)), muteButton);

            if (isInput)
            {
                soloButton.setClickingTogglesState (true);
                soloButton.setColour (juce::TextButton::buttonOnColourId, ui::theme::palette().solo);
                soloAttachment = std::make_unique<juce::ButtonParameterAttachment> (*console.getInputSolo (physical), soloButton);
                addAndMakeVisible (soloButton);
            }

            for (auto* c : std::initializer_list<juce::Component*> { &name, &fader, &muteButton, &soloButton })
                c->setWantsKeyboardFocus (false);

            addAndMakeVisible (name);
            addAndMakeVisible (fader);
            addAndMakeVisible (muteButton);
        }

        ~Strip() override
        {
            // Les attachements d'abord (ils se désinscrivent des paramètres).
            faderAttachment = nullptr;
            muteAttachment = nullptr;
            soloAttachment = nullptr;
        }

        /** Niveau crête du bloc ; l'affichage redescend doucement. */
        void setPeak (float peak)
        {
            auto shown = juce::jmax (peak, displayed * 0.86f);
            if (std::abs (shown - displayed) > 1.0e-4f)
            {
                displayed = shown;
                repaint (meterArea());
            }
        }

        void paint (juce::Graphics& g) override
        {
            auto bg = findColour (juce::ResizableWindow::backgroundColourId);
            g.setColour (bg.darker (isInput ? 0.05f : 0.15f));
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), 4.0f);

            // Vumètre : -60 à +6 dB
            auto bar = meterArea().toFloat();
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.fillRect (bar);

            auto db = juce::Decibels::gainToDecibels (displayed, -60.0f);
            auto fraction = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f);
            auto lit = bar.withTop (bar.getBottom() - bar.getHeight() * fraction);

            auto colour = db > -0.5f ? ui::theme::palette().stop : db > -12.0f ? ui::theme::palette().warn : ui::theme::palette().play;
            g.setColour (colour);
            g.fillRect (lit);

            // Repère 0 dB
            g.setColour (juce::Colours::white.withAlpha (0.4f));
            g.fillRect (bar.getX(), bar.getBottom() - bar.getHeight() * (60.0f / 66.0f), bar.getWidth(), 1.0f);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (6, 6);
            name.setBounds (r.removeFromTop (32));

            auto buttons = r.removeFromBottom (24);
            if (isInput)
            {
                muteButton.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2 - 2));
                buttons.removeFromLeft (4);
                soloButton.setBounds (buttons);
            }
            else
            {
                muteButton.setBounds (buttons);
            }

            r.removeFromBottom (6);
            meter = r.removeFromRight (8);
            r.removeFromRight (2);
            fader.setBounds (r);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu())
                owner.showStripMenu (*this);
        }

        juce::StringArray paramIds() const
        {
            using CM = rc::modules::ConsoleModule;

            if (isInput)
                return { CM::inputId (physical, "gain"), CM::inputId (physical, "mute"), CM::inputId (physical, "solo") };

            return { CM::outputId (physical, "volume"), CM::outputId (physical, "mute") };
        }

        juce::String levelParamId() const   { return paramIds()[0]; }

        ConsoleView& owner;
        const bool isInput;
        const int physical;

    private:
        juce::Rectangle<int> meterArea() const   { return meter; }

        juce::Label name;
        juce::Slider fader;
        juce::TextButton muteButton { "M" }, soloButton { "S" };
        std::unique_ptr<juce::SliderParameterAttachment> faderAttachment;
        std::unique_ptr<juce::ButtonParameterAttachment> muteAttachment, soloAttachment;
        juce::Rectangle<int> meter;
        float displayed = 0.0f;
    };

    //==========================================================================
    struct Content : public juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            auto text = findColour (juce::Label::textColourId);
            g.setFont (juce::Font (juce::FontOptions (13.0f).withStyle ("Bold")));

            for (auto& [label, area] : sections)
            {
                g.setColour (text.withAlpha (0.75f));
                g.drawText (label, area.withHeight (20), juce::Justification::centredLeft);
                g.setColour (text.withAlpha (0.15f));
                g.fillRect (area.getX(), area.getY() + 20, area.getWidth(), 1);
            }

            if (message.isNotEmpty())
            {
                g.setColour (text.withAlpha (0.6f));
                g.setFont (juce::Font (juce::FontOptions (14.0f)));
                g.drawText (message, getLocalBounds().reduced (20), juce::Justification::centred);
            }
        }

        juce::OwnedArray<Strip> strips;
        std::vector<std::pair<juce::String, juce::Rectangle<int>>> sections;
        juce::String message;
    };

    //==========================================================================
    static constexpr int stripWidth = 78, sectionGap = 24;

    rc::modules::ConsoleModule* getConsole()
    {
        return dynamic_cast<rc::modules::ConsoleModule*> (engine.getProcessor (rc::rack::console));
    }

    /** Canaux activés (indice physique) et noms des broches, d'un sens. */
    void collectChannels (bool inputs, std::vector<int>& physical, juce::StringArray& names)
    {
        physical.clear();
        names.clear();

        auto* device = engine.getAudioEngine().getDeviceManager().getCurrentAudioDevice();
        if (device == nullptr)
            return;

        auto active = inputs ? device->getActiveInputChannels() : device->getActiveOutputChannels();
        for (int i = 0; i <= active.getHighestBit(); ++i)
            if (active[i])
                physical.push_back (i);

        auto node = engine.getShow().getRackNodeById (inputs ? rc::rack::audioIn : rc::rack::audioOut);
        if (node.isValid())
        {
            auto pins = engine.getPinInfo (node);
            names = inputs ? pins.outputNames : pins.inputNames;
        }

        while (names.size() < (int) physical.size())
            names.add (juce::String (physical[(size_t) names.size()] + 1));
    }

    void rebuildIfNeeded()
    {
        auto* console = getConsole();

        std::vector<int> ins, outs;
        juce::StringArray inNames, outNames;
        collectChannels (true, ins, inNames);
        collectChannels (false, outs, outNames);

        auto newSignature = juce::String::toHexString ((juce::pointer_sized_int) console) + "|"
                              + inNames.joinIntoString (",") + "|" + outNames.joinIntoString (",");

        if (newSignature == signature)
            return;

        signature = newSignature;
        content.strips.clear();
        content.message = {};

        if (console == nullptr)
        {
            content.message = ui::text ("Console indisponible.");
        }
        else if (ins.empty() && outs.empty())
        {
            content.message = ui::text ("Aucun canal actif : choisissez une interface et ses canaux dans l'onglet Audio / MIDI.");
        }
        else
        {
            auto add = [this, console] (bool input, const std::vector<int>& channels, const juce::StringArray& names)
            {
                for (size_t i = 0; i < channels.size(); ++i)
                    if (channels[i] < rc::modules::ConsoleModule::numChannels)
                        content.addAndMakeVisible (content.strips.add (new Strip (*this, *console, input, channels[i], names[(int) i])));
            };

            add (true, ins, inNames);
            add (false, outs, outNames);
        }

        layoutStrips();
        content.repaint();
    }

    void layoutStrips()
    {
        auto height = juce::jmax (200, viewport.getHeight() - viewport.getScrollBarThickness());
        content.sections.clear();

        int x = 8;
        int inputCount = 0, outputCount = 0;
        for (auto* s : content.strips)
            (s->isInput ? inputCount : outputCount) += 1;

        auto place = [&] (bool inputs, const juce::String& label)
        {
            auto start = x;

            for (auto* s : content.strips)
                if (s->isInput == inputs)
                {
                    s->setBounds (x, 26, stripWidth, height - 30);
                    x += stripWidth + 2;
                }

            if (x > start)
            {
                content.sections.push_back ({ label, { start, 2, x - start, 24 } });
                x += sectionGap;
            }
        };

        place (true, ui::text ("Entrées (") + juce::String (inputCount) + ")");
        place (false, ui::text ("Sorties (") + juce::String (outputCount) + ")");

        content.setSize (juce::jmax (x, viewport.getWidth()), height);
    }

    void showStripMenu (Strip& strip)
    {
        auto node = engine.getShow().getRackNodeById (rc::rack::console);
        auto ids = strip.paramIds();
        auto physical = strip.physical;
        auto isInput = strip.isInput;

        bool included = true;
        for (auto& id : ids)
            included = included && node.isParameterInSnapshots (id);

        auto mouse = juce::Desktop::getMousePosition();
        juce::Rectangle<int> area (mouse.x - 4, mouse.y - 4, 8, 8);

        auto learn = [this, area] (const juce::String& paramId)
        {
            MidiLearnView::launch (engine, rc::rack::console, paramId, area);
        };

        using CM = rc::modules::ConsoleModule;
        juce::PopupMenu menu;

        if (isInput)
        {
            menu.addItem (ui::text ("MIDI learn : gain"), [learn, physical] { learn (CM::inputId (physical, "gain")); });
            menu.addItem (ui::text ("MIDI learn : mute"), [learn, physical] { learn (CM::inputId (physical, "mute")); });
            menu.addItem (ui::text ("MIDI learn : solo"), [learn, physical] { learn (CM::inputId (physical, "solo")); });
        }
        else
        {
            menu.addItem (ui::text ("MIDI learn : volume"), [learn, physical] { learn (CM::outputId (physical, "volume")); });
            menu.addItem (ui::text ("MIDI learn : mute"),   [learn, physical] { learn (CM::outputId (physical, "mute")); });
        }

        menu.addSeparator();
        menu.addItem (ui::text ("Rappeler par les snapshots"), true, included, [this, ids, included]
        {
            auto n = engine.getShow().getRackNodeById (rc::rack::console);
            if (n.isValid())
            {
                engine.getShow().getUndoManager().beginNewTransaction();
                n.setParametersInSnapshots (ids, ! included);
            }
        });

        menu.addItem (ui::text ("Revenir à 0 dB"), [this, levelId = strip.levelParamId()]
        {
            if (auto* p = engine.findParameter (rc::rack::console, levelId))
                p->setValueNotifyingHost (p->getDefaultValue());
        });

        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }

    void timerCallback() override
    {
        if (! isShowing())
            return;

        // Configuration de l'interface : vérifiée deux fois par seconde
        if (++ticks % 15 == 0 || signature.isEmpty())
            rebuildIfNeeded();

        auto& console = engine.getAudioEngine().getGraph().console;

        for (auto* s : content.strips)
        {
            auto& peak = s->isInput ? console.inputPeak[s->physical] : console.outputPeak[s->physical];
            s->setPeak (peak.exchange (0.0f));
        }
    }

    ShowEngine& engine;
    juce::Label title, hint;
    juce::Viewport viewport;
    Content content;
    juce::String signature;
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ConsoleView)
};
