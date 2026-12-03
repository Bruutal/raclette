#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "ShowGraph.h"
#include "MidiControl.h"
#include <map>

/**
    Le socle audio, sans rien savoir du show :
      - périphériques audio (ASIO / WASAPI / CoreAudio) et MIDI, réglages mémorisés ;
      - formats de plugins (VST3, AU sur macOS) et liste des plugins scannés, mémorisée ;
      - le graphe temps réel (ShowGraph), branché sur le périphérique audio ;
      - le thread disque qui alimente la lecture des fichiers audio ;
      - le contrôle MIDI des paramètres (MIDI learn), sur le thread MIDI.
*/
class AudioEngine : private juce::ChangeListener
{
public:
    explicit AudioEngine (juce::PropertiesFile& settings);
    ~AudioEngine() override;

    juce::AudioDeviceManager&       getDeviceManager()       { return deviceManager; }
    juce::AudioPluginFormatManager& getPluginFormatManager() { return pluginFormats; }
    juce::KnownPluginList&          getKnownPluginList()     { return knownPlugins; }
    ShowGraph&                      getGraph()               { return *graph; }
    juce::TimeSliceThread&          getDiskThread()          { return diskThread; }
    MidiControl&                    getMidiControl()         { return midiControl; }

    /** Débranche le graphe du périphérique (à appeler avant de détruire le show). */
    void shutdown();

    // --- Sorties MIDI : plusieurs à la fois (choisies dans l'onglet Audio / MIDI) -------
    /** Noms des sorties MIDI cochées (mémorisées dans les réglages). */
    juce::StringArray getEnabledMidiOutputs() const;
    void setMidiOutputEnabled (const juce::String& deviceName, bool enabled);

    /** Sortie ouverte pour cet appareil, nullptr s'il n'est pas coché ou absent. */
    juce::MidiOutput* getOpenMidiOutput (const juce::String& deviceName);

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void updateMidiOutputs();

    /** Range chaque message MIDI reçu dans le port de son appareil (ShowGraph). */
    struct PortRouter : public juce::MidiInputCallback
    {
        ShowGraph* graph = nullptr;
        void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override
        {
            if (graph != nullptr && source != nullptr)
                graph->handleMidiPortMessage (source->getName(), message);
        }
    };

    juce::PropertiesFile&          settings;
    juce::AudioDeviceManager       deviceManager;
    juce::AudioPluginFormatManager pluginFormats;
    juce::KnownPluginList          knownPlugins;
    juce::TimeSliceThread          diskThread { "Raclette disque" };
    std::unique_ptr<ShowGraph>     graph;
    juce::AudioProcessorPlayer     player;
    MidiControl                    midiControl;
    PortRouter                     portRouter;
    std::map<juce::String, std::unique_ptr<juce::MidiOutput>> midiOutputs;   // nom de l'appareil -> sortie ouverte
    bool isShutDown = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};
