# Route wheel events through AVA's text-overflow handler before any component
# or mouse listener receives them. The guard keeps JUCE's other targets intact.
set(ava_component_source "${AVA_JUCE_SOURCE_DIR}/modules/juce_gui_basics/components/juce_Component.cpp")
file(READ "${ava_component_source}" ava_component_text)
set(ava_wheel_anchor "    internalMouseGesture (target, source, relativePos, time, &MouseListener::mouseWheelMove, wheel);")
set(ava_wheel_hook [=[
   #if defined(AVA_MANUAL_TEXT_WHEEL)
    extern bool avaHandleTextWheel (Component&, Point<float>, const MouseWheelDetails&);
    if (target != nullptr && avaHandleTextWheel (*target, relativePos, wheel))
        return;
   #endif
]=])
string(FIND "${ava_component_text}" "${ava_wheel_hook}" ava_wheel_position)
if(ava_wheel_position EQUAL -1)
    string(FIND "${ava_component_text}" "${ava_wheel_anchor}" ava_wheel_anchor_position)
    if(ava_wheel_anchor_position EQUAL -1)
        message(FATAL_ERROR "JUCE mouse wheel dispatch changed; update AVA's text wheel integration")
    endif()
    string(REPLACE "${ava_wheel_anchor}" "${ava_wheel_hook}${ava_wheel_anchor}" ava_component_text "${ava_component_text}")
    file(WRITE "${ava_component_source}" "${ava_component_text}")
endif()

# The standard JUCE caret scroll jumps by 20% of the field width at the left
# edge. Keep the caret at the nearest visible edge in AVA text editors instead.
set(ava_text_editor_source "${AVA_JUCE_SOURCE_DIR}/modules/juce_gui_basics/widgets/juce_TextEditor.cpp")
file(READ "${ava_text_editor_source}" ava_text_editor_text)
set(ava_caret_anchor [=[        if (relativeCursor.x < jmax (1, proportionOfWidth (0.05f)))
        {
            viewPos.x += relativeCursor.x - proportionOfWidth (0.2f);
        }
        else if (relativeCursor.x > jmax (0, viewport->getMaximumVisibleWidth() - (wordWrap ? 2 : 10)))
        {
            viewPos.x += relativeCursor.x + (isMultiLine() ? proportionOfWidth (0.2f) : 10) - viewport->getMaximumVisibleWidth();
        }]=])
set(ava_caret_hook [=[       #if defined(AVA_MANUAL_TEXT_WHEEL)
        const auto leftEdge = 1;
        const auto rightEdge = jmax (leftEdge, viewport->getMaximumVisibleWidth() - caretRect.getWidth() - 2);
        if (relativeCursor.x < leftEdge)
            viewPos.x += relativeCursor.x - leftEdge;
        else if (relativeCursor.x > rightEdge)
            viewPos.x += relativeCursor.x - rightEdge;
       #else
]=])
string(FIND "${ava_text_editor_text}" "${ava_caret_hook}" ava_caret_position)
if(ava_caret_position EQUAL -1)
    string(FIND "${ava_text_editor_text}" "${ava_caret_anchor}" ava_caret_anchor_position)
    if(ava_caret_anchor_position EQUAL -1)
        message(FATAL_ERROR "JUCE caret scrolling changed; update AVA's character navigation integration")
    endif()
    string(REPLACE "${ava_caret_anchor}" "${ava_caret_hook}${ava_caret_anchor}\n       #endif" ava_text_editor_text "${ava_text_editor_text}")
    file(WRITE "${ava_text_editor_source}" "${ava_text_editor_text}")
endif()
