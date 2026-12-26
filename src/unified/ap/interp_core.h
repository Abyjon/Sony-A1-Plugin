#pragma once
enum { NCC_PREVIEW=2 };
#include <stdint.h>
#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API __attribute__((visibility("hidden")))
#endif
typedef unsigned char U;
typedef struct {int x,y,w,h;} Box; /* integer centre, full width and height L1 */
typedef struct {int seq,us,epoch,q,dx,dy,dw,dh;Box src;} Move;
typedef struct {
 Box b;int vx,vy,q,miss,seq,us,epoch,mode,panx,pany,margin;
 Move ring[64];
 int ref[64],refvar,hist[16],used;

} Track;
API int bytes_fast(void);
API int seed(Track*,const U*,const Box*,int epoch,int seq,int us,int mode);
API int step(Track*,const U*prev,const U*cur,int seq,int us);
API int correct(Track*,const U*cur,const Box*,int epoch,int seq,int us,int warp,Box*projected);
