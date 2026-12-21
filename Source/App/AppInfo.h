#pragma once

#include <juce_data_structures/juce_data_structures.h>

/**
    Identité de l'application et emplacements de ses fichiers.

    Le nom vient de CMakeLists.txt (APP_NAME → PRODUCT_NAME). Il sert partout où l'utilisateur
    le voit (titres, messages) et pour le dossier de données. Pour renommer le programme : ne
    changer que APP_NAME dans CMakeLists.txt, puis relancer la configuration CMake.

    Les dossiers réglables (Fichier › Préférences…) sont lus dans les réglages de l'application
    (PropertiesFile d'AppEngine) ; sans réglage, ou si le disque choisi est absent, on revient
    à l'emplacement par défaut.
*/
namespace app
{
    inline juce::String name()   { return JUCE_APPLICATION_NAME_STRING; }

    /** Dossier de données de l'utilisateur (réglages, liste des plugins) :
        %APPDATA%\<nom> (Windows), ~/Library/Application Support/<nom> (macOS). */
    inline juce::File dataFolder()
    {
        auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        dir = dir.getChildFile ("Application Support");
       #endif
        return dir.getChildFile (juce::File::createLegalFileName (name()));
    }

    /** Dossier « Documents/<nom> ». */
    inline juce::File documentsFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                 .getChildFile (juce::File::createLegalFileName (name()));
    }

    //==========================================================================
    // Réglages (fournis par AppEngine au démarrage)
    inline juce::PropertiesFile*& settingsStorage()   { static juce::PropertiesFile* settings = nullptr; return settings; }
    inline juce::PropertiesFile* settings()           { return settingsStorage(); }

    namespace keys
    {
        inline const char* const projectsFolder          = "projectsFolder";
        inline const char* const recordingsFolder        = "recordingsFolder";
        inline const char* const recordingsNextToProject = "recordingsNextToProject";
        inline const char* const blueprintsFolder        = "blueprintsFolder";
        inline const char* const samplesFolder           = "samplesFolder";
        inline const char* const samplesNextToProject    = "samplesNextToProject";
        inline const char* const layoutsFolder           = "layoutsFolder";
        inline const char* const reopenLastShow          = "reopenLastShow";
        inline const char* const accentColour            = "accentColour";
        inline const char* const performanceMode         = "performanceMode";
    }

    /** Dossier réglé sous `key`, ou `fallback` (pas de réglage, ou disque absent). */
    inline juce::File folderSetting (const char* key, const juce::File& fallback)
    {
        auto* s = settings();
        auto path = s != nullptr ? s->getValue (key) : juce::String();

        if (path.isEmpty() || ! juce::File::isAbsolutePath (path))
            return fallback;

        juce::File folder (path);

        // Disque débranché, dossier parent disparu : on ne s'acharne pas
        if (! folder.isDirectory() && ! folder.getParentDirectory().isDirectory())
            return fallback;

        return folder;
    }

    inline bool boolSetting (const char* key, bool fallback)
    {
        auto* s = settings();
        return s != nullptr ? s->getBoolValue (key, fallback) : fallback;
    }

    //==========================================================================
    // Emplacements par défaut, puis emplacements effectifs
    inline juce::File defaultProjectsFolder()     { return documentsFolder(); }
    inline juce::File defaultRecordingsFolder()   { return documentsFolder().getChildFile ("Enregistrements"); }
    inline juce::File defaultBlueprintsFolder()   { return dataFolder().getChildFile ("Blueprints"); }
    inline juce::File defaultSamplesFolder()      { return documentsFolder().getChildFile ("Samples"); }
    inline juce::File defaultLayoutsFolder()      { return dataFolder().getChildFile ("Layouts"); }

    /** Où proposer d'ouvrir / d'enregistrer les shows. */
    inline juce::File projectsFolder()            { return folderSetting (keys::projectsFolder, defaultProjectsFolder()); }

    /** Vrai : les enregistrements d'un show enregistré vont dans « <show> - Enregistrements », à côté de lui. */
    inline bool recordingsNextToProject()         { return boolSetting (keys::recordingsNextToProject, true); }

    /** Dossier des enregistrements quand ils ne vont pas à côté du show (ou show pas encore enregistré). */
    inline juce::File recordingsFolder()          { return folderSetting (keys::recordingsFolder, defaultRecordingsFolder()); }

    inline juce::File blueprintsFolder()          { return folderSetting (keys::blueprintsFolder, defaultBlueprintsFolder()); }

    /** Vrai : les samples déposés sur un Sample launcher d'un show enregistré sont copiés dans
        « <show> - Samples », à côté de lui. */
    inline bool samplesNextToProject()            { return boolSetting (keys::samplesNextToProject, true); }

    /** Dossier des samples quand ils ne vont pas à côté du show (ou show pas encore enregistré). */
    inline juce::File samplesFolder()             { return folderSetting (keys::samplesFolder, defaultSamplesFolder()); }

    /** Layouts de la vue Live (.rclayout), communs à tous les shows. */
    inline juce::File layoutsFolder()             { return folderSetting (keys::layoutsFolder, defaultLayoutsFolder()); }

    inline bool reopenLastShow()                  { return boolSetting (keys::reopenLastShow, true); }

    /** Mode performance : animations du rack (câbles, pads) coupées pour soulager l'affichage. */
    inline bool performanceMode()                 { return boolSetting (keys::performanceMode, false); }
}
