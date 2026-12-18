#include "ControlHelp.h"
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
    {"nst.strength", "Sets how much NST changes the source during generation."},
    {"nst.steps", "Sets the number of generation steps."},
    {"nst.mode", "Selects whether NST generates one voice or two voices."},
    {"nst.cfg", "Controls how strongly generation follows the prompt. Guidance is off at 1."},
    {"nst.apg", "Sets adaptive projected guidance when CFG is above 1."},
    {"nst.seed-left", "Sets the random seed for voice 1."},
    {"nst.seed-right", "Sets the random seed for voice 2."},
    {"nst.chunks", "Sets the number of chunks used to process a long source."},
    {"sibil.noise", "Sets the minimum noisiness required for sibilance detection."},
    {"lc", "L-TO-C. Plays the left channel through both speakers."},
    {"rc", "R-TO-C. Plays the right channel through both speakers."},
    {"mc", "M-TO-C. Plays (Left + Right) / 2 through both speakers."},
    {"sc", "S-TO-C. Plays (Left - Right) / 2 through both speakers, in the same polarity."},
    {"ll", "L-TO-L. Keeps the left channel in place and silences the right."},
    {"rr", "R-TO-R. Keeps the right channel in place and silences the left."},
    {"ss", "S-TO-S. Plays the side component in stereo with opposite polarity on the right."},
    {"ms+3", "MS+3. Adds 3 dB to the monitored signal in the Mid and Side modes."},
    {"stereo.gain", "GN STEREO. Applies the same gain in dB to the left and right channels."},
    {"left.gain", "GN LEFT. Adjusts the left channel level in dB."},
    {"right.gain", "GN RIGHT. Adjusts the right channel level in dB."},
    {"mid.gain", "GN MID. Adjusts the common component of the stereo signal in dB."},
    {"side.gain", "GN SIDE. Adjusts the difference component in dB. Lower values narrow the stereo image."},
    {"stereo.delay", "Delays the left and right channels equally."},
    {"left.delay", "DL LEFT. Offsets the left channel in milliseconds. Compare against RIGHT to adjust relative timing."},
    {"right.delay", "DL RIGHT. Offsets the right channel in milliseconds. Compare against LEFT to adjust relative timing."},
    {"delay.link.opp", "Links channel delays in opposite directions."},
    {"stereo.phase", "PHS STEREO. Rotates the phase of both channels by the same angle."},
    {"left.phase", "PHS LEFT. Rotates the phase of the left channel in degrees."},
    {"right.phase", "PHS RIGHT. Rotates the phase of the right channel in degrees."},
    {"left.pan", "LEFT PAN. Moves the left input across the stereo output."},
    {"right.pan", "RIGHT PAN. Moves the right input across the stereo output."},
    {"law", "PAN LAW. Adjusts the gain compensation as a channel is panned towards the centre."},
    {"impact", "SHR IMPACT. Sets the amount of crossfeed between channels. DIRECT selects its direction."},
    {"direction", "SHR DIRECT. Selects the direction of the channel crossfeed."},
    {"mid.balance", "MSB MID. Moves the mid component across the stereo image."},
    {"side.balance", "MSB SIDE. Adjusts the balance of the side component."},
    {"degree", "ORT DEGREE. Rotates the two-channel signal by the selected angle."},
    {"flip-right", "ORT FLIP-R. Flips the right channel in the orthogonal stereo transform."},
    {"hpos", "HALFPOS. Keeps the positive half-wave and suppresses the negative half-wave."},
    {"hneg", "HALFNEG. Keeps the negative half-wave and suppresses the positive half-wave."},
    {"fpos", "FULLPOS. Folds negative samples into the positive half-wave."},
    {"fneg", "FULLNEG. Folds positive samples into the negative half-wave."},
    {"comb.count", "CMB COUNT. Sets the spacing of the comb teeth via its delay length. At zero the comb is inactive."},
    {"comb.shift", "CMB SHIFT. Offsets the comb teeth by up to half their spacing in either direction. COUNT changes the spacing itself."},
    {"comb.mix", "CMB MIX. Blends the comb-processed signal with the original."},
    {"shift.pitch", "SFT PITCH. Transposes the processed signal in semitones. Use PITCH-G and PITCH-S to hear it separately."},
    {"shift.freq", "SFT FREQ. Sets the split frequency in Hz. The low band stays unpitched and the high band uses PITCH."},
    {"shift.order", "SFT ORDER. Chooses the order of the crossover filters that split the original and pitch-processed bands."},
    {"shift.q", "SFT Q. Adjusts the crossover filter response around FREQ."},
    {"shift.gain-orig", "ORIG-G. Sets the level of the original branch before summing with the shifted branch."},
    {"shift.gain-pitched", "PITCH-G. Sets the level of the shifted branch before summing with the original."},
    {"shift.solo-orig", "ORIG-S. Monitors the original branch of SFT."},
    {"shift.solo-pitched", "PITCH-S. Monitors the processed branch of SFT."},
    {"shift.window", "SFT WINDOW. Chooses the processing window. Shorter windows track fast changes more closely; longer windows give finer frequency resolution."},
    {"shift.pitch-mode", "SFT MODE. Selects the pitch algorithm for the transposed branch."},
    {"shift.detector", "SFT DETECT. Selects how the pitch shifter detects the input material."},
    {"shift.transients", "SFT TRANS. Chooses how the pitch shifter handles transients."},
    {"shift.independent-phase", "IND-PH. Switches the pitch algorithm from laminar to independent phase handling."},
    {"varispeed.rate", "VSD RATE. Sets the playback speed multiplier. At 1 the original speed is unchanged. RP changes the display to the equivalent pitch shift in semitones."},
    {"varispeed.preserve", "PRESERV. Uses time stretching to change speed while keeping the original pitch."},
    {"varispeed.units", "RP. Switches between showing the varispeed amount as a rate multiplier or a pitch interval in semitones. The same underlying rate is kept."},
    {"varispeed.quality", "QUALITY. Selects the quality of the pitch-preserving time stretch."},
    {"varispeed.threshold", "VSD THRESH. Sets the level used to detect an event for retriggering the varispeed engine."},
    {"varispeed.retrigger", "VSD RETRIG. Sets the minimum time between detected onsets that can retrigger the engine."},
    {"varispeed.crossfade", "VSD FADE. Sets the crossfade length at varispeed transitions in milliseconds."},
    {"sat.drive", "Sets saturation input gain from −48 to +48 dB."},
    {"sat.even", "EVEN. SCALES EVEN DISTORTION, INCLUDING H2, H4, H6 AND H8. SET TO ZERO TO REMOVE THE EVEN COMPONENT."},
    {"sat.odd", "ODD. SCALES ODD DISTORTION, INCLUDING H3, H5 AND H7. H1 IS THE ORIGINAL SOURCE AND IS NOT AFFECTED BY ODD."},
    {"sat.h1", "H1. ORIGINAL SOURCE OF THE WET SIGNAL, AT 0 BY DEFAULT. -99 MUTES THE WET SOURCE; INV REVERSES ITS POLARITY. H1 IS EXCLUDED FROM DELTA AND IS INDEPENDENT OF EVEN, ODD AND IMPACT."},
    {"sat.h2", "H2. ADDS THE SECOND CHEBYSHEV HARMONIC IN DB. -99 DB IS MUTED. EVEN CONTROLS ITS LEVEL."},
    {"sat.h3", "H3. ADDS THE THIRD CHEBYSHEV HARMONIC IN DB. -99 DB IS MUTED. ODD CONTROLS ITS LEVEL."},
    {"sat.h4", "H4. ADDS THE FOURTH CHEBYSHEV HARMONIC IN DB. -99 DB IS MUTED. EVEN CONTROLS ITS LEVEL."},
    {"sat.h5", "H5. ADDS THE FIFTH CHEBYSHEV HARMONIC IN DB. -99 DB IS MUTED. ODD CONTROLS ITS LEVEL."},
    {"sat.h2.phase", "INV H2. INVERTS THE POLARITY OF H2 BY 180 DEGREES WITHOUT AFFECTING OTHER HARMONICS."},
    {"sat.h3.phase", "INV H3. INVERTS THE POLARITY OF H3 BY 180 DEGREES WITHOUT AFFECTING OTHER HARMONICS."},
    {"sat.h4.phase", "INV H4. INVERTS THE POLARITY OF H4 BY 180 DEGREES WITHOUT AFFECTING OTHER HARMONICS."},
    {"sat.h6", "H6. ADDS THE SIXTH AMPLITUDE-AWARE CHEBYSHEV HARMONIC. -99 IS MUTED. EVEN CONTROLS ITS LEVEL."},
    {"sat.h7", "H7. ADDS THE SEVENTH AMPLITUDE-AWARE CHEBYSHEV HARMONIC. -99 IS MUTED. ODD CONTROLS ITS LEVEL."},
    {"sat.h8", "H8. ADDS THE EIGHTH AMPLITUDE-AWARE CHEBYSHEV HARMONIC. -99 IS MUTED. EVEN CONTROLS ITS LEVEL."},
    {"sat.h1.phase", "INV H1. INVERTS THE ORIGINAL WET SOURCE BY 180 DEGREES; H1 IS NOT INCLUDED IN DELTA."},
    {"sat.h6.phase", "INV H6. INVERTS THE POLARITY OF THE SIXTH HARMONIC BY 180 DEGREES."},
    {"sat.h7.phase", "INV H7. INVERTS THE POLARITY OF THE SEVENTH HARMONIC BY 180 DEGREES."},
    {"sat.h8.phase", "INV H8. INVERTS THE POLARITY OF THE EIGHTH HARMONIC BY 180 DEGREES."},
    {"sat.h5.phase", "INV H5. INVERTS THE POLARITY OF H5 BY 180 DEGREES WITHOUT AFFECTING OTHER HARMONICS."},
    {"sat.dynamics", "Sets how strongly input peaks affect distortion."},
    {"sat.dynamics-attack", "ATTACK. TIME IN MS FOR THE IMPACT DETECTOR TO FOLLOW RISING PEAKS. 0 MS FOLLOWS PEAKS IMMEDIATELY."},
    {"sat.dynamics-release", "RELEASE. TIME IN MS FOR THE IMPACT DETECTOR TO DECAY AFTER A PEAK. DEFAULT 40 MS."},
    {"sat.dynamics-sensitivity", "THRESH. INPUT PEAK LEVEL IN DB, RELATIVE TO THE MAXIMUM DIGITAL SIGNAL LEVEL. IMPACT RESPONSE IS 50% AT THIS LEVEL. DEFAULT -18 DB. KNEE CONTROLS THE TRANSITION WIDTH; THIS IS NOT A HARD GATE."},
    {"sat.dynamics-knee", "KNEE. WIDTH IN DB OF THE IMPACT DETECTOR TRANSITION FROM 10% TO 90%. 0 DB IS A HARD TRANSITION; HIGHER VALUES ARE SMOOTHER. DEFAULT 12 DB."},
    {"sat.make-side-lr", "Uses opposite stereo saturation biases to generate side signal."},
    {"sat.make-side-ms", "Sends the difference in half-wave distortion to the side signal."},
    {"dcl.sensitivity", "DCL SENS. SETS IMPULSE DETECTION SENSITIVITY. DT AUDITIONS THE REMOVED SIGNAL."},
    {"dcl.width", "DCL WIDTH. MAXIMUM DURATION OF A REPAIRABLE CLICK IN MILLISECONDS; CONVERTED TO SAMPLES AT THE CURRENT SAMPLE RATE."},
    {"dcl.delta", "DT. PLAYS ONLY THE DIFFERENCE BETWEEN THE ORIGINAL AND THE RECONSTRUCTED DCL SIGNAL."},
    {"sat.mix", "MIX. BLENDS THE LATENCY-ALIGNED INPUT WITH THE SATURATED SIGNAL BEFORE OUTPUT GAIN."},
    {"sat.output", "OUTPUT. ADJUSTS THE FINAL LEVEL AFTER MIX FROM -48 TO +48 DB. AG MATCHES THE WET LEVEL AND DC REMOVES OFFSET FROM THE ADDED DISTORTION."},
    {"sat.oversample", "OVERSMP. 00 USES THE HOST RATE. 02, 04, 08 AND 16 REDUCE ALIASING WITH HIGHER CPU USE AND LATENCY."},
    {"sat.delta", "DT. PLAYS ONLY THE PROCESSED RESIDUAL, WITH THE H1 ORIGINAL SOURCE REMOVED AFTER MIX, AG, OUTPUT AND L/R BALANCING."},
    {"sat.dc", "DC. REMOVES DC FROM THE ADDED DISTORTION WITH AN 8 HZ HIGH-PASS FILTER."},
    {"sat.ag", "AG. MATCHES THE WET RMS LEVEL TO THE INPUT BEFORE MIX AND OUTPUT. BOTH CHANNELS SHARE THE SAME GAIN."},
    {"sibil.solo-rest", "TONAL-S. Monitors the remainder of the signal after the detected sibilant portion is separated."},
    {"sibil.gain-rest", "TONAL-G. Adjusts the level of the remainder after separation, before the two portions are recombined."},
    {"sibil.solo-s", "SOLO-S. Monitors the isolated sibilant portion. Use it to hear what the detector is picking up. Listen for vowel fragments that should stay in TONAL."},
    {"sibil.gain-s", "GAIN-S. Adjusts the detected sibilant portion before recombination. Use negative gain for de-essing."},
    {"sibil.level", "DET-LVL. Sets the minimum signal level considered by the sibilance detector. Lower it to include quieter events."},
    {"sibil.brightness", "SENS. Adjusts how readily the detector classifies the signal as sibilance. Raise it for missed consonants; lower it if tonal material leaks into S."},
    {"sibil.lookahead", "SBL LA. Delays the audio so the detector can open before a sibilant onset. Range 0 to 30 ms. Higher values add latency. If the initial consonant leaks into TONAL, try increasing this first."},
    {"sibil.hold", "SBL HOLD. Keeps detection open briefly after it would close. Increase it if long consonants such as SH break up."},
    {"sibil.fade", "X-FADE. Sets the transition time between TONAL and S. Longer fades smooth gain changes but spread the separation across the boundary."},
    {"input", "DYN INPUT. Adjusts input gain before dynamics processing. Moving it changes how hard the signal drives the detector or clipper."},
    {"domain", "DYN DOMAIN. TIME processes the waveform. SPEC operates on FFT frames and offers FREQ and CORR modes."},
    {"mode", "DYN MODE. In TIME, choose CMP/CLP or TRS/SUS. In SPEC, choose frequency-based or correlation-based dynamics."},
    {"ratio", "RATIO. Sets the steepness of gain reduction above the compressor threshold. A larger ratio means less increase at the output for the same increase at the input."},
    {"comp-knee", "CP-KNEE. Widens the transition around the compressor threshold. At zero the curve changes abruptly."},
    {"corr-knee", "CP-KNEE (CORR). Widens the transition around the correlation threshold."},
    {"sc-channel", "Selects the signal that drives the dynamics detector."},
    {"delta", "DT. Auditions the difference between the aligned input and processed DYN signal. Use it to hear what the dynamics processing removes."},
    {"sc-listen", "LSN. Auditions the selected sidechain at the output while this switch is on."},
    {"morph", "MORPH. Blends between CLIPPER and COMPRES in TIME mode. Both endpoints can have different envelope behaviour."},
    {"feedback", "FWD/FB. Blends detector sensing from the input towards feedback sensing from the processed signal."},
    {"clip-qual", "QL. Anchors the soft clip curve at the clip threshold and changes how CL-KNEE is scaled. Use it to round the transition while keeping the same ceiling."},
    {"mute-trans", "MT. Mutes the transient branch in TRS/SUS."},
    {"mute-sust", "MT. Mutes the sustain branch in TRS/SUS."},
    {"clip-knee", "CL-KNEE. Rounds the transition into clipping. At zero the clipper has a hard knee."},
    {"fft-size", "SIZE-W. Sets FFT frame length. Larger frames resolve finer frequency detail and react more slowly in time."},
    {"fft-overlap", "OVERLAP. Sets the overlap between successive FFT frames. More overlap gives more frequent updates at higher CPU cost."},
    {"spectral-slope", "SLOPE. Tilts the frequency-dependent dynamics threshold across the spectrum."},
    {"corr-slope", "CORR SLOPE. Tilts the correlation-mode threshold across the spectrum."},
    {"trans-gain", "TRANS-G. Changes the level of the portion classified as transient in TRS/SUS mode."},
    {"sust-gain", "SUST-G. Changes the level of the sustained portion in TRS/SUS mode. Muting it leaves detected transients."},
    {"retrigger", "RETRIG. Adds a wait after ATTACK and HOLD before TRS/SUS can trigger again. Zero removes the extra wait."},
    {"one-shot", "1. Uses one-shot transient triggering. Requires a fresh upward threshold crossing. ATTACK, HOLD and RETRIG still govern when another event is accepted."},
    {"corr-smoothing", "SMOOTH. Smooths correlation detection across updates to reduce sudden changes."},
    {"corr-impact", "CORR IMPACT. Selects how strongly correlation processing affects left or right. At the centre both channels are affected."},
    {"peak-rms", "PK/RMS. Blends instantaneous peak sensing with averaged energy. PEAK follows brief spikes; RMS follows sustained level."},
    {"peak-crest", "P-CREST. Offsets the peak threshold relative to the RMS threshold. Positive values make the peak branch less sensitive. This applies when both detector branches contribute."},
    {"corr-peak-crest", "P-CREST (CORR). Offsets the peak correlation threshold relative to the RMS branch. Positive values make the peak branch less sensitive when both branches contribute."},
    {"rms-time", "Sets the RMS detector averaging window."},
    {"tension", "TENSION. Adjusts the dynamics transfer driven by the detector. TEN-FL and TEN-HYS apply when tension is in use."},
    {"tension-floor", "TEN-FL. Sets the lower level reference for the TENSION response."},
    {"corr-tension-floor", "TEN-FL (CORR). Sets the lower reference for the correlation TENSION response."},
    {"tension-hyst", "TEN-HYS. Separates the opening and closing points of the tension response to stabilise it near the floor."},
    {"threshold", "THRESH. Sets the fixed dynamics threshold. ADAP-TH blends it with the adaptive reference."},
    {"corr-threshold", "CORR THRESH. Sets the threshold used by correlation dynamics."},
    {"thresh-hyst", "TH-HYST. Separates the detector turn-on and turn-off thresholds. Raising it helps avoid repeated switching near THRESH."},
    {"corr-thresh-hyst", "TH-HYST (CORR). Separates the onset and recovery thresholds for the correlation detector."},
    {"range", "RANGE. Limits how much attenuation the compressor can apply. Lower the limit to keep more of the signal above threshold."},
    {"adaptive", "ADAP-TH. Blends a fixed threshold with one derived from a running signal-level estimate. Use ADAP-TM and ADAP-OS to tune the adaptive reference."},
    {"adap-time", "ADAP-TM. Controls how quickly the adaptive threshold follows changes in the signal level."},
    {"offset", "ADAP-OS. Shifts the adaptive threshold relative to the measured level."},
    {"corr-offset", "ADAP-OS (CORR). Shifts the adaptive threshold in correlation mode."},
    {"lookahead", "DYN LA. Delays the audio relative to detection to anticipate peaks. Range 0 to 30 ms. Adds latency and uses LA-CRV to shape the approach to gain reduction."},
    {"lookahead-curve", "LA-CRV. Shapes gain changes across the lookahead interval. It operates only when LA is above zero."},
    {"processor-attack", "ATTACK. Sets how fast gain moves towards reduction after a transient or threshold crossing. Use MD to switch between milliseconds and a note value."},
    {"attack-curve", "AT-CRV. Shapes the attack transition. Zero gives the neutral curve; this requires a nonzero attack or a note-synced attack."},
    {"processor-hold", "HOLD. In CMP/CLP, holds gain reduction before release. In TRS/SUS, holds the transient envelope. MD switches between milliseconds and a musical note."},
    {"processor-release-peak", "Sets the recovery time of peak-driven gain reduction."},
    {"processor-release-rms", "Sets the recovery time of RMS-driven gain reduction."},
    {"release-curve", "REL-CRV. Shapes the recovery towards unity gain independently of the base release setting."},
    {"auto-rel", "REL-AT. Blends in signal-dependent recovery. REL-MEM and REL-DEP tune how strongly and for how long prior reduction matters."},
    {"rel-memory", "REL-MEM. Sets the time span of the gain-reduction history used by REL-AT."},
    {"rel-depth", "REL-DEP. Sets how much reduction history can change the auto-release response."},
    {"make-up", "MAKE UP. Adds gain after dynamics processing to compensate for gain reduction."},
    {"mix", "DYN MIX. Blends the unprocessed signal with the dynamics output for parallel processing. Fully wet gives the processed branch alone."},
    {"output", "DYN OUTPUT. Trims the module output level. Compare bypass at matched loudness to judge the processing."},
    {"true-peak", "TRUE-P. Enables true-peak limiting at the DYN output with a 0 dBTP target. 04, 08 and 16 select the interpolation factor for peak detection."},
    {"true-peak-rate", "TRUE-P RATE. Chooses 4x, 8x or 16x interpolation for output peak detection. Higher settings cost more CPU."},
    {"bp-compensation-gain", "COMPENS. Sets the level offset for dry/processed comparison. Ctrl-click to reset the offset."},
};

