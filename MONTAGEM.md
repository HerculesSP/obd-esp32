# Scanner OBD com ESP32-C6

Adaptador OBD-II próprio que fala como um ELM327 (BLE e USB), lê HS-CAN e MS-CAN da Ford e monta respostas longas (VIN, calibração, modo 06) — o que o clone "ELM327 v2.1" não faz.

## Por que o C6

| Chip | CAN | Bluetooth | Para este uso |
|---|---|---|---|
| **ESP32-C6** | **2 controladores** | BLE 5 | Escolhido: cada rede no seu controlador, sem troca de pinos |
| ESP32-S3 | 1 | BLE 5 | Funciona trocando a rede por software (uma por vez) |
| ESP32 original | 1 | Clássico + BLE | Só se precisar de app que exige Bluetooth clássico |
| ESP32-P4 | 3 | — | Sem rádio |

**MCP2515: não precisa.** Com o C6 ele é dispensável. Problemas do módulo comum: TJA1050 exige 5 V (sinais de 5 V no ESP32 de 3,3 V sem modificar a placa), jumper J1 de terminação para remover, só 2 buffers de recepção via SPI (perde mensagens ao escutar a rede) e cristal de 8 MHz.

## Lista de compras

| Qtd | Peça | Busca | Obs. |
|---|---|---|---|
| 1 | nanoESP32-C6 (ESP32-C6-WROOM-1, 8 MB) | — | ~R$ 28 na AliExpress |
| 2 | Transceptor CAN 3,3 V | "SN65HVD230" / "CJMCU-230" | **Remover o resistor "121" (120 Ω)** |
| 1 | Conversor DC-DC | "XL4015" | Entrada 8–36 V |
| 1 | Diodo de proteção (TVS) | "P6KE24A" | Absorve picos da rede de 12 V |
| 1–2 | Diodo Schottky | "1N5819" / "SS34" | Saída do conversor (obrigatório); entrada (opcional) |
| 1 | Fusível 1 A + porta-fusível | lâmina mini ou PTC | |
| 1 | Resistores 100 kΩ e 15 kΩ + capacitor 100 nF | — | Medição da bateria |
| 1 | Cabo/conector OBD | reaproveitar o do scanner de mão | Ver abaixo |
| — | Placa perfurada, fios, caixinha | — | |

Total aproximado: R$ 100 (estimativa, conferir preços).

### Reaproveitando o cabo do scanner de mão

- Confira com o multímetro (continuidade) quais pinos estão ligados. Normalmente: 4, 5, 6, 7, 14, 15, 16. **Os pinos 3 e 11 (MS-CAN) quase nunca vêm.**
- Faltando 3 e 11: comprar "terminal conector OBD2" avulso e adicionar dois fios, ou começar só com HS-CAN.
- Cabo destacável (DB15 no aparelho): **não corte**, use um DB15 fêmea e mapeie os pinos.

## Alimentação

A tomada OBD não é um 12 V limpo: cai para 6–8 V na partida e pode ter picos de 30–40 V.

```
OBD 16 (+12V) ─[fusível 1A]─[1N5819 opcional]─┬─► IN+ XL4015 ── OUT+ (5,3V) ─[1N5819 →]─► 5V do ESP32
                                               └─ P6KE24A ─┐
OBD 4/5 (terra) ───────────────────────────────────────────┴─► IN− ── OUT− ─► GND do ESP32 e transceptores
```

- **Regule a saída do XL4015 para 5,3 V antes de ligar o ESP32** (pode vir de fábrica em 12 V ou mais).
- Se tiver um segundo trimpot (limite de corrente), gire todo no sentido horário.
- O diodo da saída impede conflito com o USB quando ligado no notebook e no carro ao mesmo tempo.
- O capacitor de saída do módulo já basta; um 470 µF extra só cobre ~8 ms e não segura a partida. Na partida o ESP32 pode reiniciar; o firmware reconecta sozinho.
- LM2596 com ponte retificadora: descartado (terra deslocado por diodo, mais queda de tensão, ponte inútil em DC).

### Medição da bateria (ATRV)

```
Depois do fusível ─[100k]─┬─[15k]─ GND
                          ├─ 100nF ─ GND
                          └─► GPIO2 (ADC)
```

16 V → 2,1 V no pino; 20 V → 2,6 V. Calibração pelo comando **ATCV** (igual ao ELM327 original): medir a bateria com multímetro e enviar, por exemplo, `ATCV 1260`; o valor fica gravado.

