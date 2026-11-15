# Firmware OBD-BR (ESP32-C6 / ESP32-S3)

Adaptador OBD-II que responde como um ELM327 pela USB e por BLE. Funciona com o app OBD Brasil, com o `captura.py` e com apps como o Torque. Montagem e ligações: `MONTAGEM.md`.

## Gravar

1. Arduino IDE → Preferências → URLs adicionais:
   `https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json`
2. Gerenciador de placas: instale **esp32 (Espressif) 3.1 ou mais novo** (precisa da API de dois controladores CAN).
3. Abra `obd-esp32.ino` e configure:
   - Placa: **ESP32C6 Dev Module** (ou ESP32S3 Dev Module; no S3, **USB Mode: Hardware CDC and JTAG**, que é o padrão)
   - "USB CDC On Boot" pode ficar como estiver: o USB nativo funciona com ou sem ele
4. Ligue pela porta USB **nativa** da nanoESP32-C6 e clique em Carregar. Se não gravar, segure BOOT, aperte RESET e solte BOOT.

## Saídas de dados

| Canal | No PC / celular | Observação |
|---|---|---|
| **USB nativo do ESP32** | `/dev/ttyACM0` (Linux), COMx (Windows) | Sempre ativo. A velocidade configurada é ignorada |
| USB do CH343 (2ª porta USB-C da nanoESP32-C6) | `/dev/ttyUSB0` / COMx | 38400 baud |
| BLE | Dispositivo **OBD-BR** | Serviço FFF0 (FFF1 notifica, FFF2 recebe) |

Os três funcionam ao mesmo tempo; cada resposta volta pelo canal de onde veio o comando. No Linux, o usuário precisa estar no grupo `dialout` para abrir as portas USB.

## Testar sem o carro

No Monitor Serial (38400, final de linha **CR**):

```
ATZ      → ELM327 v1.5
ATI      → ELM327 v1.5
AT@1     → OBD-BR ESP32
ATRV     → tensão (aparece ~0 V sem o divisor ligado)
0100     → SEARCHING... / UNABLE TO CONNECT   (normal sem carro)
```

No celular ou no notebook deve aparecer o dispositivo BLE **OBD-BR**.

## Primeira vez no carro

1. Com o multímetro na bateria, calibre a tensão: `ATCV1260` (se o multímetro mostrar 12,60 V). Fica gravado; `ATCV0000` desfaz.
2. Pelo app (botão Bluetooth LE ou USB / Serial) ou pelo script:
   `~/.venv-obd/bin/python ~/Downloads/captura.py <MAC do OBD-BR> --ble`
3. Para a MS-CAN da Ford (painel, carroceria): `ATSPB` e depois `ATSH720` (painel), por exemplo. Para voltar ao motor: `ATSP0`.

## Comandos

| Comando | Faz |
|---|---|
| `ATZ`, `ATD`, `ATI`, `AT@1` | Reinicia, padrões, versão, descrição |
| `ATE`, `ATL`, `ATS`, `ATH` 0/1 | Eco, quebra de linha, espaços, cabeçalhos |
| `ATSP`/`ATTP` 0, 6–9, Ax, **B** | Protocolo: 0 = auto, 6/8 = 11 bits 500/250k, 7/9 = 29 bits, **B = MS-CAN Ford 125k (OBD 3/11)** |
| `ATDP`, `ATDPN` | Protocolo atual |
| `ATSH` xxx / xxxxxx / xxxxxxxx, `ATCP` hh | Cabeçalho de envio (11 ou 29 bits) |
| `ATCRA` xxx (X = qualquer), `ATAR` | Filtro de resposta |
| `ATCAF` 0/1, `ATCFC` 0/1, `ATFCSH` | Formatação ISO-TP, controle de fluxo, cabeçalho do controle de fluxo |
| `ATST` hh, `ATAT` 0/1/2 | Tempo limite (hh × 4 ms) e espera adaptativa |
| `ATRV`, `ATCV` dddd | Tensão e calibração |
| `ATMA` | Mostra todo o tráfego da rede escolhida até chegar um caractere (formato ELM) |
| `ATMAB` | Mostra o tráfego **das duas redes ao mesmo tempo**, cada linha com `HS ` ou `MS ` na frente |
| `ATCS` | Contadores de erro de cada rede ligada |
| `ATPC` | Desliga o CAN |
| `010C1` | Dígito final = nº de respostas esperadas (mais rápido) |

Respostas longas (VIN `0902`, calibração `0904`, CVN `0906`, modo 06, As-Built `22DE00`) são montadas com controle de fluxo automático. Respostas "aguarde" (7F xx 78) estendem a espera para 5 s.

## Teste no PC

`teste-pc/` compila o firmware no PC com dublês do Arduino, do BLE e do driver CAN, mais uma central simulada (motor em 7E0/7E8 e painel Ford em 720/728). Ele verifica a busca automática, as respostas longas com controle de fluxo, o pedido em vários quadros, os cabeçalhos, a troca para MS-CAN, a calibração da tensão e a UART:

```
cd teste-pc && g++ -std=gnu++2a -I. -o /tmp/sim sim.cpp && /tmp/sim
```

Rode de novo depois de mexer no firmware. O Arduino IDE ignora essa pasta.

## Limitações

- Só CAN (sem K-line ou J1850). O Fiesta e quase todo carro a partir de ~2008 usam CAN.
- **Duas redes ao mesmo tempo (C6):** a rede do protocolo escolhido (`ATSP6` = HS-CAN, `ATSPB` = MS-CAN) fica em modo normal e recebe os pedidos; a outra fica **só escutando**: não transmite nem confirma quadros, então não atrapalha nem um carro que não use CAN 125k nos pinos 3/11. Trocar de rede é só `ATSP`, sem perder a outra.
- No S3 (um controlador), só a rede escolhida fica ligada.
- Ainda não foi compilado com o toolchain real do ESP32 nem testado na placa: só no teste do PC. Se a IDE apontar erro, me mande a mensagem.
