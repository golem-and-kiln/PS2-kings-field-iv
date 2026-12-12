/* Per-save Bestiary persistence and binary codec (port/include/port/bestiary.h):
   keeps discovered creature kill counts inside <data_dir>/bestiary/{card_NN,quick_*}.dat so unsaved kills
   never leak across sessions or reloads, and reloading/starting a new game restores that save's state. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#endif

#include "port/bestiary.h"
#include "port/platform.h"
#include "port/settings.h"

#define BESTIARY_MAGIC 0x4254464Bu /* "KFTB" */
#define BESTIARY_VERSION 1u
#define BESTIARY_MAX_RECORDS 1024u

static int at_title;
static int loaded_since_title = 1;

static void write_u32_le(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static uint32_t read_u32_le(const uint8_t *src) {
    return (uint32_t)src[0] | ((uint32_t)src[1] << 8) | ((uint32_t)src[2] << 16) | ((uint32_t)src[3] << 24);
}

int port_bestiary_encode(const int32_t *ids, const uint32_t *counts, size_t n, uint8_t *buf, size_t cap,
                         size_t *out_len) {
    size_t nonzero = 0;
    size_t need;
    size_t i;
    size_t pos;

    if (out_len != NULL) {
        *out_len = 0;
    }
    if (n > 0 && (ids == NULL || counts == NULL)) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (counts[i] > 0) {
            nonzero++;
        }
    }
    if (nonzero > BESTIARY_MAX_RECORDS) {
        return 0;
    }
    need = 12u + nonzero * 8u;
    if (out_len != NULL) {
        *out_len = need;
    }
    if (buf == NULL) {
        return 1;
    }
    if (cap < need) {
        return 0;
    }
    write_u32_le(buf + 0, BESTIARY_MAGIC);
    write_u32_le(buf + 4, BESTIARY_VERSION);
    write_u32_le(buf + 8, (uint32_t)nonzero);
    pos = 12u;
    for (i = 0; i < n; i++) {
        if (counts[i] > 0) {
            write_u32_le(buf + pos, (uint32_t)ids[i]);
            write_u32_le(buf + pos + 4u, counts[i]);
            pos += 8u;
        }
    }
    return 1;
}

int port_bestiary_decode(const uint8_t *buf, size_t size, int32_t *ids, uint32_t *counts, size_t cap,
                         size_t *out_count) {
    uint32_t magic;
    uint32_t version;
    uint32_t count;
    size_t kept = 0;
    uint32_t i;

    if (out_count != NULL) {
        *out_count = 0;
    }
    if (buf == NULL || size < 12u) {
        return 0;
    }
    magic = read_u32_le(buf + 0);
    version = read_u32_le(buf + 4);
    count = read_u32_le(buf + 8);
    if (magic != BESTIARY_MAGIC || version != BESTIARY_VERSION || count > BESTIARY_MAX_RECORDS) {
        return 0;
    }
    if (size < 12u + (size_t)count * 8u) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        size_t off = 12u + (size_t)i * 8u;
        int32_t pid = (int32_t)read_u32_le(buf + off);
        uint32_t kills = read_u32_le(buf + off + 4u);
        if (kills == 0) {
            continue;
        }
        if (ids != NULL && counts != NULL && kept < cap) {
            ids[kept] = pid;
            counts[kept] = kills;
            kept++;
        }
    }
    if (out_count != NULL) {
        *out_count = kept;
    }
    return 1;
}

static int folder(char *out, size_t size) {
    const char *base = port_data_dir();
    if (base == NULL || base[0] == '\0') {
        return 0;
    }
    snprintf(out, size, "%s/bestiary", base);
#ifdef _WIN32
    _mkdir(base);
    _mkdir(out);
#else
    mkdir(base, 0755);
    mkdir(out, 0755);
#endif
    return 1;
}

