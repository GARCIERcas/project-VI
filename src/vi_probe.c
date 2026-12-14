/*
 * Project VI: read-only PE32+ import inventory. No executable mapping,
 * shell, DLL loading, network, or writes. Format: Microsoft PE/COFF.
 */
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum { MAX_SECTIONS = 96, MAX_NAME = 256, MAX_DLLS = 512, MAX_IMPORTS = 32768 };
static const uint32_t MAX_FILE = UINT32_C(512) * UINT32_C(1024) * UINT32_C(1024);

typedef struct {
    uint32_t rva, virtual_size, raw_at, raw_size;
} Section;

typedef struct {
    FILE *file;
    uint32_t length, image_size, headers;
    unsigned count, imports, libraries;
    Section section[MAX_SECTIONS];
} Pe;

static uint16_t u16(const unsigned char *p) {
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}

static uint32_t u32(const unsigned char *p) {
    return (uint32_t)u16(p) | ((uint32_t)u16(p + 2) << 16);
}

static uint64_t u64(const unsigned char *p) {
    return (uint64_t)u32(p) | ((uint64_t)u32(p + 4) << 32);
}

static bool part(uint32_t off, uint32_t n, uint32_t total) {
    return off <= total && n <= total - off;
}

static bool read_at(Pe *p, uint32_t off, void *out, uint32_t n) {
    return part(off, n, p->length) && fseek(p->file, (long)off, SEEK_SET) == 0 &&
           fread(out, 1, n, p->file) == n;
}

static bool map(const Pe *p, uint32_t rva, uint32_t *off, uint32_t *remaining) {
    if (rva >= p->image_size) return false;
    if (rva < p->headers) {
        *off = rva;
        *remaining = p->headers - rva;
        return true;
    }
    for (unsigned i = 0; i < p->count; ++i) {
        Section s = p->section[i];
        if (rva >= s.rva && rva - s.rva < s.raw_size) {
            uint32_t d = rva - s.rva;
            *off = s.raw_at + d;
            *remaining = s.raw_size - d;
            return true;
        }
    }
    return false;
}

static bool at_rva(Pe *p, uint32_t rva, void *buf, uint32_t n) {
    uint32_t off, remaining;
    return map(p, rva, &off, &remaining) && n <= remaining && read_at(p, off, buf, n);
}

static bool name_at(Pe *p, uint32_t rva, char out[MAX_NAME]) {
    uint32_t off, n;
    if (rva == 0 || !map(p, rva, &off, &n)) return false;
    if (n > MAX_NAME) n = MAX_NAME;
    if (!read_at(p, off, out, n)) return false;
    for (uint32_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)out[i];
        if (c == 0) return i != 0;
        if (c < 0x21 || c >= 0x7f) return false;
    }
    return false;
}

static bool image(Pe *p, uint32_t dir[16][2]) {
    unsigned char dos[64], coff[24], opt[240], sec[40];
    if (!read_at(p, 0, dos, sizeof dos) || memcmp(dos, "MZ", 2) != 0) return false;
    uint32_t pe = u32(dos + 60);
    if (pe < sizeof dos || !read_at(p, pe, coff, sizeof coff) ||
        memcmp(coff, "PE\0\0", 4) != 0 || u16(coff + 4) != 0x8664 ||
        !(u16(coff + 22) & 2)) return false;
    p->count = u16(coff + 6);
    uint32_t opt_n = u16(coff + 20);
    if (!p->count || p->count > MAX_SECTIONS || opt_n < 112 || opt_n > sizeof opt ||
        !read_at(p, pe + (uint32_t)sizeof coff, opt, opt_n) || u16(opt) != 0x20b) return false;
    uint32_t ndirs = u32(opt + 108);
    if (ndirs > 16 || ndirs > (opt_n - 112) / 8) return false;
    for (uint32_t i = 0; i < ndirs; ++i) {
        dir[i][0] = u32(opt + 112 + 8 * i);
        dir[i][1] = u32(opt + 116 + 8 * i);
    }
    p->image_size = u32(opt + 56);
    p->headers = u32(opt + 60);
    uint32_t table = pe + (uint32_t)sizeof coff + opt_n;
    if (!part(0, p->headers, p->length) || p->headers > p->image_size ||
        !part(table, (uint32_t)p->count * (uint32_t)sizeof sec, p->headers)) return false;

    for (unsigned i = 0; i < p->count; ++i) {
        if (!read_at(p, table + i * (uint32_t)sizeof sec, sec, sizeof sec)) return false;
        Section s = {u32(sec + 12), u32(sec + 8), u32(sec + 20), u32(sec + 16)};
        uint32_t span = s.virtual_size > s.raw_size ? s.virtual_size : s.raw_size;
        if (span == 0 || s.rva < p->headers || !part(s.rva, span, p->image_size) ||
            (s.raw_size && (s.raw_at < p->headers || !part(s.raw_at, s.raw_size, p->length))))
            return false;
        for (unsigned j = 0; j < i; ++j) {
            Section t = p->section[j];
            uint32_t t_span = t.virtual_size > t.raw_size ? t.virtual_size : t.raw_size;
            if (s.rva < t.rva + t_span && t.rva < s.rva + span) return false;
            if (s.raw_size && t.raw_size &&
                s.raw_at < t.raw_at + t.raw_size && t.raw_at < s.raw_at + s.raw_size) return false;
        }
        p->section[i] = s;
    }
    return true;
}

