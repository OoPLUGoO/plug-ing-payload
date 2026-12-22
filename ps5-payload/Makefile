PS5_HOST ?= 192.168.1.167
PS5_PORT ?= 9021

ifdef PS5_PAYLOAD_SDK
    include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
endif

ELF     := [PLUG]-ing - Payload.elf
SRCS    := src/main.c src/json_util.c src/logger.c src/config.c src/presets.c \
           src/scanner.c src/elf_sender.c src/app_launcher.c src/media_shortcut.c \
           src/proc_manager.c src/autoload.c src/sequence.c src/http_server.c
ASMS    := src/media_assets.S
CFLAGS  := -std=c11 -Os -ffunction-sections -fdata-sections -Wall -Wextra -Wno-unused-parameter
LDFLAGS := -Wl,--gc-sections -Wl,--strip-debug -Wl,--no-as-needed \
           -lSceIpmi -lSceAppInstUtil -lSceSystemService -lSceUserService -lpthread

.PHONY: all assets clean deploy host-test

all: assets
	$(CC) $(CFLAGS) -o "$(ELF)" $(SRCS) $(ASMS) $(LDFLAGS)

assets:
	python3 tools/pack_assets.py

host-test: assets
	cc -DHOST_TEST -std=c11 -O2 -Wall -Wextra -Wno-unused-parameter -o plug-ing-payload-host $(SRCS) -lpthread

deploy: all
	$(PS5_DEPLOY) -h $(PS5_HOST) -p $(PS5_PORT) "$(ELF)"

clean:
	rm -rf build "$(ELF)" plug-ing-payload-host
