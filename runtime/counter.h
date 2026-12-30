// Only successful presents count. A source frame that was reprojected
// counts once, and reusing a cached texture adds only to OUT.
static struct {
    double start;
    int frames, presents, fps, output, sequence;
    float phase;
} meter;
static void counter_reset(void) {
    memset(&meter, 0, sizeof meter);
}
static void counter_present(int sequence,float phase) {
    double t=now_s();
    if (!meter.start || t-meter.start>2) {
        counter_reset();
        meter.start=t;
    } else {
        meter.presents++;
        if(sequence!=meter.sequence || phase!=meter.phase) meter.frames++;
        double elapsed=t-meter.start;
        if(elapsed>=.5){
            meter.fps=(int)(meter.frames/elapsed+.5);
            meter.output=(int)(meter.presents/elapsed+.5);
            if(getenv("QUAR_FPS_LOG"))fprintf(stderr,"[meter] FPS %d OUT %d\n",meter.fps,meter.output);
            meter.frames=meter.presents=0;
            meter.start=t;
        }
    }
    meter.sequence=sequence;
    meter.phase=phase;
}
static void counter_draw(void) {
    char rate[24],out[24];
    if(meter.output){
        snprintf(rate,sizeof rate,"FPS %d",meter.fps);
        snprintf(out,sizeof out,"OUT %d",meter.output);
    }else{
        strcpy(rate,"FPS --");
        strcpy(out,"OUT --");
    }
    SDL_BlendMode blend;
    SDL_GetRenderDrawBlendMode(ren,&blend);
    SDL_SetRenderDrawBlendMode(ren,SDL_BLENDMODE_BLEND);
    int split=16+(int)strlen(rate)*16;
    box(5,4,split+13+(int)strlen(out)*16,25,0x041114,217);
    label(11,9,2,0x84ffb3,rate);
    box(split+1,9,2,15,0x517773,255);
    label(split+10,9,2,0xc0d4de,out);
    SDL_SetRenderDrawBlendMode(ren,blend);
}
