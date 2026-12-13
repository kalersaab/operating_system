bits 32

KERNEL_VMA equ 0xFFFFFFFF80000000

section .multiboot
align 8
multiboot_header:
    dd 0xE85250D6
    dd 0
    dd multiboot_header_end - multiboot_header
    dd -(0xE85250D6 + 0 + (multiboot_header_end - multiboot_header))

    ; Framebuffer request: 1280x800, 32 bits per pixel
    align 8
    dw 5
    dw 1
    dd 20
    dd 1280
    dd 800
    dd 32

    ; End tag
    align 8
    dw 0
    dw 0
    dd 8
multiboot_header_end:

section .boot.text
bits 32

global _start

extern kernel_main

_start:
    cli
    
    ; Setup stack (use physical address)
    lea esp, [stack_top - KERNEL_VMA]
    mov esi, ebx  ; Save multiboot info

    ; Check for long mode support
    mov eax, 0x80000001
    cpuid
    test edx, 1 << 29
    jz boot_halt

    ; Setup page tables
    ; Identity map first 1GB
    lea eax, [pdpt_table - KERNEL_VMA]
    or eax, 0x3
    lea edi, [pml4_table - KERNEL_VMA]
    mov [edi], eax

    ; Higher-half mapping (PML4[511])
    lea eax, [pdpt_higher - KERNEL_VMA]
    or eax, 0x3
    mov [edi + 511 * 8], eax

    ; Setup PDPTs
    lea eax, [page_directory - KERNEL_VMA]
    or eax, 0x3
    lea edi, [pdpt_table - KERNEL_VMA]
    mov [edi], eax
    lea edi, [pdpt_higher - KERNEL_VMA]
    mov [edi + 510 * 8], eax

    ; Map first 128MB using 2MB huge pages. This covers all RAM tracked by
    ; the frame allocator and gives Paging::physToVirt() a valid direct map.
    lea edi, [page_directory - KERNEL_VMA]
    xor ecx, ecx
    xor eax, eax
.map_kernel_memory:
    mov edx, eax
    or edx, 0x83
    mov [edi + ecx * 8], edx
    add eax, 0x200000
    inc ecx
    cmp ecx, 64
    jb .map_kernel_memory

    ; Load PML4
    lea eax, [pml4_table - KERNEL_VMA]
    mov cr3, eax

    ; Enable PAE
    mov eax, cr4
    or eax, 1 << 5
    mov cr4, eax

    ; Enable long mode
    mov ecx, 0xC0000080
    rdmsr
    or eax, 1 << 8
    wrmsr

    ; Enable paging
    mov eax, cr0
    or eax, 1 << 31
    mov cr0, eax

    ; Load GDT
    lea eax, [boot_gdt.pointer - KERNEL_VMA]
    lgdt [eax]
    jmp 0x08:long_mode_start

boot_halt:
    hlt
    jmp boot_halt

bits 64

long_mode_start:
    ; Setup segments
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    
    ; Jump to higher half
    mov rax, higher_half_start
    jmp rax

higher_half_start:
    ; Setup higher-half stack
    mov rsp, stack_top
    xor rbp, rbp
    
    ; Pass multiboot info to kernel
    mov rdi, rsi
    call kernel_main
    
    ; Halt
    cli
.hang:
    hlt
    jmp .hang

section .data
align 8
boot_gdt:
    dq 0
    dq 0x00AF9A000000FFFF
    dq 0x00CF92000000FFFF
.pointer:
    dw .pointer - boot_gdt - 1
    dq boot_gdt - KERNEL_VMA

section .bss
align 4096
pml4_table:
    resb 4096
pdpt_table:
    resb 4096
pdpt_higher:
    resb 4096
page_directory:
    resb 4096
align 16
stack_bottom:
    resb 32768
stack_top:
