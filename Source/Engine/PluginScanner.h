#pragma once

/*
    Scan des plugins hors processus.

    Chaque fichier de plugin est examiné par une copie de LiveStage lancée en arrière-plan
    (« LiveStage --scan », sans fenêtre). Si un plugin plante, gèle ou affiche une erreur
    pendant son examen, seule cette copie en pâtit : elle est relancée pour le plugin
    suivant, et le plugin fautif est mis sur liste noire. L'application principale ne
    charge un plugin que lorsqu'on l'ajoute au rack.

    Le scanner est branché sur la KnownPluginList (AudioEngine) : la fenêtre de scan
    standard de JUCE (onglet Plugins) l'utilise sans rien changer.
*/

#include <juce_audio_processors/juce_audio_processors.h>
#include <condition_variable>
#include <mutex>

namespace ls::scanning
{
    /** Identifiant passé en ligne de commande au processus de scan. */
    inline const char* const processId = "livestage-plugin-scanner";

    /** Durée maximale d'examen d'un fichier : au-delà, le plugin est considéré comme gelé. */
    constexpr int scanTimeoutMs = 60000;

    //==========================================================================
    /** Côté processus de scan : reçoit « format + fichier », renvoie les descriptions trouvées. */
    class ScannerWorker : public juce::ChildProcessWorker,
                          private juce::AsyncUpdater
    {
    public:
        ScannerWorker()
        {
            juce::addDefaultFormatsToManager (formatManager);
        }

        ~ScannerWorker() override
        {
            cancelPendingUpdate();
        }

        void handleMessageFromCoordinator (const juce::MemoryBlock& message) override
        {
            {
                const juce::ScopedLock lock (pendingLock);
                pending.add (message.toString());
            }

            triggerAsyncUpdate();   // l'examen se fait sur le thread des messages (exigé par VST3 / AU)
        }

        void handleConnectionLost() override
        {
            // L'application principale est partie (ou a abandonné ce scan) : on s'arrête.
            juce::MessageManager::callAsync ([] { juce::JUCEApplicationBase::quit(); });
        }

    private:
        void handleAsyncUpdate() override
        {
            juce::StringArray requests;
            {
                const juce::ScopedLock lock (pendingLock);
                requests.swapWith (pending);
            }

            for (auto& request : requests)
            {
                juce::XmlElement reply ("RESULT");

                if (auto xml = juce::parseXML (request))
                {
                    auto formatName = xml->getStringAttribute ("format");
                    auto identifier = xml->getStringAttribute ("identifier");

                    for (auto* format : formatManager.getFormats())
                    {
                        if (format->getName() != formatName)
                            continue;

                        juce::OwnedArray<juce::PluginDescription> found;
                        format->findAllTypesForFile (found, identifier);

                        for (auto* description : found)
                            reply.addChildElement (description->createXml().release());
                    }
                }

                auto text = reply.toString();
                sendMessageToCoordinator (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()));
            }
        }

        juce::AudioPluginFormatManager formatManager;
        juce::CriticalSection pendingLock;
        juce::StringArray pending;
    };

    //==========================================================================
    /** Côté application : examine chaque fichier dans le processus de scan. */
    class OutOfProcessScanner : public juce::KnownPluginList::CustomScanner
    {
    public:
        bool findPluginTypesFor (juce::AudioPluginFormat& format,
                                 juce::OwnedArray<juce::PluginDescription>& result,
                                 const juce::String& fileOrIdentifier) override
        {
            const std::lock_guard<std::mutex> guard (scanMutex);   // un fichier à la fois

            if (coordinator == nullptr)
            {
                coordinator = std::make_unique<Coordinator>();

                if (! coordinator->start())
                {
                    // Impossible de lancer le processus de scan : examen dans l'application.
                    coordinator = nullptr;
                    format.findAllTypesForFile (result, fileOrIdentifier);
                    return true;
                }
            }

            juce::XmlElement request ("SCAN");
            request.setAttribute ("format", format.getName());
            request.setAttribute ("identifier", fileOrIdentifier);
            auto text = request.toString();

            coordinator->clear();

            if (! coordinator->send (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8())))
            {
                coordinator = nullptr;   // processus perdu : relancé au fichier suivant
                return false;
            }

            auto started = juce::Time::getMillisecondCounter();

            while (! shouldExit())
            {
                std::unique_ptr<juce::XmlElement> reply;
                auto outcome = coordinator->wait (50, reply);

                if (outcome == Coordinator::Outcome::gotResult)
                {
                    if (reply != nullptr)
                        for (auto* child : reply->getChildIterator())
                        {
                            auto description = std::make_unique<juce::PluginDescription>();
                            if (description->loadFromXml (*child))
                                result.add (description.release());
                        }

                    return true;
                }

                if (outcome == Coordinator::Outcome::connectionLost
                     || juce::Time::getMillisecondCounter() - started > (juce::uint32) scanTimeoutMs)
                {
                    // Le plugin a planté ou gelé le processus de scan : liste noire.
                    coordinator = nullptr;
                    return false;
                }
            }

            return true;   // scan annulé
        }

    private:
        class Coordinator : public juce::ChildProcessCoordinator
        {
        public:
            enum class Outcome { waiting, gotResult, connectionLost };

            ~Coordinator() override   { killWorkerProcess(); }

            bool start()
            {
                return launchWorkerProcess (juce::File::getSpecialLocation (juce::File::currentExecutableFile),
                                            processId, 0, 0);
            }

            bool send (const juce::MemoryBlock& message)   { return sendMessageToWorker (message); }

            void clear()
            {
                const std::lock_guard<std::mutex> lock (mutex);
                reply = nullptr;
                gotReply = false;
            }

            Outcome wait (int milliseconds, std::unique_ptr<juce::XmlElement>& out)
            {
                std::unique_lock<std::mutex> lock (mutex);
                condition.wait_for (lock, std::chrono::milliseconds (milliseconds), [this] { return gotReply || lost; });

                if (gotReply)
                {
                    out = std::move (reply);
                    gotReply = false;
                    return Outcome::gotResult;
                }

                return lost ? Outcome::connectionLost : Outcome::waiting;
            }

        private:
            void handleMessageFromWorker (const juce::MemoryBlock& message) override
            {
                const std::lock_guard<std::mutex> lock (mutex);
                reply = juce::parseXML (message.toString());
                gotReply = true;
                condition.notify_all();
            }

            void handleConnectionLost() override
            {
                const std::lock_guard<std::mutex> lock (mutex);
                lost = true;
                condition.notify_all();
            }

            std::mutex mutex;
            std::condition_variable condition;
            std::unique_ptr<juce::XmlElement> reply;
            bool gotReply = false, lost = false;
        };

        std::mutex scanMutex;
        std::unique_ptr<Coordinator> coordinator;
    };
}
