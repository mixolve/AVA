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
    {"nst.strength", "Strength: how far the result moves from the source"},
    {"nst.steps", "Number of generation steps. More steps take longer to render"},
    {"nst.mode", "Generates one voice or two voices, each with its own seed"},
    {"nst.cfg", "Classifier-free guidance: how strictly the prompt is followed. 1 is off"},
    {"nst.apg", "Adaptive projected guidance: tames strong guidance. Needs CFG above 1"},
    {"nst.seed-left", "Random seed of voice 1. The same seed and settings give the same result"},
    {"nst.seed-right", "Random seed of voice 2. The same seed and settings give the same result"},
    {"nst.chunks", "Chunks: renders long audio in overlapping pieces"},
    {"sibil.noise", "Noise: how noisy a sound must be to count as sibilance"},
    {"lc", "Left centre: left channel in both speakers"},
    {"rc", "Right centre: right channel in both speakers"},
    {"mc", "Mid centre: mid signal (L+R) in both speakers"},
    {"sc", "Side centre: side signal (L-R) in both speakers"},
    {"ll", "Left only, in the left speaker"},
    {"rr", "Right only, in the right speaker"},
    {"ss", "Side stereo: side signal with opposite polarity left and right"},
    {"ms+3", "Mid and side monitoring 3 dB louder"},
    {"stereo.gain", "Volume of both channels in dB. The lowest value mutes"},
    {"left.gain", "Volume of the left channel in dB. The lowest value mutes"},
    {"right.gain", "Volume of the right channel in dB. The lowest value mutes"},
    {"mid.gain", "Mid volume in dB (what L and R share). Lowest mutes"},
    {"side.gain", "Side volume in dB (L-R difference). Lowest mutes"},
    {"stereo.delay", "Shifts both channels in time, in ms. Positive is later, negative is earlier"},
    {"left.delay", "Shifts the left channel in time, in ms. Positive is later, negative is earlier"},
    {"right.delay", "Shifts the right channel in time, in ms. Positive is later, negative is earlier"},
    {"stereo.phase", "Stereo phase rotation of both channels, in degrees"},
    {"left.phase", "Left channel phase rotation, on top of stereo"},
    {"right.phase", "Right channel phase rotation, on top of stereo"},
    {"left.pan", "Left input position: -100 left, 0 centre, 100 right"},
    {"right.pan", "Right input position: -100 left, 0 centre, 100 right"},
    {"law", "Pan law: attenuation of a panned input toward the centre, in dB"},
    {"impact", "Adds this percentage of one channel into the other"},
    {"direction", "Chooses which channel receives the signal added by IMPACT"},
    {"mid.balance", "Pans only the mid part (what L and R share) to the left or right"},
    {"side.balance", "Pans only the side part (L-R difference) to the left or right"},
    {"degree", "Rotates the whole stereo image by an angle in degrees"},
    {"flip-right", "Inverts the right channel of the rotated signal"},
    {"hpos", "Half-wave positive: keeps only the positive half"},
    {"hneg", "Half-wave negative: keeps only the negative half"},
    {"fpos", "Full-wave positive: folds the negative half up"},
    {"fneg", "Full-wave negative: folds the positive half down"},
    {"comb.count", "Comb bands: how many the comb splits into. 0 is off"},
    {"comb.shift", "Comb shift along frequency; Haas: phase, 50 = 180"},
    {"comb.mix", "Comb mix: dry and widened signal balance"},
    {"mts.haas-left", "Haas: left delay, negative is earlier"},
    {"mts.haas-right", "Haas: right delay, negative is earlier"},
    {"shift.pitch", "Transposes the part of the sound above FREQ, in semitones"},
    {"shift.freq", "Split frequency: only sound above it is pitch-shifted"},
    {"shift.order", "Split filter order. Higher separates the parts more sharply"},
    {"shift.q", "Split filter resonance around the split frequency"},
    {"shift.gain-orig", "Original part volume, below the split"},
    {"shift.gain-pitched", "Pitch-shifted part volume, above the split"},
    {"shift.solo-orig", "Solo of the original part, below the split"},
    {"shift.solo-pitched", "Solo of the pitch-shifted part, above the split"},
    {"shift.window", "Analysis window: short keeps attacks, long keeps tone"},
    {"shift.pitch-mode", "Pitch mode: favours speed, quality or consistency"},
    {"shift.detector", "Attack detector: compound, percussive or soft"},
    {"shift.transients", "Transients: crisp, mixed or smooth attacks"},
    {"shift.independent-phase", "Independent phase: each frequency band processed on its own"},
    {"varispeed.rate", "Playback rate of each note. 1 is unchanged"},
    {"varispeed.preserve", "Preserve pitch: speed changes, pitch stays"},
    {"varispeed.units", "Rate units: multiplier or semitones"},
    {"varispeed.quality", "Time-stretching quality"},
    {"varispeed.threshold", "Threshold: level a note must reach to start a fragment"},
    {"varispeed.retrigger", "Retrigger: shortest time between fragments, in ms"},
    {"varispeed.crossfade", "Crossfade between fragments, in ms"},
    {"sat.drive", "Input gain into the saturation, odd harmonics only"},
    {"sat.h2-solo", "Hear only what this knob adds"},
    {"sat.h3-solo", "Hear only what this knob adds"},
    {"sat.h4-solo", "Hear only what this knob adds"},
    {"sat.h5-solo", "Hear only what this knob adds"},
    {"sat.h6-solo", "Hear only what this knob adds"},
    {"sat.h7-solo", "Hear only what this knob adds"},
    {"sat.h8-solo", "Hear only what this knob adds"},
    {"sat.even-solo", "Hear only what this knob adds"},
    {"sat.odd-solo", "Hear only what this knob adds"},
    {"sat.even-curve", "How sharp the bend is: higher gives louder upper harmonics"},
    {"sat.odd-curve", "How sharp the bend is: higher gives louder upper harmonics"},
    {"sat.even", "Even saturation amount, independent of input gain"},
    {"sat.odd", "Odd saturation amount, independent of input gain"},
    {"sat.h1", "Clean source level. -99 removes it"},
    {"sat.h2", "Harmonic 2 level. -99 removes it"},
    {"sat.h3", "Harmonic 3 level. -99 removes it"},
    {"sat.h4", "Harmonic 4 level. -99 removes it"},
    {"sat.h5", "Harmonic 5 level. -99 removes it"},
    {"sat.h2.phase", "Inverts harmonic 2"},
    {"sat.h3.phase", "Inverts harmonic 3"},
    {"sat.h4.phase", "Inverts harmonic 4"},
    {"sat.h6", "Harmonic 6 level. -99 removes it"},
    {"sat.h7", "Harmonic 7 level. -99 removes it"},
    {"sat.h8", "Harmonic 8 level. -99 removes it"},
    {"sat.h1.phase", "Inverts the clean source"},
    {"sat.h6.phase", "Inverts harmonic 6"},
    {"sat.h7.phase", "Inverts harmonic 7"},
    {"sat.h8.phase", "Inverts harmonic 8"},
    {"sat.h5.phase", "Inverts harmonic 5"},
    {"sat.dynamics", "Dynamics amount: positive distorts loud parts, negative quiet"},
    {"sat.dynamics-attack", "Dynamics attack time, in ms"},
    {"sat.dynamics-release", "Dynamics release time, in ms"},
    {"sat.dynamics-sensitivity", "Dynamics threshold: level of half effect, in dB"},
    {"sat.dynamics-knee", "Dynamics knee: transition width, in dB"},
    {"mts.side", "Side from two bent passes, one flipped: width in dB"},
    {"mts.asym-balance", "Keeps this Side from making one channel louder"},
    {"mts.asym-floor", "Half-waves quieter than this are not counted, in dB"},
    {"mts.asym", "Side from the difference of upper and lower half-waves"},
    {"mts.odd-turn", "Turns this Side 90 degrees so no channel gets louder"},
    {"mts.odd", "Odd harmonics in the Side only, turned 90 degrees; adds 5 ms of delay"},
    {"mts.side-mid", "How far BIAS reaches into the Mid: 0 leaves it alone"},
    {"mts.side-balance", "Keeps BIAS from making one channel louder"},
    {"dcl.sensitivity", "Sensitivity of click detection"},
    {"dcl.width", "Longest click to repair, in ms"},
    {"dcl.delta", "Delta: plays only the removed clicks"},
    {"mts.amount", "RANDOM strength"},
    {"mts.seed", "Which fixed random pattern"},
    {"mts.oversample", "Oversampling of BIAS, ASYM and ODD: less aliasing, more CPU"},
    {"mts.mode", "Channels differ by PHASE or by LEVEL across frequency"},
    {"mts.type", "STATIC: regular comb. RANDOM: random pattern"},
    {"mts.width", "LEVEL: width of a band going to one side"},
    {"mts.period", "Seconds there and back; from 1k click steps, Shift back"},
    {"mts.move", "The pattern drifts at random; SEED is off"},
    {"mts.window", "Window in samples (= added delay); below: overlap"},
    {"mts.protect", "Below this frequency nothing is widened"},
    {"mts.protect-top", "Above this frequency nothing is widened; 20000: off"},
    {"lcr.center", "Volume of what left and right share"},
    {"lcr.sides", "Volume of what is left over on both sides"},
    {"lcr.left", "Leftover volume apart: top is left, bottom is right"},
    {"lcr.right", "Volume of the leftover on the right"},
    {"lcr.method", "CENTRE: middle only. PRIMARY: all shared sound, in place"},
    {"lcr.window", "Window in samples (= added delay); below: overlap"},
    {"lcr.overlap", "Windows per window length: more is smoother, more CPU"},
    {"lcr.smooth", "Averaging, ms: top compares L/R, bottom the split"},
    {"lcr.mask-smooth", "Averaging time of the separation; less warbling"},
    {"sat.mix", "Dry and saturated balance"},
    {"sat.output", "Output volume"},
    {"sat.oversample", "Oversampling: less aliasing, more CPU and latency"},
    {"sat.delta", "Delta: plays only what saturation added"},
    {"sat.dc", "DC filter: removes the constant offset"},
    {"sat.ag", "Auto gain: matches output loudness to input"},
    {"sibil.solo-rest", "Tonal solo: everything except sibilance"},
    {"sibil.gain-rest", "Tonal gain: volume of everything except sibilance"},
    {"sibil.solo-s", "Sibilance solo"},
    {"sibil.gain-s", "Sibilance gain, in dB"},
    {"sibil.level", "Detector level: quieter sounds are ignored"},
    {"sibil.brightness", "Sensitivity of sibilance detection"},
    {"sibil.lookahead", "Lookahead: detector hears ahead, adds delay"},
    {"sibil.hold", "Hold time after detection stops, in ms"},
    {"sibil.fade", "Crossfade between tonal and sibilance parts, in ms"},
    {"input", "Input volume"},
    {"domain", "Domain: waveform (TIME) or spectrum (SPEC)"},
    {"mode", "Processing mode"},
    {"ratio", "Compression ratio"},
    {"comp-knee", "Compressor knee: how gradually it starts"},
    {"corr-knee", "Correlation knee: how gradually it starts"},
    {"sc-channel", "Sidechain channel the detector listens to"},
    {"delta", "Delta: plays only what was removed or added"},
    {"sc-listen", "Sidechain listen: plays the detector signal"},
    {"morph", "Morph: 0 is clipping, 100 is compression"},
    {"feedback", "Feedback: compressor listens to input (0) or output (100)"},
    {"clip-equal-peaks", "Equal peaks: makes up the level the soft knee takes off the peaks"},
    {"mute-trans", "Mute transient (attack) part"},
    {"mute-sust", "Mute sustain (body) part"},
    {"clip-knee", "Clipper knee: 0 is hard, higher is softer"},
    {"fft-size", "Analysis size: frequency precision against time precision"},
    {"fft-overlap", "Analysis overlap: higher is smoother, more CPU"},
    {"spectral-slope", "Spectral slope: tilts the threshold across frequencies"},
    {"corr-slope", "Correlation slope: tilts its threshold across frequencies"},
    {"trans-gain", "Transient (attack) gain"},
    {"sust-gain", "Sustain (body) gain"},
    {"retrigger", "Retrigger: shortest wait before a new transient"},
    {"one-shot", "One shot: retriggers only after the level drops"},
    {"corr-smoothing", "Correlation smoothing"},
    {"corr-impact", "Correlation impact: shifts processing between left and right"},
    {"peak-rms", "Peak to RMS detector: 0 peaks, 100 average"},
    {"peak-crest", "Peak offset against RMS, in dB"},
    {"corr-peak-crest", "Correlation peak and average threshold offset"},
    {"rms-time", "RMS averaging time"},
    {"tension", "Tension: bends levels below the threshold"},
    {"tension-floor", "Tension floor: nothing is shaped below it"},
    {"corr-tension-floor", "Correlation tension floor"},
    {"tension-hyst", "Tension hysteresis: how much below the floor passes"},
    {"threshold", "Threshold: level where processing starts"},
    {"corr-threshold", "Correlation threshold"},
    {"thresh-hyst", "Threshold hysteresis: how far below processing holds"},
    {"corr-thresh-hyst", "Correlation threshold hysteresis"},
    {"range", "Maximum gain reduction, in dB"},
    {"adaptive", "Adaptive threshold amount: 0 fixed, 100 follows level"},
    {"adap-time", "Adaptive threshold time"},
    {"offset", "Adaptive threshold offset"},
    {"corr-offset", "Adaptive correlation threshold offset"},
    {"lookahead", "Lookahead: reduction starts before peaks"},
    {"lookahead-curve", "Lookahead curve"},
    {"processor-attack", "Attack time"},
    {"attack-curve", "Attack curve: 0 is straight"},
    {"processor-hold", "Hold time before release"},
    {"processor-release-peak", "Release after peaks"},
    {"processor-release-rms", "Release after sustained loud parts"},
    {"release-curve", "Release curve: 0 is straight"},
    {"auto-rel", "Auto release: longer after busy processing"},
    {"rel-memory", "Release memory of auto release"},
    {"rel-depth", "Release depth of auto release"},
    {"make-up", "Make-up gain"},
    {"mix", "Dry and processed balance"},
    {"output", "Output volume"},
    {"true-peak", "True peak limiter at -0.1 dBTP"},
    {"true-peak-rate", "True peak precision: 4, 8 or 16 times"},
    {"bp-compensation-gain", "Bypass compensation gain for equal loudness"},
};

