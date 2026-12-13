#include "paging.hpp"
#include "physical.hpp"
#include "../console.hpp"

namespace
{
    constexpr uintptr_t INDEX_MASK = 0x1FF;
    constexpr uintptr_t OFFSET_MASK = 0xFFF;
    constexpr uintptr_t ADDRESS_MASK = 0x000FFFFFFFFFF000ULL;
    constexpr uint64_t ENTRIES_PER_TABLE = 512;

    // Current active PML4
    uintptr_t activePml4 = 0;

    // Helper: Get entry from page table using physical address
    Paging::Entry* getTableDirect(uintptr_t physicalAddress)
    {
        // Convert physical to higher-half virtual
        return reinterpret_cast<Paging::Entry*>(Paging::physToVirt(physicalAddress));
    }

    // Helper: Allocate and zero a page table
    uintptr_t allocateTable()
    {
        uintptr_t frame = PhysicalMemory::allocateFrame();
        if (frame == 0)
            return 0;

        // Zero the table
        auto* table = getTableDirect(frame);
        for (uint64_t i = 0; i < ENTRIES_PER_TABLE; ++i)
            table[i] = 0;

        return frame;
    }

    // Helper: Free a page table
    void freeTable(uintptr_t physicalAddress)
    {
        if (physicalAddress != 0)
            PhysicalMemory::freeFrame(physicalAddress);
    }

    // Helper: Get or create page table entry
    Paging::Entry* getOrCreateEntry(Paging::Entry* table, uint16_t index, bool create)
    {
        if ((table[index] & Paging::FLAG_PRESENT) == 0)
        {
            if (!create)
                return nullptr;

            uintptr_t newTable = allocateTable();
            if (newTable == 0)
                return nullptr;

            table[index] = Paging::makeEntry(newTable, 
                Paging::FLAG_PRESENT | Paging::FLAG_WRITABLE | Paging::FLAG_USER);
        }

        return getTableDirect(Paging::entryAddress(table[index]));
    }

    // Helper: Replace a 2MB huge page with 4KB page-table entries so that a
    // single 4KB page inside it can be remapped or unmapped safely.
    bool splitHugePage(Paging::Entry* directory, uint16_t index)
    {
        Paging::Entry entry = directory[index];

        if ((entry & Paging::FLAG_PRESENT) == 0 ||
            (entry & Paging::FLAG_HUGE) == 0)
        {
            return true;
        }

        uintptr_t physicalBase = Paging::entryAddress(entry);
        uint64_t flags = entry & ~ADDRESS_MASK;
        flags &= ~Paging::FLAG_HUGE;

        uintptr_t tablePhysical = allocateTable();
        if (tablePhysical == 0)
            return false;

        Paging::Entry* table = getTableDirect(tablePhysical);

        for (uint64_t i = 0; i < ENTRIES_PER_TABLE; ++i)
        {
            table[i] = Paging::makeEntry(
                physicalBase + i * Paging::PAGE_SIZE_4KB,
                flags
            );
        }

        directory[index] = Paging::makeEntry(
            tablePhysical,
            Paging::FLAG_PRESENT | Paging::FLAG_WRITABLE
        );

        return true;
    }
}

namespace Paging
{
    void initialize()
    {
        activePml4 = currentPml4();
        
        // Setup recursive mapping
        setupRecursiveMapping();
    }

    void setupRecursiveMapping()
    {
        // Map PML4[510] to point to PML4 itself
        auto* pml4 = getTableDirect(activePml4);
        pml4[RECURSIVE_INDEX] = makeEntry(activePml4, FLAG_PRESENT | FLAG_WRITABLE);
        
        // Flush TLB
        flushTlb();
    }

    uintptr_t currentPml4()
    {
        uintptr_t cr3;
        asm volatile("mov %%cr3, %0" : "=r"(cr3));
        return cr3 & ADDRESS_MASK;
    }

    void loadPml4(uintptr_t pml4Physical)
    {
        activePml4 = pml4Physical;
        asm volatile("mov %0, %%cr3" : : "r"(pml4Physical) : "memory");
    }

