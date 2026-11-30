#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../Engine/AudioEngine.h"
#include "../Engine/ShowEngine.h"

/**
    Point d'accès unique au moteur :
      - AudioEngine : périphériques audio/MIDI, plugins, graphe temps réel ;
      - ShowEngine  : le show en cours, compilé pour le moteur ;
      - les réglages de l'application.
*/
class AppEngine
{
public:
    AppEngine();
    ~AppEngine();

    juce::AudioDeviceManager&       getAudioDeviceManager()  { return audioEngine->getDeviceManager(); }
    juce::AudioPluginFormatManager& getPluginFormatManager() { return audioEngine->getPluginFormatManager(); }
    juce::KnownPluginList&          getKnownPluginList()     { return audioEngine->getKnownPluginList(); }
    AudioEngine&                    getAudioEngine()         { return *audioEngine; }
    ShowEngine&                     getShowEngine()          { return *showEngine; }

    juce::File            getAppDataDirectory() const;
    juce::File            getDeadMansPedalFile() const;
    juce::PropertiesFile& getSettings();

    /** Mémorise le show pour le rouvrir au prochain lancement. */
    void rememberShowFile (const juce::File&);

private:
    juce::ApplicationProperties  appProperties;
    std::unique_ptr<AudioEngine> audioEngine;
    std::unique_ptr<ShowEngine>  showEngine;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AppEngine)
};
