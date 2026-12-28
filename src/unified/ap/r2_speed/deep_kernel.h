/* Research format. Offline interleave neighbouring IC bytes within each OC8 block.
   4 spatial lanes, 16 outputs, 16 int32 vector accumulators. */
typedef struct {Acc lo,hi;} Row;
static __attribute__((always_inline)) inline void kernel8(Row*r,const i8**x,const i8*w,int ic){
 u64 off=0;
 __asm__ volatile(
 "1:\n"
 "ldr d10,[%[a0],%18]\n"
 "ldr d11,[%[a1],%18]\n"
 "ldr d12,[%[a2],%18]\n"
 "ldr d13,[%[a3],%18]\n"
 "ldp q0,q1,[%16,#0]\n"
 "ldp q2,q3,[%16,#32]\n"
 "dup v4.8h,v10.h[0]\n"
 "dup v5.8h,v10.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %0.4s,v6.8h\n"
 "sadalp %1.4s,v7.8h\n"
 "sadalp %2.4s,v8.8h\n"
 "sadalp %3.4s,v9.8h\n"
 "dup v4.8h,v11.h[0]\n"
 "dup v5.8h,v11.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %4.4s,v6.8h\n"
 "sadalp %5.4s,v7.8h\n"
 "sadalp %6.4s,v8.8h\n"
 "sadalp %7.4s,v9.8h\n"
 "dup v4.8h,v12.h[0]\n"
 "dup v5.8h,v12.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %8.4s,v6.8h\n"
 "sadalp %9.4s,v7.8h\n"
 "sadalp %10.4s,v8.8h\n"
 "sadalp %11.4s,v9.8h\n"
 "dup v4.8h,v13.h[0]\n"
 "dup v5.8h,v13.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %12.4s,v6.8h\n"
 "sadalp %13.4s,v7.8h\n"
 "sadalp %14.4s,v8.8h\n"
 "sadalp %15.4s,v9.8h\n"
 "ldp q0,q1,[%16,#64]\n"
 "ldp q2,q3,[%16,#96]\n"
 "dup v4.8h,v10.h[2]\n"
 "dup v5.8h,v10.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %0.4s,v6.8h\n"
 "sadalp %1.4s,v7.8h\n"
 "sadalp %2.4s,v8.8h\n"
 "sadalp %3.4s,v9.8h\n"
 "dup v4.8h,v11.h[2]\n"
 "dup v5.8h,v11.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %4.4s,v6.8h\n"
 "sadalp %5.4s,v7.8h\n"
 "sadalp %6.4s,v8.8h\n"
 "sadalp %7.4s,v9.8h\n"
 "dup v4.8h,v12.h[2]\n"
 "dup v5.8h,v12.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %8.4s,v6.8h\n"
 "sadalp %9.4s,v7.8h\n"
 "sadalp %10.4s,v8.8h\n"
 "sadalp %11.4s,v9.8h\n"
 "dup v4.8h,v13.h[2]\n"
 "dup v5.8h,v13.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %12.4s,v6.8h\n"
 "sadalp %13.4s,v7.8h\n"
 "sadalp %14.4s,v8.8h\n"
 "sadalp %15.4s,v9.8h\n"
 "add %18,%18,#8\n"
 "add %16,%16,#128\n"
 "subs %w17,%w17,#8\n"
 "b.ne 1b\n"
 :"+&w"(r[0].lo.a),"+&w"(r[0].lo.b),"+&w"(r[0].hi.a),"+&w"(r[0].hi.b),"+&w"(r[1].lo.a),"+&w"(r[1].lo.b),"+&w"(r[1].hi.a),"+&w"(r[1].hi.b),"+&w"(r[2].lo.a),"+&w"(r[2].lo.b),"+&w"(r[2].hi.a),"+&w"(r[2].hi.b),"+&w"(r[3].lo.a),"+&w"(r[3].lo.b),"+&w"(r[3].hi.a),"+&w"(r[3].hi.b),"+&r"(w),"+&r"(ic),"+&r"(off)
 :[a0]"r"(x[0]),[a1]"r"(x[1]),[a2]"r"(x[2]),[a3]"r"(x[3])
 :"memory","cc","v0","v1","v2","v3","v4","v5","v6","v7","v8","v9","v10","v11","v12","v13");
}
static __attribute__((always_inline)) inline void kernelRows(Row*r,const i8**x,const i8*w,int ic){
 u64 off=0;
 const i8 *second=w+6*ic*16;
 __asm__ volatile(
 "1:\n"
 "ldr d10,[%[a0],%18]\n"
 "ldr d11,[%[a1],%18]\n"
 "ldr d12,[%[a2],%18]\n"
 "ldr d13,[%[a3],%18]\n"
 "ldr d14,[%[a4],%18]\n"
 "ldr d15,[%[a5],%18]\n"
 "ldp q0,q1,[%16,#0]\n"
 "ldp q2,q3,[%16,#32]\n"
 "dup v4.8h,v10.h[0]\n"
 "dup v5.8h,v10.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %0.4s,v6.8h\n"
 "sadalp %1.4s,v7.8h\n"
 "sadalp %2.4s,v8.8h\n"
 "sadalp %3.4s,v9.8h\n"
 "dup v4.8h,v11.h[0]\n"
 "dup v5.8h,v11.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %4.4s,v6.8h\n"
 "sadalp %5.4s,v7.8h\n"
 "sadalp %6.4s,v8.8h\n"
 "sadalp %7.4s,v9.8h\n"
 "dup v4.8h,v12.h[0]\n"
 "dup v5.8h,v12.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %8.4s,v6.8h\n"
 "sadalp %9.4s,v7.8h\n"
 "sadalp %10.4s,v8.8h\n"
 "sadalp %11.4s,v9.8h\n"
 "dup v4.8h,v13.h[0]\n"
 "dup v5.8h,v13.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %12.4s,v6.8h\n"
 "sadalp %13.4s,v7.8h\n"
 "sadalp %14.4s,v8.8h\n"
 "sadalp %15.4s,v9.8h\n"
 "ldp q0,q1,[%16,#64]\n"
 "ldp q2,q3,[%16,#96]\n"
 "dup v4.8h,v10.h[2]\n"
 "dup v5.8h,v10.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %0.4s,v6.8h\n"
 "sadalp %1.4s,v7.8h\n"
 "sadalp %2.4s,v8.8h\n"
 "sadalp %3.4s,v9.8h\n"
 "dup v4.8h,v11.h[2]\n"
 "dup v5.8h,v11.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %4.4s,v6.8h\n"
 "sadalp %5.4s,v7.8h\n"
 "sadalp %6.4s,v8.8h\n"
 "sadalp %7.4s,v9.8h\n"
 "dup v4.8h,v12.h[2]\n"
 "dup v5.8h,v12.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %8.4s,v6.8h\n"
 "sadalp %9.4s,v7.8h\n"
 "sadalp %10.4s,v8.8h\n"
 "sadalp %11.4s,v9.8h\n"
 "dup v4.8h,v13.h[2]\n"
 "dup v5.8h,v13.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %12.4s,v6.8h\n"
 "sadalp %13.4s,v7.8h\n"
 "sadalp %14.4s,v8.8h\n"
 "sadalp %15.4s,v9.8h\n"
 "ldp q0,q1,[%19,#0]\n"
 "ldp q2,q3,[%19,#32]\n"
 "dup v4.8h,v12.h[0]\n"
 "dup v5.8h,v12.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %0.4s,v6.8h\n"
 "sadalp %1.4s,v7.8h\n"
 "sadalp %2.4s,v8.8h\n"
 "sadalp %3.4s,v9.8h\n"
 "dup v4.8h,v13.h[0]\n"
 "dup v5.8h,v13.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %4.4s,v6.8h\n"
 "sadalp %5.4s,v7.8h\n"
 "sadalp %6.4s,v8.8h\n"
 "sadalp %7.4s,v9.8h\n"
 "dup v4.8h,v14.h[0]\n"
 "dup v5.8h,v14.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %8.4s,v6.8h\n"
 "sadalp %9.4s,v7.8h\n"
 "sadalp %10.4s,v8.8h\n"
 "sadalp %11.4s,v9.8h\n"
 "dup v4.8h,v15.h[0]\n"
 "dup v5.8h,v15.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %12.4s,v6.8h\n"
 "sadalp %13.4s,v7.8h\n"
 "sadalp %14.4s,v8.8h\n"
 "sadalp %15.4s,v9.8h\n"
 "ldp q0,q1,[%19,#64]\n"
 "ldp q2,q3,[%19,#96]\n"
 "dup v4.8h,v12.h[2]\n"
 "dup v5.8h,v12.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %0.4s,v6.8h\n"
 "sadalp %1.4s,v7.8h\n"
 "sadalp %2.4s,v8.8h\n"
 "sadalp %3.4s,v9.8h\n"
 "dup v4.8h,v13.h[2]\n"
 "dup v5.8h,v13.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %4.4s,v6.8h\n"
 "sadalp %5.4s,v7.8h\n"
 "sadalp %6.4s,v8.8h\n"
 "sadalp %7.4s,v9.8h\n"
 "dup v4.8h,v14.h[2]\n"
 "dup v5.8h,v14.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %8.4s,v6.8h\n"
 "sadalp %9.4s,v7.8h\n"
 "sadalp %10.4s,v8.8h\n"
 "sadalp %11.4s,v9.8h\n"
 "dup v4.8h,v15.h[2]\n"
 "dup v5.8h,v15.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %12.4s,v6.8h\n"
 "sadalp %13.4s,v7.8h\n"
 "sadalp %14.4s,v8.8h\n"
 "sadalp %15.4s,v9.8h\n"
 "add %19,%19,#128\n"
 "add %18,%18,#8\n"
 "add %16,%16,#128\n"
 "subs %w17,%w17,#8\n"
 "b.ne 1b\n"
 :"+&w"(r[0].lo.a),"+&w"(r[0].lo.b),"+&w"(r[0].hi.a),"+&w"(r[0].hi.b),"+&w"(r[1].lo.a),"+&w"(r[1].lo.b),"+&w"(r[1].hi.a),"+&w"(r[1].hi.b),"+&w"(r[2].lo.a),"+&w"(r[2].lo.b),"+&w"(r[2].hi.a),"+&w"(r[2].hi.b),"+&w"(r[3].lo.a),"+&w"(r[3].lo.b),"+&w"(r[3].hi.a),"+&w"(r[3].hi.b),"+&r"(w),"+&r"(ic),"+&r"(off),"+&r"(second)
 :[a0]"r"(x[0]),[a1]"r"(x[1]),[a2]"r"(x[2]),[a3]"r"(x[3]),[a4]"r"(x[4]),[a5]"r"(x[5])
 :"memory","cc","v0","v1","v2","v3","v4","v5","v6","v7","v8","v9","v10","v11","v12","v13","v14","v15");
}
static inline int8x8_t narrow8(Acc a,const int*b,const int*m){
 return vqmovn_s16(vcombine_s16(vqmovn_s32(scale4(a.a,b,m)),vqmovn_s32(scale4(a.b,b+4,m+4))));
}
static inline void emit16(Row a,const int*b,const int*m,i8*o,const i8*lut,int mode){
 int8x16_t v=vcombine_s8(narrow8(a.lo,b,m),narrow8(a.hi,b+8,m+8));
 if(mode==1){
  uint8x16_t idx=veorq_u8(vreinterpretq_u8_s8(v),vdupq_n_u8(128));
  v=vqtbl4q_s8(vld1q_s8_x4(lut),idx);
  for(int i=64;i<256;i+=64){
   idx=vsubq_u8(idx,vdupq_n_u8(64));
   v=vqtbx4q_s8(v,vld1q_s8_x4(lut+i),idx);
  }
 }else if(mode==2)v=vmaxq_s8(v,vdupq_n_s8(0));
 vst1q_s8(o,v);
}
static inline const i8* tap(const i8*a,int y,int x,int ih,int iw,int ic,const i8*z){
 return (unsigned)y<(unsigned)ih&&(unsigned)x<(unsigned)iw?a+(y*iw+x)*ic:z;
}
static inline void direct2(Row*r,const i8*a,int y,int x,int ih,int iw,int ic,const i8*w,const i8*z){
 // Vertical 2x2 stride-2. The middle row supplies both ky=0 and ky=2.
 for(int dx=-1;dx<=1;dx++){
  const i8* p[6];
  for(int t=0;t<6;t++)p[t]=tap(a,y-1+2*(t/2),x+dx+2*(t%2),ih,iw,ic,z);
  const i8*q=w+(dx+1)*ic*16;
  kernelRows(r,p,q,ic);
  for(int t=0;t<4;t++)p[t]=tap(a,y+2*(t/2),x+dx+2*(t%2),ih,iw,ic,z);
  kernel8(r,p,q+3*ic*16,ic);
 }
}
/* Offline, additional RT810 fast paths. This file and pair_kernel.h require
   pair_profile.h at the sole-owner layout boundary. No per-model metadata. */

