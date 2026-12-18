/* Unit tests for Bestiary binary serialization and per-save isolation
   (port/platform/bestiary.c & port/include/port/bestiary.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#include <process.h>
#define getpid _getpid
#else
#include <unistd.h>
#endif

#include "port/bestiary.h"
#include "port/platform.h"
#include "port/settings.h"

#define CHECK(expr)                                                                                                   \
    do {                                                                                                              \
        if (!(expr)) {                                                                                                \
            fprintf(stderr, "bestiary_test: CHECK failed at line %d: %s\n", __LINE__, #expr);                         \
            exit(1);                                                                                                  \
        }                                                                                                             \
    } while (0)

#define MOCK_COUNT 4

static const int32_t k_mock_ids[MOCK_COUNT] = {11, 2, 10, 3};
static uint32_t mock_counts[MOCK_COUNT];
static char test_dir[256];

const char *port_data_dir(void) {
    return test_dir;
}

void port_event(const char *fmt, ...) {
    (void)fmt;
}

void Bestiary_ResetCounts(void) {
    memset(mock_counts, 0, sizeof(mock_counts));
}

size_t Bestiary_Serialize(uint8_t *buf, size_t cap) {
    size_t len = 0;
    if (!port_bestiary_encode(k_mock_ids, mock_counts, MOCK_COUNT, buf, cap, &len)) {
        return 0;
    }
    return len;
}

int Bestiary_Deserialize(const uint8_t *buf, size_t size) {
    int32_t ids[MOCK_COUNT];
    uint32_t counts[MOCK_COUNT];
    size_t n = 0;
    size_t i, j;

    Bestiary_ResetCounts();
    if (!port_bestiary_decode(buf, size, ids, counts, MOCK_COUNT, &n)) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        for (j = 0; j < MOCK_COUNT; j++) {
            if (k_mock_ids[j] == ids[i]) {
                mock_counts[j] = counts[i];
                break;
            }
        }
    }
    return 1;
}

static void cleanup_test_dir(void) {
    char path[512];
    static const char *const files[] = {
        "bestiary/card_00.dat",
        "bestiary/card_01.dat",
        "bestiary/quick_slotA.kf4quick.dat",
        "bestiary/quick_slotB.kf4quick.dat",
    };
    size_t i;

    for (i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        snprintf(path, sizeof(path), "%s/%s", test_dir, files[i]);
        remove(path);
    }
    snprintf(path, sizeof(path), "%s/bestiary", test_dir);
#ifdef _WIN32
    _rmdir(path);
    _rmdir(test_dir);
#else
    rmdir(path);
    rmdir(test_dir);
#endif
}

static void test_codec(void) {
    uint8_t buf[64];
    int32_t ids_out[MOCK_COUNT];
    uint32_t cnt_out[MOCK_COUNT];
    size_t len = 0, decoded_n = 0;

    /* All zeros encodes a 12-byte header and decodes cleanly */
    Bestiary_ResetCounts();
    CHECK(port_bestiary_encode(k_mock_ids, mock_counts, MOCK_COUNT, NULL, 0, &len) == 1);
    CHECK(len == 12u);
    CHECK(port_bestiary_encode(k_mock_ids, mock_counts, MOCK_COUNT, buf, len - 1u, &len) == 0);
    CHECK(port_bestiary_encode(k_mock_ids, mock_counts, MOCK_COUNT, buf, sizeof(buf), &len) == 1);
    CHECK(port_bestiary_decode(buf, len, ids_out, cnt_out, MOCK_COUNT, &decoded_n) == 1);
    CHECK(decoded_n == 0);

    /* Nonzero round-trip */
    mock_counts[1] = 4u;  /* Green Slime (2) */
    mock_counts[3] = 13u; /* Poison Slime (3) */
    CHECK(port_bestiary_encode(k_mock_ids, mock_counts, MOCK_COUNT, NULL, 0, &len) == 1);
    CHECK(len == 12u + 2u * 8u);
    CHECK(port_bestiary_encode(k_mock_ids, mock_counts, MOCK_COUNT, buf, sizeof(buf), &len) == 1);
    CHECK(port_bestiary_decode(buf, len, ids_out, cnt_out, MOCK_COUNT, &decoded_n) == 1);
    CHECK(decoded_n == 2u);
    CHECK(ids_out[0] == 2 && cnt_out[0] == 4u);
    CHECK(ids_out[1] == 3 && cnt_out[1] == 13u);

    /* Truncated / corrupt header rejection */
    CHECK(port_bestiary_decode(buf, len - 1u, ids_out, cnt_out, MOCK_COUNT, &decoded_n) == 0);
    CHECK(port_bestiary_decode(buf, 8u, ids_out, cnt_out, MOCK_COUNT, &decoded_n) == 0);
    buf[0] ^= 0xFFu;
    CHECK(port_bestiary_decode(buf, len, ids_out, cnt_out, MOCK_COUNT, &decoded_n) == 0);
    buf[0] ^= 0xFFu;
    buf[4] = 99u; /* wrong version */
    CHECK(port_bestiary_decode(buf, len, ids_out, cnt_out, MOCK_COUNT, &decoded_n) == 0);
}

