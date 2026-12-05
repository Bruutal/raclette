#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/**
    Thème de l'interface : palette (gris neutres + une couleur d'accent), police Inter intégrée,
    dessin des contrôles standard (boutons, listes, menus, onglets, champs, barres de défilement…).

    Le LookAndFeel est installé par défaut au démarrage (Main.cpp) : tous les composants en
    profitent sans rien faire. Les vues qui dessinent elles-mêmes prennent leurs couleurs dans
    ui::theme::palette() plutôt que d'écrire des valeurs en dur.

    La couleur d'accent se règle dans Fichier › Préférences (réglage « accentColour »).
*/
namespace ui::theme
{
    /** Couleurs de l'interface. Les fonds vont du plus sombre au plus clair. */
    struct Palette
    {
        juce::Colour base;        // le plus sombre : barres (transport, état), fonds des zones d'édition
        juce::Colour window;      // fond des fenêtres et des onglets
        juce::Colour raised;      // éléments posés dessus : boutons, en-têtes, cartes
        juce::Colour field;       // champs de saisie, listes (en creux)
        juce::Colour outline;     // lignes et bordures discrètes
        juce::Colour text;        // texte principal
        juce::Colour textDim;     // texte secondaire
        juce::Colour accent;      // sélection, valeur, élément actif

        // États (lisibles sur scène)
        juce::Colour play  { 0xff5fbf5f };
        juce::Colour stop  { 0xffe5534b };
        juce::Colour warn  { 0xfff0b43c };
        juce::Colour mute  { 0xffef6c00 };
        juce::Colour solo  { 0xfffbc02d };
        juce::Colour arm   { 0xffd03a32 };
        juce::Colour monitor { 0xff3d8fe0 };
    };

    const Palette& palette();

    juce::Colour defaultAccent();

    /** Couleur d'accent enregistrée dans les réglages (ou celle par défaut). */
    juce::Colour savedAccent();

    /** Change la couleur d'accent, l'enregistre et redessine toutes les fenêtres.
        Une couleur transparente revient à la couleur par défaut. */
    void setAccent (juce::Colour);

    /** Texte lisible (clair ou sombre) sur un fond donné. */
    juce::Colour textOn (juce::Colour background);

    //==========================================================================
    class LookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        LookAndFeel();
        ~LookAndFeel() override;

        /** Recalcule les couleurs qui dépendent de l'accent. */
        void applyPalette();

        juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;

        // Boutons
        juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                                   bool isHighlighted, bool isDown) override;
        void drawButtonText (juce::Graphics&, juce::TextButton&, bool isHighlighted, bool isDown) override;
        void drawTickBox (juce::Graphics&, juce::Component&, float x, float y, float w, float h,
                          bool ticked, bool isEnabled, bool isHighlighted, bool isDown) override;

        // Listes déroulantes et menus
        void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                           int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override;
        juce::Font getPopupMenuFont() override;
        void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
        void drawMenuBarBackground (juce::Graphics&, int width, int height, bool isMouseOverBar, juce::MenuBarComponent&) override;
        juce::Font getMenuBarFont (juce::MenuBarComponent&, int itemIndex, const juce::String& itemText) override;

        // Champs de saisie
        void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
        void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;

        // Défilement
        int getDefaultScrollbarWidth() override   { return 10; }
        void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool isVertical,
                            int thumbStart, int thumbSize, bool isMouseOver, bool isMouseDown) override;

        // Onglets
        int getTabButtonOverlap (int) override    { return 0; }
        int getTabButtonBestWidth (juce::TabBarButton&, int tabDepth) override;
        void drawTabButton (juce::TabBarButton&, juce::Graphics&, bool isMouseOver, bool isMouseDown) override;
        void drawTabAreaBehindFrontButton (juce::TabbedButtonBar&, juce::Graphics&, int w, int h) override;

        // Curseurs
        void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                               float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;
        void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPosProportional,
                               float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;

        // Divers
        void drawPropertyPanelSectionHeader (juce::Graphics&, const juce::String& name, bool isOpen, int width, int height) override;
        juce::Font getAlertWindowTitleFont() override;
        juce::Font getAlertWindowMessageFont() override;
        juce::Font getAlertWindowFont() override;

    private:
        enum Weight { regular, medium, semiBold, bold, italic, boldItalic, numWeights };
        juce::Typeface::Ptr typefaces[numWeights];

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LookAndFeel)
    };

    //==========================================================================
    /** Fond des fenêtres des modules (style « plugin ») : dégradé vertical discret. */
    void paintPanel (juce::Graphics&, juce::Rectangle<int> area);

    /** Style « plugin » des fenêtres des modules (Mixer, Recorder, séquenceurs…) : potards en relief
        avec arc lumineux, faders à capuchon, boutons allumés qui rayonnent. Posé sur la fenêtre
        d'édition (RackView::PluginWindow) ; partagé (juce::SharedResourcePointer). */
    class PluginLookAndFeel : public LookAndFeel
    {
    public:
        void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPosProportional,
                               float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
        void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                               float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;
        int getSliderThumbRadius (juce::Slider&) override;
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                                   bool isHighlighted, bool isDown) override;
    };
}