static inline int16x8_t rescale8_exact(int8x8_t x,int m){
    /* QRDMULH(a,b) = floor((a*b + 2^30)/2^31) when not saturated.
       a = x*256, b = m*8. The caller limits |m| to 2^23, so the
       intermediate after rounding is in [-1024,1024]. */
    int16x8_t y=vmovl_s8(x);
    int32x4_t lo=vqrdmulhq_n_s32(vshll_n_s16(vget_low_s16(y),8),m*8);
    int32x4_t hi=vqrdmulhq_n_s32(vshll_high_n_s16(y,8),m*8);
    return vcombine_s16(vmovn_s32(lo),vmovn_s32(hi));
}
static inline void move16(i8*out,const i8*in,int count,int m){
    if(m==(1<<20)){
        for(int t=0;t<count;t+=16)vst1q_s8(out+t,vld1q_s8(in+t));
    }else{
        for(int t=0;t<count;t+=16){
            int8x16_t x=vld1q_s8(in+t);
            int16x8_t lo=rescale8_exact(vget_low_s8(x),m),hi=rescale8_exact(vget_high_s8(x),m);
            vst1q_s8(out+t,vcombine_s8(vqmovn_s16(lo),vqmovn_s16(hi)));
        }
    }
}
static inline int m_ok(int m){return m>=-(1<<23)&&m<=(1<<23);}
static __attribute__((noinline)) int transfer_fast(const A1S_Job*j,int idx,int tid,int threads){
    const u32*d=GRAPH(j)[idx],*src=GRAPH(j)[d[1]];
    int c=d[5],pitch=src[5],op=d[0];
    const i8*a=j->arena+src[13],*b=j->arena+GRAPH(j)[d[2]][13];
    i8*o=j->arena+d[13];
    int total=d[3]*d[4],tiles=(total+3)/4;
    int lo=4*(tiles*tid/threads),hi=min2(total,4*(tiles*(tid+1)/threads));
    if((c&15)||c<=0||pitch<=0)return 0;
    if(op==7){
        if(d[7]+c>(u32)pitch)return 0;
        for(int p=lo;p<hi;p++)move16(o+p*c,a+p*pitch+d[7],c,1<<20);
        return 1;
    }
    const int*m=(const int*)(j->model+d[12]);
    int m0=m[0],m1=m[1];
    if(!m_ok(m0)||!m_ok(m1))return 0;
    if(op==4){
        if((pitch&15)||pitch>=c||(int)GRAPH(j)[d[2]][5]!=c-pitch)return 0;
        for(int p=lo;p<hi;p++){
            move16(o+p*c,a+p*pitch,pitch,m0);
            move16(o+p*c+pitch,b+p*(c-pitch),c-pitch,m1);
        }
        return 1;
    }
    if(op==5){
        if(c!=pitch||(int)GRAPH(j)[d[2]][5]!=c)return 0;
        for(int pos=lo*c;pos<hi*c;pos+=8){
            int16x8_t x=rescale8_exact(vld1_s8(a+pos),m0);
            int16x8_t y=rescale8_exact(vld1_s8(b+pos),m1);
            vst1_s8(o+pos,vqmovn_s16(vaddq_s16(x,y)));
        }
        return 1;
    }
    return 0;
}

