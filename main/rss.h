#pragma once
#include <ctype.h>
#include <expat.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
// Portable streaming selection shared with the host regression tests.
typedef struct {
  char url[1024], id[256], title[160], date[64];
  int64_t stamp, bytes;
} Episode;
typedef struct {
  XML_Parser parser;
  Episode item, best;
  int depth, item_depth;
  char *field;
  size_t capacity, used;
  bool invalid;
} Feed;
static bool https_url_impl(const char *s) {
  if (!s || strncmp(s, "https://", 8) || strlen(s) > 1023)
    return false;
  const char *host = s + 8;
  size_t n = strcspn(host, "/?#");
  if (!n || memchr(host, '@', n) || strchr(s, '#'))
    return false;
  for (; *s; s++)
    if ((unsigned char)*s <= 32 || *s == '\\' || (unsigned char)*s == 127)
      return false;
  return true;
}
static int64_t rss_date(const char *str) {
  const char *p = strchr(str, ',');
  p = p ? p + 1 : str;
  char m[4], zone[8], tail;
  int d, y, h, min, s;
  if (sscanf(p, " %d %3s %d %d:%d:%d %7s %c", &d, m, &y, &h, &min, &s, zone,
             &tail) != 7)
    return 0;
  const char *months = "JanFebMarAprMayJunJulAugSepOctNovDec";
  int mon = 0;
  while (mon < 12 && strncasecmp(m, months + 3 * mon, 3))
    mon++;
  if (mon == 12 || y < 1970 || y > 2099 || d < 1 || d > 31 || h < 0 || h > 23 ||
      min < 0 || min > 59 || s < 0 || s > 60)
    return 0;
  int offset = 0;
  if (strcmp(zone, "GMT") && strcmp(zone, "UTC") && strcmp(zone, "UT")) {
    if (strlen(zone) != 5 || (zone[0] != '-' && zone[0] != '+'))
      return 0;
    for (int i = 1; i < 5; i++)
      if (!isdigit((unsigned char)zone[i]))
        return 0;
    int hm = atoi(zone + 1);
    if (hm / 100 > 23 || hm % 100 > 59)
      return 0;
    offset = ((hm / 100) * 60 + hm % 100) * 60 * (zone[0] == '-' ? -1 : 1);
  }
  int days = 0;
  for (int i = 1970; i < y; i++)
    days += 365 + (i % 4 == 0);
  static const int lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (d > lengths[mon] + (mon == 1 && y % 4 == 0))
    return 0;
  for (int i = 0; i < mon; i++)
    days += lengths[i] + (i == 1 && y % 4 == 0);
  return (int64_t)(days + d - 1) * 86400 + h * 3600 + min * 60 + s - offset;
}
static void XMLCALL rss_start(void *arg, const char *tag, const char **attrs) {
  Feed *f = arg;
  if (++f->depth > 32) {
    XML_StopParser(f->parser, XML_FALSE);
    return;
  }
  if (!strcmp(tag, "item") && !f->item_depth) {
    memset(&f->item, 0, sizeof(f->item));
    f->item_depth = f->depth;
    f->invalid = false;
    return;
  }
  if (!f->item_depth || f->depth != f->item_depth + 1)
    return;
  f->field = NULL;
  f->used = 0;
  if (!strcmp(tag, "guid")) {
    f->field = f->item.id;
    f->capacity = sizeof(f->item.id);
  }
  if (!strcmp(tag, "title")) {
    f->field = f->item.title;
    f->capacity = sizeof(f->item.title);
  }
  if (!strcmp(tag, "pubDate")) {
    f->field = f->item.date;
    f->capacity = sizeof(f->item.date);
  }
  if (f->field)
    *f->field = 0;
  if (!strcmp(tag, "enclosure")) {
    const char *url = NULL, *len = NULL, *type = NULL;
    for (; *attrs; attrs += 2) {
      if (!strcmp(attrs[0], "url"))
        url = attrs[1];
      if (!strcmp(attrs[0], "length"))
        len = attrs[1];
      if (!strcmp(attrs[0], "type"))
        type = attrs[1];
    }
    if (https_url_impl(url) && (!type || !strncmp(type, "audio/", 6) ||
                                !strcmp(type, "application/octet-stream"))) {
      strcpy(f->item.url, url);
      f->item.bytes = 0;
      if (len) {
        char *end;
        long long n = strtoll(len, &end, 10);
        if (!*end && n > 0)
          f->item.bytes = n;
      }
    }
  }
}
static void XMLCALL rss_text(void *arg, const char *s, int n) {
  Feed *f = arg;
  if (!f->field)
    return;
  size_t room = f->capacity - 1 - f->used;
  if ((size_t)n > room) {
    if (f->field != f->item.title)
      f->invalid = true;
    n = (int)room;
  }
  memcpy(f->field + f->used, s, n);
  f->used += n;
  f->field[f->used] = 0;
}
static void XMLCALL rss_end(void *arg, const char *tag) {
  Feed *f = arg;
  if (f->depth == f->item_depth + 1)
    f->field = NULL;
  if (f->depth == f->item_depth && !strcmp(tag, "item")) {
    Episode *e = &f->item;
    e->stamp = rss_date(e->date);
    if (!*e->id && strlen(e->url) < sizeof(e->id))
      strcpy(e->id, e->url);
    if (!f->invalid && *e->url && *e->id && e->stamp > f->best.stamp)
      f->best = *e;
    f->item_depth = 0;
  }
  f->depth--;
}
static void XMLCALL forbid_dtd(void *arg, const char *a, const char *b,
                               const char *c, int d) {
  Feed *f = arg;
  XML_StopParser(f->parser, XML_FALSE);
}
static bool rss_init(Feed *f) {
  memset(f, 0, sizeof(*f));
  f->parser = XML_ParserCreate(NULL);
  if (!f->parser)
    return false;
  XML_SetUserData(f->parser, f);
  XML_SetElementHandler(f->parser, rss_start, rss_end);
  XML_SetCharacterDataHandler(f->parser, rss_text);
  XML_SetStartDoctypeDeclHandler(f->parser, forbid_dtd);
  return true;
}
