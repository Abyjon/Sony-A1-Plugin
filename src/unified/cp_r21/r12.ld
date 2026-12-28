/*
 * ILCE-1 (gen-1) official 4.00 — R30.13 Page 4 Linker Script
 * Targets BOOT_GAP Page 4: CP VA 0x00118000..0x00118FFF (L2 PTE 0x015E0060)
 */
OUTPUT_FORMAT("elf32-littlearm")
ENTRY(entry)

PROVIDE(stock_staple_start_resume = 0x0073F5CD);

SECTIONS
{
    . = 0x00118000;
    .text : {
        KEEP(*(.entry))
        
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
