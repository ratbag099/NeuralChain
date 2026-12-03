#pragma once
#include "Common.h"
#include "Audio/SlotProcessor.h"

/** Shows every parameter of the selected plugin: grouped by the plugin's own parameter groups
    (or by name prefix for flat lists), searchable, with the value shown as text ("-6.2 dB"). */
class ParameterPanel final : public Component,
                             private Timer
{
public:
    ParameterPanel();
    ~ParameterPanel() override;

    /** Pass nullptr to clear. The slot must outlive its use here: clear before it is destroyed. */
    void setSlot (SlotProcessor* newSlot);
    SlotProcessor* getSlot() const noexcept     { return slot; }

    void focusSearch()                          { searchBox.grabKeyboardFocus(); }

    std::function<void()> onToggleGui;

    void resized() override;
    void paint (Graphics&) override;

private:
    class ParamRow;
    class Content;

    void timerCallback() override;

    SlotProcessor* slot = nullptr;

    Label titleLabel, statusLabel;
    TextButton guiButton { "Plugin GUI" };
    TextEditor searchBox;
    Viewport viewport;
    std::unique_ptr<Content> content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ParameterPanel)
};
