// English CD runtime. Same 512-unit grid and road lookup as 0x126744.
// Read the live grid so level changes and loading a save need no cache refresh.
extern unsigned driving_tick;
static int map_road(uint32_t grid, int w, int h, int x, int y) {
    if ((unsigned)x >= (unsigned)w || (unsigned)y >= (unsigned)h)
        return 0;
    int tile = RD16(grid + 2 * (y * w + x)) & 127;
    int type = RD16(0x1931c0 + 2 * tile);
    return type >= 1 && type <= 11;
}
static void taxi_arrow(float x, float y, float dx, float dy, float scale, SDL_FColor color) {
    const float points[][2] = {{12, 0}, {-9, 8}, {-5, 0}, {-9, -8}};

    SDL_Vertex v[4] = {0};
    for (int i = 0; i < 4; i++) {
        float f = points[i][0] * scale, s = points[i][1] * scale;
        v[i].position = (SDL_FPoint){x + dx * f - dy * s, y + dy * f + dx * s};
        v[i].color = color;
    }
    map_arrow(v);
}
// Same 40-byte BAY records as the DOS map (0x14f640, 0x151a70).
// Positions are in city coordinates. Subtract the district offset in half tiles.
typedef struct {
    int x, y, type;
} MapBay;
// Match the collision wall used by 0x1436c2 and the bay dispatch table at
// 0x12659a. Material variants select the business; they do not rotate geometry.
static int bay_entry(MapBay bay, int level, uint32_t grid, int w, int h, int *u, int *v, int *nx, int *ny) {
    if (bay.x >= w || bay.y >= h)
        return 0;
    unsigned tile = RD16(grid + 2 * (bay.y * w + bay.x));
    uint32_t b = RD32(0x18aba8 + 4 * (tile & 127));
    if (b < 0x180000 || b > MEM_SIZE - 40)
        return 0;
    unsigned count = RD16(b), wall = RD32(b + 4), mat = RD32(b + 36);
    if (!count || count > 512 || wall < 0x180000 || wall > MEM_SIZE - count * 20 || mat < 0x180000 ||
        mat > MEM_SIZE - 2)
        return 0;
    unsigned variant = 2 * (RD16(b + 12) + ((tile >> 8) & 3) * RD16(b + 32));
    if (variant > MEM_SIZE - mat - 2)
        return 0;
    mat += variant;
    uint32_t rules = RD32(0x18625c + 4 * level);
    if (rules < 0x180000 || rules > MEM_SIZE - 96)
        return 0;
    for (unsigned i = 0; i < count; i++, wall += 20) {
        int n = RD8(wall);
        if (mat > MEM_SIZE - 2)
            return 0;
        for (unsigned j = 0; j < 16 && RD16(rules + j * 6) != 99; j++) {
            uint32_t rule = rules + j * 6;
            if (RD16(rule + 4) != bay.type || RD8(mat) != RD16(rule) || RD8(mat + 1) != RD16(rule + 2))
                continue;
            int dx = (int16_t)RD16(wall + 4), dy = (int16_t)RD16(wall + 6);
            int x = (int16_t)RD16(wall + 10) + dx * n / 2, y = (int16_t)RD16(wall + 12) + dy * n / 2;
            if (!n || (unsigned)x > 512 || (unsigned)y > 512)
                continue;
            *u = x;
            *v = y;
            *nx = (dy < 0) - (dy > 0);
            *ny = (dx > 0) - (dx < 0);
            return 1;
        }
        mat += 2 * ((int16_t)RD16(wall + 16) < 0 ? n : 1);
    }
    return 0;
}
static void map_bays(uint32_t grid, int w, int h, int cx, int cy, int halfw, int halfh, float px, float py,
                     int step) {
    static MapBay bays[400];
    static int loaded = -1, count;
    int level = RD16(0x19391a);
    if (level > 4)
        return;
    if (level != loaded) {
        loaded = level;
        count = 0;
        char name[32], path[2048];
        snprintf(name, sizeof name, "BAY%d.DAT", level);
        FILE *file = host_path(name, path, sizeof path, 0) ? fopen(path, "rb") : NULL;
        if (!file)
            return;
        uint8_t rec[40];
        int ox = RD16(0x18c710 + level * 4) * 256, oy = RD16(0x18c712 + level * 4) * 256;
        while (count < 400 && fread(rec, 1, sizeof rec, file) == sizeof rec) {
            int type = rec[0] | (rec[1] << 8);
            if ((type != 1 && type != 3) || rec[2] != level || rec[3])
                continue;
            uint32_t x, y;
            memcpy(&x, rec + 4, 4);
            memcpy(&y, rec + 8, 4);
            x = SDL_Swap32LE(x) - ox;
            y = SDL_Swap32LE(y) - oy;
            if (x < 512 * 512 && y < 512 * 512)
                bays[count++] = (MapBay){x / 512, y / 512, type};
        }
        fclose(file);
    }
    // Pixel glyphs for Repair Master and Weapon King.
    const uint8_t wrench[] = {0x0c, 0x0d, 0x0f, 0x1e, 0x38, 0x70, 0x60};
    const uint8_t gun[] = {0, 0x7f, 0x7f, 0x38, 0x30, 0x60, 0};
    for (int i = 0; i < count; i++) {
        MapBay bay = bays[i];
        if (bay.x >= w || bay.y >= h || SDL_fabsf(bay.x - px) * step > halfw + step ||
            SDL_fabsf(bay.y - py) * step > halfh + step)
            continue;
        int u = 256, v = 256, nx = 0, ny = 0;
        int door = bay_entry(bay, level, grid, w, h, &u, &v, &nx, &ny);
        int ax = cx + SDL_roundf((bay.x + u / 512.f - px) * step);
        int ay = cy + SDL_roundf((bay.y + v / 512.f - py) * step);
        if (abs(ax - cx) > halfw - 4 || abs(ay - cy) > halfh - 4)
            continue;
        int x = ax + nx * 9, y = ay + ny * 9;
        if (abs(x - cx) > halfw - 9 || abs(y - cy) > halfh - 9) {
            x = SDL_clamp(ax, cx - halfw + 9, cx + halfw - 9);
            y = SDL_clamp(ay, cy - halfh + 9, cy + halfh - 9);
            if (abs(x - ax) < 8 && abs(y - ay) < 8)
                y = ay + (ay > cy ? -9 : 9);
        }
        int repair = bay.type == 1;
        const uint8_t *icon = repair ? wrench : gun;
        unsigned tint = repair ? 0x1762b0 : 0xc52c39;
        map_box(x - 6, y - 6, 13, 13, 0x021013, 255);
        map_box(x - 5, y - 5, 11, 11, tint, 255);
        for (int j = 0; j < 7; j++)
            for (int k = 0; k < 7; k++)
                if (icon[j] & (64 >> k))
                    map_box(x - 3 + k, y - 3 + j, 1, 1, 0xffffff, 255);
        if (door) {
            map_box(ax - 2, ay - 2, 5, 5, 0x021013, 255);
            map_box(ax - 1, ay - 1, 3, 3, 0xffffff, 255);
        }
    }
}
static void map_destination(uint32_t grid, int w, int h, int cx, int cy, int halfw, int halfh, float px,
                            float py, int step) {
    if (!RD16(0x188c4c))
        return;
    int job = RD16(0x19390e);
    float tx_cell, ty_cell;
    if (job == 0 || job == 7) {
        // Only these jobs use the drop-off cell check at 0x12cbbc.
        uint32_t offset = RD32(0x1934f8) - grid;
        if ((offset & 1) || offset >= 2u * w * h)
            return;
        int cell = offset / 2;
        tx_cell = cell % w + .5f;
        ty_cell = cell / w + .5f;
    } else {
        // The full map uses global objective coordinates (0x15203b).
        // Remove the district origin in half-cell units before projecting.
        unsigned level = RD16(0x19391a);
        if (level >= 5)
            return;
        uint32_t x_local = RD32(0x19350c) - 256u * RD16(0x18c710 + 4 * level);
        uint32_t y_local = RD32(0x193510) - 256u * RD16(0x18c712 + 4 * level);
        if (x_local >= 512u * w || y_local >= 512u * h)
            return;
        tx_cell = x_local / 512.f;
        ty_cell = y_local / 512.f;
    }
    float x = (tx_cell - px) * step, y = (ty_cell - py) * step;
    float ratio = SDL_max(SDL_fabsf(x) / (halfw - 12), SDL_fabsf(y) / (halfh - 12));
    if (ratio > 1) {
        float len = SDL_sqrtf(x * x + y * y), ax = cx + x / ratio, ay = cy + y / ratio;
        taxi_arrow(ax, ay, x / len, y / len, 0.86f, (SDL_FColor){0, .08f, .04f, 1});
        taxi_arrow(ax, ay, x / len, y / len, .62f, (SDL_FColor){.49f, 1, .20f, 1});
    } else {
        int tx = cx + SDL_roundf(x), ty = cy + SDL_roundf(y);
        for (int j = -8; j <= 8; j++) {
            int r = 8 - abs(j);
            map_box(tx - r, ty + j, 2 * r + 1, 1, 0x032313, 255);
            if (r >= 2)
                map_box(tx - r + 2, ty + j, 2 * r - 3, 1, 0x80ff36, 255);
            if (r >= 5)
                map_box(tx - r + 5, ty + j, 2 * r - 9, 1, 0x032313, 255);
        }
    }
}

