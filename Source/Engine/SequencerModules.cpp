#include "SequencerModules.h"
#include "../App/Translation.h"
#include "../UI/Theme.h"
#include "../UI/Icons.h"

namespace rc::modules
{
    namespace
    {
        juce::String utf8 (const char* text)   { return rc::tr (text); }   // texte visible, traduit

        // Batterie General MIDI : une note par ligne par défaut
        const int defaultDrumNotes[] = { 36, 38, 42, 46, 39, 45, 48, 49, 51, 37, 41, 43, 47, 50, 56, 54 };

        void ignoreOff (int, const juce::MidiMessage&, int) {}

        /** Bouton « Écouter » : joue le séquenceur sans lancer le transport. */
        void setupPreviewButton (juce::TextButton& button, SequencerPreview& preview)
        {
            button.setTooltip (utf8 ("Écouter la séquence sans lancer la lecture (tempo de la chanson en cours, depuis son début)"));
            button.onClick = [&preview] { preview.requested = ! preview.requested.load(); };
        }

        void refreshPreviewButton (juce::TextButton& button, const SequencerPreview& preview)
        {
            auto on = preview.requested.load();
            button.setToggleState (on, juce::dontSendNotification);
            ui::icons::set (button, on ? "square" : "play");

            if (auto text = on ? utf8 ("Arrêt") : utf8 ("Écouter"); button.getButtonText() != text)
                button.setButtonText (text);
        }

        // État commun : paramètres + attributs propres au module
        std::unique_ptr<juce::XmlElement> parametersToXml (juce::AudioProcessor& processor, const char* tag)
        {
            auto xml = std::make_unique<juce::XmlElement> (tag);

            for (auto* p : processor.getParameters())
                if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                    xml->setAttribute (withId->paramID, (double) p->getValue());

            return xml;
        }

        void parametersFromXml (juce::AudioProcessor& processor, const juce::XmlElement& xml)
        {
            for (auto* p : processor.getParameters())
                if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                    if (xml.hasAttribute (withId->paramID))
                        p->setValueNotifyingHost ((float) xml.getDoubleAttribute (withId->paramID));
        }

        juce::String noteName (int note)   { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }
    }

    //==========================================================================
    // Horloge
    //==========================================================================
    void StepClock::beginBlock (const playback::BlockContext& ctx, juce::MidiBuffer& out)
    {
        discontinuity = false;

        if (ctx.numSegments == 0)
        {
            if (playing)
                releaseAll (out, 0, ignoreOff);
            playing = false;
            return;
        }

        auto& first = ctx.segments[0];
        auto continuous = playing && first.entry == lastEntry && std::abs (first.startSeconds - lastEnd) < 2.0 / ctx.sampleRate;

        if (! continuous)
        {
            releaseAll (out, first.startSample, ignoreOff);
            discontinuity = true;
        }

        auto& last = ctx.segments[ctx.numSegments - 1];
        playing = true;
        lastEntry = last.entry;
        lastEnd = last.startSeconds + last.numSamples / ctx.sampleRate;
    }

    void StepClock::noteOn (juce::MidiBuffer& out, int offset, int channel, int note, int velocity, double offBeat, int entry, int tag)
    {
        // Même note encore tenue : relâchée d'abord
        for (int i = 0; i < numPending; ++i)
            if (pending[i].channel == channel && pending[i].note == note)
            {
                out.addEvent (juce::MidiMessage::noteOff (channel, note), offset);
                pending[i] = pending[--numPending];
                break;
            }

        out.addEvent (juce::MidiMessage::noteOn (channel, note, (juce::uint8) juce::jlimit (1, 127, velocity)), offset);

        if (numPending < maxPending)
            pending[numPending++] = { channel, note, entry, tag, offBeat };
    }

