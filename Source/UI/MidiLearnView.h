#pragma once

#include "../Engine/ShowEngine.h"
#include "Strings.h"
#include "Theme.h"

/**
    Boîte de dialogue de MIDI learn pour un paramètre.

    Par défaut, elle écoute : le premier contrôleur bougé remplit le port, le
    canal et le numéro de CC. Tout reste modifiable à la main ensuite :
      - port : un port précis ou tous ;
      - canal : 1 à 16, ou tous ;
      - numéro de CC ;
      - mode : absolu (le paramètre suit le contrôleur) ou bascule (chaque appui
        inverse la valeur ; pratique pour un bypass ou un mute sur une pédale) ;
      - plage : le contrôleur ne parcourt que cette portion du paramètre.
*/
class MidiLearnView : public juce::Component,
                      private juce::Timer
{
public:
    /** Ouvre la boîte dans une bulle pointant sur screenArea. */
    static void launch (ShowEngine& engine, const juce::String& nodeId, const juce::String& paramId,
                        juce::Rectangle<int> screenArea)
    {
        juce::CallOutBox::launchAsynchronously (std::make_unique<MidiLearnView> (engine, nodeId, paramId),
                                                screenArea, nullptr);
    }

    MidiLearnView (ShowEngine& e, juce::String node, juce::String param)
        : engine (e), nodeId (std::move (node)), paramId (std::move (param))
    {
        auto* parameter = engine.findParameter (nodeId, paramId);

        title.setText (ui::text ("MIDI learn : ") + (parameter != nullptr ? engine.getParameterDisplayName (nodeId, *parameter) : paramId),
                       juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (16.0f).withStyle ("Bold")));

        listenToggle.setButtonText (ui::text ("Écouter le prochain contrôleur"));
        listenToggle.setToggleState (true, juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, ui::theme::palette().warn);

        // Ports MIDI
        portBox.addItem (ui::text ("Tous les ports"), 1);
        for (auto& device : juce::MidiInput::getAvailableDevices())
            portBox.addItem (device.name, portBox.getNumItems() + 1);

        channelBox.addItem (ui::text ("Tous"), 1);
        for (int c = 1; c <= 16; ++c)
            channelBox.addItem (juce::String (c), c + 1);

        ccSlider.setSliderStyle (juce::Slider::IncDecButtons);
        ccSlider.setRange (0, 127, 1);

        modeBox.addItem (ui::text ("Absolu : suit le contrôleur"), 1);
        modeBox.addItem (ui::text ("Bascule : chaque appui inverse"), 2);

        for (auto* s : { &minSlider, &maxSlider })
        {
            s->setSliderStyle (juce::Slider::LinearBar);
            s->setRange (0.0, 100.0, 1.0);
            s->setTextValueSuffix (" %");
        }

        assignButton.setButtonText (ui::text ("Assigner"));
        assignButton.onClick = [this] { assign(); };

        removeButton.setButtonText (ui::text ("Supprimer l'assignation"));
        removeButton.onClick = [this]
        {
            engine.getShow().getUndoManager().beginNewTransaction();
            engine.getShow().removeMidiMapping (nodeId, paramId);
            dismiss();
        };

        portCaption.setText ("Port", juce::dontSendNotification);
        channelCaption.setText (ui::text ("Canal"), juce::dontSendNotification);
        ccCaption.setText ("CC", juce::dontSendNotification);
        modeCaption.setText ("Mode", juce::dontSendNotification);
        rangeCaption.setText (ui::text ("Plage (min / max)"), juce::dontSendNotification);

        for (auto* c : std::initializer_list<juce::Component*> {
                 &title, &listenToggle, &status, &portCaption, &portBox, &channelCaption, &channelBox,
                 &ccCaption, &ccSlider, &modeCaption, &modeBox, &rangeCaption, &minSlider, &maxSlider,
                 &assignButton, &removeButton })
            addAndMakeVisible (c);

        // Valeurs de départ : l'assignation existante, sinon des valeurs par défaut.
        auto existing = engine.getShow().findMidiMapping (nodeId, paramId);
        removeButton.setEnabled (existing.isValid());

        if (existing.isValid())
        {
            selectPort (existing.getDevice());
            channelBox.setSelectedId (existing.getChannel() + 1, juce::dontSendNotification);
            ccSlider.setValue (existing.getCC(), juce::dontSendNotification);
            modeBox.setSelectedId (existing.isToggle() ? 2 : 1, juce::dontSendNotification);
            minSlider.setValue (existing.getMin() * 100.0, juce::dontSendNotification);
            maxSlider.setValue (existing.getMax() * 100.0, juce::dontSendNotification);
            status.setText (ui::text ("Actuellement : ") + existing.describe(), juce::dontSendNotification);
        }
        else
        {
            portBox.setSelectedId (1, juce::dontSendNotification);
            channelBox.setSelectedId (1, juce::dontSendNotification);
            ccSlider.setValue (1, juce::dontSendNotification);
            auto looksLikeSwitch = parameter != nullptr && parameter->isBoolean();
            modeBox.setSelectedId (looksLikeSwitch ? 2 : 1, juce::dontSendNotification);
            minSlider.setValue (0.0, juce::dontSendNotification);
            maxSlider.setValue (100.0, juce::dontSendNotification);
            status.setText (ui::text ("En attente : bougez un contrôleur…"), juce::dontSendNotification);
        }

        lastCounter = engine.getMidiControl().getCounter();
        startTimerHz (20);
        setSize (420, 330);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        title.setBounds (r.removeFromTop (24));
        r.removeFromTop (6);
        listenToggle.setBounds (r.removeFromTop (24));
        status.setBounds (r.removeFromTop (22));
        r.removeFromTop (6);

        auto row = [&r] (juce::Label& caption, juce::Component& control)
        {
            auto line = r.removeFromTop (26);
            r.removeFromTop (6);
            caption.setBounds (line.removeFromLeft (130));
            control.setBounds (line);
        };

        row (portCaption, portBox);
        row (channelCaption, channelBox);
        row (ccCaption, ccSlider);
        row (modeCaption, modeBox);

        auto rangeLine = r.removeFromTop (26);
        rangeCaption.setBounds (rangeLine.removeFromLeft (130));
        minSlider.setBounds (rangeLine.removeFromLeft (rangeLine.getWidth() / 2 - 4));
        rangeLine.removeFromLeft (8);
        maxSlider.setBounds (rangeLine);

        auto buttons = r.removeFromBottom (28);
        assignButton.setBounds (buttons.removeFromRight (110));
        removeButton.setBounds (buttons.removeFromLeft (190));
    }

