#include "AudioEngine.h"
#include "PluginScanner.h"

namespace
{
    const char* deviceStateKey = "audioDeviceState";
    const char* pluginListKey  = "pluginList";
    const char* midiOutputsKey = "midiOutputs";   // sorties MIDI cochées : un nom par ligne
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

    // Scan hors processus : un plugin qui plante pendant son examen ne fait pas tomber Raclette.
    knownPlugins.setCustomScanner (std::make_unique<rc::scanning::OutOfProcessScanner>());

    // --- Périphériques ------------------------------------------------------------
    auto savedState = settings.getXmlValue (deviceStateKey);
    auto error = deviceManager.initialise (2, 2, savedState.get(), true);

    if (error.isNotEmpty())
        DBG ("Initialisation audio : " << error);

    deviceManager.addChangeListener (this);

    // --- Graphe -------------------------------------------------------------------
    diskThread.startThread();

    graph = std::make_unique<ShowGraph>();
    portRouter.graph = graph.get();
    player.setProcessor (graph.get());
    deviceManager.addAudioCallback (&player);
    deviceManager.addMidiInputDeviceCallback ({}, &player);       // toutes les entrées MIDI réunies
    deviceManager.addMidiInputDeviceCallback ({}, &portRouter);   // et chacune dans son port
    deviceManager.addMidiInputDeviceCallback ({}, &midiControl);  // MIDI learn, avec le port d'origine

    // Sorties MIDI : jusqu'ici une seule (celle de JUCE, « par défaut ») ; elle devient la
    // première sortie cochée.
    if (! settings.containsKey (midiOutputsKey))
    {
        auto defaultId = deviceManager.getDefaultMidiOutputIdentifier();

        for (auto& device : juce::MidiOutput::getAvailableDevices())
            if (defaultId.isNotEmpty() && device.identifier == defaultId)
                settings.setValue (midiOutputsKey, device.name);
    }

    player.setMidiOutput (nullptr);   // le graphe envoie lui-même vers chaque sortie (ports)
    updateMidiOutputs();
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
    deviceManager.removeMidiInputDeviceCallback ({}, &portRouter);
    deviceManager.removeMidiInputDeviceCallback ({}, &midiControl);
    player.setMidiOutput (nullptr);
    player.setProcessor (nullptr);

    graph->clearMidiOutputs();
    midiOutputs.clear();
}

void AudioEngine::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &deviceManager)
    {
        if (auto xml = deviceManager.createStateXml())
            settings.setValue (deviceStateKey, xml.get());

        updateMidiOutputs();   // un appareil branché ou débranché
    }
    else if (source == &knownPlugins)
    {
        if (auto xml = knownPlugins.createXml())
            settings.setValue (pluginListKey, xml.get());
    }

    settings.saveIfNeeded();
}

juce::StringArray AudioEngine::getEnabledMidiOutputs() const
{
    juce::StringArray names;
    names.addLines (settings.getValue (midiOutputsKey));
    names.removeEmptyStrings();
    return names;
}

void AudioEngine::setMidiOutputEnabled (const juce::String& deviceName, bool enabled)
{
    auto names = getEnabledMidiOutputs();

    if (enabled)
        names.addIfNotAlreadyThere (deviceName);
    else
        names.removeString (deviceName);

    settings.setValue (midiOutputsKey, names.joinIntoString ("\n"));
    settings.saveIfNeeded();

    updateMidiOutputs();
    deviceManager.sendChangeMessage();   // le show met ses ports à jour (broches du rack)
}

juce::MidiOutput* AudioEngine::getOpenMidiOutput (const juce::String& deviceName)
{
    auto it = midiOutputs.find (deviceName);
    return it != midiOutputs.end() ? it->second.get() : nullptr;
}

void AudioEngine::updateMidiOutputs()
{
    if (isShutDown)
        return;

    // Sorties voulues : cochées et présentes
    auto wanted = getEnabledMidiOutputs();
    std::map<juce::String, juce::String> available;   // nom -> identifiant
    for (auto& device : juce::MidiOutput::getAvailableDevices())
        available[device.name] = device.identifier;

    // Fermer celles qui ne servent plus : le graphe les lâche d'abord (ShowEngine refait ensuite
    // la table des ports, à la notification de changement des périphériques).
    auto closing = false;
    for (auto& [name, output] : midiOutputs)
        closing = closing || ! wanted.contains (name) || available.count (name) == 0;

    if (closing)
    {
        graph->clearMidiOutputs();

        for (auto it = midiOutputs.begin(); it != midiOutputs.end();)
            it = (! wanted.contains (it->first) || available.count (it->first) == 0) ? midiOutputs.erase (it) : std::next (it);
    }

    for (auto& name : wanted)
        if (midiOutputs.count (name) == 0 && available.count (name) > 0)
            if (auto output = juce::MidiOutput::openDevice (available[name]))
                midiOutputs[name] = std::move (output);
}
