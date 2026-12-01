# FW_experimental — Experimentální firmware pro LaskaKit Meteo Mini

Rozšířená verze produkčního firmwaru (`FW/weather_mini.ino`) s podporou
dvouúrovňového offline bufferu (RTC RAM + NVS flash), per-server odesílání
a víceúrovňového debugování.

Firmware zvládne výpadek WiFi až **~7 dní** bez ztráty dat:
- **RTC RAM** (přežije deep sleep): minutová a desetiminutová data, ~7 hodin
- **NVS flash** (přežije výpadek napájení): hodinové průměry, ~6 dní

Po obnovení spojení se vše odešle na TMEP.cz jako batch — jeden POST na server,
chronologicky: nejdřív nejstarší hodinové záznamy z NVS, za nimi aktuální data z RTC.

Při nízké baterii (zima) firmware automaticky šetří energii — odesílá jen každé N-té
měření a v extrému prodlouží i periodu měření až na 15 minut. Viz [sekce 18](#18-úspora-energie--úrovně-napájení).

---

## Obsah

1. [Požadavky](#1-požadavky)
2. [Nastavení Arduino IDE](#2-nastavení-arduino-ide)
3. [Nastavení TMEP.cz](#3-nastavení-tmepCz)
4. [Konfigurace firmwaru](#4-konfigurace-firmwaru)
5. [Nahrání firmwaru](#5-nahrání-firmwaru)
6. [První spuštění — nastavení WiFi](#6-první-spuštění--nastavení-wifi)
7. [Ověření funkčnosti](#7-ověření-funkčnosti)
8. [Kalibrace baterie](#8-kalibrace-baterie)
9. [Přechod na produkci](#9-přechod-na-produkci)
10. [Dvouúrovňový buffer — jak funguje](#10-dvouúrovňový-buffer--jak-funguje)
11. [Per-server odesílání](#11-per-server-odesílání)
12. [Debug výstup](#12-debug-výstup)
13. [Architektura firmwaru](#13-architektura-firmwaru)
14. [Boot tlačítko (pouze v4.1+)](#14-boot-tlačítko-pouze-v41)
15. [Řešení problémů](#15-řešení-problémů)
16. [Hardware a zapojení](#16-hardware-a-zapojení)
17. [Referenční tabulky](#17-referenční-tabulky)
18. [Úspora energie — úrovně napájení](#18-úspora-energie--úrovně-napájení)
19. [Automatické testy](#19-automatické-testy)
20. [OTA — aktualizace firmwaru z internetu](#20-ota--aktualizace-firmwaru-z-internetu)

---

## 1. Požadavky

### Hardware
- LaskaKit DIY Mini Weather Station (ESP32-C3)
- SHT40 (teplota + vlhkost), BME280 (tlak), LTR390 (UV + světlo)
- STEMMA QT / Qwiic JST SH 4-pin kabely pro propojení senzorů přes I2C (různé délky)
- LiPol baterie 900 mAh + solární panel 5V/4W
- USB-C kabel pro nahrání firmwaru

### Software
- [Arduino IDE 2.x](https://www.arduino.cc/en/software)
- ESP32 board support package
- Knihovny (viz sekce 2)

### Účty / služby
- Účet na [tmep.cz](https://tmep.cz) — potřebuješ **3 senzory** (jeden pro každou skupinu dat)

---

## 2. Nastavení Arduino IDE

### 2.1 Přidat ESP32 board support

1. Otevři Arduino IDE → **File → Preferences**
2. Do pole **Additional boards manager URLs** přidej:
   ```
   https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
   ```
3. Otevři **Tools → Board → Boards Manager**
4. Vyhledej `esp32` od Espressif Systems a nainstaluj verzi **≥ 2.0**

### 2.2 Vybrat správnou desku

**Tools → Board → ESP32 Arduino → ESP32-C3 Dev Module**

Nastavení:
| Parametr | Hodnota |
|---|---|
| Board | ESP32-C3 Dev Module |
| USB CDC On Boot | Enabled |
| Flash Mode | QIO |
| Flash Size | 4MB |
| Partition Scheme | Default 4MB with spiffs |
| Upload Speed | 921600 |

> **USB CDC On Boot = Enabled** je důležité — zajistí funkčnost `Serial` přes USB-C bez UART převodníku.

### 2.3 Nainstalovat knihovny

Otevři **Tools → Manage Libraries** a nainstaluj:

| Knihovna | Autor | Verze |
|---|---|---|
| Adafruit SHT4x Library | Adafruit | ≥ 1.0 |
| Adafruit BME280 Library | Adafruit | ≥ 2.2 |
| Adafruit LTR390 Library | Adafruit | ≥ 1.0 |
| Adafruit Unified Sensor | Adafruit | ≥ 1.1 | abstraktní vrstva — společná závislost Adafruit knihoven; Library Manager ji nabídne k instalaci automaticky |
| Adafruit NeoPixel | Adafruit | ≥ 1.10 | pouze pro v4.1+ (`BOARD_VERSION >= 41`) |
| WiFiManager | tzapu | ≥ 2.0 |

---

## 3. Nastavení TMEP.cz

Firmware odesílá data na **tři samostatné senzory** na TMEP.cz.
Každý senzor přijímá jinou skupinu dat.

### 3.1 Vytvořit tři senzory

Na [tmep.cz](https://tmep.cz) vytvoř tři nové senzory:

| Senzor | Doporučený název | Kanály |
|---|---|---|
| S1 | Meteo — teplota/vlhkost/tlak | GUID=teplota (°C), GUID 2=rel. vlhkost (%), GUID 3=tlak (hPa) |
| S2 | Meteo — světlo/UV/abs.vlhkost | GUID=světlo ALS, GUID 2=UV index, GUID 3=abs. vlhkost (g/m³) |
| S3 | Meteo — diagnostika | GUID=PCB teplota (°C), GUID 2=výpadky napájení, GUID 3=délka runu (s) |

### 3.2 Zjistit URL senzorů

Po vytvoření každého senzoru najdeš na jeho stránce URL ve tvaru:
```
https://xxxxxx-yyyyyy.tmep.cz
```

Tuto URL (bez lomítka na konci) zkopíruj do `secrets.h` — viz sekce 4.2.

### 3.3 Nastavit kanály senzorů na TMEP.cz

V nastavení každého senzoru nastav popisky kanálů:

**S1:**
- GUID (1. hodnota): název `Teplota` — jednotka `°C`
- GUID 2 (2. hodnota): název `Vlhkost` — jednotka `%`
- GUID 3 (3. hodnota): název `Tlak` — jednotka `hPa`
- voltage a rssi jsou výchozí a nedají se v administraci změnit

**S2:**
- GUID (1. hodnota): název `Světlo ALS`
- GUID 2 (2. hodnota): název `UV index`
- GUID 3 (3. hodnota): název `Abs. vlhkost` — jednotka `g/m³`
- voltage a rssi jsou výchozí a nedají se v administraci změnit

**S3:**
- GUID (1. hodnota): název `PCB teplota` — jednotka `°C`  *(interní senzor ESP32, ±3–5°C odchylka)*
- GUID 2 (2. hodnota): název `Výpadky napájení` — počet celkem od prvního spuštění (perzistentní v NVS)
- GUID 3 (3. hodnota): název `Délka runu` — jednotka `s`  *(délka předchozího cyklu, 0 při prvním bootu)*
- voltage a rssi jsou výchozí a nedají se v administraci změnit

---

## 4. Konfigurace firmwaru

### 4.1 Otevřít projekt

Otevři `FW_experimental.ino` v Arduino IDE — automaticky se otevřou i `config.h`, `pinout.h` a `secrets.h`.

### 4.2 Vytvořit `secrets.h` s URL serverů

URL senzorů jsou uloženy v souboru `secrets.h`, který **není součástí repozitáře**
(je v `.gitignore`) — tvá soukromá tmep.cz URL se tak nedostane na GitHub.

```bash
# Ve složce FW_experimental/:
cp secrets.h.example secrets.h
```

Pak otevři `secrets.h` a vyplň:

```cpp
#ifdef TEST_MODE

const char serverName1[] = "https://xxxxxx-yyyyyy.tmep.cz";  // test: počasí (T, RH, P)
const char serverName2[] = "https://xxxxxx-yyyyyy.tmep.cz";  // test: světlo (ALS, UV, absH)
const char serverName3[] = "https://xxxxxx-yyyyyy.tmep.cz";  // test: diagnostika (pcbT, ploss, dur)

#else

const char serverName1[] = "https://xxxxxx-yyyyyy.tmep.cz";  // počasí (T, RH, P)
const char serverName2[] = "https://xxxxxx-yyyyyy.tmep.cz";  // světlo (ALS, UV, absH)
const char serverName3[] = "https://xxxxxx-yyyyyy.tmep.cz";  // diagnostika (pcbT, ploss, dur)

#endif
```

> **Pozor:** Bez `secrets.h` firmware nepůjde zkompilovat — soubor musí existovat.
> `secrets.h.example` slouží pouze jako šablona, nekopíruj tam URL přímo.

### 4.3 Přepínače v `FW_experimental.ino`

Na začátku souboru jsou přepínače:

```cpp
#define TEST_MODE
// #define CLEAR_BUFFERS
```

Testovací přepínače jsou v `test.h` (odkomentuj tam):

```cpp
// #define TEST_SEND
// #define TEST_ADJSENT
// #define TEST_RUNDURATION
// #define TEST_UNIT
// #define TEST_SIM
// #define SIM_REAL_SEND
```

| Přepínač | Zapnutý | Vypnutý |
|---|---|---|
| `TEST_MODE` | Použijí se testovací URL ze `secrets.h` | Použijí se produkční URL |
| `TEST_SEND` | Odešle jen jeden pevný CSV řádek (diagnostika spojení) | Normální provoz |
| `TEST_ADJSENT` | Spustí 4 unit testy opravy adjSent a vypíše PASS/FAIL na Serial | Normální provoz |
| `TEST_RUNDURATION` | Spustí unit testy nelineárního encodingu `runDuration` a vypíše PASS/FAIL na Serial | Normální provoz |
| `TEST_UNIT` | Jednotkové testy úspor energie (bez sítě, pár sekund), pak stop — viz [sekce 19](#19-automatické-testy) | Normální provoz |
| `TEST_SIM` | Zrychlená simulace vybíjení baterie na skutečných deep-sleep cyklech (pár minut) — viz [sekce 19](#19-automatické-testy) | Normální provoz |
| `SIM_REAL_SEND` | (jen s `TEST_SIM`) skutečně odesílat na servery — jen s `TEST_MODE` | HTTP v simulaci je simulované |
| `CLEAR_BUFFERS` | Při startu smaže veškerá neodeslaná data (RTC buffer + NVS flash) | Normální provoz |

> **Pozor:** `TEST_ADJSENT`, `TEST_UNIT` i `TEST_SIM` mažou RTC i NVS buffery — neodeslaná data se ztratí.

> Pro první testování nech `TEST_MODE` zapnutý. Pro produkci zakomentuj: `// #define TEST_MODE`

> **CLEAR_BUFFERS** je jednorázové — po nahrání hned zakomentuj a nahraj znovu bez něj. Viz [sekce 14 — Stará data v NVS blokují odesílání](#stará-data-v-nvs-blokují-odesílání).

### 4.4 Ostatní parametry `config.h`

| Konstanta | Výchozí | Doporučení pro produkci | Popis |
|---|---|---|---|
| `SLEEP_SEC` | `60` | `60` | Výchozí perioda měření v sekundách (úrovně L0–L4); při nízké baterii platí perioda z `POWER_LEVELS` |
| `SLEEP_MIN_SEC` | `30` | `30` | Minimální spánek při překročení periody měření |
| `BOOT_OVERHEAD_MS` | `60` | beze změny | Boot čas před `millis()` — kompenzace driftu |
| `WIFI_TIMEOUT_SEC` | `10` | `10` | Max. čekání na běžné WiFi připojení (se skenováním) |
| `WIFI_FAST_TIMEOUT_MS` | `4000` | beze změny | Max. čekání na rychlé připojení (uložený kanál + BSSID); po selhání běžné připojení |
| `NTP_SYNC_INTERVAL_SEC` | `3600` | dle driftu | NTP sync jen 1× za tuto dobu; drift se vypíše při každém syncu |
| `HTTP_TIMEOUT_SEC` | `8` | `8` | Max. čekání na jednu fázi HTTP (TCP connect / TLS handshake / odpověď); při překročení vrací `-1` |
| `NET_BUDGET_SEC` | `45` | `45` | Celkový časový rozpočet na síť v jednom bootu (WiFi + NTP + POSTy); po vyčerpání neúspěch, data zůstanou v bufferu |
| `NET_MIN_POST_MS` | `3000` | beze změny | Nový POST se nespustí, zbývá-li z rozpočtu méně |
| `SEND_MAX_ROWS` | `150` | beze změny | Max. řádků v jednom POSTu; delší fronta se pošle po částech |
| `POWER_LEVELS` | tabulka L0–L6 | dle baterie | Prahy napětí, perioda měření a interval odesílání — viz [sekce 18](#18-úspora-energie--úrovně-napájení) |
| `BAT_HYST_V` | `0.05` | beze změny | Hystereze návratu na vyšší úroveň (V) |
| `BAT_FILTER_ALPHA` | `0.3` | beze změny | EMA filtr napětí (1.0 = bez filtru) |
| `BAT_VALID_MIN` | `2.5` | beze změny | Napětí pod touto hodnotou = chybné měření → úroveň se nemění |
| `LTR_DATA_TIMEOUT_MS` | `300` | beze změny | Max. čekání na jedno měření LTR390 |
| `UV_SKIP_ALS_BELOW` | `10.0` | dle nočních hodnot ALS | ALS pod prahem = noc → UV se neměří, uloží se 0; `0` = vypnuto |
| `DEBUG_LEVEL` | `3` | `0` venku | Výchozí debug level (s USB kabelem); `0` navíc vypne Serial a čekání na USB (úspora ~100 ms/boot) |
| `USB_CDC_WAIT_MS` | `100` | beze změny | Max. čekání na USB CDC (při připojeném USB skončí dřív) |
| `TIMEZONE` | `CET-1CEST,...` | dle umístění | POSIX TZ string |
| `HTTP_STALE_RESPONSE` | `"older than last known value"` | beze změny | Řetězec hledaný v HTTP 400 odpovědi; shoda = přeskočit nejstarší záznam a okamžitě retryovat; `""` = vypnuto |
| `PCB_TEMP_OFFSET` | `0.0` | dle kalibrace | Offset interního teplotního senzoru ESP32 v °C (přičte se k surové hodnotě); viz sekce 8 |
| `BOARD_VERSION` | `41` | dle desky | Verze desky × 10 (`35` = v3.5/v3.6, `41` = v4.1+); při ≥ 41 se automaticky aktivují `HAS_BUTTON` a `HAS_NEOPIXEL` |
| `BTN_MS_ZONE1..5` | 2000/4000/6000/8000/10000 | beze změny | Hranice zón tlačítka v ms (zelená/modrá/cyan/bílá/červená/zelená); jen při `BOARD_VERSION >= 41` |
| `BTN_CONFIRM_MS` | `5000` | beze změny | Délka potvrzovacího blikání před provedením akce (ms); jen při `BOARD_VERSION >= 41` |

> Kratší `SLEEP_SEC` (např. 15) je jen pro testování — baterie by nevydržela. Pro venkovní provoz nech **60** (1 měření/min).

---

## 5. Nahrání firmwaru

1. Připoj desku USB-C kabelem k počítači
2. Vyber správný port: **Tools → Port → COMx** (Windows) nebo `/dev/ttyACM0` (Linux/Mac)
3. Klikni na **Upload** (šipka doprava)
4. Počkej na `Done uploading`

> Pokud nahrání selže s chybou `Failed to connect`, poddrž tlačítko **BOOT** na desce a zkus znovu.

---

## 6. První spuštění — nastavení WiFi

Po prvním nahrání (nebo po resetu RTC RAM) se spustí **WiFiManager konfigurační portál**.

### Postup

1. Na telefonu nebo počítači otevři seznam WiFi sítí
2. Připoj se na síť **`LaskaKitMeteo`** (heslo: `meteostation`)
3. Automaticky se otevře konfigurační stránka (nebo přejdi na `192.168.4.1`)
4. Klikni na **Configure WiFi**
5. Vyber svou WiFi síť a zadej heslo
6. Klikni na **Save** — deska se restartuje a připojí

> Portál je aktivní **180 sekund**. Pokud se nikdo nepřipojí, deska přejde do deep sleep a zkusí to příští boot.

> WiFi přihlašovací údaje jsou uloženy trvalá flash paměť — po výpadku napájení se obnoví automaticky.

---

## 7. Ověření funkčnosti

### 7.1 Serial monitor

Otevři **Tools → Serial Monitor**, nastav **115200 baud**.

Po bootu uvidíš (při `DEBUG_LEVEL=2`):

```
╔══════════════════════════════════════╗
║ LaskaKit Meteo [EXPERIMENT+TEST]     ║
║  Boot #1                             ║
║  RTC:   0/112   NVS:   0/150         ║
║  Čas:  nesynchronizováno             ║
╚══════════════════════════════════════╝

[Konfigurace] TESTOVACÍ (TEST_MODE)
  S1 → xxxxxx-xxxxxx.tmep.cz
  S2 → yyyyyy-yyyyyy.tmep.cz
  S3 → zzzzzz-zzzzzz.tmep.cz

[Senzory]
  SHT40:OK  BME280:OK  LTR390:OK

[Měření]
  Baterie: 2240 mV → 4.000 V
  ESP32 PCB: 31.2°C
  SHT40:  T=22.45°C  RH=58.32%  AH=11.40 g/m³
  BME280: P=1003.21 hPa
  LTR390: ALS... 1024.00  UVS... 0.32  (243 ms)

[Napájení]
  Napájení: 4.000 V (filtr 4.000 V)  →  L0: měření 60 s, odeslání každé 1. měření

[WiFi]
  WiFi OK  (rychlé, kanál 6, 412 ms)
  MojeWifi  RSSI:-58  IP:192.168.1.105

[NTP] přeskočeno — poslední sync před 1260 s

[Buffer]
  RTC: 1/112  [1×1m  0×10m]
  NVS: 0/150  (hodinové průměry)
  Sent RTC: S1:0 S2:0 S3:0
  Sent NVS: S1:0 S2:0 S3:0

[Odesílání]
[RTC fronta] 1/112  [1×1m 0×10m]  (S1:0 S2:0 S3:0 | čeká: 1)
  [S1 T+RH+P] 1 řádků → https://xxxxxx-yyyyyy.tmep.cz
    → HTTP 200 OK  (834 ms)
  [S2 ALS+UV+AH] 1 řádků → https://...
    → HTTP 200 OK  (712 ms)
  [S3 diagnostika] 1 řádků → https://...
    → HTTP 200 OK  (598 ms)
  [RTC] Uvolněno 1 slotů, zbývá 0

[Spánek] L0  běh:3123 ms → spánek:56817 ms
```

Při nižší úrovni napájení se v bootech bez odesílání místo připojení vypíše:
```
[WiFi]
  přeskočeno (L2) — odeslání za 3 měření, data v bufferu
```

### 7.2 Co zkontrolovat

| Co vidíš | Co to znamená |
|---|---|
| `SHT40:OK  BME280:OK  LTR390:OK` | Všechny senzory fungují |
| `SHT40:CHYBA` | Zkontroluj pájení I2C sběrnice (SDA=GPIO19, SCL=GPIO18) |
| `WiFi OK` + IP adresa | WiFi připojeno |
| `WiFi TIMEOUT` | Špatné heslo nebo slabý signál |
| `HTTP 200 OK` | Data úspěšně odeslána na TMEP |
| `HTTP 400` | Špatný formát URL nebo dat — zkontroluj URL v config.h |
| `HTTP -1` | Nelze se připojit — zkontroluj URL (https://, bez lomítka na konci) |
| `rozpočet 45 s vyčerpán` (kód `-3`) | Síť byla příliš pomalá — odesílání se ukončilo, data zůstala v bufferu a odešlou se příště |
| `přeskočeno (Lx)` | Úroveň napájení ≥ L1 — tento boot jen měří, odešle se až při N-tém měření |
| `NTP drift: +X s` | O kolik se odhad času rozešel od minulého syncu (pro nastavení `NTP_SYNC_INTERVAL_SEC`) |

### 7.3 Ověřit data na TMEP.cz

Přejdi na stránku svého senzoru na tmep.cz — první naměřená hodnota by se měla objevit do minuty od odeslání.

---

## 8. Kalibrace baterie

ADC na ESP32-C3 není přesné — před nasazením změř skutečné napětí baterie voltmetrem.

### Postup kalibrace

1. Připoj plně nabitou baterii
2. V Serial monitoru najdi řádek:
   ```
   Baterie: 2240 mV → 4.000 V
   ```
3. Změř skutečné napětí baterie voltmetrem (např. 3.87 V)
4. Spočítej nový koeficient:
   ```
   ADC_TO_BATV = skutečné_napětí_V × 1000 / ADC_hodnota_mV
   ```
   Příklad: `3870 / 2240 = 1.7277`
5. Uprav v `FW_experimental.ino`:
   ```cpp
   #define ADC_TO_BATV  1.7277f
   ```

> Výchozí hodnota `1.7857` byla kalibrována na konkrétním exempláři desky (2240 mV ADC = 4.000 V). Každá deska se mírně liší.

---

## 9. Přechod na produkci

Až firmware funguje správně s testovacími URL, přejdi na produkci:

### 9.1 Změny v `FW_experimental.ino`

```cpp
// Zakomentuj TEST_MODE:
// #define TEST_MODE
```

### 9.2 Změny v `config.h`

```cpp
#define SLEEP_SEC   60   // 1 měření za minutu místo 15s
```

> `DEBUG_LEVEL` není nutné měnit — při odpojení USB se automaticky přepne na `0` (viz sekce 12).

### 9.3 Reset WiFi konfigurace (volitelné)

Pokud chceš smazat uloženou WiFi síť (např. při přesunu na jiné místo):

**Na v4.1+ použij boot tlačítko** (bez nutnosti přenahrávat firmware):
1. Restartuj desku a drž tlačítko IO5
2. Podrž do **modré zóny** (2–4 s)
3. Uvolni → potvrď blikáním (nebo zruš opětovným stiskem)
4. Deska se restartuje a spustí konfigurační portál `LaskaKitMeteo`

Viz [sekce 14 — Boot tlačítko](#14-boot-tlačítko-pouze-v41).

**Na v3.5/v3.6** (bez tlačítka) je nutné přenahrát firmware s dočasnou změnou:
- Přidej do `setup()` před `connectWiFi()` řádek:
  ```cpp
  WiFiManager wm; wm.resetSettings();
  ```
- Nahraj, spustí se portál, nastav novou síť
- Odstraň řádek a nahraj znovu

---

## 10. Dvouúrovňový buffer — jak funguje

Při výpadku WiFi se záznamy průběžně průměrují do hrubších vrstev a přesouvají
mezi dvěma pamětmi — RTC RAM a NVS flash. Díky tomu se starší data neztrácí
ani při vybití baterie, jen se snižuje jejich rozlišení.

### Paměťové úrovně

| Paměť | Přežije deep sleep | Přežije výpadek napájení | Obsah |
|---|---|---|---|
| **RTC RAM** | ✓ | ✗ | Vrstva 0 (1 min) + Vrstva 1 (10 min) |
| **NVS flash** | ✓ | ✓ | Vrstva 2 (1 hod) — hodinové průměry |

### Schéma kompakce

```
Vrstva 0 (1min, RTC)    →  Vrstva 1 (10min, RTC)  :  10 nejstarších → 1 průměr
Vrstva 1 (10min, RTC)   →  Vrstva 2 (1h, NVS)     :   6 nejstarších → 1 průměr (flashAppend)
Vrstva 2 (1h, NVS)      →  zahazuje (FIFO)         :  při dosažení 150 hodinových záznamů
```

Kompakce se spouští automaticky po každém měření funkcí `tieredCompact()`.

### Kapacita při SLEEP_SEC=60

```
vrstva │ paměť │ granularita │ slotů │ min. pokrytí  │ výpočet
───────┼───────┼─────────────┼───────┼───────────────┼──────────────────
  0    │  RTC  │    1 min    │   70  │    1 hodina   │ (70−10)×1min
  1    │  RTC  │   10 min    │   42  │    6 hodin    │ (42−6)×10min
  2    │  NVS  │    1 hod    │  150  │  150 hodin    │ FIFO (nejstarší ven)
───────┼───────┼─────────────┼───────┼───────────────┼──────────────────
       │       │             │  262  │   ~7 dní      │ (7h RTC + 6.25d NVS)
```

*Minimální pokrytí RTC = co zbyde po kompakci. NVS je FIFO — při naplnění se
zahazuje nejstarší hodinový záznam.*

### Příklad: 3 dny bez WiFi

```
Boot 1–60:    RTC plní vrstvu0 (1min záznamy)
Boot 70:      vrstva0 dosáhla 70 → kompakce 10×1min → 1×10min (vrstva1 v RTC)
...
Boot 480:     vrstva1 dosáhla 42 → flashAppend: 6×10min → 1×1h → uloží do NVS
              RTC se zmenší, NVS roste o 1 hodinový průměr za hodinu
...
Po 3 dnech:   NVS: 72 hodinových průměrů  RTC: ~7 hodin aktuálních dat
```

### Chování po obnovení WiFi

Po obnovení spojení `sendAllBuffered()` pošle na každý server **jeden POST** se všemi
neodeslanými řádky v chronologickém pořadí — nejdřív hodinové záznamy z NVS, za nimi
minutová/desetiminutová data z RTC. Delší fronta (víc než `SEND_MAX_ROWS` = 150 řádků)
se pošle po částech.

Díky jednomu POSTu se RTC data nikdy neodešlou dřív než starší NVS data. Kdyby se to
stalo (NVS POST selže, RTC projde), server by pak starší NVS data odmítl jako
„older than last known value" a ztratila by se.

Každý buffer (NVS i RTC) má per-server offsety → žádné duplicity ani při výpadku jednoho serveru.

Buffer/NVS se uvolní až po HTTP 200 od **všech tří serverů**.

> **Poznámka k adjSent:** Po každé kompakci (`doCompact`, `flashAppend`) se offsety automaticky
> přepočítají — s*Sent se posune zpět o počet sloučených záznamů, nebo zarovná na `startIdx`
> pokud jsou některé záznamy z kompaktované oblasti ještě neodesláno. Bez této opravy by
> při částečném odeslání + offline provozu mohlo dojít ke ztrátě záznamu.

### Paměť

```
RTC RAM:  112 slotů × 40 B = 4 480 B  (limit: 8 192 B)
NVS flash: 150 slotů × 40 B = 6 000 B  (limit Preferences namespace: 508 KB)
NVS zápisy: ~1×/hodinu = ~8 760/rok → opotřebení zanedbatelné (wear-leveling, výdrž staletí)
```

RTC RAM přežije deep sleep, ale **ne výpadek napájení**.
NVS flash přežije obojí — hodinové průměry zůstanou i po vybití baterie.

### Měření bez platného timestampu

Při prvním bootu nebo po výpadku napájení je `lastNTPTime = 0`.
Firmware se nejdřív pokusí o WiFi + NTP sync a **až pak uloží měření** do bufferu.
Pokud WiFi selže a timestamp zůstane 0, **měření se zahodí** — data bez časového
kontextu by v TMEP time-series databázi způsobovala zkreslení (TMEP by jim přiřadil
čas odeslání, ne čas měření).

---

## 11. Per-server odesílání

Firmware odesílá na tři nezávislé TMEP.cz servery, každý s jinou sadou dat.
Každý server má vlastní offset — sleduje kolik záznamů přijal.

### Datové kanály

| Server | GUID | GUID 2 | GUID 3 | Automaticky |
|---|---|---|---|---|
| S1 | teplota (°C) | rel. vlhkost (%) | tlak (hPa) | voltage, rssi |
| S2 | světlo ALS | UV index | abs. vlhkost (g/m³) | voltage, rssi |
| S3 | PCB teplota (°C) | výpadky napájení | délka runu (s) | voltage, rssi |

### Odolnost vůči výpadku jednoho serveru

```
Boot 1:
  S1 → HTTP 200  (s1Sent = 5)
  S2 → HTTP 500  (s2Sent = 0)   ← selhání
  S3 → HTTP 200  (s3Sent = 5)
  compact = min(5, 0, 5) = 0   → buffer se NEUVOLNÍ

Boot 2:
  S1 → odešle jen nový záznam [5]  → bez duplicit
  S2 → odešle záznamy [0–5]        → retry + nový
  S3 → odešle jen nový záznam [5]  → bez duplicit
  compact = min(6, 6, 6) = 6  → buffer uvolněn
```

---

## 12. Debug výstup

### Připojení

Otevři Serial Monitor v Arduino IDE: **Tools → Serial Monitor → 115200 baud**

### Automatická detekce USB

```cpp
debugLevel = Serial ? DEBUG_LEVEL : 0;
```

- **USB kabel připojen** → použije se `DEBUG_LEVEL` z `config.h`
- **USB kabel odpojen** → `debugLevel = 0` (ticho, šetří čas a energii)

### Úrovně

| Level | Co uvidíš |
|---|---|
| `0` | Nic (produkce bez kabelu) |
| `1` | Záhlaví bootu, WiFi status, HTTP výsledky, chyby senzorů |
| `2` | Vše z level 1 + hodnoty senzorů, buffer složení, fronta |
| `3` | Vše z level 2 + celá těla CSV odesílaná na server |

> Pro ladění použij `DEBUG_LEVEL 3`, pro běžný monitoring `DEBUG_LEVEL 2`, pro produkci `DEBUG_LEVEL 1`.

### Vysvětlení výstupu záhlaví

```
╔══════════════════════════════════════╗
║ LaskaKit Meteo [EXPERIMENT+TEST]     ║  ← TEST_MODE je zapnutý
║  Boot #42                            ║  ← 42. probuzení od posledního výpadku
║  RTC:  87/112   NVS:  23/150         ║  ← RTC buffer + NVS flash
║  Čas:  2026-03-01 14:23:05           ║  ← odhadnutý lokální čas
╚══════════════════════════════════════╝
```

Pokud nastane výpadek napájení, přibyde řádek:
```
║  [!] VÝPADEK NAPÁJENÍ — RTC resetován ║
```

### Vysvětlení výstupu bufferu

```
RTC: 87/112  [60×1m  27×10m]     ← minutové + desetiminutové záznamy v RTC RAM
NVS: 23/150  (hodinové průměry)  ← hodinové průměry v NVS flash
Sent RTC: S1:60 S2:60 S3:60      ← per-server offsety pro RTC buffer
Sent NVS: S1:20 S2:20 S3:20      ← per-server offsety pro NVS buffer
```

---

## 13. Architektura firmwaru

### Deep sleep flow

```
wakeup
   │
   ├─ WiFi OFF, ADC input
   ├─ [DEBUG_LEVEL > 0] Serial init, čekání na USB CDC max USB_CDC_WAIT_MS (při USB dřív)
   ├─ debugLevel = Serial ? DEBUG_LEVEL : 0
   ├─ [checkBootButton()]  ← jen při HAS_BUTTON + HAS_NEOPIXEL
   │   ├─ VSENSOR ON, IO5 HIGH → přeskoč (VSENSOR zůstane pro senzory)
   │   ├─ IO5 LOW → zobraz zónu barvou LED, čekej na uvolnění
   │   │   zelená(0–2s) / modrá(2–4s) / cyan(4–6s) / bílá(6–8s) / červená(8–10s) / zelená(10s+)
   │   ├─ zóna 0 nebo 5 (zelená) → bez akce
   │   └─ zóna 1–4 → potvrzovací blikání 5s; stisk = zrušení, timeout = akce + restart
   ├─ I2C power ON, Wire.begin
   ├─ Detekce výpadku napájení (rtcMagic)
   │   └─ výpadek: reset RTC proměnných, načti nvsCount z NVS
   ├─ bootCount++, msSinceNTP += lastCycleMs, TZ nastavit
   ├─ [Záhlaví] Boot #, RTC count, NVS count, čas
   │
   ├─ [Senzory] sht4.begin(), bme.begin(), ltr.begin()
   │
   ├─ [Měření]
   │   ├─ readBatVoltage() — analogReadMilliVolts × ADC_TO_BATV
   │   ├─ m.timestamp = getCurrentTimestamp()  ← může být 0 (před NTP)
   │   ├─ readSHT40()      — T, RH, AH (abs. vlhkost dopočítána)
   │   ├─ readBME280()     — P (forced mode)
   │   └─ readLTR390()     — ALS, pak UVS (polling, max 300 ms/měření); v noci UV = 0 bez měření
   │
   ├─ [Napájení]
   │   ├─ updatePowerLevel() — EMA filtr napětí + hystereze → úroveň L0–L6
   │   └─ decideSend() — odeslat jen každé sendEvery-té měření (vždy bez NTP / s portálem)
   │
   ├─ [WiFi + NTP]  ← jen při odesílacím bootu; PŘED uložením do bufferu
   │   ├─ start rozpočtu NET_BUDGET_SEC (45 s) na WiFi + NTP + POSTy
   │   ├─ wifiConfigured=false → WiFiManager portál (180s timeout)
   │   ├─ známý kanál → rychlé připojení (kanál + BSSID, max WIFI_FAST_TIMEOUT_MS)
   │   ├─ jinak / po selhání → běžné připojení (max WIFI_TIMEOUT_SEC), uloží kanál + BSSID
   │   ├─ [NTP]  jen pokud ntpSyncDue() (1× za NTP_SYNC_INTERVAL_SEC) → lastNTPTime, msSinceNTP = 0
   │   └─ if (m.timestamp==0 && lastNTPTime>0) m.timestamp = lastNTPTime
   │
   ├─ [Buffer]
   │   ├─ if (m.timestamp == 0) → ZAHODIT ← WiFi selhala při prvním bootu,
   │   │                                     data bez času jsou pro TMEP bezcenná
   │   ├─ buffer[bufferCount++] = m  (tier=0)
   │   └─ tieredCompact()
   │       ├─ vrstva0 ≥ TIER0_MAX(70) → 10×tier0 → 1×tier1 (v RTC)
   │       └─ vrstva1 ≥ TIER1_MAX(42) → 6×tier1 → 1×tier2 → flashAppend() (do NVS)
   │
   ├─ [Odesílání]  (jen při wifiConnected)
   │   └─ sendAllBuffered()  ← jeden POST na server: NVS řádky + RTC řádky chronologicky
   │       ├─ po částech max SEND_MAX_ROWS řádků
   │       ├─ HTTP 400 „older than…" → přeskočit nejstarší řádek (nejdřív z NVS), retry
   │       ├─ málo času v rozpočtu → POST se nespustí (HTTP_BUDGET −3 = selhání)
   │       ├─ per-server offsety: nvs1/2/3Sent + s1/2/3Sent
   │       └─ uvolni záznamy přijaté všemi třemi (NVS i RTC)
   │
   ├─ WiFi.disconnect()
   ├─ I2C power OFF
   ├─ lastCycleMs = běh + BOOT_OVERHEAD_MS + spánek
   └─ deep sleep na (perioda úrovně − běh − overhead), při překročení SLEEP_MIN_SEC
```

Veškerá logika je v `setup()`. `loop()` je prázdný — po `esp_deep_sleep_start()` se nikdy nedostane.

### RTC RAM — co přežije deep sleep

```cpp
RTC_DATA_ATTR uint32_t    rtcMagic;        // detekce výpadku napájení
RTC_DATA_ATTR uint8_t     bufferCount;     // počet záznamů v RTC bufferu
RTC_DATA_ATTR uint32_t    bootCount;       // čítač probuzení
RTC_DATA_ATTR uint32_t    lastNTPTime;     // Unix čas začátku bootu s posledním NTP syncem
RTC_DATA_ATTR uint64_t    msSinceNTP;      // součet skutečných délek cyklů od NTP syncu (ms)
RTC_DATA_ATTR uint32_t    lastCycleMs;     // délka předchozího cyklu (běh + overhead + spánek)
RTC_DATA_ATTR uint8_t     powerLevel;      // úroveň napájení (index do POWER_LEVELS)
RTC_DATA_ATTR float       batFilt;         // filtrované napětí baterie (EMA)
RTC_DATA_ATTR uint8_t     measSinceSend;   // měření od posledního pokusu o odeslání
RTC_DATA_ATTR bool        wifiConfigured;  // příznak prvního WiFi nastavení
RTC_DATA_ATTR uint8_t     wifiChannel;     // kanál posledního AP (0 = neznámý)
RTC_DATA_ATTR uint8_t     wifiBssid[6];    // BSSID posledního AP (rychlé připojení)
RTC_DATA_ATTR uint8_t     s1Sent, s2Sent, s3Sent;         // per-server offsety (RTC)
RTC_DATA_ATTR uint8_t     nvs1Sent, nvs2Sent, nvs3Sent;   // per-server offsety (NVS)
RTC_DATA_ATTR uint8_t     nvsCount;        // cache počtu NVS záznamů
RTC_DATA_ATTR uint8_t     lastRunDuration; // délka předchozího cyklu v s (uložena před spánkem)
RTC_DATA_ATTR uint8_t     powerLossCnt;    // počet výpadků napájení (z NVS)
RTC_DATA_ATTR uint8_t     s1Fail, s2Fail, s3Fail;
RTC_DATA_ATTR int16_t     s1LastCode, s2LastCode, s3LastCode;
RTC_DATA_ATTR Measurement buffer[BUFFER_MAX];  // 112 × 40 B = 4 480 B
```

### NVS flash — co přežije výpadek napájení

Hodinové průměry (tier2) jsou uloženy v `Preferences` namespace `"meteo"`:

```
klíč "cnt"   → uint8_t  — počet uložených záznamů
klíč "buf"   → bytes    — nvsCount × sizeof(Measurement)
klíč "ploss" → uint8_t  — počítadlo výpadků napájení (persistentní)
```

Data se načítají **lazy** — jen při `flashAppend()` nebo když `sendAllBuffered()` má co z NVS odeslat.
Zápis probíhá ~1× za hodinu (při vzniku nového hodinového průměru).

### Timestampy bez RTC

Bez externího RTC se čas odhaduje ze součtu skutečných délek cyklů:
```
lastCycleMs           = běh + BOOT_OVERHEAD_MS + spánek      (uloženo před spánkem)
msSinceNTP           += lastCycleMs                           (při každém bootu)
getCurrentTimestamp() = lastNTPTime + msSinceNTP / 1000
```

Funguje i při proměnné periodě (1 / 5 / 15 min podle úrovně napájení) a při přetaženém
běhu (spánek jen `SLEEP_MIN_SEC`). Při NTP syncu se `lastNTPTime` nastaví na čas začátku
bootu a `msSinceNTP` vynuluje. NTP sync probíhá jen 1× za `NTP_SYNC_INTERVAL_SEC`
(a jen v odesílacím bootu); při syncu se vypíše `NTP drift` — o kolik se odhad rozešel.
Pokud `lastNTPTime == 0` (před prvním NTP syncem), vrací 0.
Měření s `timestamp == 0` se **nezapíše do bufferu** — viz sekce 10.

### CSV formát odesílaný na TMEP

```
YYYY-MM-DD HH:MM:SS;GUID;GUID2;GUID3;voltage;rssi
2026-03-01 14:23:05;22.45;58.32;1003.21;4.000;-58
2026-03-01 14:24:05;22.47;58.28;1003.19;3.998;-58
```

Každý řádek = jedno měření. Batch = všechny záznamy od posledního úspěšného odeslání.

---

## 14. Boot tlačítko (pouze v4.1+)

Pokud máš desku **LaskaKit Meteo Mini v4.1+**, nastav `BOARD_VERSION 41` v `config.h` —
firmware automaticky aktivuje tlačítko (IO5) a LED (IO9). Při bootu stiskni tlačítko a vyber akci podle délky stisku.

### Zóny

| Délka stisku | Barva LED | Akce po uvolnění |
|---|---|---|
| 0–2 s | zelená | normální boot — žádná akce |
| 2–4 s | modrá | reset WiFi přihlašovacích údajů (spustí konfigurační portál) |
| 4–6 s | cyan | smazání RTC + NVS bufferů |
| 6–8 s | bílá | factory reset bez WiFi — buffery + reset bootCount + NTP |
| 8–10 s | červená | factory reset úplný — buffery + bootCount + NTP + WiFi přihlašovací údaje |
| 10+ s | zelená | přestřelil jsi — žádná akce |

> Barvy jsou voleny pro dobrou rozlišitelnost na SMD LED. Žlutá a oranžová jsou na SK6812 špatně rozlišitelné, proto se nepoužívají.

### Potvrzovací fáze

Po uvolnění v akční zóně LED **5 sekund bliká** (250 ms střídání). Tato fáze slouží jako pojistka:

- **Nestiskneš nic** → po 5 sekundách se akce provede a ESP restartuje.
- **Stiskneš tlačítko** (kdykoli během blikání) → akce se **zruší**, boot pokračuje normálně.

### Použití

```
1. Připoj USB kabel (volitelné, pro sledování na Serial Monitoru)
2. Stiskni RESET nebo odpoj a připoj napájení
3. Podržuj tlačítko IO5 — LED změní barvu podle délky stisku
4. V požadované zóně tlačítko uvolni
5. Sleduj blikání (3 s) — chceš-li zrušit, stiskni znovu
6. Po provedení akce se ESP automaticky restartuje
```

> Pro v4.1+ nastav `#define BOARD_VERSION 41` v `config.h` — `HAS_BUTTON` a `HAS_NEOPIXEL` se aktivují automaticky.
> Na starších deskách nechej výchozí `BOARD_VERSION 35` (nebo odpovídající verzi).

---

## 15. Řešení problémů

### Senzor hlásí CHYBA

| Problém | Možná příčina | Řešení |
|---|---|---|
| `SHT40:CHYBA` | Špatná I2C adresa nebo zapojení | Zkontroluj pájení SDA(GPIO19)/SCL(GPIO18) |
| `BME280:CHYBA` | I2C adresa 0x76 místo 0x77 | Změn `BME280_ADDR` na `0x76` |
| `LTR390:CHYBA` | Nedostatečné napájení | Zkontroluj GPIO4 (I2C power) |

### WiFi se stále připojuje přes portál

Příznak `wifiConfigured` se uložil jako `false` — může nastat po výpadku napájení.
Portál se spustí jen jednou, pak si zapamatuje. Nastav WiFi znovu přes portál.

### HTTP 400 Bad Request

- Zkontroluj URL v `config.h` — nesmí mít `/index.php` ani jiné přípony
- URL musí začínat `https://` a nesmí mít lomítko na konci: `https://xxxxxx-yyyyyy.tmep.cz`
- Ověř, že senzor na TMEP.cz existuje a je aktivní

### HTTP -1 (connection failed)

- Zkontroluj, že URL začíná `https://` (ne `http://`)
- TMEP batch endpoint vyžaduje HTTPS — HTTP vrací 400

### Buffer se nemaže ani po úspěšném odeslání

Jeden ze tří serverů pravděpodobně nevrátil HTTP 200 — zkontroluj řádek:
```
Selhání: S1=0×(200) S2=3×(500) S3=0×(200)
```
Buffer se uvolní až po potvrzení od všech tří.

### Data na TMEP chodí jen jednou za několik minut

Normální chování při nižší úrovni napájení (L1–L6) — stanice měří dál, ale odesílá jen
každé N-té měření (hromadně, se správnými časy). Aktuální úroveň je vidět ve výpisu
`[Napájení]` a `[Spánek] Lx`. Prahy lze upravit v `POWER_LEVELS` v `config.h`.

### Odesílání končí hláškou „rozpočet 45 s vyčerpán"

Síť byla příliš pomalá (slabý signál, pomalý server). Odesílání se ukončilo jako neúspěšné
(kód `-3`), data zůstala v bufferu a odešlou se v příštím odesílacím bootu. Rozpočet lze
změnit v `NET_BUDGET_SEC`.

### Timestamp je "nesynchronizováno"

Před prvním NTP syncem nebo po výpadku baterie. Normální stav.
Po úspěšném WiFi připojení se synchronizuje automaticky.

> **Důležité:** Při prvním bootu nebo po výpadku napájení se firmware nejdřív
> pokusí o WiFi + NTP, a teprve pak uloží měření do bufferu. Pokud WiFi selže
> a timestamp zůstane 0, **měření se zahodí** — viz sekce 10. Přístroj tak
> nezahltí TMEP záznamy bez smysluplného časového kontextu.

### Buffer stoupá, ale NVS zůstává 0

NVS se plní až po kompakci vrstva1→vrstva2, která nastane po **42 desetiminutových
záznamech** (= ~7 hodin měření). Předtím NVS zůstává prázdné — to je normální.

### Po výpadku napájení zmizela stará data

RTC RAM (minutová + desetiminutová data) se při výpadku napájení vynuluje.
Data v NVS flash (hodinové průměry) přežijí a odešlou se při příštím WiFi připojení.
Zobrazí se hlášení `[!] VÝPADEK NAPÁJENÍ — RTC resetován` v záhlaví.

### Stará data v NVS blokují odesílání

**Příznaky:** Při každém bootu `HTTP 400 — Date is older than last known value`, buffer se nemaže.

**Příčina:** V NVS flash jsou záznamy s timestampem starším než poslední hodnota přijatá serverem
(např. po flashování firmwaru s `TEST_ADJSENT`, nebo po resetu systémového času).

**Automatická oprava:** Pokud je `HTTP_STALE_RESPONSE` v `config.h` nastaven (výchozí stav),
firmware nejstarší záznam automaticky přeskočí a retryuje ve stejném bootu — buffer se postupně
vyčistí sám bez zásahu uživatele.

**Ruční okamžité smazání:** Pokud chceš zahodit vše najednou:
1. V `FW_experimental.ino` odkomentuj: `#define CLEAR_BUFFERS`
2. Nahraj firmware
3. Záhlaví vypíše: `[CLEAR_BUFFERS] RTC buffer + NVS smazány. Zakomentuj CLEAR_BUFFERS a nahraj znovu.`
4. Zakomentuj `CLEAR_BUFFERS` zpět a nahraj znovu

> **Pozor:** `CLEAR_BUFFERS` smaže i legitimní neodeslaná data — použij jen když si jistý, že buffer
> obsahuje jen zastaralé nebo testovací záznamy.

### Deska nejde nahrát

- Drž tlačítko **BOOT** a stiskni **RESET** → pustit BOOT
- Zkontroluj, že je zvolen správný COM port
- Zkontroluj nastavení **USB CDC On Boot = Enabled**

---

## 16. Hardware a zapojení

### Komponenty

| Komponenta | Účel | I2C adresa |
|---|---|---|
| ESP32-C3 (LaskaKit Meteo Mini) | MCU, WiFi | — |
| SHT40 | teplota, relativní vlhkost | 0x44 |
| BME280 | atmosferický tlak | 0x77 |
| LTR390 | UV index, světlo (ALS) | 0x53 |
| LiPol 900 mAh | napájení | — |
| Solární panel 5V/4W | dobíjení přes TP4056 | — |

### Piny

Piny jsou definovány v `pinout.h` a vybírány automaticky podle `BOARD_VERSION` v `config.h`.

| Signál | `PIN_*` | v3.5 / v3.6 | v4.1+ | Poznámka |
|---|---|---|---|---|
| I2C data | `PIN_SDA` | GPIO 19 | GPIO 19 | |
| I2C hodiny | `PIN_SCL` | GPIO 18 | GPIO 18 | |
| uSUP EN / VSENSOR | `PIN_I2C_PWR` | **GPIO 3** | **GPIO 4** | napájení senzorů a LED |
| ADC baterie | `PIN_ADC` | GPIO 0 | GPIO 0 | dělič napětí na desce |
| Tlačítko | `PIN_BTN` | — | GPIO 5 | aktivní LOW, pull-up 10 kΩ na VSENSOR, 1 µF |
| LED SK6812 | `PIN_LED` | — (IO9=FLASH) | GPIO 9 | RGB NeoPixel, napájení přes PIN_I2C_PWR |
| 1-Wire DS18B20 | `PIN_1WIRE` | GPIO 10 | GPIO 10 | pin na desce, zatím neosazeno |

> Pro správný výběr pinů stačí nastavit `BOARD_VERSION` v `config.h`:
> - `35` = v3.5 nebo v3.6 (IO3 pro VSENSOR, IO9 jako FLASH pin)
> - `41` = v4.1+ (IO4 pro VSENSOR, IO5 = tlačítko, IO9 = LED)

### Spotřeba

| Stav | Proud |
|---|---|
| Deep sleep | ~10–15 µA |
| Aktivní měření | ~20–40 mA |
| WiFi přenos | ~80–150 mA |
| Typický průměr (60s cyklus) | ~0.3–0.5 mA |

Při kapacitě baterie 900 mAh a solárním panelu 5V/4W vydrží jednotka bez přímého slunce přibližně **75–125 dní** (závisí na WiFi dostupnosti a teplotě).

---

## 17. Referenční tabulky

### Paměťová mapa

**RTC RAM** (přežije deep sleep):
```
Proměnné (metadata):     ~90 B
Buffer (112 × 40 B):   4 480 B
───────────────────────────────
Celkem:                4 570 B
Limit ESP32-C3 RTC:    8 192 B
Volné:                 3 620 B
(+ 1 536 B log simulace jen při TEST_SIM)
```

**NVS flash** (přežije výpadek napájení):
```
nvsLocalBuf (150 × 40 B):  6 000 B   ← statická globální proměnná, načtena lazy
NVS klíče: "cnt" + "buf"              ← namespace "meteo" v Preferences
Zápisy: ~1×/hodinu → opotřebení zanedbatelné (wear-leveling)
```

### Struktura záznamu `Measurement` (40 B)

| Pole | Typ | Velikost | Popis |
|---|---|---|---|
| `timestamp` | `uint32_t` | 4 B | Unix UTC (0 = neznámý) |
| `tier` | `uint8_t` | 1 B | Vrstva: 0=1min, 1=10min, 2=1h |
| `powerLossCnt` | `uint8_t` | 1 B | Počet výpadků napájení od 1. spuštění (z NVS, max 255) |
| `runDuration` | `uint8_t` | 1 B | Délka předchozího cyklu — nelineární encoding: 0–150 = 0.0–15.0 s (kroky 0.1 s), 151–255 = 16–120 s (kroky 1 s); 0 = první boot / neznámý |
| `_pad` | `uint8_t` | 1 B | Zarovnání na 4 B |
| `temperature` | `float` | 4 B | °C (-100 = nedostupný) |
| `relHumidity` | `float` | 4 B | % RH (-1 = nedostupný) |
| `pressure` | `float` | 4 B | hPa (-1 = nedostupný) |
| `absHumidity` | `float` | 4 B | g/m³ (-1 = nedostupný) |
| `als` | `float` | 4 B | Světlo (-1 = nedostupný) |
| `uvs` | `float` | 4 B | UV index (-1 = nedostupný) |
| `batVoltage` | `float` | 4 B | V |
| `pcbTemp` | `float` | 4 B | °C — interní teplota ESP32 (-100 = nedostupný) |

### Použité knihovny

| Knihovna | Verze | Zdroj |
|---|---|---|
| Adafruit SHT4x | ≥ 1.0 | Library Manager |
| Adafruit BME280 | ≥ 2.2 | Library Manager |
| Adafruit LTR390 | ≥ 1.0 | Library Manager |
| Adafruit Unified Sensor | ≥ 1.1 | Library Manager (závislost) |
| Adafruit NeoPixel | ≥ 1.10 | Library Manager (pouze pro v4.1+, `BOARD_VERSION >= 41`) |
| WiFiManager (tzapu) | ≥ 2.0 | Library Manager |
| Arduino ESP32 core | ≥ 2.0 | Boards Manager (`setHandshakeTimeout`, `setConnectTimeout`) |

---

## 18. Úspora energie — úrovně napájení

V zimě solární panel nestačí. Největší spotřebu má WiFi + HTTPS (boot s odesíláním trvá
několik sekund při ~100 mA, boot jen s měřením asi 0,3 s při ~25 mA). Firmware proto
podle napětí baterie omezuje odesílání a v krajním případě i měření.

### Úrovně (`POWER_LEVELS` v `config.h`)

| Úroveň | Napětí (filtrované) | Perioda měření | Odeslání | Interval odesílání |
|---|---|---|---|---|
| L0 | ≥ 3.90 V | 1 min | každé měření | 1 min |
| L1 | < 3.90 V | 1 min | každé 2. | 2 min |
| L2 | < 3.80 V | 1 min | každé 5. | 5 min |
| L3 | < 3.75 V | 1 min | každé 7. | 7 min |
| L4 | < 3.70 V | 1 min | každé 10. | 10 min |
| L5 | < 3.60 V | 5 min | každé 2. | 10 min |
| L6 | < 3.50 V | 15 min | každé | 15 min |

- Napětí se měří na začátku bootu, kdy je WiFi vypnutá — pokles napětí při vysílání úroveň neovlivní.
- **EMA filtr** (`BAT_FILTER_ALPHA` = 0.3) — jeden výkyv neskočí o několik úrovní.
- **Hystereze** (`BAT_HYST_V` = 0.05 V) — dolů hned pod prahem, nahoru až nad práh + 0.05 V.
- Napětí pod `BAT_VALID_MIN` (2.5 V) = chybné měření → úroveň se nemění.
- Mezi odesláními se data jen ukládají do bufferu (se správným časem) a odešlou se hromadně.
- Po každém pokusu o odeslání (i neúspěšném) se počítadlo nuluje — bez WiFi se tedy
  nezkouší připojovat každou minutu, ale až po dalších N měřeních.
- Vždy se odesílá, pokud ještě není znám čas (NTP) nebo je potřeba konfigurační portál.

> Prahy jsou výchozí odhad pro LiPol (4.2 V plná, ~3.5 V téměř prázdná). Uprav je podle
> napětí, při kterém tvoje stanice v zimě začíná vypadávat.

### Časový rozpočet na síť

Celý síťový blok (WiFi + NTP + všechny POSTy) má v jednom bootu max. `NET_BUDGET_SEC` = 45 s.
TLS handshake má jinak výchozí timeout 120 s — při slabém signálu by jeden POST visel 2 minuty.
Nově je handshake, připojení i čekání na odpověď omezeno na `HTTP_TIMEOUT_SEC` (a zbytek
rozpočtu). Když zbývá méně než `NET_MIN_POST_MS`, další POST se nespustí (`-3`, selhání),
data zůstanou v bufferu. Jeden POST může rozpočet přetáhnout nejvýš o jeden timeout.

### Další úspory

| Úspora | Jak | Přínos |
|---|---|---|
| Rychlé WiFi připojení | Kanál + BSSID routeru v RTC → připojení bez skenování; po selhání běžné připojení | 1–3 s na připojení |
| NTP 1× za hodinu | `NTP_SYNC_INTERVAL_SEC`; mezi tím odhad času ze součtu cyklů | 0.3–2 s na odesílání |
| LTR390 polling | Místo pevných 600 + 500 ms čeká jen na dokončení měření (~100 ms) | ~0.8 s každý boot |
| UV v noci | ALS < `UV_SKIP_ALS_BELOW` → UV se neměří, uloží se 0 | další ~0.1 s v noci |
| USB čekání | `DEBUG_LEVEL 0` vypne Serial a čekání na USB | 100 ms každý boot |
| Jeden POST na server | NVS + RTC data dohromady | až 3 TLS handshaky po výpadku WiFi |

### Prověřeno a zamítnuto

- **HTTP místo HTTPS** — TMEP batch CSV endpoint vyžaduje HTTPS (HTTP vrací 400).
- **Znovupoužití TLS spojení** — každý server je jiná subdoména → nové spojení je nutné.

---

## 19. Automatické testy

Testy se zapínají v `test.h`. Oba režimy **mažou RTC i NVS buffery** — nahrávej je jen
na stole, ne na stanici s neodeslanými daty. Vyžadují `DEBUG_LEVEL > 0`.
Po testu přepínač zakomentuj a nahraj firmware znovu.

### `TEST_UNIT` — jednotkové testy (pár sekund, bez sítě)

Po startu počká na Serial monitor (max 5 s), spustí testy, vypíše `[PASS]`/`[FAIL]`
a pak každých 10 s opakuje souhrn.

| Oblast | Co se ověřuje |
|---|---|
| Úrovně napájení | prahy L0–L6, přeskočení úrovně, hystereze nahoru, filtr (jednorázový pokles), chybné měření |
| Časová razítka | součet cyklů 1/5/15 min + přetažený cyklus, akumulace ms zbytků, čas 0 bez NTP |
| Interval NTP | sync bez času, před uplynutím intervalu ne, po uplynutí ano |
| Interval odesílání | každé N-té měření, sendEvery=1, změna úrovně, nulování počítadla, vynucení bez NTP / s portálem |
| UV v noci | práh ALS, nedostupné ALS |
| Počítání výpadků | pod `PLOSS_MIN_BAT_V` (2.8 V) se výpadek nepočítá |
| Interval OTA | první kontrola, před/po uplynutí `OTA_CHECK_INTERVAL_SEC`, skok času zpět |
| Rozpočet na síť | vyčerpaný rozpočet → POST se nespustí, počítá se jako selhání (`-3`) |
| Sloučený POST | simulovaný server: plná NVS (150) + RTC (112) fronta, dělení po 150 řádcích, chronologie, přeskočení „starého data", výpadek S3 → RTC se neposílá, dohnání fronty, uvolnění bufferů |

### `TEST_SIM` — simulace vybíjení baterie (pár minut)

Běží na **skutečných deep-sleep cyklech** — ověří celý `setup()` včetně spánku a RTC paměti.

- **Napětí** se simuluje podle kroku: pokles 4.05 → 3.40 V (−0.02 V/krok), vzestup na
  4.10 V (+0.04 V/krok) a 4 kroky držení (~56 kroků).
- **Čas je zrychlený** `SIM_TIME_SCALE` = 60× — perioda 1 min trvá 1 s, 15 min jen 15 s,
  interval NTP 1 h jen 1 min. Celá simulace zabere zhruba 3–5 minut.
- **WiFi** se připojuje skutečně (ověří rychlé připojení a NTP); bez WiFi se ověří jen logika.
- **HTTP** je simulované (vrací 200) — na servery se nic neposílá. Se `SIM_REAL_SEND`
  se odesílá skutečně (jen s `TEST_MODE`!).

Po posledním kroku se vypíše tabulka všech kroků (napětí, filtr, úroveň, odeslání, WiFi,
NTP, doba běhu, délka cyklu, čas) a automatické vyhodnocení:

- úroveň při poklesu jen roste, při vzestupu jen klesá; dosažena L6, na konci L0,
- přechody odpovídají prahům a hysterezi,
- odesílání přesně každé N-té měření podle úrovně,
- délka cyklu odpovídá periodě úrovně,
- časová razítka rostou o skutečnou délku cyklu,
- žádný boot nepřekročil rozpočet na síť,
- další WiFi připojení používají rychlou cestu, proběhl NTP sync.

Výsledek se opakuje každých 15 s; **reset desky** spustí simulaci znovu.

> Během simulace se USB při každém deep sleepu odpojí — průběžné výpisy mohou chybět,
> rozhodující je závěrečná tabulka, která se opakuje.

### `SIM_SENSORS` — testovací deska bez čidel

Čidla se vůbec neinicializují; místo nich se generují náhodná data s denním průběhem
(teplota 2–14 °C s maximem ve 14 h, vlhkost opačně, tlak pomalé vlny kolem 1013 hPa,
světlo a UV jen 6–18 h se „oblačností“). Vše ostatní běží normálně — WiFi, buffer, odesílání, OTA.
Bez baterie (napětí < `BAT_VALID_MIN`) se dosadí ~3.95 V, takže deska odesílá každé měření.

Vyžaduje `TEST_MODE` (jinak chyba překladu) — vymyšlená data nesmí odejít na produkční servery.
**Nenahrávat do meteostanice.**

### Co testy nepokrývají

- Skutečné měření LTR390 (polling, noc) — ověř ve výpisu `[Měření]` a porovnej UV v poledne s dřívějšími daty.
- Skutečné chování TMEP (limit řádků, HTTPS timeouty) — ověř s `TEST_MODE` a `SIM_REAL_SEND`.
- OTA stahování — v testech je OTA vypnuté; ověř ručně podle kapitoly 20.

---

## 20. OTA — aktualizace firmwaru z internetu

Stanice si sama stáhne nový firmware ze zadané URL — bez USB a bez tlačítka.

### Nastavení

1. **Partition scheme** (Arduino IDE → Tools) musí mít dva OTA oddíly — výchozí
   *Default 4MB with spiffs (1.2MB APP)* vyhovuje. Změna partition scheme vyžaduje jedno nahrání přes USB.
2. Do `secrets.h` doplň (mimo bloky `#ifdef TEST_MODE`):
   ```cpp
   #define OTA_URL "https://muj-server.cz/meteo/FW_experimental.ino.bin"
   ```
   Bez `OTA_URL` je OTA vypnuté (záhlaví logu vypíše `OTA: vypnuto (chybí OTA_URL)`).
3. Nový firmware: **Sketch → Export Compiled Binary** → soubor `FW_experimental.ino.bin`
   (ne `.hex` — ESP32 používá `.bin`) nahraj na URL místo starého.

Server musí posílat `Content-Length` (běžný statický soubor) a ideálně `ETag` nebo `Last-Modified`
(GitHub raw, vlastní web, NAS — vyhovuje; přesměrování se sleduje).
**`.bin` obsahuje URL serverů ze `secrets.h` — nehostuj ho veřejně.**

### Jak to funguje

- Kontrola jen v odesílacím bootu (WiFi už je připojená), **po odeslání dat**, nejvýš 1× za
  `OTA_CHECK_INTERVAL_SEC` (30 min). Při nízké úrovni napájení tedy může čekat až 15 min navíc.
- Jeden HTTPS GET: porovná se `ETag` / `Last-Modified` (jinak velikost) s hodnotou uloženou v NVS.
  Beze změny se spojení hned zavře (~1–2 s navíc).
- Změna → stažení do druhého oddílu, ověření, uložení tagu a restart do nového firmwaru.
  RTC buffer a čas se zachovají (pokud nový firmware nezměnil `RTC_MAGIC`).
- Neprovádí se při filtrovaném napětí pod `OTA_MIN_BAT_V` (3.70 V); stahování max `OTA_TIMEOUT_SEC` (90 s).
- **První kontrola** po nahrání přes USB tag jen uloží (předpokládá, že firmware v zařízení odpovídá
  souboru na serveru). Aktualizaci spustí až další změna souboru.
- Ověření po aktualizaci: řádek `FW:` v záhlaví logu ukazuje datum a čas sestavení.

### Vývojový režim

`#define OTA_CHECK_EVERY_BOOT` v `config.h` → kontrola při **každém bootu** a WiFi se připojí vždy
(i když úroveň napájení odesílání odkládá). Výrazně vyšší spotřeba — po vývoji zakomentovat.

| Konstanta | Výchozí | Význam |
|---|---|---|
| `OTA_ENABLE` | zapnuto | zakomentovat = OTA úplně vypnuto |
| `OTA_CHECK_INTERVAL_SEC` | 1800 | interval kontroly (s) |
| `OTA_CHECK_EVERY_BOOT` | vypnuto | vývoj: kontrola každý boot |
| `OTA_MIN_BAT_V` | 3.70 | minimální napětí pro OTA (V) |
| `OTA_TIMEOUT_SEC` | 90 | max. doba stahování (s) |

### Počítání výpadků napájení

`powerLossCnt` (S3, G2) se nezvýší, pokud je při startu napětí pod `PLOSS_MIN_BAT_V` (2.8 V —
restart vybité baterie), po SW restartu (OTA) ani po akci tlačítka.

> Pozor: při startu z úplně vybité baterie se deska často rozběhne až při nabíjení ze soláru,
> kdy napětí už může být nad 2.8 V — takový restart se pak započítá.
