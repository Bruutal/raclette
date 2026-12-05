#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/**
    Commandes de jeu (transport, clic, panique, mode Live) et leurs raccourcis clavier.

    Les raccourcis sont réaffectables (onglet Raccourcis) et mémorisés dans les réglages.
    Ils sont écoutés dans toute l'application : fenêtre principale, quel que soit l'onglet,
    éditeur MIDI, fenêtres des plugins, mode Live. Seul un champ de saisie qui a le focus
    garde pour lui les touches qu'il utilise.
*/
namespace ui::commands
{
    enum ID
    {
        playStop = 0x2001,
        stop,
        goToSongStart,
        previousSong,
        nextSong,
        previousPart,
        nextPart,
        toggleClick,
        toggleRecord,
        panic,
        toggleLive,
        nextLiveLayout,
        countdownStartPause,
        countdownReset
    };

    /** Le gestionnaire de l'application (créé par MainComponent), ou nullptr. */
    inline juce::ApplicationCommandManager*& manager()
    {
        static juce::ApplicationCommandManager* instance = nullptr;
        return instance;
    }

    /** Touches des macros (modules Macro du rack), écoutées avant les raccourcis. */
    inline juce::KeyListener*& macroKeys()
    {
        static juce::KeyListener* instance = nullptr;
        return instance;
    }

    /** Branche les raccourcis (et les touches des macros) sur une fenêtre à part. */
    inline void attachTo (juce::Component& window)
    {
        if (auto* k = macroKeys())
            window.addKeyListener (k);

        if (auto* m = manager())
            window.addKeyListener (m->getKeyMappings());
    }

    inline void detachFrom (juce::Component& window)
    {
        if (auto* k = macroKeys())
            window.removeKeyListener (k);

        if (auto* m = manager())
            window.removeKeyListener (m->getKeyMappings());
    }

    /** Lance une commande (bouton, menu). */
    inline void invoke (ID command)
    {
        if (auto* m = manager())
            m->invokeDirectly (command, true);
    }
}