constexpr Hint controls[] {
    {"COLORS", "Opens the palette for controls and modules."},
    {"CONNECT", "Opens unit linking and Open Sound Control settings."},
    {"ROUTING", "Opens the serial and parallel signal flow editor."},
    {"SLOTS", "Opens host automation and Open Sound Control assignments."},
    {"ABOUT", "ABOUT. Opens information about AVA. Use BACK to return."},
    {"ABT", "ABT. Opens information about AVA. Use BACK to return."},
    {"HISTORY", "HISTORY. UNDO reverts the previous edit; REDO reapplies a reverted edit."},
    {"UNDO", "UNDO. Reverts the previous edit in AVA's history."},
    {"REDO", "REDO. Reapplies the last edit reverted by AVA's undo."},
    {"COMPARE", "COMPARE. Selects A or B to compare two versions of the unit settings. CATB copies A to B; CBTA copies B to A."},
    {"BYPASS", "BYPASS. Switches the processing off for comparison. Use COMPENS to match the comparison level. Ctrl-click the name to pin in DOCK, or a value to reset it."},
    {"COPY", "UNIT COPY. Copies the unit setup to the clipboard, including its routing and processing settings."},
    {"PASTE", "UNIT PASTE. Applies a copied unit setup from the clipboard to this unit."},
    {"ZOOM", "ZOOM. Scales the interface, including the control tiles and their text. 100% is the base scale."},
    {"WINDOW", "WINDOW. WIDTH and HEIGHT set the expanded editor size in columns and rows. The compact dock keeps its own size."},
    {"WIN-S", "WIN-S. W sets editor width in columns; H sets height in rows."},
    {"WIDTH", "WIDTH. Sets the expanded editor width in control columns (6–12; default 6)."},
    {"HEIGHT", "HEIGHT. Sets the expanded editor height in control rows (6–12; default 6). The compact dock keeps its own height."},
    {"DOCK-S", "DOCK-S. Sets how many pinned-control slots are visible in the collapsed dock, alongside DOCK. HIDE hides or restores the entire dock without removing pins."},
    {"OSC", "OSC. Enables control and feedback via Open Sound Control. FREE/BUSY reports input port availability. SLOTS shows the parameters currently assigned."},
    {"HOST&PORTS", "HOST&PORTS. Destination host in the middle row; incoming and outgoing OSC UDP ports, left and right, in the bottom row."},
    {"INPORT", "INPORT. UDP port on which AVA listens for incoming OSC. Match the destination port configured in the sender."},
    {"OUTPORT", "OUTPORT. Destination UDP port for outgoing OSC. Match the listening port of the receiver."},
    {"HOST", "HOST. Destination hostname or IP address for outgoing OSC. Use 127.0.0.1 for a receiver on this computer."},
    {"UNIT-N", "UNIT-N. Sets this unit's visible identifier. The number helps identify units in LINKING."},
    {"SND", "SND. Click to toggle sending. Drag onto another AVA window to link the units and enable receiving there."},
    {"RCV", "RCV. Allows this unit to apply incoming edits from linked units. Enable it on the destination."},
    {"LINKING", "LINKING. Displays outgoing and incoming unit links. Drag SND onto another AVA window to add an outgoing link."},
    {"SENT", "SENT. Read-only outgoing unit link: unit number and track name."},
    {"RCVED", "RCVED. Read-only incoming unit link: unit number and track name."},
    {"INSLINK", "Selects a peer to link to this processing instance."},
    {"CH-IN", "Selects this instance’s input channel or stereo pair."},
    {"MUT", "MUT. Removes this instance from the audible mix while leaving its processed signal available as a feed for other instances."},
    {"SOL", "SOL. Auditions the channel selection of this instance. CH-IN still applies when solo is off."},
    {"NOTE-S", "NOTE-S. HOST follows the session tempo. MANUAL uses the BPM field in the third row. Use MD on an individual time control to select milliseconds or note values."},
    {"BPM", "BPM. Supplies the tempo used by note-synced controls in manual tempo mode."},
    {"XOVERS", "XOVERS. CROSSOVERS. Sets the number of crossover points. Each point adds another frequency band. Zero runs a single full-range chain."},
    {"AUTO-S", "AUTO-S. Auditions the selected band automatically while you work on its controls."},
    {"MODE-S", "MODE-S. EXCL solos a single band at a time. INCL lets you solo more than one band. AUTO-S toggles automatic band solo."},
    {"PRESET", "PRESET. Chooses an EQL preset and loads its filters into the current EQL module."},
    {"FILTER TYPE", "TYPE. Chooses the response shape of the selected filter. The shape determines which frequency, order, bandwidth and gain settings apply."},
    {"FILTER ORDER", "ORDER. Sets the steepness or order of the selected filter, when its type supports it."},
    {"FILTER FREQ", "FREQ. Sets the cutoff or centre frequency in Hz, according to the selected filter type."},
    {"FILTER BW", "BW. Sets the bandwidth in octaves. A smaller width concentrates the effect closer to the centre frequency."},
    {"FILTER GAIN", "GAIN. Boosts or cuts in dB where the selected filter type supports gain. With PH on, it sets the phase amount in degrees."},
    {"SORT", "EQL SORT. Sorts the filter tiles by ascending frequency, with volume filters first and phase-only filters in their own group at the end."},
    {"POS", "INFO. Displays the current ORT angle and right-channel flip state."},
    {"SYNC", "SBL SYNC. Pairs this SBL with another instance. It takes the selected peer's detector settings when linked, and later detector edits follow both ways. TONAL and S solo and gain stay local. Choose NONE to unlink."},
    {"BP", "BP. Bypasses processing for this module while retaining its settings. Click again to restore the module."},
    {"DROP", "DROP AN AUDIO FILE HERE OR USE THE INTERNAL LOAD BUTTON TO SELECT A FILE. USE START TO RENDER IT."},
    {"ACTIONS", "START RENDERS THE LOADED AUDIO FILE. STOP CANCELS A RENDER."},
    {"nst-render-progress", "INFO. SHOWS ELAPSED RENDER TIME AS MM:SS AND CURRENT PROGRESS AS 00-99."},
    {"WEIGHTS", "LOAD CHOOSES THE MODEL WEIGHTS FOLDER. DWNLOAD OPENS THE MODEL DOWNLOADS."},
    {"dcl-repaired-count", "COUNTER. COUNTS REPAIRED CLICKS. AFTER 9999999 IT RETURNS TO ZERO. CLEAR RESETS THE COUNT."},
    {"DRAGS", "DRAG 1 OR 2 FOR A MONO WAV, OR BOTH FOR THE STEREO PAIR."},
    {"SAVES", "SAVE 1 OR 2 FOR A MONO WAV, OR BOTH FOR THE STEREO PAIR."},
    {"FORCE", "SETS HOW MUCH NST CHANGES THE SOURCE DURING GENERATION. THE SCALE RUNS FROM 0 TO 100."},
    {"STEPS", "SETS THE NUMBER OF GENERATION STEPS."},
    {"SEED-1", "SETS THE SEED FOR VOICE 1. RANDOM CHOOSES A RANDOM SEED."},
    {"SEED-2", "SETS THE SEED FOR VOICE 2. RANDOM CHOOSES A RANDOM SEED."},
    {"CHUNKS", "SETS THE NUMBER OF CHUNKS USED TO PROCESS A LONG SOURCE."},
    {"PROMPT", "DESCRIBES THE SOUND NST SHOULD GENERATE."},
    {"NEGATIVE PROMPT", "DESCRIBES SOUNDS NST SHOULD AVOID WHEN GUIDANCE IS ACTIVE."},
    {"CFG", "CONTROLS HOW STRONGLY GENERATION FOLLOWS THE PROMPT. GUIDANCE IS OFF AT 1."},
    {"APG", "SETS THE AMOUNT OF ADAPTIVE PROJECTED GUIDANCE WHEN CFG IS ABOVE 1."},
    {"MT", "MT. Mutes the signal controlled by this switch."},
    {"DT", "DT. Auditions the difference between the aligned input and processed DYN signal. Use it to hear what the dynamics processing removes."},
    {"RP", "RP. Switches the display between rate and the equivalent pitch in semitones."},
    {"MD", "MD. Switches the time control between milliseconds and a musical note value. Note mode follows NOTE-S and its tempo source."},
    {"PH", "PH. Switches supported EQL shapes to phase-only processing. GAIN then sets the phase amount in degrees instead of a level change in dB."},
    {"SOLO", "BAND SOLO. Auditions this frequency band. MODE-S controls whether other bands can stay soloed at the same time."},
    {"LSN", "LSN. Auditions the selected sidechain instead of the ordinary dynamics output."},
    {"1", "1. Enables one-shot triggering in TRS/SUS."},
    {"04", "04. Uses 4x interpolation for DYN's output true-peak detector."},
    {"08", "08. Uses 8x interpolation for DYN's output true-peak detector."},
    {"16", "16. Uses 16x interpolation for DYN's output true-peak detector."},
};

