#include "mp4.h"
#include <string.h>

/*
 * Strict, seek-based MP4 box parser.
 * Never allocates from a length supplied by the file.
 */

typedef struct {
    long body, end;
    char type[4];
} Box;

static uint32_t u32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint64_t u64(const uint8_t *p)
{
    return (uint64_t)u32(p) << 32 | u32(p + 4);
}

static bool header(FILE *f, long at, long limit, Box *b)
{
    uint8_t h[8];
    if (at < 0 || limit - at < 8 || fseek(f, at, SEEK_SET) ||
        fread(h, 1, 8, f) != 8)
        return false;
    uint64_t n = u32(h);
    memcpy(b->type, h + 4, 4);
    int bytes = 8;
    if (n == 1) {
        if (limit - at < 16 || fread(h, 1, 8, f) != 8)
            return false;
        n = u64(h);
        bytes = 16;
    }
    /* An open-ended media box cannot establish the true length of an
     * unframed download. */
    if (n < (unsigned)bytes || n > (uint64_t)(limit - at))
        return false;
    b->body = at + bytes;
    b->end = at + (long)n;
    return true;
}

static bool is(Box b, const char *name)
{
    return !memcmp(b.type, name, 4);
}

static bool child(FILE *f, Box parent, long skip, const char *name, Box *out)
{
    long at = parent.body + skip;
    for (int count = 0; count < 512 && at < parent.end; count++) {
        Box b;
        if (!header(f, at, parent.end, &b))
            return false;
        if (is(b, name)) {
            *out = b;
            return true;
        }
        at = b.end;
    }
    return false;
}

static bool payload(FILE *f, Box b, int offset, void *dst, size_t n)
{
    return offset >= 0 && b.end - b.body - offset >= (long)n &&
           !fseek(f, b.body + offset, SEEK_SET) && fread(dst, 1, n, f) == n;
}

static bool track(FILE *f, Box trak, uint32_t *duration)
{
    Box mdia, hdlr, minf, stbl, stsd, entry, mdhd;
    char handler[4];
    if (!child(f, trak, 0, "mdia", &mdia) ||
        !child(f, mdia, 0, "hdlr", &hdlr) ||
        !payload(f, hdlr, 8, handler, 4) ||
        memcmp(handler, "soun", 4) ||
        !child(f, mdia, 0, "minf", &minf) ||
        !child(f, minf, 0, "stbl", &stbl) ||
        !child(f, stbl, 0, "stsd", &stsd) ||
        !child(f, stsd, 8, "mp4a", &entry))
        return false;

    uint8_t ver, buf[12];
    if (child(f, mdia, 0, "mdhd", &mdhd) &&
        payload(f, mdhd, 0, &ver, 1) &&
        ver <= 1 &&
        payload(f, mdhd, ver ? 20 : 12, buf, ver ? 12 : 8)) {
        uint32_t scale = u32(buf);
        uint64_t ticks = ver ? u64(buf + 4) : u32(buf + 4);
        if (scale && ticks / scale < 86400)
            *duration = ticks * 1000 / scale;
    }
    return true;
}

bool mp4_info(FILE *f, uint32_t *duration)
{
    *duration = 0;
    if (fseek(f, 0, SEEK_END))
        return false;
    long limit = ftell(f), at = 0;
    bool ftyp = false, audio = false, mdat = false;

    for (int count = 0; at < limit && count < 256; count++) {
        Box b;
        if (!header(f, at, limit, &b))
            return false;
        if (is(b, "ftyp"))
            ftyp = b.end - b.body >= 8;
        if (is(b, "moov")) {
            long p = b.body;
            int nodes = 0;
            while (p < b.end && nodes++ < 512) {
                Box t;
                if (!header(f, p, b.end, &t))
                    return false;
                if (is(t, "trak") && track(f, t, duration))
                    audio = true;
                p = t.end;
            }
            if (p != b.end)
                return false;
        }
        if (is(b, "mdat")) {
            if (!audio || b.body == b.end)
                return false;
            mdat = true;
        }
        at = b.end;
    }
    rewind(f);
    return at == limit && ftyp && audio && mdat;
}

bool inspect_mp4(FILE *fp)
{
    uint32_t ms;
    return mp4_info(fp, &ms);
}
