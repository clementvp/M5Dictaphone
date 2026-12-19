#include <Arduino.h>
#include <M5Unified.h>
#include <M5Dictaphone.h>

namespace {
M5Dictaphone audio;
using State = M5Dictaphone::State;
using Result = M5Dictaphone::Result;
}

void showMessage(const char* message) {
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setCursor(4, 8);
  M5.Display.println(message);
}

void setup() {
  M5.begin(M5.config());
  M5.BtnA.setHoldThresh(300);
  M5.Speaker.setVolume(230);
  M5.Display.setRotation(1);
  M5.Display.setTextSize(2);
  switch (audio.begin(60)) {
    case Result::Ok: showMessage("Hold A"); break;
    case Result::NoMic: showMessage("Mic unavailable"); break;
    case Result::NoSpeaker: showMessage("Speaker unavailable"); break;
    case Result::NoMemory: showMessage("Not enough memory"); break;
    default: showMessage("Audio init failed"); break;
  }
}

void loop() {
  M5.update();
  if (audio.state() == State::NotReady) {
    delay(1);
    return;
  }
  const State previousState = audio.state();
  Result result = Result::Ok;
  // The app handles button gestures; the library does not know about button A.
  if (M5.BtnA.wasHold()) result = audio.record(true);
  if (M5.BtnA.wasReleased()) audio.record(false);
  if (M5.BtnA.wasClicked() && audio.state() == State::Ready) result = audio.listen();
  // BtnB is the side button on the StickS3: it stops playback.
  if (M5.BtnB.wasPressed() && audio.state() == State::Playing) result = audio.stop();

  // Call even when no button is pressed so the mic gets its next block on time.
  const Result updateResult = audio.update();
  if (updateResult != Result::Ok) result = updateResult;

  if (result == Result::MicError) showMessage("Mic error");
  else if (result == Result::SpeakerError) showMessage("Playback error");
  else if (result == Result::NoClip) showMessage("No recording");
  
  else if (previousState != audio.state()) {
    switch (audio.state()) {
      case State::Recording: showMessage("Recording..."); break;
      case State::Playing: showMessage("Playing...\nSide: stop"); break;
      case State::Ready: showMessage(audio.reachedLimit() ? "60 s limit reached" : "Tap A to play"); break;
      default: break;
    }
  }
  delay(1);
}