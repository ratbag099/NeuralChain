#include "Presets/PresetLibrary.h"

PresetLibrary::PresetLibrary (File directory) : dir (std::move (directory))
{
    dir.createDirectory();
    rescan();
}

File PresetLibrary::fileFor (int index) const
{
    return dir.getChildFile ("B" + String (bankOf (index) + 1).paddedLeft ('0', 2) + "-" + slotLetter (index) + ".nchain");
}

String PresetLibrary::locationText (int index)
{
    return "BANK " + String (bankOf (index) + 1).paddedLeft ('0', 2) + String (CharPointer_UTF8 (" \xc2\xb7 PRESET ")) + slotLetter (index);
}

String PresetLibrary::shortLocation (int index)
{
    return String (bankOf (index) + 1).paddedLeft ('0', 2) + slotLetter (index);
}

void PresetLibrary::rescan()
{
    for (int i = 0; i < numPresets; ++i)
    {
        const auto f = fileFor (i);
        present[(size_t) i] = f.existsAsFile();
        names[(size_t) i] = {};

        if (present[(size_t) i])
        {
            // the name is an attribute of the root element: read only the start of the file
            FileInputStream in (f);
            const auto head = in.readString().substring (0, 600);
            auto name = head.fromFirstOccurrenceOf ("name=\"", false, false).upToFirstOccurrenceOf ("\"", false, false);
            if (name.isEmpty())
                if (auto xml = parseXML (f))
                    name = xml->getStringAttribute ("name");
            name = name.replace ("&quot;", "\"").replace ("&apos;", "'").replace ("&lt;", "<").replace ("&gt;", ">").replace ("&amp;", "&");
            names[(size_t) i] = name.isNotEmpty() ? name : String ("Untitled");
        }
    }
}

bool PresetLibrary::exists (int index) const
{
    return isPositiveAndBelow (index, numPresets) && present[(size_t) index];
}

String PresetLibrary::nameOf (int index) const
{
    return isPositiveAndBelow (index, numPresets) ? names[(size_t) index] : String();
}

bool PresetLibrary::save (const ChainEngine& engine, int index, const String& name)
{
    if (! isPositiveAndBelow (index, numPresets) || engine.isLoading())
        return false;

    auto xml = engine.createXml();
    xml->setAttribute ("name", name);

    // keep "name" first so rescan() finds it without parsing the whole file
    XmlElement root ("NeuralChain");
    root.setAttribute ("name", name);
    for (int i = 0; i < xml->getNumAttributes(); ++i)
        if (xml->getAttributeName (i) != "name")
            root.setAttribute (xml->getAttributeName (i), xml->getAttributeValue (i));
    for (auto* c : xml->getChildIterator())
        root.addChildElement (new XmlElement (*c));

    if (! fileFor (index).replaceWithText (root.toString()))
        return false;

    present[(size_t) index] = true;
    names[(size_t) index] = name;
    return true;
}

String PresetLibrary::load (ChainEngine& engine, int index, String& nameOut)
{
    if (! exists (index))
        return "empty";

    auto xml = parseXML (fileFor (index));
    if (xml == nullptr || xml->getTagName() != "NeuralChain")
        return "Preset " + shortLocation (index) + " could not be read";

    nameOut = xml->getStringAttribute ("name", "Untitled");
    return engine.loadFromXml (*xml);
}

bool PresetLibrary::remove (int index)
{
    if (! exists (index))
        return false;

    auto file = fileFor (index);
    if (! file.moveToTrash() && ! file.deleteFile())
        return false;

    present[(size_t) index] = false;
    names[(size_t) index] = {};
    return true;
}

bool PresetLibrary::copy (int from, int to)
{
    if (! exists (from) || ! isPositiveAndBelow (to, numPresets) || from == to)
        return false;

    if (! fileFor (from).copyFileTo (fileFor (to)))
        return false;

    present[(size_t) to] = true;
    names[(size_t) to] = names[(size_t) from];
    return true;
}
