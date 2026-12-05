#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/**
    Icônes vectorielles (Lucide, licence ISC : Resources/Icons/LICENSE-Lucide.txt).

    Chaque icône est un fichier Resources/Icons/<nom>.svg, intégré à l'exécutable ; on l'appelle
    par son nom (« play », « trash »…). Pour en ajouter une : copier son .svg depuis
    https://lucide.dev dans Resources/Icons, puis relancer la configuration CMake.

    Sur un bouton : ui::icons::set (bouton, "plus"). Le thème (Theme.cpp) dessine alors l'icône
    devant le texte (ou seule, si le bouton n'a pas de texte), de la couleur du texte.
*/
namespace ui::icons
{
    /** Dessine l'icône dans `area` (centrée, proportions gardées). Nom inconnu : rien. */
    void draw (juce::Graphics&, const juce::String& name, juce::Rectangle<float> area, juce::Colour);

    /** Icône d'un bouton ; `afterText` : à droite du texte (boutons « suivant »). Nom vide : aucune. */
    void set (juce::Button&, const juce::String& name, bool afterText = false);

    /** Icône d'un bouton (vide : aucune) et sa position. */
    juce::String of (const juce::Button&);
    bool isAfterText (const juce::Button&);
}
