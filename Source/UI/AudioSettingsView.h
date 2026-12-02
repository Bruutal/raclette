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
/** Choix du pilote (ASIO / WASAPI / CoreAudio), des canaux, du buffer et du MIDI. */
class AudioSettingsView : public juce::Component
{
public:
    explicit AudioSettingsView (AppEngine& e)
        : bufferPanel (e.getAudioDeviceManager()),
          selector (e.getAudioDeviceManager(),
                    0, 256,   // entrées audio : min, max
                    1, 256,   // sorties audio : min, max
                    true,     // afficher les entrées MIDI
                    true,     // afficher la sortie MIDI
                    false,    // canaux individuels (pas de paires stéréo) : utile pour la console
                    false)    // options avancées visibles
    {
        addAndMakeVisible (bufferPanel);
        addAndMakeVisible (selector);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (16);
        auto width = juce::jmin (720, area.getWidth());

        bufferPanel.setBounds (area.removeFromTop (110).withWidth (width));
        area.removeFromTop (12);
        selector.setBounds (area.withWidth (width));
    }

private:
    BufferSizePanel                    bufferPanel;
    juce::AudioDeviceSelectorComponent selector;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioSettingsView)
};
