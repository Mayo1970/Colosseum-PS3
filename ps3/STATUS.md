# PS3 port: status on 2026-12-26

Native PS3 port of Pokemon Colosseum (`GC6E01`) in `ps3/`. PSL1GHT only. Matt tests on real hardware; the log comes by UDP.

## What works on the console

- Boot, main loop, RSX video at 1080p, pad, disc image, sound mixer.
- Both logo movies play (`tpc.thp`, `gs_logo.thp`), with mixed sound in the log (peak is not 0).
- Title scene and top menu at about 60 frames/s (test 9).
- Battle Now: a full single battle at about 30 frames/s (test 15).
- Double battles (Matt, 2026-12-24; no log).

## Test 8 (package md5 5d1a0c0b94ad3d56835d425af703e3a4, TOC 0034c150)

Result: freeze after the movies. Log: `ps3/build/test8.log`. The RSX is idle (get == put, all labels done, 0 dropped draws), so it is not an RSX hang.
The data placement fix in `colosseum.ld` works: the "of memory" texts are gone. The stack dump works too.

### Bug 1: interrupts stay off. FIXED, confirmed in test 9

- Three functions declare `extern s64 OSDisableInterrupts(void)` and keep `>> 32`: `fsysSlotStatusFinishRead`, `fsysARQDoneCompressed`, `fsysARQDoneUncompressed`. On PPC64 the result is all in one register, so the shift gave 0 and `OSRestoreInterrupts(0)` left the interrupts off for good.
- Next, `fsysMainToARAMSync` waited for an ARQ callback that never came. This was the freeze.
- Fix: three lines in `fixes.txt` drop the `>> 32`. `src` keeps it for matching. The new machine code keeps the full result.

### Bug 2: about 4 seconds for each title frame. Cause: bug 1

- `GSgfxRenderEnd` waits for the draw-done flag. Only the PE finish interrupt sets it (`GSgfxSetInitialized`). The loop gives up when `ticks / clock > 3`, which is 4 s. The log shows waits of 3.992 to 3.995 s for each frame.
- `order_dag` is not the cause. The 12 return addresses are old leaf calls from different depths, each with few stages. Do not change it.

## Test 9 (package md5 662952d0bd8c73190441575fd80fc2bd, TOC 0034c168)

Result: bugs 1 and 2 are gone. The top menu shows without text and sprites, then the game freezes. Log: `ps3/build/test9.log`.

### Bug 3: freeze when the game looks for a save. FIXED, confirmed in test 10

- This SDK's `CARDOpen` takes a file number. `sdk/card.c` took a name, so `memcardFindSaveFile` made it read address 0 and the main thread died. It needs a save of the game in the card folder.
- All SDK functions in `ps3/` were compared with the decomp for number/pointer swaps: no other case.

### Bug 4: no text, sprites or fades. FIXED, confirmed in test 11

- All 2D drawing is recorded and played later. `gfxSetPerspective` and `gfxSetOrtho` record one of their four floats; the GameCube finds the others in f2-f4, PPC64 varargs do not. Aspect, near and far became 0, so the matrix had no valid X or Z.
- Fix: two lines in `fixes.txt`. No other `gfxRecordCommand` call has too few arguments.
- The green panel in the menu is part of the 3D title model, not a 2D window.

## Test 10 (package md5 e0b8f1b4332bed4113b5841fa61e5315, TOC 0034c168)

Result: the save check passes and the menu draws. The game freezes when the Colosseum battle menu opens (module 2). Log: `ps3/build/test10.log`.

The TOC is the same as in test 9: check the entry in the "segment callback" line, 0004e640 here and 0004e650 in test 9.

### Bug 5: freeze when the Colosseum battle menu opens. FIXED, confirmed in test 11

- `menuTaisenPartyCheckSeq` (menu 218) calls `menuFaceRequestPokemonFace` with two of three arguments. On the GameCube r5 still holds the list `lbl_803B6D68`. Here it was garbage, and `menuTaisenNextPartyEntry` read through it on the main thread.
- The plugin fills missing arguments from the caller's parameters at entry and the last result. It cannot see a local in r5, a parameter that the function changes first, or CodeWarrior's order of evaluation.
- All filled arguments ("M" lines in the `.abi` files) were checked for these cases. Two more were wrong, and are fixed in `fixes.txt`:
  - `menuCBEntryPadInput`: `GSinputButtonsChanged()` got the button bits, not the pad number, so the pad would do nothing in the Pokemon entry menu.
  - `filterStart`: `GSfilterCreate()` got the effect, not its colour.

## Test 11 (package md5 287387e378de1eef6db667a004c4c8dd, TOC 0034c168)

Result: the Colosseum battle menu opens, and text and sprites show. Text is often broken, and the game freezes at the Pokemon screen. Log: `ps3/build/test11.log`.

### Bug 6: broken text. FIXED in test 12, confirmed in test 18

- The game writes its glyphs into a 128 KB font texture. `tex_hash` in `gx/backend.c` read only samples of textures above 4 KB, so new glyphs between the samples did not change the hash and the old texture was drawn. It now reads all of the data.
- Cost: watch the "textures" value in the "GP per mille" line, most of all in movies.

### Bug 7: freeze at the Pokemon screen. FIXED, confirmed in test 13

- The main thread stops in the first draw of the battle screen (window 0xBA). `menuTaisenBattleDrawPlayerName` declares `toolentryTaisenGetHeroPtr` as `u16`, but it returns a pointer. CodeWarrior passes the whole register on. GCC cut the pointer to 16 bits, and the read of the name then faults.
- `menuStatusDrawMoveDetail` (move details on the status screen) had the same fault with `darkPokemonGetTableEntry`. Both fixes are in `fixes.txt`.
- Doubtful, not proven: `_menuCBBattleStartSetIndex` uses row `count - 1`, so a player with 0 Pokemon reads row -1.

## Test 12 (package md5 0ea07278f53b57086316314f8c9b1e9c, TOC 0034c430, entry 0004e830)

Result: it froze at the same place (bug 7). Matt gave no report on the text (bug 6). Log: `ps3/build/test12.log`.

- The console refused the lv2dbg crash handler (init 0x8001042c), so test 13 does not have it.
- The heartbeat ended when it read the main thread's stack. Probably lv2 unmaps that stack after a fault.

## Test 13 (package md5 177220ac2755168f2883931aca70e2d8, TOC 0034c190, entry 0004e598)

Result: the Pokemon screen works. The game then freezes about 10 s after the battle starts (bug 8). No report on the text (bug 6). Log: `ps3/build/test13.log`.

- The game now runs on a static 1 MB stack (`game/entry.c`), so the heartbeat goes on after a fault and logs the full stack.

### Bug 8: freeze at the start of a battle. Cause found in the code, FIXED, confirmed in test 15

- The stack ends in `GSgfxDrawScene`, `gfxPlayCommands`, `gfxLoadTexture`, before its first call: a recorded texture pointer is bad.
- `fadeDaemon` calls its hook as (pending, 4 floats, texture). The hooks (`fadeEffectFunc...`) take (pending, texture, floats). The GameCube counts integers and floats apart, so both are the same there. ELFv1 counts by position, so the texture went to r8 and the hooks read r4.
- `fadeEffectHookFunction_carde` hands its arguments on without declaring them, and the floats were lost. Its init now installs `fadeEffectFuncUDLR2` itself.

## Test 14 (package md5 2983bb4de7e6c351a6525d12fa9edbd4, TOC 0034c178, entry 0004e598)

Not run. Test 15 replaces it. It has the fixes for bug 8 and for the move name in `wsCmd5A` and `wsCmdCC` (the message id was cut to 8 or 16 bits; wrong text, no crash).

## Test 15 (package md5 286b9c1e6c34abdfb3c53c8ad72819cc, TOC 0034c178, entry 0004e598)

Result: battles work. The game ran for 497 s and froze in the second battle, when a Pokemon was changed during a turn (bug 13). Log: `ps3/build/test15.log`. No report on the text (bug 6).

TOC and entry are the same as in test 14 (never run). It has everything of test 14, and the fixes from the argument audit below.

### Bug 13: freeze when a player changes the Pokemon during a turn. Cause found, FIXED for test 16

- The main thread stops inside the fight thread. Its stack: `fightActionFlowIrekaeSub`, `wsRunScript`, then the frame of a script command.
- The battle scripts are bytes with pointers at odd addresses. `tools/cc.py` moved these pointers in `u8` arrays, but the decomp declares 8 scripts as `void*` words. There, 81 pointers kept their GameCube address.
- The change of a Pokemon runs `lbl_8037889D`. Its Pursuit check (`wsCmdBA`) jumps to `lbl_803788C0`, and the first command there writes to 0x8047B648. That address does not exist here, so the write faults.
- A change after a Pokemon faints uses another script, so it worked.
- `cc.py` now moves the pointers in the `void*` scripts too. Check: the script range of the linked ELF was compared with `main.dol`. 1538 addresses are moved. 3 look like addresses but are not: a 0x80 byte before command 0x45.

## Test 16 (package md5 7b972387186870e2cff481a9dffd1bce, TOC 0034c178, entry 0004e598)

No console log. Test 17 replaces it. It is test 15 with the fix for bug 13. TOC and entry are the same as in test 15.

Run in RPCS3 (2026-12-24): single battle, PKMN, SHIFT to another Pokemon in the first turn. The turn ends and the menu comes back. Test 15 was not run through this step in RPCS3.

## Test 17 (package md5 58cc2cee281dfb78afc3b8a6091cb14d, TOC 0034c180, entry 0004e598)

Not run yet, not in RPCS3 either. It is test 16 with the fix for bug 14.

### Bug 14: a negative float as an unsigned number. FIXED in test 17, never seen on the console

- CodeWarrior converts a float below 0 to an unsigned 0. GCC gives about 4 billion. Retail does this at 133 places in 65 functions.
- `_electronRender` (electric arcs of a move) uses it as a loop count. A negative length would freeze the main thread. About 80% of the move files on the disc were searched and none has this effect, so it is rare or not used.
- `CalcBus` (sound mixer) uses it as a table index. A negative volume would read far outside the table.
- Both now use 0, as retail does (`fixes.txt`). In the other functions the value is not negative, or the function checks its range.

## Test 18 (package md5 79600938ca11496b955d7c9ee1dfec3e, TOC 0034c410, entry 0004f900)

It is test 17 with the font fix, new timers and the fix for bug 15. In `ps3/build/colosseum-test18.pkg`; test 17 is kept as `ps3/build/colosseum-test17.pkg`.

Result on the console (2026-12-24): Matt says that the performance is good. The game ran for 275 s and ended with a clean exit from the XMB, no freeze. Log: `ps3/build/test18.log`.

- Battle, 215 s: 9 frames lost, lowest second 27 frames. Test 15: 309 lost in 425 s, lowest 13. The battles were not the same.
- 337 full uploads with 21 MB in total, and 454 updates with 1621 tile rows (about 25 MB). Test 15: 1619 full uploads with 847 MB.
- "ring full" 0. Texture work of the GP: 34 per mille on average, 68 in test 15.
- Main thread in battle, average and highest second, per mille: model draw 156 / 209, model move 41 / 58, particle draw 26 / 138, particle move 12 / 41. Distortion and environment map did not run.
- The log does not show if a Pokemon was changed during a turn (bug 13). The text was correct (bug 6).

### Bug 15: the graphics ring moved by two threads. Cause found, FIXED in test 18

- This was the hang of test 17 in RPCS3 after "Would you like to create a new save file?". It is a real bug of the port, in all tests before 18, so the console can have it too.
- MusyX calls `PPCSync` in `salStartDsp`, about 200 times a second, on the interrupt thread. The port's `PPCSync` publishes the GX pipe and wraps it at the end of the ring (`gx/fifo.c`). The pipe has no lock.
- When both threads wrap at once, the write position moves one lap (1 MB) too far. The GP then reads old data. The log fits: "ring full" is above 0 only in that run, and opcode 0xff is a draw with a false size, which the GP waits for.
- Proof: a host stress test of `fifo.c`. One thread: 4 of 4 runs in step. With a second thread that flushes: 4 of 7 runs out of step, by exactly 1 MB.
- Fix: `salStartDsp` keeps the `sync` instruction and does not touch the pipe (`fixes.txt`). `GXFlush` is now the only caller of `PPCSync`.
- `-DGX_PIPE_CHECK` logs "GX pipe moved by thread" when a thread other than main moves the pipe.

### Bug 16: a shifted square in place of the distortion effect. FIXED, built in test 19, not tested on the console

- Matt saw it with Confusion on the console. 39 move files on the disc use the effect, for 23 moves (Psychic, Hypnosis, Thunder Wave, Curse...).
- `_distortionRender` moves each pixel of a screen copy by a warp map (indirect texturing). The port ignored the map. The game adds a fixed shift of up to 32 pixels that the map cancels at the edges, so the whole square was shifted.
- Now the fragment program reads the map (`tex_warp` in `gx/tevgen.c`). The matrix goes in two interpolants, as it changes each frame (`ind_rows` in `gx/backend.c`).
- Supported: one indirect stage with 8-bit texels, a full matrix and no wrap, which is all that the game uses. The log names any other kind.
- Host test of the generated program: 216 cases, the shift is the GameCube's in all.

