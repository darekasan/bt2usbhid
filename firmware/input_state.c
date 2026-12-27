#include "input_state.h"
#include <limits.h>
#include <string.h>

#define REPORTS_PER_DEVICE 16
#define QUEUE_LENGTH 32

typedef struct {
    bool used;
    uint8_t service, id, keys[INPUT_KEY_BYTES], buttons;
} report_state_t;

typedef struct {
    uint8_t buttons;
    int32_t x, y, wheel, pan;
} mouse_event_t;

static report_state_t reports[INPUT_DEVICE_COUNT][REPORTS_PER_DEVICE];
static uint8_t keyboard_queue[QUEUE_LENGTH][8], latest_keyboard[8];
static mouse_event_t mouse_queue[QUEUE_LENGTH];
static uint8_t latest_buttons;
static unsigned keyboard_head, keyboard_count, mouse_head, mouse_count;

static unsigned queue_index(unsigned head, unsigned offset) {
    return (head + offset) % QUEUE_LENGTH;
}

static bool key_is_set(const uint8_t *keys, unsigned usage) {
    return (keys[usage / 8] & (1u << (usage % 8))) != 0;
}

static void merged_keyboard(uint8_t packet[8]) {
    uint8_t keys[INPUT_KEY_BYTES] = {0};
    memset(packet, 0, 8);
    for (unsigned device = 0; device < INPUT_DEVICE_COUNT; device++) {
        for (unsigned report = 0; report < REPORTS_PER_DEVICE; report++) {
            const report_state_t *state = &reports[device][report];
            if (!state->used) continue;
            for (unsigned byte = 0; byte < INPUT_KEY_BYTES; byte++)
                keys[byte] |= state->keys[byte];
        }
    }
    // Boot Keyboard format. The modifier usages are the byte at 0xe0 / 8.
    packet[0] = keys[0xe0 / 8];
    unsigned count = 0;
    for (unsigned usage = 4; usage < 0xe0; usage++) {
        if (!key_is_set(keys, usage)) continue;
        if (count == 6) {
            // USB HID Boot Keyboard ErrorRollOver. Resume with actual held
            // keys as soon as the combined count returns to six or fewer.
            memset(packet + 2, 1, 6);
            return;
        }
        packet[2 + count++] = (uint8_t)usage;
    }
}

static void queue_keyboard(void) {
    uint8_t packet[8];
    merged_keyboard(packet);
    if (memcmp(packet, latest_keyboard, sizeof(packet)) == 0) return;
    memcpy(latest_keyboard, packet, sizeof(packet));

    // Preserve both press and release while the USB endpoint is busy. If
    // unusually many events accumulate, retain the final key state.
    if (keyboard_count == QUEUE_LENGTH) {
        memcpy(keyboard_queue[queue_index(keyboard_head, keyboard_count - 1)], packet, 8);
    } else {
        memcpy(keyboard_queue[queue_index(keyboard_head, keyboard_count++)], packet, 8);
    }
}

static uint8_t merged_buttons(void) {
    uint8_t buttons = 0;
    for (unsigned device = 0; device < INPUT_DEVICE_COUNT; device++)
        for (unsigned report = 0; report < REPORTS_PER_DEVICE; report++)
            if (reports[device][report].used)
                buttons |= reports[device][report].buttons;
    return buttons;
}

static int32_t saturating_add(int32_t a, int32_t b) {
    int64_t sum = (int64_t)a + b;
    if (sum > INT32_MAX) return INT32_MAX;
    if (sum < INT32_MIN) return INT32_MIN;
    return (int32_t)sum;
}

