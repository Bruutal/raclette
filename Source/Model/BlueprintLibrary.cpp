#include "BlueprintLibrary.h"
#include "Identifiers.h"
#include <algorithm>
#include "../App/AppInfo.h"

namespace ls
{
    namespace
    {
        const juce::Identifier formatVersion ("blueprintVersion");
    }

    BlueprintLibrary::BlueprintLibrary()
    {
        refresh();
    }

    juce::File BlueprintLibrary::getFolder()
    {
        // Réglable dans Fichier › Préférences (par défaut : dossier de données de l'application)
        return app::blueprintsFolder();
    }

    void BlueprintLibrary::refresh()
    {
        blueprints.clear();

        for (auto& file : getFolder().findChildFiles (juce::File::findFiles, false, juce::String ("*") + fileExtension))
        {
            auto tree = load (file);
            if (! tree.isValid())
                continue;

            Blueprint b;
            b.file = file;
            b.name = tree[ids::name].toString();
            if (b.name.isEmpty())
                b.name = file.getFileNameWithoutExtension();

            b.numNodes = tree.getChildWithName (ids::NODES).getNumChildren();
            b.numConnections = tree.getChildWithName (ids::CONNECTIONS).getNumChildren();
            b.modified = file.getLastModificationTime();
            blueprints.push_back (b);
        }

        std::sort (blueprints.begin(), blueprints.end(), [] (const Blueprint& a, const Blueprint& b)
        {
            return a.name.compareNatural (b.name) < 0;
        });

        sendChangeMessage();
    }

    juce::ValueTree BlueprintLibrary::load (const juce::File& file) const
    {
        auto xml = juce::parseXML (file);
        if (xml == nullptr)
            return {};

        auto tree = juce::ValueTree::fromXml (*xml);
        return tree.hasType (ids::BLUEPRINT) ? tree : juce::ValueTree();
    }

    juce::File BlueprintLibrary::uniqueFileFor (const juce::String& name, const juce::File& except) const
    {
        auto base = juce::File::createLegalFileName (name.trim());
        if (base.isEmpty())
            base = "Blueprint";

        auto folder = getFolder();
        auto file = folder.getChildFile (base + fileExtension);

        for (int i = 2; file.exists() && file != except; ++i)
            file = folder.getChildFile (base + "_" + juce::String (i).paddedLeft ('0', 3) + fileExtension);

        return file;
    }

    bool BlueprintLibrary::save (const juce::String& name, const juce::ValueTree& content)
    {
        if (! content.isValid() || content.getChildWithName (ids::NODES).getNumChildren() == 0)
            return false;

        if (getFolder().createDirectory().failed())
            return false;

        auto tree = content.createCopy();
        tree.setProperty (ids::name, name.trim(), nullptr);
        tree.setProperty (formatVersion, 1, nullptr);

        auto xml = tree.createXml();
        auto ok = xml != nullptr && xml->writeTo (uniqueFileFor (name));

        refresh();
        return ok;
    }

    bool BlueprintLibrary::rename (const juce::File& file, const juce::String& newName)
    {
        auto tree = load (file);
        if (! tree.isValid() || newName.trim().isEmpty())
            return false;

        tree.setProperty (ids::name, newName.trim(), nullptr);

        auto target = uniqueFileFor (newName, file);
        auto xml = tree.createXml();
        auto ok = xml != nullptr && xml->writeTo (target);

        if (ok && target != file)
            file.deleteFile();

        refresh();
        return ok;
    }

    bool BlueprintLibrary::remove (const juce::File& file)
    {
        // Corbeille plutôt que suppression définitive, quand le système le permet
        auto ok = file.moveToTrash() || file.deleteFile();
        refresh();
        return ok;
    }
}
