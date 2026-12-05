#include "LiveLayout.h"
#include <algorithm>
#include "../App/AppInfo.h"
#include "../App/Translation.h"

namespace rc
{
    namespace layout
    {
        namespace
        {
            struct TypeDefaults
            {
                const juce::String* type;
                float textSize;
                const char* justify;
                bool bold;
                bool text;
            };

            const TypeDefaults& defaultsFor (const juce::String& t)
            {
                static const TypeDefaults table[] = {
                    { &types::songTitle,       80.0f, "centre", true,  true  },
                    { &types::partName,        75.0f, "centre", true,  true  },
                    { &types::position,        71.0f, "centre", false, true  },
                    { &types::pulses,          0.0f,  "centre", false, false },
                    { &types::nextPart,        50.0f, "left",   false, true  },
                    { &types::nextSong,        50.0f, "right",  false, true  },
                    { &types::timeline,        0.0f,  "centre", false, false },
                    { &types::setlistPosition, 60.0f, "left",   false, true  },
                    { &types::transportState,  60.0f, "right",  false, true  },
                    { &types::exitButton,      0.0f,  "centre", false, false },
                    { &types::clock,           80.0f, "centre", true,  true  },
                    { &types::countdown,       80.0f, "centre", true,  true  },
                    { &types::setlist,         60.0f, "left",   false, false },
                    { &types::meters,          0.0f,  "centre", false, false },
                    { &types::parameter,       0.0f,  "centre", false, false },
                    { &types::text,            0.0f,  "centre", false, false },
                };

                for (auto& d : table)
                    if (*d.type == t)
                        return d;

                static const TypeDefaults unknown { &types::songTitle, 60.0f, "centre", false, true };
                return unknown;
            }
        }

        juce::StringArray allTypes()
        {
            return { types::songTitle, types::partName, types::position, types::pulses, types::nextPart,
                     types::nextSong, types::timeline, types::setlistPosition, types::transportState, types::exitButton,
                     types::clock, types::countdown, types::setlist, types::meters, types::parameter, types::text };
        }

        juce::String typeLabel (const juce::String& t)
        {
            if (t == types::songTitle)       return rc::tr ("Titre de la chanson");
            if (t == types::partName)        return rc::tr ("Partie en cours");
            if (t == types::position)        return rc::tr ("Position, tempo, mesure");
            if (t == types::pulses)          return rc::tr ("Pulsations");
            if (t == types::nextPart)        return rc::tr ("Partie suivante");
            if (t == types::nextSong)        return rc::tr ("Chanson suivante");
            if (t == types::timeline)        return rc::tr ("Timeline des parties");
            if (t == types::setlistPosition) return rc::tr ("Position dans la setlist");
            if (t == types::transportState)  return rc::tr ("Lecture / arrêt");
            if (t == types::exitButton)      return rc::tr ("Bouton « Quitter »");
            if (t == types::clock)           return rc::tr ("Horloge");
            if (t == types::countdown)       return rc::tr ("Décompte");
            if (t == types::setlist)         return rc::tr ("Setlist complète");
            if (t == types::meters)          return rc::tr ("Vumètres");
            if (t == types::parameter)       return rc::tr ("Paramètre");
            if (t == types::text)            return rc::tr ("Texte");
            return t;
        }

        bool isTextType (const juce::String& t)   { return defaultsFor (t).text; }

        juce::ValueTree createWidget (const juce::String& t, float px, float py, float pw, float ph)
        {
            juce::ValueTree widget (WIDGET);
            widget.setProperty (type, t, nullptr);
            widget.setProperty (x, px, nullptr);
            widget.setProperty (y, py, nullptr);
            widget.setProperty (w, pw, nullptr);
            widget.setProperty (h, ph, nullptr);

            juce::ValueTree holder (LIVELAYOUT);
            holder.appendChild (widget, nullptr);
            fillDefaults (holder);
            holder.removeChild (widget, nullptr);
            return widget;
        }

