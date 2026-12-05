#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include <map>

namespace rc
{
    /**
        Layouts de la vue Live : des widgets placés librement sur l'écran de scène.

        Un layout est un ValueTree LIVELAYOUT (fond, grille) dont chaque enfant WIDGET a un type,
        une position et une taille en pourcentage de l'écran (x, y, w, h : 0 à 100), une case
        « visible » et ses réglages (couleurs, taille du texte, alignement…). L'ordre des enfants
        est l'ordre d'empilement : le dernier est devant.

        Les layouts sont communs à toute l'application (pas au show) : un fichier .rclayout par
        layout, dans app::layoutsFolder(). Le layout « Par défaut », intégré, reproduit la vue Live
        d'origine ; il ne se modifie pas (on le duplique pour le personnaliser).
    */
    namespace layout
    {
        // Types et propriétés
        inline const juce::Identifier LIVELAYOUT ("LIVELAYOUT");
        inline const juce::Identifier WIDGET     ("WIDGET");

        inline const juce::Identifier name        ("name");
        inline const juce::Identifier background  ("background");   // couleur ("ff101216"), vide : fond par défaut
        inline const juce::Identifier gridColumns ("gridColumns");
        inline const juce::Identifier gridRows    ("gridRows");
        inline const juce::Identifier version     ("layoutVersion");

        inline const juce::Identifier type       ("type");
        inline const juce::Identifier x          ("x");
        inline const juce::Identifier y          ("y");
        inline const juce::Identifier w          ("w");
        inline const juce::Identifier h          ("h");
        inline const juce::Identifier visible    ("visible");
        inline const juce::Identifier colour     ("colour");        // couleur du texte, vide : automatique
        inline const juce::Identifier textSize   ("textSize");      // % de la hauteur du widget
        inline const juce::Identifier justify    ("justify");       // "left", "centre", "right"
        inline const juce::Identifier bold       ("bold");
        inline const juce::Identifier italic     ("italic");

        // Réglages propres à certains types
        inline const juce::Identifier seconds      ("seconds");       // horloge : afficher les secondes
        inline const juce::Identifier showButtons  ("showButtons");   // décompte : boutons Démarrer / Pause et Réinitialiser
        inline const juce::Identifier warnMinutes  ("warnMinutes");   // décompte : orange sous ce nombre de minutes
        inline const juce::Identifier alertMinutes ("alertMinutes");  // décompte : rouge sous ce nombre de minutes
        inline const juce::Identifier overtime     ("overtime");      // décompte : continue après zéro (+mm:ss)
        inline const juce::Identifier rows         ("rows");          // setlist : lignes visibles
        inline const juce::Identifier numbers      ("numbers");       // setlist : numéros
        inline const juce::Identifier durations    ("durations");     // setlist : durée de chaque chanson
        inline const juce::Identifier accent       ("accent");        // setlist : couleur de la chanson en cours
        inline const juce::Identifier source       ("source");        // vumètres : "inputs", "outputs", "both"
        inline const juce::Identifier channels     ("channels");      // vumètres : "1-2, 5" (vide : tous)
        inline const juce::Identifier orientation  ("orientation");   // vumètres : "vertical", "horizontal"
        inline const juce::Identifier labels       ("labels");        // vumètres : noms des canaux
        inline const juce::Identifier node         ("node");          // paramètre : nom du node (les layouts ne dépendent pas du show)
        inline const juce::Identifier param        ("param");         // paramètre : identifiant (ShowEngine::getParameterId), "forcedStop" : arrêt forcé
        inline const juce::Identifier style        ("style");         // paramètre : "knob", "fader", "led", "value"
        inline const juce::Identifier showLabel    ("showLabel");
        inline const juce::Identifier label        ("label");         // paramètre : nom affiché, vide : automatique
        inline const juce::Identifier showValue    ("showValue");
        inline const juce::Identifier text         ("text");          // texte : contenu, avec balises et variables
        inline const juce::Identifier fontSize     ("fontSize");      // texte : taille de base, en points pour un écran de 1080 pixels de haut
        inline const juce::Identifier font         ("font");          // texte : police de base, vide : celle par défaut
        inline const juce::Identifier valign       ("valign");        // texte : "top", "centre", "bottom"

        // Cadre de chaque widget (tailles en points pour un écran de 1080 pixels de haut)
        // (le fond d'un widget utilise `background`, comme le fond du layout)
        inline const juce::Identifier border       ("border");        // couleur de la bordure, vide : aucune
        inline const juce::Identifier borderWidth  ("borderWidth");
        inline const juce::Identifier radius       ("radius");        // arrondi des angles
        inline const juce::Identifier padding      ("padding");       // marge intérieure

        // Couleurs des éléments (vide : couleur d'origine)
        inline const juce::Identifier playColour     ("playColour");      // lecture / arrêt
        inline const juce::Identifier stopColour     ("stopColour");
        inline const juce::Identifier playedColour   ("playedColour");    // setlist : chansons jouées
        inline const juce::Identifier playheadColour ("playheadColour");  // timeline : tête de lecture
        inline const juce::Identifier trackColour    ("trackColour");     // fond des pistes, rails, vumètres
        inline const juce::Identifier warnColour     ("warnColour");      // décompte, partie suivante (sortie de boucle)
        inline const juce::Identifier alertColour    ("alertColour");
        inline const juce::Identifier lowColour      ("lowColour");       // vumètres : sous -12 dB
        inline const juce::Identifier midColour      ("midColour");       // vumètres : -12 à 0 dB
        inline const juce::Identifier highColour     ("highColour");      // vumètres : au-dessus de 0 dB

