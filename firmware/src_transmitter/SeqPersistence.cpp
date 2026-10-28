#include "SeqPersistence.h"

#include <Preferences.h>

uint32_t nextPersistentEventSeq() {
  static Preferences prefs;
  static bool opened = false;
  if (!opened) {
    prefs.begin("tx_evt", false);
    opened = true;
  }
  uint32_t v = prefs.getUInt("seq", 0);
  v++;
  prefs.putUInt("seq", v);
  return v;
}
