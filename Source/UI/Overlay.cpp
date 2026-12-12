#include "UI/Overlay.h"

namespace
{
    /** The component the overlay is added to: the app view (the scaled design surface) when there is one above the
        anchor, otherwise the window's top component. */
    Component* hostFor (Component& anchor)
    {
        Component* last = &anchor;
        for (auto* c = anchor.getParentComponent(); c != nullptr; c = c->getParentComponent())
        {
            if (c->getComponentID() == "appview")
                return c;
            last = c;
        }
        return last;
    }

    class OverlayCard final : public Component,
                              private ComponentListener
    {
    public:
        OverlayCard (Component& hostIn, std::unique_ptr<Component> contentIn, const String& titleIn)
            : host (&hostIn), content (std::move (contentIn)), title (titleIn)
        {
            setWantsKeyboardFocus (true);
            addAndMakeVisible (*content);

            if (title.isNotEmpty())
            {
                closeButton.setFontSize (18.0f);
                closeButton.onClick = [this] { close(); };
                addAndMakeVisible (closeButton);
            }

            host->addAndMakeVisible (this);
            host->addComponentListener (this);
            setBounds (host->getLocalBounds());
            toFront (true);
        }

        ~OverlayCard() override
        {
            if (host != nullptr)
                host->removeComponentListener (this);
        }

        Component* getContent() const noexcept    { return content.get(); }

        void close()
        {
            setVisible (false);
            MessageManager::callAsync ([safe = SafePointer<OverlayCard> (this)]
            {
                if (safe != nullptr)
                    delete safe.getComponent();
            });
        }

        void paint (Graphics& g) override
        {
            g.fillAll (Colours::black.withAlpha (0.6f));

            const auto card = cardArea().toFloat();
            g.setColour (Theme::panel);
            g.fillRoundedRectangle (card, 20.0f);
            g.setColour (Theme::outline.brighter (0.25f));
            g.drawRoundedRectangle (card.reduced (0.5f), 20.0f, 1.5f);

            if (title.isNotEmpty())
                drawFittedLine (g, title, card.reduced (24.0f, 0.0f).withHeight (68.0f).withTrimmedRight (140.0f),
                                Justification::centredLeft, Theme::font (22.0f, true), Theme::text);
        }

        void resized() override
        {
            auto card = cardArea();
            if (title.isNotEmpty())
            {
                closeButton.setBounds (card.removeFromTop (68).removeFromRight (140).reduced (10, 6));
            }
            content->setBounds (card.reduced (pad, 0).withTrimmedBottom (pad).withTrimmedTop (title.isNotEmpty() ? 0 : pad));
        }

        void mouseUp (const MouseEvent& e) override
        {
            if (e.mouseWasClicked() && ! cardArea().contains (e.getPosition()))
                close();
        }

        bool keyPressed (const KeyPress& k) override
        {
            if (k == KeyPress::escapeKey)
            {
                close();
                return true;
            }
            return false;
        }

    private:
        static constexpr int pad = 20;

        Rectangle<int> cardArea() const
        {
            const int w = content->getWidth() + 2 * pad;
            const int h = content->getHeight() + pad + (title.isNotEmpty() ? 68 : pad);
            return Rectangle<int> (w, h).withCentre (getLocalBounds().getCentre());
        }

        void componentMovedOrResized (Component& c, bool, bool wasResized) override
        {
            if (wasResized && &c == host.get())
                setBounds (host->getLocalBounds());
        }

        WeakReference<Component> host;
        std::unique_ptr<Component> content;
        String title;
        BarButton closeButton { "CLOSE" };
    };

