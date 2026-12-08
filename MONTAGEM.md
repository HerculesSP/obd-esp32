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
| 1 | nanoESP32-C6 v1.0 (ESP32-C6-WROOM-1, N8 = 8 MB) | — | ~R$ 27 na AliExpress, loja Lexin (乐鑫 = Espressif). A placa recebida é N8 (a flash detectada é de 8 MB); o firmware ocupa ~0,8 MB |
| 2 | Transceptor CAN 3,3 V | "SN65HVD230" / "CJMCU-230" | **Remover o resistor "121" (120 Ω)** |
| 1 | Conversor DC-DC | "XL4015" | Entrada 8–36 V |
| 1 | Diodo de proteção (TVS) | "P6KE24CA" (ou "P6KE24A") | Absorve picos da rede de 12 V, **no conector**; o CA não tem lado |
| 1 | Diodo retificador | "1N4007" | Diodo de entrada, em série, **no conector** |
| 1 | Diodo Schottky | "1N5819" / "SS34" | Saída do conversor |
| 1 | Fusível **T1A** (retardado), pequeno de terminais (TR5) ou 5x20 soldado | marcação "T1A" | **No conector**; F1A queima com o pico de carga do 4700 µF |
| 1 | Capacitor eletrolítico 4700 µF 35 V (ou 50 V), 105 °C | — | **No conector**; segura o tranco inicial da partida |
| 1 | Resistor 100 kΩ 1/4 W (5% serve) | — | Divisor da bateria, lado do 12 V, **no conector** |
| 1 | Resistor 15 kΩ 1/4 W (5% serve) | — | Divisor da bateria, lado do GND |
| 1 | Capacitor cerâmico 100 nF ("104") | — | Em paralelo com o 15 kΩ (filtro do ADC) |
| 2 | LED 5 mm (ou 3 mm) | — | Ligado e transmitindo |
| 1 | Resistor 1 kΩ | — | LED de ligado (no 3V3) |
| 1 | Resistor 330 Ω | — | LED de transmissão (GPIO10) |
| 1 | Cabo/conector OBD | reaproveitado do scanner de mão | Pronto, ver abaixo |
| — | Placa perfurada, fios, caixinha | — | |

Total aproximado: R$ 100 (estimativa, conferir preços).

### Cabo OBD (reaproveitado do scanner de mão) ✔ pronto

Cabo de 8 fios, com todos os 16 terminais no conector. Os pinos 4 e 5 já vêm interligados dentro do conector. Os fios laranja e amarelo foram passados da K-line (pinos 7 e 15) para a MS-CAN (pinos 3 e 11).

Conector macho visto **por trás (lado dos fios), com a trava para cima**. A trava fica no lado menor do trapézio, o da fileira de 9 a 16:

```
                 (trava, lado menor)
        ┌────────────────────────────┐
       / 9  10  11  12  13  14  15  16 \   ← cima (lado menor), da esquerda p/ direita
      │  1   2   3   4   5   6   7   8  │  ← baixo (lado maior)
      └─────────────────────────────────┘
```

| Fio | Pino | Posição (visão acima) | Função | Liga em |
|---|---|---|---|---|
| Roxo | 16 (via fusível e 1N4007 no conector) | Cima 8ª | +12 V com o capacitor | IN+ do XL4015 |
| Preto | 5 (+4 pela ponte) | Baixo 5ª | Terra | GND do XL4015, do ESP32 e dos transceptores |
| Marrom claro | 6 | Baixo 6ª | HS-CAN H (motor) | CANH do transceptor 1 |
| Vermelho | 14 | Cima 6ª | HS-CAN L (motor) | CANL do transceptor 1 |
| Laranja | 3 (era 7) | Baixo 3ª | MS-CAN H (Ford) | CANH do transceptor 2 |
| Amarelo | 11 (era 15) | Cima 3ª | MS-CAN L (Ford) | CANL do transceptor 2 |
| Azul | (era 2) | — | Medição da bateria (sai do 100k no conector) | 15k + 100 nF ao GND → GPIO0 |
| Verde | 10 | Cima 2ª | J1850 (sem uso) | Isolar a ponta |

Conferências antes de ligar o ESP32:

1. **Continuidade (bip):** cada fio até o seu pino. **Sem bip** entre 3↔4, 3↔2, 11↔10 e 14↔15. **Com bip** entre 4↔5 (a ponte).
2. **No carro, com o multímetro em DC e a ponta preta no fio preto:**
   - roxo: ~11,6–11,9 V (bateria menos o 1N4007), mesmo com a ignição desligada;
   - com a ignição ligada: marrom ~2,5–3 V e vermelho ~2–2,5 V (oscilam); laranja e amarelo no mesmo padrão (MS-CAN). Se o fio H der menos que o L, o par está trocado.

