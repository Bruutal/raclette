#pragma once

/*
    Logique du transport, en C++ pur (testée dans Tests/MusicalTimeTests.cpp).

    Le transport ne connaît pas de « timeline globale » : il joue une entrée de
    setlist à la fois, avec une position en secondes depuis le début de la
    chanson. Chaque bloc audio est découpé en segments aux frontières de
    chanson et de partie en boucle, ce qui rend la boucle, l'enchaînement et
    l'arrêt exacts à l'échantillon près, sans intervention du thread de l'interface.

    Boucles :
      - une chanson boucle si son action de fin est endLoop ;
      - une partie en boucle (PartLoop) revient à son début quand la lecture
        atteint sa fin ;
      - une sortie de boucle « à la fin du tour » est une demande en attente
        (State::pending), exécutée à la prochaine frontière de la boucle visée :
        pendingPart >= 0 vise la boucle de cette partie, -1 celle de la chanson
        (les parties en boucle laissent alors passer la lecture).
      Toute autre décision (sortie immédiate, double appui) revient à l'interface.

    Aucune allocation : utilisable sur le thread audio.
*/

#include <algorithm>
#include <cmath>
#include <vector>

namespace ls::transport
{
    // Mêmes valeurs que ls::EndAction
    enum EndActionValue { endStop = 0, endNextSong = 1, endLoop = 2 };

    // Sortie de boucle en attente
    enum PendingValue { pendingNone = 0, pendingExit = 1, pendingStop = 2 };

    struct PartLoop
    {
        int part = -1;              // indice de la partie dans la chanson
        double start = 0.0, end = 0.0;   // secondes depuis le début de la chanson
    };

    struct EntryTiming
    {
        double lengthSeconds = 0.0;
        int endAction = endStop;
        int next = -1;              // entrée suivante de la setlist, -1 si dernière
        std::vector<PartLoop> partLoops;   // parties en boucle, triées, dans la chanson
    };

    struct State
    {
        bool playing = false;
        int entry = 0;
        double seconds = 0.0;       // position dans la chanson de l'entrée courante
        int pending = pendingNone;  // sortie de boucle demandée, exécutée à la fin du tour
        int pendingPart = -1;       // boucle visée : partie, ou -1 pour la chanson

        void clearPending() noexcept     { pending = pendingNone; pendingPart = -1; }
    };

    struct Segment
    {
        int entry = 0;
        double startSeconds = 0.0;  // position dans la chanson au début du segment
        int startSample = 0;        // position dans le bloc
        int numSamples = 0;
    };

    constexpr double positionEpsilon = 1.0e-9;

    /** Partie en boucle qui contient la position, nullptr sinon. */
    inline const PartLoop* partLoopAt (const EntryTiming& entry, double seconds)
    {
        for (auto& loop : entry.partLoops)
            if (seconds >= loop.start - positionEpsilon && seconds < loop.end - positionEpsilon)
                return &loop;

        return nullptr;
    }

    /** Fait avancer le transport d'un bloc. Remplit `out` (au plus maxSegments)
        et renvoie le nombre de segments. Si le transport est arrêté, renvoie 0. */
    inline int advance (State& state, const std::vector<EntryTiming>& entries,
                        int numSamples, double sampleRate, Segment* out, int maxSegments)
    {
        if (entries.empty() || sampleRate <= 0.0)
        {
            state.playing = false;
            state.entry = 0;
            state.seconds = 0.0;
            state.clearPending();
            return 0;
        }

        state.entry = std::clamp (state.entry, 0, (int) entries.size() - 1);

        if (! state.playing)
            return 0;

        constexpr double eps = positionEpsilon;
        int count = 0, offset = 0, remaining = numSamples, steps = 0;

        // Les limites (segments, tours de boucle) protègent contre une boucle de longueur nulle.
        while (remaining > 0 && count < maxSegments && ++steps < 4 * maxSegments + 8)
        {
            auto& entry = entries[(size_t) state.entry];
            auto* loop = partLoopAt (entry, state.seconds);
            auto limit = loop != nullptr ? std::min (loop->end, entry.lengthSeconds) : entry.lengthSeconds;
            auto available = limit - state.seconds;
            auto take = available > eps ? (int) std::min<double> (remaining, std::ceil (available * sampleRate - eps)) : 0;

            if (take > 0)
            {
                out[count++] = { state.entry, state.seconds, offset, take };
                state.seconds += take / sampleRate;
                offset    += take;
                remaining -= take;
            }

            if (state.seconds < limit - eps)
                continue;

            // Fin d'une partie en boucle
            if (loop != nullptr)
            {
                if (state.pending != pendingNone && state.pendingPart == loop->part)
                {
                    auto action = state.pending;
                    state.clearPending();

                    if (action == pendingStop)
                    {
                        state.playing = false;
                        state.seconds = limit;
                        break;
                    }
                    // Sortie : la lecture continue après la partie.
                }
                else if (! (state.pending != pendingNone && state.pendingPart < 0))
                {
                    state.seconds = loop->start;   // nouveau tour
                    continue;
                }
                // (sortie de la chanson en attente : la boucle de partie laisse passer)

                if (state.seconds < entry.lengthSeconds - eps)
                    continue;
            }

            // Fin de chanson : l'action se déclenche à l'échantillon exact.
            if (entry.endAction == endLoop)
            {
                if (state.pending != pendingNone && state.pendingPart < 0)
                {
                    auto action = state.pending;
                    state.clearPending();

                    if (action == pendingExit && entry.next >= 0)
                    {
                        state.entry = entry.next;
                        state.seconds = 0.0;
                    }
                    else
                    {
                        state.playing = false;
                        state.seconds = entry.lengthSeconds;
                        break;
                    }
                }
                else
                {
                    state.seconds = 0.0;
                }
            }
            else if (entry.endAction == endNextSong && entry.next >= 0)
            {
                state.entry = entry.next;
                state.seconds = 0.0;
                state.clearPending();
            }
            else
            {
                state.playing = false;
                state.seconds = entry.lengthSeconds;
                state.clearPending();
                break;
            }
        }

        return count;
    }
}