    /** The text question. */
    class PromptBox final : public Component
    {
    public:
        PromptBox (const String& messageIn, const String& initial, int maxLength, bool allowEmptyIn,
                   std::function<void (const String&)> okFn)
            : message (messageIn), allowEmpty (allowEmptyIn), onOk (std::move (okFn))
        {
            editor.setFont (Theme::font (32.0f, true));
            editor.setColour (TextEditor::backgroundColourId, Colours::black);
            editor.setColour (TextEditor::outlineColourId, Theme::accent);
            editor.setColour (TextEditor::focusedOutlineColourId, Theme::accent);
            editor.setColour (TextEditor::textColourId, Theme::text);
            editor.setColour (CaretComponent::caretColourId, Theme::accent);
            editor.setColour (TextEditor::highlightColourId, Theme::accent.withAlpha (0.35f));
            editor.setIndents (16, 0);
            editor.setJustification (Justification::centredLeft);
            editor.setInputRestrictions (maxLength);
            editor.setSelectAllWhenFocused (true);
            editor.setText (initial, false);
            editor.onReturnKey = [this] { accept(); };
            editor.onEscapeKey = [this] { AppOverlay::dismiss (this); };
            addAndMakeVisible (editor);

            okButton.setFilled (true);
            okButton.setFontSize (20.0f);
            okButton.onClick = [this] { accept(); };
            cancelButton.setFontSize (20.0f);
            cancelButton.onClick = [this] { AppOverlay::dismiss (this); };
            addAndMakeVisible (okButton);
            addAndMakeVisible (cancelButton);

            setSize (720, 96 + (message.isNotEmpty() ? 64 : 0) + 24 + 64 + 28);
        }

        void visibilityChanged() override { focusSoon(); }
        void parentHierarchyChanged() override { focusSoon(); }

        void resized() override
        {
            auto r = getLocalBounds();
            if (message.isNotEmpty())
                messageArea = r.removeFromTop (64);
            editor.setBounds (r.removeFromTop (76));
            r.removeFromTop (26);
            auto row = r.removeFromTop (64);
            cancelButton.setBounds (row.removeFromLeft (240));
            okButton.setBounds (row.removeFromRight (240));
            hintArea = row;
        }

        void paint (Graphics& g) override
        {
            if (message.isNotEmpty())
            {
                g.setColour (Theme::dim2);
                g.setFont (Theme::font (17.0f, false));
                g.drawFittedText (message, messageArea.reduced (2, 0), Justification::centredLeft, 2, 1.0f);
            }
#if JUCE_LINUX
            drawFittedLine (g, "STEAM + X OPENS THE KEYBOARD", hintArea.toFloat(), Justification::centred,
                            Theme::font (14.0f, true).withExtraKerningFactor (0.08f), Theme::dim);
#endif
        }

    private:
        void focusSoon()
        {
            if (! isShowing() || focused)
                return;
            focused = true;
            MessageManager::callAsync ([safe = SafePointer<PromptBox> (this)]
            {
                if (safe != nullptr)
                {
                    safe->editor.grabKeyboardFocus();
                    safe->editor.selectAll();
                }
            });
        }

        void accept()
        {
            const auto text = editor.getText().trim();
            if (text.isEmpty() && ! allowEmpty)
                return;

            auto fn = onOk;
            AppOverlay::dismiss (this);
            if (fn)
                fn (text);
        }

        String message;
        bool allowEmpty = false, focused = false;
        std::function<void (const String&)> onOk;
        TextEditor editor;
        BarButton okButton { "OK" }, cancelButton { "CANCEL" };
        Rectangle<int> messageArea, hintArea;
    };
}

namespace AppOverlay
{
    void show (Component& anchor, std::unique_ptr<Component> content, const String& title)
    {
        if (content == nullptr)
            return;
        auto* host = hostFor (anchor);
        if (host != nullptr)
            new OverlayCard (*host, std::move (content), title);   // deletes itself when closed
    }

    void dismiss (Component* insideContent)
    {
        if (auto* card = insideContent != nullptr ? insideContent->findParentComponentOfClass<OverlayCard>() : nullptr)
            card->close();
    }

    void askText (Component& anchor, const String& title, const String& message, const String& initial,
                  std::function<void (const String&)> onOk, int maxLength, bool allowEmpty)
    {
        show (anchor, std::make_unique<PromptBox> (message, initial, maxLength, allowEmpty, std::move (onOk)), title);
    }
}
