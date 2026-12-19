// ESPWaveStar: an AllStarLink radioless node client for the Waveshare ESP32-S3-Touch-LCD-3.49.
// Touch keypad + TALK / MUTE buttons, IAX2 over Wi-Fi, ulaw audio through the on-board mics and speaker.
// Build: ../build.sh  (see ../README.md)
#include "src/app/App.h"

static app::App application;

void setup() { application.setup(); }
void loop() { application.loop(); }
