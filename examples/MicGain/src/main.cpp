// Compare microphone gains: pick one with the side button, record, then listen.
#include <Arduino.h>
#include <M5Unified.h>
#include <M5Dictaphone.h>

namespace {
M5Dictaphone audio;
using State = M5Dictaphone::State;
using Result = M5Dictaphone::Result;

constexpr uint8_t Gains[] = {16, 32, 64}; // 16 is the StickS3 default.
constexpr size_t GainCount = sizeof(Gains) / sizeof(Gains[0]);
size_t gainIndex = 0;
}

void showMessage(const char* message) {
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setCursor(0, 8);
  M5.Display.printf("Gain: %u\n\n%s", Gains[gainIndex], message);
}

void setup() {
  M5.begin(M5.config());
  M5.BtnA.setHoldThresh(300);
  M5.Speaker.setVolume(230);
  M5.Display.setRotation(1);
  M5.Display.setTextSize(2);
  audio.setMicGain(Gains[gainIndex]);
  if (audio.begin(30) == Result::Ok) showMessage("Hold A: record\nSide: change gain");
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
  if (M5.BtnA.wasClicked() && audio.state() == State::Ready) result = audio.listen();
  // The side button stops playback, or changes the gain when idle.
  if (M5.BtnB.wasPressed()) {
    if (audio.state() == State::Playing) {
      result = audio.stop();
    } else if (audio.state() == State::Ready) {
      gainIndex = (gainIndex + 1) % GainCount;
      audio.setMicGain(Gains[gainIndex]); // Used by the next recording.
      showMessage("Hold A: record\nSide: change gain");
    }
  }

  const Result updateResult = audio.update();
  if (updateResult != Result::Ok) result = updateResult;

  if (result == Result::MicError) showMessage("Mic error");
  else if (result == Result::SpeakerError) showMessage("Playback error");
  else if (result == Result::NoClip) showMessage("No recording");
  else if (previousState != audio.state()) {
    switch (audio.state()) {
      case State::Recording: showMessage("Recording..."); break;
      case State::Playing: showMessage("Playing...\nSide: stop"); break;
      case State::Ready: showMessage("Tap A: play\nSide: change gain"); break;
      default: break;
    }
  }
  delay(1);
}
