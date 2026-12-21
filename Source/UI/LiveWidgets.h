#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Engine/ShowEngine.h"
#include "../App/AppInfo.h"
#include "../Model/LiveLayout.h"
#include "Commands.h"
#include "Strings.h"

/**
    Widgets de la vue Live et la surface qui les place d'après un layout (rc::LiveLayoutLibrary).

    La même surface sert à la vue Live (widgets actifs : bouton « Quitter ») et à l'aperçu de
    l'éditeur de layouts (widgets inertes, widgets masqués montrés en transparence).
*/
namespace live
{
    /** Ce que les widgets affichent, relu une fois par image. */
    struct Context
    {
        explicit Context (ShowEngine& e) : engine (e) {}

        void update()
        {
            info = engine.getPlayheadInfo();
            song = info.songIndex >= 0 ? engine.getShow().getSong (info.songIndex) : rc::Song();
        }

        ShowEngine& engine;
        ShowEngine::PlayheadInfo info;
        rc::Song song;
    };

    inline juce::Colour partColour (int partIndex)
    {
        static const juce::Colour colours[] = {
            juce::Colour (0xff5c6bc0), juce::Colour (0xff26a69a), juce::Colour (0xffef6c00),
            juce::Colour (0xffab47bc), juce::Colour (0xff66bb6a), juce::Colour (0xffec407a)
        };
        return colours[partIndex % juce::numElementsInArray (colours)];
    }

    //==========================================================================
    /** Un widget : un composant posé sur la surface, réglé par son ValueTree WIDGET. */
    class Widget : public juce::Component
    {
    public:
        Widget (juce::ValueTree s, Context& c) : state (std::move (s)), context (c)
        {
            setInterceptsMouseClicks (false, false);
        }

        /** Vue Live : vrai ; aperçu de l'éditeur : faux (la souris sert à déplacer les widgets). */
        virtual void setInteractive (bool)   {}

        /** Résumé de ce que le widget affiche à cette image : il n'est redessiné que si ce résumé
            change (à l'arrêt, plus rien n'est redessiné). Vide (par défaut) : à chaque image. */
        virtual juce::String frameKey()   { return {}; }

        juce::String lastFrameKey;   // tenu par la surface

        const juce::ValueTree state;

        /** Pixels par point (hauteur de l'écran / 1080), réglé par le cadre. */
        float screenScale = 1.0f;

    protected:
        juce::Colour colourOr (juce::Colour fallback) const   { return rc::layout::colourOf (state[rc::layout::colour], fallback); }

        /** Couleur d'un élément (réglage `id`), ou `fallback` si elle est automatique. */
        juce::Colour colourOf (const juce::Identifier& id, juce::Colour fallback) const   { return rc::layout::colourOf (state[id], fallback); }

        Context& context;
    };

    //==========================================================================
    /** Une ligne de texte : contenu et couleur calculés à chaque image. */
    class TextWidget : public Widget
    {
    public:
        struct Content
        {
            juce::String text;
            juce::Colour colour { juce::Colours::white };
            bool own = false;   // vrai : couleur d'un élément, que « Couleur » ne remplace pas
        };

        TextWidget (juce::ValueTree s, Context& c, std::function<Content (const Context&)> f)
            : Widget (std::move (s), c), compute (std::move (f)) {}

        juce::String frameKey() override
        {
            auto content = compute (context);
            return "t" + juce::String::toHexString ((juce::int64) content.colour.getARGB()) + (content.own ? "o" : "-") + content.text;
        }

        void paint (juce::Graphics& g) override
        {
            auto content = compute (context);
            if (content.text.isEmpty())
                return;

            namespace L = rc::layout;
            auto isBold = (bool) state[L::bold], isItalic = (bool) state[L::italic];
            auto style = isBold ? (isItalic ? "Bold Italic" : "Bold") : (isItalic ? "Italic" : "Regular");
            auto size = juce::jmax (4.0f, (float) getHeight() * (float) state[L::textSize] / 100.0f);

            auto j = state[L::justify].toString();
            auto justification = j == "left"  ? juce::Justification::centredLeft
                               : j == "right" ? juce::Justification::centredRight
                                              : juce::Justification::centred;

            g.setColour (content.own ? content.colour : colourOr (content.colour));
            g.setFont (juce::Font (juce::FontOptions (size).withStyle (style)));
            g.drawFittedText (content.text, getLocalBounds(), justification, 1, 0.5f);
        }

    private:
        std::function<Content (const Context&)> compute;
    };

    //==========================================================================
    /** Pulsations de la mesure, la première accentuée. */
    class PulsesWidget : public Widget
    {
    public:
        using Widget::Widget;

        juce::String frameKey() override
        {
            auto& info = context.info;
            return "p" + juce::String ((int) context.song.isValid()) + "/" + juce::String (info.numerator)
                       + "/" + juce::String (info.isPlaying ? (int) info.beat : -1);
        }

        void paint (juce::Graphics& g) override
        {
            auto& info = context.info;
            if (! context.song.isValid())
                return;

            auto area = getLocalBounds();
            auto count = juce::jlimit (1, 16, info.numerator);
            auto size = juce::jmin ((float) area.getHeight() * 0.8f, (float) area.getWidth() / (float) (count * 2));
            auto total = size * (float) count + size * 0.6f * (float) (count - 1);
            auto x = (float) area.getCentreX() - total / 2.0f;
            auto current = (int) info.beat;

            for (int i = 0; i < count; ++i)
            {
                auto r = juce::Rectangle<float> (x, (float) area.getCentreY() - size / 2.0f, size, size);
                auto lit = info.isPlaying && i == current;
                auto colour = i == 0 ? colourOf (rc::layout::accent, juce::Colour (0xffffb74d)) : colourOr (juce::Colour (0xff4fc3f7));

                g.setColour (lit ? colour : colour.withAlpha (0.18f));
                g.fillEllipse (r);
                x += size * 1.6f;
            }
        }
    };

    //==========================================================================
    /** Timeline des parties qui défile, la tête de lecture fixe au centre. */
    class TimelineWidget : public Widget
    {
    public:
        using Widget::Widget;

        juce::String frameKey() override   // défile pendant la lecture, immobile à l'arrêt
        {
            auto& info = context.info;
            return "l" + (context.song.isValid() ? context.song.getId() : juce::String())
                       + "/" + juce::String (info.partIndex) + "/" + juce::String (info.beatInSong, 4);
        }

