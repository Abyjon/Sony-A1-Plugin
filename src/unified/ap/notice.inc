/* Notification only. Never touches the toggle state or the shutter path. */
static u32 notice_locale(void);
/* Independent of font registration, also usable during a resource switch. */
static void notice_ascii(Rect *r,u32 *n,u32 x,u32 cy,int on,Ink white,Ink amber) {
    /* P R E - C A P [space] O N/F F */
    static const u8 letters[][7]={
        {30,17,17,30,16,16,16},{30,17,17,30,20,18,17},{31,16,16,30,16,16,31},
        {0,0,0,31,0,0,0},{14,17,16,16,16,17,14},{14,17,17,31,17,17,17},
        {14,17,17,17,17,17,14},{17,25,25,21,19,19,17},{31,16,16,30,16,16,16}
    };
    const u8 seq[]={0,1,2,3,4,5,0,9,6,on?7:8,8};

    for(u32 i=0;i<(on?10u:11u);i++){
        if(i==7)continue;
        for(u32 y=0;y<7;y++) {
            u32 bits=letters[seq[i]][y];
            for(u32 a=0;a<5;){
                if(!(bits&(16u>>a))){a++;continue;}
                u32 b=a++;
                while(a<5 && (bits&(16u>>a)))a++;
                hud_add_rect(r,n,x+18*i+3*b,cy-10+3*y,3*(a-b),3,i<7?white:amber);
            }
        }
    }
}
static void hud_precap_notice(Rect *r,u32 *n,const UnifiedHudBox *b,u32 cw,u32 ch) {
    u32 side=cw>=600?70:32,width=cw-side*2,cy=ch-88;
    /* RT913 left inset. Reserve the larger of both labels to keep toggles steady. */
    u32 anchor=side+width/7;
    int on=b->toast4[3]=='N';
    Ink white={249,249,249,255},amber={255,130,32,255};
    hud_add_rect(r,n,side,cy-26,width,52,(Ink){12,12,12,135});
    nt_n=0;
    u32 lang=notice_locale();
    int ready=lang<34 && nt_available(0x02066000u+notice_faces[lang]);
    if(ready) {
        static const signed char dx[]={-1,1,0,0,0},dy[]={0,0,-1,1,0};
        u32 icon=NT_CAMERA+1+4*lang,title=icon+1,state=title+(on?1:2);
        u32 ic=nt_glyphs[icon].advance+2,tw=nt_glyphs[title].advance,sw=nt_glyphs[state].advance;
        u32 a=nt_glyphs[title+1].advance,d=nt_glyphs[title+2].advance;
        u32 span=ic+tw+3+(a>d?a:d)+2;
        u32 x=anchor;
        if(span<width && x+span>cw-side)x=cw-side-span;
        if(span>=width)x=side+1;
        int rtl=lang==22 || lang==23;
        u32 ix=rtl?x+sw+3+tw+2:x,tx=rtl?x+sw+3:x+ic,sx=rtl?x:x+ic+tw+3;
        for(u32 k=0;k<5;k++) {
            Ink fg=k==4?white:dark;
            nt_put(icon,ix+dx[k],cy+dy[k],0,fg);
            nt_put(title,tx+dx[k],cy+dy[k],0,fg);
            nt_put(state,sx+dx[k],cy+dy[k],0,k==4?amber:dark);
        }
        if(nt_commit())return;
        nt_broken=1;
    }
    nt_hide_from(0);
    notice_ascii(r,n,anchor,cy,on,white,amber);
}

