IMAGE   ?= esp32-pio
PORT    ?= /dev/ttyACM0
DIALOUT := $(shell getent group dialout | cut -d: -f3)

RUN = docker run --rm --user $$(id -u):$$(id -g) -e HOME=/tmp \
      -v pio-core:/pio-core -v "$$(pwd):/work" -w /work

.PHONY: image build upload

image:
	docker build -t $(IMAGE) .

build: image
	$(RUN) $(IMAGE) run

upload: image
	$(RUN) --device=$(PORT) --group-add $(DIALOUT) $(IMAGE) run -t upload --upload-port $(PORT)