## Alimentação

A tomada OBD não é um 12 V limpo: cai para 6–8 V na partida e pode ter picos de 30–40 V.

```
DENTRO DO CONECTOR                                         │ NA CAIXA
                                                           │
Pino 16 ─[T1A]─┬─────────┬─[1N4007 →]─┬──── roxo ─────────┼───► IN+ XL4015 ── OUT+ (5,0V) ─[1N5819 →]─► 5V do ESP32
               │      P6KE24CA      4700µF (+ no roxo)     │
               │         │             │                   │
Pino 5 ────────┼─────────┴─────────────┴──── preto ────────┼───► IN− ── OUT− ─► GND do ESP32 e transceptores
               │                                           │
               └─[100k]────────── azul ────────────────────┼──┬─[15k]─ GND
                                                           │  ├─ 100nF ─ GND
                                                           │  └─► GPIO0
```

No conector:

1. Cortar o roxo perto do terminal do pino 16, deixando um toco para soldar. Cortar o azul do pino 2 e isolar o toco do pino 2 (o azul passa a levar a medição).
2. Toco do pino 16 → fusível T1A → 1N4007 (**faixa para o lado do roxo**) → roxo.
3. Capacitor: **+** (o lado sem a faixa do capacitor) na junção 1N4007/roxo; **−** (faixa com "−") no terminal do pino 5 (ou no preto).
4. 100k da junção fusível/1N4007 até o azul. A medição fica antes do diodo e mostra a bateria de verdade.
5. TVS (P6KE24CA, sem lado) da junção fusível/1N4007 até o terminal do pino 5. Fica depois do fusível: se o TVS queimar em curto, o fusível abre.
6. Terminais curtos, termorretrátil em cada solda, capacitor e peças presos com cola quente ou silicone (vibração). Nada de metal encostando nos terminais vizinhos.
7. Antes de fechar, com o multímetro: pino 16 ↔ junção do fusível: bip. Roxo ↔ preto: **sem** curto (o valor sobe aos poucos enquanto o capacitor carrega pela ponta do multímetro).
8. No carro, antes de ligar a caixa: roxo ~11,6–11,9 V (bateria menos ~0,8 V do 1N4007); azul ≈ bateria (o multímetro tem 10 MΩ, o 100k quase não pesa). Ao desconectar do carro, o roxo continua com tensão e cai devagar (capacitor carregado): não encostar o roxo no preto.

- **Regule a saída do XL4015 para 5,0 V antes de ligar o ESP32** (pode vir de fábrica em 12 V ou mais). Depois do 1N5819 chegam ~4,7 V no pino 5V: o AMS1117 da placa precisa de ~4,4 V para dar 3,3 V, sobra margem.
- Se tiver um segundo trimpot (limite de corrente), gire todo no sentido horário.
- **Carro e notebook juntos:** a placa **não tem diodo** no VBUS (esquema v1.0: VBUS das duas USB-C → fusível F1 → 5V → AMS1117). O 1N5819 impede que o USB alimente o XL4015 (e carregue o 4700 µF); os 5,0 V no XL4015 (~4,7 V na placa) deixam o lado do carro sempre abaixo do USB (4,75–5,25 V), então o notebook alimenta a placa e nada volta para a porta dele. **Não subir o XL4015 acima de 5,0 V.** Para garantia total no carro: cabo USB só de dados ou bloqueador de 5 V.
- **Fusível primeiro, ainda no conector:** protege o cabo inteiro e o capacitor (eletrolítico que falha costuma entrar em curto).
- **4700 µF depois do 1N4007:** o diodo impede que ele descarregue no motor de partida. Guarda ~0,2 J entre ~11,6 V e 7 V: ~180 ms a 1 W, o bastante para o tranco inicial (5–7 V por 20–50 ms); com bateria boa a tensão depois fica em 9–10 V e o conversor segue direto da bateria. Bateria fraca ou partida a frio (6–7 V por segundos) esvazia o capacitor e o ESP32 reinicia; o firmware reconecta sozinho.
- **1N4007 em vez de Schottky na entrada:** aguenta 1000 V reverso (pico negativo nenhum passa) e protege contra fio invertido. Cai ~0,8 V em vez de 0,3 V: irrelevante aqui.
- **Fusível T1A (retardado):** ao conectar no OBD, o 4700 µF descarregado puxa ~17 A por alguns ms (~0,5 A²s), o que funde um F1A (0,3–0,5 A²s). O T1A aguenta e queima rápido num curto de verdade. Conferir com o multímetro antes de soldar.
- **TVS (P6KE24CA) no conector, entre o fusível e o 1N4007:** corta picos acima de ~24 V nos dois sentidos, logo na entrada. Protege o capacitor (35 V), o divisor da bateria e o XL4015 (máx. ~40 V). Os negativos que passarem do TVS o 1N4007 bloqueia (aguenta 1000 V).
- **Consumo:** ~80 mA em 12 V (pico ~200 mA com o rádio BLE transmitindo); ESP32-C6 ~60–100 mA em 3,3 V, cada SN65HVD230 ~10–20 mA, CH343 ~10 mA. Fio fino (26–28 AWG, ~0,2 Ω/m) em 1–2 m perde menos de 0,1 V: serve. O fusível de 1 A sobra (protege o fio contra curto).
- LM2596 com ponte retificadora: descartado (terra deslocado por diodo, mais queda de tensão, ponte inútil em DC).