    //==========================================================================
    // Séquenceur à grille
    //==========================================================================
    StepSequencerModule::StepSequencerModule (ShowGraph& g, const juce::String& nodeId)
        : ModuleNode (g, nodeId, "Sequencer", 0, 0, false, true)
    {
        for (int r = 0; r < maxRows; ++r)
            notes[r] = defaultDrumNotes[r];

        for (auto& c : cells)
            c = 0;

        enabled = new juce::AudioParameterBool (juce::ParameterID { "enabled", 1 }, rc::tr ("Actif"), true);
        addParameter (enabled);
    }

    void StepSequencerModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        buffer.clear();
        midi.clear();
        applySnapshot();

        auto& ctx = preview.contextFor (graph.getBlockContext(), buffer.getNumSamples());
        clock.beginBlock (ctx, midi);

        if (ctx.panic)
            clock.releaseAll (midi, 0, ignoreOff);

        if (ctx.numSegments == 0 || ! enabled->get())
        {
            if (! enabled->get())
                clock.releaseAll (midi, 0, ignoreOff);

            currentStep = -1;
            return;
        }

        auto res = juce::jlimit (0, juce::numElementsInArray (resolutions) - 1, resolution.load());
        auto stepBeats = resolutions[res].beats;
        auto steps = juce::jlimit (1, maxSteps, numSteps.load());
        auto rows = juce::jlimit (1, maxRows, numRows.load());
        auto ch = juce::jlimit (1, 16, channel.load());
        auto gate = juce::jlimit (5, 100, gatePercent.load()) / 100.0;