/* The RGB stem has K=27. Pad weights and pixels to 32, retaining the
   contiguous 3x3x3 order, and feed the same exact pair kernel. */
static __attribute__((noinline)) int rgb_fast(const A1S_Job*j,int idx,int tid,int threads){
    const u32*d=GRAPH(j)[idx],*src=GRAPH(j)[d[1]];
    int w=d[4],h=d[3],iw=src[4];
    if((w&3)||w<4||!h||iw!=2*w||src[3]!=(u32)2*h||src[5]!=3||
       d[5]!=16||d[6]!=3||d[8]!=2||d[14]!=3)return 0;
    const i8*a=j->arena+src[13],*wt=(const i8*)j->model+d[10],*lut=(const i8*)j->model+d[15];
    const int*b=(const int*)(j->model+d[11]),*m=(const int*)(j->model+d[12]);
    i8*o=j->arena+d[13];
    /* Original 3-channel weights have not been repacked in next_layout.
       Prepare a 512 B stack copy once per worker, not per output. */
    i8 wk[512] __attribute__((aligned(16)))={0};
    for(int half=0;half<2;half++){
        for(int k=0;k<27;k++)for(int oc=0;oc<8;oc++)
            wk[(k/2)*32+half*16+2*oc+(k&1)]=wt[half*216+k*8+oc];
    }
    int tiles=w*h/4,lo=tiles*tid/threads,hi=tiles*(tid+1)/threads;
    for(int t=lo;t<hi;t++){
        int p=t*4,iy=2*(p/w),ix=2*(p%w);
        i8 patch[4][32] __attribute__((aligned(16)))={{0}};
        const i8*x[4]={patch[0],patch[1],patch[2],patch[3]};
        for(int row=0;row<3;row++){
            if(row==0&&!iy)continue;
            const i8 *q=a+3*((iy+row-1)*iw+ix);
            if(ix)__builtin_memcpy(patch[0]+row*9,q-3,9);
            else __builtin_memcpy(patch[0]+row*9+3,q,6);
            __builtin_memcpy(patch[1]+row*9,q+3,9);
            __builtin_memcpy(patch[2]+row*9,q+9,9);
            __builtin_memcpy(patch[3]+row*9,q+15,9);
        }
        Row r[4]={0};
        kernel8(r,x,wk,32);
        int8x16_t v[4];
#pragma clang loop unroll(full)
        for(int l=0;l<4;l++)v[l]=vcombine_s8(narrow8(r[l].lo,b,m),narrow8(r[l].hi,b+8,m+8));
        if(d[9]){
            uint8x16_t ixv[4];int8x16x4_t table=vld1q_s8_x4(lut);
#pragma clang loop unroll(full)
            for(int l=0;l<4;l++){
                ixv[l]=veorq_u8(vreinterpretq_u8_s8(v[l]),vdupq_n_u8(128));
                v[l]=vqtbl4q_s8(table,ixv[l]);
            }
#pragma clang loop unroll(full)
            for(int offset=64;offset<256;offset+=64){
                table=vld1q_s8_x4(lut+offset);
#pragma clang loop unroll(full)
                for(int l=0;l<4;l++){
                    ixv[l]=vsubq_u8(ixv[l],vdupq_n_u8(64));
                    v[l]=vqtbx4q_s8(v[l],table,ixv[l]);
                }
            }
        }
        for(int l=0;l<4;l++)vst1q_s8(o+16*(p+l),v[l]);
    }
    return 1;
}


