# In-game character name and portrait

The local fighter's name and portrait are replaced in the game's TileGen image, before it is composited with the 3D scene. This is developer art for playable fighters; it is not a player setting or a separate HUD overlay. The original fighter remains unchanged unless a character provider recognizes the current seat.

## Add another playable fighter

1. Supply a name mask as equal-width `std::string_view` rows. Each hexadecimal digit is coverage from `0` (transparent) to `f` (solid). `src/games/mikhail_name_mask.hpp` is the existing example. This preserves the soft lettering edge without a rectangular backing.
2. Supply a cached ARGB portrait and its width, height and crop. The existing Mikhail provider uses a 192 × 192 rendering of the boss model. `NativeCharacterArtSpec` also accepts a different portrait source and background colour.
3. Add a provider beside `mikhail_native_art` in `src/games/spikeofe_hooks.cpp`. It checks the game's existing fighter identity for the current seat and returns a `NativeCharacterArtSpec` when that fighter is active. Add the provider to `kNativeArtProviders`. This is the only connection to the character's game logic.
4. Callers already pass the selected provider's data to `make_native_character_art`. That builder removes the arcade's old name and portrait, scales the new portrait, samples the name mask and produces transparent TileGen patches. It also follows the native widescreen HUD position. No renderer or screen compositor changes are needed for another fighter.

The default `NativeCharacterArtLayout` covers the arcade's local fighter cells. Override its coordinates when the game's target cells differ. The name mask and portrait spans must remain valid until `make_native_character_art` returns; a static mask and a portrait cached in the game context satisfy this.

Check an active game frame with the new fighter and a normal arcade fighter. The new name should have no leftover original letters, and the normal fighter should retain the original name and portrait. Check the widescreen HUD position if that mode is used.