        for (int s = 0; s < ctx.numSegments; ++s)
        {
            clock.releaseDue (ctx, s, midi, ignoreOff);

            clock.forEachStep (ctx, s, stepBeats, [&] (const StepClock::Step& step)
            {
                auto column = (int) (step.index % steps);
                currentStep = column;

                for (int r = 0; r < rows; ++r)
                    if (auto velocity = cells[r * maxSteps + column].load(); velocity > 0)
                        clock.noteOn (midi, step.offset, ch, notes[r].load(), velocity,
                                      step.beat + stepBeats * gate, ctx.segments[s].entry);
            });
        }
    }

    void StepSequencerModule::getStateInformation (juce::MemoryBlock& data)
    {
        auto xml = parametersToXml (*this, "SEQUENCER");
        xml->setAttribute ("rows", numRows.load());
        xml->setAttribute ("steps", numSteps.load());
        xml->setAttribute ("resolution", resolution.load());
        xml->setAttribute ("channel", channel.load());
        xml->setAttribute ("gate", gatePercent.load());

        juce::StringArray noteList, cellList;
        for (int r = 0; r < maxRows; ++r)
            noteList.add (juce::String (notes[r].load()));
        for (auto& c : cells)
            cellList.add (juce::String (c.load()));

        xml->setAttribute ("notes", noteList.joinIntoString (","));
        xml->setAttribute ("cells", cellList.joinIntoString (","));
        copyXmlToBinary (*xml, data);
    }

    void StepSequencerModule::setStateInformation (const void* data, int size)
    {
        auto xml = getXmlFromBinary (data, size);
        if (xml == nullptr)
            return;

        parametersFromXml (*this, *xml);
        numRows = xml->getIntAttribute ("rows", 8);
        numSteps = xml->getIntAttribute ("steps", 16);
        resolution = xml->getIntAttribute ("resolution", 2);
        channel = xml->getIntAttribute ("channel", 10);
        gatePercent = xml->getIntAttribute ("gate", 50);

        auto noteList = juce::StringArray::fromTokens (xml->getStringAttribute ("notes"), ",", {});
        for (int r = 0; r < maxRows && r < noteList.size(); ++r)
            notes[r] = juce::jlimit (0, 127, noteList[r].getIntValue());

        auto cellList = juce::StringArray::fromTokens (xml->getStringAttribute ("cells"), ",", {});
        for (int i = 0; i < maxRows * maxSteps && i < cellList.size(); ++i)
            cells[i] = juce::jlimit (0, 127, cellList[i].getIntValue());
    }

    //==========================================================================
    namespace
    {
        /** Éditeur du séquenceur : réglages en haut, grille dessous. */
        class StepSequencerEditor : public juce::AudioProcessorEditor,
                                    private juce::Timer
        {
        public:
            explicit StepSequencerEditor (StepSequencerModule& m) : AudioProcessorEditor (m), module (m)
            {
                auto setupNumber = [this] (juce::Slider& s, int min, int max, std::atomic<int>& target)
                {
                    s.setSliderStyle (juce::Slider::IncDecButtons);
                    s.setRange (min, max, 1);
                    s.setValue (target.load(), juce::dontSendNotification);
                    s.onValueChange = [this, &s, &target] { target = (int) s.getValue(); resized(); repaint(); };
                    addAndMakeVisible (s);
                };

                setupNumber (rowsSlider, 1, StepSequencerModule::maxRows, module.numRows);
                setupNumber (stepsSlider, 1, StepSequencerModule::maxSteps, module.numSteps);
                setupNumber (gateSlider, 5, 100, module.gatePercent);
                gateSlider.setTextValueSuffix (" %");

                for (int i = 0; i < juce::numElementsInArray (StepSequencerModule::resolutions); ++i)
                    resolutionBox.addItem (utf8 (StepSequencerModule::resolutions[i].label), i + 1);
                resolutionBox.setSelectedId (module.resolution.load() + 1, juce::dontSendNotification);
                resolutionBox.onChange = [this] { module.resolution = resolutionBox.getSelectedId() - 1; };

                for (int c = 1; c <= 16; ++c)
                    channelBox.addItem (rc::tr ("Canal ") + juce::String (c), c);
                channelBox.setSelectedId (module.channel.load(), juce::dontSendNotification);
                channelBox.onChange = [this] { module.channel = channelBox.getSelectedId(); };

                enabledButton.setButtonText (rc::tr ("Actif"));
                enabledAttachment = std::make_unique<juce::ButtonParameterAttachment> (*module.enabled, enabledButton);

                for (auto [label, text] : { std::pair<juce::Label*, juce::String> { &rowsLabel, rc::tr ("Lignes") },
                                            std::pair<juce::Label*, juce::String> { &stepsLabel, rc::tr ("Pas") },
                                            std::pair<juce::Label*, juce::String> { &resolutionLabel, utf8 ("Résolution") },
                                            std::pair<juce::Label*, juce::String> { &gateLabel, utf8 ("Durée") } })
                {
                    label->setText (text, juce::dontSendNotification);
                    addAndMakeVisible (label);
                }

                hint.setText (utf8 ("Clic : allumer / éteindre (glisser pour peindre)  ·  Maj + glisser : vélocité  ·  "
                                    "molette sur une note : la changer"),
                              juce::dontSendNotification);
                hint.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.55f));

                setupPreviewButton (previewButton, module.preview);
                refreshPreviewButton (previewButton, module.preview);

                for (auto* c : std::initializer_list<juce::Component*> { &resolutionBox, &channelBox, &enabledButton, &previewButton, &hint })
                    addAndMakeVisible (c);

                setSize (1000, 460);
                setResizable (true, false);
                startTimerHz (30);
            }

            ~StepSequencerEditor() override
            {
                module.preview.requested = false;   // fenêtre fermée : l'écoute s'arrête
                enabledAttachment = nullptr;
            }

            void paint (juce::Graphics& g) override
            {
                ui::theme::paintPanel (g, getLocalBounds());

                auto rows = juce::jlimit (1, StepSequencerModule::maxRows, module.numRows.load());
                auto steps = juce::jlimit (1, StepSequencerModule::maxSteps, module.numSteps.load());
                auto current = module.currentStep.load();
                auto area = gridArea();
                auto cellW = (float) area.getWidth() / (float) steps;
                auto cellH = (float) area.getHeight() / (float) rows;

                for (int r = 0; r < rows; ++r)
                {
                    auto y = (float) area.getY() + cellH * (float) r;

                    // Note de la ligne
                    g.setColour (juce::Colours::white.withAlpha (0.85f));
                    g.setFont (juce::Font (juce::FontOptions (juce::jmin (14.0f, cellH * 0.6f))));
                    g.drawText (noteName (module.notes[r].load()) + "  (" + juce::String (module.notes[r].load()) + ")",
                                juce::Rectangle<float> (8.0f, y, (float) headerWidth - 12.0f, cellH), juce::Justification::centredLeft);

                    for (int s = 0; s < steps; ++s)
                    {
                        auto r2 = juce::Rectangle<float> ((float) area.getX() + cellW * (float) s, y, cellW, cellH).reduced (2.0f);
                        auto velocity = module.cells[r * StepSequencerModule::maxSteps + s].load();
                        auto beatGroup = (s / 4) % 2 == 0;

                        g.setColour (velocity > 0 ? ui::theme::palette().accent.withAlpha (0.35f + 0.65f * (float) velocity / 127.0f)
                                                  : juce::Colours::white.withAlpha (beatGroup ? 0.08f : 0.04f));
                        g.fillRoundedRectangle (r2, 3.0f);

                        if (s == current)
                        {
                            g.setColour (juce::Colours::white.withAlpha (0.8f));
                            g.drawRoundedRectangle (r2, 3.0f, 1.5f);
                        }
                    }
                }
            }

            void resized() override
            {
                auto r = getLocalBounds().reduced (10);
                auto top = r.removeFromTop (28);

                auto place = [&top] (juce::Component& c, int width) { c.setBounds (top.removeFromLeft (width)); top.removeFromLeft (6); };
                place (enabledButton, 70);
                place (previewButton, 100);
                place (rowsLabel, 48);    place (rowsSlider, 96);
                place (stepsLabel, 32);   place (stepsSlider, 96);
                place (resolutionLabel, 80); place (resolutionBox, 120);
                place (gateLabel, 48);    place (gateSlider, 110);
                place (channelBox, 100);

                hint.setBounds (getLocalBounds().reduced (10).removeFromBottom (20));
            }

            void mouseDown (const juce::MouseEvent& e) override
            {
                auto cell = cellAt (e.position);
                if (cell.first < 0)
                    return;

                auto index = cell.first * StepSequencerModule::maxSteps + cell.second;
                velocityMode = e.mods.isShiftDown() || e.mods.isPopupMenu();

                if (velocityMode)
                {
                    dragCell = index;
                    dragStartVelocity = juce::jmax (1, module.cells[index].load());
                    module.cells[index] = dragStartVelocity;
                }
                else
                {
                    paintValue = module.cells[index].load() > 0 ? 0 : 100;
                    module.cells[index] = paintValue;
                }

                repaint();
            }

            void mouseDrag (const juce::MouseEvent& e) override
            {
                if (velocityMode)
                {
                    if (dragCell >= 0)
                        module.cells[dragCell] = juce::jlimit (1, 127, dragStartVelocity - e.getDistanceFromDragStartY());
                }
                else
                {
                    auto cell = cellAt (e.position);
                    if (cell.first >= 0)
                        module.cells[cell.first * StepSequencerModule::maxSteps + cell.second] = paintValue;
                }

                repaint();
            }

            void mouseUp (const juce::MouseEvent&) override   { dragCell = -1; }

            void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
            {
                // Molette sur le nom d'une ligne : sa note
                if (e.position.x >= (float) headerWidth)
                    return;

                auto area = gridArea();
                auto rows = juce::jlimit (1, StepSequencerModule::maxRows, module.numRows.load());
                auto row = (int) ((e.position.y - (float) area.getY()) / ((float) area.getHeight() / (float) rows));

                if (juce::isPositiveAndBelow (row, rows))
                {
                    module.notes[row] = juce::jlimit (0, 127, module.notes[row].load() + (wheel.deltaY > 0 ? 1 : -1));
                    repaint();
                }
            }

        private:
            static constexpr int headerWidth = 110;

            juce::Rectangle<int> gridArea() const
            {
                return getLocalBounds().reduced (10).withTrimmedTop (40).withTrimmedBottom (26).withTrimmedLeft (headerWidth);
            }

            std::pair<int, int> cellAt (juce::Point<float> p) const
            {
                auto area = gridArea();
                if (! area.toFloat().contains (p))
                    return { -1, -1 };

                auto rows = juce::jlimit (1, StepSequencerModule::maxRows, module.numRows.load());
                auto steps = juce::jlimit (1, StepSequencerModule::maxSteps, module.numSteps.load());
                auto row = juce::jlimit (0, rows - 1, (int) ((p.y - (float) area.getY()) / ((float) area.getHeight() / (float) rows)));
                auto step = juce::jlimit (0, steps - 1, (int) ((p.x - (float) area.getX()) / ((float) area.getWidth() / (float) steps)));
                return { row, step };
            }

            void timerCallback() override
            {
                refreshPreviewButton (previewButton, module.preview);

                if (auto current = module.currentStep.load(); current != shownStep)
                {
                    shownStep = current;
                    repaint (gridArea());
                }
            }

            StepSequencerModule& module;
            juce::Label rowsLabel, stepsLabel, resolutionLabel, gateLabel, hint;
            juce::Slider rowsSlider, stepsSlider, gateSlider;
            juce::ComboBox resolutionBox, channelBox;
            juce::ToggleButton enabledButton;
            juce::TextButton previewButton;
            std::unique_ptr<juce::ButtonParameterAttachment> enabledAttachment;

            bool velocityMode = false;
            int paintValue = 100, dragCell = -1, dragStartVelocity = 100, shownStep = -2;
        };
    }

    juce::AudioProcessorEditor* StepSequencerModule::createEditor()   { return new StepSequencerEditor (*this); }

    //==========================================================================
    // Séquenceur euclidien
    //==========================================================================
    EuclideanModule::EuclideanModule (ShowGraph& g, const juce::String& nodeId, int circlesToUse)
        : ModuleNode (g, nodeId, "Euclidean generator", 0, 0, false, true),
          numCircles (juce::jlimit (1, maxCircles, circlesToUse))
    {
        // Des motifs de départ variés : 4/4 de grosse caisse, tresillo, 5 contre 8…
        const int startPulses[] = { 4, 3, 5, 2, 7, 3, 5, 4, 3, 2, 5, 7, 3, 4, 5, 2 };
        const int startSteps[]  = { 16, 8, 8, 16, 16, 12, 16, 8, 5, 7, 9, 12, 7, 6, 13, 3 };

        for (int i = 0; i < maxCircles; ++i)
        {
            circles[(size_t) i].steps = startSteps[i];
            circles[(size_t) i].pulses = startPulses[i];
            circles[(size_t) i].note = defaultDrumNotes[i];
        }

        enabled = new juce::AudioParameterBool (juce::ParameterID { "enabled", 1 }, rc::tr ("Actif"), true);
        addParameter (enabled);
    }

    void EuclideanModule::prepareToPlay (double, int)
    {
        for (auto& buffer : perCircle)
            buffer.ensureSize (512);
    }

    void EuclideanModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        buffer.clear();
        midi.clear();
        applySnapshot();

        for (auto& b : perCircle)
            b.clear();

        // Les note-off vont aussi sur la sortie de leur cercle (tag = numéro du cercle).
        auto copyToCircle = [this] (int tag, const juce::MidiMessage& message, int offset)
        {
            if (juce::isPositiveAndBelow (tag, numCircles))
                perCircle[(size_t) tag].addEvent (message, offset);
        };

        auto& ctx = preview.contextFor (graph.getBlockContext(), buffer.getNumSamples());

        if (ctx.numSegments == 0 || ! enabled->get() || ctx.panic)
        {
            clock.releaseAll (midi, 0, copyToCircle);
            clock.beginBlock (ctx, midi);

            for (int c = 0; c < numCircles; ++c)
                circles[(size_t) c].currentStep = -1;
            return;
        }

        // Saut : tout est relâché (aussi sur les sorties de chaque cercle)
        {
            juce::MidiBuffer released;
            clock.beginBlock (ctx, released);

            for (const auto metadata : released)
            {
                midi.addEvent (metadata.getMessage(), metadata.samplePosition);
                for (int c = 0; c < numCircles; ++c)
                    perCircle[(size_t) c].addEvent (metadata.getMessage(), metadata.samplePosition);
            }
        }

        for (int s = 0; s < ctx.numSegments; ++s)
        {
            clock.releaseDue (ctx, s, midi, copyToCircle);

            for (int c = 0; c < numCircles; ++c)
            {
                auto& circle = circles[(size_t) c];
                auto n = juce::jlimit (1, maxSteps, circle.steps.load());
                auto stepBeats = 4.0 / n;   // n pas par mesure de 4 temps, quelle que soit la signature

                clock.forEachStep (ctx, s, stepBeats, [&] (const StepClock::Step& step)
                {
                    auto i = (int) (step.index % n);
                    circle.currentStep = i;

                    if (circle.muted.load() || ! isHit (i, n, circle.pulses.load(), circle.rotation.load()))
                        return;

                    juce::MidiBuffer one;
                    auto ch = juce::jlimit (1, 16, circle.channel.load());
                    clock.noteOn (one, step.offset, ch, juce::jlimit (0, 127, circle.note.load()), circle.velocity.load(),
                                  step.beat + stepBeats * 0.5, ctx.segments[s].entry, c);

                    for (const auto metadata : one)
                    {
                        midi.addEvent (metadata.getMessage(), metadata.samplePosition);
                        perCircle[(size_t) c].addEvent (metadata.getMessage(), metadata.samplePosition);
                    }
                });
            }
        }
    }

    void EuclideanModule::getStateInformation (juce::MemoryBlock& data)
    {
        auto xml = parametersToXml (*this, "EUCLIDEAN");

        for (int c = 0; c < maxCircles; ++c)
        {
            auto& circle = circles[(size_t) c];
            auto* child = xml->createNewChildElement ("CIRCLE");
            child->setAttribute ("steps", circle.steps.load());
            child->setAttribute ("pulses", circle.pulses.load());
            child->setAttribute ("rotation", circle.rotation.load());
            child->setAttribute ("note", circle.note.load());
            child->setAttribute ("velocity", circle.velocity.load());
            child->setAttribute ("channel", circle.channel.load());
            child->setAttribute ("muted", circle.muted.load());
        }

        copyXmlToBinary (*xml, data);
    }

    void EuclideanModule::setStateInformation (const void* data, int size)
    {
        auto xml = getXmlFromBinary (data, size);
        if (xml == nullptr)
            return;

        parametersFromXml (*this, *xml);
        int c = 0;

        for (auto* child : xml->getChildWithTagNameIterator ("CIRCLE"))
        {
            if (c >= maxCircles)
                break;

            auto& circle = circles[(size_t) c++];
            circle.steps = juce::jlimit (1, maxSteps, child->getIntAttribute ("steps", 8));
            circle.pulses = juce::jlimit (0, maxSteps, child->getIntAttribute ("pulses", 3));
            circle.rotation = child->getIntAttribute ("rotation", 0);
            circle.note = juce::jlimit (0, 127, child->getIntAttribute ("note", 36));
            circle.velocity = juce::jlimit (1, 127, child->getIntAttribute ("velocity", 100));
            circle.channel = juce::jlimit (1, 16, child->getIntAttribute ("channel", 10));
            circle.muted = child->getBoolAttribute ("muted", false);
        }
    }

    //==========================================================================
    namespace
    {
        /** Un cercle : le motif, et ses réglages. */
        class CircleView : public juce::Component
        {
        public:
            CircleView (EuclideanModule::Circle& c, int circleIndex) : circle (c), index (circleIndex)
            {
                auto setup = [this] (juce::Slider& s, int min, int max, std::atomic<int>& target, const juce::String& prefix)
                {
                    s.setSliderStyle (juce::Slider::IncDecButtons);
                    s.setRange (min, max, 1);
                    s.textFromValueFunction = [prefix] (double v) { return prefix + juce::String ((int) v); };
                    s.setValue (target.load(), juce::dontSendNotification);
                    s.updateText();
                    s.onValueChange = [this, &s, &target] { target = (int) s.getValue(); repaint(); };
                    addAndMakeVisible (s);
                };

                setup (steps, 1, EuclideanModule::maxSteps, circle.steps, rc::tr ("Pas "));
                setup (pulses, 0, EuclideanModule::maxSteps, circle.pulses, rc::tr ("Coups "));
                setup (rotation, -31, 31, circle.rotation, rc::tr ("Rot. "));
                setup (note, 0, 127, circle.note, "Note ");
                setup (velocity, 1, 127, circle.velocity, utf8 ("Vél. "));

                for (int ch = 1; ch <= 16; ++ch)
                    channel.addItem (rc::tr ("Canal ") + juce::String (ch), ch);
                channel.setSelectedId (circle.channel.load(), juce::dontSendNotification);
                channel.onChange = [this] { circle.channel = channel.getSelectedId(); };
                addAndMakeVisible (channel);

                mute.setButtonText ("Mute");
                mute.setToggleState (circle.muted.load(), juce::dontSendNotification);
                mute.onClick = [this] { circle.muted = mute.getToggleState(); repaint(); };
                addAndMakeVisible (mute);
            }

            void paint (juce::Graphics& g) override
            {
                g.setColour (juce::Colours::white.withAlpha (0.05f));
                g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), 6.0f);

                auto area = circleArea().toFloat();
                auto n = juce::jlimit (1, EuclideanModule::maxSteps, circle.steps.load());
                auto k = circle.pulses.load();
                auto r = circle.rotation.load();
                auto current = circle.currentStep.load();
                auto radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 8.0f;
                auto centre = area.getCentre();
                auto colour = circle.muted.load() ? juce::Colours::grey : ui::theme::palette().accent;

                g.setColour (juce::Colours::white.withAlpha (0.12f));
                g.drawEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre), 1.0f);

                for (int i = 0; i < n; ++i)
                {
                    auto angle = juce::MathConstants<float>::twoPi * (float) i / (float) n - juce::MathConstants<float>::halfPi;
                    auto p = centre + juce::Point<float> (std::cos (angle), std::sin (angle)) * radius;
                    auto hit = EuclideanModule::isHit (i, n, k, r);
                    auto size = i == current ? 14.0f : 10.0f;

                    g.setColour (hit ? colour : juce::Colours::white.withAlpha (0.2f));
                    g.fillEllipse (juce::Rectangle<float> (size, size).withCentre (p));

                    if (i == current)
                    {
                        g.setColour (juce::Colours::white);
                        g.drawEllipse (juce::Rectangle<float> (size + 4.0f, size + 4.0f).withCentre (p), 1.5f);
                    }
                }

                g.setColour (juce::Colours::white.withAlpha (0.85f));
                g.setFont (juce::Font (juce::FontOptions (13.0f).withStyle ("Bold")));
                g.drawText (juce::String (index + 1), area.withSizeKeepingCentre (40.0f, 20.0f), juce::Justification::centred);
                g.setFont (juce::Font (juce::FontOptions (11.0f)));
                g.drawText (juce::String (k) + "/" + juce::String (n) + "  " + noteName (circle.note.load()),
                            area.withSizeKeepingCentre (100.0f, 20.0f).translated (0.0f, 16.0f), juce::Justification::centred);
            }

            void resized() override
            {
                auto r = getLocalBounds().reduced (8);
                r.removeFromTop (circleArea().getHeight() + 4);

                for (auto* c : std::initializer_list<juce::Component*> { &steps, &pulses, &rotation, &note, &velocity })
                {
                    c->setBounds (r.removeFromTop (24));
                    r.removeFromTop (3);
                }

                auto last = r.removeFromTop (24);
                mute.setBounds (last.removeFromRight (60));
                channel.setBounds (last);
            }

            void refreshStep()
            {
                if (auto current = circle.currentStep.load(); current != shownStep)
                {
                    shownStep = current;
                    repaint (circleArea());
                }
            }

        private:
            juce::Rectangle<int> circleArea() const   { return getLocalBounds().reduced (8).removeFromTop (getWidth() - 16); }

            EuclideanModule::Circle& circle;
            const int index;
            juce::Slider steps, pulses, rotation, note, velocity;
            juce::ComboBox channel;
            juce::ToggleButton mute;
            int shownStep = -2;
        };

        class EuclideanEditor : public juce::AudioProcessorEditor,
                                private juce::Timer
        {
        public:
            explicit EuclideanEditor (EuclideanModule& m) : AudioProcessorEditor (m), module (m)
            {
                enabledButton.setButtonText (rc::tr ("Actif"));
                enabledAttachment = std::make_unique<juce::ButtonParameterAttachment> (*module.enabled, enabledButton);
                addAndMakeVisible (enabledButton);

                setupPreviewButton (previewButton, module.preview);
                refreshPreviewButton (previewButton, module.preview);
                addAndMakeVisible (previewButton);

                hint.setText (utf8 ("Chaque cercle : n pas par mesure de 4 temps (la signature est ignorée), k coups répartis "
                                    "au mieux, une rotation. Sortie « Tous » + une sortie MIDI par cercle (rack). "
                                    "Nombre de cercles : « Configurer… » dans le rack."),
                              juce::dontSendNotification);
                hint.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.6f));
                hint.setJustificationType (juce::Justification::topLeft);
                addAndMakeVisible (hint);

                for (int c = 0; c < module.getNumCircles(); ++c)
                    addAndMakeVisible (views.add (new CircleView (module.getCircle (c), c)));

                auto columns = juce::jmin (4, module.getNumCircles());
                auto rows = (module.getNumCircles() + columns - 1) / columns;
                setSize (20 + columns * (cardWidth + 6), 90 + rows * (cardHeight + 6));
                setResizable (true, false);
                startTimerHz (30);
            }

            ~EuclideanEditor() override
            {
                module.preview.requested = false;   // fenêtre fermée : l'écoute s'arrête
                enabledAttachment = nullptr;
            }

            void paint (juce::Graphics& g) override   { ui::theme::paintPanel (g, getLocalBounds()); }

            void resized() override
            {
                auto r = getLocalBounds().reduced (10);
                auto top = r.removeFromTop (50);
                enabledButton.setBounds (top.removeFromLeft (80).withHeight (26));
                previewButton.setBounds (top.removeFromLeft (100).withHeight (26));
                top.removeFromLeft (10);
                hint.setBounds (top);
                r.removeFromTop (6);

                auto columns = juce::jmax (1, r.getWidth() / (cardWidth + 6));
                for (int i = 0; i < views.size(); ++i)
                    views[i]->setBounds (r.getX() + (i % columns) * (cardWidth + 6), r.getY() + (i / columns) * (cardHeight + 6),
                                         cardWidth, cardHeight);
            }

        private:
            static constexpr int cardWidth = 180, cardHeight = 380;

            void timerCallback() override
            {
                refreshPreviewButton (previewButton, module.preview);

                for (auto* v : views)
                    v->refreshStep();
            }

            EuclideanModule& module;
            juce::ToggleButton enabledButton;
            juce::TextButton previewButton;
            std::unique_ptr<juce::ButtonParameterAttachment> enabledAttachment;
            juce::Label hint;
            juce::OwnedArray<CircleView> views;
        };
    }

    juce::AudioProcessorEditor* EuclideanModule::createEditor()   { return new EuclideanEditor (*this); }
}
