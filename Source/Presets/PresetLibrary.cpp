#include "Presets/PresetLibrary.h"
#include "Presets/ChainFile.h"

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
        tags[(size_t) i] = {};

        if (present[(size_t) i])
        {
            // the name is an attribute of the root element: read only the start of the file
            FileInputStream in (f);
            const auto head = in.readString().substring (0, 4000);
            auto name = head.fromFirstOccurrenceOf ("name=\"", false, false).upToFirstOccurrenceOf ("\"", false, false);
            if (name.isEmpty())
                if (auto xml = parseXML (f))
                    name = xml->getStringAttribute ("name");
            // JUCE writes accents and the like as &#233; - let its own parser read the text back
            auto unescape = [] (const String& t) -> String
            {
                if (t.containsChar ('&'))
                    if (auto xml = parseXML ("<t v=\"" + t + "\"/>"))
                        return xml->getStringAttribute ("v");
                return t;
            };
            name = unescape (name);
            names[(size_t) i] = name.isNotEmpty() ? name : String ("Untitled");
            if (head.contains (" tags=\""))
                tags[(size_t) i] = parseTags (unescape (head.fromFirstOccurrenceOf (" tags=\"", false, false).upToFirstOccurrenceOf ("\"", false, false)));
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

    return saveXml (*engine.createXml(), index, name);
}

bool PresetLibrary::saveXml (const XmlElement& chain, int index, const String& name)
{
    if (! isPositiveAndBelow (index, numPresets))
        return false;

    auto xml = std::make_unique<XmlElement> (chain);
    xml->setAttribute ("name", name);

    // keep "name" first so rescan() finds it without parsing the whole file
    XmlElement root ("NeuralChain");
    root.setAttribute ("name", name);
    if (! tags[(size_t) index].isEmpty())
        root.setAttribute ("tags", tags[(size_t) index].joinIntoString (","));
    for (int i = 0; i < xml->getNumAttributes(); ++i)
        if (xml->getAttributeName (i) != "name" && xml->getAttributeName (i) != "tags")
            root.setAttribute (xml->getAttributeName (i), xml->getAttributeValue (i));
    for (auto* c : xml->getChildIterator())
        root.addChildElement (new XmlElement (*c));

    if (! ChainFile::writeXml (root, fileFor (index)))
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
    tags[(size_t) index] = {};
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
    tags[(size_t) to] = tags[(size_t) from];
    return true;
}

StringArray PresetLibrary::parseTags (const String& text)
{
    StringArray out;
    for (auto t : StringArray::fromTokens (text, ",", ""))
    {
        t = t.trim().toLowerCase().removeCharacters ("\"<>&");
        if (t.isNotEmpty())
            out.addIfNotAlreadyThere (t);
    }
    return out;
}

StringArray PresetLibrary::tagsOf (int index) const
{
    return isPositiveAndBelow (index, numPresets) ? tags[(size_t) index] : StringArray();
}

bool PresetLibrary::setTags (int index, const StringArray& t)
{
    if (! exists (index))
        return false;

    auto xml = parseXML (fileFor (index));
    if (xml == nullptr)
        return false;

    // name first, tags second: rescan() reads both from the start of the file
    XmlElement root ("NeuralChain");
    root.setAttribute ("name", xml->getStringAttribute ("name", names[(size_t) index]));
    if (! t.isEmpty())
        root.setAttribute ("tags", t.joinIntoString (","));
    for (int i = 0; i < xml->getNumAttributes(); ++i)
        if (xml->getAttributeName (i) != "name" && xml->getAttributeName (i) != "tags")
            root.setAttribute (xml->getAttributeName (i), xml->getAttributeValue (i));
    for (auto* c : xml->getChildIterator())
        root.addChildElement (new XmlElement (*c));

    if (! ChainFile::writeXml (root, fileFor (index)))
        return false;
    tags[(size_t) index] = t;
    return true;
}

StringArray PresetLibrary::allTags() const
{
    StringArray out;
    for (int i = 0; i < numPresets; ++i)
        if (present[(size_t) i])
            for (auto& t : tags[(size_t) i])
                out.addIfNotAlreadyThere (t);
    out.sort (true);
    return out;
}

bool PresetLibrary::matches (int index, const String& text, const String& tag) const
{
    if (! exists (index))
        return false;
    const auto& t = tags[(size_t) index];
    if (tag.isNotEmpty() && ! t.contains (tag))
        return false;
    const auto q = text.trim();
    if (q.isEmpty())
        return true;
    if (names[(size_t) index].containsIgnoreCase (q))
        return true;
    for (auto& x : t)
        if (x.containsIgnoreCase (q))
            return true;
    return false;
}

bool PresetLibrary::move (int from, int to)
{
    if (! exists (from) || ! isPositiveAndBelow (to, numPresets) || from == to)
        return false;

    // the one it replaces goes to the recycle bin; a copy stays until the move has worked
    const auto target = fileFor (to);
    const bool replaces = exists (to);
    const auto oldName = names[(size_t) to];
    const auto oldTags = tags[(size_t) to];
    const auto backup = replaces ? target.getSiblingFile (target.getFileName() + ".backup").getNonexistentSibling() : File();

    if (replaces)
    {
        if (! target.copyFileTo (backup) || ! backup.hasIdenticalContentTo (target) || ! remove (to))
        {
            backup.deleteFile();
            return false;
        }
    }

    if (! fileFor (from).moveFileTo (target))
    {
        if (replaces && backup.moveFileTo (target))
        {
            present[(size_t) to] = true;
            names[(size_t) to] = oldName;
            tags[(size_t) to] = oldTags;
        }
        return false;
    }

    if (replaces)
        backup.deleteFile();

    present[(size_t) to] = true;
    names[(size_t) to] = names[(size_t) from];
    tags[(size_t) to] = tags[(size_t) from];
    present[(size_t) from] = false;
    names[(size_t) from] = {};
    tags[(size_t) from] = {};
    return true;
}
