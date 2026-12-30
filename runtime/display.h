// The consumer keeps two immutable endpoints. The producer owns one slot,
// and passes a complete frame via the fourth without waiting for a refresh.
typedef struct {
    SDL_FRect r;
    unsigned rgb;
    int alpha;
} MapRect;
typedef struct {
    MotionPage motion;
    double stamp;
    int driving;
    int sequence, w, h, logical_h, is_hd, dos_h;
    uint32_t dos[320 * 240];
    char message[128];
    MapRect rects[8192];
    int count, arrows, north_x, north_y;
    SDL_Vertex arrow[4][4];
} DisplayFrame;
static DisplayFrame frames[4];
static int writing = 0, reading = 1, older = 3;
enum { FRESH = 4 };
static atomic_int mailbox = 2;
static void map_box(float x, float y, float w, float h, unsigned rgb, int alpha) {
    DisplayFrame *f = &frames[writing];
    if (f->count < 8192)
        f->rects[f->count++] = (MapRect){{x, y, w, h}, rgb, alpha};
}
static void map_arrow(const SDL_Vertex *v) {
    DisplayFrame *f = &frames[writing];
    if (f->arrows < 4)
        memcpy(f->arrow[f->arrows++], v, sizeof f->arrow[0]);
}
#include "minimap.h"
static void publish_frame(void) {
    DisplayFrame *f = &frames[writing];
    f->sequence = frame_count;
    f->logical_h = screen_height();
    f->is_hd = hd_enabled && hd_active && cfg.filter != FILTER_SCALE4X;
    f->w = f->is_hd ? hd_width : 320;
    f->h = f->is_hd ? hd_height : scr_h;
    f->dos_h = scr_h;
    memcpy(f->dos, framebuf, 320 * scr_h * 4);
    f->count = f->arrows = f->north_x = 0;
    draw_minimap();
    if (quick_request && now_s() > quick_until) {
        quick_request = 0;
        quick_message("Unavailable here");
    }
    snprintf(f->message, sizeof f->message, "%s", notice && now_s() < notice_until ? notice : "");
    f->stamp = now_s();
    f->driving = cfg.interpolation && f->is_hd && IMG == &IMAGE_en && !ui_context && !RD16(0x19380c) &&
                 RD16(0x193956) == 1 && scr_h == 200;
    if (f->driving)
        f->motion = hd_motion;
    last_published = writing;
    writing = atomic_exchange(&mailbox, writing | FRESH) & 3;
    hd_pixels = hd_storage[writing];
}
static void replay_overlay(const DisplayFrame *f) {
    SDL_BlendMode blend;
    SDL_GetRenderDrawBlendMode(ren, &blend);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    // Keep street batches together even when presenting the same frame again.
    SDL_FRect batch[256];
    for (int i = 0; i < f->count;) {
        MapRect first = f->rects[i];
        int n = 0;
        while (i < f->count && n < 256 && f->rects[i].rgb == first.rgb && f->rects[i].alpha == first.alpha)
            batch[n++] = f->rects[i++].r;
        ink(first.rgb, first.alpha);
        SDL_RenderFillRects(ren, batch, n);
    }
    if (f->north_x)
        label(f->north_x, f->north_y, 2, 0xe1fff3, "N");
    const int indices[] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < f->arrows; i++)
        SDL_RenderGeometry(ren, NULL, f->arrow[i], 4, indices, 6);
    SDL_SetRenderDrawBlendMode(ren, blend);
    if (f->message[0]) {
        int width = (int)strlen(f->message) * 16 + 48;
        box(640 - width / 2, 36, width, 48, 0x111618, 255);
        label(664 - width / 2, 52, 2, 0xffbb39, f->message);
    }
}
extern void filter_repeat(SDL_Renderer *);
static int invalidate_display = 1;
#include "motion.h"
#include "counter.h"
static int show_frame(void) {
    int fresh = atomic_load(&mailbox) & FRESH;
    if (fresh) {
        int next = atomic_exchange(&mailbox, older) & 3;
        older = reading;
        reading = next;
    }
    const DisplayFrame *f = &frames[reading];
    if (!f->sequence)
        return -1;
    static SDL_Texture *large;
    static int last_height;
    if (invalidate_display || last_height != f->logical_h) {
        last_height = f->logical_h;
        SDL_SetRenderLogicalPresentation(ren, 1280, last_height, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    }
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    if (invalidate_display) counter_reset();
    const uint32_t *intermediate = motion_frame(fresh, invalidate_display);
    float phase = intermediate ? motion_phase : 0;
    static int was_motion;
    if (fresh || invalidate_display || intermediate || was_motion) {
        was_motion = intermediate != NULL;
        int use_hd = f->is_hd && cfg.hd && cfg.filter != FILTER_SCALE4X;
        if (use_hd && large && (large->w != f->w || large->h != f->h)) {
            SDL_DestroyTexture(large);
            large = NULL;
        }
        if (use_hd && !large)
            large = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, f->w, f->h);
        if (!large)
            use_hd = 0;
        filter_draw(ren, use_hd ? large : tex,
                    use_hd ? (intermediate ? intermediate : hd_storage[reading]) : f->dos,
                    use_hd ? f->w : 320, use_hd ? f->h : f->dos_h);
        invalidate_display = 0;
    } else
        filter_repeat(ren);
    replay_overlay(f);
    if (cfg.fps_counter) counter_draw();
    static int shot_at = -1;
    static const char *path;
    if (shot_at < 0) {
        const char *s = getenv("QUAR_SHOT");
        shot_at = s ? atoi(s) : 0;
        path = s && strchr(s, ':') ? strchr(s, ':') + 1 : NULL;
    }
    if (path && f->sequence >= shot_at) {
        SDL_Surface *sf = SDL_RenderReadPixels(ren, NULL);
        if (sf) {
            SDL_SaveBMP(sf, path);
            SDL_DestroySurface(sf);
        }
        path = NULL;
    }
    if (SDL_RenderPresent(ren) && cfg.fps_counter) counter_present(f->sequence,phase);
    return fresh != 0;
}
