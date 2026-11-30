#pragma once

/*
    Macros : une série d'actions déclenchée par une touche, un message MIDI (arrivant sur
    l'entrée MIDI du module) ou le paramètre « Déclencher » (MIDI learn, automation…).

    Les actions sont rangées dans la node du rack (enfants ACTION), dans l'ordre :

      kind        a                 b               c           d
      transport   opération (*)
      part        numéro (1…)
      entry       numéro (1…)
      snapshot    identifiant
      midi        note / cc / pc    canal (1-16)    numéro      valeur (vélocité, valeur du CC)
      bypass      node              on / off / toggle
      click       on / off / toggle
      panic
      param       node              paramètre       valeur (0..1)

      (*) play, stop, playStop, songStart, nextSong, previousSong, nextPart, previousPart

    Déclencheur MIDI (midiTrigger) : none, note (note-on), cc (appui : la valeur passe à 64
    ou plus), pc ; triggerNumber 0-127, triggerChannel 0 = tous.
*/

#include <juce_core/juce_core.h>

namespace ls::macros
{
    inline const juce::String transport ("transport"), part ("part"), entry ("entry"), snapshot ("snapshot"),
                              midi ("midi"), bypass ("bypass"), click ("click"), panic ("panic"), param ("param");

    struct TransportOp { const char* id; const char* label; };

    inline const TransportOp transportOps[] = {
        { "play",         "Lecture" },
        { "stop",         "Arr\xc3\xaat" },
        { "playStop",     "Lecture / arr\xc3\xaat" },
        { "songStart",    "D\xc3\xa9" "but de la chanson" },
        { "nextSong",     "Chanson suivante" },
        { "previousSong", "Chanson pr\xc3\xa9" "c\xc3\xa9" "dente" },
        { "nextPart",     "Partie suivante" },
        { "previousPart", "Partie pr\xc3\xa9" "c\xc3\xa9" "dente" }
    };
}
