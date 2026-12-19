#pragma once
#include <atomic>
#include <stddef.h>
#include <stdint.h>

// Use only one instance to control the M5Unified mic and speaker.
// Call public methods from setup()/loop(), not from another task.
class M5Dictaphone {
public:
  enum class Result { Ok, NotReady, NoMic, NoSpeaker, BadDuration,
                      NoMemory, Busy, NoClip, MicError, SpeakerError, WriteError, WavTooLarge };
  enum class State { NotReady, Ready, Recording, Finishing, Playing };

  struct ClipView {
    const int16_t* samples; // Read-only mono PCM samples.
    size_t sampleCount;
    uint32_t sampleRateHz;
  };

  M5Dictaphone() = default;
  ~M5Dictaphone();
  M5Dictaphone(const M5Dictaphone&) = delete;
  M5Dictaphone& operator=(const M5Dictaphone&) = delete;

  Result begin(uint32_t seconds = 30); // Call after M5.begin().
  void end();                         // Stops audio and frees memory.
  // Optional. 1-255, applied from the next recording; 0 is ignored.
  // If never called, the M5Unified mic configuration is left untouched.
  void setMicGain(uint8_t gain);
  Result record(bool active);          // true: start recording; false: finish recording.
  Result listen();                     // Starts playback without waiting for it to finish.
  // Plays mono PCM you provide, without copying it: keep it alive while Playing.
  Result listen(const ClipView& clip);
  Result stop();                       // Stops playback; the clip is kept. Does not stop a recording.
  // Zero-copy view: stop using it before calling record(true) or end().
  Result getClip(ClipView& clip) const;
  // The writer must consume all bytes before returning true. Do not reenter M5Dictaphone.
  using WavWriter = bool (*)(void* context, const uint8_t* data, size_t size);
  Result writeWav(WavWriter writer, void* context = nullptr) const;
  Result update();                     // Call on every pass through loop().
  State state() const { return state_; }
  bool hasClip() const { return length_ != 0; }
  bool reachedLimit() const { return hasClip() && length_ == capacity_; }

private:
  static void blockReady(void* context, void* data, size_t count);
  static void stopMic();
  int16_t* samples_ = nullptr;
  size_t capacity_ = 0;
  size_t length_ = 0;
  size_t queued_ = 0;
  std::atomic<size_t> filled_{0};
  uint32_t waitStartMs_ = 0;
  bool waiting_ = false;
  State state_ = State::NotReady;
  uint8_t micGain_ = 0; // 0: not set.
};
