#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/**
    Superposition des fenêtres de nodes (plugins, modules) ouvertes depuis le rack.

    Règle :
      - elles restent toujours au-dessus de la fenêtre principale (fenêtres « possédées » par
        elle : jamais cachées derrière, sans passer devant les autres logiciels) ;
      - leur ordre ne change pas tout seul : ni un clic dedans, ni un plugin, ni le système ne
        les fait passer devant / derrière. Seul raise() le fait : ouverture, ou double-clic sur
        la node dans le rack.

    Sous Windows uniquement (sous-classement de la fenêtre native) ; ailleurs, raise() se
    contente d'un toFront.
*/
namespace ui::layering
{
    /** À appeler une fois la fenêtre visible. `mainWindow` : un composant de la fenêtre principale. */
    void attachNodeWindow (juce::Component& window, juce::Component& mainWindow);

    /** Avant de détruire la fenêtre. */
    void detachNodeWindow (juce::Component& window);

    /** Premier plan, voulu par l'utilisateur (ouverture, double-clic dans le rack). */
    void raise (juce::Component& window);
}
