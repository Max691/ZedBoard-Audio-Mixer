CC = clang
CFLAGS ?= -O2
CPPFLAGS += -D_POSIX_C_SOURCE=200809L
WARNINGS = -std=c11 -Wall -Wextra -Wpedantic -Werror
BUILD ?= ../build/linux

.PHONY: all
all: $(BUILD)/mixer

$(BUILD):
	mkdir -p "$@"

$(BUILD)/mixer: mixer.c udp_audio.c mixer_hw.c oled.c udp_audio.h mixer_hw.h oled.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(LDFLAGS) -pthread -o "$@" mixer.c udp_audio.c mixer_hw.c oled.c
