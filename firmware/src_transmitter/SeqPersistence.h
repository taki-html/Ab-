#pragma once

#include <stdint.h>

/** Próximo número sequencial persistente (sobrevive a reinício / brownout). */
uint32_t nextPersistentEventSeq();
