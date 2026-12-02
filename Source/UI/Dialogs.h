#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Strings.h"

namespace ui
{
    /** Petite boîte « saisir un nom » (OK / Annuler), non bloquante.

        `holder` garde la fenêtre en vie (membre du composant appelant). Une
        AlertWindow ouverte ainsi ne se masque pas d'elle-même quand on clique
        sur un bouton : c'est fait ici, dans le rappel.

        onOk n'est appelé qu'avec OK (ou Entrée) et un texte non vide. */
    inline void askForText (std::unique_ptr<juce::AlertWindow>& holder,
                            const juce::String& title, const juce::String& initial,
                            std::function<void (const juce::String&)> onOk)
    {
        holder = std::make_unique<juce::AlertWindow> (title, juce::String(), juce::MessageBoxIconType::NoIcon);
        holder->addTextEditor ("name", initial);
        holder->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        holder->addButton (ui::text ("Annuler"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

        juce::Component::SafePointer<juce::AlertWindow> window (holder.get());

        holder->enterModalState (true, juce::ModalCallbackFunction::create ([window, onOk] (int result)
        {
            if (window == nullptr)
                return;   // fenêtre détruite avec son propriétaire

            auto text = window->getTextEditorContents ("name").trim();
            window->setVisible (false);

            if (result == 1 && text.isNotEmpty() && onOk != nullptr)
                onOk (text);
        }), false);
    }
}
