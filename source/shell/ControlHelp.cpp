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
    {"nst.strength", "How far NST moves away from the source audio. Higher values change the sound more"},
    {"nst.steps", "Number of generation steps. More steps take longer to render"},
    {"nst.mode", "Generates one voice or two voices, each with its own seed"},
    {"nst.cfg", "How strictly the result follows the prompt. 1 switches prompt guidance off"},
    {"nst.apg", "Adaptive guidance: tames the side effects of strong CFG. Works only when CFG is above 1"},
    {"nst.seed-left", "Random seed of voice 1. The same seed and settings give the same result"},
    {"nst.seed-right", "Random seed of voice 2. The same seed and settings give the same result"},
    {"nst.chunks", "Renders long audio in this many overlapping pieces, one after another"},
    {"sibil.noise", "How noise-like a sound must be to count as sibilance. Higher values detect fewer S sounds"},
    {"lc", "Plays the left channel through both speakers"},
    {"rc", "Plays the right channel through both speakers"},
    {"mc", "Plays the mid signal (L+R) through both speakers"},
    {"sc", "Plays the side signal (L-R) through both speakers with the same polarity"},
    {"ll", "Plays only the left channel in the left speaker; the right speaker is silent"},
    {"rr", "Plays only the right channel in the right speaker; the left speaker is silent"},
    {"ss", "Plays the side signal with opposite polarity left and right, as it sits in the mix"},
    {"ms+3", "Makes the mid and side monitoring buttons 3 dB louder"},
    {"stereo.gain", "Volume of both channels in dB. The lowest value mutes"},
    {"left.gain", "Volume of the left channel in dB. The lowest value mutes"},
    {"right.gain", "Volume of the right channel in dB. The lowest value mutes"},
    {"mid.gain", "Volume of the mid part (what L and R share) in dB. The lowest value mutes"},
    {"side.gain", "Volume of the side part (L-R difference) in dB. Lower values narrow the stereo image"},
    {"stereo.delay", "Shifts both channels in time, in ms. Positive is later, negative is earlier"},
    {"left.delay", "Shifts the left channel in time, in ms. Positive is later, negative is earlier"},
    {"right.delay", "Shifts the right channel in time, in ms. Positive is later, negative is earlier"},
    {"delay.link.opp", "Links left and right delays so that they move in opposite directions"},
    {"stereo.phase", "Rotates the phase of every frequency in both channels by the same angle in degrees"},
    {"left.phase", "Rotates the phase of every frequency in the left channel, on top of the stereo value"},
    {"right.phase", "Rotates the phase of every frequency in the right channel, on top of the stereo value"},
    {"left.pan", "Where the left input lands: -100 is hard left, 0 is centre, 100 is hard right"},
    {"right.pan", "Where the right input lands: -100 is hard left, 0 is centre, 100 is hard right"},
    {"law", "Turns a panned input down as it moves to the centre, by up to this many dB"},
    {"impact", "Adds this percentage of one channel into the other"},
    {"direction", "Chooses which channel receives the signal added by IMPACT"},
    {"mid.balance", "Pans only the mid part (what L and R share) to the left or right"},
    {"side.balance", "Pans only the side part (L-R difference) to the left or right"},
    {"degree", "Rotates the whole stereo image by an angle in degrees"},
    {"flip-right", "Inverts the right channel of the rotated signal"},
    {"hpos", "Half-wave: keeps the positive half of the waveform and removes the negative half"},
    {"hneg", "Half-wave: keeps the negative half of the waveform and removes the positive half"},
    {"fpos", "Full-wave: folds the negative half up, so the whole waveform is positive"},
    {"fneg", "Full-wave: folds the positive half down, so the whole waveform is negative"},
    {"comb.count", "Density of the comb filter: more teeth at higher values. 0 switches the effect off"},
    {"comb.shift", "Slides the comb teeth along the frequency axis"},
    {"comb.mix", "Balance between the untouched input and the widened comb signal"},
    {"shift.pitch", "Transposes the part of the sound above FREQ, in semitones"},
    {"shift.freq", "Split frequency: below it the sound stays original, above it the sound is pitch-shifted"},
    {"shift.order", "Steepness of the split filter at FREQ. Higher values separate the two parts more sharply"},
    {"shift.q", "Resonance of the split filter around FREQ: left softens the joint, right emphasises it"},
    {"shift.gain-orig", "Volume of the original part below FREQ"},
    {"shift.gain-pitched", "Volume of the pitch-shifted part above FREQ"},
    {"shift.solo-orig", "Plays only the original part below FREQ"},
    {"shift.solo-pitched", "Plays only the pitch-shifted part above FREQ"},
    {"shift.window", "Analysis window: short keeps timing and attacks, long keeps pitch and tone smoother"},
    {"shift.pitch-mode", "Pitch algorithm: favours speed, sound quality or consistency while PITCH moves"},
    {"shift.detector", "How attacks are found: compound, percussive or soft material"},
    {"shift.transients", "How attacks are treated: crisp keeps them sharp, smooth blends them, mixed is between"},
    {"shift.independent-phase", "Processes each frequency band on its own instead of keeping their phases together"},
    {"varispeed.rate", "Playback speed of each new note or hit. 1 is unchanged, 2 is twice as fast"},
    {"varispeed.preserve", "On: speed changes but pitch stays. Off: pitch follows speed, like tape"},
    {"varispeed.units", "Shows speed as a rate multiplier or as semitones"},
    {"varispeed.quality", "Quality preset of the time-stretching used when pitch is preserved"},
    {"varispeed.threshold", "Level in dB a note or hit must reach to start a new fragment"},
    {"varispeed.retrigger", "Shortest time between two fragment starts, in ms. Stops double triggering"},
    {"varispeed.crossfade", "Fade length in ms where one fragment gives way to another"},
    {"sat.drive", "Input gain into the saturation. Higher values distort more"},
    {"sat.even", "Volume of the even harmonics H2, H4, H6 and H8 together"},
    {"sat.odd", "Volume of the odd harmonics H3, H5 and H7 together"},
    {"sat.h1", "Volume of the clean source inside the processed signal. -99 removes it"},
    {"sat.h2", "Volume of harmonic H2, 2 times the input frequency. -99 removes it"},
    {"sat.h3", "Volume of harmonic H3, 3 times the input frequency. -99 removes it"},
    {"sat.h4", "Volume of harmonic H4, 4 times the input frequency. -99 removes it"},
    {"sat.h5", "Volume of harmonic H5, 5 times the input frequency. -99 removes it"},
    {"sat.h2.phase", "Flips the polarity of harmonic H2"},
    {"sat.h3.phase", "Flips the polarity of harmonic H3"},
    {"sat.h4.phase", "Flips the polarity of harmonic H4"},
    {"sat.h6", "Volume of harmonic H6, 6 times the input frequency. -99 removes it"},
    {"sat.h7", "Volume of harmonic H7, 7 times the input frequency. -99 removes it"},
    {"sat.h8", "Volume of harmonic H8, 8 times the input frequency. -99 removes it"},
    {"sat.h1.phase", "Flips the polarity of the clean source"},
    {"sat.h6.phase", "Flips the polarity of harmonic H6"},
    {"sat.h7.phase", "Flips the polarity of harmonic H7"},
    {"sat.h8.phase", "Flips the polarity of harmonic H8"},
    {"sat.h5.phase", "Flips the polarity of harmonic H5"},
    {"sat.dynamics", "Makes distortion follow level: positive hits loud parts, negative hits quiet parts, 0 is even"},
    {"sat.dynamics-attack", "How fast IMPACT reacts when the level rises, in ms"},
    {"sat.dynamics-release", "How fast IMPACT lets go when the level falls, in ms"},
    {"sat.dynamics-sensitivity", "Level in dB at which IMPACT is halfway between no effect and full effect"},
    {"sat.dynamics-knee", "How wide in dB the transition of IMPACT is. Small values switch sharply"},
    {"sat.make-side-lr", "Creates width by distorting left and right with opposite bias"},
    {"sat.make-side-ms", "Creates width from the difference between positive and negative half-wave distortion"},
    {"dcl.sensitivity", "How easily a click is detected. Higher values repair more, with more risk of false hits"},
    {"dcl.width", "Longest click in ms that will be repaired. Longer events are left alone"},
    {"dcl.delta", "Plays only what was removed, so you can hear what counts as a click"},
    {"sat.mix", "Balance between the untouched input and the saturated signal"},
    {"sat.output", "Final volume of the module"},
    {"sat.oversample", "Reduces aliasing at the cost of CPU and latency. 00 means no oversampling"},
    {"sat.delta", "Plays only what the saturation added, without the clean source"},
    {"sat.dc", "Removes the constant offset created by distortion"},
    {"sat.ag", "Matches the loudness of the processed signal to the input, for a fair comparison"},
    {"sibil.solo-rest", "Plays only the part without sibilance"},
    {"sibil.gain-rest", "Volume of everything except sibilance, in dB"},
    {"sibil.solo-s", "Plays only the detected S sounds"},
    {"sibil.gain-s", "Volume of the detected S sounds in dB. Lower it to de-ess"},
    {"sibil.level", "Quieter sounds than this are never treated as sibilance"},
    {"sibil.brightness", "Detection sensitivity. Higher values find more S sounds"},
    {"sibil.lookahead", "Lets the detector hear ahead by delaying the audio, so S sounds are caught from the start"},
    {"sibil.hold", "Keeps the S section open this long after detection stops, in ms"},
    {"sibil.fade", "Crossfade time in ms between the tonal part and the S part"},
    {"input", "Volume into the dynamics processor. Higher values hit the threshold harder"},
    {"domain", "TIME processes the waveform; SPEC processes every frequency band separately"},
    {"mode", "TIME: compressor/clipper or transient/sustain. SPEC: react to level (FREQ) or correlation (CORR)"},
    {"ratio", "How strongly levels above the threshold are turned down"},
    {"comp-knee", "How gradually compression starts around the threshold. 0 is an abrupt start"},
    {"corr-knee", "How gradually processing starts around the correlation threshold"},
    {"sc-channel", "Which input channels the detector listens to, so another signal can drive the dynamics"},
    {"delta", "Plays only what the processing removed or added"},
    {"sc-listen", "Plays the signal the detector is listening to"},
    {"morph", "Balance of clipper and compressor: 0 is pure clipping, 100 is pure compression"},
    {"feedback", "Where the compressor listens: 0 at its input, 100 at its own output"},
    {"clip-qual", "Keeps soft-knee peaks as loud as hard clipping would"},
    {"mute-trans", "Silences the transient (attack) part"},
    {"mute-sust", "Silences the sustain (body) part"},
    {"clip-knee", "Rounds the clipping corner. 0 is hard clipping, higher is softer"},
    {"fft-size", "Analysis size: larger is more precise in frequency, smaller is more precise in time"},
    {"fft-overlap", "How often the spectrum is updated. Higher is smoother but costs more CPU"},
    {"spectral-slope", "Tilts the threshold across the spectrum, so lows and highs react differently"},
    {"corr-slope", "Tilts the correlation threshold across the spectrum"},
    {"trans-gain", "Volume of the transient (attack) part"},
    {"sust-gain", "Volume of the sustain (body) part"},
    {"retrigger", "Shortest wait after hold before a new transient can be caught"},
    {"one-shot", "A new transient starts only after the level drops below the threshold and rises again"},
    {"corr-smoothing", "Smooths the correlation reading so processing does not jitter"},
    {"corr-impact", "Shifts the correlation processing between the left and right channels"},
    {"peak-rms", "What the detector measures: 0 reacts to peaks, 100 to average loudness"},
    {"peak-crest", "Makes the peak detector less sensitive than the average one, in dB. Works when both are blended"},
    {"corr-peak-crest", "Separates the peak and average correlation thresholds. Works when both are blended"},
    {"rms-time", "Time window used to measure average loudness"},
    {"tension", "Bends how levels below the threshold are read. Positive and negative bend opposite ways"},
    {"tension-floor", "Level under which TENSION has nothing to shape"},
    {"corr-tension-floor", "Correlation value under which TENSION has nothing to shape"},
    {"tension-hyst", "How much of the signal below the tension floor is let through"},
    {"threshold", "Level where processing starts"},
    {"corr-threshold", "Correlation value where processing starts"},
    {"thresh-hyst", "Keeps processing on until the level falls this far below the threshold"},
    {"corr-thresh-hyst", "Keeps processing on until correlation moves this far back past the threshold"},
    {"range", "The most gain reduction allowed, in dB"},
    {"adaptive", "0 uses a fixed threshold, 100 makes the threshold follow the signal level"},
    {"adap-time", "How slowly the adaptive threshold follows the signal"},
    {"offset", "Sets the adaptive threshold above or below the measured signal level"},
    {"corr-offset", "Sets the adaptive correlation threshold above or below the measured value"},
    {"lookahead", "Delays the audio so gain reduction can start before a peak arrives, up to 30 ms"},
    {"lookahead-curve", "Shape of the gain ramp inside the lookahead time"},
    {"processor-attack", "How fast gain reduction comes in. MD switches between ms and note lengths"},
    {"attack-curve", "Bends the attack: 0 is straight, other values start faster or slower"},
    {"processor-hold", "How long reduction stays before release begins"},
    {"processor-release-peak", "How fast gain comes back after peaks"},
    {"processor-release-rms", "How fast gain comes back after sustained loud parts"},
    {"release-curve", "Bends the release: 0 is straight, other values recover faster or slower at first"},
    {"auto-rel", "Lengthens release automatically when processing has been busy"},
    {"rel-memory", "How far back auto-release remembers"},
    {"rel-depth", "How much the strength of past processing affects auto-release"},
    {"make-up", "Adds volume to replace what compression took away"},
    {"mix", "Balance between the untouched input and the processed signal"},
    {"output", "Final volume of the module"},
    {"true-peak", "Final limiter: keeps peaks between samples under -0.1 dBTP"},
    {"true-peak-rate", "Precision of true-peak detection: 4, 8 or 16 times oversampling"},
    {"bp-compensation-gain", "Level used to compare bypassed and processed sound at equal loudness"},
};

