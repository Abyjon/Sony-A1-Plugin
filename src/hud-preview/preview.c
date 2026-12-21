#include "precap_display.h"
#include <stdio.h>

int main(void) {
    const u32 times[] = {0,100,300,500,700,1000};
    if (normalize_win_ms(999) != 500) return 1;
    for (u32 m=0; m<6; ++m) {
        if (hud_mode_from_cfg(m!=0, times[m]) != m) return 2;
        if (m && next_win_ms(times[m]) != times[m==5 ? 1 : m+1]) return 3;
        struct hud_rect_spec a[HUD_SPRITE_CAP], b[HUD_SPRITE_CAP];
        u32 n=layout(a,m,190,374);
        if (!n || n>HUD_SPRITE_CAP || n!=layout(b,m,110,510)) return 4;
        char name[64];
        snprintf(name,sizeof(name),"images/precap-%u.svg",times[m]);
        FILE *out=fopen(name,"w");
        if (!out) return 5;
        fprintf(out,"<svg xmlns='http://www.w3.org/2000/svg' width='260' height='54' viewBox='0 0 260 54'>\n");
        for (u32 i=0;i<n;++i) {
            struct hud_rect_spec r=a[i];
            if (r.x-190!=b[i].x-110 || r.y-374!=b[i].y-510) return 6;
            fprintf(out,"<rect x='%d' y='%d' width='%d' height='%d' fill='#%02x%02x%02x'/>\n",
                    r.x-190,r.y-374,r.w,r.h,r.col.r,r.col.g,r.col.b);
        }
        fputs("</svg>\n",out);
        if (fclose(out)) return 7;
        printf("%u ms: %u rectangles\n",times[m],n);
    }
    return 0;
}
