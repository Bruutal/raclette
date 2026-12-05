#include "Theme.h"
#include "Icons.h"
#include "../App/AppInfo.h"
#include "BinaryData.h"

namespace ui::theme
{
    namespace
    {
        Palette& mutablePalette()
        {
            static Palette p { juce::Colour (0xff1f1f1f),   // base
                               juce::Colour (0xff2a2a2a),   // window
                               juce::Colour (0xff3a3a3a),   // raised
                               juce::Colour (0xff1b1b1b),   // field
                               juce::Colour (0xff434343),   // outline
                               juce::Colour (0xffdcdcdc),   // text
                               juce::Colour (0xff909090),   // textDim
                               defaultAccent() };
            return p;
        }

        constexpr float corner = 4.0f;

        /** Tous les LookAndFeel du thème : la couleur d'accent les met tous à jour. */
        juce::Array<LookAndFeel*>& instances()
        {
            static juce::Array<LookAndFeel*> list;
            return list;
        }

        juce::Font font (float height, const char* style = "Regular")
        {
            return juce::Font (juce::FontOptions (height).withStyle (style));
        }

        /** Rectangle arrondi, coins droits du côté des boutons accolés. */
        juce::Path roundedBox (juce::Rectangle<float> r, float radius, bool flatLeft, bool flatRight, bool flatTop, bool flatBottom)
        {
            juce::Path path;
            path.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), radius, radius,
                                      ! (flatLeft || flatTop), ! (flatRight || flatTop),
                                      ! (flatLeft || flatBottom), ! (flatRight || flatBottom));
            return path;
        }
    }

    const Palette& palette()       { return mutablePalette(); }
    juce::Colour defaultAccent()   { return juce::Colour (0xffef7f2a); }

    juce::Colour savedAccent()
    {
        if (auto* s = app::settings())
        {
            auto text = s->getValue (app::keys::accentColour);

            if (text.isNotEmpty())
                return juce::Colour::fromString (text).withAlpha (1.0f);
        }

        return defaultAccent();
    }

    void setAccent (juce::Colour colour)
    {
        if (colour.isTransparent())
            colour = defaultAccent();

        mutablePalette().accent = colour.withAlpha (1.0f);

        if (auto* s = app::settings())
        {
            if (colour == defaultAccent())
                s->removeValue (app::keys::accentColour);
            else
                s->setValue (app::keys::accentColour, colour.toString());
        }

        for (auto* lf : instances())
            lf->applyPalette();

        auto& desktop = juce::Desktop::getInstance();

        for (int i = 0; i < desktop.getNumComponents(); ++i)
            if (auto* c = desktop.getComponent (i))
                c->sendLookAndFeelChange();
    }

    juce::Colour textOn (juce::Colour background)
    {
        return background.getPerceivedBrightness() > 0.62f ? juce::Colour (0xff161616) : juce::Colours::white;
    }

    //==========================================================================
    LookAndFeel::LookAndFeel()
    {
        auto load = [] (const char* data, int size) { return juce::Typeface::createSystemTypefaceFor (data, (size_t) size); };

        typefaces[regular]    = load (BinaryData::InterRegular_ttf,    BinaryData::InterRegular_ttfSize);
        typefaces[medium]     = load (BinaryData::InterMedium_ttf,     BinaryData::InterMedium_ttfSize);
        typefaces[semiBold]   = load (BinaryData::InterSemiBold_ttf,   BinaryData::InterSemiBold_ttfSize);
        typefaces[bold]       = load (BinaryData::InterBold_ttf,       BinaryData::InterBold_ttfSize);
        typefaces[italic]     = load (BinaryData::InterItalic_ttf,     BinaryData::InterItalic_ttfSize);
        typefaces[boldItalic] = load (BinaryData::InterBoldItalic_ttf, BinaryData::InterBoldItalic_ttfSize);

        applyPalette();
        instances().add (this);
    }

    LookAndFeel::~LookAndFeel()
    {
        instances().removeFirstMatchingValue (this);
    }

    void LookAndFeel::applyPalette()
    {
        auto& p = palette();
        auto onAccent = textOn (p.accent);
        auto menu = juce::Colour (0xff242424);

        setColourScheme ({ p.window, p.raised, menu, p.outline, p.text,
                           juce::Colour (0xff5c5c5c), onAccent, p.accent, p.text });

        const std::pair<int, juce::Colour> colours[] =
        {
            { juce::ResizableWindow::backgroundColourId,          p.window },
            { juce::Label::textColourId,                          p.text },

            { juce::TextButton::buttonColourId,                   p.raised },
            { juce::TextButton::buttonOnColourId,                 p.accent },
            { juce::TextButton::textColourOffId,                  p.text },
            { juce::TextButton::textColourOnId,                   onAccent },
            { juce::ToggleButton::textColourId,                   p.text },
            { juce::ToggleButton::tickColourId,                   onAccent },

            { juce::TextEditor::backgroundColourId,               p.field },
            { juce::TextEditor::textColourId,                     p.text },
            { juce::TextEditor::outlineColourId,                  p.outline },
            { juce::TextEditor::focusedOutlineColourId,           p.accent },
            { juce::TextEditor::highlightColourId,                p.accent.withAlpha (0.35f) },
            { juce::TextEditor::highlightedTextColourId,          p.text },
            { juce::CaretComponent::caretColourId,                p.accent },

            { juce::ComboBox::backgroundColourId,                 p.raised },
            { juce::ComboBox::outlineColourId,                    p.outline },
            { juce::ComboBox::focusedOutlineColourId,             p.accent },
            { juce::ComboBox::arrowColourId,                      p.textDim },
            { juce::ComboBox::textColourId,                       p.text },

            { juce::PopupMenu::backgroundColourId,                menu },
            { juce::PopupMenu::textColourId,                      p.text },
            { juce::PopupMenu::headerTextColourId,                p.textDim },
            { juce::PopupMenu::highlightedBackgroundColourId,     p.accent },
            { juce::PopupMenu::highlightedTextColourId,           onAccent },

            { juce::ListBox::backgroundColourId,                  p.field },
            { juce::ListBox::outlineColourId,                     p.outline },
            { juce::ListBox::textColourId,                        p.text },
            { juce::TreeView::backgroundColourId,                 juce::Colours::transparentBlack },
            { juce::TreeView::selectedItemBackgroundColourId,     p.accent.withAlpha (0.28f) },
            { juce::DirectoryContentsDisplayComponent::highlightColourId,       p.accent.withAlpha (0.35f) },
            { juce::DirectoryContentsDisplayComponent::highlightedTextColourId, p.text },

            { juce::ScrollBar::thumbColourId,                     p.text },

            { juce::Slider::backgroundColourId,                   juce::Colour (0xff151515) },
            { juce::Slider::trackColourId,                        p.accent },
            { juce::Slider::thumbColourId,                        p.text },
            { juce::Slider::rotarySliderFillColourId,             p.accent },
            { juce::Slider::rotarySliderOutlineColourId,          juce::Colour (0xff151515) },
            { juce::Slider::textBoxTextColourId,                  p.text },
            { juce::Slider::textBoxBackgroundColourId,            juce::Colours::transparentBlack },
            { juce::Slider::textBoxOutlineColourId,               juce::Colours::transparentBlack },
            { juce::Slider::textBoxHighlightColourId,             p.accent.withAlpha (0.35f) },

            { juce::TooltipWindow::backgroundColourId,            juce::Colour (0xff141414) },
            { juce::TooltipWindow::textColourId,                  p.text },
            { juce::TooltipWindow::outlineColourId,               p.outline },

            { juce::TabbedComponent::outlineColourId,             juce::Colours::transparentBlack },
            { juce::TabbedButtonBar::tabOutlineColourId,          juce::Colours::transparentBlack },
            { juce::TabbedButtonBar::frontOutlineColourId,        juce::Colours::transparentBlack },

            { juce::AlertWindow::backgroundColourId,              p.window },
            { juce::AlertWindow::outlineColourId,                 p.outline },
            { juce::AlertWindow::textColourId,                    p.text },

            { juce::PropertyComponent::backgroundColourId,        p.raised.darker (0.25f) },
            { juce::PropertyComponent::labelTextColourId,         p.textDim.brighter (0.2f) },
            { juce::BooleanPropertyComponent::backgroundColourId, p.field },
            { juce::BooleanPropertyComponent::outlineColourId,    p.outline },
            { juce::TextPropertyComponent::backgroundColourId,    p.field },
            { juce::TextPropertyComponent::outlineColourId,       p.outline },

            { juce::GroupComponent::outlineColourId,              p.outline },
            { juce::GroupComponent::textColourId,                 p.textDim },
            { juce::BubbleComponent::backgroundColourId,          p.raised },
            { juce::BubbleComponent::outlineColourId,             p.outline },
            { juce::ProgressBar::foregroundColourId,              p.accent },
            { juce::HyperlinkButton::textColourId,                p.accent },
            { juce::DrawableButton::backgroundOnColourId,         p.accent },
        };

        for (auto& [id, colour] : colours)
            setColour (id, colour);
    }

    //==========================================================================
    juce::Typeface::Ptr LookAndFeel::getTypefaceForFont (const juce::Font& f)
    {
        if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
        {
            auto style = f.getTypefaceStyle().toLowerCase().removeCharacters (" -");
            auto weight = regular;

            if (style.contains ("semibold") || style.contains ("demibold"))   weight = semiBold;
            else if (style.contains ("medium"))                               weight = medium;
            else if (f.isBold())                                              weight = bold;

            if (f.isItalic())
                weight = (weight == bold || weight == semiBold) ? boldItalic : italic;

            if (typefaces[weight] != nullptr)
                return typefaces[weight];
        }

        return LookAndFeel_V4::getTypefaceForFont (f);
    }

    //==========================================================================
    juce::Font LookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
    {
        return font (juce::jmin (14.5f, (float) buttonHeight * 0.56f), "Medium");
    }

    void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                                            bool isHighlighted, bool isDown)
    {
        auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
        auto colour = backgroundColour.withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.5f);

        if (isDown)             colour = colour.brighter (0.18f);
        else if (isHighlighted) colour = colour.brighter (0.08f);

        auto path = roundedBox (bounds, corner, button.isConnectedOnLeft(), button.isConnectedOnRight(),
                                button.isConnectedOnTop(), button.isConnectedOnBottom());
        g.setColour (colour);
        g.fillPath (path);

        // Liseré discret : un peu plus clair que le fond (relief léger)
        g.setColour (colour.brighter (0.25f).withMultipliedAlpha (0.35f));
        g.strokePath (path, juce::PathStrokeType (1.0f));

        if (button.hasKeyboardFocus (false) && button.getWantsKeyboardFocus())
        {
            g.setColour (palette().accent.withAlpha (0.7f));
            g.strokePath (path, juce::PathStrokeType (1.5f));
        }
    }

    void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
    {
        auto on = button.getToggleState();
        auto background = button.findColour (on ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId);

        // Texte lisible sur n'importe quel fond (couleurs choisies par l'utilisateur comprises)
        auto colour = (on || background.getPerceivedBrightness() > 0.62f) ? textOn (background)
                                                                          : button.findColour (juce::TextButton::textColourOffId);

        colour = colour.withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.45f);

        auto f = getTextButtonFont (button, button.getHeight());
        g.setFont (f);
        g.setColour (colour);

        auto indent = juce::jmin (8, button.getHeight() / 3);
        auto area = button.getLocalBounds().reduced (indent, 2);
        auto text = button.getButtonText();
        auto icon = icons::of (button);

        if (area.getWidth() <= 0)
            return;

        if (icon.isEmpty())
        {
            g.drawFittedText (text, area, juce::Justification::centred, 2, 0.8f);
            return;
        }

        // Icône seule, ou icône + texte centrés ensemble
        auto iconSize = juce::jmin (16.0f, (float) button.getHeight() * 0.55f);
        auto areaF = area.toFloat();

        if (text.isEmpty())
        {
            icons::draw (g, icon, areaF.withSizeKeepingCentre (iconSize, iconSize), colour);
            return;
        }

        auto gap = 6.0f;
        auto textWidth = juce::jmin (juce::GlyphArrangement::getStringWidth (f, text), areaF.getWidth() - iconSize - gap);
        auto row = areaF.withSizeKeepingCentre (iconSize + gap + textWidth, areaF.getHeight());
        auto iconArea = icons::isAfterText (button) ? row.removeFromRight (iconSize) : row.removeFromLeft (iconSize);

        icons::draw (g, icon, iconArea.withSizeKeepingCentre (iconSize, iconSize), colour);
        g.drawFittedText (text, (icons::isAfterText (button) ? row.withTrimmedRight (gap) : row.withTrimmedLeft (gap)).toNearestInt(),
                          juce::Justification::centred, 1, 0.8f);
    }

    void LookAndFeel::drawTickBox (juce::Graphics& g, juce::Component& component, float x, float y, float w, float h,
                                   bool ticked, bool isEnabled, bool isHighlighted, bool)
    {
        auto& p = palette();
        auto size = juce::jmin (w, h);
        auto box = juce::Rectangle<float> (x, y, w, h).withSizeKeepingCentre (size, size).reduced (0.5f);
        auto alpha = isEnabled ? 1.0f : 0.45f;

        if (ticked)
        {
            g.setColour (p.accent.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (box, 3.0f);

            juce::Path tick;
            tick.startNewSubPath (box.getRelativePoint (0.24f, 0.52f));
            tick.lineTo (box.getRelativePoint (0.43f, 0.71f));
            tick.lineTo (box.getRelativePoint (0.77f, 0.31f));
            g.setColour (component.findColour (juce::ToggleButton::tickColourId).withMultipliedAlpha (alpha));
            g.strokePath (tick, juce::PathStrokeType (juce::jmax (1.5f, size * 0.12f), juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
        }
        else
        {
            g.setColour (p.field.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (box, 3.0f);
            g.setColour ((isHighlighted ? p.textDim : p.outline.brighter (0.25f)).withMultipliedAlpha (alpha));
            g.drawRoundedRectangle (box.reduced (0.5f), 3.0f, 1.0f);
        }
    }

    //==========================================================================
    void LookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                                    int, int, int, int, juce::ComboBox& box)
    {
        auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
        auto alpha = box.isEnabled() ? 1.0f : 0.5f;
        auto fill = box.findColour (juce::ComboBox::backgroundColourId);

        if (isButtonDown)                  fill = fill.brighter (0.12f);
        else if (box.isMouseOver (true))   fill = fill.brighter (0.06f);

        g.setColour (fill.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (bounds, corner);

        g.setColour (box.findColour (box.hasKeyboardFocus (true) ? juce::ComboBox::focusedOutlineColourId
                                                                 : juce::ComboBox::outlineColourId).withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (bounds, corner, 1.0f);

        // Chevron
        auto cx = (float) width - 13.0f, cy = (float) height * 0.5f;
        juce::Path chevron;
        chevron.startNewSubPath (cx - 4.0f, cy - 2.0f);
        chevron.lineTo (cx, cy + 2.0f);
        chevron.lineTo (cx + 4.0f, cy - 2.0f);
        g.setColour (box.findColour (juce::ComboBox::arrowColourId).withMultipliedAlpha (alpha));
        g.strokePath (chevron, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    juce::Font LookAndFeel::getComboBoxFont (juce::ComboBox& box)
    {
        return font (juce::jmin (14.5f, (float) box.getHeight() * 0.58f));
    }

    juce::Font LookAndFeel::getPopupMenuFont()
    {
        return font (14.5f);
    }

    void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
    {
        g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
        g.setColour (palette().outline);
        g.drawRect (0, 0, width, height, 1);
    }

    void LookAndFeel::drawMenuBarBackground (juce::Graphics& g, int width, int height, bool, juce::MenuBarComponent&)
    {
        g.fillAll (palette().base);
        g.setColour (palette().outline.withAlpha (0.6f));
        g.fillRect (0, height - 1, width, 1);
    }

    juce::Font LookAndFeel::getMenuBarFont (juce::MenuBarComponent& bar, int, const juce::String&)
    {
        return font (juce::jmin (14.0f, (float) bar.getHeight() * 0.6f));
    }

    //==========================================================================
    void LookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
    {
        g.setColour (editor.findColour (juce::TextEditor::backgroundColourId));
        g.fillRoundedRectangle (juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height), 3.0f);
    }

    void LookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
    {
        if (! editor.isEnabled())
            return;

        auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);

        if (editor.hasKeyboardFocus (true) && ! editor.isReadOnly())
        {
            g.setColour (editor.findColour (juce::TextEditor::focusedOutlineColourId));
            g.drawRoundedRectangle (bounds.reduced (0.5f), 3.0f, 1.5f);
        }
        else
        {
            g.setColour (editor.findColour (juce::TextEditor::outlineColourId));
            g.drawRoundedRectangle (bounds, 3.0f, 1.0f);
        }
    }

    //==========================================================================
    void LookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar& bar, int x, int y, int width, int height,
                                     bool isVertical, int thumbStart, int thumbSize, bool isMouseOver, bool isMouseDown)
    {
        g.fillAll (bar.findColour (juce::ScrollBar::backgroundColourId));

        if (thumbSize <= 0)
            return;

        auto thumb = isVertical ? juce::Rectangle<int> (x, thumbStart, width, thumbSize)
                                : juce::Rectangle<int> (thumbStart, y, thumbSize, height);
        auto area = thumb.toFloat().reduced (isMouseOver || isMouseDown ? 2.0f : 3.0f);
        auto alpha = isMouseDown ? 0.5f : isMouseOver ? 0.35f : 0.2f;

        g.setColour (bar.findColour (juce::ScrollBar::thumbColourId).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (area, juce::jmin (area.getWidth(), area.getHeight()) * 0.5f);
    }

    //==========================================================================
    int LookAndFeel::getTabButtonBestWidth (juce::TabBarButton& button, int tabDepth)
    {
        auto width = juce::GlyphArrangement::getStringWidthInt (font (14.0f, "SemiBold"), button.getButtonText().trim()) + 32;

        if (auto* extra = button.getExtraComponent())
            width += button.getTabbedButtonBar().isVertical() ? extra->getHeight() : extra->getWidth();

        return juce::jlimit (tabDepth * 2, tabDepth * 8, width);
    }

    void LookAndFeel::drawTabButton (juce::TabBarButton& button, juce::Graphics& g, bool isMouseOver, bool)
    {
        auto& p = palette();
        auto area = button.getActiveArea().toFloat();
        auto front = button.isFrontTab();

        if (front)
        {
            g.setColour (p.window);
            g.fillRect (area);

            // Barre d'accent sur le bord opposé au contenu
            juce::Rectangle<float> bar;

            switch (button.getTabbedButtonBar().getOrientation())
            {
                case juce::TabbedButtonBar::TabsAtTop:    bar = area.withHeight (2.0f); break;
                case juce::TabbedButtonBar::TabsAtBottom: bar = area.withTop (area.getBottom() - 2.0f); break;
                case juce::TabbedButtonBar::TabsAtLeft:   bar = area.withWidth (2.0f); break;
                case juce::TabbedButtonBar::TabsAtRight:  bar = area.withLeft (area.getRight() - 2.0f); break;
                default: break;
            }

            g.setColour (p.accent);
            g.fillRect (bar);
        }
        else
        {
            g.setColour (isMouseOver ? p.base.brighter (0.12f) : p.base);
            g.fillRect (area);
        }

        g.setColour (front ? p.text : isMouseOver ? p.text.withAlpha (0.8f) : p.textDim);
        g.setFont (font (14.0f, front ? "SemiBold" : "Medium"));
        g.drawFittedText (button.getButtonText().trim(), button.getTextArea().reduced (6, 0),
                          juce::Justification::centred, 1, 0.8f);
    }

    void LookAndFeel::drawTabAreaBehindFrontButton (juce::TabbedButtonBar& bar, juce::Graphics& g, int w, int h)
    {
        // Ce calque passe devant les onglets inactifs : ne remplir que la place libre
        juce::RectangleList<int> free ({ 0, 0, w, h });

        for (int i = 0; i < bar.getNumTabs(); ++i)
            if (auto* tab = bar.getTabButton (i); tab != nullptr && tab->isVisible())
                free.subtract (tab->getBounds());

        g.setColour (palette().base);
        g.fillRectList (free);

        g.setColour (palette().outline.withAlpha (0.6f));

        switch (bar.getOrientation())
        {
            case juce::TabbedButtonBar::TabsAtTop:    g.fillRect (0, h - 1, w, 1); break;
            case juce::TabbedButtonBar::TabsAtBottom: g.fillRect (0, 0, w, 1); break;
            case juce::TabbedButtonBar::TabsAtLeft:   g.fillRect (w - 1, 0, 1, h); break;
            case juce::TabbedButtonBar::TabsAtRight:  g.fillRect (0, 0, 1, h); break;
            default: break;
        }
    }

    //==========================================================================
    void LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                        float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle style, juce::Slider& slider)
    {
        if (slider.isBar())
        {
            auto alpha = slider.isEnabled() ? 1.0f : 0.45f;
            auto area = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
            g.setColour (palette().field.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (area, 3.0f);

            auto value = style == juce::Slider::LinearBarVertical ? area.withTop (sliderPos) : area.withRight (sliderPos);
            g.setColour (slider.findColour (juce::Slider::trackColourId).withAlpha (0.4f * alpha));
            g.fillRoundedRectangle (value, 3.0f);
            return;
        }

        if (slider.isTwoValue() || slider.isThreeValue())
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
            return;
        }

        auto vertical = slider.isVertical();
        auto alpha = slider.isEnabled() ? 1.0f : 0.45f;
        auto thickness = juce::jlimit (2.0f, 5.0f, (vertical ? (float) width : (float) height) * 0.25f);

        auto start = vertical ? juce::Point<float> ((float) x + (float) width * 0.5f, (float) (y + height))
                              : juce::Point<float> ((float) x, (float) y + (float) height * 0.5f);
        auto end   = vertical ? juce::Point<float> (start.x, (float) y)
                              : juce::Point<float> ((float) (x + width), start.y);
        auto thumb = vertical ? juce::Point<float> (start.x, sliderPos) : juce::Point<float> (sliderPos, start.y);

        juce::PathStrokeType stroke (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

        juce::Path track;
        track.startNewSubPath (start);
        track.lineTo (end);
        g.setColour (slider.findColour (juce::Slider::backgroundColourId).withMultipliedAlpha (alpha));
        g.strokePath (track, stroke);

        juce::Path value;
        value.startNewSubPath (start);
        value.lineTo (thumb);
        g.setColour (slider.findColour (juce::Slider::trackColourId).withMultipliedAlpha (alpha));
        g.strokePath (value, stroke);

        auto diameter = juce::jmin ((float) getSliderThumbRadius (slider) * 2.0f, thickness * 3.2f);
        g.setColour (slider.findColour (juce::Slider::thumbColourId).withMultipliedAlpha (alpha));
        g.fillEllipse (juce::Rectangle<float> (diameter, diameter).withCentre (thumb));
    }

    void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position,
                                        float startAngle, float endAngle, juce::Slider& slider)
    {
        auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (3.0f);
        auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        auto centre = bounds.getCentre();
        auto angle = startAngle + position * (endAngle - startAngle);
        auto line = juce::jlimit (2.0f, 5.0f, radius * 0.16f);
        auto arcRadius = radius - line * 0.5f;
        auto alpha = slider.isEnabled() ? 1.0f : 0.45f;

        juce::PathStrokeType stroke (line, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

        juce::Path background;
        background.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
        g.setColour (slider.findColour (juce::Slider::rotarySliderOutlineColourId).withMultipliedAlpha (alpha));
        g.strokePath (background, stroke);

        if (position > 0.0f)
        {
            juce::Path value;
            value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, angle, true);
            g.setColour (slider.findColour (juce::Slider::rotarySliderFillColourId).withMultipliedAlpha (alpha));
            g.strokePath (value, stroke);
        }

        // Bouton et repère
        auto knobRadius = arcRadius - line * 1.6f;

        if (knobRadius > 2.0f)
        {
            g.setColour (palette().raised.withMultipliedAlpha (alpha));
            g.fillEllipse (juce::Rectangle<float> (knobRadius * 2.0f, knobRadius * 2.0f).withCentre (centre));

            auto tip = centre.getPointOnCircumference (knobRadius * 0.85f, angle);
            auto from = centre.getPointOnCircumference (knobRadius * 0.3f, angle);
            g.setColour (slider.findColour (juce::Slider::thumbColourId).withMultipliedAlpha (alpha));
            g.drawLine ({ from, tip }, juce::jmax (1.5f, line * 0.6f));
        }
    }

    //==========================================================================
    void LookAndFeel::drawPropertyPanelSectionHeader (juce::Graphics& g, const juce::String& name, bool isOpen, int width, int height)
    {
        auto& p = palette();
        g.setColour (p.base);
        g.fillRect (0, 0, width, height);

        auto size = (float) height * 0.28f;
        auto cx = 6.0f + size, cy = (float) height * 0.5f;
        juce::Path chevron;

        if (isOpen)
        {
            chevron.startNewSubPath (cx - size, cy - size * 0.5f);
            chevron.lineTo (cx, cy + size * 0.5f);
            chevron.lineTo (cx + size, cy - size * 0.5f);
        }
        else
        {
            chevron.startNewSubPath (cx - size * 0.5f, cy - size);
            chevron.lineTo (cx + size * 0.5f, cy);
            chevron.lineTo (cx - size * 0.5f, cy + size);
        }

        g.setColour (p.textDim);
        g.strokePath (chevron, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        auto textX = juce::roundToInt (cx + size + 8.0f);
        g.setColour (p.text);
        g.setFont (font (juce::jmin (14.0f, (float) height * 0.6f), "SemiBold"));
        g.drawText (name, textX, 0, width - textX - 4, height, juce::Justification::centredLeft, true);
    }

    juce::Font LookAndFeel::getAlertWindowTitleFont()     { return font (17.0f, "SemiBold"); }
    juce::Font LookAndFeel::getAlertWindowMessageFont()   { return font (14.5f); }
    juce::Font LookAndFeel::getAlertWindowFont()          { return font (14.0f); }

    //==========================================================================
    // Style « plugin »
    //==========================================================================
    void paintPanel (juce::Graphics& g, juce::Rectangle<int> area)
    {
        auto& p = palette();
        auto bounds = area.toFloat();
        g.setGradientFill (juce::ColourGradient (p.window.brighter (0.06f), bounds.getX(), bounds.getY(),
                                                 p.base.darker (0.15f), bounds.getX(), bounds.getBottom(), false));
        g.fillRect (area);

        // Liseré clair en haut : la face avant semble éclairée par-dessus
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRect (area.withHeight (1));
    }

    namespace
    {
        /** Arc de cercle centré, d'un angle à l'autre. */
        juce::Path arc (juce::Point<float> centre, float radius, float from, float to)
        {
            juce::Path path;
            path.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, from, to, true);
            return path;
        }

        /** Valeur bipolaire (plage symétrique, ex. panoramique) : l'arc part du zéro. Un gain en dB
            (-inf..+6) n'en est pas un : son arc part du minimum. */
        float zeroProportion (juce::Slider& slider)
        {
            if (slider.getMinimum() < 0.0 && juce::approximatelyEqual (slider.getMinimum(), -slider.getMaximum()))
                return (float) slider.valueToProportionOfLength (0.0);

            return 0.0f;
        }
    }

    void PluginLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position,
                                              float startAngle, float endAngle, juce::Slider& slider)
    {
        auto& p = palette();
        auto alpha = slider.isEnabled() ? 1.0f : 0.4f;
        auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
        auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        auto centre = bounds.getCentre();

        if (radius < 6.0f)
            return;

        auto line = juce::jlimit (2.5f, 6.0f, radius * 0.13f);
        auto arcRadius = radius - line;
        auto angle = startAngle + position * (endAngle - startAngle);
        auto zeroAngle = startAngle + zeroProportion (slider) * (endAngle - startAngle);
        auto accent = slider.findColour (juce::Slider::rotarySliderFillColourId).withMultipliedAlpha (alpha);

        juce::PathStrokeType stroke (line, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

        // Gorge de l'arc
        g.setColour (juce::Colour (0xff0f0f0f).withMultipliedAlpha (alpha));
        g.strokePath (arc (centre, arcRadius, startAngle, endAngle), stroke);

        // Arc de valeur, avec un halo
        if (std::abs (angle - zeroAngle) > 0.01f)
        {
            auto value = arc (centre, arcRadius, juce::jmin (zeroAngle, angle), juce::jmax (zeroAngle, angle));
            g.setColour (accent.withMultipliedAlpha (0.22f));
            g.strokePath (value, juce::PathStrokeType (line * 2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (accent);
            g.strokePath (value, stroke);
        }

        // Corps du bouton : ombre portée, dégradé (éclairé par le haut), bord clair
        auto knobRadius = arcRadius - line * 1.5f;
        auto knob = juce::Rectangle<float> (knobRadius * 2.0f, knobRadius * 2.0f).withCentre (centre);

        juce::Path body;
        body.addEllipse (knob);
        juce::DropShadow (juce::Colours::black.withAlpha (0.6f * alpha), juce::roundToInt (knobRadius * 0.35f), { 0, juce::roundToInt (knobRadius * 0.12f) })
            .drawForPath (g, body);

        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4c4c4c).withMultipliedAlpha (alpha), knob.getCentreX(), knob.getY(),
                                                 juce::Colour (0xff222222).withMultipliedAlpha (alpha), knob.getCentreX(), knob.getBottom(), false));
        g.fillPath (body);

        auto face = knob.reduced (knobRadius * 0.12f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff303030).withMultipliedAlpha (alpha), face.getCentreX(), face.getY(),
                                                 juce::Colour (0xff3a3a3a).withMultipliedAlpha (alpha), face.getCentreX(), face.getBottom(), false));
        g.fillEllipse (face);

        g.setColour (juce::Colours::white.withAlpha (0.12f * alpha));
        g.drawEllipse (knob.reduced (0.5f), 1.0f);

        // Repère
        auto from = centre.getPointOnCircumference (knobRadius * 0.35f, angle);
        auto to = centre.getPointOnCircumference (knobRadius * 0.82f, angle);
        g.setColour (p.text.withMultipliedAlpha (alpha));
        g.drawLine ({ from, to }, juce::jlimit (1.5f, 3.0f, knobRadius * 0.1f));
    }

    int PluginLookAndFeel::getSliderThumbRadius (juce::Slider& slider)
    {
        if (slider.isBar() || slider.isRotary())
            return LookAndFeel::getSliderThumbRadius (slider);

        // Demi-longueur du capuchon : la course s'arrête quand il touche le bout du rail
        return slider.isVertical() ? 10 : 9;
    }

    void PluginLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                              float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle style, juce::Slider& slider)
    {
        auto& p = palette();
        auto alpha = slider.isEnabled() ? 1.0f : 0.4f;
        auto accent = slider.findColour (juce::Slider::trackColourId).withMultipliedAlpha (alpha);
        auto area = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);

        if (slider.isBar())
        {
            // Barre : fond en creux, remplissage en dégradé lumineux
            g.setColour (juce::Colour (0xff111111).withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (area, 3.0f);

            auto value = style == juce::Slider::LinearBarVertical ? area.withTop (sliderPos) : area.withRight (sliderPos);
            g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.65f * alpha), value.getX(), value.getY(),
                                                     accent.withAlpha (0.3f * alpha), value.getX(), value.getBottom(), false));
            g.fillRoundedRectangle (value, 3.0f);

            g.setColour (juce::Colours::white.withAlpha (0.06f * alpha));
            g.drawRoundedRectangle (area.reduced (0.5f), 3.0f, 1.0f);
            return;
        }

        if (slider.isTwoValue() || slider.isThreeValue())
        {
            LookAndFeel::drawLinearSlider (g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
            return;
        }

        auto vertical = slider.isVertical();
        auto grooveWidth = 6.0f;

        // Rail en creux, sur toute la course
        auto groove = vertical ? juce::Rectangle<float> (grooveWidth, area.getHeight()).withCentre (area.getCentre())
                               : juce::Rectangle<float> (area.getWidth(), grooveWidth).withCentre (area.getCentre());
        g.setColour (juce::Colour (0xff0d0d0d).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (groove, grooveWidth * 0.5f);
        g.setColour (juce::Colours::white.withAlpha (0.05f * alpha));
        g.drawRoundedRectangle (groove.expanded (0.5f), grooveWidth * 0.5f, 1.0f);

        // Valeur, depuis le zéro (ou le bas), avec un halo
        auto zero = zeroProportion (slider);
        auto zeroPos = vertical ? groove.getBottom() - zero * groove.getHeight() : groove.getX() + zero * groove.getWidth();
        auto lit = vertical ? juce::Rectangle<float>::leftTopRightBottom (groove.getX(), juce::jmin (sliderPos, zeroPos), groove.getRight(), juce::jmax (sliderPos, zeroPos))
                            : juce::Rectangle<float>::leftTopRightBottom (juce::jmin (sliderPos, zeroPos), groove.getY(), juce::jmax (sliderPos, zeroPos), groove.getBottom());

        if (! lit.isEmpty())
        {
            g.setColour (accent.withMultipliedAlpha (0.25f));
            g.fillRoundedRectangle (lit.expanded (vertical ? 3.0f : 0.0f, vertical ? 0.0f : 3.0f), grooveWidth);
            g.setColour (accent);
            g.fillRoundedRectangle (lit, grooveWidth * 0.5f);
        }

        // Capuchon : ombre, dégradé, ligne de repère
        auto capLength = (float) getSliderThumbRadius (slider) * 2.0f;
        auto capWidth = juce::jmin (vertical ? area.getWidth() - 4.0f : area.getHeight() - 4.0f, 30.0f);
        auto cap = vertical ? juce::Rectangle<float> (capWidth, capLength).withCentre ({ area.getCentreX(), sliderPos })
                            : juce::Rectangle<float> (capLength, capWidth).withCentre ({ sliderPos, area.getCentreY() });

        juce::Path capPath;
        capPath.addRoundedRectangle (cap, 3.0f);
        juce::DropShadow (juce::Colours::black.withAlpha (0.6f * alpha), 6, { 0, 2 }).drawForPath (g, capPath);

        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff5a5a5a).withMultipliedAlpha (alpha), cap.getX(), cap.getY(),
                                                 juce::Colour (0xff2a2a2a).withMultipliedAlpha (alpha), cap.getX(), cap.getBottom(), false));
        g.fillPath (capPath);
        g.setColour (juce::Colours::white.withAlpha (0.15f * alpha));
        g.strokePath (capPath, juce::PathStrokeType (1.0f));

        g.setColour (p.text.withMultipliedAlpha (alpha));

        if (vertical)
            g.fillRect (juce::Rectangle<float> (cap.getWidth() - 8.0f, 2.0f).withCentre (cap.getCentre()));
        else
            g.fillRect (juce::Rectangle<float> (2.0f, cap.getHeight() - 8.0f).withCentre (cap.getCentre()));
    }

    void PluginLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                                                  bool isHighlighted, bool isDown)
    {
        // Bouton allumé : il rayonne de sa couleur
        if (button.getToggleState() && button.isEnabled())
        {
            juce::Path glow;
            glow.addRoundedRectangle (button.getLocalBounds().toFloat().reduced (2.0f), 4.0f);
            juce::DropShadow (backgroundColour.withAlpha (0.8f), 12, {}).drawForPath (g, glow);
        }

        auto colour = backgroundColour;

        // Éteint : un peu de relief (dégradé)
        if (! button.getToggleState())
        {
            LookAndFeel::drawButtonBackground (g, button, colour, isHighlighted, isDown);

            auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
            g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.06f), bounds.getX(), bounds.getY(),
                                                     juce::Colours::black.withAlpha (0.1f), bounds.getX(), bounds.getBottom(), false));
            g.fillRoundedRectangle (bounds, 3.5f);
            return;
        }

        LookAndFeel::drawButtonBackground (g, button, colour, isHighlighted, isDown);
    }
}