        void fillDefaults (juce::ValueTree& tree)
        {
            auto setIfMissing = [] (juce::ValueTree& t, const juce::Identifier& id, const juce::var& value)
            {
                if (! t.hasProperty (id))
                    t.setProperty (id, value, nullptr);
            };

            setIfMissing (tree, background, juce::String());
            setIfMissing (tree, gridColumns, 48);
            setIfMissing (tree, gridRows, 27);

            for (auto widget : tree)
            {
                if (! widget.hasType (WIDGET))
                    continue;

                auto& d = defaultsFor (widget[type].toString());
                setIfMissing (widget, x, 10.0f);
                setIfMissing (widget, y, 10.0f);
                setIfMissing (widget, w, 30.0f);
                setIfMissing (widget, h, 10.0f);
                setIfMissing (widget, visible, true);
                setIfMissing (widget, colour, juce::String());
                setIfMissing (widget, background, juce::String());
                setIfMissing (widget, border, juce::String());
                setIfMissing (widget, borderWidth, 0.0f);
                setIfMissing (widget, radius, 0.0f);
                setIfMissing (widget, padding, 0.0f);

                // Couleurs des éléments, selon le type (vide : couleur d'origine)
                auto wt = widget[type].toString();
                juce::Array<juce::Identifier> colours;

                if (wt == types::transportState)  colours = { playColour, stopColour };
                if (wt == types::pulses)          colours = { accent };
                if (wt == types::timeline)        colours = { playheadColour, trackColour };
                if (wt == types::nextPart)        colours = { warnColour };
                if (wt == types::countdown)       colours = { warnColour, alertColour };
                if (wt == types::setlist)         colours = { playedColour, progressColour };
                if (wt == types::meters)          colours = { lowColour, midColour, highColour, trackColour };
                if (wt == types::parameter)       colours = { trackColour };

                for (auto& id : colours)
                    setIfMissing (widget, id, juce::String());

                if (d.text)
                {
                    setIfMissing (widget, textSize, d.textSize);
                    setIfMissing (widget, justify, juce::String (d.justify));
                    setIfMissing (widget, bold, d.bold);
                    setIfMissing (widget, italic, false);
                }

                auto t = widget[type].toString();

                if (t == types::clock)
                    setIfMissing (widget, seconds, true);

                if (t == types::countdown)
                {
                    setIfMissing (widget, showButtons, true);
                    setIfMissing (widget, warnMinutes, 5);
                    setIfMissing (widget, alertMinutes, 1);
                    setIfMissing (widget, overtime, true);
                }

                if (t == types::setlist)
                {
                    setIfMissing (widget, rows, 10);
                    setIfMissing (widget, textSize, 60.0f);
                    setIfMissing (widget, bold, false);
                    setIfMissing (widget, numbers, true);
                    setIfMissing (widget, durations, true);
                    setIfMissing (widget, highlight, true);
                    setIfMissing (widget, arrow, false);
                    setIfMissing (widget, progress, false);
                    setIfMissing (widget, accent, juce::String ("ff4fc3f7"));
                }

                if (t == types::text)
                {
                    setIfMissing (widget, text, juce::String ("<b>{{song.title}}</b>\n{{part.name}}"));
                    setIfMissing (widget, fontSize, 64.0f);
                    setIfMissing (widget, font, juce::String());
                    setIfMissing (widget, justify, juce::String ("centre"));
                    setIfMissing (widget, valign, juce::String ("centre"));
                    setIfMissing (widget, bold, false);
                    setIfMissing (widget, italic, false);
                }

                if (t == types::parameter)
                {
                    setIfMissing (widget, node, juce::String());
                    setIfMissing (widget, param, juce::String());
                    setIfMissing (widget, style, juce::String ("knob"));
                    setIfMissing (widget, showLabel, true);
                    setIfMissing (widget, label, juce::String());
                    setIfMissing (widget, showValue, true);
                    setIfMissing (widget, accent, juce::String ("ff4fc3f7"));
                }

                if (t == types::meters)
                {
                    setIfMissing (widget, source, juce::String ("both"));
                    setIfMissing (widget, channels, juce::String());
                    setIfMissing (widget, orientation, juce::String ("vertical"));
                    setIfMissing (widget, labels, true);
                }
            }
        }