static __attribute__((always_inline)) inline void kernelSides(Row*r,const i8**x,const i8*w,int ic){
 u64 off=0;
 const i8 *second=w+2*ic*16;
 __asm__ volatile(
 "1:\n"
 "ldr d10,[%[a0],%18]\n"
 "ldr d11,[%[a1],%18]\n"
 "ldr d12,[%[a2],%18]\n"
 "ldr d13,[%[a3],%18]\n"
 "ldr d14,[%[a4],%18]\n"
 "ldr d15,[%[a5],%18]\n"
 "ldp q0,q1,[%16,#0]\n"
 "ldp q2,q3,[%16,#32]\n"
 "dup v4.8h,v10.h[0]\n"
 "dup v5.8h,v10.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %0.4s,v6.8h\n"
 "sadalp %1.4s,v7.8h\n"
 "sadalp %2.4s,v8.8h\n"
 "sadalp %3.4s,v9.8h\n"
 "dup v4.8h,v11.h[0]\n"
 "dup v5.8h,v11.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %4.4s,v6.8h\n"
 "sadalp %5.4s,v7.8h\n"
 "sadalp %6.4s,v8.8h\n"
 "sadalp %7.4s,v9.8h\n"
 "dup v4.8h,v12.h[0]\n"
 "dup v5.8h,v12.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %8.4s,v6.8h\n"
 "sadalp %9.4s,v7.8h\n"
 "sadalp %10.4s,v8.8h\n"
 "sadalp %11.4s,v9.8h\n"
 "dup v4.8h,v13.h[0]\n"
 "dup v5.8h,v13.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %12.4s,v6.8h\n"
 "sadalp %13.4s,v7.8h\n"
 "sadalp %14.4s,v8.8h\n"
 "sadalp %15.4s,v9.8h\n"
 "ldp q0,q1,[%16,#64]\n"
 "ldp q2,q3,[%16,#96]\n"
 "dup v4.8h,v10.h[2]\n"
 "dup v5.8h,v10.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %0.4s,v6.8h\n"
 "sadalp %1.4s,v7.8h\n"
 "sadalp %2.4s,v8.8h\n"
 "sadalp %3.4s,v9.8h\n"
 "dup v4.8h,v11.h[2]\n"
 "dup v5.8h,v11.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %4.4s,v6.8h\n"
 "sadalp %5.4s,v7.8h\n"
 "sadalp %6.4s,v8.8h\n"
 "sadalp %7.4s,v9.8h\n"
 "dup v4.8h,v12.h[2]\n"
 "dup v5.8h,v12.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %8.4s,v6.8h\n"
 "sadalp %9.4s,v7.8h\n"
 "sadalp %10.4s,v8.8h\n"
 "sadalp %11.4s,v9.8h\n"
 "dup v4.8h,v13.h[2]\n"
 "dup v5.8h,v13.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %12.4s,v6.8h\n"
 "sadalp %13.4s,v7.8h\n"
 "sadalp %14.4s,v8.8h\n"
 "sadalp %15.4s,v9.8h\n"
 "ldp q0,q1,[%19,#0]\n"
 "ldp q2,q3,[%19,#32]\n"
 "dup v4.8h,v12.h[0]\n"
 "dup v5.8h,v12.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %0.4s,v6.8h\n"
 "sadalp %1.4s,v7.8h\n"
 "sadalp %2.4s,v8.8h\n"
 "sadalp %3.4s,v9.8h\n"
 "dup v4.8h,v13.h[0]\n"
 "dup v5.8h,v13.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %4.4s,v6.8h\n"
 "sadalp %5.4s,v7.8h\n"
 "sadalp %6.4s,v8.8h\n"
 "sadalp %7.4s,v9.8h\n"
 "dup v4.8h,v14.h[0]\n"
 "dup v5.8h,v14.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %8.4s,v6.8h\n"
 "sadalp %9.4s,v7.8h\n"
 "sadalp %10.4s,v8.8h\n"
 "sadalp %11.4s,v9.8h\n"
 "dup v4.8h,v15.h[0]\n"
 "dup v5.8h,v15.h[1]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %12.4s,v6.8h\n"
 "sadalp %13.4s,v7.8h\n"
 "sadalp %14.4s,v8.8h\n"
 "sadalp %15.4s,v9.8h\n"
 "ldp q0,q1,[%19,#64]\n"
 "ldp q2,q3,[%19,#96]\n"
 "dup v4.8h,v12.h[2]\n"
 "dup v5.8h,v12.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %0.4s,v6.8h\n"
 "sadalp %1.4s,v7.8h\n"
 "sadalp %2.4s,v8.8h\n"
 "sadalp %3.4s,v9.8h\n"
 "dup v4.8h,v13.h[2]\n"
 "dup v5.8h,v13.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %4.4s,v6.8h\n"
 "sadalp %5.4s,v7.8h\n"
 "sadalp %6.4s,v8.8h\n"
 "sadalp %7.4s,v9.8h\n"
 "dup v4.8h,v14.h[2]\n"
 "dup v5.8h,v14.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %8.4s,v6.8h\n"
 "sadalp %9.4s,v7.8h\n"
 "sadalp %10.4s,v8.8h\n"
 "sadalp %11.4s,v9.8h\n"
 "dup v4.8h,v15.h[2]\n"
 "dup v5.8h,v15.h[3]\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smull v8.8h,v1.8b,v4.8b\n"
 "smull2 v9.8h,v1.16b,v4.16b\n"
 "smlal v6.8h,v2.8b,v5.8b\n"
 "smlal2 v7.8h,v2.16b,v5.16b\n"
 "smlal v8.8h,v3.8b,v5.8b\n"
 "smlal2 v9.8h,v3.16b,v5.16b\n"
 "sadalp %12.4s,v6.8h\n"
 "sadalp %13.4s,v7.8h\n"
 "sadalp %14.4s,v8.8h\n"
 "sadalp %15.4s,v9.8h\n"
 "add %19,%19,#128\n"
 "add %18,%18,#8\n"
 "add %16,%16,#128\n"
 "subs %w17,%w17,#8\n"
 "b.ne 1b\n"
 :"+&w"(r[0].lo.a),"+&w"(r[0].lo.b),"+&w"(r[0].hi.a),"+&w"(r[0].hi.b),"+&w"(r[1].lo.a),"+&w"(r[1].lo.b),"+&w"(r[1].hi.a),"+&w"(r[1].hi.b),"+&w"(r[2].lo.a),"+&w"(r[2].lo.b),"+&w"(r[2].hi.a),"+&w"(r[2].hi.b),"+&w"(r[3].lo.a),"+&w"(r[3].lo.b),"+&w"(r[3].hi.a),"+&w"(r[3].hi.b),"+&r"(w),"+&r"(ic),"+&r"(off),"+&r"(second)
 :[a0]"r"(x[0]),[a1]"r"(x[1]),[a2]"r"(x[2]),[a3]"r"(x[3]),[a4]"r"(x[4]),[a5]"r"(x[5])
 :"memory","cc","v0","v1","v2","v3","v4","v5","v6","v7","v8","v9","v10","v11","v12","v13","v14","v15");
}
/* Additional candidate. Exact boundary elision and neighbour reuse for the
   existing 3x3 stride-1 tensor shapes. Tile ownership remains disjoint. */
