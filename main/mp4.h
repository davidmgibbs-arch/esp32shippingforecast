#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

/*
 * mp4.h — Strict, seek-based MP4/M4A box parser
 *
 * Validates M4A container structure without loading the whole file into RAM.
 * Never allocates from a length supplied by the file.
 *
 * Checks:
 *   - ftyp box present at start
 *   - moov box contains an audio trak (soun handler, mp4a entry)
 *   - mdat box exists and is non-empty
 *   - moov appears before mdat (required by target decoder)
 *   - Extracts duration from mdhd box
 */

/* Parse MP4/M4A structure and extract duration.
 * Returns true if valid, false otherwise.
 * duration_ms: receives duration in milliseconds (0 if unknown). */
bool mp4_info(FILE *f, uint32_t *duration_ms);

/* Quick validation check (same as mp4_info but discards duration). */
bool inspect_mp4(FILE *fp);
