#include "console.hpp"

#include "font8x16.hpp"
#include "memory/paging.hpp"

namespace
{

    constexpr uint16_t CONSOLE_SCALE = 2;

    constexpr uint16_t MAX_COLUMNS = 160;
    constexpr uint16_t MAX_ROWS = 64;

    constexpr uintptr_t VGA_TEXT_ADDRESS = 0xB8000;

    struct [[gnu::packed]] MultibootTag
    {
        uint32_t type;
        uint32_t size;
    };

    struct [[gnu::packed]] FramebufferTag
    {
        uint32_t type;
        uint32_t size;
        uint64_t address;
        uint32_t pitch;
        uint32_t width;
        uint32_t height;
        uint8_t bpp;
        uint8_t framebufferType;
        uint16_t reserved;
    };

    struct [[gnu::packed]] ColorInfo
    {
        uint8_t redPosition;
        uint8_t redMask;
        uint8_t greenPosition;
        uint8_t greenMask;
        uint8_t bluePosition;
        uint8_t blueMask;
    };

    constexpr uint32_t PALETTE[16] =
    {
        0x000000, 0x0000AA, 0x00AA00, 0x00AAAA,
        0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
        0x555555, 0x5555FF, 0x55FF55, 0x55FFFF,
        0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF
    };

    volatile uint16_t* textMemory =
        reinterpret_cast<volatile uint16_t*>(VGA_TEXT_ADDRESS);

    volatile uint8_t* screen = nullptr;

    uint32_t screenPitch = 0;
    uint32_t screenWidth = 0;
    uint32_t screenHeight = 0;

    uint8_t screenBpp = 32;

    uint8_t redPosition = 16;
    uint8_t redMask = 8;
    uint8_t greenPosition = 8;
    uint8_t greenMask = 8;
    uint8_t bluePosition = 0;
    uint8_t blueMask = 8;

    bool textMode = true;

    uint16_t scale = CONSOLE_SCALE;
    uint16_t columns = 80;
    uint16_t rows = 25;

    uint16_t textBuffer[MAX_COLUMNS * MAX_ROWS];

    uint16_t cursorRow = 0;
    uint16_t cursorColumn = 0;
    uint16_t previousCursorRow = 0;
    uint16_t previousCursorColumn = 0;
    bool cursorDrawn = false;

    uint8_t color = 0x07;

    bool mapFramebuffer(uintptr_t address, uintptr_t size)
    {
        constexpr uintptr_t PAGE_SIZE = 0x200000; // 2MB

        if (size == 0)
            size = 1;

        uintptr_t first = address & ~(PAGE_SIZE - 1);
        uintptr_t last =
            (address + size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);

        // Map framebuffer using 2MB huge pages
        for (uintptr_t page = first; page < last; page += PAGE_SIZE)
        {
            if (!Paging::mapHuge2MB(page, page,
                Paging::FLAG_PRESENT | Paging::FLAG_WRITABLE | Paging::FLAG_NOCACHE))
            {
                return false;
            }
        }

        return true;
    }

    uint16_t makeEntry(char c, uint8_t attribute)
    {
        return static_cast<uint16_t>(static_cast<uint8_t>(c))
             | (static_cast<uint16_t>(attribute) << 8);
    }

    const uint8_t* glyphFor(char c)
    {
        if (c >= Font8x16::FIRST_CHAR &&
            c < Font8x16::FIRST_CHAR + Font8x16::GLYPH_COUNT)
        {
            return Font8x16::GLYPHS[c - Font8x16::FIRST_CHAR];
        }

        return Font8x16::GLYPHS['?' - Font8x16::FIRST_CHAR];
    }

    uint32_t pixelColor(uint8_t index)
    {
        uint32_t rgb = PALETTE[index & 0x0F];

        uint32_t red = (rgb >> 16) & 0xFF;
        uint32_t green = (rgb >> 8) & 0xFF;
        uint32_t blue = rgb & 0xFF;

        if (redMask <= 8)
            red >>= 8 - redMask;
        else
            red <<= redMask - 8;

        if (greenMask <= 8)
            green >>= 8 - greenMask;
        else
            green <<= greenMask - 8;

        if (blueMask <= 8)
            blue >>= 8 - blueMask;
        else
            blue <<= blueMask - 8;

        red &= (1u << redMask) - 1;
        green &= (1u << greenMask) - 1;
        blue &= (1u << blueMask) - 1;

        return (red << redPosition)
             | (green << greenPosition)
             | (blue << bluePosition);
    }