static void queue_mouse(int32_t x, int32_t y, int32_t wheel, int32_t pan) {
    uint8_t buttons = merged_buttons();
    if (buttons == latest_buttons && !x && !y && !wheel && !pan) return;

    mouse_event_t *event;
    if (mouse_count &&
        (buttons == latest_buttons || mouse_count == QUEUE_LENGTH)) {
        // Coalesce movement only within a single button state. On overflow
        // retain movement and the latest button state to prevent stuck keys.
        event = &mouse_queue[queue_index(mouse_head, mouse_count - 1)];
    } else {
        event = &mouse_queue[queue_index(mouse_head, mouse_count++)];
        memset(event, 0, sizeof(*event));
    }
    latest_buttons = buttons;
    event->buttons = buttons;
    event->x = saturating_add(event->x, x);
    event->y = saturating_add(event->y, y);
    event->wheel = saturating_add(event->wheel, wheel);
    event->pan = saturating_add(event->pan, pan);
}

static report_state_t *find_report(unsigned device, uint8_t service, uint8_t id) {
    report_state_t *free_report = NULL;
    for (unsigned i = 0; i < REPORTS_PER_DEVICE; i++) {
        report_state_t *state = &reports[device][i];
        if (state->used && state->service == service && state->id == id) return state;
        if (!state->used && !free_report) free_report = state;
    }
    if (free_report) {
        free_report->used = true;
        free_report->service = service;
        free_report->id = id;
    }
    return free_report;
}

void input_state_init(void) {
    memset(reports, 0, sizeof(reports));
    memset(latest_keyboard, 0, sizeof(latest_keyboard));
    memset(keyboard_queue, 0, sizeof(keyboard_queue));
    memset(mouse_queue, 0, sizeof(mouse_queue));
    latest_buttons = 0;
    keyboard_head = mouse_head = 0;
    keyboard_count = 1; // Send an initial all-keys-released report.
    mouse_count = 0;
}

void input_state_clear_device(unsigned device) {
    if (device >= INPUT_DEVICE_COUNT) return;
    memset(reports[device], 0, sizeof(reports[device]));
    queue_keyboard();
    queue_mouse(0, 0, 0, 0);
}

void input_state_update(unsigned device, uint8_t service, uint8_t report_id,
                        const uint8_t *keyboard, const uint8_t *buttons,
                        int32_t x, int32_t y, int32_t wheel, int32_t pan) {
    if (device >= INPUT_DEVICE_COUNT) return;
    if (keyboard || buttons) {
        report_state_t *state = find_report(device, service, report_id);
        if (state) {
            if (keyboard) {
                memcpy(state->keys, keyboard, INPUT_KEY_BYTES);
                queue_keyboard();
            }
            if (buttons) state->buttons = *buttons;
        }
    }
    queue_mouse(x, y, wheel, pan);
}

bool input_state_keyboard_peek(uint8_t packet[8]) {
    if (!keyboard_count) return false;
    memcpy(packet, keyboard_queue[keyboard_head], 8);
    return true;
}

void input_state_keyboard_consume(void) {
    if (!keyboard_count) return;
    keyboard_head = queue_index(keyboard_head, 1);
    keyboard_count--;
}

static int8_t clamp_axis(int32_t value) {
    if (value > 127) return 127;
    if (value < -127) return -127;
    return (int8_t)value;
}

bool input_state_mouse_peek(input_mouse_packet_t *packet) {
    if (!mouse_count) return false;
    const mouse_event_t *event = &mouse_queue[mouse_head];
    packet->buttons = event->buttons;
    packet->x = clamp_axis(event->x);
    packet->y = clamp_axis(event->y);
    packet->wheel = clamp_axis(event->wheel);
    packet->pan = clamp_axis(event->pan);
    return true;
}

void input_state_mouse_consume(const input_mouse_packet_t *packet) {
    if (!mouse_count) return;
    mouse_event_t *event = &mouse_queue[mouse_head];
    event->x -= packet->x;
    event->y -= packet->y;
    event->wheel -= packet->wheel;
    event->pan -= packet->pan;
    if (event->x || event->y || event->wheel || event->pan) return;
    mouse_head = queue_index(mouse_head, 1);
    mouse_count--;
}
