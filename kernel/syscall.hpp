#pragma once

#include <stdint.h>

namespace Syscall
{
    enum Number : uint64_t
    {
        EXIT = 0,
        WRITE = 1,
        READ = 2,
        GETPID = 3,
        YIELD = 4,
        SLEEP = 5,
        GET_TIME = 6,
    };

    struct Result
    {
        int64_t value;
        bool success;
    };

    void initialize();

    extern "C" uint64_t syscall_handler(
        uint64_t syscall_number,
        uint64_t arg1,
        uint64_t arg2,
        uint64_t arg3,
        uint64_t arg4,
        uint64_t arg5
    );
}