static inline void span4_row(Row*r,const i8*a,int y,int x,int h,int w,int ic,const i8*wt,const i8*pad){
    /* dx = -1 and +1 share two inputs, with a fixed displacement of 2 taps. */
    for(int ky=(y==0);ky<3-(y==h-1);ky++){
        const i8*b=a+((y+ky-1)*w+x)*ic;
        const i8*p[6]={x?b-ic:pad,b,b+ic,b+2*ic,b+3*ic,x+4<w?b+4*ic:pad};
        const i8*q=wt+ky*3*ic*16;
        kernelSides(r,p,q,ic);
        kernel8(r,p+1,q+ic*16,ic);
    }
}
static inline void span4_col(Row*r,const i8*a,int y,int x,int h,int w,int ic,const i8*wt,const i8*pad){
    int step=w*ic;
    for(int kx=(x==0);kx<3-(x==w-1);kx++){
        const i8*b=a+(y*w+x+kx-1)*ic;
        const i8*p[6]={y?b-step:pad,b,b+step,b+2*step,b+3*step,y+4<h?b+4*step:pad};
        const i8*q=wt+kx*ic*16;
        kernelRows(r,p,q,ic);
        kernel8(r,p+1,q+3*ic*16,ic);
    }
}

/* Low-cost 3x3 depthwise. Bounds are tested once per tap, rather than per 8
   channels. Accumulation and LUT keep the same rounding as the reference. */
