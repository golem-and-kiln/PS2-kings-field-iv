/* Unit tests for the fixed 1-4 consumable quick-slot state machine and serialization
   (port/platform/quick_slots.c & port/include/port/quick_slots.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/platform.h"
#include "port/quick_slots.h"
#include "port/settings.h"

#define CHECK(expr)                                                                                                   \
    do {                                                                                                              \
        if (!(expr)) {                                                                                                \
            fprintf(stderr, "quick_slots_test: CHECK failed at line %d: %s\n", __LINE__, #expr);                     \
            exit(1);                                                                                                  \
        }                                                                                                             \
    } while (0)

const char *port_data_dir(void) {
    return ".";
}

void port_event(const char *fmt, ...) {
    (void)fmt;
}

static int dummy_is_consumable(int item) {
    return item == 6 || item == 7 || item == 8 || item == 15 || item == 16;
}

static void test_add_find_count_cap(void) {
    PortQuickSlots qs;
    memset(&qs, 0, sizeof(qs));

    CHECK(port_quick_slots_count(&qs) == 0);
    CHECK(port_quick_slots_find(&qs, 6) == -1);
    CHECK(port_quick_slots_add(&qs, 0) == 0);
    CHECK(port_quick_slots_add(&qs, -5) == 0);

    CHECK(port_quick_slots_add(&qs, 6) == 1);
    CHECK(port_quick_slots_count(&qs) == 1);
    CHECK(port_quick_slots_find(&qs, 6) == 0);

    /* Duplicate rejected */
    CHECK(port_quick_slots_add(&qs, 6) == 0);

    CHECK(port_quick_slots_add(&qs, 7) == 1);
    CHECK(port_quick_slots_add(&qs, 8) == 1);
    CHECK(port_quick_slots_add(&qs, 15) == 1);
    CHECK(port_quick_slots_count(&qs) == 4);

    /* 5th item rejected when full */
    CHECK(port_quick_slots_add(&qs, 16) == 0);
    CHECK(port_quick_slots_find(&qs, 16) == -1);
}

static void test_set_and_fixed_remove(void) {
    PortQuickSlots qs;
    memset(&qs, 0, sizeof(qs));

    CHECK(port_quick_slots_set(&qs, -1, 6) == 0);
    CHECK(port_quick_slots_set(&qs, 4, 6) == 0);

    /* Direct slot assignment works even sparsely (slot 2 first, then slot 0) */
    CHECK(port_quick_slots_set(&qs, 2, 6) == 1);
    CHECK(qs.items[0] == 0 && qs.items[1] == 0 && qs.items[2] == 6 && qs.items[3] == 0);
    CHECK(port_quick_slots_find(&qs, 6) == 2);

    /* Assigning item 6 to slot 0 moves it out of slot 2 without leaving a duplicate */
    CHECK(port_quick_slots_set(&qs, 0, 6) == 1);
    CHECK(qs.items[0] == 6 && qs.items[2] == 0);

    /* Fill remaining slots and remove middle slot 1 -> slots 2 & 3 stay put */
    CHECK(port_quick_slots_set(&qs, 1, 7) == 1);
    CHECK(port_quick_slots_set(&qs, 2, 8) == 1);
    CHECK(port_quick_slots_set(&qs, 3, 15) == 1);
    CHECK(port_quick_slots_remove(&qs, 7) == 1);
    CHECK(qs.items[0] == 6 && qs.items[1] == 0 && qs.items[2] == 8 && qs.items[3] == 15);
    CHECK(port_quick_slots_count(&qs) == 3);

    /* Next pickup / add goes into the newly freed slot 1 */
    CHECK(port_quick_slots_add(&qs, 16) == 1);
    CHECK(qs.items[1] == 16);
    CHECK(port_quick_slots_set(&qs, 1, 0) == 1);
    CHECK(qs.items[1] == 0);
}

