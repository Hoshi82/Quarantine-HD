{
    extern int quick_action(void);
    extern void quick_commit(int),quick_loaded(void);
    int action=quick_action();
    if(action==1){
        // Translate object pointers to save indices, then restore live pointers.
        uint32_t saved=EAX;
        CALLF(en_00147ae4,0x1479c0u);
        quick_commit(0);
        CALLF(en_00147b78,0x147a43u);
        EAX=saved;
    }else if(action==2){
        CALLF(en_001326a8,0x147a5fu);
        CALLF(en_0013297c,0x147a64u);
        quick_commit(1);
        CALLF(en_00147b78,0x147ad6u);
        CALLF(en_0014672c,0x147adbu);
        WR16(0x1864e2,1);WR8(0x193956,3);WR16(0x18e892,1);
        quick_loaded();
        goto L_1102d5;
    }
}
