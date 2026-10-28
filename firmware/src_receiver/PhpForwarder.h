/**
 * Encaminha JSON validado ao script PHP (MySQL) via HTTP POST.
 */
#pragma once

#include <Arduino.h>

class PhpForwarder {
 public:
  /** Retorna true se o PHP respondeu HTTP 200 com ok=true no JSON (inclui duplicata no BD). */
  bool postIngest(const String& jsonBody, int* out_http_code, String* out_resp);
};
