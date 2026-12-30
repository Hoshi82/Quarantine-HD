#include "hd.h"
#include "disc.h"
#include "rt.h"
#include <stdio.h>
#include <stdlib.h>

// HD2: project camera-space walls and planes before the DOS rasterizer.
// Track expected VGA writes separately so later overlays and the original
// cockpit survive. Use span rendering for sprites and unsupported surfaces.
typedef struct {
    uint8_t px[121], expected, kind;
} Block;
enum { FLOOR = 1, WALL, MASKED, SPRITE };
static Block pages[2][64000];
// The DOS painter may submit a background surface after nearer geometry or props.
// Bit 15 marks a prop, low 15 bits are positive camera-space depth.
// Preserve DOS ordering for effects and layers without comparable depth.
static uint16_t depths[64000][121];
static int protected_samples, hidden_samples;
static int sprite_z;
MotionPage hd_motion;
static unsigned char actor_cell[64000], current_actor;
static int num_actors;
static ProjectedActor actors[128];

enum { LEGACY, CHAINS, PLANES, BILLBOARD };
static int native;
static int back, pending, visible;
// Change sampling density at page boundaries only. The previous page may
// still be on screen when the user changes resolution.
static int samples = 8, front_samples = 8;
static inline uint16_t *zblock(Block *p) { return depths[p - pages[back]]; }
static inline void world_sample(Block *p, int i, int z, uint8_t color) {
    uint16_t *d = zblock(p) + i;
    if (*d && (*d & 32767) < z) {
        protected_samples++;
        return;
    }
    *d = z;
    p->px[i] = color;
}
static inline void prop_sample(Block *p, int i, int z, uint8_t color) {
    uint16_t *d = zblock(p) + i;
    if (*d && (*d & 32767) < z) {
        hidden_samples++;
        return;
    }
    if (i == (samples / 2) * (samples + 1))
        actor_cell[p - pages[back]] = current_actor;
    *d = 32768 | z;
    p->px[i] = color;
}
int hd_enabled = 1;
uint32_t hd_storage[4][HD_MAX_W * HD_MAX_H];
uint32_t *hd_pixels = hd_storage[0];
int hd_width = 1280, hd_height = 800;
void hd_size(int *w, int *h) {
    const int heights[] = {720, 800, 960, 1080, 1200, 1440, 1620, 1800, 2160};
    *h = heights[cfg.resolution];
    *w = cfg.square || cfg.resolution == 1 ? *h * 8 / 5 : *h * 4 / 3;
}
// Resolve the 2560x1600 or 3520x2200 scene samples directly into the selected output.
// Precompute the two sample positions on either side of each pixel center.
typedef struct {
    int first, end;
    uint8_t a[11], b[11];
} Axis;
static Axis xs[320], ys[200];
static void map_axis(Axis *map, int cells, int size) {
    for (int i = 0; i < cells; i++) {
        Axis *m = map + i;
        m->first = (i * size + cells / 2) / cells;
        m->end = ((i + 1) * size + cells / 2) / cells;
        for (int j = m->first; j < m->end; j++) {
            int pos = (4 * j + 2) * cells - 4 * i * size;
            int a = (pos - cells) * front_samples / (size * 4),
                b = (pos + cells) * front_samples / (size * 4);
            m->a[j - m->first] = a < 0 ? 0 : a >= front_samples ? front_samples - 1 : a;
            m->b[j - m->first] = b < 0 ? 0 : b >= front_samples ? front_samples - 1 : b;
        }
    }
}

// Sample the 3D surfaces independently of the original DOS raster.
// Keep palette indices until presentation so fades and lighting stay correct.
static inline int32_t word(uint32_t a) { return (int32_t)RD32(a); }
static inline int clamp(int x, int hi) { return x < 0 ? 0 : x > hi ? hi : x; }
static inline Block *block(int x, int y, uint8_t old) {
    Block *b = pages[back] + y * 320 + x;
    if (!b->kind || old != b->expected) {
        memset(zblock(b), 0, 2 * samples * samples);
        memset(b->px, old, samples * samples);
    }
    return b;
}
static inline uint8_t background(uint32_t base, int x, int y) {
    return MEM[base + 16000 * (x & 3) + y * 80 + x / 4];
}

