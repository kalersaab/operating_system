#pragma once

#include <stdint.h>

namespace Paging
{
    // Higher-half kernel addresses
    constexpr uintptr_t KERNEL_VMA = 0xFFFFFFFF80000000ULL;
    constexpr uintptr_t KERNEL_LMA = 0x100000ULL;

    // Recursive mapping index (PML4[510] points to PML4 itself)
    constexpr uint16_t RECURSIVE_INDEX = 510;
    constexpr uintptr_t RECURSIVE_BASE = 0xFFFFFF0000000000ULL;

    // Page sizes
    constexpr uint64_t PAGE_SIZE_4KB = 4096;
    constexpr uint64_t PAGE_SIZE_2MB = 2 * 1024 * 1024;
    constexpr uint64_t PAGE_SIZE_1GB = 1024 * 1024 * 1024;

    // Page entry flags
    constexpr uint64_t FLAG_PRESENT     = 1ULL << 0;  // Page is present in memory
    constexpr uint64_t FLAG_WRITABLE    = 1ULL << 1;  // Page is writable
    constexpr uint64_t FLAG_USER        = 1ULL << 2;  // Page is user-accessible
    constexpr uint64_t FLAG_WRITETHROUGH = 1ULL << 3; // Write-through caching
    constexpr uint64_t FLAG_NOCACHE     = 1ULL << 4;  // Disable caching
    constexpr uint64_t FLAG_ACCESSED    = 1ULL << 5;  // Page has been accessed
    constexpr uint64_t FLAG_DIRTY       = 1ULL << 6;  // Page has been written to
    constexpr uint64_t FLAG_HUGE        = 1ULL << 7;  // Huge page (2MB or 1GB)
    constexpr uint64_t FLAG_GLOBAL      = 1ULL << 8;  // Global page (not flushed on CR3 reload)
    constexpr uint64_t FLAG_NO_EXECUTE  = 1ULL << 63; // No execute (NX bit)

    // Page table entry type
    using Entry = uint64_t;

    // Convert physical address to higher-half virtual address
    inline uintptr_t physToVirt(uintptr_t physical)
    {
        return physical + KERNEL_VMA;
    }

    // Convert higher-half virtual address to physical address
    inline uintptr_t virtToPhys(uintptr_t virtual_addr)
    {
        if (virtual_addr >= KERNEL_VMA)
            return virtual_addr - KERNEL_VMA;
        return virtual_addr;
    }

    // Initialize paging subsystem
    void initialize();

    // Setup recursive page table mapping
    void setupRecursiveMapping();

    // Get current PML4 physical address
    uintptr_t currentPml4();

    // Load a new PML4 table
    void loadPml4(uintptr_t pml4Physical);

    // Invalidate TLB for a specific virtual address
    void invalidatePage(uintptr_t virtualAddress);

    // Flush entire TLB
    void flushTlb();

    // Address decomposition utilities
    uint16_t pml4Index(uintptr_t address);
    uint16_t pdptIndex(uintptr_t address);
    uint16_t pdIndex(uintptr_t address);
    uint16_t ptIndex(uintptr_t address);
    uint16_t pageOffset(uintptr_t address);

    // Extract physical address from page entry
    uintptr_t entryAddress(Entry entry);

    // Create page entry from physical address and flags
    Entry makeEntry(uintptr_t physicalAddress, uint64_t flags);

    // Map a virtual address to a physical address (4KB pages)
    bool map(uintptr_t virtualAddress, uintptr_t physicalAddress, uint64_t flags);

    // Map a virtual address to a physical address (2MB huge page)
    bool mapHuge2MB(uintptr_t virtualAddress, uintptr_t physicalAddress, uint64_t flags);

    // Unmap a virtual address
    bool unmap(uintptr_t virtualAddress);

    // Check if a virtual address is mapped
    bool isMapped(uintptr_t virtualAddress);

    // Get physical address for a virtual address (returns 0 if not mapped)
    uintptr_t virtualToPhysical(uintptr_t virtualAddress);

    // Get flags for a virtual address
    uint64_t getFlags(uintptr_t virtualAddress);

    // Create a new PML4 table (returns physical address)
    uintptr_t createPml4();

    // Destroy a PML4 table and all its page tables
    void destroyPml4(uintptr_t pml4Physical);

    // Identity map a region (virtual == physical)
    bool identityMap(uintptr_t startAddress, uint64_t size, uint64_t flags);

    // Map a range of virtual addresses
    bool mapRange(uintptr_t virtualStart, uintptr_t physicalStart, uint64_t size, uint64_t flags);

    // Unmap a range of virtual addresses
    void unmapRange(uintptr_t virtualStart, uint64_t size);

    // Access page tables via recursive mapping
    Entry* getPageTable(uintptr_t virtualAddress, int level);
}
