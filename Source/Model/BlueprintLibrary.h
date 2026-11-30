#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

namespace ls
{
    /**
        Blueprints : des groupes de nodes du rack (plugins, modules, leurs réglages et les
        câbles qui les relient entre eux) enregistrés comme modèles réutilisables.

        Ils vivent en dehors des projets, un fichier .lsblueprint par modèle, dans le dossier
        de l'utilisateur :
          - Windows : %APPDATA%\LiveStage\Blueprints
          - macOS   : ~/Library/Application Support/LiveStage/Blueprints
        On peut donc les reprendre d'un projet à l'autre, ou les copier sur une autre machine.

        Une seule bibliothèque partagée par l'application (juce::SharedResourcePointer) ;
        elle prévient ses auditeurs (ChangeBroadcaster) quand la liste change.
    */
    class BlueprintLibrary : public juce::ChangeBroadcaster
    {
    public:
        struct Blueprint
        {
            juce::File file;
            juce::String name;
            int numNodes = 0, numConnections = 0;
            juce::Time modified;
        };

        BlueprintLibrary();

        static juce::File getFolder();
        static constexpr const char* fileExtension = ".lsblueprint";

        /** Relit le dossier (fichiers ajoutés ou retirés à la main). */
        void refresh();

        const std::vector<Blueprint>& getBlueprints() const noexcept   { return blueprints; }

        /** Enregistre un nouveau modèle (contenu : Show::copyRackNodes). */
        bool save (const juce::String& name, const juce::ValueTree& content);

        /** Contenu d'un modèle (à passer à Show::pasteRackNodes), invalide si illisible. */
        juce::ValueTree load (const juce::File&) const;

        bool rename (const juce::File&, const juce::String& newName);
        bool remove (const juce::File&);

    private:
        juce::File uniqueFileFor (const juce::String& name, const juce::File& except = {}) const;

        std::vector<Blueprint> blueprints;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BlueprintLibrary)
    };
}
