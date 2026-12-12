#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"

/** 128 presets in 32 banks of 4 (A-D) - the layout of a MIDI controller's patch mode: program change N selects
    bank N / 4, preset N % 4. Each preset is a .nchain file in %APPDATA%\NeuralChain\presets (B03-B.nchain). */
class PresetLibrary
{
public:
    static constexpr int numBanks = 32, perBank = 4, numPresets = numBanks * perBank;

    explicit PresetLibrary (File directory);

    void rescan();
    bool exists (int index) const;
    String nameOf (int index) const;                 // "" for an empty slot
    File fileFor (int index) const;

    static int bankOf (int index)                    { return index / perBank; }
    static int slotOf (int index)                    { return index % perBank; }
    static String slotLetter (int index)             { return String::charToString ((juce_wchar) ('A' + slotOf (index))); }
    static String locationText (int index);          // "BANK 03 · PRESET B"
    static String shortLocation (int index);         // "03B"

    bool save (const ChainEngine&, int index, const String& name);
    /** Saves a chain made by ChainEngine::createXml (A/B: the edits that are not on the engine right now). */
    bool saveXml (const XmlElement& chain, int index, const String& name);
    /** Empty string on success. An empty slot is not an error: returns "empty". */
    String load (ChainEngine&, int index, String& nameOut);
    bool remove (int index);
    bool copy (int from, int to);
    /** Moves a preset to another slot; a preset already there goes to the recycle bin first. */
    bool move (int from, int to);

    /** Tags ("lead", "clean", "high gain" ...), kept in the preset file. */
    StringArray tagsOf (int index) const;
    bool setTags (int index, const StringArray&);
    /** Every tag used by a preset, sorted. */
    StringArray allTags() const;
    /** Name or a tag contains the text (any case), and the preset has the tag (if one is given). */
    bool matches (int index, const String& text, const String& tag) const;
    static StringArray parseTags (const String&);

    const File& getDirectory() const noexcept        { return dir; }

private:
    File dir;
    std::array<String, numPresets> names;
    std::array<StringArray, numPresets> tags;
    std::array<bool, numPresets> present {};
};
