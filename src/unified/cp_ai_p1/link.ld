/*
 * ILCE-1 (gen-1) official 4.00 — Track A-v9 Single-Page 9-Hook CP Linker Script.
 * Fits all 9 hook trampolines (H1..H9) + unified engine cleanly inside 0x0010A000..0x0010AFFF (<= 4096 B).
 * ZERO extra L2 PTE needed! Stub addresses are read dynamically from .symtab by build_and_verify.py.
 */
OUTPUT_FORMAT("elf32-littlearm")
ENTRY(stub_moni)

PROVIDE(stock_moni_target       = 0x00287981);
PROVIDE(stock_moni_human_target = 0x00287BA5);
PROVIDE(stock_guide_resume      = 0x0074AAC9);
PROVIDE(stock_ring2_by_id       = 0x008D46BD);
PROVIDE(stock_human_by_id       = 0x008D49E3);
PROVIDE(stock_af_resume         = 0x00379D7D);
PROVIDE(stock_yc_resume         = 0x00302BB1);

SECTIONS
{
    . = 0x0010B000;
    .text : {
        KEEP(*(.stub_*))
        *(.text .text.*)
        *(.rodata .rodata.*)
    }

    /DISCARD/ : {
        *(.ARM.exidx*)
        *(.ARM.extab*)
        *(.comment*)
        *(.note*)
    }
}