constexpr Hint modules[] {
    {"EQL", "Shapes frequency response with a bank of parametric filters."},
    {"DYN", "Processes dynamics in the time or spectral domain, with compression, clipping and transient/sustain shaping."},
    {"NST", "GENERATES ONE OR TWO VOICES FROM AN AUDIO FILE OFFLINE. DRAG A MONO VOICE OR THE STEREO PAIR BACK INTO THE HOST."},
    {"SAT", "ADDS SATURATION. H1 IS THE ORIGINAL SIGNAL IN THE WET PATH; H2 TO H8 GENERATE LEVEL-AWARE CHEBYSHEV HARMONICS."},
    {"SBL", "Separates sibilants from the rest of the signal so their gain and monitoring can be adjusted independently."},
    {"LSN", "Auditions individual channels, mid or side without changing their source routing."},
    {"GN", "Adjusts stereo, left, right, mid and side levels."},
    {"DL", "Aligns or offsets the timing of the stereo channels."},
    {"PHS", "Rotates phase on both channels together or on each channel separately."},
    {"PAN", "Pans the left and right input channels independently."},
    {"SHR", "Feeds one stereo channel into the other by a controlled amount."},
    {"MSB", "Adjusts the stereo balance of the mid and side components separately."},
    {"ORT", "Rotates the stereo signal in the two-channel plane."},
    {"RCT", "Applies half-wave or full-wave rectification to the waveform."},
    {"CMB", "Processes the signal with a comb response, with adjustable count, offset and wet/dry mix."},
    {"SFT", "Splits the signal into original and pitch-processed branches around an adjustable cutoff."},
    {"VSD", "Changes playback speed with optional pitch preservation."},
};