### Slow frames in battles. Cause found in the test 15 log, FIXED, confirmed in test 18

- The game writes each new letter into a 512x512 font texture. The port then decoded and uploaded all of it: 1 MB, about 16 ms, for one letter. A frame at 30 frames/s has 33 ms.
- 629 such uploads in 335 s of battle. 303 frames were lost, all but 12 in seconds with an upload. No second was below 28 frames/s without one.
- Now an SPU hashes each tile row of the texture (`gx/txspu.c`, `gx/texjob.c`) and decodes only the changed rows. The RSX copies them into its texture (`tex_update` in `gx/backend.c`).
- This applies to textures of 16 KB or more, with one level and no palette. When more than half of the rows change, the full upload runs as before.
- The heartbeat log has a third line: main thread time for particles, models, distortion and environment map, the wait for the end of the draws, and the texture updates (`game/timers.c`, linked with `--wrap`).
- Check build: compile with `-DGX_TX_CHECK`. It compares each SPU hash and each updated texture with the PPE's full result. For RPCS3 only, it is slow.
- `rsxSetTransferData` of librsx never returns: its loop does not count the lines down. `dev_copy_local` writes the RSX commands itself. Found in RPCS3, where the first build filled the command buffer without end.

### RPCS3 runs of 2026-12-24

- First check build, without the fix for bug 15 (log `build/rpcs3-test18-menu.log`): title, save file made, top menu. The text was correct. The 5 s wait at the title was a slow shader compile, not a hang.
- Cost of text there: one first upload of 1 MB, then 3 to 9 tile rows for each new text and no full upload. In test 17 the first text cost 4 uploads of 1 MB (`build/rpcs3-test17.log`).
- 257 row hash scans and 33 texture updates logged, 0 differ from the PPE's.
- Second check build, with the fix (log `build/rpcs3-test18-check.log`): movies, title, save file made, top menu, OPTIONS, Battle Now, single battle, several turns with attacks, one fainted Pokemon and the next one sent out. No hang, "ring full" 0 in the whole run, no other thread moved the pipe. 337 texture updates, 0 differ.
- In the battle part of that run: 240 updates with 1198 tile rows (about 19 MB), and no second with 1 MB or more of full uploads. Before the fix each update was 1 MB.
- The package itself did not run in RPCS3, only the check build. It is the same source without the two check flags.
- Not run with test 18: double battles, the end of a battle, a change of Pokemon during a turn, the distortion effect.
- To run it again: `docker start pkmn-rpcs3`, start Xvfb and openbox, `/tmp/go.sh`. Copies of the scripts: `build/rpcs3/` (`st.sh` presses keys and takes a picture, `watch.sh` waits, `fifo_stress.c` is the test for bug 15). `go.sh` can end in OPTIONS and not in a battle: look at a picture. A new EBOOT needs some minutes of PPU compile before the log starts.
- The check build is in `/w/chk`. `tools/cc.py` takes no flags in `CC`: build changed game objects with the normal `CC` first, then the port files with `CC="...gcc -DGX_TX_CHECK -DGX_PIPE_CHECK"`.

## 1.0-fix5, Rui's outfit on the bike (package md5 f30c1eb8b451a83693429e601ee02a2b)

Not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-1.0-fix5.pkg` (release, no log; its ELF has the same name). It is 1.0-fix4 plus the change below. Committed with 1.0-fix5.

- Fault (Matt): Rui's outfit does not change on the bike (world map). The port did not know that model.
- The bike is `bike_hizuki` in `world_map.fsys`: Wes, Rui and the bike in one model. The game opens it as `0x0C6B1000`, which is the model itself, not its file. `people_archive.fsys` has the Japanese one (346359 bytes at 14278144, not compressed).
- Fix: `choose_bike` in `game/models.c` puts the Japanese model's four pointers in place of the worldwide ones when a ride starts, and puts them back for "Worldwide". A change of the option shows at the next ride.
- The two files on the PC: same triangle count and animations, one other texture (the clothes). The Japanese one has 9 more joints, without a mesh. 8 of them start particle emitter 12, which only the bike without Rui has on the US disc. The port takes their animation away.
- Draft from both files, drawn on the PC: `ps3/build/mockup-bike-outfit.png`.
- Compared with the 1.0-fix4 ELF, only `__wrap_floorOpenObject` and `read_model` have another size, and `still_extra`, `read_part` and the data for the bike are new.
- Log (debug build): "models: Rui on the bike read". Not wanted: "cannot be read".

## 1.0-fix4, test 69 plus the second gap (package md5 b6cb09360d9f2778241de60aa8c8dc57)

Not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-1.0-fix4.pkg` (release, no log; its ELF has the same name). There is no debug package with the second fix. Committed with 1.0-fix4.

- Fault: a note that starts in millisecond 1 to 4 of a sound step, and is stopped right after that same millisecond, plays on. `hwBreak` marks the current millisecond, and the mixer does not read a stop there for a new note.
- Fix: a line in `fixes.txt` sets the time offset to 0 before `snd_handle_irq` lets go of the lock after each millisecond. So the game's thread always sees offset 0, as on the GameCube. The handlers in the loop still get their own offset.
- Checked on the PC as in test 69, with the real `fixes.txt` lines: 12 notes that start in millisecond 0 to 4 and stop at each later place in the same callback. Before: all 12 play on in four cases. Now: in none. The test 69 cases also stay at none.
- Both fixes are in the machine code of `hardware.o` in this build.

## Test 69, notes that play on after their song (package md5 f7f37724034adb0bf255a69b616bb8e8)

Not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test69.pkg` (its ELF: `colosseum-test69.elf`), built with `DEBUG=1` (UDP log). It is `colosseum-1.0-fix3-debug.pkg` (be50a03) plus the changes below. Committed with 1.0-fix4.

- Fault (Matt, test 51 and later, not constant): a sound keeps playing, also during a load.
- Cause: `snd_handle_irq` gives the voices to the mixer, lets go of the interrupt lock, and clears the voices' `changed` marks later. When a song stops without a fade, `KillNotes` only marks its voices. On the PS3 the game's thread can run in that gap, so the marks were cleared unread and looped notes played on. On the GameCube no thread runs there.
- Test 51 fits: about 12 voices too many after the battle, for about 11 s, until new notes took them over. Not seen live, so the link is very likely, not proven.
- Fix: two lines in `fixes.txt` clear the marks right after the mixer has read them, before the lock is free.
- Log: "long voices" now gives a freed voice the id that it had, and no longer cuts a long line short (`game/sounds.c`).
- Checked on the PC with the real MusyX and mixer code: 12 looped notes, stopped at each of the 12 places where the lock is free. Before: all 12 play on at two places. Now: at none. Compared with the 1.0-fix3-debug ELF, only `snd_handle_irq` and `ps3_sounds_log` have another size.
- A smaller gap of the same kind stays in this package: see 1.0-fix4.
- A change in `fixes.txt` does not rebuild the object: delete it in the volume first (here `build/game/musyx/runtime/hardware.o`).
- To look at in the log: a "long voices" entry with "no macro" after a song has stopped is a note that plays on.

## 1.0-fix3, the lights of two windows at 60 (packages md5 4f0cc14fe5611fb760344b06319c15f2, debug 6960ff4430708d0abfe0cd4f7d2dc5f1)

Not run on the console yet, and not in RPCS3. Packages: `ps3/build/colosseum-1.0-fix3.pkg` (release, no log) and `colosseum-1.0-fix3-debug.pkg` (`DEBUG=1`, UDP log), each with its ELF. They are 1.0-fix2 (test 68, 60c9b66) plus the fix below. Committed with 1.0-fix3.

- Fault (Matt, 2026-12-27, with a video): at 60, the light of the two windows at the top right flickers in the scene with Miror B. in the mayor's house.
- In the video, both lights lie on top of each other between the two windows for one picture, five times in 8 s.
- Cause: the model draws one light in four places, two of them 3.9 units apart. `pick` in `gx/twinspu.c` took the next draw in the order when it was less than 10 units away, also when another one had not moved at all. So each light got the other's place as its last one, and the picture in between showed the middle.
- Fix: if the next draw moved 0.1 units or more, `pick` compares it with the first twelve, and takes another one that is 16 times closer. Otherwise the order stays, so equal objects in a row that all move keep their partners.
- Not known: why the order changes in just these pictures.
- Checked on the PC: the real SPU program with the four real places. When the order changes, the old one puts 36 and 44 of 476 draws wrong, the new one 0. A row that moves 1.5 units a frame: 0 wrong in both. A row 4 units apart that moves 2.6 a frame: 304 wrong in both. The test of test 68: 0 wrong. Compared with the 1.0-fix2-debug ELF, the PPU code is the same.
- To look at on the screen: the two windows in the scene with Miror B., and equal objects close to each other at 60.
- To look at in the log: the SPU time, as more draws are compared.

## Test 68, Pokemon that come apart at 60 (package md5 93571cef34b5d97b5b9c0be3674b3a60, TOC 0038fd58)

Not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test68.pkg` (its ELF: `colosseum-test68.elf`). It is `colosseum-1.0-fix-debug.pkg` (source af8e094) plus the fix below, built with `DEBUG=1` (UDP log). Committed with test 68.

- Fault (Matt, 2026-12-27, with a video): at 60, cracks open between the parts of some Pokemon when they move, for example Whismur. At 30 there are none.
- Cause: the search for a draw's partner in the last picture reads the matrix that the GX has selected. A skinned part does not select one: its vertices choose. The game's 2D code leaves matrix 9 selected, with an identity matrix in it. A part with fewer than 10 matrices keeps that one, so the SPU program took it for a particle and gave it no partner. It got the new pose, and the rest of the body the pose half way.
- Whismur's face and ears have 1 to 7 matrices, its body has 10. A part with 10 matrices writes over matrix 9, so only the first skinned models of a picture had the fault.
- Fix: a draw whose vertices choose their matrices is marked (`TWIN_KEY_SKINNED`, `twin_mark` in `gx/backend.c`), and `matrix_row` in `gx/twinspu.c` takes its first matrix, which the game always sets.
- Checked on the PC: the real SPU program with parts like Whismur's. With matrix 9 left selected, the old one puts 1121 of 23364 matrices wrong, all in the parts with fewer than 10. The new one has 0 wrong at three speeds. Compared with the 1.0-fix-debug ELF, only `draw_setup` and the SPU program differ.
- To look at on the screen: Pokemon and people in motion at 60 in battles.
- The light that flickers inside a window at 60 (Matt): see 1.0-fix3.

## Test 67, a new allocator for video memory, and safer saves (package md5 39caf0c1b822717ba74fb311061e0140, TOC 0038fd58)

Result on the console (2026-12-27, `ps3/build/test67.log`): works, "everything looked right" (Matt). No freeze, 0 dropped draws. The memory was full once, at 1080p (8.1 MB wanted, 10 MB free in pieces of up to 7.9): 301 old textures and one old copy went, not all textures, and the picture rate did not fall. Confusion ran twice at 720p. At 720p and 60, 229 of 254 seconds show 58 pictures or more; at 1080p battles run at 30 (RSX 18.7 ms on average, up to 25.6). The save works: written in 20 ms, 2 of them for the disk, then a quit from the XMB, a new boot and the save loads (Matt). Not in RPCS3. Package: `ps3/build/colosseum-test67.pkg` (its ELF: `colosseum-test67.elf`). It is test 66 plus the changes below, built with `DEBUG=1` (UDP log; test 66 has no log). Committed with test 67.

- Fault: a full video memory with much of it free. In `build/test41.log` 4 MB found no place with 38 MB free, and all textures were freed. The free pieces were too small.
- `gx/ranges.h` (from the F-Zero port) divides the memory. Its lists are in main memory: librsx keeps them in the RSX's, slow to read. In the F-Zero port a new texture took 40 to 80 ms after 15 minutes, and 0.3 to 0.8 ms with these lists (PS3).
- Fragment programs have 2 MB of their own, and EFB copies go to the end of the memory, so they do not lie between the textures.
- When something finds no place, `make_room` (`gx/backend.c`) frees in steps: textures unused for 600 frames, old copies, textures unused for 60 and 8 frames, then all textures, then newer copies. Programs use it too: before, their draws were dropped.
- Saves: `save` in `sdk/card.c` puts the file on the disk (`sysLv2FsFsync`) before the game says that it is saved. A quit from the XMB waits for the end of a write.
- Checked on the PC: 400,000 random steps of the allocator (ASan, UBSan), no fault. Compared with test 66's ELF, only functions of this work and of the log differ.
- To look at in the log: "vram: now: ... the largest piece" every 1800 pictures (it should stay large), "vram: no place" and "backend: memory full" (rare or never), "card: N bytes written in N ms, N of them for the disk (00000000)".
- To look at on the screen: wrong or missing textures, Confusion's effect, a change of preset, a long session with trips between places, a save, and a quit from the XMB right after a save.

