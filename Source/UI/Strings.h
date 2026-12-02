#pragma once

#include "../App/Translation.h"

namespace ui
{
    /** Texte visible de l'interface, écrit en français (UTF-8) dans le code, traduit dans la
        langue choisie (voir App/Translation.h). JUCE refuse (assertion en Debug) les littéraux
        const char* non ASCII : toute chaîne affichée passe par ici, accents ou non.
        Les sources sont compilées en UTF-8 (/utf-8 sous MSVC). */
    inline juce::String text (const char* utf8Text)
    {
        return rc::tr (utf8Text);
    }
}
