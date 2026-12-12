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
            for (auto* songXml : e->getChildWithTagNameIterator ("Song"))
            {
                Song song;
                song.name = songXml->getStringAttribute ("name");

                // 0.12.0 wrote one preset per song entry (<Song preset="N"/>): it becomes a song with that preset
                if (songXml->hasAttribute ("preset"))
                {
                    const int slot = songXml->getIntAttribute ("preset", -1);
                    if (isPositiveAndBelow (slot, PresetLibrary::numPresets))
                        song.presets.push_back (slot);
                }

                for (auto* p : songXml->getChildWithTagNameIterator ("Preset"))
                {
                    const int slot = p->getIntAttribute ("slot", -1);
                    if (isPositiveAndBelow (slot, PresetLibrary::numPresets) && (int) song.presets.size() < maxPresetsPerSong)
                        song.presets.push_back (slot);
                }

                if (song.name.isNotEmpty() || ! song.presets.empty())
                    s.songs.push_back (std::move (song));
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
    xml.setAttribute ("version", 2);
    xml.setAttribute ("active", active);
    xml.setAttribute ("position", position);
    for (auto& s : lists)
    {
        auto* e = xml.createNewChildElement ("Setlist");
        e->setAttribute ("name", s.name);
        for (auto& song : s.songs)
        {
            auto* songXml = e->createNewChildElement ("Song");
            songXml->setAttribute ("name", song.name);
            for (auto slot : song.presets)
                songXml->createNewChildElement ("Preset")->setAttribute ("slot", slot);
        }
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

//==============================================================================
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

//==============================================================================
Setlists::Song* Setlists::songAt (int pos)
{
    auto& songs = lists[(size_t) active].songs;
    return isPositiveAndBelow (pos, (int) songs.size()) ? &songs[(size_t) pos] : nullptr;
}

const Setlists::Song* Setlists::getSong (int pos) const
{
    const auto& songs = getActive().songs;
    return isPositiveAndBelow (pos, (int) songs.size()) ? &songs[(size_t) pos] : nullptr;
}

int Setlists::addSong (const String& name, int atPos)
{
    auto& songs = lists[(size_t) active].songs;
    Song song;
    song.name = name.trim();

    if (! isPositiveAndBelow (atPos, (int) songs.size() + 1))
        atPos = (int) songs.size();

    songs.insert (songs.begin() + atPos, std::move (song));
    if (position >= atPos)
        ++position;
    changed();
    return atPos;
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

void Setlists::renameSong (int pos, const String& name)
{
    if (auto* s = songAt (pos))
    {
        s->name = name.trim();
        changed();
    }
}

//==============================================================================
bool Setlists::addPreset (int song, int presetSlot)
{
    auto* s = songAt (song);
    if (s == nullptr || ! isPositiveAndBelow (presetSlot, PresetLibrary::numPresets) || (int) s->presets.size() >= maxPresetsPerSong)
        return false;

    s->presets.push_back (presetSlot);
    changed();
    return true;
}

void Setlists::removePreset (int song, int index)
{
    auto* s = songAt (song);
    if (s == nullptr || ! isPositiveAndBelow (index, (int) s->presets.size()))
        return;

    s->presets.erase (s->presets.begin() + index);
    changed();
}

void Setlists::movePreset (int song, int index, int delta)
{
    auto* s = songAt (song);
    const int to = index + delta;
    if (s == nullptr || ! isPositiveAndBelow (index, (int) s->presets.size()) || ! isPositiveAndBelow (to, (int) s->presets.size()))
        return;

    std::swap (s->presets[(size_t) index], s->presets[(size_t) to]);
    changed();
}

int Setlists::getPreset (int song, int index) const
{
    const auto* s = getSong (song);
    return s != nullptr && isPositiveAndBelow (index, (int) s->presets.size()) ? s->presets[(size_t) index] : -1;
}

void Setlists::setPosition (int pos)
{
    pos = isPositiveAndBelow (pos, getNumSongs()) ? pos : -1;
    if (pos == position)
        return;
    position = pos;
    changed();
}

void Setlists::presetMoved (int from, int to)
{
    // songs follow the moved preset; the one it replaced is gone from them
    bool any = false;
    for (auto& list : lists)
        for (auto& song : list.songs)
        {
            auto& p = song.presets;
            const auto before = p.size();
            p.erase (std::remove (p.begin(), p.end(), to), p.end());
            any |= p.size() != before;
            for (auto& slot : p)
                if (slot == from)
                {
                    slot = to;
                    any = true;
                }
        }

    if (any)
        changed();
}
