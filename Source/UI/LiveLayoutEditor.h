#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "../Engine/ShowEngine.h"
#include "../App/AppInfo.h"
#include "../Model/LiveLayout.h"
#include "LiveWidgets.h"
#include "LiveTextEditor.h"
#include "Dialogs.h"
#include "Strings.h"
#include "Icons.h"

/**
    Éditeur des layouts de la vue Live (Affichage › Layouts Live…).

      - en haut : choix du layout, nouveau / dupliquer / renommer / supprimer / importer /
        exporter, « Utiliser en live », format de l'aperçu, grille et magnétisme ;
      - à gauche : « + Ajouter » et la liste des widgets (case : visible) ;
      - au centre : l'aperçu, avec de vraies données ; on y déplace et redimensionne les
        widgets à la souris (poignées), aimantés à la grille (Alt : sans aimant) ;
      - à droite : les réglages du widget sélectionné (ou du layout, sans sélection).

    Les modifications sont enregistrées automatiquement et apparaissent en direct dans la vue
    Live si le layout est celui utilisé. Ctrl+Z / Ctrl+Y : annuler / rétablir (propre à
    l'éditeur). Suppr : supprimer, flèches : déplacer d'une case, Ctrl+D : dupliquer.
*/
namespace live
{
    //==========================================================================
    /** Réglage de couleur : un bouton qui montre la couleur et ouvre un sélecteur.
        Valeur vide : « Automatique » (la couleur prévue par le widget). */
    class ColourProperty : public juce::PropertyComponent,
                           private juce::Value::Listener
    {
    public:
        ColourProperty (juce::ValueTree tree, const juce::Identifier& id, juce::UndoManager* um,
                        const juce::String& propertyName, juce::Colour automatic)
            : PropertyComponent (propertyName), undo (um), autoColour (automatic)
        {
            value = tree.getPropertyAsValue (id, um, true);
            value.addListener (this);

            button.onClick = [this] { openPicker(); };
            addAndMakeVisible (button);
            refresh();
        }

        ~ColourProperty() override   { value.removeListener (this); }

        void refresh() override
        {
            auto text = value.toString();
            button.setButtonText (text.isEmpty() ? ui::text ("Automatique") : "#" + juce::Colour::fromString (text).toDisplayString (true));
            button.setColour (juce::TextButton::buttonColourId, rc::layout::colourOf (value.getValue(), autoColour));
            button.setColour (juce::TextButton::textColourOffId,
                              rc::layout::colourOf (value.getValue(), autoColour).contrasting (1.0f));
        }

    private:
        void valueChanged (juce::Value&) override   { refresh(); }

        class Picker : public juce::Component,
                       private juce::ChangeListener
        {
        public:
            Picker (juce::Value v, juce::UndoManager* um, juce::Colour automatic) : value (std::move (v))
            {
                if (um != nullptr)
                    um->beginNewTransaction();

                selector.setCurrentColour (rc::layout::colourOf (value.getValue(), automatic), juce::dontSendNotification);
                selector.addChangeListener (this);
                addAndMakeVisible (selector);

                const juce::Colour presets[] = { juce::Colours::white, juce::Colour (0xffb0bec5), juce::Colour (0xff101216),
                                                 juce::Colours::black, juce::Colour (0xffef5350), juce::Colour (0xffffb74d),
                                                 juce::Colour (0xfffdd835), juce::Colour (0xff66bb6a), juce::Colour (0xff4fc3f7),
                                                 juce::Colour (0xff5c6bc0), juce::Colour (0xffab47bc), juce::Colour (0xffec407a) };

                for (auto c : presets)
                {
                    auto* b = swatches.add (new juce::TextButton());
                    b->setColour (juce::TextButton::buttonColourId, c);
                    b->onClick = [this, c] { selector.setCurrentColour (c); };
                    addAndMakeVisible (b);
                }

                autoButton.setButtonText (ui::text ("Automatique"));
                autoButton.onClick = [this]
                {
                    value = juce::String();
                    if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                        box->dismiss();
                };
                addAndMakeVisible (autoButton);

                setSize (300, 380);
            }

            ~Picker() override   { selector.removeChangeListener (this); }

            void resized() override
            {
                auto r = getLocalBounds().reduced (8);
                autoButton.setBounds (r.removeFromBottom (26));
                r.removeFromBottom (6);

                auto row = r.removeFromBottom (24);
                auto w = row.getWidth() / juce::jmax (1, swatches.size());
                for (auto* b : swatches)
                    b->setBounds (row.removeFromLeft (w).reduced (1));

                r.removeFromBottom (6);
                selector.setBounds (r);
            }

        private:
            void changeListenerCallback (juce::ChangeBroadcaster*) override
            {
                value = rc::layout::colourToString (selector.getCurrentColour());
            }

            juce::Value value;
            juce::ColourSelector selector { juce::ColourSelector::showColourspace | juce::ColourSelector::showSliders
                                            | juce::ColourSelector::showAlphaChannel };
            juce::OwnedArray<juce::TextButton> swatches;
            juce::TextButton autoButton;
        };

        void openPicker()
        {
            juce::CallOutBox::launchAsynchronously (std::make_unique<Picker> (value, undo, autoColour),
                                                    button.getScreenBounds(), nullptr);
        }

        juce::Value value;
        juce::UndoManager* undo;
        juce::Colour autoColour;
        juce::TextButton button;
    };

    //==========================================================================
    /** Un bouton dans l'inspecteur. */
    class ActionProperty : public juce::ButtonPropertyComponent
    {
    public:
        ActionProperty (const juce::String& name, const juce::String& text, std::function<void()> action)
            : ButtonPropertyComponent (name, false), buttonText (text), onClick (std::move (action)) { refresh(); }

        void buttonClicked() override             { if (onClick != nullptr) onClick(); }
        juce::String getButtonText() const override   { return buttonText; }

    private:
        juce::String buttonText;
        std::function<void()> onClick;
    };

    //==========================================================================
    /** L'aperçu : la surface du layout au format choisi, et le calque de sélection par-dessus. */
    class EditorCanvas : public juce::Component
    {
    public:
        struct Host
        {
            virtual ~Host() = default;
            virtual juce::ValueTree getSelected() = 0;
            virtual void select (juce::ValueTree) = 0;
            virtual bool isReadOnly() = 0;
            virtual bool isSnapping() = 0;
            virtual bool isGridShown() = 0;
            virtual juce::UndoManager& getUndo() = 0;
            virtual void showWidgetMenu (juce::ValueTree) = 0;
            virtual void focusEditor() = 0;
        };

        EditorCanvas (ShowEngine& engine, Host& h) : surface (engine, true), layer (*this), host (h)
        {
            addAndMakeVisible (surface);
            addAndMakeVisible (layer);
        }

        void setLayout (juce::ValueTree tree)   { surface.setLayout (tree); layer.repaint(); }
        juce::ValueTree getLayout() const       { return surface.getLayout(); }

        /** Largeur / hauteur de l'écran simulé. */
        void setAspect (double ratio)            { aspect = juce::jmax (0.2, ratio); resized(); }

