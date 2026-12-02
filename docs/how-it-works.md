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

The payload is sent before launch. When the game starts, it freezes it once, early: after the code is mapped and before the transient heap exists. At that point the mode table is usually not filled yet. It then makes four patches.

| Site | Stock | Patched |
|---|---|---|
| `0x9aaacc0` (mode constant), plus `0xe3bd4ac` / `0xe3bd504` if already filled | `{3840,2160,60,1}` | `{2560,1440,60,1}` |
| `0x3f73db4` / `0x3f73dc9` / `0x3f73dd7`: loads of `device+0xe10/+0xe14` in CSettingsManager::ApplySettings (sites published by HSgod) | `mov eax/ecx, [rbx+0xe1x]` | `mov eax/ecx, 2560/1440; nop` |
| `0x62eadc0`: TAA2U::Update | dynamic scale (default 2/3) | `mov eax, 1.0f; mov [rdi+0x90], eax; mov [rdi+0x94], eax; ret` |
| 12 loads of the screen viewport size (v0.2.0-beta): `vmovsd` at `0x44a3343/3552/3768/397e/3b94/3daa` and `0x853ec26/ee73/f0c0/f30d/f55a/f7a7` | `[rip → 0xe7bbaa4]` (3840×2160 at run time) | `[rip → 0x9aaacc0]` (the patched mode constant, 2560×1440); only the rel32 changes |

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

## Loading screen fix (v0.2.0-beta)

The 2D **screen viewports** took their pixel window from a size pair at `0xe7bbaa4/0xe7bbaa8`. The game fills that pair with the TV's real 3840×2160 at run time, after the launch-time patch, through a pointer. So the 2D viewport was 3840 wide on a 2560 surface, and the loading screen was drawn 2/3 size in the top-left corner.

The pair's 12 unconditional readers (the viewport setup at `0x853eba0` and its siblings `0x853ee79/0x853f60c`, and the device-reset path at `0x44a2e60`) now load the patched mode constant instead. Console result (test build exp1440-h): `screen viewport window 0,0 2560x1440`, and the loading screen fills the screen.

## HUD fix (v0.3.0-beta)

**Problem.** The UI is authored in 4K pixels: the minimap element is 604×336. The game has no other UI size; even with the PS5 set to 1080p output it renders a 4K frame and the console scales it down. At 1440p the 15 UI roots took the screen size (2560×1440) from the default UI screen and from the root update, and the UI draws its layout units 1:1 as pixels. So the HUD came out 3840/2560 = 1.5× too large.

**Fix.** Keep the 4K design space and scale it to the screen with the UI's own render scale (root+0x108, which the renderer multiplies down the element tree):

| Site | Stock | Patched |
|---|---|---|
| `0x1963f30` / `0x1963f40`: default UI screen GetWidth / GetHeight | `mov eax, [post/UI W/H]` | `mov eax, 3840 / 2160; ret` |
| `0x1c8ac97` / `0x1c8acb2` / `0x1c8b12a` / `0x1c8b145`: post/UI size loads in the UI root update `0x1c8abc0` | `mov r13d/eax/r12d/eax, [0xcd4e260/4]` | `mov …, 3840 / 2160; nop` |
| `0x1c8a400`: root measure `0x1c8a3f0` (root vtable `0xa3cefa0` slot 40), stored to root+0x108 at `0x1c8a41d` | `vbroadcastss xmm0, [0x9c7a2dc]` (1.0) | `vbroadcastss xmm0, [0x9c7b9ec]` (the game's own 2/3 constant); only the rel32 changes |

The root measure resets the root's render scale on every layout pass. That is why writing the scale at run time never held, and why the change has to go into the measure itself.

**Console result** (test build exp1440-am, 4K layout + render scale 2/3): root 1's +0x108 = 0.6667, and the minimap is drawn at x 43–445, y 1178–1402 (402 px wide, 15.7 % of the screen, as on a 4K output). The pause menu, the map, the loading screen and a map waypoint (pin and minimap edge marker) were checked as well, with scripted controller input (exp1440-an4 to -an6).
