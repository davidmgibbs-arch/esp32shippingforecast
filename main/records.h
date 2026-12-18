#pragma once
#include <stdint.h>
typedef struct {
  char id[256], title[160], date[64];
  uint32_t size, duration_ms;
  int slot;
  int64_t published;
} Record;
typedef struct {
  uint32_t gen;
  Record current, backup;
  uint32_t crc;
} Catalog;