constexpr Hint identities[] {
    {"modules-view-cat", "CAT. Press ADD to append a module to the active chain. Drag the name to reorder the catalog. Presets save the order."},
    {"modules-view-act", "ACT. Shows the active module chain. DELETE is in the middle row; TOL and TOR are in the bottom row. Drag the name to reorder the chain."},
    {"control-search-results", "SEARCH RESULTS. Choose a control to reveal and highlight it in the editor. Use the arrow keys and Enter, or click a result."},
    {"dock-sort-overlay", "DOCK SORT MODE. Drag a pinned control into the desired position. Click S in DOCK again to return to normal editing."},
    {"position-readout", "INFO. Displays the current ORT stereo position and right-channel flip state."},
    {"sample-rate", "INFO. The second row is the host sample rate in Hz. The third row is AVA's reported latency in samples. Ctrl-click INFO to pin or unpin it in DOCK."},
    {"status", "OSC PORT STATUS. BUSY indicates the configured input port is in use. FREE indicates that no port conflict is reported."},
    {"preset-list", "PRESET. Chooses an EQL preset and loads its filters into the current EQL module."},
    {"eql-preset-add", "ADD. Saves the current EQL filters as a new named preset."},
    {"eql-preset-save", "SAVE. Updates the selected EQL preset with the current filters."},
    {"eql-preset-rename", "RENAME. Changes the name of the selected EQL preset."},
    {"eql-preset-default", "DEFAULT. Marks the selected EQL preset as the default. Recessed when the selected preset is the default."},
    {"eql-preset-delete", "DELETE. Removes the selected EQL preset. The NONE preset cannot be deleted."},
    {"eql-filter-add", "ADD FILTER. Inserts a filter in the current EQL module and selects it for editing."},
    {"eql-filter-delete", "DELETE FILTER. Deletes the selected filter from the current EQL module. At least one filter must remain."},
    {"eql-filter-copy", "COPY FILTER. Copies the selected filter's settings to the clipboard."},
    {"eql-filter-paste", "PASTE FILTER. Applies the copied filter settings to the selected filter."},
    {"ALL\nCOPY", "COPY FILTERS. Copies the whole current EQL filter bank to the clipboard."},
    {"ALL\nPASTE", "PASTE FILTERS. Replaces the current EQL filter bank with the copied bank."},
    {"module-copy-settings", "MODULE COPY. Copies the settings of this module. Use PASTE on a module of the same type."},
    {"module-paste-settings", "MODULE PASTE. Applies the copied settings to this module. The clipboard must contain settings for the same module type."},
    {"routing.containers", "CN. Shows or hides the outlines and controls of parallel containers in ROUTING. This changes the view only."},
    {"unit-clippn", "CL-UNIT. Counts processed output blocks with a sample at or above 0 dBFS. CLEAR resets the unit counter."},
    {"instance-clippn", "CL-INS. Counts blocks with a sample at or above 0 dBFS at the selected instance output. CLEAR resets only this instance."},
    {"copy-slot-osc", "CP-OSC. Copies the OSC address of the selected assigned slot. Remains active while that address matches the clipboard."},
    {"clip-clear", "CLEAR. Resets the CLIPPN counter to zero."},
    {"unit-link-status", "LSTATE. RCVED lights on incoming synchronized edits, SENT on outgoing edits. Both fields are indicators only."},
    {"Sort dock", "SORT DOCK. Enables rearrangement of pinned controls. Drag a tile to its new position and turn this off to return to editing."},
    {"Collapse or expand dock", "COLLAPSE / EXPAND. Switches between the full editor and the compact dock. The expanded window size is remembered."},
    {"Vertical dock", "VERTICAL DOCK. Rotates the collapsed dock between a horizontal row and a vertical column. Collapse the dock first."},
    {"window-drag-handle", "WINDOW. Drag the top margin to move the plugin window."},
    {"unit-copy-settings", "CP. Copies the entire unit's settings to the clipboard, including its routing and processing state."},
    {"unit-paste-settings", "PT. Pastes an entire unit setup from the clipboard, replacing the current unit settings."},
    {"instance-copy-all", "CP. Copies the current instance's processing settings to the clipboard."},
    {"instance-paste-all", "PT. Pastes copied processing settings into the current instance."},
    {"dock-sort", "S. Enters or exits dock sort mode. Drag pinned tiles to rearrange them while sorting is enabled."},
    {"dock-collapse", "C. Collapses the editor to the compact dock or expands it back to the full editor."},
    {"dock-vertical", "V. Switches the compact dock between horizontal and vertical orientation. Available only while the dock is collapsed."},
    {"routing-back", "BACK. Returns from ROUTING to the UNIT controls."},
    {"about-back", "BACK. Returns from ABOUT to the UNIT controls."},
    {"colors-back", "BACK. Returns from COLORS to the UNIT controls."},
    {"routing-vertical-scroll", "VSCR. VERTICAL SCROLL. Moves the routing graph vertically. Drag, or use the mouse wheel and trackpad over this control."},
    {"routing-horizontal-scroll", "HSCR. Moves the routing graph horizontally. Drag, or use the mouse wheel and trackpad over this control."},
    {"colors-vertical-scroll", "VSCR. VERTICAL SCROLL. Moves through the color palette."},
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
    hint = hint.replaceCharacters("\r\n\t", "   ").trim();
    // Legacy hints begin with the compact control caption, sometimes followed
    // by its expanded heading. Keep the sentence that explains the action.
    for (int i = 0; i < 2; ++i)
    {
        const auto end = hint.indexOf(". ");
        if (end < 1 || end > 30) break;
        const auto prefix = hint.substring(0, end);
        if (!prefix.containsOnly("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -/+.&()") ||
            prefix.startsWith("SETS ") || prefix.startsWith("SHOWS ") ||
            prefix.startsWith("ADDS ") || prefix.startsWith("USE ") ||
            prefix.startsWith("CLICK ") || prefix.startsWith("DRAG ")) break;
        hint = hint.substring(end + 2).trimStart();
    }
    const auto sentence = hint.indexOf(". ");
    if (hint.length() > 68 && sentence >= 16)
        hint = hint.substring(0, sentence + 1);
    return uppercaseText(hint.trimCharactersAtEnd(".").trimEnd());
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
        return "Mutes or restores the " + key.upToFirstOccurrenceOf(".", false, false) + " signal.";
    if (key.endsWith(".bypass")) return "Bypasses processing while retaining its settings.";
    if (key.endsWith(".hidden")) return "Hides or restores the controls without changing processing.";
    return {};
}