constexpr Hint controls[] {
    {"COLORS", "Opens the page where control and module colours are chosen"},
    {"CONNECT", "Opens unit linking and OSC settings"},
    {"ROUTING", "Opens the editor for serial and parallel signal routing"},
    {"SLOTS", "Opens the list of DAW automation slots and OSC addresses"},
    {"ABOUT", "Opens version and licence information"},
    {"AT", "About: version and licences"},
    {"HISTORY", "Undoes or redoes your last changes"},
    {"UNDO", "Takes back the last change"},
    {"REDO", "Restores the change you just undid"},
    {"COMPARE", "Switches between two complete setups, A and B"},
    {"BYPASS", "Turns all processing of this unit off, to compare with the raw input"},
    {"COPY", "Copies the routing and settings of the whole unit"},
    {"PASTE", "Replaces this unit with the copied setup"},
    {"CA", "Folds all modules, or unfolds them all"},
    {"ZOOM", "Makes the whole interface larger or smaller. 100 is normal"},
    {"WINDOW", "Window height"},
    {"WIN-S", "Window height in rows"},
    {"HEIGHT", "Plugin window height in rows"},
    {"DOCK", "Dock slot count when the dock is collapsed"},
    {"OSC", "Open Sound Control remote on or off"},
    {"HOST&PORTS", "OSC network address and ports"},
    {"INPORT", "Input port for OSC"},
    {"OUTPORT", "Output port for OSC"},
    {"HOST", "Computer name or IP address that receives OSC messages"},
    {"UNIT-N", "Unit number"},
    {"SND", "Send changes to linked units"},
    {"RCV", "Receive changes from linked units"},
    {"LINKING", "Shows which units send to and receive from this one"},
    {"SENT", "Sent to: unit and track"},
    {"RCVED", "Received from: unit and track"},
    {"INSLINK", "Instance link partner"},
    {"CH-IN", "Input channels of this instance"},
    {"MUT", "Mute: silences the output"},
    {"SOL", "Solo of this instance"},
    {"NOTE-S", "Note sync: DAW tempo or your own"},
    {"BPM", "Beats per minute: your own tempo"},
    {"XOVERS", "Crossover split point count"},
    {"AUTO-S", "Auto solo of the selected band"},
    {"MODE-S", "Solo mode: exclusive or inclusive"},
    {"PRESETS", "Loads a saved state of the whole unit"},
    {"FILTER TYPE", "Filter type"},
    {"FILTER ORDER", "Filter order. Higher gives a steeper slope"},
    {"FILTER FREQ", "Filter frequency"},
    {"FILTER BW", "Filter bandwidth in octaves"},
    {"FILTER GAIN", "Filter gain in dB, or phase angle with PH on"},
    {"SORT", "Reorders the filters by frequency and type"},
    {"POS", "Shows the current stereo rotation angle and right-channel flip"},
    {"SYNC", "Shares the detection settings with another SBL, so both find S sounds the same way"},
    {"BP", "Skips this module without losing its settings"},
    {"DROP", "Drop an audio file here, or click to load one, as the NST source"},
    {"ACTIONS", "Starts or stops generating audio"},
    {"nst-render-progress", "Progress of the current generation and time spent"},
    {"WEIGHTS", "Loads the model files, or opens the download page"},
    {"ENGINE", "Generator: SA3 Stable Audio, ACE ACE-Step"},
    {"dcl-repaired-count", "How many clicks have been repaired. CLEAR starts counting again"},
    {"DRAGS", "Drag voice 1, voice 2 or both out of the plugin as a WAV file"},
    {"SAVES", "Saves voice 1, voice 2 or both as a WAV file"},
    {"POWER", "How far NST moves away from the source audio"},
    {"STEPS", "Number of generation steps. More steps take longer"},
    {"SEED-1", "Random seed of voice 1. RANDOM picks a new one"},
    {"SEED-2", "Random seed of voice 2. RANDOM picks a new one"},
    {"CHUNKS", "Chunks: overlapping pieces for long audio"},
    {"PROMPT", "Text describing the sound you want NST to make"},
    {"NEGATIVE PROMPT", "Text describing what you do not want to hear"},
    {"CFG", "Classifier-free guidance. 1 is off"},
    {"APG", "Adaptive projected guidance"},
    {"MT", "Mute"},
    {"DT", "Delta: plays only the difference the processing makes"},
    {"DELTA", "Plays only the difference the processing makes"},
    {"RP", "Rate or pitch (semitones) units"},
    {"MD", "Mode: milliseconds or note length"},
    {"PH", "Phase mode: the filter changes phase, not volume"},
    {"SOLO", "Plays only this frequency band"},
    {"LSN", "Listen to the detector signal"},
    {"1", "A new transient starts only after the level drops and rises again"},
    {"04", "True-peak detection with 4 times oversampling"},
    {"08", "True-peak detection with 8 times oversampling"},
    {"16", "True-peak detection with 16 times oversampling"},
};