constexpr Hint controls[] {
    {"COLORS", "Opens the page where control and module colours are chosen"},
    {"CONNECT", "Opens unit linking and OSC settings"},
    {"ROUTING", "Opens the editor for serial and parallel signal routing"},
    {"SLOTS", "Opens the list of DAW automation slots and OSC addresses"},
    {"ABOUT", "Opens version and licence information"},
    {"ABT", "Opens version and licence information"},
    {"HISTORY", "Undoes or redoes your last changes"},
    {"UNDO", "Takes back the last change"},
    {"REDO", "Restores the change you just undid"},
    {"COMPARE", "Switches between two complete setups, A and B"},
    {"BYPASS", "Turns all processing of this unit off, to compare with the raw input"},
    {"COPY", "Copies the routing and settings of the whole unit"},
    {"PASTE", "Replaces this unit with the copied setup"},
    {"ZOOM", "Makes the whole interface larger or smaller. 100 is normal"},
    {"WINDOW", "Width and height of the plugin window"},
    {"WIN-S", "Width in columns and height in rows of the plugin window"},
    {"WIDTH", "Plugin window width in columns"},
    {"HEIGHT", "Plugin window height in rows"},
    {"BM-DOCK", "How many slots the bottom dock has. HIDE removes the dock from view"},
    {"OSC", "Turns remote control over OSC on or off"},
    {"HOST&PORTS", "Network address and ports used for OSC"},
    {"INPORT", "UDP port on which OSC messages are received"},
    {"OUTPORT", "UDP port to which OSC messages are sent"},
    {"HOST", "Computer name or IP address that receives OSC messages"},
    {"UNIT-N", "Number that identifies this unit when units are linked"},
    {"SND", "Sends your changes to linked units. Drag onto another unit to link them"},
    {"RCV", "Accepts changes coming from linked units"},
    {"LINKING", "Shows which units send to and receive from this one"},
    {"SENT", "The unit and track that receive your changes"},
    {"RCVED", "The unit and track whose changes you receive"},
    {"INSLINK", "Chooses which instance this one is linked with"},
    {"CH-IN", "Which input channels this instance processes"},
    {"MUT", "Silences the output; the sidechain keeps receiving the signal"},
    {"SOL", "Plays only the input channels of this instance"},
    {"NOTE-S", "Note lengths follow the DAW tempo or your own BPM value"},
    {"BPM", "Your own tempo, used when NOTE-S is set to manual"},
    {"XOVERS", "Number of split points. 0 processes the whole range as one band"},
    {"AUTO-S", "Automatically solos the band you select"},
    {"MODE-S", "EXCL solos one band at a time; INCL lets several bands be soloed"},
    {"PRESET", "Loads a saved set of EQ filters"},
    {"FILTER TYPE", "Shape of the selected filter: bell, shelf, cut and so on"},
    {"FILTER ORDER", "Steepness of the selected filter. Higher is sharper"},
    {"FILTER FREQ", "Frequency the selected filter works at"},
    {"FILTER BW", "Width of the selected filter in octaves"},
    {"FILTER GAIN", "Boost or cut in dB. With PH on it sets the phase angle instead"},
    {"SORT", "Reorders the filters by frequency and type"},
    {"POS", "Shows the current stereo rotation angle and right-channel flip"},
    {"SYNC", "Shares the detection settings with another SBL, so both find S sounds the same way"},
    {"BP", "Skips this module without losing its settings"},
    {"DROP", "Drop an audio file here, or click to load one, as the NST source"},
    {"ACTIONS", "Starts or stops generating audio"},
    {"nst-render-progress", "Progress of the current generation and time spent"},
    {"WEIGHTS", "Loads the model files, or opens the download page"},
    {"dcl-repaired-count", "How many clicks have been repaired. CLEAR starts counting again"},
    {"DRAGS", "Drag voice 1, voice 2 or both out of the plugin as a WAV file"},
    {"SAVES", "Saves voice 1, voice 2 or both as a WAV file"},
    {"FORCE", "How far NST moves away from the source audio"},
    {"STEPS", "Number of generation steps. More steps take longer"},
    {"SEED-1", "Random seed of voice 1. RANDOM picks a new one"},
    {"SEED-2", "Random seed of voice 2. RANDOM picks a new one"},
    {"CHUNKS", "Renders long audio in several overlapping pieces"},
    {"PROMPT", "Text describing the sound you want NST to make"},
    {"NEGATIVE PROMPT", "Text describing what you do not want to hear"},
    {"CFG", "How strictly the result follows the prompt. 1 is off"},
    {"APG", "Adaptive guidance. Works only when CFG is above 1"},
    {"MT", "Silences this signal"},
    {"DT", "Plays only the difference the processing makes"},
    {"RP", "Shows speed as a rate or as semitones"},
    {"MD", "Switches the time value between milliseconds and note lengths"},
    {"PH", "Makes the filter change only phase, not volume"},
    {"SOLO", "Plays only this frequency band"},
    {"LSN", "Plays the signal the detector is listening to"},
    {"1", "A new transient starts only after the level drops and rises again"},
    {"04", "True-peak detection with 4 times oversampling"},
    {"08", "True-peak detection with 8 times oversampling"},
    {"16", "True-peak detection with 16 times oversampling"},
};

