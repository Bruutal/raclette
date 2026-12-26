#include "Show.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <limits>
#include "../App/Translation.h"

namespace rc
{
    namespace
    {
        struct PartComparator
        {
            int compareElements (const juce::ValueTree& a, const juce::ValueTree& b) const
            {
                return (int) a[ids::bar] - (int) b[ids::bar];
            }
        };

        void sortParts (juce::ValueTree parts, juce::UndoManager* um)
        {
            PartComparator comparator;
            parts.sort (comparator, um, true);
        }
    }

    //==========================================================================
    void Part::setName (const juce::String& newName)
    {
        state.setProperty (ids::name, newName, undo);
    }

    void Part::setBar (int newBar)
    {
        state.setProperty (ids::bar, juce::jmax (0, newBar), undo);

        if (auto parent = state.getParent(); parent.isValid())
            sortParts (parent, undo);
    }

    void Part::setTempo (double bpm)
    {
        state.setProperty (ids::tempo, juce::jlimit (20.0, 300.0, bpm), undo);
    }

    void Part::clearTempo()
    {
        state.removeProperty (ids::tempo, undo);
        state.removeProperty (ids::tempoRamp, undo);
    }

    void Part::setSnapshotId (const juce::String& id)   { state.setProperty (ids::snapshot, id, undo); }

    void Part::setTempoRamp (bool ramp)
    {
        state.setProperty (ids::tempoRamp, ramp, undo);
    }

    void Part::setLoop (bool loop)          { state.setProperty (ids::partLoop, loop, undo); }
    void Part::setLoopExit (LoopExit e)     { state.setProperty (ids::loopExit, (int) e, undo); }

    //==========================================================================
    void ClickSettings::setEnabled (bool e)                   { state.setProperty (ids::enabled, e, nullptr); }
    void ClickSettings::setAudioEnabled (bool e)              { state.setProperty (ids::audioEnabled, e, undo); }
    void ClickSettings::setVolumeDb (double db)               { state.setProperty (ids::volumeDb, juce::jlimit (-60.0, 12.0, db), undo); }
    void ClickSettings::setAccentFile (const juce::String& f) { state.setProperty (ids::accentFile, f, undo); }
    void ClickSettings::setBeatFile (const juce::String& f)   { state.setProperty (ids::beatFile, f, undo); }
    void ClickSettings::setMidiEnabled (bool e)               { state.setProperty (ids::midiEnabled, e, undo); }
    void ClickSettings::setMidiChannel (int c)                { state.setProperty (ids::midiChannel, juce::jlimit (1, 16, c), undo); }
    void ClickSettings::setAccentNote (int n)                 { state.setProperty (ids::accentNote, juce::jlimit (0, 127, n), undo); }
    void ClickSettings::setBeatNote (int n)                   { state.setProperty (ids::beatNote, juce::jlimit (0, 127, n), undo); }
    void ClickSettings::setAccentVelocity (int v)             { state.setProperty (ids::accentVelocity, juce::jlimit (1, 127, v), undo); }
    void ClickSettings::setBeatVelocity (int v)               { state.setProperty (ids::beatVelocity, juce::jlimit (1, 127, v), undo); }

    void Part::setTimeSig (int numerator, int denominator)
    {
        state.setProperty (ids::numerator,   juce::jlimit (1, 32, numerator), undo);
        state.setProperty (ids::denominator, juce::jlimit (1, 32, denominator), undo);
    }

    void Part::clearTimeSig()
    {
        state.removeProperty (ids::numerator, undo);
        state.removeProperty (ids::denominator, undo);
    }

    //==========================================================================
    void Track::setName (const juce::String& n)   { state.setProperty (ids::name, n, undo); }
    void Track::setVolumeDb (double db)           { state.setProperty (ids::volumeDb, juce::jlimit (-60.0, 12.0, db), undo); }
    void Track::setMuted (bool m)                 { state.setProperty (ids::mute, m, undo); }
    void Track::setSolo (bool s)                  { state.setProperty (ids::solo, s, undo); }
    void Track::setMidiChannel (int c)            { state.setProperty (ids::midiChannel, juce::jlimit (1, 16, c), undo); }
    void Track::setArmed (bool a)                 { state.setProperty (ids::armed, a, nullptr); }
    void Track::setMonitoring (bool m)            { state.setProperty (ids::monitor, m, nullptr); }

