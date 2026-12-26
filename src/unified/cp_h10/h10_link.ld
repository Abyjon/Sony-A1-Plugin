/*
 * ILCE-1 (gen-1) official 4.00 — H10 Re-Anchor Page 2 Linker Script
 * Targets BOOT_GAP Page 2: CP VA 0x00113000..0x00113FFF (L2 PTE 0x015E004C)
 */
OUTPUT_FORMAT("elf32-littlearm")
ENTRY(stub_h10)

PROVIDE(stock_staple_start_resume = 0x0073F5CD);

SECTIONS
{
    . = 0x00113000;
    .text : {
        KEEP(*(.stub_h10))
        KEEP(*(.stub_h10_orig))
        KEEP(*(.stub_ftdmf*))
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