constexpr Hint modules[] {
    {"EQL", "Equaliser with a set of editable filters"},
    {"DYN", "Compressor, clipper and transient shaper, on the waveform or per frequency"},
    {"NST", "Generates new audio from a source file and a text description"},
    {"SAT", "Distortion with separate volume for each harmonic H1 to H8"},
    {"SBL", "Separates S sounds from the rest, with a volume for each part"},
    {"LSN", "Monitoring: listen to left, right, mid or side alone"},
    {"GN", "Volume of the stereo, left, right, mid and side signals"},
    {"DL", "Moves the stereo signal or one channel earlier or later in time"},
    {"PHS", "Rotates the phase of the stereo signal or one channel"},
    {"PAN", "Chooses where the left and right inputs sit in the stereo field"},
    {"MSB", "Pans the mid part and the side part separately"},
    {"ORT", "Rotates the stereo image; FLR flips the right channel"},
    {"SHR", "Adds some of one channel into the other"},
    {"RCT", "Rectifies the waveform, half-wave or full-wave"},
    {"CMB", "Widens the sound with two complementary comb filters"},
    {"SFT", "Pitch-shifts everything above the FREQ split point"},
    {"VSD", "Speeds up or slows down each note or hit, with or without changing pitch"},
    {"DCL", "Finds short clicks and repairs them"},
    {"ANA", "Meters, waveform, spectrum and stereo correlation views"},
};

