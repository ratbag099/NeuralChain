#include "Presets/Setlists.h"
#include "Presets/PresetLibrary.h"

Setlists::Setlists (File xmlFile) : file (std::move (xmlFile))
{
    load();
}

void Setlists::load()
{
    lists.clear();
    active = 0;
    position = -1;

    if (auto xml = parseXML (file))
    {
        for (auto* e : xml->getChildWithTagNameIterator ("Setlist"))
        {
            Setlist s;
            s.name = e->getStringAttribute ("name", "Setlist");
            for (auto* song : e->getChildWithTagNameIterator ("Song"))
            {
                const int slot = song->getIntAttribute ("preset", -1);
                if (isPositiveAndBelow (slot, PresetLibrary::numPresets))
                    s.songs.push_back (slot);
            }
            lists.push_back (std::move (s));
        }
        active = xml->getIntAttribute ("active", 0);
        position = xml->getIntAttribute ("position", -1);
    }

    if (lists.empty())
        lists.push_back ({ "Setlist 1", {} });

    active = jlimit (0, (int) lists.size() - 1, active);
    if (! isPositiveAndBelow (position, getNumSongs()))
        position = -1;
}

bool Setlists::save() const
{
    XmlElement xml ("Setlists");
    xml.setAttribute ("version", 1);
    xml.setAttribute ("active", active);
    xml.setAttribute ("position", position);
    for (auto& s : lists)
    {
        auto* e = xml.createNewChildElement ("Setlist");
        e->setAttribute ("name", s.name);
        for (auto slot : s.songs)
            e->createNewChildElement ("Song")->setAttribute ("preset", slot);
    }

    file.getParentDirectory().createDirectory();
    return xml.writeTo (file);
}

void Setlists::changed()
{
    if (! save())
        Logger::writeToLog ("Could not save " + file.getFullPathName());
    if (onChange)
        onChange();
}

void Setlists::setActive (int i)
{
    i = jlimit (0, (int) lists.size() - 1, i);
    if (i == active)
        return;
    active = i;
    position = -1;
    changed();
}

int Setlists::addSetlist (const String& name)
{
    lists.push_back ({ name.trim().isNotEmpty() ? name.trim() : "Setlist " + String ((int) lists.size() + 1), {} });
    active = (int) lists.size() - 1;
    position = -1;
    changed();
    return active;
}

void Setlists::removeSetlist (int i)
{
    if (! isPositiveAndBelow (i, (int) lists.size()))
        return;

    if (lists.size() == 1)
        lists[0].songs.clear();
    else
        lists.erase (lists.begin() + i);

    if (active >= (int) lists.size() || active == i)
        position = -1;
    active = jlimit (0, (int) lists.size() - 1, active > i ? active - 1 : active);
    changed();
}

void Setlists::renameSetlist (int i, const String& name)
{
    if (! isPositiveAndBelow (i, (int) lists.size()) || name.trim().isEmpty())
        return;
    lists[(size_t) i].name = name.trim();
    changed();
}

int Setlists::getSong (int pos) const
{
    const auto& songs = getActive().songs;
    return isPositiveAndBelow (pos, (int) songs.size()) ? songs[(size_t) pos] : -1;
}

void Setlists::addSong (int presetSlot, int atPos)
{
    if (! isPositiveAndBelow (presetSlot, PresetLibrary::numPresets))
        return;

    auto& songs = lists[(size_t) active].songs;
    if (isPositiveAndBelow (atPos, (int) songs.size() + 1))
    {
        songs.insert (songs.begin() + atPos, presetSlot);
        if (position >= atPos)
            ++position;
    }
    else
    {
        songs.push_back (presetSlot);
    }
    changed();
}

void Setlists::removeSong (int pos)
{
    auto& songs = lists[(size_t) active].songs;
    if (! isPositiveAndBelow (pos, (int) songs.size()))
        return;

    songs.erase (songs.begin() + pos);
    if (position == pos)
        position = -1;
    else if (position > pos)
        --position;
    changed();
}

void Setlists::moveSong (int pos, int delta)
{
    auto& songs = lists[(size_t) active].songs;
    const int to = pos + delta;
    if (! isPositiveAndBelow (pos, (int) songs.size()) || ! isPositiveAndBelow (to, (int) songs.size()))
        return;

    std::swap (songs[(size_t) pos], songs[(size_t) to]);
    if (position == pos)
        position = to;
    else if (position == to)
        position = pos;
    changed();
}

void Setlists::setPosition (int pos)
{
    pos = isPositiveAndBelow (pos, getNumSongs()) ? pos : -1;
    if (pos == position)
        return;
    position = pos;
    changed();
}