juce::String slotHint()
{
    return "Ctrl+Shift-click assigns or removes a host automation slot.";
}

juce::String scrollHint(const juce::String& id, const juce::String& title)
{
    juce::String target = "Moves the controls in this row horizontally.";
    if (id == "pinned-routing-scroll") target = "Moves the pinned INSTANCE or UNIT list horizontally. LT connects units by dragging; LB pauses unit synchronization. Click the INSTS / UNITS name to switch lists.";
    else if (id == "quick-access-scroll") target = "Moves through the pinned dock controls along the dock orientation.";
    else if (id == "host-slots-scroll") target = "Moves through the automation slots horizontally. CP-OSC copies the address of the selected slot.";
    else if (id == "pinned-instance-vertical-scroll") target = "Moves the current page vertically through its full content.";
    else if (title == "DMCS") target = "Moves through the SAT dynamics controls horizontally.";
    else if (title == "HARMNCS") target = "Moves through the SAT harmonic controls horizontally.";
    else if (title == "MOD-CAT" || title == "MOD-ACT") target = "Moves through the module tiles horizontally. Click the name to switch between the catalog and active chain.";
    else if (id == "nst-scroll") target = "Moves through the NST render settings. Hover here to show render status in SEARCH.";
    else if (title.contains("FILTERS")) target = "Moves through the current EQL filter tiles. AD inserts a filter; SR sorts by frequency; DL removes the selected one.";
    else if (title.contains("EQL")) target = "Click the EQL name to switch between the preset and filter parameters. BP bypasses the module in preset mode; CP/PT copy or paste the full bank in preset mode and the selected filter in parameter mode.";
    else if (id == "unit-main-scroll") target = "Moves through UNIT controls. CP/PT copy or paste the unit. Click the name to switch to the instance controls.";
    else if (id == "instance-main-scroll") target = "Moves through the current instance controls. CP/PT copy or paste instance settings. Click the name to switch to XOVER.";
    else if (id == "xover-main-scroll") target = "Select a band by its name, or change XOVERS, SPLIT and MODE-S. Click the XOVER name to return to UNIT.";
    return title + (title == "VSCR" ? ". VERTICAL SCROLL. " : title == "HSCR" ? ". HORIZONTAL SCROLL. " : ". ") + target + " Drag the value or use the wheel/trackpad over this control. "
           "Position runs continuously from 00 to 99 without wrapping.";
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

    if (label == "FREE" || label == "BUSY") return lookup("status", identities);
    if (label == "CATB") return "CATB. Copies the active A comparison state into B.";
    if (label == "CBTA") return "CBTA. Copies the active B comparison state into A.";
    if (label == "BP") return "BP. Bypasses processing for this module while retaining its settings. Press again to restore processing.";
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
    if (label == "HIDE" && owner == "DOCK-S") return "HIDE. Hides or restores the entire dock without removing its pinned controls.";
    if (label == "RANDOM" && (owner == "SEED-1" || owner == "SEED-2"))
        return owner + ". Chooses a random seed different from the other voice.";
    if (label == "ADD" || label == "AD") return "AD. Adds a new EQL filter and selects it for editing.";
    if (label == "SR") return lookup("SORT", controls);
    if (label == "DEL" || label == "DL") return "DL. Removes the selected EQL filter. At least one filter must remain.";
    if (label == "CN") return lookup("routing.containers", identities);
    if (auto hint = lookup(label, controls); hint.isNotEmpty()) return hint;
    return label.isNotEmpty() ? label + ". Click to perform this action." : juce::String();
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
            case 0: return "BYPASS. Toggles host bypass for this UNIT.";
            case 1: return "TOL. Moves this UNIT one position to the left in the list.";
            case 2: return "TOR. Moves this UNIT one position to the right in the list.";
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
    if (component.getName() == "unit-link-status")
    {
        const auto content = getControlTextBounds(component, component.getLocalBounds());
        if (getInternalControlStrip(component, component.getLocalBounds()).contains(point))
            return "SND ACTIVITY. Lights white when this unit sends a synchronized edit.";
        if (content.contains(point) && point.y >= content.getBottom() - controlContentRowHeight(component.getHeight()))
            return "RCVED ACTIVITY. Lights white when this unit receives a synchronized edit.";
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
        if (indicator == 1) return "BP. Bypasses this parameter while retaining its setting. Click again to restore its effect.";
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
        if (auto hint = lookup(title, controls); hint.isNotEmpty())
        {
            if (auto* choice = dynamic_cast<ChoiceField*>(field);
                choice != nullptr && (title == "DOCK-S" || title == "WINDOW" || title == "WIDTH" || title == "HEIGHT"
                    || title == juce::String::fromUTF8("UNIT-N")))
            {
                const auto& items = choice->getChoiceItems();
                if (items.size() > 1)
                    hint << " Range " << items[0] << " to " << items[items.size() - 1] << ".";
            }
            return hint;
        }
        const bool pinned = field->getProperties().contains("quickAccessSelectionKey");
        if (title.startsWith("SPLIT-") || title.startsWith("SPLIT "))
            return title + ". SPLIT FREQUENCY. Sets the frequency where two adjacent crossover bands meet. Used when this split is enabled by XOVERS."
                + (pinned ? juce::String() : juce::String(" Click the name to cycle through SPLIT-1 to SPLIT-5."));
        if (title.startsWith("BAND-") || title.startsWith("BAND "))
            return title + ". Click the name to select this frequency band for editing. Use SOLO to hear the band in isolation.";
        if (title.isEmpty()) return {};
        if (dynamic_cast<PushControl*>(field) != nullptr)
            return title + (bool(properties.getWithDefault("pushPicksItem", false))
                ? ". Click the name to select." : ". Click and release PUSH to run this action.");
        if (auto* choice = dynamic_cast<ChoiceField*>(field); choice != nullptr && choice->hasToggleAppearance())
            return title + ". Click ON/OFF to change the state.";
        if (dynamic_cast<ChoiceField*>(field) != nullptr)
            return title + ". Click the value to advance; right-click or Shift-click to step back.";
        if (auto* text = dynamic_cast<TextControl*>(field); text != nullptr && !text->isEditable())
            return title + ". Displays the current value.";
        if (dynamic_cast<ParameterControl*>(field) != nullptr)
            return title + ". Drag to adjust the value, or click to edit it directly where available.";
        return title + ". Click to edit the value.";
    }

    if (id.startsWith("host-slot-"))
        return "AUTOMATION SLOT. Shows the assigned parameter, or a blank if unused. Drag the slot name to another slot name to move the assignment. "
               "Click an assigned slot name to select it, then use CP-OSC to copy its address. Ctrl+Shift-click the name to clear the slot. Empty slots are drop destinations only.";
    if (id.startsWith("routing.compensation."))
        return "C. Enables gain compensation for this parallel container. With compensation on, each branch input is divided by the number of branches before summing. Ctrl-click assigns the switch to a slot.";
    if (id.startsWith("routing.petal."))
    {
        if (id.endsWith(".before")) return "SERIAL BEFORE. Click to insert an instance before this point, or drop an existing instance here.";
        if (id.endsWith(".after")) return "SERIAL AFTER. Click to insert an instance after this point, or drop an existing instance here.";
        if (id.endsWith(".above")) return "PARALLEL ABOVE. Click to add a parallel branch above this point, or drop an existing instance here.";
        return "PARALLEL BELOW. Click to add a parallel branch below this point, or drop an existing instance here.";
    }
    if (auto* tile = dynamic_cast<BoxTextButton*>(&component))
    {
        if (tile->isQuickActionButtonAt(point))
            return "Q. Shows or hides additional button actions.";
        const auto text = tile->getButtonText();
        const auto title = caption(bool(properties.getWithDefault("rowReadout", false))
            ? text.upToFirstOccurrenceOf("\n", false, false) : text);
        if (bool(properties["routingPinnedTile"]) || id.startsWith("routing.instance."))
        {
            if (bool(properties["routingPinnedTile"]))
            {
                switch (tile->bottomIndicatorAt(point))
                {
                    case 0: return "MUTE. Mutes the output of this instance in the routing graph.";
                    case 1: return "TOL. Moves this instance one position left in the list.";
                    case 2: return "TOR. Moves this instance one position right in the list.";
                    default: break;
                }
                return title + ". Click the name to select this instance. Drag the name or use TOL/TOR to change the display order without changing the routing graph.";
            }
            switch (tile->bottomIndicatorAt(point))
            {
                case 1: return "MT. Mutes this instance in the routing graph. For a silent sidechain feed, use MUT in CH-IN.";
                case 2: return "BP. Bypasses processing in this instance so you can compare the incoming signal.";
                default: break;
            }
            return title + ". Click OPEN to open. Shift-click the name row to rename it. Ctrl-click removes it where permitted. Ctrl+Alt-click toggles bypass. "
                "Drag it to an insertion petal to move it in the signal graph.";
        }
        const auto catalogTile = id.startsWith("module-type-");
        if (catalogTile || id.startsWith("module-slot-"))
        {
            if (!catalogTile) switch (tile->bottomIndicatorAt(point))
            {
                case 0: return catalogTile ? "TOL. Moves this module one position left in the catalog."
                    : "TOL. Moves this module one position earlier in the processing chain.";
                case 1: return "DELETE. Removes this module instance from the active chain.";
                case 2: return catalogTile ? "TOR. Moves this module one position right in the catalog."
                    : "TOR. Moves this module one position later in the processing chain.";
                default: break;
            }
            auto name = title;
            const auto suffix = title.fromLastOccurrenceOf(" ", false, false);
            if (suffix.isNotEmpty() && suffix.containsOnly("0123456789"))
                name = title.dropLastCharacters(suffix.length()).trimEnd();
            const auto purpose = lookup(name, modules);
            auto hint = title + ". ";
            if (purpose.isNotEmpty()) hint << purpose << " ";
            return hint + (catalogTile
                ? "Click the module name to append it to ACT. Drag the name to reorder the catalog. Presets save the order."
                : "DELETE removes this module from ACT. Use TOL/TOR or drag the name to reorder the chain. Ctrl-click the name to remove permanently.");
        }
        if (auto hint = lookup(title, controls); hint.isNotEmpty()) return hint;
        if (title.isNotEmpty()) return title + ". Click to select.";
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
        if (label.isNotEmpty()) return label + ". Click to activate this control.";
    }
    if (auto* block = dynamic_cast<ControlBlockComponent*>(&component))
        for (const auto& frame : block->controlBlockFrames)
            if (frame.bounds.withHeight(controlBlockHeaderHeight).contains(point))
            {
                const auto name = frame.displayTitle.isNotEmpty() ? frame.displayTitle : frame.title;
                if (name.isNotEmpty()) return caption(name) + ". Click the heading to expand or collapse the section.";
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

bool control_help::paint(juce::Graphics& graphics, const juce::String& text,
                         juce::Rectangle<int> bounds, double startedAtMs)
{
    const juce::Graphics::ScopedSaveState state(graphics);
    graphics.reduceClipRegion(bounds);
    paintSearchField(graphics, bounds);
    juce::ignoreUnused(startedAtMs);
    const auto faceWidth = bounds.getWidth() - 2 * ava::ui_svg::controlBevelDepth;
    const auto sixColumnWidth = getExpandedEditorWidth(6) - 2 * uiGap - 2 * ava::ui_svg::controlBevelDepth;
    const auto available = juce::jmin(faceWidth, sixColumnWidth) - 2;
    if (text.isEmpty() || available <= 0) return false;

    auto font = makeUiFont();
    const auto width = getTextPixelWidth(font, text);
    if (width > available)
        font.setHorizontalScale(font.getHorizontalScale() * float(available) / float(width));
    // Help has a fixed position, including when the user drags across SEARCH.
    drawSearchDisplayText(graphics, text, bounds, font, 0.0, true);
    return false;
}
