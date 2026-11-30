#include "AudioEngine.h"
#include "PluginScanner.h"

namespace
{
    const char* deviceStateKey = "audioDeviceState";
    const char* pluginListKey  = "pluginList";
}

AudioEngine::AudioEngine (juce::PropertiesFile& s) : settings (s)
{
    // --- Plugins ----------------------------------------------------------------
    // VST3 (+ AU sur macOS). Les versions récentes de JUCE ont remplacé
    // AudioPluginFormatManager::addDefaultFormats() par cette fonction libre.
    juce::addDefaultFormatsToManager (pluginFormats);

    if (auto xml = settings.getXmlValue (pluginListKey))
        knownPlugins.recreateFromXml (*xml);

    knownPlugins.addChangeListener (this);

    // Scan hors processus : un plugin qui plante pendant son examen ne fait pas tomber LiveStage.
    knownPlugins.setCustomScanner (std::make_unique<ls::scanning::OutOfProcessScanner>());

    // --- Périphériques ------------------------------------------------------------
    auto savedState = settings.getXmlValue (deviceStateKey);
    auto error = deviceManager.initialise (2, 2, savedState.get(), true);

    if (error.isNotEmpty())
        DBG ("Initialisation audio : " << error);

    deviceManager.addChangeListener (this);

    // --- Graphe -------------------------------------------------------------------
    diskThread.startThread();

    graph = std::make_unique<ShowGraph>();
    player.setProcessor (graph.get());
    deviceManager.addAudioCallback (&player);
    deviceManager.addMidiInputDeviceCallback ({}, &player);       // toutes les entrées MIDI actives
    deviceManager.addMidiInputDeviceCallback ({}, &midiControl);  // MIDI learn, avec le port d'origine
    updateMidiOutput();
}

AudioEngine::~AudioEngine()
{
    shutdown();
    deviceManager.removeChangeListener (this);
    knownPlugins.removeChangeListener (this);

    graph.reset();
    diskThread.stopThread (2000);
    deviceManager.closeAudioDevice();
}

void AudioEngine::shutdown()
{
    if (isShutDown)
        return;

    isShutDown = true;
    deviceManager.removeAudioCallback (&player);
    deviceManager.removeMidiInputDeviceCallback ({}, &player);
    deviceManager.removeMidiInputDeviceCallback ({}, &midiControl);
    player.setMidiOutput (nullptr);
    player.setProcessor (nullptr);
}

void AudioEngine::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &deviceManager)
    {
        if (auto xml = deviceManager.createStateXml())
            settings.setValue (deviceStateKey, xml.get());

        updateMidiOutput();
    }
    else if (source == &knownPlugins)
    {
        if (auto xml = knownPlugins.createXml())
            settings.setValue (pluginListKey, xml.get());
    }

    settings.saveIfNeeded();
}

void AudioEngine::updateMidiOutput()
{
    // La sortie MIDI du graphe (ex. le clic en notes) va vers la sortie MIDI
    // choisie dans l'onglet Audio / MIDI.
    if (! isShutDown)
        player.setMidiOutput (deviceManager.getDefaultMidiOutput());
}