        void paint (juce::Graphics& g) override
        {
            auto& song = context.song;
            auto& info = context.info;
            if (! song.isValid())
                return;

            auto bounds = getLocalBounds();
            auto area = bounds.toFloat();
            g.setColour (colourOf (rc::layout::trackColour, juce::Colours::white.withAlpha (0.05f)));
            g.fillRoundedRectangle (area, 8.0f);

            auto timeline = song.getTimeline();
            auto songEnd = song.getLengthInBeats();
            auto centre = area.getCentreX();

            // Environ 8 mesures de part et d'autre de la tête de lecture
            auto pixelsPerBeat = (double) (area.getWidth() / 2.0f) / (8.0 * juce::jmax (1.0, timeline.beatsPerBarAt (info.bar)));
            auto beatToX = [&] (double beat) { return centre + (float) ((beat - info.beatInSong) * pixelsPerBeat); };

            // Parties
            auto partsArea = area.reduced (0.0f, area.getHeight() * 0.12f);
            auto numParts = song.getNumParts();

            for (int i = 0; i < numParts; ++i)
            {
                auto part = song.getPart (i);
                auto start = timeline.barToBeat (part.getBar());
                auto end = i + 1 < numParts ? timeline.barToBeat (song.getPart (i + 1).getBar()) : songEnd;
                auto x1 = beatToX (start), x2 = beatToX (end);

                if (x2 < area.getX() || x1 > area.getRight())
                    continue;

                auto r = juce::Rectangle<float> (x1 + 2.0f, partsArea.getY(), juce::jmax (2.0f, x2 - x1 - 4.0f), partsArea.getHeight());
                auto current = i == info.partIndex;

                g.setColour (partColour (i).withAlpha (current ? 0.95f : 0.55f));
                g.fillRoundedRectangle (r, 10.0f);

                g.setColour (colourOr (juce::Colours::white));
                g.setFont (juce::Font (juce::FontOptions (juce::jmin (r.getHeight() * 0.3f, 48.0f)).withStyle ("Bold")));

                // Le nom reste visible tant qu'une partie du bloc est à l'écran
                auto label = r.reduced (16.0f, 0.0f);
                label.setX (juce::jmax (label.getX(), area.getX() + 16.0f));
                g.drawFittedText (part.getName(), label.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
            }

            // Mesures
            g.setFont (juce::Font (juce::FontOptions (area.getHeight() * 0.09f)));
            auto firstBar = juce::jmax (0, timeline.beatToBarBeat (juce::jmax (0.0, info.beatInSong)).bar - 12);

            for (int bar = firstBar; bar <= song.getLengthBars(); ++bar)
            {
                auto x = beatToX (timeline.barToBeat (bar));
                if (x > area.getRight())
                    break;

                g.setColour (juce::Colours::white.withAlpha (0.25f));
                g.fillRect (x, area.getY(), 1.0f, area.getHeight() * 0.1f);
                g.fillRect (x, area.getBottom() - area.getHeight() * 0.1f, 1.0f, area.getHeight() * 0.1f);

                if (bar < song.getLengthBars())
                {
                    g.setColour (juce::Colours::white.withAlpha (0.45f));
                    g.drawText (juce::String (bar + 1), juce::Rectangle<float> (x + 4.0f, area.getY(), 60.0f, area.getHeight() * 0.11f),
                                juce::Justification::centredLeft);
                }
            }

            // Après la fin de la chanson
            auto endX = beatToX (songEnd);
            if (endX < area.getRight())
            {
                g.setColour (juce::Colours::black.withAlpha (0.5f));
                g.fillRect (juce::Rectangle<float>::leftTopRightBottom (endX, area.getY(), area.getRight(), area.getBottom()));
            }

            // Tête de lecture, fixe au centre
            g.setColour (colourOf (rc::layout::playheadColour, juce::Colour (0xffff5252)));
            g.fillRect (centre - 1.5f, area.getY(), 3.0f, area.getHeight());
        }
    };

    //==========================================================================
    /** Bouton « Quitter le mode Live ». */
    class ExitButtonWidget : public Widget
    {
    public:
        ExitButtonWidget (juce::ValueTree s, Context& c) : Widget (std::move (s), c)
        {
            button.setButtonText (ui::text ("Quitter le mode Live"));
            button.setWantsKeyboardFocus (false);
            button.onClick = [] { ui::commands::invoke (ui::commands::toggleLive); };
            addAndMakeVisible (button);
        }

        void setInteractive (bool interactive) override   { setInterceptsMouseClicks (interactive, interactive); }
        void resized() override                           { button.setBounds (getLocalBounds()); }
        juce::String frameKey() override                  { return "x"; }   // le bouton se redessine seul

    private:
        juce::TextButton button;
    };

    //==========================================================================
    /**
        Le décompte (festivals : créneau imposé). Un seul pour toute l'application, partagé par
        tous les widgets Décompte et par les raccourcis ; sa durée est mémorisée dans les réglages.
    */
    class Countdown
    {
    public:
        Countdown()
        {
            if (auto* s = app::settings())
                duration = juce::jmax (0.0, s->getDoubleValue (settingKey, duration));
        }

        double getDuration() const   { return duration; }

        /** Nouvelle durée (secondes) : le décompte repart de cette valeur, arrêté. */
        void setDuration (double seconds)
        {
            duration = juce::jlimit (0.0, 24.0 * 3600.0, seconds);

            if (auto* s = app::settings())
                s->setValue (settingKey, duration);

            reset();
        }

        bool isRunning() const   { return running; }
        bool isAtStart() const   { return ! running && elapsedBefore <= 0.0; }

        void start()
        {
            if (! running)
            {
                startMs = juce::Time::getMillisecondCounterHiRes();
                running = true;
            }
        }

        void pause()
        {
            if (running)
            {
                elapsedBefore += (juce::Time::getMillisecondCounterHiRes() - startMs) / 1000.0;
                running = false;
            }
        }

        void toggle()   { running ? pause() : start(); }
        void reset()    { running = false; elapsedBefore = 0.0; }

        /** Temps restant, en secondes (négatif : dépassement). */
        double getRemaining() const
        {
            auto elapsed = elapsedBefore + (running ? (juce::Time::getMillisecondCounterHiRes() - startMs) / 1000.0 : 0.0);
            return duration - elapsed;
        }

        /** « 12:34 », « 1:02:03 » ; dépassement : « +0:42 ». */
        static juce::String format (double remaining, bool overtime)
        {
            auto negative = remaining < 0.0;
            if (negative && ! overtime)
                remaining = 0.0;

            auto total = negative && overtime ? (int) std::floor (-remaining) : (int) std::ceil (remaining);
            auto h = total / 3600, m = (total / 60) % 60, s = total % 60;
            auto text = h > 0 ? juce::String (h) + ":" + juce::String (m).paddedLeft ('0', 2) + ":" + juce::String (s).paddedLeft ('0', 2)
                              : juce::String (m).paddedLeft ('0', 2) + ":" + juce::String (s).paddedLeft ('0', 2);
            return negative && overtime ? "+" + text : text;
        }

        /** « 45 » (minutes), « 12:30 », « 1:15:00 » ; -1 si illisible. */
        static double parse (const juce::String& text)
        {
            auto parts = juce::StringArray::fromTokens (text.trim(), ":", {});
            parts.trim();

            if (parts.isEmpty() || parts.size() > 3)
                return -1.0;

            for (auto& p : parts)
                if (p.isEmpty() || ! p.containsOnly ("0123456789"))
                    return -1.0;

            if (parts.size() == 1)
                return parts[0].getIntValue() * 60.0;

            if (parts.size() == 2)
                return parts[0].getIntValue() * 60.0 + parts[1].getIntValue();

            return parts[0].getIntValue() * 3600.0 + parts[1].getIntValue() * 60.0 + parts[2].getIntValue();
        }

    private:
        static constexpr const char* settingKey = "countdownSeconds";
        double duration = 30.0 * 60.0;
        bool running = false;
        double startMs = 0.0, elapsedBefore = 0.0;
    };

    //==========================================================================
    /**
        Niveaux des entrées / sorties de l'interface pour les vumètres de la vue Live (un seul
        lecteur partagé : plusieurs vumètres, ou la vue Live et l'aperçu de l'éditeur, ne se
        volent pas les crêtes). Lit les crêtes de la console 30 fois par seconde.
    */
    class MeterReader : private juce::Timer
    {
    public:
        struct Channel
        {
            bool input = true;
            int physical = 0;       // canal de l'interface, à partir de 0
            juce::String name;
            float level = 0.0f;     // crête, redescend doucement
        };

        MeterReader()   { startTimerHz (30); }

        void attach (ShowEngine& e)   { engine = &e; }

        const std::vector<Channel>& getChannels() const noexcept   { return channels; }

    private:
        void timerCallback() override
        {
            if (engine == nullptr)
                return;

            if (ticks++ % 15 == 0)
                refreshChannels();

            auto& console = engine->getAudioEngine().getGraph().console;

            for (auto& c : channels)
            {
                if (! juce::isPositiveAndBelow (c.physical, (int) ShowGraph::Console::maxChannels))
                    continue;

                auto peak = (c.input ? console.liveInputPeak[c.physical] : console.liveOutputPeak[c.physical]).exchange (0.0f);
                c.level = juce::jmax (peak, c.level * 0.86f);
            }
        }

        /** Canaux activés dans l'onglet Audio / MIDI, avec le nom de leur broche dans le rack. */
        void refreshChannels()
        {
            std::vector<Channel> fresh;
            auto* device = engine->getAudioEngine().getDeviceManager().getCurrentAudioDevice();

            if (device != nullptr)
            {
                for (auto input : { true, false })
                {
                    auto active = input ? device->getActiveInputChannels() : device->getActiveOutputChannels();
                    juce::StringArray names;

                    auto node = engine->getShow().getRackNodeById (input ? rc::rack::audioIn : rc::rack::audioOut);
                    if (node.isValid())
                    {
                        auto pins = engine->getPinInfo (node);
                        names = input ? pins.outputNames : pins.inputNames;
                    }

                    int index = 0;
                    for (int i = 0; i <= active.getHighestBit(); ++i)
                    {
                        if (! active[i])
                            continue;

                        Channel c;
                        c.input = input;
                        c.physical = i;
                        c.name = names[index].isNotEmpty() ? names[index] : juce::String (i + 1);

                        for (auto& old : channels)
                            if (old.input == input && old.physical == i)
                                c.level = old.level;

                        fresh.push_back (c);
                        ++index;
                    }
                }
            }

            channels = std::move (fresh);
        }