// The English floor mapper at 1449ec uses 10 fractional texture bits.
// Project each HD subrow onto the plane, independently of the adjacent
// DOS row, using the unrounded camera transform and the surface rotation.
typedef struct {
    uint32_t u, v, du, dv;
} Row;
static int floor_rows(Row *rows, int x) {
    uint32_t f = RD32(ESP + 12);
    if (RD32(ESP + 36) != 0x1449ec || f < 128 || f >= MEM_SIZE - 64)
        return 0;
    int mode = word(f + 16), shift = word(f + 20), row = word(f - 20);
    if ((unsigned)mode > 3 || (unsigned)shift > 10 || (unsigned)row >= 200)
        return 0;
    int z = word(0x1a87e8 + 4 * row);
    if (!z || z < -1000 || z > 1000)
        return 0;
    double A = word(0x18ed28) / 2048., B = word(0x18ed2c) / 2048.;
    double scale = (1 << (10 - shift)) * 256.;
    for (int j = 0; j < samples; j++) {
        double depth = word(ESP + 20) / (z + (j + .5) / samples - .5);
        double u = word(0x193478) + A * depth, v = word(0x193474) - B * depth;
        double du = -B * depth / 256., dv = -A * depth / 256.;
        if (mode & 1) {
            double t = u;
            u = v;
            v = t;
            t = du;
            du = dv;
            dv = t;
        }
        if (mode == 1 || mode == 2) {
            u = -u;
            v = -v;
            du = -du;
            dv = -dv;
        }
        // Convert to wrapping fixed point once per scanline.
        rows[j] = (Row){(int64_t)((u + du * (x - 160.5 + .5 / samples)) * scale) + RD16(0x1937b6) * 256u,
                        (int64_t)((v + dv * (x - 160.5 + .5 / samples)) * scale) + RD16(0x1937b8) * 256u,
                        (int64_t)(du * scale / samples), (int64_t)(dv * scale / samples)};
    }
    return 1;
}
static void floor_span(int x, int y, uint32_t light) {
    int first = word(0x188d74), end = word(0x188d78);
    if ((unsigned)first >= 320 || end > 320 - x || end <= first)
        return;
    Row rows[11];
    if (native != PLANES && !floor_rows(rows, x + first))
        return;
    uint32_t uv = ECX;
    Block *line = pages[back] + y * 320 + x;
    for (int i = first; i < end; i++) {
        uint32_t idx = ((uv >> 4) & 4032) | (uv >> 26);
        if (!line[i].kind || native != PLANES)
            memset(zblock(line + i), 0, 2 * samples * samples);
        if (native == PLANES && !line[i].kind)
            memset(line[i].px, background(RD32(0x193370), x + i, y), samples * samples);
        line[i].expected = MEM[light + MEM[ESI + idx]];
        line[i].kind = FLOOR;
        if (i != first)
            uv += EDX;
    }
    if (native == PLANES) {
        pending++;
        return;
    }
    for (int j = 0; j < samples; j++) {
        Row r = rows[j];
        for (int i = first; i < end; i++)
            for (int k = 0; k < samples; k++) {
                uint32_t idx = ((r.u >> 12) & 4032) | ((r.v >> 18) & 63);
                line[i].px[samples * j + k] = MEM[light + MEM[ESI + idx]];
                r.u += r.du;
                r.v += r.dv;
            }
    }
    pending++;
}