static __attribute__((noinline)) int dw_fast(const A1S_Job*j,int idx,int tid,int threads){
    const u32*d=GRAPH(j)[idx],*src=GRAPH(j)[d[1]];
    int w=d[4],h=d[3],c=d[5];
    if((c&15)||!w||!h||c<=0||c>256||src[3]!=(u32)h||src[4]!=(u32)w||src[5]!=(u32)c||d[8]!=1||d[14]!=3)return 0;
    const i8*a=j->arena+src[13],*wt=(const i8*)j->model+d[10],*lut=(const i8*)j->model+d[15];
    const int*b=(const int*)(j->model+d[11]),*m=(const int*)(j->model+d[12]);
    i8*o=j->arena+d[13];
    static const i8 pad[256]={0};
    int tiles=(h*w+3)/4,lo=4*(tiles*tid/threads),hi=min2(h*w,4*(tiles*(tid+1)/threads));
    for(int p=lo;p<hi;p++){
        int y=p/w,x=p%w;
        const i8*s[9];
#pragma clang loop unroll(full)
        for(int k=0;k<9;k++) s[k]=tap(a,y+k/3-1,x+k%3-1,h,w,c,pad);
        for(int pos=0;pos<c;pos+=16){
            Row r={0};
#pragma clang loop unroll(full)
            for(int k=0;k<8;k+=2){
                int8x16_t x1=vld1q_s8(s[k]+pos),v1=vld1q_s8(wt+k*c+pos);
                int8x16_t x2=vld1q_s8(s[k+1]+pos),v2=vld1q_s8(wt+(k+1)*c+pos);
                widen(&r.lo,vmlal_s8(vmull_s8(vget_low_s8(x1),vget_low_s8(v1)),vget_low_s8(x2),vget_low_s8(v2)));
                widen(&r.hi,vmlal_high_s8(vmull_high_s8(x1,v1),x2,v2));
            }
            int8x16_t xx=vld1q_s8(s[8]+pos),v=vld1q_s8(wt+8*c+pos);
            widen(&r.lo,vmull_s8(vget_low_s8(xx),vget_low_s8(v)));
            widen(&r.hi,vmull_high_s8(xx,v));
            emit16(r,b+pos,m+pos,o+p*c+pos,lut,d[9]?1:0);
        }
    }
    return 1;
}


