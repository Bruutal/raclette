#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Engine/ShowEngine.h"
#include "../Engine/SampleLauncher.h"
#include "Dialogs.h"
#include "Icons.h"
#include "Strings.h"
#include "Theme.h"

namespace ui
{
    /**
        Édition d'un sample d'un Sample launcher : décalage et enveloppe de volume.

          - L'axe est le temps depuis le coup (0 : la note). Glisser la forme d'onde la décale :
            à droite, le son part plus tard ; à gauche, ce qui passe avant 0 n'est pas joué.
          - Enveloppe, mêmes gestes que l'automation : double-clic pour ajouter un point, glisser
            pour le déplacer, double-clic sur un point pour saisir ses valeurs, clic droit pour le
            supprimer. Ses points suivent le son quand on le décale.
          - Molette : défiler ; Ctrl/Cmd + molette : zoom.

        Rien n'est écrit dans les fichiers : tout est dans le modèle (annulable). Un glisser n'y est
        reporté qu'à la fin, en une seule étape d'annulation.
    */
    class SampleWaveView : public juce::Component,
                           public juce::SettableTooltipClient
    {
    public:
        using Point = rc::automation::Point;

        std::function<void (double)> onOffsetChanged;                       // fin d'un glisser
        std::function<void (double)> onOffsetPreview;                       // pendant le glisser
        std::function<void (const std::vector<Point>&)> onEnvelopeChanged;

        /** `sameSample` : garde le zoom et le défilement. */
        void setSample (std::shared_ptr<const rc::modules::SampleAudio> newAudio, double newOffset,
                        std::vector<Point> newEnvelope, juce::Colour newColour, bool sameSample)
        {
            if (newAudio != audio)
            {
                audio = std::move (newAudio);
                buildPeaks();
                sameSample = sameSample && audio != nullptr && viewLength > 0.0;
            }

            if (drag == Drag::none)
            {
                offset = newOffset;
                envelope = std::move (newEnvelope);
            }

            colour = newColour;

            if (! sameSample)
                showAll();

            repaint();
        }

        void showAll()
        {
            auto start = juce::jmin (0.0, offset), end = juce::jmax (0.1, offset + length());
            auto margin = (end - start) * 0.03;
            viewStart = start - margin;
            viewLength = end - start + 2.0 * margin;
            repaint();
        }

        void zoom (double factor, float anchorX)
        {
            auto anchor = xToTime (anchorX);
            auto ratio = anchorX / (float) juce::jmax (1, getWidth());
            viewLength = juce::jlimit (0.002, juce::jmax (1.0, length() + std::abs (offset)) * 1.5, viewLength * factor);
            viewStart = anchor - ratio * viewLength;
            clampView();
        }

        double length() const
        {
            return audio != nullptr ? audio->buffer.getNumSamples() / audio->sampleRate : 0.0;
        }

        //======================================================================
        void paint (juce::Graphics& g) override
        {
            auto& palette = ui::theme::palette();
            auto r = getLocalBounds().toFloat();
            g.setColour (palette.base.darker (0.25f));
            g.fillRoundedRectangle (r, 4.0f);

            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (getLocalBounds());

            paintGrid (g);

            if (audio == nullptr || audio->buffer.getNumSamples() == 0)
            {
                g.setColour (juce::Colours::white.withAlpha (0.5f));
                g.drawText (ui::text ("Fichier introuvable ou illisible"), r, juce::Justification::centred);
                return;
            }

            paintWaveform (g);

            // Ce qui est avant le coup n'est pas joué
            auto zero = timeToX (0.0);
            if (zero > 0.0f)
            {
                g.setColour (palette.base.darker (0.25f).withAlpha (0.7f));
                g.fillRect (juce::Rectangle<float> (0.0f, 0.0f, juce::jmin (zero, r.getWidth()), r.getHeight()));
            }

            g.setColour (palette.play);
            g.fillRect (zero - 0.75f, 0.0f, 1.5f, r.getHeight());

            paintEnvelope (g);
        }

        void resized() override   { if (viewLength <= 0.0) showAll(); }

        //======================================================================
        void mouseDown (const juce::MouseEvent& e) override
        {
            drag = Drag::none;
            moved = false;

            if (audio == nullptr)
                return;

            auto point = pointAt (e.position);

            if (e.mods.isPopupMenu())
            {
                if (point >= 0)
                {
                    envelope.erase (envelope.begin() + point);
                    commitEnvelope();
                }
                return;
            }

            if (point >= 0)
            {
                drag = Drag::point;
                dragPoint = point;
            }
            else
            {
                drag = Drag::offset;
            }

            offsetAtDown = offset;
            repaint();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (drag == Drag::none || (! moved && ! e.mouseWasDraggedSinceMouseDown()))
                return;

            moved = true;

            if (drag == Drag::offset)
            {
                offset = clampOffset (offsetAtDown + e.getDistanceFromDragStartX() * viewLength / juce::jmax (1, getWidth()));

                if (onOffsetPreview != nullptr)
                    onOffsetPreview (offset);
            }
            else if (juce::isPositiveAndBelow (dragPoint, (int) envelope.size()))
            {
                // Le point reste entre ses voisins
                auto low  = dragPoint > 0 ? envelope[(size_t) dragPoint - 1].beat : 0.0;
                auto high = dragPoint + 1 < (int) envelope.size() ? envelope[(size_t) dragPoint + 1].beat : length();
                auto& p = envelope[(size_t) dragPoint];
                p.beat  = juce::jlimit (low, juce::jmax (low, high), xToTime (e.position.x) - offset);
                p.value = yToValue (e.position.y);
            }

            repaint();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            auto finished = drag;
            drag = Drag::none;

            if (moved)
            {
                moved = false;

                if (finished == Drag::offset && onOffsetChanged != nullptr)
                    onOffsetChanged (offset);
                else if (finished == Drag::point)
                    commitEnvelope();
            }

            repaint();
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            drag = Drag::none;

            if (audio == nullptr || e.mods.isPopupMenu())
                return;

            if (auto point = pointAt (e.position); point >= 0)
            {
                editPoint (point);
                return;
            }

            envelope.push_back ({ juce::jlimit (0.0, length(), xToTime (e.position.x) - offset), yToValue (e.position.y) });
            std::stable_sort (envelope.begin(), envelope.end(), [] (const Point& a, const Point& b) { return a.beat < b.beat; });
            commitEnvelope();
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            setMouseCursor (audio == nullptr ? juce::MouseCursor::NormalCursor
                          : pointAt (e.position) >= 0 ? juce::MouseCursor::PointingHandCursor
                                                      : juce::MouseCursor::LeftRightResizeCursor);
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
        {
            if (e.mods.isCommandDown())
            {
                zoom (std::pow (2.0, -wheel.deltaY * 2.0), e.position.x);
            }
            else
            {
                auto delta = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
                viewStart -= delta * viewLength * 0.5;
                clampView();
            }
        }

    private:
        enum class Drag { none, offset, point };
        static constexpr int peakBlock = 64;
        static constexpr float edge = 10.0f;   // marge en haut et en bas : 100 % et 0 % restent saisissables

        float timeToX (double t) const    { return (float) ((t - viewStart) / viewLength * getWidth()); }
        double xToTime (float x) const    { return viewStart + x / (double) juce::jmax (1, getWidth()) * viewLength; }

        float valueToY (float v) const    { return edge + (1.0f - v) * ((float) getHeight() - 2.0f * edge); }
        float yToValue (float y) const
        {
            return juce::jlimit (0.0f, 1.0f, 1.0f - (y - edge) / juce::jmax (1.0f, (float) getHeight() - 2.0f * edge));
        }

        double clampOffset (double o) const   { return juce::jlimit (-length(), 10.0, o); }

        void clampView()
        {
            auto low = juce::jmin (0.0, offset), high = juce::jmax (0.0, offset + length());
            viewStart = juce::jlimit (low - viewLength * 0.5, juce::jmax (low, high) - viewLength * 0.5, viewStart);
            repaint();
        }

        int pointAt (juce::Point<float> p) const
        {
            auto best = -1;
            auto bestDistance = 8.0f;

            for (int i = 0; i < (int) envelope.size(); ++i)
            {
                auto& point = envelope[(size_t) i];
                auto distance = p.getDistanceFrom ({ timeToX (point.beat + offset), valueToY (point.value) });

                if (distance <= bestDistance)
                {
                    best = i;
                    bestDistance = distance;
                }
            }

            return best;
        }

        void commitEnvelope()
        {
            repaint();

            if (onEnvelopeChanged != nullptr)
                onEnvelopeChanged (envelope);
        }

        void editPoint (int index)
        {
            auto point = envelope[(size_t) index];

            // Position comptée depuis le coup, comme sur l'axe
            ui::askForValues (dialog, ui::text ("Point de l'enveloppe"), {},
                              { { ui::text ("Position (ms)"), juce::String ((point.beat + offset) * 1000.0, 1) },
                                { ui::text ("Volume (%)"),    juce::String (point.value * 100.0f, 1) } },
                              [safe = juce::Component::SafePointer<SampleWaveView> (this), index] (const juce::StringArray& values)
            {
                if (safe == nullptr || ! juce::isPositiveAndBelow (index, (int) safe->envelope.size()))
                    return false;

                auto isNumber = [] (const juce::String& s)   { return s.containsAnyOf ("0123456789"); };
                if (! isNumber (values[0]) || ! isNumber (values[1]))
                    return false;

                auto number = [] (const juce::String& s)   { return s.replaceCharacter (',', '.').getDoubleValue(); };
                auto& points = safe->envelope;
                auto& p = points[(size_t) index];
                p.beat  = juce::jlimit (0.0, safe->length(), number (values[0]) / 1000.0 - safe->offset);
                p.value = juce::jlimit (0.0f, 1.0f, (float) (number (values[1]) / 100.0));
                std::stable_sort (points.begin(), points.end(), [] (const Point& a, const Point& b) { return a.beat < b.beat; });
                safe->commitEnvelope();
                return true;
            });
        }

        //======================================================================
        /** Minimum et maximum par bloc de 64 échantillons : les longs fichiers restent légers à dessiner. */
        void buildPeaks()
        {
            peaks.clear();
            if (audio == nullptr)
                return;

            auto n = audio->buffer.getNumSamples();
            peaks.reserve ((size_t) (n / peakBlock + 1));

            for (int start = 0; start < n; start += peakBlock)
                peaks.push_back (rangeOf (start, juce::jmin (n, start + peakBlock)));
        }

        juce::Range<float> rangeOf (int start, int end) const
        {
            auto range = audio->buffer.findMinMax (0, start, end - start);
            for (int ch = 1; ch < audio->buffer.getNumChannels(); ++ch)
                range = range.getUnionWith (audio->buffer.findMinMax (ch, start, end - start));
            return range;
        }

        void paintWaveform (juce::Graphics& g)
        {
            auto n = audio->buffer.getNumSamples();
            auto mid = (float) getHeight() * 0.5f, half = mid - edge;
            auto clip = g.getClipBounds();

            juce::RectangleList<float> bars;

            for (int x = juce::jmax (0, clip.getX()); x < juce::jmin (getWidth(), clip.getRight()); ++x)
            {
                auto from = (juce::int64) std::floor ((xToTime ((float) x) - offset) * audio->sampleRate);
                auto to   = (juce::int64) std::floor ((xToTime ((float) x + 1.0f) - offset) * audio->sampleRate) + 1;

                if (to <= 0 || from >= n)
                    continue;

                auto start = (int) juce::jmax ((juce::int64) 0, from), end = (int) juce::jmin ((juce::int64) n, to);
                juce::Range<float> range;

                if (end - start >= 2 * peakBlock)
                {
                    range = peaks[(size_t) (start / peakBlock)];
                    for (auto b = start / peakBlock + 1; b < end / peakBlock; ++b)
                        range = range.getUnionWith (peaks[(size_t) b]);
                }
                else
                {
                    range = rangeOf (start, end);
                }

                auto top = mid - juce::jlimit (-1.0f, 1.0f, range.getEnd()) * half;
                auto bottom = mid - juce::jlimit (-1.0f, 1.0f, range.getStart()) * half;
                bars.addWithoutMerging ({ (float) x, top, 1.0f, juce::jmax (1.0f, bottom - top) });
            }

            g.setColour (colour.withAlpha (0.75f));
            g.fillRectList (bars);
        }

        void paintGrid (juce::Graphics& g)
        {
            // Un trait tous les 80 pixels environ, sur une valeur ronde (1, 2, 5, 10… ms)
            auto wanted = viewLength * 80.0 / juce::jmax (1, getWidth());
            auto step = std::pow (10.0, std::floor (std::log10 (wanted)));
            step *= wanted / step > 5.0 ? 10.0 : wanted / step > 2.0 ? 5.0 : wanted / step > 1.0 ? 2.0 : 1.0;

            g.setFont (juce::Font (juce::FontOptions (10.5f)));

            for (auto k = (juce::int64) std::ceil (viewStart / step); k * step < viewStart + viewLength; ++k)
            {
                auto x = timeToX (k * step);
                g.setColour (juce::Colours::white.withAlpha (0.08f));
                g.fillRect (x, 0.0f, 1.0f, (float) getHeight());
                g.setColour (juce::Colours::white.withAlpha (0.45f));

                auto seconds = k * step;
                auto label = step >= 0.1 ? juce::String (seconds, 1) + " s"
                                         : juce::String (seconds * 1000.0, step < 0.001 ? 1 : 0) + " ms";
                g.drawText (label, juce::Rectangle<float> (x + 3.0f, (float) getHeight() - 14.0f, 70.0f, 13.0f),
                            juce::Justification::centredLeft);
            }
        }

        void paintEnvelope (juce::Graphics& g)
        {
            auto line = juce::Colours::white;
            auto startX = timeToX (offset), endX = timeToX (offset + length());

            juce::Path path;
            path.startNewSubPath (startX, valueToY (envelope.empty() ? 1.0f : envelope.front().value));
            for (auto& p : envelope)
                path.lineTo (timeToX (p.beat + offset), valueToY (p.value));
            path.lineTo (endX, valueToY (envelope.empty() ? 1.0f : envelope.back().value));

            g.setColour (line.withAlpha (envelope.empty() ? 0.35f : 0.9f));
            g.strokePath (path, juce::PathStrokeType (1.5f));

            for (int i = 0; i < (int) envelope.size(); ++i)
            {
                auto& p = envelope[(size_t) i];
                auto x = timeToX (p.beat + offset), y = valueToY (p.value);
                auto dragged = drag == Drag::point && i == dragPoint;

                g.setColour (dragged ? ui::theme::palette().play : line);
                g.fillEllipse (x - 4.0f, y - 4.0f, 8.0f, 8.0f);

                if (dragged)
                {
                    auto text = juce::String ((p.beat + offset) * 1000.0, 1) + " ms   "
                                  + juce::String (juce::roundToInt (p.value * 100.0f)) + " %";
                    auto box = juce::Rectangle<float> (x + 8.0f, y - 18.0f, 130.0f, 16.0f)
                                 .constrainedWithin (getLocalBounds().toFloat());
                    g.setFont (juce::Font (juce::FontOptions (12.0f)));
                    g.drawText (text, box, juce::Justification::centredLeft);
                }
            }
        }

        std::shared_ptr<const rc::modules::SampleAudio> audio;
        std::vector<juce::Range<float>> peaks;
        std::vector<Point> envelope;
        juce::Colour colour;
        double offset = 0.0, viewStart = 0.0, viewLength = 0.0;

        Drag drag = Drag::none;
        int dragPoint = -1;
        bool moved = false;
        double offsetAtDown = 0.0;
        std::unique_ptr<juce::AlertWindow> dialog;
    };

    //==========================================================================
    /** Le panneau d'édition d'un sample : la forme d'onde et ses commandes. */
    class SampleWaveEditor : public juce::Component
    {
    public:
        std::function<void()> onClose;
        std::function<void()> onPlay;

        SampleWaveEditor (ShowEngine& e, juce::String node) : engine (e), nodeId (std::move (node))
        {
            back.setButtonText (ui::text ("Liste des samples"));
            ui::icons::set (back, "x");
            back.onClick = [this] { if (onClose != nullptr) onClose(); };

            play.setTooltip (ui::text ("Écouter (vélocité au milieu de la plage)"));
            ui::icons::set (play, "play");
            play.onClick = [this] { if (onPlay != nullptr) onPlay(); };

            zoomOut.setTooltip (ui::text ("Dézoomer"));
            zoomIn.setTooltip (ui::text ("Zoomer"));
            zoomAll.setTooltip (ui::text ("Voir tout le sample"));
            ui::icons::set (zoomOut, "zoom-out");
            ui::icons::set (zoomIn, "zoom-in");
            ui::icons::set (zoomAll, "scan");
            zoomOut.onClick = [this] { wave.zoom (2.0, (float) wave.getWidth() * 0.5f); };
            zoomIn.onClick  = [this] { wave.zoom (0.5, (float) wave.getWidth() * 0.5f); };
            zoomAll.onClick = [this] { wave.showAll(); };

            offsetLabel.setText (ui::text ("Décalage"), juce::dontSendNotification);
            offset.setSliderStyle (juce::Slider::IncDecButtons);
            offset.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 90, 22);
            offset.setRange (-600000.0, 10000.0, 0.1);
            offset.setNumDecimalPlacesToDisplay (1);
            offset.setTextValueSuffix (" ms");
            offset.setIncDecButtonsMode (juce::Slider::incDecButtonsNotDraggable);
            offset.setTooltip (ui::text ("Positif : le son part après la note. Négatif : son début est sauté."));
            offset.onValueChange = [this] { setOffset (offset.getValue() / 1000.0); };

            resetOffset.setButtonText (ui::text ("Remettre à 0"));
            resetOffset.onClick = [this] { setOffset (0.0); };

            clearEnvelope.setButtonText (ui::text ("Effacer l'enveloppe"));
            clearEnvelope.onClick = [this] { setEnvelope ({}); };

            hint.setText (ui::text ("Glisser le son : le décaler   ·   Enveloppe : double-clic pour ajouter un point ou saisir sa "
                                    "valeur, clic droit pour le supprimer   ·   Ctrl/Cmd + molette : zoom"),
                          juce::dontSendNotification);
            hint.setFont (juce::Font (juce::FontOptions (12.0f)));
            hint.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.55f));
            hint.setMinimumHorizontalScale (0.7f);

