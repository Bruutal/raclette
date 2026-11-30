#pragma once

#include <juce_core/juce_core.h>

namespace ui
{
    /** JUCE refuse (assertion en Debug) les littéraux const char* non ASCII.
        Toute chaîne affichée contenant des accents passe par ici.
        Les sources sont compilées en UTF-8 (/utf-8 sous MSVC). */
    inline juce::String text (const char* utf8Text)
    {
        return juce::String::fromUTF8 (utf8Text);
    }
}
