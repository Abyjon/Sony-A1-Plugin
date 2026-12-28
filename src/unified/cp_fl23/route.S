.syntax unified
.cpu cortex-a9
.thumb
.section .stubs,"ax",%progbits
.macro begin name
.balign 4
.global \name
.type \name,%function
.thumb_func
\name:
.endm

/* Preserve all scratch registers and incoming condition flags. */
.macro save_state
 push {r0-r5,r12,lr}
 mrs r4,apsr
.endm
.macro finish reg, label
 str r0,[sp,#\reg]
 msr apsr_nzcvq,r4
 pop {r0-r5,r12,lr}
 b.w \label
.endm

begin fl_cc_read
 adds r1,r0,r6
 ldrb r1,[r1,r2]
 save_state
 mov r0,r6
 movs r2,#0
 bl fl_bank
 finish 4, cc_next

begin fl_mt_read
 movw r2,#0xd2e4
 movt r2,#0x12a
 add r2,r3
 ldrb.w r5,[r2,#0x196]
 save_state
 mov r0,r3
 mov r1,r5
 movs r2,#0
 bl fl_bank
 finish 20, mt_next

begin fl_wb_read
 ldrh.w r3,[r2,#0x632]
 save_state
 mov r0,r3
 mov r1,r8
 mov r2,lr
 ldr r3,[sp,#68]
 bl fl_knot
 finish 12, wb_next