## Ligações (nanoESP32-C6)

Evitar: pinos de boot 8, 9 e 15; USB 12 e 13.

| ESP32-C6 | Liga em | Pino OBD |
|---|---|---|
| GPIO4 (TX) / GPIO5 (RX) — controlador CAN 1 | Transceptor 1 → CANH / CANL | 6 / 14 (HS-CAN, 500k) |
| GPIO6 (TX) / GPIO7 (RX) — controlador CAN 2 | Transceptor 2 → CANH / CANL | 3 / 11 (MS-CAN Ford, 125k) |
| GPIO2 | Divisor da bateria | 16 (após fusível) |
| 3V3 / GND | Alimentação dos transceptores | 4 e 5 (terra) |
| 5V / GND | Saída do XL4015 (via 1N5819) | — |

Conferir no esquema da placa: se o pino 5V aceita entrada e onde fica o LED RGB (geralmente GPIO8, pode servir de indicador).

> ⚠ **Resistor de terminação:** retire o resistor de 120 Ω ("121") dos módulos SN65HVD230. A rede do carro já é terminada; um resistor a mais pode atrapalhar a comunicação dos módulos.
>
> ⚠ Confira a cor de cada fio do cabo com multímetro antes de ligar no carro.

## Redes do carro

| Fabricante | Na tomada OBD |
|---|---|
| Ford (anos 2000–2010) | HS-CAN (6/14) e MS-CAN (3/11) |
| GM | HS-CAN + SW-CAN de um fio (pino 1, transceptor próprio) |
| VW e carros recentes | Gateway: tudo em 6/14 |

Diagnóstico pergunta a um módulo por vez; ler duas redes ao mesmo tempo só serve para engenharia reversa.

## Firmware (Arduino, core ESP32 3.x)

1. Emula ELM327 por BLE e USB: o app (navegador) e o `captura.py` funcionam sem mudança.
2. Controle de fluxo ISO-TP: VIN (09 02), calibração (09 04), CVN (09 06), modo 06.
3. Troca entre HS-CAN e MS-CAN; ATCV para calibrar a tensão.
4. Varredura de módulos nas duas redes (quem responde e a quê).
5. Leitura e backup do As-Built (DE00, DE01…) em arquivo.

## O que dá para fazer (e o que não)

| Função | Como |
|---|---|
| Ler identificação da central (VIN, calibração, CVN) | Firmware + app. O CVN mostra se a central foi remapeada |
| Número de peça / versão (UDS F1xx) | A central do Fiesta recusou UDS com o clone; a varredura vai dizer o que ela aceita |
| Ler e fazer backup do As-Built | Firmware + app (seguro) |
| Gravar As-Built (configurar módulos) | **FORScan** (já resolve o acesso de segurança). Talvez aceite o ESP32 como ELM327; testar |
| Reiniciar adaptações (KAM) | Modo 04 (apagar códigos) em muitos Ford, ou negativo da bateria desligado por 15–20 min |
| Remap da central original | Não: exige quebrar o acesso de segurança, arrisca inutilizar a central e altera emissões (PROCONVE/CONAMA) |
| Centrais programáveis (FuelTech, Injepro) | Programadas pelo software do fabricante; o ESP32 não acrescenta |

## Anexo: diagnóstico do Fiesta 1.0 Flex 2012 (14/11/2026)

- Rede CAN 11 bits 500k, padrão OBDBr-2. A central informa só 15 PIDs; **não entrega as sondas lambda** pelo OBD padrão nem por modo 22 Ford.
- Ajustes de combustível em escala não confiável (curto ~213 e longo 255 em bruto na lenta); serve a tendência, não o valor.
- Partida a quente: rotação cai para ~500 rpm com MAP 82–85 kPa por ~25 s (malha aberta), recupera assim que a central entra em malha fechada.
- Sensor MAP ok (91 kPa = pressão ambiente com motor desligado). Regulador: sem combustível na mangueira de vácuo, vácuo presente.
- Código **P0172 (mistura rica)**; piorou após trocar o filtro de combustível → suspeita principal: **bico gotejando**.
- Próximos passos: velas (procurar uma mais escura/úmida), partida após 10–15 min parado, manômetro (pressão na lenta, com vácuo desconectado e queda em 5–10 min), ultrassom com teste de estanqueidade. Após o conserto: reiniciar adaptações e fazer nova captura para comparar.
