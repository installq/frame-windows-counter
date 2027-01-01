# v1.60.5

- Hide Replay statistics during and after playback when the profile has no countable windows.

# v1.60.4

- Record native Random and Advanced Random trigger draws, restore the recorded seeds in Replay and Run, and rewind trigger sequences with practice checkpoints.

# v1.60.3

- Display Fast widths as integers and allow left or right marker labels in gameplay and the editor.

# v1.60.2

- Fix the off-screen Alignment result list on GD 2.2091. Pin the Replay statistics and count highlights to explicit anchors.

# v1.60.1

- Fix the scroll area in Macros, Windows and Profiles on GD 2.2091. List rows now stay above the pagination controls and action buttons.

# v1.60.0

- Port the Windows build to Geometry Dash 2.2091 and Geode 6.2.0. Update snapshot fields and the pause menu. Use separate solver32 caches for the updated physics.
- Update the timestamp bridge for the verified Windows Click Between Frames 1.5.2 build. Check the Cocos binary before accessing its clock.

# v1.59.7

- Resume rebuilds up to 50 saved recording checkpoints by replaying the recorded route. It hands control back at the last checkpoint, or the recording origin if no points were saved. Stop no longer creates a death-loop checkpoint.

# v1.59.6

- During macro recording, Place Checkpoint (default Z) and the practice button now queue the same full player snapshot as V. Outside recording the game handles these controls normally.

# v1.59.5

- Temporarily turn off Eclipse Physics Bypass and exposed Geode physics/TPS bypass toggles during recording, playback and all measurements. Restore previous values on stop, completion and scene exit. Leave FPS settings and the macro format alone.
- Keep Alignment on its original fractional time steps. A 240 TPS bypass can round the first 0.01-frame step to zero.
- Release the old scene when leaving the editor. Save and Play can now finish unloading before the next scene starts.

# v1.56.1

- Remove the retired Test CP mode and its physics hooks, the unused CBF endpoint control replay, and the former Windows deletion workflow.
- Use the existing typed player snapshot for dash state and the existing pose snapshot for position. Preserve saved macro and profile compatibility.

# v1.56.0

- Record from the native respawn point and save the macro's origin and stop boundary. Replay returns to the origin. Record continues an unfinished selection by replaying to its saved end and placing a continuation checkpoint. New starts a separate recording. Completed macros are locked for recording.
- Add the shared Show >F control in Windows and Unload in Profiles. Set F to 10–20 in the main panel. Fast searches multiple windows. The other modes use SWA. Mark Accurate, Optimize and Alignment experimental.
- Simplify the mod settings and update marker defaults. Fix resetting a single uncommitted setting. Load the bundled Replay ding directly from the mod resources directory.

# v1.55.0

- Position FW captions by the marker center's screen half: upper half (including the midpoint) uses lower-right, lower half uses upper-right. Re-evaluate at draw time with current camera transforms in gameplay and the editor. Replace the screen-top-only check, which did not account for lower native mode ceilings. Keep all labels above all symbols and preserve progressive Replay visibility. Solver29 and stored results are unchanged.

# v1.54.0

- Render all FW numbers, comparison values and custom labels above all circle/diamond symbols, including other inputs. Share this ordering between gameplay and editor overlays, and retain Replay's progressive visibility for both parts of each marker.
- Check the proposed upper-right caption against the current screen top at draw time, including font scaling, outline bounds and camera transforms. Move it to the symbol's lower-right when it would exceed the screen, and restore upper-right when it fits again. No measurement or storage changes; solver29 remains compatible.

# v1.53.0

- Keep the active task's input mode enforced at scheduler entry, before gameplay ticks and after resets. Correct external CBF soft-toggle changes, native CBS/COS flags and CBF physics-bypass changes before physics; keep CBF continuous steps/Precision Fix enabled when required by the active measurement phase. Respect temporary native seed phases and restore pre-task settings on stop.
- Reject a no-CBF recording input if its accepted callback still observes CBF/CBS/COS enabled, rather than silently truncating a fractional command into a v3 event. Log external setting corrections for diagnosis; do not modify existing macros or saved measurements.
- Audit the Dec3 Kenos run:16 failed +0 inputs,31 origin checkpoint recreations including earlier anchors during reference search, repeated identical collision failures after rebuilding, no queued clock/order failures. Identify a shared Eclipse Frame Stepper/CBF toggle binding as a strong recording contamination cause; preserve source evidence and distinguish this inference from recorded setting history.
- Report the actual installed mod version in CBF trace headers instead of a stale literal. Keep solver29; no changes to measurement math or recovery decisions.

# v1.52.0

- Append (~x fp) to the white Replay ms line, using x=240/FW from the same unrounded, independently retained FW as the ms value. Show two decimal places; zero width uses inf. Preserve threshold filtering and independent fade behavior.
- Fit the longer feedback line within the HUD and regress fractional conversion, zero width and retained-value consistency. Keep solver29 and existing measurement data compatible.

# v1.51.0

- Split Replay frames and ms feedback into independent values/fade clocks. Every reached visible FW refreshes frames; only a threshold-qualified FW refreshes ms. Nonqualifying events leave the current ms text and opacity progression unchanged and cannot revive it after expiry. Qualifying replacements still light immediately; Replay/reset lifecycle clears both rows.
- Add Circle / diamond size (0.5x–4x), independent of label size. Default1x restores radius9;1.5x matches the previous radius13.5. Adapt label offsets and reduce outline stroke widths for smaller symbols. Refresh gameplay/editor markers without changing cached results.
- Regress independently retained ms conversion, unchanged fade across nonqualifying events, qualifying overwrite, expiry and clearing. Keep solver29 and measurement protocols compatible.

# v1.50.0

- Enlarge hollow circle/diamond radii from9 to13.5 and add black contour strokes. Use outlined numeric/comparison/custom-text marker labels in gameplay and the editor. Render each text outline as one shared glyph batch behind the foreground font, avoiding eight complete extra label nodes per marker.
- Hide FW status/debug text during Replay and while its retained histogram is displayed. Match histogram labels/counts and feedback to the marker font multiplier, right-align colon-suffixed group names and keep a4-unit gap before counts. Adapt the combined HUD to small windows.
- Add fixed colored x frames feedback1.5 row spacings below the last group, and a white y ms row one spacing below it. Highlight for0.10s then fade over0.80s on display callbacks; newer reached windows overwrite immediately. Add Replay ms threshold (frames), default10.00, range0..120 with0.01 steps. Only the ms row is thresholded; frames feedback always participates. Compare unrounded numeric FW against the inclusive threshold and derive ms as FW*1000/240. Hide a previous ms row immediately when the new event exceeds the threshold.
- Clear feedback with Replay/reset/practice/scene lifecycle and preserve it through display rebuilds. Test inclusive thresholds, raw-versus-rounded values, overwrite, fade,30/60FPS timing and millisecond formatting. Keep solver29, physics timing and saved numerical results compatible.

# v1.49.0

- Add Frame-window label size, adjustable0.5x–4x with default2x relative to the previous .32 label scale. Apply it to numeric, comparison and custom Text marker labels in both gameplay and the editor. Refresh visible/deferred markers when the setting changes; existing profiles and overlays use the current size without remeasurement.
- Keep circle/diamond geometry, menu/Windows/statistics text and solver29 data unchanged. This presentation setting does not enter result/cache identity.

# v1.48.0

- Add Skip rendering during Run, default on. Turning it off renders accelerated measurement in every Run mode without changing scheduler speed, physics timing, algorithms or profiles. Recording, Replay, pause and slow debug keep normal rendering.
- Route the setting through the existing Engine rendering predicate and atomic scene-drawing gate; refresh deferred visuals when it changes. Keep native presentation and all OpenGL functions untouched. Solver29 and existing caches remain compatible.

# v1.47.0

- Retain Replay counts after reaching a segment end, manual stop or death until the player respawns. Clear on every native reset, including internal checkpoint respawns, practice-mode exit and level exit; a fresh Replay starts at zero. Remove the recording-completed requirement. Freeze counts with the replay's grouping config so loading/selecting another macro/profile cannot change the retained result. External reset cannot capture a new empty result while stopping Replay.
- Treat shifted-trial endpoint distance rejection as an ordinary dead candidate on the first occurrence too. Return false immediately and let the existing variant/search driver restore the current anchor and continue. Remove its CBF origin-rebuild branch. Preserve normal-control drift, failed baseline, snapshot and input-clock integrity recovery. Debug traces identify endpoint-path-rejected and its local retry policy.
- Regress detached Replay count/config snapshots for partial recordings and reset/new-Replay independence, plus continuous and integer searches driven by endpoint distance failures. Keep solver29, precision protocols and existing profile compatibility; this changes recovery and display lifetime without changing the distance threshold.

# v1.46.0

- Consume native regular/platformer ending requests during Run before playEndAnimationToPos can create player actions, change pose or enter settlement. Mark current-physics requests as terminal survival and judge after the complete physics tick, retaining collision/death priority. Suppress stale or already-judged requests outside current trial physics without accepting them. Replay, recording and ordinary gameplay retain native animation routing.
- This applies to fast, CBF fast, accurate, optimize and alignment, including final click/release trials whose virtual successor is the recorded tail. Use the native ending decision as the cutoff rather than an arbitrary percentage that might skip remaining hazards. No checkpoint restore runs inside the native ending callback.
- Use solver29 and completion-policy metadata in profiles and experiment/debug files. Preserve historical files for viewing/editing under their original policy. Regress the captured PPF terminal time30212 versus tail30453 and a value-only model of a delayed ending action altering the restored29956 prefix; cover all modes, Replay/native routing, stale requests and same-tick death priority. The action model is not a simulation or unique attribution of the old GD failure.

# v1.45.0

- Alignment treats the native StartPos as the experiment origin. Reset there without later practice points, keep native world clocks/state, capture one full local origin and restore it for all100 phases. Mid-level recordings keep their relative timing; full macros select the first click after the StartPos time. Record origin kind, source/native times and relative click time; retain macro.first as source metadata rather than an implicit experiment origin.
- Allow controlled live CBF delta/queue building while an editor reference is retained, using a scoped editor context restored before native physics. Native recording, Replay and real editor updates keep their original context. Complete control-only priming explicitly after the CBF scheduler only when a newly reset scene did not consume its pending warmup. Keep actions paused, restore extraDelta, and retain strict priming failure checks with additional scene diagnostics.
- Regress captured PPF76 origin22054 and click22087, full-macro first-click selection, all100 local phases, editor context restoration/nesting and exceptions. Keep solver28 and saved precision protocols unchanged; no live100-phase retest claimed.