### Medição da bateria (ATRV)

```
Conector: depois do fusível ─[100k]─ azul ─► caixa: ─┬─[15k]─ GND
                                                      ├─ 100nF ─ GND
                                                      └─► GPIO0 (ADC)
```

16 V → 2,1 V no pino; 20 V → 2,6 V. Calibração pelo comando **ATCV** (igual ao ELM327 original): medir a bateria com multímetro e enviar, por exemplo, `ATCV 1260`; o valor fica gravado. Com resistores de 5% a leitura sem calibrar pode errar até ~10%; o ATCV corrige. Cores: 100k marrom-preto-amarelo, 15k marrom-verde-laranja.

## Ligações (nanoESP32-C6)

Evitar: pinos de boot 8, 9 e 15; USB 12 e 13.

| ESP32-C6 | Liga em | Pino OBD |
|---|---|---|
| GPIO4 (TX) / GPIO5 (RX) | Transceptor 1 → CANH / CANL | 6 / 14 (HS-CAN, 500k): marrom / vermelho |
| GPIO22 (TX) / GPIO23 (RX) | Transceptor 2 → CANH / CANL (3V3 por fio vindo do outro lado; GND do lado dele) | 3 / 11 (MS-CAN Ford, 125k): laranja / amarelo |
| GPIO0 | Divisor da bateria (15k + 100 nF na caixa, para o GND ao lado do 3V3) | 16 (100k no conector): azul |
| 3V3 / GND | Alimentação dos transceptores | 5/4 (terra): preto |
| 5V / GND | Saída do XL4015 (via 1N5819) | — |
| 3V3 → 1 kΩ → LED → GND | LED de ligado (perna maior no resistor) | — |
| GPIO10 → 330 Ω → LED → GND | LED de transmissão: pisca a cada quadro enviado na CAN | — |

Esquema da placa (v1.0): o pino 5V aceita entrada (vai direto ao AMS1117); o LED RGB WS2812B fica no GPIO8. Fonte: github.com/wuxx/nanoESP32-C6, hardware/nanoESP32C6.pdf.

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

- Rede CAN 11 bits 500k, padrão OBDBr-2. A central informa só 15 PIDs e recusou os PIDs das sondas e o modo 22 Ford na captura, **mas o app MotorData mostra a sonda lambda** (pontos a cada ~2 s, com a variação visível): falta descobrir qual pedido ele usa.
- Ajustes de combustível em escala não confiável (curto ~213 e longo 255 em bruto na lenta); serve a tendência, não o valor.
- Partida a quente: rotação cai para ~500 rpm com MAP 82–85 kPa por ~25 s (malha aberta), recupera assim que a central entra em malha fechada.
- Sensor MAP ok (91 kPa = pressão ambiente com motor desligado). Regulador: sem combustível na mangueira de vácuo, vácuo presente.
- Código **P0172 (mistura rica)**; piorou após trocar o filtro de combustível → suspeita principal: **bico gotejando**. **Corrigido (12/2026).**
- Próximos passos: velas (procurar uma mais escura/úmida), partida após 10–15 min parado, manômetro (pressão na lenta, com vácuo desconectado e queda em 5–10 min), ultrassom com teste de estanqueidade. Após o conserto: reiniciar adaptações e fazer nova captura para comparar.
