#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/**
    Rapports de plantage.

    install() (au démarrage) pose un gestionnaire qui, si l'application plante, écrit dans
    <dossier de données>/Crashes :
      - un .txt : version, système, pile d'appels, derniers événements notés (note ()) ;
      - sous Windows, un .dmp (minidump) : à ouvrir dans Visual Studio avec le .exe et le .pdb
        de la même compilation, pour voir la ligne fautive (y compris dans un plugin).
    Au démarrage suivant, reportPreviousCrash() le signale et propose d'ouvrir le dossier.

    Rien ne garantit qu'un plantage soit rattrapé (corruption du tas, plugin qui pose son
    propre gestionnaire…) : c'est au mieux.
*/
namespace app::crash
{
    /** Pose le gestionnaire de plantage (une fois, au démarrage, avant les fenêtres). */
    void install();

    /** Note un événement (« Éditeur ouvert : … ») : les derniers figurent dans le rapport. Tout thread. */
    void note (const juce::String& event);

    /** Dossier des rapports. */
    juce::File folder();

    /** S'il y a eu un plantage depuis le dernier lancement : le dire, proposer d'ouvrir le dossier. */
    void reportPreviousCrash (juce::Component* parent);
}
