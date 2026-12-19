#include "ControlHelp.h"
#include "ModuleOrder.h"
#include "ChoiceControl.h"
#include "ParameterControl.h"
#include "TextControl.h"
#include "ValueEditor.h"
#include "Style.h"
#include "UppercaseText.h"

namespace
{
struct Hint { const char* key; const char* text; };

constexpr Hint parameters[] {
    {"nst.strength", "Sets NST source transformation amount"},
    {"nst.steps", "Sets the number of generation steps"},
    {"nst.mode", "Generates one or two voices"},
    {"nst.cfg", "Prompt guidance strength; 1 is off"},
    {"nst.apg", "Adaptive guidance amount when CFG > 1"},
    {"nst.seed-left", "Sets the random seed for voice 1"},
    {"nst.seed-right", "Sets the random seed for voice 2"},
    {"nst.chunks", "Splits long audio into processing chunks"},
    {"sibil.noise", "Minimum noise level for sibilance detection"},
    {"lc", "Plays left through both speakers"},
    {"rc", "Plays right through both speakers"},
    {"mc", "Plays the mid signal through both speakers"},
    {"sc", "Plays side through both in the same polarity"},
    {"ll", "Keeps left and silences right"},
    {"rr", "Keeps right and silences left"},
    {"ss", "Plays side with opposite right polarity"},
    {"ms+3", "Adds 3 dB in mid and side monitoring modes"},
    {"stereo.gain", "Adjusts both channel levels in dB"},
    {"left.gain", "Adjusts left channel level in dB"},
    {"right.gain", "Adjusts right channel level in dB"},
    {"mid.gain", "Adjusts the common stereo component in dB"},
    {"side.gain", "Adjusts side level; lower narrows stereo"},
    {"stereo.delay", "Delays both stereo channels equally"},
    {"left.delay", "Delays left in milliseconds"},
    {"right.delay", "Delays right in milliseconds"},
    {"delay.link.opp", "Links delays in opposite directions"},
    {"stereo.phase", "Rotates the phase of both channels"},
    {"left.phase", "Rotates left channel phase in degrees"},
    {"right.phase", "Rotates right channel phase in degrees"},
    {"left.pan", "Pans the left input across the stereo output"},
    {"right.pan", "Pans the right input across the stereo output"},
    {"law", "Compensates gain towards the pan centre"},
    {"impact", "Feeds one channel into the other"},
    {"direction", "Selects the destination channel for IMPACT"},
    {"mid.balance", "Pans the mid component"},
    {"side.balance", "Adjusts the side component balance"},
    {"degree", "Rotates the stereo signal by an angle"},
    {"flip-right", "Inverts the right output of the rotation"},
    {"hpos", "Keeps positive half-waves only"},
    {"hneg", "Keeps negative half-waves only"},
    {"fpos", "Folds negative samples into positive ones"},
    {"fneg", "Folds positive samples into negative ones"},
    {"comb.count", "Sets comb tooth spacing; 0 disables comb"},
    {"comb.shift", "Offsets comb teeth by half their spacing"},
    {"comb.mix", "Blends the comb output with the input"},
    {"shift.pitch", "Transposes the shifted branch in semitones"},
    {"shift.freq", "Splits original and shifted bands at FREQ"},
    {"shift.order", "Sets the pitch-split filter order"},
    {"shift.q", "Adjusts the crossover filter Q"},
    {"shift.gain-orig", "Sets original branch level before summing"},
    {"shift.gain-pitched", "Sets shifted branch level before summing"},
    {"shift.solo-orig", "Auditions the original branch"},
    {"shift.solo-pitched", "Auditions the shifted branch"},
    {"shift.window", "Short windows track time; long resolve pitch"},
    {"shift.pitch-mode", "Selects the pitch-shifting algorithm"},
    {"shift.detector", "Selects the pitch shifter detector"},
    {"shift.transients", "Selects transient handling for pitch shift"},
    {"shift.independent-phase", "Switches to independent phase processing"},
    {"varispeed.rate", "Sets playback speed; 1 is unchanged"},
    {"varispeed.preserve", "Preserves pitch while changing speed"},
    {"varispeed.units", "Displays speed as rate or semitones"},
    {"varispeed.quality", "Sets pitch-preserving stretch quality"},
    {"varispeed.threshold", "Sets retrigger onset detection level"},
    {"varispeed.retrigger", "Minimum interval between retrigger onsets"},
    {"varispeed.crossfade", "Crossfade time at speed transitions in ms"},
    {"sat.drive", "Sets saturation input gain, -48 to +48 dB"},
    {"sat.even", "Scales H2, H4, H6 and H8 harmonics"},
    {"sat.odd", "Scales H3, H5 and H7 harmonics"},
    {"sat.h1", "Original wet source; -99 mutes it"},
    {"sat.h2", "Sets H2 harmonic level; -99 mutes it"},
    {"sat.h3", "Sets H3 harmonic level; -99 mutes it"},
    {"sat.h4", "Sets H4 harmonic level; -99 mutes it"},
    {"sat.h5", "Sets H5 harmonic level; -99 mutes it"},
    {"sat.h2.phase", "Inverts H2 polarity"},
    {"sat.h3.phase", "Inverts H3 polarity"},
    {"sat.h4.phase", "Inverts H4 polarity"},
    {"sat.h6", "Sets H6 harmonic level; -99 mutes it"},
    {"sat.h7", "Sets H7 harmonic level; -99 mutes it"},
    {"sat.h8", "Sets H8 harmonic level; -99 mutes it"},
    {"sat.h1.phase", "Inverts original wet source polarity"},
    {"sat.h6.phase", "Inverts H6 polarity"},
    {"sat.h7.phase", "Inverts H7 polarity"},
    {"sat.h8.phase", "Inverts H8 polarity"},
    {"sat.h5.phase", "Inverts H5 polarity"},
    {"sat.dynamics", "Sets how input peaks affect distortion"},
    {"sat.dynamics-attack", "Sets peak detector attack time in ms"},
    {"sat.dynamics-release", "Sets peak detector release time in ms"},
    {"sat.dynamics-sensitivity", "Peak level in dB at 50% impact response"},
    {"sat.dynamics-knee", "Sets 10-90% impact transition width in dB"},
    {"sat.make-side-lr", "Generates side with opposite L/R bias"},
    {"sat.make-side-ms", "Feeds half-wave distortion difference to side"},
    {"dcl.sensitivity", "Sets impulse detection sensitivity"},
    {"dcl.width", "Maximum repairable click duration in ms"},
    {"dcl.delta", "Auditions the removed click signal"},
    {"sat.mix", "Blends aligned input and saturated signal"},
    {"sat.output", "Sets final output gain after MIX"},
    {"sat.oversample", "Oversampling reduces aliasing; 00 uses host"},
    {"sat.delta", "Auditions the processed residual without H1"},
    {"sat.dc", "Removes distortion DC with an 8 Hz filter"},
    {"sat.ag", "Matches wet RMS to input before MIX"},
    {"sibil.solo-rest", "Auditions the non-sibilant portion"},
    {"sibil.gain-rest", "Sets gain of the non-sibilant portion"},
    {"sibil.solo-s", "Auditions isolated sibilants"},
    {"sibil.gain-s", "Sets sibilant gain for de-essing"},
    {"sibil.level", "Sets minimum level for sibilance detection"},
    {"sibil.brightness", "Sets detector sensitivity to sibilance"},
    {"sibil.lookahead", "Anticipates sibilants by delaying audio"},
    {"sibil.hold", "Holds detection open after each sibilant"},
    {"sibil.fade", "Sets transition fade between TONAL and S"},
    {"input", "Sets input gain before dynamics processing"},
    {"domain", "Switches waveform and FFT dynamics"},
    {"mode", "Chooses CMP/CLP, TRS/SUS, FREQ or CORR"},
    {"ratio", "Sets compression ratio above threshold"},
    {"comp-knee", "Sets compressor threshold transition width"},
    {"corr-knee", "Sets correlation threshold transition width"},
    {"sc-channel", "Selects the detector input channel"},
    {"delta", "Auditions the aligned dynamics residual"},
    {"sc-listen", "Auditions the selected sidechain"},
    {"morph", "Blends clipping and compression in TIME"},
    {"feedback", "Blends feedforward and feedback sensing"},
    {"clip-qual", "Shapes clip knee around the same ceiling"},
    {"mute-trans", "Mutes the transient branch"},
    {"mute-sust", "Mutes the sustain branch"},
    {"clip-knee", "Rounds the clipping knee; 0 is hard"},
    {"fft-size", "Sets FFT frame size and time resolution"},
    {"fft-overlap", "FFT overlap trades CPU for update rate"},
    {"spectral-slope", "Tilts the spectral dynamics threshold"},
    {"corr-slope", "Tilts the correlation threshold"},
    {"trans-gain", "Sets transient branch gain"},
    {"sust-gain", "Sets sustain branch gain"},
    {"retrigger", "Sets minimum retrigger wait after hold"},
    {"one-shot", "Requires a new upward threshold crossing"},
    {"corr-smoothing", "Smooths correlation detection updates"},
    {"corr-impact", "Balances correlation processing across L/R"},
    {"peak-rms", "Blends peak sensing with RMS energy"},
    {"peak-crest", "Offsets peak threshold relative to RMS"},
    {"corr-peak-crest", "Offsets peak correlation threshold vs RMS"},
    {"rms-time", "Sets RMS averaging time"},
    {"tension", "Shapes detector-driven dynamics response"},
    {"tension-floor", "Sets tension response level floor"},
    {"corr-tension-floor", "Sets correlation tension floor"},
    {"tension-hyst", "Sets opening and closing tension separation"},
    {"threshold", "Sets the fixed dynamics threshold"},
    {"corr-threshold", "Sets correlation dynamics threshold"},
    {"thresh-hyst", "Separates detector opening and closing levels"},
    {"corr-thresh-hyst", "Separates correlation onset and recovery"},
    {"range", "Limits maximum compressor attenuation"},
    {"adaptive", "Blends fixed and adaptive thresholds"},
    {"adap-time", "Sets adaptive threshold response time"},
    {"offset", "Offsets adaptive threshold from signal level"},
    {"corr-offset", "Offsets adaptive correlation threshold"},
    {"lookahead", "Anticipates peaks using up to 30 ms delay"},
    {"lookahead-curve", "Shapes gain across lookahead interval"},
    {"processor-attack", "Sets gain attack time; MD selects units"},
    {"attack-curve", "Shapes attack curve; 0 is neutral"},
    {"processor-hold", "Holds reduction or transient envelope"},
    {"processor-release-peak", "Sets peak-driven gain recovery time"},
    {"processor-release-rms", "Sets RMS-driven gain recovery time"},
    {"release-curve", "Shapes the release curve"},
    {"auto-rel", "Blends signal-dependent release recovery"},
    {"rel-memory", "Sets auto-release history duration"},
    {"rel-depth", "Sets auto-release history influence"},
    {"make-up", "Adds gain to compensate for reduction"},
    {"mix", "Blends input and processed dynamics"},
    {"output", "Sets dynamics output level"},
    {"true-peak", "Limits output true peaks to 0 dBTP"},
    {"true-peak-rate", "Selects 4x, 8x or 16x peak detection"},
    {"bp-compensation-gain", "Matches dry and processed comparison levels"},
};

constexpr Hint controls[] {
    {"COLORS", "Opens control and module colour palette"},
    {"CONNECT", "Opens unit linking and OSC settings"},
    {"ROUTING", "Opens serial and parallel routing editor"},
    {"SLOTS", "Opens host automation and OSC assignments"},
    {"ABOUT", "Opens information about AVA"},
    {"ABT", "Opens information about AVA"},
    {"HISTORY", "Undo or redo a unit edit"},
    {"UNDO", "Reverts the previous unit edit"},
    {"REDO", "Reapplies the last reverted unit edit"},
    {"COMPARE", "Switches between A and B unit settings"},
    {"BYPASS", "Bypasses unit processing for comparison"},
    {"COPY", "Copies unit routing and processing settings"},
    {"PASTE", "Pastes a copied unit setup"},
    {"ZOOM", "Scales controls and text; 100% is default"},
    {"WINDOW", "Sets editor width and height"},
    {"WIN-S", "Sets window size in columns and rows"},
    {"WIDTH", "Sets expanded editor width in columns"},
    {"HEIGHT", "Sets expanded editor height in rows"},
    {"DOCK-S", "Sets visible dock slots; HIDE hides dock"},
    {"OSC", "Enables OSC control and feedback"},
    {"HOST&PORTS", "Sets OSC host and UDP ports"},
    {"INPORT", "Sets incoming OSC UDP port"},
    {"OUTPORT", "Sets outgoing OSC UDP port"},
    {"HOST", "Sets outgoing OSC hostname or IP"},
    {"UNIT-N", "Sets the visible unit identifier"},
    {"SND", "Toggles sending; drag to link another unit"},
    {"RCV", "Applies incoming edits from linked units"},
    {"LINKING", "Shows outgoing and incoming unit links"},
    {"SENT", "Shows outgoing linked unit and track"},
    {"RCVED", "Shows incoming linked unit and track"},
    {"INSLINK", "Selects a linked processing instance"},
    {"CH-IN", "Selects instance input channels"},
    {"MUT", "Mutes output while keeping the sidechain feed"},
    {"SOL", "Auditions selected instance input channels"},
    {"NOTE-S", "Selects host tempo or manual BPM"},
    {"BPM", "Sets manual tempo for note-synced controls"},
    {"XOVERS", "Sets crossover count; 0 is full range"},
    {"AUTO-S", "Automatically solos the selected band"},
    {"MODE-S", "Selects exclusive or inclusive band solo"},
    {"PRESET", "Loads EQL filters from a preset"},
    {"FILTER TYPE", "Selects the filter response shape"},
    {"FILTER ORDER", "Sets filter order or steepness"},
    {"FILTER FREQ", "Sets filter cutoff or centre frequency"},
    {"FILTER BW", "Sets filter bandwidth in octaves"},
    {"FILTER GAIN", "Sets filter gain or phase angle with PH"},
    {"SORT", "Sorts filters by frequency and filter type"},
    {"POS", "Shows ORT angle and right-channel flip"},
    {"SYNC", "Synchronizes SBL detector with another SBL"},
    {"BP", "Bypasses module processing; keeps settings"},
    {"DROP", "Drops or loads an audio file for NST"},
    {"ACTIONS", "Starts or stops offline generation"},
    {"nst-render-progress", "Shows render progress and elapsed time"},
    {"WEIGHTS", "Loads weights or opens model downloads"},
    {"dcl-repaired-count", "Counts repaired clicks; CLEAR resets count"},
    {"DRAGS", "Drags voice 1, voice 2 or both as WAV"},
    {"SAVES", "Saves voice 1, voice 2 or both as WAV"},
    {"FORCE", "Sets NST source transformation amount"},
    {"STEPS", "Sets the number of generation steps"},
    {"SEED-1", "Sets or randomizes voice 1 seed"},
    {"SEED-2", "Sets or randomizes voice 2 seed"},
    {"CHUNKS", "Splits long audio into processing chunks"},
    {"PROMPT", "Describes the sound NST should generate"},
    {"NEGATIVE PROMPT", "Describes sounds to avoid during generation"},
    {"CFG", "Prompt guidance strength; 1 is off"},
    {"APG", "Adaptive guidance amount when CFG > 1"},
    {"MT", "Mutes the controlled signal"},
    {"DT", "Auditions the aligned dynamics residual"},
    {"RP", "Shows speed as rate or semitones"},
    {"MD", "Switches time between ms and musical notes"},
    {"PH", "Switches supported filters to phase-only"},
    {"SOLO", "Auditions this crossover band in isolation"},
    {"LSN", "Auditions the selected sidechain"},
    {"1", "Enables one-shot transient triggering"},
    {"04", "Selects 4x true-peak interpolation"},
    {"08", "Selects 8x true-peak interpolation"},
    {"16", "Selects 16x true-peak interpolation"},
};

constexpr Hint modules[] {
    {"EQL", "Shapes frequency response with EQL filters"},
    {"DYN", "Processes dynamics in TIME or SPEC"},
    {"NST", "Generates one or two voices offline"},
    {"SAT", "Adds level-aware Chebyshev harmonics"},
    {"SBL", "Separates sibilants for independent control"},
    {"LSN", "Auditions selected stereo channels"},
    {"GN", "Adjusts stereo, L/R and mid/side gain"},
    {"DL", "Adjusts stereo and individual channel timing"},
    {"PHS", "Rotates stereo and individual channel phase"},
    {"PAN", "Pans left and right inputs independently"},
    {"MSB", "Adjusts mid and side balance separately"},
    {"ORT", "Rotates and reflects the stereo signal"},
    {"SHR", "Feeds one channel into the other"},
    {"RCT", "Applies half- or full-wave rectification"},
    {"CMB", "Applies adjustable comb filtering"},
    {"SFT", "Splits and pitch-shifts the high branch"},
    {"VSD", "Changes speed with optional pitch retention"},
    {"DCL", "Repairs impulsive clicks in audio"},
    {"ANA", "Shows waveform, spectrum and audio levels"},
};

constexpr Hint identities[] {
    {"modules-view-cat", "Click to add; drag to reorder the catalog"},
    {"modules-view-act", "DELETE removes; drag to reorder modules"},
    {"control-search-results", "Enter or click to reveal a search result"},
    {"dock-sort-overlay", "Drag pinned tiles to reorder the dock"},
    {"position-readout", "Shows ORT angle and right-channel flip"},
    {"sample-rate", "Shows host sample rate and plugin latency"},
    {"status", "Shows whether the OSC input port is busy"},
    {"preset-list", "Loads EQL filters from a preset"},
    {"eql-preset-add", "Saves EQL filters as a new preset"},
    {"eql-preset-save", "Updates selected preset with current filters"},
    {"eql-preset-rename", "Renames the selected EQL preset"},
    {"eql-preset-default", "Sets the selected EQL preset as default"},
    {"eql-preset-delete", "Deletes the selected preset except NONE"},
    {"eql-filter-add", "Adds and selects an EQL filter"},
    {"eql-filter-delete", "Deletes selected filter; one must remain"},
    {"eql-filter-copy", "Copies the selected filter settings"},
    {"eql-filter-paste", "Pastes settings to the selected filter"},
    {"ALL\nCOPY", "Copies the entire EQL filter bank"},
    {"ALL\nPASTE", "Replaces filters with the copied bank"},
    {"module-copy-settings", "Copies module settings for the same type"},
    {"module-paste-settings", "Pastes copied settings of the same type"},
    {"routing.containers", "Shows or hides parallel container outlines"},
    {"unit-clippn", "Counts clipped unit output blocks"},
    {"instance-clippn", "Counts clipped instance output blocks"},
    {"copy-slot-osc", "Copies the selected slot OSC address"},
    {"clip-clear", "Resets the clip counter to zero"},
    {"unit-link-status", "Indicates incoming and outgoing unit edits"},
    {"Sort dock", "Enables or disables dock tile sorting"},
    {"Collapse or expand dock", "Switches full editor and compact dock"},
    {"Vertical dock", "Rotates the compact dock; collapse first"},
    {"window-drag-handle", "Drag the top margin to move the window"},
    {"unit-copy-settings", "Copies the entire unit setup"},
    {"unit-paste-settings", "Replaces unit with the copied setup"},
    {"instance-copy-all", "Copies the selected instance settings"},
    {"instance-paste-all", "Pastes copied instance processing settings"},
    {"dock-sort", "Enables or disables dock tile sorting"},
    {"dock-collapse", "Collapses or expands the editor"},
    {"dock-vertical", "Switches compact dock orientation"},
    {"routing-back", "Returns from ROUTING to UNIT controls"},
    {"about-back", "Returns from ABOUT to UNIT controls"},
    {"colors-back", "Returns from COLORS to UNIT controls"},
    {"routing-vertical-scroll", "Scrolls the routing graph vertically"},
    {"routing-horizontal-scroll", "Scrolls the routing graph horizontally"},
    {"colors-vertical-scroll", "Scrolls the colour palette vertically"},
};

template <size_t N>
juce::String lookup(const juce::String& key, const Hint (&table)[N])
{
    for (const auto& hint : table)
        if (key == juce::String::fromUTF8(hint.key)) return juce::String::fromUTF8(hint.text);
    return {};
}

juce::String conciseHint(juce::String hint)
{
    return uppercaseText(hint.replaceCharacters("\r\n\t", "   ").trim());
}

juce::String caption(const juce::String& title)
{
    return visibleControlCaption(title).replaceCharacter('\n', ' ').trim().toUpperCase();
}

juce::String parameterHint(const juce::String& id)
{
    if (id.startsWith("filter-"))
    {
        const auto suffix = id.fromFirstOccurrenceOf("_", false, false);
        if (suffix == "phase") return lookup("PH", controls);
        return lookup("FILTER " + suffix.toUpperCase(), controls);
    }
    auto key = id.startsWith("band-") ? id.fromFirstOccurrenceOf("_", false, false) : id;
    // Time values in NOTE mode are different parameters with the same purpose.
    if (key.startsWith("processor-") && key.endsWith("-note"))
        key = key.dropLastCharacters(5);
    if (auto hint = lookup(key, parameters); hint.isNotEmpty()) return hint;
    if (key.endsWith(".mute.icon"))
        return "Mutes or restores the selected signal";
    if (key.endsWith(".bypass")) return "Bypasses processing; keeps settings";
    if (key.endsWith(".hidden")) return "Hides or restores controls only";
    return {};
}

juce::String slotHint()
{
    return "Ctrl+Shift-click: assign/remove host slot";
}

juce::String scrollHint(const juce::String& id, const juce::String& title)
{
    if (id == "pinned-routing-scroll") return "Scroll UNIT/INSTS; click name to switch";
    if (id == "quick-access-scroll") return "Scrolls the pinned dock controls";
    if (id == "host-slots-scroll") return "Scrolls the automation slots";
    if (id == "pinned-instance-vertical-scroll") return "Scrolls the current page vertically";
    if (title == "DMCS") return "Scrolls SAT dynamics controls";
    if (title == "HARMNCS") return "Scrolls SAT harmonic controls";
    if (title == "MOD-CAT" || title == "MOD-ACT") return "Scroll modules; click name: CAT/ACT";
    if (id == "nst-scroll") return "Scrolls NST settings; hover for status";
    if (title.contains("FILTERS")) return "Scrolls current EQL filter tiles";
    if (title.contains("EQL")) return "Click EQL name: presets/filter parameters";
    if (id == "unit-main-scroll") return "Scroll UNIT; click name for INST controls";
    if (id == "instance-main-scroll") return "Scroll INST; click name for XOVER";
    if (id == "xover-main-scroll") return "Scroll XOVER; click name for UNIT";
    return title == "VSCR" ? "Scrolls vertically" : "Scrolls horizontally";
}

// Embedded buttons are ordinary JUCE buttons, but the same short caption is
// reused for several different operations. Describe the action in the context
// of its parent field instead of providing a generic CP/PT/ADD description.
juce::String embeddedActionHint(juce::Button& button)
{
    if (!bool(button.getProperties().getWithDefault("embeddedControlButton", false))) return {};
    if (button.getComponentID().startsWith("eql-preset-"))
        if (auto hint = lookup(button.getComponentID(), identities); hint.isNotEmpty()) return hint;
    const auto label = caption(button.getButtonText());
    const auto* field = button.findParentComponentOfClass<ParameterField>();
    const auto owner = field != nullptr ? caption(field->getTitleText()) : juce::String();

    if (const auto* parameter = dynamic_cast<const ParameterControl*>(field);
        parameter != nullptr && parameter->getParameterId().endsWith("_impact"))
    {
        if (label == "L") return "Feeds right into left";
        if (label == "R") return "Feeds left into right";
    }
    if (label == "FREE" || label == "BUSY") return lookup("status", identities);
    if (label == "CATB") return "Copies A comparison state into B";
    if (label == "CBTA") return "Copies B comparison state into A";
    if (label == "BP") return "Bypasses module; click again to restore";
    if (label == "CP" || label == "PT")
    {
        const bool copy = label == "CP";
        if (owner == "PARAMS" || button.getComponentID() == "eql-filter-copy" || button.getComponentID() == "eql-filter-paste")
            return copy ? lookup("eql-filter-copy", identities) : lookup("eql-filter-paste", identities);
        if (owner.contains("EQL"))
            return copy ? lookup("ALL\nCOPY", identities) : lookup("ALL\nPASTE", identities);
        if (owner.contains("UNIT"))
            return copy ? lookup("unit-copy-settings", identities) : lookup("unit-paste-settings", identities);
        if (owner.contains("INS"))
            return copy ? lookup("instance-copy-all", identities) : lookup("instance-paste-all", identities);
        return copy ? lookup("module-copy-settings", identities) : lookup("module-paste-settings", identities);
    }
    if (label == "HIDE" && owner == "DOCK-S") return "Hides or restores dock without removing pins";
    if (label == "RANDOM" && (owner == "SEED-1" || owner == "SEED-2"))
        return "Chooses a different random voice seed";
    if (label == "ADD" || label == "AD") return "Adds and selects an EQL filter";
    if (label == "SR") return lookup("SORT", controls);
    if (label == "DEL" || label == "DL") return "Deletes selected filter; one must remain";
    if (label == "CN") return lookup("routing.containers", identities);
    if (auto hint = lookup(label, controls); hint.isNotEmpty()) return hint;
    return label.isNotEmpty() ? "Click to perform this action" : juce::String();
}

juce::String forControl(juce::Component& component, juce::Point<int> point)
{
    if (component.getName() == "SEARCH") return {};
    auto& properties = component.getProperties();
    if (auto* unit = dynamic_cast<BoxTextButton*>(&component); unit != nullptr
        && bool(properties.getWithDefault("unitNavigationTile", false)))
    {
        switch (unit->bottomIndicatorAt(point))
        {
            case 0: return "Toggles host bypass for this UNIT";
            case 1: return "Moves UNIT left in the list";
            case 2: return "Moves UNIT right in the list";
            default: break;
        }
    }
    // A grouped control's heading must not mask the action of its child row.
    for (auto* child : component.getChildren())
        if (child->isVisible() && child->getBounds().contains(point))
            if (child->getProperties()["controlHelp"].toString().isNotEmpty()
                || bool(child->getProperties().getWithDefault("embeddedValueRow", false)))
                if (auto hint = forControl(*child, child->getLocalPoint(&component, point)); hint.isNotEmpty())
                    return hint;
    if (const auto explicitHint = properties["controlHelp"].toString(); explicitHint.isNotEmpty())
        return explicitHint;

    const auto id = component.getComponentID();
    if (id.startsWith("module-type-"))
    {
        const auto type = id.fromFirstOccurrenceOf("module-type-", false, false).getIntValue();
        if (juce::isPositiveAndBelow(type, int(module_order::descriptions.size())))
            return lookup(module_order::descriptions[size_t(type)].name, modules);
    }
    if (component.getName() == "unit-link-status")
    {
        const auto content = getControlTextBounds(component, component.getLocalBounds());
        if (getInternalControlStrip(component, component.getLocalBounds()).contains(point))
            return "Lights when sending a synchronized edit";
        if (content.contains(point) && point.y >= content.getBottom() - controlContentRowHeight(component.getHeight()))
            return "Lights when receiving a synchronized edit";
    }
    if (auto hint = lookup(properties["controlHelpIdentity"].toString(), identities); hint.isNotEmpty())
        return hint;
    if (auto hint = lookup(id, identities); hint.isNotEmpty()) return hint;
    if (component.getName() == "preset-list")
        for (auto* child : component.getChildren())
            if (child->isVisible() && child->getBounds().contains(point))
                if (auto* button = dynamic_cast<juce::Button*>(child))
                    if (auto hint = embeddedActionHint(*button); hint.isNotEmpty()) return hint;
    if (auto hint = lookup(component.getName(), identities); hint.isNotEmpty()) return hint;
    if (auto hint = lookup(component.getTitle(), identities); hint.isNotEmpty()) return hint;

    if (auto* value = dynamic_cast<ValueBoxComponent*>(&component))
    {
        if (bool(value->getProperties().getWithDefault("embeddedValueRow", false)))
            if (auto* field = value->findParentComponentOfClass<ParameterField>())
            {
                if (auto hint = field->getProperties()["controlHelp"].toString(); hint.isNotEmpty()) return hint;
                if (auto* parameter = dynamic_cast<ParameterControl*>(field))
                    if (auto hint = parameterHint(parameter->getParameterId()); hint.isNotEmpty()) return hint;
                if (auto* choice = dynamic_cast<ChoiceControl*>(field))
                    if (auto hint = parameterHint(choice->getParameterId()); hint.isNotEmpty()) return hint;
                return lookup(caption(field->getTitleText()), controls);
            }
        const auto indicator = value->bottomIndicatorAt(point);
        if (indicator == 0) return slotHint();
        if (indicator == 1) return "Bypasses parameter; retains its setting";
        return {};
    }
    if (auto* field = dynamic_cast<ParameterField*>(&component))
    {
        // Desktop hit testing can skip a disabled embedded button. Check its
        // actual cell even then so the help mode explains why it is disabled.
        for (auto* child : field->getChildren())
        {
            if (!child->isVisible() || !child->getBounds().contains(point)) continue;
            const auto inner = child->getLocalPoint(field, point);
            if (auto* button = dynamic_cast<juce::Button*>(child))
                if (auto hint = embeddedActionHint(*button); hint.isNotEmpty()) return hint;
            // The pinned dock and sync pad are a nested bottom component.
            for (auto* innerChild : child->getChildren())
            {
                if (!innerChild->isVisible() || !innerChild->getBounds().contains(inner)) continue;
                const auto innerPoint = innerChild->getLocalPoint(child, inner);
                if (auto hint = forControl(*innerChild, innerPoint); hint.isNotEmpty()) return hint;
            }
        }
        const auto title = caption(field->getTitleText());
        if (dynamic_cast<LocalContinuousControl*>(field) != nullptr) return scrollHint(id, title);
        if (title == "POS") return lookup(title, controls);
        if (auto* parameter = dynamic_cast<ParameterControl*>(field))
            if (auto hint = parameterHint(parameter->getParameterId()); hint.isNotEmpty()) return hint;
        if (auto* choice = dynamic_cast<ChoiceControl*>(field))
            if (auto hint = parameterHint(choice->getParameterId()); hint.isNotEmpty()) return hint;
        if (auto hint = lookup(title, controls); hint.isNotEmpty()) return hint;
        if (title.startsWith("SPLIT-") || title.startsWith("SPLIT "))
            return "Sets the crossover split frequency";
        if (title.startsWith("BAND-") || title.startsWith("BAND "))
            return "Click to select a band; SOLO auditions it";
        if (title.isEmpty()) return {};
        if (dynamic_cast<PushControl*>(field) != nullptr)
            return bool(properties.getWithDefault("pushPicksItem", false))
                ? "Click name to select" : "Click to run this action";
        if (auto* choice = dynamic_cast<ChoiceField*>(field); choice != nullptr && choice->hasToggleAppearance())
            return "Click ON/OFF to change the state";
        if (dynamic_cast<ChoiceField*>(field) != nullptr)
            return "Click next; right/Shift-click previous";
        if (auto* text = dynamic_cast<TextControl*>(field); text != nullptr && !text->isEditable())
            return "Displays the current value";
        if (dynamic_cast<ParameterControl*>(field) != nullptr)
            return "Drag to adjust; click to edit value";
        return "Click to edit the value";
    }

    if (id.startsWith("host-slot-"))
        return "Drag slot to move; Ctrl+Shift clears";
    if (id.startsWith("routing.compensation."))
        return "Divides parallel input by branch count";
    if (id.startsWith("routing.petal."))
    {
        if (id.endsWith(".before")) return "Click/drop to insert an instance before";
        if (id.endsWith(".after")) return "Click/drop to insert an instance after";
        if (id.endsWith(".above")) return "Click/drop to add a parallel branch above";
        return "Click/drop to add a parallel branch below";
    }
    if (auto* tile = dynamic_cast<BoxTextButton*>(&component))
    {
        if (tile->isQuickActionButtonAt(point))
            return "Shows or hides extra button actions";
        const auto text = tile->getButtonText();
        const auto title = caption(bool(properties.getWithDefault("rowReadout", false))
            ? text.upToFirstOccurrenceOf("\n", false, false) : text);
        if (bool(properties["routingPinnedTile"]) || id.startsWith("routing.instance."))
        {
            if (bool(properties["routingPinnedTile"]))
            {
                switch (tile->bottomIndicatorAt(point))
                {
                    case 0: return "Mutes this instance output";
                    case 1: return "Moves instance left in the list";
                    case 2: return "Moves instance right in the list";
                    default: break;
                }
                return "Click to select; drag to reorder list";
            }
            switch (tile->bottomIndicatorAt(point))
            {
                case 1: return "Mutes this instance; MUT keeps the feed";
                case 2: return "Bypasses processing in this instance";
                default: break;
            }
            return "Click OPEN; Shift-click name to rename";
        }
        const auto catalogTile = id.startsWith("module-type-");
        if (catalogTile || id.startsWith("module-slot-"))
        {
            if (!catalogTile) switch (tile->bottomIndicatorAt(point))
            {
                case 0: return catalogTile ? "Moves module left in catalog"
                    : "Moves module earlier in the chain";
                case 1: return "Removes module from the active chain";
                case 2: return catalogTile ? "Moves module right in catalog"
                    : "Moves module later in the chain";
                default: break;
            }
            auto name = title;
            const auto suffix = title.fromLastOccurrenceOf(" ", false, false);
            if (suffix.isNotEmpty() && suffix.containsOnly("0123456789"))
                name = title.dropLastCharacters(suffix.length()).trimEnd();
            const auto purpose = lookup(name, modules);
            if (catalogTile && purpose.isNotEmpty()) return purpose;
            return catalogTile ? "Click to add; drag to reorder catalog"
                : "DELETE removes; drag to reorder chain";
        }
        if (auto hint = lookup(title, controls); hint.isNotEmpty()) return hint;
        if (title.isNotEmpty()) return "Click to select";
    }
    if (auto* accessory = dynamic_cast<AccessoryButton*>(&component))
    {
        if (auto hint = parameterHint(accessory->getParameterId()); hint.isNotEmpty()) return hint;
        if (auto hint = lookup(caption(accessory->getButtonText()), controls); hint.isNotEmpty()) return hint;
    }
    if (auto* button = dynamic_cast<juce::Button*>(&component))
    {
        if (auto hint = embeddedActionHint(*button); hint.isNotEmpty()) return hint;
        if (auto hint = lookup(caption(button->getButtonText()), controls); hint.isNotEmpty()) return hint;
        const auto label = caption(button->getButtonText());
        if (label.isNotEmpty()) return "Click to activate this control";
    }
    return {};
}
}

juce::String control_help::describe(juce::Component& component, juce::Point<int> screen)
{
    const auto point = component.getLocalPoint(nullptr, screen);
    for (auto* child : component.getChildren())
    {
        if (!child->isVisible()) continue;
        const auto childPoint = child->getLocalPoint(&component, point);
        if (!child->getLocalBounds().contains(childPoint)) continue;
        bool acceptsMouse = false, acceptsChildMouse = false;
        child->getInterceptsMouseClicks(acceptsMouse, acceptsChildMouse);
        if (acceptsMouse || acceptsChildMouse) continue;
        if (auto hint = forControl(*child, childPoint); hint.isNotEmpty()) return conciseHint(hint);
    }
    return conciseHint(forControl(component, point));
}

void control_help::paint(juce::Graphics& graphics, const juce::String& text,
                         juce::Rectangle<int> bounds)
{
    const juce::Graphics::ScopedSaveState state(graphics);
    graphics.reduceClipRegion(bounds);
    paintSearchField(graphics, bounds);

    drawSearchDisplayText(graphics, text, bounds, makeUiFont());
}
