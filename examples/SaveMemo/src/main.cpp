// Keep one memo across restarts: raw PCM from getClip() is saved to LittleFS,
// then loaded back and played with listen(clip).
#include <Arduino.h>
#include <LittleFS.h>
#include <M5Unified.h>
#include <M5Dictaphone.h>
#include <esp_heap_caps.h>

namespace {
M5Dictaphone audio;
using State = M5Dictaphone::State;
using Result = M5Dictaphone::Result;

// Mono signed 16-bit PCM at 16 kHz, without any header.
constexpr const char* MemoPath = "/memo.pcm";
constexpr uint32_t MemoRateHz = 16000;

int16_t* memo = nullptr; // Must stay alive while it is playing.
}

void showMessage(const char* message) {
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setCursor(0, 8);
  M5.Display.println(message);
}

bool saveMemo() {
  M5Dictaphone::ClipView clip{};
  if (audio.getClip(clip) != Result::Ok) return false;
  File file = LittleFS.open(MemoPath, "w");
  if (!file) return false;
  const size_t bytes = clip.sampleCount * sizeof(int16_t);
  const bool saved = file.write(reinterpret_cast<const uint8_t*>(clip.samples), bytes) == bytes;
  file.close();
  if (!saved) LittleFS.remove(MemoPath); // Do not keep a truncated memo.
  return saved;
}

// Call only while the library is Ready: it replaces the previous buffer.
void playMemo() {
  File file = LittleFS.exists(MemoPath) ? LittleFS.open(MemoPath, "r") : File();
  const size_t bytes = file ? file.size() : 0;
  if (bytes < sizeof(int16_t)) {
    showMessage("No memo\nHold A: record");
    return;
  }
  heap_caps_free(memo);
  memo = static_cast<int16_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!memo) {
    showMessage("Not enough memory");
    return;
  }
  if (file.read(reinterpret_cast<uint8_t*>(memo), bytes) != bytes) {
    showMessage("Read error");
    return;
  }
  const M5Dictaphone::ClipView clip{memo, bytes / sizeof(int16_t), MemoRateHz};
  if (audio.listen(clip) != Result::Ok) showMessage("Playback error");
}

void setup() {
  M5.begin(M5.config());
  M5.BtnA.setHoldThresh(300);
  M5.Speaker.setVolume(230);
  M5.Display.setRotation(1);
  M5.Display.setTextSize(2);
  // true: format the data partition if it cannot be mounted. This erases it.
  if (!LittleFS.begin(true)) {
    showMessage("Storage failed");
    return;
  }
  // 30 s is 960,000 bytes, which fits in the data partition of default_8MB.csv.
  if (audio.begin(30) == Result::Ok) showMessage("Hold A: record\nTap A: play memo");
  else showMessage("Audio init failed");
}

void loop() {
  M5.update();
  if (audio.state() == State::NotReady) {
    delay(1);
    return;
  }
  const State previousState = audio.state();
  Result result = Result::Ok;
  if (M5.BtnA.wasHold()) result = audio.record(true);
  if (M5.BtnA.wasReleased()) audio.record(false);
  if (M5.BtnA.wasClicked() && audio.state() == State::Ready) playMemo();
  if (M5.BtnB.wasPressed() && audio.state() == State::Playing) result = audio.stop();

  const Result updateResult = audio.update();
  if (updateResult != Result::Ok) result = updateResult;

  const State state = audio.state();
  const bool recordingDone = state == State::Ready &&
      (previousState == State::Recording || previousState == State::Finishing);

  if (recordingDone) {
    // Saving blocks loop(), which is fine once the recording is over.
    showMessage("Saving...");
    if (!saveMemo()) showMessage("Save failed");
    else if (result == Result::MicError) showMessage("Mic error\nPartial memo saved");
    else showMessage("Saved\nTap A: play memo");
  } else if (result == Result::MicError) {
    showMessage("Mic error");
  } else if (result == Result::SpeakerError) {
    showMessage("Playback error");
  } else if (previousState != state) {
    if (state == State::Recording) showMessage("Recording...");
    else if (state == State::Playing) showMessage("Playing memo...\nSide: stop");
    else if (state == State::Ready) showMessage("Hold A: record\nTap A: play memo");
  }
  delay(1);
}
