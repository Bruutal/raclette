#pragma once

#include "../App/AppEngine.h"
#include "Strings.h"

/**
    Réglage rapide de la taille de buffer, avec la latence correspondante.

    En ASIO, c'est le pilote qui fournit la liste des tailles acceptées.
    Certains pilotes n'en annoncent qu'une seule et imposent de passer par
    leur panneau de configuration : dans ce cas, on l'explique et on propose
    d'ouvrir ce panneau directement depuis Raclette.
*/
class BufferSizePanel : public juce::Component,
                        private juce::ChangeListener
{
public:
    explicit BufferSizePanel (juce::AudioDeviceManager& dm) : deviceManager (dm)
    {
        title.setText (ui::text ("Taille du buffer"), juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (16.0f).withStyle ("Bold")));

        note.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.7f));
        note.setJustificationType (juce::Justification::topLeft);

        sizeBox.onChange = [this] { applyBufferSize (sizeBox.getSelectedId()); };

        controlPanelButton.setButtonText (ui::text ("Panneau du pilote"));
        controlPanelButton.onClick = [this] { openControlPanel(); };

        for (auto* c : std::initializer_list<juce::Component*> { &title, &sizeBox, &controlPanelButton, &note })
            addAndMakeVisible (c);

        deviceManager.addChangeListener (this);
        refresh();
    }

    ~BufferSizePanel() override
    {
        deviceManager.removeChangeListener (this);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        title.setBounds (r.removeFromTop (24));
        r.removeFromTop (4);

        auto row = r.removeFromTop (28);
        sizeBox.setBounds (row.removeFromLeft (260));
        row.removeFromLeft (8);
        controlPanelButton.setBounds (row.removeFromLeft (160));

        r.removeFromTop (4);
        note.setBounds (r);
    }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override   { refresh(); }

    void refresh()
    {
        sizeBox.clear (juce::dontSendNotification);
        auto* device = deviceManager.getCurrentAudioDevice();

        if (device == nullptr)
        {
            sizeBox.setEnabled (false);
            controlPanelButton.setEnabled (false);
            note.setText (ui::text ("Aucun périphérique audio actif."), juce::dontSendNotification);
            return;
        }

        auto rate    = device->getCurrentSampleRate();
        auto current = device->getCurrentBufferSizeSamples();
        auto sizes   = device->getAvailableBufferSizes();

        if (! sizes.contains (current))
            sizes.addUsingDefaultSort (current);

        for (auto size : sizes)
        {
            auto ms = rate > 0.0 ? size * 1000.0 / rate : 0.0;
            sizeBox.addItem (juce::String (size) + ui::text (" échantillons  (")
                               + juce::String (ms, 1) + " ms)", size);
        }

        sizeBox.setSelectedId (current, juce::dontSendNotification);
        sizeBox.setEnabled (sizes.size() > 1);
        controlPanelButton.setEnabled (device->hasControlPanel());

        juce::String text;

        if (sizes.size() <= 1)
            text = ui::text ("Ce pilote impose sa taille de buffer : elle se règle dans son panneau "
                             "de configuration (bouton ci-dessus), puis l'application s'adapte automatiquement.");
        else
            text = ui::text ("Petit buffer = faible latence mais plus de charge CPU. "
                             "En cas de craquements, augmentez-le. Valeur mémorisée d'une session à l'autre.");

        if (lastError.isNotEmpty())
            text = lastError + "\n" + text;

        note.setText (text, juce::dontSendNotification);
    }

    void applyBufferSize (int size)
    {
        if (size <= 0)
            return;

        auto setup = deviceManager.getAudioDeviceSetup();
        setup.bufferSize = size;
        lastError = deviceManager.setAudioDeviceSetup (setup, true);

        if (lastError.isEmpty())
            if (auto* device = deviceManager.getCurrentAudioDevice())
                if (device->getCurrentBufferSizeSamples() != size)
                    lastError = ui::text ("Le pilote a refusé cette taille et a gardé ")
                              + juce::String (device->getCurrentBufferSizeSamples()) + ui::text (" échantillons.");

        refresh();
    }

    void openControlPanel()
    {
        if (auto* device = deviceManager.getCurrentAudioDevice())
        {
            // Avec certains pilotes, la fenêtre est modale : Raclette attend sa fermeture.
            if (device->showControlPanel())
            {
                // Le pilote demande un redémarrage pour appliquer le changement.
                deviceManager.closeAudioDevice();
                deviceManager.restartLastAudioDevice();
            }
        }

        lastError = {};
        refresh();
    }

    juce::AudioDeviceManager& deviceManager;
    juce::Label      title, note;
    juce::ComboBox   sizeBox;
    juce::TextButton controlPanelButton;
    juce::String     lastError;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BufferSizePanel)
};