private:
    void timerCallback() override
    {
        auto counter = engine.getMidiControl().getCounter();

        if (counter == lastCounter || ! listenToggle.getToggleState())
        {
            lastCounter = counter;
            return;
        }

        lastCounter = counter;
        auto cc = engine.getMidiControl().getLastCC();

        selectPort (cc.device);
        channelBox.setSelectedId (cc.channel + 1, juce::dontSendNotification);
        ccSlider.setValue (cc.cc, juce::dontSendNotification);
        status.setText (ui::text ("Reçu : CC ") + juce::String (cc.cc) + ui::text (" · canal ") + juce::String (cc.channel)
                          + ui::text (" · ") + cc.device + ui::text ("   → « Assigner » pour valider"),
                        juce::dontSendNotification);

        // On arrête d'écouter : un second contrôleur bougé par mégarde n'écrase pas le premier.
        listenToggle.setToggleState (false, juce::dontSendNotification);
    }

    void selectPort (const juce::String& device)
    {
        if (device.isEmpty())
        {
            portBox.setSelectedId (1, juce::dontSendNotification);
            return;
        }

        for (int i = 0; i < portBox.getNumItems(); ++i)
        {
            if (portBox.getItemText (i) == device)
            {
                portBox.setSelectedItemIndex (i, juce::dontSendNotification);
                return;
            }
        }

        // Port absent en ce moment (débranché) : on le garde dans la liste.
        portBox.addItem (device, portBox.getNumItems() + 1);
        portBox.setSelectedItemIndex (portBox.getNumItems() - 1, juce::dontSendNotification);
    }

    void assign()
    {
        auto device = portBox.getSelectedId() <= 1 ? juce::String() : portBox.getText();
        auto channel = juce::jmax (0, channelBox.getSelectedId() - 1);
        auto min = (float) (minSlider.getValue() / 100.0);
        auto max = (float) (maxSlider.getValue() / 100.0);

        auto& show = engine.getShow();
        show.getUndoManager().beginNewTransaction();
        show.setMidiMapping (nodeId, paramId, device, channel, (int) ccSlider.getValue(), min, max,
                             modeBox.getSelectedId() == 2);
        dismiss();
    }

    void dismiss()
    {
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    }

    ShowEngine& engine;
    const juce::String nodeId, paramId;
    int lastCounter = 0;

    juce::Label title, status, portCaption, channelCaption, ccCaption, modeCaption, rangeCaption;
    juce::ToggleButton listenToggle;
    juce::ComboBox portBox, channelBox, modeBox;
    juce::Slider ccSlider, minSlider, maxSlider;
    juce::TextButton assignButton, removeButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiLearnView)
};
