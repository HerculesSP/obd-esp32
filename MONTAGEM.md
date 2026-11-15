# Scanner OBD com ESP32-C6

Adaptador OBD-II próprio que fala como um ELM327 (BLE e USB), lê HS-CAN e MS-CAN da Ford e monta respostas longas (VIN, calibração, modo 06) — o que o clone "ELM327 v2.1" não faz.

## Por que o C6

| Chip | CAN | Bluetooth | Para este uso |
|---|---|---|---|
| **ESP32-C6** | **2 controladores** | BLE 5 | Escolhido: HS-CAN e MS-CAN ligadas ao mesmo tempo, uma em cada controlador |
| ESP32-S3 | 1 | BLE 5 | Funciona, mas uma rede por vez (o firmware troca os pinos) |
| ESP32 original | 1 | Clássico + BLE | Só se precisar de app que exige Bluetooth clássico |
| ESP32-P4 | 3 | — | Sem rádio |

**MCP2515: não precisa.** Com o C6 ele é dispensável. Problemas do módulo comum: TJA1050 exige 5 V (sinais de 5 V no ESP32 de 3,3 V sem modificar a placa), jumper J1 de terminação para remover, só 2 buffers de recepção via SPI (perde mensagens ao escutar a rede) e cristal de 8 MHz.

## Lista de compras

| Qtd | Peça | Busca | Obs. |
|---|---|---|---|
| 1 | nanoESP32-C6 (ESP32-C6-WROOM-1, N16 = 16 MB) | — | ~R$ 27 na AliExpress, loja Lexin (乐鑫 = Espressif). N8 também serve: o firmware ocupa ~1,5 MB |
| 2 | Transceptor CAN 3,3 V | "SN65HVD230" / "CJMCU-230" | **Remover o resistor "121" (120 Ω)** |
| 1 | Conversor DC-DC | "XL4015" | Entrada 8–36 V |
| 1 | Diodo de proteção (TVS) | "P6KE24A" | Absorve picos da rede de 12 V |
| 2 | Diodo Schottky | "1N5819" / "SS34" | Saída e entrada do conversor |
| 1 | Capacitor eletrolítico 2200 µF **35 V** (ou 50 V), 105 °C | — | Segura a queda da partida (entrada do XL4015) |
| 1 | Fusível 1 A + porta-fusível | lâmina mini ou PTC | |
| 1 | Resistores 100 kΩ e 15 kΩ + capacitor 100 nF | — | Medição da bateria |
| 1 | Cabo/conector OBD | reaproveitado do scanner de mão | Pronto, ver abaixo |
| — | Placa perfurada, fios, caixinha | — | |

Total aproximado: R$ 100 (estimativa, conferir preços).

### Cabo OBD (reaproveitado do scanner de mão) ✔ pronto

Cabo de 8 fios, com todos os 16 terminais no conector. Os pinos 4 e 5 já vêm interligados dentro do conector. Os fios laranja e amarelo foram passados da K-line (pinos 7 e 15) para a MS-CAN (pinos 3 e 11).

Conector macho visto **por trás (lado dos fios), com a trava para cima**. A trava fica no lado menor do trapézio, o da fileira de 9 a 16:

```
                 (trava, lado menor)
     ┌──────────────────────────────┐
     │ 16  15  14  13  12  11  10  9 │   ← cima, da esquerda p/ direita
      \ 8   7   6   5   4   3   2  1/    ← baixo
       └────────────────────────────┘
```

| Fio | Pino | Posição (visão acima) | Função | Liga em |
|---|---|---|---|---|
| Roxo | 16 | Cima 1ª | +12 V da bateria (sempre) | Fusível 1 A → XL4015 e divisor da bateria |
| Preto | 5 (+4 pela ponte) | Baixo 4ª | Terra | GND do XL4015, do ESP32 e dos transceptores |
| Marrom claro | 6 | Baixo 3ª | HS-CAN H (motor) | CANH do transceptor 1 |
| Vermelho | 14 | Cima 3ª | HS-CAN L (motor) | CANL do transceptor 1 |
| Laranja | 3 (era 7) | Baixo 6ª | MS-CAN H (Ford) | CANH do transceptor 2 |
| Amarelo | 11 (era 15) | Cima 6ª | MS-CAN L (Ford) | CANL do transceptor 2 |
| Azul | 2 | Baixo 7ª | J1850 (sem uso) | Isolar a ponta |
| Verde | 10 | Cima 7ª | J1850 (sem uso) | Isolar a ponta |

Conferências antes de ligar o ESP32:

1. **Continuidade (bip):** cada fio até o seu pino. **Sem bip** entre 3↔4, 3↔2, 11↔10 e 14↔15. **Com bip** entre 4↔5 (a ponte).
2. **No carro, com o multímetro em DC e a ponta preta no fio preto:**
   - roxo: ~12 V, mesmo com a ignição desligada;
   - com a ignição ligada: marrom ~2,5–3 V e vermelho ~2–2,5 V (oscilam); laranja e amarelo no mesmo padrão (MS-CAN). Se o fio H der menos que o L, o par está trocado.

## Alimentação

A tomada OBD não é um 12 V limpo: cai para 6–8 V na partida e pode ter picos de 30–40 V.

```
Roxo, OBD 16 (+12V) ─[fusível 1A]─┬─[1N5819 →]─┬─► IN+ XL4015 ── OUT+ (5,3V) ─[1N5819 →]─► 5V do ESP32
                                  P6KE24A    2200µF 35V (+ em cima)
Preto, OBD 5/4 (terra) ───────────┴───────────┴─► IN− ── OUT− ─► GND do ESP32 e transceptores
```

- **Regule a saída do XL4015 para 5,3 V antes de ligar o ESP32** (pode vir de fábrica em 12 V ou mais).
- Se tiver um segundo trimpot (limite de corrente), gire todo no sentido horário.
- O diodo da saída impede conflito com o USB quando ligado no notebook e no carro ao mesmo tempo.
- **Capacitor de 2200 µF na entrada do XL4015, depois do diodo de entrada.** O diodo impede que o capacitor descarregue no motor de partida; sem ele o capacitor não segura nada. Na entrada a energia guardada é ~15× maior que na saída de 5 V (o conversor aproveita de 12 V até ~7 V): cobre ~100 ms sem tensão, o suficiente para o tranco inicial da partida. Na saída de 5 V um capacitor extra quase não ajuda (470 µF ≈ 8 ms).
- Queda longa abaixo de ~7 V (bateria fraca, partida a frio demorada): o ESP32 pode reiniciar; o firmware reconecta sozinho.
- **Consumo:** ~80 mA em 12 V (pico ~200 mA com o rádio BLE transmitindo); ESP32-C6 ~60–100 mA em 3,3 V, cada SN65HVD230 ~10–20 mA, CH343 ~10 mA. Fio fino (26–28 AWG, ~0,2 Ω/m) em 1–2 m perde menos de 0,1 V: serve. O fusível de 1 A sobra (protege o fio contra curto).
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
| GPIO4 (TX) / GPIO5 (RX) | Transceptor 1 → CANH / CANL | 6 / 14 (HS-CAN, 500k): marrom / vermelho |
| GPIO6 (TX) / GPIO7 (RX) | Transceptor 2 → CANH / CANL | 3 / 11 (MS-CAN Ford, 125k): laranja / amarelo |
| GPIO2 | Divisor da bateria | 16 (após fusível): roxo |
| 3V3 / GND | Alimentação dos transceptores | 5/4 (terra): preto |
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
