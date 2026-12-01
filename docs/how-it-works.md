# How it works

All addresses are RVAs (game address − 0x400000) for GTA VI PPSA38500 01.002.001.

## Why changing the output size alone doesn't work

The game picks its render sizes from the **display device's settings** (`device+0xe10/+0xe14`, i.e. `D+0x608/+0x60c` with `D = device+0x808`). It does not use the resolution globals that settings patches change.

About 116 render-size computations read that storage, either directly or through `D+0x410` (`S+0x1f8/+0x1fc`). Examples are the calls through `[0xb3d2150]` = `0x2afc120` and the function `0x2f2db00`.

With only the output patched, those targets stayed sized for 4K:
- **at 2/3 scale**, they were 2560×1440 while the scene drew 1706×960 into them. That is the 2/3 box in the top-left corner.
- **at scale 1.0**, they became 3840×2160. That is over the game's fixed 728 MB transient render budget, which is checked at `0x8530da7`, so the game crashed within seconds.

## Where the display size comes from

The device's display settings are chosen from the **video-out mode table**:
- The table is static, at `0xe3bd480`.
- Its entries are `{W, H, rate, 1, format}` × {1080p, 4K} × {SDR, HDR}.
- The static initializer `0x8504940` fills it from one read-only constant at `0x9aaacc0` = `{3840, 2160, 60, 1}`. That initializer is the constant's only reader.

## The patch

The payload is sent before launch. When the game starts, it freezes it once, early: after the code is mapped and before the transient heap exists. At that point the mode table is usually not filled yet. It then makes three patches.

| Site | Stock | Patched |
|---|---|---|
| `0x9aaacc0` (mode constant), plus `0xe3bd4ac` / `0xe3bd504` if already filled | `{3840,2160,60,1}` | `{2560,1440,60,1}` |
| `0x3f73db4` / `0x3f73dc9` / `0x3f73dd7`: loads of `device+0xe10/+0xe14` in CSettingsManager::ApplySettings (sites published by HSgod) | `mov eax/ecx, [rbx+0xe1x]` | `mov eax/ecx, 2560/1440; nop` |
| `0x62eadc0`: TAA2U::Update | dynamic scale (default 2/3) | `mov eax, 1.0f; mov [rdi+0x90], eax; mov [rdi+0x94], eax; ret` |

Every site's original bytes are checked before anything is written. If one differs, nothing is written.

## Console result (test build exp1440-f, round 3, same three patches)

```
exp 3: mode table 1440p, NATIVE scene 2560x1440 (output 2560x1440, mode table patched, scene scale 1.000, render memory stock 728 MB): applied
  at patch time: device ptr 0, mode list guard 0, mode table 4K entry 0x0, output W 0, setup W 0
  mode table: constant -> 2560x1440; filled entries patched: SDR no (not filled yet), HDR no (not filled yet)
  at 31 s: settings output 2560x1440, setup output 2560x1440, max render 2560x1440, render 2560x1440, post/UI 2560x1440, render heap pages=11648
    device display 2560x1440, mode table 4K SDR 2560x1440 HDR 2560x1440, TAA2U scale 1.0000/1.0000
  game ran 271 s (incl. 3-5 min of fast driving), then closed by hand
```

## Known issue: HUD and loading screen

One size pair still holds 3840×2160: the 2D **screen viewport size** at `0xe7bbaa4/0xe7bbaa8`.
- It's a static `.data` default with no writers.
- Six readers use it unconditionally, among them the screen viewport setup at `0x853eba0` and the device-reset path at `0x44a2e60`.

So the 2D viewport is 3840 wide on a 2560 surface:
- anything placed in pixels lands 2/3 size in the top-left (the loading screen);
- anything sized against the viewport comes out 1.5× too large (the HUD).

Setting that pair to 2560×1440 at launch is the planned fix. It is built and waiting for a console test.