constexpr Hint identities[] {
    {"dock-sort-overlay", "Drag a pinned tile to a new place in the dock"},
    {"position-readout", "Shows the current stereo rotation angle and right-channel flip"},
    {"sample-rate", "Sample rate of the DAW and the delay the plugin adds"},
    {"status", "FREE: the OSC input port is available. BUSY: something else is using it"},
    {"preset-list", "Click a preset to load its EQ filters"},
    {"eql-preset-add", "Saves the current filters as a new preset"},
    {"eql-preset-save", "Overwrites the selected preset with the current filters"},
    {"eql-preset-rename", "Renames the selected preset"},
    {"eql-preset-default", "New EQL modules will start with this preset"},
    {"eql-preset-delete", "Deletes the selected preset. NONE cannot be deleted"},
    {"eql-filter-add", "Adds a new filter and selects it"},
    {"eql-filter-delete", "Deletes the selected filter. The last one cannot be deleted"},
    {"eql-filter-copy", "Copies the settings of the selected filter"},
    {"eql-filter-paste", "Puts the copied settings onto the selected filter"},
    {"ALL\nCOPY", "Copies all filters of this EQ"},
    {"ALL\nPASTE", "Replaces all filters with the copied ones"},
    {"module-copy-settings", "Copies the settings of this module"},
    {"module-paste-settings", "Pastes settings copied from a module of the same type"},
    {"routing.containers", "Shows or hides the outlines of parallel groups"},
    {"unit-clippn", "How many times the unit output went over 0 dB"},
    {"instance-clippn", "How many times this instance output went over 0 dB"},
    {"copy-slot-osc", "Copies the OSC address of this slot to the clipboard"},
    {"clip-clear", "Sets the clip counter back to zero"},
    {"unit-link-status", "Lights up when linked changes are sent or received"},
    {"Sort dock", "Turns rearranging of dock tiles on or off"},
    {"Collapse or expand dock", "Switches between the full window and a small dock-only window"},
    {"Vertical dock", "Turns the small dock window vertical. Collapse the window first"},
    {"window-drag-handle", "Drag the top edge to move the window"},
    {"unit-copy-settings", "Copies the routing and settings of the whole unit"},
    {"unit-paste-settings", "Replaces this unit with the copied setup"},
    {"instance-copy-all", "Copies all settings of the selected instance"},
    {"instance-paste-all", "Puts the copied settings onto this instance"},
    {"dock-sort", "Turns rearranging of dock tiles on or off"},
    {"dock-collapse", "Switches between the full window and a small dock-only window"},
    {"dock-vertical", "Turns the small dock window between horizontal and vertical"},
    {"routing-back", "Goes back from ROUTING to the main page"},
    {"about-back", "Goes back from ABOUT to the main page"},
    {"colors-back", "Goes back from COLORS to the main page"},
    {"routing-vertical-scroll", "Scrolls the routing graph up and down"},
    {"routing-horizontal-scroll", "Scrolls the routing graph left and right"},
    {"colors-vertical-scroll", "Scrolls the colour list up and down"},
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
        return "Silences this signal, or brings it back";
    if (key.endsWith(".bypass")) return "Skips processing but keeps the settings";
    if (key.endsWith(".hidden")) return "Hides these controls; the sound is not affected";
    return {};
}

