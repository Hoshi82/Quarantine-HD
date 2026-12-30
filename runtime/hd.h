#pragma once
#include <stdint.h>

extern int hd_enabled;
enum { HD_MAX_W = 3456, HD_MAX_H = 2160, HD_LEVELS = 9 };
extern uint32_t hd_storage[4][HD_MAX_W * HD_MAX_H];
extern uint32_t *hd_pixels;
typedef struct {
    uint32_t key;
    float x,y,z;
} ProjectedActor;
typedef struct {
    int x,y,h,level,sequence;
    float cosine,sine;
    int count;
    ProjectedActor actors[128];
    uint16_t z[64000];
    uint8_t owner[64000];
} MotionPage;
extern MotionPage hd_motion;
extern int hd_width, hd_height;
void hd_size(int *w, int *h);
void hd_span(int vertical);
void hd_flip(void);
int hd_render(const uint32_t *frame, const uint32_t *palette, const uint8_t *indices);