constexpr Hint modules[] {
    {"EQL", "Equalizer: editable filters"},
    {"DYN", "Dynamics: compressor, clipper, transient shaper"},
    {"NST", "NST generator: new audio from a file and a prompt"},
    {"SAT", "Saturation: distortion by harmonics"},
    {"SBL", "Sibilance: separates S sounds"},
    {"LSN", "Listen: left, right, mid or side monitoring"},
    {"GN", "Gain: stereo, left, right, mid, side volume"},
    {"DL", "Delay: moves channels in time"},
    {"PHS", "Phase: rotates channel phase"},
    {"PAN", "Panorama: places left and right inputs"},
    {"MSB", "Mid/side balance: pans mid and side"},
    {"ORT", "Orthogonal rotation of the stereo image"},
    {"SHR", "Shear: adds one channel into the other"},
    {"RCT", "Rectifier: half-wave or full-wave"},
    {"CMB", "Comb widener: two complementary comb filters"},
    {"SFT", "Pitch shifter above a split frequency"},
    {"VSD", "Varispeed: speed of each note or hit"},
    {"DCL", "Declicker: repairs short clicks"},
    {"LCR", "Splits stereo into centre and sides, sets each volume"},
    {"MTS", "Mono to stereo: regular comb or random pattern"},
    {"ANA", "Analyzer: meters, waveform, spectrum, correlation"},
};