static void test_reconcile_fixed_positions(void) {
    PortQuickSlots qs;
    uint8_t counts[32];

    memset(&qs, 0, sizeof(qs));
    memset(counts, 0, sizeof(counts));
    counts[6] = 3;
    counts[7] = 1;
    counts[8] = 2;
    counts[25] = 4; /* non-consumable */

    CHECK(port_quick_slots_set(&qs, 0, 6) == 1);
    CHECK(port_quick_slots_set(&qs, 1, 7) == 1);
    CHECK(port_quick_slots_set(&qs, 2, 8) == 1);
    qs.items[3] = 25; /* inject non-consumable */

    CHECK(port_quick_slots_reconcile(&qs, counts, 32, dummy_is_consumable) == 1);
    CHECK(qs.items[0] == 6 && qs.items[1] == 7 && qs.items[2] == 8 && qs.items[3] == 0);

    /* Deplete item 7 in slot 1 -> item 8 stays in fixed slot 2 (key 3)! */
    counts[7] = 0;
    CHECK(port_quick_slots_reconcile(&qs, counts, 32, dummy_is_consumable) == 1);
    CHECK(qs.items[0] == 6 && qs.items[1] == 0 && qs.items[2] == 8 && qs.items[3] == 0);

    /* Duplicate pruning keeps earlier slot */
    qs.items[3] = 6;
    CHECK(port_quick_slots_reconcile(&qs, counts, 32, dummy_is_consumable) == 1);
    CHECK(qs.items[0] == 6 && qs.items[3] == 0);
}

static void test_pickup(void) {
    PortQuickSlots qs;
    memset(&qs, 0, sizeof(qs));

    CHECK(port_quick_slots_set(&qs, 2, 15) == 1);
    CHECK(port_quick_slots_on_pickup(&qs, 6) == 1);  /* slot 0 */
    CHECK(port_quick_slots_on_pickup(&qs, 6) == 0);  /* duplicate skipped */
    CHECK(port_quick_slots_on_pickup(&qs, 7) == 1);  /* slot 1 */
    CHECK(port_quick_slots_on_pickup(&qs, 8) == 1);  /* slot 3 (slot 2 already occupied by 15) */
    CHECK(port_quick_slots_on_pickup(&qs, 16) == 0); /* 4/4 full */
    CHECK(qs.items[0] == 6 && qs.items[1] == 7 && qs.items[2] == 15 && qs.items[3] == 8);
}

static void test_serialize_parse_and_keys(void) {
    PortQuickSlots a, b;
    char buf[128];

    memset(&a, 0, sizeof(a));
    CHECK(port_quick_slots_set(&a, 1, 15) == 1);
    CHECK(port_quick_slots_set(&a, 3, 7) == 1);

    CHECK(port_quick_slots_serialize(&a, buf, sizeof(buf)) > 0);
    memset(&b, 0, sizeof(b));
    CHECK(port_quick_slots_parse(buf, &b) == 1);
    CHECK(b.items[0] == 0 && b.items[1] == 15 && b.items[2] == 0 && b.items[3] == 7);

    /* Malformed input rejected */
    CHECK(port_quick_slots_parse("", &b) == 0);
    CHECK(port_quick_slots_parse("not_valid_data\n", &b) == 0);

    /* Sparse positions preserved, duplicates dropped on parse */
    CHECK(port_quick_slots_parse("active=99\nslot0=0\nslot1=15\nslot2=15\nslot3=7\n", &b) == 1);
    CHECK(b.items[0] == 0 && b.items[1] == 15 && b.items[2] == 0 && b.items[3] == 7);

    /* Key latches 0..3 */
    port_quick_slots_clear_keys();
    for (int i = 0; i < PORT_QUICK_SLOTS_COUNT; i++) {
        CHECK(port_quick_slots_take_slot(i) == 0);
    }
    port_quick_slots_key_slot(-1);
    port_quick_slots_key_slot(4);
    port_quick_slots_key_slot(0);
    port_quick_slots_key_slot(2);
    port_quick_slots_key_slot(3);
    CHECK(port_quick_slots_take_slot(0) == 1);
    CHECK(port_quick_slots_take_slot(0) == 0);
    CHECK(port_quick_slots_take_slot(1) == 0);
    CHECK(port_quick_slots_take_slot(2) == 1);
    CHECK(port_quick_slots_take_slot(3) == 1);

    port_quick_slots_key_slot(1);
    port_quick_slots_clear_keys();
    CHECK(port_quick_slots_take_slot(1) == 0);
}

int main(void) {
    test_add_find_count_cap();
    test_set_and_fixed_remove();
    test_reconcile_fixed_positions();
    test_pickup();
    test_serialize_parse_and_keys();
    printf("quick_slots_test: all passed\n");
    return 0;
}