# v1.44.0

- Add CBF bisection iterations (10–20, default16). Freeze the selected count in each Run for CBF fast/SWA, multi-window refinement, release comparisons and all100 alignment phases. Derive the tiny-fraction guard as1/2^(iterations−2) frame; keep exact-boundary dispatch unchanged.
- Use solver28 and precision-qualified CBF profile names. Save and validate both iterations and the derived guard in profiles, alignment experiments and debug headers. Include iterations in hot-start compatibility; Load restores a CBF profile's saved count. Historical solvers retain their original iteration metadata, timestamp policies and filenames when viewed or edited.
- Test every supported iteration count, exact guard examples, probe counts and boundary accuracy, timestamp transport, malformed metadata, cache separation and historical profile round trips.

# v1.43.0

- Fix the captured alignment phase0.25 false integrity failure at f185.25: exact-boundary commands have already dispatched at BeforeCbfUpdate, so their history includes equal-time inputs. FrameStart still excludes them; BeforeInput retains queue order and excludes the target. Preserve all state tolerances and checks for genuinely identical histories, including ordinary phase-zero CBF fast trials.
- Log full phase-relative observation and queued-input times and include the executed prefix in integrity diagnostics. Regression tests reproduce the captured jump velocity11.18 versus grounded0 mismatch, verify same-time click/release ordering, and retain detection of real state drift. Solver27, guard1/4096, twelve bisections and existing profiles stay compatible.

# v1.42.0

- Reduce the CBF tiny-fraction guard from 1/256 to the requested experimental 1/4096 of a 240 Hz tick. Keep the exact-boundary native-command route and twelve bisections. Use solver27 with a new timestamp policy; preserve solver25/26's original 1/256 metadata when reading or editing historical results. Do not silently widen the requested small guard to cross velocity quantization.
- Add Frame-window marker decimal places, an integer setting from1 to2, default2. Automatic gameplay and editor marker numbers round directly from raw widths to the selected precision, including multi-window, native/accurate integers and comparison suffixes. The Windows numeric list always uses two decimals independently of that setting. Preserve literal numeric overrides and Text, and keep raw feedback colors/audio/statistics independent of label rounding.
- Persist one- and two-decimal marker variants in editor overlays. Older snapshots can regenerate their labels from the matching source profile without changing its measurement data or guessing which numeric-looking labels were custom Text. Refresh gameplay/editor markers when the setting changes.

# v1.41.0

- Fix alignment's false identical-prefix failure at phase0.19: the f186.1875 click had executed by physics time186.19, but FrameStart/BeforeCbfUpdate audits used integer186 and incorrectly excluded it. Audit at the full phase-relative physics time and keep existing state tolerances. Regress the captured vy0 versus11.179 case and retain rejection of actual identical-history drift.
- Remove per-fractional-endpoint +0 control replays from CBF fast and alignment. Reuse the one unshifted baseline trajectory; interpolate adjacent positions for the coarse endpoint-distance guard, using observed adjacent states at large discontinuities or dual transitions. Actual trial collision simulation, timestamp validation and twelve bisections stay unchanged. Use solver26 and explicit endpoint-reference-policy metadata; preserve older results for viewing under their original protocol.
- Preserve click-only then linked-release survival rules, skipping a linked rerun only when both input histories are identical through the entire fatal physics step or judgment horizon. Changes within that step still get tested. This also skips identical carried-release schedules without changing the outcome definition.
- Explain trial purpose in the HUD: baseline/probe, click only/click+release shifted/release search, full fractional physics time, alignment phase and first-click/input index. Clear the stale requested anchor from previous runs. In the captured macro input #1 is the f0 release and input #2 is the f189 first click.

# v1.40.0

- Make every mode record native/no-CBF v3 macros and Replay with CBF disabled. Keep CBF fast and alignment measurement enabled, using native source macros; fast/accurate/optimize remain native measurements. Preserve all CBF v4 recording, timestamp, codec and replay code behind a central inactive-source policy.
- Keep old CBF macros and result files available for viewing, rename, duplicate and confirmed deletion. Mark CBF sources inactive, use View in their list rows, and reject Run/Replay before configuring physics; do not silently quantize or rewrite fractional events. Viewing an inactive source does not replace the remembered native macro selection.
- Keep solver25, completed native-source caches, checkpoint/alignment behavior, twelve bisections and display formatting unchanged.

# v1.39.0

- Add alignment experiments: measure only the macro's first click with CBF fast/SWA on 100 physics grids, origin +0.00 through +0.99 tick. Create each shifted snapshot from a common full origin snapshot using one verified short physics interval; all probes restore that phase snapshot. Use phase-relative input timestamps and endpoint markers, preserve completed raw samples in separate alignment/*.fwalignment.json files, and show a scrollable one-decimal histogram. Report >F, unavailable survivors and checkpoint-clipped lower bounds separately; require one frame of lead-in before the first click.
- Keep ordinary measurement checkpoints on complete integer tick boundaries, rounding requested positions earlier and restoring the saved level clocks, step counter and delta remainder. CBF inputs exactly at a tick boundary now dispatch at native command end before PlayerObject update, avoiding the degenerate CBF zero substep without moving the physics grid. Preserve the small nonzero-fraction guard and twelve bisections. Verify captured CBF clock intervals after queue construction. New solver25 profiles preserve older solver timestamp policies on read/edit and never mix their measured outcomes.
- Accept entering the native end animation during the current attempt's physics as terminal success; collisions still take priority. Completed attempts bypass endpoint-distance comparison against frozen ending positions, so the last click need not wait for a delayed completion callback or frozen macro-tail clock.
- Replace the cycling Mode button with five blue mode buttons above the tabs, highlight the active selection, and remove Test CP. Keep popup scaling within the game window and keep existing manual text edits.

# v1.38.1

- Fix Windows-tab custom Text fields rejecting all typed characters: use Geode's CommonFilter::Any instead of an empty character allowlist. Keep unlimited length, draft handling, Save all, empty-text numeric fallback and saved measurement data unchanged.

# v1.38.0

- Respond to Save and Play still hanging with v1.37 loaded: remove all FWC hooks on glClear, glDrawArrays, glDrawElements and CCEGLView::swapBuffers, rather than leaving them registered/dynamically enabled only for Run. Leave native GL, presentation and driver/context synchronization untouched.
- Accelerated Run now suppresses scene-node traversal and Director stats only. Drawing callbacks perform atomic reads; no Engine/WeakRef access or hook enable/disable operations occur there. Clear suppression immediately on gameplay/editor initialization and scene teardown. Scheduler, physics, CBF clocks, actions, saves and solver24 data are unchanged; native clear/presentation work remains enabled.
- Keep one-decimal CBF labels, twelve-step boundaries and local origin recovery. The failed session has already exited/restarted, so no new hang dump was taken and removal of the suspect display path is not claimed as a reproduced root-cause proof. Manual Save and Play verification after loading the new DLL is still required.

# v1.37.0

- Diagnose the v1.36 PPF full new stop at input #647: two unshifted controls complete the recording, while the -15f solo/linked trials disagree on their pre-input rotation after restoring the same checkpoint. The source macro is native/no CBF, clocks match in both reported faults, and the failure precedes bisection.
- Escalate a repeated execution-integrity failure from one rebuilt checkpoint to the existing fresh-origin-prefix route for the current input only, including CBF. Keep all timestamp, pose and collision checks. A further integrity fault on origin trials stops with completed data retained. Ordinary CBF failed-baseline reference search is unchanged.
- Retain origin-family prefix witnesses across independently recreated checkpoints, discarding the bad checkpoint family once when fallback begins. Keep exact offset/linked schedules and correct advance behavior after saving; expose origin-trials in diagnostics. Preserve solver24 and compatible completed results, one-decimal labels and twelve bisections.

# v1.36.0

- Display automatic CBF FW labels with one decimal using explicit half-up rounding, including multi-window and comparison labels in gameplay, Windows and refreshed editor overlays. Preserve raw measurement data and manual numeric/text overrides; colors, dings, eligibility and counters still use raw widths.
- Reduce both SWA and multi-window boundary bisections from 16 to 12 per side. Use solver24 with `cbf-bisection-steps:12` for new results, preserving older files separately. Solver23 profiles still decode and keep their original sixteen-step metadata when edited; loaded historical results use the new display formatting without remeasurement.

# v1.35.0

- Fix CBF preparation aborting at frame zero when a later native or fractional input has an unresolved +0 outside the one-frame-clearance domain. Reproduce `ppf full new`: #347 click and #348 release both occur at f14158; #348 requires a reference inside [1,96]. Preserve both source events and defer resolving that input until measurement reaches it.
- At that input, try the first legal reference using the existing +1,-1,+2,-2 search order, construct its checkpoint/schedule with that pending time, and adopt it only after a surviving reference trial. Failed candidates continue the bounded search; empty intervals report the exact input and retain completed results. Strict validation of saved nonzero references remains enabled.
- Share zero-reference planning behavior with the profile decoder, preserve custom text when downstream results are invalidated by a changed reference, and add same-tick/ineffective-event/checkpoint-Holding/profile regression tests plus a read-only real-macro planning audit. Solver23 and compatible existing results are unchanged.

# v1.34.0

- Increase CBF boundary bisections from 10 to 16 per side for SWA and multi-window refinement, including optional release-search comparison. Keep endpoint screening and the existing recovery policy unchanged.
- Use solver23 for new measurements and record `cbf-bisection-steps:16` in CBF profiles and trace headers. Historical profiles remain loadable for display and editing; their ten-step results do not seed the new precision.

# v1.33.0

- Add an optional text field to the right of each FW value in Windows. Save all persists edits across pages with the selected profile. Nonempty text replaces the marker's numeric label in gameplay and the editor using the same font and size; clearing it restores numeric display.
- Keep custom text separate from numeric overrides, measured windows, colors, ding pitches and statistics. Existing profiles remain compatible and resume with solver22.

