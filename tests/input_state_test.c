#include "input_state.h"
#include <stddef.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

static void press(uint8_t keys[INPUT_KEY_BYTES], unsigned usage) {
    keys[usage / 8] |= (uint8_t)(1u << (usage % 8));
}

static bool keyboard_is(uint8_t modifiers, uint8_t first, uint8_t second) {
    uint8_t expected[8] = {modifiers, 0, first, second};
    uint8_t packet[8];
    if (!input_state_keyboard_peek(packet)) return false;
    bool same = memcmp(packet, expected, 8) == 0;
    input_state_keyboard_consume();
    return same;
}

static bool mouse_is(uint8_t buttons, int8_t x, int8_t y) {
    input_mouse_packet_t packet;
    if (!input_state_mouse_peek(&packet)) return false;
    bool same = packet.buttons == buttons && packet.x == x && packet.y == y;
    input_state_mouse_consume(&packet);
    return same;
}

int main(void) {
    uint8_t a[INPUT_KEY_BYTES] = {0}, b[INPUT_KEY_BYTES] = {0}, empty[INPUT_KEY_BYTES] = {0};
    uint8_t left = 1, right = 2, both = 3, released = 0;
    uint8_t packet[8];
    input_mouse_packet_t mouse;
    input_state_init();
    CHECK(keyboard_is(0, 0, 0));

    // Two physical keyboards: modifiers and distinct keys are merged.
    press(a, 4); press(a, 0xe1);
    press(b, 5); press(b, 0xe0);
    input_state_update(0, 0, 1, a, NULL, 0, 0, 0, 0);
    input_state_update(1, 0, 1, b, NULL, 0, 0, 0, 0);
    CHECK(keyboard_is(2, 4, 0));
    CHECK(keyboard_is(3, 4, 5));
    input_state_clear_device(0);
    CHECK(keyboard_is(1, 5, 0));

    // The same key stays down after one keyboard releases it.
    input_state_update(0, 0, 1, b, NULL, 0, 0, 0, 0);
    CHECK(!input_state_keyboard_peek(packet));
    input_state_update(1, 0, 1, empty, NULL, 0, 0, 0, 0);
    CHECK(!input_state_keyboard_peek(packet));
    input_state_clear_device(0);
    CHECK(keyboard_is(0, 0, 0));

    // Independent report IDs and services on one keyboard retain their state.
    input_state_update(0, 0, 1, a, NULL, 0, 0, 0, 0);
    input_state_update(0, 1, 1, b, NULL, 0, 0, 0, 0);
    CHECK(keyboard_is(2, 4, 0));
    CHECK(keyboard_is(3, 4, 5));
    input_state_update(0, 0, 1, empty, NULL, 0, 0, 0, 0);
    CHECK(keyboard_is(1, 5, 0));
    input_state_clear_device(0);
    CHECK(keyboard_is(0, 0, 0));

    // Two mice can move and drag simultaneously. Releasing the same button
    // on one does not release it on the other.
    input_state_update(2, 0, 1, NULL, &left, 0, 0, 0, 0);
    input_state_update(3, 0, 1, NULL, &both, 0, 0, 0, 0);
    CHECK(mouse_is(1, 0, 0));
    CHECK(mouse_is(3, 0, 0));
    input_state_clear_device(2);
    CHECK(!input_state_mouse_peek(&mouse));
    input_state_update(3, 0, 1, NULL, &right, 0, 0, 0, 0);
    CHECK(mouse_is(2, 0, 0));
    input_state_clear_device(3);
    CHECK(mouse_is(0, 0, 0));

    // Movement coalesces without dropping the excess over one USB report.
    input_state_update(2, 0, 1, NULL, NULL, 100, -80, 0, 0);
    input_state_update(3, 0, 1, NULL, NULL, 100, -80, 0, 0);
    CHECK(mouse_is(0, 127, -127));
    CHECK(mouse_is(0, 73, -33));
    CHECK(!input_state_mouse_peek(&mouse));

    // A complete click received before the USB endpoint is ready still emits
    // press and release separately.
    input_state_update(2, 0, 1, NULL, &left, 0, 0, 0, 0);
    input_state_update(2, 0, 1, NULL, &released, 0, 0, 0, 0);
    CHECK(mouse_is(1, 0, 0));
    CHECK(mouse_is(0, 0, 0));

    // More than six simultaneous non-modifier keys uses HID ErrorRollOver.
    memset(a, 0, sizeof(a)); memset(b, 0, sizeof(b));
    for (unsigned i = 4; i < 8; i++) press(a, i);
    for (unsigned i = 8; i < 11; i++) press(b, i);
    input_state_update(0, 0, 1, a, NULL, 0, 0, 0, 0);
    input_state_update(1, 0, 1, b, NULL, 0, 0, 0, 0);
    CHECK(input_state_keyboard_peek(packet)); input_state_keyboard_consume();
    CHECK(input_state_keyboard_peek(packet));
    for (unsigned i = 2; i < 8; i++) CHECK(packet[i] == 1);
    input_state_keyboard_consume();
    input_state_clear_device(1);
    CHECK(input_state_keyboard_peek(packet));
    CHECK(packet[2] == 4 && packet[5] == 7 && packet[6] == 0);
    input_state_keyboard_consume();
    input_state_clear_device(0);CHECK(keyboard_is(0,0,0));
    input_state_update(4,0,1,b,NULL,0,0,0,0);
    CHECK(input_state_keyboard_peek(packet)&&packet[2]==8&&packet[4]==10);
    input_state_keyboard_consume();input_state_clear_device(4);CHECK(keyboard_is(0,0,0));
    return 0;
}

