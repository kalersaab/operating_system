#include "syscall.hpp"
#include "console.hpp"
#include "process.hpp"
#include "pit.hpp"

extern "C" void syscall_entry();

namespace Syscall
{
    void initialize()
    {
        uint64_t star = (static_cast<uint64_t>(0x08) << 32) |
                        (static_cast<uint64_t>(0x18 | 3) << 48);
        
        asm volatile("wrmsr" : : "c"(0xC0000081), "a"(static_cast<uint32_t>(star)), 
                     "d"(static_cast<uint32_t>(star >> 32)));
   
        uint64_t lstar = reinterpret_cast<uint64_t>(syscall_entry);
        asm volatile("wrmsr" : : "c"(0xC0000082), "a"(static_cast<uint32_t>(lstar)),
                     "d"(static_cast<uint32_t>(lstar >> 32)));
        
        uint64_t fmask = 0x200;
        asm volatile("wrmsr" : : "c"(0xC0000084), "a"(static_cast<uint32_t>(fmask)),
                     "d"(static_cast<uint32_t>(fmask >> 32)));

        uint32_t efer_low, efer_high;
        asm volatile("rdmsr" : "=a"(efer_low), "=d"(efer_high) : "c"(0xC0000080));
        efer_low |= 1;
        asm volatile("wrmsr" : : "c"(0xC0000080), "a"(efer_low), "d"(efer_high));
    }

    extern "C" uint64_t syscall_handler(
        uint64_t syscall_number,
        uint64_t arg1,
        uint64_t arg2,
        uint64_t arg3,
        uint64_t arg4,
        uint64_t arg5)
    {
        (void)arg2;
        (void)arg3;
        (void)arg4;
        (void)arg5;

        switch (static_cast<Number>(syscall_number))
        {
            case EXIT:
            {
                Console::write("Process exit: ");
                Console::writeDec(arg1);
                Console::writeLine("");
                
                Process::exit(static_cast<int>(arg1));
                return 0;
            }

            case WRITE:
            {
                const char* buffer = reinterpret_cast<const char*>(arg1);
                Console::write(buffer);
                return arg2; // Return bytes written
            }

            case READ:
            {
                return 0;
            }

            case GETPID:
            {
                return Process::getCurrentPid();
            }

            case YIELD:
            {
                Process::yield();
                return 0;
            }

            case SLEEP:
            {
                uint64_t target = PIT::getTicks() + arg1;
                while (PIT::getTicks() < target)
                {
                    asm volatile("hlt");
                }
                return 0;
            }

            case GET_TIME:
            {
                return PIT::getTicks();
            }

            default:
                Console::write("Unknown syscall: ");
                Console::writeDec(syscall_number);
                Console::writeLine("");
                return static_cast<uint64_t>(-1);
        }
    }
}
