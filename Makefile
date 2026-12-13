# Compiler and linker settings
AS = nasm
CXX = x86_64-elf-g++
LD = x86_64-elf-ld

# Flags
ASFLAGS = -f elf64
CXXFLAGS = -m64 -mcmodel=kernel -ffreestanding -fno-exceptions -fno-rtti -nostdlib -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -Wall -Wextra -O2 -I$(KERNEL_DIR)
LDFLAGS = -n -T linker.ld -nostdlib

# Directories
BUILD_DIR = build
BOOT_DIR = boot
KERNEL_DIR = kernel

# Source files
BOOT_ASM = $(BOOT_DIR)/boot.asm
KERNEL_ASM = $(KERNEL_DIR)/interrupts.asm $(KERNEL_DIR)/syscall.asm

KERNEL_CPP = $(shell find $(KERNEL_DIR) -name '*.cpp' -o -name '*.cc')

# Object files
BOOT_OBJ = $(BUILD_DIR)/boot.o
KERNEL_ASM_OBJS = $(BUILD_DIR)/interrupts.o $(BUILD_DIR)/syscall.o
KERNEL_CPP_OBJS = $(patsubst %.cpp,$(BUILD_DIR)/%.o,$(patsubst %.cc,$(BUILD_DIR)/%.o,$(KERNEL_CPP)))

# Output
KERNEL_BIN = $(BUILD_DIR)/kernel.bin
ISO_DIR = $(BUILD_DIR)/iso
ISO_BOOT_DIR = $(ISO_DIR)/boot
ISO_GRUB_DIR = $(ISO_BOOT_DIR)/grub
ISO_FILE = kaler_os.iso

# Targets
.PHONY: all clean run run-window run-fullscreen run-big iso

all: $(ISO_FILE)

# Create build directories
$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)
	mkdir -p $(BUILD_DIR)/$(KERNEL_DIR)
	mkdir -p $(BUILD_DIR)/$(KERNEL_DIR)/memory
	mkdir -p $(BUILD_DIR)/$(KERNEL_DIR)/shell

$(BOOT_OBJ): $(BOOT_ASM) | $(BUILD_DIR)
	$(AS) $(ASFLAGS) $< -o $@

$(BUILD_DIR)/interrupts.o: $(KERNEL_DIR)/interrupts.asm | $(BUILD_DIR)
	$(AS) $(ASFLAGS) $< -o $@

$(BUILD_DIR)/syscall.o: $(KERNEL_DIR)/syscall.asm | $(BUILD_DIR)
	$(AS) $(ASFLAGS) $< -o $@

$(BUILD_DIR)/%.o: %.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.cc | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(KERNEL_BIN): $(BOOT_OBJ) $(KERNEL_ASM_OBJS) $(KERNEL_CPP_OBJS)
	$(LD) $(LDFLAGS) -o $@ $^

$(ISO_FILE): $(KERNEL_BIN)
	mkdir -p $(ISO_GRUB_DIR)
	cp $(KERNEL_BIN) $(ISO_BOOT_DIR)/kernel.bin
	echo 'set timeout=0' > $(ISO_GRUB_DIR)/grub.cfg
	echo 'set default=0' >> $(ISO_GRUB_DIR)/grub.cfg
	echo '' >> $(ISO_GRUB_DIR)/grub.cfg
	echo 'insmod all_video' >> $(ISO_GRUB_DIR)/grub.cfg
	echo 'set gfxmode=1280x800x32' >> $(ISO_GRUB_DIR)/grub.cfg
	echo 'set gfxpayload=keep' >> $(ISO_GRUB_DIR)/grub.cfg
	echo '' >> $(ISO_GRUB_DIR)/grub.cfg
	echo 'menuentry "KALER OS" {' >> $(ISO_GRUB_DIR)/grub.cfg
	echo '    multiboot2 /boot/kernel.bin' >> $(ISO_GRUB_DIR)/grub.cfg
	echo '    boot' >> $(ISO_GRUB_DIR)/grub.cfg
	echo '}' >> $(ISO_GRUB_DIR)/grub.cfg
	i686-elf-grub-mkrescue -o $(ISO_FILE) $(ISO_DIR)

run: $(ISO_FILE)
	qemu-system-x86_64 -boot d -cdrom $(ISO_FILE) -m 512M -display cocoa,full-screen=on,zoom-to-fit=on -vga std

# Run with QEMU in a window
run-window: $(ISO_FILE)
	qemu-system-x86_64 -boot d -cdrom $(ISO_FILE) -m 512M -display cocoa,zoom-to-fit=on -vga std

# Run with QEMU in fullscreen (fonts will be largest)
run-fullscreen: $(ISO_FILE)
	qemu-system-x86_64 -boot d -cdrom $(ISO_FILE) -m 512M -display cocoa,full-screen=on,zoom-to-fit=on -vga std

run-big: $(ISO_FILE)
	qemu-system-x86_64 -boot d -cdrom $(ISO_FILE) -m 512M -display cocoa,full-screen=on,zoom-to-fit=on -vga std

run-iso: $(ISO_FILE)
	qemu-system-x86_64 -cdrom $(ISO_FILE) -m 512M -display cocoa,zoom-to-fit=on -vga std -global VGA.vgamem_mb=16

clean:
	rm -rf $(BUILD_DIR) $(ISO_FILE)

iso: $(ISO_FILE)
