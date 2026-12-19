#if JUCE_MAC
        // REAPER offers shortcut keys to IPlugView before dispatching native events.
        // Route space and horizontal caret movement to the active editor only.
        tresult PLUGIN_API onKeyDown (char16 key, int16 keyCode, int16 modifiers) override
        {
            const int slot = textKeyIndex (key, keyCode);
            if (! detail::PluginUtilities::getHostType().isReaper() || slot < 0)
                return kResultFalse;

            const auto flag = 1u << slot;
            textKeysDown &= ~flag;
            // VST3 modifier bits: shift=1, alternate=2, command=4, control=8.
            if ((modifiers & ~1) != 0 || component == nullptr || ! component->isShowing())
                return kResultFalse;

            auto* focused = Component::getCurrentlyFocusedComponent();
            auto* editor = dynamic_cast<TextEditor*> (focused);
            if (editor == nullptr || ! component->isParentOf (editor)
                || ! editor->isShowing() || ! editor->isTextInputActive())
                return kResultFalse;

            const ModifierKeys shift ((modifiers & 1) != 0 ? ModifierKeys::shiftModifier : 0);
            const int keys[] { KeyPress::spaceKey, KeyPress::leftKey, KeyPress::rightKey };
            if (! editor->keyPressed (KeyPress (keys[slot], shift, slot == 0 ? ' ' : 0)))
                return kResultFalse;

            textKeysDown |= flag;
            return kResultTrue;
        }

        tresult PLUGIN_API onKeyUp (char16 key, int16 keyCode, int16) override
        {
            const int slot = textKeyIndex (key, keyCode);
            if (slot < 0) return kResultFalse;

            const auto flag = 1u << slot;
            const bool handled = (textKeysDown & flag) != 0;
            textKeysDown &= ~flag;
            return handled ? kResultTrue : kResultFalse;
        }

    private:
        static int textKeyIndex (char16 key, int16 keyCode)
        {
            // VST3 VirtualKeyCodes: KEY_SPACE=7, KEY_LEFT=11, KEY_RIGHT=13.
            if (key == ' ' || (key == 0 && keyCode == 7)) return 0;
            if (key == 0 && keyCode == 11) return 1;
            if (key == 0 && keyCode == 13) return 2;
            return -1;
        }

        unsigned textKeysDown = 0;

    public:
#endif
