# Firmware OBD-BR (ESP32-C6 / ESP32-S3)

Adaptador OBD-II que responde como um ELM327 pela USB e por BLE. Funciona com o app OBD Brasil, com o `captura.py` e com apps como o Torque. Montagem e ligações: `MONTAGEM.md`.

## Gravar

1. Arduino IDE → Preferências → URLs adicionais:
   `https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json`
2. Gerenciador de placas: instale **esp32 (Espressif) 3.1 ou mais novo** (precisa da API de dois controladores CAN).
3. Abra `obd-esp32.ino` e configure:
   - Placa: **ESP32C6 Dev Module** (ou ESP32S3 Dev Module; no S3, **USB Mode: Hardware CDC and JTAG**, que é o padrão)
   - "USB CDC On Boot" pode ficar como estiver: o USB nativo funciona com ou sem ele
   - **Flash Size: 8MB**, **Partition Scheme: 8M with spiffs**, **Flash Mode: DIO** (a nanoESP32-C6 comprada é N8 e a flash dela não aceita QIO: com 16MB ou QIO ela reinicia em loop com `assert failed: ... init_flash`)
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
| `ATSPY1` / `ATSPY0` | Enviado pelo USB: copia no USB cada comando que chega pelo BLE ou pela UART (`BLE< 0114`) e a resposta. Serve para ver o que um app (MotorData, Torque) pede. Não volta a zero com ATZ; desliga com ATSPY0 ou reiniciando a placa |
| `ATPC` | Desliga o CAN |
| `010C1` | Dígito final = nº de respostas esperadas (mais rápido) |

Respostas longas (VIN `0902`, calibração `0904`, CVN `0906`, modo 06, As-Built `22DE00`) são montadas com controle de fluxo automático. Respostas "aguarde" (7F xx 78) estendem a espera para 5 s.

## Teste no PC

`teste-pc/` compila o firmware no PC com dublês do Arduino, do BLE e do driver CAN, mais uma central simulada (motor em 7E0/7E8 e painel Ford em 720/728). Ele verifica a busca automática, as respostas longas com controle de fluxo, o pedido em vários quadros, os cabeçalhos, a troca para MS-CAN, a calibração da tensão e a UART:

```
cd teste-pc && g++ -std=gnu++2a -I. -o /tmp/sim sim.cpp && /tmp/sim
```

Rode de novo depois de mexer no firmware. O Arduino IDE ignora essa pasta.

`teste-pc/ecu.cpp` faz o mesmo contra o `simulador-ecu.ino` (firmware e simulador conversando por uma rede de mentira):

```
cd teste-pc && g++ -std=gnu++2a -I. -o /tmp/ecu ecu.cpp -lpthread && /tmp/ecu
```

## Simulador de central (bancada, ESP32-S3)

`simulador-ecu/simulador-ecu.ino` transforma um ESP32-S3 com um SN65HVD230 numa central de mentira: motor na HS-CAN (7DF/7E0 → 7E8: PIDs 00 04 05 0C 0D 0F 11, falha P0301 no modo 03, apagada pelo 04, VIN `0902`) ou painel Ford na MS-CAN (720 → 728: As-Built `22DE00`/`2EDE00`). Manda 0x201 (HS) ou 0x420 (MS) a cada 100 ms com a rotação, para o `ATMA`.

| S3 | Liga em |
|---|---|
| GPIO4 / GPIO5 | CTX / CRX do SN65HVD230 do simulador |
| 3V3 / GND | VCC / GND do SN65HVD230 |
| CANH / CANL do transceptor | CANH / CANL do transceptor 1 do adaptador (HS) ou do 2 (MS) |
| GND | GND do adaptador (os dois no mesmo PC pela USB já resolve) |

- **No transceptor do simulador, mantenha o resistor de 120 Ω.** Os do adaptador estão sem ele e a rede precisa de terminação; com fio curto na bancada, um só basta.
- O S3 tem um controlador CAN: uma rede por vez. No Monitor Serial do simulador (USB nativo), `h` = HS-CAN 500k, `m` = MS-CAN 125k (mude também os fios para o transceptor 2), `d` = acende a falha de novo.
- Placa "ESP32S3 Dev Module", USB Mode: Hardware CDC and JTAG. Pela outra USB, no adaptador: `ATSP0` e `0100`, `010C`, `0902`, `03`; na MS: `ATSPB`, `ATSH720`, `22DE00`.

## Limitações

- Só CAN (sem K-line ou J1850). O Fiesta e quase todo carro a partir de ~2008 usam CAN.
- **Duas redes ao mesmo tempo (C6):** a rede do protocolo escolhido (`ATSP6` = HS-CAN, `ATSPB` = MS-CAN) fica em modo normal e recebe os pedidos; a outra fica **só escutando**: não transmite nem confirma quadros, então não atrapalha nem um carro que não use CAN 125k nos pinos 3/11. Trocar de rede é só `ATSP`, sem perder a outra.
- No S3 (um controlador), só a rede escolhida fica ligada.
- Compilado com o core 3.3.12 e gravado na placa (06/12/2026): ATI, AT@1, ATSP6/ATSPB e ATCS respondem pelo USB nativo. Ainda falta testar no carro.

## Sugestões (não implementadas)

### Modo SLCAN para mapear redes proprietárias (SavvyCAN / can-utils)

Para engenharia reversa (descobrir quais IDs e bytes mudam ao acionar pisca, vidro, painel etc.), transformar o ESP32 numa ponte USB–CAN no protocolo **SLCAN (Lawicel)**:

- **Mesmo firmware, dois modos:** começa como ELM327. O comando `AT@SLCAN` passa aquela porta para SLCAN até reiniciar.
- **Uma rede por porta, as duas ao mesmo tempo:** HS-CAN na USB nativa e MS-CAN na porta do CH343.
- **No Linux:** `sudo slcand -o -s6 /dev/ttyACM0 can0` (HS, 500k) e `sudo slcand -o -s4 /dev/ttyUSB0 can1` (MS, 125k); depois `ip link set can0 up`. Funcionam `candump`, `cansniffer` (destaca os bytes que mudam) e o SavvyCAN pelo SocketCAN.
- **Só escuta por padrão:** `L` abre a rede só escutando; `O` (com transmissão) só quando pedido.
- Cerca de 100 linhas: `S4`/`S6` (velocidade), `O`/`L`/`C`, `t`/`T` (enviar), `V`, `F`, `Z` (carimbo de tempo).
- Alternativa: **GVRET** (binário, várias redes numa conexão, o SavvyCAN conecta direto também no Windows), mais trabalhoso.

> ⚠ Transmitir mensagens proprietárias num carro pode acionar atuadores ou gravar falhas nos módulos. Testes de transmissão: carro parado, só módulos de conforto (painel, carroceria), um ID por vez, repetindo apenas mensagens já vistas na rede. Nunca em ABS, airbag ou direção.