    void putPixel(uint32_t x, uint32_t y, uint32_t value)
    {
        if (x >= screenWidth || y >= screenHeight)
            return;

        uint8_t* pixel =
            const_cast<uint8_t*>(screen) + y * screenPitch + x * (screenBpp / 8);

        if (screenBpp == 32)
        {
            *reinterpret_cast<volatile uint32_t*>(pixel) = value;
        }
        else if (screenBpp == 24)
        {
            pixel[0] = static_cast<uint8_t>(value);
            pixel[1] = static_cast<uint8_t>(value >> 8);
            pixel[2] = static_cast<uint8_t>(value >> 16);
        }
        else if (screenBpp == 16)
        {
            *reinterpret_cast<volatile uint16_t*>(pixel) =
                static_cast<uint16_t>(value);
        }
    }

    void fillRect(
        uint32_t x,
        uint32_t y,
        uint32_t width,
        uint32_t height,
        uint32_t value
    )
    {
        uint32_t maxX = x + width;
        uint32_t maxY = y + height;

        if (maxX > screenWidth)
            maxX = screenWidth;

        if (maxY > screenHeight)
            maxY = screenHeight;

        for (uint32_t row = y; row < maxY; ++row)
        {
            for (uint32_t column = x; column < maxX; ++column)
            {
                putPixel(column, row, value);
            }
        }
    }

    void fillScreen(uint32_t value)
    {
        fillRect(0, 0, screenWidth, screenHeight, value);
    }

    void drawCell(uint16_t row, uint16_t column, uint16_t entry)
    {
        if (row >= rows || column >= columns)
            return;

        if (textMode)
        {
            textMemory[row * columns + column] = entry;
            return;
        }

        uint8_t character = static_cast<uint8_t>(entry & 0xFF);
        uint8_t attribute = static_cast<uint8_t>(entry >> 8);

        uint32_t foreground = pixelColor(attribute & 0x0F);
        uint32_t background = pixelColor((attribute >> 4) & 0x0F);

        const uint8_t* glyph = glyphFor(static_cast<char>(character));

        uint32_t cellWidth =
            static_cast<uint32_t>(Font8x16::WIDTH) * scale;
        uint32_t cellHeight =
            static_cast<uint32_t>(Font8x16::HEIGHT) * scale;

        uint32_t x = static_cast<uint32_t>(column) * cellWidth;
        uint32_t y = static_cast<uint32_t>(row) * cellHeight;

        fillRect(x, y, cellWidth, cellHeight, background);

        for (uint32_t fontRow = 0; fontRow < Font8x16::HEIGHT; ++fontRow)
        {
            uint8_t bits = glyph[fontRow];

            for (uint32_t fontColumn = 0;
                 fontColumn < Font8x16::WIDTH;
                 ++fontColumn)
            {
                if ((bits & (0x80 >> fontColumn)) == 0)
                    continue;

                fillRect(
                    x + fontColumn * scale,
                    y + fontRow * scale,
                    scale,
                    scale,
                    foreground
                );
            }
        }
    }

    void updateHardwareCursor()
    {
        uint16_t position = cursorRow * columns + cursorColumn;

        asm volatile(
            "outb %0, %1"
            :
            : "a"(static_cast<uint8_t>(0x0F)),
              "Nd"(static_cast<uint16_t>(0x3D4))
        );

        asm volatile(
            "outb %0, %1"
            :
            : "a"(static_cast<uint8_t>(position & 0xFF)),
              "Nd"(static_cast<uint16_t>(0x3D5))
        );

        asm volatile(
            "outb %0, %1"
            :
            : "a"(static_cast<uint8_t>(0x0E)),
              "Nd"(static_cast<uint16_t>(0x3D4))
        );

        asm volatile(
            "outb %0, %1"
            :
            : "a"(static_cast<uint8_t>(position >> 8)),
              "Nd"(static_cast<uint16_t>(0x3D5))
        );
    }

