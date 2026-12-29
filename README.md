# Monza, Silverstone, and Monaco — 3D OpenGL Simulator

## Running the Release Builds

Extract the appropriate release archive from [GitHub Releases](https://github.com/raul-cobuz/F1_Simulator/releases) and launch the application directly. A GPU driver with **OpenGL 4.1 Core** support is required.

| OS | Archive | Executable |
|---|---|---|
| Linux x86-64 | `Simulator-Linux-x86_64.tar.gz` | `Simulator/opengl_app` |
| Windows 10 / 11 x64 | `Simulator-Windows-x64.zip` | `F1 Simulator/opengl_app.exe` |
| macOS 11+ (Intel & Apple Silicon) | `Simulator-macOS-Universal.zip` | `F1 Simulator.app` |

The Linux package is built from `v1.1.0` (`e0b992c`). The Windows package was verified on `v1.0.0` (`c6cfa1d`; see [release test notes](docs/release-c6cfa1d.md)), and the macOS bundle is from an earlier build.

Keep the extracted folder intact. The macOS bundle uses an ad-hoc signature; if Gatekeeper blocks the first launch, follow [Apple's instructions for unnotarized apps](https://support.apple.com/en-us/102445).

Select a circuit from the **Circuit** dropdown before starting a Grand Prix or Free Practice. Monza is 5.793 km (53 laps full distance), Silverstone is 5.891 km (52 laps), and Monaco is 3.337 km (78 laps).

At [Monaco](tracks/monaco_preview.jpg), press **T** twice from the initial night time to view the harbor at midday. Street outlines come from [f1-circuits](tracks/LICENSE.txt). Elevation, grandstands, and buildings are procedurally generated, and the pit lane is aligned to the shared simulator geometry. To regenerate a circuit, use Python 3 with NumPy, Pillow, and DejaVu Sans Bold, then run `python3 generate_circuit.py monaco`.

To add a new circuit, add an entry modeled after Silverstone in `tracks/circuits.json` and its outline in `tracks/<id>_lonlat.json` using `[longitude, latitude]` pairs in race direction starting on the start/finish line with the first point repeated at the end. The generator aligns the opening straight to the shared pit complex. The three `drs` values are lap fractions for detection, activation, and zone end. Run `python3 generate_circuit.py <id>` and include the generated directory.

Interactive nighttime Formula 1 3D simulator written in **C++17** and **OpenGL 4.1 Core Profile**, featuring Catmull-Rom spline tracks, competitive AI opponents, animated pit stops, and a real-time lighting and post-processing pipeline.

## Graphics Settings & Resolution

Open **Graphics...** from the Main Menu, Pause Menu, or the **H** panel. Pick a quality preset and render scale percentage, then click **Apply**. By default, the game starts on **High** at **100%**. Pressing **Apply** or exiting normally saves preferences to `settings.json` next to the executable (extract the archive into a writable directory). This file stores graphics, audio, control bindings, and HUD options. To reset to defaults, close the app and rename or delete `settings.json`. Launching with explicit graphics CLI flags (`--size`, `--preset`, etc.) skips auto-saving on exit.

| Preset | Shadows | Wet Track Reflections | Volumetric Fog | Rain |
|---|---|---|---|---|
| Low | 1024 × 1024 | No planar or SSR | Disabled | 45% |
| Medium | 1536 × 1536 | Planar at 1/3 per axis | 14 px cells, no light shafts | 70% |
| High | 2048 × 2048 | Planar & SSR at 1/2 per axis | 12 px cells, with light shafts | 100% |

All presets enable TAA. Medium and High add SSAO and bloom; High also enables parallax mapping. Individual effects can be toggled in the **H** panel. Changing **Render scale** alone preserves custom toggles; re-select a preset to restore its defaults.

**Temporal Upscaling (TAAU)** reconstructs the scene at native window resolution from jittered sub-pixel history. Below 100% render scale, you can compare it against **Legacy TAA**. **CAS sharpening** adjusts Contrast-Adaptive Sharpening between `0.0` and `1.0` (start around `0.55` and lower if edges look over-sharpened). **Anisotropic filtering** keeps asphalt details sharp at grazing angles from `1×` (off) up to `16×` (clamped to GPU support).

In the **H** panel, **Auto-exposure (eye adaptation)** smoothly adapts brightness when entering and exiting the Monaco tunnel; **Exposure compensation** tunes the target exposure, or disable auto-exposure for manual control. Under **Volumetric fog**, adjust density, **Height falloff** (altitude attenuation), and **Fog variation** (spatial noise). **Light shafts** and **Shaft strength** control volumetric scattering; switch to Medium or disable light shafts to reduce GPU cost.

**Render scale** ranges from `50%` to `100%` per axis. At `80%` on a `1280 × 800` window, the 3D scene renders at `1024 × 640` while menus and HUD stay crisp at `1280 × 800`. **Native** restores `100%`. The **F6** overlay displays both resolutions.

Under **Graphics...**, enable **Automatic resolution scaling** for any preset. Choose a target (`30`, `60`, `90`, `120`, or `144 FPS`) and min/max scale bounds between `50%` and `100%` (defaults to `60 FPS` across `60–100%`). Scaling starts manual on first boot and remembers your choice afterward; `--dynamic` enables it at launch. Target FPS drives resolution scaling without capping frame rate (VSync or monitor refresh rate may still cap output).

**F6** toggles the performance overlay showing target FPS, scale bounds, active resolution, and filtered GPU/frame duration. When GPU timer queries are unavailable, frame duration is used. Scene targets allocate at full size and render into a dynamic viewport region; TAA history tracks the previous frame's render dimensions while UI remains native.

Presets, scaling, and benchmarks can also be configured from the command line:

```sh
./opengl_app --preset medium --scale 80 --overlay
./opengl_app --benchmark medium-80.csv --preset medium --scale 80
./opengl_app --preset high --dynamic --target-fps 60 --min-scale 60 --max-scale 100 --overlay
./opengl_app --benchmark adaptive.csv --preset high --dynamic --target-fps 60
```

## Controls & On-Track HUD

In the Main Menu or Pause Menu (**Esc**), select your input mode under **Controls**: **Auto (Both)** accepts keyboard and controller simultaneously, **Keyboard** restricts driving inputs to keyboard, and **Gamepad / Wheel** restricts driving inputs to the connected controller (switch back to **Auto** or **Keyboard** if you unplug it). In **H → Controller / Wheel**, you can switch input source, remap keys and controller buttons (**Key & Controller Bindings**), toggle **Controller rumble**, monitor live axis values, and tune deadzone, steering curve, and pedal inversion.

Personal best lap times per circuit and tyre compound (lap time, S1–S3 splits, wet/dry condition, and driver) are saved automatically to `records.json` alongside `settings.json` and can be viewed or cleared in **H → Lap Records & Leaderboard**, **Live Timing**, and the Main Menu.

| Action | Gamepad | Unmapped Wheel / Joystick |
|---|---|---|
| Steering | Left Stick X | Axis 0 |
| Throttle / Brake | RT / LT | Axes 2 / 3 (separate pedals) |
| Downshift / Upshift | LB / RB | Buttons 4 / 5 |
| ERS / Handbrake & Launch Clutch | A / B | Buttons 0 / 1 |
| Pit Limiter / DRS | X / Y | Buttons 2 / 3 |
| Camera / Pause | Back / Start | Buttons 6 / 7 |

Axes and buttons are 0-indexed. On a gamepad, D-pad Left/Right glances sideways onboard. Verify pedal bars in the **H** panel before a race, as axis ordering varies across wheel hardware.

In chase/onboard cameras (**V**), enable **H → Broadcast HUD** for the track mini-map showing car positions, timing sectors, DRS zones, and yellow-flag sectors. At each sector boundary, a **vs PB** popup compares your split against your previous best (negative = faster; purple = session best, green = personal best, yellow = slower).

**Dry Clear** keeps the track dry; **Dynamic Weather** starts dry and transitions to rain. Open **H → Weather Director / Forecast** during a session to adjust progression speed or override weather manually.

## Performance & Benchmarking

**F6** toggles the performance overlay in menus, on track, and in replays (or launch with `--overlay`). The graph tracks the last 120 measured frames; P95 marks the 95th-percentile frame time (`16.67 ms` budget at `60 FPS`).

Frame time includes presentation. CPU time covers simulation updates and draw submission through event polling and swap. GPU times (in ms) cover 3D rendering and post-processing; **Planar** includes reflection fog, and **Effects** covers sky, rain, and transparent geometry.

`Scene draws` counts all draw calls across shadows, main view, and post-processing. `Main models` and `Mesh triangles` count submitted main-view geometry prior to occlusion results; pines are counted separately.

To compare two builds, run benchmarks with distinct filenames at matching resolution on the same machine:

```sh
./opengl_app --benchmark baseline.csv
./opengl_app --benchmark candidate.csv
```

Without a filename, output defaults to `benchmark.csv` (refusing to overwrite existing files). Press **Esc** to abort. Keep the window size unchanged during a run.

The benchmark steps through three sectors per circuit in both dry and wet conditions at midday along deterministic camera and car paths (`1/60 s` step, 16 warmup frames + 64 measured frames per section, VSync off, UI/audio/race simulation excluded). Terminal output summarizes FPS, median and P95 frame times, and CPU/GPU medians; the CSV logs per-frame pass timings and active render dimensions.

## Race Start & Qualifying

Choose your driver (2026 F1 20-car / 10-team grid), race distance (5, 10, 20 laps, or full distance), starting tyres, camera, and clutch mode, then click **START GRAND PRIX** to choose grid format: **Basic Grid Order** (default P1–P20), **One-Shot Qualifying** (1 flying lap on an open track with 19 translucent non-colliding ghost cars), or **Knockout Qualifying Q1 / Q2 / Q3** (three 1-lap elimination rounds: Q1 drops bottom 5, Q2 drops bottom 5, Q3 Top 10 pole shootout). On the grid, feather throttle (`W` or `RT`) to hold RPM in the green launch window (`9,400–11,000 RPM`) on the LED strip: too low bogs down, too high causes wheelspin. Five red lights illuminate sequentially with audio cues and go out after a randomized delay. Use auto-clutch or hold `Left Ctrl` (`B` on gamepad) and release after lights out (releasing early triggers a `+5s` Jump Start penalty). `V` cycles cameras on the grid, `R` restarts a qualifying lap, and `F2` returns to the Main Menu. **Free Practice** lets you explore any circuit freely with all cameras.

## Core Features

- **Detailed F1 Circuits (`models/f1_circuit/`, `models/circuits/`)**:
  - 5.793 km Monza GP layout (Rettifilo, Roggia, Lesmos, Ascari, Curva Alboreto) rebuilt from geographic coordinates at 14 m track width ([track data & license](tracks/LICENSE.txt)), plus Silverstone and Monaco.
  - **20 detailed F1 cars** (front wing with endplates, nose cone, Halo, driver helmet, sidepods, T-Cam airbox, shark fin, rear diffuser, animated DRS flap, pulsing rain/ERS light) across 10 team liveries with independent spinning wheels (`wheel_fl/fr/rl/rr`).
  - Main grandstand with animated spectators, pit complex, control tower, `6` floodlight towers, `150/100/50 m` braking boards, corner grandstands, historic bridge, and GPU-instanced pine trees.
- **Simulation & Camera Modes**:
  - **Free Cam**, **Chase**, **Cockpit**, and **T-Cam** (`V`), **Drive Mode** (`C`) with `120 Hz` acceleration/braking/drift physics, and **Presentation Tour** (`P`).
  - **AI Opponents**: competitive pace, multi-point curvature lookahead, slipstream drafting, clean overtaking, and live **AI Pace** slider (`0.75x–1.30x`).
  - **Pit Stop System**: dedicated team garage boxes with 4 animated pit crew mechanics. Stopping in your box below `7.5 m/s` lifts the car on jacks, fits fresh tyres, and resets wear. On dry asphalt **Soft** offers peak pace, **Medium** balances pace/stint length, and **Hard** maximizes durability; **Inter** excels at `10–60%` water, and **Wet** above `60%`.
- **Real-Time Graphics & Optimization Pipeline**:
  - **Blinn-Phong** shading with **Forward+ tiled lighting** (127 point lights), directional sun/moon light with `3×3` PCF shadows, and car spotlight.
  - **HDR** pipeline with half-res Gaussian **Bloom**, **ACES Filmic** tone mapping, wet **SSR**, **TAA / TAAU**, 32-slice preintegrated **volumetric fog** (`12×12` cells on High, `14×14` on Medium, `16×16` in planar reflections) with light shafts and spatial noise, **Motion Blur**, **Parallax Mapping**, day/night cycle, and wind-driven rain + wheel spray.
  - **Frustum culling** per camera (main, planar reflection, shadow map) with live triangle counters in the **H** panel.
  - **Geometry batching** via vertex deduplication, `32 m` spatial cells with multi-draw submission, material sorting, and batched instancing for LOD wheels and pit crew.
  - **Hardware occlusion culling** beyond `60 m` against current-frame opaque depth for main and reflection views.
  - **Mesh quantization** on GPU upload (16-bit positions/UVs on bounded models, 10-bit packed normals, 16-bit indices where vertex count allows).
  - **SSR** up to 24 adaptive steps with bilateral upsample, excluding grass, gravel, trees, and planar-covered zones.
  - **Level of Detail (LOD)** across pines, wheels, car bodies, and crowds with 10% hysteresis and `140 ms` dithered crossfades.
  - Real-time **Dear ImGui** control panel (`H`).

## Dependencies (Linux)

- `g++` with C++17 support
- `OpenGL` (`libGL`)
- `GLFW 3` (`libglfw3-dev`)
- `GLEW` (`libglew-dev`)
- `GLM` (`libglm-dev`)
- Vendored in repo: `Dear ImGui` (`third_party/imgui/`), `tiny_obj_loader.h`, `stb_image.h`, `json.hpp`, `miniaudio.h`

## Building & Running

```bash
# Build
make

# Build and run
make run

# Clean build artifacts
make clean
```

*(Optional: regenerate 3D assets and textures with `python3 generate_f1_scene.py && python3 generate_extra_assets.py && python3 generate_lod.py`.)*

### Packaging Release Archives

After compiling `Simulator/opengl_app` (Linux, using `$ORIGIN/lib`) and/or `opengl_app.exe` (Windows x64), run `python3 scripts/package_release.py` (or `--linux-only` for Linux only). The script bundles tracked assets from `Simulator/` and `shaders/` while excluding personal `settings.json`, `records.json`, and `imgui.ini`. Extract into an empty directory to verify first-run behavior before publishing.

## Instant Replay

Press **F4** during a session or choose **Instant Replay** from the Pause Menu. Replays cover up to 12 seconds and track the focused car through automatic trackside cameras (including inside the Monaco tunnel).

Use **Space** to pause, **← / →** to seek 2 seconds, and **1x / 0.5x** for playback speed, or scrub the timeline directly. Press **Esc** or **F4** to resume live racing from the same point.

## Quick Controls Reference

| Key / Input | Action |
|---|---|
| `W` `A` `S` `D` + `Mouse` | Move and look in Free Cam (`Shift` = 3× speed) |
| `C` | Toggle **Drive Mode** (`W`/`S` throttle/brake/reverse, `A`/`D` steer, `Shift` handbrake) |
| `←` / `→` | Hold to glance left/right in Cockpit or T-Cam |
| `V` / `P` | `V` cycles **Chase → Cockpit → T-Cam → Free** (cycles back to Chase in Drive); `P` toggles Presentation Tour |
| `B` / `R` | Switch focused car / reset car on track |
| `E` / `G` | **E** starts pit service in your box below `7.5 m/s`; **G** teleports to pit box in Free Practice |
| `Space` | Pause / resume cars |
| `H` / `Tab` | Toggle ImGui control panel / capture-release mouse cursor |
| `U` / `Y` | Cycle next pit tyres / confirm or cancel **Box This Lap** |
| `N` | Mute / unmute audio |
| `I` | Request Team Radio pace, gap, and weather report |
| `J` | Toggle **Live Timing / Leaderboard** in Drive Mode and Chase Camera |
| `Q` | Toggle DRS in Drive Mode when available |
| `Left Alt` | Hold with throttle for ERS Boost (`S` braking harvests ERS) |
| `M` | Toggle `80 km/h` Pit Limiter in Drive Mode |
| **Driving assists** (ImGui) | ABS, Traction Control (**Off / Medium / Full**), and Dynamic Racing Line |
| `1` `2` `3` `4` | Render mode: `Solid`, `Wireframe`, `Point`, `Flat/Smooth shading` |
| `K` / `L` | Toggle stadium floodlights / car spotlight |
| `F` / `-` / `=` | Toggle volumetric fog / adjust density (**H** panel adds `Height falloff` and `Fog variation`) |
| `O` / `[` / `]` | Toggle Bloom / adjust Exposure |
| `T` | Cycle sky time (night, sunrise, noon, sunset) |
| `Z` / `X` | Scale focused car (`0.5x – 2.0x`) |
| `Esc` | Pause menu / quit from Main Menu |

The main-straight DRS zone crosses Start/Finish (`track.drs_zone_gl` in `scene_coords.json`). Eligibility checks `< 1 s` gap at detection and `< 10%` surface water at activation; braking, exiting the zone, or yellow flags close DRS. Passing under yellow flags or speeding in the pit lane adds a `5 s` penalty, served in the pit box before tyre service.

In **Weather Director / Forecast**, adjust dynamic weather progression or set a **Manual Override**; the forecast covers the next 3 minutes in 30-second intervals as surface water dries dynamically.

In **Team Radio**, view the last 8 messages and audio settings. Engine, tyres, speed-tied kerb rumble, gravel, impacts, rain, pit wheel guns, radio tones, and subtle UI clicks are synthesized in real time via `miniaudio 0.11.23`. Optional Linux voice uses `espeak-ng` or `spd-say`.

The **Tire telemetry** panel shows surface/core temperatures, track contact, and tyre condition per wheel. In **Dynamic Racing Line**, green = throttle, yellow = lift, red = brake.

## Grand Prix Race Control

A persistent stopped or off-track car triggers a virtual safety car. Multiple incidents or a longer obstruction deploy the physical safety car. Follow its single-file queue and the target speed in the HUD. The VSC delta is measured against a 24 m/s reference after a three-second braking allowance. Pit entry closes for the first ten seconds of SC deployment. Cars already committed can complete their stops.

Race Control calls the safety car in after the incident clears. The field returns to green as the safety car reaches the pit straight. A prolonged obstruction can suspend the race. After eight seconds the field reforms in race order for the five-light restart. The interrupted lap is restarted, with tyre condition and pending penalties retained.

Blue flags warn a driver when a car about to lap them is within 80 m. AI backmarkers ease off. Three separate four-wheel track-limit excursions incur five seconds. Passing a running car under caution or entering a closed pit lane also incurs five seconds. These are simulator thresholds. For a live demonstration, open **Race director** in the control panel during a Grand Prix.

### AI Race Strategy

At pit entry, an AI chasing a nearby rival on worn tyres can stop early for an undercut if its projected rejoin is clear. If the rival pits first and the chasing car still has usable tyres, it can extend for one lap and box on the next pass. Weather crossovers and damaged tyres take priority. The team weighs standing water against the next 30 seconds of forecast, and chooses a dry compound according to the distance remaining.

Blue-flagged AI cancels attacks and defence, then lifts on a straight while leaving space for the pass. Wet conditions, worn tyres and close battles increase the chance of a missed apex and a brief loss of speed. Team Radio reports nearby strategy calls and mistakes as they happen.

### Collision Damage

The speed into a contact and its location determine damage. A nose-first impact can tear off the front wing. Floor damage reduces downforce at speed and increases drag. A hit near a wheel damages that tyre and can puncture it. A punctured car loses grip, slows down and can limp to the pits. Check **Tire telemetry** for wing, floor and individual tyre condition.

A tyre change clears punctures. Replacing a damaged front wing adds four seconds to the stop. Floor damage lasts for the session. Race control monitors slow punctured cars on the circuit and can escalate a persistent obstruction through the existing caution system.
