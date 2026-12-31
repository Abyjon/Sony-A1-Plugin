/* GPL-3.0. V2 R30.21 repeatable AF-C bursts. ARM32, Thumb. Never issue a shutter or lens command. */
#include <stdint.h>
typedef uint32_t U;
#define W(a) (*(volatile U *)(a))
#define B(a) (*(volatile uint8_t *)(a))
#define CT 0x119000u
#define PC 0x10c000u
#define T 0x01ad5c70u
#define TAG 0x4c335256u
__attribute__((noinline)) static void flush(U x){__asm__ volatile("mcr p15,0,%0,c7,c10,1\n dsb sy"::"r"(x):"memory");}
__attribute__((noinline)) static U lens(void){
 if(W(0x1486c2c)!=T||W(0x1486a00)!=T)return 0;
 return B(T+43)|((U)B(T+44)<<8);
}
/* One eligibility check for both stages. Don't accelerate a cancel, drain,
   frozen ring, inconsistent command or a manual focus override. */
__attribute__((noinline)) static U capture_ok(void){
 U m=W(PC+16),st=W(PC+36),ep=W(PC+24),flags=W(PC+28);
 if(W(PC)!=0x31435250||W(PC+4)!=1||W(PC+140)||W(PC+136)||W(PC+180)||
    W(0x112000)!=0x33533150||W(0x112c40)!=0x30314852||
    W(0x112cc0)!=0x46444d46||B(0x112cc9)||W(PC+52)>36)return 0;
 if(!m)return (st==0||st==3)&&!W(PC+52)&&!W(PC+92);
 if(m>2||!ep||W(PC+20)!=36||(flags&7)!=7||(flags>>16)<100||(flags>>16)>1000||
    st>3||W(PC+92)||W(PC+16)!=m||W(PC+24)!=ep)return 0;
 if(st==1||st==2)return W(PC+40)==ep&&(m==2||st==1);
 return st==0||(st==3&&!W(PC+52)&&(m==2||W(PC+40)!=ep));
}
__attribute__((naked,section(".entry"))) void entry(void){
 __asm__ volatile("ldr r3,=0x90d01b\n cmp lr,r3\n bne.w original\n mov r3,r8\n b.w decide\n .ltorg");
}
__attribute__((naked,noinline,used)) U original(volatile U *at,volatile U *dt,U step){
 __asm__ volatile("push {r4-r7,lr}\n add r7,sp,#12\n ldr pc,=0x91b591\n .ltorg");
}
__attribute__((used,noinline)) U decide(volatile U *at,volatile U *dt,U step,volatile U *p){
 U cmd=W(CT+4);
 if(dt!=(volatile U*)0x13efe7c||at!=(volatile U*)0x13efe94||
    W(CT)!=TAG||cmd!=2)
    return original(at,dt,step);
 U priority=W(0x13efe88);
 U generation=W(CT+8),before=*dt,abs=*at,id=lens();
 U ret=original(at,dt,step),stock=*dt,stockat=*at;
 U locked;
 __asm__ volatile("ldrex %0,[%1]\n cmp %0,#0\n it eq\n strexeq %0,%2,[%1]"
  :"=&r"(locked):"r"(CT+32),"r"(1u):"memory","cc");
 if(locked){__asm__ volatile("clrex":::"memory");return ret;}
 __asm__ volatile("dmb ish":::"memory");
 U time,high;
 __asm__ volatile("isb\n mrrc p15,#0,%0,%1,c14":"=r"(time),"=r"(high));
 U count=W(CT+36),granted=W(CT+40),why=0;
 U focus=W(0x1470b94),drive=0,fmt=0,raw=0,sensor=0;
 /* The OEM caller just read P+0x9b8. Keep the known sample set.
    For a new slot, verify the allocator metadata independently before
    reading any fields of P. Never follow a pointer from the free list.
    3ef452 -> 3ef538: cap 490, original base at +16, bytes at +20. */
 const U pool=0xfd451cu,stride=0x6340u;
 U off=(U)p-0x20384b20u,prior=(off<=37u*stride && off%stride==0);
 U start=W(pool+16),nslots=W(pool+4),bytes=W(pool+20),idx=(U)p-32u-start;
 U live=(start>=0x20000000u && start<0x30000000u && !(start&63) &&
          nslots && nslots<=490 && bytes>=nslots*stride &&
          (nslots==490 || bytes<(nslots+1)*stride) &&
          W(pool+12)!=~0u && idx<nslots*stride && idx%stride==0 &&
          W(pool+16)==start && W(pool+4)==nslots);
 if(!prior && !live)why|=512;
 else if(p[0x9b8/4]!=2136u)why|=512;
 else{drive=p[0x34/4];fmt=p[7];raw=p[6];sensor=p[0x674/4];}
 if(!count)W(CT+64)=time;
 U cls=W(0x1486a20);
 U caps=B(0x123cf98+52)|((U)B(0x123cf98+74)<<8);
 if(id)caps|=((U)B(T+7)<<16)|((U)B(T+10)<<24);
 if(!id||id==65535||id!=W(CT+212))why|=1;
 if(W(0xfcd068)!=1||cls!=4||(caps&65535)!=1||!(caps&0x80000)||(caps&0x02000000))why|=2;
 /* Read only. O+16 and the committed job must agree. Stock decides
    whether a non-release job needs a longer interval after we return. */
 if(focus!=3||priority>2||(!(why&512)&&(drive!=3||p[0x3ccc/4]!=priority)))why|=4;
 /* P[7] JPEG=1, RAW=2, HEIF=4. P[6] is an encoding family,
    NOT the AP RAW quality property. No RAW-only downgrade for a pair. */
 U six=(raw==1u),hasraw=(fmt==2u||fmt==3u||fmt==6u);
 U allowed=hasraw?raw<=1u:((fmt==1u||fmt==4u)&&raw==3u);
 U base=six?0xa001u:0xa201u;
 if(!(why&512)&&(!allowed||(sensor!=base&&!(sensor==base+48u&&p[0x8e8/4]==1))))why|=8;
 /* 4 or 6 periods originally selected, extended to 8 by this lens.
    Require the exact corresponding increment on BOTH native outputs. */
 if(step!=16687u || (six?before-98304u>2196u:before-65536u>1464u))why|=16;
 U add=six?33374u:66748u;
 if(stock-before!=add||stockat-abs!=add)why|=32;
 uint64_t now=((uint64_t)high<<32)|time;
 U streak=W(CT+44);
 U mode=W(PC+16),epoch=W(PC+24);
 uint64_t last=((uint64_t)W(CT+120)<<32)|W(CT+116);

 // Never carry qualification across a long pause, new hold epoch, or invalid sample.
 U gap=count&&now-last>=500000ull;
 if(W(CT+8)!=W(CT+108)||gap||(mode<=1u&&(W(CT+124)!=mode||(mode&&W(CT+104)!=epoch)))){streak=0;}
 if(streak&&(W(CT+48)!=id||W(CT+52)!=caps))why|=64;
 if(W(CT+8)!=generation||!capture_ok()||W(CT+4)!=cmd||W(CT)!=TAG||*dt!=stock||*at!=stockat||lens()!=id)why|=128;
 if(W(0x13f0d48)!=0x13efe78u||B(0x13efe84)!=0u)why|=128;
 W(CT+116)=time;W(CT+120)=high;W(CT+104)=epoch;W(CT+124)=mode;
 /* Old 40-word prefix-only auxiliary log silently lost late stalls.
    Log bounded adjacent-call intervals. These diagnostics never authorize changes. */
 U counter=W(0x147c92c),checks=W(CT+16),kept=W(CT+24);
 if(count&&!gap && now-last>74000ull){
    U total=W(CT+200),dst=CT+224+(total&15)*8;
    U delta=counter-W(CT+192);
    U flags=(checks!=W(CT+196))|((kept!=W(CT+204))<<1)|((W(CT+72)!=0)<<2);
    W(dst)=((count+1)&0x1fffffff)|((delta<7?delta:7)<<29);
    W(dst+4)=(U)(now-last)|(flags<<19)|(511u<<23);
    flush(dst);
    W(CT+200)=total+1;
 }
 W(CT+192)=counter;W(CT+196)=checks;W(CT+204)=kept;

 W(CT+72)=why?1:0;
 W(CT+108)=generation;
 if(why)W(CT+44)=0;
 else{
    if(W(0x13efe88)!=priority||W(0x1470b94)!=3||lens()!=id||W(CT+212)!=id||W(CT+4)!=2||W(PC+16)!=mode||W(PC+24)!=epoch||!capture_ok()||*dt!=stock||*at!=stockat){why|=128;W(CT+72)=1;W(CT+44)=0;}
    else{*dt=before;*at=abs;W(CT+40)=++granted;W(CT+44)=streak+1;W(CT+48)=id;W(CT+52)=caps;}
   
 }
 
 volatile U *r=(volatile U*)(CT+128);
 r[0]=0;r[1]=cmd;r[2]=time;r[3]=high;r[4]=why;r[5]=id;r[6]=caps;
 r[7]=(focus&255)|((priority&255)<<8)|((drive&255)<<16)|((cls&255)<<24);
 r[8]=(fmt&255)|((raw&255)<<8)|(sensor<<16);


 
 if(!why){
    if((sensor&0xfdffu)==0xa031u)W(CT+216)++;
    W(CT+220)|=1u<<priority;
 }
 flush(CT+192);
 W(CT+112)|=why;
 if(!prior){W(CT+76)++;W(CT+80)+=!why;}
 if(why&512){W(CT+68)=(U)p;W(CT+368)++;}

 if(count&&!gap){
   U dt0=(U)(now-last);
   if(dt0>=60000&&dt0<=74000)W(CT+96)++;
   else if(dt0>=90000&&dt0<=110000)W(CT+100)++;
   else if(dt0>=120000&&dt0<=150000)W(CT+376)++;
   else if(dt0>=150001)W(CT+380)++;
 }
 flush(CT+352);
 
 /* Preserve early history even after a long shutter hold (44 entries; CT+736..767 reserved for R17 retry16 snapshot). */
 if(count<44){
   U dst=CT+384+count*8;
   W(dst)=time;
   W(dst+4)=(before&0xfffff)|(r[4]<<20)|((U)(step!=16687u)<<30)|((before>0xfffffu)?0x80000000u:0);
   flush(dst);
 }
 W(CT+12)=*at;
 if(mode==1){W(CT+88)++;if(!r[4])W(CT+92)++;}
 r[9]=step;r[10]=before;r[11]=stock;r[12]=*dt;r[13]=*at;r[14]=granted;r[15]=count+1;
 __asm__ volatile("dmb ish":::"memory");
 r[0]=count+1;W(CT+36)=count+1;
 flush((U)r);flush((U)r+32);
 flush(CT);flush(CT+96);flush(CT+64);__asm__ volatile("dmb ish":::"memory");W(CT+32)=0;flush(CT+32);return ret;
}

