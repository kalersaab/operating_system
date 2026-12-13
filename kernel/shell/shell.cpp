#include "shell.hpp"

#include "console.hpp"
#include "memory/heap.hpp"
#include "memory/paging.hpp"
#include "memory/physical.hpp"
#include "pit.hpp"
#include "process.hpp"

#include <stdint.h>

extern "C" void user_program_1();
extern "C" void user_program_2();

namespace
{
    char commandLine[128];
    uint8_t commandLength = 0;

    bool equals(const char* left, const char* right)
    {
        while (*left && *right && *left == *right)
        {
            ++left;
            ++right;
        }

        return *left == 0 && *right == 0;
    }

    bool startsWith(const char* value, const char* prefix)
    {
        while (*prefix)
        {
            if (*value++ != *prefix++)
                return false;
        }

        return true;
    }

    void prompt()
    {
        Console::write("kernel> ");
    }

    [[noreturn]] void halt()
    {
        while (true)
            asm volatile("cli; hlt");
    }

    [[noreturn]] void shutdown()
    {
        asm volatile(
            "outw %0, %1"
            :
            : "a"(static_cast<uint16_t>(0x2000)),
              "Nd"(static_cast<uint16_t>(0x604))
        );

        asm volatile(
            "outw %0, %1"
            :
            : "a"(static_cast<uint16_t>(0x2000)),
              "Nd"(static_cast<uint16_t>(0xB004))
        );

        halt();
    }

    [[noreturn]] void reboot()
    {
        uint8_t status;

        do
        {
            asm volatile(
                "inb %1, %0"
                : "=a"(status)
                : "Nd"(static_cast<uint16_t>(0x64))
            );
        }
        while (status & 0x02);

        asm volatile(
            "outb %0, %1"
            :
            : "a"(static_cast<uint8_t>(0xFE)),
              "Nd"(static_cast<uint16_t>(0x64))
        );

        halt();
    }
}

namespace Shell
{
    void initialize()
    {
        prompt();
    }

    void handleCharacter(char character)
    {
        if (commandLength >= sizeof(commandLine) - 1)
            return;

        commandLine[commandLength++] = character;
        Console::putChar(character);
    }

    void handleBackspace()
    {
        if (commandLength == 0)
            return;

        --commandLength;
        Console::putChar('\b');
    }

    void submit()
    {
        commandLine[commandLength] = 0;
        Console::putChar('\n');
        handleCommand(commandLine);
        commandLength = 0;
    }

