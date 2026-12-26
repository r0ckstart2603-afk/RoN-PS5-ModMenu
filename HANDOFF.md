# Ready or Not (PS5 FW 14.42) Tactical Mod Menu — Handoff

## Project & Target
- **Repo:** `https://github.com/r0ckstart2603-afk/RoN-PS5-ModMenu`
- **Game:** Ready or Not (`PPSA18605`, **v01.001.008**) — offline single-player PS5 homebrew plugin
- **PS5 Firmware / Loader:** PS5 FW **14.42** running **nexHEN** (load `.elf` via **nexHEN → Plugins**, NOT Payload Manager)
- **Current Build:** **`v2.1`** (`release/RoN_ModMenu_v2.1.elf`, SHA-256 `bf0f977c3b44677ecd9cf8dc9a54baa08b9cb5defd0dbd3bea5cb5556a8d1f64`)
- **Log Path on PS5:** `/data/ron_modmenu/ron_modmenu.log`
- **Companion Web UI:** `http://<PS5-IP>:6165`

## Controls
- **`L3 + D-PAD DOWN`** (or `L1 + D-PAD DOWN`): Open / Close Tactical HUD
- **`L1` / `R1`**: Switch category tabs (`PLAYER`, `WEAPONS`, `ESP`, `AIMBOT`, `ARMORY`, `WORLD`)
- **`D-PAD`**: Navigate options & adjust sliders
- **`X`**: Toggle / Run action / Equip Armory weapon
- **`O`**: Close menu

## Hard Rules (NEVER BREAK THESE!)
1. **Zero `.text` patches in Ready or Not** — FW 14.42 uses XOM; hooking is strictly via heap shadow vtable on `AHUD::PostRender` (`+0x07A0`).
2. **Stock FW 14.42 `crt1.o` only** — never patch `ps5-payload-sdk`'s `crt1.o` (stock SHA-256 `ac2734a43fccb160c43a703666fd831402572a5807ace8f2f2c487fa605a80f5`).
3. **Zero PLT / libc / `libScePad` / I/O calls on UE5 `GameThread`** (`my_post_render`, `mods_*`, `menu_*`, `ue_*` must have **0 `@plt>` calls**). Poll DualSense (`scePadReadState`) and write logs (`ron_log`/`ron_notify`) ONLY on the background `main()` thread.
4. **Keep `PPSA18605` on `v01.001.008`** — all offsets in `offsets.h` were extracted from decrypted `v01.001.008` `eboot.bin`. If the game is ever updated (e.g., `01.002.002`), re-extract offsets from the new decrypted `eboot.bin` before injecting.
5. **Loading note (`error 46`):** Because the ELF is PIE (`ET_DYN`), nexHEN's plugin loader may briefly flash a `Debug: self_load_shared_object: error 46 (..._spoof.elf)` toast before injecting it as a plain ELF inside the game. That toast is harmless; verify injection via `/data/ron_modmenu/ron_modmenu.log`.

## Verified Offsets & Architecture (`v01.001.008`)
- **Globals:** `GEngine = 0x070AF178`, `GWorld = 0x070B2638`, `GWhiteTexture = 0x06F8D918`
- **Hook:** 8-slot rotating shadow vtable pool on `AHUD::PostRender` (`vt + 0x07A0`, `0x255D380`), cleanly restoring old HUD vtables on map transitions (`ue5.c`).
- **Native Input Lock:** Calls `AReadyOrNotPlayerController::DisableInput` (`vt + 0x350`, `0x4057FC0` — clears `bInputEnabled` + `PlayerInput->FlushPressedKeys()`) while menu is open and `EnableInput` (`vt + 0x340`, `0x28C5570`) on close (`main.c` + `ue5.c`).
- **Character Classes:**
  - `AReadyOrNotCharacter::StaticClass()` = `0x03D56C60` (size `0x1B30`, parent of Player + AI)
  - `APlayerCharacter::StaticClass()` = `0x03D294D0` (size `0x3090`, local player — guards `0x24AC..0x2A30` writes)
  - `ACyberneticCharacter::StaticClass()` = `0x03C60040` (size `0x2890`, AI NPCs)
  - `ABaseMagazineWeapon::StaticClass()` = `0x03BEB1D0`
  - `AController::Pawn` = `0x02E0` (fallback `AcknowledgedPawn` = `0x0348`)
- **Retail Shipping Note:** `AReadyOrNotPlayerController::AddCheats` (`vt + 0xE88`) is stubbed (`0x2470 ret`) in Shipping. All core mods (God Mode, Inf Health/Limbs, Speed/Sprint, Inf Ammo, No Recoil, No Spread, Rapid Fire, Damage Mult, Shoot-to-Incapacitate, ESP, Aimbot, Armory, Slow-Mo, FOV, Freeze AI, Force Surrender All, Incapacitate All, Weaken All, GFX CVars) operate directly without needing `UCheatManager`.
- **Rendering:** Pure `ue_draw_rect` (`FCanvasTileItem`) + single-pass `AHUD::DrawText` for menu, ESP boxes, and Aimbot FOV reticle (zero `K2_DrawBox` calls).

## Current Status & Next Step
- `v2.1` is built, verified (0 warnings, 0 GameThread PLT calls), and pushed to `release/RoN_ModMenu_v2.1.elf`.
- User was redownloading clean `v01.001.008` Ready or Not and is ready to deploy `RoN_ModMenu_v2.1.elf` to `/data/nexHEN/plugins/` via FTP and test in-game.
- If anything freezes or misbehaves on PS5, pull `/data/ron_modmenu/ron_modmenu.log` over FTP and check the last `[MENU]` / `[HB]` lines (`frames`, `open_f`, `mstage`, `hstage`, `ron_pawn`).
- Note for compiling locally: `Makefile` requires Linux / WSL2 with `ps5-payload-sdk` (`prospero-clang`).