static void test_unsaved_kills_and_card_isolation(void) {
    /* Load slot 00 when no companion bestiary exists -> starts at 0 */
    port_bestiary_title();
    port_bestiary_card_file("/BASLUS-20318S/BASLUS-20318G00", 0);
    CHECK(port_bestiary_new_game() == 0);
    CHECK(mock_counts[3] == 0);

    /* Rack up unsaved Poison Slime kills, do NOT save */
    mock_counts[3] = 13u;
    mock_counts[2] = 5u;

    /* Returning to title & reloading slot 00 discards unsaved kills */
    port_bestiary_title();
    CHECK(mock_counts[3] == 0 && mock_counts[2] == 0);
    port_bestiary_card_file("/BASLUS-20318S/BASLUS-20318G00", 0);
    CHECK(port_bestiary_new_game() == 0);
    CHECK(mock_counts[3] == 0 && mock_counts[2] == 0);

    /* Kill 2 Green Slimes and save to card 00 */
    mock_counts[1] = 2u;
    port_bestiary_card_file("/BASLUS-20318S/BASLUS-20318G00", 1);

    /* Kill more unsaved slimes, then reload card 00 -> exact saved state (2 Green, 0 Poison) */
    mock_counts[1] = 9u;
    mock_counts[3] = 13u;
    port_bestiary_card_file("/BASLUS-20318S/BASLUS-20318G00", 0);
    CHECK(mock_counts[1] == 2u && mock_counts[3] == 0);

    /* Switching to empty BESLES-50920G01 resets to 0 */
    port_bestiary_card_file("/BESLES-50920S/BESLES-50920G01", 0);
    CHECK(mock_counts[1] == 0 && mock_counts[3] == 0);

    /* Save and reload BESLES-50920G01 independently */
    mock_counts[0] = 6u;
    port_bestiary_card_file("/BESLES-50920S/BESLES-50920G01", 1);
    mock_counts[0] = 99u;
    port_bestiary_card_file("/BESLES-50920S/BESLES-50920G01", 0);
    CHECK(mock_counts[0] == 6u && mock_counts[1] == 0);
}

static void test_quicksave_and_new_game(void) {
    /* Quick save slot A with 3 Poison Slime kills */
    Bestiary_ResetCounts();
    mock_counts[3] = 3u;
    port_bestiary_quick_saved("<path/to/slotA.kf4quick>");

    /* Kill more without saving, then quick load slot A */
    mock_counts[3] = 17u;
    mock_counts[2] = 7u;
    port_bestiary_quick_loading("<path/to/slotA.kf4quick>");
    CHECK(mock_counts[3] == 3u && mock_counts[2] == 0);

    /* Loading absent quick save B resets to 0 */
    port_bestiary_quick_loading("<path/to/slotB.kf4quick>");
    CHECK(mock_counts[3] == 0 && mock_counts[2] == 0);

    /* New Game from title clears any counts; Continue preserves loaded card */
    mock_counts[1] = 4u;
    port_bestiary_title();
    CHECK(mock_counts[1] == 0);
    CHECK(port_bestiary_new_game() == 1);
    CHECK(mock_counts[1] == 0);

    port_bestiary_title();
    port_bestiary_card_file("/BASLUS-20318S/BASLUS-20318G00", 0);
    CHECK(mock_counts[1] == 2u);
    CHECK(port_bestiary_new_game() == 0);
    CHECK(mock_counts[1] == 2u);
}

int main(void) {
    snprintf(test_dir, sizeof(test_dir), "bestiary_test_tmp_%d", (int)getpid());
    cleanup_test_dir();

    test_codec();
    test_unsaved_kills_and_card_isolation();
    test_quicksave_and_new_game();

    cleanup_test_dir();
    printf("bestiary_test: all passed\n");
    return 0;
}
