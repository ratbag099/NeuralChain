#pragma once
#include "Common.h"

/** Setlists: named, ordered lists of presets (slots of the preset library) for a gig. One setlist is active; the
    SETLIST footswitch mode steps through its songs. Saved as setlists.xml next to the presets folder.

    A song is a preset slot (0 .. PresetLibrary::numPresets - 1). The same preset may appear more than once. */
class Setlists
{
public:
    struct Setlist
    {
        String name;
        std::vector<int> songs;   // preset slots, in playing order
    };

    explicit Setlists (File xmlFile);

    void load();
    bool save() const;

    int getNumSetlists() const noexcept               { return (int) lists.size(); }
    const Setlist& getSetlist (int i) const           { return lists[(size_t) jlimit (0, (int) lists.size() - 1, i)]; }
    int getActiveIndex() const noexcept               { return active; }
    void setActive (int i);
    const Setlist& getActive() const                  { return getSetlist (active); }

    int addSetlist (const String& name);              // returns its index (it becomes the active one)
    void removeSetlist (int i);                       // the last setlist is never removed, only emptied
    void renameSetlist (int i, const String& name);

    // songs of the active setlist
    int getNumSongs() const noexcept                  { return (int) getActive().songs.size(); }
    int getSong (int pos) const;                      // preset slot, -1 when out of range
    void addSong (int presetSlot, int atPos = -1);    // -1 = at the end
    void removeSong (int pos);
    void moveSong (int pos, int delta);

    /** The song being played (position in the active setlist), -1 when none. */
    int getPosition() const noexcept                  { return position; }
    void setPosition (int pos);

    /** Called (message thread) after any change. */
    std::function<void()> onChange;

private:
    void changed();

    File file;
    std::vector<Setlist> lists;
    int active = 0;
    int position = -1;
};
