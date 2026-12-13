#include <stdint.h>

namespace UserSyscall
{
    inline uint64_t syscall0(uint64_t number)
    {
        uint64_t result;
        asm volatile(
            "mov %1, %%rax\n"
            "syscall\n"
            "mov %%rax, %0"
            : "=r"(result)
            : "r"(number)
            : "rax", "rcx", "r11", "memory"
        );
        return result;
    }

    inline uint64_t syscall1(uint64_t number, uint64_t arg1)
    {
        uint64_t result;
        asm volatile(
            "mov %1, %%rax\n"
            "mov %2, %%rdi\n"
            "syscall\n"
            "mov %%rax, %0"
            : "=r"(result)
            : "r"(number), "r"(arg1)
            : "rax", "rdi", "rcx", "r11", "memory"
        );
        return result;
    }

    inline uint64_t syscall2(uint64_t number, uint64_t arg1, uint64_t arg2)
    {
        uint64_t result;
        asm volatile(
            "mov %1, %%rax\n"
            "mov %2, %%rdi\n"
            "mov %3, %%rsi\n"
            "syscall\n"
            "mov %%rax, %0"
            : "=r"(result)
            : "r"(number), "r"(arg1), "r"(arg2)
            : "rax", "rdi", "rsi", "rcx", "r11", "memory"
        );
        return result;
    }

    inline void exit(int code)
    {
        syscall1(0, static_cast<uint64_t>(code));
    }

    inline void write(const char* str)
    {
        uint64_t len = 0;
        while (str[len] != '\0')
            ++len;

        syscall2(1, reinterpret_cast<uint64_t>(str), len);
    }

    inline uint64_t getPid()
    {
        return syscall0(3);
    }

    inline void yield()
    {
        syscall0(4);
    }

    inline void sleep(uint64_t ticks)
    {
        syscall1(5, ticks);
    }

    inline uint64_t getTime()
    {
        return syscall0(6);
    }
}

extern "C" void user_program_1()
{
    UserSyscall::write("Hello from user process 1!\n");
    UserSyscall::write("My PID is: ");
    
    for (int i = 0; i < 5; ++i)
    {
        UserSyscall::write("  Iteration ");
        UserSyscall::write("\n");
        UserSyscall::sleep(100); // Sleep for ~1 second
    }
    
    UserSyscall::write("User process 1 exiting\n");
    UserSyscall::exit(0);
    
    while (true)
        ;
}

extern "C" void user_program_2()
{
    UserSyscall::write("Hello from user process 2!\n");
    
    for (int i = 0; i < 3; ++i)
    {
        UserSyscall::write("  Process 2 running\n");
        UserSyscall::sleep(150);
    }
    
    UserSyscall::write("User process 2 exiting\n");
    UserSyscall::exit(0);
    
    while (true)
        ;
}