        juce::ValueTree createDefault()
        {
            // Proportions de la vue Live d'origine (calculées pour un écran 1920 × 1080)
            juce::ValueTree tree (LIVELAYOUT);
            tree.setProperty (name, rc::tr ("Par défaut"), nullptr);

            auto add = [&tree] (const juce::String& t, float px, float py, float pw, float ph)
            {
                tree.appendChild (createWidget (t, px, py, pw, ph), nullptr);
            };

            add (types::setlistPosition, 1.67f,  2.22f,  48.33f, 5.0f);
            add (types::transportState,  50.0f,  2.22f,  36.87f, 5.0f);
            add (types::songTitle,       1.67f,  7.22f,  96.67f, 15.0f);
            add (types::partName,        1.67f,  22.22f, 96.67f, 10.0f);
            add (types::position,        1.67f,  32.22f, 96.67f, 7.0f);
            add (types::pulses,          1.67f,  39.22f, 96.67f, 6.0f);
            add (types::nextPart,        1.67f,  45.22f, 48.33f, 8.0f);
            add (types::nextSong,        50.0f,  45.22f, 48.33f, 8.0f);
            add (types::timeline,        1.67f,  55.22f, 96.67f, 42.56f);
            add (types::exitButton,      89.58f, 1.11f,  9.79f,  2.78f);

            fillDefaults (tree);
            return tree;
        }

        juce::Colour colourOf (const juce::var& stored, juce::Colour fallback)
        {
            auto text = stored.toString().trim();
            return text.isEmpty() ? fallback : juce::Colour::fromString (text);
        }

        juce::String colourToString (juce::Colour c)   { return c.toString(); }
    }

    //==============================================================================
    namespace
    {
        const char* const activeLayoutKey = "liveLayout";   // nom du fichier, vide : « Par défaut »
    }

    LiveLayoutLibrary::LiveLayoutLibrary()
    {
        builtIn = layout::createDefault();
        refresh();
    }

    LiveLayoutLibrary::~LiveLayoutLibrary()
    {
        flush();

        for (auto& [path, tree] : cache)
            tree.removeListener (this);
    }

    juce::File LiveLayoutLibrary::getFolder()
    {
        return app::layoutsFolder();
    }

    void LiveLayoutLibrary::refresh()
    {
        flush();
        entries.clear();
        entries.push_back ({ juce::File(), rc::tr ("Par défaut") });

        std::vector<Entry> files;

        for (auto& file : getFolder().findChildFiles (juce::File::findFiles, false, filePattern()))
        {
            auto tree = getLayout (file);
            if (! tree.isValid())
                continue;

            auto name = tree[layout::name].toString();
            files.push_back ({ file, name.isNotEmpty() ? name : file.getFileNameWithoutExtension() });
        }

        std::sort (files.begin(), files.end(), [] (const Entry& a, const Entry& b) { return a.name.compareNatural (b.name) < 0; });
        entries.insert (entries.end(), files.begin(), files.end());

        sendChangeMessage();
    }

    juce::ValueTree LiveLayoutLibrary::readFile (const juce::File& file)
    {
        auto xml = juce::parseXML (file);
        if (xml == nullptr)
            return {};

        auto tree = juce::ValueTree::fromXml (*xml);
        if (! tree.hasType (layout::LIVELAYOUT))
            return {};

        layout::fillDefaults (tree);
        return tree;
    }

    bool LiveLayoutLibrary::writeFile (const juce::ValueTree& tree, const juce::File& file) const
    {
        if (getFolder().createDirectory().failed())
            return false;

        auto copy = tree.createCopy();
        copy.setProperty (layout::version, 1, nullptr);

        auto xml = copy.createXml();
        return xml != nullptr && xml->writeTo (file);
    }

    juce::ValueTree LiveLayoutLibrary::getLayout (const juce::File& file)
    {
        if (isBuiltIn (file))
            return builtIn;

        auto key = file.getFullPathName();

        if (auto it = cache.find (key); it != cache.end())
            return it->second;

        auto tree = readFile (file);
        if (! tree.isValid())
            return {};

        if (auto xml = tree.createXml())
            savedXml[key] = xml->toString();

        cache[key] = tree;
        tree.addListener (this);
        return tree;
    }