__attribute__((noinline)) static U same_capture(U p,U n){
 U m0=W(CT+124),m1=W(PC+16);
 return W(0x1470b94)==3 && W(0x13efe88)==p && lens()==W(CT+148) &&
    W(CT+148)==W(CT+212) && capture_ok() && W(PC+24)==W(CT+104) &&
    (m1==m0||(m0==1u&&m1==2u)) && W(CT+4)==2 && !W(CT+32) && W(CT+36)==n;
}
/* Second stage. ILCE-1 4.00 only.
   No changes to lens messages, motion tables, or global scheduling state.
   Return the original operand unless a bounded extension is pending.
   The second deadline and the OEM decision on subsequent iterations stay live. */
static __attribute__((noinline)) U interval_ok(U dt){
 return (B(CT+161)==1u)?dt-98304u<=2196u:dt-65536u<=1464u;
}
#define L11 0x147c90cu
__attribute__((naked,used,section(".stub_ftdmf_r11"))) void gate11(void){
 __asm__ volatile(
   "push.w {r0-r3,r12,lr}\n"
   "mov r0,r4\n mov r1,r6\n mov r2,r9\n mov r3,r11\n"
   "bl threshold11\n mov r1,r0\n str r1,[sp,#4]\n"
   "pop.w {r0-r3,r12,lr}\n ldr pc,=0x97ca4d\n .ltorg");
}
__attribute__((used,noinline)) U threshold11(U obj,U candidate,U gate,U floor){
 U normal=gate-2000u;
 if(obj!=L11||W(CT)!=TAG||W(CT+4)!=2||W(CT+32))return normal;
 __asm__ volatile("dmb ish":::"memory");
 U n=W(CT+36),gen=W(CT+8),prio=B(CT+157);
 if(gen!=W(CT+108)||!n||W(CT+128)!=n||W(CT+144)||!W(CT+40)||
    W(CT+72)||W(CT+12)!=candidate||W(CT+180)!=candidate||
    W(CT+164)!=16687||W(CT+176)!=W(CT+168)||
    !interval_ok(W(CT+176)))return normal;
 U c=W(obj+32);
 if(W(obj+24+(((c-1)&1)<<2))!=candidate||W(obj+80)!=2136||W(obj+84)!=2048||
    W(0x1470b84)!=33366||W(0x1470b88)!=4270933)return normal;
 U cost=W(obj+48),cost2=W(obj+52);
 U delay=normal-candidate;
 U time,high;
 __asm__ volatile("isb\n mrrc p15,#0,%0,%1,c14":"=r"(time),"=r"(high));
 uint64_t now=((uint64_t)high<<32)|time;
 if(now-(((uint64_t)W(CT+120)<<32)|W(CT+116))>=100000ull||

    !W(CT+148)||
    W(0x1486a20)!=4||B(0x123cf98+52)!=1||B(0x123cf98+74)||
    !(B(T+7)&8)||(B(T+10)&2)||prio>2||
    !same_capture(prio,n)||W(obj+32)!=c)
    return normal;
 U reason=0;
 if(cost>25||cost2>25)reason|=1;
 if(!delay||delay>66748u||(prio==1&&delay<=16687u))reason|=2;
 if((int32_t)(floor+16000u-candidate)>0)reason|=4;
 if(W(0x13efe88)!=prio||W(CT+4)!=2||W(CT+32)||W(CT+36)!=n||W(CT+12)!=candidate||W(CT+8)!=gen||W(CT+108)!=gen||W(obj+32)!=c) return normal;
 W(CT+16)++;W(CT+20)|=reason;
 if(reason&1){W(CT+60)++;flush(CT+32);}
 if(reason&4){W(CT+56)++;flush(CT+32);}
 if(reason&2){
  volatile U *ct=(volatile U*)CT;
  ct[7]++;
  ct[184]=delay;
  if(delay&&(!ct[185]||delay<ct[185]))ct[185]=delay;
  if(delay>ct[186])ct[186]=delay;
  U sh=!delay?0u:(delay<=16687u)?8u:(delay<=100122u)?16u:24u;
  if(((ct[187]>>sh)&255u)<255u)ct[187]+=1u<<sh;
  ct[188]=prio|(reason<<8)|((cost&255u)<<16)|(cost2<<24);
  ct[189]=(U)((int32_t)(candidate-floor));
  flush(CT+736);
 }
 if(!reason)W(CT+24)++;

 flush(CT);
 return reason?normal:candidate;
}

