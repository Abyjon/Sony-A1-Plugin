#include "interp_core.h"
#ifdef __aarch64__
#include <arm_neon.h>
#endif
static int ab(int x){return x<0?-x:x;}
static int clip(int x,int a,int b){return x<a?a:x>b?b:x;}
static int sq(int a){return a*a;}
static int valid(Box b){
 return b.w>=5&&b.h>=5&&b.w<=300&&b.h<=202&&b.x>=2&&b.x<318&&b.y>=2&&b.y<211;
}
static int near(Box a,Box b){
 return ab(a.x-b.x)*5<=2*(a.w+b.w)+20&&ab(a.y-b.y)*5<=2*(a.h+b.h)+20
  &&a.w*3>=b.w&&b.w*3>=a.w&&a.h*3>=b.h&&b.h*3>=a.h;
}
/* sample on a fixed 8 by 8 lattice */
static int patch(const U*f,Box b,int *v,int *hist){
 int sum=0,s2=0,xs[8];
 if(hist)for(int i=0;i<16;i++)hist[i]=0;
 for(int i=0;i<8;i++)xs[i]=clip(b.x+((2*i-7)*b.w>>4),0,319);
 for(int j=0;j<8;j++){
  const U*p=f+640*clip(b.y+((2*j-7)*b.h>>4),0,212);
  for(int i=0;i<8;i++){
   int x=xs[i],l=p[2*x+1];
   v[8*j+i]=l;sum+=l;s2+=l*l;
   if(hist){int k=2*(x&~1);hist[4*(p[k]>>6)+(p[k+2]>>6)]++;}
  }
 }
 return s2*64-sum*sum;
}
static int root64(uint64_t n){
 uint64_t a=0;
 for(uint64_t b=1ull<<26;b;b>>=1){uint64_t t=a|b;if(t*t<=n)a=t;}
 return (int)a;
}
static void learn(Track*t,const U*f){
 t->refvar=patch(f,t->b,t->ref,t->hist);
 int s=0;for(int i=0;i<64;i++)s+=t->ref[i];
 for(int i=0;i<64;i++)t->ref[i]=t->ref[i]*64-s;
}
static int sim(Track*t,const U*f,Box b,int color){
 int h[16],v[64],dot=0,var=patch(f,b,v,color?h:0);
 if(var<16384||t->refvar<16384)return -1000;
 for(int i=0;i<64;i++)dot+=t->ref[i]*v[i];
 int n=(int)((int64_t)dot*1000/root64((uint64_t)var*t->refvar));
 if(!color)return n;
 int z=0;for(int i=0;i<16;i++)z+=ab(h[i]-t->hist[i]);
 return (4*n+1000-15*z)/5;
}
static int ncc(Track*t,const U*f,Box*out){
 Box b=t->b,best=b;b.x+=t->vx;b.y+=t->vy;
 int score=-2000,scores[81],z=0;
 for(int y=-12;y<=12;y+=3)for(int x=-12;x<=12;x+=3){
  Box q=b;q.x+=x;q.y+=y;
  int s=sim(t,f,q,1)-3*(ab(x)+ab(y));scores[z++]=s;
  if(s>score){best=q;score=s;}
 }
 int rival=0;z=0;
 for(int y=-12;y<=12;y+=3)for(int x=-12;x<=12;x+=3){
  if(sq(b.x+x-best.x)+sq(b.y+y-best.y)>36&&scores[z]>rival)rival=scores[z];
  z++;
 }
 b=best;
 for(int y=-2;y<=2;y++)for(int x=-2;x<=2;x++){
  Box q=b;q.x+=x;q.y+=y;
  int s=sim(t,f,q,1);
  if(s>score){score=s;best=q;}
 }
 b=best;
 for(int j=-1;j<=1;j+=2){
  Box q=b;q.w+=(b.w*j)/12;q.h+=(b.h*j)/12;
  int s=sim(t,f,q,1)-18;
  if(s>score){score=s;best=q;}
 }
 t->margin=score-rival;*out=best;
 return (score<410||score*100<rival*106)?0:score;
}
API int bytes_fast(void){return sizeof(Track);}
API int seed(Track*t,const U*f,const Box*b,int e,int seq,int us,int mode){
 if(!e||!valid(*b)||mode!=2||us<0||seq<0)return 0;
 for(unsigned i=0;i<sizeof(*t);i++)((U*)t)[i]=0;
 t->b=*b;t->q=1000;t->seq=seq;t->us=us;t->epoch=e;t->mode=mode;t->used=-1;learn(t,f);
 return 1;
}
API int step(Track*t,const U*a,const U*b,int seq,int us){
 if(!t->epoch||seq<=t->seq||seq-t->seq!=1||us<=t->us||us-t->us>50000||t->miss>7){t->epoch=0;t->q=0;return -1;}
 Box old=t->b,next=old;
 if(t->mode!=2 || !b)return -1;
 (void)a;
 int q=ncc(t,b,&next);
 if(q<250||!valid(next)){
  t->miss++;next=old;
  if(t->miss<=4){next.x+=t->vx;next.y+=t->vy;}
  if(!valid(next))next=old;
  q=0;
 }else{
  t->miss=0;t->vx=clip(next.x-old.x,-20,20);t->vy=clip(next.y-old.y,-18,18);
 }
 Move*m=&t->ring[t->seq&63];
 *m=(Move){t->seq,t->us,t->epoch,q,next.x-old.x,next.y-old.y,next.w-old.w,next.h-old.h,old};
 t->b=next;t->seq=seq;t->us=us;t->q=q;
 return q;
}
/* Single writer. -1 stale, -2 broken chain, -3 association conflict. */
API int correct(Track*t,const U*f,const Box*b,int epoch,int seq,int us,int warp,Box*out){
 if(!epoch||epoch!=t->epoch||seq<0||seq>=t->seq||t->seq-seq>63||us<0||us>=t->us||t->us-us>680000||!valid(*b))return -1;
 if(seq<=t->used)return -1;
 Box a=*b;int last=us;
 for(int i=seq;i<t->seq;i++){
  Move*m=&t->ring[i&63];
  if(m->epoch!=epoch||m->seq!=i||m->q<250||(i==seq?m->us!=us:m->us<=last))return -2;
  if(i==seq&&!near(a,m->src))return -3;
  last=m->us;
  if(warp){a.x+=m->dx;a.y+=m->dy;a.w+=m->dw;a.h+=m->dh;}
 }
 *out=a;
 if(!valid(a)||!near(a,t->b))return -3;
 int k=t->q>=650?1:2;
 Box q={(a.x*k+t->b.x*(4-k)+2)/4,(a.y*k+t->b.y*(4-k)+2)/4,
        (a.w*k+t->b.w*(4-k)+2)/4,(a.h*k+t->b.h*(4-k)+2)/4};
 if(t->mode==2&&sim(t,f,q,1)<400)return -3;
 /* Preview until the host independently confirms this projected template.
    A successful host snap reseeds on the current image. */
 if(warp==NCC_PREVIEW){*out=q;return 1;}
 t->b=q;t->used=seq;learn(t,f);
 return 1;
}