// Preserve camera-space vertices through the DOS renderer's clipping,
// reversal and material selection. Match the retained subrange by its
// integer projection, then project it independently on the sample grid.
typedef struct {
    double x, t, b, z;
    int ix, it, ib;
} Vertex;
static Vertex verts[201];
static int nverts, ready, draws, fallback;
static int s16(uint32_t p) { return (int16_t)RD16(p); }
static int grid(double v, int hi) { return v <= 0 ? 0 : v >= hi ? hi : (int)ceil(v - .5); }
static int find_chain(int n, int *dir) {
    if (!ready || n < 2 || n > nverts)
        return -1;
    for (int start = 0; start < nverts; start++)
        for (int d = -1; d <= 1; d += 2) {
            if ((unsigned)(start + (n - 1) * d) >= nverts)
                continue;
            int j = 0;
            for (; j < n; j++) {
                Vertex *v = verts + start + j * d;
                if (v->ix != s16(0x1a86f8 + j * 4) || v->it != s16(0x1a86fa + j * 4) ||
                    v->ib != s16(0x1a86fa + (n + j) * 4))
                    break;
            }
            if (j == n) {
                *dir = d;
                return start;
            }
        }
    return -1;
}
static void draw_chain(int multi) {
    int n = EBX, dir = 1, start = find_chain(n, &dir);
    int h = ECX, w = word(ESP + 4);
    uint32_t mask = RD32(ESP + 8), base = RD32(0x193370);
    if (start < 0 || h < 1 || w < 1 || h > 256 || w > 256 || base > MEM_SIZE - 64000 || EDX != base ||
        EAX >= MEM_SIZE - 1024 || (multi && mask >= MEM_SIZE - 256))
        return;
    Vertex *v = verts + start;
    double left = v->x, right = v[(n - 1) * dir].x;
    if (right <= left)
        return;
    for (int i = 0; i < n - 1; i++) {
        uint32_t tex = multi ? RD32(EAX + 4 * i) : EAX;
        if (!tex || tex > MEM_SIZE - w * h || v[i * dir].x > v[(i + 1) * dir].x)
            return;
    }
    int lo = clamp(s16(0x188cbe), 200) * samples, hi = clamp(s16(0x188cc0), 200) * samples;
    if (hi <= lo)
        return;
    int l0 = clamp(word(0x1a8680), 4095), l1 = clamp(word(0x1a8684), 4095);
    native = CHAINS;
    draws++;
    for (int i = 0; i < n - 1; i++, v += dir) {
        Vertex *r = v + dir;
        int x0 = grid(v->x * samples, 320 * samples), x1 = grid(r->x * samples, 320 * samples);
        uint32_t tex = multi ? RD32(EAX + 4 * i) : EAX;
        int masked = multi ? MEM[mask + i] : mask != 0;
        for (int sx = x0; sx < x1; sx++) {
            double x = (sx + .5) / (double)samples, f = (x - v->x) / (r->x - v->x);
            double t = samples * (v->t + (r->t - v->t) * f), b = samples * (v->b + (r->b - v->b) * f);
            int y0 = grid(t, hi), y1 = grid(b, hi);
            if (y0 < lo)
                y0 = lo;
            if (y1 <= y0)
                continue;
            // Perspective-correct horizontal texture coordinate.
            double u = f * v->z / ((1. - f) * r->z + f * v->z);
            uint32_t col = tex + clamp((int)(w * u), w - 1) * h;
            int shade = (int)(l0 + (l1 - l0) * ((x - left) / (right - left)));
            uint32_t light = RD32(0x1929c0 + 4 * (clamp(shade, 4095) >> 6));
            if (light > MEM_SIZE - 256)
                continue;
            int z = (int)(v->z + (r->z - v->z) * u + .5);
            double scale = h / (b - t);
            for (int sy = y0; sy < y1;) {
                int xx = sx / samples, yy = sy / samples;
                uint8_t old = background(base, xx, yy);
                Block *p = block(xx, yy, old);
                p->kind = masked ? MASKED : WALL;
                p->expected = old;

                int stop = (yy + 1) * samples;
                if (stop > y1)
                    stop = y1;
                for (; sy < stop; sy++) {
                    int row = clamp((int)((sy + .5 - t) * scale), h - 1);
                    uint8_t c = MEM[col + row];
                    if (!masked || c)
                        world_sample(p, (sy - yy * samples) * samples + (sx - xx * samples), z,
                                     MEM[light + c]);
                }
            }
        }
    }
}

