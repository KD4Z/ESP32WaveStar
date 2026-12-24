#pragma once
// The audio path between the codecs (48 kHz stereo I2S) and the IAX2 session (8 kHz mono ulaw, 20 ms frames).
//
//   mic  -> ES7210 -> I2S RX 48k -> pick channel, DC block -> decimate 6:1 -> gain -> 5-band EQ -> ulaw -> txRing  -> IaxSession
//   IaxSession -> jitter buffer -> ulaw decode -> volume / mute -> interpolate 1:6 -> I2S TX 48k -> ES8311 -> speaker
//
// One task paced by the I2S itself (a read of 960 frames takes 20 ms). While we are keyed the speaker is silent: that is
// the echo control of this first version (half duplex, like a radio), see docs/ARCHITECTURE.md.
#include <Arduino.h>
#include "../dsp/Dtmf.h"
#include "../dsp/Eq.h"
#include "../dsp/MicMix.h"
#include "../dsp/FrameRing.h"
#include "../dsp/JitterBuffer.h"
#include "../dsp/Resampler.h"
#include "../dsp/Ulaw.h"
#include "../hw/AudioIo.h"
#include "../hw/Codecs.h"
#include "../hw/Expander.h"

namespace app {

class AudioEngine {
 public:
  bool begin(hw::AudioIo &io, hw::Es8311 &dac, hw::Es7210 &adc, hw::Expander &exp);

  void setTx(bool keyed);          // mic -> txRing while true; speaker silent
  bool tx() const { return tx_; }
  void setVolume(int pct) { volume_ = constrain(pct, 0, 100); }
  void setMicGain(int pct);        // 0..100 -> ES7210 PGA step
  void setTxEq(const uint8_t lv[5]) { eq_.setLevels(lv); }  // five bands, 0..100, 50 = flat
  void setMicChannel(int ch) { micChannel_ = ch; }  // dsp::MicMode: 0 = top, 1 = bottom, 2 = sum, 3 = difference (bottom inverted)
  void setMicTrim(int setting) { micTrimGain_ = dsp::micTrimGain(setting); }  // gain on the bottom mic, 0..100 (50 = 0 dB, +/-6 dB)
  void setSpeakerWanted(bool on) { speakerWanted_ = on; }  // amplifier on while linked or the screen is awake
  void setTestTone(int hz, float dbm0 = 0) { testDb_ = dbm0; testHz_ = hz; }  // hz > 0: the transmit path sends this sine at dbm0 instead of the microphone (while keyed)
  void setLoopback(bool on) { loopback_ = on; }            // bring-up: mic straight to the speaker (can howl)
  bool loopback() const { return loopback_; }

  void keyBeep(char key);          // short DTMF-style tone for a keypress
  void chime(bool up);             // two tones: up = connected, down = disconnected

  int rxLevel() const { return rxLevel_; }  // 0..100
  void setMicMuted(bool m) { micMuted_ = m; }  // keyed or not, the microphone sends silence while true
  int txLevel() const { return txLevel_; }
  int txPeak() const { return txPeak_; }     // 0..100, instantaneous frame peak (same scale as levels)
  bool takeTxClip() { bool c = txClip_; txClip_ = false; return c; }  // a sample hit full scale since last call
  uint32_t txDropped() const { return txDropped_; }
  uint32_t lateLoops() const { return lateLoops_; }

  dsp::JitterBuffer jitter;
  dsp::FrameRing<24> txRing;

 private:
  static void taskEntry(void *self) { ((AudioEngine *)self)->run(); }
  void run();
  static int levelOf(const int16_t *x, int n);
  void tone(float f1, float f2, int ms, float amp);

  dsp::Eq5 eq_;
  hw::AudioIo *io_ = nullptr;
  hw::Es8311 *dac_ = nullptr;
  hw::Es7210 *adc_ = nullptr;
  hw::Expander *exp_ = nullptr;
  volatile float micDigital_ = 1.0f;
  volatile bool tx_ = false, micMuted_ = false, speakerWanted_ = false, loopback_ = false, txEdge_ = false;
  volatile float micTrimGain_ = 1.0f;
  volatile int volume_ = 60, micChannel_ = 2, rxLevel_ = 0, txLevel_ = 0, txPeak_ = 0;
  volatile bool txClip_ = false;
  volatile int testHz_ = 0;
  volatile float testDb_ = 0;
  volatile uint32_t txDropped_ = 0, lateLoops_ = 0;
  // key-beep requests: the UI thread posts one (the latest wins), the audio task takes it once per frame and then owns all
  // playback state itself. The spinlock covers the whole request, so a frame never sees half of one.
  struct ToneRequest { float f1 = 0, f2 = 0, amp = 0; int samples = 0; bool pending = false; };
  ToneRequest toneReq_;
  portMUX_TYPE toneMux_ = portMUX_INITIALIZER_UNLOCKED;
};

}  // namespace app
