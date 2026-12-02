#pragma once

#include <juce_core/juce_core.h>

/**
    Langues de l'interface : français (la langue du code source) et anglais.

    Chaque texte visible est écrit en français dans le code et passe par rc::tr (moteur, modèle)
    ou ui::text (interface), qui le traduisent avec la table de la langue choisie :
    Resources/Translations/en.txt, intégrée à l'exécutable (« "français" = "english" », une ligne
    par texte). Un texte absent de la table reste en français.

    La langue est choisie au démarrage, avant la création des fenêtres (Fichier › Préférences ;
    le changement prend effet au redémarrage) :
      auto  langue du système : français si le système est en français, anglais sinon (défaut) ;
      fr    français ;
      en    anglais.
*/
namespace rc
{
    /** Texte visible (UTF-8), traduit dans la langue de l'interface. */
    inline juce::String tr (const char* utf8Text)
    {
        return juce::translate (juce::String::fromUTF8 (utf8Text));
    }

    namespace i18n
    {
        inline const char* const settingKey = "language";   // "auto", "fr" ou "en"

        /** "fr" ou "en" : la langue d'interface correspondant à la langue du système. */
        juce::String systemLanguage();

        /** Langue effective pour un réglage ("auto", "fr", "en"). */
        juce::String resolve (const juce::String& setting);

        /** Installe la langue (au démarrage, avant toute fenêtre). */
        void apply (const juce::String& setting);

        /** Langue en service : "fr" ou "en". */
        juce::String current();
    }
}
