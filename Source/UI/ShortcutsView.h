#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "Strings.h"

/** Onglet Raccourcis : réaffecter les touches des commandes de jeu. */
class ShortcutsView : public juce::Component
{
public:
    explicit ShortcutsView (juce::ApplicationCommandManager& commands)
        : editor (*commands.getKeyMappings(), true)
    {
        info.setText (ui::text ("Cliquez sur une touche pour la changer ou la retirer, sur « + » pour en ajouter une. "
                                "Les raccourcis marchent dans tous les onglets, l'éditeur MIDI, les fenêtres des plugins "
                                "et le mode Live (sauf quand on écrit dans un champ texte). Ils sont mémorisés."),
                      juce::dontSendNotification);
        info.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.7f));
        info.setJustificationType (juce::Justification::topLeft);

        addAndMakeVisible (info);
        addAndMakeVisible (editor);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (16);
        info.setBounds (area.removeFromTop (44));
        area.removeFromTop (8);
        editor.setBounds (area.removeFromLeft (juce::jmin (720, area.getWidth())));
    }

private:
    juce::Label info;
    juce::KeyMappingEditorComponent editor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShortcutsView)
};