    void invalidatePage(uintptr_t virtualAddress)
    {
        asm volatile("invlpg (%0)" : : "r"(virtualAddress) : "memory");
    }

    void flushTlb()
    {
        uintptr_t cr3;
        asm volatile("mov %%cr3, %0" : "=r"(cr3));
        asm volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
    }

    uint16_t pml4Index(uintptr_t address)
    {
        return static_cast<uint16_t>((address >> 39) & INDEX_MASK);
    }

    uint16_t pdptIndex(uintptr_t address)
    {
        return static_cast<uint16_t>((address >> 30) & INDEX_MASK);
    }

    uint16_t pdIndex(uintptr_t address)
    {
        return static_cast<uint16_t>((address >> 21) & INDEX_MASK);
    }

    uint16_t ptIndex(uintptr_t address)
    {
        return static_cast<uint16_t>((address >> 12) & INDEX_MASK);
    }

    uint16_t pageOffset(uintptr_t address)
    {
        return static_cast<uint16_t>(address & OFFSET_MASK);
    }

    uintptr_t entryAddress(Entry entry)
    {
        return entry & ADDRESS_MASK;
    }

    Entry makeEntry(uintptr_t physicalAddress, uint64_t flags)
    {
        return (physicalAddress & ADDRESS_MASK) | (flags & ~ADDRESS_MASK);
    }

    Entry* getPageTable(uintptr_t virtualAddress, int level)
    {
        // Use recursive mapping to access page tables
        // Level 0 = PT, 1 = PD, 2 = PDPT, 3 = PML4
        
        uintptr_t addr = RECURSIVE_BASE;
        
        // Add recursive indices based on level
        for (int i = 3; i > level; --i)
        {
            addr |= (static_cast<uintptr_t>(RECURSIVE_INDEX) << (12 + i * 9));
        }
        
        // Add indices from virtual address
        if (level <= 3)
            addr |= (static_cast<uintptr_t>(pml4Index(virtualAddress)) << (12 + 2 * 9));
        if (level <= 2)
            addr |= (static_cast<uintptr_t>(pdptIndex(virtualAddress)) << (12 + 1 * 9));
        if (level <= 1)
            addr |= (static_cast<uintptr_t>(pdIndex(virtualAddress)) << 12);
        
        return reinterpret_cast<Entry*>(addr);
    }

    bool map(uintptr_t virtualAddress, uintptr_t physicalAddress, uint64_t flags)
    {
        // Align addresses
        virtualAddress &= ~static_cast<uintptr_t>(0xFFF);
        physicalAddress &= ~static_cast<uintptr_t>(0xFFF);

        Entry* pml4 = getTableDirect(activePml4);
        if (!pml4)
            return false;

        // Walk page tables, creating them if needed
        Entry* pdpt = getOrCreateEntry(pml4, pml4Index(virtualAddress), true);
        if (!pdpt)
            return false;

        Entry* pd = getOrCreateEntry(pdpt, pdptIndex(virtualAddress), true);
        if (!pd)
            return false;

        // A 4KB mapping cannot be placed directly on a 2MB huge page, so
        // split the huge page into 4KB entries first.
        uint16_t pdIdx = pdIndex(virtualAddress);
        if ((pd[pdIdx] & FLAG_PRESENT) && (pd[pdIdx] & FLAG_HUGE))
        {
            if (!splitHugePage(pd, pdIdx))
                return false;
        }

        Entry* pt = getOrCreateEntry(pd, pdIdx, true);
        if (!pt)
            return false;

        // Set the page table entry
        uint16_t ptIdx = ptIndex(virtualAddress);
        pt[ptIdx] = makeEntry(physicalAddress, flags | FLAG_PRESENT);

        // Invalidate TLB for this page
        invalidatePage(virtualAddress);

        return true;
    }