        ShowEngine* engine = nullptr;
        std::vector<Channel> channels;
        int ticks = 0;
    };

    //==========================================================================
    /** Décompte : temps restant en grand, boutons Démarrer / Pause et Réinitialiser.
        Vue Live : un clic sur le temps permet de saisir une nouvelle durée. */
    class CountdownWidget : public Widget
    {
    public:
        CountdownWidget (juce::ValueTree s, Context& c) : Widget (std::move (s), c)
        {
            startButton.setWantsKeyboardFocus (false);
            startButton.onClick = [this] { countdown->toggle(); repaint(); };

            resetButton.setButtonText (ui::text ("Réinitialiser"));
            resetButton.setWantsKeyboardFocus (false);
            resetButton.onClick = [this] { countdown->reset(); repaint(); };

            editor.setJustification (juce::Justification::centred);
            editor.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff1b1e23));
            editor.setColour (juce::TextEditor::textColourId, juce::Colours::white);
            editor.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff4fc3f7));
            editor.setInputRestrictions (8, "0123456789:");
            editor.onReturnKey = [this] { applyEdit(); };
            editor.onEscapeKey = [this] { editor.setVisible (false); restoreFocus(); };
            editor.onFocusLost = [this] { editor.setVisible (false); };

            addAndMakeVisible (startButton);
            addAndMakeVisible (resetButton);
            addChildComponent (editor);
        }

        void setInteractive (bool i) override
        {
            interactive = i;
            setInterceptsMouseClicks (i, i);
        }

        void resized() override
        {
            auto area = getLocalBounds();
            auto withButtons = (bool) state[rc::layout::showButtons];

            startButton.setVisible (withButtons);
            resetButton.setVisible (withButtons);

            if (withButtons)
            {
                auto row = area.removeFromBottom (juce::jlimit (20, 60, getHeight() / 4));
                startButton.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (4, 2));
                resetButton.setBounds (row.reduced (4, 2));
            }

            timeArea = area;
            editor.setBounds (timeArea.reduced (juce::jmax (4, timeArea.getWidth() / 6), juce::jmax (2, timeArea.getHeight() / 8)));
        }

        juce::String frameKey() override   // change une fois par seconde quand il tourne
        {
            return "c" + Countdown::format (countdown->getRemaining(), (bool) state[rc::layout::overtime])
                       + (countdown->isRunning() ? "r" : "-") + (countdown->isAtStart() ? "s" : "-") + (editor.isVisible() ? "e" : "-");
        }

        void paint (juce::Graphics& g) override
        {
            namespace L = rc::layout;
            auto remaining = countdown->getRemaining();
            auto overtime = (bool) state[L::overtime];

            startButton.setButtonText (countdown->isRunning() ? ui::text ("Pause") : ui::text ("Démarrer"));

            if (editor.isVisible())
                return;

            // Couleur : normale, orange sous le seuil d'alerte, rouge sous le seuil critique et en dépassement
            auto colour = colourOr (juce::Colours::white);
            if (remaining <= (double) state[L::alertMinutes] * 60.0 || remaining < 0.0)
                colour = colourOf (L::alertColour, juce::Colour (0xffef5350));
            else if (remaining <= (double) state[L::warnMinutes] * 60.0)
                colour = colourOf (L::warnColour, juce::Colour (0xffffb74d));

            if (countdown->isAtStart())
                colour = colour.withAlpha (0.7f);

            auto isBold = (bool) state[L::bold], isItalic = (bool) state[L::italic];
            auto style = isBold ? (isItalic ? "Bold Italic" : "Bold") : (isItalic ? "Italic" : "Regular");
            auto size = juce::jmax (4.0f, (float) timeArea.getHeight() * (float) state[L::textSize] / 100.0f);

            auto j = state[L::justify].toString();
            auto justification = j == "left"  ? juce::Justification::centredLeft
                               : j == "right" ? juce::Justification::centredRight
                                              : juce::Justification::centred;

            g.setColour (colour);
            g.setFont (juce::Font (juce::FontOptions (size).withStyle (style)));
            g.drawFittedText (Countdown::format (remaining, overtime), timeArea, justification, 1, 0.5f);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (! interactive || ! timeArea.contains (e.getPosition()))
                return;

            // Saisie d'une nouvelle durée
            editor.setFont (juce::Font (juce::FontOptions ((float) editor.getHeight() * 0.6f)));
            editor.setText (Countdown::format (countdown->getDuration(), false), false);
            editor.setVisible (true);
            editor.grabKeyboardFocus();
            editor.selectAll();
        }

    private:
        void applyEdit()
        {
            auto seconds = Countdown::parse (editor.getText());
            editor.setVisible (false);
            restoreFocus();

            if (seconds >= 0.0)
                countdown->setDuration (seconds);

            repaint();
        }

        /** Rend le clavier à la vue Live (raccourcis). */
        void restoreFocus()
        {
            if (auto* window = dynamic_cast<juce::DocumentWindow*> (getTopLevelComponent()))
                if (auto* content = window->getContentComponent())
                    content->grabKeyboardFocus();
        }

        juce::SharedResourcePointer<Countdown> countdown;
        juce::TextButton startButton, resetButton;
        juce::TextEditor editor;
        juce::Rectangle<int> timeArea;
        bool interactive = false;
    };

    //==========================================================================
    /** La setlist complète : la chanson en cours en évidence, les chansons jouées estompées. */
    class SetlistWidget : public Widget
    {
    public:
        using Widget::Widget;

        juce::String frameKey() override
        {
            auto& info = context.info;
            auto key = "s" + juce::String (info.setlistEntry) + "/" + juce::String (context.engine.getShow().getSetlistSize());

            if ((bool) state[rc::layout::progress])   // barre de progression : environ 200 pas par chanson
                key << "/" << (context.song.isValid() && context.song.getLengthInBeats() > 0.0
                                   ? juce::roundToInt (200.0 * info.beatInSong / context.song.getLengthInBeats()) : 0);

            return key;
        }

        void paint (juce::Graphics& g) override
        {
            namespace L = rc::layout;
            auto& show = context.engine.getShow();
            auto count = show.getSetlistSize();
            auto current = context.info.setlistEntry;
            auto base = colourOr (juce::Colours::white);
            auto accentColour = L::colourOf (state[L::accent], juce::Colour (0xff4fc3f7));

            if (count == 0)
            {
                g.setColour (base.withAlpha (0.5f));
                g.setFont (juce::Font (juce::FontOptions (juce::jmin (24.0f, (float) getHeight() * 0.5f))));
                g.drawText (ui::text ("Setlist vide"), getLocalBounds(), juce::Justification::centred);
                return;
            }

            auto numRows = juce::jmax (1, (int) state[L::rows]);
            auto rowHeight = (float) getHeight() / (float) numRows;
            auto fontSize = juce::jmax (4.0f, rowHeight * (float) state[L::textSize] / 100.0f);

            // La chanson en cours reste vers le haut de la liste, avec un peu de contexte au-dessus
            auto first = current >= 0 ? juce::jlimit (0, juce::jmax (0, count - numRows), current - numRows / 3) : 0;
            auto withNumbers = (bool) state[L::numbers], withDurations = (bool) state[L::durations];
            auto withArrow = (bool) state[L::arrow], withHighlight = (bool) state[L::highlight], withProgress = (bool) state[L::progress];
            auto numberWidth = withNumbers ? fontSize * 1.8f : 0.0f;
            auto arrowWidth = withArrow ? fontSize * 1.1f : 0.0f;
            auto playedColour = colourOf (L::playedColour, base.withAlpha (0.35f));
            auto progressColour = colourOf (L::progressColour, accentColour.withAlpha (0.35f));
            auto corner = juce::jmin (8.0f, rowHeight * 0.2f);

            // Avancement dans la chanson en cours (barre de progression)
            auto fraction = 0.0f;
            if (context.song.isValid() && context.song.getLengthInSeconds() > 0.0)
                fraction = (float) juce::jlimit (0.0, 1.0, context.song.beatToSeconds (juce::jmax (0.0, context.info.beatInSong))
                                                               / context.song.getLengthInSeconds());

            for (int i = first; i < juce::jmin (count, first + numRows); ++i)
            {
                auto row = juce::Rectangle<float> (0.0f, (float) (i - first) * rowHeight, (float) getWidth(), rowHeight);
                auto song = show.getSetlistSong (i);
                auto isCurrent = i == current;

                if (isCurrent && withHighlight)
                {
                    g.setColour (accentColour.withAlpha (0.22f));
                    g.fillRoundedRectangle (row.reduced (1.0f), corner);
                }

                if (isCurrent && withProgress && fraction > 0.0f)
                {
                    auto bar = row.reduced (1.0f);
                    g.setColour (progressColour);
                    g.fillRoundedRectangle (bar.withWidth (juce::jmax (corner * 2.0f, bar.getWidth() * fraction)), corner);
                }

                auto colour = isCurrent ? (withHighlight ? accentColour.brighter (0.3f) : base) : i < current ? playedColour : base.withAlpha (0.85f);
                auto style = isCurrent || (bool) state[L::bold] ? "Bold" : "Regular";
                g.setColour (colour);
                g.setFont (juce::Font (juce::FontOptions (fontSize).withStyle (style)));

                auto text = row.reduced (fontSize * 0.4f, 0.0f);

                if (withArrow)
                {
                    auto slot = text.removeFromLeft (arrowWidth);

                    if (isCurrent)
                    {
                        auto size = fontSize * 0.7f;
                        auto c = juce::Point<float> (slot.getX() + size * 0.5f, slot.getCentreY());
                        juce::Path triangle;
                        triangle.addTriangle (c.x - size * 0.4f, c.y - size * 0.5f, c.x - size * 0.4f, c.y + size * 0.5f, c.x + size * 0.5f, c.y);
                        g.setColour (accentColour);
                        g.fillPath (triangle);
                        g.setColour (colour);
                    }
                }

                if (withNumbers)
                    g.drawText (juce::String (i + 1) + ".", text.removeFromLeft (numberWidth), juce::Justification::centredLeft);

                if (withDurations && song.isValid())
                    g.drawText (rc::formatDuration (song.getLengthInSeconds()), text.removeFromRight (fontSize * 3.2f),
                                juce::Justification::centredRight);

                g.drawFittedText (song.isValid() ? song.getName() : juce::String ("?"), text.toNearestInt(),
                                  juce::Justification::centredLeft, 1, 0.7f);
            }
        }
    };

    //==========================================================================
    /** Vumètres des entrées et / ou sorties de l'interface (crête, -60 à +6 dB). */
    class MetersWidget : public Widget
    {
    public:
        MetersWidget (juce::ValueTree s, Context& c) : Widget (std::move (s), c)
        {
            reader->attach (c.engine);
        }

        /** « 1-2, 5 » → { 1, 2, 5 } ; vide : tous. */
        static juce::Array<int> parseChannels (const juce::String& text)
        {
            juce::Array<int> result;

            for (auto token : juce::StringArray::fromTokens (text, ",; ", {}))
            {
                token = token.trim();
                if (token.isEmpty())
                    continue;

                auto dash = token.indexOfChar ('-');
                auto from = (dash > 0 ? token.substring (0, dash) : token).getIntValue();
                auto to = dash > 0 ? token.substring (dash + 1).getIntValue() : from;

                for (int n = juce::jmax (1, from); n <= juce::jmin (to, 256); ++n)
                    result.addIfNotAlreadyThere (n);
            }

            return result;
        }

        void paint (juce::Graphics& g) override
        {
            namespace L = rc::layout;
            auto source = state[L::source].toString();
            auto wanted = parseChannels (state[L::channels].toString());

            std::vector<const MeterReader::Channel*> shown;
            for (auto& c : reader->getChannels())
            {
                if ((c.input && source == "outputs") || (! c.input && source == "inputs"))
                    continue;

                if (! wanted.isEmpty() && ! wanted.contains (c.physical + 1))
                    continue;

                shown.push_back (&c);
            }

            auto labelColour = colourOr (juce::Colours::white).withAlpha (0.7f);

            if (shown.empty())
            {
                g.setColour (labelColour.withAlpha (0.4f));
                g.setFont (juce::Font (juce::FontOptions (juce::jmin (16.0f, (float) getHeight() * 0.4f))));
                g.drawText (ui::text ("Aucun canal"), getLocalBounds(), juce::Justification::centred);
                return;
            }

            auto vertical = state[L::orientation].toString() != "horizontal";
            auto withLabels = (bool) state[L::labels];
            auto n = (int) shown.size();
            auto area = getLocalBounds().toFloat();

            for (int i = 0; i < n; ++i)
            {
                auto& c = *shown[(size_t) i];
                juce::Rectangle<float> slot, label;

                if (vertical)
                {
                    auto w = area.getWidth() / (float) n;
                    slot = { area.getX() + w * (float) i, area.getY(), w, area.getHeight() };
                    if (withLabels)
                        label = slot.removeFromBottom (juce::jlimit (10.0f, 28.0f, slot.getHeight() * 0.1f));
                    slot = slot.reduced (juce::jmax (1.0f, w * 0.15f), 0.0f);
                }
                else
                {
                    auto h = area.getHeight() / (float) n;
                    slot = { area.getX(), area.getY() + h * (float) i, area.getWidth(), h };
                    if (withLabels)
                        label = slot.removeFromLeft (juce::jlimit (30.0f, 160.0f, slot.getWidth() * 0.18f));
                    slot = slot.reduced (0.0f, juce::jmax (1.0f, h * 0.15f));
                }

                g.setColour (colourOf (L::trackColour, juce::Colours::black.withAlpha (0.5f)));
                g.fillRect (slot);

                auto db = juce::Decibels::gainToDecibels (c.level, -60.0f);
                auto fraction = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f);
                auto lit = vertical ? slot.withTop (slot.getBottom() - slot.getHeight() * fraction)
                                    : slot.withWidth (slot.getWidth() * fraction);

                g.setColour (db > -0.5f ? colourOf (L::highColour, juce::Colour (0xffe53935))
                           : db > -12.0f ? colourOf (L::midColour, juce::Colour (0xfffdd835))
                                         : colourOf (L::lowColour, juce::Colour (0xff43a047)));
                g.fillRect (lit);

                // Repère 0 dB
                auto zero = 60.0f / 66.0f;
                g.setColour (juce::Colours::white.withAlpha (0.35f));
                if (vertical)
                    g.fillRect (slot.getX(), slot.getBottom() - slot.getHeight() * zero, slot.getWidth(), 1.0f);
                else
                    g.fillRect (slot.getX() + slot.getWidth() * zero, slot.getY(), 1.0f, slot.getHeight());

                if (withLabels)
                {
                    g.setColour (labelColour);
                    g.setFont (juce::Font (juce::FontOptions (juce::jlimit (8.0f, 16.0f, (vertical ? label.getHeight() : label.getHeight() * 0.6f)))));
                    g.drawFittedText (c.name, label.reduced (2.0f, 0.0f).toNearestInt(),
                                      vertical ? juce::Justification::centred : juce::Justification::centredRight, 1, 0.6f);
                }
            }
        }

    private:
        juce::SharedResourcePointer<MeterReader> reader;
    };

    //==========================================================================
    /**
        L'état d'un paramètre d'un node du rack : potard, fader, LED ou valeur seule.
        Le node est désigné par son nom (les layouts sont communs à tous les shows) : un node absent
        du show ouvert s'affiche grisé. Affichage seul : rien ne se règle depuis la vue Live.
    */
    class ParameterWidget : public Widget
    {
    public:
        using Widget::Widget;

        /** Valeur lue à cette image. */
        struct Reading
        {
            bool found = false;
            float value = 0.0f;         // 0 à 1
            juce::String text, name;    // valeur affichée, nom du paramètre
        };

        /** Le node du show ouvert qui porte ce nom (le premier), invalide sinon. */
        static rc::RackNode findNode (ShowEngine& engine, const juce::String& name)
        {
            auto& show = engine.getShow();

            if (name.isNotEmpty())
                for (int i = 0; i < show.getNumRackNodes(); ++i)
                    if (auto n = show.getRackNode (i); n.getName() == name)
                        return n;

            return {};
        }

        static Reading read (ShowEngine& engine, const juce::String& nodeName, const juce::String& paramId)
        {
            Reading r;
            auto node = findNode (engine, nodeName);
            if (! node.isValid() || paramId.isEmpty())
                return r;

            if (paramId == rc::layout::types::forcedStopParam)
            {
                r.found = true;
                r.value = node.isForcedStop() ? 1.0f : 0.0f;
                r.text = node.isForcedStop() ? ui::text ("Oui") : ui::text ("Non");
                r.name = ui::text ("Arrêt forcé");
                return r;
            }

            if (auto* p = engine.findParameter (node.getId(), paramId))
            {
                r.found = true;
                r.value = juce::jlimit (0.0f, 1.0f, p->getValue());
                r.text = p->getCurrentValueAsText();
                r.name = engine.getParameterDisplayName (node.getId(), *p);
            }

            return r;
        }

        juce::String frameKey() override
        {
            auto reading = read (context.engine, state[rc::layout::node].toString(), state[rc::layout::param].toString());
            return "v" + juce::String ((int) reading.found) + "/" + juce::String (reading.value, 4) + "/" + reading.text + "/" + reading.name;
        }

        void paint (juce::Graphics& g) override
        {
            namespace L = rc::layout;
            auto nodeName = state[L::node].toString();
            auto reading = read (context.engine, nodeName, state[L::param].toString());

            auto textColour = colourOr (juce::Colours::white);
            auto accentColour = L::colourOf (state[L::accent], juce::Colour (0xff4fc3f7));

            if (! reading.found)
            {
                textColour = textColour.withAlpha (0.35f);
                accentColour = juce::Colours::grey.withAlpha (0.5f);
            }

            auto area = getLocalBounds().toFloat();
            auto styleName = state[L::style].toString();
            auto lineHeight = juce::jlimit (9.0f, 40.0f, juce::jmin (area.getHeight() * 0.16f, area.getWidth() * 0.12f));

            // Nom : personnalisé, sinon « node · paramètre »
            auto labelText = state[L::label].toString();
            if (labelText.isEmpty())
                labelText = nodeName.isEmpty() ? ui::text ("(aucun paramètre)")
                                               : nodeName + ui::text ("  ·  ") + (reading.name.isNotEmpty() ? reading.name : ui::text ("—"));

            auto valueText = reading.found ? reading.text : ui::text ("—");

            if (styleName == "value")
            {
                // Valeur seule, sur toute la hauteur (le nom au-dessus si demandé)
                if ((bool) state[L::showLabel])
                {
                    g.setColour (textColour.withAlpha (textColour.getFloatAlpha() * 0.7f));
                    g.setFont (juce::Font (juce::FontOptions (lineHeight)));
                    g.drawFittedText (labelText, area.removeFromTop (lineHeight * 1.3f).toNearestInt(), juce::Justification::centred, 1, 0.6f);
                }

                g.setColour (accentColour);
                g.setFont (juce::Font (juce::FontOptions (juce::jmax (6.0f, area.getHeight() * 0.7f)).withStyle ("Bold")));
                g.drawFittedText (valueText, area.toNearestInt(), juce::Justification::centred, 1, 0.5f);
                return;
            }

            if ((bool) state[L::showLabel])
            {
                g.setColour (textColour.withAlpha (textColour.getFloatAlpha() * 0.8f));
                g.setFont (juce::Font (juce::FontOptions (lineHeight)));
                g.drawFittedText (labelText, area.removeFromTop (lineHeight * 1.3f).toNearestInt(), juce::Justification::centred, 1, 0.6f);
            }

            if ((bool) state[L::showValue])
            {
                g.setColour (textColour);
                g.setFont (juce::Font (juce::FontOptions (lineHeight)));
                g.drawFittedText (valueText, area.removeFromBottom (lineHeight * 1.3f).toNearestInt(), juce::Justification::centred, 1, 0.6f);
            }

            area = area.reduced (juce::jmin (area.getWidth(), area.getHeight()) * 0.06f);

            auto track = colourOf (L::trackColour, juce::Colours::white.withAlpha (0.12f));

            if (styleName == "led")        paintLed (g, area, reading.value >= 0.5f, accentColour);
            else if (styleName == "fader") paintFader (g, area, reading.value, accentColour, track);
            else                           paintKnob (g, area, reading.value, accentColour, track);
        }

    private:
        static void paintKnob (juce::Graphics& g, juce::Rectangle<float> area, float value, juce::Colour accentColour, juce::Colour trackColour)
        {
            auto size = juce::jmin (area.getWidth(), area.getHeight());
            auto r = juce::Rectangle<float> (size, size).withCentre (area.getCentre());
            auto thickness = juce::jmax (2.0f, size * 0.09f);
            auto radius = (size - thickness) / 2.0f;
            auto centre = r.getCentre();

            const auto startAngle = juce::MathConstants<float>::pi * 1.25f;
            const auto endAngle   = juce::MathConstants<float>::pi * 2.75f;
            auto angle = startAngle + value * (endAngle - startAngle);

            juce::Path track, lit;
            track.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, startAngle, endAngle, true);
            lit.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, startAngle, angle, true);

            juce::PathStrokeType stroke (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
            g.setColour (trackColour);
            g.strokePath (track, stroke);
            g.setColour (accentColour);
            g.strokePath (lit, stroke);

            // Corps et aiguille
            auto body = radius - thickness * 1.2f;
            g.setColour (juce::Colour (0xff2a2e35));
            g.fillEllipse (juce::Rectangle<float> (body * 2.0f, body * 2.0f).withCentre (centre));

            auto tip = centre.getPointOnCircumference (body * 0.85f, angle);
            g.setColour (juce::Colours::white.withAlpha (0.9f));
            g.drawLine ({ centre.getPointOnCircumference (body * 0.25f, angle), tip }, juce::jmax (1.5f, thickness * 0.5f));
        }

        static void paintFader (juce::Graphics& g, juce::Rectangle<float> area, float value, juce::Colour accentColour, juce::Colour trackColour)
        {
            auto vertical = area.getHeight() >= area.getWidth();
            auto thickness = juce::jmax (4.0f, (vertical ? area.getWidth() : area.getHeight()) * 0.22f);

            auto track = vertical ? juce::Rectangle<float> (thickness, area.getHeight()).withCentre (area.getCentre())
                                  : juce::Rectangle<float> (area.getWidth(), thickness).withCentre (area.getCentre());

            g.setColour (trackColour);
            g.fillRoundedRectangle (track, thickness * 0.4f);

            auto lit = vertical ? track.withTop (track.getBottom() - track.getHeight() * value)
                                : track.withWidth (track.getWidth() * value);
            g.setColour (accentColour);
            g.fillRoundedRectangle (lit, thickness * 0.4f);

            // Curseur
            auto capLength = thickness * 1.1f, capWidth = thickness * 2.6f;
            auto cap = vertical ? juce::Rectangle<float> (capWidth, capLength).withCentre ({ track.getCentreX(), lit.getY() })
                                : juce::Rectangle<float> (capLength, capWidth).withCentre ({ lit.getRight(), track.getCentreY() });
            g.setColour (juce::Colour (0xffd0d4da));
            g.fillRoundedRectangle (cap, 2.0f);
        }

        static void paintLed (juce::Graphics& g, juce::Rectangle<float> area, bool on, juce::Colour accentColour)
        {
            auto size = juce::jmin (area.getWidth(), area.getHeight()) * 0.8f;
            auto r = juce::Rectangle<float> (size, size).withCentre (area.getCentre());

            if (on)
            {
                g.setColour (accentColour.withAlpha (0.25f));
                g.fillEllipse (r.expanded (size * 0.12f));
            }

            g.setColour (on ? accentColour : accentColour.withMultipliedBrightness (0.25f).withAlpha (0.6f));
            g.fillEllipse (r);
            g.setColour (juce::Colours::white.withAlpha (on ? 0.35f : 0.1f));
            g.fillEllipse (r.reduced (size * 0.3f).translated (-size * 0.1f, -size * 0.1f));
        }
    };

    //==========================================================================
    namespace text
    {
        inline juce::String nextPart (const Context& c)
        {
            auto& song = c.song;
            auto& info = c.info;

            for (int i = 0; i < song.getNumParts(); ++i)
            {
                auto part = song.getPart (i);

                if (part.getBar() > info.bar && part.getBar() < song.getLengthBars())
                {
                    auto bars = part.getBar() - info.bar;
                    return ui::text ("Ensuite : ") + part.getName() + ui::text ("  ·  dans ") + juce::String (bars)
                             + (bars > 1 ? ui::text (" mesures") : ui::text (" mesure"));
                }
            }

            auto barsLeft = song.getLengthBars() - info.bar;
            return ui::text ("Fin de la chanson dans ") + juce::String (barsLeft) + (barsLeft > 1 ? ui::text (" mesures") : ui::text (" mesure"));
        }

        inline juce::String nextSong (const Context& c)
        {
            auto& show = c.engine.getShow();
            auto& info = c.info;

            if (info.setlistEntry < 0)
                return ui::text ("—");

            if (info.setlistEntry + 1 >= show.getSetlistSize())
                return ui::text ("fin du set");

            auto next = show.getSetlistSong (info.setlistEntry + 1);
            return next.isValid() ? next.getName() : juce::String ("?");
        }
    }

    //==========================================================================
    /**
        Variables des textes : {{song.title}}, {{tempo}}, {{node:Ampli guitare.Gain}}…
        Une variable inconnue reste affichée telle quelle (on voit la faute de frappe).
    */
    namespace variables
    {
        struct Variable
        {
            const char* name;           // sans les accolades
            const char* description;    // en français, traduit à l'affichage
        };

        struct Category
        {
            const char* title;
            std::vector<Variable> variables;
        };

        inline const std::vector<Category>& catalog()
        {
            static const std::vector<Category> categories {
                { "Chanson", {
                    { "song.title",     "Titre de la chanson en cours" },
                    { "song.number",    "Numéro dans la setlist" },
                    { "song.duration",  "Durée de la chanson" },
                    { "song.remaining", "Temps restant dans la chanson" } } },
                { "Partie", {
                    { "part.name",       "Partie en cours" },
                    { "part.next",       "Partie suivante" },
                    { "part.barsToNext", "Mesures avant la partie suivante" } } },
                { "Position", {
                    { "position.bar",  "Mesure" },
                    { "position.beat", "Temps dans la mesure" },
                    { "tempo",         "Tempo (BPM)" },
                    { "signature",     "Signature (4/4…)" } } },
                { "Transport", {
                    { "transport.state", "Lecture / arrêt" },
                    { "loop.status",     "État de la boucle (vide hors boucle)" } } },
                { "Setlist", {
                    { "setlist.name",     "Nom de la setlist active" },
                    { "setlist.position", "Position (3 / 12)" },
                    { "setlist.count",    "Nombre de chansons" },
                    { "setlist.duration", "Durée de la setlist" },
                    { "nextSong.title",   "Chanson suivante" } } },
                { "Show", {
                    { "show.name", "Nom du show" } } },
                { "Heure", {
                    { "time",         "Heure (14:05)" },
                    { "time.seconds", "Heure avec secondes" },
                    { "date",         "Date" } } },
                { "Décompte", {
                    { "countdown", "Temps restant du décompte" } } },
            };

            return categories;
        }

        /** Préfixe des variables de paramètre : {{node:Nom du node.Nom du paramètre}}. */
        inline const juce::String nodePrefix ("node:");

        /** Valeur affichée d'un paramètre désigné par « Nom du node.Nom du paramètre ».
            Le nom du node peut contenir des points : chaque coupure possible est essayée. */
        inline juce::String parameterValue (ShowEngine& engine, const juce::String& reference)
        {
            for (int dot = reference.indexOfChar ('.'); dot > 0; dot = reference.indexOfChar (dot + 1, '.'))
            {
                auto node = ParameterWidget::findNode (engine, reference.substring (0, dot));
                if (! node.isValid())
                    continue;

                auto paramName = reference.substring (dot + 1).trim();

                if (paramName.equalsIgnoreCase (rc::layout::types::forcedStopParam) || paramName.equalsIgnoreCase (ui::text ("Arrêt forcé")))
                    return node.isForcedStop() ? ui::text ("Oui") : ui::text ("Non");

                for (auto* p : engine.getParameters (node.getId()))
                    if (engine.getParameterDisplayName (node.getId(), *p).equalsIgnoreCase (paramName)
                         || ShowEngine::getParameterId (*p) == paramName)
                        return p->getCurrentValueAsText();

                return ui::text ("—");
            }

            return ui::text ("—");
        }

        /** Valeur d'une variable ; `found` faux si elle n'existe pas. */
        inline juce::String resolve (const juce::String& rawName, const Context& c, bool& found)
        {
            found = true;
            auto name = rawName.trim();
            auto& info = c.info;
            auto& song = c.song;
            auto& show = c.engine.getShow();

            if (name.startsWithIgnoreCase (nodePrefix))
                return parameterValue (c.engine, name.substring (nodePrefix.length()));

            if (name == "song.title")      return song.isValid() ? song.getName() : juce::String();
            if (name == "song.number")     return info.setlistEntry >= 0 ? juce::String (info.setlistEntry + 1) : juce::String();
            if (name == "song.duration")   return song.isValid() ? rc::formatDuration (song.getLengthInSeconds()) : juce::String();
            if (name == "song.remaining")
                return song.isValid() ? rc::formatDuration (juce::jmax (0.0, song.getLengthInSeconds() - song.beatToSeconds (juce::jmax (0.0, info.beatInSong))))
                                      : juce::String();

            if (name == "part.name")       return song.isValid() ? info.partName : juce::String();

            if (name == "part.next" || name == "part.barsToNext")
            {
                for (int i = 0; song.isValid() && i < song.getNumParts(); ++i)
                {
                    auto part = song.getPart (i);
                    if (part.getBar() > info.bar && part.getBar() < song.getLengthBars())
                        return name == "part.next" ? part.getName() : juce::String (part.getBar() - info.bar);
                }

                return {};
            }

            if (name == "position.bar")    return song.isValid() ? juce::String (info.bar + 1) : juce::String();
            if (name == "position.beat")   return song.isValid() ? juce::String ((int) info.beat + 1) : juce::String();
            if (name == "tempo")           return juce::String (info.tempo, 1);
            if (name == "signature")       return juce::String (info.numerator) + "/" + juce::String (info.denominator);

            if (name == "transport.state") return info.isPlaying ? ui::text ("Lecture") : ui::text ("Arrêt");
            if (name == "loop.status")     return info.loopStatus;

            if (name == "setlist.name")    return show.getActiveSetlist().getName();
            if (name == "setlist.position")
                return info.setlistEntry >= 0 ? juce::String (info.setlistEntry + 1) + " / " + juce::String (info.setlistSize) : juce::String();
            if (name == "setlist.count")   return juce::String (show.getSetlistSize());
            if (name == "setlist.duration") return rc::formatDuration (show.getSetlistDuration());
            if (name == "nextSong.title")  return text::nextSong (c);

            if (name == "show.name")       return show.getName();

            if (name == "time")            return juce::Time::getCurrentTime().formatted ("%H:%M");
            if (name == "time.seconds")    return juce::Time::getCurrentTime().formatted ("%H:%M:%S");
            if (name == "date")            return juce::Time::getCurrentTime().formatted ("%d/%m/%Y");

            if (name == "countdown")
            {
                juce::SharedResourcePointer<Countdown> countdown;
                return Countdown::format (countdown->getRemaining(), true);
            }

            found = false;
            return {};
        }

        /** Remplace chaque {{variable}} par sa valeur. */
        inline juce::String substitute (const juce::String& text, const Context& c)
        {
            juce::String result;
            int pos = 0;

            for (;;)
            {
                auto open = text.indexOf (pos, "{{");
                auto close = open >= 0 ? text.indexOf (open + 2, "}}") : -1;

                if (open < 0 || close < 0)
                    break;

                result << text.substring (pos, open);

                bool found = false;
                auto value = resolve (text.substring (open + 2, close), c, found);
                result << (found ? value : text.substring (open, close + 2));
                pos = close + 2;
            }

            return result + text.substring (pos);
        }
    }

    //==========================================================================
    /**
        Texte enrichi : une petite syntaxe à balises.
            <b>gras</b>  <i>italique</i>  <u>souligné</u>
            <color=#ff8800>couleur</color>  (ou un nom : red, white…)
            <size=64>taille</size>          (en points pour un écran de 1080 pixels de haut)
            <font=Arial>police</font>
        Retour à la ligne : une nouvelle ligne dans le texte. Une balise inconnue reste du texte.
    */
    namespace markup
    {
        struct Style
        {
            bool bold = false, italic = false, underline = false;
            juce::Colour colour { juce::Colours::white };
            float size = 48.0f;
            juce::String font;
            juce::String tag;   // balise qui a ouvert ce style
        };

        /** Construit le texte mis en forme ; `scale` : pixels par point (hauteur de l'écran / 1080). */
        inline juce::AttributedString build (const juce::String& source, const Context& context, Style base, float scale)
        {
            juce::AttributedString result;
            std::vector<Style> stack { base };

            auto append = [&] (const juce::String& raw)
            {
                if (raw.isEmpty())
                    return;

                auto& s = stack.back();
                auto text = variables::substitute (raw, context);

                auto options = juce::FontOptions (juce::jmax (2.0f, s.size * scale))
                                 .withStyle (s.bold ? (s.italic ? "Bold Italic" : "Bold") : (s.italic ? "Italic" : "Regular"));
                if (s.font.isNotEmpty())
                    options = options.withName (s.font);

                juce::Font font (options);
                font.setUnderline (s.underline);
                result.append (text, font, s.colour);
            };

            juce::String pending;
            int i = 0;
            auto length = source.length();

            while (i < length)
            {
                auto ch = source[i];

                if (ch == '<')
                {
                    auto end = source.indexOfChar (i, '>');
                    if (end > i)
                    {
                        auto inside = source.substring (i + 1, end).trim();
                        auto closing = inside.startsWithChar ('/');
                        if (closing)
                            inside = inside.substring (1).trim();

                        auto name = inside.upToFirstOccurrenceOf ("=", false, false).trim().toLowerCase();
                        auto value = inside.fromFirstOccurrenceOf ("=", false, false).trim().unquoted();
                        if (name == "colour")
                            name = "color";

                        auto known = name == "b" || name == "i" || name == "u" || name == "color" || name == "size" || name == "font";

                        if (known)
                        {
                            append (pending);
                            pending.clear();

                            if (closing)
                            {
                                // Referme la dernière balise de ce nom (et celles ouvertes après elle)
                                for (auto k = stack.size(); --k > 0;)
                                    if (stack[k].tag == name)
                                    {
                                        stack.resize (k);
                                        break;
                                    }
                            }
                            else
                            {
                                auto s = stack.back();
                                s.tag = name;

                                if (name == "b")      s.bold = true;
                                if (name == "i")      s.italic = true;
                                if (name == "u")      s.underline = true;
                                if (name == "size")   s.size = juce::jlimit (2.0f, 1000.0f, value.getFloatValue());
                                if (name == "font")   s.font = value;
                                if (name == "color")
                                {
                                    auto hex = value.trimCharactersAtStart ("#");
                                    if (hex.containsOnly ("0123456789abcdefABCDEF") && (hex.length() == 6 || hex.length() == 8))
                                        s.colour = juce::Colour::fromString (hex.length() == 6 ? "ff" + hex : hex);
                                    else
                                        s.colour = juce::Colours::findColourForName (value, s.colour);
                                }

                                stack.push_back (s);
                            }

                            i = end + 1;
                            continue;
                        }
                    }
                }

                pending += juce::String::charToString (ch);
                ++i;
            }

            append (pending);
            return result;
        }
    }

    //==========================================================================
    /** Texte libre, mis en forme par balises, avec des variables. */
    class RichTextWidget : public Widget
    {
    public:
        using Widget::Widget;

        void paint (juce::Graphics& g) override
        {
            // Tailles en points pour un écran de 1080 pixels de haut : on suit la taille de l'écran
            render (g, state, context, getLocalBounds().toFloat(), screenScale * 1080.0f);
        }

        juce::String frameKey() override   // texte une fois les variables remplacées, et ses couleurs
        {
            markup::Style base;
            base.colour = rc::layout::colourOf (state[rc::layout::colour], juce::Colours::white);
            auto text = markup::build (state[rc::layout::text].toString(), context, base, 1.0f);

            juce::String key ("r");
            key << text.getText();

            for (int i = 0; i < text.getNumAttributes(); ++i)
                key << "/" << juce::String::toHexString ((juce::int64) text.getAttribute (i).colour.getARGB());

            return key;
        }

        /** Dessine le texte d'un widget dans `area` (aussi pour l'aperçu de la fenêtre d'édition). */
        static void render (juce::Graphics& g, const juce::ValueTree& state, const Context& context,
                            juce::Rectangle<float> area, float screenHeight)
        {
            namespace L = rc::layout;

            markup::Style base;
            base.bold = (bool) state[L::bold];
            base.italic = (bool) state[L::italic];
            base.colour = L::colourOf (state[L::colour], juce::Colours::white);
            base.size = (float) state[L::fontSize];
            base.font = state[L::font].toString();

            auto text = markup::build (state[L::text].toString(), context, base, screenHeight / 1080.0f);

            auto j = state[L::justify].toString();
            text.setJustification (j == "left" ? juce::Justification::left : j == "right" ? juce::Justification::right
                                                                                          : juce::Justification::horizontallyCentred);
            text.setWordWrap (juce::AttributedString::byWord);

            juce::TextLayout layout;
            layout.createLayout (text, area.getWidth());

            auto v = state[L::valign].toString();
            auto height = layout.getHeight();
            auto y = v == "top" ? area.getY() : v == "bottom" ? area.getBottom() - height : area.getCentreY() - height / 2.0f;

            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (area.toNearestInt());
            layout.draw (g, { area.getX(), y, area.getWidth(), height });
        }
    };

    /** Crée le widget d'un ValueTree WIDGET (nullptr : type inconnu). */
    inline std::unique_ptr<Widget> createWidget (const juce::ValueTree& state, Context& context)
    {
        namespace T = rc::layout::types;
        using Content = TextWidget::Content;
        auto type = state[rc::layout::type].toString();

        auto makeText = [&] (std::function<Content (const Context&)> f) -> std::unique_ptr<Widget>
        {
            return std::make_unique<TextWidget> (state, context, std::move (f));
        };

        if (type == T::setlistPosition)
            return makeText ([] (const Context& c) -> Content
            {
                return { c.info.setlistEntry >= 0 ? juce::String (c.info.setlistEntry + 1) + " / " + juce::String (c.info.setlistSize)
                                                  : ui::text ("Hors setlist"),
                         juce::Colours::white.withAlpha (0.5f) };
            });

        if (type == T::transportState)
            return makeText ([s = state] (const Context& c) -> Content
            {
                namespace L = rc::layout;
                return { c.info.isPlaying ? ui::text ("▶ Lecture") : ui::text ("■ Arrêt"),
                         c.info.isPlaying ? L::colourOf (s[L::playColour], juce::Colour (0xff66bb6a))
                                          : L::colourOf (s[L::stopColour], juce::Colour (0xffef5350)), true };
            });

        if (type == T::songTitle)
            return makeText ([] (const Context& c) -> Content
            {
                if (! c.song.isValid())
                    return { ui::text ("Aucune chanson"), juce::Colours::white.withAlpha (0.6f) };

                return { c.song.getName(), juce::Colours::white };
            });

        if (type == T::partName)
            return makeText ([] (const Context& c) -> Content
            {
                if (! c.song.isValid())
                    return {};

                auto colour = c.info.partIndex >= 0 ? partColour (c.info.partIndex) : juce::Colours::grey;
                return { c.info.partName, colour.brighter (0.4f) };
            });

        if (type == T::position)
            return makeText ([] (const Context& c) -> Content
            {
                if (! c.song.isValid())
                    return {};

                auto& info = c.info;
                return { ui::text ("Mes. ") + juce::String (info.bar + 1) + "." + juce::String ((int) info.beat + 1)
                           + ui::text ("     ") + juce::String (info.tempo, 1) + " BPM"
                           + ui::text ("     ") + juce::String (info.numerator) + "/" + juce::String (info.denominator),
                         juce::Colours::white.withAlpha (0.85f) };
            });

        if (type == T::nextPart)
            return makeText ([s = state] (const Context& c) -> Content
            {
                if (! c.song.isValid())
                    return {};

                auto& info = c.info;
                auto nextPartText = text::nextPart (c);

                if (info.loopStatus.isNotEmpty())
                    nextPartText = info.loopStatus + (info.loopPending != 0 ? juce::String() : ui::text ("  ·  ") + nextPartText);

                if (info.loopPending != 0)
                    return { nextPartText, rc::layout::colourOf (s[rc::layout::warnColour], juce::Colour (0xffffb74d)), true };

                return { nextPartText, juce::Colours::white.withAlpha (0.75f) };
            });

        if (type == T::nextSong)
            return makeText ([] (const Context& c) -> Content
            {
                if (! c.song.isValid())
                    return {};

                return { ui::text ("Chanson suivante : ") + text::nextSong (c), juce::Colour (0xff4fc3f7) };
            });

        if (type == T::clock)
            return makeText ([s = state] (const Context&) -> Content
            {
                auto now = juce::Time::getCurrentTime();
                return { now.formatted ((bool) s[rc::layout::seconds] ? "%H:%M:%S" : "%H:%M"), juce::Colours::white };
            });

        if (type == T::countdown)   return std::make_unique<CountdownWidget> (state, context);
        if (type == T::setlist)     return std::make_unique<SetlistWidget> (state, context);
        if (type == T::meters)      return std::make_unique<MetersWidget> (state, context);
        if (type == T::parameter)   return std::make_unique<ParameterWidget> (state, context);
        if (type == T::text)        return std::make_unique<RichTextWidget> (state, context);
        if (type == T::pulses)      return std::make_unique<PulsesWidget> (state, context);
        if (type == T::timeline)    return std::make_unique<TimelineWidget> (state, context);
        if (type == T::exitButton)  return std::make_unique<ExitButtonWidget> (state, context);

        return nullptr;
    }

    //==========================================================================
    /** Le cadre d'un widget : fond, bordure, angles arrondis, marge intérieure.
        Tailles en points pour un écran de 1080 pixels de haut (elles suivent la taille réelle). */
    class Frame : public juce::Component
    {
    public:
        Frame (std::unique_ptr<Widget> w, bool editing) : widget (std::move (w))
        {
            setInterceptsMouseClicks (false, ! editing);
            addAndMakeVisible (*widget);
        }

        void setScale (float pixelsPerPoint)
        {
            scale = pixelsPerPoint;
            widget->screenScale = pixelsPerPoint;
        }

        void paint (juce::Graphics& g) override
        {
            namespace L = rc::layout;
            auto& state = widget->state;
            auto bounds = getLocalBounds().toFloat();
            auto corner = juce::jmax (0.0f, (float) state[L::radius] * scale);
            auto fill = L::colourOf (state[L::background], juce::Colours::transparentBlack);

            if (! fill.isTransparent())
            {
                g.setColour (fill);
                g.fillRoundedRectangle (bounds, corner);
            }

            auto line = juce::jmax (0.0f, (float) state[L::borderWidth] * scale);
            auto stroke = L::colourOf (state[L::border], juce::Colours::transparentBlack);

            if (line > 0.0f && ! stroke.isTransparent())
            {
                g.setColour (stroke);
                g.drawRoundedRectangle (bounds.reduced (line / 2.0f), corner, line);
            }
        }

        void resized() override
        {
            auto margin = juce::roundToInt (juce::jmax (0.0f, (float) widget->state[rc::layout::padding]) * scale);
            widget->setBounds (getLocalBounds().reduced (margin));
        }

        const std::unique_ptr<Widget> widget;

    private:
        float scale = 1.0f;
    };

    //==========================================================================
    /**
        La surface : le fond du layout et ses widgets, placés en proportion de sa taille.
        Suit les modifications du layout (ajout, suppression, déplacement, réglages) en direct.
    */
    class Surface : public juce::Component,
                    private juce::ValueTree::Listener
    {
    public:
        /** `editing` : aperçu de l'éditeur (widgets inertes, widgets masqués en transparence). */
        Surface (ShowEngine& engine, bool editingPreview) : context (engine), editing (editingPreview)
        {
            setInterceptsMouseClicks (false, ! editing);   // éditeur : la souris va au calque de sélection
            context.update();
        }

        ~Surface() override   { layoutTree.removeListener (this); }

        void setLayout (juce::ValueTree tree)
        {
            if (tree == layoutTree)
                return;

            layoutTree.removeListener (this);
            layoutTree = std::move (tree);
            layoutTree.addListener (this);
            rebuild();
        }

        juce::ValueTree getLayout() const   { return layoutTree; }

        /** Relit l'état du moteur et redessine (appelé par une minuterie). */
        void tick()
        {
            context.update();

            // Seuls les widgets dont l'affichage a changé sont redessinés. Toutes les 30 images,
            // tous le sont : modifications du show (noms de chansons…) que les résumés ignorent.
            auto all = ++ticks % 30 == 0;

            for (auto* f : frames)
            {
                if (! f->isVisible())
                    continue;

                auto& w = *f->widget;
                auto key = w.frameKey();

                if (all || key.isEmpty() || key != w.lastFrameKey)
                {
                    w.lastFrameKey = key;
                    w.repaint();
                }
            }
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (rc::layout::colourOf (layoutTree[rc::layout::background], rc::layout::defaultBackground));
        }

        void resized() override
        {
            for (auto* f : frames)
                place (*f);
        }

        /** Rectangle d'un widget, en pixels de la surface. */
        juce::Rectangle<float> boundsOf (const juce::ValueTree& w) const
        {
            namespace L = rc::layout;
            auto sx = (float) getWidth() / 100.0f, sy = (float) getHeight() / 100.0f;
            return { (float) w[L::x] * sx, (float) w[L::y] * sy, (float) w[L::w] * sx, (float) w[L::h] * sy };
        }

    private:
        void rebuild()
        {
            frames.clear();

            for (auto child : layoutTree)
            {
                if (! child.hasType (rc::layout::WIDGET))
                    continue;

                if (auto widget = createWidget (child, context))
                {
                    widget->setInteractive (! editing);
                    auto* frame = frames.add (new Frame (std::move (widget), editing));
                    addChildComponent (*frame);
                    place (*frame);
                }
            }

            repaint();
        }

        void place (Frame& f)
        {
            f.setScale ((float) getHeight() / 1080.0f);
            f.setBounds (boundsOf (f.widget->state).toNearestInt());

            auto shown = (bool) f.widget->state[rc::layout::visible];
            f.setVisible (shown || editing);
            f.setAlpha (shown ? 1.0f : 0.3f);
        }

        Frame* frameFor (const juce::ValueTree& tree) const
        {
            for (auto* f : frames)
                if (f->widget->state == tree)
                    return f;

            return nullptr;
        }

        void valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& id) override
        {
            namespace L = rc::layout;

            if (tree == layoutTree)
            {
                repaint();
                return;
            }

            if (auto* f = frameFor (tree))
            {
                if (id == L::x || id == L::y || id == L::w || id == L::h || id == L::visible)
                    place (*f);

                f->resized();             // marge intérieure
                f->repaint();
                f->widget->resized();     // certains réglages changent la disposition interne (boutons du décompte)
                f->widget->repaint();
            }
        }

        void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override          { rebuild(); }
        void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override   { rebuild(); }
        void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override           { rebuild(); }

        Context context;
        const bool editing;
        int ticks = 0;
        juce::ValueTree layoutTree;
        juce::OwnedArray<Frame> frames;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Surface)
    };
}