// Scan-convert the clipped floor/ceiling polygon at sample resolution.
// Pair edge crossings with a half-open fill rule so shared edges meet.
static int planes_drawn, planes_skipped;
static int draw_plane(void) {
    int n = EBX, mode = word(ESP + 4), shift = word(ESP + 8), height = (int)ECX;
    int fade = s16(0x188c58);
    uint32_t base = RD32(0x193370);
    if (n != nverts || n < 3 || n > 30 || !height || height < -65536 || height > 65536 ||
        (unsigned)mode > 3 || (unsigned)shift > 10 || fade <= 0 || EAX > MEM_SIZE - 4096 || EDX != base ||
        base > MEM_SIZE - 64000)
        return 0;
    double low = 200, high = 0;
    for (int i = 0; i < n; i++) {
        Vertex *v = verts + i;
        if (v->ix != s16(0x1a86f8 + i * 4) || v->it != s16(0x1a86fa + i * 4))
            return 0;
        if (v->t < low)
            low = v->t;
        if (v->t > high)
            high = v->t;
    }
    int start = grid(fmax(low, s16(0x188cbe)) * samples, 200 * samples);
    int end = grid(fmin(high, s16(0x188cc0)) * samples, 200 * samples);
    double A = word(0x18ed28) / 2048., B = word(0x18ed2c) / 2048.;
    double scale = (1 << (10 - shift)) * 256.;
    for (int sy = start; sy < end; sy++) {
        double y = (sy + .5) / (double)samples;
        int edges[30], count = 0;
        for (int i = 0, j = n - 1; i < n; j = i++) {
            Vertex *a = verts + j, *b = verts + i;
            if ((a->t > y) == (b->t > y))
                continue;
            int x = grid(samples * (a->x + (b->x - a->x) * (y - a->t) / (b->t - a->t)), 320 * samples);
            int k = count++;
            while (k > 0 && edges[k - 1] > x) {
                edges[k] = edges[k - 1];
                k--;
            }
            edges[k] = x;
        }
        double depth = height * 256. / (y - 100.);
        if (depth <= 0 || depth > 65536)
            continue;
        int shade = clamp((int)(depth * 256. / fade), 4095);
        uint32_t light = RD32(0x1929c0 + 4 * (shade >> 6));
        if (light > MEM_SIZE - 256)
            continue;
        double u = word(0x193478) + A * depth, v = word(0x193474) - B * depth;
        double du = -B * depth / 256., dv = -A * depth / 256.;
        if (mode & 1) {
            double t = u;
            u = v;
            v = t;
            t = du;
            du = dv;
            dv = t;
        }
        if (mode == 1 || mode == 2) {
            u = -u;
            v = -v;
            du = -du;
            dv = -dv;
        }
        for (int i = 1; i < count; i += 2) {
            int sx = edges[i - 1], stop = edges[i];
            double offset = (sx + .5) / (double)samples - 160.;
            Row r = {(int64_t)((u + du * offset) * scale) + RD16(0x1937b6) * 256u,
                     (int64_t)((v + dv * offset) * scale) + RD16(0x1937b8) * 256u,
                     (int64_t)(du * scale / samples), (int64_t)(dv * scale / samples)};
            while (sx < stop) {
                int xx = sx / samples, yy = sy / samples;
                uint8_t old = background(base, xx, yy);
                Block *p = block(xx, yy, old);
                p->kind = FLOOR;
                p->expected = old;
                int next = (xx + 1) * samples;
                if (next > stop)
                    next = stop;
                for (; sx < next; sx++) {
                    uint32_t idx = ((r.u >> 12) & 4032) | ((r.v >> 18) & 63);
                    world_sample(p, (sy - yy * samples) * samples + (sx - xx * samples),
                                 clamp((int)(depth + .5), 32767), MEM[light + MEM[EAX + idx]]);
                    r.u += r.du;
                    r.v += r.dv;
                }
            }
        }
    }
    return 1;
}
// Project billboard bounds at sample precision. Preserve transparency and
// compare depth on each covered sample, including mirrored composite parts.
static int scenery_count, actor_count, missed_count;
static int billboard(int w, int h, double left, double top, double scale, int z, int mirror) {
    uint32_t base = RD32(0x193370), light = RD32(0x193b20);
    if (w < 1 || w > 256 || h < 1 || h > 256 || EAX > MEM_SIZE - w * h || base > MEM_SIZE - 64000 ||
        light > MEM_SIZE - 256 || z <= 12 || scale <= 0 || scale > 1024)
        return 0;
    double step = scale * samples;
    left *= samples;
    top *= samples;
    int x0 = grid(left, 320 * samples), x1 = grid(left + w * step, 320 * samples);
    int y0 = grid(top, 200 * samples), y1 = grid(top + h * step, 200 * samples);
    int lo = clamp(s16(0x188cbe), 200) * samples, hi = clamp(s16(0x188cc0), 200) * samples;
    if (y0 < lo)
        y0 = lo;
    if (y1 > hi)
        y1 = hi;
    if (x0 >= x1 || y0 >= y1)
        return 1;
    uint8_t rows[2200];
    for (int sy = y0; sy < y1; sy++)
        rows[sy] = clamp((int)((sy + .5 - top) / step), h - 1);
    for (int sx = x0; sx < x1; sx++) {
        int col = clamp((int)((sx + .5 - left) / step), w - 1);
        const uint8_t *src = MEM + EAX + (mirror ? w - 1 - col : col) * h;
        int x = sx / samples;
        for (int sy = y0; sy < y1;) {
            int y = sy / samples, next = (y + 1) * samples;
            if (next > y1)
                next = y1;
            Block *p = NULL;
            for (; sy < next; sy++) {
                uint8_t c = src[rows[sy]];
                if (!c)
                    continue;
                if (!p) {
                    uint8_t old = background(base, x, y);
                    p = block(x, y, old);
                    p->expected = old;
                    p->kind = SPRITE;
                }
                prop_sample(p, (sy - y * samples) * samples + (sx - x * samples), z, MEM[light + c]);
            }
        }
    }
    return 1;
}
// Static objects are bottom anchored. Intercept before DOS discards a
// projected width of zero (thin poles, distant lamps and street debris).
// Recover fractions discarded by the two integer rotation paths. Keep the
// engine's tile translation and depth convention. Reject mismatched inputs.
static void rotate_point(int wx, int wy, int tiled, double *dx, double *depth) {
    double a = word(0x18ed28) / 2048., b = word(0x18ed2c) / 2048.;
    double x = -wx * a - wy * b - word(0x193480);
    double z = wy * a - wx * b - word(0x193484);
    double tolerance = tiled ? 2. : 1.;
    if (fabs(x - *dx) < tolerance && fabs(z - *depth) < tolerance && z > 12) {
        *dx = x;
        *depth = z;
    }
}
static int scenery(void) {
    if (EBP < 32 || EBP > MEM_SIZE - 32 || ESI > MEM_SIZE - 2 || RD32(EBP - 8) != RD32(0x193370))
        return 0;
    int dx = s16(EBP - 16), z = s16(EBP - 14), height = s16(EBP + 20) - word(0x193488);
    int w = MEM[ESI + 1], h = MEM[ESI];
    if (z <= 12)
        return 0;
    double lateral = dx, depth = z;
    rotate_point(word(EBP - 28) & ~31, word(EBP - 24) & ~31, 1, &lateral, &depth);
    double scale = 4. * word(EBP + 24) / depth;
    double x = 160. + 256. * lateral / depth, y = 100. + 256. * height / depth;
    return billboard(w, h, x - w * scale * .5, y - h * scale, scale, (int)(depth + .5), 0);
}
// Actors are center anchored. The parent of the sprite scaler still
// holds the camera-space point and the unscaled part offsets.
static int actor(int mirror) {
    if (EBP < 32 || EBP > MEM_SIZE - 32 || EDX != RD32(0x193370))
        return 0;
    uint32_t ret = RD32(EBP + 12), f = RD32(EBP);
    int composite = ret == 0x12db7c || ret == 0x12dbad;
    if (!composite && ret != 0x12dc0b && ret != 0x12dc40)
        return 0;
    if (f < 64 || f > MEM_SIZE - 32)
        return 0;
    uint32_t obj = RD32(f - 12);
    if (obj > MEM_SIZE - 32)
        return 0;
    int z = s16(f - 26), dx = s16(f - 28), height = s16(obj + 12) - word(0x193488);
    if (z <= 15)
        return 0;
    sprite_z = z;
    double lateral = dx, depth = z;
    rotate_point(word(f - 36), word(f - 32), 0, &lateral, &depth);
    double scale = .5 * s16(obj + 14) / depth;
    int ox = 0, oy = 0;
    if (composite) {
        uint32_t part = RD32(EBP + 4);
        if (part > MEM_SIZE - 8)
            return 0;
        ox = (int8_t)MEM[part + 5];
        oy = (int8_t)MEM[part + 6];
        if (mirror)
            ox = -ox;
    }
    double x = 160. + 256. * lateral / depth + ox * scale, y = 100. + 256. * height / depth + oy * scale;
    double left = x - (int)ECX * scale * .5, top = y - (int)EBX * scale * .5;
    double legacyScale = .5 * s16(obj + 14) / z;
    double legacyLeft = 160. + 256. * dx / z + (ox - (int)ECX * .5) * legacyScale;
    double legacyTop = 100. + 256. * height / z + (oy - (int)EBX * .5) * legacyScale;
    if (fabs(legacyLeft - word(ESP + 4)) > 5 || fabs(legacyTop - word(ESP + 8)) > 5 ||
        fabs(ECX * legacyScale - word(ESP + 12)) > 2 || fabs(EBX * legacyScale - word(ESP + 16)) > 2) {
        missed_count++;
        return 0;
    }
    if (num_actors < 127 && cfg.interpolation) {
        current_actor = ++num_actors;
        actors[current_actor] = (ProjectedActor){obj, x - ox * scale, y - oy * scale, depth};
    }
    int result = billboard(ECX, EBX, left, top, scale, (int)(depth + .5), mirror);
    current_actor = 0;
    return result;
}

