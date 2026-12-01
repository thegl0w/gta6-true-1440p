# GTA VI True 1440p (PS5)

**Native 2560×1440 rendering for GTA VI on a jailbroken PS5.** The 3D scene renders at the full 2560×1440, with no upscaling. The stock game renders it at 2/3 of 4K (2560×1440) and upscales it to 3840×2160.

> **Alpha (v0.1.0-alpha).** The native scene is working and was stable in testing. The **HUD and menus are still too large**, and the **loading screen is drawn small in the top-left corner**. Both are known, the cause is found, and a fix is coming in the next release.

## Status

| | |
|---|---|
| Native 2560×1440 scene (scale 1.0) | ✅ console-verified: in game, stable, including fast driving, on the stock render memory |
| HUD / menus at the right size | ❌ oversized (fix identified, in testing) |
| Loading screen | ❌ small in the top-left corner (same fix) |
| Frame generation | not included; a combined build with [LPZ Framegen](https://github.com/Lilpez/LPZ-Framegen) is planned |
| HDR | untested |

**Tested on:**
- GTA VI PPSA38500 **01.002.001**;
- PS5 firmware 13.60, video output 2160p (4K), HDR off.

On any other game version the payload changes nothing: it checks every original byte before writing.

The verification run used the same patches inside a test build. This release build packages exactly those patches on their own. The test build also applied some unrelated LPZ tweaks, which are not part of this release.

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

This payload changes that one entry to 2560×1440, so the game treats the display as a 1440p screen, the way it treats a 1080p TV. It also makes two smaller changes:
- it sets the output size to 2560×1440;
- it fixes the scene scale at 1.0.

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
