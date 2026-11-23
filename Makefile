# tiny-console — build & flash helpers (wraps arduino-cli + the sketch.yaml profiles)
#
#   make            build the console
#   make flash      build + upload the console
#   make monitor    serial monitor (115200)
#   make flash SKETCH=hwtest     same, for the hardware test
#   make flash PORT=/dev/ttyACM0 use a specific port

SKETCH ?= console
PORT   ?= $(shell arduino-cli board list 2>/dev/null | grep -m1 -oE '/dev/(cu\.usbmodem|ttyACM)[^ ]+|COM[0-9]+')

.PHONY: build flash monitor ports setup clean

build:
	arduino-cli compile $(SKETCH)

flash: build
	@test -n "$(PORT)" || { echo "No board found. Plug it in (or hold BOOT, tap RESET, release BOOT) and retry, or pass PORT=..."; exit 1; }
	arduino-cli upload -p $(PORT) $(SKETCH)

monitor:
	@test -n "$(PORT)" || { echo "No board found. Pass PORT=..."; exit 1; }
	arduino-cli monitor -p $(PORT) -c baudrate=115200

ports:
	arduino-cli board list

# One-time setup: register the ESP32 board index. The pinned core and
# library versions from sketch.yaml are installed automatically on first build.
setup:
	arduino-cli config init 2>/dev/null || true
	arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
	arduino-cli core update-index

clean:
	rm -rf $(SKETCH)/build
