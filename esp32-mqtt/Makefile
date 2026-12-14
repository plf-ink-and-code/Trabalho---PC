IMAGE   ?= esp32-pio
PORT    ?= /dev/ttyACM0
BAUD    ?= 115200
DIALOUT := $(shell getent group dialout | cut -d: -f3)

RUN = docker run --rm --user $$(id -u):$$(id -g) \
      -e HOME=/tmp \
      -v pio-core:/pio-core \
      -v "$$(pwd):/work" -w /work

.PHONY: help image init build upload monitor clean

help:
	@echo "make init     - cria src/secrets.h a partir do exemplo"
	@echo "make build    - compila"
	@echo "make upload   - compila e grava no ESP32 (PORT=$(PORT))"
	@echo "make monitor  - monitor serial (Ctrl+C para sair)"
	@echo "make clean    - limpa build"

image:
	docker build -t $(IMAGE) .

init:
	@test -f src/secrets.h || cp src/secrets.h.example src/secrets.h
	@echo "Edite src/secrets.h com SSID e senha do Wi-Fi"

build: image
	$(RUN) $(IMAGE) run

upload: image
	$(RUN) --device=$(PORT) --group-add $(DIALOUT) $(IMAGE) run -t upload --upload-port $(PORT)

monitor: image
	$(RUN) -it --device=$(PORT) --group-add $(DIALOUT) $(IMAGE) device monitor -p $(PORT) -b $(BAUD)

clean: image
	$(RUN) $(IMAGE) run -t clean
