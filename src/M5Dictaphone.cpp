#include "M5Dictaphone.h"
#include <M5Unified.h>
#include <esp_heap_caps.h>

namespace {
constexpr uint32_t Rate = 16000;
constexpr size_t Block = 1600; // 100 ms of audio.
constexpr uint32_t FinishTimeoutMs = 200; // Max wait for the last mic block notifications.
}

M5Dictaphone::~M5Dictaphone() { end(); }

M5Dictaphone::Result M5Dictaphone::begin(uint32_t seconds) {
  if (samples_) return Result::Busy;
  if (!M5.Mic.isEnabled()) return Result::NoMic;
  if (!M5.Speaker.isEnabled()) return Result::NoSpeaker;
  if (!seconds || seconds > SIZE_MAX / sizeof(int16_t) / Rate) return Result::BadDuration;
  const size_t capacity = static_cast<size_t>(seconds) * Rate;
  const size_t bytes = capacity * sizeof(int16_t);
  // Prefer PSRAM. On boards without it, a short clip may fit in internal RAM.
  samples_ = static_cast<int16_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!samples_) samples_ = static_cast<int16_t*>(heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  if (!samples_) return Result::NoMemory;
  capacity_ = capacity;
  state_ = State::Ready;
  return Result::Ok;
}

void M5Dictaphone::stopMic() {
  // Detach the callback first so it cannot fire while the mic shuts down.
  M5.Mic.setBufferReleaseCallback(nullptr, nullptr);
  M5.Mic.end();
}

void M5Dictaphone::end() {
  if (!samples_) return;
  if (state_ == State::Recording || state_ == State::Finishing) stopMic();
  if (state_ == State::Playing) M5.Speaker.end();
  heap_caps_free(samples_);
  samples_ = nullptr;
  length_ = capacity_ = queued_ = 0;
  filled_.store(0, std::memory_order_relaxed);
  waiting_ = false;
  state_ = State::NotReady;
}

void M5Dictaphone::setMicGain(uint8_t gain) {
  if (gain) micGain_ = gain;
}

void M5Dictaphone::blockReady(void* context, void* data, size_t count) {
  // The mic task signals block completion without copying samples.
  auto& self = *static_cast<M5Dictaphone*>(context);
  const size_t offset = static_cast<int16_t*>(data) - self.samples_;
  self.filled_.store(offset + count, std::memory_order_release);
}

M5Dictaphone::Result M5Dictaphone::record(bool active) {
  if (!samples_) return Result::NotReady;
  if (!active) {
    if (state_ == State::Recording) state_ = State::Finishing;
    return Result::Ok;
  }
  if (state_ == State::Recording) return Result::Ok;
  if (state_ == State::Finishing) return Result::Busy;
  M5.Speaker.end();
  state_ = State::Ready;
  if (micGain_) { // The mic reads its configuration when it starts.
    auto config = M5.Mic.config();
    config.magnification = micGain_;
    M5.Mic.config(config);
  }
  if (!M5.Mic.begin()) return Result::MicError;
  filled_.store(0, std::memory_order_relaxed);
  waiting_ = false;
  M5.Mic.setBufferReleaseCallback(this, blockReady);
  if (!M5.Mic.record(samples_, Block, Rate)) {
    stopMic();
    return Result::MicError;
  }
  length_ = 0; // The first accepted block replaces the old clip.
  queued_ = Block;
  state_ = State::Recording;
  // Queue the next block before returning control to the app.
  return update();
}

M5Dictaphone::Result M5Dictaphone::update() {
  if (state_ == State::Playing && !M5.Speaker.isPlaying()) {
    M5.Speaker.end();
    state_ = State::Ready;
  }
  if (state_ == State::Recording) {
    if (queued_ == capacity_) {
      state_ = State::Finishing;
    } else {
      if (M5.Mic.isRecording() >= 2) return Result::Ok;
      if (M5.Mic.record(samples_ + queued_, Block, Rate)) {
        queued_ += Block;
        return Result::Ok;
      }
      state_ = State::Finishing;
      return Result::MicError;
    }
  }
  if (state_ == State::Finishing && !M5.Mic.isRecording()) {
    const size_t filled = filled_.load(std::memory_order_acquire);
    bool lostBlocks = false;
    if (filled < queued_) { // Still waiting for the final notifications.
      if (!waiting_) {
        waiting_ = true;
        waitStartMs_ = millis();
      }
      if (millis() - waitStartMs_ < FinishTimeoutMs) return Result::Ok;
      lostBlocks = true; // Give up: keep only the blocks confirmed so far.
    }
    stopMic();
    waiting_ = false;
    length_ = filled;
    state_ = State::Ready;
    if (lostBlocks) return Result::MicError;
  }
  return Result::Ok;
}

M5Dictaphone::Result M5Dictaphone::listen() {
  return listen({samples_, length_, Rate});
}

M5Dictaphone::Result M5Dictaphone::listen(const ClipView& clip) {
  if (!samples_) return Result::NotReady;
  if (state_ != State::Ready) return Result::Busy;
  if (!clip.samples || !clip.sampleCount || !clip.sampleRateHz) return Result::NoClip;
  if (!M5.Speaker.begin() || !M5.Speaker.playRaw(clip.samples, clip.sampleCount, clip.sampleRateHz)) {
    M5.Speaker.end();
    return Result::SpeakerError;
  }
  state_ = State::Playing;
  return Result::Ok;
}

M5Dictaphone::Result M5Dictaphone::stop() {
  if (!samples_) return Result::NotReady;
  if (state_ == State::Playing) {
    M5.Speaker.end();
    state_ = State::Ready;
  }
  return Result::Ok;
}

M5Dictaphone::Result M5Dictaphone::getClip(ClipView& clip) const {
  clip = {}; // Clear the view so an error cannot leave a stale pointer.
  if (!samples_) return Result::NotReady;
  if (state_ == State::Recording || state_ == State::Finishing) return Result::Busy;
  if (!hasClip()) return Result::NoClip;
  clip = {samples_, length_, Rate};
  return Result::Ok;
}

M5Dictaphone::Result M5Dictaphone::writeWav(WavWriter writer, void* context) const {
  ClipView clip{};
  const Result result = getClip(clip);
  if (result != Result::Ok) return result;
  if (!writer) return Result::WriteError;
  if (clip.sampleCount > (UINT32_MAX - 36u) / 2u) return Result::WavTooLarge;
  const uint32_t bytes = static_cast<uint32_t>(clip.sampleCount) * 2u;
  uint8_t header[44] = {
    'R','I','F','F', 0,0,0,0, 'W','A','V','E', 'f','m','t',' ',
    16,0,0,0, 1,0, 1,0, 0,0,0,0, 0,0,0,0, 2,0, 16,0,
    'd','a','t','a', 0,0,0,0
  };
  const auto put32 = [&header](size_t offset, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) header[offset + i] = value >> (8 * i);
  };
  put32(4, 36u + bytes);
  put32(24, clip.sampleRateHz);
  put32(28, clip.sampleRateHz * 2u);
  put32(40, bytes);
  if (!writer(context, header, sizeof(header))) return Result::WriteError;
  // ESP32 stores int16_t in little-endian order, as required by WAV.
  const auto* data = reinterpret_cast<const uint8_t*>(clip.samples);
  for (size_t remaining = bytes; remaining != 0;) {
    const size_t chunk = remaining > 512 ? 512 : remaining;
    if (!writer(context, data, chunk)) return Result::WriteError;
    data += chunk;
    remaining -= chunk;
  }
  return Result::Ok;
}