# v1.32.0

- Handle CBF's native firstFrame reset during an already running task, including foreground-to-background switching without pause. Read the verified inverse firstFrame/skipUpdate flags on each controlled scheduler callback and prime CBF before queuing any macro input or endpoint marker. Keep command/timestamp integrity checks strict; native fallback is never accepted as a fractional event.
- Freeze every previously running Cocos action target during control-only priming and resume exactly the targets that were paused by that operation. No player or moving-world action time is consumed. Priming does not spend a Replay/debug wall-clock tick or count against the requested physics batch, preventing repeated background callbacks from starving playback. CBF recording keeps its native clock path.
- Validate the new read-only state interface against the installed CBF v1.5.0 hash and loaded first-frame branch signatures. Log cbf-priming decisions, native frame/splitting gates and focus state for future failures. Solver22 CBF profiles require cbf-resume-policy; historical profiles remain available for display in their original files. Source macro timings and timestamp transport are unchanged.
- Reproduce the saved v1.31 background-failure shape: a valid interior queued timestamp and matching button arrive through native fallback (midStep=false, timestamp0). Add priming lifecycle/cache-policy regressions. In-game background handoff still requires validation after manual restart.

# v1.31.0

- Preserve the native dash rotation on both icon and glow sprites in custom checkpoints, including the repeat/rotate action's elapsed time, first-tick state, starting angles, rotation amounts, speed modifiers and tags. Reconstruct independent actions after native reset, then restore their progress after startWithTarget. Keep the exact child angles; stopDashing copies the icon angle back to the player, so these are physics-relevant states. Apply to measurement checkpoints and recording's custom checkpoints.
- Keep icon/glow rotation phase unchanged during CBF scheduler priming. Handle measurement-anchor transitions before advancing the controlled scheduler clock; the old skipped boundary callback left native CBF lastFrameTime one tick behind, causing the fresh baseline to fail its interval audit. Keep the clock checks enabled.
- Use solver21 and required checkpoint-rotation-policy metadata so historical results remain displayable in separate files. Add action-phase restoration/cache regressions and child sprite angles in debug traces; Test CP includes full saved dash action details. Core tests and Windows native build pass; the repaired dash continuation still needs in-game validation after a manual restart.
- Clarify baseline reference recovery: it searches integer offsets +1,-1,+2,-2,... and accepts the first survivor. A recorded -1 reference is not a measurement that the source input clock is exactly one frame wrong. Macro recording timestamps/phases and normal Replay timing are unchanged.

# v1.30.0

- Add FW > Test CP for a selected input and offset in fast/CBF fast. Run thirteen bounded probes on one custom checkpoint: fresh +0, then three cycles of restored +0 / x alone / x with its corresponding release moved / x alone again. Preserve the selected macro and previously loaded FW profile; diagnostic trials do not save frame-window results, adopt new references, or publish editor overlays. F7 cancels normally.
- Record diagnostics/snapshot-*.jsonl even with verbose CBF logging off. Include checkpoint restores, identical-prefix differences, actual PlayerObject update/rotation calls below CBF, typed player scalar/bounded container values, inherited transform/last-position fields and running-action counts. Only the targeted diagnostic interval gets these detailed records. Include actual FWC/CBF/Eclipse scheduler/player-hook priorities. Solver20 and ordinary measurement rules remain unchanged.
- Recheck current public bot sources. zBot's free practice fix preserves only Y velocity; ToastyReplay restores a selected bundle of motion/flags/environment state; the saved Silicate-derived player implementation preserves the same rotation fields already captured here. None of these establishes that all CBF/global/scene state is restored. Current Silicate source endpoint is unavailable; release notes alone cannot verify its implementation. Inspect the installed GD rotation code read-only: normal cube rotation is updated directly in native rotation/angle interpolation; do not presume an outstanding Cocos action is the cause without the new trace evidence.

# v1.29.0

- Add passive trial-integrity checks without extra probes or routine origin replays. Compare only the same macro, snapshot, observation time and already-executed input prefix. Check local frame/pre-CBF split states and pre-input state; different macros and deliberately changed earlier inputs get separate witnesses. Float position tolerance scales with native float precision. Also verify typed player values immediately after restoring the snapshot.
- Verify the supported CBF interface for Run/CBF Replay even with debug logging off. Match accepted command identity, its original timestamp, captured frame interval, physical frame and resolved fraction to the queued event. Unscheduled, stale-clock and native-boundary fallback events invalidate the trial instead of silently becoming an alive/dead observation.
- On an integrity failure discard the unfinished search and rebuild one checkpoint from the current macro origin. A repeated integrity failure stops with completed results retained; it never searches a new reference timing to hide a clock/state fault. Preserve a compact integrity diagnostic even with verbose logging off. Use solver20 and required trial-integrity-policy metadata; historical files remain displayable and are not overwritten by new tests.
- Audit the original Trip A outlier read-only. The source release is27.7447717912f after click#174, beyond F20, so automatic short-tap carry is never needed in its domain. At the identical+4.0625 click timestamp, two trials with equal visible restored pose/RNG/extra-delta differ by.939453125 in X before the future release; +4.21875 also falsely survives with the release unchanged. This proves inconsistent trial execution, not a unique lower-level cause or a live-verified fix for8.515625 versus7.734375. Save reproducible evidence and tests; do not require re-recording Trip B.

# v1.28.0

- Fix the scheduler priority lookup: the generated Geode key is cocos2d::CCScheduler::update, not CCScheduler::update. The prior lookup returned an ignored error, leaving the intended FWC-before-CBF ordering unestablished. Check errors and log the actual scheduler priorities in debug headers. Use solver19 and required cbf-clock-policy metadata; retain historical data for display.
- Register all six drawing/presentation hooks with auto-enable=false before ownership is claimed. Enable them only for accelerated Run and disable them at outer scheduler boundaries for Pause/debug/Stop/Replay/scene changes. Render callbacks only read an atomic suppression flag; no Engine, WeakRef, UI rebuilding or hook toggling inside those callbacks. Flush deferred visuals at scheduler boundaries. Editor loading and ordinary play do not traverse these hooks.
- Investigate the live Save and Play hang with a local read-only minidump. The main thread was waiting in the NVIDIA/OpenGL presentation path with FWCRunPresentation in its caller chain; one sample does not prove the wrapper caused the wait. Dormant idle hooks remove the new renderer interception from loading/normal gameplay; corrected loading still requires a manual restart and actual reproduction. The game was not closed, restarted or patched in memory.
- Inspect Trip A's unique >.1-frame discrepancy at click82. Early absolute boundaries agree within.008 frame; the late edge differs by about.789 frame. At the same scheduled click+4.0625, changing only a future release changes pre-click x from17264.181640625 to17263.2421875; some nominal fractional clicks execute at the tick-start position. The recorded8.52 late boundary is therefore unreliable. This identifies inconsistent CBF prefix/substep execution, but does not prove a specific snapshot field or that scheduler ordering alone fixes it.
- Extend default-off debug logs with a read-only, fingerprint-verified CBF clock observer, native queued timestamp/resolved fraction, native step/midstep state and player state immediately before CBF's update near the target. No extra probes, origin audits or forced interruption on small drift.

# v1.27.0

- Suppress accelerated Run rendering across the scene graph, Director statistics, OpenGL clears/draw calls and buffer presentation. Skip at CCNode::visit rather than only PlayLayer::visit; standard OpenGL exports additionally suppress direct drawing outside node traversal. Do not replace Director::drawScene or its scheduler: keep physics, CBF timing, triggers, actions, input/event polling, saves and recovery unchanged.
- Apply only to the current live, unpaused measuring scene with slow debug off. Replay, recording, F8/Debug Start, Pause, completion, Stop and scene exit render normally without toggling persistent graphics settings. F7/F8 remain responsive through the existing scheduler budget. Skip buffer exchange during accelerated Run to avoid submitting frames or waiting on presentation.
- Defer FW label/marker/statistics reconstruction while rendering is suppressed; rebuild from the latest real results on the next rendered visit, slow debug or Stop. Per-input result persistence and latest editor-overlay data still update. Rename the batch setting to describe scheduler batches rather than rendered frames. Solver18 and saved measurement compatibility are unchanged.

# v1.26.0

- Inspect the actual v1.25 Trip A/B traces. Trip B #33's x=-5 at2559 reports alive/grounded=false, while x=-5.01953125 at2558.98046875 reports collision/grounded=true. Multiple earlier clicks exhibit the same integer-only early survivor. This violates the continuous single-window premise: binary search traps the early edge at-5.009765625, producing the exact11.30859375 width. Trip A's noninteger input timestamps avoid this frame-start case. The reference positions/checkpoint pose are stable; these failures are collisions, not distance rejections.
- CBF v1.5.0 source constructs a FLT_MIN substep at a timestamp equal to lastFrameTime and performs a player update/collision pass before delivering the input. The installed GD binary's setYVelocity rounds to.001 (factor1000 and CRT round); an ordinary cube's gravity still rounds to zero with a.0001-frame nudge. Guard the first1/256 of the same240Hz tick at1/256, about16.28 microseconds and less than.004 frame. Other fractions remain unchanged. The monotone periodic transport preserves event order and existing gaps of at least one frame. Use the same transport for CBF Run/Replay and endpoint markers; native recording/Replay and source macro bytes are unchanged.
- Extend optional traces with input-queued records: requested/scheduled and queued times/fractions, exact queued wall timestamp, and frame-start-guard. Fix JSONL output to compact one-object-per-line; the read-only inspector also supports old pretty-printed object streams. Debug remains default off, with no extra probes or origin checks.
- Use solver18 with required cbf-timestamp-policy metadata; historical profiles keep their old semantics and remain displayable. Add realistic-QPC boundary transport tests, nonzero-fraction preservation, an exact11.31 recorded-outcome model and its guarded continuous result, cache-policy validation and JSONL formatting. These tests are not a live GD physics reproduction; remeasured in-game widths still require validation.

# v1.25.0

