# Trabalho PC - LoRaMESH

Código do trabalho de comunicação LoRaMESH (rádios Radioenge) com ESP32, ESP8266 e Arduino Uno, enviando as medições por MQTT para um dashboard em Node-RED.

## Estrutura

| Pasta | O que é |
|---|---|
| `esp32-mqtt` | Gateway: lê o end device pela UART, consulta RSSI/SNR do rádio e publica no MQTT |
| `esp8266-end-device` | End device com sensor DHT e ultrassônico, envia por UART |
| `arduino-end-device` | End device equivalente em Arduino Uno |
| `esp32-config` | Grava a configuração (ID, senha, SF, BW, CR) nos rádios gateway/end device |
| `arduino-config` | Mesma configuração de rádio, usando Arduino Uno |
| `esp32-bridge` | Ponte serial USB <-> UART do rádio |
| `mqtt-nodered` | Mosquitto, Node-RED e logger em SQLite (docker compose) |
| `mqtt-nodered/analysis` | Scripts Python que geram a curva RSSI x distância a partir do banco e de um GPX |

## Requisitos

Só Docker e make. O PlatformIO roda dentro de um container.

## Firmwares

Dentro da pasta de cada firmware:

```
make build      # compila
make upload     # grava na placa (PORT=/dev/ttyACM0 por padrão)
make monitor    # monitor serial
```

No `esp32-mqtt`, antes de compilar:

```
make init
```

e edite `src/secrets.h` com o Wi-Fi e os dados do broker.

No `esp32-config`:

```
make gateway PASS=12345678
make end_device  PASS=12345678
```

`PASS` é a senha do rádio (1 a 9 dígitos). Dá para passar `EXTRA="-DLORA_SF=7 -DLORA_BW=2"` para mudar os parâmetros LoRa.

## Broker, Node-RED e logger

```
cd mqtt-nodered
cp logger/.env.example logger/.env      # usuário e senha do MQTT
docker run --rm -v "$PWD/mosquitto/config:/c" eclipse-mosquitto:2 \
  mosquitto_passwd -b -c /c/passwd esp32 SENHA
docker compose up -d --build
```

Use o mesmo usuário e senha em `logger/.env` e no `secrets.h` do ESP32. O Node-RED fica em `http://localhost:1880`; importe `nodered/flow-dashboard.json` pelo menu de importação.

O logger grava tudo que chega em `end_device/#`, `lora/#` e `esp32/#` no arquivo `logger/data/lora.db`.

## Curva RSSI x distância

```
cd mqtt-nodered/analysis
pip install -r requirements.txt
python curve.py --db ../logger/data/lora.db --gpx atividade.gpx
```

Sem `--gateway`, o gateway é o primeiro ponto do GPX.