    void handleCommand(const char* command)
    {
        if (equals(command, "help"))
        {
            Console::writeLine("Available commands:");
            Console::writeLine("  help     list commands");
            Console::writeLine("  clear    clear the screen");
            Console::writeLine("  info     show kernel information");
            Console::writeLine("  pml4     show the active PML4 address");
            Console::writeLine("  vaddr    decompose a virtual address");
            Console::writeLine("  ticks    show timer ticks");
            Console::writeLine("  echo     print text");
            Console::writeLine("  memtest  test dynamic kernel memory");
            Console::writeLine("  vmtest   test virtual memory mapping");
            Console::writeLine("  vminfo   show virtual memory info");
            Console::writeLine("  user1    launch user program 1");
            Console::writeLine("  user2    launch user program 2");
            Console::writeLine("  ps       show process list");
            Console::writeLine("  reboot   reboot the system");
            Console::writeLine("  shutdown power off the system");
        }
        else if (equals(command, "clear") || equals(command, "cls"))
        {
            Console::clear();
        }
        else if (equals(command, "info"))
        {
            Console::writeLine("KalerOS v0.5");
            Console::writeLine("Architecture: x86-64");
            Console::write("Physical frames: ");
            Console::writeDec(PhysicalMemory::usedFrames());
            Console::write(" / ");
            Console::writeDec(PhysicalMemory::totalFrames());
            Console::writeLine("");
            Console::write("Heap bytes: ");
            Console::writeDec(Heap::usedBytes());
            Console::writeLine("");
        }
        else if (equals(command, "pml4"))
        {
            Console::write("Active PML4: ");
            Console::writeHex(Paging::currentPml4());
            Console::writeLine("");
        }
        else if (equals(command, "vaddr"))
        {
            constexpr uintptr_t address = 0x0000123456789ABC;

            Console::write("Virtual address: ");
            Console::writeHex(address);
            Console::writeLine("");
            Console::write("  PML4 index: ");
            Console::writeDec(Paging::pml4Index(address));
            Console::writeLine("");
            Console::write("  PDPT index: ");
            Console::writeDec(Paging::pdptIndex(address));
            Console::writeLine("");
            Console::write("  PD index:   ");
            Console::writeDec(Paging::pdIndex(address));
            Console::writeLine("");
            Console::write("  PT index:   ");
            Console::writeDec(Paging::ptIndex(address));
            Console::writeLine("");
            Console::write("  Offset:     ");
            Console::writeDec(Paging::pageOffset(address));
            Console::writeLine("");
        }
        else if (equals(command, "ticks"))
        {
            Console::write("Timer ticks: ");
            Console::writeDec(PIT::getTicks());
            Console::writeLine("");
        }
        else if (startsWith(command, "echo "))
        {
            Console::writeLine(command + 5);
        }
        else if (equals(command, "memtest"))
        {
            auto* memory = static_cast<uint8_t*>(kmalloc(64));

            if (!memory)
            {
                Console::writeLine("memtest: allocation failed");
            }
            else
            {
                for (uint8_t index = 0; index < 64; ++index)
                    memory[index] = index;

                Console::writeLine("memtest: kmalloc/write/kfree OK");
                kfree(memory);
            }
        }
        else if (equals(command, "vmtest"))
        {
            Console::writeLine("Testing virtual memory...");
            
            // Test 1: Map a page
            constexpr uintptr_t testVirt = 0x500000;
            uintptr_t testPhys = PhysicalMemory::allocateFrame();
            
            if (testPhys == 0)
            {
                Console::writeLine("vmtest: frame allocation failed");
            }
            else
            {
                Console::write("Test 1: Mapping virtual ");
                Console::writeHex(testVirt);
                Console::write(" -> physical ");
                Console::writeHex(testPhys);
                Console::writeLine("");
                
                if (!Paging::map(testVirt, testPhys, 
                    Paging::FLAG_PRESENT | Paging::FLAG_WRITABLE))
                {
                    Console::writeLine("  FAILED: map returned false");
                    PhysicalMemory::freeFrame(testPhys);
                }
                else
                {
                    Console::writeLine("  OK: Page mapped");
                    
                    // Test 2: Verify mapping
                    uintptr_t resolved = Paging::virtualToPhysical(testVirt);
                    Console::write("Test 2: Resolve virtual address: ");
                    Console::writeHex(resolved);
                    Console::writeLine("");
                    
                    if (resolved == testPhys)
                        Console::writeLine("  OK: Address resolved correctly");
                    else
                        Console::writeLine("  FAILED: Address mismatch");
                    
                    // Test 3: Write and read
                    Console::writeLine("Test 3: Write/read test");
                    auto* ptr = reinterpret_cast<uint32_t*>(testVirt);
                    *ptr = 0xDEADBEEF;
                    
                    if (*ptr == 0xDEADBEEF)
                        Console::writeLine("  OK: Read/write successful");
                    else
                        Console::writeLine("  FAILED: Read/write mismatch");
                    
                    // Test 4: Unmap
                    Console::writeLine("Test 4: Unmapping page");
                    if (Paging::unmap(testVirt))
                    {
                        Console::writeLine("  OK: Page unmapped");
                        PhysicalMemory::freeFrame(testPhys);
                    }
                    else
                    {
                        Console::writeLine("  FAILED: unmap returned false");
                    }
                }
            }
            
            Console::writeLine("Virtual memory test complete");
        }
        else if (equals(command, "vminfo"))
        {
            Console::writeLine("Virtual Memory Information:");
            Console::write("Active PML4:     ");
            Console::writeHex(Paging::currentPml4());
            Console::writeLine("");
            
            Console::write("Kernel VMA:      ");
            Console::writeHex(Paging::KERNEL_VMA);
            Console::writeLine("");
            
            Console::write("Recursive base:  ");
            Console::writeHex(Paging::RECURSIVE_BASE);
            Console::writeLine("");
            
            // Show some example mappings
            uintptr_t testAddrs[] = {
                0x0,
                0x100000,
                0x200000,
                reinterpret_cast<uintptr_t>(&handleCommand),
                Paging::KERNEL_VMA,
                Paging::KERNEL_VMA + 0x100000
            };
            
            Console::writeLine("");
            Console::writeLine("Sample Mappings:");
            
            for (auto virt : testAddrs)
            {
                Console::write("  ");
                Console::writeHex(virt);
                Console::write(" -> ");
                
                if (Paging::isMapped(virt))
                {
                    uintptr_t phys = Paging::virtualToPhysical(virt);
                    Console::writeHex(phys);
                    
                    uint64_t flags = Paging::getFlags(virt);
                    Console::write(" [");
                    if (flags & Paging::FLAG_PRESENT) Console::write("P");
                    if (flags & Paging::FLAG_WRITABLE) Console::write("W");
                    if (flags & Paging::FLAG_USER) Console::write("U");
                    if (flags & Paging::FLAG_HUGE) Console::write("H");
                    Console::write("]");
                }
                else
                {
                    Console::write("NOT MAPPED");
                }
                
                Console::writeLine("");
            }
        }
        else if (equals(command, "user1"))
        {
            Console::writeLine("Creating user process 1...");
            uint32_t pid = Process::create("user1", user_program_1, true);
            if (pid == 0)
            {
                Console::writeLine("Failed to create process");
            }
            else
            {
                Console::write("Created process with PID: ");
                Console::writeDec(pid);
                Console::writeLine("");
            }
        }
        else if (equals(command, "user2"))
        {
            Console::writeLine("Creating user process 2...");
            uint32_t pid = Process::create("user2", user_program_2, true);
            if (pid == 0)
            {
                Console::writeLine("Failed to create process");
            }
            else
            {
                Console::write("Created process with PID: ");
                Console::writeDec(pid);
                Console::writeLine("");
            }
        }
        else if (equals(command, "ps"))
        {
            Console::writeLine("Process List:");
            Console::write("Current PID: ");
            Console::writeDec(Process::getCurrentPid());
            Console::writeLine("");
        }
        else if (equals(command, "reboot"))
        {
            Console::writeLine("Rebooting...");
            reboot();
        }
        else if (equals(command, "shutdown"))
        {
            Console::writeLine("Shutting down...");
            shutdown();
        }
        else if (command[0] != 0)
        {
            Console::write("Unknown command: ");
            Console::writeLine(command);
        }

        prompt();
    }
}
