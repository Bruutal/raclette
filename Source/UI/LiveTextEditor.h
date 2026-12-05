#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "LiveWidgets.h"
#include "Strings.h"
#include "Theme.h"

/**
    Fenêtre d'édition d'un widget Texte (layouts de la vue Live).

      - en haut : gras, italique, souligné, couleur, taille, police (autour de la sélection) ;
      - à gauche : le texte, avec ses balises et ses variables ;
      - en bas : l'aperçu, avec les vraies données ;
      - à droite : toutes les variables (double-clic : insérer), nodes et paramètres du show
        ouvert compris.

    Chaque frappe est appliquée au widget (vue Live et aperçu de l'éditeur suivent) ; la session
    d'édition forme une seule étape d'annulation dans l'éditeur de layouts.
*/
namespace live
{
    class TextEditDialog : public juce::Component,
                           private juce::ValueTree::Listener,
                           private juce::Timer
    {
    public:
        TextEditDialog (ShowEngine& e, juce::ValueTree w, juce::UndoManager* um)
            : engine (e), widget (std::move (w)), undo (um), preview (*this), context (e)
        {
            if (undo != nullptr)
                undo->beginNewTransaction();

            // --- Barre de mise en forme ------------------------------------------
            boldButton.setButtonText (ui::text ("Gras"));
            boldButton.onClick = [this] { wrap ("<b>", "</b>"); };
            italicButton.setButtonText (ui::text ("Italique"));
            italicButton.onClick = [this] { wrap ("<i>", "</i>"); };
            underlineButton.setButtonText (ui::text ("Souligné"));
            underlineButton.onClick = [this] { wrap ("<u>", "</u>"); };
            colourButton.setButtonText (ui::text ("Couleur…"));
            colourButton.onClick = [this] { chooseColour(); };
            sizeButton.setButtonText (ui::text ("Taille…"));
            sizeButton.onClick = [this] { chooseSize(); };
            fontButton.setButtonText (ui::text ("Police…"));
            fontButton.onClick = [this] { chooseFont(); };

            help.setText (ui::text ("Balises : <b>gras</b>, <i>italique</i>, <u>souligné</u>, <color=#ff8800>couleur</color>, "
                                    "<size=64>taille</size> (points pour un écran de 1080 pixels de haut), "
                                    "<font=Arial>police</font>. Variables : {{song.title}}… (liste à droite, double-clic pour insérer)."),
                          juce::dontSendNotification);
            help.setFont (juce::Font (juce::FontOptions (12.5f)));
            help.setColour (juce::Label::textColourId, findColour (juce::Label::textColourId).withAlpha (0.65f));
            help.setJustificationType (juce::Justification::topLeft);

            // --- Texte -------------------------------------------------------------
            editor.setMultiLine (true, true);
            editor.setReturnKeyStartsNewLine (true);
            editor.setTabKeyUsedAsCharacter (false);
            editor.setScrollbarsShown (true);
            editor.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 15.0f, juce::Font::plain)));
            editor.setText (widget[rc::layout::text].toString(), false);
            editor.onTextChange = [this]
            {
                updating = true;
                widget.setProperty (rc::layout::text, editor.getText(), undo);
                updating = false;
                preview.repaint();
            };

            // --- Variables ---------------------------------------------------------
            variablesTitle.setText (ui::text ("Variables"), juce::dontSendNotification);
            variablesTitle.setFont (juce::Font (juce::FontOptions (15.0f).withStyle ("Bold")));

            root = std::make_unique<Item> (*this, Item::Kind::root, juce::String(), juce::String(), juce::String());
            variablesTree.setRootItem (root.get());
            variablesTree.setRootItemVisible (false);
            variablesTree.setDefaultOpenness (true);
            variablesTree.setColour (juce::TreeView::backgroundColourId, ui::theme::palette().field);

            insertButton.setButtonText (ui::text ("Insérer"));
            insertButton.onClick = [this]
            {
                if (auto* item = dynamic_cast<Item*> (variablesTree.getSelectedItem (0)))
                    if (item->insertText.isNotEmpty())
                        insert (item->insertText);
            };

            previewTitle.setText (ui::text ("Aperçu"), juce::dontSendNotification);
            previewTitle.setFont (juce::Font (juce::FontOptions (15.0f).withStyle ("Bold")));

            for (auto* c : std::initializer_list<juce::Component*> { &boldButton, &italicButton, &underlineButton, &colourButton,
                                                                     &sizeButton, &fontButton, &help, &editor, &variablesTitle,
                                                                     &variablesTree, &insertButton, &previewTitle, &preview })
                addAndMakeVisible (c);

            widget.addListener (this);
            startTimerHz (15);
            setSize (1100, 720);
        }

        ~TextEditDialog() override
        {
            widget.removeListener (this);
            variablesTree.setRootItem (nullptr);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (findColour (juce::ResizableWindow::backgroundColourId));
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (10);

            auto bar = r.removeFromTop (28);
            for (auto* b : { &boldButton, &italicButton, &underlineButton, &colourButton, &sizeButton, &fontButton })
            {
                b->setBounds (bar.removeFromLeft (juce::jmax (84, b->getBestWidthForHeight (28))));
                bar.removeFromLeft (4);
            }

            r.removeFromTop (4);
            help.setBounds (r.removeFromTop (36));
            r.removeFromTop (4);

            auto right = r.removeFromRight (320);
            variablesTitle.setBounds (right.removeFromTop (24));
            insertButton.setBounds (right.removeFromBottom (28));
            right.removeFromBottom (4);
            variablesTree.setBounds (right);

            r.removeFromRight (10);
            auto bottom = r.removeFromBottom (r.getHeight() * 2 / 5);
            previewTitle.setBounds (bottom.removeFromTop (24));
            preview.setBounds (bottom);

            r.removeFromBottom (8);
            editor.setBounds (r);
        }

        /** Insère `text` à la place de la sélection. */
        void insert (const juce::String& text)
        {
            editor.insertTextAtCaret (text);
            editor.grabKeyboardFocus();
        }

    private:
        //======================================================================
        /** Entrée de la liste des variables : catégorie, node, ou variable à insérer. */
        class Item : public juce::TreeViewItem
        {
        public:
            enum class Kind { root, category, nodes, node, variable };

            Item (TextEditDialog& d, Kind k, juce::String t, juce::String desc, juce::String ins)
                : dialog (d), kind (k), title (std::move (t)), description (std::move (desc)), insertText (std::move (ins))
            {
                if (kind == Kind::root)
                {
                    for (auto& category : variables::catalog())
                    {
                        auto* c = new Item (dialog, Kind::category, ui::text (category.title), {}, {});
                        for (auto& v : category.variables)
                            c->addSubItem (new Item (dialog, Kind::variable, "{{" + juce::String (v.name) + "}}",
                                                     ui::text (v.description), "{{" + juce::String (v.name) + "}}"));
                        addSubItem (c);
                    }

                    auto* nodes = new Item (dialog, Kind::nodes, ui::text ("Paramètres des nodes"),
                                            ui::text ("{{node:Nom du node.Nom du paramètre}}"), {});
                    addSubItem (nodes);
                    nodes->setOpen (false);
                }
            }

            bool mightContainSubItems() override   { return kind != Kind::variable; }
            bool canBeSelected() const override    { return kind == Kind::variable; }
            int getItemHeight() const override     { return 24; }
            juce::String getUniqueName() const override   { return title; }

            void paintItem (juce::Graphics& g, int width, int height) override
            {
                if (isSelected())
                    g.fillAll (ui::theme::palette().accent.withAlpha (0.25f));

                auto isHeading = kind != Kind::variable;
                g.setColour (juce::Colours::white.withAlpha (isHeading ? 0.9f : 0.85f));
                g.setFont (juce::Font (juce::FontOptions (13.5f).withStyle (isHeading ? "Bold" : "Regular")));

                auto r = juce::Rectangle<int> (4, 0, width - 8, height);
                auto titleWidth = juce::jmin (r.getWidth(), juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), title) + 12);
                g.drawText (title, r.removeFromLeft (titleWidth), juce::Justification::centredLeft, true);

                if (description.isNotEmpty())
                {
                    g.setColour (juce::Colours::white.withAlpha (0.5f));
                    g.setFont (juce::Font (juce::FontOptions (12.5f)));
                    g.drawText (description, r, juce::Justification::centredLeft, true);
                }
            }

            void itemDoubleClicked (const juce::MouseEvent&) override
            {
                if (kind == Kind::variable)
                    dialog.insert (insertText);
            }

            void itemOpennessChanged (bool isNowOpen) override
            {
                // Nodes et paramètres : lus à l'ouverture (le show peut avoir changé)
                if (! isNowOpen || (kind != Kind::nodes && kind != Kind::node))
                    return;

                clearSubItems();
                auto& engine = dialog.engine;

                if (kind == Kind::nodes)
                {
                    auto& show = engine.getShow();
                    juce::StringArray seen;

                    for (int i = 0; i < show.getNumRackNodes(); ++i)
                    {
                        auto n = show.getRackNode (i);
                        if (seen.contains (n.getName()) || (! n.isRemovable() && engine.getParameters (n.getId()).isEmpty()))
                            continue;

                        seen.add (n.getName());
                        auto* item = new Item (dialog, Kind::node, n.getName(), {}, {});
                        item->nodeId = n.getId();
                        addSubItem (item);
                        item->setOpen (false);
                    }
                }
                else
                {
                    auto node = engine.getShow().getRackNodeById (nodeId);
                    if (! node.isValid())
                        return;

                    auto add = [this, &node] (const juce::String& paramName)
                    {
                        auto variable = "{{" + variables::nodePrefix + node.getName() + "." + paramName + "}}";
                        addSubItem (new Item (dialog, Kind::variable, paramName, {}, variable));
                    };

                    for (auto* p : engine.getParameters (nodeId))
                        add (engine.getParameterDisplayName (nodeId, *p));

                    if (node.isRemovable())
                        add (ui::text ("Arrêt forcé"));
                }
            }

            TextEditDialog& dialog;
            const Kind kind;
            juce::String title, description, insertText, nodeId;
        };

        //======================================================================
        /** Aperçu : le widget à ses proportions sur un écran 16:9, avec le fond du layout. */
        class Preview : public juce::Component
        {
        public:
            explicit Preview (TextEditDialog& d) : dialog (d) {}

            void paint (juce::Graphics& g) override
            {
                namespace L = rc::layout;
                auto& w = dialog.widget;
                g.fillAll (ui::theme::palette().field);

                auto widthPercent = juce::jmax (1.0f, (float) w[L::w]), heightPercent = juce::jmax (1.0f, (float) w[L::h]);
                auto ratio = (widthPercent * 16.0f) / (heightPercent * 9.0f);

                auto area = getLocalBounds().toFloat().reduced (8.0f);
                auto pw = area.getWidth(), ph = area.getHeight();
                if (pw / ph > ratio)  pw = ph * ratio;
                else                  ph = pw / ratio;

                auto box = juce::Rectangle<float> (pw, ph).withCentre (area.getCentre());
                g.setColour (L::colourOf (w.getParent()[L::background], L::defaultBackground));
                g.fillRect (box);

                RichTextWidget::render (g, w, dialog.context, box, ph * 100.0f / heightPercent);
            }

        private:
            TextEditDialog& dialog;
        };

        //======================================================================
        void wrap (const juce::String& open, const juce::String& close)
        {
            auto selection = editor.getHighlightedText();
            editor.insertTextAtCaret (open + selection + close);

            if (selection.isEmpty())
                editor.setCaretPosition (editor.getCaretPosition() - close.length());

            editor.grabKeyboardFocus();
        }

        void chooseSize()
        {
            juce::PopupMenu menu;
            const int sizes[] = { 16, 24, 32, 40, 48, 64, 80, 96, 128, 160, 200, 260 };

            for (auto s : sizes)
                menu.addItem (s, juce::String (s));

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (sizeButton), [this] (int size)
            {
                if (size > 0)
                    wrap ("<size=" + juce::String (size) + ">", "</size>");
            });
        }

        void chooseFont()
        {
            juce::PopupMenu menu;
            auto names = juce::Font::findAllTypefaceNames();

            for (int i = 0; i < names.size(); ++i)
                menu.addItem (i + 1, names[i]);

            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (fontButton).withMaximumNumColumns (3),
                                [this, names] (int result)
            {
                if (result > 0)
                    wrap ("<font=" + names[result - 1] + ">", "</font>");
            });
        }

        /** Sélecteur de couleur dans une bulle, « Appliquer » entoure la sélection. */
        class ColourChooser : public juce::Component
        {
        public:
            explicit ColourChooser (std::function<void (juce::Colour)> apply) : onApply (std::move (apply))
            {
                selector.setCurrentColour (juce::Colour (0xffffb74d), juce::dontSendNotification);
                addAndMakeVisible (selector);

                applyButton.setButtonText (ui::text ("Appliquer"));
                applyButton.onClick = [this]
                {
                    auto colour = selector.getCurrentColour();
                    auto callback = onApply;

                    if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                        box->dismiss();

                    if (callback != nullptr)
                        callback (colour);
                };
                addAndMakeVisible (applyButton);
                setSize (300, 340);
            }

            void resized() override
            {
                auto r = getLocalBounds().reduced (8);
                applyButton.setBounds (r.removeFromBottom (26));
                r.removeFromBottom (6);
                selector.setBounds (r);
            }

        private:
            std::function<void (juce::Colour)> onApply;
            juce::ColourSelector selector { juce::ColourSelector::showColourspace | juce::ColourSelector::showSliders };
            juce::TextButton applyButton;
        };

        void chooseColour()
        {
            juce::Component::SafePointer<TextEditDialog> safe (this);
            juce::CallOutBox::launchAsynchronously (std::make_unique<ColourChooser> ([safe] (juce::Colour c)
            {
                if (safe != nullptr)
                    safe->wrap ("<color=#" + c.toDisplayString (false).toLowerCase() + ">", "</color>");
            }), colourButton.getScreenBounds(), nullptr);
        }

        void valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& id) override
        {
            // Texte changé ailleurs (annuler / rétablir dans l'éditeur de layouts)
            if (tree == widget && id == rc::layout::text && ! updating && editor.getText() != widget[rc::layout::text].toString())
                editor.setText (widget[rc::layout::text].toString(), false);

            preview.repaint();
        }

        void timerCallback() override
        {
            context.update();
            preview.repaint();
        }

        ShowEngine& engine;
        juce::ValueTree widget;
        juce::UndoManager* undo;
        bool updating = false;

        juce::TextButton boldButton, italicButton, underlineButton, colourButton, sizeButton, fontButton, insertButton;
        juce::Label help, variablesTitle, previewTitle;
        juce::TextEditor editor;
        juce::TreeView variablesTree;
        std::unique_ptr<Item> root;
        Preview preview;
        Context context;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TextEditDialog)
    };
}