//==============================================================================
/** Sorties MIDI : plusieurs à la fois. Chaque sortie cochée a sa broche sur le node
    « Sorties MIDI » du rack (le sélecteur de JUCE n'en permet qu'une). */
class MidiOutputsPanel : public juce::Component,
                         private juce::Timer
{
public:
    explicit MidiOutputsPanel (AudioEngine& e) : audioEngine (e)
    {
        title.setText (ui::text ("Sorties MIDI"), juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (16.0f).withStyle ("Bold")));
        note.setText (ui::text ("Cochez les sorties utilisées : chacune a sa broche sur le node « Sorties MIDI » "
                                "du rack (la broche « Toutes les sorties » envoie à toutes)."),
                      juce::dontSendNotification);
        note.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.7f));
        note.setJustificationType (juce::Justification::topLeft);

        addAndMakeVisible (title);
        addAndMakeVisible (note);
        refresh();
        startTimerHz (1);   // appareils branchés / débranchés
    }

    int getPreferredHeight() const   { return 24 + 40 + juce::jmax (1, toggles.size()) * 24 + 4; }

    void resized() override
    {
        auto r = getLocalBounds();
        title.setBounds (r.removeFromTop (24));
        note.setBounds (r.removeFromTop (40));

        for (auto* t : toggles)
            t->setBounds (r.removeFromTop (24));

        emptyLabel.setBounds (r.removeFromTop (24));
    }

    std::function<void()> onLayoutChanged;

private:
    void timerCallback() override   { refresh(); }

    void refresh()
    {
        juce::StringArray names;
        for (auto& device : juce::MidiOutput::getAvailableDevices())
            names.addIfNotAlreadyThere (device.name);

        auto enabled = audioEngine.getEnabledMidiOutputs();

        if (names != shownNames)
        {
            shownNames = names;
            toggles.clear();

            for (auto& name : names)
            {
                auto* toggle = toggles.add (new juce::ToggleButton (name));
                toggle->onClick = [this, name, toggle] { audioEngine.setMidiOutputEnabled (name, toggle->getToggleState()); };
                addAndMakeVisible (toggle);
            }

            emptyLabel.setText (ui::text ("Aucune sortie MIDI disponible."), juce::dontSendNotification);
            addChildComponent (emptyLabel);
            emptyLabel.setVisible (names.isEmpty());

            resized();
            if (onLayoutChanged != nullptr)
                onLayoutChanged();
        }

        for (auto* t : toggles)
            t->setToggleState (enabled.contains (t->getButtonText()), juce::dontSendNotification);
    }

    AudioEngine& audioEngine;
    juce::Label title, note, emptyLabel;
    juce::OwnedArray<juce::ToggleButton> toggles;
    juce::StringArray shownNames;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiOutputsPanel)
};

//==============================================================================
/** Choix du pilote (ASIO / WASAPI / CoreAudio), des canaux, du buffer et du MIDI. */
class AudioSettingsView : public juce::Component
{
public:
    explicit AudioSettingsView (AppEngine& e)
        : bufferPanel (e.getAudioDeviceManager()),
          midiOutputs (e.getAudioEngine()),
          selector (e.getAudioDeviceManager(),
                    0, 256,   // entrées audio : min, max
                    1, 256,   // sorties audio : min, max
                    true,     // afficher les entrées MIDI
                    false,    // pas la sortie MIDI unique de JUCE : plusieurs sorties, à droite
                    false,    // canaux individuels (pas de paires stéréo) : utile pour la console
                    false)    // options avancées visibles
    {
        midiOutputs.onLayoutChanged = [this] { resized(); };

        addAndMakeVisible (bufferPanel);
        addAndMakeVisible (midiOutputs);
        addAndMakeVisible (selector);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (16);
        auto width = juce::jmin (720, area.getWidth());

        // Sorties MIDI : à droite si la place le permet, sinon sous le buffer
        auto side = area.getWidth() - width - 24 >= 280;
        auto right = side ? area.withTrimmedLeft (width + 24) : juce::Rectangle<int>();

        bufferPanel.setBounds (area.removeFromTop (110).withWidth (width));
        area.removeFromTop (12);

        if (side)
        {
            midiOutputs.setBounds (right.withHeight (midiOutputs.getPreferredHeight()).withWidth (juce::jmin (420, right.getWidth())));
        }
        else
        {
            midiOutputs.setBounds (area.removeFromTop (midiOutputs.getPreferredHeight()).withWidth (width));
            area.removeFromTop (12);
        }

        selector.setBounds (area.withWidth (width));
    }

private:
    BufferSizePanel                    bufferPanel;
    MidiOutputsPanel                   midiOutputs;
    juce::AudioDeviceSelectorComponent selector;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioSettingsView)
};
