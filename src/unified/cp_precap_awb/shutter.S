.syntax unified
.thumb
.text
.global shutter
.thumb_func
shutter:
    /* ILCE-1 4.00 CP VA 0x3cfc80. After stock S2 notification and state update.
       Only own a matching physical DOWN/UP pair. No S1, remote or AF events. */
    cmp r6,#1
    beq 1f
    cmp r6,#7
    bne stock
1:  ldr r1,=0x111740
    movs r2,#1
    lsls r2,r6
    ldr r3,[r1,#4]
    cmp r0,#1
    bne up
    tst r3,r2
    bne done
    /* Group 1/slot 1, group 7/slot 13 */
    add r12,r6,r6
    sub r12,r12,#1
    cmp r4,r12
    bne stock
    ldr r0,[r1,#-64]
    ldr r12,=0x18424c42
    cmp r0,r12
    bne down
    orrs r3,r2
    str r3,[r1,#4]
    ldr r0,[r1]
    adds r0,#1
    str r0,[r1]
flush:
    mcr p15,0,r1,c7,c10,1
    dsb sy
done:
    ldr pc,=0x3cfcdf
up:
    tst r3,r2
    beq ordinary_up
    bics r3,r2
    str r3,[r1,#4]
    b flush
stock:
    cmp r0,#1
    bne ordinary_up
down:
    cbz r4,done_down
    ldr pc,=0x3cfc85
done_down:
    b done
ordinary_up:
    ldr pc,=0x3cfcb3
    .ltorg

