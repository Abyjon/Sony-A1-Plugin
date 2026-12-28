/* 6x16 lane pairing for a 32-bit broadcast and a half-word exchange.
 * Inputs are two contiguous, unmodified OC8 panels. The output must be
 * paired ONLY with the REV32 version of six_dot. No persistent model edits. */
static inline void rev_pack16(uint8_t*dst,const uint8_t*src,unsigned n){
    const uint8x16_t first={0,8,17,25,2,10,19,27,4,12,21,29,6,14,23,31};
    const uint8x16_t second={16,24,1,9,18,26,3,11,20,28,5,13,22,30,7,15};
    for(unsigned i=0;i<n;i+=4){
        uint8x16x2_t lo=vld1q_u8_x2(src+8*i);
        uint8x16x2_t hi=vld1q_u8_x2(src+8*n+8*i);
        vst1q_u8(dst+16*i+ 0,vqtbl2q_u8(lo,first));
        vst1q_u8(dst+16*i+16,vqtbl2q_u8(hi,first));
        vst1q_u8(dst+16*i+32,vqtbl2q_u8(lo,second));
        vst1q_u8(dst+16*i+48,vqtbl2q_u8(hi,second));
    }
}
