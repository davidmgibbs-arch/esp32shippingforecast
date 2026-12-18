#ifdef CATALOG_HOST_TEST
#include "catalog_host.h"
#else
#include "app.h"
#include "esp_rom_crc.h"
#endif
#include <stddef.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
Catalog catalog;
static const char *paths[] = {ROOT "/audio/current.m4a",
                              ROOT "/audio/backup.m4a",
                              ROOT "/audio/third.m4a"};
const char *slot_path(int n) { return n >= 0 && n < 3 ? paths[n] : NULL; }
static long filesize(const char *p) {
  struct stat s;
  return p && !stat(p, &s) ? s.st_size : -1;
}
bool playable_record(Record r) {
  return r.size && filesize(slot_path(r.slot)) == (long)r.size;
}
static const char *index_path(int i) {
  return i ? ROOT "/audio/index1.bin" : ROOT "/audio/index0.bin";
}
static uint32_t checksum(const Catalog *c) {
  return esp_rom_crc32_le(0, (const uint8_t *)c, offsetof(Catalog, crc));
}
static bool read_index(int i, Catalog *c) {
  FILE *f = fopen(index_path(i), "rb");
  if (!f)
    return false;
  bool ok = fread(c, 1, sizeof(*c), f) == sizeof(*c) && fgetc(f) == EOF;
  fclose(f);
  return ok && c->gen && c->crc == checksum(c) &&
         memchr(c->current.id, 0, sizeof(c->current.id)) &&
         memchr(c->current.title, 0, sizeof(c->current.title)) &&
         memchr(c->current.date, 0, sizeof(c->current.date)) &&
         memchr(c->backup.id, 0, sizeof(c->backup.id)) &&
         memchr(c->backup.title, 0, sizeof(c->backup.title)) &&
         memchr(c->backup.date, 0, sizeof(c->backup.date)) &&
         slot_path(c->current.slot) &&
         (c->backup.slot == -1 ||
          (slot_path(c->backup.slot) && c->current.slot != c->backup.slot));
}
void recover_catalog(void) {
  catalog = (Catalog){.current.slot = -1, .backup.slot = -1};
  Catalog t;
  bool found = false;
  for (int i = 0; i < 2; i++)
    if (read_index(i, &t) && (!found || t.gen > catalog.gen)) {
      catalog = t;
      found = true;
    }
  if (found)
    return;
  // Only adopt manually seeded, decodable files when no durable catalogue
  // exists.
  Record *seed[] = {&catalog.current, &catalog.backup};
  for (int i = 0; i < 2; i++)
    if (filesize(paths[i]) > 0 && play_file(paths[i], true)) {
      seed[i]->slot = i;
      seed[i]->size = filesize(paths[i]);
      strcpy(seed[i]->title, "SD recording");
    }
}
static portMUX_TYPE index_lock = portMUX_INITIALIZER_UNLOCKED;
void catalog_snapshot(Catalog *dest) {
  portENTER_CRITICAL(&index_lock);
  *dest = catalog;
  portEXIT_CRITICAL(&index_lock);
}
bool publish(Record *r) {
  Catalog next = {
      .gen = catalog.gen + 1, .current = *r, .backup = catalog.current};
  if (current_failed() || !playable_record(next.backup))
    next.backup = catalog.backup;
  next.crc = checksum(&next);
  FILE *f = fopen(index_path(next.gen % 2), "wb");
  if (!f)
    return false;
  bool ok = fwrite(&next, 1, sizeof(next), f) == sizeof(next) && !fflush(f) &&
            !fsync(fileno(f));
  if (fclose(f))
    ok = false;
  Catalog check;
  if (!ok || !read_index(next.gen % 2, &check) ||
      memcmp(&next, &check, sizeof(next)))
    return false;
  portENTER_CRITICAL(&index_lock);
  catalog = next;
  portEXIT_CRITICAL(&index_lock);
  mark_good();
  return true;
}
