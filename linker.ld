ENTRY(_start)

/* Higher-half kernel base address */
KERNEL_VMA = 0xFFFFFFFF80000000;
KERNEL_LMA = 0x100000;  /* Physical load address: 1MB */

SECTIONS
{
    /* Bootloader code must be at low memory */
    . = KERNEL_LMA;

    .boot :
    {
        KEEP(*(.multiboot))
        *(.boot.text)
    }

    /* Higher-half kernel sections */
    . += KERNEL_VMA;

    .text ALIGN(4096) : AT(ADDR(.text) - KERNEL_VMA)
    {
        kernel_text_start = .;
        *(.text)
        *(.text.*)
        kernel_text_end = .;
    }

    .rodata ALIGN(4096) : AT(ADDR(.rodata) - KERNEL_VMA)
    {
        kernel_rodata_start = .;
        *(.rodata)
        *(.rodata.*)
        kernel_rodata_end = .;
    }

    .data ALIGN(4096) : AT(ADDR(.data) - KERNEL_VMA)
    {
        kernel_data_start = .;
        *(.data)
        *(.data.*)
        kernel_data_end = .;
    }

    .bss ALIGN(4096) : AT(ADDR(.bss) - KERNEL_VMA)
    {
        kernel_bss_start = .;
        *(COMMON)
        *(.bss)
        *(.bss.*)
        . = ALIGN(4096);
        kernel_bss_end = .;
    }

    kernel_end = .;
    kernel_physical_end = . - KERNEL_VMA;
}