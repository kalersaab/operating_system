bits 64

section .text

global syscall_entry
extern syscall_handler

syscall_entry:
    ; Save user RCX and R11 (SYSCALL clobbers these)
    ; RCX = user RIP, R11 = user RFLAGS
    push rcx
    push r11
    
    ; Save user registers
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    
    ; Arguments are already in correct registers:
    ; rdi = syscall number
    ; rsi = arg1
    ; rdx = arg2
    ; r10 = arg3 (moved to rcx for C calling convention)
    ; r8  = arg4
    ; r9  = arg5
    
    ; Adjust for C calling convention
    mov rax, rdi    ; syscall number
    mov rdi, rsi    ; arg1
    mov rsi, rdx    ; arg2
    mov rdx, r10    ; arg3
    mov rcx, r8     ; arg4
    mov r8, r9      ; arg5
    mov r9, rax     ; Save syscall number
    
    ; Call C handler
    ; Arguments: rdi, rsi, rdx, rcx, r8, r9
    mov rax, r9     ; Restore syscall number to first arg
    mov r9, rcx     ; arg4
    mov rcx, rdx    ; arg3
    mov rdx, rsi    ; arg2
    mov rsi, rdi    ; arg1
    mov rdi, rax    ; syscall number
    
    call syscall_handler
    
    ; Result is in RAX
    
    ; Restore user registers
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    
    ; Restore RCX and R11 for SYSRET
    pop r11
    pop rcx
    
    ; Return to user mode
    ; SYSRET uses RCX as return RIP and R11 as return RFLAGS
    o64 sysret