constexpr Hint identities[] {
    {"dock-sort-overlay", "Drag a pinned tile to a new place in the dock"},
    {"position-readout", "Shows the current stereo rotation angle and right-channel flip"},
    {"sample-rate", "Sample rate of the DAW and the delay the plugin adds"},
    {"status", "FREE: the OSC input port is available. BUSY: something else is using it"},
    {"preset-list", "Click a preset to load the unit settings"},
    {"unit-preset-add", "Add: saves the unit as a new preset"},
    {"unit-preset-save", "Save: overwrites the selected preset"},
    {"unit-preset-rename", "Rename the selected preset"},
    {"unit-preset-default", "Preset that new plugin instances start with"},
    {"unit-preset-delete", "Delete the selected preset"},
    {"unit-preset-folder", "Set folder: where this unit reads and saves presets"},
    {"eql-filter-add", "Adds a new filter and selects it"},
    {"eql-filter-delete", "Delete the selected filter"},
    {"eql-filter-copy", "Copy the selected filter"},
    {"eql-filter-paste", "Paste onto the selected filter"},
    {"ALL\nCOPY", "Copy all filters"},
    {"ALL\nPASTE", "Paste all filters"},
    {"module-copy-settings", "Copies the settings of this module"},
    {"module-paste-settings", "Pastes settings copied from a module of the same type"},
    {"routing.containers", "Shows or hides the outlines of parallel groups"},
    {"unit-clippn", "How many times the unit output went over 0 dB"},
    {"instance-clippn", "How many times this instance output went over 0 dB"},
    {"delete-slot", "Clears the selected slot"},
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
    {"dock-link-add", "Adds a link group"},
    {"dock-link-del", "Deletes the selected link group"},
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
    return {};
}

juce::String scrollHint(const juce::String& id, const juce::String& title)
{
    if (id == "quick-access-scroll") return "Dock";
    if (id == "host-slots-scroll") return "Automation slots";
    if (id == "pinned-instance-vertical-scroll") return "Vertical scroll";
    if (title == "HARMNCS") return "Harmonics";
    if (title == "DYNAMIC") return "Saturation dynamics";
    if (title == "SATURN") return "Stereo from saturation";
    if (title == "ACTIONS") return "Generation actions";
    if (title == "MODULES") return "Modules";
    if (title == "INSTS") return "Scrolls the instances. I, U, P switch this row";
    if (title == "UNITS") return "Scrolls the units. I, U, P switch this row";
    if (id == "nst-scroll") return "NST generator";
    if (title.contains("FILTERS")) return "Equalizer filters";
    if (title.contains("EQL")) return "Equalizer";
    if (id == "unit-main-scroll") return "Unit";
    if (id == "instance-main-scroll") return "Instance";
    if (id == "xover-main-scroll") return "Crossover";
    // A module's name tile; a second copy carries a number after the name.
    if (const auto purpose = lookup(title.trimCharactersAtEnd("0123456789"), modules); purpose.isNotEmpty())
        return purpose.upToFirstOccurrenceOf(":", false, false);
    return title == "VSCR" ? "Vertical scroll" : "Horizontal scroll";
}

