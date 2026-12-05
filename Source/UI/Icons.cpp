#include "Icons.h"
#include "BinaryData.h"

namespace ui::icons
{
    namespace
    {
        const juce::Identifier iconProperty ("icon"), afterProperty ("iconAfterText");

        /** Texte SVG d'une icône : ressource « <nom>.svg » (BinaryData retire les « - » du nom). */
        juce::String svgText (const juce::String& name)
        {
            auto resource = name.removeCharacters ("-") + "_svg";
            int size = 0;

            if (auto* data = BinaryData::getNamedResource (resource.toRawUTF8(), size))
                return juce::String::fromUTF8 (data, size);

            return {};
        }

        /** Icônes déjà construites, par nom et par couleur (peu de combinaisons en pratique).
            Détruites à l'arrêt de JUCE, avec les autres ressources graphiques. */
        struct Cache : public juce::DeletedAtShutdown
        {
            ~Cache() override   { clearSingletonInstance(); }

            std::map<juce::String, std::unique_ptr<juce::Drawable>> drawables;

            JUCE_DECLARE_SINGLETON_SINGLETHREADED_MINIMAL_INLINE (Cache)
        };

        juce::Drawable* find (const juce::String& name, juce::Colour colour)
        {
            auto& cache = Cache::getInstance()->drawables;

            auto key = name + "#" + colour.withAlpha (1.0f).toString();

            if (auto it = cache.find (key); it != cache.end())
                return it->second.get();

            std::unique_ptr<juce::Drawable> drawable;
            auto text = svgText (name);

            if (text.isNotEmpty())
            {
                // Lucide trace en « currentColor » : on y met la couleur voulue
                text = text.replace ("currentColor", "#" + colour.withAlpha (1.0f).toDisplayString (false));

                drawable = juce::Drawable::createFromSVGString (text);
            }

            jassert (drawable != nullptr || text.isEmpty());   // SVG illisible
            return (cache[key] = std::move (drawable)).get();
        }
    }

    void draw (juce::Graphics& g, const juce::String& name, juce::Rectangle<float> area, juce::Colour colour)
    {
        if (name.isEmpty() || area.isEmpty())
            return;

        if (auto* drawable = find (name, colour))
            drawable->drawWithin (g, area, juce::RectanglePlacement::centred, colour.getFloatAlpha());
    }

    void set (juce::Button& button, const juce::String& name, bool afterText)
    {
        jassert (name.isEmpty() || svgText (name).isNotEmpty());   // icône absente de Resources/Icons

        auto& properties = button.getProperties();

        if (properties[iconProperty].toString() == name && (bool) properties[afterProperty] == afterText)
            return;

        properties.set (iconProperty, name);
        properties.set (afterProperty, afterText);
        button.repaint();
    }

    juce::String of (const juce::Button& button)         { return button.getProperties()[iconProperty].toString(); }
    bool isAfterText (const juce::Button& button)        { return button.getProperties()[afterProperty]; }
}