static uint32_t sprite_src;
static int sprite_w, sprite_h;
void hd_scene(uint32_t addr) {
    int previous = native;
    native = LEGACY;
    if (!hd_enabled || IMG != &IMAGE_en)
        return;
    if (addr == 0x142801) {
        if (scenery()) {
            native = BILLBOARD;
            scenery_count++;
        }
        return;
    }
    if (addr == 0x13b9c0 || addr == 0x13bc0c) {
        sprite_z = RD32(ESP) == 0x142850 ? s16(0x19344a) : 0;
        if (RD32(ESP) == 0x142850 && previous == BILLBOARD)
            native = BILLBOARD;
        if ((RD32(ESP) == 0x13d095 || RD32(ESP) == 0x13d159) && actor(addr == 0x13bc0c)) {
            native = BILLBOARD;
            actor_count++;
        }

        sprite_src = EAX;
        sprite_w = ECX;
        sprite_h = EBX;
        return;
    }
    if (addr == 0x144184) {
        native = draw_plane() ? PLANES : LEGACY;
        if (native)
            planes_drawn++;
        else
            planes_skipped++;
        return;
    }
    if (addr == 0x13c0bc || addr == 0x13c514) {
        draw_chain(addr == 0x13c514);
        if (!native)
            fallback++;
        return;
    }
    int bottom = addr == 0x130e3c;
    if (!bottom)
        nverts = 0;
    ready = 0;
    int n = (int16_t)ECX;
    uint32_t cam = RD32(ESP + 4);
    if (n < 2 || n > 201 || EAX > MEM_SIZE - 4 * n || cam != 0x193480 ||
        EBX != 0x1a86f8 + (bottom ? 4 * n : 0) || (bottom && n != nverts))
        return;
    int height = (int16_t)EDX - word(cam + 8);
    if (height < -65536 || height > 65536)
        return;
    for (int i = 0; i < n; i++) {
        int dx = s16(EAX + i * 4), z = s16(EAX + i * 4 + 2);
        if (z < 12)
            z = 12;
        Vertex *v = verts + i;
        if (!bottom) {
            v->ix = 160 + dx * 256 / z;
            v->it = 100 + height * 256 / z;
            v->x = 160. + dx * 256. / z;
            v->t = 100. + height * 256. / z;
            v->z = z;
        } else {
            v->ib = 100 + height * 256 / z;
            v->b = 100. + height * 256. / z;
        }
    }
    nverts = n;
    ready = bottom;
}

