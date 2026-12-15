IMAGE   ?= esp32-pio
PORT    ?= /dev/ttyACM0
PASS    ?=
EXTRA   ?=
DIALOUT := $(shell getent group dialout | cut -d: -f3)

RUN = docker run --rm --user $$(id -u):$$(id -g) -e HOME=/tmp \
      -e LORA_PASSWORD=$(PASS) -e PLATFORMIO_BUILD_FLAGS="$(EXTRA)" \
      -v pio-core:/pio-core -v "$$(pwd):/work" -w /work

.PHONY: help image test build-gateway build-end_device gateway end_device monitor

help:
	@echo "make test                       - testa o quadro/CRC contra o exemplo do manual"
	@echo "make gateway PASS=12345678       - grava firmware de config do GATEWAY (ID 0)"
	@echo "make end_device PASS=12345678     - grava firmware de config do END DEVICE (ID 1)"
	@echo "   EXTRA=\"-DLORA_SF=7 -DLORA_BW=2\"  opcional: SF 7..12, BW 0=125k 1=250k 2=500k, CR 1..4"
	@echo "make monitor                    - monitor serial (comandos: i, c, l)"

image:
	docker build -t $(IMAGE) .

test:
	docker run --rm -v "$$(pwd)/test:/t" -v "$$(pwd)/src:/s" -w /t gcc:13 \
	  sh -c 'g++ -std=c++17 -Wall -I/s test_proto.cpp -o /tmp/t && /tmp/t'

build-gateway build-end_device: build-%: image
	@test -n "$(PASS)" || (echo "defina PASS=<1 a 9 digitos>"; exit 1)
	$(RUN) $(IMAGE) run -e $*

gateway end_device: %: image
	@test -n "$(PASS)" || (echo "defina PASS=<1 a 9 digitos>"; exit 1)
	$(RUN) --device=$(PORT) --group-add $(DIALOUT) $(IMAGE) run -e $@ -t upload --upload-port $(PORT)

monitor: image
	$(RUN) -it --device=$(PORT) --group-add $(DIALOUT) $(IMAGE) device monitor -p $(PORT) -b 115200