## Test 66, the PS3 lower on the connection screen, and "boot GBAdhoc" (package md5 37e3bbe90071dfd721ec3ffd7f6ee212)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test66.pkg` (its ELF: `colosseum-test66.elf`). It is test 65 plus the changes below. Committed with test 66.

- The PS3 is 12 units (27 pixels at 1080p) lower: it touched the top edge. `ps3_names_update` in `game/names.c` writes its y into the game's menu data (0x8030C76C). With "Button layout" at GameCube it is 0 again.
- Text 3C42 ends with "over LAN and boot GBAdhoc." in place of "over LAN and turn on the power." (Matt).
- Checked on the PC with all 124 message groups (ASan, UBSan): only 3C42 changes, in both groups that have it. The y changes with the option. In the ELF the y is at its GameCube place. Picture: `ps3/build/mockup-test66.png`.

## Test 65, a black START bar in battles (package md5 3927472cc16b8a1e4cc633148f5c7d5f)

Result (2026-12-27): Matt says "it looks awesome" (from the pictures or the console: not said). Not in RPCS3. Package: `ps3/build/colosseum-test65.pkg` (its ELF: `colosseum-test65.elf`). It is test 64 with the START bar of `menu_048` in the colors of L2 and R2 (Matt): black with a grey edge, its own white letters and a white wedge, 2 pixels more to the right. It takes the place of test 64. Committed with test 65.

- `start_bar` in `gx/icons.c` takes the letters from the sheet: all that is light and not the bar's bluish grey. `ICON_START_DARK` and `FILL_RIGHT` are gone.
- Checked on the PC with the 21 real sheets (ASan, UBSan): since test 64 only the bar changes. Picture: `ps3/build/mockup-test65.png`.

## Test 64, a black START (package md5 2a361efa52405ad38dd7c0433fadd96c)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test64.pkg` (its ELF: `colosseum-test64.elf`). It is test 63 with a black START with a grey edge in place of the light one (Matt), and takes its place. The shape is the same, and so is the START bar of `menu_048`. Checked on the PC with the real sheets (ASan, UBSan). Picture: `ps3/build/mockup-test64.png`. Committed with test 65.

## Test 63, a light START, and the directional pad of the battle display (package md5 44df572b91d46c60dfe65ab4927a050a)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test63.pkg` (its ELF: `colosseum-test63.elf`). It is test 62 plus the changes below, and takes its place. Committed with test 65.

- `menu003` (HP, EXP, "Time Left"; format RGB5A3, 256x239, hash 04F693B4) is new in `gx/icons.c`: its three directional pads are black too. It has none for down.
- START is a shorter wedge with a pointed tip, light with a dark edge as the pressed arm of the directional pad. On the light START bar of `menu_048` it is all dark (`ICON_START_DARK`). Other versions: `ps3/build/mockup-start.png`.
- Cross and Square on the bars of `menu_048` have their size of test 61 again (Matt), and the new bar ends of test 62 are gone. Triangle there keeps Circle's size.
- Checked on the PC with the 21 real sheets (ASan, UBSan): only the places of these buttons change. Picture: `ps3/build/mockup-test63.png`.

## Test 62, a black directional pad, black L2/R2, face buttons of one size (package md5 8a94e6d3959e9fde0dd05119f7b7adf8)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test62.pkg` (its ELF: `colosseum-test62.elf`). It is test 61 plus the changes below. Committed with test 65.

- Directional pad: black arms with a grey edge, the pressed one light (`icons_arrows` in `gx/icons.c`). It is on the Pokemon choice (`menu_047`) and in the SELECT menu ("Change").
- L2 and R2 have a black body and white letters on all sheets. In messages R2 stays an outline in the color of the text.
- Cross, Square, Circle and Triangle have one size on each sheet: that of the smallest place, which is Circle's on every sheet that has one.
- `menu_048` (battle): the smaller Cross and Square do not cover A and B, so each bar gets a new left end, a mirror of its right end.
- Checked on the PC with the 20 real sheets (ASan, UBSan): only the places of these buttons change. Picture: `ps3/build/mockup-test62.png`.
- Not changed: `menu003` (HP, EXP, "Time Left") has the game's grey and red directional pad too.
- To look at: the bars of Cross and Square in a battle.

## Test 61, GBAdhoc in the two texts about the game (package md5 7b3cc475fec2539181d607af2a5a5554, TOC 0037fb48)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test61.pkg` (its ELF: `colosseum-test61.elf`). It is test 60 with two texts in Matt's words, and takes its place: "Load your game from GBAdhoc." (3B95) and "... GBAdhoc is properly connected on the PlayStation Portable system." (3C47). No other text changes. Same checks on the PC. Committed with test 61.

## Test 60, "Player 1" for "Socket1", "game" for "Game Pak", "Dualshock Rumble" (package md5 7d49aac74c07eda964488a1fdd061b49, TOC 0037fb48)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test60.pkg` (its ELF: `colosseum-test60.elf`). It is test 59 plus the changes below, and takes its place. Committed with test 61.

