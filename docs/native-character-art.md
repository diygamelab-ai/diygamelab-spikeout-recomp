# In-game character name and portrait

This is the accepted character-art workflow: Mikhail artwork was approved in local version 0.2.67, and the reusable name generator and seat cache were added in 0.2.68. The game draws the local name and portrait, and the three teammate names, into its **TileGen layer before compositing with the 3D scene**. Do not recreate these with a screen overlay or cover the original art with a HUD. `src/games/native_character_art.cpp` is the shared renderer; `src/games/spikeofe_hooks.cpp` chooses a provider by fighter seat. The original four fighters remain unchanged.

## Make a new gameplay name

Use the approved Mikhail name as the visual reference: `src/games/mikhail_arcade_name.hpp` is **60 × 8 native pixels**. H, I and K were traced from the arcade's existing character names; the other Mikhail letters use the same two-pixel strokes. The shared renderer adds the thick black edge, lower-right shadow and an eight-step left-to-right colour gradient. The name ends at a fixed column beside the HP bar. The former 5 × 7 `pixel_name` font is only a fallback and must not be used for final character art.

Generate a new mask and enlarged SVG preview with the local tool:

```sh
python3 tools/arcade-name-art.py PHOENIX \
  --header src/games/phoenix_arcade_name.hpp \
  --symbol kPhoenixArcadeName \
  --preview out/phoenix-arcade-name.svg
```

The tool has A–Z glyphs and keeps the approved Mikhail art unchanged; check that with `python3 tools/arcade-name-art.py MIKHAIL --check-header src/games/mikhail_arcade_name.hpp`. A finished name must fit the **60-pixel local cell**. The tool compresses a wider name by selecting fixed source columns across every row, so vertical strokes remain straight, but a compressed or newly authored glyph still needs one native-size visual review against the original game. The SVG is an art preview, not proof of the final in-game placement.

In the new fighter's provider, set `art.arcade_name_mask = std::span{kPhoenixArcadeName}` and `art.layout = arcade_gameplay_character_layout()`. Choose `art.name_ink` and `art.name_ink_end` for the costume or seat: the renderer applies the same gradient and outline to the local name and every teammate row. `make_native_character_name` clears the old tile pixels and right-aligns the mask in the native name cell. Do not independently draw or scale letters at the final screen size.

## Make the gameplay portrait

Provide a cached ARGB image, source width and height, crop and vertical offset in `NativeCharacterArtSpec`. Mikhail's example renders the game model once at 192 × 192, then draws it in the arcade's **27 × 37 black portrait cell**. The crop frames the **whole head, including its top**, with a small amount of costume visible. For another fighter, set `portrait_background = 0xFF000000u` and adjust `portrait_crop` and `portrait_offset_y` against a real game frame. Keep the gameplay portrait separate from the larger selection and Continue art; Mikhail's gameplay portrait uses its ordinary appearance even when Christmas decorations are enabled.

## Connect a new fighter

Add a provider beside `mikhail_native_art` and include it in `kNativeArtProviders`. It recognizes the fighter from the game's seat identity and supplies the approved name mask, costume colours and portrait. The `with_portrait` argument is false for remote teammates, avoiding an unnecessary portrait render. The dispatcher in `native_character_art` already draws the local name and portrait and all recognized remote names; its teammate tile positions are cached for **all seats**, regardless of which custom fighter is active. Network Play and Arcade Link use the same arcade team rows. Those three rows contain names and HP bars, not portraits. Do not draw over their HP bars.

## Reuse the native selection idle

**Approved reference: Mikhail in local 0.2.72.** The preview shows the full character from a side angle, with his face and sword blade visible. The lower foot stays at the same screen height throughout the original armed idle. See local commits `bdf3bdc` (native idle) and `5831bd5` (camera and foot placement).

1. **Get a clean gameplay idle.** In `src/games/spikeofe_hooks.cpp`, `prepare_selection_idle` boots a separate silent cabinet using the player's ROM, picks Mikhail with normal inputs and waits until the entrance animation is over. Verify the actual actor profile, idle action and held weapon before collecting frames. Keep samples only when their animation indices form a complete cycle. Mikhail's armed idle is action `0x015E`, with pose indices 1 through 64 before the next 1. For a new fighter, measure its own action, loop length, intro timing and equipment state. This worker leaves the visible cabinet's selection countdown, inputs and multiplayer state independent.
2. **Keep the complete body and weapon submissions.** In `src/runtime/real3d_scene.cpp`, `build_fighter_idle` identifies Mikhail's body viewport from the waist `0x32035C` and hair `0x31F139`. The attached sword is submitted separately as `0x5C0159` and `0x5C00EA` near the character. Reframe the original model references before decoding their polygons, so the new view gets the correct facing surfaces, materials, texture offsets and per-frame deformation. For another character, identify its own body and equipment references from gameplay. A local `gamerun --dump-3d FILE@FRAME` and `frame3d ROMS FILE --models MODELS.txt --poses POSES.txt` can help locate them.
3. **Include geometry built at runtime.** The first prototype used a single set of ROM part transforms and omitted the four polygon RAM pieces of Mikhail's tunic. Adding those pieces back still left a chest hole when the new camera looked at the reverse side of the cloth. The approved version keeps the original dynamic garment and enables both faces of those polygons in the preview decoder (`preview_cloth`). Check the chest and skirt from the chosen angle. Use the same remedy when a new fighter's dynamic cloth shows the same culling behaviour. The sampled pose, procedural torso and synthetic sway from the early prototypes are obsolete.
4. **Frame the face and blade, then fix the baseline.** Mikhail uses a yaw of `2.42` radians and an added pitch of `0.28` radians in the sampled camera space. Treat these as a reference for Mikhail; choose the angle for each new character by watching the full loop. In the approved version, the decoder finds the lowest projected vertex among the rendered shoe parts (`0x31ECD2`, `0x31EB53`, `0x321172`, `0x3210AB`). It shifts the whole preview projection to put that sole on a fixed screen row. This preserves the native limb motion and the sword's grip. The 496 × 384 GPU capture had its lowest shoe pixel on row 292 in all 64 frames, with the other foot retaining its original movement.
5. **Integrate and review the cycle.** `mikhail_selection_scene` swaps the original right-hand fighter viewport while retaining the game's gold 3D cursor and TileGen prompts. Confirm the full cycle in the game, including the loop seam, complete garment, visible face and weapon, and planted support foot. Check the GPU and software drawing paths and flip back to the original page. Run the preview from a fresh cabinet or give the worker time to prepare after loading a selection save. Keep frame dumps and save states local and out of commits and packages. The preview obtains its art from the player's ROM and the running guest at runtime.


