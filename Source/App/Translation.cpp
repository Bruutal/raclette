#include "Translation.h"
#include "BinaryData.h"

namespace rc::i18n
{
    namespace
    {
        juce::String& currentLanguage()   { static juce::String language ("fr"); return language; }
    }

    juce::String systemLanguage()
    {
        // « fr », « fr-FR », « fr_CA »… : français ; toute autre langue : anglais.
        auto language = juce::SystemStats::getUserLanguage().toLowerCase();
        if (language.isEmpty())
            language = juce::SystemStats::getDisplayLanguage().toLowerCase();

        return language.startsWith ("fr") ? "fr" : "en";
    }

    juce::String resolve (const juce::String& setting)
    {
        if (setting == "fr" || setting == "en")
            return setting;

        return systemLanguage();
    }

    void apply (const juce::String& setting)
    {
        auto language = resolve (setting);
        currentLanguage() = language;

        if (language == "en")
        {
            auto table = juce::String::fromUTF8 (BinaryData::en_txt, BinaryData::en_txtSize);
            juce::LocalisedStrings::setCurrentMappings (new juce::LocalisedStrings (table, false));
        }
        else
        {
            juce::LocalisedStrings::setCurrentMappings (nullptr);   // le code est en français
        }
    }

    juce::String current()   { return currentLanguage(); }
}