    void LiveLayoutLibrary::flush()
    {
        stopTimer();

        for (auto& [path, tree] : cache)
        {
            auto xml = tree.createXml();
            if (xml == nullptr)
                continue;

            auto text = xml->toString();
            if (savedXml[path] == text)
                continue;

            if (writeFile (tree, juce::File (path)))
                savedXml[path] = text;
        }
    }

    juce::File LiveLayoutLibrary::getActiveFile() const
    {
        auto* s = app::settings();
        auto fileName = s != nullptr ? s->getValue (activeLayoutKey) : juce::String();

        if (fileName.isEmpty())
            return {};

        auto file = getFolder().getChildFile (fileName);
        return file.existsAsFile() ? file : juce::File();
    }

    void LiveLayoutLibrary::setActive (const juce::File& file)
    {
        if (auto* s = app::settings())
        {
            if (isBuiltIn (file))
                s->removeValue (activeLayoutKey);
            else
                s->setValue (activeLayoutKey, file.getFileName());

            s->saveIfNeeded();
        }

        sendChangeMessage();
    }

    void LiveLayoutLibrary::selectNext()
    {
        if (entries.empty())
            return;

        auto active = getActiveFile();
        size_t index = 0;

        for (size_t i = 0; i < entries.size(); ++i)
            if (entries[i].file == active)
                index = i;

        setActive (entries[(index + 1) % entries.size()].file);
    }

    juce::File LiveLayoutLibrary::uniqueFileFor (const juce::String& name, const juce::File& except) const
    {
        auto base = juce::File::createLegalFileName (name.trim());
        if (base.isEmpty())
            base = "Layout";

        auto folder = getFolder();
        auto file = folder.getChildFile (base + fileExtension);

        for (int i = 2; file.exists() && file != except; ++i)
            file = folder.getChildFile (base + "_" + juce::String (i).paddedLeft ('0', 3) + fileExtension);

        return file;
    }

    juce::File LiveLayoutLibrary::create (const juce::String& name, const juce::ValueTree& content)
    {
        auto tree = content.isValid() ? content.createCopy() : layout::createDefault();
        tree.setProperty (layout::name, name.trim(), nullptr);
        layout::fillDefaults (tree);

        auto file = uniqueFileFor (name);
        if (! writeFile (tree, file))
            return {};

        refresh();
        return file;
    }

    juce::File LiveLayoutLibrary::rename (const juce::File& file, const juce::String& newName)
    {
        if (isBuiltIn (file) || newName.trim().isEmpty())
            return {};

        auto wasActive = getActiveFile() == file;
        auto tree = getLayout (file);
        if (! tree.isValid())
            return {};

        flush();

        auto copy = tree.createCopy();
        copy.setProperty (layout::name, newName.trim(), nullptr);

        auto target = uniqueFileFor (newName, file);
        if (! writeFile (copy, target))
            return {};

        if (target != file)
        {
            tree.removeListener (this);
            cache.erase (file.getFullPathName());
            savedXml.erase (file.getFullPathName());
            file.deleteFile();
        }
        else
        {
            tree.setProperty (layout::name, newName.trim(), nullptr);   // même fichier : mis à jour en mémoire
            flush();
        }

        if (wasActive)
            setActive (target);

        refresh();
        return target;
    }

    bool LiveLayoutLibrary::remove (const juce::File& file)
    {
        if (isBuiltIn (file))
            return false;

        flush();

        if (auto it = cache.find (file.getFullPathName()); it != cache.end())
        {
            it->second.removeListener (this);
            cache.erase (it);
        }

        savedXml.erase (file.getFullPathName());

        if (getActiveFile() == file)
            setActive ({});

        // Corbeille plutôt que suppression définitive, quand le système le permet
        auto ok = file.moveToTrash() || file.deleteFile();
        refresh();
        return ok;
    }

    bool LiveLayoutLibrary::exportTo (const juce::File& layoutFile, const juce::File& destination)
    {
        auto tree = getLayout (layoutFile);
        return tree.isValid() && writeFile (tree, destination.withFileExtension (fileExtension));
    }

    juce::File LiveLayoutLibrary::importFrom (const juce::File& source)
    {
        auto tree = readFile (source);
        if (! tree.isValid())
            return {};

        auto name = tree[layout::name].toString();
        return create (name.isNotEmpty() ? name : source.getFileNameWithoutExtension(), tree);
    }
}
