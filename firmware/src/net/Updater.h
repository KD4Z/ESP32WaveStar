#pragma once
// Self-update from a release list (GitHub or Gitea), without a browser or any inbound connection: the board asks for the list,
// and downloads the image of the chosen release into the spare OTA slot. See net/Release.h for the file naming.
// Both calls block the caller (the Arduino loop task) for as long as the transfer takes.
#include <Arduino.h>
#include <vector>
#include "Release.h"

namespace updater {

// Fetch and read the release list at `listUrl` (http or https). False with a message in `err`.
bool fetch(const char *listUrl, std::vector<rel::Release> &out, String &err);

// Download `url` into the spare slot and make it the next boot image. progress(0..99) is called as data arrives, and the watchdog is fed
// from here. True when the new image is complete and verified (the caller shows "done" and restarts); on false the running image is untouched.
// `sha256` (32 bytes, or null to skip) is compared with the hash of the download before the new image is made bootable.
bool install(const char *url, long expectSize, const uint8_t *sha256, void (*progress)(int pct), String &err);

// A small text file (a checksum), at most `cap` bytes.
bool fetchText(const char *url, String &out, size_t cap, String &err);

}  // namespace updater
