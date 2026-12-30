// Run only between completed simulation steps in the English main loop.
// The original save table has 104 address/length pairs and a terminator.
static int quick_request;
static double quick_until;

static void quick_message(const char *text) {
    notice = text;
    notice_until = now_s() + 2;
    fprintf(stderr, "[quick] %s (position %d,%d)\n", text, (int)RD32(0x193474), (int)RD32(0x193478));
}
enum { Q_BYTES = 6962, Q_COUNT = 104 };
static int quick_layout(void) {
    int total = 0;
    for (int i = 0; i < Q_COUNT; i++) {
        uint32_t a = 0x18afa0 + 8 * i, loc = RD32(a), len = RD16(a + 4);
        if (!len || loc < 0x180000 || loc > MEM_SIZE - len || len > Q_BYTES - total)
            return 0;
        total += len;
    }
    return total == Q_BYTES && (int16_t)RD16(0x18afa0 + 8 * Q_COUNT + 4) <= 0;
}
static void quick_copy(uint8_t *buf, int load) {
    for (int i = 0; i < Q_COUNT; i++) {
        uint32_t a = 0x18afa0 + 8 * i, len = RD16(a + 4);
        uint8_t *p = MEM + RD32(a);
        if (load)
            memcpy(p, buf, len);
        else
            memcpy(buf, p, len);
        buf += len;
    }
}
static uint32_t quick_sum(const uint8_t *p) {
    uint32_t sum = 0;
    for (int i = 0; i < Q_BYTES; i++)
        sum = sum * 31u + p[i];
    return sum;
}
static uint8_t quick_data[Q_BYTES];
static int quick_file(int load) {
    char path[1100], tmp[1120];
    snprintf(path, sizeof path, "%s/QUICK.QSV", save_dir);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    uint32_t header[2] = {0x31565151u, 0};
    if (load) {
        FILE *f = fopen(path, "rb");
        if (!f)
            return 0;
        int ok = fread(header, 1, sizeof header, f) == sizeof header && header[0] == 0x31565151u &&
                 fread(quick_data, 1, Q_BYTES, f) == Q_BYTES && fgetc(f) == EOF && !ferror(f) &&
                 header[1] == quick_sum(quick_data);
        fclose(f);
        return ok;
    }
    quick_copy(quick_data, 0);
    header[1] = quick_sum(quick_data);
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return 0;
    int ok =
        fwrite(header, 1, sizeof header, f) == sizeof header && fwrite(quick_data, 1, Q_BYTES, f) == Q_BYTES;
    if (fclose(f) != 0 || !ok)
        return 0;
    return SDL_RenamePath(tmp, path);
}
int quick_action(void) {
    if (!quick_request)
        return 0;
    int action = quick_request;
    quick_request = 0;
    if (now_s() > quick_until || IMG != &IMAGE_en || RD16(0x193918) || RD16(0x19391a) == 5 ||
        RD16(0x19390a) == 99 || RD16(0x19393c) || !quick_layout()) {
        quick_message("Unavailable here");
        return 0;
    }
    if (action == 2 && !quick_file(1)) {
        quick_message("No valid quicksave");
        return 0;
    }
    return action;
}
void quick_commit(int load) {
    if (load)
        quick_copy(quick_data, 1);
    else
        quick_message(quick_file(0) ? "Quicksaved" : "Quicksave failed");
}
void quick_loaded(void) { quick_message("Quickloaded"); }