- Remove v1.24's mandatory full-origin +0/edge audits and its full-origin-per-probe CBF fallback. Restore custom snapshot checkpoint trials. Large drift, failed baseline or failed snapshot restore rebuilds one checkpoint from the macro origin, then measurements reuse it. A still-failing baseline searches legal reference offsets using the rebuilt checkpoint; unrelated prefix deaths do not search a later release.
- Add **CBF measurement debug log**, default off and independent of slow Debug Start / F8. Log binary brackets/iterations before each physical trial and the final combined click/release outcome, legal bounds, neighbouring source/scheduled timestamps, CBF callbacks, player states, checkpoint capture/restores, exact endpoint reference positions, collisions, reference adoption, recovery reasons and raw saved windows. No additional probes or diagnostic files with this option off.
- Keep accepted prefix corrections and successor carry, without claiming full-origin certification. Solver17 metadata separates the restored policy from solver16; historical profiles remain readable. Logging is not part of the cache identity and never changes distance settings.
- User has confirmed Trip A's 8.42f is correct and Trip B's 11.31f is incorrect. The specific cause of that earlier boundary error remains unproven; these diagnostics support the next reproduction. This update does not claim to fix that width difference.
- Replace the retired audit tests with regressions that diagnostic reads leave all probe choices and widths unchanged, expose real alive/dead brackets, terminate after the existing two endpoints plus twenty bisections, preserve >F shortcuts, and retain historical solver16 metadata decoding.

# v1.24.0

- Investigate Trip A/B from the actual saved files. B #33 at2564 has [-5.009765625,+6.298828125],11.30859375; A #35 at2566.889742236152 has [-5.009765625,+3.408203125],8.41796875. Absolute late edges agree within .001 frame; the discrepancy is early, not release clipping. Their source holds are21 and24.67760282231 frames and both domains already reach +F20. Add exact timestamp regressions, including +F30 carrying release.
- Fix a concrete solver15 regression: Trip B's completed #47 at3400 adopted reference -1, then measuring the following release reverted that click to3400. Retain only origin-verified references in subsequent prefixes; exclude future corrections from earlier-input tests. A newly adopted reference invalidates downstream cached windows and records any automatic successor carry, including its exact fractional time. Relative linked probes start from that effective baseline. This supersedes solver15's local-only prefix policy.
- Before adopting a replacement CBF baseline, test it as a complete origin trial, without stopping at/restoring a trial checkpoint. A baseline that survives only an inaccurate checkpoint cannot be propagated as a valid correction.
- CBF SWA verifies +0 and each observed alive/dead edge bracket by complete origin trials before saving, including >F shortcut witnesses. A mismatch discards the unfinished estimate and remeasures that input entirely from origin. Comparisons use the same procedure; committed results advance from the baseline prefix, never the last shifted candidate. This adds origin replays and may increase runtime.
- Distinguish physical death before both source/shifted target times, with the target not dispatched, from valid late-click/late-release failure. Retry an untrusted prefix from origin; if the complete origin prefix also dies, report its frame instead of searching unrelated release offsets into the hundreds. A repeated failed checkpoint control also switches to full-origin controls before reference search.
- Write independently flushed diagnostics/cbf-<run>.jsonl for CBF Run, with actual scheduled target/release times, variant, checkpoint/origin route, target execution/state, collision/path rejection, verification expectations and saved windows. Recording and Replay do not write these traces. The newest Geode log was empty during this investigation; no missing log content was assumed.
- Use solver16 caches and verification-policy metadata for the changed CBF semantics. Historical results remain displayable. Fractional baseline references are accepted only when they exactly describe a carried successor; ordinary searches remain integer ticks. Distance preferences are unchanged.

# v1.23.0

- Add **Always show frame-window markers**, default off. Off keeps Replay's progressive accepted-input reveal; on shows every available marker immediately. Counts/dings still follow actual Replay progress and practice-only gameplay visibility remains unchanged.
- Add **Show latest frame windows in editor**, default on. Explicit Load and every new measurement Run establish the latest view for that level; saves update completed portions, including an interrupted Run. A new empty Run clears the previous view instead of falling back to old windows. Merely selecting a macro or playing Replay does not replace the latest view.
- Persist a lightweight presentation-only snapshot per local editor level (downloaded/official IDs use a separate namespace). Render hollow shapes and labels in editor world coordinates, following zoom/pan, and refresh on returning from gameplay. Shared marker generation preserves measured positions, raw feedback widths, optional comparison labels, manual overrides and existing >F filtering. Editor nodes are not GameObjects and never enter level data or solver caches.
- Keep both label variants so the comparison setting can redraw the editor view. Edits/deletions update it only if they belong to the current latest result identity. Snapshot retention continues while the editor display option is off. First use starts tracking on Load/Run after this update.
- Add regressions for snapshot persistence and key isolation, partial/provisional/above-F filtering, measured/source positions, comparison and manual labels, empty new-run views, malformed snapshot rejection and unchanged actual result data. Solver15 remains unchanged.

# v1.22.0

- Add a compact blue FW SET button beside FW in the level pause menu. It opens the mod's complete Geode settings without leaving the level.
- Disable/dim this button during Run and Replay, with a callback guard as well. Refresh availability while paused so F7 or Stop immediately makes it usable again. Recording remains allowed to open settings.
- Block starting Record/Run/Replay through shortcuts while this settings popup is still open, preventing a task from starting behind an editable settings page. Closing settings keeps the level paused. No solver/cache changes.

# v1.21.0

- Diagnose the latest v1.19.0 interruption: measurement366 requested origin recovery at checkpoint15921 after endpoint drift; the replay physically collided at3085. Earlier measurement66 adopted a local -35f reference. Fix a schedule-context defect: saved CBF reference offsets now apply only to the input currently being measured. Origin/advance prefixes and other inputs keep the original macro times. Optimize continues using its actually committed macro. Add origin-failure context to logs; the exact physical cause of this recorded collision still requires gameplay reproduction.
- Extend late click bounds through the immediate successor, up to +F, clipped to second-next minus two full 240 Hz frames and the recording end with room for a carried final successor. When a delayed click leaves less than one frame to its next event, move only that event to click+1. Release/left bounds remain unchanged. Apply the same scheduler to integer/CBF fast, accurate/optimize and seed/reference trials; retain fractional CBF timestamps and native phases.
- Independently measured pair c2 and independent release-search candidates keep their requested offsets; reject conflicting combinations instead of silently collapsing distinct offsets onto one carried timestamp. Unmeasured successors are carried. Optimize first-survival and midpoint checks execute the candidate schedule, including the carried successor. Clear incompatible y=0 expectations for a midpoint that now carries the independently probed partner.
- Optimize progress v6 records following-shift for normal steps and reference rebases, validates chronological history through later processing/rebasing of that successor, and resumes v4/v5 commits by upgrading their metadata. Source recording format stays unchanged.
- Use solver15 cache identities for the changed measurement protocol; old profiles remain loadable for display and never seed new windows. Add scheduler sweeps across native/fractional neighbour gaps, exact edge/recording limits, pair ordering, local reference isolation, optimize carry persistence and history validation.

# v1.20.0

- Add default-off **CBF: rebuild non-wide inputs from origin**. SWA's initial endpoint screen still skips wide inputs immediately. For retained inputs, replay the current measurement macro from its recorded origin to the legal left boundary, capture a fresh custom checkpoint, then repeat baseline and all window probes. Do this once per input/reference in a Run, sharing the refreshed checkpoint with an optional comparison pass. It is independent of automatic drift recovery; a newly adopted reference can refresh again.
- With SWA off there is no wide screen, so refresh every measured input before its exhaustive CBF seed. Do not reuse/write a native seed for this policy, or perform a redundant origin pass solely to convert that seed to CBF.
- Store the checkpoint policy in result metadata and a separate `-fresh` configuration family. Old files default to the existing policy; Load restores the saved policy, and matching profiles still skip completed inputs. Distance preferences are unchanged.
- Add tests for endpoint-screen completion, clipped/zero bounds, wide skips, no repeated rebuild loop, reference changes, multi-window gating and profile identity/serialization. Solver14 remains unchanged for the default policy.

# v1.19.0

- Replay starts with frame-window shapes/labels hidden and reveals each input's marker when that macro input is accepted. Keep the reached set through redraw and stop/completion, clear it on retry, and restore ordinary full-result presentation for a new measurement, selection or load. CBF reveals/counts/dings occur at the accepted subframe callback rather than when its event is queued at tick start.
- Omit automatic original-window stars from default labels, including comparison/multi labels. Keep stored original flags for colors, audio, statistics and research, and preserve user-authored stars in display overrides and the editor.
- Keep CBF's measurement algorithm and two-decimal display unchanged. A raw 9.9970703125 formats as 10.00; 10.49 formats as 10.49. Ten bisections can estimate exactly 10 for a synthetic true width of 9.999. Integer rounding remains limited to feedback/statistics buckets.
- Add regressions for progressive reached state and retry/recount, starless automatic labels, retained manual stars, two-decimal formatting and the bisection precision example. Solver14 caches remain compatible.

# v1.18.1

- Replay now follows the macro's recorded CBF source flag: native/no-CBF macros automatically disable CBF; CBF macros enable it even when another measurement mode is selected. Select the route before configuring physics, auditing references or building the event schedule.
- Record/Run keep following the chosen measurement mode, including measuring native macros in CBF fast. Preserve loaded FW profiles, decimal labels/statistics and measurement settings independently of the Replay physics route. Show the actual route in the panel/HUD and log source versus selected mode for diagnosis.

# v1.18.0

- Run now retains compatible explicitly loaded/current result data instead of unconditionally replacing it with an automatic cache lookup. Partial and intentionally empty/deleted profiles remain authoritative; only missing primary/comparison inputs are scheduled. Log retained completed counts, source, configuration, distance, macro hash and full level revision.
- An explicit Load with matching mode settings but incompatible macro, level revision, solver, accurate algorithm or distance now reports the reason before starting measurement, retaining the loaded data. Load matching results or reselect the macro to start fresh with current settings. Never change the distance preference. User changes to mode/F/SWA/comparison still select that new configuration's cache.
- Explicitly loading a compatible accurate result requests pair hot start for that Run even when the default fresh-run accurate-resume option is off. Clear that intent on selecting/recording a new macro; completed and deleted pair behavior is preserved.
- Size the list's CCMenu to the full page height with a zero anchor. Geode GenericContentLayer culls direct children by their bounds; the previous screen-height menu was hidden at the top of tall Windows pages, hiding Del until scrolled down. The fix also applies to macro/profile list controls without enlarging the panel.
- Core regressions cover loaded partial/empty/deleted data, configuration/revision/distance/solver/algorithm compatibility, and primary results with missing comparisons. Existing deletion and measurement regressions remain enabled.