    //==========================================================================
    namespace midi
    {
        void Content::sort()
        {
            std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b)
                              { return a.beat < b.beat || (a.beat == b.beat && a.pitch < b.pitch); });
            std::stable_sort (controls.begin(), controls.end(), [] (const Control& a, const Control& b)
                              { return a.beat < b.beat; });
        }

        juce::String Content::toString() const
        {
            juce::String text;
            text.preallocateBytes ((size_t) (notes.size() + controls.size()) * 28);

            for (auto& n : notes)
                text << "n " << juce::String (n.beat, 6) << " " << juce::String (n.length, 6) << " "
                     << n.pitch << " " << n.velocity << "\n";

            for (auto& c : controls)
                text << "c " << juce::String (c.beat, 6) << " " << c.controller << " " << c.value << "\n";

            return text;
        }

        /** Lecture d'un nombre, indépendante de la locale (strtod suit la locale du
            processus, qu'un plugin peut changer : « 0,5 » au lieu de « 0.5 »). */
        static double readNumber (const char*& p)
        {
            while (*p == ' ' || *p == '\t')
                ++p;

            auto negative = *p == '-';
            if (*p == '-' || *p == '+')
                ++p;

            double value = 0.0;
            while (*p >= '0' && *p <= '9')
                value = value * 10.0 + (*p++ - '0');

            if (*p == '.')
            {
                ++p;
                double scale = 0.1;
                while (*p >= '0' && *p <= '9')
                {
                    value += (*p++ - '0') * scale;
                    scale *= 0.1;
                }
            }

            if (*p == 'e' || *p == 'E')
            {
                ++p;
                auto negativeExponent = *p == '-';
                if (*p == '-' || *p == '+')
                    ++p;

                int exponent = 0;
                while (*p >= '0' && *p <= '9')
                    exponent = exponent * 10 + (*p++ - '0');

                value *= std::pow (10.0, negativeExponent ? -exponent : exponent);
            }

            return negative ? -value : value;
        }

        Content Content::fromString (const juce::String& text)
        {
            Content content;
            auto* p = text.toRawUTF8();

            // Lecture directe (rapide : appelée à chaque dessin et chaque compilation).
            while (*p != 0)
            {
                auto kind = *p;
                ++p;

                if (kind == 'n')
                {
                    Note n;
                    n.beat     = readNumber (p);
                    n.length   = readNumber (p);
                    n.pitch    = juce::jlimit (0, 127, (int) readNumber (p));
                    n.velocity = juce::jlimit (1, 127, (int) readNumber (p));
                    n.length   = juce::jmax (1.0e-3, n.length);
                    content.notes.push_back (n);
                }
                else if (kind == 'c')
                {
                    Control c;
                    c.beat       = readNumber (p);
                    c.controller = juce::jlimit (programChange, 127, (int) readNumber (p));
                    c.value      = juce::jlimit (0, 127, (int) readNumber (p));
                    content.controls.push_back (c);
                }

                while (*p != 0 && *p != '\n')
                    ++p;
                if (*p == '\n')
                    ++p;
            }

            return content;
        }

        juce::String controllerName (int controller)
        {
            switch (controller)
            {
                case programChange: return "Program Change";
                case 1:   return "Modulation (CC 1)";
                case 2:   return rc::tr ("Souffle (CC 2)");
                case 4:   return rc::tr ("Pied (CC 4)");
                case 7:   return "Volume (CC 7)";
                case 10:  return "Pan (CC 10)";
                case 11:  return "Expression (CC 11)";
                case 64:  return "Sustain (CC 64)";
                case 66:  return "Sostenuto (CC 66)";
                case 67:  return "Soft (CC 67)";
                default:  return "CC " + juce::String (controller);
            }
        }

        juce::String noteName (int pitch)
        {
            return juce::MidiMessage::getMidiNoteName (pitch, true, true, 3);
        }
    }

    //==========================================================================
    void AudioEvent::setTrackId (const juce::String& id)  { state.setProperty (ids::trackId, id, undo); }
    void AudioEvent::setStartBeat (double b)              { state.setProperty (ids::startBeat, juce::jmax (0.0, b), undo); }
    void AudioEvent::setOffset (double o)                 { state.setProperty (ids::offset, juce::jmax (0.0, o), undo); }

    void AudioEvent::setLength (double l)
    {
        l = juce::jmax (minLength, l);
        state.setProperty (ids::length, l, undo);

        // Les fondus ne peuvent pas dépasser la longueur de l'événement.
        if (getFadeIn() + getFadeOut() > l)
        {
            auto scale = l / (getFadeIn() + getFadeOut());
            state.setProperty (ids::fadeIn,  getFadeIn()  * scale, undo);
            state.setProperty (ids::fadeOut, getFadeOut() * scale, undo);
        }
    }

    void AudioEvent::setGainDb (double db)        { state.setProperty (ids::gainDb, juce::jlimit (-60.0, 24.0, db), undo); }
    void AudioEvent::setFadeIn (double f)         { state.setProperty (ids::fadeIn,  juce::jlimit (0.0, getLength() - getFadeOut(), f), undo); }
    void AudioEvent::setFadeOut (double f)        { state.setProperty (ids::fadeOut, juce::jlimit (0.0, getLength() - getFadeIn(), f), undo); }

    //==========================================================================
    juce::String Song::getName() const                { return state[ids::name]; }
    void Song::setName (const juce::String& n)        { state.setProperty (ids::name, n, undo); }

    double Song::getTempo() const                     { return state.getProperty (ids::tempo, 120.0); }
    void Song::setTempo (double bpm)                  { state.setProperty (ids::tempo, juce::jlimit (20.0, 300.0, bpm), undo); }

    int Song::getNumerator() const                    { return state.getProperty (ids::numerator, 4); }
    int Song::getDenominator() const                  { return state.getProperty (ids::denominator, 4); }

    void Song::setTimeSig (int numerator, int denominator)
    {
        state.setProperty (ids::numerator,   juce::jlimit (1, 32, numerator), undo);
        state.setProperty (ids::denominator, juce::jlimit (1, 32, denominator), undo);
    }

    int Song::getLengthBars() const                   { return state.getProperty (ids::lengthBars, 32); }
    void Song::setLengthBars (int bars)               { state.setProperty (ids::lengthBars, juce::jlimit (1, 9999, bars), undo); }

    EndAction Song::getEndAction() const
    {
        auto v = (int) state.getProperty (ids::endAction, 0);
        return v == 1 ? EndAction::nextSong : v == 2 ? EndAction::loop : EndAction::stop;
    }

    void Song::setSnapshotId (const juce::String& id)   { state.setProperty (ids::snapshot, id, undo); }

    void Song::setEndAction (EndAction a)             { state.setProperty (ids::endAction, (int) a, undo); }
    void Song::setLoopExit (LoopExit e)               { state.setProperty (ids::loopExit, (int) e, undo); }

    musical::SongTimeline Song::getTimeline() const
    {
        // Ordre d'ajout = priorité croissante à mesure égale (la dernière l'emporte) :
        // chanson, puis changements libres, puis parties.
        std::vector<musical::TimeSig> sigs { { 0, getNumerator(), getDenominator() } };

        for (auto child : state.getChildWithName (ids::TIME_SIGS))
            if ((int) child[ids::bar] > 0)
                sigs.push_back ({ (int) child[ids::bar],
                                  (int) child.getProperty (ids::numerator, 4),
                                  (int) child.getProperty (ids::denominator, 4) });

        for (auto partState : getPartsTree())
        {
            Part part (partState, nullptr);
            if (part.hasTimeSig())
                sigs.push_back ({ part.getBar(), part.getNumerator(), part.getDenominator() });
        }

        // Piste de contrôle en dernier : elle l'emporte à mesure égale.
        for (auto controlState : getControlsTree())
        {
            ControlEvent control (controlState, nullptr);
            if (control.getKind() == ControlEvent::Kind::timeSig && control.getBar() > 0)
                sigs.push_back ({ control.getBar(), control.getNumerator(), control.getDenominator() });
        }

        return { std::move (sigs), getLengthBars() };
    }

    std::vector<Song::TempoPoint> Song::getTempoPoints() const
    {
        std::vector<TempoPoint> points { { 0.0, getTempo() } };

        for (auto child : state.getChildWithName (ids::TEMPOS))
            if ((double) child[ids::beat] > 0.0)
                points.push_back ({ (double) child[ids::beat], (double) child.getProperty (ids::bpm, 120.0) });

        // Les parties sont placées en mesures : leur position en temps dépend
        // des signatures, d'où le passage par la grille de la chanson.
        auto timeline = getTimeline();

        for (auto partState : getPartsTree())
        {
            Part part (partState, nullptr);
            if (part.hasTempo() && part.getBar() < getLengthBars())
                points.push_back ({ timeline.barToBeat (part.getBar()), part.getTempo(), part.hasTempoRamp() });
        }

        // Piste de contrôle en dernier : elle l'emporte à position égale.
        for (auto controlState : getControlsTree())
        {
            ControlEvent control (controlState, nullptr);

            if (control.getKind() == ControlEvent::Kind::tempo && control.getBar() < getLengthBars())
                points.push_back ({ getControlBeat (control, timeline), control.getTempo(), control.hasTempoRamp() });
        }

        std::stable_sort (points.begin(), points.end(),
                          [] (const TempoPoint& a, const TempoPoint& b) { return a.beat < b.beat; });

        // Un seul point par position : le dernier ajouté l'emporte (la partie
        // en mesure 1 peut donc remplacer le tempo de départ de la chanson).
        std::vector<TempoPoint> unique;
        for (auto& p : points)
        {
            if (! unique.empty() && std::abs (unique.back().beat - p.beat) < musical::SongTimeline::epsilon)
            {
                unique.back().bpm  = p.bpm;
                unique.back().ramp = p.ramp;
            }
            else
                unique.push_back (p);
        }

        return unique;
    }

    double Song::getTempoAt (double beatInSong) const
    {
        return musical::tempoAt (getTempoPoints(), beatInSong);
    }

    juce::ValueTree Song::getPartsTree() const        { return state.getChildWithName (ids::PARTS); }
    juce::ValueTree Song::getTracksTree() const       { return state.getChildWithName (ids::TRACKS); }
    int   Song::getNumTracks() const                  { return getTracksTree().getNumChildren(); }
    Track Song::getTrack (int index) const            { return { getTracksTree().getChild (index), undo }; }

    Track Song::getTrackById (const juce::String& trackId) const
    {
        return { getTracksTree().getChildWithProperty (ids::id, trackId), undo };
    }
    int Song::getNumParts() const                     { return getPartsTree().getNumChildren(); }
    Part Song::getPart (int index) const              { return { getPartsTree().getChild (index), undo }; }

    int Song::indexOfPart (const juce::String& partId) const
    {
        auto parts = getPartsTree();
        for (int i = 0; i < parts.getNumChildren(); ++i)
            if (parts.getChild (i)[ids::id].toString() == partId)
                return i;
        return -1;
    }

    Part Song::addPart (const juce::String& partName, int bar)
    {
        juce::ValueTree p (ids::PART);
        p.setProperty (ids::id,   juce::Uuid().toString(), nullptr);
        p.setProperty (ids::name, partName, nullptr);
        p.setProperty (ids::bar,  juce::jmax (0, bar), nullptr);

        auto parts = getPartsTree();
        parts.appendChild (p, undo);
        sortParts (parts, undo);
        return { p, undo };
    }

    void Song::removePart (int index)
    {
        getPartsTree().removeChild (index, undo);
    }

    std::vector<int> Song::getPartBars() const
    {
        std::vector<int> bars;
        for (auto p : getPartsTree())
            bars.push_back ((int) p[ids::bar]);
        return bars;
    }

    //==========================================================================
    ControlEvent::Kind ControlEvent::getKind() const
    {
        auto k = state[ids::kind].toString();
        return k == "timesig" ? Kind::timeSig : k == "snapshot" ? Kind::snapshot : Kind::tempo;
    }

    void ControlEvent::setPosition (int bar, double beat)
    {
        state.setProperty (ids::bar, juce::jmax (0, bar), undo);
        state.setProperty (ids::beatInBar, getKind() == Kind::timeSig ? 0.0 : juce::jmax (0.0, beat), undo);
    }

    void ControlEvent::setTempo (double bpm, bool ramp)
    {
        state.setProperty (ids::tempo, juce::jlimit (20.0, 300.0, bpm), undo);
        state.setProperty (ids::tempoRamp, ramp, undo);
    }

    void ControlEvent::setTimeSig (int numerator, int denominator)
    {
        state.setProperty (ids::numerator,   juce::jlimit (1, 32, numerator), undo);
        state.setProperty (ids::denominator, juce::jlimit (1, 32, denominator), undo);
    }

    void ControlEvent::setSnapshotId (const juce::String& id)   { state.setProperty (ids::snapshot, id, undo); }

    juce::ValueTree Song::getControlsTree() const          { return state.getChildWithName (ids::CONTROLS); }
    int          Song::getNumControls() const              { return getControlsTree().getNumChildren(); }
    ControlEvent Song::getControl (int index) const        { return { getControlsTree().getChild (index), undo }; }

    ControlEvent Song::getControlById (const juce::String& controlId) const
    {
        return { getControlsTree().getChildWithProperty (ids::id, controlId), undo };
    }

    ControlEvent Song::addControl (const juce::String& kindName, int bar, double beat)
    {
        juce::ValueTree c (ids::CONTROL);
        c.setProperty (ids::id,        juce::Uuid().toString(), nullptr);
        c.setProperty (ids::kind,      kindName, nullptr);
        c.setProperty (ids::bar,       juce::jmax (0, bar), nullptr);
        c.setProperty (ids::beatInBar, juce::jmax (0.0, beat), nullptr);
        return { c, undo };
    }

    ControlEvent Song::addTempoControl (int bar, double beat, double bpm, bool ramp)
    {
        auto c = addControl ("tempo", bar, beat);
        c.state.setProperty (ids::tempo, juce::jlimit (20.0, 300.0, bpm), nullptr);
        c.state.setProperty (ids::tempoRamp, ramp, nullptr);
        getControlsTree().appendChild (c.state, undo);
        return c;
    }

    ControlEvent Song::addTimeSigControl (int bar, int numerator, int denominator)
    {
        auto c = addControl ("timesig", juce::jmax (1, bar), 0.0);   // pas en mesure 1 : c'est la signature de la chanson
        c.state.setProperty (ids::numerator,   juce::jlimit (1, 32, numerator), nullptr);
        c.state.setProperty (ids::denominator, juce::jlimit (1, 32, denominator), nullptr);
        getControlsTree().appendChild (c.state, undo);
        return c;
    }

    ControlEvent Song::addSnapshotControl (int bar, double beat, const juce::String& snapshotId)
    {
        auto c = addControl ("snapshot", bar, beat);
        c.state.setProperty (ids::snapshot, snapshotId, nullptr);
        getControlsTree().appendChild (c.state, undo);
        return c;
    }

    void Song::removeControl (const ControlEvent& control)
    {
        getControlsTree().removeChild (control.state, undo);
    }

    double Song::getControlBeat (const ControlEvent& control, const musical::SongTimeline& timeline) const
    {
        // Le temps dans la mesure ne déborde pas sur la suivante (si la signature a changé).
        auto bar = control.getBar();
        auto start = timeline.barToBeat (bar);
        auto length = timeline.barToBeat (bar + 1) - start;
        return start + juce::jlimit (0.0, juce::jmax (0.0, length - 1.0e-6), control.getBeatInBar());
    }

    juce::ValueTree Song::getEventsTree() const       { return state.getChildWithName (ids::EVENTS); }
    int Song::getNumEvents() const                    { return getEventsTree().getNumChildren(); }
    AudioEvent Song::getEvent (int index) const       { return { getEventsTree().getChild (index), undo }; }

    AudioEvent Song::getEventById (const juce::String& eventId) const
    {
        return { getEventsTree().getChildWithProperty (ids::id, eventId), undo };
    }

    AudioEvent Song::addAudioEvent (const juce::String& trackId, const juce::File& file,
                                    double startBeat, double lengthSeconds)
    {
        juce::ValueTree e (ids::EVENT);
        e.setProperty (ids::id,        juce::Uuid().toString(), nullptr);
        e.setProperty (ids::trackId,   trackId, nullptr);
        e.setProperty (ids::file,      file.getFullPathName(), nullptr);
        e.setProperty (ids::name,      file.getFileNameWithoutExtension(), nullptr);
        e.setProperty (ids::startBeat, juce::jmax (0.0, startBeat), nullptr);
        e.setProperty (ids::offset,    0.0, nullptr);
        e.setProperty (ids::length,    juce::jmax (AudioEvent::minLength, lengthSeconds), nullptr);
        e.setProperty (ids::gainDb,    0.0, nullptr);
        e.setProperty (ids::fadeIn,    0.0, nullptr);
        e.setProperty (ids::fadeOut,   0.0, nullptr);

        getEventsTree().appendChild (e, undo);
        return { e, undo };
    }

    void Song::removeEvent (const AudioEvent& event)
    {
        getEventsTree().removeChild (event.state, undo);
    }

    void Song::clearAudioRange (const juce::String& trackId, double rangeStart, double rangeEnd)
    {
        if (rangeEnd <= rangeStart)
            return;

        for (int i = getNumEvents(); --i >= 0;)
        {
            auto event = getEvent (i);
            if (event.getTrackId() != trackId)
                continue;

            auto start = beatToSeconds (event.getStartBeat());
            auto end = start + event.getLength();

            if (end <= rangeStart || start >= rangeEnd)
                continue;   // pas de recouvrement

            if (start >= rangeStart && end <= rangeEnd)
            {
                removeEvent (event);   // entièrement recouvert
            }
            else if (start < rangeStart && end > rangeEnd)
            {
                // Coupé en deux : la partie droite devient un nouvel événement
                auto right = event.state.createCopy();
                right.setProperty (ids::id, juce::Uuid().toString(), nullptr);
                right.setProperty (ids::startBeat, secondsToBeat (rangeEnd), nullptr);
                right.setProperty (ids::offset, event.getOffset() + (rangeEnd - start), nullptr);
                right.setProperty (ids::length, end - rangeEnd, nullptr);
                right.setProperty (ids::fadeIn, 0.0, nullptr);
                getEventsTree().appendChild (right, undo);

                event.setLength (rangeStart - start);
                event.setFadeOut (0.0);
            }
            else if (start < rangeStart)
            {
                event.setLength (rangeStart - start);   // la fin est recouverte
                event.setFadeOut (juce::jmin (event.getFadeOut(), event.getLength()));
            }
            else
            {
                // Le début est recouvert : l'audio reste en place
                auto cut = rangeEnd - start;
                event.setStartBeat (secondsToBeat (rangeEnd));
                event.setOffset (event.getOffset() + cut);
                event.setLength (end - rangeEnd);
                event.setFadeIn (juce::jmax (0.0, event.getFadeIn() - cut));
            }
        }
    }

    //==========================================================================
    namespace automation
    {
        std::vector<Point> fromString (const juce::String& text)
        {
            std::vector<Point> result;
            auto* p = text.toRawUTF8();

            while (*p != 0)
            {
                Point point;
                point.beat = midi::readNumber (p);
                point.value = juce::jlimit (0.0f, 1.0f, (float) midi::readNumber (p));
                result.push_back (point);

                while (*p != 0 && *p != '\n')
                    ++p;
                if (*p == '\n')
                    ++p;
            }

            return result;
        }

        juce::String toString (const std::vector<Point>& points)
        {
            auto sorted = points;
            std::stable_sort (sorted.begin(), sorted.end(), [] (const Point& a, const Point& b) { return a.beat < b.beat; });

            juce::String text;
            for (auto& point : sorted)
                text << juce::String (juce::jmax (0.0, point.beat), 6) << " " << juce::String (point.value, 5) << "\n";

            return text;
        }

        float valueAt (const std::vector<Point>& points, double beat)
        {
            if (points.empty())
                return 0.0f;

            if (beat <= points.front().beat)
                return points.front().value;

            for (size_t i = 1; i < points.size(); ++i)
            {
                auto& a = points[i - 1];
                auto& b = points[i];

                if (beat < b.beat)
                {
                    auto span = b.beat - a.beat;
                    return span <= 0.0 ? b.value : a.value + (b.value - a.value) * (float) ((beat - a.beat) / span);
                }
            }

            return points.back().value;
        }
    }

    void AutomationLane::setEnabled (bool e)   { state.setProperty (ids::enabled, e, undo); }

    void AutomationLane::setPoints (const std::vector<automation::Point>& newPoints)
    {
        auto text = automation::toString (newPoints);
        if (text != state[ids::points].toString())
            state.setProperty (ids::points, text, undo);
    }

    juce::ValueTree Song::getAutomationTree() const        { return state.getChildWithName (ids::AUTOMATION); }
    int            Song::getNumAutomationLanes() const     { return getAutomationTree().getNumChildren(); }
    AutomationLane Song::getAutomationLane (int index) const   { return { getAutomationTree().getChild (index), undo }; }

    AutomationLane Song::getAutomationLaneById (const juce::String& laneId) const
    {
        return { getAutomationTree().getChildWithProperty (ids::id, laneId), undo };
    }

    AutomationLane Song::findAutomationLane (const juce::String& nodeId, const juce::String& paramId) const
    {
        for (auto lane : getAutomationTree())
            if (lane[ids::nodeId].toString() == nodeId && lane[ids::paramId].toString() == paramId)
                return { lane, undo };

        return {};
    }

    AutomationLane Song::addAutomationLane (const juce::String& nodeId, const juce::String& paramId)
    {
        if (auto existing = findAutomationLane (nodeId, paramId); existing.isValid())
            return existing;

        juce::ValueTree lane (ids::LANE);
        lane.setProperty (ids::id,      juce::Uuid().toString(), nullptr);
        lane.setProperty (ids::nodeId,  nodeId, nullptr);
        lane.setProperty (ids::paramId, paramId, nullptr);
        lane.setProperty (ids::enabled, true, nullptr);
        lane.setProperty (ids::points,  juce::String(), nullptr);

        state.getOrCreateChildWithName (ids::AUTOMATION, undo).appendChild (lane, undo);
        return { lane, undo };
    }

    void Song::removeAutomationLane (const AutomationLane& lane)
    {
        getAutomationTree().removeChild (lane.state, undo);
    }

    //==========================================================================
    void MidiClip::setTrackId (const juce::String& t)   { state.setProperty (ids::trackId, t, undo); }
    void MidiClip::setName (const juce::String& n)      { state.setProperty (ids::name, n, undo); }
    void MidiClip::setStartBeat (double b)              { state.setProperty (ids::startBeat, juce::jmax (0.0, b), undo); }
    void MidiClip::setLengthBeats (double b)            { state.setProperty (ids::lengthBeats, juce::jmax (minLength, b), undo); }

    void MidiClip::setContent (const midi::Content& content)
    {
        auto sorted = content;
        sorted.sort();
        auto text = sorted.toString();

        if (text != getData())
            state.setProperty (ids::midiData, text, undo);
    }

    juce::ValueTree Song::getMidiClipsTree() const     { return state.getChildWithName (ids::MIDICLIPS); }
    int      Song::getNumMidiClips() const             { return getMidiClipsTree().getNumChildren(); }
    MidiClip Song::getMidiClip (int index) const       { return { getMidiClipsTree().getChild (index), undo }; }

    MidiClip Song::getMidiClipById (const juce::String& clipId) const
    {
        return { getMidiClipsTree().getChildWithProperty (ids::id, clipId), undo };
    }

    MidiClip Song::addMidiClip (const juce::String& trackId, double startBeat, double lengthBeats,
                                const juce::String& clipName, const midi::Content& content)
    {
        auto clips = state.getOrCreateChildWithName (ids::MIDICLIPS, undo);

        juce::ValueTree c (ids::CLIP);
        c.setProperty (ids::id,          juce::Uuid().toString(), nullptr);
        c.setProperty (ids::trackId,     trackId, nullptr);
        c.setProperty (ids::name,        clipName, nullptr);
        c.setProperty (ids::startBeat,   juce::jmax (0.0, startBeat), nullptr);
        c.setProperty (ids::lengthBeats, juce::jmax (MidiClip::minLength, lengthBeats), nullptr);

        auto sorted = content;
        sorted.sort();
        c.setProperty (ids::midiData, sorted.toString(), nullptr);

        clips.appendChild (c, undo);
        return { c, undo };
    }

    MidiClip Song::duplicateMidiClip (const MidiClip& clip, double newStartBeat)
    {
        auto copy = clip.state.createCopy();
        copy.setProperty (ids::id, juce::Uuid().toString(), nullptr);
        copy.setProperty (ids::startBeat, juce::jmax (0.0, newStartBeat), nullptr);
        state.getOrCreateChildWithName (ids::MIDICLIPS, undo).appendChild (copy, undo);
        return { copy, undo };
    }

    void Song::removeMidiClip (const MidiClip& clip)
    {
        getMidiClipsTree().removeChild (clip.state, undo);
    }

    //==========================================================================
    Show::Show() : state (ids::SHOW)
    {
        state.setProperty (ids::name, "Nouveau show", nullptr);
        ensureStructure();
    }

    Show::Show (juce::ValueTree existingState) : state (std::move (existingState))
    {
        if (! state.hasType (ids::SHOW))
            state = juce::ValueTree (ids::SHOW);

        ensureStructure();
    }

    void Show::ensureStructure()
    {
        state.getOrCreateChildWithName (ids::SONGS, nullptr);
        state.getOrCreateChildWithName (ids::CLICK, nullptr);
        state.getOrCreateChildWithName (ids::SNAPSHOTS, nullptr);
        state.getOrCreateChildWithName (ids::LFOS, nullptr);

        // Setlists. Les fichiers d'avant n'avaient qu'une setlist, directement sous SHOW :
        // elle devient la première setlist du projet.
        auto setlists = state.getOrCreateChildWithName (ids::SETLISTS, nullptr);
        auto legacy = state.getChildWithName (ids::SETLIST);

        if (legacy.isValid())
        {
            state.removeChild (legacy, nullptr);
            setlists.appendChild (legacy, nullptr);
        }

        if (setlists.getNumChildren() == 0)
            setlists.appendChild (juce::ValueTree (ids::SETLIST), nullptr);

        int number = 1;
        for (auto setlist : setlists)
        {
            if (! setlist.hasProperty (ids::id))
                setlist.setProperty (ids::id, juce::Uuid().toString(), nullptr);

            if (setlist[ids::name].toString().isEmpty())
                setlist.setProperty (ids::name, "Setlist " + juce::String (number), nullptr);

            ++number;
        }

        if (! setlists.getChildWithProperty (ids::id, setlists[ids::activeSetlist]).isValid())
            setlists.setProperty (ids::activeSetlist, setlists.getChild (0)[ids::id], nullptr);

        for (auto song : getSongsTree())
            song.getOrCreateChildWithName (ids::TRACKS, nullptr);

        migrateSharedTracks();
        ensureRack();

        for (auto song : getSongsTree())
        {
            song.getOrCreateChildWithName (ids::PARTS, nullptr);
            song.getOrCreateChildWithName (ids::EVENTS, nullptr);
            song.getOrCreateChildWithName (ids::CONTROLS, nullptr);
            song.getOrCreateChildWithName (ids::MIDICLIPS, nullptr);
            song.getOrCreateChildWithName (ids::AUTOMATION, nullptr);
            song.getOrCreateChildWithName (ids::TIME_SIGS, nullptr);
            song.getOrCreateChildWithName (ids::TEMPOS, nullptr);
        }
    }

    std::unique_ptr<Show> Show::createDemo()
    {
        auto show = std::make_unique<Show>();
        show->setName (rc::tr ("Show de démonstration"));

        auto a = show->addSong (rc::tr ("Chanson A"));
        show->addTrack (a, "Audio 1");
        show->addTrack (a, "Audio 2");
        a.setTempo (120.0);
        a.setTimeSig (4, 4);
        a.setLengthBars (16);
        a.setEndAction (EndAction::nextSong);
        a.addPart ("Intro", 0);
        a.addPart (rc::tr ("Couplet"), 4);
        a.addPart (rc::tr ("Refrain"), 8).setTempo (140.0);      // le refrain accélère
        a.addPart ("Outro", 12).setTempo (120.0);

        auto b = show->addSong (rc::tr ("Chanson B"));
        auto c = show->addSong (rc::tr ("Ballade (hors setlist)"));
        c.setTempo (70.0);
        c.setLengthBars (24);
        c.addPart ("Intro", 0);
        b.setTempo (90.0);
        b.setTimeSig (3, 4);
        b.setLengthBars (12);
        b.setEndAction (EndAction::stop);
        b.addPart ("Intro", 0);
        b.addPart (rc::tr ("Couplet"), 4);
        auto final = b.addPart ("Final", 8);              // le final repasse en 4/4
        final.setTimeSig (4, 4);

        show->getActiveSetlist().setName (rc::tr ("Set principal"));
        show->insertSetlistEntry (a.getId(), -1);
        show->insertSetlistEntry (b.getId(), -1);

        show->getUndoManager().clearUndoHistory();
        return show;
    }

    juce::String Show::getName() const              { return state[ids::name]; }
    void Show::setName (const juce::String& n)      { state.setProperty (ids::name, n, &undoManager); }

    int  Show::getNumSongs() const                  { return getSongsTree().getNumChildren(); }
    Song Show::getSong (int index) const            { return { getSongsTree().getChild (index), &undoManager }; }

    Song Show::getSongById (const juce::String& songId) const
    {
        return { getSongsTree().getChildWithProperty (ids::id, songId),
                 &undoManager };
    }

    int Show::indexOfSong (const Song& song) const
    {
        return getSongsTree().indexOf (song.state);
    }

    Song Show::addSong (const juce::String& songName)
    {
        juce::ValueTree s (ids::SONG);
        s.setProperty (ids::id,          juce::Uuid().toString(), nullptr);
        s.setProperty (ids::name,        songName, nullptr);
        s.setProperty (ids::tempo,       120.0, nullptr);
        s.setProperty (ids::numerator,   4, nullptr);
        s.setProperty (ids::denominator, 4, nullptr);
        s.setProperty (ids::lengthBars,  32, nullptr);
        s.setProperty (ids::endAction,   (int) EndAction::stop, nullptr);
        s.appendChild (juce::ValueTree (ids::TRACKS), nullptr);
        s.appendChild (juce::ValueTree (ids::PARTS), nullptr);
        s.appendChild (juce::ValueTree (ids::EVENTS), nullptr);
        s.appendChild (juce::ValueTree (ids::CONTROLS), nullptr);
        s.appendChild (juce::ValueTree (ids::MIDICLIPS), nullptr);
        s.appendChild (juce::ValueTree (ids::AUTOMATION), nullptr);
        s.appendChild (juce::ValueTree (ids::TIME_SIGS), nullptr);
        s.appendChild (juce::ValueTree (ids::TEMPOS), nullptr);

        getSongsTree().appendChild (s, &undoManager);
        return { s, &undoManager };
    }

    void Show::removeSong (const Song& song)
    {
        // Ses pistes d'abord : nodes, câbles, assignations MIDI (annulable avec le reste)
        for (int i = song.getNumTracks(); --i >= 0;)
            removeTrack (song.getTrack (i));

        for (auto setlist : getSetlistsTree())
            for (int i = setlist.getNumChildren(); --i >= 0;)
                if (setlist.getChild (i)[ids::songId].toString() == song.getId())
                    setlist.removeChild (i, &undoManager);

        getSongsTree().removeChild (song.state, &undoManager);
    }

    Track Show::getTrackById (const juce::String& trackId) const
    {
        for (auto song : getSongsTree())
            if (auto t = song.getChildWithName (ids::TRACKS).getChildWithProperty (ids::id, trackId); t.isValid())
                return { t, &undoManager };

        return {};
    }

    Song Show::getSongOfTrack (const juce::String& trackId) const
    {
        for (auto song : getSongsTree())
            if (song.getChildWithName (ids::TRACKS).getChildWithProperty (ids::id, trackId).isValid())
                return { song, &undoManager };

        return {};
    }

    Track Show::addTrack (const Song& song, const juce::String& trackName, bool midiTrack)
    {
        if (! song.isValid())
            return {};

        auto songState = song.state;   // copie (poignée) : song est const
        auto tracks = songState.getOrCreateChildWithName (ids::TRACKS, &undoManager);

        juce::ValueTree t (ids::TRACK);
        t.setProperty (ids::id,       juce::Uuid().toString(), nullptr);
        t.setProperty (ids::name,     trackName, nullptr);
        t.setProperty (ids::volumeDb, 0.0, nullptr);
        t.setProperty (ids::mute,     false, nullptr);
        t.setProperty (ids::solo,     false, nullptr);

        if (midiTrack)
        {
            t.setProperty (ids::kind, "midi", nullptr);
            t.setProperty (ids::midiChannel, 1, nullptr);
        }

        tracks.appendChild (t, &undoManager);

        // Sa node dans le rack, câblée par défaut vers les sorties 1-2 (audio)
        // ou vers la sortie MIDI (MIDI). Chaque chanson range ses pistes au même endroit :
        // le rack n'affiche que celles de la chanson en cours.
        auto nodeId = rack::trackNodeId (t[ids::id]);
        auto node = addFixedNode (rack::track, nodeId, {}, { 40.0f, 470.0f + 90.0f * (float) (tracks.getNumChildren() - 1) }, &undoManager);
        node.state.setProperty (ids::trackId, t[ids::id], &undoManager);

        if (midiTrack)
        {
            addConnection (nodeId, rack::midiChannel, rack::midiOut, rack::midiChannel);
        }
        else
        {
            addConnection (nodeId, 0, rack::audioOut, 0);
            addConnection (nodeId, 1, rack::audioOut, 1);
        }

        return { t, &undoManager };
    }

    void Show::removeTrack (const Track& track)
    {
        auto trackId = track.getId();
        auto owner = getSongOfTrack (trackId);

        if (owner.isValid())
        {
            auto song = owner;
            for (int e = song.getNumEvents(); --e >= 0;)
                if (auto event = song.getEvent (e); event.getTrackId() == trackId)
                    song.removeEvent (event);

            for (int c = song.getNumMidiClips(); --c >= 0;)
                if (auto clip = song.getMidiClip (c); clip.getTrackId() == trackId)
                    song.removeMidiClip (clip);
        }

        auto nodeId = rack::trackNodeId (trackId);
        removeConnectionsOf (nodeId);
        removeMappingsOf (nodeId);
        removeAutomationOf (nodeId);
        removeLfoTargetsOf (nodeId);
        getNodesTree().removeChild (getNodesTree().getChildWithProperty (ids::id, nodeId), &undoManager);

        auto parent = track.state.getParent();
        parent.removeChild (track.state, &undoManager);
    }

    void Show::migrateSharedTracks()
    {
        // Avant : SHOW/TRACKS, pistes communes à toutes les chansons. Chaque piste va dans la
        // chanson qui l'utilise ; si plusieurs chansons l'utilisent, chacune reçoit sa copie
        // (nouvel identifiant, node dupliquée avec ses câbles, assignations MIDI, valeurs de
        // snapshot, automation). Une piste inutilisée va dans la première chanson.
        auto legacy = state.getChildWithName (ids::TRACKS);
        if (! legacy.isValid())
            return;

        state.removeChild (legacy, nullptr);

        auto songs = getSongsTree();
        auto nodes = getNodesTree(), connections = getConnectionsTree(), mappings = getMappingsTree();

        auto usesTrack = [] (const juce::ValueTree& song, const juce::String& trackId)
        {
            for (auto e : song.getChildWithName (ids::EVENTS))
                if (e[ids::trackId].toString() == trackId)
                    return true;

            for (auto c : song.getChildWithName (ids::MIDICLIPS))
                if (c[ids::trackId].toString() == trackId)
                    return true;

            return false;
        };

        for (auto track : legacy)
        {
            auto oldId = track[ids::id].toString();
            auto oldNode = rack::trackNodeId (oldId);

            juce::Array<juce::ValueTree> users;
            for (auto song : songs)
                if (usesTrack (song, oldId))
                    users.add (song);

            if (users.isEmpty() && songs.getNumChildren() > 0)
                users.add (songs.getChild (0));

            if (users.isEmpty())
            {
                // Aucune chanson : la piste disparaît, avec sa node.
                for (int i = connections.getNumChildren(); --i >= 0;)
                    if (connections.getChild (i)[ids::sourceNode].toString() == oldNode
                         || connections.getChild (i)[ids::destNode].toString() == oldNode)
                        connections.removeChild (i, nullptr);

                nodes.removeChild (nodes.getChildWithProperty (ids::id, oldNode), nullptr);
                continue;
            }

            for (int u = 0; u < users.size(); ++u)
            {
                auto song = users[u];

                if (u == 0)
                {
                    song.getOrCreateChildWithName (ids::TRACKS, nullptr).appendChild (track.createCopy(), nullptr);
                    continue;
                }

                // Copie pour une autre chanson
                auto newId = juce::Uuid().toString();
                auto newNode = rack::trackNodeId (newId);

                auto copy = track.createCopy();
                copy.setProperty (ids::id, newId, nullptr);
                song.getOrCreateChildWithName (ids::TRACKS, nullptr).appendChild (copy, nullptr);

                for (auto e : song.getChildWithName (ids::EVENTS))
                    if (e[ids::trackId].toString() == oldId)
                        e.setProperty (ids::trackId, newId, nullptr);

                for (auto c : song.getChildWithName (ids::MIDICLIPS))
                    if (c[ids::trackId].toString() == oldId)
                        c.setProperty (ids::trackId, newId, nullptr);

                for (auto lane : song.getChildWithName (ids::AUTOMATION))
                    if (lane[ids::nodeId].toString() == oldNode)
                        lane.setProperty (ids::nodeId, newNode, nullptr);

                auto node = nodes.getChildWithProperty (ids::id, oldNode);
                if (! node.isValid())
                    continue;   // projet sans rack : ensureRack créera la node

                auto nodeCopy = node.createCopy();
                nodeCopy.setProperty (ids::id, newNode, nullptr);
                nodeCopy.setProperty (ids::trackId, newId, nullptr);
                nodes.appendChild (nodeCopy, nullptr);

                for (int i = connections.getNumChildren(); --i >= 0;)
                {
                    auto c = connections.getChild (i);
                    auto fromOld = c[ids::sourceNode].toString() == oldNode;
                    auto toOld = c[ids::destNode].toString() == oldNode;

                    if (fromOld || toOld)
                    {
                        auto cableCopy = c.createCopy();
                        if (fromOld) cableCopy.setProperty (ids::sourceNode, newNode, nullptr);
                        if (toOld)   cableCopy.setProperty (ids::destNode, newNode, nullptr);
                        connections.appendChild (cableCopy, nullptr);
                    }
                }

                for (int i = mappings.getNumChildren(); --i >= 0;)
                    if (mappings.getChild (i)[ids::nodeId].toString() == oldNode)
                    {
                        auto mappingCopy = mappings.getChild (i).createCopy();
                        mappingCopy.setProperty (ids::nodeId, newNode, nullptr);
                        mappings.appendChild (mappingCopy, nullptr);
                    }

                for (auto snapshot : getSnapshotsTree())
                    if (auto values = snapshot.getChildWithProperty (ids::nodeId, oldNode); values.isValid())
                    {
                        auto valuesCopy = values.createCopy();
                        valuesCopy.setProperty (ids::nodeId, newNode, nullptr);
                        snapshot.appendChild (valuesCopy, nullptr);
                    }
            }
        }
    }


    int Show::getSetlistSize() const                { return getSetlistTree().getNumChildren(); }

    Song Show::getSetlistSong (int entryIndex) const
    {
        auto entry = getSetlistTree().getChild (entryIndex);
        return entry.isValid() ? getSongById (entry[ids::songId]) : Song();
    }

    int Show::findSetlistEntry (const juce::String& songId) const
    {
        auto setlist = getSetlistTree();
        for (int i = 0; i < setlist.getNumChildren(); ++i)
            if (setlist.getChild (i)[ids::songId].toString() == songId)
                return i;
        return -1;
    }

    void Show::moveSetlistEntry (int fromIndex, int toIndex)
    {
        auto setlist = getSetlistTree();
        if (juce::isPositiveAndBelow (fromIndex, setlist.getNumChildren())
             && juce::isPositiveAndBelow (toIndex, setlist.getNumChildren()))
            setlist.moveChild (fromIndex, toIndex, &undoManager);
    }

    void Show::insertSetlistEntry (const juce::String& songId, int index)
    {
        juce::ValueTree entry (ids::ENTRY);
        entry.setProperty (ids::songId, songId, nullptr);
        getSetlistTree().addChild (entry, index, &undoManager);
    }

    void Show::removeSetlistEntry (int index)
    {
        getSetlistTree().removeChild (index, &undoManager);
    }

    double Show::getSetlistDuration() const
    {
        double total = 0.0;

        for (int i = 0; i < getSetlistSize(); ++i)
            if (auto song = getSetlistSong (i); song.isValid())
                total += song.getLengthInSeconds();

        return total;
    }

    //==========================================================================
    int Show::getNumSetlists() const          { return getSetlistsTree().getNumChildren(); }
    Setlist Show::getSetlist (int index) const { return { getSetlistsTree().getChild (index), &undoManager }; }

    int Show::getActiveSetlistIndex() const
    {
        auto setlists = getSetlistsTree();
        return juce::jmax (0, setlists.indexOf (setlists.getChildWithProperty (ids::id, setlists[ids::activeSetlist])));
    }

    Setlist Show::getActiveSetlist() const    { return getSetlist (getActiveSetlistIndex()); }

    void Show::setActiveSetlist (int index)
    {
        if (auto setlist = getSetlist (index); setlist.isValid())
            getSetlistsTree().setProperty (ids::activeSetlist, setlist.getId(), nullptr);
    }

    Setlist Show::addSetlist (const juce::String& setlistName)
    {
        juce::ValueTree s (ids::SETLIST);
        s.setProperty (ids::id, juce::Uuid().toString(), nullptr);
        s.setProperty (ids::name, setlistName, nullptr);

        getSetlistsTree().appendChild (s, &undoManager);
        setActiveSetlist (getNumSetlists() - 1);
        return { s, &undoManager };
    }

    Setlist Show::duplicateSetlist (const Setlist& source)
    {
        auto copy = source.state.createCopy();
        copy.setProperty (ids::id, juce::Uuid().toString(), nullptr);
        copy.setProperty (ids::name, source.getName() + " (copie)", nullptr);

        getSetlistsTree().appendChild (copy, &undoManager);
        setActiveSetlist (getNumSetlists() - 1);
        return { copy, &undoManager };
    }

    void Show::removeSetlist (const Setlist& setlist)
    {
        if (getNumSetlists() <= 1)
            return;

        auto index = getSetlistsTree().indexOf (setlist.state);
        getSetlistsTree().removeChild (setlist.state, &undoManager);
        setActiveSetlist (juce::jlimit (0, getNumSetlists() - 1, index));
    }

    //==========================================================================
    // Rack
    //==========================================================================
    void RackNode::setName (const juce::String& n)            { state.setProperty (ids::name, n, undo); }
    void RackNode::setPluginState (const juce::String& s)     { state.setProperty (ids::pluginState, s, nullptr); }
    void RackNode::setBypassed (bool b)                       { state.setProperty (ids::bypassed, b, undo); }

    juce::StringArray RackNode::getActiveSongIds() const
    {
        juce::StringArray result;
        result.addTokens (state[ids::activeSongs].toString(), ",", {});
        result.removeEmptyStrings();
        return result;
    }

    bool RackNode::isActiveInSong (const juce::String& songId) const
    {
        return isAlwaysActive() || getActiveSongIds().contains (songId);
    }

    void RackNode::setActivity (bool always, const juce::StringArray& songIds)
    {
        state.setProperty (ids::alwaysActive, always, undo);
        state.setProperty (ids::activeSongs, songIds.joinIntoString (","), undo);
    }

    void RackNode::setModuleConfig (int inputs, int outputs, bool isStereo, int midiInputs)
    {
        // L'enregistreur peut n'avoir aucune entrée audio (seulement du MIDI).
        auto minInputs = getModuleType() == "recorder" ? 0 : 1;

        state.setProperty (ids::modInputs,  juce::jlimit (minInputs, 32, inputs), undo);
        state.setProperty (ids::modOutputs, juce::jlimit (1, 32, outputs), undo);
        state.setProperty (ids::stereo,     isStereo, undo);

        if (getModuleType() == "recorder")
            state.setProperty (ids::modMidiInputs, juce::jlimit (0, 16, midiInputs), undo);
    }

    juce::Colour RackNode::getCustomColour() const
    {
        return juce::Colour::fromString (state[ids::colour].toString());
    }

    void RackNode::setCustomColour (juce::Colour c)   { state.setProperty (ids::colour, c.toString(), undo); }
    void RackNode::clearCustomColour()                { state.removeProperty (ids::colour, undo); }

    void RackNode::setForcedStop (bool stopped)
    {
        // Non annulable : un Ctrl+Z ne doit jamais réactiver une node arrêtée (ni l'arrêter).
        if (stopped)
            state.setProperty (ids::forcedStop, true, nullptr);
        else
            state.removeProperty (ids::forcedStop, nullptr);
    }

    juce::StringArray RackNode::getMidiPorts() const
    {
        juce::StringArray ports;
        ports.addLines (state[ids::midiPorts].toString());
        ports.removeEmptyStrings();
        return ports;
    }

    void RackNode::setMidiPorts (const juce::StringArray& ports)
    {
        state.setProperty (ids::midiPorts, ports.joinIntoString ("\n"), nullptr);
    }

    juce::StringArray RackNode::getHardwarePorts() const
    {
        juce::StringArray ports;
        ports.addLines (state[ids::hwPorts].toString());
        ports.removeEmptyStrings();
        return ports;
    }

    void RackNode::setHardwarePorts (const juce::StringArray& ports)
    {
        state.setProperty (ids::hwPorts, ports.joinIntoString ("\n"), undo);
    }

    void RackNode::setPadLabel (const juce::String& text)   { state.setProperty (ids::padLabel, text, undo); }

    int RackNode::getNumSamples() const
    {
        int count = 0;
        for (auto child : state)
            if (child.hasType (ids::SAMPLE))
                ++count;
        return count;
    }

    RackNode::SampleSlot RackNode::getSample (int index) const
    {
        for (auto child : state)
        {
            if (! child.hasType (ids::SAMPLE))
                continue;

            if (index-- == 0)
            {
                SampleSlot slot;
                slot.state = child;
                slot.file = juce::File (child[ids::file].toString());
                slot.velocityLow = juce::jlimit (0, 127, (int) child.getProperty (ids::velocityLow, 1));
                slot.velocityHigh = juce::jlimit (0, 127, (int) child.getProperty (ids::velocityHigh, 127));
                slot.gainDb = child.getProperty (ids::gainDb, 0.0);
                slot.offset = child.getProperty (ids::sampleOffset, 0.0);
                slot.envelope = automation::fromString (child[ids::envelope].toString());
                return slot;
            }
        }

        return {};
    }

    void RackNode::addSample (const juce::File& file, int velocityLow, int velocityHigh)
    {
        juce::ValueTree s (ids::SAMPLE);
        s.setProperty (ids::id,           juce::Uuid().toString(), nullptr);
        s.setProperty (ids::file,         file.getFullPathName(), nullptr);
        s.setProperty (ids::velocityLow,  juce::jlimit (0, 127, velocityLow), nullptr);
        s.setProperty (ids::velocityHigh, juce::jlimit (0, 127, velocityHigh), nullptr);
        s.setProperty (ids::gainDb,       0.0, nullptr);
        state.appendChild (s, undo);
    }

    void RackNode::removeSample (int index)
    {
        if (auto slot = getSample (index); slot.state.isValid())
            state.removeChild (slot.state, undo);
    }

    void RackNode::setSampleRange (int index, int velocityLow, int velocityHigh)
    {
        if (auto slot = getSample (index); slot.state.isValid())
        {
            slot.state.setProperty (ids::velocityLow,  juce::jlimit (0, 127, velocityLow), undo);
            slot.state.setProperty (ids::velocityHigh, juce::jlimit (0, 127, velocityHigh), undo);
        }
    }

    void RackNode::setSampleGain (int index, double gainDb)
    {
        if (auto slot = getSample (index); slot.state.isValid())
            slot.state.setProperty (ids::gainDb, juce::jlimit (-60.0, 12.0, gainDb), undo);
    }

    void RackNode::setSampleOffset (int index, double seconds)
    {
        if (auto slot = getSample (index); slot.state.isValid())
            slot.state.setProperty (ids::sampleOffset, juce::jlimit (-600.0, 10.0, seconds), undo);
    }

    void RackNode::setSampleEnvelope (int index, const std::vector<automation::Point>& points)
    {
        auto slot = getSample (index);
        if (! slot.state.isValid())
            return;

        if (points.empty())
            slot.state.removeProperty (ids::envelope, undo);
        else
            slot.state.setProperty (ids::envelope, automation::toString (points), undo);
    }

    juce::String RackNode::getPinName (bool isInput, const juce::String& key) const
    {
        juce::StringArray lines;
        lines.addLines (state[isInput ? ids::inputNames : ids::outputNames].toString());

        for (auto& line : lines)
            if (line.upToFirstOccurrenceOf ("\t", false, false) == key)
                return line.fromFirstOccurrenceOf ("\t", false, false);

        return {};
    }

    void RackNode::setPinName (bool isInput, const juce::String& key, const juce::String& name)
    {
        auto& property = isInput ? ids::inputNames : ids::outputNames;

        juce::StringArray lines;
        lines.addLines (state[property].toString());

        for (int i = lines.size(); --i >= 0;)
            if (lines[i].isEmpty() || lines[i].upToFirstOccurrenceOf ("\t", false, false) == key)
                lines.remove (i);

        if (name.trim().isNotEmpty())
            lines.add (key + "\t" + name.trim());

        state.setProperty (property, lines.joinIntoString ("\n"), undo);
    }

    void RackNode::setSnapshotExcluded (bool e)    { state.setProperty (ids::snapshotExcluded, e, undo); }

    bool RackNode::isParameterInSnapshots (const juce::String& paramId) const
    {
        juce::StringArray list;
        list.addLines (state[ids::snapshotParams].toString());
        return list.contains (paramId);
    }

    void RackNode::setParametersInSnapshots (const juce::StringArray& paramIds, bool included)
    {
        juce::StringArray list;
        list.addLines (state[ids::snapshotParams].toString());
        list.removeEmptyStrings();

        for (auto& id : paramIds)
        {
            if (included)
                list.addIfNotAlreadyThere (id);
            else
                list.removeString (id);
        }

        state.setProperty (ids::snapshotParams, list.joinIntoString ("\n"), undo);
    }

    void RackNode::setPosition (juce::Point<float> p)
    {
        state.setProperty (ids::x, juce::jmax (0.0f, p.x), undo);
        state.setProperty (ids::y, juce::jmax (0.0f, p.y), undo);
    }

    RackNode::Pins RackNode::getStoredPins() const
    {
        return { state[ids::numIns], state[ids::numOuts], state[ids::midiIn], state[ids::midiOut] };
    }

    void RackNode::storePins (const Pins& p)
    {
        state.setProperty (ids::numIns,  p.numIns,  nullptr);
        state.setProperty (ids::numOuts, p.numOuts, nullptr);
        state.setProperty (ids::midiIn,  p.midiIn,  nullptr);
        state.setProperty (ids::midiOut, p.midiOut, nullptr);
    }

    void Show::ensureRack()
    {
        auto isNew = ! getRackTree().isValid();
        auto rackTree = state.getOrCreateChildWithName (ids::RACK, nullptr);
        rackTree.getOrCreateChildWithName (ids::NODES, nullptr);
        rackTree.getOrCreateChildWithName (ids::CONNECTIONS, nullptr);
        rackTree.getOrCreateChildWithName (ids::MAPPINGS, nullptr);

        auto ensureFixed = [this] (const juce::String& type, const char* name, juce::Point<float> position)
        {
            if (! getRackNodeById (type).isValid())
                addFixedNode (type, type, juce::String::fromUTF8 (name), position, nullptr);
        };

        ensureFixed (rack::audioIn,  "Entrées audio", { 40.0f, 40.0f });
        ensureFixed (rack::midiIn,   "Entrées MIDI",  { 40.0f, 250.0f });
        ensureFixed (rack::click,    "Clic",          { 40.0f, 350.0f });
        ensureFixed (rack::audioOut, "Sorties audio", { 1000.0f, 40.0f });
        ensureFixed (rack::midiOut,  "Sorties MIDI",  { 1000.0f, 250.0f });
        ensureFixed (rack::console,  "Console",       { 0.0f, 0.0f });

        for (auto songTree : getSongsTree())
        {
            Song song (songTree, &undoManager);

            for (int i = 0; i < song.getNumTracks(); ++i)
            {
                auto track = song.getTrack (i);
                auto nodeId = rack::trackNodeId (track.getId());

                if (getRackNodeById (nodeId).isValid())
                    continue;

                auto node = addFixedNode (rack::track, nodeId, {}, { 40.0f, 470.0f + 90.0f * (float) i }, nullptr);
                node.state.setProperty (ids::trackId, track.getId(), nullptr);

                if (isNew && ! track.isMidi())   // projet d'une version sans rack : on garde le comportement d'avant
                {
                    addConnectionWithUndo (nodeId, 0, rack::audioOut, 0, nullptr);
                    addConnectionWithUndo (nodeId, 1, rack::audioOut, 1, nullptr);
                }
            }
        }

        if (isNew)
        {
            addConnectionWithUndo (rack::click, 0, rack::audioOut, 0, nullptr);
            addConnectionWithUndo (rack::click, 1, rack::audioOut, 1, nullptr);
            addConnectionWithUndo (rack::click, rack::midiChannel, rack::midiOut, rack::midiChannel, nullptr);
        }

        migrateModuleNames();
    }

    void Show::migrateModuleNames()
    {
        // Les modules MIDI ont été renommés : une node qui porte encore l'ancien nom par
        // défaut prend le nouveau (un nom choisi par l'utilisateur est gardé).
        static const char* const renames[][3] = {
            { "midiFilter",    "MIDI Filter",          "Filter" },
            { "euclidean",     "Euclidien",            "Euclidean generator" },
            { "stepSequencer", "Séquenceur",           "Sequencer" },
            { "velocityToCc",  "Vélocité vers CC",     "Velocity to CC" },
            { "volumeToCc",    "Volume vers CC",       "Volume to CC" },
            { "midiComp",      "MIDI comp",            "Comp" },
        };

        for (auto n : getNodesTree())
        {
            // La sortie MIDI unique est devenue « Sorties MIDI » (une broche par appareil)
            if (n[ids::type].toString() == rack::midiOut && n[ids::name].toString() == "Sortie MIDI")
                n.setProperty (ids::name, juce::String ("Sorties MIDI"), nullptr);

            if (n[ids::type].toString() != rack::module)
                continue;

            for (auto& r : renames)
                if (n[ids::moduleType].toString() == r[0] && n[ids::name].toString() == juce::String::fromUTF8 (r[1]))
                    n.setProperty (ids::name, juce::String::fromUTF8 (r[2]), nullptr);
        }
    }

    RackNode Show::addFixedNode (const juce::String& type, const juce::String& nodeId,
                                 const juce::String& nodeName, juce::Point<float> position, juce::UndoManager* um)
    {
        juce::ValueTree n (ids::NODE);
        n.setProperty (ids::id,   nodeId, nullptr);
        n.setProperty (ids::type, type, nullptr);
        n.setProperty (ids::name, nodeName, nullptr);
        n.setProperty (ids::x,    position.x, nullptr);
        n.setProperty (ids::y,    position.y, nullptr);

        getNodesTree().appendChild (n, um);
        return { n, &undoManager };
    }

    int      Show::getNumRackNodes() const              { return getNodesTree().getNumChildren(); }
    RackNode Show::getRackNode (int index) const        { return { getNodesTree().getChild (index), &undoManager }; }

    RackNode Show::getRackNodeById (const juce::String& nodeId) const
    {
        return { getNodesTree().getChildWithProperty (ids::id, nodeId), &undoManager };
    }

    RackNode Show::addPluginNode (const juce::String& nodeName, const juce::String& description, juce::Point<float> position)
    {
        juce::ValueTree n (ids::NODE);
        n.setProperty (ids::id,       juce::Uuid().toString(), nullptr);
        n.setProperty (ids::type,     rack::plugin, nullptr);
        n.setProperty (ids::name,     nodeName, nullptr);
        n.setProperty (ids::x,        position.x, nullptr);
        n.setProperty (ids::y,        position.y, nullptr);
        n.setProperty (ids::plugin,   description, nullptr);
        n.setProperty (ids::bypassed, false, nullptr);

        getNodesTree().appendChild (n, &undoManager);
        return { n, &undoManager };
    }

    RackNode Show::addModuleNode (const juce::String& type, const juce::String& nodeName, juce::Point<float> position)
    {
        // Configurations par défaut (types : voir Engine/Modules.h)
        auto inputs  = type == "mixer" ? 4 : type == "recorder" ? 8 : 1;
        auto outputs = (type == "router" || type == "mixer") ? 2 : type == "euclidean" ? 4 : 1;

        juce::ValueTree n (ids::NODE);
        n.setProperty (ids::id,         juce::Uuid().toString(), nullptr);
        n.setProperty (ids::type,       rack::module, nullptr);
        n.setProperty (ids::moduleType, type, nullptr);
        n.setProperty (ids::name,       nodeName, nullptr);
        n.setProperty (ids::x,          position.x, nullptr);
        n.setProperty (ids::y,          position.y, nullptr);
        n.setProperty (ids::modInputs,  inputs, nullptr);
        n.setProperty (ids::modOutputs, outputs, nullptr);
        n.setProperty (ids::stereo,     false, nullptr);   // mono par défaut

        getNodesTree().appendChild (n, &undoManager);
        return { n, &undoManager };
    }

    void Show::removeRackNode (const RackNode& node)
    {
        if (! node.isRemovable())
            return;

        removeConnectionsOf (node.getId());
        removeMappingsOf (node.getId());
        removeAutomationOf (node.getId());
        removeLfoTargetsOf (node.getId());
        getNodesTree().removeChild (node.state, &undoManager);
    }

    //==========================================================================
    juce::ValueTree Show::copyRackNodes (const juce::StringArray& nodeIds) const
    {
        juce::ValueTree copy (ids::BLUEPRINT);
        juce::ValueTree nodes (ids::NODES), connections (ids::CONNECTIONS);
        juce::StringArray kept;

        // Coin haut-gauche de l'ensemble : les positions deviennent relatives.
        auto left = std::numeric_limits<float>::max(), top = std::numeric_limits<float>::max();

        for (auto& id : nodeIds)
            if (auto node = getRackNodeById (id); node.isRemovable() && ! kept.contains (id))
            {
                kept.add (id);
                left = juce::jmin (left, node.getPosition().x);
                top  = juce::jmin (top,  node.getPosition().y);
            }

        for (auto& id : kept)
        {
            auto n = getRackNodeById (id).state.createCopy();
            n.setProperty (ids::x, (float) n[ids::x] - left, nullptr);
            n.setProperty (ids::y, (float) n[ids::y] - top, nullptr);

            // Les chansons sont propres au projet : actif partout.
            n.setProperty (ids::alwaysActive, true, nullptr);
            n.removeProperty (ids::activeSongs, nullptr);
            nodes.appendChild (n, nullptr);
        }

        // Seulement les câbles entre deux nodes copiées
        for (auto c : getConnectionsTree())
        {
            RackConnection connection (c);

            if (kept.contains (connection.getSourceNode()) && kept.contains (connection.getDestNode()))
                connections.appendChild (c.createCopy(), nullptr);
        }

        copy.appendChild (nodes, nullptr);
        copy.appendChild (connections, nullptr);
        return copy;
    }

    juce::StringArray Show::pasteRackNodes (const juce::ValueTree& copy, juce::Point<float> topLeft)
    {
        auto nodes = copy.getChildWithName (ids::NODES).createCopy();
        juce::StringArray created;

        if (! nodes.isValid())
            return created;

        // Nouveaux identifiants : nodes et tout ce qu'elles contiennent (actions de macro…).
        std::map<juce::String, juce::String> remap;

        std::function<void (const juce::ValueTree&)> collect = [&] (const juce::ValueTree& v)
        {
            if (auto id = v[ids::id].toString(); id.isNotEmpty() && remap.count (id) == 0)
                remap[id] = juce::Uuid().toString();

            for (auto child : v)
                collect (child);
        };

        std::function<void (juce::ValueTree&)> apply = [&] (juce::ValueTree& v)
        {
            for (int i = 0; i < v.getNumProperties(); ++i)
            {
                auto name = v.getPropertyName (i);
                if (auto it = remap.find (v[name].toString()); v[name].isString() && it != remap.end())
                    v.setProperty (name, it->second, nullptr);
            }

            for (auto child : v)
                apply (child);
        };

        collect (nodes);

        for (auto n : nodes)
        {
            auto type = n[ids::type].toString();
            if (type != rack::plugin && type != rack::module)
                continue;   // seules les nodes ajoutées par l'utilisateur

            auto node = n.createCopy();
            apply (node);
            node.setProperty (ids::x, std::round ((topLeft.x + (float) n[ids::x]) / 8.0f) * 8.0f, nullptr);
            node.setProperty (ids::y, std::round ((topLeft.y + (float) n[ids::y]) / 8.0f) * 8.0f, nullptr);

            getNodesTree().appendChild (node, &undoManager);
            created.add (node[ids::id].toString());
        }

        for (auto c : copy.getChildWithName (ids::CONNECTIONS))
        {
            RackConnection connection (c);
            auto source = remap.find (connection.getSourceNode());
            auto dest   = remap.find (connection.getDestNode());

            if (source != remap.end() && dest != remap.end()
                 && created.contains (source->second) && created.contains (dest->second))
                addConnectionWithUndo (source->second, connection.getSourceChannel(),
                                       dest->second, connection.getDestChannel(), &undoManager);
        }

        return created;
    }

    int Show::getNumConnections() const                   { return getConnectionsTree().getNumChildren(); }
    RackConnection Show::getConnection (int index) const   { return RackConnection (getConnectionsTree().getChild (index)); }

    bool Show::hasConnection (const juce::String& source, int sourceChannel,
                              const juce::String& dest, int destChannel) const
    {
        for (auto c : getConnectionsTree())
        {
            RackConnection connection (c);

            if (connection.getSourceNode() == source && connection.getSourceChannel() == sourceChannel
                 && connection.getDestNode() == dest && connection.getDestChannel() == destChannel)
                return true;
        }

        return false;
    }

    void Show::addConnection (const juce::String& source, int sourceChannel,
                              const juce::String& dest, int destChannel)
    {
        addConnectionWithUndo (source, sourceChannel, dest, destChannel, &undoManager);
    }

    void Show::addConnectionWithUndo (const juce::String& source, int sourceChannel,
                                      const juce::String& dest, int destChannel, juce::UndoManager* um)
    {
        // Pas de doublon, pas de boucle sur soi-même, pas de mélange audio / MIDI.
        // (Entrées / sorties MIDI en plus d'un module : -2, -3… ; voir rack::extraMidiChannel.)
        auto sourceMidi = sourceChannel <= rack::midiChannel, destMidi = destChannel <= rack::midiChannel;

        if (source == dest || sourceMidi != destMidi
             || hasConnection (source, sourceChannel, dest, destChannel))
            return;

        juce::ValueTree c (ids::CONNECTION);
        c.setProperty (ids::sourceNode,    source, nullptr);
        c.setProperty (ids::sourceChannel, sourceChannel, nullptr);
        c.setProperty (ids::destNode,      dest, nullptr);
        c.setProperty (ids::destChannel,   destChannel, nullptr);
        getConnectionsTree().appendChild (c, um);
    }

    void Show::removeConnection (const RackConnection& connection)
    {
        getConnectionsTree().removeChild (connection.state, &undoManager);
    }

    void Show::removeConnectionsOf (const juce::String& nodeId)
    {
        auto connections = getConnectionsTree();

        for (int i = connections.getNumChildren(); --i >= 0;)
        {
            RackConnection c (connections.getChild (i));
            if (c.getSourceNode() == nodeId || c.getDestNode() == nodeId)
                connections.removeChild (i, &undoManager);
        }
    }

    //==========================================================================
    // Assignations MIDI
    //==========================================================================
    juce::String MidiMapping::describe() const
    {
        juce::String text ("CC " + juce::String (getCC()));
        text << juce::String::fromUTF8 (" · ") << (getChannel() == 0 ? juce::String (rc::tr ("tous canaux"))
                                                                      : rc::tr ("canal ") + juce::String (getChannel()));
        text << juce::String::fromUTF8 (" · ") << (getDevice().isEmpty() ? juce::String (rc::tr ("tous les ports")) : getDevice());

        if (isToggle())
            text << rc::tr (" (bascule)");

        return text;
    }

    int         Show::getNumMidiMappings() const          { return getMappingsTree().getNumChildren(); }
    MidiMapping Show::getMidiMapping (int index) const    { return MidiMapping (getMappingsTree().getChild (index)); }

    MidiMapping Show::findMidiMapping (const juce::String& node, const juce::String& param) const
    {
        for (auto m : getMappingsTree())
            if (m[ids::nodeId].toString() == node && m[ids::paramId].toString() == param)
                return MidiMapping (m);

        return {};
    }

    void Show::setMidiMapping (const juce::String& node, const juce::String& param,
                               const juce::String& midiDevice, int midiChannel, int controller,
                               float min, float max, bool isToggle)
    {
        auto existing = findMidiMapping (node, param);
        auto m = existing.isValid() ? existing.state : juce::ValueTree (ids::MAPPING);

        m.setProperty (ids::nodeId,   node, &undoManager);
        m.setProperty (ids::paramId,  param, &undoManager);
        m.setProperty (ids::device,   midiDevice, &undoManager);
        m.setProperty (ids::channel,  juce::jlimit (0, 16, midiChannel), &undoManager);
        m.setProperty (ids::cc,       juce::jlimit (0, 127, controller), &undoManager);
        m.setProperty (ids::minValue, juce::jlimit (0.0f, 1.0f, min), &undoManager);
        m.setProperty (ids::maxValue, juce::jlimit (0.0f, 1.0f, max), &undoManager);
        m.setProperty (ids::toggle,   isToggle, &undoManager);

        if (! existing.isValid())
            getMappingsTree().appendChild (m, &undoManager);
    }

    void Show::removeMidiMapping (const juce::String& node, const juce::String& param)
    {
        if (auto m = findMidiMapping (node, param); m.isValid())
            getMappingsTree().removeChild (m.state, &undoManager);
    }

    void Show::removeMappingsOf (const juce::String& node)
    {
        auto mappings = getMappingsTree();

        for (int i = mappings.getNumChildren(); --i >= 0;)
            if (mappings.getChild (i)[ids::nodeId].toString() == node)
                mappings.removeChild (i, &undoManager);
    }

    //==========================================================================
    void Lfo::setName (const juce::String& n)     { state.setProperty (ids::name, n, undo); }
    void Lfo::setShape (Shape s)                  { state.setProperty (ids::shape, (int) s, undo); }
    void Lfo::setAmplitude (float a)              { state.setProperty (ids::amplitude, juce::jlimit (0.0f, 1.0f, a), undo); }
    void Lfo::setOffset (float o)                 { state.setProperty (ids::lfoOffset, juce::jlimit (0.0f, 1.0f, o), undo); }
    void Lfo::setSynced (bool s)                  { state.setProperty (ids::sync, s, undo); }
    void Lfo::setHz (double f)                    { state.setProperty (ids::hz, juce::jlimit (0.01, 40.0, f), undo); }
    void Lfo::setCycleBeats (double b)            { state.setProperty (ids::cycleBeats, juce::jlimit (0.0625, 256.0, b), undo); }
    void Lfo::setPhase (float p)                  { state.setProperty (ids::phase, juce::jlimit (0.0f, 1.0f, p), undo); }

    Lfo::Target Lfo::getTarget (int index) const
    {
        auto t = state.getChild (index);
        return { t[ids::nodeId].toString(), t[ids::paramId].toString(),
                 (float) t.getProperty (ids::minValue, 0.0f), (float) t.getProperty (ids::maxValue, 1.0f) };
    }

    void Lfo::addTarget (const juce::String& nodeId, const juce::String& paramId)
    {
        for (auto t : state)
            if (t[ids::nodeId].toString() == nodeId && t[ids::paramId].toString() == paramId)
                return;   // déjà affecté

        juce::ValueTree t (ids::TARGET);
        t.setProperty (ids::nodeId, nodeId, nullptr);
        t.setProperty (ids::paramId, paramId, nullptr);
        t.setProperty (ids::minValue, 0.0f, nullptr);
        t.setProperty (ids::maxValue, 1.0f, nullptr);
        state.appendChild (t, undo);
    }

    void Lfo::removeTarget (int index)            { state.removeChild (index, undo); }

    void Lfo::setTargetRange (int index, float min, float max)
    {
        auto t = state.getChild (index);
        t.setProperty (ids::minValue, juce::jlimit (0.0f, 1.0f, min), undo);
        t.setProperty (ids::maxValue, juce::jlimit (0.0f, 1.0f, max), undo);
    }

    float Lfo::waveAt (Shape shape, double phase)
    {
        auto p = phase - std::floor (phase);

        switch (shape)
        {
            case Shape::square:    return p < 0.5 ? 1.0f : -1.0f;
            case Shape::triangle:
            {
                auto q = p - 0.25;
                q -= std::floor (q);
                return (float) (4.0 * std::abs (q - 0.5) - 1.0);
            }
            case Shape::sine:
            default:               return (float) std::sin (juce::MathConstants<double>::twoPi * p);
        }
    }

    int Show::getNumLfos() const                  { return getLfosTree().getNumChildren(); }
    Lfo Show::getLfo (int index) const            { return { getLfosTree().getChild (index), &undoManager }; }
    Lfo Show::getLfoById (const juce::String& lfoId) const   { return { getLfosTree().getChildWithProperty (ids::id, lfoId), &undoManager }; }

    Lfo Show::addLfo (const juce::String& lfoName)
    {
        juce::ValueTree l (ids::LFO);
        l.setProperty (ids::id, juce::Uuid().toString(), nullptr);
        l.setProperty (ids::name, lfoName, nullptr);
        l.setProperty (ids::shape, 0, nullptr);
        l.setProperty (ids::amplitude, 1.0f, nullptr);
        l.setProperty (ids::lfoOffset, 0.0f, nullptr);
        l.setProperty (ids::sync, true, nullptr);
        l.setProperty (ids::hz, 1.0, nullptr);
        l.setProperty (ids::cycleBeats, 4.0, nullptr);
        l.setProperty (ids::phase, 0.0f, nullptr);

        state.getOrCreateChildWithName (ids::LFOS, &undoManager).appendChild (l, &undoManager);
        return { l, &undoManager };
    }

    void Show::removeLfo (const Lfo& lfo)         { getLfosTree().removeChild (lfo.state, &undoManager); }

    void Show::removeLfoTargetsOf (const juce::String& node)
    {
        for (auto lfo : getLfosTree())
            for (int i = lfo.getNumChildren(); --i >= 0;)
                if (lfo.getChild (i)[ids::nodeId].toString() == node)
                    lfo.removeChild (i, &undoManager);
    }

    void Show::removeAutomationOf (const juce::String& node)
    {
        for (auto song : getSongsTree())
        {
            auto lanes = song.getChildWithName (ids::AUTOMATION);

            for (int i = lanes.getNumChildren(); --i >= 0;)
                if (lanes.getChild (i)[ids::nodeId].toString() == node)
                    lanes.removeChild (i, &undoManager);
        }
    }

    //==========================================================================
    void Setlist::setName (const juce::String& n)     { state.setProperty (ids::name, n, undo); }

    juce::String Setlist::getSongId (int entryIndex) const
    {
        return state.getChild (entryIndex)[ids::songId];
    }

    juce::String formatDuration (double seconds)
    {
        auto total = juce::roundToInt (juce::jmax (0.0, seconds));
        auto h = total / 3600, m = (total / 60) % 60, s = total % 60;

        if (h > 0)
            return juce::String (h) + ":" + juce::String (m).paddedLeft ('0', 2) + ":" + juce::String (s).paddedLeft ('0', 2);

        return juce::String (m) + ":" + juce::String (s).paddedLeft ('0', 2);
    }

    //==========================================================================
    // Snapshots
    //==========================================================================
    void Snapshot::setName (const juce::String& n)    { state.setProperty (ids::name, n, undo); }

    void Snapshot::setValues (const std::map<juce::String, juce::String>& valuesByNode)
    {
        state.removeAllChildren (undo);

        for (auto& [nodeId, text] : valuesByNode)
        {
            juce::ValueTree v (ids::NODEVALUES);
            v.setProperty (ids::nodeId, nodeId, nullptr);
            v.setProperty (ids::values, text, nullptr);
            state.appendChild (v, undo);
        }
    }

    int      Show::getNumSnapshots() const               { return getSnapshotsTree().getNumChildren(); }
    Snapshot Show::getSnapshot (int index) const         { return { getSnapshotsTree().getChild (index), &undoManager }; }

    int Show::indexOfSnapshot (const juce::String& snapshotId) const
    {
        if (snapshotId.isEmpty())
            return -1;

        auto tree = getSnapshotsTree();
        return tree.indexOf (tree.getChildWithProperty (ids::id, snapshotId));
    }

    Snapshot Show::addSnapshot (const juce::String& snapshotName)
    {
        juce::ValueTree s (ids::SNAPSHOT);
        s.setProperty (ids::id, juce::Uuid().toString(), nullptr);
        s.setProperty (ids::name, snapshotName, nullptr);
        getSnapshotsTree().appendChild (s, &undoManager);
        return { s, &undoManager };
    }

    void Show::removeSnapshot (const Snapshot& snapshot)
    {
        getSnapshotsTree().removeChild (snapshot.state, &undoManager);
    }

    void Show::moveSnapshot (int fromIndex, int toIndex)
    {
        auto tree = getSnapshotsTree();
        if (juce::isPositiveAndBelow (fromIndex, tree.getNumChildren()) && juce::isPositiveAndBelow (toIndex, tree.getNumChildren()))
            tree.moveChild (fromIndex, toIndex, &undoManager);
    }

    bool Show::isSnapshotPcEnabled() const               { return getSnapshotsTree()[ids::pcEnabled]; }
    int  Show::getSnapshotPcChannel() const              { return getSnapshotsTree()[ids::pcChannel]; }
    juce::String Show::getSnapshotPcDevice() const       { return getSnapshotsTree()[ids::pcDevice]; }

    void Show::setSnapshotPc (bool enabled, int channel, const juce::String& device)
    {
        auto tree = getSnapshotsTree();
        tree.setProperty (ids::pcEnabled, enabled, &undoManager);
        tree.setProperty (ids::pcChannel, juce::jlimit (0, 16, channel), &undoManager);
        tree.setProperty (ids::pcDevice, device, &undoManager);
    }

    ClickSettings Show::getClick() const
    {
        return { state.getChildWithName (ids::CLICK), &undoManager };
    }
}
