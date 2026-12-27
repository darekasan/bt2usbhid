#include "magic_mouse.h"
#include <string.h>

#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

// Encode synthetic touch coordinates using the published 12-bit coordinate
// layout. No recordings of a physical device are required for this test.
static void touch(uint8_t bytes[8], uint8_t id, int x, int y, uint8_t state) {
    unsigned raw_x = (unsigned)x & 0xfffu;
    unsigned raw_y = (unsigned)(-y) & 0xfffu;
    memset(bytes, 0, 8);
    bytes[0] = raw_x & 255u;
    bytes[1] = (raw_x >> 8) | ((raw_y & 15u) << 4);
    bytes[2] = raw_y >> 4;
    bytes[5] = (uint8_t)(((id & 3u) << 6) | 16u);
    bytes[6] = id >> 2;
    bytes[7] = state;
}

int main(void) {
    magic_mouse_scroll_t scroll = {0};
    magic_mouse_event_t event;
    uint8_t report[30] = {0x12};
    CHECK(magic_mouse_model_from_ids(0x05ac, 0x030d) == MAGIC_MOUSE_FIRST);
    CHECK(magic_mouse_model_from_ids(0x004c, 0x0310) == MAGIC_MOUSE_FIRST);
    CHECK(magic_mouse_model_from_ids(0x004c, 0x0269) == MAGIC_MOUSE_SECOND);
    CHECK(magic_mouse_model_from_ids(0x05ac, 0x0323) == MAGIC_MOUSE_SECOND);
    CHECK(magic_mouse_model_from_ids(0xffff, 0x0269) == MAGIC_MOUSE_NONE);
    CHECK(magic_mouse_model_from_reports(5,0,1,64,0)==MAGIC_MOUSE_FIRST);
    CHECK(magic_mouse_model_from_reports(0,7,0,64,2)==MAGIC_MOUSE_SECOND);
    CHECK(magic_mouse_model_from_reports(0,7,0,0,0)==MAGIC_MOUSE_NONE);

    // Normal 8-byte pointer report: both buttons, negative x, positive y.
    report[1] = 3; report[2] = 0xee; report[3] = 0xff; report[4] = 25;
    CHECK(magic_mouse_decode(MAGIC_MOUSE_SECOND, &scroll, report, 8, 10, &event));
    CHECK(event.buttons == 3 && event.x == -18 && event.y == 25 && !event.touch_frame);
    CHECK(!magic_mouse_decode(MAGIC_MOUSE_SECOND, &scroll, report, 9, 20, &event));

    memset(report, 0, sizeof(report)); report[0] = 0x12;
    touch(report + 14, 7, -120, 300, 0x30);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_SECOND, &scroll, report, 22, 100, &event));
    CHECK(event.touch_frame && !event.wheel && !event.pan);
    touch(report + 14, 7, -60, 240, 0x40);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_SECOND, &scroll, report, 22, 110, &event));
    CHECK(!event.wheel && !event.pan); // Initial dead zone.
    touch(report + 14, 7, 25, 155, 0x40);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_SECOND, &scroll, report, 22, 120, &event));
    CHECK(event.wheel == 1 && event.pan == 0);
    touch(report + 14, 7, -75, 255, 0x40);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_SECOND, &scroll, report, 22, 130, &event));
    CHECK(event.wheel == -1 && event.pan == 0);

    // Another finger suppresses scrolling and changes the baseline.
    touch(report + 22, 3, 40, -40, 0x30);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_SECOND, &scroll, report, 30, 140, &event));
    CHECK(!event.wheel && !event.pan);
    touch(report + 14, 7, 150, -150, 0x40);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_SECOND, &scroll, report, 22, 150, &event));
    CHECK(!event.wheel && !event.pan);
    report[1] = 1;
    touch(report + 14, 7, 500, -500, 0x40);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_SECOND, &scroll, report, 22, 160, &event));
    CHECK(event.buttons == 1 && !event.wheel && !event.pan);
    report[1] = 0;
    touch(report + 14, 7, 700, -700, 0x40);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_SECOND, &scroll, report, 22, 1000, &event));
    CHECK(!event.wheel && !event.pan);

    // First-generation 10-bit relative motion and 6-byte prefix.
    memset(report, 0, sizeof(report)); memset(&scroll, 0, sizeof(scroll));
    report[0] = 0x29; report[1] = 0xef; report[2] = 30; report[3] = 0x0d;
    CHECK(magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 6, 10, &event));
    CHECK(event.x == -17 && event.y == 30 && event.buttons == 1 && event.touch_frame);
    report[3] = 0; report[1] = 0; report[2] = 0;
    touch(report + 6, 2, 0, 0, 0x30);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 14, 20, &event));
    touch(report + 6, 2, 45, 45, 0x40);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 14, 30, &event));
    touch(report + 6, 2, 125, 125, 0x40);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 14, 40, &event));
    CHECK(event.pan == 0 && event.wheel == -1);
    CHECK(!magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 13, 50, &event));

    // Lift, begin a horizontal swipe, then move vertically. Only horizontal
    // pan is emitted until the next release.
    CHECK(magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 6, 60, &event));
    touch(report + 6, 2, -100, 0, 0x30);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 14, 70, &event));
    touch(report + 6, 2, -50, 10, 0x40);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 14, 80, &event));
    touch(report + 6, 2, 30, 200, 0x40);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 14, 90, &event));
    CHECK(event.pan == 1 && event.wheel == 0);
    touch(report + 6, 2, 30, -100, 0x40);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 14, 100, &event));
    CHECK(event.pan == 0 && event.wheel == 0);
    touch(report + 6, 2, -50, 400, 0x40);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 14, 110, &event));
    CHECK(event.pan == -1 && event.wheel == 0);

    // A subsequent vertical gesture ignores a large horizontal excursion.
    CHECK(magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 6, 120, &event));
    touch(report + 6, 4, 0, 0, 0x30);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 14, 130, &event));
    touch(report + 6, 4, 10, -50, 0x40);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 14, 140, &event));
    touch(report + 6, 4, 400, -130, 0x40);
    CHECK(magic_mouse_decode(MAGIC_MOUSE_FIRST, &scroll, report, 14, 150, &event));
    CHECK(event.wheel == 1 && event.pan == 0);
    return 0;
}