juce::String slotHint()
{
    return "Ctrl+Shift-click assigns this control to a DAW automation slot, or removes it";
}

juce::String scrollHint(const juce::String& id, const juce::String& title)
{
    if (id == "quick-access-scroll") return "Scrolls through the controls pinned to the dock";
    if (id == "host-slots-scroll") return "Scrolls through the automation slots";
    if (id == "pinned-instance-vertical-scroll") return "Scrolls the page up and down";
    if (title == "DMCS") return "Scrolls through the SAT dynamics controls";
    if (title == "HARMNCS") return "Scrolls through the SAT harmonic controls";
    if (title == "MODULES") return "Scrolls the list of modules to add. Click the name to switch the row to UNIT";
    if (id == "nst-scroll") return "Scrolls the NST settings; the current NST status is shown while help is off";
    if (title.contains("FILTERS")) return "Scrolls through the EQ filters";
    if (title.contains("EQL")) return "Click the EQL name to switch between presets and filter settings";
    if (id == "unit-main-scroll") return "Scrolls the UNIT row. Click the name to switch the row to INST";
    if (id == "instance-main-scroll") return "Scrolls the INST row. Click the name to switch the row to XOVER";
    if (id == "xover-main-scroll") return "Scrolls the XOVER row. Click the name to switch the row to MODULES";
    return title == "VSCR" ? "Scrolls up and down" : "Scrolls left and right";
}