static void draw_minimap(void) {
    static unsigned tick;
    static int last_drive = -100;
    if (tick != driving_tick) {
        tick = driving_tick;
        last_drive = frame_count;
    }
    if (!cfg.minimap || IMG != &IMAGE_en || scr_h != 200 || ui_context || frame_count - last_drive > 12 ||
        RD16(0x19380c) || RD16(0x193956) != 1)
        return;
    uint32_t grid = RD32(0x1932f8);
    int w = RD16(0x1937bc), h = RD16(0x1937c6);
    if (!w || !h || w > 512 || h > 512 || grid < 0x180000 || grid > MEM_SIZE - 2u * w * h)
        return;
    float px = RD32(0x193474) / 512.f, py = RD32(0x193478) / 512.f;
    if (px >= w || py >= h)
        return;
    float dx = -(float)(int32_t)RD32(0x18ed2c) / 2048.f, dy = (int32_t)RD32(0x18ed28) / 2048.f;
    if (dx * dx + dy * dy < 0.8f || dx * dx + dy * dy > 1.2f)
        return;
    int left = 8, top = screen_height() / 4 + 4, width = 132 + 48 * cfg.map_size,
        height = 110 + 40 * cfg.map_size;
    int cx = left + width / 2, cy = top + height / 2, step = 6 * (1 + cfg.map_zoom);
    map_box(left, top, width, height, 0x031519, 162);
    // Join adjacent street centres. Clip each strip to the panel, including at the city edge.
    SDL_FRect streets[48 * 40 * 2];
    int n = 0, rx = width / (2 * step) + 2, ry = height / (2 * step) + 2;
    int r = (step + 2) / 4;
    for (int j = (int)py - ry; j <= (int)py + ry; j++)
        for (int i = (int)px - rx; i <= (int)px + rx; i++) {
            if (!map_road(grid, w, h, i, j))
                continue;
            int x = cx + i * step + step / 2 - (int)(px * step + .5f);
            int y = cy + j * step + step / 2 - (int)(py * step + .5f);
            int east = map_road(grid, w, h, i + 1, j), south = map_road(grid, w, h, i, j + 1);
            for (int k = 0; k <= south; k++) {
                float x0 = SDL_max(left + 2, x - r), y0 = SDL_max(top + 2, y + (k ? r : -r));
                float x1 = SDL_min(left + width - 2, x + (!k && east ? step - r : r));
                float y1 = SDL_min(top + height - 2, y + (k ? step - r : r));
                if (x1 > x0 && y1 > y0)
                    streets[n++] = (SDL_FRect){x0, y0, x1 - x0, y1 - y0};
            }
        }
    for (int i = 0; i < n; i++)
        map_box(streets[i].x, streets[i].y, streets[i].w, streets[i].h, 0x67ded0, 215);
    for (int k = 0; k < 2; k++) {
        map_box(left, top + k * (height - 2), width, 2, 0x438781, 220);
        map_box(left + k * (width - 2), top, 2, height, 0x438781, 220);
    }
    map_box(left + 2, top + 2, 22, 22, 0x041114, 230);
    frames[writing].north_x = left + 6;
    frames[writing].north_y = top + 6;
    for (int i = 0; i < 3; i++)
        map_box(left + width - 34 + i * 10, top + height - 10, 7, 5, i <= cfg.map_zoom ? 0xffc442 : 0x355457,
                255);
    map_bays(grid, w, h, cx, cy, width / 2, height / 2, px, py, step);
    map_destination(grid, w, h, cx, cy, width / 2, height / 2, px, py, step);
    taxi_arrow(cx, cy, dx, dy, .94f, (SDL_FColor){.02f, .06f, .06f, 1});
    taxi_arrow(cx, cy, dx, dy, .67f, (SDL_FColor){1, .79f, .16f, 1});
}
