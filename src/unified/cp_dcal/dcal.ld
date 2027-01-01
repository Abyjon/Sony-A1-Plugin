/* ILCE-1 (gen-1) official 4.00 — CP Page 5 (DCL3 v3 Display Color Calibration)
 * Targets unused BOOT_GAP Page 5: CP VA 0x0011A000..0x0011AFFF (L2 PTE 0x015E0068).
 */
OUTPUT_FORMAT("elf32-littlearm")
ENTRY(dcal_hook_gain)

SECTIONS
{
    . = 0x0011A000;
    .text : {
        KEEP(*(.entry))
        *(.text .text.*)
        *(.rodata .rodata.*)
    }

    /DISCARD/ : {
        *(.ARM.exidx*)
        *(.ARM.extab*)
        *(.comment*)
        *(.note*)
        *(.ARM.attributes*)
    }
}