# v1.17.1

- Stop restoring the global endpoint distance setting from loaded profile metadata. Loading a legacy distance-30 result previously overwrote the user's selected 120. Profile distance is now descriptive/cache-validation data only; all new Runs read the user setting, and mismatched loaded results show a saved/current distance notice.
- Audit recording, Replay, Run, recovery and settings restoration: none writes path-distance-limit. Keep the default 120 and existing distance-qualified cache identities. Existing user preferences and old result metadata are preserved.

# v1.17.0

- Add Del on each Windows row and Del all in the Windows toolbar. Every deletion requires a Cancel/Delete confirmation, identifies the current profile, and is refused while a task is active or when the macro/profile/level changed. Keep the existing compact panel dimensions and preserve list scrolling after deletion.
- Atomically save a partial/empty profile with deleted rows unfinished, including clearing original/comparison values and label overrides. Keep the profile file so older cache fallback cannot resurrect the deletion; hot start remeasures deleted inputs when reached. Deletion affects only the loaded configuration, preserving the macro and other profiles.
- Accurate single deletion removes every pair contributing to that input and recomputes remaining provisional minima; delete all removes both summaries and pairs. CBF single deletion preserves its baseline as a validated pending-reference so later completed windows retain their playback prefix. Delete all resets those alignments too.
- Refresh markers and recount visited replay statistics without prematurely hiding completed replay counts. Regressions cover reload persistence, full/partial/accurate/comparison deletion, pending reference validation, unchanged unrelated data, stale rows and paired minima.

# v1.16.0

- Optimize initial +0 failures now search for a new reference at 0,-1,+1,-2,+2,...,-2F,+2F, clipped to neighbouring inputs +/- one frame and recording limits. This includes a future input whose fast/SWA filter fails after earlier committed timing changes. Other modes keep their existing recovery rules.
- Use original fast survival horizons and click-only / same-offset-release alternatives. Persist the corresponding release too when the accepted candidate requires it. Establish a fresh surviving baseline without comparing to the dead old baseline's missing endpoint; normal measurements retain distance and repeatability checks.
- Atomically save adopted event frames and reference-rebase history without advancing the processed frontier. Replay from origin to rebuild the ordinary +/-F checkpoint. Invalidate changed-hash filters and preserve earlier commits; never substitute a future filter checkpoint for an earlier frontier. Keep pending search candidates on checkpoint retry and avoid repeatedly adopting an already failed reference.
- Add progress v5; matching v4 resumes and upgrades. Independent FW caches stay solver14. Diagnostics preserve each search and candidate/linked outcome. Regressions cover signed search order, +/-2F endpoints, F=120, boundary clipping, future-input fixes, linked release adoption, JSON hot start, unchanged prior steps and malformed rebase histories.

# v1.15.0

- Add Compare independent release search, off by default, for fast / CBF fast clicks. Measure the original rule and a separate rule: click alone, then corresponding release offsets +1,-1,+2,-2,...,+F,-F until one survives. Keep release bounds, one-frame neighbour clearance and the original survival horizon. CBF release candidates are integer 240 Hz frames while the click remains continuous.
- Display original;comparison, including >F for a skipped comparison. Release inputs keep their existing single value. The toggle hides/shows saved comparisons immediately; colors, sounds, statistics, visibility, manual original labels and accurate/optimize filtering still use the original result.
- Save both outcome vectors/window geometry in independent -rc profiles. Persist the original first and allow hot start to fill a missing comparison. Reuse compatible original caches; also save new original results to normal profiles so disabling comparison and accurate/optimize keep their caches. Partial comparison work is never saved as complete. Both methods retain the same CBF reference; a comparison control that still fails after rebuilding stops without overwriting the original.
- Test original versus expanded windows, continuous CBF widths, exhaustive multi windows, fractional scheduling, legal candidate order, unchanged feedback, cache identity and full/partial/malformed comparison serialization.

# v1.14.1

- Raise the default endpoint path distance from 30 to 120 world units to reduce false rejections of shifted wave inputs. Keep existing explicit settings and saved profile distances. All runtime/storage defaults agree; historical v1 optimize metadata still means 30.
- Keep solver14 and existing distance-qualified cache identities, including -d120. Click/release survival horizons, collision checks and linked-release alternatives are unchanged.

# v1.14.0

- All measurement modes now clip +/-F to the previous input plus one 240 Hz frame and the next input minus one frame, instead of splitting gaps at their midpoint. Preserve fractional CBF timestamps, recording limits and native integer rounding. Apply the same structural bounds to CBF alternate-reference searches and linked releases.
- Reject joint accurate/optimize shifts that leave neighbouring events less than one frame apart. Report domains without a legal +0 explicitly; never invent baseline survival or loop on an impossible checkpoint.
- Use solver14 caches and optimize progress v4 with the interval policy recorded. Historical profiles validate against their original midpoint domains, remain loadable, and cannot seed a new-boundary run. Old optimize progress is readable but starts a fresh pass, preserving the current macro timings.
- Add regressions for expanded and one-frame/empty intervals, exact CBF clearance, joint shifts, changed optimize checkpoint boundaries, historical profile loading and cache/progress isolation.

# v1.13.0

- Optimize always keeps <=F effective inputs. For a wide input, adjust it only when one of the next two raw list entries is <=F; earlier entries in a wide run and an all-wide tail are skipped unchanged. Ineffective releases count as wide and occupy a raw lookahead slot. Unknown classifications request the needed fast data, never an assumed skip. Eligible inputs keep the existing filtered c2/c3, R/calc, midpoint and legal-bound rules.
- Classify the current input too, stop distant lookahead as soon as a skip is known, batch consecutive known skips and reuse compatible fast data in memory. Zero-offset commits preserve event references/hash rather than invalidating an unchanged timeline's fast cache.
- Remove both initial whole-level reference playback and remaining-route/completion validation after every selected midpoint. Keep original/repeated pair controls and the selected (x,0) local repeat, then commit immediately. Build local normal reference paths from the current committed prefix; replay modified timings to each next checkpoint. No optimization step waits for a full-level finish or a ten-second completion tail.
- Save metadata v3 with the explicit selective/local policy and skipped flags. Skipped steps retain identical frames with empty R; every processed input still advances resumable progress atomically. Existing matching v2 progress upgrades without losing earlier commits. Diagnostics v2 distinguish skipped entries and locally committed R, explicitly recording whole-run-validation:false. The UI reports processed rather than optimized counts.
- Keep FW solver13 and existing compatible fast caches: this changes optimize policy, not independent measurement semantics. Core tests cover wide-run selection, immediate/raw lookahead, exact-F/display/ineffective-release boundaries, missing data, no distant scan on skips, mixed skip/adjust save/reload, unchanged cache identity, legacy upgrade and local commit without whole-level completion. Native Windows compilation/install are checked separately; no live gameplay run is automated.

# v1.12.0

- Remove CBF's checkpoint-restored +0 per-tick verification and tiny-reference mismatch rejection. Retain strict controls when CBF is off. Large original/normal-reference drift uses the configured distance limit to rebuild the current checkpoint from the macro origin, without repeating a tiny-error abort after rebuilding.
- If a rebuilt CBF baseline still dies, search +1,-1,+2,-2,... integer 240 Hz frame reference offsets until one survives. Bound search by neighboring input midpoints/recording limits, not F. Search each chosen reference's clipped +/-F interval; rebuild an earlier checkpoint when required. Retain actual prefix-death and unreachable/empty-domain diagnostics rather than inventing a survivor.
- Store completed CBF reference-offset values with relative window geometry. Carry prior corrections through later tests and hot starts, including Holding and successor horizons. Do not edit original macros or silently retime Replay. Preserve completed results when a later reference fails; partially searched rows remain incomplete. Rebuild invalid CBF multi seed brackets rather than aborting for precision/route disagreement.
- Fix CBF recording's clock lifecycle: latch the interval start before the native scheduler chain; read current-frame end, live step count and original accepted timestamp at delivery. Stop depending on getModifiedDelta before/after-hook ordering or the overwritten lastFrameTime. Correctly record genuine native initial/resume-boundary inputs without demanding midStep; retain full precision and validation for real substeps.
- Use solver13 caches, with reference-policy metadata; older profiles remain explicitly loadable. Add regressions for shifted-reference order/clipping/beyond-F search, corrected schedules/Holding/horizons, profile save/reload, unchanged macro bytes and latched multi-step clocks. Audit the installed CBF binary's clock, stepCount, midStep and command signatures. Native build/installation and core tests are verified; live recording/replay still requires an in-game check.

# v1.11.0

- Shorten fast/CBF fast's existing real-successor horizon t to min(t,t+input offset). Accurate/optimize pairs use min(c3,c3+y), where y is c2's offset. Do not move real successor events or extrapolate virtual tails. Compare endpoint distance at the actual shortened time. Keep the linked-release alternatives and all legal bounds.
- Add exact fractional CBF endpoint markers, intercepted before any GD input can execute. For a shortened fractional horizon absent from the normal baseline, replay the unmodified macro to that same marker and cache its actual position. Do not round time or interpolate reference positions. Ignore remainder-of-tick contacts after the decision, as before.
- Research zBot practice code and GucciBot's complete checkpoint/level-state implementation. Keep 249 player value fields and supplement anchors/recording V points with 162 distinct Windows GJGameState fields (union aliases once), the complete 2000-value variance table, level/replay random seeds and native step counter. Deep-copy maps/action vectors. Preserve native world/trigger restoration and avoid writing stale scene/collision pointer working sets. Keep max five checkpoints.
- Verify fast/CBF's initial +0 against a checkpoint-restored +0 path before accepting offset probes, not just whether it survives. In every measurement mode, recover recorded-reference mismatches, original +0 death and inconsistent repeated controls by replaying the current macro from its recorded origin to the affected c1 boundary, placing a new checkpoint and restarting only the unfinished input/pair. Preserve completed measurements and committed optimize edits. A repeatedly bad checkpoint switches that input to a fresh origin prefix before every trial; an inconsistent original route stops with diagnostics rather than retrying forever. Resets remain outside physics callbacks. A non-CBF multi-window seed builds its subsequent CBF reference from a fresh CBF origin prefix.
- Run the initial rebuilt control directly from the actual prefix state, restoring pre-placement values/RNG without a native checkpoint respawn. Pin a mid-level origin when available; support native StartPos, and report unavailable origins explicitly. Full optimize candidate fallback now uses a native origin replay too. Save discarded R with restart reasons in optimize diagnostics.
- Use solver12 caches and record the horizon policy; retain solver3-11 for historical display. Portable tests cover earlier/late/virtual/fractional horizons, endpoint marker ordering/no gameplay dispatch, bounded recovery, every distinct game-state field and independent container copies. Windows build passes; live portal/wave verification remains manual.

