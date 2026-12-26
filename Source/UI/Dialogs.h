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

    /** Boîte de saisie d'une ou plusieurs valeurs (OK / Annuler), non bloquante, même principe.

        onOk renvoie false si la saisie n'est pas comprise : la boîte le dit et reste ouverte. */
    inline void askForValues (std::unique_ptr<juce::AlertWindow>& holder,
                              const juce::String& title, const juce::String& message,
                              const std::vector<std::pair<juce::String, juce::String>>& fields,   // nom, valeur
                              std::function<bool (const juce::StringArray&)> onOk)
    {
        holder = std::make_unique<juce::AlertWindow> (title, message, juce::MessageBoxIconType::NoIcon);

        for (size_t i = 0; i < fields.size(); ++i)
            holder->addTextEditor ("field" + juce::String (i), fields[i].second, fields[i].first);

        holder->addButton ("OK", 1);
        holder->addButton (ui::text ("Annuler"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

        juce::Component::SafePointer<juce::AlertWindow> window (holder.get());
        auto count = (int) fields.size();

        // OK (ou Entrée) : ne ferme la boîte que si la saisie est comprise
        auto confirm = [window, count, message, onOk]
        {
            if (window == nullptr)
                return;

            juce::StringArray values;
            for (int i = 0; i < count; ++i)
                values.add (window->getTextEditorContents ("field" + juce::String (i)).trim());

            if (onOk == nullptr || onOk (values))
                window->exitModalState (0);
            else
                window->setMessage ((message.isNotEmpty() ? message + "\n\n" : juce::String()) + ui::text ("Valeur non reconnue"));
        };

        holder->getButton (0)->onClick = confirm;

        for (int i = 0; i < count; ++i)
            if (auto* editor = holder->getTextEditor ("field" + juce::String (i)))
                editor->onReturnKey = confirm;

        holder->enterModalState (true, juce::ModalCallbackFunction::create ([window] (int)
        {
            if (window != nullptr)
                window->setVisible (false);
        }), false);
    }
}