// Embedded buttons are ordinary JUCE buttons, but the same short caption is
// reused for several different operations. Describe the action in the context
// of its parent field instead of providing a generic CP/PT/ADD description.
juce::String embeddedActionHint(juce::Button& button)
{
    if (!bool(button.getProperties().getWithDefault("embeddedControlButton", false))) return {};
    if (button.getComponentID().startsWith("eql-preset-")
        || button.getComponentID().startsWith("unit-preset-"))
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
    if (label == "CATB") return "Copy A to B";
    if (label == "CBTA") return "Copy B to A";
    if (label == "BP") return "Bypass the module";
    if (button.getComponentID() == "module-up") return "Up: earlier in the signal chain";
    if (button.getComponentID() == "module-down") return "Down: later in the signal chain";
    if (button.getComponentID() == "module-delete") return "Delete the module";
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
    if (label == "HIDE" && owner == "DOCK") return "Hides or shows the dock. Pinned controls stay pinned";
    if (label == "RANDOM" && (owner == "SEED-1" || owner == "SEED-2"))
        return "Picks a new random seed for this voice";
    if (label == "ADD" || label == "AD") return "Adds a new filter and selects it";
    if (label == "SR") return lookup("SORT", controls);
    if (label == "DEL" || label == "DL") return "Delete the selected filter";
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
        if (value->isBypassIndicatorAt(point)) return "Turns this setting off for comparison and keeps its value";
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
        return "Drag the slot to move it";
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
        if (bool(properties.getWithDefault("routingPinnedTile", false)))
        {
            const bool unit = bool(properties.getWithDefault("unitNavigationTile", false));
            switch (tile->bottomIndicatorAt(point))
            {
                case 0: return unit ? "Bypasses that unit in the host" : "Silences this instance";
                case 1: return "Moves this tile one place to the left";
                case 2: return "Moves this tile one place to the right";
                default: break;
            }
            return unit ? "Unit / track / slot. Click to open, drag the name to reorder"
                        : "Click to open this instance, drag the name to reorder";
        }
        if (tile->isQuickActionButtonAt(point))
            return "Shows or hides the extra buttons of this tile";
        const auto text = tile->getButtonText();
        const auto title = caption(bool(properties.getWithDefault("rowReadout", false))
            ? text.upToFirstOccurrenceOf("\n", false, false) : text);
        if (id.startsWith("routing.instance."))
        {
            switch (tile->bottomIndicatorAt(point))
            {
                case 0: return "Silences this instance; its sidechain still receives the signal";
                case 1: return "Lets the signal pass through this instance unprocessed";
                case 2: return "Deletes this instance";
                default: break;
            }
            return "OPEN shows this instance";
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
    if (dynamic_cast<juce::HyperlinkButton*>(&component) != nullptr) return {};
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
    const auto area = bounds.reduced(2 * uiGap, uiGap / 2);
    const auto lines = juce::jmax(1, int(float(area.getHeight()) / makeUiFont().getHeight()));
    graphics.drawFittedText(text, area, juce::Justification::centred, lines, 1.0f);
}
