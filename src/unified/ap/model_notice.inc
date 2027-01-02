/* Messages from Keep Ext on Format. "KEP" and a CB_NO_* reason: the row was changed back.
 * Otherwise "MODEL COPY DROPPED" and the model names, when memory was
 * given back to the camera. The models on the card are not affected. toast4 is "MDL" and a mask of groups, in
 * the order used by copyback.c. Draws rectangles only, like extra_hud.inc. */
static u32 notice_text(Rect *r,u32 *n,const char *s,u32 x,u32 y,u32 scale,Ink ink){
    /* 5x7 capitals, one byte per line */
    static const u8 font[26][7]={
        {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{15,16,16,16,16,16,15},{30,17,17,17,17,17,30},
        {31,16,16,30,16,16,31},{31,16,16,30,16,16,16},{15,16,16,19,17,17,15},{17,17,17,31,17,17,17},
        {14,4,4,4,4,4,14},{1,1,1,1,17,17,14},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
        {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},{30,17,17,30,16,16,16},
        {14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
        {17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
        {17,17,10,4,4,4,4},{31,1,2,4,8,16,31}
    };
    for(;*s;++s,x+=6*scale){
        if(*s<'A' || *s>'Z')continue;
        for(u32 j=0;j<7;j++){
            u32 bits=font[*s-'A'][j];
            for(u32 k=0;k<5;){
                if(!(bits&(16u>>k))){k++;continue;}
                u32 a=k++;
                while(k<5 && (bits&(16u>>k)))k++;
                hud_add_rect(r,n,x+scale*a,y+scale*j,scale*(k-a),scale,ink);
            }
        }
    }
    return x;
}
__attribute__((used,noinline)) static int model_notice(Rect *r,u32 *n,const UnifiedHudBox *b,u32 w,u32 h){
    static const char title[]="MODEL COPY DROPPED";
    static const char *const names[7]={"BIRD","ANIMAL","HUMAN","GENERAL","INSECT","PLANE","CAR"};
    const char *p=b->toast4;
    if(p[0]=='K' && p[1]=='E' && p[2]=='P'){
        static const char *const why[]={"NOT ENOUGH MEMORY","NO PLUGIN ON CARD","CANNOT WRITE CARD","CANNOT WRITE CARD"};
        const u32 i=(u32)(p[3]-'1');
        if(i>3 || w<400 || h<200)return 1;
        const u32 wide=17*18+36, left=(w-wide)/2, top=h-150;
        hud_add_rect(r,n,left,top,wide,72,(Ink){12,12,12,205});
        (void)notice_text(r,n,i==3?"KEEP EXT IS ON":"KEEP EXT IS OFF",left+18,top+12,3,paper);
        (void)notice_text(r,n,why[i],left+18,top+42,3,orange);
        return 1;
    }
    if(p[0]!='M' || p[1]!='D' || p[2]!='L')return 0;
    if(w<400 || h<200)return 1;
    u32 chars=0;
    for(u32 i=0;i<7;i++){
        if(!((u32)(u8)p[3]>>i&1u))continue;
        if(chars)chars++;
        for(const char *s=names[i];*s;++s)chars++;
    }
    /* A long list is too wide for a portrait screen. */
    const char *many=chars*12+36<=w?0:(u8)p[3]==127u?"ALL MODELS":"SEVERAL MODELS";
    if(many)chars=(u8)p[3]==127u?10:14;
    const u32 head=(u32)(sizeof title-1)*18, scale=chars*18<=head?3:2, tail=chars*6*scale;
    const u32 box=(head>tail?head:tail)+36, x=(w-box)/2, y=h-150;
    hud_add_rect(r,n,x,y,box,72,(Ink){12,12,12,205});
    (void)notice_text(r,n,title,x+18,y+12,3,paper);
    u32 at=x+18;
    if(many){(void)notice_text(r,n,many,at,y+42,scale,orange);return 1;}
    /* most recently dropped last, as they go */
    for(u32 i=7;i--;)if((u32)(u8)p[3]>>i&1u)at=notice_text(r,n,names[i],at,y+42,scale,orange)+6*scale;
    return 1;
}
