<div align="center">

# 🎙️ M5Dictaphone

**Record and play back a single audio clip on ESP32, with Arduino and M5Unified.**

![Platform](https://img.shields.io/badge/platform-ESP32-blue)
![Framework](https://img.shields.io/badge/framework-Arduino-00979D)
![M5Unified](https://img.shields.io/badge/library-M5Unified-orange)
![Tested on](https://img.shields.io/badge/used%20on-M5Stack%20StickS3-lightgrey)

[Quick start](#-quick-start) •
[Installation](#-installation) •
[API](#-api-reference) •
[WAV export](#writewav) •
[States](#-states) •
[Memory](#-audio-and-memory) •
[Limitations](#%EF%B8%8F-limitations-and-usage-rules)

</div>

---

M5Dictaphone manages the microphone, the speaker and the audio buffer. Your application decides **when** to record or play, and **how** to give feedback.

## ✨ Features

- ⚡ **Non-blocking audio**: call `update()` regularly to keep audio moving.
- 💾 **In-memory recording**: mono 16-bit PCM at 16 kHz, with a duration you choose.
- 🔍 **Zero-copy access**: read the finished clip with `getClip()`.

- 📤 **WAV export**: send the finished clip to a file or another destination with `writeWav()`, without a second audio buffer.

## 🧩 Compatibility

This initial version is used in an **M5Stack StickS3** project.

> [!NOTE]
> It has not been validated on every M5Stack device. M5Unified must support your device's microphone and audio output.

## 📦 Installation

Add the library **and M5Unified** to your project's `platformio.ini` with `lib_deps`. M5Dictaphone does not download M5Unified for you, so your project chooses its source and version.

```ini
[env]
framework = arduino
lib_deps =
    m5stack/M5Unified
    https://github.com/clementvp/M5Dictaphone.git
    ; or pin a release: https://github.com/clementvp/M5Dictaphone.git#v0.5.0
```

Without M5Unified, the build fails with `M5Unified.h: No such file or directory`. For the StickS3, use the M5Unified and M5PM1 GitHub URLs instead, as the examples do.

Complete examples for the StickS3:

| Example | What it shows |
| --- | --- |
| [Basic](examples/Basic) | Record, play and stop |
| [MicGain](examples/MicGain) | Change the microphone gain with the side button and compare |
| [SaveMemo](examples/SaveMemo) | Save a memo to LittleFS and play it again, even after a restart |

> [!IMPORTANT]
> Keep your existing board configuration. This snippet is not a complete board configuration.

## 🚀 Quick start

Use this example as your application's `src/main.cpp`.

| Button A gesture | Action |
| --- | --- |
| Hold for at least 300 ms | Start recording |
| Release | Stop recording |
| Short click | Play the clip |

> [!TIP]
> Start speaking once the long press is detected: the first 300 ms are not recorded.

```cpp
#include <Arduino.h>
#include <M5Unified.h>
#include <M5Dictaphone.h>

M5Dictaphone audio;
using Result = M5Dictaphone::Result;
using State = M5Dictaphone::State;

void setup() {
  M5.begin(M5.config());
  M5.BtnA.setHoldThresh(300);
  M5.Speaker.setVolume(230); // M5Unified playback volume, not microphone gain.

  // Always check that the hardware and memory are available.
  Result result = audio.begin(30);
  if (result != Result::Ok) {
    M5.Display.println("Audio initialization failed");
  }
}

void loop() {
  M5.update(); // Update button events.
  if (audio.state() == State::NotReady) {
    delay(1);
    return;
  }

  Result result = Result::Ok;
  if (M5.BtnA.wasHold()) result = audio.record(true);
  if (M5.BtnA.wasReleased()) audio.record(false);
  if (M5.BtnA.wasClicked() && audio.state() == State::Ready) {
    result = audio.listen();
  }

  // Required even when no one is pressing the button.
  Result updateResult = audio.update();
  if (result != Result::Ok || updateResult != Result::Ok) {
    // Your application can display or log the error here.
  }
  delay(1);
}
```

## 📖 API reference

| Method | Purpose |
| --- | --- |
| [`begin(seconds)`](#begin) | Check the hardware and allocate the buffer |
| [`setMicGain(gain)`](#setmicgain) | Optionally set the microphone gain |
| [`record(active)`](#record) | Start or stop recording |
| [`listen()`](#listen) | Play the recorded clip |
| [`listen(clip)`](#listen) | Play audio you provide |
| [`stop()`](#stop) | Stop playback |
| [`update()`](#update) | Keep audio moving |
| [`getClip(clip)`](#getclip) | Access the recorded samples |
| [`writeWav(writer, context)`](#writewav) | Export a complete WAV to a destination you provide |
| [`state()`, `hasClip()`, `reachedLimit()`, `end()`](#status-and-cleanup) | Status and cleanup |

### `begin`

```cpp
Result begin(uint32_t seconds = 30);
```

Call after `M5.begin()`. It checks that the microphone and speaker are available, then allocates one contiguous buffer for the maximum duration. It tries PSRAM first and falls back to internal RAM. It **never silently shortens** the duration.

| Call | Outcome |
| --- | --- |
| `audio.begin()` | Up to 30 seconds |
| `audio.begin(60)` | Up to 60 seconds |
| Zero duration, or a buffer size that cannot be represented | `BadDuration` |
| Full buffer cannot be allocated | `NoMemory` |
| Called again without `end()` | `Busy` |

### `setMicGain`

```cpp
void setMicGain(uint8_t gain);
```

Optional. Sets how much the microphone signal is amplified while recording (M5Unified's `magnification`).

```cpp
audio.setMicGain(32); // Twice the StickS3 default of 16.
```

- Accepts 1 to 255; `0` is ignored. On the StickS3, 16 is the default, 32 doubles the signal and 8 halves it.
- It applies from the next `record(true)` that starts a recording. It can be called before `begin()`.
- If you never call it, the library leaves the M5Unified microphone configuration untouched.
- The gain changes the recorded samples, unlike the playback volume. It amplifies background noise as well as your voice, and too much gain clips the signal.
- The setting belongs to M5Unified: it stays in place after `end()`.

### `record`

```cpp
Result record(bool active);
```

- `record(true)` starts a new recording and interrupts any ongoing playback. If a recording is already underway, it does not restart it.
- The previous clip becomes unavailable as soon as the microphone accepts the first block of the new recording.
- While a recording is being finalized, `record(true)` returns `Busy`.
- `record(false)` requests a stop. Blocks already queued for the microphone still need to finish, so keep calling `update()`.
- Reaching the duration limit automatically starts finalization.

### `listen`

```cpp
Result listen();                     // The recorded clip.
Result listen(const ClipView& clip); // Audio you provide.
```

Starts playback and returns without waiting for it to finish. The clip remains available after playback.

- Returns `NoClip` if no clip is available.
- Returns `Busy` if recording, finalization or playback is already in progress.

`listen(clip)` plays other audio, such as a memo your application saved earlier and loaded back into memory:

```cpp
// samples: your own buffer of mono signed 16-bit PCM.
M5Dictaphone::ClipView memo{samples, sampleCount, 16000};
audio.listen(memo);
```

- It behaves like `listen()`: `update()` detects the end, `stop()` stops it and `record(true)` interrupts it.
- It does not copy the audio. Keep your buffer alive and unchanged while the state is `Playing`.
- It does not read files or decode compressed audio: your application does that first.
- The recorded clip is not modified. `getClip()`, `writeWav()` and `hasClip()` still refer to it.
- `begin()` must have succeeded. Returns `NoClip` if the pointer, sample count or sample rate is zero.

### `stop`

```cpp
Result stop();
```

Stops playback immediately and returns to `Ready`. The clip is kept, and the next `listen()` plays it from the start.

- Returns `Ok` and does nothing if nothing is playing. It does not stop a recording: use `record(false)` for that.
- Returns `NotReady` before `begin()` or after `end()`.

### `update`

```cpp
Result update();
```

Call it frequently in `loop()`. It queues the next microphone blocks, finalizes recordings and detects when playback ends. The library does not create a background task to do this work.

If the microphone fails mid-recording, or the last blocks are not confirmed within 200 ms after recording stops, `update()` returns `MicError` once, then the library returns to `Ready` and keeps the audio received so far (the clip may be shorter than expected or empty). It never stays in `Finishing` indefinitely.

> [!WARNING]
> While recording, avoid long `delay()` calls, blocking network requests and slow screen redraws. If blocks are not queued in time, some audio may be lost.

### `getClip`

```cpp
Result getClip(ClipView& clip) const;
```

```cpp
M5Dictaphone::ClipView clip{};
if (audio.getClip(clip) == M5Dictaphone::Result::Ok) {
  const size_t byteCount = clip.sampleCount * sizeof(int16_t);
  // clip.samples: raw 16-bit mono PCM (no WAV header).
  // clip.sampleRateHz: sample rate (16,000 Hz).
  // Your transfer code can read byteCount bytes starting at clip.samples.
}
```

This method does not copy any audio.

| Result | When |
| --- | --- |
| `Ok` | A completed clip is available, even while it is playing |
| `NotReady` | The library is not initialized |
| `Busy` | Recording or finalizing |
| `NoClip` | No clip is available |

On error, the view is cleared.

> [!CAUTION]
> The recorder owns the buffer. While your application is using the view, do not start a new recording or call `end()`. Keep calling `update()` in `loop()`. Any transfer code stays outside the library.

### `writeWav`

```cpp
using WavWriter = bool (*)(void* context, const uint8_t* data, size_t size);
Result writeWav(WavWriter writer, void* context = nullptr) const;
```

Exports the last completed clip as a standard mono, signed 16-bit PCM WAV at 16 kHz. It sends the 44-byte WAV header first, then the sample data in chunks of up to 512 bytes. It does not re-encode the audio or allocate a second audio buffer. `getClip()` still returns raw PCM, and `listen()` does not need a WAV file.

Your application supplies the writer and chooses the destination. For example, with a writable Arduino `File` already open at the start of an empty `recording.wav`:

```cpp
#include <FS.h>
#include <M5Dictaphone.h>

M5Dictaphone::Result saveWav(const M5Dictaphone& audio, fs::File& file) {
  return audio.writeWav(
      [](void* context, const uint8_t* data, size_t size) -> bool {
        auto& out = *static_cast<fs::File*>(context);
        return out.write(data, size) == size;
      },
      &file);
}
```

The application opens and closes the file. If writing fails, discard the partial file rather than treating it as a valid recording. The same API can feed a transport, but the application handles packet sizes and delivery.

| Result | When |
| --- | --- |
| `Ok` | The writer accepted every byte of the WAV |
| `NotReady` | The library is not initialized |
| `Busy` | Recording or finalizing; wait for `update()` to finish the clip |
| `NoClip` | No finished clip is available |
| `WriteError` | The writer is null or returned `false`; some bytes may already have been written |
| `WavTooLarge` | The clip exceeds the size supported by the WAV header |

`writeWav()` is synchronous: it returns only when writing finishes or fails. The writer must consume or copy the entire chunk before returning `true`; do not retain the data pointer or call back into `M5Dictaphone` from the writer. A completed clip can also be exported during playback, but a slow writer delays the next `update()` call.

### Status and cleanup

| Method | Meaning |
| --- | --- |
| `state()` | Current state (see [States](#-states)) |
| `hasClip()` | A clip is available. This does not mean `listen()` will succeed while another operation is in progress |
| `reachedLimit()` | The available clip filled the entire allocated buffer |
| `end()` | Stops audio managed by the library, frees the buffer and discards the clip |

You can call `begin()` again after `end()`. The destructor also calls `end()`. A `M5Dictaphone` object cannot be copied.

## 🔄 States

```mermaid
stateDiagram-v2
    [*] --> NotReady
    NotReady --> Ready: successful begin()
    Ready --> Recording: record(true)
    Playing --> Recording: record(true), interrupts playback
    Recording --> Finishing: record(false) or duration limit
    Finishing --> Ready: final blocks confirmed via update()
    Ready --> Playing: successful listen()
    Playing --> Ready: end of playback detected via update(), or stop()
```

Calling `end()` from any initialized state returns to `NotReady`.

An error may leave the recorder in a different state than the normal flow shown above. Check the return values and call `state()` to see the current state.

## 🚦 Result codes

All methods return a `M5Dictaphone::Result`, except the status accessors, `setMicGain()` and `end()`.

| Result | Meaning |
| --- | --- |
| `Ok` | The action was accepted or the update succeeded. Audio may still be in progress |
| `NotReady` | Initialization has not run or has failed |
| `NoMic` | The microphone was not enabled in M5Unified when `begin()` was called |
| `NoSpeaker` | Audio output was not enabled when `begin()` was called |
| `BadDuration` | The duration is zero or too large to calculate the buffer size |
| `NoMemory` | The full buffer could not be allocated |
| `Busy` | The action is incompatible with the current state, or the library is already initialized |
| `NoClip` | No recorded clip is available |
| `MicError` | The microphone failed to start, rejected a buffer request, or its last blocks were not confirmed in time. In the last two cases during a recording, the library still finishes and keeps the audio confirmed so far |
| `SpeakerError` | The speaker failed to start or rejected a playback request |
| `WriteError` | WAV export has no writer or the writer rejected a chunk |
| `WavTooLarge` | The clip exceeds the WAV header size limit |

## 🧠 Audio and memory

Audio is **mono, signed 16-bit PCM at 16,000 samples per second**, in blocks of 1,600 samples (100 ms). It is stored as raw samples in memory, not as a WAV file.

```text
Audio memory = duration in seconds × 16,000 × 2 bytes
```

| Duration | Buffer size |
| ---: | ---: |
| 10 s | 320,000 bytes |
| 30 s | 960,000 bytes |
| 60 s | 1,920,000 bytes |

Leave enough memory for the rest of your application. The audio buffer must fit in a **single contiguous allocation**.

<details>
<summary><b>Under the hood</b></summary>

<br>

The internal microphone callback reports which blocks have actually been filled. Atomic counters pass that information to `loop()`. Your application does not need to handle those details.

</details>

## ⚠️ Limitations and usage rules

**Usage rules**

- Only one instance should control M5Unified audio.
- Call public methods from `setup()` and `loop()`, not from multiple tasks or an interrupt.
- Do not control `M5.Mic` or `M5.Speaker` independently while the library is using them. The library uses the microphone's buffer completion callback and stops the speaker before recording.

**Limitations**

- Only one clip is kept in memory. A new recording replaces the previous one.
- The clip is lost on power-off, restart or `end()`.
- No simultaneous recording and playback, automatic file creation, built-in network transfer or public sample rate setting.

**Left to your application**

- Playback volume (set it through M5Unified, the library does not).
- Choosing a microphone gain that suits your use (see [`setMicGain`](#setmicgain)).
- Button gestures, the long-press threshold and display messages.
