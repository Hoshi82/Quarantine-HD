// The menu's idle check clears keyboard state before navigation reads it.
// Deliver one menu press at the actual input poll instead. Driving, held
// quantity controls and nested save/load dialogs keep the normal IRQ path.
enum { UI_NONE, UI_MENU, UI_BAY };
static int ui_context, ui_first, ui_count;
static uint8_t ui_keys[32];
static const char *bay_tip;
static int ui_push(uint8_t sc) {
    if (!ui_context || sc >= 128)
        return 0;
    int arrows = sc == 0x48 || sc == 0x50;
    int select = sc == 0x1c || sc == 0x39;
    int bay = ui_context == UI_BAY;
    if (!arrows && !select &&
        !(bay && (sc == 1 || (sc >= 0x3b && sc <= 0x40) || ((sc == 0x4b || sc == 0x4d) && !RD16(0x18e766)))))
        return 0;
    if (ui_count < 32)
        ui_keys[(ui_first + ui_count++) & 31] = sc;
    return 1;
}
void ui_state(int mode) {
    if (mode >= 0) {
        if (ui_context == mode)
            return;
        if (ui_context == UI_BAY && notice == bay_tip)
            notice_until = 0;
        ui_context = mode;
        ui_first = ui_count = 0;
        return;
    }
    if (!ui_context || !ui_count)
        return;
    uint8_t sc = ui_keys[ui_first];
    ui_first = (ui_first + 1) & 31;
    ui_count--;
    WR8(0x191458 + sc, 1);
    if (ui_context == UI_MENU)
        WR16(0x1937ce, 0);
    if (ui_context != UI_BAY)
        return;
    if (sc != 0x4b && sc != 0x4d) {
        if (notice == bay_tip)
            notice_until = 0;
        return;
    }
    if (RD16(0x18e766) || RD16(0x18e778))
        return;
    int weapons = RD16(0x183c34) == 3, cat = RD16(0x18e76e);
    if (cat >= (weapons ? 6 : 4))
        return;
    uint32_t stock = (weapons ? 0x183c40 : 0x183c7c) + cat * 10;
    int count = 0;
    for (int i = 0; i < 5; i++)
        count += RD16(stock + i * 2) != 0;
    if (!weapons && cat == 0) {
        bay_tip = RD16(0x193920) >= 400 ? "No repairs needed" : "Press Enter to set repair amount";
    } else if (!weapons && cat == 3) {
        bay_tip = "Press Enter to set quantity";
    } else if (count == 1) {
        bay_tip = "Only one item available";
    } else
        return;
    notice = bay_tip;
    notice_until = now_s() + 1.25;
}
