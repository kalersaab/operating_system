#pragma once

#include <stdint.h>

namespace Process
{
    // Process states
    enum State
    {
        READY,
        RUNNING,
        BLOCKED,
        TERMINATED
    };

    // CPU context saved during context switch
    struct Context
    {
        uint64_t rax, rbx, rcx, rdx;
        uint64_t rsi, rdi, rbp, rsp;
        uint64_t r8, r9, r10, r11;
        uint64_t r12, r13, r14, r15;
        uint64_t rip;
        uint64_t rflags;
        uint64_t cs, ss;
    } __attribute__((packed));

    // Process Control Block
    struct PCB
    {
        uint32_t pid;
        State state;
        Context context;
        uintptr_t pml4;           // Page table root
        uintptr_t kernelStack;    // Kernel stack pointer
        uintptr_t userStack;      // User stack pointer
        char name[32];
    };

    // Initialize process management
    void initialize();

    // Create a new process
    uint32_t create(const char* name, void (*entry)(), bool userMode);

    // Get current process ID
    uint32_t getCurrentPid();

    // Get current process
    PCB* getCurrent();

    // Yield CPU to next process
    void yield();

    // Exit current process
    [[noreturn]] void exit(int code);

    // Schedule next process
    void schedule();

    // Enter user mode and jump to address
    [[noreturn]] void enterUserMode(uintptr_t entryPoint, uintptr_t stackPointer);
}