- `menu_056` (Colosseum battle): "Socket1" to "Socket4" are "Player 1" to "Player 4" (`player_draw` in `gx/icons.c`, drawn from lines and arcs). Picture: `build/menu-056-test60.png`.
- Texts (`game/names.c`): "Game Pak" is "game", "GAME PAK" is "GAME", "Controller Rumble Feature" is "Dualshock Rumble" (Matt's words).
- Checked on the PC with ASan and UBSan: all sheets, 20 message groups with line widths (at most 4 lines, widest 442 pixels), and all 124 groups.
- Left on purpose: copyright lines and logo, "POWER Button", disc and e-Reader messages, the port's own "GameCube" words in the SELECT menu.

## Test 59, "over LAN" in place of "over Wi-Fi" (package md5 dc6158a9a9621d63dd1e72df9a419486, TOC 0037faa0)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test59.pkg` (its ELF: `colosseum-test59.elf`). It is test 58 with "over LAN" (Matt: GBAdhoc works in the LAN) in its four texts, and takes its place. "Please check that Wi-Fi is turned on" stays. TOC as test 58. Committed with test 61.

## Test 58, no cables, sockets or GameCube in the messages (package md5 e0d8926dc32222ab22c3c7e2550c1447, TOC 0037faa0)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test58.pkg` (its ELF: `colosseum-test58.elf`). It is test 57 with new words in the messages (Matt), and takes its place. Committed with test 61.

- "using a GCN-GBA cable" is "over Wi-Fi", "and unplug the GCN-GBA cable from the Controller Socket" goes, "Controller Socket 2" is "Player 2" and "Nintendo GameCube" is "PlayStation 3". The rules are in `game/names.c`.
- A page with such a phrase gets new line breaks, by the widths of the game's font (up to 440 pixels). `game/text.h` has the reader and writer of texts that `storage.c` had.
- Not changed: "To Nintendo GameCube." in quotes, which the e-Reader's own menu shows, and "Game Pak".
- "Button layout" at GameCube brings the old texts back.
- Checked on the PC with 20 of the game's message groups (ASan, UBSan): every changed text read, none has more than 4 lines, the widest is 442 pixels. `storage.c` gives the same texts as before.

## Test 57, no sparks on the connection screen (package md5 6d768b93fb6480e278b7b407e47fa936, TOC 0037fa28)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test57.pkg` (its ELF: `colosseum-test57.elf`). It is test 56 without the sparks that ran along the cables when a PSP or a controller is connected (Matt), and takes its place. TOC as test 56. Committed with test 61.

- The six sparks are sprites of `menu_051`, cleared in `gx/icons.c`. With "Button layout" at GameCube they come back, as the cables do.
- Checked on the PC: only their six places change. Picture: `ps3/build/menu-051-test57.png`.

## Test 56, the last GameCube colors, and the PSP's names (package md5 3496835516e8b038d6cd3e0d4e7707ee, TOC 0037fa28)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test56.pkg` (its ELF: `colosseum-test56.elf`). It is test 55 with the changes below. Committed with test 61.

- `menu_048` (battle): the bars behind Cross and Square were still green and red. Now they are blue and pink (`bars` in `gx/icons.c`). All other menu sheets were looked at: no other GameCube color is left behind a button.
- "Game Boy Advance" is "PlayStation Portable" and "GBA" is "PSP" in all messages (`game/names.c`). The new texts are longer, so they are in a group of their own that opens before the game's: the game takes the first one it finds.
- In pictures: "GBA" in `menu_070` (made from the P and the S of that sheet) and the title of `menu_051` (`gx/title.bin`, a byte a texel, drawn with Liberation Sans).
- "Button layout" switches all of it.
- Not changed: "GCN-PSP cable", "Controller Socket", "Nintendo GameCube", "Game Pak" and the e-Reader texts.
- Checked on the PC: `names.c` with 20 of the game's message groups (ASan, UBSan), 198 texts as expected. The widest new line is 442 pixels, the game's own go to 485. The sheets change only in the planned places. Picture: `ps3/build/menus-test56.png`.
- To look at: the bars in a battle, the Colosseum battle menus, the connection screen, and "Button layout" while such a menu is open.

## Test 55, a PSP as the Game Boy Advance (package md5 1e421e713ff88390ac851ce0e5ba1162, TOC 0037f930)

Result on the consoles (2026-12-27, `ps3/build/test55.log`, PS3 and PSP both on Wi-Fi): "everything worked fine" (Matt). A battle against Emerald on the PSP: party choice, start and moves. The cartridge answers after 0.2 s, the upload takes 5.5 s, and the link held until the end of the run (about 110 s). Not run in RPCS3. Package: `ps3/build/colosseum-test55.pkg` (its ELF: `colosseum-test55.elf`). It is test 53 with the link; the delay test of test 54 is not in it. The PSP runs GBAdhoc's GameCube link build (branch `joybus` of `D:/Repos/Misc/GBAdhoc`, `GCN=1`; package `D:/tmp/gbabuild/psp-test`).

- `sdk/gbalink_cell.c`: the network side. UDP, the PS3 listens on 18196, the PSP on 18197. Format: `sdk/gcn_wire.h`, a copy of GBAdhoc's `netdrv/gcn_wire.h`. The PSP finds the PS3 by broadcast.
- `game/gba.c`: replaces the game's link commands (`--wrap`, list `GBA` in the Makefile) with batches, one message each. The calls of each picture (buttons, keep-alive, word polls) do not wait: they return the last answer and ask for the next.
- The PSP is always the second controller port: the story needs that one. A second PS3 controller must be off, or the game does not ask the port (`mainPadPollTask`).
- Change against the game: `pkjbResetLink` looks for a cartridge for 60 s and not 5 s, because a cartridge listens only for about 3 s after its start. B cancels.
- Limits of the GBA programs: a cartridge gives up on the upload after about 170 ms without a command, the uploaded program restarts after about 0.6 s. In both cases the GBA game must start again. If that happens in a transfer, the cartridge says that its save is corrupted and loads the previous one.
- Checked on the PC with `tools/gbalink/host.c` against GBAdhoc's `gcnlink --serve` and an Emerald: upload (4.6 s), trainer data (equal to the save), buttons, party choice (0x88, 0x77 and its answers), entry data (0x33), transfer and save (0x22, 0x44), a PSP that goes away. With 10 of 100 packets lost: upload, entry data, transfer and save right, 6 of 6. With 20 of 100: 5 of 6 uploads.
- Not checked: a trade on the consoles (0x55 sends the Pokemon to the GBA). 0x66 (the battle on the GBA's screen) was not in the PC tests, and the log has no line for a command that works. Both use the same code as 0x22.
- In the three tries before the good one, the PSP left the network 14 to 32 s after the trainer data. The PC did not hear it either, so it was not the link alone: Emerald closed, sleep or lost Wi-Fi. Cause open. In the last of them the party choice then failed ("command 88 fails").
- The very first search found no cartridge in 35 s (cancelled). Cause not proven.
- Log lines start with "gba:".

## Test 54, delay test for a Game Boy Advance link to a PSP (package md5 443dbe4ec7781a723c2376141161307b, TOC 0037f970)

Result on the consoles (2026-12-27, `ps3/build/test54.log`, the last run in it; PS3 and PSP both on Wi-Fi): the link is possible, but only with grouped data. Package: `ps3/build/colosseum-test54.pkg` (its ELF: `colosseum-test54.elf`). It is test 53 with `LINKTEST=1`, a build option that normal builds do not have. The PSP's program: `ps3/build/linktest-psp/PSP/GAME/LinkTest/EBOOT.PBP` (source: `tools/linktest/psp`).

- Question: can the game's link code work over Wi-Fi? It sends the battle program `colbtl.bin` (92416 bytes) in words of 4 bytes, with at least two calls for each, and gives up on a word after 100 ms.
- `sdk/linktest_cell.c` runs beside the game. It waits for the PSP (UDP 18195, broadcast), then times: one call, the 9 calls of `gbaCmdReadKeys`, the upload word by word, and the upload in blocks of 1 KB. First with the PSP idle, then with a busy one, as with an emulator.
- It does not touch `sdk/si.c`: the game itself still sees no Game Boy Advance.
- Results: on the PSP's screen, in `linktest.txt` beside its EBOOT, and as "linktest:" lines in the PS3's log.
- Checked on the PC (`tools/linktest/host.c`), also with 1.5 ms of delay and 3 of 100 packets lost: all data right.
- Numbers, PSP idle / busy: one call 25 / 23 ms, the 9 calls for the buttons 169 / 144 ms, the battle program word by word about 849 / 767 s, in blocks (4 on the way) 0.5 / 0.8 s. No word over 100 ms, all data right.
- So the upload must go in blocks, and the 9 calls for the buttons in one message. A busy PSP is not slower.
- The PS3's side seems the slower one: a ping from the PC takes 2 ms to the PSP and 7 to 15 ms to the PS3. Not tried with a cable (Matt cannot connect one for now).
- The first try failed: the PS3 heard the PSP, but its messages did not arrive. It worked after a restart of both. Cause open.
- The log also has a run with the PC in place of the PSP (the first complete one after the second boot): not a result.
- To read: "over the game's 100 ms" must be 0. "battle program" is the wait before a battle. "read buttons" must stay below the time of a picture or two.

## Test 53, Castform and Plusle, and log lines for a sound that does not stop (package md5 710f4b84470eae25948961e69e1eabaf, TOC 0037f6c0)

Result on the console (2026-12-26, `ps3/build/test53.log`): "everything looks right" (Matt): the shiny textures of test 52 no longer flicker, Castform is right. Plusle was not in this run. It holds 60: no picture too slow, no stop. The stuck sound did not come back. After a battle with Hypnosis and the sleep effect (twice), the voices fall to 0 in the load, and no effect sound started again before its end. So sleep alone is not the cause. Not in this battle, but in the faulty one: Defense Curl, the stat rise effect, Peck and a third sleep effect. Not run in RPCS3. Package: `ps3/build/colosseum-test53.pkg` (its ELF: `colosseum-test53.elf`). It is test 52 with the battle models of Castform and Plusle on the field (`game/models.c`, `game/twins.h`) and the log lines below. Committed with test 53.

- Fault (Matt, test 51): a sound kept playing, also during a load. Cause found later, see test 69: not the sleep effect, and the voices ended after about 11 s.
- In the log (`build/test51.log`, heartbeats 664 to 667): after the run's last battle about 12 voices stay on in the load, with a peak of 3700. After 12 other logged battles they fall to about 0. Later seconds never have fewer than 12, so they probably play until the end of the run.
- Only that battle had Hypnosis, the sleep effect (three times), Defense Curl, a stat rise effect ("greenup") and Peck. The sleep effect is the first suspect, not proven. The sound mixer was not late there.
- The game keeps one handle for each effect sound (`soundStartFX`). When a sound starts again before its end, the first one can no longer be stopped. The game's own code has this too, so it may not be the fault.
- New log lines (`game/sounds.c`): "long voices" names each voice that plays for 10 seconds or more (game sound, MusyX macro, flags). "sound: N starts again before its end".
- To do on the console: a battle with Defense Curl and Peck. When the sound stays, the "long voices" lines name it. Sound 44 (three voices) there is not the fault: it plays in Phenac City and stopped when the battle started.

## Test 52, no flicker of shiny textures at 60 (package md5 5e7dc3a612451eaf0fbfad5434682812, TOC 0037f640)

Result: its fix works on the console, as part of test 53 (2026-12-26). Package: `ps3/build/colosseum-test52.pkg` (its ELF: `colosseum-test52.elf`). It is test 51 with one fix in `gx/twinspu.c`. The TOC is the same as test 51's, so a log does not tell them apart. Committed with test 53.

- Fault (Matt, test 51): Skarmory's texture, Wes's eye and other shiny (Phong) textures flicker at 60.
- Cause: the shadow fix of test 42 looks for ground shadows among the texture matrices and moves them with the camera. A reflection's matrix has rows of exactly 0.5, and 0.5 was the limit for a shadow, so rounding took it for one in some pictures. Its texture then moved with the camera in the in-between picture. A highlight's matrix can pass as well.
- Fix (`shadow_half`, `box_error`): a matrix without a third column (reflection), or with two rows of one direction (highlight), is no shadow.
- PC test of these functions with a moving camera, 1999 pictures: the reflection was taken for a shadow 688 times and moved by up to 0.23 of the texture; now never. Two shadow matrices give the same numbers as before. That Skarmory and the eye use such a matrix is not checked in the game's files.
- To look at: Skarmory and Wes's eyes while the camera moves, and the shadows on the ground in Phenac City.

## Test 51, less RSX work and a new drop rule for 60 (package md5 e2d04b24f549febbe4a8021a49e028e4, TOC 0037f640)

Result on the console (2026-12-26, `ps3/build/test51.log`, the run's first 582 s of 702): it holds 60 at the Performance preset, in Phenac City and in battles. 14232 of 14250 pictures have one in between, none was too slow, no stop. RSX and present: median 9.1 ms, highest 5 s mean 12.4 ms (test 38: up to 17.4; not the same battles). 550 of 581 seconds show 58 pictures or more; most others are at the start, at loads and at changes of preset. Fault: shiny textures flicker at 60, see test 52. Not run in RPCS3. Package: `ps3/build/colosseum-test51.pkg` (its ELF: `colosseum-test51.elf`). It is test 50 with the changes below, in `gx/`. It does not have the battle models of Castform and Plusle (`game/models.c`, `game/twins.h`, another session). Committed with test 53.

- Fault: battles at 720p do not hold 60. The last log of a battle at 60 is test 38's. The RSX needs 10 to 16.5 ms a picture and 0.9 for its present, and two have to fit in 33.4 ms. Slow and fast pictures have the same number of commands, so the pixels cost the time.
- Drop rule (`twin_pace`): a short spell over 16.4 ms stopped the in-between pictures for 3 to 24 s. Now the time over two retraces adds up, and lighter pictures pay it back. They stop at 100 ms, for 1 to 8 s. In a timing model of test 38's battles (about 480 s): 6 s at 30 in place of 35, but 31 pictures a retrace late in place of 2.
- ZCULL (`dev_zcull`): the RSX rejects hidden blocks before it draws them. The port never had it. Set up as in the F-Zero port and Duskdega.
- Compressed textures (CMPR) stay compressed, as DXT1: an eighth of the memory traffic. The colours between a block's two differ a little. Textures with clear texels are decoded as before.
- The RSX's texture cache is emptied only after texture memory changed, not at each texture.
- FXAA: the 3D is drawn into FXAA's own picture, so the copy before it is gone.
- Title and menus (60 by the game itself): the draw-done waits for the one two before, not for the whole picture. At 1080p these ran at 55 to 57. One picture more delay from button to screen.
- `dev_present` sends its whole state again: after a recorded picture, the port did not know what was set.
- The gains on the RSX are estimates. The F-Zero port measured 0.5 ms for ZCULL at 1080p, and about 1 ms for a full-screen copy there.
- Compared with test 50's ELF: only functions of this work differ.
- To look at in the log: "rsxdev: ZCull at ...: bound". "twin: RSX N us a picture" and its present, together under 16680. The new line "twin: RSX N us a picture in between ..., N us FXAA; time over: N us, N stops". "too slow" near 0.
- To look at on the screen: missing or flickering parts of models and ground (ZCULL), wrong textures (DXT1, texture cache), the title, menus, a movie and the Box screen (draw-done), a change of preset during a battle (FXAA).
- Not in it: 720p to the TV. The console sends 1080p, so each picture is enlarged by the RSX (0.9 ms each, 5 percent of the time). With 720p set in the XMB the picture should go out as it is. Not tested.
- Open, found by Terse by reading, not changed: when the game changes the clear colour, the background changes a picture early at 60; a texture that is updated in the middle of a picture shows the new rows early in its second run; `pick` in `twinspu.c` does not check the matrix row of a lone candidate. The full reports are in `.terse/review/` (not tracked).

## Test 50, the PSP and the PS3 in the menus (package md5 ede6c2ce84604fb3485b66669c828a35, TOC 0037f558)

Result (2026-12-26): Matt says "very nice". No log, not run in RPCS3. Package: `ps3/build/colosseum-test50.pkg` (its ELF: `colosseum-test50.elf`). It is test 49 with a PSP in place of the Game Boy Advance and a PS3 in place of the GameCube. Committed.

- PSP: `menu_036`, `046`, `051`, `056`, `057`. PS3: `menu_036` (behind the controller) and `051` (the connection screen). "Button layout" switches them with the buttons.
- `menu_051`: the cables, their plugs and the plug of the Game Boy Advance are cleared, as both are wireless (Matt). The electric arcs stay. The title still says "Game Boy Advance connection".
- `gx/consoles.bin` has both pictures: 256 colours (0xAARRGGBB, alpha multiplied in), then a byte a texel, 121x51 and 120x167. `gx/consoles.c` scales them and adds the shadow. `CREDITS.md` names the authors: the PSP is CC BY 3.0 and needs it.
- Checked on the PC with the 19 real sheets: these five change only in the places of the old things, the others are as in test 49. Picture: `ps3/build/menus-test50.png`.
- To look at: the arcs of the connection screen, which ran along the cables.

## Test 49, the PS3 controller in the menus (package md5 f19256a8e1c45de90f7605c7dd016f75, TOC 0037f4f0)

Result (2026-12-26): Matt says "pretty good". No log, not run in RPCS3. Package: `ps3/build/colosseum-test49.pkg` (its ELF: `colosseum-test49.elf`). It is test 48 with a PS3 controller in place of the GameCube's. Committed.

- Seven sheets have it: `menu_033` (OPTIONS button), `menu_031` (inside the options), `menu_036`, `046`, `051`, `056` (Colosseum battle) and `057` (Pokemon change). The first two are new in `gx/icons.c`, as are 036 and 046.
- "Button layout" switches it with the buttons: GameCube shows the old controller.
- `gx/icons.c` draws it after the shapes of "PlayStation 3 gamepad.svg" (Matt's file, now in `D:/Repos/Misc`). No picture is stored.
- `menu_036`: the GameCube and Umbreon behind the old controller are filled in. `menu_051`: the cable goes on down to the new controller, which is lower.
- The Game Boy Advance and the GameCube console stay.
- Checked on the PC with the 19 real sheets: all are found, the sheets without a controller are the same as in test 48, and the others change only in the controller's place. Picture: `ps3/build/pad-test49.png`.

## Test 48, resolutions as 480p, 720p and 1080p (package md5 84aee32e589c3031b61d7f5a0bb7f18c)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test48.pkg` (its ELF: `colosseum-test48.elf`). It is test 47 with these names for the values of Resolution, also in the help of "Menus and text" and in the log's "option: resolution" line. Committed with test 48.

## Test 47, Matt's texts in the SELECT menu (package md5 8a48a2d245c24fb8eb8b177d2e94f743, TOC 0037f2a8)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test47.pkg` (its ELF: `colosseum-test47.elf`). It is test 46 with Matt's words for Preset, Resolution, FPS (was "Frames a second"), Models, Button layout (was "Button icons") and Rui's outfit. The keys in `options.txt` are the same. Committed with test 48.

## Test 46, new text for Rui's outfit (package md5 8393b3d09cfad1100abc8852b60776cc)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test46.pkg` (its ELF: `colosseum-test46.elf`). It is test 45 with Matt's text for the option "Rui's outfit". Committed with test 48.

## Test 45, "Models" in place of "People" (package md5 bdb242f5034e4e6774a8c2d6890a343c, TOC 0037f2a8)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test45.pkg` (its ELF: `colosseum-test45.elf`). It is test 44 with the option "People" named "Models" (Matt) and its help text to match. TOC as test 44. Committed with test 48.

## Test 44, no stop when the SELECT menu opens (package md5 cdf148a4db031b56ea8d879ebc9a1309, TOC 0037f2a8)

Result: not run on the console yet, and not in RPCS3. Package: `ps3/build/colosseum-test44.pkg` (its ELF: `colosseum-test44.elf`). It is test 43 with two changes. Committed with test 48.

- Fault (Matt, test 43): the game stutters when the menu comes up. Cause: the GP thread made the memory (8 MB), the window and the letters, and drew each new picture itself.
- Fix: a thread below the game (`THREAD_BELOW_GAME`, `os/sync.h`) draws each picture (`draw_main` in `pad/menu.c`). The presents show the last finished one. `dev_overlay_next` does not wait for a flip any more: it returns NULL while the RSX may read the picture, and is asked again at the next present.
- The first picture is made at the first present of the boot, so the menu's memory (about 12 MB at 1080p) is now always taken.
- The title is "EXTRA OPTIONS" (Matt), and the name tab is wider.
- Checked on the PC: 1500 random steps with a slow drawing thread, with address checks. No old picture shows, and none after the menu closed.
- To look at in the log: "menu: picture N took N us", for the first one and each new longest one.

## Test 43, the SELECT menu in the game's style (package md5 467474c2b8363d1dfc778e1471a3158d, TOC 0037f238)

Result on the console (2026-12-26): Matt likes the look ("very cute"). Fault: the game stutters when the menu comes up, see test 44. Package: `ps3/build/colosseum-test43.pkg` (its ELF: `colosseum-test43.elf`). It is test 42 with a new look for the menu. Committed with test 48.

- `pad/look.c` draws the window of the battle menu (colours and edges of `menu_009` in `common.fsys`), its red cursor, the type labels (preset) and the buttons. No picture of the game is stored.
- Letters: the game's own fonts 1 ("FIGHT") and 2 (small), from `lbl_8027A500` in main.dol. Matt chose the wide letters, not the narrow font 3 of the move names. The console's font (`pad/font_cell.c`, FreeType) is removed.
- Size: 2.5 pixels a unit at 1080p (1120x860, was 1344x1032), 2 at 720p, 1 at 480p. `dev_overlay_next` counts in halves now.
- Import page: the whole list takes the small letters when a name is too long for the large ones.
- With the GameCube icons the bottom tab shows A and B.
- The empty window is made once, at the first opening, then copied. Main memory at 1080p: about 11.5 MB, as before.
- Checked on the PC: the real `menu.c` and `look.c` with the disc's font at 480p, 720p and 1080p, with address and undefined behaviour checks. No fault. Pictures: `ps3/build/overlay-test43-*.png`.
- To look at on the console: a short stop at the first SELECT, and the picture rate while the cursor moves.

## Test 42, no wait for the RSX, shadows without a partner (package md5 ddb07ddfd66ef90d6c111c7f6b522299, TOC 00426320)

Result on the console (2026-12-26, `ps3/build/test42.log`): works, Rui's run and the shadows are right (Matt). The log is of a run of test 43 (TOC 0037f238), which has the same `gx/` work for 60. The field holds 60. The seconds with 43 to 58 and long waits for RSX labels at its start are the title and menus, not the city; most of the rest are the SELECT menu, which was drawn on the GP thread (110 to 130 ms, see test 44). Package: `ps3/build/colosseum-test42.pkg` (its ELF: `colosseum-test42.elf`). It is test 41 with two fixes, in `gx/backend.c` and `gx/twinspu.c`. Committed with test 42.

- Faults (Matt, video of test 41): some shadows still flicker or tear at 60, and Rui's run looks wrong.
- Rui's cause: the uneven pace. In the video the game's pictures last 2 and 3 TV frames in turn (24 a second). Rui moves before Wes, so her step comes from the last picture, but the game divides it by the time of this one (`partnerApplyMove`). Her speed goes up and down, and the blend of walk and run (`updateAnimation`) with it. At 30 the same run is smooth.
- Cause of the pace: `twin_finish` made each draw-done wait until the RSX was past the picture before the last one. With an SPU time of 22 ms or more, that wait and the game's own 21 ms are longer than 33.3 ms.
- Fix: the draw-done only looks if the RSX is past it (`dev_fence_passed`, `twin_passed`). The wait in `twin_record`, one picture later, stays and limits the delay.
- Shadows, fault 1: when a shadow appears or goes away, the ground gets another pixel program and has no partner in the last picture. Then all shadows on it moved by half a camera step for one picture. Fault 2: a shadow that changed its texture was half a step behind.
- Fix: the SPU keeps a list of the shadows of the last picture (`shadows_look`, `shadow_half`) and finds each one there by its box, whatever ground piece or texture it has.
- Checked on the PC: a timing model gives 24 to 27 game pictures a second for test 41 in a busy city and 30 for test 42. In 32 shadow cases the old code is wrong in 14 (up to 1.5 units with a camera step of 1.5), the new one in none.
- Not a fault: dark patches on the wall of the round planters. They are the people's shadows on a vertical wall, and they are there at 30 too.
- To look at in the log: "presents" near 60, "RSX labels" and the wait for the draws' end lower than in test 41 (160 to 210 and 112 to 134 per mille).

## Test 41, people's shadows at 60 (package md5 3cebcf624e1eaaf9cb76fc93e6d1844c, TOC 00426308)

Result on the console (2026-12-26, `ps3/build/test41.log`): 54 to 60 pictures a second in Phenac City. Faults: some shadows still flicker, Rui's run looks wrong, see test 42. Package: `ps3/build/colosseum-test41.pkg` (its ELF: `colosseum-test41.elf`). It is test 40 with one fix in `gx/twinspu.c`. Committed with test 42.

- Fault (Matt, video of test 40 in Phenac City): the shadows of people flicker at 60. In the video, at 7.10 and 7.15 s, a person's shadow and the ball's shadow lie on the ground alone for one picture.
- Cause: the game has six shadow textures and hands them out anew in each picture. When a person comes into the view or leaves it, a texture can go to another one, or get a second person. The in-between picture took the middle of the two places. The old test for a jump compared whole matrices, and the light's distance hid the jump.
- Fix: `shadow_moved` (the ground) and `box_moved` (the people in the texture) compare the box that the texture covers. When it is another box, the shadow stays where the new picture has it (`shadow_stays`).
- Checked on the PC, with two people, two kinds of light and eight cases: the old code puts the shadow up to 38 units away (9 of 16 cases wrong), the new one at most 0.8, which is half a step.
- To look at in the log: the line "twin: a picture" ends with "shadows: N, N new".

## Test 40, even pace at 60 (package md5 3d0165c84c49aaf8aebcf62d2d54dc50, TOC 00426308)

Result on the console (2026-12-26, `ps3/build/udp.log`): 60 pictures a second in Phenac City, flip waits 0. Matt has not said if the run animation is right now. Fault: shadows of people flicker, see test 41. Package: `ps3/build/colosseum-test40.pkg` (its ELF: `colosseum-test40.elf`). It is test 39 with one fix in `dev_surface_take` (`gx/rsxdev_cell.c`). Committed with test 42.

- Fault (Matt, test 39): at 60, the run animation sometimes does not look right.
- Likely cause: the pace. `build/test39.log` has long spells in Phenac City with exactly 48 pictures a second: the game's pictures last 2 and 3 TV frames in turn. The RSX (9.6 ms) and the SPU (19 ms) had time left, but the GP thread waited 8 ms a picture for flips. The pool had surfaces for two waiting flips, while `flips_ahead` allows three.
- Fix: at 60 the pool grows until three flips can wait (two surfaces more, 21 MB of video memory). Without the memory it stays as in test 39.
- The in-between pose itself is good. For Wes's field animations the middle of two pictures is 0.13 units from the true pose on average (his height is 16.6), at most 2.2, where a foot turns back. A blend that keeps the rotations gives the same numbers, so it was not built.
- Checked on the PC: a timing model of main, GP, SPU and RSX. Two waiting flips give about 50 a second in a busy scene, three give a steady 60, four only add delay.
- To look at in the log: "presents" near 60 and "flip waits" near 0 in the city.

## Test 39, textures with many pictures at 60 (package md5 735f6f515d96f4b1286648860454a643, TOC 00426300)

Result on the console (2026-12-26, log `ps3/build/test39.log`): the ball is fixed (Matt). Fault: running looks wrong at times at 60, see test 40. Package: `ps3/build/colosseum-test39.pkg` (its ELF: `colosseum-test39.elf`). It is test 38 with one fix in `half_tex` (`gx/twinspu.c`). Committed with test 42.

- Fault (Matt, test 38): the ball above the Pokemon Center in Phenac City flickered at 60. Its texture has several pictures, and the game jumps between two of them each frame (offset 0 and -0.25). The in-between picture took the middle and showed a mix.
- Fix: a texture that only shifts, by more than 0.06 in a picture, keeps its new place. The disc's maps and field models have scrolls of 0.05 a frame at most (rare exceptions: M4_out, D4_out, the present room), and jumps of 0.0625 or more. Eyes and shop screens have the same kind of texture.
- Checked on the PC: the fixed function with the ball's own values.

## Test 38, faster in-between pictures, FXAA (package md5 151a33c94df2b92ceaa04e370e842c54, TOC 00426300)

Result on the console (2026-12-26, 720p, log `ps3/build/test38.log`): "pretty good", a lot more stable (Matt). 73 of 96 log blocks have an in-between picture for each picture, battles too: RSX 9.4 ms a picture, its present 0.9, SPU 19 to 21 ms. No failure. Fault: the flickering ball, see test 39. Package: `ps3/build/colosseum-test38.pkg` (its ELF: `colosseum-test38.elf`). It is test 37 with three changes for 60 in battles at 720p. Committed with test 42.

- The wait: the RSX may be two pictures behind now, whatever number of draw-dones the game has (`twin_finish`). It draws one picture while the SPU makes the next. The delay from button to screen can be one picture longer.
- The SPU program (`gx/twinspu.c`): each draw setup gets a small record of what the search for its partner reads. In the PC test: 733 transfers a picture in place of 1387, and 2.8 MB in place of 8. Its output is the same byte for byte in 8 random runs.
- FXAA (`fxaa_gen` in `gx/tevgen.c`, `fxaa_pass` in `gx/backend.c`): an antialiasing on the RSX alone, 41 instructions with 8 texture reads, before the menus are drawn. The Performance preset has it in place of MLAA. The RSX copies the picture first, into 6 to 10 MB of video memory.
- Checked on the PC: the filter's machine code, run on an RPCS3 picture of a battle. Edges are smooth, the floor keeps its detail. Its time on the RSX is not measured.
- The limit for 60 is now 16400 us for a picture and its present together (before: 16000 without the present).
- At 1080p and 60, the last 56 lines of an in-between picture had the antialiasing of another picture (the copy goes in parts of 1024 lines). Found by reading, fixed in `remap`.
- To look at in the log: "twin: RSX N us a picture, N us its present" (together under 16400), "SPU N us" (under 33000), and the new line "twin: SPU a picture" with the time of each part.

## Test 37, presets, L2/R2 on the Box screen, Pokemon import (package md5 7cedcea13cfbe887d3bdcad059e519fd, TOC 004161f0)

Result on the console (2026-12-26): the import works (Matt). Battles at 60 are slow, see below. Matt has not said if L2 and R2 are right on the Box screen. Package: `ps3/build/colosseum-test37.pkg` (its ELF: `colosseum-test37.elf`). It is test 36 with the 60 frames work of test 35 back in, plus the three parts below. Committed with test 42.

### Presets

SELECT menu, first row. The other options stay; a change of one that a preset sets makes the preset "Custom" (`presets` in `os/options.c`).

| | Vanilla | Quality | Performance |
|---|---|---|---|
| Resolution | 640x480 | 1920x1080 | 1280x720 |
| Frames a second | 30 | 30 | 60 |
| Widescreen | Off | On | On |
| Menus and text | Original | 2x smooth | Original |
| Antialiasing | Off | MLAA now | MLAA (test 38: FXAA) |
| Anisotropic | Off | 16x | 16x |
| People | Original | Detailed | Detailed |

- "People" is new: Original keeps the field models. It takes effect at the next place. "Button icons" and "Rui's outfit" belong to no preset.
- Without `options.txt` the game starts as Vanilla.
- At 60, "MLAA" works as "MLAA now" where the game asks for 30 (battles, field). There the gain comes from 720p.
- To look at: "twin: RSX N us a picture" under 16000 at 720p. The end of `build/test35.log` has 13 s of a battle at 720p and 60: RSX 9.6 ms a picture without antialiasing, 16.8 with MLAA now; SPU 21.5 ms (most 30.9). The game fell to about 15 pictures a second, half its speed.
- Cause (from that log; test 38 has a fix): the game calls draw-done twice a picture (3 fences a picture), and `TWIN_LAG` counts draw-dones. So the RSX may be only one picture behind, and it waits for the SPU at each picture. MLAA alone also breaks the limit: 2 x 16.8 is over 33.3 ms.

### L2 and R2

- The letters L and R of the Box screen (menu 0x93, sheet `MENU_037`) are parts of a texture that `gx/icons.c` did not know. Its places are in the table now. The other sheets with these letters (`menu_029`, `047`, `048`, `061`) were there already.

### Import a Pokemon

- `game/import.c`: the last row of the SELECT menu lists `USRDIR/pkm` (`.pk3`, `.ck3`, `.xk3`; the port makes the folder). A legal Pokemon takes the place of Box 1, slot 1, in memory. The game keeps it once the player saves.
- Refused: with no game loaded, while the Box screen is open (it holds copies; `fixes.txt` sets `ps3_box_screen` in `pcBoxOpen`), eggs (Colosseum has none), and Shadow Pokemon that are not purified (the save has a table of these that a file does not bring along).
- `game/legal*.c` is PKHeX's check of Generation 3 in C: encounters, PID and IV methods, moves, names, trainer IDs, ribbons, leftover bytes. It fills the game's own record (0x138 bytes).
- `game/legal_data.c` is made by `tools/legal_data` (.NET, needs PKHeX's source, commit 3937423). 1.7 MB of source, 0.6 MB in memory. It has PKHeX's word filter too.
- PKHeX is GPLv3. The port's files are GPL-2.0-or-later, so a build with this part is GPLv3.
- Checked on the PC against PKHeX.Core itself: the 25 Generation 3 files of its tests (the 3 legal eggs are refused, as wanted), and about 141,000 random Pokemon, about 48,000 of them legal. No difference, and the records are equal too.
- Checked in RPCS3 (log `build/rpcs3-test37.log`): the presets, "Custom" after a change, the file page, "Load your game first.", and 22 files with a new game: the answers are the ones of the PC, 0 dropped draws.
- Not seen yet: L2 and R2 on the Box screen, the imported Pokemon in the box, a save with it, the refusal while the Box screen is open. The 60 frames were not run in RPCS3 with this build.

## Test 32, battle models for the people (package md5 e5c7da839f98c2df07b3cc88fe67fc6a, TOC 004050e8)

Not run on the console or in RPCS3. Package: `ps3/build/colosseum-test32.pkg` (its ELF: `colosseum-test32.elf`). It is test 31 with the battle models of 67 more field models. It has no 60 frames work. Built in the Docker volume `pkmn-ps3-rui`.

- `game/models.c` does for all what test 31 did for Rui. `game/twins.h` lists the 68 models and which field joints each battle joint follows. A program made that table from the models. Rui keeps her table made by hand.
- A battle model comes from its own `pkx_*.fsys`, the first time its person is on a map. It stays in memory: 12 MB if all are read.
- The arena went from 24 to 28 MB. A person with a battle model takes 32 to 73 KB of joints and meshes, 17 to 41 before.
- Left out: Es Cade (`sityo`), because his battle model is Evice. Characters with no battle model of the same look keep the field model.
- Checked on the PC with the game's own HSD code (qemu-ppc): all 68 load, all poses of all field animations equal the ones of the pictures compared side by side. Rui's poses and outfits are as in test 31.
- Known fault: Dr. Ein's knee can show through his coat.
- Log: "models: NAME is on the field". Not wanted: "cannot be read", "the field model of NAME has N joints".
- To look at: frame rate and load time in places with many people, Wes, the Colosseums.
- Fault seen on the console (Matt, 2026-12-26): Wes stands too high on the "continue from here?" screen, also in test 34. FIXED in `game/models.c`, in tests 35 and 36. The menu aims its camera at a joint that `GSmodelCenterNull` adds with the flags of the last joint. That was the battle model's root, whose flag says that its matrix is set by hand, so the camera aimed at the floor. An empty joint with the old flags now ends the list. Checked on the PC for all 68 models: the added joint gets its place, no pose changes.

## Test 36, without the 60 frames work (package md5 d124e878ab3d3cdffff6e2517d1285c4, TOC 00405138)

Result: not run on the console yet, not run in RPCS3. Package: `ps3/build/colosseum-test36.pkg` (its ELF: `colosseum-test36.elf`).

- Matt's decision (2026-12-26): 30 pictures a second are enough. The in-between pictures, the option "Frames a second", `game/tasks.c` and its "tasks per mille" log line are out. `gx/` is as in `3dd9d38`, but for a hash for check builds in `gx/fifo.c`.
- The removed work of tests 30 and 33 to 35 was never committed. The draft of its last state (test 35) is in `ps3/drafts/60fps/`: a patch for the source of test 36, and notes. Matt may bring it back with limits (720p, weaker antialiasing).
- Still in: the battle models with the fix for Wes on the "continue from here?" screen, the outfit option, the 28 MB arena, and the cheaper 2D record of test 30 (`game/record.c`).
- Function comparison with test 32: only `game/models.c` (the Wes fix) and the 2D record differ.

## Test 35, lost flips fixed (package md5 c9c993947cd7b820f0f6b64a5e711307, TOC 004155b0)

Result on the console (2026-12-26, 1080p, log `ps3/build/test35.log`): no freeze, no lost flip, clean exit. The Pokemon Center held 60 with MLAA now (6 to 13 ms of RSX a picture). Battles did not: 17 to 24 ms with MLAA now, 16 to 18 without antialiasing, so they stayed at 30 or changed between 30 and 60. The town outside needed 18 ms. Heavy attacks (Psychic) fell to 21 for a second, map loads to 18. Not run in RPCS3. Package: `ps3/build/colosseum-test35.pkg` (its ELF: `colosseum-test35.elf`). It is test 34 plus two fixes. A function comparison with test 34 shows only these.

- The freeze of test 34: in `gx/rsxdev_cell.c` the RSX waits until the last flip is on the screen before the next one, with every option.
- If a flip is still lost, the port corrects the count after 50 ms with an idle RSX and goes on. Log: "none pending: count corrected". Not wanted, but no freeze.
- Wes on the "continue from here?" screen (`game/models.c`, see test 32).
- To look at: the option at 60 on the field, in places with many people and in a battle; "twin: RSX N us a picture" under 16000.

## Test 34, in-between pictures and battle models (package md5 08db5c2810b41c4cafec28d478f2b33e, TOC 00415590)

Result on the console (2026-12-26, log `ps3/build/test34.log`): froze about 2 s after the in-between pictures began, on the field, at 60 pictures a second. The battle models loaded. Cause: the RSX ran a flip before the last one was on the screen. The console then shows and counts only one, so the port waits for good for flips that never come (3389 queued, 3386 done, RSX idle). Test 33 has the same fault. Duskdega has the fix: `gcmSetWaitFlip` before each `gcmSetFlip`, and a corrected count when the RSX is idle. Test 35 has it.

Package: `ps3/build/colosseum-test34.pkg` (its ELF: `colosseum-test34.elf`). It is test 33 plus the battle models of tests 31 and 32, built from the whole tree in the volume `pkmn-ps3`.

- Function comparison: against test 33 only the code of `game/models.c`, the menu and the arena size differ; against test 32 only the 60 frames work.
- Not run in RPCS3: Matt tests it on the console. The two parts never ran together before.
- To look at: places with many people with the option at 60. The models give the RSX and the SPUs more work, so the log can say "too slow" or "too many draws" there. Both only drop the in-between pictures.

## Test 33, in-between pictures (package md5 7ddff255538bc641fcf356e199098397, TOC 00405380)

Result: not run on the console yet. Package: `ps3/build/colosseum-test33.pkg` (its ELF: `colosseum-test33.elf`). It is test 30 with a new way for the option "Frames a second: 60". It does not have the battle models of tests 31 and 32: the build copy leaves out `game/models.c`, `game/twins.h`, the outfit option and the 28 MB arena.

- The way is Duskdega's: the game stays at 30, and between two pictures the port shows one that it makes from both. `gx/backend.c` records the RSX commands of a picture (`twin_...`), an SPU writes a second list with the constants halfway (`gx/twinspu.c`), and the RSX runs both lists at full resolution.
- It works where the game asks for 30 (battles, field). Scenes that ask for 60 themselves (title, menus) run as before.
- A model part has a name (its DObj, `fixes.txt`), so the SPU finds it again in the last picture. Menus, text, sprites and effects that sample the screen stay as in the new picture.
- A camera move of over 80 units or 20 degrees is a cut: the new picture shows twice. Seen in RPCS3: moves up to 65 units and 15 degrees, cuts from 135 units or from 27 degrees.
- The picture shows about one picture later than with 30.
- If the RSX needs more than 16 ms for a picture (`twin_limit_us`), there is none in between until it is faster again. Then the option has no effect. 720p or no antialiasing help.
- While the option is on, "MLAA" works as "MLAA now", and antialiasing has two SPUs in place of three.
- If the SPU fails, the last picture shows again. If it stops, the feature goes off.
- Log, every 150 pictures: "twin: N pictures, N with one in between; without: ..." gives the reason for each one left out. "twin: RSX N us a picture" is the number to look at: under 16000 is enough. Not wanted: "in-between picture failed", "too slow", "broken".
- RPCS3: a full battle without antialiasing and with "MLAA now", and the first story scene. 136 to 150 of 150 pictures get one in between, 0 fail. Models, menus, cuts, Quick Attack and Psychic look right. A forced SPU error recovers.
- RPCS3 cannot show the speed of the RSX and the SPUs. Only the console can. Double battles are not tested with this option.
- Open: RPCS3 itself crashed once at the start of the first story scene (in its software graphics driver), and one picture was black once after a switch to 60 in a scene. Neither came back, and the causes are not known.
- Open, not from this work: MSAA shows a dark band and dotted lines on the ground in RPCS3, also with the option at 30.

## Test 31, Rui (package md5 dfe7d414dc31932c58f5beea874f071a, TOC 004050c8)

Result on the console (2026-12-26, 1080p, 16:9, MLAA now): 272 s, no freeze, 0 dropped draws, clean exit, 30 pictures a second in both places. The outfit was changed 7 times on the field. Log: `ps3/build/test31.log`. No battle in this run, so the outfit in battle is not tested. Matt says that she looks right. Not run in RPCS3. Package: `ps3/build/colosseum-test31-rui.pkg` (its ELF: `colosseum-test31-rui.elf`). It is test 29 with Rui's detailed model on the field and the option "Rui's outfit". It has no 60 frames work. Built in the Docker volume `pkmn-ps3-rui`.

- Field Rui has 849 triangles and 32 joints, the detailed one (`hizuki_a1`) 1870 and 57. `game/models.c` adds the detailed joint tree as the last child of the field model's root. The game moves the field joints; the detailed joints follow them (table `follow`). Fingers and some hair stay as in the file.
- Outfits: `people_archive.fsys` kept the Japanese models, `M1_out.fsys` has the worldwide ones. `hizuki_a1` has the same layout in both: 2750 words differ, so the option works at once on the field. The battle model is the worldwide `hizuki_a1` behind a header of 0x40 bytes, so it gets the outfit too, when it loads.
- The scene where she joins: `hizuki_a1` and the model with the sack (`hizuki_b2`) get the outfit when they load. Rui on the bike (world map) does not change (1.0-fix5 does that).
- Checked on the PC with the game's own HSD code (qemu-ppc): 47 field animations, 8 poses each, both models drawn side by side; the lowest point differs by at most 0.34 units (she is 16 high). Each outfit compared with its file: 0 bytes wrong.
- Log: "models: Rui's outfits read, 2750 words differ", "models: Rui has her detailed model". Not wanted: "cannot be read", "field model has N joints".

## Test 30 (package md5 11b6c6b018f3b82081b28fbb7405107a, TOC 00404fa8)

Result on the console (2026-12-26, 1080p, 16:9, MLAA now): 630 s, no freeze, 0 dropped draws, clean exit. 60 does not work in battles: they stay at 30. The one place outside a battle (a Pokemon Center) ran at 53 on average. Log: `ps3/build/test30.log`. Package: `ps3/build/colosseum-test30.pkg` (its ELF: `colosseum-test30.elf`). It is test 29 with the option "Frames a second" (30 or 60, 30 at the start) and a cheaper 2D record.

- The game plays its 2D record four times a picture, and each item shows in one of the four at most. `game/record.c` leaves out the vertices of an item that a pass does not draw. It is on with 30 and with 60.
- Same picture: a check build (`-DRECORD_CHECK -DGX_PIPE_HASH`) played the record in both ways and compared the bytes for the GP in RPCS3. Equal at the title, top menu, VS screen, choice of Pokemon, battle command menu and an attack. Its "unstable" count is not a fault: the game's own plays differ there in texture memory slots and in the port's mark for the end of the 3D.
- Cost in RPCS3, command menu: the record goes from 38 to 25 percent of the main thread, so the thread has about 17 percent less work (about 180 samples a side). On the console that would be near 16 ms a picture, and 60 pictures allow 16.7.
- Battle with 60, time of a picture on the main thread: 15.2 ms of work (18.9 in the slow seconds) and then 8.5 ms of wait for the end of the draws, about 24 ms together. The limit is 16.7. In test 20 the wait was 5.5 ms with MLAA now at 1080p, 1.3 at 720p and 0.7 at 1080p without antialiasing.
- Not tested: double battles, and 60 in battles at 720p or without antialiasing. The package itself did not run in RPCS3, only the check build of the same source, without the test 29 font.
- Log: "heartbeat N: tasks per mille" gives the main thread's share of each game task.
- Built from zero. Against test 29's ELF, only the functions of this work differ. `tools/cc.py` refuses `gs_gfx_layer_exact_800D7230.c` ("a store to the write-gather pipe"): its check reads the text from before the replacement. Its object is the one of 2026-12-23, as in all tests.

## Test 29 (package md5 3ea6af084768171e99f15fad14d75517, TOC 00404ed0)

Result on the console (2026-12-26): the menu shows in Rodin at 1080p, 16:9 and MLAA NOW, and looks right (picture from Matt). Not confirmed: the menu with MSAA 2X. Package: `ps3/build/colosseum-test29.pkg` (its ELF: `colosseum-test29.elf`). It is test 28 with the console's own font in the SELECT menu.

- `pad/font_cell.c` reads Rodin (`/dev_flash/data/font/SCE-PS3-RD-R-LATIN.TTF`, then three other Latin fonts) with FreeType from the portlibs. If none can be read, the menu uses its old letters.
- The menu is drawn at the display's own resolution. Its two pictures are in main memory (9 MB at 1080p, taken when the menu first opens) and the RSX reads them there. The menu uses no video memory now.
- Log, when the menu first opens: "rsxdev: the menu takes N KB of main memory", then "font: <file>, ... 95 letters". "cannot be read" or "is not a font" names a font that failed.
- Checked on the PC at the three scales with Arial and Verdana in place of Rodin, and with no font (ASan, UBSan). Not run in RPCS3: its image has no PS3 fonts, and the 60 frames work was using it.
- Compared with test 28's ELF: the 8403 functions compared have the same opcodes, only the menu and its drawing differ. The game's data is placed as in test 28.
- It was built without the uncommitted work on 60 frames, in the Docker volume `pkmn-ps3-t29`.

## Test 28 (package md5 215564683ffb1d517cd572653dd1e633, TOC 0036d7f0)

Result on the console (2026-12-26): a story save works (Matt). Four city trips ran at 30-60 pictures a second, one of them with the video memory full: each time one old copy went, and the game went on. Not confirmed yet: Confusion without the black square. Package: `ps3/build/colosseum-test28.pkg` (its ELF: `colosseum-test28.elf`). It is test 27 with "system storage" in place of the memory card.

- `game/storage.c` changes each message when it opens: "Memory Card in Slot A" becomes "system storage", a "Memory Card" alone becomes "storage". The disc image does not change. A text cannot grow, so the short word is needed where the message has no "in Slot A".
- Lines are broken again where the old words went over a line's end.
- Checked on the PC with all 100 messages of the disc that name the card (ASan, UBSan): none grows, no line is longer than before or than 38 letters, a second pass changes nothing. How they look in the game's font is not checked.
- The messages about an SD card stay: they are for the developers.
- It was built without the uncommitted work on 60 frames (`game/tasks.c`, the FRAMES A SECOND option).

## Test 27 (package md5 e9dbf2567d4c8f201c18977948d17ce4, TOC 0036d7a0)

Result: see test 28, which has it. Package: `ps3/build/colosseum-test27.pkg`. It is test 26 with a fix for full video memory.

- Bug 19, found by Matt in the story mode with test 25: the second trip between two cities ran at 2-3 pictures a second, and Confusion showed a black square at 4-5. The log has "no local memory for 8294400 bytes": a full-screen copy at 1080p did not fit.
- Cause: the port kept each EFB copy until the size or antialiasing changed, or until its 512 texture entries were full. The game copies to new addresses in each menu and battle. MSAA 2X takes 41 MB more, so it fills up sooner.
- Each failure freed all the other textures and tried again, for each picture. The effect then sampled black.
- Fix (`tex_alloc`): when the memory is full, copies that no draw used for 900 frames go first, the oldest first. Then the other textures, then newer copies that this frame does not use. After a failure, requests of that size wait 60 frames.
- Log: "backend: memory full: N EFB copies freed, K KB". Not wanted: "no local memory" again and again.
- Risk: a copy that the game still wants, but did not draw for 900 frames, is lost. A background in a menu would then be wrong.

Test 25 on the console (2026-12-26): MSAA 2X and MLAA NOW changed many times, no freeze. The log proves the cause: up to 419 KB behind the MSAA picture was written, and the heap's headers stayed good.

## Test 26 (package md5 7045b0fa0b06e150f1b5a5d2c4247450, TOC 0035d770)

Result: see test 28, which has it. Package: `ps3/build/colosseum-test26.pkg`. It is test 25 with the black buttons.

- Matt likes the first icons better: black buttons with a colored symbol, drawn by `gx/icons.c`. The Kenney shapes of test 24 are out.
- Checked on the PC: all 15 real sheets are found and painted (ASan, UBSan).
- The same icons ran in RPCS3 before test 24: the name screen, the messages and the BUTTON ICONS option.

## Test 25 (package md5 cabfd3826eea866d1b137d45302daefd, TOC 0035d6b0)

Result on the console (2026-12-26): no freeze, and the cause is proven (see test 27). Package: `ps3/build/colosseum-test25.pkg`. It is test 24 with a possible fix for the freeze after MSAA 2X.

- Log of the freeze (2026-12-26, `build/udp.log`): OFF, MLAA NOW, MSAA 2X, MLAA NOW. The first three MSAA pictures took about 3.6 ms each. About 2 s after the change back, with the memory card file just opened, the GP thread stopped in "draw: programs and textures", after the hash of a new texture. The RSX was idle.
- Cause: PSL1GHT keeps the headers of the RSX heap in the RSX's memory. The MSAA colours had exactly 1188 lines, and a tile's lines are in blocks. What the RSX writes behind the last line damages the next header, and `rsxMemalign` loops forever.
- Against it: on 2026-12-24 MSAA 2X ran for more than a minute in a battle.
- Change: the MSAA colours have the lines of the depths (1296 at 1080p, 1.7 MB more).
- Log, `vram:` lines: a check of the heap's headers before and after a change of size or antialiasing and before the next 40 allocations; each of these allocations; and, when MSAA goes off, how many words behind the picture changed.
- How to read it: "words changed" above 0 proves that the RSX writes behind the picture. 0 words, or a DAMAGED block with this package, means another cause. The heartbeat says "RSX memory: allocate" if the thread stops there.

## Test 24 (package md5 e19d865143952a364b27690e94a88151, TOC 0035d628, entry 0005da10)

Result: not run on the console yet. Package: `ps3/build/colosseum-test24.pkg`. It is test 23 with PlayStation buttons in place of the GameCube's.

- Map: Cross is A, Square is B, Circle is X, Triangle is Y, L2/R2 are L/R, the right stick is C.
- The icons are parts of 15 menu sheets. `gx/icons.c` paints over them when a sheet is decoded; it knows a sheet by its format, size and hash. The disc image does not change. The shapes are from "Input Prompts" by Kenney (CC0).
- Four messages name a button. `game/buttons.c` changes the letter to a button glyph when the message opens.
- SELECT menu: BUTTON ICONS, PLAYSTATION (default) or GAMECUBE. The change shows at once.
- The Game Boy buttons, the POWER button and the picture of the GameCube pad on OPTIONS stay (the pad until test 49).
- Checked on the PC: all 15 real sheets are found and painted (ASan, UBSan).
- Checked in RPCS3 with the package's own EBOOT (640x480), 0 dropped draws: the top menu, Battle Now, the Pokemon choice (L2, R2, Triangle, Circle) and a battle to its FIGHT and PKMN menus (log `build/rpcs3-test24-battle.log`). These battle menus show no button icons.
- Checked in RPCS3 only with an earlier drawing of the icons: the name screen, the messages and the option.
- Not seen in the game: the other sheets, the fight sheet with its button icons (menu_048), and the icons at 1080p, 16:9 and 2X HUD.

## Test 23 (package md5 87a3a5491dcbd871d4ef0840e7877094, TOC 0035d3d0, entry 0005bff0)

Result: not run on the console yet. Package: `ps3/build/colosseum-test23.pkg`. It is test 22 with a fix from the story mode and log lines for a freeze.

- Bug 18, a black bar behind the hero on the "Your name?" screen, FIXED: menus draw a model off-screen in RGBA6 and copy it with its alpha. The new surface of a buffer swap had alpha 1, so the box around the model was black. On the GameCube the alpha after a change from RGB8 to RGBA6 is the low six bits of blue: 0 for black. `efb_copy` clears with that now. An EFB without alpha gives alpha 1 in each copy, as before.
- It did not come from antialiasing: OFF, MLAA and MLAA NOW had it. MSAA 2X does not swap, so it had only a thin dark line at the right edge of the box. That line is gone too.
- OPEN: the change to MSAA 2X on that screen freezes the console. RPCS3 does not show it. The log has the RSX's time for each step (`msaa:` lines) of the first three pictures after the change, and of three more after each picture above 0.5 s. A line that ends in "..." without its time is the step that did not end.
- Possible cause, not proven: the F-Zero port's open fault, 3 s for each picture when MSAA 2X is on at the start.
- Checked in RPCS3 with the package's own EBOOT, 0 dropped draws: title, top menu and the name screen with all four options (1920x1080, 16:9, 2X HUD, log `build/rpcs3-test23-name.log`); the Battle Now menus, the VS screen, the ball transition and a battle to its first turn (1280x720, MLAA, log `build/rpcs3-test23-battle.log`). They look as in test 22.
- The console keeps the same log in `USRDIR/log.txt`. The next start of the game overwrites it: copy it first.

## Test 22 (package md5 46932a19c09f953a9ae6d5c9cad04954, TOC 0035d360, entry 0005bd08)

Result on the console (2026-12-25): Matt says "pretty good" and "success". No details and no log, so the frame rates are not known. Package: `ps3/build/colosseum-test22.pkg`. It is test 21 with the faults and the performance work below.

Faults:

- 16:9 (`game/screen.c`): menu backgrounds, backdrops, title bars and full-screen pictures fill the wide screen. The title's characters stand at its sides.
- 16:9 reflections: the environment map no longer takes the screen's shape.
- Thin lines where parts of a translucent panel meet above 640x480: a picture at its own size stays half a texel inside its part of the texture.
- TEV compare stages, two-compare alpha tests and the constant destination alpha are drawn (`gx/tevgen.c`, `gx/fpgen.c`, `gx/backend.c`). `gfxSetDstAlpha` passed one of its two arguments: `fixes.txt` gives both.
- 3D sounds have the left/right delay of the GameCube, 0 to 32 samples (`audio/dsp.c`).
- Japanese strings are Shift-JIS, as on the disc (bug 17).

Performance:

- Model lists: the vertex SPU converts them, and the RSX copies the result to its memory. The PPE did it before.
- Distortion effect (`game/capture.c`): all effects of a frame share one picture of the scene, and the main thread no longer waits for it.

Checked on the PC: compare stages, alpha tests and destination alpha against a GX model (300,000 cases, no difference); the sound delay; the strings against `main.dol`.

Checked in RPCS3 (0 dropped draws):

- Builds of the same code with debug logs, 1280x720 and 16:9: title, menus, VS screen, Pokemon choice, transition, a battle, the distortion of Psychic, a Pokemon change (PKMN, SHIFT). The pictures look right.
- Check build, 1920x1080, 16:9, sharp 2X HUD, to the start of a battle: 24100 cached model lists, 100000 SPU draws and 100000 TEV setups against the PPE, 0 differ.
- The package's own EBOOT, same settings: title to top menu.
- Links: `.got` 0x31d8 bytes, 0 r2off stubs. Widths of the new code read by hand: no mismatch.

Not checked before the console test: the environment map (it never ran), the sound of the delay, speed.

RPCS3 only: the PKMN menu in battle can have a black or an old background the first time. RPCS3 compiles programs in the background and does not draw with a program that is not ready; this picture is taken only once. The second time it is right. Not a fault of the port.

## Test 21 (package md5 3eb2a51c007340ebcba8288671e42959, TOC 0035d070, entry 00057170)

Result: not run on the console alone; test 22 includes it. Package: `ps3/build/colosseum-test21.pkg`. It is test 20 with faster Battle Now menus.

- Cause: `winSpriteDraw` sets the sprites' camera twice for each item with a draw callback, hidden items too: about 720 times a picture on the Pokemon choice. The game plays the recorded commands four times a picture.
- Fix (`game/sprites.c`, through `--wrap`): a camera that nothing used is replaced by the next one. The recorded words of 64 cameras are kept, so that they are not computed again. `src` is unchanged.
- The heartbeat's "main per mille" line ends with "sprite cameras: N, M not used".

| GX commands a picture | Test 20 (console) | Test 21 (RPCS3) |
|---|---|---|
| Battle Now, first menu (138 draws) | 7620 | 5755 |
| VS screen (83 draws) | 41200 | 5350 |
| Pokemon choice (224 to 236 draws, by the team) | 34500 | 11900 |

RPCS3, the package's own EBOOT at 640x480: title, top menu, the Battle Now menus, VS screen, Pokemon choice and its question, the transition and a battle look as before. 0 dropped draws. Speed is not measured there. Links: `.got` 0x31d0 bytes, 0 r2off stubs. Widths of the new file read by hand: no mismatch.

## Test 20 (package md5 0d121f8c7b0f1be619f6862c99556220, TOC 0035cff0, entry 00056e58)

Result: Matt says the picture looks right. Log `ps3/build/test20.log`: a battle at 1920x1080, 16:9, MLAA NOW and 16X runs at 30 frames/s, its normal speed. No freeze, 0 dropped draws. Package: `ps3/build/colosseum-test20.pkg`.

Three parts of the F-Zero port's speed work:

- Tiled memory with compressed depths (`dev_target_alloc` in `gx/rsxdev_cell.c`).
- Short fragment programs (`gx/tevgen.c`, `gx/fpgen.c`). Host test, 60000 random TEV setups: 48.4 to 9.8 instructions and 12 to 2.8 registers on average, same colours within 0.02.
- Buffer swap: the EFB becomes the finished picture (`efb_copy` in `gx/backend.c`). A picture of the screen's size and shape also goes to the screen itself. Not with MSAA 2X; with the options menu open the screen gets a copy.

| 1920x1080, 16:9, MLAA NOW, 16X | Test 19 | Test 20 |
|---|---|---|
| Battle, frames/s | 14 to 21 | 29 to 31 |
| Battle, RSX wait a picture | 24 to 44 ms | 2 to 17 ms |

- The Battle Now menu with 228 draws a picture (heartbeats 88 to 134) runs at 40 to 48 frames/s at 640x480 and 30 to 34 at 1920x1080. The RSX waits are 1 to 2 ms there: the main thread needs about 16 ms a picture. See test 21.
- Not run in RPCS3: Matt had it on the console first. MSAA 2X in the same battle: 29 to 30 frames/s. The way back to the XMB works: the RSX stops idle and the program exits.

## Test 19 (package md5 ecd4365ad8381438e31aeafaa4e46706, TOC 0035cc48, entry 00052cb8)

Result: the options work, no freeze, 0 dropped draws, but 1920x1080 is slow: 15 to 20 frames/s in a battle, 26 to 32 ms of RSX wait a picture. At 640x480 the battle runs at 30. The speed work of the F-Zero port was missing: see test 20. Package: `ps3/build/colosseum-test19.pkg`.

It is test 18 with the fix for bug 16 and the picture options below, brought over from the F-Zero GX port.

### Picture options

SELECT opens a menu over the game (GameCube pad: Z + START). The game goes on, but gets no buttons. The settings are saved in `USRDIR/options.txt`. The defaults give the picture of test 18.

| Option | Values | How it works |
|---|---|---|
| RESOLUTION | 640X480, 1280X720, 1920X1080 | The EFB, the copies of it and the display copies have more pixels (`efb_sizes` in `gx/backend.c`). A size that does not fit in memory falls back to 640x480. |
| WIDESCREEN | OFF, ON | 16:9. The 3D shows more at the sides. Menus and movies stay 4:3 in the middle (`game/screen.c`). |
| MENUS AND TEXT | ORIGINAL, 2X SMOOTH, 2X SHARP | Needs 1920x1080 and 16:9. Each dot of the game's menus is exactly 2x2 pixels, so they are 11% smaller. SHARP has no filter. |
| ANTIALIASING | OFF, MLAA, MSAA 2X, MLAA NOW | MLAA: three SPUs smooth the 3D while the RSX goes on; the 3D is one picture later. MLAA NOW: no delay, the RSX waits for them. MSAA 2X: two samples a pixel, double EFB memory. |
| ANISOTROPIC | OFF, 2X, 4X, 8X, 16X | On textures with mipmaps only. |

- The game code asks for these through `--wrap` (`SCREEN` in the Makefile) and three lines in `fixes.txt`. `src` is unchanged.
- The game's order is kept: an option takes effect between two pictures, through a FIFO opcode of the port (`gp_post_screen`).
- MSAA 2X starts after 120 pictures. In the F-Zero port a picture took 3 s when it was on from the start.
- The log has "option:" lines, "backend: the EFB is", and every 600 pictures "smooth:" with the time of MLAA.
- MLAA takes 10 MB of main memory at its first use.
- SPUs: sound, vertices, textures and three for MLAA. All six are in use.

### Known limits of 16:9

Test 22 changes the first four of test 19 (see there). What stays:

- Fades with a shape (the wipes of `fadeEffectFunc...`) are drawn with an orthographic camera and look 33% wider.
- Pictures of the screen itself (blur, the world map's overlay) fill the width. This is correct.

### Faults found in RPCS3 and fixed before this test

- Icons that wait outside the 4:3 picture showed at the sides (VS screen). Flat pictures are now cut there (`cut` in `game/screen.c`).
- The battle floor was black in 16:9. This floor's shadow texture is 640x480 (`floor.c`), so its camera was taken for the scene's. `HSD_ShadowStartRender` is wrapped now.

### RPCS3 runs of test 19, 2026-12-24

The package's own EBOOT ran, not a check build.

- Default options: logos, title, memory card, top menu and the Battle Now menus look as in test 18.
- 16:9 at 640x480: VS screen, choice of Pokemon, transition, stadium, battle with floor and shadows.
- 16:9 at 1920x1080 with 2X SMOOTH and 2X SHARP: the name menu and a full turn (Overheat, Surf). The menus' area is exactly 960 lines high.
- All options were changed many times in a running battle, also with MLAA and MSAA on. No hang, 0 dropped draws.
- Not proven there: that MLAA and MSAA 2X smooth the picture (RPCS3 does not show it), any speed, the distortion effect, a story scene, double battles, a movie to its end in the story (`openingdemo.thp` played, but too slowly to wait for).
- Under load RPCS3 gets key presses seconds late or not at all. Hold a key for about 9 s.

### Performance, not done yet

- Nothing is left from the list of test 19. Model lists and the distortion effect: see test 22.

### OS call audit for the story, 2026-12-24

Read by hand: what each port function does, against its callers and retail. It does not prove that the story runs: no story scene after the first was run.

- Memory card: the save, load, delete and create steps of `memcard.c` agree with `sdk/card.c` (results, struct layout, 64-bit serial number). A story save works on the console (test 28).
- Threads, mutexes, messages, alarms, heaps, interrupts, time, disc, ARAM, pad, REL modules: no fault. The game's own struct sizes for `OSThread`, `OSAlarm`, `OSMutex` and `OSMessageQueue` fit.
- Game Boy Advance link: works with a PSP over Wi-Fi since test 55 (`game/gba.c`). Without a PSP the port has no Game Boy Advance on it.
- `memcpy`: retail also copies overlapping memory upward, newlib does not. No caller with a variable size was found that needs it.
- Plain `char`: used in two places, where the sign has no effect.
- GCC traps: 56 in game code. 55 are on paths that read address 0, where the GameCube stops too. One is a division by a table sum (`std087_sequenceUnk87`).
- Not drawn as on the GameCube (picture only, no stop): indirect texturing other than the warp of bug 16. The game has no other kind; the log names it if one comes.

### GameCube address audit, 2026-12-24

All checks compare the linked test 16 ELF with the disc. No other fault like bug 13.

- Data of main.dol: 2899 words look like data addresses. 2776 are moved. The 123 others are pictures, fonts and sound tables, and the 3 false ones in the scripts. The 5658 function pointers all name the right function.
- Code: no data address of the GameCube is built into the code. The low-memory and pointer range checks are already in `fixes.txt`.
- Modules (REL): all 168 on the disc, not only the 25 that the decompilation has. Every main.dol function that they name has a native one. Their 338 prolog and epilog functions were run in a copy of the interpreter of `game/rel.c`: no unknown instruction, no store outside a game variable.
- Script files on the disc: 175, no address of main.dol.
- Constant data accesses in the code: 8483, none reads data that the link left out.
- Bug 17, no crash, FIXED in test 22: about 80 short Japanese strings (`lbl_8047BB14` and on) were UTF-8 here and are Shift-JIS on the disc. `-fexec-charset=CP932` corrects them, and also the 3 gs_vm strings that did not fit in their GameCube place.
- This audit sees only wrong addresses. It does not prove that all of the game runs.

### Argument audit, 2026-12-23 (in test 15)

Each finding was compared with the retail code from the disc image.

- Bug 9, crash, FIXED: `fightTimerAllStart` and `fightTimerCommandStart` start the timer thread with no argument. The GameCube still has the timer's address in r5. Here the thread wrote through garbage. It happens only in battles with a time limit.
- Bug 10, wrong behaviour, FIXED: scripts call `cameraReturn`, `std170_cameraFocusOnCharacter` and `std177_characterMoveToCharacter` with a float before an integer, but `src` declares the integer first. The integer always arrived as 0. The other natives keep the argument position rule.
- Bug 11, small, FIXED: `GSgfxSetViewportJitter` leaves the field number in r3. `GXSetViewportJitter` reads r9 here.
- Method 1, direct calls: register liveness on the machine code of all 9163 functions, port and libraries included. It lists each argument register that a function reads and its caller did not set. After the review only bug 11 was real. The others: the function ignores the value, or the path is not possible.
- Method 2, calls through function pointers: the 323 calls and the 6441 function pointers in the data were compared with what each function reads. No other fault.
- Method 3, by hand: functions with variable arguments, thread arguments (bug 9), and script natives by their type table (bug 10). Methods 1 and 2 cannot see these.
- Bug 12, the game waits forever at a movie, FIXED: found in RPCS3. MusyX drops all voices when the sound callback starts about 4 ms late, because the GameCube DSP has a time budget. The movie waits for its voice, so it never ends. In RPCS3 it occurred each time. The console did not show it, but a late thread could cause it. `salCtrlDsp` now gets 0 as the delay.
- Run in RPCS3 (2026-12-24): logos, title, main menu, Battle Now, single battle on Ultimate, choice of three Pokemon, battle start (bug 8), moves with effects, two fainted Pokemon and their change, Give in, result screen, Battle again. No crash. All the text was correct (bug 6). Not run: a battle with a time limit (bug 9), and the scripts of bug 10.

### How to run in RPCS3 (Docker)

- RPCS3 0.0.44 with firmware 4.93, Xvfb and lavapipe. It draws 1-5 frames per second, so it finds logic errors and crashes only, not speed or RSX faults.
- Settings that matter: audio `Renderer: "Null"` (with no audio device the sound clock stops), `Shader Mode: Async Recompiler (multi-threaded)` (the default needs 7 GB), keys held for 1-2 s.
- Its GDB server (127.0.0.1:2345, `m<addr>,<len>`) reads the memory. The emulator stays paused after that.

### Width mismatch audit (4/8 and 2/4 bytes), 2026-12-23

- Fixed: `ferror` in `dvd/dvd.c` was a macro that read `FILE` at offset 12, not 16, so disc read errors went unseen.
- Fixed: newlib's `wcscpy` copies 4-byte characters. The game's have 2 bytes (`cardesavedata.c`), so it ran past the end. `game/gsmisc.c` has a 2-byte one.
- Fixed: `floorElevatorIsHeroInside` calls `PSVECScale(scale, src, dst)`, and the function got wrong pointers. `calls.txt` has it now.
- Checked, no fault: structs shared by the 4-byte and 8-byte pointer files, pointer sentinels in `HSD_TExp`, 64-bit reads and shifts in `src`.
- Scan of all game files for results and arguments with different widths in caller and function: only the two functions of bug 7 cut a real pointer. All 1312 small results from 32-bit functions were reviewed: only `wsCmd5A` and `wsCmdCC` cut a value that matters.
- Data-flow scan (where each dereferenced pointer comes from): no other cut pointer.
- Calls through function pointers (323): only `fadeDaemon` has an integer after a float. `tools/abicheck.py` does not see these calls. The number of arguments is checked too (argument audit).
- `tools/abicheck.py` cannot see this kind: it puts pointers and all integers up to 32 bits in one class.
- `tools/abicheck.py build` sees only game to game calls. For calls into the port, build the port files with `-fplugin-arg-ptr32-abi=` too. For calls with too few arguments, see bug 5.

### Not investigated

- `GSflagClear: Initialization has not finished` (3 times, before the first movie). The game continues.

## How to build

Container image `ps3dev-latest:latest`, Docker volume `pkmn-ps3` at `/w`. From `ps3/`, 30-60 s:

```sh
tar cf - -C .. --exclude=ps3/build --exclude=__pycache__ ps3 | MSYS_NO_PATHCONV=1 docker run --rm -i --name pkmn-make -v pkmn-ps3:/w -w /w/ps3 ps3dev-latest:latest sh -c 'tar xf - -C /w; timeout 100 make -j8 DEBUG=1 LOGFILE=1 build/colosseum.pkg >build/link.log 2>&1; echo "exit $?"; grep -E "error:|undefined ref|\*\*\*" build/link.log | cut -c1-300'
MSYS_NO_PATHCONV=1 docker run --rm -v pkmn-ps3:/w:ro -w /w/ps3/build ps3dev-latest:latest tar cf - colosseum.pkg colosseum.elf | tar xf - -C build
```

- Game objects do not depend on `tools/cc.py`, `fixes.txt` or `calls.txt`. After a change there, add `-W ../src/<source>.c` to `make` for each source, which rebuilds its object.
- Do not use `make -B`: it compiles everything (6-7 minutes).
- Before each test: `.got` < 0x10000, `ppu-nm | grep -c r2off` is 0, the log address is in `colosseum.strip.elf`, and the md5 of the copied package is the same as in the volume.

## How to read a test

- Listener: `python -u ps3/tools/debug/udplisten.py D:/Repos/Misc/pkmn-colosseum/ps3/build/udp.log` (UDP 18194, it appends). The last run starts at the last "colosseum: boot".
- First compare the TOC in the "segment callback" line with `.got` + 0x8000 of the ELF. An old package was tested twice by accident.
- `tools/debug/st.py` decodes the "main stopped" and "stack" lines from stdin. It reads `/tmp/d`, made with `ppu-objdump -d --no-show-raw-insn colosseum.elf` in the container.
- `tools/debug/place.py <elf>` checks the address of each game data symbol. `tools/debug/off.py` checks each "table + offset" use. Run both in the container, with the volume at `/w`.