        void tick()                              { surface.tick(); }
        void selectionChanged()                  { layer.repaint(); }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff0a0b0d));
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (16).toDouble();
            auto w = area.getWidth(), h = area.getHeight();

            if (w / h > aspect)  w = h * aspect;
            else                 h = w / aspect;

            auto screen = juce::Rectangle<double> (w, h).withCentre (area.getCentre()).toNearestInt();
            surface.setBounds (screen);
            layer.setBounds (screen);
        }

        /** Taille d'une case de la grille, en % de l'écran. */
        juce::Point<float> cell() const
        {
            auto tree = getLayout();
            return { 100.0f / (float) juce::jmax (1, (int) tree[rc::layout::gridColumns]),
                     100.0f / (float) juce::jmax (1, (int) tree[rc::layout::gridRows]) };
        }

    private:
        //======================================================================
        class Layer : public juce::Component
        {
        public:
            explicit Layer (EditorCanvas& c) : canvas (c)   {}

            void paint (juce::Graphics& g) override
            {
                auto layout = canvas.getLayout();
                auto& host = canvas.host;

                // Grille
                if (host.isGridShown())
                {
                    auto cell = canvas.cell();
                    g.setColour (juce::Colours::white.withAlpha (0.06f));

                    for (float x = cell.x; x < 99.99f; x += cell.x)
                        g.fillRect ((float) getWidth() * x / 100.0f, 0.0f, 1.0f, (float) getHeight());

                    for (float y = cell.y; y < 99.99f; y += cell.y)
                        g.fillRect (0.0f, (float) getHeight() * y / 100.0f, (float) getWidth(), 1.0f);
                }

                // Contour de chaque widget (pointillé : masqué)
                for (auto child : layout)
                {
                    auto r = canvas.surface.boundsOf (child);
                    auto shown = (bool) child[rc::layout::visible];
                    g.setColour (juce::Colours::white.withAlpha (shown ? 0.12f : 0.3f));

                    if (shown)
                    {
                        g.drawRect (r, 1.0f);
                    }
                    else
                    {
                        const float dashes[] = { 4.0f, 4.0f };
                        juce::Path outline, dashed;
                        outline.addRectangle (r);
                        juce::PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
                        g.fillPath (dashed);
                    }
                }

                // Sélection
                auto selected = host.getSelected();
                if (selected.isValid())
                {
                    auto r = canvas.surface.boundsOf (selected);
                    g.setColour (juce::Colour (0xff4fc3f7));
                    g.drawRect (r, 2.0f);

                    g.setColour (juce::Colour (0xff4fc3f7).withAlpha (0.9f));
                    g.setFont (juce::Font (juce::FontOptions (12.0f)));
                    auto label = rc::layout::typeLabel (selected[rc::layout::type].toString());
                    auto labelArea = juce::Rectangle<float> (r.getX(), r.getY() - 16.0f, juce::jmax (r.getWidth(), 160.0f), 16.0f);
                    if (labelArea.getY() < 0.0f)
                        labelArea.setY (r.getBottom());
                    g.drawText (label, labelArea, juce::Justification::centredLeft);

                    if (! host.isReadOnly())
                        for (int i = 0; i < 8; ++i)
                        {
                            g.setColour (juce::Colours::white);
                            g.fillRect (handleRect (r, i));
                            g.setColour (juce::Colour (0xff4fc3f7));
                            g.drawRect (handleRect (r, i), 1.0f);
                        }
                }
            }

            void mouseMove (const juce::MouseEvent& e) override
            {
                auto selected = canvas.host.getSelected();
                auto handle = selected.isValid() && ! canvas.host.isReadOnly()
                                ? handleAt (canvas.surface.boundsOf (selected), e.position) : -1;
                setMouseCursor (cursorFor (handle));
            }

            void mouseDown (const juce::MouseEvent& e) override
            {
                auto& host = canvas.host;
                host.getUndo().beginNewTransaction();

                host.focusEditor();

                auto selected = host.getSelected();
                dragHandle = -1;

                if (selected.isValid() && ! host.isReadOnly())
                    dragHandle = handleAt (canvas.surface.boundsOf (selected), e.position);

                if (dragHandle < 0)
                {
                    selected = widgetAt (e.position);
                    host.select (selected);
                    dragHandle = selected.isValid() ? 8 : -1;   // 8 : déplacement
                }

                if (selected.isValid())
                {
                    namespace L = rc::layout;
                    start = { (float) selected[L::x], (float) selected[L::y], (float) selected[L::w], (float) selected[L::h] };
                }

                if (e.mods.isPopupMenu())
                {
                    dragHandle = -1;
                    if (selected.isValid())
                        host.showWidgetMenu (selected);
                }
            }

            void mouseDrag (const juce::MouseEvent& e) override
            {
                auto& host = canvas.host;
                auto selected = host.getSelected();

                if (dragHandle < 0 || ! selected.isValid() || host.isReadOnly() || getWidth() <= 0 || getHeight() <= 0)
                    return;

                auto dx = (float) e.getDistanceFromDragStartX() * 100.0f / (float) getWidth();
                auto dy = (float) e.getDistanceFromDragStartY() * 100.0f / (float) getHeight();
                auto snapping = host.isSnapping() && ! e.mods.isAltDown();
                auto cell = canvas.cell();
                auto minW = snapping ? cell.x : 1.0f, minH = snapping ? cell.y : 1.0f;

                auto snapX = [&] (float v) { return snapping ? std::round (v / cell.x) * cell.x : v; };
                auto snapY = [&] (float v) { return snapping ? std::round (v / cell.y) * cell.y : v; };

                auto left = start.getX(), top = start.getY(), right = start.getRight(), bottom = start.getBottom();

                if (dragHandle == 8)
                {
                    auto nx = juce::jlimit (0.0f, 100.0f - start.getWidth(), snapX (left + dx));
                    auto ny = juce::jlimit (0.0f, 100.0f - start.getHeight(), snapY (top + dy));
                    left = nx; top = ny; right = nx + start.getWidth(); bottom = ny + start.getHeight();
                }
                else
                {
                    // Poignées : 0 haut-gauche, 1 haut, 2 haut-droite, 3 droite, 4 bas-droite, 5 bas, 6 bas-gauche, 7 gauche
                    auto movesLeft   = dragHandle == 0 || dragHandle == 6 || dragHandle == 7;
                    auto movesRight  = dragHandle == 2 || dragHandle == 3 || dragHandle == 4;
                    auto movesTop    = dragHandle == 0 || dragHandle == 1 || dragHandle == 2;
                    auto movesBottom = dragHandle == 4 || dragHandle == 5 || dragHandle == 6;

                    if (movesLeft)   left   = juce::jlimit (0.0f, right - minW, snapX (left + dx));
                    if (movesRight)  right  = juce::jlimit (left + minW, 100.0f, snapX (right + dx));
                    if (movesTop)    top    = juce::jlimit (0.0f, bottom - minH, snapY (top + dy));
                    if (movesBottom) bottom = juce::jlimit (top + minH, 100.0f, snapY (bottom + dy));
                }

                namespace L = rc::layout;
                auto* um = &host.getUndo();
                auto round = [] (float v) { return std::round (v * 100.0f) / 100.0f; };
                selected.setProperty (L::x, round (left), um);
                selected.setProperty (L::y, round (top), um);
                selected.setProperty (L::w, round (right - left), um);
                selected.setProperty (L::h, round (bottom - top), um);
                repaint();
            }

            void mouseUp (const juce::MouseEvent&) override   { dragHandle = -1; }

        private:
            static juce::Rectangle<float> handleRect (juce::Rectangle<float> r, int index)
            {
                const float s = 8.0f;
                juce::Point<float> points[] = { r.getTopLeft(), { r.getCentreX(), r.getY() }, r.getTopRight(),
                                                { r.getRight(), r.getCentreY() }, r.getBottomRight(),
                                                { r.getCentreX(), r.getBottom() }, r.getBottomLeft(),
                                                { r.getX(), r.getCentreY() } };
                return juce::Rectangle<float> (s, s).withCentre (points[index]);
            }

            static int handleAt (juce::Rectangle<float> r, juce::Point<float> p)
            {
                for (int i = 0; i < 8; ++i)
                    if (handleRect (r, i).expanded (3.0f).contains (p))
                        return i;

                return -1;
            }

            static juce::MouseCursor cursorFor (int handle)
            {
                switch (handle)
                {
                    case 0: case 4: return juce::MouseCursor::TopLeftCornerResizeCursor;
                    case 2: case 6: return juce::MouseCursor::TopRightCornerResizeCursor;
                    case 1: case 5: return juce::MouseCursor::UpDownResizeCursor;
                    case 3: case 7: return juce::MouseCursor::LeftRightResizeCursor;
                    default:        return juce::MouseCursor::NormalCursor;
                }
            }

            /** Le widget le plus en avant sous la souris. */
            juce::ValueTree widgetAt (juce::Point<float> p) const
            {
                auto layout = canvas.getLayout();

                for (int i = layout.getNumChildren(); --i >= 0;)
                    if (canvas.surface.boundsOf (layout.getChild (i)).contains (p))
                        return layout.getChild (i);

                return {};
            }

            EditorCanvas& canvas;
            int dragHandle = -1;
            juce::Rectangle<float> start;   // position du widget au début du geste, en %
        };

        Surface surface;
        Layer layer;
        Host& host;
        double aspect = 16.0 / 9.0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EditorCanvas)
    };

    //==========================================================================
    class LayoutEditor : public juce::Component,
                         private EditorCanvas::Host,
                         private juce::ListBoxModel,
                         private juce::ValueTree::Listener,
                         private juce::ChangeListener,
                         private juce::Timer
    {
    public:
        explicit LayoutEditor (ShowEngine& e) : engine (e), canvas (e, *this)
        {
            // --- Barre du haut : layouts -----------------------------------------
            layoutLabel.setText (ui::text ("Layout :"), juce::dontSendNotification);
            layoutBox.onChange = [this]
            {
                auto index = layoutBox.getSelectedId() - 1;
                auto& entries = library->getLayouts();
                if (juce::isPositiveAndBelow (index, (int) entries.size()))
                    edit (entries[(size_t) index].file);
            };

            newButton.setButtonText (ui::text ("Nouveau"));
            ui::icons::set (newButton, "file-plus");
            newButton.setTooltip (ui::text ("Nouveau layout, copie du layout « Par défaut »"));
            newButton.onClick = [this] { createLayout (library->getLayout ({}), ui::text ("Nouveau layout")); };

            duplicateLayoutButton.setButtonText (ui::text ("Dupliquer"));
            ui::icons::set (duplicateLayoutButton, "copy");
            duplicateLayoutButton.setTooltip (ui::text ("Copie du layout affiché, sous un autre nom"));
            duplicateLayoutButton.onClick = [this]
            {
                createLayout (layoutTree, layoutTree[rc::layout::name].toString() + ui::text (" (copie)"));
            };

            renameButton.setButtonText (ui::text ("Renommer"));
            ui::icons::set (renameButton, "pencil");
            renameButton.onClick = [this]
            {
                ui::askForText (dialog, ui::text ("Renommer le layout"), layoutTree[rc::layout::name].toString(),
                                [this] (const juce::String& name)
                {
                    undo.clearUndoHistory();
                    if (auto file = library->rename (editedFile, name); file != juce::File())
                        edit (file);
                });
            };

            deleteButton.setButtonText (ui::text ("Supprimer"));
            ui::icons::set (deleteButton, "trash");
            deleteButton.onClick = [this]
            {
                auto file = editedFile;
                juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, ui::text ("Supprimer le layout"),
                                                    ui::text ("Mettre le layout « ") + layoutTree[rc::layout::name].toString()
                                                      + ui::text (" » à la corbeille ?"),
                                                    ui::text ("Supprimer"), ui::text ("Annuler"), this,
                                                    juce::ModalCallbackFunction::create (
                                                        [safe = juce::Component::SafePointer<LayoutEditor> (this), file] (int result)
                {
                    if (result != 1 || safe == nullptr)
                        return;

                    safe->undo.clearUndoHistory();
                    safe->edit (safe->library->getActiveFile() == file ? juce::File() : safe->library->getActiveFile());
                    safe->library->remove (file);
                }));
            };

            importButton.setButtonText (ui::text ("Importer…"));
            ui::icons::set (importButton, "download");
            importButton.onClick = [this] { importLayout(); };

            exportButton.setButtonText (ui::text ("Exporter…"));
            ui::icons::set (exportButton, "upload");
            exportButton.onClick = [this] { exportLayout(); };

            useButton.onClick = [this] { library->setActive (editedFile); };

            // --- Aperçu : format, grille, aimant -------------------------------------
            formatLabel.setText (ui::text ("Aperçu :"), juce::dontSendNotification);
            fillFormats();
            formatBox.onChange = [this] { applyFormat(); };

            gridToggle.setButtonText (ui::text ("Grille"));
            gridToggle.setToggleState (true, juce::dontSendNotification);
            gridToggle.onClick = [this] { canvas.selectionChanged(); };

            snapToggle.setButtonText (ui::text ("Magnétisme"));
            snapToggle.setTooltip (ui::text ("Aimante les widgets à la grille (Alt pendant le geste : sans aimant)"));
            snapToggle.setToggleState (true, juce::dontSendNotification);

            readOnlyNote.setText (ui::text ("Le layout « Par défaut » ne se modifie pas : dupliquez-le pour le personnaliser."),
                                  juce::dontSendNotification);
            readOnlyNote.setColour (juce::Label::textColourId, juce::Colour (0xffffb74d));

            // --- Colonne de gauche : widgets -----------------------------------------
            addButton.setButtonText (ui::text ("Ajouter"));
            ui::icons::set (addButton, "plus");
            addButton.onClick = [this] { showAddMenu(); };

            widgetList.setModel (this);
            widgetList.setRowHeight (26);
            widgetList.setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff1b1e23));

            duplicateWidgetButton.setButtonText (ui::text ("Dupliquer"));
            ui::icons::set (duplicateWidgetButton, "copy");
            duplicateWidgetButton.onClick = [this] { duplicateWidget (selected); };

            removeWidgetButton.setButtonText (ui::text ("Supprimer"));
            ui::icons::set (removeWidgetButton, "trash");
            removeWidgetButton.onClick = [this] { removeWidget (selected); };

            frontButton.setButtonText (ui::text ("Vers l'avant"));
            ui::icons::set (frontButton, "bring-to-front");
            frontButton.onClick = [this] { moveWidget (selected, +1); };

            backButton.setButtonText (ui::text ("Vers l'arrière"));
            ui::icons::set (backButton, "send-to-back");
            backButton.onClick = [this] { moveWidget (selected, -1); };

            inspectorTitle.setFont (juce::Font (juce::FontOptions (15.0f).withStyle ("Bold")));
            inspectorHint.setFont (juce::Font (juce::FontOptions (12.0f)));
            inspectorHint.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.55f));
            inspectorHint.setJustificationType (juce::Justification::topLeft);

            for (auto* c : std::initializer_list<juce::Component*> {
                     &layoutLabel, &layoutBox, &newButton, &duplicateLayoutButton, &renameButton, &deleteButton,
                     &importButton, &exportButton, &useButton, &formatLabel, &formatBox, &gridToggle, &snapToggle,
                     &addButton, &widgetList, &duplicateWidgetButton, &removeWidgetButton, &frontButton, &backButton,
                     &canvas, &inspectorTitle, &inspectorHint, &inspector })
                addAndMakeVisible (c);

            addChildComponent (readOnlyNote);

            // Chaque clic commence une nouvelle étape d'annulation (réglages de l'inspecteur compris)
            addMouseListener (&transactionStarter, true);

            library->addChangeListener (this);
            edit (library->getActiveFile());

            setWantsKeyboardFocus (true);
            setSize (1320, 820);
            startTimerHz (30);
        }

        ~LayoutEditor() override
        {
            if (textWindow != nullptr)
                delete textWindow.getComponent();

            removeMouseListener (&transactionStarter);
            library->removeChangeListener (this);
            layoutTree.removeListener (this);
            library->flush();
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (findColour (juce::ResizableWindow::backgroundColourId));
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (10);

            auto row = r.removeFromTop (28);
            layoutLabel.setBounds (row.removeFromLeft (60));
            layoutBox.setBounds (row.removeFromLeft (240));
            row.removeFromLeft (8);

            for (auto* b : { &newButton, &duplicateLayoutButton, &renameButton, &deleteButton, &importButton, &exportButton })
            {
                b->setBounds (row.removeFromLeft (juce::jmax (80, b->getBestWidthForHeight (28))));
                row.removeFromLeft (4);
            }

            row.removeFromLeft (8);
            useButton.setBounds (row.removeFromLeft (180));

            snapToggle.setBounds (row.removeFromRight (120));
            gridToggle.setBounds (row.removeFromRight (80));
            formatBox.setBounds (row.removeFromRight (200));
            formatLabel.setBounds (row.removeFromRight (64));

            r.removeFromTop (6);
            readOnlyNote.setBounds (r.removeFromTop (readOnlyNote.isVisible() ? 22 : 0));

            auto left = r.removeFromLeft (240);
            addButton.setBounds (left.removeFromTop (28));
            left.removeFromTop (6);

            auto buttons = left.removeFromBottom (60);
            auto b1 = buttons.removeFromTop (28);
            duplicateWidgetButton.setBounds (b1.removeFromLeft (b1.getWidth() / 2).reduced (2, 0));
            removeWidgetButton.setBounds (b1.reduced (2, 0));
            buttons.removeFromTop (4);
            auto b2 = buttons.removeFromTop (28);
            frontButton.setBounds (b2.removeFromLeft (b2.getWidth() / 2).reduced (2, 0));
            backButton.setBounds (b2.reduced (2, 0));

            left.removeFromBottom (6);
            widgetList.setBounds (left);

            auto right = r.removeFromRight (300);
            inspectorTitle.setBounds (right.removeFromTop (26).withTrimmedLeft (8));
            inspectorHint.setBounds (right.removeFromTop (34).withTrimmedLeft (8));
            inspector.setBounds (right);

            canvas.setBounds (r.reduced (8, 0));
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            auto cmd = juce::ModifierKeys::commandModifier;

            if (key == juce::KeyPress ('z', cmd, 0))  { undo.undo(); return true; }
            if (key == juce::KeyPress ('y', cmd, 0)
                 || key == juce::KeyPress ('z', cmd | juce::ModifierKeys::shiftModifier, 0))  { undo.redo(); return true; }

            if (key == juce::KeyPress::escapeKey)     { select ({}); return true; }

            if (! selected.isValid() || isReadOnly())
                return false;

            if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
            {
                undo.beginNewTransaction();
                removeWidget (selected);
                return true;
            }

            if (key == juce::KeyPress ('d', cmd, 0))  { duplicateWidget (selected); return true; }

            // Flèches : une case de la grille (Maj : cinq)
            auto cell = canvas.cell();
            auto steps = key.getModifiers().isShiftDown() ? 5.0f : 1.0f;
            auto dx = 0.0f, dy = 0.0f;

            if (key.isKeyCode (juce::KeyPress::leftKey))   dx = -cell.x * steps;
            if (key.isKeyCode (juce::KeyPress::rightKey))  dx =  cell.x * steps;
            if (key.isKeyCode (juce::KeyPress::upKey))     dy = -cell.y * steps;
            if (key.isKeyCode (juce::KeyPress::downKey))   dy =  cell.y * steps;

            if (dx == 0.0f && dy == 0.0f)
                return false;

            namespace L = rc::layout;
            undo.beginNewTransaction();
            selected.setProperty (L::x, juce::jlimit (0.0f, 100.0f - (float) selected[L::w], (float) selected[L::x] + dx), &undo);
            selected.setProperty (L::y, juce::jlimit (0.0f, 100.0f - (float) selected[L::h], (float) selected[L::y] + dy), &undo);
            return true;
        }

    private:
        //======================================================================
        // Layout édité
        void edit (const juce::File& file)
        {
            auto tree = library->getLayout (file);
            if (! tree.isValid())
                tree = library->getLayout ({});

            if (tree != layoutTree)
            {
                layoutTree.removeListener (this);
                layoutTree = tree;
                layoutTree.addListener (this);
                undo.clearUndoHistory();
                selected = {};
            }

            editedFile = rc::LiveLayoutLibrary::isBuiltIn (file) || library->getLayout (file).isValid() ? file : juce::File();
            canvas.setLayout (layoutTree);
            updateLayoutControls();
            refreshWidgets();
        }

        bool isReadOnly() override   { return rc::LiveLayoutLibrary::isBuiltIn (editedFile); }

        void updateLayoutControls()
        {
            layoutBox.clear (juce::dontSendNotification);
            auto& entries = library->getLayouts();
            auto active = library->getActiveFile();

            for (size_t i = 0; i < entries.size(); ++i)
            {
                auto text = entries[i].name + (entries[i].file == active ? ui::text ("   (live)") : juce::String());
                layoutBox.addItem (text, (int) i + 1);

                if (entries[i].file == editedFile)
                    layoutBox.setSelectedId ((int) i + 1, juce::dontSendNotification);
            }

            auto readOnly = isReadOnly();
            renameButton.setEnabled (! readOnly);
            deleteButton.setEnabled (! readOnly);

            auto isActive = editedFile == active;
            useButton.setButtonText (isActive ? ui::text ("Utilisé en live") : ui::text ("Utiliser en live"));
            ui::icons::set (useButton, "monitor-play");
            useButton.setEnabled (! isActive);

            readOnlyNote.setVisible (readOnly);

            for (auto* c : std::initializer_list<juce::Component*> { &addButton, &duplicateWidgetButton, &removeWidgetButton,
                                                                     &frontButton, &backButton })
                c->setEnabled (! readOnly);

            resized();
        }

        void createLayout (const juce::ValueTree& content, const juce::String& suggestedName)
        {
            auto source = content.createCopy();

            ui::askForText (dialog, ui::text ("Nom du layout"), suggestedName, [this, source] (const juce::String& name)
            {
                if (auto file = library->create (name, source); file != juce::File())
                    edit (file);
                else
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, app::name(),
                                                            ui::text ("Impossible d'enregistrer le layout dans ")
                                                              + rc::LiveLayoutLibrary::getFolder().getFullPathName());
            });
        }

        void importLayout()
        {
            chooser = std::make_unique<juce::FileChooser> (ui::text ("Importer un layout"),
                                                           juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                                                           rc::LiveLayoutLibrary::filePattern());

            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc)
            {
                if (fc.getResult() == juce::File())
                    return;

                if (auto file = library->importFrom (fc.getResult()); file != juce::File())
                    edit (file);
                else
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, app::name(),
                                                            ui::text ("Ce fichier n'est pas un layout lisible."));
            });
        }

        void exportLayout()
        {
            auto name = juce::File::createLegalFileName (layoutTree[rc::layout::name].toString());
            chooser = std::make_unique<juce::FileChooser> (ui::text ("Exporter le layout"),
                                                           juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                             .getChildFile (name + rc::LiveLayoutLibrary::fileExtension),
                                                           rc::LiveLayoutLibrary::filePattern());

            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                                  [this, file = editedFile] (const juce::FileChooser& fc)
            {
                if (fc.getResult() != juce::File() && ! library->exportTo (file, fc.getResult()))
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, app::name(),
                                                            ui::text ("Impossible d'enregistrer ") + fc.getResult().getFileName());
            });
        }

        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            // Liste relue, layout actif changé : le layout édité reste le même s'il existe encore
            auto stillThere = rc::LiveLayoutLibrary::isBuiltIn (editedFile) || editedFile.existsAsFile();
            edit (stillThere ? editedFile : library->getActiveFile());
        }

        //======================================================================
        // Format de l'aperçu
        void fillFormats()
        {
            formatBox.addItem ("16:9", 1);
            formatBox.addItem ("16:10", 2);
            formatBox.addItem ("4:3", 3);
            formatBox.addItem ("21:9", 4);
            ratios = { 16.0 / 9.0, 16.0 / 10.0, 4.0 / 3.0, 21.0 / 9.0 };

            auto& displays = juce::Desktop::getInstance().getDisplays().displays;

            for (int i = 0; i < displays.size(); ++i)
            {
                auto& d = displays.getReference (i);
                auto area = d.totalArea;
                auto pw = juce::roundToInt (area.getWidth() * d.scale), ph = juce::roundToInt (area.getHeight() * d.scale);
                formatBox.addItem (ui::text ("Écran ") + juce::String (i + 1) + " (" + juce::String (pw) + juce::String::fromUTF8 (" × ")
                                     + juce::String (ph) + ")", 10 + i);
                ratios.add ((double) area.getWidth() / juce::jmax (1, area.getHeight()));
            }

            auto saved = app::settings() != nullptr ? app::settings()->getIntValue (previewSettingKey, 1) : 1;
            formatBox.setSelectedId (formatBox.indexOfItemId (saved) >= 0 ? saved : 1, juce::dontSendNotification);
            applyFormat();
        }

        void applyFormat()
        {
            auto id = formatBox.getSelectedId();
            auto index = id >= 10 ? 4 + (id - 10) : id - 1;

            if (juce::isPositiveAndBelow (index, ratios.size()))
                canvas.setAspect (ratios[index]);

            if (auto* s = app::settings())
                s->setValue (previewSettingKey, id);
        }

        //======================================================================
        // Widgets
        void showAddMenu()
        {
            juce::PopupMenu menu;
            auto types = rc::layout::allTypes();

            for (int i = 0; i < types.size(); ++i)
                menu.addItem (i + 1, rc::layout::typeLabel (types[i]));

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addButton),
                                [this, types] (int result)
            {
                if (result <= 0 || isReadOnly())
                    return;

                auto type = types[result - 1];
                namespace T = rc::layout::types;
                auto w = type == T::timeline ? 60.0f : type == T::exitButton ? 10.0f : type == T::clock ? 20.0f
                       : type == T::countdown ? 26.0f : type == T::meters ? 20.0f : type == T::parameter ? 10.0f : type == T::text ? 40.0f : 30.0f;
                auto h = type == T::timeline ? 30.0f : type == T::exitButton ? 3.0f : type == T::pulses ? 6.0f
                       : type == T::countdown ? 18.0f : type == T::setlist ? 50.0f : type == T::meters ? 30.0f : type == T::parameter ? 18.0f : type == T::text ? 20.0f : 8.0f;

                auto cell = canvas.cell();
                auto x = std::round ((50.0f - w / 2.0f) / cell.x) * cell.x;
                auto y = std::round ((50.0f - h / 2.0f) / cell.y) * cell.y;

                auto widget = rc::layout::createWidget (type, x, y, w, h);
                undo.beginNewTransaction();
                layoutTree.appendChild (widget, &undo);
                select (widget);
            });
        }

        void duplicateWidget (juce::ValueTree widget)
        {
            if (! widget.isValid() || isReadOnly())
                return;

            namespace L = rc::layout;
            auto cell = canvas.cell();
            auto copy = widget.createCopy();
            copy.setProperty (L::x, juce::jlimit (0.0f, 100.0f - (float) copy[L::w], (float) copy[L::x] + cell.x), nullptr);
            copy.setProperty (L::y, juce::jlimit (0.0f, 100.0f - (float) copy[L::h], (float) copy[L::y] + cell.y), nullptr);

            undo.beginNewTransaction();
            layoutTree.appendChild (copy, &undo);
            select (copy);
        }

        void removeWidget (juce::ValueTree widget)
        {
            if (! widget.isValid() || isReadOnly())
                return;

            select ({});
            layoutTree.removeChild (widget, &undo);
        }

        /** +1 : vers l'avant, -1 : vers l'arrière (ordre d'empilement). */
        void moveWidget (juce::ValueTree widget, int direction)
        {
            if (! widget.isValid() || isReadOnly())
                return;

            auto index = layoutTree.indexOf (widget);
            auto target = juce::jlimit (0, layoutTree.getNumChildren() - 1, index + direction);

            if (target != index)
            {
                undo.beginNewTransaction();
                layoutTree.moveChild (index, target, &undo);
                select (widget);
            }
        }

        void showWidgetMenu (juce::ValueTree widget) override
        {
            if (isReadOnly())
                return;

            juce::PopupMenu menu;
            auto shown = (bool) widget[rc::layout::visible];
            menu.addItem (1, ui::text ("Visible"), true, shown);
            menu.addSeparator();
            menu.addItem (2, ui::text ("Dupliquer"));
            menu.addItem (3, ui::text ("Vers l'avant"));
            menu.addItem (4, ui::text ("Vers l'arrière"));
            menu.addSeparator();
            menu.addItem (5, ui::text ("Supprimer"));

            menu.showMenuAsync (juce::PopupMenu::Options(), [this, widget, shown] (int result) mutable
            {
                switch (result)
                {
                    case 1: undo.beginNewTransaction(); widget.setProperty (rc::layout::visible, ! shown, &undo); break;
                    case 2: duplicateWidget (widget); break;
                    case 3: moveWidget (widget, +1); break;
                    case 4: moveWidget (widget, -1); break;
                    case 5: undo.beginNewTransaction(); removeWidget (widget); break;
                    default: break;
                }
            });
        }

        //======================================================================
        // Sélection, liste et inspecteur
        juce::ValueTree getSelected() override        { return selected; }
        bool isSnapping() override                    { return snapToggle.getToggleState(); }
        bool isGridShown() override                   { return gridToggle.getToggleState(); }
        juce::UndoManager& getUndo() override         { return undo; }
        void focusEditor() override                   { grabKeyboardFocus(); }

        void select (juce::ValueTree widget) override
        {
            if (widget == selected)
                return;

            selected = widget;
            canvas.selectionChanged();
            syncListSelection();
            rebuildInspector();
        }

        /** Liste : le widget le plus en avant en haut. */
        juce::ValueTree widgetForRow (int row) const
        {
            return layoutTree.getChild (layoutTree.getNumChildren() - 1 - row);
        }

        void syncListSelection()
        {
            auto index = layoutTree.indexOf (selected);
            if (index < 0)
                widgetList.deselectAllRows();
            else
                widgetList.selectRow (layoutTree.getNumChildren() - 1 - index, false, true);
        }

        void refreshWidgets()
        {
            if (selected.isValid() && ! selected.getParent().isValid())
                selected = {};

            widgetList.updateContent();
            widgetList.repaint();
            syncListSelection();
            canvas.selectionChanged();
            rebuildInspector();
        }

        int getNumRows() override   { return layoutTree.getNumChildren(); }

        void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool isSelected) override
        {
            auto widget = widgetForRow (row);
            if (! widget.isValid())
                return;

            if (isSelected)
                g.fillAll (juce::Colour (0xff4fc3f7).withAlpha (0.25f));

            auto shown = (bool) widget[rc::layout::visible];
            auto box = juce::Rectangle<float> (6.0f, (float) height / 2.0f - 7.0f, 14.0f, 14.0f);
            g.setColour (juce::Colours::white.withAlpha (0.7f));
            g.drawRoundedRectangle (box, 3.0f, 1.2f);

            if (shown)
            {
                g.setColour (juce::Colour (0xff4fc3f7));
                g.fillRoundedRectangle (box.reduced (3.0f), 1.5f);
            }

            g.setColour (juce::Colours::white.withAlpha (shown ? 0.9f : 0.45f));
            g.setFont (juce::Font (juce::FontOptions (14.0f)));
            g.drawText (rc::layout::typeLabel (widget[rc::layout::type].toString()),
                        juce::Rectangle<int> (28, 0, width - 32, height), juce::Justification::centredLeft, true);
        }

        void listBoxItemClicked (int row, const juce::MouseEvent& e) override
        {
            auto widget = widgetForRow (row);
            if (! widget.isValid())
                return;

            if (e.x < 26 && ! isReadOnly())
            {
                undo.beginNewTransaction();
                widget.setProperty (rc::layout::visible, ! (bool) widget[rc::layout::visible], &undo);
            }

            if (e.mods.isPopupMenu())
                showWidgetMenu (widget);

            select (widget);
        }

        void selectedRowsChanged (int lastRowSelected) override
        {
            if (lastRowSelected >= 0)
                select (widgetForRow (lastRowSelected));
        }

        /** Fenêtre d'édition du texte d'un widget Texte (une seule à la fois). */
        void openTextEditor (juce::ValueTree widget)
        {
            if (! widget.isValid() || isReadOnly())
                return;

            if (textWindow != nullptr)
                delete textWindow.getComponent();

            juce::DialogWindow::LaunchOptions options;
            options.content.setOwned (new TextEditDialog (engine, widget, &undo));
            options.dialogTitle = ui::text ("Texte du widget");
            options.dialogBackgroundColour = findColour (juce::ResizableWindow::backgroundColourId);
            options.escapeKeyTriggersCloseButton = false;
            options.useNativeTitleBar = true;
            options.resizable = true;
            options.useBottomRightCornerResizer = false;
            options.componentToCentreAround = this;

            textWindow = options.launchAsync();

            if (textWindow != nullptr)
                textWindow->setResizeLimits (800, 500, 10000, 10000);
        }

        void rebuildInspector()
        {
            namespace L = rc::layout;
            inspector.clear();

            auto* um = &undo;
            juce::Array<juce::PropertyComponent*> props;

            if (selected.isValid())
            {
                auto type = selected[L::type].toString();
                inspectorTitle.setText (L::typeLabel (type), juce::dontSendNotification);

                props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::visible, um), ui::text ("Visible"), ui::text ("Affiché")));
                props.add (new juce::SliderPropertyComponent (selected.getPropertyAsValue (L::x, um), "X (%)", 0.0, 100.0, 0.01));
                props.add (new juce::SliderPropertyComponent (selected.getPropertyAsValue (L::y, um), "Y (%)", 0.0, 100.0, 0.01));
                props.add (new juce::SliderPropertyComponent (selected.getPropertyAsValue (L::w, um), ui::text ("Largeur (%)"), 1.0, 100.0, 0.01));
                props.add (new juce::SliderPropertyComponent (selected.getPropertyAsValue (L::h, um), ui::text ("Hauteur (%)"), 1.0, 100.0, 0.01));
                inspector.addSection (ui::text ("Position"), props);

                props.clear();
                props.add (new ColourProperty (selected, L::colour, um, ui::text ("Couleur"), juce::Colours::white));

                if (L::isTextType (type))
                {
                    props.add (new juce::SliderPropertyComponent (selected.getPropertyAsValue (L::textSize, um),
                                                                  ui::text ("Taille du texte (% de la hauteur)"), 5.0, 100.0, 1.0));
                    props.add (new juce::ChoicePropertyComponent (selected.getPropertyAsValue (L::justify, um), ui::text ("Alignement"),
                                                                  { ui::text ("Gauche"), ui::text ("Centre"), ui::text ("Droite") },
                                                                  { "left", "centre", "right" }));
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::bold, um), ui::text ("Gras"), ui::text ("Gras")));
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::italic, um), ui::text ("Italique"), ui::text ("Italique")));
                }

                inspector.addSection (ui::text ("Apparence"), props);

                // Cadre : fond, bordure, angles, marge (points pour un écran de 1080 pixels de haut)
                props.clear();
                props.add (new ColourProperty (selected, L::background, um, ui::text ("Fond"), juce::Colours::transparentBlack));
                props.add (new ColourProperty (selected, L::border, um, ui::text ("Bordure"), juce::Colours::transparentBlack));
                props.add (new juce::SliderPropertyComponent (selected.getPropertyAsValue (L::borderWidth, um),
                                                              ui::text ("Épaisseur de la bordure"), 0.0, 20.0, 0.5));
                props.add (new juce::SliderPropertyComponent (selected.getPropertyAsValue (L::radius, um),
                                                              ui::text ("Arrondi des angles"), 0.0, 100.0, 1.0));
                props.add (new juce::SliderPropertyComponent (selected.getPropertyAsValue (L::padding, um),
                                                              ui::text ("Marge intérieure"), 0.0, 100.0, 1.0));
                inspector.addSection (ui::text ("Cadre"), props);

                // Réglages propres au type
                props.clear();
                namespace T = rc::layout::types;

                if (type == T::clock)
                {
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::seconds, um), ui::text ("Secondes"), ui::text ("Afficher")));
                }
                else if (type == T::countdown)
                {
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::showButtons, um), ui::text ("Boutons"),
                                                                   ui::text ("Démarrer / Pause, Réinitialiser")));
                    props.add (new juce::SliderPropertyComponent (selected.getPropertyAsValue (L::warnMinutes, um),
                                                                  ui::text ("Orange sous (min)"), 0.0, 60.0, 1.0));
                    props.add (new juce::SliderPropertyComponent (selected.getPropertyAsValue (L::alertMinutes, um),
                                                                  ui::text ("Rouge sous (min)"), 0.0, 60.0, 1.0));
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::overtime, um), ui::text ("Après zéro"),
                                                                   ui::text ("Compter le dépassement (+mm:ss)")));
                }
                else if (type == T::setlist)
                {
                    props.add (new juce::SliderPropertyComponent (selected.getPropertyAsValue (L::rows, um), ui::text ("Lignes visibles"), 1.0, 40.0, 1.0));
                    props.add (new juce::SliderPropertyComponent (selected.getPropertyAsValue (L::textSize, um),
                                                                  ui::text ("Taille du texte (% de la ligne)"), 10.0, 100.0, 1.0));
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::numbers, um), ui::text ("Numéros"), ui::text ("Afficher")));
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::durations, um), ui::text ("Durées"), ui::text ("Afficher")));
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::bold, um), ui::text ("Gras"), ui::text ("Gras")));
                    props.add (new ColourProperty (selected, L::accent, um, ui::text ("Chanson en cours"), juce::Colour (0xff4fc3f7)));
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::highlight, um), ui::text ("Fond coloré"),
                                                                   ui::text ("Chanson en cours")));
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::arrow, um), ui::text ("Flèche"),
                                                                   ui::text ("À gauche de la chanson en cours")));
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::progress, um), ui::text ("Progression"),
                                                                   ui::text ("Barre en fond de la chanson en cours")));
                    props.add (new ColourProperty (selected, L::progressColour, um, ui::text ("Couleur de la progression"),
                                                   juce::Colour (0xff4fc3f7).withAlpha (0.35f)));
                    props.add (new ColourProperty (selected, L::playedColour, um, ui::text ("Chansons jouées"),
                                                   juce::Colours::white.withAlpha (0.35f)));
                }
                else if (type == T::meters)
                {
                    props.add (new juce::ChoicePropertyComponent (selected.getPropertyAsValue (L::source, um), ui::text ("Canaux"),
                                                                  { ui::text ("Entrées"), ui::text ("Sorties"), ui::text ("Entrées et sorties") },
                                                                  { "inputs", "outputs", "both" }));
                    props.add (new juce::TextPropertyComponent (selected.getPropertyAsValue (L::channels, um),
                                                                ui::text ("Numéros (ex. 1-2, 5 ; vide : tous)"), 200, false));
                    props.add (new juce::ChoicePropertyComponent (selected.getPropertyAsValue (L::orientation, um), ui::text ("Orientation"),
                                                                  { ui::text ("Verticale"), ui::text ("Horizontale") },
                                                                  { "vertical", "horizontal" }));
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::labels, um), ui::text ("Noms des canaux"), ui::text ("Afficher")));
                }
                else if (type == T::parameter)
                {
                    // Nodes du show ouvert (désignés par leur nom), le choix actuel gardé s'il est absent
                    juce::StringArray nodeNames;
                    juce::Array<juce::var> nodeValues;
                    auto& show = engine.getShow();

                    for (int i = 0; i < show.getNumRackNodes(); ++i)
                    {
                        auto n = show.getRackNode (i);
                        if ((n.isRemovable() || ! engine.getParameters (n.getId()).isEmpty()) && ! nodeNames.contains (n.getName()))
                        {
                            nodeNames.add (n.getName());
                            nodeValues.add (n.getName());
                        }
                    }

                    auto currentNode = selected[L::node].toString();
                    if (currentNode.isNotEmpty() && ! nodeNames.contains (currentNode))
                    {
                        nodeNames.add (currentNode + ui::text ("  (absent du show)"));
                        nodeValues.add (currentNode);
                    }

                    props.add (new juce::ChoicePropertyComponent (selected.getPropertyAsValue (L::node, um), ui::text ("Node"),
                                                                  nodeNames, nodeValues));

                    // Paramètres de ce node : bypass, paramètres du plugin ou du module, arrêt forcé
                    juce::StringArray paramNames;
                    juce::Array<juce::var> paramValues;
                    auto node = ParameterWidget::findNode (engine, currentNode);

                    if (node.isValid())
                    {
                        for (auto* p : engine.getParameters (node.getId()))
                        {
                            auto id = ShowEngine::getParameterId (*p);
                            if (id.isNotEmpty() && ! paramValues.contains (id))
                            {
                                paramNames.add (engine.getParameterDisplayName (node.getId(), *p));
                                paramValues.add (id);
                            }
                        }

                        if (node.isRemovable())
                        {
                            paramNames.add (ui::text ("Arrêt forcé"));
                            paramValues.add (T::forcedStopParam);
                        }
                    }

                    auto currentParam = selected[L::param].toString();
                    if (currentParam.isNotEmpty() && ! paramValues.contains (currentParam))
                    {
                        paramNames.add (currentParam + ui::text ("  (introuvable)"));
                        paramValues.add (currentParam);
                    }

                    props.add (new juce::ChoicePropertyComponent (selected.getPropertyAsValue (L::param, um), ui::text ("Paramètre"),
                                                                  paramNames, paramValues));

                    props.add (new juce::ChoicePropertyComponent (selected.getPropertyAsValue (L::style, um), ui::text ("Représentation"),
                                                                  { ui::text ("Potard"), ui::text ("Fader"), ui::text ("LED"), ui::text ("Valeur") },
                                                                  { "knob", "fader", "led", "value" }));
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::showLabel, um), ui::text ("Nom"), ui::text ("Afficher")));
                    props.add (new juce::TextPropertyComponent (selected.getPropertyAsValue (L::label, um),
                                                                ui::text ("Nom affiché (vide : automatique)"), 200, false));
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::showValue, um), ui::text ("Valeur"), ui::text ("Afficher")));
                    props.add (new ColourProperty (selected, L::accent, um, ui::text ("Couleur de l'indicateur"), juce::Colour (0xff4fc3f7)));
                }
                else if (type == T::text)
                {
                    props.add (new ActionProperty (ui::text ("Texte"), ui::text ("Modifier le texte…"), [this] { openTextEditor (selected); }));
                    props.add (new juce::SliderPropertyComponent (selected.getPropertyAsValue (L::fontSize, um),
                                                                  ui::text ("Taille (points, écran 1080p)"), 6.0, 400.0, 1.0));
                    props.add (new juce::TextPropertyComponent (selected.getPropertyAsValue (L::font, um),
                                                                ui::text ("Police (vide : par défaut)"), 200, false));
                    props.add (new juce::ChoicePropertyComponent (selected.getPropertyAsValue (L::justify, um), ui::text ("Alignement"),
                                                                  { ui::text ("Gauche"), ui::text ("Centre"), ui::text ("Droite") },
                                                                  { "left", "centre", "right" }));
                    props.add (new juce::ChoicePropertyComponent (selected.getPropertyAsValue (L::valign, um), ui::text ("Vertical"),
                                                                  { ui::text ("Haut"), ui::text ("Milieu"), ui::text ("Bas") },
                                                                  { "top", "centre", "bottom" }));
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::bold, um), ui::text ("Gras"), ui::text ("Gras")));
                    props.add (new juce::BooleanPropertyComponent (selected.getPropertyAsValue (L::italic, um), ui::text ("Italique"), ui::text ("Italique")));
                }

                if (! props.isEmpty())
                    inspector.addSection (ui::text ("Options"), props);

                // Couleurs des éléments (« Automatique » : couleur d'origine)
                props.clear();
                auto colourRow = [&] (const juce::Identifier& id, const juce::String& name, juce::Colour automatic)
                {
                    props.add (new ColourProperty (selected, id, um, name, automatic));
                };

                if (type == T::transportState)
                {
                    colourRow (L::playColour, ui::text ("Lecture"), juce::Colour (0xff66bb6a));
                    colourRow (L::stopColour, ui::text ("Arrêt"), juce::Colour (0xffef5350));
                }
                else if (type == T::pulses)
                {
                    colourRow (L::accent, ui::text ("Première pulsation"), juce::Colour (0xffffb74d));
                }
                else if (type == T::timeline)
                {
                    colourRow (L::playheadColour, ui::text ("Tête de lecture"), juce::Colour (0xffff5252));
                    colourRow (L::trackColour, ui::text ("Fond de la timeline"), juce::Colours::white.withAlpha (0.05f));
                }
                else if (type == T::nextPart)
                {
                    colourRow (L::warnColour, ui::text ("Sortie de boucle en attente"), juce::Colour (0xffffb74d));
                }
                else if (type == T::countdown)
                {
                    colourRow (L::warnColour, ui::text ("Sous le premier seuil"), juce::Colour (0xffffb74d));
                    colourRow (L::alertColour, ui::text ("Sous le second seuil"), juce::Colour (0xffef5350));
                }
                else if (type == T::meters)
                {
                    colourRow (L::lowColour, ui::text ("Niveau normal"), juce::Colour (0xff43a047));
                    colourRow (L::midColour, ui::text ("Niveau élevé (-12 dB)"), juce::Colour (0xfffdd835));
                    colourRow (L::highColour, ui::text ("Saturation (0 dB)"), juce::Colour (0xffe53935));
                    colourRow (L::trackColour, ui::text ("Fond des vumètres"), juce::Colours::black.withAlpha (0.5f));
                }
                else if (type == T::parameter)
                {
                    colourRow (L::trackColour, ui::text ("Rail (potard, fader)"), juce::Colours::white.withAlpha (0.12f));
                }

                if (! props.isEmpty())
                    inspector.addSection (ui::text ("Couleurs"), props);
            }
            else
            {
                inspectorTitle.setText (ui::text ("Layout"), juce::dontSendNotification);
                props.add (new ColourProperty (layoutTree, L::background, um, ui::text ("Fond de l'écran"), L::defaultBackground));
                props.add (new juce::SliderPropertyComponent (layoutTree.getPropertyAsValue (L::gridColumns, um),
                                                              ui::text ("Colonnes de la grille"), 4.0, 192.0, 1.0));
                props.add (new juce::SliderPropertyComponent (layoutTree.getPropertyAsValue (L::gridRows, um),
                                                              ui::text ("Lignes de la grille"), 4.0, 108.0, 1.0));
                inspector.addSection (ui::text ("Layout"), props);
            }

            inspector.setEnabled (! isReadOnly());

            inspectorHint.setText (selected.isValid()
                                     ? ui::text ("Clic dans le vide de l'aperçu ou Échap : réglages du layout (fond de l'écran, grille).")
                                     : ui::text ("Aucun widget sélectionné : réglages du layout entier."),
                                   juce::dontSendNotification);
        }

        //======================================================================
        void valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& id) override
        {
            if (id == rc::layout::visible || id == rc::layout::type)
                widgetList.repaint();

            // Autre node choisi : la liste de ses paramètres change (après le rappel en cours)
            if (tree == selected && id == rc::layout::node)
                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<LayoutEditor> (this)]
                {
                    if (safe != nullptr)
                        safe->rebuildInspector();
                });

            canvas.selectionChanged();   // contours, poignées, grille
        }

        void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override          { refreshWidgets(); }
        void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override   { refreshWidgets(); }
        void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override           { refreshWidgets(); }

        void timerCallback() override   { canvas.tick(); }

        struct TransactionStarter : public juce::MouseListener
        {
            explicit TransactionStarter (juce::UndoManager& u) : um (u) {}
            void mouseDown (const juce::MouseEvent&) override   { um.beginNewTransaction(); }
            juce::UndoManager& um;
        };

        static constexpr const char* previewSettingKey = "liveLayoutPreview";

        ShowEngine& engine;
        juce::SharedResourcePointer<rc::LiveLayoutLibrary> library;
        juce::UndoManager undo;
        TransactionStarter transactionStarter { undo };
        juce::File editedFile;
        juce::ValueTree layoutTree, selected;
        juce::Array<double> ratios;

        juce::Label layoutLabel, formatLabel, readOnlyNote, inspectorTitle, inspectorHint;
        juce::ComboBox layoutBox, formatBox;
        juce::TextButton newButton, duplicateLayoutButton, renameButton, deleteButton, importButton, exportButton, useButton;
        juce::ToggleButton gridToggle, snapToggle;
        juce::TextButton addButton, duplicateWidgetButton, removeWidgetButton, frontButton, backButton;
        juce::ListBox widgetList;
        EditorCanvas canvas;
        juce::PropertyPanel inspector;
        std::unique_ptr<juce::AlertWindow> dialog;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::Component::SafePointer<juce::DialogWindow> textWindow;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LayoutEditor)
    };
}
