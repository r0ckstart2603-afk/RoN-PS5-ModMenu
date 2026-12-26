PS5_PAYLOAD_SDK ?= /home/antigravity/ps5-payload-sdk
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk

ELF     := RoN_ModMenu_v1.7.elf
SRCS    := main.c ue5.c mods.c menu.c webui.c
OBJS    := $(SRCS:.c=.o)

CFLAGS  := -O2 -Wall -Wextra -Wno-unused-function -fno-builtin-sinf -fno-builtin-cosf -fno-builtin-memcpy -fno-builtin-memset -std=gnu11
LDFLAGS := -lkernel -lScePad -lSceUserService -lpthread

all: $(ELF)

%.o: %.c offsets.h ue5.h mods.h menu.h webui.h
	$(CC) $(CFLAGS) -c -o $@ $<

$(ELF): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

clean:
	rm -f $(OBJS) $(ELF)

.PHONY: all clean
