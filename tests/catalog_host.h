#include "records.h"
#include <stdbool.h>
#include <stdio.h>
#include <zlib.h>
#define ROOT "."
#define portMUX_TYPE int
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(x) (void)(x)
#define portEXIT_CRITICAL(x) (void)(x)
#define esp_rom_crc32_le(seed,buf,size) crc32(seed,buf,size)
bool play_file(const char *path,bool probe);
bool current_failed(void);
void mark_good(void);
