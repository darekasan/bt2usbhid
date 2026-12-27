#include "trackpad.h"
#include <string.h>

#define QUEUE_SIZE 32
static uint8_t queue[QUEUE_SIZE][TRACKPAD_REPORT_BYTES];
static unsigned head, count;
static trackpad_contact_t active[TRACKPAD_CONTACTS];
static bool suppressed[16];

static int signed13(unsigned value) {
    value &= 0x1fff;
    return (int)(value ^ 0x1000) - 0x1000;
}

static uint16_t clamp(int value, int maximum) {
    if (value < 0) return 0;
    if (value > maximum) return (uint16_t)maximum;
    return (uint16_t)value;
}

bool trackpad_decode(const uint8_t *data, size_t length, trackpad_frame_t *frame) {
    if (!data || !frame || length < 4 ||
        (data[0] != 0x28 && data[0] != 0x31) ||
        (length - 4) % 9 || (length - 4) / 9 > 15) return false;
    bool second = data[0] == 0x31;
    memset(frame, 0, sizeof(*frame));
    frame->button = (data[1] & 1) != 0;
    for (size_t offset = 4; offset < length; offset += 9) {
        const uint8_t *t = data + offset;
        unsigned id = second ? t[8] & 15u : ((t[7] & 3u) << 2) | (t[6] >> 6);
        trackpad_contact_t *c = &frame->contacts[id];
        c->id = (uint8_t)id;
        int x = signed13(t[0] | ((unsigned)t[1] << 8));
        int y = -signed13((t[1] >> 5) | ((unsigned)t[2] << 3) |
                           ((unsigned)t[3] << 11));
        if (second) {
            // The newer surface (160 x 114.9 mm) has a different raw range.
            // Normalize it to the shared USB touchpad coordinate space.
            c->x = (uint16_t)((uint32_t)clamp(x + 3678, 7612) * TRACKPAD_X_MAX / 7612);
            c->y = (uint16_t)((uint32_t)clamp(y + 2478, 5065) * TRACKPAD_Y_MAX / 5065);
            c->down = (t[3] & 0xc0) == 0x80;
        } else {
            c->x = clamp(x + 2909, TRACKPAD_X_MAX);
            c->y = clamp(y + 2456, TRACKPAD_Y_MAX);
            c->down = (t[8] & 0xf0) != 0;
        }
    }
    return true;
}

static void encode_contact(uint8_t *out, const trackpad_contact_t *c) {
    out[0] = c->down ? 3 : 2; // Tip switch and confidence.
    out[1] = c->id;
    out[2] = (uint8_t)c->x;
    out[3] = (uint8_t)(c->x >> 8);
    out[4] = (uint8_t)c->y;
    out[5] = (uint8_t)(c->y >> 8);
}

static void enqueue(const uint8_t *report) {
    if (count == QUEUE_SIZE) {
        // Keep the most recent report and leave space for subsequent releases.
        count--;
        head = (head + 1) % QUEUE_SIZE;
    }
    memcpy(queue[(head + count) % QUEUE_SIZE], report, TRACKPAD_REPORT_BYTES);
    count++;
}

void trackpad_update(const trackpad_frame_t *frame, uint32_t now_ms) {
    uint8_t report[TRACKPAD_REPORT_BYTES] = {0};
    bool occupied[16] = {0};
    unsigned n = 0;
    for (unsigned i = 0; i < 16; i++)
        if (!frame->contacts[i].down) suppressed[i] = false;

    // Include explicit lift records with the last reported coordinates.
    for (unsigned i = 0; i < TRACKPAD_CONTACTS; i++) {
        trackpad_contact_t *c = &active[i];
        if (!c->down) continue;
        occupied[c->id] = true;
        if (frame->contacts[c->id].down) *c = frame->contacts[c->id];
        else c->down = false;
        encode_contact(report + n++ * 6, c);
    }
    for (unsigned id = 0; id < 16; id++) {
        if (!frame->contacts[id].down || occupied[id] || suppressed[id]) continue;
        if (n == TRACKPAD_CONTACTS) {
            suppressed[id] = true;
            continue;
        }
        for (unsigned i = 0; i < TRACKPAD_CONTACTS; i++) {
            if (active[i].down) continue;
            active[i] = frame->contacts[id];
            encode_contact(report + n++ * 6, &active[i]);
            break;
        }
    }
    uint16_t scan = (uint16_t)(now_ms * 10u);
    report[30] = (uint8_t)scan;
    report[31] = (uint8_t)(scan >> 8);
    report[32] = (uint8_t)n;
    report[33] = frame->button ? 1 : 0;
    enqueue(report);
}

void trackpad_release(uint32_t now_ms) {
    const trackpad_frame_t empty = {0};
    trackpad_update(&empty, now_ms);
}
const uint8_t *trackpad_peek(void) {
    return count ? queue[head] : NULL;
}
void trackpad_consume(void) {
    if (count) {
        head = (head + 1) % QUEUE_SIZE;
        count--;
    }
}
