#pragma once
// Timed events: connect to a node at a local time (and leave again after a while), or restart the device.
// Portable (no Arduino headers), so the host tests compile it. The app feeds it the local time once a second.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace sched {

constexpr int MAX = 6;            // events
constexpr uint16_t MAX_DUR = 1440;  // minutes; 0 = unlimited

struct Event {
  bool on = false;
  bool restart = false;     // false: connect to `node`; true: restart the device
  uint8_t hour = 0, minute = 0;
  char node[12] = "";
  uint16_t durMin = 0;      // connect: how long to stay, 0 = until something else ends it
  bool operator==(const Event &o) const
  {
    return on == o.on && restart == o.restart && hour == o.hour && minute == o.minute && durMin == o.durMin && !strcmp(node, o.node);
  }
};

// Stored and exchanged as text: "<on 0|1>,<HH:MM>,<c|r>,<node>,<minutes>"  e.g. "1,07:30,c,29332,60". An empty string is an unused slot.
inline bool parse(const char *s, Event &e)
{
  e = Event();
  if (!s || !*s) return true;
  int on, h, m, n = 0;
  char act;
  char node[16] = "";
  unsigned dur = 0;
  // the node may be empty (a restart): so split by hand
  const char *p = s;
  if (sscanf(p, "%d,%d:%d,%c,%n", &on, &h, &m, &act, &n) != 4 || n == 0) return false;
  p += n;
  const char *c = strchr(p, ',');
  if (!c || c - p >= (int)sizeof(node)) return false;
  memcpy(node, p, c - p);
  node[c - p] = 0;
  if (sscanf(c + 1, "%u", &dur) != 1) return false;
  if ((on != 0 && on != 1) || h < 0 || h > 23 || m < 0 || m > 59 || (act != 'c' && act != 'r') || dur > MAX_DUR) return false;
  for (const char *q = node; *q; q++)
    if (*q < '0' || *q > '9') return false;
  if (strlen(node) > 8) return false;
  e.on = on == 1;
  e.restart = act == 'r';
  e.hour = (uint8_t)h;
  e.minute = (uint8_t)m;
  snprintf(e.node, sizeof(e.node), "%s", node);
  e.durMin = (uint16_t)dur;
  return true;
}

inline void format(const Event &e, char *out, size_t cap)
{
  snprintf(out, cap, "%d,%02d:%02d,%c,%s,%u", e.on ? 1 : 0, e.hour, e.minute, e.restart ? 'r' : 'c', e.node, (unsigned)e.durMin);
}

inline bool valid(const char *s)
{
  Event e;
  return parse(s, e);
}

// An event that can run: enabled, and a connect event needs a node.
inline bool runnable(const Event &e) { return e.on && (e.restart || e.node[0]); }

// Decides which event is due. Call it whenever the local time is known; an event fires once for each day-and-minute it matches,
// however often this is called (and a late first call within the minute still fires it).
class Runner {
 public:
  // dayKey: any number that changes every day (year*400 + day of year). Returns the index of an event to run now, or -1.
  // Call again until -1: two events may share a minute.
  int due(const Event *ev, int n, int dayKey, int minuteOfDay)
  {
    int32_t key = (int32_t)dayKey * 1440 + minuteOfDay;
    for (int i = 0; i < n && i < MAX; i++) {
      if (!runnable(ev[i]) || ev[i].hour * 60 + ev[i].minute != minuteOfDay || last_[i] == key) continue;
      last_[i] = key;
      return i;
    }
    return -1;
  }
  void forget(int i) { if (i >= 0 && i < MAX) last_[i] = -1; }

 private:
  int32_t last_[MAX] = { -1, -1, -1, -1, -1, -1 };
};

}  // namespace sched
