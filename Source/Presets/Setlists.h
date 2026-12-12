#pragma once
#include "Common.h"

/** Setlists for a gig: a setlist is a list of songs, a song has a name and up to four presets (the parts that need
    a different rig - intro, verse, solo ...; parts that only change pedals are better as scenes of one preset).
    One setlist is active; the SETLIST footswitch mode plays it: switches 1-4 = the presets of the current song,
    5 / 6 = previous / next song. Saved as setlists.xml next to the presets folder.

    A preset is a slot of the preset library (0 .. PresetLibrary::numPresets - 1). */
class Setlists
{
public:
    static constexpr int maxPresetsPerSong = 4;

    struct Song
    {
        String name;                 // "" = shown as its first preset's name
        std::vector<int> presets;    // preset slots, at most maxPresetsPerSong
    };

    struct Setlist
    {
        String name;
        std::vector<Song> songs;
    };

    explicit Setlists (File xmlFile);

    void load();
    bool save() const;

    // setlists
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
    const Song* getSong (int pos) const;              // nullptr when out of range
    int addSong (const String& name, int atPos = -1); // -1 = at the end; returns its position
    void removeSong (int pos);
    void moveSong (int pos, int delta);
    void renameSong (int pos, const String& name);

    // presets of a song
    bool addPreset (int song, int presetSlot);        // false if the song is full (or out of range)
    void removePreset (int song, int index);
    void movePreset (int song, int index, int delta);
    /** Preset 'index' of the song (-1 when there is none). */
    int getPreset (int song, int index) const;

    /** A preset moved to another slot (replacing any there): every song follows it. */
    void presetMoved (int from, int to);

    /** The song being played (position in the active setlist), -1 when none. */
    int getPosition() const noexcept                  { return position; }
    void setPosition (int pos);

    /** Called (message thread) after any change. */
    std::function<void()> onChange;

private:
    void changed();
    Song* songAt (int pos);

    File file;
    std::vector<Setlist> lists;
    int active = 0;
    int position = -1;
};
