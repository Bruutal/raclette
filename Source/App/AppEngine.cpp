#include "AppEngine.h"
#include "AppInfo.h"
#include "Translation.h"

AppEngine::AppEngine()
{
    juce::PropertiesFile::Options options;
    options.applicationName     = app::name();
    options.folderName          = juce::File::createLegalFileName (app::name());
    options.filenameSuffix      = ".settings";
    options.osxLibrarySubFolder = "Application Support";
    appProperties.setStorageParameters (options);
    app::settingsStorage() = &getSettings();   // dossiers réglables (Préférences)

    // Langue de l'interface : avant tout le reste (les textes sont traduits à leur création).
    rc::i18n::apply (getSettings().getValue (rc::i18n::settingKey, "auto"));

    getAppDataDirectory().createDirectory();

    audioEngine = std::make_unique<AudioEngine> (getSettings());
    showEngine  = std::make_unique<ShowEngine> (*audioEngine, getAppDataDirectory());

    // Réouvre le dernier show ; sinon, le show de démonstration reste chargé.
    juce::File lastShow (getSettings().getValue ("lastShowFile"));

    if (app::reopenLastShow() && lastShow.existsAsFile())
        showEngine->loadShow (lastShow);
}

AppEngine::~AppEngine()
{
    // Ordre important : plus aucun bloc audio, puis le show, puis le moteur.
    audioEngine->shutdown();
    showEngine.reset();
    audioEngine.reset();
    appProperties.saveIfNeeded();
    app::settingsStorage() = nullptr;
}

juce::File AppEngine::getAppDataDirectory() const
{
    return app::dataFolder();
}

juce::File AppEngine::getDeadMansPedalFile() const
{
    // Si un plugin fait planter l'appli pendant le scan, JUCE le note ici
    // et le met sur liste noire au scan suivant.
    return getAppDataDirectory().getChildFile ("PluginScanDeadMansPedal");
}

juce::PropertiesFile& AppEngine::getSettings()
{
    return *appProperties.getUserSettings();
}

void AppEngine::rememberShowFile (const juce::File& file)
{
    getSettings().setValue ("lastShowFile", file.getFullPathName());
}