    bool mapHuge2MB(uintptr_t virtualAddress, uintptr_t physicalAddress, uint64_t flags)
    {
        // Align addresses to 2MB
        virtualAddress &= ~static_cast<uintptr_t>(0x1FFFFF);
        physicalAddress &= ~static_cast<uintptr_t>(0x1FFFFF);

        Entry* pml4 = getTableDirect(activePml4);
        if (!pml4)
            return false;

        // Walk to page directory
        Entry* pdpt = getOrCreateEntry(pml4, pml4Index(virtualAddress), true);
        if (!pdpt)
            return false;

        Entry* pd = getOrCreateEntry(pdpt, pdptIndex(virtualAddress), true);
        if (!pd)
            return false;

        // Set 2MB page in page directory
        uint16_t pdIdx = pdIndex(virtualAddress);
        pd[pdIdx] = makeEntry(physicalAddress, flags | FLAG_PRESENT | FLAG_HUGE);

        invalidatePage(virtualAddress);
        return true;
    }

    bool unmap(uintptr_t virtualAddress)
    {
        virtualAddress &= ~static_cast<uintptr_t>(0xFFF);

        Entry* pml4 = getTableDirect(activePml4);
        if (!pml4)
            return false;

        // Walk page tables
        uint16_t pml4Idx = pml4Index(virtualAddress);
        if ((pml4[pml4Idx] & FLAG_PRESENT) == 0)
            return false;

        Entry* pdpt = getTableDirect(entryAddress(pml4[pml4Idx]));
        uint16_t pdptIdx = pdptIndex(virtualAddress);
        if ((pdpt[pdptIdx] & FLAG_PRESENT) == 0)
            return false;

        Entry* pd = getTableDirect(entryAddress(pdpt[pdptIdx]));
        uint16_t pdIdx = pdIndex(virtualAddress);
        if ((pd[pdIdx] & FLAG_PRESENT) == 0)
            return false;

        // Check for huge page
        if (pd[pdIdx] & FLAG_HUGE)
        {
            pd[pdIdx] = 0;
            invalidatePage(virtualAddress);
            return true;
        }

        Entry* pt = getTableDirect(entryAddress(pd[pdIdx]));
        uint16_t ptIdx = ptIndex(virtualAddress);
        if ((pt[ptIdx] & FLAG_PRESENT) == 0)
            return false;

        pt[ptIdx] = 0;
        invalidatePage(virtualAddress);
        return true;
    }

    bool isMapped(uintptr_t virtualAddress)
    {
        return getFlags(virtualAddress) != 0;
    }

    uintptr_t virtualToPhysical(uintptr_t virtualAddress)
    {
        Entry* pml4 = getTableDirect(activePml4);
        if (!pml4)
            return 0;

        uint16_t pml4Idx = pml4Index(virtualAddress);
        if ((pml4[pml4Idx] & FLAG_PRESENT) == 0)
            return 0;

        Entry* pdpt = getTableDirect(entryAddress(pml4[pml4Idx]));
        uint16_t pdptIdx = pdptIndex(virtualAddress);
        if ((pdpt[pdptIdx] & FLAG_PRESENT) == 0)
            return 0;

        Entry* pd = getTableDirect(entryAddress(pdpt[pdptIdx]));
        uint16_t pdIdx = pdIndex(virtualAddress);
        if ((pd[pdIdx] & FLAG_PRESENT) == 0)
            return 0;

        // Check for 2MB huge page
        if (pd[pdIdx] & FLAG_HUGE)
        {
            uintptr_t physBase = entryAddress(pd[pdIdx]);
            uintptr_t offset = virtualAddress & 0x1FFFFF;
            return physBase + offset;
        }

        Entry* pt = getTableDirect(entryAddress(pd[pdIdx]));
        uint16_t ptIdx = ptIndex(virtualAddress);
        if ((pt[ptIdx] & FLAG_PRESENT) == 0)
            return 0;

        uintptr_t physBase = entryAddress(pt[ptIdx]);
        uintptr_t offset = pageOffset(virtualAddress);
        return physBase + offset;
    }