    void drawCursor()
    {
        if (textMode)
        {
            updateHardwareCursor();
            return;
        }

        uint32_t cellWidth =
            static_cast<uint32_t>(Font8x16::WIDTH) * scale;
        uint32_t cellHeight =
            static_cast<uint32_t>(Font8x16::HEIGHT) * scale;

        uint32_t x = static_cast<uint32_t>(cursorColumn) * cellWidth;
        uint32_t y = static_cast<uint32_t>(cursorRow) * cellHeight
                   + cellHeight - 2 * scale;

        fillRect(
            x,
            y,
            cellWidth,
            2 * scale,
            pixelColor(color & 0x0F)
        );

        previousCursorRow = cursorRow;
        previousCursorColumn = cursorColumn;
        cursorDrawn = true;
    }

    void eraseCursor()
    {
        if (textMode || !cursorDrawn)
            return;

        drawCell(
            previousCursorRow,
            previousCursorColumn,
            textBuffer[previousCursorRow * columns + previousCursorColumn]
        );

        cursorDrawn = false;
    }

    void updateCursor()
    {
        if (textMode)
        {
            updateHardwareCursor();
            return;
        }

        eraseCursor();
        drawCursor();
    }

    void redraw()
    {
        if (textMode)
        {
            for (uint16_t index = 0; index < columns * rows; ++index)
                textMemory[index] = textBuffer[index];

            return;
        }

        for (uint16_t row = 0; row < rows; ++row)
        {
            for (uint16_t column = 0; column < columns; ++column)
            {
                drawCell(
                    row,
                    column,
                    textBuffer[row * columns + column]
                );
            }
        }

        cursorDrawn = false;
    }

    void scroll()
    {
        if (cursorRow < rows)
            return;

        for (uint16_t row = 1; row < rows; ++row)
        {
            for (uint16_t column = 0; column < columns; ++column)
            {
                textBuffer[(row - 1) * columns + column] =
                    textBuffer[row * columns + column];
            }
        }

        for (uint16_t column = 0; column < columns; ++column)
        {
            textBuffer[(rows - 1) * columns + column] =
                makeEntry(' ', color);
        }

        cursorRow = rows - 1;
        redraw();
    }

    uint16_t clampDimension(uint16_t value, uint16_t limit)
    {
        return value < limit ? value : limit;
    }
}