### Play the confirmation sequence

Keep the selection task's four-slot index valid through confirmation. The roster store receives the new fighter ID separately. Follow the task's confirm flag and native counters at offsets `0x5A` (portrait flash), `0x58` (gold frame flight), and `0x6C` (fighter approach). The portrait switches to a negative on the original four-tick rhythm. Translate the native gold frame by its starting cell offset during flight, preserving all of its rotation and movement. Continue rendering the custom page through the native selection exit, including modes `0x0504` and `0x0505`.

The silent cabinet records the fighter's actual armed walking frames after its idle loop. Play those poses during the approach, widening the 3D viewport to the full screen and translating the character through the camera plane as the task's approach counter advances. The original selection task still owns the transition into gameplay.

## Add a fighter's selection announcement

**Working reference: Mikhail in local 0.2.76 (commit `55d49bd`).** The game plays a finished, user-supplied recording on selection confirmation. It does not run a speech synthesizer. Keep the editable source and audition files in local `out/`. Put the approved game asset in `assets/announcer/`. The current decoder expects a **44.1 kHz mono MP3**. Mikhail uses `assets/announcer/mikhail.mp3` byte for byte. CMake embeds it in the executable, so the test ZIP needs no separate audio install or link to the source folder.

The original game queues the name at `kQueueSelectionName` (`0x76044`) in `src/games/spikeofe_hooks.cpp`. This is the confirmation call that consumes the original four-name table, before the new fighter's ID reaches the roster store. The Mikhail hook checks the active extra-page choice and eligibility, then replaces **only that sound command**. Native White still uses `0xA01702`. Preserve the original cursor sound, confirmation effects, animation timing and four-slot selection index.

Mikhail's roster ID is **4**. His host audio command is **`0xFDFDF9`**, a separate value from the fighter ID. The native queue transports three bytes. `SoundBoard::midi_in` consumes the two `0xFD` padding bytes and starts the embedded MP3 on `0xF9`. These bytes are handled by the host before they can reach the arcade sound or music ROM. The shared sound board mixes the decoded sample as a sound effect, so it follows the sound-effect volume and is included in game audio capture. See `src/runtime/soundboard.hpp` for the command constants and `src/runtime/soundboard.cpp` for decoding and mixing.

For the next fighter, add the finished recording and use the new fighter's actual roster ID to resolve its announcement from a shared ID-to-audio mapping. Extend the asset embedding and host audio dispatch together, giving each recording a distinguishable host command. Reuse the same native confirmation hook and mixer. The current implementation contains one Mikhail entry in code, so adding a file alone does not register the next fighter. A shared mapping should make new entries a fighter ID and an audio asset, without per-fighter ROM research or edits to the original name table.

Verify from the real confirmation screen. Record game output with `gamerun --wav` and compare the selected fighter's voice with the supplied file. Compare the native sound queue with White's confirmation to check that only the name command changed. In 0.2.76, the test compared the original `0xA01702` with Mikhail's `0xFDFDF9`, confirmed the recording in the rendered audio, and checked that White did not play it. Rebuild and validate the local test package with the approved asset included.

## Selection timer and background

The opening selection clock in local 0.2.73 starts at 1,150 game ticks (20 seconds at the arcade refresh rate). The game still decrements the counter and commits the choice at expiry. Every character page reads the same counter. The native two-digit display converts the remaining ticks to real seconds. Linked rooms using the original compatibility rules retain the original timer.

The extra page replaces the portrait cells below the title gradient and the entire original name area. Blank pixels in these two patches copy the adjacent native TileGen scanline, so the title and footer gradients continue across the replaced cells. Keep future page artwork inside those bounds.

## Check before handing over a local build

Compare a frame with the new fighter against the arcade's original name and portrait: straight two-pixel strokes, matching gradient and black edge, no leftover original letters, full head on black. Check all costume colours, the three teammate rows and HP bars, and a normal fighter frame. Check selection and Continue if the new fighter adds those pages. Temporary forced-art test switches must be removed before packaging. Follow `AGENTS.md` for version, build and ZIP verification. All source, branches, screenshots and packages stay local until the user explicitly authorizes a specific public operation.
