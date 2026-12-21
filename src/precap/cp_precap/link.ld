/* ILCE-1 (gen-1) 4.00 Phase B v1 CP 30 fps Pre-Capture Linker Script
 * Placed in BOOT_GAP: CP VA 0x0010A000..0x0010BFFF (max 8 KiB).
 * Original Thumb targets (bit 0 = 1) for tail-calls:
 *   orig_stage_admit = 0x00A012F5 (CP VA 0x00A012F4 Thumb)
 *   orig_lde         = 0x00A0FB63 (CP VA 0x00A0FB62 Thumb)
 */
orig_stage_admit = 0x00A012F5;
orig_lde         = 0x00A0FB63;

ENTRY(stub_stage_admit)

SECTIONS
{
    . = 0x0010A000;
    .precap 0x0010A000 : {
        KEEP(*(.stubs))
        *(.text .text.*)
        *(.rodata .rodata.*)
    }
    /DISCARD/ : {
        *(.comment)
        *(.ARM.attributes)
        *(.ARM.exidx*)
        *(.ARM.extab*)
        *(.note*)
        *(.eh_frame*)
    }
}
