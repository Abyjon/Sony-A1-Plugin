.syntax unified
.thumb
.text
.global focus
.thumb_func
focus:
    /* CP VA 0x9d3110. The stock S1 winner and its per-source payload are
       separate. Feed the selected source back BEFORE payload lookup. */
    ldr r0,[r4]
    cmp r5,#17
    bne resume
    ldr r1,=0x10c000
    ldr r2,[r1]
    ldr r3,=0x31435250
    cmp r2,r3
    bne resume
    ldr r2,[r1,#16]
    cmp r2,#0
    beq bulb
    subs r2,#1
    cmp r2,#1
    bhi resume
    ldr r2,[r1,#24]
    cbz r2,resume
    ldrh r3,[r1,#28]
    cmp r3,#15
    bne resume
    /* 17 has to be the automatic, paired half press from slot 8.
       Preserve a real PC lock and independent AF-lock/AF-MF overrides. */
    ldrb.w r3,[r0,#(0x60+17*12)]
    cmp r3,#1
    bne resume
    ldrb.w r3,[r0,#(0x58+14*12)]
    cbnz r3,resume
    ldrb.w r3,[r0,#(0x58+13*12)]
    cbnz r3,resume
    /* Still pressed, in native precedence order. USER_AF 25 already
       outranks 17. The factory maps grip 24 to 18 after payload lookup. */
    movs r1,#21
    ldrb.w r3,[r0,#(0x58+21*12)]
    cbnz r3,selected
    movs r1,#24
    ldrb.w r3,[r0,#(0x58+24*12)]
    cbnz r3,selected
    movs r1,#18
    ldrb.w r3,[r0,#(0x58+18*12)]
    cbz r3,resume
selected:
    cmp r3,#1
    bne resume
    mov r5,r1
    /* Isolated receipt, read at round end. No new start/stop commands. */
    ldr r1,=0x111780
    str r5,[r1,#4]
    str r2,[r1]
    mcr p15,0,r1,c7,c10,1
    dsb sy
resume:
    mov r1,r5
    ldr pc,=0x9d3115
bulb:
    /* CP VA 0x111708 belongs to the armed timer, separate from the
       physical S2 edge counters and the pre-capture receipt. */
    ldr r1,=0x111700
    ldr r2,[r1]
    ldr r3,=0x18424c42
    cmp r2,r3
    bne resume
    ldr r2,[r1,#8]
    ldr r3,=0x53464142
    cmp r2,r3
    bne resume
    ldrb.w r2,[r0,#(0x60+17*12)]
    cmp r2,#1
    bne not_paired
    /* The AP sees S2 up before S1 necessarily disappears. Preserve the
       original physical S1 if it alone still owns the AF-S lock. */
    ldr r2,[r4,#8]
    cmp r2,#1
    bhi prior
    ldrb.w r3,[r0,#(0x58+12)]
    cmp r2,r3
    bne prior
    add.w r2,r0,#0x58
    movs r3,#0
scan:
    cmp r3,#17
    beq next
    cmp r3,#1
    beq next
    ldrb r1,[r2]
    cmp r1,#0
    bne other
next:
    adds r2,#12
    adds r3,#1
    cmp r3,#26
    blo scan
    movs r2,#0
    ldr r3,[r4,#8]
    cmp r3,#0
    beq ack
    ldr r2,=0x53464201
    b ack
prior:
    ldr r2,=0x53464202
    b ack
other:
    ldr r2,=0x53464203
    b ack
not_paired:
    ldr r2,=0x53464204
ack:
    ldr r1,=0x111700
    ldr r3,[r1,#8]
    ldr r12,=0x53464142
    cmp r3,r12
    bne resume
    str r2,[r1,#8]
    mcr p15,0,r1,c7,c10,1
    dsb sy
    ldr r3,=0x53464201
    cmp r2,r3
    bhi resume
    /* Remove only the automatic PC S1 from CP VA 0x3cfb6a. Keep the
       physical payload selected until the original release arrives. */
    movs r3,#0
    strb.w r3,[r0,#(0x58+17*12)]
    strb.w r3,[r0,#(0x60+17*12)]
    ldr r5,[r4,#8]
    b resume
    .ltorg

