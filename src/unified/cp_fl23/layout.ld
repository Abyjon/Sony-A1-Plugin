ENTRY(fl_cc_read)
cc_next = 0x006aca8d;
mt_next = 0x006ac82b;
wb_next = 0x006adc65;
ret_h2_gamma_calc = 0x003cb901;
ret_h3_gamma_desc = 0x003cc305;
ret_h4_gamma_meta1 = 0x003cc1d5;
ret_h5_gamma_meta2 = 0x003cc221;
SECTIONS {
 . = 0x00114000;
 .fl23 : { KEEP(*(.stubs)) KEEP(*(.text.fl_tag)) *(.text*) *(.rodata*) }
 .bad : { *(.data*) *(.bss*) }
 /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) *(.note*) }
 ASSERT(SIZEOF(.bad)==0, "mutable CP image")
 ASSERT(SIZEOF(.fl23)<=4096, "Page 3 overflow")
}
