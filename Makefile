# STM32F103VET6 最小裸机工程
#   make        生成 build/f103_base.bin（可直接经 B-Link 烧录）
#   make clean

TARGET  := f103_base
BUILD   := build
CROSS   := arm-none-eabi-
CC      := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
SIZE    := $(CROSS)size

SRCS := src/startup_stm32f103.c src/timebase.c src/traj.c src/motor.c src/main.c
OBJS := $(patsubst src/%.c,$(BUILD)/%.o,$(SRCS))

CFLAGS := -mcpu=cortex-m3 -mthumb -Os -g3 -std=c11 \
          -Wall -Wextra -ffunction-sections -fdata-sections \
          -fno-builtin -ffreestanding -nostdlib -Isrc

LDFLAGS := -T stm32f103xe.ld -nostdlib -Wl,--gc-sections -Wl,--build-id=none \
           -Wl,-Map=$(BUILD)/$(TARGET).map -Wl,--print-memory-usage

all: $(BUILD)/$(TARGET).bin

$(BUILD):
	@mkdir -p $@

$(BUILD)/%.o: src/%.c $(wildcard src/*.h) | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/$(TARGET).elf: $(OBJS) stm32f103xe.ld | $(BUILD)
	$(CC) $(CFLAGS) $(LDFLAGS) $(OBJS) -lgcc -o $@

$(BUILD)/$(TARGET).bin: $(BUILD)/$(TARGET).elf
	$(OBJCOPY) -O binary $< $@
	$(SIZE) $<

clean:
	rm -rf $(BUILD)

.PHONY: all clean