// Subpixel texture coordinates for one screen column. The two wall
// paths use different Watcom stack layouts. The second can contain holes.
typedef struct {
    uint32_t column;
    int v, dv, limit;
} Slice;
static int slices(Slice *out, int x, int first, int end, uint32_t caller) {
    if (EBP < 128 || EBP >= MEM_SIZE - 64)
        return 0;
    if (caller == 0x13bbae || caller == 0x13be03) {
        int mirror = caller == 0x13be03;
        uint32_t src = RD32(EBP - (mirror ? 20 : 16));
        int w = word(EBP + 24), h = word(EBP + 28), top = word(EBP + 20);
        int th = word(EBP - 4);
        int left = word(EBP + 16);
        if (src != sprite_src || th != sprite_h || sprite_w < 1 || sprite_w > 1024 || top < -8192 ||
            top > 200 || left < -8192 || left > x || (unsigned)(th - 1) >= 256 || w <= 0 || h <= 0 ||
            w > 8192 || h > 8192 || x - left >= w || first < top || first - top > h ||
            src > MEM_SIZE - th * sprite_w)
            return 0;
        for (int k = 0; k < samples; k++) {
            int u = ((x - left) * (2 * samples) + 2 * k + 1) * sprite_w / (2 * samples * w);
            if (mirror)
                u = sprite_w - 1 - u;
            int dv = th * 65536 / h;
            out[k] = (Slice){src + u * th, (first - top) * dv + dv / (2 * samples), dv / samples, th};
        }
        return SPRITE;
    }
    int multi = caller == 0x13c92d;
    if (!multi && caller != 0x13c477)
        return 0;
    int stride = word(EBP - (multi ? 28 : 24)), frac = word(EBP - 4);
    int dx = word(EBP - 36), rem = word(EBP - (multi ? 52 : 48));
    int top = word(EBP - (multi ? 16 : 20)), bottom = word(EBP - (multi ? 20 : 16));
    int dt = word(EBP - (multi ? 64 : 52)), db = word(EBP - (multi ? 60 : 56));
    if ((unsigned)(stride - 1) >= 256 || (unsigned)frac >= 1024 || (unsigned)rem >= 1024 ||
        (unsigned)dx > 65536 || dx % stride || dt < -1048576 || dt > 1048576 || db < -1048576 ||
        db > 1048576 || top < -4000000 || bottom > 4000000 || bottom <= top)
        return 0;
    for (int k = 0; k < samples; k++) {
        int advance = (frac + (dx / stride * 1024 + rem) * (2 * k + 1) / (2 * samples)) / 1024;
        uint32_t col = ESI + advance * stride;
        if (col > MEM_SIZE - 256)
            col = ESI;
        double t = top + dt * (2 * k + 1) / (2. * samples), b = bottom + db * (2 * k + 1) / (2. * samples);
        double scale = stride * 65536. / (b - t + 1024.);
        if (b < t || fabs((first * 1024. - t) * scale) > 30000000 || scale > 16384)
            return 0;
        out[k] = (Slice){col, (int)((first * 1024. + 512. / samples - t) * scale),
                         (int)(1024. / samples * scale), stride};
    }
    return RD32(ESP) == 0x139897 ? MASKED : WALL;
}
void hd_span(int vertical) {
    if (!hd_enabled || IMG != &IMAGE_en)
        return;
    uint32_t base = RD32(0x193370), off = EDI - base, light = EAX & ~255u;
    if (off >= 64000 || base > MEM_SIZE - 64000 || light >= MEM_SIZE || ESI >= MEM_SIZE - 4096)
        return;
    int x = off % 80 * 4 + off / 16000, y = off % 16000 / 80;
    if (!vertical) {
        floor_span(x, y, light);
        return;
    }
    int first = word(0x1897b0), end = word(0x1897b4);
    if ((unsigned)first >= 200 || end > 200 - y || end <= first)
        return;
    int transparent = RD32(ESP) == 0x139897;
    Slice sl[11];
    int projected = native == CHAINS && (RD32(ESP + 24) == 0x13c477 || RD32(ESP + 24) == 0x13c92d);
    int bill = native == BILLBOARD && (RD32(ESP + 24) == 0x13bbae || RD32(ESP + 24) == 0x13be03);
    projected |= bill;
    int kind = projected ? 0 : slices(sl, x, first, end, RD32(ESP + 24));
    uint32_t v = EDX;
    for (int i = first; i < end; i++, v += ECX) {
        uint8_t c = MEM[ESI + ((v >> 10) & 1023)], old = background(base, x, y + i);
        Block *p = block(x, y + i, old);
        p->expected = transparent && !c ? old : MEM[light + c];
        if (projected) {
            if (!p->kind)
                p->kind = bill ? SPRITE : WALL;
            continue;
        }
        if (!kind) {
            if (!transparent || c) {
                memset(zblock(p), 0, 2 * samples * samples);
                memset(p->px, p->expected, samples * samples);
                p->kind = WALL;
            }
            continue;
        }
        p->kind = kind;
        for (int k = 0; k < samples; k++) {
            Slice *s = sl + k;
            for (int j = 0; j < samples; j++) {
                int t = s->v >> 16;
                s->v += s->dv;
                if ((kind == SPRITE || kind == MASKED) && (unsigned)t >= s->limit)
                    continue;
                uint8_t texel = MEM[s->column + clamp(t, s->limit - 1)];
                if (!transparent || texel) {
                    int q = j * samples + k;
                    if (kind == SPRITE && sprite_z > 12)
                        prop_sample(p, q, sprite_z, MEM[light + texel]);
                    else {
                        zblock(p)[q] = 0;
                        p->px[q] = MEM[light + texel];
                    }
                }
            }
        }
    }
    pending++;
}
void hd_flip(void) {
    static int age;
    if (pending <= 25 && age++ < 2)
        return;
    age = 0;
    visible = pending > 25;
    if (visible && cfg.interpolation && IMG == &IMAGE_en) {
        MotionPage *p = &hd_motion;
        p->sequence++;
        p->level = RD16(0x19391a);
        p->x = word(0x193474);
        p->y = word(0x193478);
        p->h = word(0x19347c);
        p->cosine = -(float)word(0x18ed2c) / 2048.f;
        p->sine = word(0x18ed28) / 2048.f;
        p->count = num_actors;
        memcpy(p->actors, actors, (num_actors + 1) * sizeof *actors);
        int mid = (samples / 2) * (samples + 1);
        for (int i = 0; i < 64000; i++) {
            uint16_t z = pages[back][i].kind ? depths[i][mid] : 0;
            p->z[i] = z & 32767;
            p->owner[i] = (z & 32768) ? actor_cell[i] : 0;
        }
    }
    num_actors = 0;
    memset(actor_cell, 0, sizeof actor_cell);
    pending = 0;
    front_samples = samples;
    samples = cfg.resolution >= 6 ? 11 : 8;
    back ^= 1;
    memset(pages[back], 0, sizeof pages[0]);
}
static inline uint32_t resolve(const uint32_t *pal, const uint8_t *p, int dx, int dy) {
    uint32_t a = pal[p[0]], b = pal[p[dx]], c = pal[p[dy]], d = pal[p[dy + dx]];
    if (a == b && a == c && a == d)
        return a;
    const uint32_t rb = 0xff00ff, g = 0xff00;
    return 0xff000000u | ((((a & rb) + (b & rb) + (c & rb) + (d & rb) + 0x20002) >> 2) & rb) |
           ((((a & g) + (b & g) + (c & g) + (d & g) + 0x200) >> 2) & g);
}
int hd_render(const uint32_t *frame, const uint32_t *pal, const uint8_t *indices) {
    if (!visible || !hd_enabled)
        return 0;
    const Block *s = pages[back ^ 1];
    static uint8_t match[64000];
    int count = 0, hits = 0, kinds[5] = {0};
    for (int i = 0; i < 64000; i++) {
        match[i] = s[i].kind && s[i].expected == indices[i];
        hits += match[i];
        count += s[i].kind != 0;
        kinds[s[i].kind] += match[i];
    }
    if (hits < 1000)
        return 0;
    if (hits * 2 < count) {
        // The doors cover over half of the side camera's rendered surface.
        // Validate the exposed window, retaining the per-pixel overlay mask.
        if (RD16(0x193924) > 1 || !RD16(0x193930))
            return 0;
        int window_hits = 0, window_count = 0;
        for (int y = 44; y < 150; ++y)
            for (int x = 80; x < 240; ++x) {
                int i = y * 320 + x;
                window_hits += match[i];
                window_count += s[i].kind != 0;
            }
        if (window_hits < 1000 || window_hits * 2 < window_count)
            return 0;
    }
    hd_size(&hd_width, &hd_height);
    static int prev_w, prev_h, prev_samples;
    if (prev_w != hd_width || prev_h != hd_height || prev_samples != front_samples) {
        prev_samples = front_samples;
        map_axis(xs, 320, prev_w = hd_width);
        map_axis(ys, 200, prev_h = hd_height);
    }
    for (int y = 0; y < 200; y++)
        for (int x = 0; x < 320; x++) {
            int i = y * 320 + x;
            int original = !match[i] || (x > 0 && x < 319 && y > 0 && y < 199 &&
                                         match[i - 1] + match[i + 1] + match[i - 320] + match[i + 320] < 2);
            if (original)
                hd_motion.z[i] = 0;
            Axis *ax = xs + x, *ay = ys + y;
            for (int j = 0; j < ay->end - ay->first; j++) {
                uint32_t *out = hd_pixels + (ay->first + j) * hd_width + ax->first;
                if (original) {
                    for (int k = 0; k < ax->end - ax->first; k++)
                        out[k] = frame[i];
                } else {
                    const uint8_t *p = s[i].px + ay->a[j] * front_samples;
                    int dy = (ay->b[j] - ay->a[j]) * front_samples;
                    for (int k = 0; k < ax->end - ax->first; k++)
                        out[k] = resolve(pal, p + ax->a[k], ax->b[k] - ax->a[k], dy);
                }
            }
        }
    static int log = -1;
    if (log > 0)
        fprintf(stderr, "scenery %d actor %d missed %d ", scenery_count, actor_count, missed_count);
    scenery_count = actor_count = missed_count = 0;
    if (log < 0)
        log = getenv("QUAR_HD_LOG") != NULL;
    if (log)
        fprintf(stderr, "planes %d skipped %d ", planes_drawn, planes_skipped);
    planes_drawn = planes_skipped = 0;
    if (log)
        fprintf(stderr, "HD %d/%d floor %d wall %d masked %d sprite %d\n", hits, count, kinds[1], kinds[2],
                kinds[3], kinds[4]);
    if (log)
        fprintf(stderr, "depth protected %d hidden %d ", protected_samples, hidden_samples);
    protected_samples = hidden_samples = 0;
    if (log)
        fprintf(stderr, "chains %d fallback %d\n", draws, fallback);
    draws = fallback = 0;
    return 1;
}