/* R19. Only the exact two-step fallback in the non-release timing
   lookup is eligible. Check the actual quotient at the epilogue.
   OEM release flag and AF prediction slots remain untouched. */
__attribute__((naked,used,section(".stub_ftdmf_af16"))) void check16(void){
 __asm__ volatile(
 "push.w {r0-r3,r12,lr}\n"
 "ldr r0,[r7,#4]\n ldr r2,=0x90d057\n cmp r0,r2\n bne 1f\n"
 "cmp r1,#2\n bne 1f\n mov r0,r5\n mov r1,r6\n mov r2,r4\n bl retry16\n"
 "1: pop.w {r0-r3,r12,lr}\n ldr r8,[sp],#4\n ldr pc,=0x90b551\n .ltorg");
}
__attribute__((used,noinline)) static void retry16(volatile U *at,volatile U *dt,U step){
 volatile U *ct=(volatile U*)CT;
 if(at!=(volatile U*)0x13efe94||dt!=(volatile U*)0x13efe7c||step!=16687||
    ct[0]!=TAG||ct[1]!=2||ct[8]||ct[36]||ct[18])return;
 U p=B(CT+157),x=ct[45],d=ct[44],n=ct[9];
 if((p&~2u)||!n||ct[32]!=n||*dt-33374u!=d||*at-33374u!=x)return;
 ct[55]+=8;flush(CT+192);
 /* +220 counts two-step fallback. +84 counts prior long movement (cost>25).
    CT+760..767 records cumulative retry16 reject mask and reject count. */
 U c1=W(L11+48),c2=W(L11+52),rej=0;
 if(!interval_ok(d)||ct[42]!=d||ct[41]!=16687u||
    W(0x1470b84)!=33366u||W(0x1470b88)!=4270933u)rej|=4u;
 if(c1>25u||c2>25u){ct[21]++;flush(CT+64);rej|=2u;}
 if(!rej && (!same_capture(p,n)||ct[2]!=ct[27]||ct[3]!=x||
    *dt-33374u!=d||*at-33374u!=x))rej|=16u;
 ct[190]|=rej;
 if(rej)ct[191]++;
 flush(CT+736);
 if(!rej){*dt=d;*at=x;ct[5]+=8;}
 flush(CT);
}