static bool thunks(Pe *p, uint32_t table, const char *kind, const char *dll) {
    unsigned char entry[8];
    const uint64_t ordinal_bit = UINT64_C(1) << 63;
    if (!table || table % sizeof entry) return false;
    for (;;) {
        if (!at_rva(p, table, entry, sizeof entry)) return false;
        uint64_t v = u64(entry);
        if (!v) return true;
        if (p->imports == MAX_IMPORTS) return false;
        ++p->imports;
        if (v & ordinal_bit) {
            if (v & ~(ordinal_bit | UINT64_C(0xffff))) return false;
            if (printf("%s %s!#%u\n", kind, dll, (unsigned)(v & 0xffff)) < 0) return false;
        } else {
            char name[MAX_NAME];
            unsigned char hint[2];
            if (v > UINT32_MAX - 2 || !at_rva(p, (uint32_t)v, hint, sizeof hint) ||
                !name_at(p, (uint32_t)v + 2, name)) return false;
            if (printf("%s %s!%s\n", kind, dll, name) < 0) return false;
        }
        if (table > UINT32_MAX - sizeof entry) return false;
        table += sizeof entry;
    }
}

static bool directory(Pe *p, uint32_t start, uint32_t len, bool delay) {
    unsigned char row[32], zero[32] = {0};
    uint32_t width = delay ? 32 : 20;
    if (!start && !len) return true;
    if (!start || !part(start, len, p->image_size)) return false;

    for (uint32_t skip = 0; part(skip, width, len); skip += width) {
        if (!at_rva(p, start + skip, row, width)) return false;
        if (memcmp(row, zero, width) == 0) return true;
        if (p->libraries == MAX_DLLS) return false;
        ++p->libraries;
        char dll[MAX_NAME];
        uint32_t name_rva = u32(row + (delay ? 4 : 12));
        uint32_t table = u32(row + (delay ? 16 : 0));
        if (delay && u32(row) != 1) return false; /* only RVA-based descriptors */
        if (!delay && !table) table = u32(row + 16);
        if (!name_at(p, name_rva, dll) ||
            !thunks(p, table, delay ? "delay" : "import", dll)) return false;
    }
    return false;
}

static int inspect(FILE *file) {
    if (!file) {
        fputs("error: could not open file\n", stderr);
        return 1;
    }
    long length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    Pe p = {.file = file};
    uint32_t dir[16][2] = {{0}};
    bool ok = false;
    if (length >= 0 && (unsigned long)length <= MAX_FILE) {
        p.length = (uint32_t)length;
        ok = image(&p, dir) &&
             directory(&p, dir[1][0], dir[1][1], false) &&
             directory(&p, dir[13][0], dir[13][1], true);
    }
    if (fclose(file) != 0) ok = false;
    if (fflush(stdout) != 0) ok = false;
    if (!ok) {
        fputs("error: unsupported or malformed x64 PE; do not use partial output\n", stderr);
        return 1;
    }
    if (printf("ok: %u descriptors, %u imports\n", p.libraries, p.imports) < 0 ||
        fflush(stdout) != 0) return 1;
    return 0;
}

#ifdef _WIN32
int wmain(int argc, wchar_t **argv) {
#else
int main(int argc, char **argv) {
#endif
    if (argc != 2) {
        fputs("usage: vi-probe <x64-pe-file>\n", stderr);
        return 2;
    }
#ifdef _WIN32
    return inspect(_wfopen(argv[1], L"rb"));
#else
    return inspect(fopen(argv[1], "rb"));
#endif
}