            name.setFont (juce::Font (juce::FontOptions (14.0f).withStyle ("Bold")));

            wave.onOffsetPreview = [this] (double s) { offset.setValue (s * 1000.0, juce::dontSendNotification); };
            wave.onOffsetChanged = [this] (double s) { setOffset (s); };
            wave.onEnvelopeChanged = [this] (const std::vector<rc::automation::Point>& p) { setEnvelope (p); };

            for (auto* c : std::initializer_list<juce::Component*> {
                     &back, &name, &play, &zoomOut, &zoomIn, &zoomAll, &wave, &offsetLabel, &offset, &resetOffset, &clearEnvelope, &hint })
                addAndMakeVisible (c);
        }

        /** Sample montré (identifiant dans le modèle), vide : aucun. */
        void setSampleId (const juce::String& id)   { sampleId = id; shownId = {}; }
        const juce::String& getSampleId() const     { return sampleId; }

        /** Relit le modèle. false : le sample n'existe plus. */
        bool refresh (juce::Colour colour)
        {
            auto index = sampleIndex();
            if (index < 0)
                return false;

            auto slot = engine.getShow().getRackNodeById (nodeId).getSample (index);
            name.setText (slot.file.getFileName(), juce::dontSendNotification);
            offset.setValue (slot.offset * 1000.0, juce::dontSendNotification);
            resetOffset.setEnabled (slot.offset != 0.0);
            clearEnvelope.setEnabled (! slot.envelope.empty());
            wave.setSample (engine.getDecodedSample (slot.file), slot.offset, slot.envelope, colour, shownId == sampleId);
            shownId = sampleId;
            return true;
        }

        int sampleIndex() const
        {
            auto node = engine.getShow().getRackNodeById (nodeId);

            if (node.isValid() && sampleId.isNotEmpty())
                for (int i = 0; i < node.getNumSamples(); ++i)
                    if (node.getSample (i).state[rc::ids::id].toString() == sampleId)
                        return i;

            return -1;
        }

        void resized() override
        {
            auto r = getLocalBounds();
            auto header = r.removeFromTop (26);
            back.setBounds (header.removeFromLeft (160));
            header.removeFromLeft (10);

            for (auto* b : { &zoomAll, &zoomIn, &zoomOut, &play })
            {
                b->setBounds (header.removeFromRight (32));
                header.removeFromRight (4);
            }

            name.setBounds (header);
            r.removeFromTop (6);

            hint.setBounds (r.removeFromBottom (20));
            r.removeFromBottom (4);
            auto row = r.removeFromBottom (26);
            offsetLabel.setBounds (row.removeFromLeft (76));
            offset.setBounds (row.removeFromLeft (160));
            row.removeFromLeft (8);
            resetOffset.setBounds (row.removeFromLeft (120));
            clearEnvelope.setBounds (row.removeFromRight (170));
            r.removeFromBottom (6);

            wave.setBounds (r);
        }

    private:
        rc::RackNode begin()
        {
            engine.getShow().getUndoManager().beginNewTransaction();
            return engine.getShow().getRackNodeById (nodeId);
        }

        void setOffset (double seconds)
        {
            if (auto index = sampleIndex(); index >= 0)
                begin().setSampleOffset (index, seconds);
        }

        void setEnvelope (const std::vector<rc::automation::Point>& points)
        {
            if (auto index = sampleIndex(); index >= 0)
                begin().setSampleEnvelope (index, points);
        }

        ShowEngine& engine;
        const juce::String nodeId;
        juce::String sampleId, shownId;

        SampleWaveView wave;
        juce::Label name, offsetLabel, hint;
        juce::Slider offset;
        juce::TextButton back, play, zoomOut, zoomIn, zoomAll, resetOffset, clearEnvelope;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleWaveEditor)
    };
}
