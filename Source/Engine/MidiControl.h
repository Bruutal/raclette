#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>

/**
    Contrôle MIDI des paramètres (MIDI learn).

    Reçoit les messages de toutes les entrées MIDI actives, directement sur le
    thread MIDI (sans passer par l'interface : aucune latence ajoutée), en
    connaissant le port d'origine. Chaque Control Change est :
      - mémorisé comme « dernier CC reçu » (pour la boîte de dialogue de learn) ;
      - appliqué aux paramètres assignés.

    La table des assignations est remplacée en bloc par le thread de l'interface
    (setMappings) sous un SpinLock très court ; le thread MIDI tient ce même
    verrou pendant qu'il l'applique. Une fois setMappings revenu, plus aucun
    pointeur de l'ancienne table n'est utilisé : la node correspondante peut
    être retirée du graphe sans risque.
*/
class MidiControl : public juce::MidiInputCallback
{
public:
    struct Mapping
    {
        juce::AudioProcessorParameter* parameter = nullptr;
        juce::String device;            // vide = tous les ports
        int channel = 0;                // 0 = tous
        int cc = 0;
        float min = 0.0f, max = 1.0f;
        bool toggle = false;
    };

    struct LastCC
    {
        juce::String device;
        int channel = 0, cc = 0, value = 0;
    };

    void setMappings (std::vector<Mapping> newMappings)
    {
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            std::swap (mappings, newMappings);
        }
        // l'ancienne table est détruite ici, hors verrou, sur le thread de l'interface
    }

    /** Rappel des snapshots par Program Change : PC n -> snapshot n (PC 0 = 1er snapshot ;
        LiveStage affiche les valeurs MIDI brutes, 0 à 127). La demande est déposée dans
        `target`, que le graphe consomme au bloc suivant. */
    void setProgramChangeRecall (bool enabled, int channel, const juce::String& device, std::atomic<int>* target)
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        pcEnabled = enabled;
        pcChannel = channel;
        pcDevice = device;
        pcTarget = target;
    }

    /** Compteur incrémenté à chaque CC reçu : la boîte de learn le surveille. */
    int getCounter() const noexcept         { return counter.load(); }

    LastCC getLastCC() const
    {
        const juce::SpinLock::ScopedLockType sl (lastLock);
        return last;
    }

    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override
    {
        if (message.isProgramChange())
        {
            auto device = source != nullptr ? source->getName() : juce::String();
            const juce::SpinLock::ScopedLockType sl (lock);

            if (pcEnabled && pcTarget != nullptr
                 && (pcChannel == 0 || pcChannel == message.getChannel())
                 && (pcDevice.isEmpty() || pcDevice == device))
                pcTarget->store (message.getProgramChangeNumber());

            return;
        }

        if (! message.isController())
            return;

        auto device  = source != nullptr ? source->getName() : juce::String();
        auto channel = message.getChannel();
        auto cc      = message.getControllerNumber();
        auto value   = message.getControllerValue();

        {
            const juce::SpinLock::ScopedLockType sl (lastLock);
            last = { device, channel, cc, value };
        }

        ++counter;

        const juce::SpinLock::ScopedLockType sl (lock);

        for (auto& m : mappings)
        {
            if (m.parameter == nullptr || m.cc != cc
                 || (m.channel != 0 && m.channel != channel)
                 || (m.device.isNotEmpty() && m.device != device))
                continue;

            float target;

            if (m.toggle)
            {
                if (value < 64)
                    continue;   // seul l'appui (valeur haute) compte

                target = m.parameter->getValue() > (m.min + m.max) * 0.5f ? m.min : m.max;
            }
            else
            {
                target = m.min + (m.max - m.min) * (float) value / 127.0f;
            }

            m.parameter->setValueNotifyingHost (target);
        }
    }

private:
    juce::SpinLock lock, lastLock;
    std::vector<Mapping> mappings;
    LastCC last;
    std::atomic<int> counter { 0 };

    bool pcEnabled = false;
    int pcChannel = 0;
    juce::String pcDevice;
    std::atomic<int>* pcTarget = nullptr;
};