static __attribute__((noinline)) int grid_row(const A1S_Job*j,int idx,int tid,int threads){
 const u32*d=GRAPH(j)[idx],*src=GRAPH(j)[d[1]];
 int h=d[3],w=d[4],c=d[5],ic=d[6],groups=c/16,n=(h*w/4)*groups;
 const i8*a=j->arena+src[13],*wt=(const i8*)j->model+d[10],*lut=(const i8*)j->model+d[15];
 const int*b=(const int*)(j->model+d[11]),*m=(const int*)(j->model+d[12]);
 i8*o=j->arena+d[13];
 static const i8 pad[256]={0};
 for(int t=n*tid/threads;t<n*(tid+1)/threads;t++){
  int tile=t/groups,oc=16*(t%groups),at[4],count=4;
  const i8*q=wt+oc*ic*9;
  Row r[4]={0};
  for(int l=0;l<4;l++)at[l]=4*tile+l;
  span4_row(r,a,4*tile/w,4*tile%w,h,w,ic,q,pad);
  int8x16_t v[4];
#pragma clang loop unroll(full)
  for(int l=0;l<4;l++)v[l]=vcombine_s8(narrow8(r[l].lo,b+oc,m+oc),narrow8(r[l].hi,b+oc+8,m+oc+8));
  if(d[9]){
   uint8x16_t ix[4];int8x16x4_t table=vld1q_s8_x4(lut);
#pragma clang loop unroll(full)
   for(int l=0;l<4;l++){
    ix[l]=veorq_u8(vreinterpretq_u8_s8(v[l]),vdupq_n_u8(128));
    v[l]=vqtbl4q_s8(table,ix[l]);
   }
#pragma clang loop unroll(full)
   for(int off=64;off<256;off+=64){
    table=vld1q_s8_x4(lut+off);
#pragma clang loop unroll(full)
    for(int l=0;l<4;l++){
     ix[l]=vsubq_u8(ix[l],vdupq_n_u8(64));v[l]=vqtbx4q_s8(v[l],table,ix[l]);
    }
   }
  }
#pragma clang loop unroll(full)
  for(int l=0;l<4;l++)if(l<count)vst1q_s8(o+at[l]*c+oc,v[l]);
 }
 return 1;
}

static __attribute__((noinline)) int grid_col(const A1S_Job*j,int idx,int tid,int threads){
 const u32*d=GRAPH(j)[idx],*src=GRAPH(j)[d[1]];
 int h=d[3],w=d[4],c=d[5],ic=d[6],groups=c/16,n=(h*w/4)*groups;
 const i8*a=j->arena+src[13],*wt=(const i8*)j->model+d[10],*lut=(const i8*)j->model+d[15];
 const int*b=(const int*)(j->model+d[11]),*m=(const int*)(j->model+d[12]);
 i8*o=j->arena+d[13];
 static const i8 pad[256]={0};
 for(int t=n*tid/threads;t<n*(tid+1)/threads;t++){
  int tile=t/groups,oc=16*(t%groups),at[4],count=4;
  const i8*q=wt+oc*ic*9;
  Row r[4]={0};
  int yy=4*(tile%(h/4)),xx=tile/(h/4);
  for(int l=0;l<4;l++)at[l]=(yy+l)*w+xx;
  span4_col(r,a,yy,xx,h,w,ic,q,pad);
  int8x16_t v[4];
#pragma clang loop unroll(full)
  for(int l=0;l<4;l++)v[l]=vcombine_s8(narrow8(r[l].lo,b+oc,m+oc),narrow8(r[l].hi,b+oc+8,m+oc+8));
  if(d[9]){
   uint8x16_t ix[4];int8x16x4_t table=vld1q_s8_x4(lut);
#pragma clang loop unroll(full)
   for(int l=0;l<4;l++){
    ix[l]=veorq_u8(vreinterpretq_u8_s8(v[l]),vdupq_n_u8(128));
    v[l]=vqtbl4q_s8(table,ix[l]);
   }
#pragma clang loop unroll(full)
   for(int off=64;off<256;off+=64){
    table=vld1q_s8_x4(lut+off);
#pragma clang loop unroll(full)
    for(int l=0;l<4;l++){
     ix[l]=vsubq_u8(ix[l],vdupq_n_u8(64));v[l]=vqtbx4q_s8(v[l],table,ix[l]);
    }
   }
  }
#pragma clang loop unroll(full)
  for(int l=0;l<4;l++)if(l<count)vst1q_s8(o+at[l]*c+oc,v[l]);
 }
 return 1;
}

