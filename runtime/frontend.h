// Called at an IRQ boundary. Only keyboard/menu operations need synchronous
// access to guest state. No SDL presentation or frame limit in the guest.
static atomic_int ui_requested, game_done;
static SDL_Semaphore *parked, *resume_game;
static char guest_error[512];
static int threaded;
static void park_for_ui(void) {
    if (atomic_exchange(&ui_requested, 0)) {
        SDL_SignalSemaphore(parked);
        SDL_WaitSemaphore(resume_game);
    }
}
static void *game_main(void *arg) {
    ESP = IMG->esp;
    PUSH32(MAGIC_FARRET);
    rt_dispatch_tail_noret(IMG->entry);
    atomic_store(&game_done, 1);
    return NULL;
}
static void display_events(void) {
    SDL_Event e;
    int paused = 0;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || e.type == SDL_EVENT_RENDER_TARGETS_RESET)
            invalidate_display = 1;
        if (e.type != SDL_EVENT_QUIT && e.type != SDL_EVENT_KEY_DOWN && e.type != SDL_EVENT_KEY_UP)
            continue;
        if (!paused) {
            atomic_store(&ui_requested, 1);
            while (!SDL_WaitSemaphoreTimeout(parked, 5)) {
                if (atomic_load(&game_done))
                    return;
                SDL_PumpEvents();
            }
            paused = 1;
        }
        if (e.type == SDL_EVENT_QUIT) {
            sys_shutdown();
            exit(0);
        }
        if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) {
            if (e.key.repeat)
                continue;
            SDL_Scancode key = e.key.scancode;
            int map_row = map_shortcut(key);
            if (map_row >= 0) {
                if (e.type == SDL_EVENT_KEY_DOWN)
                    change_option(map_row, 1);
                continue;
            }
            if (key == SDL_SCANCODE_F6 && (ui_context == UI_BAY || held[key])) {
                game_key(key, e.type == SDL_EVENT_KEY_DOWN);
                continue;
            }
            if (key == SDL_SCANCODE_F7 || key == SDL_SCANCODE_F8) {
                if (e.type == SDL_EVENT_KEY_DOWN)
                    select_track(key == SDL_SCANCODE_F7 ? -1 : 1);
                continue;
            }
            if ((key == SDL_SCANCODE_F6 || key == SDL_SCANCODE_F9) && IMG == &IMAGE_en) {
                if (e.type == SDL_EVENT_KEY_DOWN) {
                    quick_request = key == SDL_SCANCODE_F6 ? 1 : 2;
                    quick_until = now_s() + 0.5;
                }
                continue;
            }
            if (key == SDL_SCANCODE_F12 || key == SDL_SCANCODE_F11 || key == SDL_SCANCODE_F10) {
                if (e.type == SDL_EVENT_KEY_DOWN) {
                    invalidate_display = 1;
                    if (key == SDL_SCANCODE_F12)
                        options_menu();
                    else
                        change_option(key == SDL_SCANCODE_F11        ? OPT_FULL
                                      : (e.key.mod & SDL_KMOD_SHIFT) ? OPT_HD
                                                                     : OPT_FILTER,
                                      1);
                }
                continue;
            }
            game_key(key, e.type == SDL_EVENT_KEY_DOWN);
        }
    }
    if (paused)
        SDL_SignalSemaphore(resume_game);
}
int run_display(void) {
    if (headless)
        return 0;
    set_sync();
    parked = SDL_CreateSemaphore(0);
    resume_game = SDL_CreateSemaphore(0);
    if (!parked || !resume_game)
        rt_fatal("Cannot create frame synchronization");
    pthread_t game;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 16 * 1024 * 1024);
    threaded = 1;
    if (pthread_create(&game, &attr, game_main, NULL))
        rt_fatal("Cannot start game thread");
    pthread_attr_destroy(&attr);
    int last_rate = -1, outputs = 0, updates = 0;
    double next = 0, start = now_s();
    int stats = getenv("QUAR_FPS_LOG") != NULL;
    while (!atomic_load(&game_done)) {
        display_events();
        if (atomic_load(&game_done))
            break;
        int fps = fps_rates[cfg.fps_index];
        double t = now_s();
        if (fps != last_rate) {
            last_rate = fps;
            next = t;
        }
        if (fps && t < next) {
            double delay = next - t;
            SDL_DelayPrecise((Uint64)(SDL_min(delay, .003) * 1e9));
            continue;
        }
        int result = show_frame();
        if (result < 0) {
            SDL_Delay(1);
            next = now_s();
            continue;
        }
        outputs++;
        updates += result;
        if (fps) {
            next += 1. / fps;
            if (next < t)
                next = t + 1. / fps;
        }
        if (stats && t - start >= 2) {
            fprintf(stderr, "[display] cap %d sync %d output %.1f source %.1f interpolated %.1f\n", fps,
                    cfg.vsync, outputs / (t - start), updates / (t - start), generated / (t - start));
            generated = 0;
            start = t;
            outputs = updates = 0;
        }
    }
    pthread_join(game, NULL);
    threaded = 0;
    SDL_DestroySemaphore(parked);
    SDL_DestroySemaphore(resume_game);
    if (guest_error[0])
        sys_fatal_box(guest_error);
    sys_shutdown();
    if (guest_error[0])
        exit(1);
    return 1;
}
