#include "AudioEngine.h"
#include <math.h>

namespace app {

static constexpr int FRAME8 = 160, FRAME48 = 960;

bool AudioEngine::begin(hw::AudioIo &io, hw::Es8311 &dac, hw::Es7210 &adc, hw::Expander &exp)
{
  io_ = &io;
  dac_ = &dac;
  adc_ = &adc;
  exp_ = &exp;
  jitter.configure(2, 5);
  adc.start();
  xTaskCreatePinnedToCore(taskEntry, "audio", 8192, this, 6, nullptr, 1);
  return true;
}

void AudioEngine::setTx(bool keyed)
{
  if (keyed == tx_) return;
  if (keyed) txEdge_ = true;
  tx_ = keyed;
}

void AudioEngine::setMicGain(int pct)
{
  // The ES7210 has 15 steps of 3 dB. Steps 0-3 are too quiet to be useful, so the bar spans steps 4-14, and what is left
  // between two steps is made up digitally (0-3 dB): every part of the bar changes the level, including the top.
  float pos = constrain(pct, 0, 100) * 0.10f;  // 0..10 steps above step 4
  int step = (int)pos;
  micDigital_ = powf(10.0f, (pos - step) * 3.0f / 20.0f);
  if (adc_) adc_->setGainStep(4 + step);
}

void AudioEngine::tone(float f1, float f2, int ms, float amp)
{
  portENTER_CRITICAL(&toneMux_);
  toneReq_.f1 = f1;
  toneReq_.f2 = f2;
  toneReq_.amp = amp;
  toneReq_.samples = ms * 8;
  toneReq_.pending = true;
  portEXIT_CRITICAL(&toneMux_);
}

void AudioEngine::keyBeep(char key)
{
  dsp::DtmfFreq f = dsp::dtmfFreq(key);
  if (f.valid) tone(f.row, f.col, 45, 3500);
}

void AudioEngine::chime(bool up) { tone(up ? 880.0f : 660.0f, up ? 1320.0f : 440.0f, 160, 4500); }

int AudioEngine::levelOf(const int16_t *x, int n)
{
  double e = 0;
  for (int i = 0; i < n; i++) e += (double)x[i] * x[i];
  float db = 10 * log10f((float)(e / n) / (32768.0f * 32768.0f) + 1e-10f);  // dB re full scale
  return constrain((int)((db + 60.0f) * 100.0f / 54.0f), 0, 100);        // -60..-6 dBFS
}

void AudioEngine::run()
{
  static int16_t in48[FRAME48 * 2], out48[FRAME48 * 2], mono48[FRAME48], dec8[FRAME8 + 8], spk8[FRAME8], mic8[FRAME8],
    last8[FRAME8], mono_out48[FRAME48 + 6];
  static uint8_t ulaw[FRAME8];
  dsp::Decimator dec;
  dsp::Interpolator up;
  float dcX = 0, dcY = 0;
  bool ampOn = false, concealedOnce = false;
  uint32_t ampOffAt = 0, lastLoopMs = millis();
  float toneP1 = 0, toneP2 = 0;
  float toneF1 = 0, toneF2 = 0, toneAmp = 0;  // the beep being played: owned by this task
  int toneLeft = 0;
  float testPh = 0;  // Test tab sine phase

  // prime the DAC so the first write does not underrun
  memset(out48, 0, sizeof(out48));
  for (int i = 0; i < 3; i++) io_->write(out48, FRAME48);

  for (;;) {
    if (io_->read(in48, FRAME48, 100) < FRAME48) {
      vTaskDelay(1);
      continue;
    }
    uint32_t now = millis();
    if (now - lastLoopMs > 40) lateLoops_ = lateLoops_ + 1;
    lastLoopMs = now;

    // ---- microphone side
    bool keyed = tx_;
    bool wantMic = keyed || loopback_;
    if (wantMic) {
      if (txEdge_) {
        txEdge_ = false;
        dec.reset();
        eq_.reset();
        dcX = dcY = 0;
        testPh = 0;
      }
      const int testHz = testHz_;
      const bool testing = keyed && testHz > 0;
      int n = FRAME8;
      if (testing) {
        // Test tab: a steady sine straight into the ulaw encoder. 0 dBm0 (G.711) is 3.17 dB below the ulaw maximum of
        // 32124, i.e. a peak of 22300: -6.3 dBFS RMS, which is the top of the TX level meter. The Test tab scales it down.
        const float w = 2 * (float)M_PI * testHz / 8000.0f;
        const float amp = 22300.0f * powf(10.0f, testDb_ / 20.0f);
        for (int i = 0; i < FRAME8; i++) {
          mic8[i] = (int16_t)lroundf(amp * sinf(testPh));
          testPh += w;
          if (testPh > 6.2831853f) testPh -= 6.2831853f;
        }
      } else {
        const int ch = micChannel_;
        const float bottomGain = micTrimGain_;
        for (int i = 0; i < FRAME48; i++) {
          float x = dsp::micMix(ch, in48[2 * i], in48[2 * i + 1], bottomGain);
          dcY = x - dcX + 0.995f * dcY;  // DC blocker
          dcX = x;
          mono48[i] = dsp::clip16(dcY);
        }
        n = (int)dec.process(mono48, FRAME48, dec8);
      }
      if (n == FRAME8) {
        if (testing) {
        } else if (micMuted_) memset(mic8, 0, sizeof(mic8));  // a brief mute: the carrier stays up, the audio is silence
        else {
          for (int i = 0; i < FRAME8; i++) mic8[i] = (int16_t)constrain((int)(dec8[i] * micDigital_), -32768, 32767);
          eq_.refresh();
          eq_.process(mic8, FRAME8);
        }
        txLevel_ = levelOf(mic8, FRAME8);
        int pk = 0;
        for (int i = 0; i < FRAME8; i++) pk = max(pk, abs((int)mic8[i]));
        float pdb = 20 * log10f(pk / 32768.0f + 1e-5f);
        txPeak_ = constrain((int)((pdb + 60.0f) * 100.0f / 54.0f), 0, 100);
        if (pk >= 31000) txClip_ = true;
        if (keyed) {
          for (int i = 0; i < FRAME8; i++) ulaw[i] = dsp::ulawEncode(mic8[i]);
          if (!txRing.push(ulaw)) txDropped_ = txDropped_ + 1;
        }
      }
    } else {
      txLevel_ = txLevel_ * 3 / 4;
      txPeak_ = txPeak_ * 3 / 4;
    }

    // ---- speaker side
    dsp::JitterBuffer::Pop p = jitter.pop(ulaw);
    memset(spk8, 0, sizeof(spk8));
    if (p == dsp::JitterBuffer::Pop::Frame) {
      dsp::ulawDecodeBlock(ulaw, spk8, FRAME8);
      memcpy(last8, spk8, sizeof(last8));
      concealedOnce = false;
    } else if (p == dsp::JitterBuffer::Pop::Concealed) {
      for (int i = 0; i < FRAME8; i++) spk8[i] = concealedOnce ? 0 : last8[i] / 2;  // one faded repeat, then silence
      concealedOnce = true;
    }
    rxLevel_ = (p == dsp::JitterBuffer::Pop::Idle) ? rxLevel_ * 3 / 4 : levelOf(spk8, FRAME8);
    if (keyed) memset(spk8, 0, sizeof(spk8));  // half duplex: the speaker is silent while we talk
    if (loopback_ && !keyed) memcpy(spk8, mic8, sizeof(spk8));

    float vol = volume_ <= 0 ? 0.0f : powf(volume_ / 100.0f, 1.8f) * 1.6f;
    for (int i = 0; i < FRAME8; i++) spk8[i] = dsp::clip16(spk8[i] * vol);

    // key beeps and chimes ride on top, at a level of their own
    portENTER_CRITICAL(&toneMux_);
    if (toneReq_.pending) {
      toneReq_.pending = false;
      toneF1 = toneReq_.f1;
      toneF2 = toneReq_.f2;
      toneAmp = toneReq_.amp;
      toneLeft = toneReq_.samples;
    }
    portEXIT_CRITICAL(&toneMux_);
    bool beeping = toneLeft > 0;
    if (beeping) {
      float w1 = 2 * (float)M_PI * toneF1 / 8000.0f, w2 = 2 * (float)M_PI * toneF2 / 8000.0f;
      float bv = volume_ <= 0 ? 0.0f : 0.35f + 0.65f * volume_ / 100.0f;
      for (int i = 0; i < FRAME8 && toneLeft > 0; i++, toneLeft--) {
        float env = toneLeft < 24 ? toneLeft / 24.0f : 1.0f;  // short release
        float s = toneAmp * bv * env * (sinf(toneP1) + (toneF2 > 0 ? sinf(toneP2) : 0.0f));
        spk8[i] = dsp::clip16(spk8[i] + s);
        toneP1 += w1;
        toneP2 += w2;
        if (toneP1 > 6.2831853f) toneP1 -= 6.2831853f;
        if (toneP2 > 6.2831853f) toneP2 -= 6.2831853f;
      }
    }

    // speaker amplifier: on while linked or sounding, off 1.5 s after the last sound (no hiss when idle)
    bool wantAmp = speakerWanted_ || beeping || loopback_;
    if (wantAmp) ampOffAt = now + 1500;
    bool ampShould = wantAmp || (int32_t)(now - ampOffAt) < 0;
    if (ampShould != ampOn) {
      ampOn = ampShould;
      exp_->setAmp(ampOn);
    }

    up.process(spk8, FRAME8, mono_out48);
    for (int i = 0; i < FRAME48; i++) out48[2 * i] = out48[2 * i + 1] = mono_out48[i];
    io_->write(out48, FRAME48);
  }
}

}  // namespace app
