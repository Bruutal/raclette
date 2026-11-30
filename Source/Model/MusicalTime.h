#pragma once

/*
    Calculs de temps musical, en C++ pur (aucune dépendance JUCE),
    pour pouvoir être testés indépendamment (voir Tests/MusicalTimeTests.cpp).

    Conventions :
      - les mesures sont indexées à partir de 0 en interne (affichées à partir de 1) ;
      - un « temps » (beat) vaut une NOIRE, et le tempo est en noires par minute,
        comme dans les DAW. Une mesure de 7/8 dure 3,5 temps ; passer de 4/4 à 7/8
        au même tempo garde la croche à la même vitesse ;
      - la « pulsation » d'une mesure est l'unité du dénominateur (la croche en 7/8) :
        c'est elle que le clic marque et qu'affiche le compteur.
*/

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace rc::musical
{
    struct TimeSig
    {
        int bar = 0;            // mesure (relative à la chanson) où la signature commence
        int numerator = 4;
        int denominator = 4;
    };

    /** Longueur d'une pulsation (unité du dénominateur), en noires : 1 en x/4, 0.5 en x/8. */
    inline double pulseLength (const TimeSig& ts)
    {
        return 4.0 / std::max (1, ts.denominator);
    }

    /** Longueur d'une mesure, en noires : 4 en 4/4, 3.5 en 7/8, 3 en 6/8. */
    inline double beatsPerBar (const TimeSig& ts)
    {
        return std::max (1, ts.numerator) * pulseLength (ts);
    }

    struct BarBeat
    {
        int bar = 0;            // 0 = première mesure
        double beat = 0.0;      // position dans la mesure, 0 = premier temps
    };

    //==========================================================================
    /** Grille des mesures d'une chanson : signatures successives + longueur. */
    class SongTimeline
    {
    public:
        SongTimeline (std::vector<TimeSig> timeSigs, int lengthInBars)
            : sigs (std::move (timeSigs)), lengthBars (std::max (1, lengthInBars))
        {
            std::stable_sort (sigs.begin(), sigs.end(),
                              [] (const TimeSig& a, const TimeSig& b) { return a.bar < b.bar; });

            // Une seule signature par mesure : la dernière déclarée l'emporte.
            std::vector<TimeSig> unique;
            for (auto& s : sigs)
            {
                if (s.bar < 0)
                    continue;

                if (! unique.empty() && unique.back().bar == s.bar)
                    unique.back() = s;
                else
                    unique.push_back (s);
            }

            if (unique.empty() || unique.front().bar != 0)
                unique.insert (unique.begin(), TimeSig { 0, 4, 4 });

            sigs = std::move (unique);
        }

        int getLengthBars() const                     { return lengthBars; }
        const std::vector<TimeSig>& getTimeSigs() const { return sigs; }

        const TimeSig& timeSigAtBar (int bar) const
        {
            const TimeSig* current = &sigs.front();
            for (auto& s : sigs)
                if (s.bar <= bar)
                    current = &s;
            return *current;
        }

        /** Position en temps (relative au début de la chanson) du début d'une mesure. */
        double barToBeat (int bar) const
        {
            double beat = 0.0;

            for (size_t i = 0; i < sigs.size(); ++i)
            {
                auto segStart = sigs[i].bar;
                auto segEnd   = i + 1 < sigs.size() ? sigs[i + 1].bar : std::numeric_limits<int>::max();

                if (bar <= segEnd)
                    return beat + (bar - segStart) * beatsPerBar (sigs[i]);

                beat += (segEnd - segStart) * beatsPerBar (sigs[i]);
            }

            return beat;
        }

        BarBeat beatToBarBeat (double beat) const
        {
            double segStartBeat = 0.0;

            for (size_t i = 0; i < sigs.size(); ++i)
            {
                auto bpb = beatsPerBar (sigs[i]);
                bool isLast = i + 1 == sigs.size();
                auto segBeats = isLast ? std::numeric_limits<double>::max()
                                       : (sigs[i + 1].bar - sigs[i].bar) * bpb;

                if (isLast || beat < segStartBeat + segBeats - epsilon)
                {
                    auto rel = std::max (0.0, beat - segStartBeat);
                    auto bars = (int) std::floor (rel / bpb + epsilon);
                    return { sigs[i].bar + bars, std::max (0.0, rel - bars * bpb) };
                }

                segStartBeat += segBeats;
            }

            return {};
        }

        double lengthInBeats() const   { return barToBeat (lengthBars); }

        double beatsPerBarAt (int bar) const   { return beatsPerBar (timeSigAtBar (bar)); }

        /** Ramène une position sur la pulsation la plus proche de sa mesure. */
        double snapToPulse (double beat) const
        {
            auto bb    = beatToBarBeat (std::max (0.0, beat));
            auto pulse = pulseLength (timeSigAtBar (bb.bar));
            auto start = barToBeat (bb.bar);
            auto end   = barToBeat (bb.bar + 1);
            return std::min (end, start + std::round (bb.beat / pulse) * pulse);
        }

        /** Parcourt les pulsations de [fromBeat, toBeat) : callback (beat, isBarStart). */
        template <typename Callback>
        void forEachPulse (double fromBeat, double toBeat, Callback&& callback) const
        {
            if (toBeat <= fromBeat)
                return;

            auto bar = beatToBarBeat (std::max (0.0, fromBeat)).bar;
            auto barStart = barToBeat (bar);
            auto barEnd   = barToBeat (bar + 1);
            auto pulse    = pulseLength (timeSigAtBar (bar));
            auto k = (int) std::ceil ((fromBeat - barStart) / pulse - 1.0e-6);

            for (int guard = 0; guard < 100000; ++guard)
            {
                auto position = barStart + k * pulse;

                if (position >= barEnd - 1.0e-6)
                {
                    ++bar;
                    barStart = barEnd;
                    barEnd   = barToBeat (bar + 1);
                    pulse    = pulseLength (timeSigAtBar (bar));
                    k = 0;
                    continue;
                }

                if (position >= toBeat - 1.0e-6)
                    break;

                callback (position, k == 0);
                ++k;
            }
        }

        static constexpr double epsilon = 1.0e-9;

    private:
        std::vector<TimeSig> sigs;   // triées, la première est toujours en mesure 0
        int lengthBars;
    };

    //==========================================================================
    /** Point de tempo. Sans rampe, le tempo reste constant jusqu'au point suivant ;
        avec rampe, il évolue linéairement (en temps musical) jusqu'au tempo du
        point suivant (accelerando / ritardando). */
    struct TempoPoint
    {
        double beat = 0.0;
        double bpm = 120.0;
        bool ramp = false;
    };

    namespace detail
    {
        // Sur un segment de lenBeats temps allant de bpm0 à bpm1 (linéaire si ramp),
        // tempo(x) = bpm0 + k.x, donc secondes(x) = intégrale de 60 / tempo :
        //   secondes(x) = 60/k . ln((bpm0 + k.x) / bpm0)        et son inverse
        //   x(s)        = bpm0 . (exp(k.s/60) - 1) / k
        // Solutions exactes : aucun pas de calcul, aucune accumulation d'erreur.

        inline double slope (double bpm0, double bpm1, bool ramp, double lenBeats)
        {
            return (ramp && lenBeats > 0.0) ? (bpm1 - bpm0) / lenBeats : 0.0;
        }

        inline double segmentSeconds (double bpm0, double k, double x)
        {
            if (std::abs (k) < 1.0e-12)
                return x * 60.0 / bpm0;

            return 60.0 / k * std::log ((bpm0 + k * x) / bpm0);
        }

        inline double segmentBeats (double bpm0, double k, double s)
        {
            if (std::abs (k) < 1.0e-12)
                return s * bpm0 / 60.0;

            return bpm0 * (std::exp (k * s / 60.0) - 1.0) / k;
        }

        struct Segment
        {
            double start, end, bpm0, k;
        };

        inline Segment segmentAt (const std::vector<TempoPoint>& points, size_t i)
        {
            bool hasNext = i + 1 < points.size();
            auto start = points[i].beat;
            auto end   = hasNext ? points[i + 1].beat : std::numeric_limits<double>::max();
            auto bpm0  = std::max (1.0, points[i].bpm);
            auto bpm1  = hasNext ? std::max (1.0, points[i + 1].bpm) : bpm0;
            return { start, end, bpm0, hasNext ? slope (bpm0, bpm1, points[i].ramp, end - start) : 0.0 };
        }
    }

    /** Secondes écoulées entre le temps 0 et `beat`. Points triés, le premier en 0. */
    inline double beatToSeconds (const std::vector<TempoPoint>& points, double beat)
    {
        if (points.empty())
            return beat * 60.0 / 120.0;

        if (beat <= 0.0)
            return beat * 60.0 / std::max (1.0, points.front().bpm);

        double seconds = 0.0;

        for (size_t i = 0; i < points.size(); ++i)
        {
            auto seg = detail::segmentAt (points, i);

            if (beat <= seg.end)
                return seconds + detail::segmentSeconds (seg.bpm0, seg.k, beat - seg.start);

            seconds += detail::segmentSeconds (seg.bpm0, seg.k, seg.end - seg.start);
        }

        return seconds;
    }

    /** Inverse de beatToSeconds. */
    inline double secondsToBeat (const std::vector<TempoPoint>& points, double seconds)
    {
        if (points.empty())
            return seconds * 120.0 / 60.0;

        if (seconds <= 0.0)
            return seconds * std::max (1.0, points.front().bpm) / 60.0;

        double segStartSeconds = 0.0;

        for (size_t i = 0; i < points.size(); ++i)
        {
            auto seg = detail::segmentAt (points, i);
            bool isLast = i + 1 == points.size();
            auto segSeconds = isLast ? std::numeric_limits<double>::max()
                                     : detail::segmentSeconds (seg.bpm0, seg.k, seg.end - seg.start);

            if (isLast || seconds < segStartSeconds + segSeconds)
                return seg.start + detail::segmentBeats (seg.bpm0, seg.k, seconds - segStartSeconds);

            segStartSeconds += segSeconds;
        }

        return 0.0;
    }

    /** Tempo instantané à une position (tient compte des rampes). */
    inline double tempoAt (const std::vector<TempoPoint>& points, double beat)
    {
        if (points.empty())
            return 120.0;

        for (size_t i = 0; i < points.size(); ++i)
        {
            auto seg = detail::segmentAt (points, i);

            if (beat < seg.end || i + 1 == points.size())
                return seg.bpm0 + seg.k * std::max (0.0, beat - seg.start);
        }

        return points.back().bpm;
    }

    /** Indice de la partie active à une mesure donnée (barres triées), -1 si aucune. */
    inline int partIndexAtBar (const std::vector<int>& sortedPartBars, int bar)
    {
        int index = -1;
        for (size_t i = 0; i < sortedPartBars.size(); ++i)
            if (sortedPartBars[i] <= bar)
                index = (int) i;
        return index;
    }
}
