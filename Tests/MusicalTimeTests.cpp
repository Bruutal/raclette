// Tests du calcul musical, sans dépendance externe.
// Compilés par CMake (cible LiveStageTests) et lancés avec ctest.

#include "Model/MusicalTime.h"
#include "Engine/TransportLogic.h"

#include <cmath>
#include <cstdio>

using namespace ls::musical;

static int failures = 0;

static void check (bool condition, const char* what, int line)
{
    if (! condition)
    {
        std::printf ("ÉCHEC ligne %d : %s\n", line, what);
        ++failures;
    }
}

#define CHECK(cond) check ((cond), #cond, __LINE__)

static bool near (double a, double b) { return std::abs (a - b) < 1.0e-6; }

int main()
{
    // --- Signature unique ---------------------------------------------------
    {
        SongTimeline t ({ { 0, 4, 4 } }, 8);
        CHECK (near (t.barToBeat (0), 0.0));
        CHECK (near (t.barToBeat (3), 12.0));
        CHECK (near (t.lengthInBeats(), 32.0));

        auto bb = t.beatToBarBeat (13.5);
        CHECK (bb.bar == 3 && near (bb.beat, 1.5));
    }

    // --- Changement de signature : 4 mesures en 4/4, puis 3/4 ----------------
    {
        SongTimeline t ({ { 0, 4, 4 }, { 4, 3, 4 } }, 8);
        CHECK (near (t.barToBeat (4), 16.0));
        CHECK (near (t.barToBeat (6), 22.0));
        CHECK (near (t.lengthInBeats(), 28.0));
        CHECK (t.timeSigAtBar (3).numerator == 4);
        CHECK (t.timeSigAtBar (5).numerator == 3);
        CHECK (near (t.beatsPerBarAt (2), 4.0) && near (t.beatsPerBarAt (6), 3.0));

        auto a = t.beatToBarBeat (17.5);
        CHECK (a.bar == 4 && near (a.beat, 1.5));

        auto b = t.beatToBarBeat (15.999);
        CHECK (b.bar == 3 && b.beat > 3.9);

        auto c = t.beatToBarBeat (16.0);       // pile sur la frontière
        CHECK (c.bar == 4 && near (c.beat, 0.0));
    }

    // --- Convention : temps = noire ------------------------------------------
    {
        CHECK (near (beatsPerBar ({ 0, 7, 8 }), 3.5));
        CHECK (near (beatsPerBar ({ 0, 6, 8 }), 3.0));
        CHECK (near (beatsPerBar ({ 0, 5, 4 }), 5.0));

        // 2 mesures de 4/4, puis 7/8 : la 3e mesure commence à 8, la 4e à 11.5
        SongTimeline t ({ { 0, 4, 4 }, { 2, 7, 8 } }, 6);
        CHECK (near (t.barToBeat (3), 11.5));
        CHECK (near (t.snapToPulse (11.3), 11.5));       // début de mesure 4
        CHECK (near (t.snapToPulse (9.2), 9.0));         // croche de la mesure 3

        // Pulsations : croches en 7/8, accent en début de mesure
        std::vector<double> pulses; std::vector<bool> accents;
        t.forEachPulse (7.0, 12.0, [&] (double b, bool a) { pulses.push_back (b); accents.push_back (a); });
        // 7 (4/4, temps 4) | 8, 8.5 ... 11 (7 croches) | 11.5 (nouvelle mesure)
        CHECK (pulses.size() == 1 + 7 + 1);
        CHECK (near (pulses[0], 7.0) && ! accents[0]);
        CHECK (near (pulses[1], 8.0) && accents[1]);
        CHECK (near (pulses[7], 11.0) && ! accents[7]);
        CHECK (near (pulses[8], 11.5) && accents[8]);
    }

    // --- Signatures dans le désordre, doublons, absence de mesure 0 ----------
    {
        SongTimeline t ({ { 2, 3, 4 }, { 2, 5, 4 } }, 4);
        CHECK (t.getTimeSigs().size() == 2);
        CHECK (t.timeSigAtBar (0).numerator == 4);    // 4/4 ajouté par défaut
        CHECK (t.timeSigAtBar (2).numerator == 5);    // le dernier doublon l'emporte
    }

    // --- Conversion temps <-> secondes ------------------------------------
    {
        std::vector<TempoPoint> pts { { 0.0, 120.0 } };
        CHECK (near (beatToSeconds (pts, 4.0), 2.0));
        CHECK (near (secondsToBeat (pts, 2.0), 4.0));

        // 8 temps à 120 (4 s), puis 140 BPM
        std::vector<TempoPoint> change { { 0.0, 120.0 }, { 8.0, 140.0 } };
        CHECK (near (beatToSeconds (change, 8.0), 4.0));
        CHECK (near (beatToSeconds (change, 15.0), 4.0 + 7 * 60.0 / 140.0));
        CHECK (near (secondsToBeat (change, 3.0), 6.0));
        CHECK (near (secondsToBeat (change, 4.0 + 3.0), 8.0 + 3.0 * 140.0 / 60.0));

        for (double b : { 0.0, 3.3, 8.0, 12.75, 40.0 })
            CHECK (near (secondsToBeat (change, beatToSeconds (change, b)), b));
    }

    // --- Tempo progressif (rampe) -------------------------------------------
    {
        // 120 -> 180 BPM en rampe sur 8 temps, puis 180 constant
        std::vector<TempoPoint> ramp { { 0.0, 120.0, true }, { 8.0, 180.0, false } };

        // Intégrale exacte : 60/k . ln(180/120), avec k = 60/8 = 7.5
        auto expected = 60.0 / 7.5 * std::log (180.0 / 120.0);
        CHECK (near (beatToSeconds (ramp, 8.0), expected));

        // Plus court qu'à 120 constant (4 s), plus long qu'à 180 constant (2.67 s)
        CHECK (beatToSeconds (ramp, 8.0) < 4.0 && beatToSeconds (ramp, 8.0) > 8.0 * 60.0 / 180.0);

        CHECK (near (tempoAt (ramp, 4.0), 150.0));
        CHECK (near (tempoAt (ramp, 20.0), 180.0));
        CHECK (near (beatToSeconds (ramp, 10.0), expected + 2.0 * 60.0 / 180.0));

        for (double b : { 0.0, 1.0, 3.7, 8.0, 9.5, 30.0 })
            CHECK (near (secondsToBeat (ramp, beatToSeconds (ramp, b)), b));

        // Ralentissement
        std::vector<TempoPoint> rit { { 0.0, 140.0, true }, { 4.0, 70.0, false } };
        for (double b : { 0.5, 2.0, 4.0, 6.0 })
            CHECK (near (secondsToBeat (rit, beatToSeconds (rit, b)), b));

        // Rampe vers un tempo identique : identique au tempo constant
        std::vector<TempoPoint> flat { { 0.0, 100.0, true }, { 4.0, 100.0, false } };
        CHECK (near (beatToSeconds (flat, 4.0), 2.4));
    }

    // --- Transport : enchaînement, boucle, arrêt à l'échantillon -------------
    {
        using namespace ls::transport;
        Segment seg[8];

        // A (1 s) enchaîne sur B (2 s, boucle) ; C (0.5 s, stop) isolé
        std::vector<EntryTiming> entries { { 1.0, endNextSong, 1 }, { 2.0, endLoop, 2 }, { 0.5, endStop, -1 } };

        State st { true, 0, 0.9 };
        auto n = advance (st, entries, 300, 1000.0, seg, 8);
        CHECK (n == 2);
        CHECK (seg[0].entry == 0 && seg[0].startSample == 0 && seg[0].numSamples == 100);
        CHECK (seg[1].entry == 1 && seg[1].startSample == 100 && seg[1].numSamples == 200);
        CHECK (near (seg[1].startSeconds, 0.0));
        CHECK (st.playing && st.entry == 1 && near (st.seconds, 0.2));

        // Boucle sur B
        st = { true, 1, 1.95 };
        n = advance (st, entries, 100, 1000.0, seg, 8);
        CHECK (n == 2 && seg[0].numSamples == 50 && seg[1].entry == 1 && near (seg[1].startSeconds, 0.0));
        CHECK (near (st.seconds, 0.05));

        // Arrêt exact en fin de C
        st = { true, 2, 0.45 };
        n = advance (st, entries, 128, 1000.0, seg, 8);
        CHECK (n == 1 && seg[0].numSamples == 50);
        CHECK (! st.playing && near (st.seconds, 0.5));

        // A enchaînant sur rien (dernière entrée) : arrêt
        std::vector<EntryTiming> single { { 1.0, endNextSong, -1 } };
        st = { true, 0, 0.99 };
        n = advance (st, single, 64, 1000.0, seg, 8);
        CHECK (n == 1 && ! st.playing);

        // Arrêté : aucun segment ; setlist vide : remise à zéro
        st = { false, 0, 0.3 };
        CHECK (advance (st, entries, 64, 1000.0, seg, 8) == 0 && near (st.seconds, 0.3));
        st = { true, 3, 0.3 };
        CHECK (advance (st, {}, 64, 1000.0, seg, 8) == 0 && ! st.playing && st.entry == 0);

        // Fréquence non entière : la somme des segments couvre tout le bloc
        st = { true, 0, 0.99 };
        n = advance (st, entries, 512, 44100.0, seg, 8);
        int total = 0;
        for (int i = 0; i < n; ++i) total += seg[i].numSamples;
        CHECK (total == 512);

        // --- Boucles de partie et sorties en attente ---------------------------
        // D (4 s, boucle de chanson, partie 1 en boucle de 1 à 2 s) enchaîne sur E (1 s)
        std::vector<EntryTiming> looped { { 4.0, endLoop, 1, { { 1, 1.0, 2.0 } } }, { 1.0, endStop, -1 } };

        // La partie boucle sur elle-même
        st = { true, 0, 1.95 };
        n = advance (st, looped, 100, 1000.0, seg, 8);
        CHECK (n == 2 && seg[0].numSamples == 50 && near (seg[1].startSeconds, 1.0));
        CHECK (st.playing && near (st.seconds, 1.05));

        // Sortie de la partie en attente : la lecture continue après elle
        st = { true, 0, 1.95, pendingExit, 1 };
        n = advance (st, looped, 100, 1000.0, seg, 8);
        CHECK (n == 2 && near (seg[1].startSeconds, 2.0) && near (st.seconds, 2.05) && st.pending == pendingNone);

        // Arrêt en fin de tour de la partie
        st = { true, 0, 1.95, pendingStop, 1 };
        n = advance (st, looped, 100, 1000.0, seg, 8);
        CHECK (n == 1 && seg[0].numSamples == 50 && ! st.playing && near (st.seconds, 2.0));

        // Sortie de la chanson en attente : la partie laisse passer, puis enchaînement sur E
        st = { true, 0, 1.95, pendingExit, -1 };
        n = advance (st, looped, 100, 1000.0, seg, 8);
        CHECK (n == 2 && near (seg[1].startSeconds, 2.0) && near (st.seconds, 2.05) && st.pending == pendingExit);
        st.seconds = 3.95;
        n = advance (st, looped, 100, 1000.0, seg, 8);
        CHECK (n == 2 && seg[1].entry == 1 && st.entry == 1 && near (st.seconds, 0.05) && st.pending == pendingNone);

        // Arrêt en fin de tour de la chanson
        st = { true, 0, 3.95, pendingStop, -1 };
        n = advance (st, looped, 100, 1000.0, seg, 8);
        CHECK (n == 1 && ! st.playing && near (st.seconds, 4.0));

        // Sans demande : la chanson boucle
        st = { true, 0, 3.95 };
        n = advance (st, looped, 100, 1000.0, seg, 8);
        CHECK (n == 2 && st.entry == 0 && near (st.seconds, 0.05));
    }

    // --- Parties ------------------------------------------------------------
    {
        std::vector<int> parts { 0, 4, 8, 12 };
        CHECK (partIndexAtBar (parts, 0) == 0);
        CHECK (partIndexAtBar (parts, 5) == 1);
        CHECK (partIndexAtBar (parts, 30) == 3);
        CHECK (partIndexAtBar ({ 2, 6 }, 1) == -1);
    }

    if (failures == 0)
        std::printf ("Tous les tests sont passés.\n");

    return failures == 0 ? 0 : 1;
}