// Embedded buttons are ordinary JUCE buttons, but the same short caption is
// reused for several different operations. Describe the action in the context
// of its parent field instead of providing a generic CP/PT/ADD description.
juce::String embeddedActionHint(juce::Button& button)
{
    if (!bool(button.getProperties().getWithDefault("embeddedControlButton", false))) return {};
    if (button.getComponentID().startsWith("eql-preset-"))
        if (auto hint = lookup(button.getComponentID(), identities); hint.isNotEmpty()) return hint;
    // A parameter button describes its own parameter: one caption can mean different things.
    if (const auto* accessory = dynamic_cast<const AccessoryButton*>(&button))
        if (auto hint = parameterHint(accessory->getParameterId()); hint.isNotEmpty()) return hint;
    const auto label = caption(button.getButtonText());
    const auto* field = button.findParentComponentOfClass<ParameterField>();
    const auto owner = field != nullptr ? caption(field->getTitleText()) : juce::String();

    if (const auto* parameter = dynamic_cast<const ParameterControl*>(field);
        parameter != nullptr && parameter->getParameterId().endsWith("_impact"))
    {
        if (label == "L") return "Adds the right channel into the left";
        if (label == "R") return "Adds the left channel into the right";
    }
    if (label == "FREE" || label == "BUSY") return lookup("status", identities);
    if (label == "CATB") return "Copies setup A over setup B";
    if (label == "CBTA") return "Copies setup B over setup A";
    if (label == "BP") return "Skips this module. Click again to bring it back";
    if (button.getComponentID() == "module-up") return "Moves the module one step earlier in the signal chain";
    if (button.getComponentID() == "module-down") return "Moves the module one step later in the signal chain";
    if (button.getComponentID() == "module-delete") return "Removes the module. Ctrl-click also resets its settings";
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
    if (label == "?") return "Turns these hover hints on or off";
    if (label == "HIDE" && owner == "BM-DOCK") return "Hides or shows the dock. Pinned controls stay pinned";
    if (label == "RANDOM" && (owner == "SEED-1" || owner == "SEED-2"))
        return "Picks a new random seed for this voice";
    if (label == "ADD" || label == "AD") return "Adds a new filter and selects it";
    if (label == "SR") return lookup("SORT", controls);
    if (label == "DEL" || label == "DL") return "Deletes the selected filter. The last one cannot be deleted";
    if (label == "CN") return lookup("routing.containers", identities);
    if (auto hint = lookup(label, controls); hint.isNotEmpty()) return hint;
    return label.isNotEmpty() ? "Click to perform this action" : juce::String();
}

