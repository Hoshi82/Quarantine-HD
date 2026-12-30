// Included from rt_sys.c in the SDL frontend. The modal event loop keeps
// the emulated CPU stopped while the last frame remains visible.
enum {
    OPT_HD,
    OPT_RES,
    OPT_FILTER,
    OPT_FULL,
    OPT_ASPECT,
    OPT_FPS,
    OPT_SYNC,
    OPT_MOTION,
    OPT_COUNTER,
    OPT_MAP,
    OPT_SIZE,
    OPT_ZOOM,
    OPT_CD,
    OPT_TRACK,
    OPT_MUSIC,
    OPT_SFX,
    OPT_COUNT
};
static int option_row;
static int map_shortcut(SDL_Scancode key) {
    if (key == SDL_SCANCODE_INSERT)
        return OPT_MAP;
    if (key == SDL_SCANCODE_HOME)
        return OPT_SIZE;
    if (key == SDL_SCANCODE_PAGEUP)
        return OPT_ZOOM;
    return -1;
}
static const char *const filters[] = {"Sharp", "Smooth", "Crisp", "CRT", "Scale4x"};
static int screen_height(void) { return cfg.square ? scr_h * 4 : 960; }
// The producer has already advanced to its next writable buffer when
// the game is parked for F12. Use the last completed image for the menu.
static int last_published;
static void draw_game(void) {
    static SDL_Texture *large;
    int h = screen_height();
    SDL_SetRenderLogicalPresentation(ren, 1280, h, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    if (large && (large->w != hd_width || large->h != hd_height)) {
        SDL_DestroyTexture(large);
        large = NULL;
    }
    if (hd_active && !large)
        large = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, hd_width,
                                  hd_height);
    if (hd_enabled && hd_active && large && cfg.filter != FILTER_SCALE4X)
        filter_draw(ren, large, hd_storage[last_published], hd_width, hd_height);
    else
        filter_draw(ren, tex, framebuf, SCR_W, scr_h);
}
static void select_track(int direction) {
    int t = cd_track_step(direction);
    static char msg[40];
    if (t >= 2) {
        // Keep the original C shortcut synchronized with a manual change.
        if (IMG == &IMAGE_en)
            WR16(0x18c2fc, t - 1);
        snprintf(msg, sizeof msg, "CD track %02d%s", t, cfg.music ? "" : " (muted)");
    } else
        snprintf(msg, sizeof msg, "CD audio unavailable");
    notice = msg;
    notice_until = now_s() + 2;
}
static int sync_failed;
static void set_sync(void) {
    sync_failed = !SDL_SetRenderVSync(ren, cfg.vsync ? 1 : 0);
    if (sync_failed) {
        fprintf(stderr, "VSync unavailable: %s\n", SDL_GetError());
        int actual = 0;
        SDL_GetRenderVSync(ren, &actual);
        cfg.vsync = actual != 0;
    }
}
static void change_option(int row, int dir) {
    switch (row) {
    case OPT_HD:
        hd_enabled = !(hd_enabled && cfg.filter != FILTER_SCALE4X);
        if (hd_enabled && cfg.filter == FILTER_SCALE4X)
            cfg.filter = FILTER_SHARP;
        cfg.hd = hd_enabled;
        break;
    case OPT_RES:
        cfg.resolution = (cfg.resolution + dir + HD_LEVELS) % HD_LEVELS;
        hd_enabled = cfg.hd = 1;
        if (cfg.filter == FILTER_SCALE4X)
            cfg.filter = FILTER_SHARP;
        break;
    case OPT_FILTER:
        cfg.filter = (cfg.filter + dir + FILTER_COUNT) % FILTER_COUNT;
        break;
    case OPT_FULL:
        if (SDL_SetWindowFullscreen(win, !cfg.fullscreen))
            cfg.fullscreen ^= 1;
        set_sync();
        break;
    case OPT_ASPECT:
        cfg.square ^= 1;
        break;
    case OPT_FPS:
        cfg.fps_index = (cfg.fps_index + dir + FPS_COUNT) % FPS_COUNT;
        break;
    case OPT_COUNTER:
        cfg.fps_counter ^= 1;
        break;
    case OPT_MOTION:
        cfg.interpolation ^= 1;
        break;
    case OPT_SYNC:
        cfg.vsync ^= 1;
        set_sync();
        break;
    case OPT_MAP:
        cfg.minimap ^= 1;
        break;
    case OPT_SIZE:
        cfg.map_size = (cfg.map_size + dir + 3) % 3;
        break;
    case OPT_ZOOM:
        cfg.map_zoom = (cfg.map_zoom + dir + 3) % 3;
        break;
    case OPT_CD:
        if (cfg.music) {
            cfg.last_music = cfg.music;
            cfg.music = 0;
        } else
            cfg.music = cfg.last_music;
        cd_set_volume(cfg.music);
        break;
    case OPT_TRACK:
        select_track(dir);
        return;
    case OPT_MUSIC:
        if (cfg.music)
            cfg.last_music = cfg.music;
        cfg.music = SDL_clamp(cfg.music + 10 * dir, 0, 100);
        if (cfg.music)
            cfg.last_music = cfg.music;
        cd_set_volume(cfg.music);
        break;
    case OPT_SFX:
        cfg.sfx = SDL_clamp(cfg.sfx + 10 * dir, 0, 100);
        snd_set_volume(cfg.sfx);
        break;
    }
    cfg_save();
}
static void ink(unsigned rgb, int a) {
    SDL_SetRenderDrawColor(ren, rgb >> 16, (rgb >> 8) & 255, rgb & 255, a);
}
static void box(int x, int y, int w, int h, unsigned rgb, int a) {
    SDL_FRect r = {x, y, w, h};
    ink(rgb, a);
    SDL_RenderFillRect(ren, &r);
}
static void label(int x, int y, int size, unsigned rgb, const char *s) {
    ink(rgb, 255);
    SDL_SetRenderScale(ren, size, size);
    SDL_RenderDebugText(ren, (float)x / size, (float)y / size, s);
    SDL_SetRenderScale(ren, 1, 1);
}
static int row_y(int row) {
    return screen_height() / 2 - 266 + row * 34 + (row >= OPT_MAP ? 14 : 0) + (row >= OPT_CD ? 14 : 0);
}
static void draw_options(void) {
    const unsigned amber = 0xffbb39, white = 0xf5eddb, grey = 0xabb3af, dark = 0x111618;
    const char *names[] = {"3D renderer",
                           "Resolution",
                           "Filter",
                           "Fullscreen",
                           "Aspect ratio",
                           "FPS limit",
                           "VSync",
                           "Frame interpolation",
                           "FPS counter",
                           "Minimap  [Ins]",
                           "Map size  [Home]",
                           "Map zoom  [PgUp]",
                           "CD music",
                           "CD track  [F7 / F8]",
                           "Music volume",
                           "Sound effects"};
    int current = cd_track_step(0);
    char track[16];
    if (current > 0)
        snprintf(track, sizeof track, "Track %02d", current);
    else
        snprintf(track, sizeof track, "%s", current < 0 ? "Unavailable" : "Stopped");
    char music[12], sound[12], size[24];
    int w, h;
    hd_size(&w, &h);
    snprintf(size, sizeof size, "%d x %d", w, h);
    snprintf(music, sizeof music, "%d %%", cfg.music);
    snprintf(sound, sizeof sound, "%d %%", cfg.sfx);
    const char *values[] = {hd_enabled && cfg.filter != FILTER_SCALE4X ? "HD" : "Original",
                            hd_enabled && cfg.filter != FILTER_SCALE4X ? size : "320 x 200",
                            filters[cfg.filter],
                            cfg.fullscreen ? "On" : "Off",
                            cfg.square ? "Square pixels" : "4:3",
                            fps_labels[cfg.fps_index],
                            sync_failed ? (cfg.vsync ? "Locked on" : "Unavailable")
                                        : (cfg.vsync ? "On" : "Off"),
                            !cfg.interpolation                                             ? "Off"
                            : (!cfg.hd || cfg.filter == FILTER_SCALE4X)                    ? "On (HD only)"
                            : (fps_rates[cfg.fps_index] && fps_rates[cfg.fps_index] <= 70) ? "On (>70 FPS)"
                                                                                           : "On",
                            cfg.fps_counter ? "On" : "Off",
                            (const char *[]){"Off", "On"}[cfg.minimap],
                            (const char *[]){"Small", "Medium", "Large"}[cfg.map_size],
                            (const char *[]){"1x", "2x", "3x"}[cfg.map_zoom],
                            cfg.music ? "On" : "Off",
                            track,
                            music,
                            sound};
    int top = screen_height() / 2 - 372;
    SDL_BlendMode blend;
    SDL_GetRenderDrawBlendMode(ren, &blend);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    box(0, 0, 1280, screen_height(), 0x030507, 142);
    box(250, top + 10, 800, 744, 0, 160);
    box(240, top, 800, 744, 0x69716c, 255);
    box(243, top + 3, 794, 738, dark, 255);
    box(243, top + 3, 794, 8, amber, 255);
    for (int i = 0; i < 11; i++)
        for (int j = 0; j < 8; j++)
            box(800 + i * 21 - j, top + 3 + j, 10, 1, dark, 255);
    label(278, top + 37, 4, white, "OPTIONS");
    label(682, top + 46, 2, grey, "QUARANTINE / HD");
    label(978, top + 42, 3, amber, "X");
    box(272, top + 90, 736, 2, 0x495052, 255);
    box(272, row_y(OPT_MAP) - 10, 736, 2, 0x495052, 255);
    box(272, row_y(OPT_CD) - 10, 736, 2, 0x495052, 255);
    for (int i = 0; i < OPT_COUNT; i++) {
        int y = row_y(i), on = option_row == i;
        unsigned fg = on ? dark : white, accent = on ? dark : amber;
        box(262, y, 756, 30, on ? amber : 0x1e2528, 255);
        label(288, y + 7, 2, fg, names[i]);
        label(674, y + 3, 3, accent, "<");
        label(958, y + 3, 3, accent, ">");
        if (i >= OPT_MUSIC) {
            int n = (i == OPT_MUSIC ? cfg.music : cfg.sfx);
            for (int j = 0; j < 10; j++)
                box(716 + 12 * j, y + 7, 9, 16, j * 10 < n ? accent : on ? 0xd29329 : 0x485153, 255);
            label(938 - 16 * (int)strlen(values[i]), y + 7, 2, fg, values[i]);
        } else
            label(828 - 8 * (int)strlen(values[i]), y + 7, 2, fg, values[i]);
    }
    if (IMG == &IMAGE_en) {
        box(262, top + 685, 208, 42, 0x273033, 255);
        box(480, top + 685, 208, 42, 0x273033, 255);
        label(270, top + 698, 2, white, "F6 Quicksave");
        label(488, top + 698, 2, white, "F9 Quickload");
    } else
        label(282, top + 698, 2, grey, "Arrow keys or mouse");
    label(728, top + 698, 2, amber, "ESC / F12  Resume");
    SDL_SetRenderDrawBlendMode(ren, blend);
}
static bool held[SDL_SCANCODE_COUNT];
static void game_key(SDL_Scancode key, bool down) {
    if ((unsigned)key >= SDL_SCANCODE_COUNT || held[key] == down)
        return;
    uint8_t sc = sdl_to_set1(key);
    if (!sc)
        return;
    held[key] = down;
    if (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_DOWN || key == SDL_SCANCODE_LEFT ||
        key == SDL_SCANCODE_RIGHT || key == SDL_SCANCODE_RCTRL || key == SDL_SCANCODE_RALT)
        kb_push(0xe0);
    kb_push(sc | (down ? 0 : 0x80));
}
static void options_menu(void) {
    double start = now_s();
    int action = 0;
    SDL_Event e;
    for (;;) {
        draw_game();
        draw_options();
        SDL_RenderPresent(ren);
        if (!SDL_WaitEvent(&e))
            break;
        do {
            if (e.type == SDL_EVENT_QUIT) {
                sys_shutdown();
                exit(0);
            }
            if (e.type == SDL_EVENT_KEY_UP)
                game_key(e.key.scancode, false);
            if (e.type == SDL_EVENT_KEY_DOWN) {
                SDL_Scancode key = e.key.scancode;
                if (e.key.repeat && key != SDL_SCANCODE_UP && key != SDL_SCANCODE_DOWN &&
                    !(option_row >= OPT_MUSIC && (key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_RIGHT)))
                    continue;
                int map_row = map_shortcut(key);
                if (map_row >= 0) {
                    option_row = map_row;
                    change_option(map_row, 1);
                    continue;
                }
                switch (key) {
                case SDL_SCANCODE_F7:
                case SDL_SCANCODE_F8:
                    option_row = OPT_TRACK;
                    select_track(key == SDL_SCANCODE_F7 ? -1 : 1);
                    break;
                case SDL_SCANCODE_F6:
                case SDL_SCANCODE_F9:
                    if (IMG != &IMAGE_en)
                        break;
                    action = key == SDL_SCANCODE_F6 ? 1 : 2;
                    goto done;
                case SDL_SCANCODE_ESCAPE:
                case SDL_SCANCODE_F12:
                    goto done;
                case SDL_SCANCODE_UP:
                    option_row = (option_row + OPT_COUNT - 1) % OPT_COUNT;
                    break;
                case SDL_SCANCODE_DOWN:
                    option_row = (option_row + 1) % OPT_COUNT;
                    break;
                case SDL_SCANCODE_LEFT:
                    change_option(option_row, -1);
                    break;
                case SDL_SCANCODE_RIGHT:
                case SDL_SCANCODE_SPACE:
                case SDL_SCANCODE_RETURN:
                case SDL_SCANCODE_KP_ENTER:
                    change_option(option_row, 1);
                    break;
                default:
                    break;
                }
            }
            if (e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                int click = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
                if (click && e.button.button != SDL_BUTTON_LEFT)
                    continue;

                float x = click ? e.button.x : e.motion.x, y = click ? e.button.y : e.motion.y;
                if (!SDL_RenderCoordinatesFromWindow(ren, x, y, &x, &y))
                    continue;
                int top = screen_height() / 2 - 372;
                if (click && x >= 958 && x < 1020 && y >= top + 22 && y < top + 84)
                    goto done;
                if (click && IMG == &IMAGE_en && y >= top + 685 && y < top + 727) {
                    if (x >= 262 && x < 470)
                        action = 1;
                    if (x >= 480 && x < 688)
                        action = 2;
                    if (action)
                        goto done;
                }
                if (click && x >= 710 && x < 1020 && y >= top + 678 && y < top + 740)
                    goto done;
                for (int i = 0; i < OPT_COUNT; i++)
                    if (x >= 262 && x < 1018 && y >= row_y(i) && y < row_y(i) + 30) {
                        option_row = i;
                        if (click)
                            change_option(i, x >= 635 && x < 715 ? -1 : 1);
                        break;
                    }
            }
        } while (SDL_PollEvent(&e));
    }
done:
    paused_time += now_s() - start;
    if (action) {
        quick_request = action;
        quick_until = now_s() + .5;
    }
}