static int fast(const A1S_Job*j,int idx,int tid,int threads){
 const u32*d=GRAPH(j)[idx],*src=GRAPH(j)[d[1]];
 int h=d[3],w=d[4],c=d[5],ic=d[6],s=d[8],k=d[14],iw=src[4],ih=src[3];
 if(d[0]==2)return dw_fast(j,idx,tid,threads);
 if(d[0]==4||d[0]==5||d[0]==7)return transfer_fast(j,idx,tid,threads);
 if(d[0]==1&&ic==3)return rgb_fast(j,idx,tid,threads);
 if(d[0]!=1||c%16||!ic||ic%8||(k!=1&&ic>256))return 0;
 if(s==1&&k==3&&w==iw&&h==ih){
  if(!(w&3))return grid_row(j,idx,tid,threads);
  if(!(h&3))return grid_col(j,idx,tid,threads);
 }

 int groups=c/16,tiles=(h*w+3)/4,n=tiles*groups;
 const i8*a=j->arena+src[13],*wt=(const i8*)j->model+d[10],*lut=(const i8*)j->model+d[15];
 const int*b=(const int*)(j->model+d[11]),*m=(const int*)(j->model+d[12]);
 i8 *o=j->arena+d[13];
 static const i8 pad[256]={0};
 for(int t=n*tid/threads;t<n*(tid+1)/threads;t++){
  int tile=t/groups,oc=16*(t%groups),p=tile*4,count=min2(4,h*w-p);
  int at[4]={p,p+1,p+2,p+3};
  Row r[4]={0};
  const i8*q=wt+oc*ic*k*k,*x[4];
  if(k==1){
   for(int l=0;l<4;l++)x[l]=a+(l<count?at[l]:p)*src[5];
   kernel8(r,x,q,ic);
  }else if(s==2&&!((h|w)&1)){
   int y=2*(tile/(w/2)),col=2*(tile%(w/2));
   for(int l=0;l<4;l++)at[l]=(y+l/2)*w+col+l%2;
   direct2(r,a,2*y,2*col,ih,iw,ic,q,pad);
  }else{
   for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++){
    for(int l=0;l<4;l++)x[l]=l<count?tap(a,(at[l]/w)*s+dy,(at[l]%w)*s+dx,ih,iw,ic,pad):pad;
    kernel8(r,x,q,ic);q+=16*ic;
   }
  }

  int8x16_t v[4];
#pragma clang loop unroll(full)
  for(int l=0;l<4;l++)v[l]=vcombine_s8(narrow8(r[l].lo,b+oc,m+oc),narrow8(r[l].hi,b+oc+8,m+oc+8));
  if(d[9]){
   uint8x16_t ix[4];int8x16x4_t table=vld1q_s8_x4(lut);
#pragma clang loop unroll(full)
   for(int l=0;l<4;l++){
    ix[l]=veorq_u8(vreinterpretq_u8_s8(v[l]),vdupq_n_u8(128));
    v[l]=vqtbl4q_s8(table,ix[l]);
   }
#pragma clang loop unroll(full)
   for(int off=64;off<256;off+=64){
    table=vld1q_s8_x4(lut+off);
#pragma clang loop unroll(full)
    for(int l=0;l<4;l++){
     ix[l]=vsubq_u8(ix[l],vdupq_n_u8(64));v[l]=vqtbx4q_s8(v[l],table,ix[l]);
    }
   }
  }
#pragma clang loop unroll(full)
  for(int l=0;l<4;l++)if(l<count)vst1q_s8(o+at[l]*c+oc,v[l]);
 }
 return 1;
}



SAPI void a1s_activation(const int *in,const int *b,const int *m,i8*out,int mode,const i8*lut){
 Row r={{vld1q_s32(in),vld1q_s32(in+4)},{vld1q_s32(in+8),vld1q_s32(in+12)}};
 emit16(r,b,m,out,lut,mode);
}
