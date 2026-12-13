#include "process.hpp"
#include "console.hpp"
#include "memory/paging.hpp"
#include "memory/physical.hpp"
#include "memory/heap.hpp"

namespace
{
    constexpr uint32_t MAX_PROCESSES = 64;
    constexpr uint64_t KERNEL_STACK_SIZE = 16384; // 16KB
    constexpr uint64_t USER_STACK_SIZE = 16384;   // 16KB
    constexpr uintptr_t USER_STACK_TOP = 0x00007FFFFFFFF000ULL;

    Process::PCB processes[MAX_PROCESSES];
    uint32_t processCount = 0;
    uint32_t currentProcess = 0;
    uint32_t nextPid = 1;

    uintptr_t allocateStack(uint64_t size)
    {
        uint64_t pages = (size + 4095) / 4096;
        uintptr_t stack = 0;

        for (uint64_t i = 0; i < pages; ++i)
        {
            uintptr_t frame = PhysicalMemory::allocateFrame();
            if (frame == 0)
                return 0;

            if (stack == 0)
                stack = Paging::physToVirt(frame);
        }

        return stack + size; // Return top of stack
    }

    void copyString(char* dest, const char* src, uint32_t maxLen)
    {
        uint32_t i = 0;
        while (i < maxLen - 1 && src[i] != '\0')
        {
            dest[i] = src[i];
            ++i;
        }
        dest[i] = '\0';
    }
}

namespace Process
{
    void initialize()
    {
        for (uint32_t i = 0; i < MAX_PROCESSES; ++i)
        {
            processes[i].pid = 0;
            processes[i].state = TERMINATED;
        }

        create("kernel", nullptr, false);
        processes[0].state = RUNNING;
        currentProcess = 0;
    }

    uint32_t create(const char* name, void (*entry)(), bool userMode)
    {
        if (processCount >= MAX_PROCESSES)
            return 0;

        uint32_t pid = nextPid++;
        PCB& proc = processes[processCount];

        proc.pid = pid;
        proc.state = READY;
        copyString(proc.name, name, sizeof(proc.name));

        // Allocate kernel stack
        proc.kernelStack = allocateStack(KERNEL_STACK_SIZE);
        if (proc.kernelStack == 0)
            return 0;

        if (userMode)
        {
            proc.pml4 = Paging::createPml4();
            if (proc.pml4 == 0)
                return 0;

            auto* pml4 = reinterpret_cast<Paging::Entry*>(Paging::physToVirt(proc.pml4));
            pml4[Paging::RECURSIVE_INDEX] = Paging::makeEntry(proc.pml4,
                Paging::FLAG_PRESENT | Paging::FLAG_WRITABLE);

            auto* kernelPml4 = reinterpret_cast<Paging::Entry*>(
                Paging::physToVirt(Paging::currentPml4()));
            
            for (uint16_t i = 256; i < 512; ++i)
            {
                pml4[i] = kernelPml4[i];
            }

            uintptr_t stackFrame = PhysicalMemory::allocateFrame();
            if (stackFrame == 0)
                return 0;

            uintptr_t oldPml4 = Paging::currentPml4();
            Paging::loadPml4(proc.pml4);

            Paging::map(USER_STACK_TOP - USER_STACK_SIZE, stackFrame,
                Paging::FLAG_PRESENT | Paging::FLAG_WRITABLE | Paging::FLAG_USER);

            proc.userStack = USER_STACK_TOP;

            proc.context.rip = reinterpret_cast<uint64_t>(entry);
            proc.context.rsp = USER_STACK_TOP;
            proc.context.rflags = 0x202;
            proc.context.cs = 0x1B;
            proc.context.ss = 0x23; 

            Paging::loadPml4(oldPml4);
        }
        else
        {
            proc.pml4 = Paging::currentPml4();
            proc.userStack = 0;

            if (entry != nullptr)
            {
                proc.context.rip = reinterpret_cast<uint64_t>(entry);
                proc.context.rsp = proc.kernelStack;
                proc.context.rflags = 0x202;
                proc.context.cs = 0x08; // Kernel code segment
                proc.context.ss = 0x10; // Kernel data segment
            }
        }

        ++processCount;
        return pid;
    }

    uint32_t getCurrentPid()
    {
        if (currentProcess < processCount)
            return processes[currentProcess].pid;
        return 0;
    }

    PCB* getCurrent()
    {
        if (currentProcess < processCount)
            return &processes[currentProcess];
        return nullptr;
    }

    void yield()
    {
        schedule();
    }

    void exit(int code)
    {
        Console::write("Process ");
        Console::writeDec(getCurrentPid());
        Console::write(" exited with code ");
        Console::writeDec(code);
        Console::writeLine("");

        if (currentProcess < processCount)
        {
            processes[currentProcess].state = TERMINATED;
        }

        // Schedule next process
        schedule();

        // Should never reach here
        while (true)
            asm volatile("hlt");
    }

    void schedule()
    {
        // Simple round-robin scheduler
        uint32_t startProcess = currentProcess;

        do
        {
            currentProcess = (currentProcess + 1) % processCount;

            if (processes[currentProcess].state == READY ||
                processes[currentProcess].state == RUNNING)
            {
                processes[currentProcess].state = RUNNING;

                // Switch to process address space if needed
                if (processes[currentProcess].pml4 != Paging::currentPml4())
                {
                    Paging::loadPml4(processes[currentProcess].pml4);
                }

                return;
            }
        }
        while (currentProcess != startProcess);

    }

    [[noreturn]] void enterUserMode(uintptr_t entryPoint, uintptr_t stackPointer)
    {
        asm volatile(
            "mov $0x23, %%ax\n" 
            "mov %%ax, %%ds\n"
            "mov %%ax, %%es\n"
            "mov %%ax, %%fs\n"
            "mov %%ax, %%gs\n"
            ::: "ax"
        );

        asm volatile(
            "pushq $0x23\n"           // SS (user data)
            "pushq %0\n"              // RSP
            "pushq $0x202\n"          // RFLAGS (IF set)
            "pushq $0x1B\n"           // CS (user code)
            "pushq %1\n"              // RIP
            "iretq"
            :
            : "r"(stackPointer), "r"(entryPoint)
            : "memory"
        );

        __builtin_unreachable();
    }
}
