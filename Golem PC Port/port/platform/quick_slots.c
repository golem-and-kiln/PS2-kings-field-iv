/* Quick slots platform layer: fixed-slot (0..3 -> keys 1..4) state-machine operations,
   key press latches, and per-save persistence (<data_dir>/quick_slots/{live,card_NN,quick_*}.txt). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#endif

#include "port/platform.h"
#include "port/settings.h"
#include "port/quick_slots.h"

PortQuickSlots port_quick_slots;
PortQuickSlotsHud port_quick_slots_hud;
PortQuickSlotsMenu port_quick_slots_menu;

static int slot_keys[PORT_QUICK_SLOTS_COUNT];

static int at_title;
static int loaded_since_title = 1;
static int live_loaded;
static int reloaded_flag;

/* ---- Pure fixed-slot state-machine operations -------------------------------------------------- */
int port_quick_slots_find(const PortQuickSlots *qs, int item) {
    int i;
    if (qs == NULL || item <= 0) {
        return -1;
    }
    for (i = 0; i < PORT_QUICK_SLOTS_COUNT; i++) {
        if (qs->items[i] == item) {
            return i;
        }
    }
    return -1;
}

int port_quick_slots_count(const PortQuickSlots *qs) {
    int i, count = 0;
    if (qs == NULL) {
        return 0;
    }
    for (i = 0; i < PORT_QUICK_SLOTS_COUNT; i++) {
        if (qs->items[i] > 0) {
            count++;
        }
    }
    return count;
}

int port_quick_slots_set(PortQuickSlots *qs, int slot, int item) {
    int i;
    if (qs == NULL || slot < 0 || slot >= PORT_QUICK_SLOTS_COUNT) {
        return 0;
    }
    if (item <= 0) {
        if (qs->items[slot] == 0) {
            return 0;
        }
        qs->items[slot] = 0;
        return 1;
    }
    for (i = 0; i < PORT_QUICK_SLOTS_COUNT; i++) {
        if (i != slot && qs->items[i] == item) {
            qs->items[i] = 0;
        }
    }
    qs->items[slot] = item;
    return 1;
}

int port_quick_slots_add(PortQuickSlots *qs, int item) {
    int i;
    if (qs == NULL || item <= 0) {
        return 0;
    }
    if (port_quick_slots_find(qs, item) >= 0) {
        return 0;
    }
    for (i = 0; i < PORT_QUICK_SLOTS_COUNT; i++) {
        if (qs->items[i] <= 0) {
            qs->items[i] = item;
            return 1;
        }
    }
    return 0;
}

int port_quick_slots_remove(PortQuickSlots *qs, int item) {
    int idx;
    if (qs == NULL || item <= 0) {
        return 0;
    }
    idx = port_quick_slots_find(qs, item);
    if (idx < 0) {
        return 0;
    }
    qs->items[idx] = 0;
    return 1;
}

int port_quick_slots_reconcile(PortQuickSlots *qs, const uint8_t *counts, int max_items, int (*is_consumable)(int)) {
    int i, j;
    int changed = 0;

    if (qs == NULL) {
        return 0;
    }
    for (i = 0; i < PORT_QUICK_SLOTS_COUNT; i++) {
        int id = qs->items[i];
        int keep = id > 0;
        if (keep && counts != NULL) {
            keep = id < max_items && counts[id] > 0;
        }
        if (keep && is_consumable != NULL) {
            keep = is_consumable(id) != 0;
        }
        if (keep) {
            for (j = 0; j < i; j++) {
                if (qs->items[j] == id) {
                    keep = 0;
                    break;
                }
            }
        }
        if (id != 0 && !keep) {
            qs->items[i] = 0;
            changed = 1;
        }
    }
    if (qs->active < 0 || qs->active >= PORT_QUICK_SLOTS_COUNT) {
        qs->active = 0;
        changed = 1;
    }
    return changed;
}

int port_quick_slots_on_pickup(PortQuickSlots *qs, int item) {
    return port_quick_slots_add(qs, item);
}

int port_quick_slots_serialize(const PortQuickSlots *qs, char *buf, size_t size) {
    int n;
    if (qs == NULL || buf == NULL || size == 0) {
        return 0;
    }
    n = snprintf(buf, size, "active=%d\nslot0=%d\nslot1=%d\nslot2=%d\nslot3=%d\n", qs->active, qs->items[0],
                 qs->items[1], qs->items[2], qs->items[3]);
    if (n < 0 || (size_t)n >= size) {
        buf[0] = '\0';
        return 0;
    }
    return n;
}

int port_quick_slots_parse(const char *buf, PortQuickSlots *qs) {
    PortQuickSlots parsed;
    int saw_key = 0;
    const char *p;
    int i, j;

    if (buf == NULL || qs == NULL) {
        return 0;
    }
    memset(&parsed, 0, sizeof(parsed));
    p = buf;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        if (strncmp(p, "active=", 7) == 0) {
            char *end = NULL;
            long val = strtol(p + 7, &end, 10);
            if (end != p + 7) {
                if (val >= 0 && val < PORT_QUICK_SLOTS_COUNT) {
                    parsed.active = (int)val;
                }
                saw_key = 1;
            }
        } else if (strncmp(p, "slot", 4) == 0 && p[4] >= '0' && p[4] <= '3' && p[5] == '=') {
            int slot = p[4] - '0';
            char *end = NULL;
            long val = strtol(p + 6, &end, 10);
            if (end != p + 6) {
                parsed.items[slot] = val > 0 ? (int)val : 0;
                saw_key = 1;
            }
        }
        while (*p != '\0' && *p != '\n') {
            p++;
        }
    }
    if (!saw_key) {
        return 0;
    }
    for (i = 0; i < PORT_QUICK_SLOTS_COUNT; i++) {
        if (parsed.items[i] <= 0) {
            parsed.items[i] = 0;
            continue;
        }
        for (j = 0; j < i; j++) {
            if (parsed.items[j] == parsed.items[i]) {
                parsed.items[i] = 0;
                break;
            }
        }
    }
    *qs = parsed;
    return 1;
}