static int write_state(const char *name) {
    char dir[1024], path[1200], temp[1300];
    size_t size;
    uint8_t *data;
    FILE *file;
    int ok;

    if (!folder(dir, sizeof(dir))) {
        return 0;
    }
    size = Bestiary_Serialize(NULL, 0);
    if (size == 0) {
        return 0;
    }
    data = malloc(size);
    if (data == NULL) {
        return 0;
    }
    if (Bestiary_Serialize(data, size) != size) {
        free(data);
        return 0;
    }
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    snprintf(temp, sizeof(temp), "%s.part", path);
    file = fopen(temp, "wb");
    ok = file != NULL && fwrite(data, 1, size, file) == size;
    if (file != NULL) {
        ok = fclose(file) == 0 && ok;
    }
    free(data);
    if (ok) {
#ifdef _WIN32
        ok = MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING) != 0;
#else
        ok = rename(temp, path) == 0;
#endif
    }
    if (!ok) {
        remove(temp);
        fprintf(stderr, "[bestiary] cannot write %s\n", path);
    }
    return ok;
}

static int read_state(const char *name) {
    char dir[1024], path[1200];
    long size;
    uint8_t *data;
    FILE *file;
    int ok;

    if (!folder(dir, sizeof(dir))) {
        return 0;
    }
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    file = fopen(path, "rb");
    if (file == NULL) {
        return 0;
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return 0;
    }
    size = ftell(file);
    if (size <= 0 || size > 65536L || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return 0;
    }
    data = malloc((size_t)size);
    if (data == NULL || fread(data, 1, (size_t)size, file) != (size_t)size) {
        free(data);
        fclose(file);
        return 0;
    }
    fclose(file);
    ok = Bestiary_Deserialize(data, (size_t)size);
    free(data);
    return ok;
}

void port_bestiary_card_file(const char *name, int writing) {
    static const char *const prefixes[] = {"BASLUS-20318G", "BESLES-50920G"};
    const char *g = NULL;
    char file[64];
    int i;

    if (name == NULL) {
        return;
    }
    for (i = 0; i < (int)(sizeof(prefixes) / sizeof(prefixes[0])); i++) {
        const char *hit = strstr(name, prefixes[i]);
        if (hit != NULL) {
            g = hit + strlen(prefixes[i]);
            break;
        }
    }
    if (g == NULL || g[0] < '0' || g[0] > '9' || g[1] < '0' || g[1] > '9' || g[2] != 0) {
        return;
    }
    snprintf(file, sizeof(file), "card_%c%c.dat", g[0], g[1]);
    if (writing) {
        if (write_state(file)) {
            port_event("bestiary: kept with memory card save %c%c", g[0], g[1]);
        }
    } else {
        loaded_since_title = 1;
        if (read_state(file)) {
            port_event("bestiary: memory card save %c%c brought back", g[0], g[1]);
        } else {
            Bestiary_ResetCounts();
        }
    }
}

static void quick_name(const char *path, char *out, size_t size) {
    const char *base = path, *p;
    for (p = path; *p; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    snprintf(out, size, "quick_%s.dat", base);
}

void port_bestiary_quick_saved(const char *path) {
    char file[300];
    if (path == NULL) {
        return;
    }
    quick_name(path, file, sizeof(file));
    write_state(file);
}

void port_bestiary_quick_loading(const char *path) {
    char file[300];
    if (path == NULL) {
        return;
    }
    loaded_since_title = 1;
    quick_name(path, file, sizeof(file));
    if (read_state(file)) {
        port_event("bestiary: entries of %s brought back", file);
    } else {
        Bestiary_ResetCounts();
    }
}

void port_bestiary_title(void) {
    if (!at_title) {
        at_title = 1;
        loaded_since_title = 0;
    }
    Bestiary_ResetCounts();
}

int port_bestiary_new_game(void) {
    int fresh = at_title && !loaded_since_title;
    at_title = 0;
    loaded_since_title = 1;
    if (fresh) {
        Bestiary_ResetCounts();
    }
    return fresh;
}
