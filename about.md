# Frame Window Counter

By **installb**. Record a macro, measure each click/release timing window with full practice snapshots, and display the results in the level.

**Record and Replay always disable CBF in every mode.** New recordings use native 240 Hz input phases. CBF fast and alignment still enable CBF during measurement. Older CBF recordings remain available to view, rename, duplicate or delete with confirmation, but cannot Run / Replay while CBF source macros are inactive. Existing files are preserved without rounding fractional inputs.

CBF measurements reuse a single baseline trajectory for endpoint-distance checks, with interpolation between adjacent samples. Candidate collisions still run in actual physics. Alignment prefix checks include the full fractional phase. Debug names distinguish click only from click+release shifted; causally identical failed histories are not replayed twice.

Use the five blue buttons at the top of the pause-menu FW panel to choose:

- **Fast:** integer timing windows, early + late + 1.
- **CBF fast:** continuous CBF measurement from a no-CBF macro, displayed in 240 Hz frames using the marker precision setting.
- **Accurate:** fast/SWA filtering followed by adjacent retained-input pairs; saves R arrays and combines pair widths by minimum. CBF is off.
- **Optimize:** adjust the macro using accurate's pair algorithm and midpoint choice. Save after each accepted change and resume progress. Duplicate first to retain the original. CBF is off.
- **Alignment:** measure the first applicable macro click with CBF fast/SWA at 100 checkpoint phases, +0.00 through +0.99 frame from the experiment origin. With StartPos, reset there and use it as the local origin; a full macro skips earlier clicks. Save full-precision samples separately and show a one-decimal histogram. Leave at least one frame before the first click; a longer lead-in avoids checkpoint-clipped windows.

**F6** starts the selected mode, **F7** stops and saves completed work, and **F8** toggles slow rendered debugging. **Debug Start** runs at 0.5× by default. Accelerated measurement renders by default. Enable **Skip rendering during Run** to skip drawing during accelerated measurement.

While recording, use **Place Checkpoint** (default **Z**, follows Geode keybinds), the practice checkpoint button or **V** to place a full player snapshot at the next physics boundary. Practice mode is enabled when necessary. The checkpoint stack holds up to 50 points and evicts the oldest unprotected point when full. Place a new V point to capture state missing from an older official checkpoint. Resume replays from the origin to rebuild up to 50 saved checkpoints and returns control at the last one. Without saved checkpoints, including older macros, Resume starts at the recording origin. Recording autosaves in the background, and Stop or completion flushes the final macro.

The macro list preserves scroll position. **Rename** changes its name, **Duplicate** creates an independent copy, and **Delete** asks for confirmation. Load compatible profiles to resume unfinished measurements; completed inputs save individually. Macro files and profiles for other settings are kept separately.

**Frame-window marker decimal places** selects 1 or 2 places for gameplay and editor labels, default 2. The Windows numeric list always shows two places. Rounding uses original widths; manual numbers and Text stay as entered. **CBF bisection iterations** selects 10–20 per boundary, default 16, for CBF fast, multi-window refinement, release comparison and alignment. Its tiny-fraction guard is 1 / 2^(iterations − 2) frame (default 1/16384). Run freezes the configuration; result profiles record the count and guard, with separate caches for each count. Loading a CBF profile restores its saved iterations.

**Windows** edits appearance without changing measured outcomes. Change the numeric display, or type optional **Text** to replace the visible label. **Save all** applies drafts across pages. Single and bulk deletion require confirmation; deleted results are measured again on resume.

Practice mode displays hollow click circles and release diamonds. Replay reveals each marker on arrival, counts it, flashes its statistics row and optionally plays a pitch-coded ding. Replay statistics remain after reaching a segment end or stopping manually, until respawn, leaving practice mode or leaving the level. A new Replay starts at zero. Retained counts keep their own grouping even if another macro/profile is selected. **Always show frame-window markers** defaults off; **Show latest frame windows in editor** defaults on. Colors, audio and counters round raw CBF widths to integers; widths below 0.5 use pink.

CBF rebuilds the current checkpoint when its unshifted prefix drifts by more than 120 level units. **CBF measurement debug log** records probe, clock and checkpoint details when enabled.

The pause menu's **FW SET** button opens full settings. Stop Run / Replay before changing them, and close the settings popup before starting another task.
During Run, reaching the native ending request counts as surviving before its animation or settlement starts. The full current physics tick still checks for death. This applies to every measurement mode, including the final click/release without a later click. Replay and recording retain their normal endings. New solver32 results record this policy and stay separate from older caches.

At a shifted trial's survival endpoint, each active player has its own distance tolerance. Compare the player's center against the reference trajectory using the greater of 15 level units and the player's current vertical travel over F+1 physics ticks. A trial beyond that distance fails and the next attempt starts from the current snapshot.

**Frame-window label size** adjusts gameplay/editor FW numbers and custom Text beside the circle/diamond markers. 1x restores the previous size; default 2x, adjustable from 0.5x to 4x. Existing results use the selected size immediately.

**Circle / diamond size** selects 0.5x–4x; default 1x restores the original radius, while 1.5x matches v1.50. Markers stay hollow, with black outlines on shapes and labels. Replay hides the FW status/debug overlay. Its histogram uses the marker font multiplier, compact colon-separated columns and a fixed feedback area 1.5 row spacings below the last group; the complete HUD fits smaller windows when necessary.

On reaching a measured window, show the primary numeric value as colored **x frames**. A white **y ms** line is shown only when the unrounded FW is <= **Replay ms threshold (frames)**, default10.00, adjustable in0.01-frame steps. Convert using FW *1000/240 and append (~x fp), where x=240/FW. Both conversions use the unrounded FW and show two decimal places, for example 12.50 ms (~80.00 fp) for FW3. A zero-width window shows (~inf fp). Frames follow the marker decimal-place setting. Each row briefly highlights and fades independently over0.9seconds. Every reached window replaces the frames value; only a qualifying window replaces the ms value. Above-threshold windows leave the previous ms text and its remaining fade unchanged. Changing Text labels does not change the numeric conversion.

Active Record / Replay / Run protects its input mode against other mods' toggles. Corrections are logged before physics; native Record / Replay stays CBF/CBS/COS off. CBF measurement follows its current phase. Stop restores the pre-task configuration. Previously recorded mixed-mode macros are preserved, but missing fractional timestamps cannot be reconstructed.


FW labels always render above every circle/diamond marker. Choose the label side from the marker center in screen coordinates: upper half uses lower-right, lower half uses upper-right. Recheck with the current camera and zoom each draw, in both gameplay and the editor. Replay keeps text and symbol visibility synchronized.
