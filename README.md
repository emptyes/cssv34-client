# CS:S v34 Client
[![GitHub Actions Status](https://github.com/sl1mshady-cs/cssv34-client/actions/workflows/build.yml/badge.svg)](https://github.com/sl1mshady-cs/cssv34-client/actions/workflows/build.yml)

This project is aimed to make [nillerusr's source engine](https://github.com/nillerusr/source-engine) compatible with CS:S v34 servers and allow cross-platform play.

**Don't use it for commercial purposes.**

This project is using waf buildsystem. If you have waf-related questions look https://waf.io/book

Releases can be found [here](https://github.com/sl1mshady-cs/cssv34-client/releases)

---

# Features:
- Android (arm64-v8a, armeabi-v7a), Windows (x86, x64), Linux (i386, amd64; **not tested**) support
- Modern toolchains support
- Fixed many undefined behaviours
- Touch support( even on windows/linux/osx )
- VTF 7.5 support
- PBR support
- bsp v19-v21 support( bsp v21 support is partial, portal 2 and csgo maps works fine )
- mdl v46-49 support
- Removed useless/unnecessary dependencies
- New code from [CS:GO 2019 leak](https://github.com/rusherr-c/csgo-src)
- Fixed many bugs
- Serverbrowser works without steam

---

# Contributing
Read [CONTRIBUTING.md](https://github.com/sl1mshady-cs/cssv34-client/blob/master/CONTRIBUTING.md)

# How to Build?

Read [Build Instructions](https://github.com/sl1mshady-cs/cssv34-client/blob/master/BUILDING.md)

---

# How to Run?

- Content can be downloaded from releases tab: [Game and Dedicated Server Content](https://github.com/sl1mshady-cs/cssv34-client/releases/tag/content-v1.0)
- Unpack this content into the output folder that you configurated.
- Run hl2_launcher.exe with `-game cstrike` (you can create .bat file for it)
- Or run css_launcher.exe: it starts the game with launch options (display mode, resolution, RmlUi, etc.) saved in css_launcher.ini
- On Windows, hl2_launcher.exe returns the game's exit code. It no longer requests a change to the Windows system memory lists on exit.

## Playing on v34 servers
- **Connection privacy.** The legacy RevEmu3 ticket sent during Steam-protocol
  signon contains a machine identifier. On Windows this includes the serial
  number of the C: volume in decimal text. Connect only to servers you trust.
  A console line for a connectionless "Banned by server" reply records the
  signon stage (2 means the channel opened, 6 means fully connected), channel
  status and source port. The reply does not identify a plugin, duration or
  reason. Ask the operator to check server logs before retrying.
- **Connection diagnostics.** `cl_connection_trace 1` (default) logs elapsed
  clock readings in seconds, a local session number, attempt and signon stage
  for remote connections. Use `cl_connection_trace 0` to silence this trace.
  `cl_show_connectionless_packet_warnings 1` also reports unexpected replies.
  Neither diagnostic adds fields to network packets. A channel opening does
  not imply a successful login, and closing it does not confirm delivery.
  The client matches replies to the queried IP and UDP port. A timed retry can
  accept a delayed confirmation for that peer. The v34 protocol cannot always
  distinguish different sessions reusing the same address and port.
- **Interpolation.** v34 servers rewind players for lag compensation by `cl_interp_ratio / cl_updaterate`
  (the update rate clamped by the server's `sv_minupdaterate`/`sv_maxupdaterate`); `cl_interp` is not used by them.
  The client renders other players with exactly that amount, so `cl_interp` has no effect on interpolation either.
  The resulting value is shown as `lerp` in `net_graph 1` (e.g. `cl_interp_ratio 1` + `cl_updaterate 66` = 15.2 ms).
- **Server list.** The built-in master server is always queried; more can be added in `cfg/MasterServers.vdf`
  (original format). Favorites, history and LAN tabs work without Steam.
- **Launch options:**
  - `-rmlui` enables the experimental RmlUi interface (uisystem). Without it the UI is VGUI, as in v34.
  - `-gameuiproportionality` scales the menus with the screen resolution (useful on large screens).
    By default the main menu uses a fixed size font, as in v34.
  - **Flip model.** In windowed and borderless modes the game presents with the Direct3D 9Ex flip model:
    a borderless window gets independent flip, with the latency of exclusive fullscreen (measured with
    PresentMon: input to photon 2.0 ms instead of 7.8 ms with the classic swap chain), and alt+tab stays instant.
    It isn't used with antialiasing (`mat_antialias`): the flip model can't present a multisampled back buffer.
    `-noflipex` (or unchecking "Low latency window (flip)" in css_launcher) turns it off; if the driver refuses it,
    the game falls back to the classic swap chain. `mat_present_info` shows whether it is in use, and why not.
  - `-dxvk` ("Vulkan renderer (DXVK)" in css_launcher) renders through [DXVK](https://github.com/doitsujin/dxvk)
    (Direct3D 9 implemented on Vulkan), shipped in `bin/dxvk`. Without the option the system Direct3D 9 is used.
    Whether it is faster depends on the GPU and driver: compare both with `timedemo`.
  - `-preloadflashlight` enables an experimental Windows test. During texture preloading, the first
    eligible single-threaded pass submits two zero-area triangles with flashlight shadows enabled.
    This exercises basic LightmappedGeneric and VertexLitGeneric shaders. It requires an existing
    spotlight texture and depth target. It leaves the player's flashlight and quality settings alone.
    With the option enabled, SourceBench.txt reports the number of draw requests (0–2, or -1 if
    the counter is unavailable). A request does not confirm that the driver compiled a shader.
    The option is off by default. Its effect on frame time has yet to be measured.
- **Benchmarking.** `timedemo <demo>` prints, besides the average FPS, the 1% and 0.1% low FPS
  (average FPS of the slowest 1% / 0.1% of frames), the 99th percentile and the longest frame time.
  The same values are appended to `SourceBench.csv`. Fields such as the command line and
  `-timedemo_comment` use CSV quoting. New and empty files get a header. Earlier rows
  are left intact. To start a new series with the current header, rename the old file.
  The console also lists up to five slowest complete frames, numbered from 1 after warm-up,
  with the playback tick and time spent in rendering, client processing, client DLL updates
  and audio. These are elapsed times on the host thread, including waits. They cover only
  part of the frame and do not measure GPU execution time.
  Each entry includes the recorded packet tick (`dem_tick`, -1 if no packet was read)
  and a breakdown of rendering in milliseconds. Use matching engine and client builds
  for the full breakdown. Nested passes count only toward the innermost category.
  `start` measures the client render-start notification, `swap` includes snapshots and
  buffer swapping, `end` measures the material system's EndFrame, and `other` covers
  remaining render time. Each completed run appends its full benchmark report
  to `SourceBench.txt` alongside the CSV after timing stops. The header records
  the engine Git revision (or local build time), run number within the process,
  demo name, connected timing interfaces and learned model request count.
  For three passes use `timedemo_runcount 3` followed by `timedemo <demo>`.
  The text file keeps the cold run even when console scrollback fills up.
  `timedemo_profile 1` (default) includes detailed pass and worker timings.
  `timedemo_profile 0` keeps frame statistics and existing host segment times
  with the nested probes disabled. For a comparison in one process, set
  `timedemo_profile 2` and `timedemo_runcount 5`, then run `timedemo <demo>`.
  The first pass is detailed. Compare the mean of detailed passes 2 and 5
  with light passes 3 and 4. Mode 2 selects light when 3 or 2 runs remain.
  The setting is sampled when playback starts. SourceBench.txt labels the
  mode and reports means in microseconds over complete frames. Queue means
  cover jobs with a Present call and overlap the host measurements. CSV
  columns are unchanged and follow the same run order.
  `vgui mean` and the slow frame UI lines split the existing `vgui` total
  into simulation and painting. Both exclude separately timed work such
  as glyph misses and spectator panel updates. The paint breakdown times
  traversal of the UI, client and tools roots. Other includes setup and
  work outside these traversals. The simulation breakdown separates client
  think processing from the entity loop and adjacent setup work.

  `client stages` separates packet reading, entity updates, user messages, packet
  completion, viewport panel refreshes and the CS spectator panel. The client peak
  is reported even if it falls outside the five slowest frames. `glyph misses`
  measures font atlas allocation, rasterization and upload for missing non-bitmap
  characters. These costs are shown separately from the surrounding UI work.
  The CS HUD preloads common glyphs including star symbols during level initialization. Restart the
  client before comparing cold runs. The `entity stages` line breaks down the
  existing entities total into prediction, baseline synchronization, decoding,
  PostDataUpdate, visibility changes, frame stage notifications and other work.
  For the client peak and slow frames, `packet` shows game event decoding,
  listener dispatch and sound queue processing within `read`. The `decode`
  line shows entity updates, property count, PreDataUpdate, receive table
  decoding and baseline merging. These timings overlap their parent totals.
  `events` separates player spawns and round starts, including prop recreation
  and audio reset, and names the slowest individual listener. `lifetime` reports
  entity creation, release and baseline writes during decoding, plus PVS transitions.
  The render-start peak is also reported independently. With a matching
  client, `start mean` averages the same intervals over all complete frames,
  including frames without a physics step or data changes. These intervals
  overlap the render-start total. They include
  adjacent setup work, e.g. `view` includes bone cache invalidation and camera
  setup, and `visible` includes attachment updates and leaf system insertion.
  The report tracks peak change processing, physics and entity release even
  outside the slowest frames. When a peak coincides with its parent, see the
  parent details. `changed` names the slowest OnDataChanged callback. The next
  line samples selected work inside that one call, including animation reset,
  local soundscape changes and CS ragdoll creation. `physics` separates the
  simulation step, active object synchronization, buffered collision events
  and impact sounds. `ragdolls` counts parts and times disabling collisions
  and tearing down the physics objects during packet decoding. The first
  12 frames with a timed round_start also have a compact summary. Release
  and ragdoll measurements cover the same host frame as the event and can
  include work outside the callback.
  The post peak includes MDLCache acquisition and callbacks. Model validation
  and animation are subsets of callback time. Observer changes count local
  mode transitions. Glyph details show the slowest raster and first code point
  of the slowest upload batch. Material lock time is included in upload time.
  A lock measurement covers the entire acquisition call, including any wait.
  The model stages show lookup, lazy loading, OnNewModel and visibility during
  post updates. Lazy loading can overlap other stages. On a repeat map load,
  `cl_preload_slow_models 1` (default) requests up to 16 previously slow model
  names from the current precache table. The history is in memory only, tracks
  one map and ranks successful in-game loads by their longest observed time
  (minimum 0.125 ms). Later cheap misses cannot displace costlier ones. Use
  `cl_preload_slow_models 0` to disable learning and reuse. The command-line
  options `-nopreload` and `-nopreloadmodels` still override model preloading.
  During the peak OnDataChanged callback, `peak resources` measures model
  lookups and changes and reports misses by precache table index. A model
  miss can be part of a lookup. The first 12 queued jobs with Present API
  time over 4 ms include the host frame that collected the job, its wait and
  its wall time. The overlap is the intersection of the longest Present call
  in that job and the host wait. For consecutive frames with one Present
  per job, stalls also show the preceding API duration and the gap from
  its end to the stalled call. This gap includes work between calls.
  Frames with glyph uploads also report the
  longest glyph texture lock and its intersection with the same Present call.
  The HUD precache line identifies the proportional font handles at level load.
  On Windows, stalls include CPU cycles charged to the render thread around
  the longest Present call when available. They exclude descheduled time and
  cannot establish GPU time or the cause of a stall. Mean cycles and API
  time compare single-call jobs with valid cycle samples on either side of
  4 ms. Separate host wait and glyph lock overlap totals cover all stalled
  jobs, including those beyond the 12 detailed samples.
  Queued creates count vertex shader, pixel shader and texture creation
  requests inside measured render jobs. Each stall shows the most recent
  job with requests if available. Zero frames back means the same job.
  These timings include CPU work in the creation helpers and exclude other
  threads. They cannot detect deferred driver compilation or prove causality.
  The device line records the swap effect,
  buffer count, presentation interval and windowed mode at peak API time.
  VPhysics reports cleanup, sleep processing, simulation and friction. IVP
  breaks down fixed steps inside simulation, including solver, integration,
  hull and collision work. IVP setup includes wakeups, universe and active value
  updates, PSI callbacks and wheel distances. Queue and listener counts are
  summed over steps. IVP wake splits top-level core activations during queued
  wakeups into initialization, contact growth and event delivery. IVP init
  times the nearby collision searches within initialization. IVP search
  splits tree and hull updates from filtering and matching. The remaining
  time is broken down into old pair removal, delegation and other work.
  `IVP pairs` counts old pairs matched, removed or deferred. New pairs
  count submissions once per pair. Only a non-null result from a root
  delegator counts as a created collision. Nested work stays in the triggering
  stage. These times overlap the parent measurements. The frame with the
  highest total search time is identified even if the physics peak differs.
  `IVP roots` splits successful Mindist delegations by collision type.
  Durations include shape lookup, initialization, child work and registration.
  Detailed mode reads the clock twice per top-level wake delegation, so
  allow for probe overhead when comparing search peaks across builds.
  Use matching engine, client, vphysics, materialsystem, shaderapidx9 and vguimatsurface binaries.

  With a matching material system, the `end` line shows the actual rendering mode
  (0 synchronous, 2 threaded) and the host time spent preparing, waiting for the
  previous job, completing resource updates, starting a queue, submitting it and
  finishing the frame. The previous job has its own recorded tick. Its `dispatch`
  spans job creation to worker start. Its `execute` includes the time in `Present`.
  These times overlap the host frame and must not be added to it.

  With matching ShaderAPI and threaded rendering, `present stages` breaks down
  the previous job's buffer swaps. `calls` counts device Present calls, which can
  be skipped when minimized. `api` measures time inside those calls, including
  any waits. The `Device Present` summary counts measured jobs with at least one
  call, jobs with over 4 ms of combined call time, and the peak and its demo tick.
  Run `mat_present_info` to check the active swap effect and back buffer count.
- **Crosshair.** Besides the classic settings there are `cl_crosshairgap`, `cl_crosshair_drawoutline`,
  `cl_crosshair_outlinethickness`, `cl_crosshair_t` (T-style) and `cl_crosshair_dotsize`; they are also in Options > Extra.
  All of them are client-side only.
- **HTML MOTD.** Off by default (`cl_disablehtmlmotd 1`: the text version is shown). When enabled in
  Options > Extra, HTML pages are drawn inside the game by the Windows WebBrowser control, as in the original
  v34 client; links that open a new window go to the system browser. The control is the IE11 engine,
  so very modern pages may look off (the client sets IE11 mode for its executable in
  `HKCU\...\FEATURE_BROWSER_EMULATION`).
- **Console.** Repeated warnings (commands blocked from the server, missing server sounds, replicated cvars)
  are printed once; `developer 1` shows every occurrence.
- **Demos** are recorded in the v34 format (demo protocol 3, network protocol 7), also when `record` is started
  in the middle of a round. `src/devtools/check_demo.py <file.dem>` checks the structure of a demo.
- **Maps** downloaded from servers are checked when they are loaded: a map whose data references
  other data out of range is not loaded (the client disconnects with "Map ... is corrupted"),
  broken optional data (a face's lightmap, overlays, detail props) is skipped.
  `src/devtools/check_bsp.py <maps/*.bsp>` runs the same checks without the game.
- **Crashes.** When the game crashes, a crash report (`hl2_launcher_*.mdmp`) is saved next to
  `hl2_launcher.exe`, and the next start shows where it is. The report can be analyzed with the
  debug symbols of the same build (`cssv34_win64_pdb.7z` in the release). Start the game with
  `-nominidumps` to disable it.
- **Configs** are never executed from a map's pakfile (a map could otherwise replace a config that
  is executed from a bind).

---

# Debugging the engine
- Set hl2_launcher as the startup project (if it isn't already) by right clicking it and pressing "Set as Startup Project".
- Right click launcher_main, go to properties and click on the debugging section. Set "Command" to point to your compiled `hl2_launcher.exe` (in the your output folder).
- Set "Command Line Arguments" to `-game cstrike -insecure -sw -dev -allowdebug` (feel free to add more such as `+sv_cheats 1`).
- Press "Local Windows Debugger" at the top of Visual Studio to then launch the game and debug it.

## Offline client tests

Run `sh src/devtools/test_client.sh` on Linux x86-64 with g++ and Python 3.
It runs the v34 handshake, network bitstream and asset tests, then checks the
IVP contact list when several pairs hash to the same slot or the table grows.
The handshake test covers retries, a port or host change, manual reconnects
and loopback replies. These checks use synthetic data and open no sockets.

### Network bitstream tests

On Linux x86-64, run `sh src/devtools/test_bitbuf.sh` from the repository root.
It checks delta values, bit alignment, short buffers, overflow and block reads
against a bit-at-a-time reference. It needs g++ and no game data.

## Asset validation tests

On Linux x86-64 with Python 3 and g++, run `sh src/devtools/test_assets.sh` from the repository root.
The BSP tests run the offline checker on small synthetic maps, including compressed data,
optional overlays and the empty occluder case seen on de_aztec. The C++ tests use the
client's VTF image size and binary DMX table bounds checks. No game content is required.
These tests do not load a level in the engine or deserialize complete VTF and DMX files.

### Testing real files on Linux x86-64

With the Linux build dependencies installed, run the following from the repository root.

```sh
cd src
python3 waf configure -T release --disable-warns --build-games=cstrike
python3 waf build -j"$(nproc)" --targets=vtf,dmxloader,tier0,tier1,tier2,bitmap,mathlib,vstdlib
sh devtools/test_content.sh
```

The test downloads a map and texture from ValveSoftware/source-sdk-2013 and a binary DMX
fixture from TeamSpen210/srctools at pinned revisions. It verifies SHA-256 checksums,
runs the offline BSP checker, and checks decoded properties using the client VTF and DMX
libraries. The temporary downloads are removed on exit.

To check your own trusted, unpacked files after building the libraries, run these from `src/`.

```sh
python3 devtools/check_bsp.py -v /path/to/maps
sh devtools/check_content.sh /path/to/*.vtf /path/to/*.pcf /path/to/binary.dmx
```

The second command reads complete textures and binary DMX documents. For PCF it also
checks the particle definition root or array. It does not render textures or simulate particles.
