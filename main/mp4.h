#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
bool inspect_mp4(FILE *fp);
bool mp4_info(FILE *fp, uint32_t *duration_ms);
