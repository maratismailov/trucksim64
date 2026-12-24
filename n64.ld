OUTPUT_FORMAT("elf32-bigmips")
OUTPUT_ARCH(mips)
ENTRY(_start)

SECTIONS
{
    . = 0x80000400;

    .text : ALIGN(16) {
        KEEP(*boot.o(.text))
        *(.text)
        *(.text.*)
        *(.gnu.linkonce.t.*)
    }

    .rodata : ALIGN(16) {
        *(.rodata)
        *(.rodata.*)
        *(.gnu.linkonce.r.*)
    }

    .data : ALIGN(16) {
        *(EXCLUDE_FILE(*gspF3DEX2.fifo.o) .data)
        *(.data.*)
        *(.gnu.linkonce.d.*)
    }

    /* Keep F3DEX2 ucode data isolated and zero-padded to SP_UCODE_DATA_SIZE (0x800)
     * so GLideN64/HLE microcode CRC never hashes mutable kernel globals after it. */
    .ucode_data : ALIGN(16) {
        _ucode_data_start = .;
        *gspF3DEX2.fifo.o(.data)
        . = MAX(., _ucode_data_start + 0x800);
    }

    . = ALIGN(16);
    _gp = . + 0x7FF0;
    .sdata : ALIGN(16) {
        *(.sdata)
        *(.sdata.*)
    }

    . = ALIGN(16);
    __bss_start = .;
    .sbss (NOLOAD) : ALIGN(16) {
        *(.sbss)
        *(.sbss.*)
        *(.scommon)
    }
    .bss (NOLOAD) : ALIGN(16) {
        *(.bss)
        *(.bss.*)
        *(COMMON)
    }
    . = ALIGN(16);
    __bss_end = .;

    /DISCARD/ : {
        *(.MIPS.abiflags)
        *(.reginfo)
        *(.comment)
        *(.note.*)
        *(.eh_frame)
    }
}
