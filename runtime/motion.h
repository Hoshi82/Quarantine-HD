// Reproject the HD view between two completed simulations. Flow is measured
// in 320x200 camera coordinates. The cockpit and menu are never transformed.
#include <emmintrin.h>
typedef struct {
    float dx, dy;
    int depth;
} Flow;
static Flow vectors[64000];
static uint32_t warped[HD_MAX_W * HD_MAX_H];
static int generated;
static float motion_phase;
static int build_flow(const MotionPage *prev, const MotionPage *cur) {
    float c = prev->cosine * cur->cosine + prev->sine * cur->sine;
    float s = prev->cosine * cur->sine - prev->sine * cur->cosine;
    float x = (float)cur->x - prev->x, y = (float)cur->y - prev->y, dz = (float)cur->h - prev->h;
    float forward = prev->cosine * x + prev->sine * y, right = prev->cosine * y - prev->sine * x;
    if (prev->level != cur->level || cur->sequence - prev->sequence != 1 || c < .98f || c > 1.01f ||
        x * x + y * y > 180 * 180 || fabsf(dz) > 64)
        return 0;
    float norm = 1.f / sqrtf(c * c + s * s);
    c *= norm;
    s *= norm;
    const ProjectedActor *pair[128] = {0};
    int changed = 0;
    for (int k = 1; k <= cur->count; k++) {
        const ProjectedActor *a = &cur->actors[k];
        for (int j = 1; j <= prev->count; j++) {
            const ProjectedActor *b = &prev->actors[j];
            if (b->key == a->key && fabsf(a->x - b->x) < 42 && fabsf(a->y - b->y) < 24 &&
                fabsf(a->z - b->z) < 200) {
                pair[k] = b;
                if (fabsf(a->x - b->x) + fabsf(a->y - b->y) > .02f)
                    changed = 1;
                break;
            }
        }
    }
    if (!changed && !x && !y && !dz && fabsf(s) < .00001f)
        return 0;
    for (int j = 0; j < 200; j++)
        for (int i = 0; i < 320; i++) {
            int k = j * 320 + i, z = cur->z[k];
            Flow *v = vectors + k;
            *v = (Flow){0};
            // Sky has no geometry. Only fill the unobstructed band of the
            // windshield. Near the dashboard keep unmatched DOS pixels intact.
            if (!z && j >= 56 && j < 104 && fabsf(s) > .0001f)
                z = 32767;
            if (!z)
                continue;
            float px = i + .5f, py = j + .5f, u = px - 160, vh = py - 100;
            float old_z = (c - s * u / 256) * z + forward;
            if (old_z < 12)
                continue;
            float dx = ((c * u + s * 256) * z + right * 256) / old_z - u;
            float dy = (vh * z + dz * 256) / old_z - vh;
            int id = cur->owner[k];
            if (id && pair[id]) {
                const ProjectedActor *a = cur->actors + id, *b = pair[id];
                dx = b->x + (px - a->x) * a->z / b->z - px;
                dy = b->y + (py - a->y) * a->z / b->z - py;
            }
            if (fabsf(dx) < 65 && fabsf(dy) < 40)
                *v = (Flow){dx, dy, z};
        }
    return 1;
}
// Four independent color lanes. Interpolate within one image only, so
// details in moving textures don't turn into double exposures.
static inline uint32_t sample_color(const uint32_t *p, int pitch, __m128i wx, __m128i wy) {
    __m128i zero = _mm_setzero_si128();
    __m128i a = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)p), zero);
    __m128i b = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)(p + pitch)), zero);
    __m128i row = _mm_srli_epi16(
        _mm_add_epi16(_mm_mullo_epi16(a, _mm_sub_epi16(_mm_set1_epi16(256), wy)), _mm_mullo_epi16(b, wy)), 8);
    __m128i col = _mm_mullo_epi16(row, wx);
    col = _mm_srli_epi16(_mm_add_epi16(col, _mm_srli_si128(col, 8)), 8);
    return _mm_cvtsi128_si32(_mm_packus_epi16(col, zero));
}
static int sample_cell(float x, float y) {
    if (x < 0 || x >= 320 || y < 0 || y >= 200)
        return -1;
    return (int)y * 320 + (int)x;
}
static void reproject(float back, int w, int h) {
    int xs[321], ys[201];
    for (int i = 0; i <= 320; i++)
        xs[i] = (i * w + 160) / 320;
    for (int j = 0; j <= 200; j++)
        ys[j] = (j * h + 100) / 200;
    const uint32_t *src = hd_storage[reading];
    const MotionPage *prev = &frames[older].motion;
    float sx = w / 320.f, sy = h / 200.f;
    for (int j = 0; j < 200; j++) {
        int y = ys[j], bh = ys[j + 1] - y;
        int first = 0;
        for (int i = 0; i < 320; i++) {
            int k = j * 320 + i;
            Flow v = vectors[k];
            if (!v.depth)
                continue;
            int x = xs[i], bw = xs[i + 1] - x;
            float dx = -back * v.dx, dy = -back * v.dy;
            int q = sample_cell(i + .5f + dx, j + .5f + dy);
            const uint32_t *image = src;
            // Refine inverse flow at the source. When a turn exposes an edge,
            // fetch that strip from the other endpoint if it has world data.
            if (q >= 0 && vectors[q].depth) {
                Flow b = vectors[q];
                float tx = -back * b.dx, ty = -back * b.dy;
                int r = sample_cell(i + .5f + tx, j + .5f + ty);
                if (r >= 0 && vectors[r].depth && fabsf(tx - dx) + fabsf(ty - dy) < 4) {
                    dx = tx;
                    dy = ty;
                }
            } else {
                dx = (1 - back) * v.dx;
                dy = (1 - back) * v.dy;
                q = sample_cell(i + .5f + dx, j + .5f + dy);
                if (q < 0 || (!prev->z[q] && (q / 320 < 56 || q / 320 >= 104)))
                    continue;
                image = hd_storage[older];
            }
            float fx = dx * sx, fy = dy * sy;
            int ix = (int)floorf(fx), iy = (int)floorf(fy);
            int ax = (int)((fx - ix) * 256), ay = (int)((fy - iy) * 256);
            if (x + ix < 0 || x + ix + bw >= w || y + iy < 0 || y + iy + bh >= h)
                continue;
            if (image == src && !ix && !iy && !ax && !ay)
                continue;
            if (first < x)
                for (int row = y; row < y + bh; row++)
                    memcpy(warped + row * w + first, src + row * w + first, (x - first) * 4);
            first = x + bw;
            __m128i wx = _mm_set_epi16(ax, ax, ax, ax, 256 - ax, 256 - ax, 256 - ax, 256 - ax);
            __m128i wy = _mm_set1_epi16(ay);
            for (int row = y; row < y + bh; row++) {
                const uint32_t *p = image + (row + iy) * w + x + ix;
                uint32_t *out = warped + row * w + x;
                for (int n = 0; n < bw; n++)
                    out[n] = sample_color(p + n, w, wx, wy);
            }
        }
        if (!first)
            memcpy(warped + y * w, src + y * w, w * bh * 4);
        else if (first < w)
            for (int row = y; row < y + bh; row++)
                memcpy(warped + row * w + first, src + row * w + first, (w - first) * 4);
    }
}
static const uint32_t *motion_frame(int fresh, int reset) {
    static int valid;
    static double origin;
    const DisplayFrame *f = frames + reading, *p = frames + older;
    double t = now_s();
    int limit = fps_rates[cfg.fps_index];
    if (reset || !cfg.interpolation || !cfg.hd || cfg.filter == FILTER_SCALE4X || (limit && limit <= 70)) {
        valid = 0;
        return NULL;
    }
    if (fresh) {
        double dt = f->stamp - p->stamp;
        valid = f->driving && p->driving && f->sequence == p->sequence + 1 && f->w == p->w && f->h == p->h &&
                dt > .004 && dt < .032 && build_flow(&p->motion, &f->motion);
        // Keep a phase-locked 70 Hz presentation timeline, correcting jitter
        // without drifting farther than a few milliseconds from the guest.
        double error = f->stamp - (origin + 1. / 70);
        origin = fabs(error) > .003 ? f->stamp : origin + 1. / 70 + error * .15;
    }
    if (!valid)
        return NULL;
    float back = 1.f - (float)((t - origin) * 70);
    if (back <= 0) {
        valid = 0;
        return NULL;
    }
    if (back > 1)
        back = 1;
    motion_phase=back;
    reproject(back, f->w, f->h);
    generated++;
    return warped;
}