        // Setlist complète : repérage de la chanson en cours
        inline const juce::Identifier highlight      ("highlight");       // fond coloré
        inline const juce::Identifier arrow          ("arrow");           // flèche à gauche
        inline const juce::Identifier progress       ("progress");        // barre de progression en fond
        inline const juce::Identifier progressColour ("progressColour");

        /** Types de widgets. */
        namespace types
        {
            inline const juce::String setlistPosition ("setlistPosition");
            inline const juce::String transportState  ("transportState");
            inline const juce::String songTitle       ("songTitle");
            inline const juce::String partName        ("partName");
            inline const juce::String position        ("position");
            inline const juce::String pulses          ("pulses");
            inline const juce::String nextPart        ("nextPart");
            inline const juce::String nextSong        ("nextSong");
            inline const juce::String timeline        ("timeline");
            inline const juce::String exitButton      ("exitButton");
            inline const juce::String clock           ("clock");
            inline const juce::String countdown       ("countdown");
            inline const juce::String setlist         ("setlist");
            inline const juce::String meters          ("meters");
            inline const juce::String parameter       ("parameter");
            inline const juce::String text            ("text");

            /** Pseudo-paramètre : l'arrêt forcé d'un node (propriété du modèle, pas un paramètre). */
            inline const juce::String forcedStopParam ("forcedStop");
        }

        inline const juce::Colour defaultBackground (0xff101216);

        /** Tous les types, dans l'ordre du menu « Ajouter ». */
        juce::StringArray allTypes();

        /** Nom affiché d'un type (traduit). */
        juce::String typeLabel (const juce::String& type);

        /** Vrai pour les widgets qui affichent du texte (réglages de police, d'alignement). */
        bool isTextType (const juce::String& type);

        /** Nouveau widget avec tous ses réglages par défaut. Position en % de l'écran. */
        juce::ValueTree createWidget (const juce::String& type, float x, float y, float w, float h);

        /** Complète les réglages absents (fichier d'une version précédente, réglage ajouté depuis). */
        void fillDefaults (juce::ValueTree& layoutTree);

        /** Le layout intégré « Par défaut » : la vue Live d'origine. */
        juce::ValueTree createDefault();

        /** Couleur stockée ("ff112233"), ou `fallback` si vide. */
        juce::Colour colourOf (const juce::var& stored, juce::Colour fallback);
        juce::String colourToString (juce::Colour);
    }

    //==============================================================================
    /**
        La bibliothèque des layouts (une seule, partagée : juce::SharedResourcePointer).

        Chaque layout lu est gardé en mémoire et partagé : l'éditeur et la vue Live travaillent
        sur le même ValueTree, la vue Live suit donc les modifications en direct. Les changements
        sont enregistrés sur le disque peu après (et à la fermeture).

        Prévient ses auditeurs (ChangeBroadcaster) quand la liste ou le layout actif change.
    */
    class LiveLayoutLibrary : public juce::ChangeBroadcaster,
                              private juce::ValueTree::Listener,
                              private juce::Timer
    {
    public:
        struct Entry
        {
            juce::File file;        // vide : le layout intégré « Par défaut »
            juce::String name;
        };

        LiveLayoutLibrary();
        ~LiveLayoutLibrary() override;

        static juce::File getFolder();
        static constexpr const char* fileExtension = ".rclayout";
        static juce::String filePattern()   { return juce::String ("*") + fileExtension; }

        /** Relit le dossier (fichiers ajoutés ou retirés à la main, dossier changé). */
        void refresh();

        /** « Par défaut » en tête, puis les fichiers par ordre alphabétique. */
        const std::vector<Entry>& getLayouts() const noexcept   { return entries; }

        /** Le layout d'un fichier (vide : « Par défaut »), partagé ; invalide si illisible. */
        juce::ValueTree getLayout (const juce::File&);

        static bool isBuiltIn (const juce::File& file)   { return file == juce::File(); }

        // --- Layout utilisé par la vue Live ---------------------------------------
        juce::File getActiveFile() const;
        juce::ValueTree getActiveLayout()   { return getLayout (getActiveFile()); }
        void setActive (const juce::File&);

        /** Passe au layout suivant de la liste (en boucle). */
        void selectNext();

        // --- Gestion des fichiers -------------------------------------------------
        /** Nouveau layout (copie de `content`) ; renvoie son fichier, vide en cas d'échec. */
        juce::File create (const juce::String& name, const juce::ValueTree& content);

        /** Renvoie le nouveau fichier, vide en cas d'échec. */
        juce::File rename (const juce::File&, const juce::String& newName);
        bool remove (const juce::File&);

        bool exportTo (const juce::File& layoutFile, const juce::File& destination);

        /** Copie un fichier .rclayout dans la bibliothèque ; renvoie son nouveau fichier. */
        juce::File importFrom (const juce::File& source);

        /** Enregistre tout de suite les modifications en attente. */
        void flush();

    private:
        juce::File uniqueFileFor (const juce::String& name, const juce::File& except = {}) const;
        static juce::ValueTree readFile (const juce::File&);
        bool writeFile (const juce::ValueTree&, const juce::File&) const;

        void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override   { markDirty(); }
        void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override                { markDirty(); }
        void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override         { markDirty(); }
        void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override                 { markDirty(); }
        void markDirty()   { startTimer (600); }
        void timerCallback() override   { flush(); }

        std::vector<Entry> entries;
        juce::ValueTree builtIn;
        std::map<juce::String, juce::ValueTree> cache;   // chemin complet -> layout partagé
        std::map<juce::String, juce::String> savedXml;   // chemin complet -> dernier contenu écrit

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LiveLayoutLibrary)
    };
}