    uint64_t getFlags(uintptr_t virtualAddress)
    {
        Entry* pml4 = getTableDirect(activePml4);
        if (!pml4)
            return 0;

        uint16_t pml4Idx = pml4Index(virtualAddress);
        if ((pml4[pml4Idx] & FLAG_PRESENT) == 0)
            return 0;

        Entry* pdpt = getTableDirect(entryAddress(pml4[pml4Idx]));
        uint16_t pdptIdx = pdptIndex(virtualAddress);
        if ((pdpt[pdptIdx] & FLAG_PRESENT) == 0)
            return 0;

        Entry* pd = getTableDirect(entryAddress(pdpt[pdptIdx]));
        uint16_t pdIdx = pdIndex(virtualAddress);
        if ((pd[pdIdx] & FLAG_PRESENT) == 0)
            return 0;

        if (pd[pdIdx] & FLAG_HUGE)
            return pd[pdIdx] & ~ADDRESS_MASK;

        Entry* pt = getTableDirect(entryAddress(pd[pdIdx]));
        uint16_t ptIdx = ptIndex(virtualAddress);
        if ((pt[ptIdx] & FLAG_PRESENT) == 0)
            return 0;

        return pt[ptIdx] & ~ADDRESS_MASK;
    }

    uintptr_t createPml4()
    {
        return allocateTable();
    }

    void destroyPml4(uintptr_t pml4Physical)
    {
        Entry* pml4 = getTableDirect(pml4Physical);
        if (!pml4)
            return;

        // Free all PDPTs
        for (uint64_t i = 0; i < ENTRIES_PER_TABLE; ++i)
        {
            if ((pml4[i] & FLAG_PRESENT) == 0)
                continue;

            // Skip recursive entry
            if (i == RECURSIVE_INDEX)
                continue;

            Entry* pdpt = getTableDirect(entryAddress(pml4[i]));

            // Free all PDs
            for (uint64_t j = 0; j < ENTRIES_PER_TABLE; ++j)
            {
                if ((pdpt[j] & FLAG_PRESENT) == 0)
                    continue;

                Entry* pd = getTableDirect(entryAddress(pdpt[j]));

                // Free all PTs (skip huge pages)
                for (uint64_t k = 0; k < ENTRIES_PER_TABLE; ++k)
                {
                    if ((pd[k] & FLAG_PRESENT) == 0 || (pd[k] & FLAG_HUGE))
                        continue;

                    freeTable(entryAddress(pd[k]));
                }

                freeTable(entryAddress(pdpt[j]));
            }

            freeTable(entryAddress(pml4[i]));
        }

        freeTable(pml4Physical);
    }

    bool identityMap(uintptr_t startAddress, uint64_t size, uint64_t flags)
    {
        return mapRange(startAddress, startAddress, size, flags);
    }

    bool mapRange(uintptr_t virtualStart, uintptr_t physicalStart, uint64_t size, uint64_t flags)
    {
        // Align to page boundaries
        uintptr_t alignedVirt = virtualStart & ~static_cast<uintptr_t>(0xFFF);
        uintptr_t alignedPhys = physicalStart & ~static_cast<uintptr_t>(0xFFF);
        uint64_t alignedSize = ((virtualStart + size + 0xFFF) & ~static_cast<uintptr_t>(0xFFF)) - alignedVirt;

        for (uint64_t offset = 0; offset < alignedSize; offset += PAGE_SIZE_4KB)
        {
            if (!map(alignedVirt + offset, alignedPhys + offset, flags))
                return false;
        }

        return true;
    }

    void unmapRange(uintptr_t virtualStart, uint64_t size)
    {
        uintptr_t alignedVirt = virtualStart & ~static_cast<uintptr_t>(0xFFF);
        uint64_t alignedSize = ((virtualStart + size + 0xFFF) & ~static_cast<uintptr_t>(0xFFF)) - alignedVirt;

        for (uint64_t offset = 0; offset < alignedSize; offset += PAGE_SIZE_4KB)
        {
            unmap(alignedVirt + offset);
        }
    }
}
