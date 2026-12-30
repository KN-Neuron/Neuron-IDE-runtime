# NeuronIDE Runtime

> Single source of project context. This document is intentionally written to be
> self-contained so that a person *or a language model* can understand the goal,
> the architecture, the current implementation status, and how to build/test the
> project without reading the source first.

## 1. What this project is

**NeuronIDE** is a tool for designing and running **EEG experiments**. It has two parts:

- an **editor** (out of scope for this repository) that lets a researcher visually
  design an experiment and serializes it to a file, and
- a **runtime** (this repository, `Neuron-IDE-runtime`) that reads that file,
  reconstructs the experiment as a scene, runs it, and records the data.

Running an experiment means:

1. **Reading EEG data** from the participant's headset (the "cap") in real time.
2. **Rendering a graphical interface** that drives the participant — e.g. telling
   them what to focus on, or, for **SSVEP** experiments, flickering on-screen
   objects at controlled frequencies.
3. **Emitting time markers** for experiment events (e.g. "stimulus shown"),
   stamped at the exact moment the corresponding frame hits the screen.
4. **Persisting** the EEG samples and the markers, with timestamps, to an output
   file for later offline analysis.

The hard requirement that shapes the whole design is **temporal alignment**: the
EEG samples and the stimulus markers must share a **common clock domain** so that
"this brain response happened N ms after that stimulus" is meaningful. See
[§4 Clock synchronization](#4-clock-synchronization-critical).

## 2. Tech stack

| Concern                  | Choice                                                                 |
| ------------------------ | ---------------------------------------------------------------------- |
| Language                 | C++20                                                                  |
| Build system             | CMake (≥ 3.25), Ninja recommended                                      |
| Experiment file format   | Protocol Buffers (proto3) — see `protoFiles/neuronide.proto`           |
| Device config format     | JSON (`config.json`) parsed with [nlohmann/json](https://github.com/nlohmann/json) |
| EEG acquisition          | [LSL — Lab Streaming Layer](https://github.com/sccn/liblsl) (`liblsl`) |
| Rendering / windowing    | SDL2 + SDL2_image + SDL2_ttf (2.20 or newer), with vsync               |
| Inter-thread queues      | [moodycamel ConcurrentQueue](https://github.com/cameron314/concurrentqueue) (lock-free) |
| Logging                  | [Quill](https://github.com/odygrd/quill) (asynchronous), to stderr — see §3 |
| Recording formats        | CSV, FIFF (own writer), EDF+ / BDF+ via [EDFlib](https://gitlab.com/Teuniz/EDFlib) — see §5 "Output formats" |
| Python scripting         | Embedded Python 3 (3.9 or newer; the lab PCs' version is not decided) via [pybind11](https://github.com/pybind/pybind11) (`PythonInterpreter`; no component runs scripts yet) |
| Testing                  | GoogleTest + CTest                                                     |
| Tooling                  | clang-format, clang-tidy, gcovr (coverage)                             |

`liblsl`, `concurrentqueue`, `nlohmann/json`, `quill`, `pybind11`, `EDFlib` and `googletest` are
fetched automatically by CMake (`FetchContent`). SDL2, Protobuf and Python (with its
development files) are expected to be installed on the system.

## 3. Architecture

The runtime starts by parsing the experiment file into a **Scene**, then runs the
experiment across cooperating threads coordinated by a top-level `Runtime` object.
The design is an **ECS** (entity component system): a scene holds entities, the
components attached to them (data), resources (one per type) and systems (the behavior).

### Data flow

```mermaid
flowchart LR
    File[Experiment file<br/>protobuf] --> Parser
    Parser -->|builds| Scene

    subgraph Threads
        Renderer
        LSLReader
        DataWriter
    end

    Scene --> Renderer
    Cap[EEG headset<br/>LSL stream] --> LSLReader

    Renderer -->|Marker| MQ[(markerQueue)]
    LSLReader -->|EEGData| EQ[(eegQueue)]

    EQ --> DataWriter
    MQ --> DataWriter
    DataWriter --> Out[Output file<br/>CSV / FIFF / EDF+ / BDF+]
```

- **Parser** reads the protobuf experiment file and produces an `ecs::Scene`
  (one entity per scene object). Stateless entry point: `Parser::parse(path)`.
- **Renderer** owns the SDL window, runs the frame loop, and uses **vsync**
  so it can timestamp markers at the *actual* moment of screen refresh. Systems
  add marker names to the `FrameMarkers` resource; the Renderer stamps them with
  `lsl::local_clock()` right after `SDL_RenderPresent` and pushes `Marker`s onto
  `markerQueue`.
- **LSLReader** resolves and subscribes to the EEG LSL stream and continuously
  pushes `EEGData` samples onto `eegQueue`. It forwards **only the channels the
  device config enables** (see [§5 Configuration boundary](#5-configuration-boundary-protobuf-vs-json)),
  in config declaration order.
- **DataWriter** drains both queues and writes them to disk via a pluggable
  formatting strategy (CSV, FIFF, EDF+ or BDF+, see [Output formats](#output-formats)).

The two queues (`eegQueue`, `markerQueue`) are the only shared state between
threads and are **lock-free** (`moodycamel::ConcurrentQueue`). Producers
(Renderer, LSLReader) never block on consumers (DataWriter).

### ECS and the experiment

Two layers, kept apart:

- `ecs/` is the framework, with nothing about experiments in it.
- `experiment/` is what an experiment is made of: `components/`, `resources/`, `assets/`
  and `systems/`.

**The framework.**

| Piece | What it is |
| --- | --- |
| `ecs::Scene` | Owns entities, components, resources and systems. `createEntity`, `addComponent`, `addSystem`, `runPhase`, `fetch`. |
| Component | A type derived from `ecs::Component`. `using Requires = ecs::Requirements<...>;` adds the components it needs, default-constructed. `initialize(Scene&)` runs before the first one of its type is added, and is where it registers systems. A type with an `id` string field or `componentId()` is keyed by that string. |
| Resource | One object per type (or per string id), in `scene.resources()`. |
| System | A function run in a phase, by priority (lower first). Its parameters are injected: `Query<...>`, `Resource<T>`, `EventReader<T>`, `EventWriter<T>`, `Stream<T>&`, `AssetStore<T>&`, `Scene&`. |
| `Stream<T>` | Calls its listeners as soon as a value is fired. |
| Events | `EventWriter<T>` / `EventReader<T>`: read in the frame after they are sent. Not used by the experiment yet. |
| `AssetStore<T>` | Loads each key once (`AssetLoader<T>`) and shares it as `ecs::Handle<T>`. |

Adding a component can move others of the same type in memory, so do not keep a component
pointer across an add. Keep the `Entity` and look it up.

**A frame** is run by the `Renderer`:

| Phase | What the experiment does in it |
| --- | --- |
| `PreUpdate` | Delivers events sent in the frame before. |
| `Update` | `Blink` and `Lifetime` advance by `Time::deltaSeconds`. |
| `PostUpdate` | Fires `Shown` / `Hidden` for every change of `Appearance::visible`. |
| `Render` | `Sprite` (priority 0) and `Text` (priority 100) draw. |

Then the frame is presented and the collected markers are stamped.

**Components of an experiment.** `setUpScene()` inserts the resources and global systems,
and `createObject()` gives every object a `Name`, a `Transform` and an `Appearance`.

```mermaid
classDiagram
    class Appearance {
        bool visible
        bool lit
        double opacity
    }
    class Transform
    class Sprite
    class Text
    class Blink
    class Lifetime
    class MarkerEmitter

    Sprite ..> Transform : requires
    Sprite ..> Appearance : requires
    Text ..> Transform : requires
    Text ..> Appearance : requires
    Blink ..> Appearance : requires
    Lifetime ..> Appearance : requires
```

- `visible` says whether the object is shown; changing it emits `activate` / `deactivate`
  markers. `lit` is for flicker: `Blink` writes it and it emits nothing.
- Objects are drawn in the order their components were added, which is file order. All
  texts are drawn above all sprites.

**Loading.** `Parser::buildComponent` turns each proto component into an ECS component and
validates its values. A new component type needs a case there. A relative asset path in the
`.neuroz` is taken relative to the folder holding the `.neuroz`, and an absolute one is used
as-is. Marker bindings are connected once every object exists (`connectMarkers`).

Images are decoded during parsing, once per file however many sprites show it, and text is
rendered to pixels during parsing too. `uploadAssets()` creates their textures before the
first frame, so uploads never delay the first stimulus frame and its marker, and again after
`SDL_RENDER_DEVICE_RESET`, which loses every texture. The decoded pixels are kept for that.
SDL frees a renderer's textures along with it, so a texture keeps its render target alive.

Anything that can fail on bad input (a missing image, for instance) fails during
parsing, before the window opens. The window is created hidden and shown only once the
scene is on the GPU, so a failed upload (an image larger than the GPU's texture limit)
doesn't flash it at the participant either. A sprite or text that fails to draw stops the
run before its frame is presented and marked.

### Core data structures

```cpp
struct EEGData {                 // one EEG sample
    double              timestamp;   // in the local_clock() domain (see §4)
    std::vector<double> channels;    // enabled channels only, in config order (see §5)
};

struct Marker {                  // one experiment event
    std::string eventName;
    double      timestamp;       // local_clock() at vsync
};
```

### Logging

Diagnostics go to **stderr** through [Quill](https://github.com/odygrd/quill). The
calling thread only copies the message into a queue; a backend thread formats and
writes it, so the render and acquisition threads never wait on I/O to log.

```
2026-10-13 16:43:15.852 WARNING  [lslreader] Stream 'obci_eeg1' lost (...); re-resolving
```

- Log through `logging::logger(logging::Subsystem::…)` from `<logging/Logging.hpp>`
  with Quill's `LOG_DEBUG` … `LOG_CRITICAL` macros and `{}` placeholders. The
  subsystem is printed in brackets, so messages need no `"LSLReader:"`-style prefix.
  Do not write to `std::cout` / `std::cerr`; the usage text is the one exception.
- `main()` holds a `logging::Session` for the whole run: it starts the backend and
  writes out every queued message on exit. Tests get one from `tests/utils/TestMain.cpp`.
- The level is `info` unless `NEURONIDE_LOG_LEVEL` sets another (`debug`, `warning`,
  `none`, …); an unknown value is reported and ignored.
- A crash (SIGSEGV, SIGABRT, …) still flushes the log. SIGINT and SIGTERM are left
  to SDL, which turns them into `SDL_QUIT`, so a stopped run still closes its recording.
- Nothing is logged per frame or per sample. Either log an error or throw it, not
  both — except on a worker thread, where the log records *when* it failed.
- Embedded Python logs too: each line it `print()`s is an `INFO` line under `[script]`,
  and each line it writes to `sys.stderr` a `WARNING`. When Python starts, the runtime
  seeds its `random` module afresh and logs the seed, so a run's draws can be repeated.

## 4. Clock synchronization (critical)

EEG analysis depends on EEG samples and stimulus markers being **comparable in
time**. The Renderer stamps markers with `lsl::local_clock()` (this machine's
clock). LSL `pull_sample()`, however, returns timestamps in the **sender's** clock
domain. If left unconverted, samples and markers would live in different clocks
and could not be aligned.

`LSLReader` therefore enables LSL inlet **post-processing**
(`post_clocksync | post_dejitter | post_monotonize`) so the timestamps it stores
are already mapped into the local `lsl::local_clock()` domain — the same clock the
Renderer uses. This is the single most important correctness property of the data
path.

## 5. Configuration boundary: protobuf vs JSON

The runtime is fed by **two** config inputs and they are not interchangeable.
The split is deliberate and should be respected when adding new settings,
otherwise the same experiment stops being portable between labs.

> **The rule:** the **protobuf experiment file** describes *what the experiment
> does*; the **device `config.json`** describes *what the hardware is*.
> A new field belongs in protobuf if changing it changes the experiment's meaning
> for analysis, and in JSON if it only changes how this particular machine
> acquires or stores the data.

| Goes in the protobuf experiment file (`.neuroz`)          | Goes in the device config (`config.json`)                          |
| --------------------------------------------------------- | ------------------------------------------------------------------ |
| Experiment name, scene objects, transforms, visibility      | Device name, montage standard (`10-20`, …)                          |
| Components and their parameters (e.g. blink frequency)      | LSL stream identity: `name`, `type`, `source_id`                     |
| Stimulus timing, trial structure, marker/event names        | Expected stream shape: channel count, sample rate                    |
| Anything the editor authors and versions with the study     | Channel table: index, label, enabled, unit                           |
|                                                             | Reference / ground electrodes, impedance check thresholds            |
|                                                             | Participant display: monitor, fullscreen, window size (`display`)    |
|                                                             | Output format for `DataWriter` (`output.format`)                     |

Consequences of the split:

- The same experiment file runs on a different cap by swapping only
  `config.json` — no re-export from the editor.
- The runtime can validate the incoming LSL stream (channel count, sample rate)
  **before** the experiment starts, because expectations are declared per device.
- Electrode-level knowledge (which channel is `Oz`, which are enabled) lives in
  one place, so `LSLReader` and, later, `DataWriter` agree on channel order.

The JSON is parsed **1:1** into `DeviceConfig`: every JSON key maps onto exactly
one field, and nesting in the file is the nesting in the struct. Keep it that
way — `channels` is a top-level key, so it is a top-level `DeviceConfig` field
(not tucked under `lsl`), even though `LSLReader` is its main consumer.

```jsonc
{
  "config_version": "1.1",              // "MAJOR.MINOR", checked first (see below)
  "device_name": "OpenBCI Cyton 8ch",
  "montage_standard": "10-20",
  "lsl_stream": {                       // -> DeviceConfig::lsl (LSLConfig)
    "name": "obci_eeg1",
    "type": "EEG",
    "source_id": "cyton-a1b2c3",
    "expected_channel_count": 8,        // must equal channels.size()
    "expected_sample_rate_hz": 250
  },
  "reference": { "label": "linked_mastoids", "scheme": "physical" },
  "ground": { "label": "Fpz" },
  "channels": [                         // -> DeviceConfig::channels
    { "index": 0, "label": "Fz", "enabled": true,  "unit": "microvolts" },
    { "index": 1, "label": "Oz", "enabled": false, "unit": "microvolts" }
    // ... one entry per expected_channel_count, indices unique and in range
  ],
  "impedance_check": { "supported": true, "threshold_kohm": 5.0 },
  "display": {                          // -> DeviceConfig::display; every key optional
    "index": 1,                         // monitor facing the participant (default 0)
    "fullscreen": true,                 // native-resolution fullscreen (default true)
    "width": 1280, "height": 720        // window size, used only when not fullscreen
  },
  "output": { "format": "csv" }         // -> DataFormatStrategyFactory: "csv" (default), "fif", "edf", "bdf"
}
```

`config_version`, `device_name`, `montage_standard`, `lsl_stream` and `channels`
are required; `reference`, `ground`, `impedance_check`, `display` and `output`
default when absent. Unlike the other optional sections, each key inside `display`
is optional on its own (`"display": { "index": 1 }` is complete). If `output` is
present it must carry a non-empty `format`; whether that
format is *known* is decided by `DataFormatStrategyFactory` when the writer is
built, not by config validation.
Channels with `"enabled": false` stay in the config (they document the cap) but
are **not** acquired: `LSLReader` drops them from every sample.

### Output formats

| `output.format` | File               | Strategy             | Contents |
| --------------- | ------------------ | -------------------- | -------- |
| `csv` (default) | `<stem>.csv`       | `CSVFormatStrategy`  | one row per EEG sample and per marker, with its LSL timestamp |
| `fif` / `fiff`  | `<stem>.raw.fif`   | `FIFFFormatStrategy` | raw FIFF for `mne.io.read_raw_fif`: the enabled channels as EEG, in volts; markers as MNE annotations |
| `edf`           | `<stem>.edf`       | `EDFFormatStrategy`  | EDF+ (continuous): 16-bit samples in µV; markers as EDF+ annotations |
| `bdf`           | `<stem>.bdf`       | `EDFFormatStrategy`  | BDF+ (continuous): the same with 24-bit samples |

Plain EDF and BDF are not offered: they have no annotations, so the markers
would be lost.

Common to FIFF, EDF+ and BDF+:

- Only *enabled* channels are stored, in config order.
- Channel units must be voltages (`volts`, `millivolts`, `microvolts`, `nanovolts`,
  or `V` / `mV` / `uV` / `µV` / `nV`, any case). These formats store a physical
  scale, so any other unit is rejected before the window opens.
- None of them has per-sample timestamps. The rate is `expected_sample_rate_hz`,
  and each marker's onset is its LSL timestamp placed between the recorded
  samples' timestamps (`SampleTimeline`), so device clock drift does not shift it.
- Markers without a name are stored as `unknown`. Markers are written only when
  the recording is closed, so a run that crashes loses them.

FIFF notes:

- Channel labels hold 15 ASCII characters; other characters become `?` and longer labels are
  cut (with a warning).
  Marker names keep every character (MNE decodes non-Latin-1 characters from
  `&#NNNNNN;` references).
- EEG goes to disk in buffers of about one second. A run that crashes leaves a
  file MNE still reads (with a warning) up to the last buffer.

EDF+ / BDF+ notes (written through [EDFlib](https://gitlab.com/Teuniz/EDFlib), BSD-3-Clause):

- Signals are labelled `EEG <label>` (16 ASCII characters at most; longer or
  non-ASCII labels are changed, with a warning), in µV. EDF covers ±3276.8 µV in
  0.1 µV steps, BDF ±262144 µV in 1/32 µV steps. Samples are rounded to the
  nearest step, and samples outside the range are clipped, with a warning. NaN samples are stored
  as 0, with a warning.
- Data records are the shortest of at least 0.1 s that hold a whole number of
  samples (25 samples at 250 Hz, 32 at 256 Hz). A rate no record of up to 60 s
  fits is rejected. Only whole records are written, so the last fraction of a
  record is dropped (logged).
- EDF+ stores one marker per data record per annotation signal. The files have
  8 annotation signals, so a recording holds at most 8 markers per record: 80
  per second on average at 0.1 s records. Extra markers, and markers before the first sample (EDF+ onsets
  cannot be negative), are dropped with a warning. Marker names are cut to 40
  bytes, at a character boundary.
- The start time is written in UTC. EDF's start time has no time zone and the
  spec calls it local time, but MNE reads it as UTC, and FIFF stores UTC.
- The patient and recording fields stay anonymous (`X`): subjects' personal data
  never goes into recordings.
- EDFlib opens files by path and overwrites them, so the strategy first creates
  the file exclusively (failing if it exists) and then lets EDFlib open it.
- A crashed run leaves a file without its record count and markers.

**Why our own FIFF writer instead of MNE-CPP.** Writing raw FIFF takes a few
dozen fixed-layout tags; we checked our files against MNE-Python's reader. MNE-CPP's
`fiff` library would be far heavier than that:

- **It needs Qt.** `fiff` links MNE-CPP's `utils` and `math` libraries, which need
  Qt ≥ 6.10 (Core, Gui, Network, Concurrent, SerialPort) plus Eigen 5. The
  runtime would ship a GUI framework to write a file. Ubuntu 24.04, which the CI
  image uses, has only Qt 6.4, so CI would have to download and install Qt
  separately (hundreds of MB).
- **Qt's license would become ours to comply with.** MNE-CPP is BSD, but Qt is
  available only under a commercial license or (L)GPLv3. Under LGPLv3 the runtime
  would have to let users swap in their own Qt build, which in practice rules
  out linking it statically, and ship its license texts. Some Qt modules are
  GPL-only, so one more `find_package` could bring in GPL terms. We would also
  have to keep checking all this every time MNE-CPP changes its Qt requirements.
- **It would not cover markers anyway.** MNE-CPP 2.4 cannot write annotation
  blocks into FIFF, so that part would be hand-written regardless.

### Validation contract

Mapping and validation are separate jobs. `ConfigParser` only turns JSON into
structs — presence of keys, types, array shape. Every *semantic* rule (non-empty
stream identity, positive rate, channel count matching the stream, unique
in-range indices) lives on the config types themselves as `validate()`, because
none of those rules are about JSON and they must hold for any producer:

```cpp
DeviceConfig config = ConfigParser::parse("config.json");  // already validated
```
```cpp
DeviceConfig config;      // hand-assembled: no guarantees
config.lsl.name = ...;
config.validate();        // throws std::invalid_argument on the first broken rule
```

**A `DeviceConfig` returned by `ConfigParser` has passed `validate()`. One you
assemble yourself has not** — call it before handing the config to a consumer.
`LSLReader` validates in its constructor rather than trusting its caller, since
it indexes into raw samples with the configured channel offsets.

Rules that need more context than the config carries stay with the consumer, not
in `validate()`: "at least one channel is enabled" is an `LSLReader` precondition
(a fully disabled cap is a valid *config*, just nothing to acquire), and
"stream shape matches the live LSL stream" can only be checked against a resolved
stream at runtime.

### Schema versioning

`config_version` is `"MAJOR.MINOR"` and is the **first** thing `ConfigParser`
validates — on an unsupported schema every later complaint would be a misleading
"missing field" message instead of "your config is newer than this runtime".

- **MAJOR** — breaking change: a field moved, was renamed, or changed meaning.
  A runtime rejects any major other than `ConfigParser::kSupportedConfigMajor`.
- **MINOR** — additive, backward-compatible change: new optional keys. Any minor
  of the supported major is accepted, and unknown keys are ignored, so a `1.7`
  file still runs on a runtime that only knows `1.0`.
- A version that cannot be compared (`"1"`, `"v1"`, `"1.2.3"`, empty) is rejected
  rather than assumed — an unparseable version is worse than none.

Bump MINOR when adding optional keys, MAJOR when moving or renaming any existing
one, and raise `kSupportedConfigMajor` in the same commit that lands the breaking
parser change.

## 6. Thread lifecycle conventions

Threads use C++20 `std::jthread` + `std::stop_token` for cooperative cancellation.
Two ownership patterns are in use:

- **Self-owned thread** (`LSLReader`, `DataWriter`): the class owns its `jthread`.
  `start(...)` spawns the worker (and first calls `stop()` so it is restartable);
  `stop()` requests stop, joins, and releases resources; the destructor calls
  `stop()`. The worker loop body takes the `stop_token`.
- **Caller-owned thread** (`Renderer`): the class exposes `render(stop_token)` and
  the *caller* owns the thread driving it. This makes the loop trivially testable
  by passing an injected `std::stop_source`.

`LSLReader` additionally resolves its stream **lazily on the worker thread** (so
`start()` returns immediately instead of blocking the runtime while waiting for the
cap), uses a **blocking pull with a finite timeout** (no busy-wait, low latency,
periodic stop-token checks), and catches `lsl::lost_error` to re-resolve a dropped
stream rather than letting an exception terminate the process. Recovery is
deliberately *ours*: the inlet is created with liblsl's `recover` flag **off**, so
a lost cap surfaces as `lsl::lost_error` instead of being silently reconnected, and
the re-resolved stream is re-validated (channel count, sample rate) before
acquisition continues. Config errors (mismatched stream shape, no enabled channels)
stay fatal — they are logged and the worker exits instead of retrying forever.

`LSLReader` reports where it is as a typed `AcquisitionState`: `Idle` → `Resolving`
→ `Streaming` (set on the first *queued sample*, not on resolve), back to
`Resolving` after a lost stream, or `Failed` for good. `waitWhileResolving(deadline,
stop_token)` blocks until the state changes; `failure()` holds the reason, and an
optional callback passed to `start()` fires once on the reader thread on failure.
A `Failed` state survives `stop()` so the reason can be read after joining.

### `Runtime::run()` sequence

`Runtime` builds everything that can reject the configuration (both config files,
output directory, format strategy, `LSLReader`) **before** it creates the window, so a
bad config never flashes a window at the participant. `run()` then:

1. **Acquisition gate.** Starts `LSLReader` and waits for the first EEG sample,
   handling window events meanwhile. **No stimulus is shown without EEG**: a stream
   that fails validation, or delivers nothing within the acquisition timeout
   (default 30 s), throws; closing the window or `requestStop()` returns without
   recording.
2. **Recording.** Creates `<experiment>_<YYYYMMDDTHHMMSS>[_N].<ext>` in the output
   directory and runs the render loop. Format strategies must create the file
   exclusively — an existing recording is never overwritten.
3. **Shutdown.** Stops `LSLReader`, then `DataWriter` (producer before consumer, so
   the writer drains everything). If acquisition failed for good mid-experiment,
   the failure callback has already stopped the render loop, and `run()` throws
   once the recording is closed.

`run()` is single-shot and must be called on the thread that constructed the
`Runtime` (SDL handles window events only there); both are enforced with
`std::logic_error`. The default render target opens the window (hidden until the
scene is uploaded) on `display.index` and **refuses to run without vsync** — SDL silently drops
`PRESENTVSYNC` when the driver can't honour it, and marker timestamps are only
correct when `SDL_RenderPresent` waits for the refresh.

## 7. Implementation status

| Area / class                | Status        | Notes                                                        |
| --------------------------- | ------------- | ------------------------------------------------------------ |
| `Parser`                    | Implemented   | protobuf → `ecs::Scene`                                      |
| ECS (`ecs/`)                | Implemented   | entities, components, resources, systems, events, streams, assets (see §3) |
| Experiment components       | **Partial**   | see [Components](#components)                                |
| `Renderer`                  | Implemented   | SDL + vsync, runs the phases, marker timestamping            |
| `LSLReader`                 | Implemented   | LSL inlet → `eegQueue`, clock-synced (see §4); driven by `DeviceConfig`, enabled channels only, re-resolves lost streams, reports `AcquisitionState` |
| `ConfigParser`              | Implemented   | `config.json` → `DeviceConfig` (1:1 mapping, major-version checked, see §5), nlohmann/json |
| Config `validate()`         | Implemented   | semantic rules on the config types themselves, independent of JSON (see §5) |
| `DataWriter`                | Implemented   | strategy-based; `CSVFormatStrategy`, `FIFFFormatStrategy`, `EDFFormatStrategy` (see §5 "Output formats") |
| `DataFormatStrategyFactory` | Implemented   | `output.format` → format strategy; unknown formats rejected  |
| Logging                     | Implemented   | Quill, one logger per subsystem, stderr (see §3) |
| `PythonInterpreter`         | Implemented   | embedded Python, owned by `Runtime` and declared before the scene; seeds `random` and logs the seed; `print()` and `sys.stderr` go to the log (see §3). Nothing runs scripts until the script system is redesigned |
| `Runtime` orchestration     | Implemented   | owns SDL session, parses both config files, gates the experiment on live EEG, records to a fresh file, drives the render loop, stops workers (see §6) |

### Components

The MVP set of components an experiment is built from, and where each one stands.
Updated **2026-12-30** for the move to ECS. Update the row in the same PR that changes it.

| Component | What it does | Proto (`neuronide.proto`) | C++ (`experiment/components/`) | Status | Tracking |
| --- | --- | --- | --- | --- | --- |
| Transform | Position, size, rotation. One per object. x/y is the top-left corner in window pixels, rotation is degrees clockwise about the centre. | `SceneObject.transform`, a field rather than a `Component` | `Transform` | **Partial**: every object has one (all zeros when the file has none). A sprite with an image, or any text, needs a positive size and finite values, or the parse fails | — |
| Appearance | Whether and how an object is shown. | `SceneObject.is_visible` | `Appearance` | **Partial**: `visible`, `opacity` (0 to 1) and `lit` (flicker). Only `visible` comes from the file | — |
| Sprite | Draws an image: visual stimuli, photos, icons. | `SpriteRenderer` (`renderer = 1`), `img_path`. The runtime does not read `texture_path` | `Sprite` | **Implemented**: any SDL2_image format (PNG, JPEG, …), stretched over the Transform and rotated. Decoded at parse time, so a missing or unreadable file stops the run before the window opens. Objects showing the same file share one decoded image. An empty `img_path` draws nothing | [#17][rt-17], [backend#25][be-25] |
| Text | Draws text in a chosen font and size: instructions, letters, numbers. | `TextRenderer` (`text = 2`), `text`, `font_path`, `font_size` | `Text` | **Implemented**: white, because the message has no text color. `font_size` is the em size in pixels (1 to 4096) and the text is never stretched: it is centred in the Transform and rotates about its centre, with smooth edges. It wraps between words at the Transform's width and splits a word only when the word alone is wider than the box. Spaces at the ends of lines are dropped, so each line is centred by what is visible. A character wider than the box, or text taller than it, runs past it, with a warning. Control characters other than line breaks are drawn as spaces. An empty `font_path` uses the built-in DejaVu Sans; a named font that is missing or unreadable stops the run before the window opens. Empty text draws nothing. `setText()` changes the text during a run, at the cost of one render and upload; if it fails, the old text stays | [#18][rt-18], [backend#25][be-25] |
| Blink | Flickers the object at a set frequency in Hz. The basis for SSVEP. | `BlinkComponent` (`blinker = 3`) | `Blink` | **Partial**: sums the frame deltas into a phase and the object is lit while `sin(2π·f·t) >= 0` (starts lit). Writes only `Appearance::lit`. Restarts lit when the object is shown again. A frequency that is 0, negative or not finite means no blinking, and the parser warns about it. Not frame-locked yet (see open questions) | [#16][rt-16] |
| MarkerEmitter | Emits an LSL marker on a scene event, ideally when an object appears or disappears. | `MarkerEmitterComponent` (`marker_emitter = 5`). Missing from the backend's copy | `MarkerEmitter` | **Implemented**: binds to an object's `activate`, `deactivate` and `expire` events (the `Shown`, `Hidden` and `Expired` streams). `activate` and `deactivate` fire in the first frame the object is visible and in the first frame it is hidden again, so the marker is stamped with the flip that shows or hides it. An object visible from the start fires `activate` in the first frame. Flicker fires neither. A binding to an unknown object or event, or to `expire` on an object without Lifetime, fails at parse time | [#42][rt-42], [backend#23][be-23] |
| Lifetime | Keeps the object visible for N ms, then hides it. | `LifetimeComponent` (`lifetime = 6`), `duration_ms`. Missing from the backend's, launcher's and frontend's copies | `Lifetime` | **Partial**: hides its object `duration_ms` after it is shown, firing `expire` before `deactivate`. `duration_ms` is 1 ms to 24 h; anything else stops the run at parse time. The countdown sums the frame deltas and restarts whenever the object is hidden. It never shows the object, and a blinker on it does not pause it. Not yet: frame-locked timing (see open questions). The editor cannot produce it until the proto change reaches the other repos | [#46][rt-46] |
| ResponseListener | While its object is visible, records which key was pressed and the reaction time. | — | — | **Not started** | — |
| Script | Custom logic in Python, outside the standard components. | `ScriptComponent` (`script = 4`), `script_path` | — | **Not supported**: removed in the move to ECS. The parser rejects an experiment that has one, so it never runs without its logic. To be redesigned so scripts can define their own components and systems | [#44][rt-44], [backend#25][be-25] |
| AudioSource | Plays a sound. Possibly post-MVP. | — | — | **Not started** | — |

- **Implemented**: behaviour complete, covered by tests.
- **Partial**: exists, with the gaps listed in its row.
- **Not supported**: the proto message exists, and the parser rejects it.
- **Not started**: neither a proto message nor a class. Adding the message comes first and
  is a cross-team change (backend proto and dataclasses, launcher copy, frontend editor; see
  `CLAUDE.md`).

#### Open questions before the remaining components

- **Event sources.** `MarkerEmitter` binds to `activate`, `deactivate` and `expire`. The
  obvious next source is a ResponseListener response.
- **Frame-locked timing.** The screen only changes at vsync, and markers are stamped there.
  Flicker phase and Lifetime durations should come from the frame being presented (frame
  count × refresh period), not from summing `Time::deltaSeconds`. That value is a loop
  delta measured at the top of the loop, so it jitters, and a frame near an on/off edge
  can land on either side. Frequencies above half the refresh rate can't be shown at all
  and should be rejected. Dropped frames should be detected and logged.
- **Input and reaction time.** The render loop polls SDL events itself and handles only
  `SDL_QUIT` and render device resets, and no resource carries input. ResponseListener needs
  key events passed in, stamped with when the key was pressed, not with the vsync time the
  Renderer gives markers. With one poll per frame, reaction-time resolution is one frame
  (~16.7 ms at 60 Hz). One option is to record the response as a marker (e.g. `response:<key>`)
  with its own timestamp and compute reaction time offline against the onset marker.
- **Draw order.** Texts are always above sprites. Letting experiments choose would take a
  layer value and one shared draw system.
- **Media files.** Sprite, Text (fonts), scripts and audio all reference files by path. The
  runtime resolves relative paths against the `.neuroz` folder (see
  [ECS and the experiment](#ecs-and-the-experiment)), but assets can't be uploaded or exported
  yet ([backend#25][be-25]). Until they can, the launcher has to place them next to the
  `.neuroz` by hand.
- **Transform units.** `Transform` is in window pixels, so a stimulus's physical size depends
  on the lab monitor, which comes from `config.json`. Decide whether to stay with pixels or
  move to normalized or visual-angle units before more renderers land.

[rt-16]: https://github.com/KN-Neuron/Neuron-IDE-runtime/issues/16
[rt-17]: https://github.com/KN-Neuron/Neuron-IDE-runtime/issues/17
[rt-18]: https://github.com/KN-Neuron/Neuron-IDE-runtime/issues/18
[rt-42]: https://github.com/KN-Neuron/Neuron-IDE-runtime/issues/42
[rt-44]: https://github.com/KN-Neuron/Neuron-IDE-runtime/issues/44
[rt-46]: https://github.com/KN-Neuron/Neuron-IDE-runtime/issues/46
[be-23]: https://github.com/KN-Neuron/Neuron-IDE-backend/issues/23
[be-25]: https://github.com/KN-Neuron/Neuron-IDE-backend/issues/25

## 8. Repository layout

```
Neuron-IDE-runtime/       # the C++ runtime (git repo)
  ├── README.md             # this file, code context
  ├── CMakeLists.txt        # top-level: deps, warnings, static analysis, coverage
  ├── cmake/                # Dependencies / CompilerWarnings / StaticAnalysis / Coverage / EmbedDefaultFont
  ├── assets/fonts/         # the font compiled into the binary, with its license
  ├── ci/                   # Dockerfile (CI's image), checks.sh (CI's checks), run-locally.sh (§9 "Running CI locally")
  ├── protoFiles/
  │   ├── neuronide.proto   # experiment file schema
  │   └── tests/            # .pbtxt fixtures + compiled .pb
  ├── include/              # public headers, mirrored by src/
  │   ├── data_structures/  # EEGData, Marker
  │   ├── config/           # ConfigParser + DeviceConfig / LSLConfig / ChannelConfig / ConfigVersion
  │   ├── parser/           # Parser
  │   ├── ecs/              # the ECS framework
  │   ├── experiment/       # components/, resources/, assets/, systems/
  │   ├── scene/            # Bitmap, Font, Image, the default font
  │   ├── renderer/         # Renderer
  │   ├── lslreader/        # LSLReader
  │   ├── datawriter/       # DataWriter, IDataFormatStrategy, CSV/FIFF/EDF format strategies
  │   ├── logging/          # subsystem loggers + logging Session (Quill)
  │   ├── scripting/        # PythonInterpreter (embedded Python)
  │   └── Runtime.hpp
  ├── src/                  # one CMake subdirectory (library) per module
  └── tests/
      ├── unit_tests/       # CTest label: "unit"
      ├── component_tests/  # CTest label: "component"
      ├── cli_tests/        # CTest label: "cli" — runs the NeuronIDE binary
      └── utils/            # shared helpers, test main()
```

Each `src/<module>/` builds a library; `runtime_core` links them together
and the `NeuronIDE` executable links `runtime_core`.

## 9. Build, test, and tooling

All commands are run from the `Neuron-IDE-runtime/` directory.

### Dependencies (Linux)

On Ubuntu 24.04, the release CI runs on (see [`ci/Dockerfile`](ci/Dockerfile)):

```bash
sudo apt update
sudo apt install cmake ninja-build clang-format-20 clang-tidy-20 libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev protobuf-compiler python3-dev gcovr
# GTest, LSL, concurrentqueue, nlohmann/json, Quill and pybind11 are fetched automatically by CMake.
```

### Dependencies (macOS)

With the Command Line Tools (`xcode-select --install`) and [Homebrew](https://brew.sh/):

```bash
brew install cmake ninja sdl2-compat sdl2_image sdl2_ttf protobuf python gcovr llvm@20
```

`llvm@20` is only needed for `cmake --build build --target format`, which finds it where
Homebrew puts it. The other dependencies are fetched by CMake, as on Linux.

### Running CI locally

CI runs the checks in [`ci/checks.sh`](ci/checks.sh) inside the image built from
[`ci/Dockerfile`](ci/Dockerfile), published as `ghcr.io/kn-neuron/neuron-ide-runtime-ci` and
tagged with the file's git hash. To run the same checks on your working tree in the same image
(needs Docker):

```bash
ci/run-locally.sh               # all of them: format, test (build, tests, coverage), tidy
ci/run-locally.sh format tidy   # only these
```

It builds into `build-ci/`, not your `build/`. `tidy` checks the files changed since your branch
left `origin/main`, as CI does on a pull request; with no `origin/main`, or a changed
`.clang-tidy`, it checks every file. When it can't pull the image from ghcr.io (CI publishes an
edited `ci/Dockerfile` only once it runs on it, and a private package needs `docker login
ghcr.io`), the script builds it from the Dockerfile.

For a shell in the image:

```bash
docker run --rm -it --user "$(id -u):$(id -g)" -v "$PWD":/src -w /src \
  ghcr.io/kn-neuron/neuron-ide-runtime-ci:$(git hash-object ci/Dockerfile)
```

A new build dependency goes into `ci/Dockerfile` (and the `apt install` line above); a new check
goes into `ci/checks.sh` and a step in [`.github/workflows/ci.yml`](.github/workflows/ci.yml).

### Configure & build

Use the [Ninja](https://ninja-build.org/) generator: it builds on all CPU cores by default and
rebuilds only what changed.

```bash
cmake -B build -G Ninja
cmake --build build
./build/src/NeuronIDE config.json experiment.neuroz  # waits for the EEG stream, then records and runs the experiment
```

`-G Ninja` is needed only the first time you configure a build directory; CMake remembers it.
A `build/` already configured with the default generator (Make) can't be switched, so delete it
first (`rm -rf build`). If you stay on Make, build with `cmake --build build --parallel`;
without `--parallel`, Make compiles one file at a time.

`NeuronIDE` takes the path to a device `config.json` (defaults to `config.json` in
the working directory).

#### Faster builds without clang-tidy

By default clang-tidy runs on every file during the build and takes several times longer than
compiling it. While iterating, turn it off. The setting is remembered in `build/`; configure
with `=ON` to turn it back on.

```bash
cmake -B build -G Ninja -DNEURON_IDE_ENABLE_CLANG_TIDY=OFF -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build
```

CI still runs clang-tidy and fails on any warning, so run the same check before pushing: with
`ci/run-locally.sh tidy` ([Running CI locally](#running-ci-locally)), or directly. The direct
command reads the `compile_commands.json` that `CMAKE_EXPORT_COMPILE_COMMANDS` writes:

```bash
git ls-files 'src/*.cpp' 'tests/*.cpp' | xargs -P "$(nproc)" -n 1 clang-tidy-20 -p build --quiet
```

Lines like `43669 warnings generated.` count warnings in third-party headers, which
`.clang-tidy` filters out; only `error:` lines are problems.

### Tests

```bash
cd build
ctest --output-on-failure          # all tests
ctest -L unit --output-on-failure  # unit tests only
ctest -L component --output-on-failure
ctest -L cli --output-on-failure   # the NeuronIDE binary end to end
```

> Note: `LSLReader` and `Runtime` unit tests open local LSL streams and exercise a
> real outlet→inlet round-trip over loopback; they need loopback multicast to be
> available.

### Formatting & static analysis

- Style: `.clang-format` (Google base, 4-space indent, 100 col, aligned
  declarations/assignments). Checks: `.clang-tidy`
  (`bugprone-*`, `cppcoreguidelines-*`, `performance-*`, `readability-*`).
- Auto-format every tracked source/header:
  ```bash
  cmake --build build --target format
  ```
- clang-tidy runs as part of the build; see
  [Faster builds without clang-tidy](#faster-builds-without-clang-tidy) to turn it off.

### Coverage

```bash
cmake -B build -G Ninja -DNEURON_IDE_ENABLE_COVERAGE=ON
cmake --build build
cmake --build build --target coverage     # runs tests + gcovr
xdg-open build/coverage/index.html
```

### Working with protobuf fixtures

Author a `.pbtxt` (see `protoFiles/tests/test_scene.pbtxt`), then encode it:

```bash
protoc --encode=NeuronIDE.Scene protoFiles/neuronide.proto \
  < protoFiles/tests/test_scene.pbtxt > protoFiles/tests/test_scene.pb
```

## 10. Contribution conventions

- **Branches:** `<type>/<description>`, e.g. `feat/setup-project`.
- **Commits:** `<type>(optional scope): description`, e.g.
  `feat(parser): create Parser class`.
- **Types:** `feat`, `fix`, `style` (clang config), `test`, `ci` (`.github`).

