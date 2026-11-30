#pragma once

/*
    Enregistrement : écriture de fichiers WAV depuis le thread audio, sans jamais le bloquer.

      - Le thread audio dépose les échantillons dans une file circulaire (sans verrou bloquant).
      - Un thread d'écriture (TimeSliceThread) les vide vers le disque, en WAV PCM 24 bits.
      - À la fermeture, le reste est écrit et l'en-tête WAV complété.

    Une prise (« take ») qui suit le transport (pistes de la timeline) mémorise la position
    de la chanson de son premier échantillon, et s'arrête d'elle-même au premier saut (boucle,
    changement de chanson, déplacement de la tête de lecture) : ShowEngine la termine alors.
*/

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_events/juce_events.h>

namespace ls::recording
{
    //==========================================================================
    /** Position d'une prise qui suit le transport (thread audio ; lue par l'interface). */
    class TakePosition
    {
    public:
        /** Faut-il enregistrer ce segment ? Faux après le premier saut. */
        bool advance (int entry, double seconds, int numSamples, double sampleRate) noexcept
        {
            if (ended.load())
                return false;

            if (! started.load())
            {
                startEntry = entry;
                startSeconds = seconds;
                lastEntry = entry;
                started = true;
            }
            else if (entry != lastEntry || std::abs (seconds - expected) > 2.0 / sampleRate)
            {
                ended = true;   // saut : la prise s'arrête là
                return false;
            }

            expected = seconds + numSamples / sampleRate;
            endSeconds = expected;
            return true;
        }

        bool hasStarted() const noexcept        { return started.load(); }
        bool hasEnded() const noexcept          { return ended.load(); }
        int  getStartEntry() const noexcept     { return startEntry.load(); }
        double getStartSeconds() const noexcept { return startSeconds.load(); }
        double getEndSeconds() const noexcept   { return endSeconds.load(); }

    private:
        std::atomic<bool> started { false }, ended { false };
        std::atomic<int> startEntry { -1 };
        std::atomic<double> startSeconds { 0.0 }, endSeconds { 0.0 };
        int lastEntry = -1;
        double expected = 0.0;
    };

    //==========================================================================
    /** Fichier WAV 24 bits écrit au fil de l'eau. */
    class TakeWriter : private juce::TimeSliceClient
    {
    public:
        explicit TakeWriter (juce::TimeSliceThread& writeThread) : thread (writeThread) {}
        ~TakeWriter() override   { close(); }

        // --- Thread de l'interface ----------------------------------------------------
        /** append : à la suite d'un fichier déjà écrit par une prise précédente (même format). */
        bool open (const juce::File& destination, double rate, int channels, double secondsOfBuffer = 10.0, bool append = false)
        {
            close();

            file = destination;
            sampleRate = rate;
            numChannels = juce::jlimit (1, 2, channels);

            if (file.getParentDirectory().createDirectory().failed())
                return false;

            stream = file.createOutputStream();
            if (stream == nullptr || ! stream->openedOk())
            {
                stream = nullptr;
                return false;
            }

            auto existing = append ? juce::jmax ((juce::int64) 0, file.getSize() - headerSize) : (juce::int64) 0;

            if (existing > 0)
            {
                // À la suite : l'en-tête sera réécrit à la fermeture.
                bytesOnDisk = existing - existing % (numChannels * 3);
                stream->setPosition (headerSize + bytesOnDisk);
            }
            else
            {
                stream->setPosition (0);
                stream->truncate();
                writeHeader (0);
                bytesOnDisk = 0;
            }

            framesBefore = bytesOnDisk / (numChannels * 3);
            samplesWritten = 0;
            dropped = 0;

            auto capacity = juce::jmax (4096, (int) (rate * secondsOfBuffer));
            ring.setSize (numChannels, capacity);
            fifo.setTotalSize (capacity);
            fifo.reset();
            scratch.allocate ((size_t) chunkFrames * (size_t) numChannels * 3, true);

            {
                const juce::SpinLock::ScopedLockType lock (audioLock);
                accepting = true;
            }

            thread.addTimeSliceClient (this);
            return true;
        }

        /** Écrit ce qui reste, complète l'en-tête et ferme le fichier. */
        void close()
        {
            {
                const juce::SpinLock::ScopedLockType lock (audioLock);   // attend la fin d'une écriture en cours
                accepting = false;
            }

            if (stream == nullptr)
                return;

            thread.removeTimeSliceClient (this);
            drain();

            stream->setPosition (0);
            writeHeader (bytesOnDisk);
            stream->flush();
            stream = nullptr;
        }

        /** Ferme et supprime le fichier (prise vide). */
        void discard()
        {
            close();
            file.deleteFile();
        }

        // --- Thread audio ---------------------------------------------------------------
        /** Ajoute des échantillons (canaux manquants : copie du premier). */
        void write (const juce::AudioBuffer<float>& source, int startSample, int numSamples) noexcept
        {
            const juce::SpinLock::ScopedTryLockType lock (audioLock);
            if (! lock.isLocked() || ! accepting || source.getNumChannels() == 0)
                return;

            int start1, size1, start2, size2;
            fifo.prepareToWrite (numSamples, start1, size1, start2, size2);

            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto sourceChannel = juce::jmin (ch, source.getNumChannels() - 1);
                if (size1 > 0) ring.copyFrom (ch, start1, source, sourceChannel, startSample, size1);
                if (size2 > 0) ring.copyFrom (ch, start2, source, sourceChannel, startSample + size1, size2);
            }

