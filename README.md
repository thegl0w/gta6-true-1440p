# GTA VI True 1440p (PS5)

**Native 2560×1440 rendering for GTA VI on a jailbroken PS5.** The 3D scene renders at the full 2560×1440, with no upscaling. The stock game renders it at 2/3 of 4K (2560×1440) and upscales it to 3840×2160.

> **Beta (v0.3.0-beta, pre-release).** The native scene works and was stable in testing, the loading screen fills the screen, and **the HUD is now the right size**: the minimap, pause menu and map look as they do on a 4K output.

## Status

| | |
|---|---|
| Native 2560×1440 scene (scale 1.0) | ✅ console-verified: in game, stable, including fast driving, on the stock render memory |
| Loading screen | ✅ fixed in v0.2.0-beta (fills the screen), console-verified |
| HUD and menus at the right size | ✅ fixed in v0.3.0-beta; HUD, pause menu, map, loading screen and waypoints checked on the console |
| Frame generation | not included; a combined build with [LPZ Framegen](https://github.com/Lilpez/LPZ-Framegen) is planned |
| HDR | untested |

**Tested on:**
- GTA VI PPSA38500 **01.002.001**;
- PS5 firmware 13.60, video output 2160p (4K), HDR off.

On any other game version the payload changes nothing: it checks every original byte before writing.

The verification runs used the same patches inside test builds: exp1440-f for the scene, exp1440-h to -k for the loading-screen fix, and exp1440-am/-an for the HUD fix. This release build packages exactly those patches on their own. The test builds also applied some unrelated LPZ tweaks and diagnostics, which are not part of this release. The v0.3.0-beta release build itself was also run on the console: HUD right, and its log shows every patch applied.

## Use

1. Jailbreak and start an ELF loader (port 9021).
2. With **GTA VI closed**, send `true1440p.elf` to the loader. A "True 1440p: ready" notification appears.
3. Start GTA VI. You'll see "True 1440p: native 2560x1440 on".

The payload stays loaded until the console restarts and handles every launch of the game. The log is at `/data/true1440p/log.txt`.

**Don't combine it with other resolution patches.** That includes HSgod's FPS unlocker output resolution and LPZ Framegen's render-resolution option. If another patch has already changed the same code, this payload notices, writes nothing, and the game runs as the other patch set it.

**Performance.** 2560×1440 is the same number of scene pixels the stock game renders in its 4K mode. GPU load is about the same as stock, and the post-processing and UI passes are cheaper.

## How it works

The game never had a real 1440p mode. Earlier attempts changed the output size, and the game then either drew a 2/3-size box in the corner of the screen or crashed at full scale.

The reason is in how the game builds its display mode list. It builds it from **one read-only constant**: `{3840, 2160, 60 Hz}` at RVA `0x9aaacc0`. About **116 render-size calculations** read the display size straight from that device setting, not from the resolution variables that other patches change.

This payload changes that one entry to 2560×1440, so the game treats the display as a 1440p screen, the way it treats a 1080p TV. It also makes three smaller changes:
- it sets the output size to 2560×1440;
- it fixes the scene scale at 1.0;
- it makes the 2D screen viewports use 2560×1440. The game fills their size with the TV's real 3840×2160 at run time, which drew the loading screen 2/3 size in the top-left corner.

Every site is checked byte for byte before anything is written. See [docs/how-it-works.md](docs/how-it-works.md) for the addresses and the test log.

## Build

```
PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk ./build.sh      # -> build/true1440p.elf
```

## Credits

- **[LPZ Framegen](https://github.com/Lilpez/LPZ-Framegen)** by Lilpez: the launch-time patching this payload is built from (GPL-3.0), and the TAA2U fixed-scale patch.
- **[HSgod](https://github.com/HSgod/ps5-fpsunlocker-gta6)**: the published output-size sites. No code from that project is included.
- **foxhound** by DexNom (Xbox): its first patch changes the display mode size, which pointed to the mode table as the real source.
- Reverse engineering, testing and this release: thegl0w.

## License

GPL-3.0-or-later (see [LICENSE](LICENSE)). It's derived from LPZ Framegen, which is GPL-3.0.

Use at your own risk. The payload only changes the game's memory while it runs, never any files. Unofficial; not affiliated with Rockstar Games or Sony.