/* ---- Key latches ------------------------------------------------------------------------------- */
void port_quick_slots_key_slot(int slot) {
    if (slot >= 0 && slot < PORT_QUICK_SLOTS_COUNT) {
        slot_keys[slot] = 1;
    }
}

int port_quick_slots_take_slot(int slot) {
    int v;
    if (slot < 0 || slot >= PORT_QUICK_SLOTS_COUNT) {
        return 0;
    }
    v = slot_keys[slot];
    slot_keys[slot] = 0;
    return v;
}

void port_quick_slots_clear_keys(void) {
    memset(slot_keys, 0, sizeof(slot_keys));
}

/* ---- Per-save persistence ---------------------------------------------------------------------- */
static void folder(char *out, size_t size) {
    snprintf(out, size, "%s/quick_slots", port_data_dir());
#ifdef _WIN32
    _mkdir(port_data_dir());
    _mkdir(out);
#else
    mkdir(port_data_dir(), 0755);
    mkdir(out, 0755);
#endif
}

static int write_state(const char *name) {
    char dir[1024], path[1200], temp[1300], text[256];
    int len;
    FILE *file;
    int ok;

    len = port_quick_slots_serialize(&port_quick_slots, text, sizeof(text));
    if (len <= 0) {
        return 0;
    }
    folder(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    snprintf(temp, sizeof(temp), "%s.part", path);
    file = fopen(temp, "wb");
    ok = file != NULL && fwrite(text, 1, (size_t)len, file) == (size_t)len;
    if (file != NULL) {
        ok = fclose(file) == 0 && ok;
    }
    if (ok) {
#ifdef _WIN32
        ok = MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING) != 0;
#else
        ok = rename(temp, path) == 0;
#endif
    }
    if (!ok) {
        remove(temp);
        fprintf(stderr, "[quick_slots] cannot write %s\n", path);
    }
    return ok;
}

static int read_state(const char *name) {
    char dir[1024], path[1200], text[512];
    PortQuickSlots loaded;
    FILE *file;
    size_t n;

    folder(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    file = fopen(path, "rb");
    if (file == NULL) {
        return 0;
    }
    n = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    text[n] = '\0';
    if (!port_quick_slots_parse(text, &loaded)) {
        return 0;
    }
    port_quick_slots = loaded;
    return 1;
}

void port_quick_slots_load_live(void) {
    if (live_loaded) {
        return;
    }
    live_loaded = 1;
    if (read_state("live.txt")) {
        reloaded_flag = 1;
    }
}

void port_quick_slots_changed(void) {
    live_loaded = 1;
    write_state("live.txt");
}

void port_quick_slots_card_file(const char *name, int writing) {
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
    snprintf(file, sizeof(file), "card_%c%c.txt", g[0], g[1]);
    if (writing) {
        if (write_state(file)) {
            port_event("quick_slots: kept with memory card save %c%c", g[0], g[1]);
        }
        port_quick_slots_changed();
    } else {
        loaded_since_title = 1;
        live_loaded = 1;
        reloaded_flag = 1;
        if (read_state(file)) {
            port_event("quick_slots: memory card save %c%c brought back", g[0], g[1]);
        } else {
            memset(&port_quick_slots, 0, sizeof(port_quick_slots));
        }
        write_state("live.txt");
    }
}

static void quick_name(const char *path, char *out, size_t size) {
    const char *base = path, *p;
    for (p = path; *p; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    snprintf(out, size, "quick_%s.txt", base);
}

void port_quick_slots_quick_saved(const char *path) {
    char file[300];
    if (path == NULL) {
        return;
    }
    quick_name(path, file, sizeof(file));
    write_state(file);
    port_quick_slots_changed();
}

void port_quick_slots_quick_loading(const char *path) {
    char file[300];
    if (path == NULL) {
        return;
    }
    loaded_since_title = 1;
    live_loaded = 1;
    reloaded_flag = 1;
    quick_name(path, file, sizeof(file));
    if (read_state(file)) {
        port_event("quick_slots: quick slots of %s brought back", file);
    } else {
        memset(&port_quick_slots, 0, sizeof(port_quick_slots));
    }
    write_state("live.txt");
}

void port_quick_slots_title(void) {
    if (!at_title) {
        at_title = 1;
        loaded_since_title = 0;
    }
    port_quick_slots_clear_keys();
    memset(&port_quick_slots_hud, 0, sizeof(port_quick_slots_hud));
    memset(&port_quick_slots_menu, 0, sizeof(port_quick_slots_menu));
}

int port_quick_slots_new_game(void) {
    int fresh = at_title && !loaded_since_title;
    at_title = 0;
    loaded_since_title = 1;
    if (fresh) {
        live_loaded = 1;
        reloaded_flag = 0;
        memset(&port_quick_slots, 0, sizeof(port_quick_slots));
        memset(&port_quick_slots_hud, 0, sizeof(port_quick_slots_hud));
        memset(&port_quick_slots_menu, 0, sizeof(port_quick_slots_menu));
        port_quick_slots_clear_keys();
        write_state("live.txt");
    }
    return fresh;
}

int port_quick_slots_take_reloaded(void) {
    int v = reloaded_flag;
    reloaded_flag = 0;
    return v;
}