            fifo.finishedWrite (size1 + size2);
            samplesWritten += size1 + size2;

            if (size1 + size2 < numSamples)
                dropped += numSamples - (size1 + size2);   // disque trop lent : signalé à la fin
        }

        // --- Informations -------------------------------------------------------------
        TakePosition position;   // pour les prises qui suivent le transport

        const juce::File& getFile() const noexcept     { return file; }
        double getSampleRate() const noexcept          { return sampleRate; }
        int    getNumChannels() const noexcept         { return numChannels; }
        juce::int64 getNumSamples() const noexcept     { return samplesWritten.load(); }
        juce::int64 getFramesBefore() const noexcept   { return framesBefore; }   // déjà dans le fichier à l'ouverture
        int    getDroppedSamples() const noexcept      { return dropped.load(); }
        bool   isOpen() const noexcept                 { return stream != nullptr; }

    private:
        static constexpr int chunkFrames = 4096;
        static constexpr juce::int64 headerSize = 44;

        int useTimeSlice() override
        {
            drain();
            return 20;   // ms avant le prochain passage
        }

        void drain()
        {
            if (stream == nullptr)
                return;

            for (;;)
            {
                auto ready = juce::jmin (fifo.getNumReady(), chunkFrames);
                if (ready <= 0)
                    break;

                int start1, size1, start2, size2;
                fifo.prepareToRead (ready, start1, size1, start2, size2);

                auto* out = reinterpret_cast<juce::uint8*> (scratch.get());
                int frame = 0;

                auto convert = [&] (int start, int size)
                {
                    for (int i = 0; i < size; ++i, ++frame)
                        for (int ch = 0; ch < numChannels; ++ch)
                        {
                            auto v = juce::jlimit (-1.0f, 1.0f, ring.getSample (ch, start + i));
                            auto s = (int) std::lrint (v * 8388607.0f);
                            auto* p = out + ((size_t) frame * (size_t) numChannels + (size_t) ch) * 3;
                            p[0] = (juce::uint8) (s & 0xff);
                            p[1] = (juce::uint8) ((s >> 8) & 0xff);
                            p[2] = (juce::uint8) ((s >> 16) & 0xff);
                        }
                };

                convert (start1, size1);
                convert (start2, size2);
                fifo.finishedRead (size1 + size2);

                auto bytes = (size_t) (size1 + size2) * (size_t) numChannels * 3;
                stream->write (out, bytes);
                bytesOnDisk += (juce::int64) bytes;
            }
        }

        void writeHeader (juce::int64 dataBytes)
        {
            auto data = (juce::uint32) juce::jmin ((juce::int64) 0xffffffd0, dataBytes);
            auto blockAlign = (juce::uint16) (numChannels * 3);

            stream->write ("RIFF", 4);
            stream->writeInt ((int) (36 + data));
            stream->write ("WAVEfmt ", 8);
            stream->writeInt (16);
            stream->writeShort (1);                                   // PCM
            stream->writeShort ((short) numChannels);
            stream->writeInt ((int) sampleRate);
            stream->writeInt ((int) sampleRate * blockAlign);
            stream->writeShort ((short) blockAlign);
            stream->writeShort (24);
            stream->write ("data", 4);
            stream->writeInt ((int) data);
        }

        juce::TimeSliceThread& thread;
        juce::File file;
        std::unique_ptr<juce::FileOutputStream> stream;
        double sampleRate = 48000.0;
        int numChannels = 1;

        juce::AbstractFifo fifo { 1 };
        juce::AudioBuffer<float> ring;
        juce::HeapBlock<char> scratch;
        juce::int64 bytesOnDisk = 0, framesBefore = 0;

        juce::SpinLock audioLock;
        bool accepting = false;
        std::atomic<juce::int64> samplesWritten { 0 };
        std::atomic<int> dropped { 0 };

        JUCE_DECLARE_NON_COPYABLE (TakeWriter)
    };

    //==========================================================================
    /** Message MIDI daté en échantillons (enregistreur multipiste : piste MIDI d'une session). */
    struct MidiEventAt
    {
        juce::int64 frame = 0;
        juce::uint8 bytes[3] {};
        int size = 0;
        int track = 0;     // entrée MIDI de l'enregistreur (0 : la 1re)
    };

    //==========================================================================
    /** Prise MIDI : messages reçus pendant la lecture, avec leur position dans la chanson. */
    class MidiTake
    {
    public:
        struct Event
        {
            double seconds = 0.0;
            juce::uint8 bytes[3] {};
            int size = 0;
        };

        MidiTake()   { events.resize (capacity); }

        // Thread audio
        void add (double seconds, const juce::MidiMessage& message) noexcept
        {
            if (message.getRawDataSize() > 3 || message.getRawDataSize() < 1)
                return;

            fifo.write (1).forEach ([&] (int index)
            {
                auto& e = events[(size_t) index];
                e.seconds = seconds;
                e.size = message.getRawDataSize();
                std::memcpy (e.bytes, message.getRawData(), (size_t) e.size);
            });
        }

        // Thread de l'interface : récupère les messages arrivés
        void collect()
        {
            fifo.read (fifo.getNumReady()).forEach ([this] (int index) { received.push_back (events[(size_t) index]); });
        }

        TakePosition position;
        std::vector<Event> received;    // interface seulement

    private:
        static constexpr int capacity = 8192;
        juce::AbstractFifo fifo { capacity };
        std::vector<Event> events;
    };
}
