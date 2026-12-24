BUILD_DIR := build

CC      := mips-n64-gcc
LD      := mips-n64-ld
OBJCOPY := mips-n64-objcopy
SIZE    := mips-n64-size

N64_INC := /usr/include/n64
N64_LIB := /usr/lib/n64
GCC_LIB := /opt/crashsdk/lib/gcc/mips64-elf/12.2.0
NEW_LIB := /opt/crashsdk/mips64-elf/lib

CFLAGS := \
	-std=gnu11 -O2 -Wall -Wextra -Wno-unused-parameter \
	-mabi=32 -march=vr4300 -mtune=vr4300 -mfix4300 -G 0 \
	-mno-abicalls -fno-PIC -ffreestanding \
	-DF3DEX_GBI_2 -D_FINALROM -DNDEBUG -D_MIPS_SZLONG=32 \
	-I$(N64_INC) -I$(N64_INC)/PR -Isrc -I$(BUILD_DIR)

ASFLAGS := \
	-x assembler-with-cpp \
	-mabi=32 -march=vr4300 -mtune=vr4300 -mfix4300 -G 0 \
	-mno-abicalls -fno-PIC

C_SRC := \
	src/main.c \
	src/syscalls.c \
	src/input.c \
	src/game.c \
	src/world/biome.c \
	src/world/road.c \
	src/world/traffic.c \
	src/sim/economy.c \
	src/sim/truck.c \
	src/render/renderer.c \
	src/render/road_mesh.c \
	src/render/scene.c \
	src/ui/ui_gfx.c \
	src/ui/hud.c \
	src/ui/minimap.c \
	src/ui/menu.c \
	src/audio/sfx.c \
	src/save/save.c

OBJS := \
	$(BUILD_DIR)/boot.o \
	$(BUILD_DIR)/gen_assets.o \
	$(C_SRC:src/%.c=$(BUILD_DIR)/%.o)

UCODE_OBJS := \
	$(N64_LIB)/PR/rspboot.o \
	$(N64_LIB)/PR/gspF3DEX2.fifo.o

all: trucksim64.z64

# Step 1: Generate procedural F3DEX2 assets (textures, font, meshes, SFX)
$(BUILD_DIR)/gen_assets.h $(BUILD_DIR)/gen_assets.c: tools/gen_assets.py
	@mkdir -p $(BUILD_DIR)
	@echo "    [ASSETS] Generating F3DEX2 textures, font, meshes, and PCM SFX..."
	python3 tools/gen_assets.py

# Step 2: Assemble boot stub
$(BUILD_DIR)/boot.o: src/boot.S
	@mkdir -p $(dir $@)
	@echo "    [AS] $<"
	$(CC) $(ASFLAGS) -c $< -o $@

# Step 3: Compile generated assets & C sources
$(BUILD_DIR)/gen_assets.o: $(BUILD_DIR)/gen_assets.c $(BUILD_DIR)/gen_assets.h
	@echo "    [CC] $<"
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: src/%.c $(BUILD_DIR)/gen_assets.h
	@mkdir -p $(dir $@)
	@echo "    [CC] $<"
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# Step 4: Link ELF with libultra_rom + F3DEX2 microcode
$(BUILD_DIR)/trucksim64.elf: $(OBJS) n64.ld
	@echo "    [LD] $@"
	$(LD) --no-check-sections -T n64.ld -Map $(BUILD_DIR)/trucksim64.map -o $@ \
		$(OBJS) $(UCODE_OBJS) \
		-L$(N64_LIB) -L$(NEW_LIB) -L$(GCC_LIB) \
		--start-group -lultra_rom -lm -lgcc --end-group
	$(SIZE) $@

# Step 5: Extract flat binary & package CIC-6102 .z64 ROM with valid CRC1/CRC2
$(BUILD_DIR)/trucksim64.bin: $(BUILD_DIR)/trucksim64.elf
	@echo "    [BIN] $@"
	$(OBJCOPY) -O binary $< $@

trucksim64.z64: $(BUILD_DIR)/trucksim64.bin tools/make_rom.py
	@echo "    [ROM] $@ (CIC-6102 + F3DEX2 + EEPROM 4K)"
	python3 tools/make_rom.py $(N64_LIB)/PR/bootcode/boot.6102 $< $@
	makemask $@

docker:
	./scripts/build.sh

clean:
	rm -rf $(BUILD_DIR) filesystem assets trucksim64.z64

-include $(wildcard $(BUILD_DIR)/*.d $(BUILD_DIR)/*/*.d)

.PHONY: all clean docker
