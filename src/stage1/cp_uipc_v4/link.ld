/* ILCE-1 (gen-1) 4.00 cpapp-b.bin exact Thumb entry addresses (bit 0 = 1) */
osal_msg_size    = 0x00acd64d;
orig_after_cmp5  = 0x0041f005;
orig_zero_cmd    = 0x0041f00b;
orig_free_msg    = 0x0041f01d;

ENTRY(cp_receiver_hook)

SECTIONS
{
  .patch 0x00f41b64 : {
    KEEP(*(.hook))
    . = ALIGN(4);
    *(.text*)
    . = ALIGN(4);
    *(.rodata*)
  } =0x00000000
  /DISCARD/ : {
    *(.data*)
    *(.bss*)
    *(.ARM.exidx*)
    *(.ARM.extab*)
    *(.comment)
    *(.ARM.attributes)
  }
}
