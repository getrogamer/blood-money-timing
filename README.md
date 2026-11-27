# Blood Money Timing

Blood Money Timing is a Windows mod for *Hitman: Blood Money*. It runs mission gameplay at **60 updates per second** and lets the game render between updates, with a **144 FPS** rendering limit by default.

Above 60 FPS, the original game's behavior can change. Thrown objects can travel farther, and some ledges or passages can behave differently. The mod addresses the timing behind these symptoms by giving Glacier a fixed simulation interval. It interpolates supported object transforms during rendering for smoother motion between updates.

## Download and install

1. Download **BloodMoneyTiming-Steam.zip** from the [latest release](https://github.com/getrogamer/blood-money-timing/releases/latest).
2. Close the game. Copy `NVCPL.dll` and `BloodMoneyTiming.ini` from the ZIP next to `HitmanBloodMoney.exe`. In Steam, use **Manage → Browse local files** to find the folder.
3. Launch the game through Steam and enter a mission.

This release targets the Windows Steam executable with build string `blood-build3-20060601-26089`. The tested executable's SHA-256 is `B45BF59665F98B6547152218F33A0FE006836290F004960A49C37918F22D2713`. Other executable builds are untested.

If the game folder already has an `NVCPL.dll`, it may belong to a mod that uses the same loader. Keep the existing file until you decide which mod to use. The live test used a `d3d9.dll` widescreen fix alongside Blood Money Timing.

## Settings

Edit `BloodMoneyTiming.ini` next to the game executable and restart the game.

| Setting | Default | Effect |
| --- | ---: | --- |
| `RenderLimit` | 144 | Mission rendering limit. Use 60–1000, or 0 for uncapped rendering. Refresh rate, VSync, driver limits, and hardware affect displayed FPS. |
| `Diagnostics` | 1 | Writes the latest timing sample to `BloodMoneyTiming.log`. Set it to 0 to disable logging. |

If the log is missing with diagnostics enabled, check for `OverrideSLI` in the game's `HitmanBloodMoney.ini`. That option bypasses the startup path that loads the mod.

## Test results

| Live sample in **A Vintage Year** | Result |
| --- | ---: |
| Time sampled | 3.000 seconds |
| Gameplay updates per second | 60.00 |
| Renderer calls per second | 143.99 |
| Fixed game clock updates | 180 |
| Elapsed game time | 3.000 seconds |

The renderer submitted interpolated poses during the sample. The reported render rate counts calls inside the engine. Displayed FPS depends on the presentation chain. Some animations and effects can still update at 60 Hz.

This first release verifies the timing split in one live mission. Throw distance, ledge traversal, and other missions still need direct comparisons with the stock game capped at 60 FPS.

## Reporting a gameplay difference

Include the mission and exact location, your render limit, and what happened. For a reproducible comparison, use the same save and setup on stock 60 FPS and with the mod enabled. For a throw, record the item, position, aim, charge duration, and landing point. A timing log taken after several seconds of focused, unpaused gameplay helps confirm that the mod was active.

## Uninstall

Close the game and remove the mod's `NVCPL.dll`, `BloodMoneyTiming.ini`, and generated `BloodMoneyTiming.log` from the game folder.

## Build from source

Build the 32-bit DLL from the repository root with Zig 0.13.0 on Windows.

```powershell
zig cc -target x86-windows-gnu -std=c11 -Os -Wall -Wextra -s -shared source/BloodMoneyTiming.c -o NVCPL.dll
```

The mod uses the game's optional NVIDIA control panel query as its loading entry point and checks the executable build and original timing and renderer pointers before applying changes. Glacier handles time scaling, pauses, and clock quantization. The mod uses the original loop during startup and scene transitions.

Thanks to the [ReGlacier ReHitman project](https://github.com/ReGlacier/ReHitman) for its public documentation of Glacier engine structures.
