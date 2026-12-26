#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/**
    Valeur d'un paramètre saisie au clavier, dans l'unité qu'il affiche (« -6 dB », « 1.2 kHz »,
    « On »…).

    AudioProcessorParameter::getValueForText n'est pas fiable avec tous les plugins : on cherche
    donc la valeur dont le texte affiché correspond à la saisie, et on ne garde la réponse du
    paramètre que si elle est au moins aussi juste.
*/
namespace ui::parameterText
{
    /** Nombre en tête d'un texte (virgule ou point ; « k » = x 1000 ; « -inf »). false : aucun. */
    inline bool parseNumber (const juce::String& text, double& result)
    {
        auto t = text.trim().replaceCharacter (',', '.').replace (juce::String::fromUTF8 ("−"), "-");
        auto unsignedText = t.trimCharactersAtStart ("+-").trimStart();

        if (unsignedText.startsWithIgnoreCase ("inf") || unsignedText.startsWith (juce::String::fromUTF8 ("∞")))
        {
            result = t.startsWithChar ('-') ? -1.0e9 : 1.0e9;
            return true;
        }

        if (! juce::CharacterFunctions::isDigit (unsignedText[0]) && ! (unsignedText[0] == '.' && juce::CharacterFunctions::isDigit (unsignedText[1])))
            return false;

        auto number = unsignedText.initialSectionContainingOnly ("0123456789.");
        result = number.getDoubleValue() * (t.startsWithChar ('-') ? -1.0 : 1.0);

        if (unsignedText.substring (number.length()).trimStart().startsWithIgnoreCase ("k"))
            result *= 1000.0;

        return true;
    }

    /** Valeur normalisée (0..1) dont le texte est le plus proche de `typed`, -1 si la saisie n'est
        pas comprise. `textOf` : texte affiché pour une valeur normalisée. `numSteps` : nombre de
        positions d'un paramètre à crans, 0 s'il est continu. `suggestion` : la réponse du paramètre
        lui-même (getValueForText). */
    inline float find (const juce::String& typed, const std::function<juce::String (float)>& textOf,
                       int numSteps, float suggestion)
    {
        auto last = numSteps > 1 ? numSteps - 1 : 1000;
        auto valueOf = [last] (int i)   { return (float) i / (float) last; };

        juce::StringArray texts;
        for (int i = 0; i <= last; ++i)
        {
            texts.add (textOf (valueOf (i)).trim());

            if (numSteps > 1 && texts[i].equalsIgnoreCase (typed.trim()))   // cran nommé : « On », « Sinus »…
                return valueOf (i);
        }

        double wanted = 0.0;
        if (! parseNumber (typed, wanted))
        {
            auto match = texts.indexOf (typed.trim(), true);
            return match >= 0 ? valueOf (match) : -1.0f;
        }

        auto distanceOf = [wanted] (const juce::String& text)
        {
            double number = 0.0;
            return parseNumber (text, number) ? std::abs (number - wanted) : std::numeric_limits<double>::max();
        };

        // Valeur la plus proche ; plusieurs de suite affichent le même texte : le milieu du palier
        auto best = -1, bestEnd = -1;
        auto bestDistance = std::numeric_limits<double>::max();

        for (int i = 0; i <= last; ++i)
        {
            auto distance = distanceOf (texts[i]);

            if (distance < bestDistance)
            {
                best = bestEnd = i;
                bestDistance = distance;
            }
            else if (best >= 0 && bestEnd == i - 1 && distance == bestDistance)
            {
                bestEnd = i;
            }
        }

        if (best < 0)
            return -1.0f;

        if (numSteps > 1)
            return valueOf (best);

        auto result = best == 0 ? 0.0f : bestEnd == last ? 1.0f : (valueOf (best) + valueOf (bestEnd)) * 0.5f;

        // Entre deux positions du balayage : on resserre autour de la meilleure
        auto step = 0.5f / (float) last;
        for (int k = 0; k < 14 && bestDistance > 0.0; ++k, step *= 0.5f)
            for (auto candidate : { result - step, result + step })
                if (candidate >= 0.0f && candidate <= 1.0f)
                    if (auto distance = distanceOf (textOf (candidate)); distance < bestDistance)
                    {
                        result = candidate;
                        bestDistance = distance;
                    }

        if (suggestion >= 0.0f && suggestion <= 1.0f && distanceOf (textOf (suggestion)) <= bestDistance)
            return suggestion;

        return result;
    }

    /** Texte affiché d'une valeur, avec son unité. */
    inline juce::String of (const juce::AudioProcessorParameter& p, float value)
    {
        return (p.getText (value, 32) + " " + p.getLabel()).trim();
    }

    inline float find (const juce::AudioProcessorParameter& p, const juce::String& typed)
    {
        auto steps = p.isBoolean() ? 2 : p.isDiscrete() && p.getNumSteps() <= 2000 ? p.getNumSteps() : 0;

        // getValueForText reçoit la saisie sans l'unité, qu'elle ne fait pas partie du texte
        auto bare = typed.trim();
        if (p.getLabel().isNotEmpty() && bare.endsWithIgnoreCase (p.getLabel()))
            bare = bare.dropLastCharacters (p.getLabel().length()).trimEnd();

        return find (typed, [&p] (float v) { return of (p, v); }, steps, p.getValueForText (bare));
    }
}