# v1.10.1

- Fix the immediate Run crash introduced while expanding v1.10.0 snapshots. Both new crash logs identify CCArray::count called on m_unk958; the binding labels it CCArray*, but live bits are not a valid object. Preserve the complete field representation as opaque bytes, with no dereference or retain/release. Keep all other expanded state. Add a regression using the actual invalid-pointer bit pattern.

# v1.10.0

- Recover the reported optimize #6 grid from actual trial logs: R=[0,0,0,0,0,0,0,0,0,4,5,4,4,7,5,5,0,0,0,0,0], selected [-1,+5], f1/f2=(7,4), midpoint +2. Its (x=+2,y=0) pair survives f27302; full candidate playback dies at f27312. No selected row is zero. This can be a longer-range effect beyond c3; it is not by itself evidence of incomplete player state.
- Preflight every legal optimize c1 offset to c2's earliest legal tick before scanning conditional c2 offsets. A prefix collision makes R_x=0 immediately, skipping all y. Do not impose final endpoint distance at this intermediate cutoff, or incorrectly discard y=0-dead rows that another legal y can rescue.
- Restore the complete Windows player value table: 249 typed fields, including animation names/enables and previously omitted effect/state values. Preserve particle-array contents and pending checkpoint references alongside rings/collision dictionaries and pose. Audit against the generated Windows header; retain all value fields and native ownership for scene nodes. Keep native activation/removal and the five-checkpoint limit.
- Save a new optimize/*.fwoptimize.json diagnostic experiment per Run, including failed pair R, row probes, first-input survival, selected midpoint and validation evidence. Keep unverified candidates out of the atomically committed macro/resume history. Add zero-row guards and repeat the chosen (x,0) before full validation.
- Compare selected-midpoint and candidate trajectories and report the first differing player field at the pair endpoint. A checkpoint validation failure gets one independent retry from the original origin; commit only an actually valid candidate. Rebuild the next prefix from origin after this fallback succeeds. Distinguish death beyond the pair horizon from repeatability changes.
- Use solver11 for new measurement caches; keep solver3-10 files for explicit historical display. Add regressions for the recovered grid, causal prefix pruning, shifted conditional windows, origin retry/commit policy, all 249 field restores and animation-string diagnostics. Native build and portable tests pass; live gameplay remains to be checked after restarting with the new package.

# v1.9.0

- Add CBF recording: only cbf fast mode enables CBF for Record and Replay; all other modes use the non-CBF route. Record v4 metadata identifies CBF sources and stores an unrounded double frame-fraction per input. Preserve ordinary v3 and legacy macro identities. Macro rows show [CBF] / [no CBF]; either source can still be measured in CBF mode. Non-CBF modes project CBF events to integer ticks and preserve order.
- Read actual accepted timestamps and original physical frame clocks through a read-only adapter for the verified installed Windows CBF v1.5.0 binary. Validate its file hash, loaded instruction signatures and command ABI; refuse unknown builds rather than record approximate callback times. Use native scheduler timing during CBF Record; retain background autosave, practice overwrite, V snapshots, duplicate/rename and max-five checkpoint behavior.
- Use one timestamped path for CBF Replay and Run. Generate timestamps from actual quantized QPC interval endpoints, retain events just before a frame edge, and validate that queued inputs were consumed in their physics frame. Restore prior native input flags correctly around CBF settings changes.
- Preserve fractions in continuous midpoint bounds, event offsets, linked releases and survival horizons. At a fractional horizon sample alive/path evidence before its original input executes; defer handling until outside physics and ignore later contacts from the remainder of that tick. CBF-source multi seeds run with CBF instead of mixing projected native physics into the seed.
- Preserve macro-list scroll position after Select. Retain source type/fractions through duplicate/rename, and bind v4 result rows to exact subframe timing. Use solver10 caches; historical profiles remain loadable.
- Portable tests cover v4 serialization, source identity, practice overwrite and same-tick event order, multi-tick clock mapping, QPC interpolation, near-frame-boundary dispatch, fractional bounds/horizons and cross-mode projection. Validate the native bridge offline against the installed binary; native build passes. Live CBF recording/replay remains to be verified in-game.

# v1.8.0

- Add a per-macro Rename button with a compact name/Save dialog. Atomically update the display name in the existing macro file; retain its path, physics hash, profile binding and optimize progress. Reject renaming during an active task and reject blank/multiline/overlong names.
- Inspect CBF Run/Replay divergence: Replay injects at recorded native phases while Run dispatches timestamped CBF substeps. Manually enabling CBF during Replay does not switch FW's dispatch route, so it is not an equivalent test. Add a run log describing that route difference. Upstream CBF also has special slope collision handling. This is an analysis, not a claim that the pictured slope has been reproduced or fixed; keep the existing CBF measurement semantics.
- Add endpoint path rejection to fast, CBF fast, accurate and optimize. At the existing survival decision frame, compare active player centers against the same-frame normal macro path; reject distances strictly greater than the configurable Maximum endpoint path distance (default 30 world units). Check both players in dual mode. Preserve different intermediate trajectories; missing reference frames abort unfinished work. Fast/CBF/accurate use their original +0 path, rebuilding the baseline after CBF multi switches physics mode.
- Optimize restores its origin and records the currently committed macro's normal reference route once at start/resume. Filtering, pair tests and candidate validation compare to that route. A verified committed candidate's observed tail replaces the reference for subsequent inputs, so earlier timing changes participate. Keep the rolling prefix checkpoints and atomic event/progress commits. Optimization metadata v2 includes the distance limit; legacy v1 events remain readable but begin a new pass under the new criterion.
- Investigate apparent lost profiles using the actual local save files: all seven profiles whose hashes match the four current macros pass the shared decoder, including the recent 68- and 118-result CBF profiles. No overwrite between the current macros was found. Remove silent filtering by current level/solver/validity from Profiles; mark another revision, show solver/distance and report load failures. Explicit historical display remains possible; automatic cache/resume remains strict. Pin the live scene's level fingerprint instead of recomputing mutable runtime level data on every access.
- Store endpoint distance in solver9 profiles/accurate experiments and separate nondefault-distance cache filenames. Preserve historical solver3-8 data and metadata on display edits. Extract the actual profile encoder/decoder for restart round-trip and local-file regression checks.
- Round raw CBF widths once to the nearest integer for marker colors, ding pitch and counters. Avoid two-decimal double rounding; <0.5 is pink with an extra lower pitch and rounded 1 is red. Keep numeric labels at two decimals. Retain completed Replay counters until retry/scene exit; reset them for a new recording, replay or selected dataset.
- Core regressions cover Euclidean/dual/threshold endpoint behavior, committed-prefix reference changes, profile restart persistence and cache isolation, historical profile decoding and CBF rounding boundaries. Native package build succeeds; live in-game verification remains manual.

# v1.7.0

- Fix optimize's end-of-level validation timeout: native end animation schedules levelComplete through a delayed Cocos action outside the physics tick. Accept that callback only after the current attempt enters native ending; reset the gate on restore/stop. Resolve it through the outer scheduler even if the native level clock stops. Collision/death still overrides completion; percentage is not used as evidence.
- Keep each verified midpoint and resume index in the same atomic macro commit. Replay the newly committed timings from the preceding boundary to the next legal left boundary, then capture a custom player checkpoint. Validate the candidate's remaining route from that boundary instead of replaying the whole prefix on every trial. Retain actual completion and all-input dispatch checks.
- Check snapshot provenance against the level revision, initial input state and every executed prefix event's timing, phase and route. Reject stale prefixes. Pin the original origin and rolling prefix within the existing five-checkpoint limit. Stop/failure/completion attempts to return to the origin outside physics/reset callbacks rather than leave the intercepted ending frozen.
- Use solver8 caches for new runs; keep solver3-7 profiles available as historical data. Add regressions for delayed completion, attempt reset/collision gates, committed macro serialization, changed-prefix trajectories, boundary event counts and prefix identity. Core tests and native package build pass; live gameplay reproduction is not automated.

# v1.6.1

- Investigate the reported v1.6.0 crash in CCSpriteBatchNode::swap/updateAtlasIndex/sortAllChildren. The access violation is in graphics bookkeeping, with no evidence of out-of-memory. Fix the concrete placement omission: native markCheckpoint calls activateObject after storeCheckpoint; measurement placement previously omitted this activation.
- Remove manual writes to whole-level GameObject activation/disable flags and EnhancedGameObject activation flags. These bypass native scene/atlas bookkeeping; they also require large raw-pointer tables per anchor. Leave level-object restoration to native checkpoints. Remove four animation-name/enable caches from player snapshots; preserve 205 typed player fields including pose/angular velocity, exact kinematics, force states, rings and input buffers.
- Limit active measurement/recording practice stacks and player-snapshot caches to five. Delete the oldest unpinned checkpoint through native removeCheckpoint(true), preserving temporary references and erasing its cache after native cleanup. Pin accurate/optimize's entry and current anchor within the same five slots. Never overwrite GD's separate StartPos checkpoint. Detect vetoes, unexpected additions/reorders and scene replacement instead of rebuilding stale arrays over live marker nodes.
- Add a configurable Record: place custom snapshot checkpoint keybind, default V. During unpaused recording it queues one point for the next settled tick, enables practice if needed, runs native mark/store/activate, captures the settled full player snapshot and applies the five-point limit. HUD/logs confirm frame and retained count. Ordinary game checkpoint requests during Record use the same boundary path; no snapshots accumulate from idle gameplay.
- Use solver7 caches for new runs; retain solver3-6 files for explicit historical display. Add regression coverage for native marker activation, twenty bounded placements with pinned anchors, exact custom pose/Holding, cleanup/refcounts, native vetoes and scene changes. Core/native builds pass; live reproduction of the reported crash remains unverified.

# v1.6.0

- Add a custom typed player checkpoint over GD's native level checkpoint. Capture 209 GD 2.2081 player value fields, including rotation dynamics, slope/contact/force/boost/mode states, precise velocities, logical position and button buffers. Preserve Cocos position, separate X/Y rotation, signed scale and skew. Restore via transform setters, invalidate collision boxes, then restore independent logical caches. Do not copy CCNode/vtable/refcount/owning scene-manager bytes or snap to recorded macro references.
- Snapshot touching-ring contents in order with retained references; copy collision dictionary entries and primitive values instead of aliasing mutable CCInteger objects or deep-copying non-copyable game nodes. Keep native world/trigger checkpoint restoration and prior dash input priming.
- Apply the player snapshot after the native player loader, after the layer loader and after the whole internal reset. Track ordinary practice-point player snapshots by weak checkpoint identity for recording respawns and task-start respawns; revoke them on scene replacement. External normal play retains its native load behavior.
- Capture measurement player/RNG state before native checkpoint creation and preserve the physics-step remainder instead of clearing it. Defer recording's markCheckpoint requests to the next settled pre-update boundary; no manual/render-frame input retiming. Add one-time logs of native pose/velocity corrections and rotation/angular velocity to repeated-baseline diagnostics.
- Research: Silicate's current official site says its source is no longer available; inspect the faithful player-checkpoint implementation retained in Nigelx1/GucciBot, commit fdf677088ef00a432c48df1525a30b4bc1632f36. Implement the typed FWC state table from the installed GD 2.2081 Geode bindings; no external bot or its physics engine is linked into this mod. See diagnostics for source links and limits.
- New measurements use solver6; historical solver3/4/5 profiles remain viewable without becoming current seeds. Native build and core regressions cover pose reset, asymmetric transforms, exact velocity/force state, independent internal positions and retained ring order. The user's #34 live level has not been rerun after this change.

# v1.5.2

- Remove synchronous whole-macro serialization and write-through disk replacement from normal recording input/tick callbacks. Autosave immutable plain-data snapshots on one background worker at most twice per wall-clock second; coalesce pending snapshots. Practice rewinds no longer produce per-event save bursts or timer catch-up bursts. Stop/completion/scene exit drain the final snapshot before another task can modify that file, with a synchronous retry if a background save failed.
- Expand controlled trial snapshots to include physics clocks, jump/landing times, contact/slope/rotation caches and base/per-player object activation flags. Restore these after native reset, without changing normal manual checkpoint handling. These fields previously depended on native reset defaults or the preceding attempt.
- Record the first accurate/optimize (0,0) baseline trajectory and compare later (0,0) trials tick by tick, including legacy macros without recorded references. Log FIRST REPEATED-BASELINE DIVERGENCE and baseline fatal-contact object details. Discard inconsistent pairs even if both paths happen to survive; keep completed pairs. Do not weaken the original alive/dead consistency check.
- Isolate new measurements as solver5, retaining solver3/4 profiles for explicit historical display. Add concurrency regressions with a deliberately stalled writer, practice overwrite/codec fidelity and exact physics/cache/activation restoration. Native compilation and core tests pass; the specific #22 in-game failure has not been reproduced after this change.

# v1.5.1

- Fix trial checkpoint restores inside a dash orb. Native PlayLayer overwrites each PlayerCheckpoint jump bit from physical UI keys before PlayerObject tests that bit to resume dash. Restoring Holding only after resetLevel missed this gate, causing a deterministic path mismatch near the dash release.
- Restore anchor input state before reset and immediately before the native player checkpoint load; supply the saved jump buffer or actively held dash at that gate. Restore full dash direction, angle, original start time, ring and fire frame. Preserve the reusable checkpoint's original jump bits with retained guards; do not inject clicks or modify normal user practice resets.
- Use solver4 result caches for new fast/CBF/accurate runs. Keep solver3 profiles explicitly loadable for historical display, preserving their version on display edits, but never use them as current seeds/resume data. Existing macros and verified optimize commits remain usable.
- Add regressions reproducing the native physical-key overwrite/dash gate, both players' checkpoint retention, repeated restores, consumed jump buffers and exact dash clock/vector restoration. Native build and core tests pass; live game reproduction still requires the user's level.

# v1.5.0

- Add optimize mode (CBF off, SWA on). Process every input, including >F and redundant releases; prune only successor selection using current fast data. For each c1 test its full legal x interval, use accurate's conditional c2 search / R / exact calc, then pick the interval middle. Even intervals prefer larger middle R, breaking ties toward larger x.
- Reuse the accurate checkpoint/repeatability pipeline. Recompute or load fast/SWA data by the currently committed macro hash after each step. Preserve all intervening events, midpoint/phase boundaries and virtual-successor rules.
- Validate each centered candidate from the macro origin through the complete recorded route before modifying the file. Completed recordings must trigger level completion within a 10-second tail budget. A failed candidate keeps the last verified macro and resume index; never silently choose a different center. Resample v3 reference state on the validated path.
- Atomically store modified inputs and optimization progress/history in the same native macro file. Resume only matching F, level and content; partial pairs/validation are not committed. Metadata is excluded from the physics hash so adding/updating progress alone does not invalidate genuine fast caches. Changed events/reference state receive new hashes and cannot use stale FW data.
- Add compact per-row Duplicate buttons. Create a unique file, preserve input/state data, append (copy) to the name, clear optimize progress and automatically select/show the new copy. Keep confirmation for deletion.
- Add portable regressions for narrow successor filtering versus every-input traversal, unmasked x domains, midpoint/tie rules, candidate isolation, committed history, JSON hot starts, stale settings/content rejection and duplicate physics identity. Native compilation passes; no live Geometry Dash optimization run is claimed.

# v1.4.0

- Fix lost input execution phase: recording observed actual native PlayerObject dispatch, while replay injected every event before GJBaseGameLayer::update. Native tick preparation/effects occur before processCommands/processQueuedButtons, so equal frame numbers do not make those stages equivalent.
- Record macro v3 phases (tick-start, command-start, queue, command-end) and replay non-CBF events at their matching native hooks. Keep stable within-phase order, defer future phases, reject missed phases and exclude midpoint ties that would reverse input order. CBF retains continuous timestamp injection.
- Persist initial jump/ring/direction buffer flags separately from logical holding. Restore exact initial flags at the recording origin; avoid recreating a consumed jump buffer when an already-matching held channel is resumed mid-level.
- Persist pre-input position and double-precision Y velocity/level time. Log FIRST RECORDED-PATH DIVERGENCE on the first mismatch on the original unperturbed path. Replay continues for observation; measurement stops outside native callbacks, preserving completed results. Edited levels, shifted trials and CBF fractional playback do not use this original-path comparison. No position/velocity snapping.
- Detect unsupported multiple native physics steps inside a non-CBF 240 Hz update rather than silently flattening their input timing. Preserve prior valid recording/events on unsupported phase order.
- Extract and test the real native macro codec: exact float/double JSON round trips, initial held versus consumed buffer, phase ordering, missed phase detection, render-batch invariance and unchanged canonical encoding for two actual legacy recordings (40 and 582 events). Keep old files and caches unmodified; rerecord to obtain missing phases and new cache identities. Native build passes; no live comparison of the long level is claimed.

# v1.3.0

- Fix c2 trials being restricted to its original independent fast mask. A conditional window shifted by c1 was clipped, undercounting R. Keep fast pruning of c1 rows and >F filtering, but search c2's complete original legal interval.
- For each fixed x, search y=0,+1,-1,+2,-2,...; expand from the first survivor later then earlier, stopping at death, legal bounds or F from that anchor. Reuse tested probes. Keep all intervening macro events fixed, checkpoint rewind for every attempt, and repeated (0,0) controls.
- Save each completed row's anchor, live endpoints and actual y observations in row-tests. Use accurate algorithm 4 / domains4 caches, retain historical files and fast caches, and validate observation/count consistency on reload. Old accurate pairs require remeasurement.
- Replay HUD counts start at zero and increment only when each visible measured input is dispatched, independently of audio settings. Flash the corresponding row on increment; restart or mid-level Replay never pre-counts earlier inputs.
- Add a shifted-window regression reproducing the submitted triangular R with the old clipping, exhaustive connected-interval search/bound tests, conditional JSON reload tests and incremental Replay counter tests. No live long-level run is claimed.

# v1.2.1

- Fix the stale StartPos checkpoint pointer behind the reported ordinary-respawn crash after deleting measurement checkpoints. Stop assigning practice anchors to PlayLayer::m_currentCheckpoint; select controlled resets via the practice stack/load hook while preserving GD's independent native snapshot.
- Snapshot and rewind ordinary/persistent item counts, timer items and persistent timer flags around each controlled reset. Add pre-grid, in-grid (0,0), and post-grid verification; discard an entire pair if its original path changes outcome rather than publishing inconsistent counts. Save stop reasons and verification provenance.
- Use accurate algorithm 3 and domains3 summary names so old unverified counts do not silently resume. Preserve old files for historical loading, preserve fast caches, and keep calc's exact inverse-width objective unchanged.
- Hide >F and numeric widths above F, including accurate's unbounded 2F+1 default, from markers, Windows rows, Replay sounds and statistics without deleting raw research data.
- Show statistics only during Replay. Move the count column left, reduce row spacing, omit groups above F and clip intersecting groups (F10: 9-10; F9: 9; F20: 17-20). Keep raw-width CBF rounding and rose-pink 0.
- Add regressions for StartPos/practice-point ownership after point deletion, persistent retry state isolation, verification JSON, radius clipping and the supplied triangular R's correct (3,3) optimum. No full in-game run is claimed.

# v1.2.0

- Fix saved accurate profiles failing with missing `index`: matjson's default Value is an empty object, so virtual c2/c3 had been serialized as `{}`. Write explicit JSON null and read legacy empty-object sentinels compatibly; preserve completed R arrays and summary values.
- Extract the actual pair codec into a portable module and test JSON dump/parse/reload, both virtual successors, real index zero and legacy records. Validate the user's completed six-pair file and its summary minima without modifying it.
- Lock accurate and its fast filter to SWA, with no accurate multi mode. Existing valid results remain displayable; subsequent runs use fast/SWA and only resume pairs whose masks still match.
- Keep deferred physics callbacks blocked across the filter-to-pair rewind. Select the analyzer's retained checkpoint explicitly during internal native checkpoint loads, before checkpoint-persistence bookkeeping, and log frame/position validation failures. Normal player resets keep their own checkpoint behavior.
- Add practice-only upper-left grouped statistics: 17+, 12–16, 9–11, 7–8, 5–6, 4, 3, 2, 1; add a rose-pink 0 row for CBF widths below 0.5. Round raw widths once, with rounded 1 always red. Refresh counts after measurement, loading and display edits; add a visibility setting and fit to the game window.

# v1.1.2

- Fix the symbolicated v1.1.1 `restore -> beginAccuratePairs -> schedulerTransition` crash after fast preprocessing. CCArray::createWithArray deep-copies CheckpointObjects whose copy returns null; replace it with a shallow retaining snapshot of original object identities and restore their original order without invoking copy.
- Diagnose the reported empty R file as an interrupted fast-filter phase, before any accurate pair was tested. Save the filter metadata, planned pairs and new phase before returning to the starting checkpoint. Complete pairs still save atomically before subsequent resets.
- Reuse same-macro/revision/F fast caches, preferring the most complete reachable data and multi over SWA on ties. Generate missing fast data only when necessary and persist it for future runs.
- Restrict both accurate axes to saved surviving fast windows, retaining disjoint windows and excluding their gaps. Keep every R array at 2F+1 entries; excluded x rows are zero and excluded y values contribute nothing. Interior zero rows remain observed zeros and cannot participate in a finite calc interval.
- Record fast domains/configuration and per-pair x/y masks. Bump accurate experiments and summaries to algorithm version 2 and give summaries separate domains2 filenames; preserve fast caches and old experiment files. Hot start additionally requires identical masks.
- Add a non-copyable checkpoint identity/lifetime regression and the submitted 9-input fast-window fixture, including a 4x3 pair reduced to 12 trials, an interior zero row, disjoint windows and virtual successors. Preserve pause-panel readiness fixes and existing solver tests.

# v1.1.1

- Fix the pause-panel regression that repeatedly reported "No active gameplay scene is ready", including levels launched from the editor. Native GD pauseGame sets m_isPaused and then invokes PlayLayer::onExit; Cocos running=false in the pause menu does not mean the gameplay scene has closed.
- Accept initialized active PlayLayers when either running or paused. Preserve the same session, macro, task and generation across pause/onExit/resume. Continue immediate cleanup for a real non-pause onExit, onQuit, expired ownership or scene replacement.
- Lock the weak owner before reading GD's current PlayLayer during reconciliation. Expand rejection logs to identify initialization, running, paused and required object state if another readiness failure occurs.
- Add regression tests for paused readiness, first attachment from the pause panel, task start followed by Resume, genuine exits and stale callbacks. Cross-check the local m_isPaused field and onExit virtual slot against native pauseGame disassembly; see diagnostics/PAUSE-2026-11-18.md.

# v1.1.0

- Add accurate mode with CBF disabled and no SWA assumption. Load or generate an exhaustive fast/multi filter, retain effective inputs whose real original window is <=F, and keep all other macro events unchanged during replay.
- Enumerate legal integer offsets of retained c1/c2 until retained c3's original frame (or recording end). Save each completed pair's full 2F+1 R array and the exact inverse-width optimization result. Combine overlapping pair contributions by minimum; unconstrained inputs default to 2F+1. Missing successors are virtual, with equivalent y offsets tested once per x.
- Preserve the original midpoint/recording bounds. Store invalid-x counts as zero and expose legal bounds in the experiment file. Verify a (0,0) baseline and target dispatch before trusting a pair; discard incomplete pairs on interruption.
- Automatically retain an entry checkpoint across the filtering stage, return to it for pair measurement, and advance between pair anchors using the unmodified macro. Temporarily select the requested checkpoint as the native stack's tail during accurate restores, preserving the checkpoint stack.
- Create an independent accurate experiment file per Run, with input identities, settings, hashes, planned/completed pairs, R, f1/f2, selected interval, terminal policy and derived summary. Atomically save each complete pair. Add optional completed-pair hot start, disabled by default, retaining per-pair source-run provenance in the new file.
- Add accurate profiles and presentation-only overrides without changing existing fast/CBF formats or algorithms. Add regression coverage for exhaustive calc(R), conditional survival counts, virtual successors, filtered adjacency, boundaries, same-frame playback, midpoint starts, minima and matching audio/visual feedback.

# v1.0.5

- Reconcile the session against GD's ready, running active PlayLayer at scheduler updates, native gameplay updates, startGame, transition completion, pause-panel opening and Record/Replay/Run entry. Stop acquiring ownership during init, which can belong to background/preview layers.
- Revoke scene access before cleanup, save completed work, restore global settings and clear all old tasks, deferred actions, schedules, preparation futures and input suppression on replacement. Handle an expired owner at a reused address, and ignore late exits from other scenes. Scene generations prevent an old tick/batch from completing in a new session.
- Replace non-null WeakRef pointer reassignments with freshly constructed WeakRefs, avoiding the shared-controller rebinding defect documented in the local Geode 5 SDK. Use a weak pause-layer reference with a session check when resuming from the panel.
- Record now uses the same normal-respawn preparation as Replay/Run for dead/completed players. Replace the ambiguous "Enter a live level and stop the current task first" error with separate scene, active-task and failed-respawn messages.
- Add portable lifecycle regression coverage for missing exit notifications, late exits, same-address replacement, orphaned tasks, idempotent readiness checks and 100 repeated cross-level cycles. Measurement algorithms and profile formats remain unchanged. In-game reproduction still needs verification after restart.

# v1.0.4

- Match the reference palette: 1f red, 2f orange, 3f yellow, 4f white, 5–6f green, 7–8f cyan, 9–11f blue, >11f purple. Make both click circles and release diamonds hollow.
- Bundle the user-supplied ding unchanged. During Replay, dispatch a separate native sound effect at each measured macro event, using eight increasing pitch groups; 5–6f retains the original pitch. Add a ding toggle and volume setting. Measurement retries and recording remain silent.
- Share visual/audio tier selection, use the original +0 window for disconnected windows, honor display overrides, and round CBF widths to the displayed precision. Unknown >F and incomplete results have no exact sound tier.
- Preserve the explicitly loaded result profile during Replay and reject feedback from a changed macro or level revision. Add coverage for palette boundaries, increasing pitches, display overrides, multi-window selection and replay starting mid-macro.

# v1.0.3

- Fix the symbolicated `attach -> detach -> stop -> refreshMarkers` access violation on editor return / scene replacement. Detach revokes scene access before saving data or restoring settings, without drawing into the old scene.
- Add PlayLayer onExit cleanup and onEnterTransitionDidFinish reattachment. Track the active scene, world layer, markers and status label with Geode WeakRefs; only process a completed game tick if the same scene still owns the analyzer.
- Allow reusing an unchanged macro on edited level geometry. Bind measurements and fast seed lookup to both macro SHA-256 and measured-level SHA-256, keeping results for separate revisions separate.
- Retain v1.0.2 solver3 profiles on the macro's original recorded revision. Keep original macro/result files unchanged; new saves include measured-level-sha256 and a revision-specific filename.
- Add regression coverage for original/edited/further-edited revisions and legacy profile fallback. See diagnostics/CRASH-2026-11-15.md for the resolved crash stack and verification limits.

# v1.0.2

- Add Delete on macro rows with Cancel/Delete confirmation. Delete only the chosen file in the managed macro directory, clear its saved selection, and keep measurement files.
- Add Debug Start, defaulting to 0.25x. Configure 0.05x to 1x in mod settings; F8 toggles slow visible debug and accelerated measurement. Slowdown changes the wall-clock tick budget, not physics dt.
- Replace persistent completion-flag checks with attempt-local death/completion evidence. Observe fatal collisions before other mods can suppress death state, excluding the native anti-cheat object and respecting native ignore-damage mechanics. Clear completion/death state between retries and let death outrank completion in the same tick.
- Follow GD's actual level clock and reject unexpected timeline jumps; verify the target event was dispatched before accepting a timed survivor. Do not toggle the game's unrelated silent state for rendering optimization.
- Share the production offset scheduler with regression tests. Add narrow 4f click/release gate tests and tests for stale completion state, collision evidence and linked-release timing.
- Store new measurements as solver 3 in separate `-solver3.fww.json` files. Keep older files without resuming their potentially incorrect >F classifications. Log each attempt's offset, variant, clocks and outcome; show attempt details in the slow debug HUD.

# v1.0.1

- Record actual PlayerObject receivers and coordinates; store native controller routing separately. Suppress pause/resume/reset events without deduplicating real repeated inputs.
- Read the reported v1 three-event recording as the intended P1 click/release pair. Preserve original files and native replay routing; use a new canonical hash and solver version for corrected results.
- Restore checkpoint jump buffering, ring-jump flags, previous-input flags and left/right holding alongside the input map. Remove owned retry resume delays that can desynchronize the measurement cursor.
- Preserve selected macros per level, restore saved results on selection, distinguish missing selections from running tasks, and respawn a dead player before Run.
- Disable CBF during Replay; select fast/CBF fast behavior at Run start and during advancing. Preserve the deliberate fast integer seed stage for multi-window CBF.
- Keep per-input atomic saving and immediate marker updates. Display completed >F classifications in the list and level instead of hiding them; retain earlier completed entries after a later failure.
- Reduce the panel to 400×250 with smaller buttons, text and rows, plus automatic scaling for smaller windows.
- Add a regression test using the reported event sequence and native routing, with coverage for genuine repeated releases/clicks.