namespace Console
{
    void initialize(uintptr_t multibootInfo)
    {
        textMode = true;
        textMemory =
            reinterpret_cast<volatile uint16_t*>(VGA_TEXT_ADDRESS);
        columns = 80;
        rows = 25;

        if (multibootInfo != 0)
        {
            auto* info = reinterpret_cast<uint8_t*>(multibootInfo);
            uint32_t totalSize =
                *reinterpret_cast<uint32_t*>(info);

            auto* tag = info + 8;
            auto* end = info + totalSize;

            while (tag + 8 <= end)
            {
                auto* header = reinterpret_cast<MultibootTag*>(tag);

                if (header->type == 0 || header->size < 8)
                    break;

                if (header->type == 8 && header->size >= 32)
                {
                    auto* framebuffer =
                        reinterpret_cast<FramebufferTag*>(header);

                    if (framebuffer->framebufferType == 1 &&
                        framebuffer->bpp >= 16 &&
                        framebuffer->width > 0 &&
                        framebuffer->height > 0 &&
                        mapFramebuffer(
                            static_cast<uintptr_t>(framebuffer->address),
                            static_cast<uintptr_t>(framebuffer->pitch)
                                * framebuffer->height
                        ))
                    {
                        screen = reinterpret_cast<volatile uint8_t*>(
                            static_cast<uintptr_t>(framebuffer->address)
                        );
                        screenPitch = framebuffer->pitch;
                        screenWidth = framebuffer->width;
                        screenHeight = framebuffer->height;
                        screenBpp = framebuffer->bpp;

                        auto* colorInfo =
                            reinterpret_cast<ColorInfo*>(tag + 32);

                        redPosition = colorInfo->redPosition;
                        redMask = colorInfo->redMask;
                        greenPosition = colorInfo->greenPosition;
                        greenMask = colorInfo->greenMask;
                        bluePosition = colorInfo->bluePosition;
                        blueMask = colorInfo->blueMask;

                        textMode = false;

                        uint16_t cellWidth =
                            Font8x16::WIDTH * scale;
                        uint16_t cellHeight =
                            Font8x16::HEIGHT * scale;

                        columns = clampDimension(
                            static_cast<uint16_t>(
                                screenWidth / cellWidth
                            ),
                            MAX_COLUMNS
                        );
                        rows = clampDimension(
                            static_cast<uint16_t>(
                                screenHeight / cellHeight
                            ),
                            MAX_ROWS
                        );
                    }
                    else if (framebuffer->framebufferType == 2)
                    {
                        textMemory =
                            reinterpret_cast<volatile uint16_t*>(
                                static_cast<uintptr_t>(
                                    framebuffer->address
                                )
                            );

                        columns = clampDimension(
                            static_cast<uint16_t>(framebuffer->width),
                            MAX_COLUMNS
                        );
                        rows = clampDimension(
                            static_cast<uint16_t>(framebuffer->height),
                            MAX_ROWS
                        );
                    }

                    break;
                }

                tag += (header->size + 7) & ~uint32_t(7);
            }
        }

        if (columns == 0)
            columns = 80;

        if (rows == 0)
            rows = 25;

        clear();
    }

    void clear()
    {
        for (uint16_t index = 0; index < columns * rows; ++index)
            textBuffer[index] = makeEntry(' ', color);

        if (textMode)
        {
            for (uint16_t index = 0; index < columns * rows; ++index)
                textMemory[index] = textBuffer[index];
        }
        else
        {
            fillScreen(pixelColor((color >> 4) & 0x0F));
        }

        cursorRow = 0;
        cursorColumn = 0;
        cursorDrawn = false;
        updateCursor();
    }

    void putChar(char c)
    {
        if (c == '\n')
        {
            cursorColumn = 0;
            ++cursorRow;

            scroll();
            updateCursor();
            return;
        }

        if (c == '\r')
        {
            cursorColumn = 0;
            updateCursor();
            return;
        }

        if (c == '\b')
        {
            if (cursorColumn > 0)
            {
                --cursorColumn;

                textBuffer[cursorRow * columns + cursorColumn] =
                    makeEntry(' ', color);

                drawCell(
                    cursorRow,
                    cursorColumn,
                    makeEntry(' ', color)
                );
            }

            updateCursor();
            return;
        }

        if (static_cast<uint8_t>(c) < 32)
            return;

        uint16_t entry = makeEntry(c, color);

        textBuffer[cursorRow * columns + cursorColumn] = entry;

        drawCell(cursorRow, cursorColumn, entry);

        ++cursorColumn;

        if (cursorColumn >= columns)
        {
            cursorColumn = 0;
            ++cursorRow;
        }

        scroll();
        updateCursor();
    }

    void write(const char* str)
    {
        if (!str)
            return;

        while (*str)
        {
            putChar(*str);
            ++str;
        }
    }

    void writeLine(const char* str)
    {
        write(str);
        putChar('\n');
    }

    void writeHex(uint64_t value)
    {
        const char* hex = "0123456789ABCDEF";

        write("0x");

        for (int i = 15; i >= 0; --i)
        {
            putChar(hex[(value >> (i * 4)) & 0xF]);
        }
    }

    void writeDec(uint64_t value)
    {
        if (value == 0)
        {
            putChar('0');
            return;
        }

        char buffer[21];
        int index = 0;

        while (value > 0)
        {
            buffer[index++] =
                static_cast<char>('0' + (value % 10));

            value /= 10;
        }

        while (index > 0)
        {
            putChar(buffer[--index]);
        }
    }

    void setColor(uint8_t newColor)
    {
        color = newColor;
    }
}