juce::String forControl(juce::Component& component, juce::Point<int> point)
{
    if (component.getName() == "SEARCH") return {};
    auto& properties = component.getProperties();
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
            return "Lights up when a change is sent to a linked unit";
        if (content.contains(point) && point.y >= content.getBottom() - controlContentRowHeight(component.getHeight()))
            return "Lights up when a change arrives from a linked unit";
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
        if (indicator == 1) return "Turns this setting off for comparison and keeps its value";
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
            return "Frequency where two bands meet. Click the name to show the next split point";
        if (title.isEmpty()) return {};
        if (dynamic_cast<PushControl*>(field) != nullptr)
            return bool(properties.getWithDefault("pushPicksItem", false))
                ? "Click name to select" : "Click to run this action";
        if (auto* choice = dynamic_cast<ChoiceField*>(field); choice != nullptr && choice->hasToggleAppearance())
            return "Click ON/OFF to change the state";
        if (dynamic_cast<ChoiceField*>(field) != nullptr)
            return "Click for the next option; right-click or Shift-click for the previous one";
        if (auto* text = dynamic_cast<TextControl*>(field); text != nullptr && !text->isEditable())
            return "Displays the current value";
        if (dynamic_cast<ParameterControl*>(field) != nullptr)
            return "Drag to change the value, or click to type it";
        return "Click to edit the value";
    }

    if (id.startsWith("host-slot-"))
        return "Drag the slot to move it. Ctrl+Shift-click clears it";
    if (id.startsWith("routing.compensation."))
        return "Lowers the input of each parallel branch so that together they are not louder";
    if (id.startsWith("routing.petal."))
    {
        if (id.endsWith(".before")) return "Click or drop here to insert an instance before this one";
        if (id.endsWith(".after")) return "Click or drop here to insert an instance after this one";
        if (id.endsWith(".above")) return "Click or drop here to add a parallel branch above";
        return "Click or drop here to add a parallel branch below";
    }
    if (auto* tile = dynamic_cast<BoxTextButton*>(&component))
    {
        if (tile->isQuickActionButtonAt(point))
            return "Shows or hides the extra buttons of this tile";
        const auto text = tile->getButtonText();
        const auto title = caption(bool(properties.getWithDefault("rowReadout", false))
            ? text.upToFirstOccurrenceOf("\n", false, false) : text);
        if (id.startsWith("routing.instance."))
        {
            switch (tile->bottomIndicatorAt(point))
            {
                case 1: return "Silences this instance; its sidechain still receives the signal";
                case 2: return "Lets the signal pass through this instance unprocessed";
                default: break;
            }
            return "OPEN shows this instance. Shift-click the name to rename it";
        }
        if (id.startsWith("module-type-"))
        {
            const auto purpose = lookup(title, modules);
            return purpose.isNotEmpty() ? purpose : juce::String("Click to add the module. Drag to reorder this list");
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

    graphics.setColour(ava::ui_svg::textColourFor(ava::ui_svg::ColourSource::artwork));
    graphics.setFont(makeUiFont());
    const auto area = bounds.reduced(2 * uiGap, uiGap);
    const auto lines = juce::jmax(1, int(float(area.getHeight()) / makeUiFont().getHeight()));
    graphics.drawFittedText(text, area, juce::Justification::centred, lines, 1.0f);
}
