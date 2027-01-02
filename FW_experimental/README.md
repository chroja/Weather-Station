# FW_experimental — Experimentální firmware pro LaskaKit Meteo Mini

Rozšířená verze staršího firmwaru (`FW_old/weather_mini.ino`) s podporou
dvouúrovňového offline bufferu (RTC RAM + NVS flash), per-server odesílání
a víceúrovňového debugování.

Firmware zvládne výpadek WiFi až **~7 dní** bez ztráty dat:
- **RTC RAM** (přežije deep sleep): minutová a desetiminutová data, ~7 hodin
- **NVS flash** (přežije výpadek napájení): hodinové průměry, ~6 dní

Po obnovení spojení se vše odešle na TMEP.cz jako batch — nejdřív nejstarší
hodinové záznamy z NVS, pak aktuální data z RTC.

---

## Obsah

1. [Požadavky](#1-požadavky)
2. [Nastavení Arduino IDE](#2-nastavení-arduino-ide)
3. [Nastavení TMEP.cz](#3-nastavení-tmepcz)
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
18. [Šetření baterie](#18-šetření-baterie)

---

## 1. Požadavky

### Hardware
- LaskaKit DIY Mini Weather Station (ESP32-C3)
- SHT40 (teplota + vlhkost), BME280 (tlak), LTR390 (UV + světlo)
- STEMMA QT / Qwiic JST SH 4-pin kabely pro propojení senzorů přes I2C (různé délky)
- LiPol baterie 900 mAh (původní) nebo cca 3000 mAh (teď osazená) + solární panel 5V/4W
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
| S2 | Meteo — světlo/UV/abs.vlhkost | GUID=světlo ALS (surová hodnota), GUID 2=UV (surová hodnota), GUID 3=abs. vlhkost (g/m³) |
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
- GUID (1. hodnota): název `Světlo ALS` — bez jednotky, surová hodnota čidla
- GUID 2 (2. hodnota): název `UV surové` — bez jednotky, surová hodnota čidla
- GUID 3 (3. hodnota): název `Abs. vlhkost` — jednotka `g/m³`
- voltage a rssi jsou výchozí a nedají se v administraci změnit

> **Pozor:** světlo a UV odcházejí tak, jak je vrátí LTR390 (zisk 6×, rozlišení 18 bitů). Firmware je nepřepočítává,
> takže to **nejsou luxy ani UV index**. Hodí se na sledování průběhu dne, ne na porovnání s předpovědí.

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

Pak otevři `secrets.h` a vyplň **oba bloky**, testovací i ostré adresy. Firmware je zná zároveň a za běhu mezi nimi přepíná:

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

Na začátku souboru jsou přepínače, oba jsou ve výchozím stavu vypnuté:

```cpp
//#define TEST_MODE
//#define CLEAR_BUFFERS
```

Testovací přepínače jsou v `test.h` (odkomentuj tam):

```cpp
// #define TEST_ALL
// #define TEST_BATTERY_SIM
// #define TEST_WIFI_OUTAGE
// #define TEST_SEND
// #define TEST_ADJSENT
// #define TEST_RUNDURATION
// #define TEST_POWERSAVE
```

| Přepínač | Zapnutý | Vypnutý |
|---|---|---|
| `TEST_MODE` | Vždy testovací URL ze `secrets.h` | Produkční URL; na v4.1+ lze přepnout tlačítkem ([sekce 14](#testovací-režim)) |
| `TEST_ALL` | Spustí všechny testy najednou, jednou po nahrání nebo resetu, a vypíše průběh a souhrn na Serial (viz níže) | Normální provoz |
| `TEST_BATTERY_SIM` | Simulace vybití a nabití baterie přes všechny úrovně odesílání, asi 20 minut, jen v testovacím režimu (viz níže) | Normální provoz |
| `TEST_WIFI_OUTAGE` | Krátký a dlouhý výpadek WiFi s plně nabitou baterií, asi 10 minut, jen v testovacím režimu (viz níže) | Normální provoz |
| `TEST_SEND` | Odešle jen jeden pevný CSV řádek (diagnostika spojení) | Normální provoz |
| `TEST_ADJSENT` | Spustí 4 unit testy opravy adjSent a vypíše PASS/FAIL na Serial | Normální provoz |
| `TEST_RUNDURATION` | Spustí unit testy nelineárního encodingu `runDuration` a vypíše PASS/FAIL na Serial | Normální provoz |
| `TEST_POWERSAVE` | Spustí unit testy šetření baterie (interval NTP, limit na síť, četnost odesílání, UV) a vypíše PASS/FAIL na Serial. **Maže RTC buffer.** Nic neodesílá | Normální provoz |
| `CLEAR_BUFFERS` | Při startu smaže veškerá neodeslaná data (RTC buffer + NVS flash) | Normální provoz |

**Celý test se závěrečnou tabulkou**

Proběhnou za sebou rychlé kontroly, výpadek WiFi (asi 10 minut) a simulace napětí (asi 20 minut). Trvá to asi **30 minut** a stanice musí být
v testovacím režimu. Spustit ho jde dvěma způsoby:

- **Tlačítkem** (2. zóna, modrá + červená, [sekce 14](#14-boot-tlačítko-pouze-v41)). Funguje v běžném firmwaru, přepínače v `test.h`
  zůstanou vypnuté. Baterie musí mít víc než 3,80 V (`TEST_MIN_BATTERY_V` v `config.h`).
- **Přepínači** `TEST_ALL`, `TEST_BATTERY_SIM` a `TEST_WIFI_OUTAGE`. Testy se pak spustí samy po nahrání a po každém
  resetu, napětí baterie se nekontroluje. Zapnout jde i jen některé.

Jak běží:

- Na začátku je **odpočet 30 s** (`TEST_START_WAIT_SEC`), aby se stihl otevřít sériový monitor. Podruhé se během testu neopakuje.
- Na konci se mezi řádky `TABULKA VÝSLEDKŮ – ZAČÁTEK` a `KONEC` vypíše jedna tabulka v Markdownu. Je v ní každá skupina
  rychlých kontrol, každá úroveň napětí a každý krok výpadku: podmínky, počet měření, doručené řádky, doba běhu desky
  a výsledek. Název WiFi ani adresy serverů v ní nejsou.
- Když některá kontrola neprojde, další testy pokračují a v tabulce je u ní **CHYBA**. Test, který se nespustil, má
  **neproběhlo**. Po pádu nebo restartu desky test skončí bez tabulky a stanice měří dál normálně.
- **Po tabulce test končí a stanice zůstane stát:** neměří ani neodesílá. LED každé 3 s krátce blikne, **zeleně**, když vše
  prošlo, **červeně**, když je v tabulce chyba. Po testu spuštěném tlačítkem ji **RESET vrátí do normálního provozu**
  (zůstane v testovacím režimu, vypni ho růžovou zónou). Se zapnutými přepínači RESET spustí testy znovu.
- Barvu LED napíše i poslední řádek výpisu, například `LED bliká zeleně (vše prošlo)`.
- V ostrém režimu se simulace nespustí a stanice se nikdy nezastaví.
- **Neodeslaná ostrá data v NVS** (hodinové průměry) zůstanou beze změny, testy mají v NVS vlastní místo. Minutová data
  v RTC bufferu se ztratí, stejně jako při každém resetu.
- Tabulka se vypíše i při zapnutí jen některých z těchto tří přepínačů a obsahuje jen zapnuté testy.
- Doba běhu nezahrnuje asi 0,3 s startu čipu (odhad).
- **Přepínače nech v commitu zakomentované.**

**Výsledky celého testu na desce (28. 12. 2026)**

Druhý běh, po opravě odesílání, spuštěný tlačítkem. Prošlo všech **23 z 23 řádků tabulky za 29 minut**. Tabulka je
beze změny z výpisu na sériové lince:

| Test | Podmínky | Průběh | Průměrná doba běhu desky | Výsledek |
|---|---|---|---|---|
| Rychlé kontroly | Pořadí neodeslaných dat se při průměrování nepoškodí | 4 z 4 v pořádku | – | prošlo |
| Rychlé kontroly | Neodeslaná data v trvalé paměti zůstanou při testu beze změny | 1 z 1 v pořádku | – | prošlo |
| Rychlé kontroly | Ukládání délky běhu desky | 8 z 8 v pořádku | – | prošlo |
| Rychlé kontroly | Pravidla šetření baterie: čas, limit sítě, četnost odesílání, UV | 19 z 19 v pořádku | – | prošlo |
| Rychlé kontroly | Spojení s testovacím serverem | 1 z 1 v pořádku | – | prošlo |
| Výpadek WiFi | WiFi funguje | 2 měření, doručeno 2 řádků | s odesláním 2,9 s | prošlo |
| Výpadek WiFi | Krátký výpadek | 10 měření, data čekala ve stanici | marné hledání WiFi 10,1 s, poprvé 12,5 s | prošlo |
| Výpadek WiFi | WiFi zpět po krátkém výpadku | 2 měření, doručeno 12 řádků | s odesláním 3,4 s | prošlo |
| Výpadek WiFi | Dlouhý výpadek | 75 měření, data čekala ve stanici | – | prošlo |
| Výpadek WiFi | WiFi zpět po dlouhém výpadku | 2 měření, doručeno 9 řádků (z toho 1× hodinový průměr) | s odesláním 3,3 s | prošlo |
| Výpadek WiFi celkem | Nic se neztratilo ani nezdvojilo | doručeno 91 z 91 měření, samostatně nebo v průměru | – | prošlo |
| Baterie se vybíjí | 3,950 V, odesílá se každé měření | 2 měření, 2× odesláno, doručeno 2 z 2 řádků | s odesláním 3,0 s | prošlo |
| Baterie se vybíjí | 3,750 V, odesílá se po 2 měřeních | 7 měření, 5× odesláno, doručeno 7 z 7 řádků | s odesláním 3,3 s, bez odeslání 1,4 s | prošlo |
| Baterie se vybíjí | 3,625 V, odesílá se po 5 měřeních | 10 měření, 2× odesláno, doručeno 10 z 10 řádků | s odesláním 3,7 s, bez odeslání 1,4 s | prošlo |
| Baterie se vybíjí | 3,500 V, odesílá se po 10 měřeních | 20 měření, 2× odesláno, doručeno 20 z 20 řádků | s odesláním 3,9 s, bez odeslání 1,4 s | prošlo |
| Baterie se vybíjí | 3,375 V, odesílá se po 15 měřeních | 30 měření, 2× odesláno, doručeno 30 z 30 řádků | s odesláním 4,6 s, bez odeslání 1,4 s | prošlo |
| Baterie se vybíjí | 3,200 V, odesílá se po 30 měřeních | 60 měření, 2× odesláno, doručeno 60 z 60 řádků | s odesláním 5,5 s, bez odeslání 1,4 s | prošlo |
| Baterie se nabíjí | 3,400 V, odesílá se po 15 měřeních | 30 měření, 2× odesláno, doručeno 30 z 30 řádků | s odesláním 4,5 s, bez odeslání 1,4 s | prošlo |
| Baterie se nabíjí | 3,525 V, odesílá se po 10 měřeních | 20 měření, 2× odesláno, doručeno 20 z 20 řádků | s odesláním 3,9 s, bez odeslání 1,4 s | prošlo |
| Baterie se nabíjí | 3,650 V, odesílá se po 5 měřeních | 10 měření, 2× odesláno, doručeno 10 z 10 řádků | s odesláním 3,8 s, bez odeslání 1,4 s | prošlo |
| Baterie se nabíjí | 3,775 V, odesílá se po 2 měřeních | 7 měření, 2× odesláno, doručeno 7 z 7 řádků | s odesláním 3,5 s, bez odeslání 1,4 s | prošlo |
| Baterie se nabíjí | 3,975 V, odesílá se každé měření | 3 měření, 2× odesláno, doručeno 3 z 3 řádků | s odesláním 4,4 s, bez odeslání 1,4 s | prošlo |
| Baterie celkem | Všechny úrovně dolů i nahoru | 199 měření, doručeno 199 z 199 řádků | s odesláním 3,9 s, bez odeslání 1,4 s | prošlo |

Za jakých podmínek výsledky platí:

- Napětí baterie bylo **vymyšlené**, firmware ho dostal podle kroku testu. Deska byla napájená z USB.
- Měřilo se každých **6 s** místo 60 s a odesílalo se na testovací servery TMEP.
- V dlouhém výpadku se průměrovalo **dřív než v ostrém provozu** (od 12 minutových záznamů místo 70), aby test netrval hodiny.
- Doba běhu je bez startu čipu (asi 0,3 s, odhad) a s dobrým signálem WiFi.
- Nejmenší volná RAM při odesílání ve výpadku WiFi byla 148 760 B.

Po dlouhém výpadku odešlo všech 8 čekajících řádků (1 hodinový průměr a 7 novějších) na každý server v jedné dávce
a žádný nebyl odmítnutý. Jediná odpověď HTTP 400 v záznamu patří zkušebnímu řádku se starým datem, kde se čeká.

**Co na desce ověřené není:**

- skutečně se vybíjející baterie: měření nízkého napětí, jeho pokles při vysílání a výdrž,
- dávka tak velká jako po výpadku trvajícím mnoho hodin nebo dní. Na desce odešlo najednou nejvýš 30 řádků, po dlouhém
  výpadku jich může být až 262. V emulátoru prošla dávka asi 100 řádků.

**Všechny testy na desce (`TEST_ALL`)**

1. V `test.h` odkomentuj `#define TEST_ALL`, nahraj a otevři Serial Monitor na 115200 baud. Testy začnou po 30 s.
2. Proběhnou `TEST_ADJSENT`, `TEST_RUNDURATION` a `TEST_POWERSAVE`, pak běžné měření a po připojení k WiFi
   `TEST_SEND`. U každé kontroly je `[PASS]` nebo `[FAIL]` a na konci `SOUHRN TESTŮ`.
3. `TEST_SEND` pošle řádek s datem 2026-03-01 na server 1, ale jen v testovacím režimu. V ostrém režimu se
   přeskočí. Odpověď HTTP 400 kvůli starému datu se počítá jako úspěch, protože spojení funguje.
4. Testy běží jen po nahrání nebo resetu, ne po probuzení ze spánku ani po pádu. Znovu je spustí reset desky.
5. Po skončení `TEST_ALL` zase zakomentuj. **Necommituj ho zapnutý.**

> Neodeslaná data v RTC bufferu se ztratí (to se stane při každém nahrání i resetu). Hodinové průměry v NVS
> zůstanou beze změny, test má v NVS vlastní místo.

**Simulace napětí baterie (`TEST_BATTERY_SIM`)**

*K čemu je:* ověří na skutečné desce, že stanice při poklesu napětí odesílá méně často, při nabití zase častěji
([sekce 18](#18-šetření-baterie)) a že se cestou neztratí žádné měření. Není součástí `TEST_ALL`, protože trvá dlouho.

*Co je skutečné a co vymyšlené:*

| Skutečné | Vymyšlené nebo upravené |
|---|---|
| probuzení, deep sleep, měření čidel | napětí baterie: místo změřeného se dosadí napětí podle kroku testu |
| vyhlazení napětí, volba úrovně, hystereze | perioda: měří se každých 6 s místo 60 s, **1 minuta testu = 10 minut ostrého běhu**. Mezi běhy je vždy aspoň 1 s spánku |
| buffer, WiFi, odeslání na testovací servery TMEP | hodinové průměry z NVS se během testu neodesílají |

*Průběh:* 11 kroků, na každé úrovni 2 odeslání. Celkem 199 měření, asi **20 minut** (v ostrém běhu by to bylo 3 h 19 min).

| Krok | Úroveň | Napětí | Odesílá po | Měření | Doba testu |
|---|---|---|---|---|---|
| 1 | L0 | 3,950 V | 1. měření | 2 | 0,2 min |
| 2 ↓ | L1 | 3,750 V | 2. měření | 7 | 0,7 min |
| 3 ↓ | L2 | 3,625 V | 5. měření | 10 | 1 min |
| 4 ↓ | L3 | 3,500 V | 10. měření | 20 | 2 min |
| 5 ↓ | L4 | 3,375 V | 15. měření | 30 | 3 min |
| 6 ↓ | L5 | 3,200 V | 30. měření | 60 | 6 min |
| 7 ↑ | L4 | 3,400 V | 15. měření | 30 | 3 min |
| 8 ↑ | L3 | 3,525 V | 10. měření | 20 | 2 min |
| 9 ↑ | L2 | 3,650 V | 5. měření | 10 | 1 min |
| 10 ↑ | L1 | 3,775 V | 2. měření | 7 | 0,7 min |
| 11 ↑ | L0 | 3,975 V | 1. měření | 3 | 0,3 min |

Napětí se vyhlazuje, takže se úroveň nepřepne hned. Proto mají některé kroky pár měření navíc, ve výpisu jsou
označená `(přechod)`. Napětí i počty se počítají z tabulky `SEND_LEVELS`; když ji změníš, změní se i test.

*Spuštění:*

1. Přepni stanici do testovacího režimu (tlačítko, růžová). V ostrém režimu se test odmítne spustit.
2. Spusť celý test tlačítkem, nebo v `test.h` odkomentuj `#define TEST_BATTERY_SIM`, nahraj a otevři Serial Monitor
   na 115200 baud.
3. První cyklus jen zjistí čas a vyprázdní buffer. Test začne hned v dalším, pokud se první odeslání povede.
4. Desku nech na USB. Se zapnutým přepínačem ho reset spustí znovu od začátku.

*Ukončení:* po posledním kroku se vypíše souhrn a po posledním zapnutém testu závěrečná tabulka, pak se stanice
zastaví a bliká LED. Dřív ho ukončíš tak, že přepínač zakomentuješ a firmware nahraješ znovu. Po pádu nebo restartu tlačítkem
se test nespustí. **`TEST_BATTERY_SIM` necommituj zapnutý.**

*Co znamená výpis:*

```
[SIMULACE] krok 4/11 dolů → L3 | napětí 3.500 V, vyhlazené 3.512 V | teď L3
           měření 7 z 10 → neodesílá | odesláno na této úrovni 1/2 | celkem měření 36 (ostrý běh: 36 min)
[SIMULACE] [PASS] odesláno 10 řádků, v bufferu zbývá 0
```

- `měření 7 z 10`: sedmé měření od posledního odeslání, odesílá se po desátém.
- `odesláno na této úrovni 1/2`: po druhém odeslání se přejde na další krok.
- Řádek s `[PASS]` nebo `[FAIL]` je jen u měření, při kterých se odesílá.

*Kdy krok projde (PASS):* úroveň se přepnula na očekávanou, každé odeslání přišlo přesně po daném počtu měření
(test si je počítá sám, nezávisle na firmwaru), v bufferu čekala všechna měření od posledního odeslání a všechny tři
servery je přijaly. Na konci musí souhlasit počet naměřených a doručených řádků. Výpadek sítě během testu tedy ukáže
`[FAIL]` u kroku, i když se data doručí později.

*Neodeslaná data:* minutová data v RTC bufferu se ztratí při nahrání firmwaru, stejně jako jindy. Hodinové průměry
v NVS test nemění ani neodesílá, odejdou až po návratu do ostrého režimu.

*Co test neověří:* měření skutečného napětí a jeho pokles při vysílání, restarty při téměř prázdné baterii,
spotřebu a výdrž, ani odesílání na ostré servery. Na testovacích čidlech TMEP zůstane vymyšlené napětí.

*Výsledek na desce (28. 12. 2026):* všech 11 kroků prošlo, na všechny tři testovací servery dorazilo 199 z 199 řádků ([celá tabulka](#43-přepínače-v-fw_experimentalino)).

**Výpadek WiFi s plnou baterií (`TEST_WIFI_OUTAGE`)**

*K čemu je:* ověří, že stanice při výpadku WiFi měří dál, data si nechá a po návratu sítě je všechna odešle ve
správném pořadí. Zároveň ukáže, jak dlouho je při výpadku vzhůru. Není součástí `TEST_ALL`.

*Co je skutečné a co vymyšlené:*

| Skutečné | Vymyšlené nebo upravené |
|---|---|
| probuzení, deep sleep, měření čidel | napětí baterie je pořád 4,15 V, tedy úroveň L0 a pokus o odeslání při každém měření |
| neúspěšné připojování k WiFi, u prvních 3 měření i se skutečným čekáním (až 10 s) | výpadek: stanice hledá síť `VYPADEK-SIMULACE`, která neexistuje; od 4. měření čeká jen 2 s, aby test netrval zbytečně dlouho |
| buffer, průměrování, NVS, odeslání na testovací servery | perioda 6 s místo 60 s, mezi běhy aspoň 1 s spánku. **1 minuta testu = asi 10 minut ostrého běhu** |
| | v dlouhém výpadku se průměruje dřív: od 12 minutových záznamů místo 70 a od 7 desetiminutových místo 42 |

Router ani uložené nastavení WiFi se nemění, jiný název sítě platí jen v paměti do dalšího probuzení.

*Průběh:* 91 měření, asi **10 minut** (v ostrém běhu 1 h 31 min).

| Krok | Co se děje | Měření | Doba testu | Co se má stát |
|---|---|---|---|---|
| 1 | WiFi funguje | 2 | 0,2 min | každé měření se hned odešle |
| 2 | krátký výpadek | 10 | 1,3 min | v bufferu přibývají záznamy, nic se neprůměruje; první 3 měření čekají na WiFi jako v ostrém běhu |
| 3 | WiFi zpět | 2 | 0,2 min | první odeslání doručí 11 řádků najednou |
| 4 | dlouhý výpadek | 75 | 7,5 min | starší záznamy se průměrují po 10, z 60 měření vznikne hodinový záznam v NVS |
| 5 | WiFi zpět | 2 | 0,2 min | v jedné dávce odejde 8 řádků od nejstaršího: 1 hodinový záznam, 1 desetiminutový průměr a 6 minutových |

Se skutečnými limity bufferu trvá test asi 52 minut. Nastav v `test.h` `OUT_LONG` na 500, `OUT_TIER0` na 70
a `OUT_TIER1` na 42.

*Spuštění a ukončení:* stejné jako u simulace baterie, jen s `#define TEST_WIFI_OUTAGE`. V ostrém režimu se test
odmítne spustit. Když jsou zapnuté oba přepínače, proběhne nejdřív výpadek WiFi a pak simulace baterie, dohromady asi
30 minut. **Ani tenhle přepínač necommituj zapnutý.**

*Co znamená výpis:*

```
[VÝPADEK] krok 4/5 dlouhý výpadek | měření 35 z 75 | celkem 49 (ostrý běh: 49 min)
          WiFi nepřipojená | čeká 35 měření: 5 po minutě, 3 průměrů z 10, 0 hodinových
[VÝPADEK] [PASS] doručeno, čekalo 76 měření
```

- `čeká 35 měření`: tolik měření ještě není doručených, ať už samostatně, nebo v průměrech (5 + 3 × 10).
- `[PASS] doručeno` se vypíše po každém odeslání, při kterém všechny tři servery přijaly celou frontu.
- `[FAIL]` s vysvětlením se vypíše hned, když některá kontrola neprojde.

*Kdy krok projde (PASS):*

- Stanice se pokusí odeslat data při každém měření. Při výpadku se nepřipojí, jinak ano.
- Záznamy ve frontě představují přesně tolik měření, kolik jich čeká. Průměr se počítá za 10 měření, hodinový záznam
  za 60. Počet řádků se tedy průměrováním zmenší, ale žádné měření nesmí chybět ani přebývat.
- Časy ve frontě jen rostou, takže v ní není duplicitní ani přeházený řádek.
- Krátký výpadek zůstane po minutách, bez průměrů.
- Po návratu WiFi se fronta odešle celá a žádný řádek není odmítnutý jako starý.

V souhrnu je i doba, po kterou byla stanice vzhůru. Pro výpadek se počítá jen z prvních 3 měření krátkého výpadku,
kde se na WiFi čeká jako v ostrém běhu. První z nich je delší, protože stanice nejdřív zkusí rychlé připojení.

*Neodeslaná data:* minutová data v RTC bufferu se ztratí při nahrání firmwaru. Skutečné hodinové průměry v NVS
zůstanou nedotčené, test má v NVS vlastní místo a po skončení ho smaže.

*Co test neověří:* skutečnou poruchu routeru nebo internetu (WiFi funguje, ale server neodpovídá), slabý signál,
výpadek při téměř prázdné baterii a spotřebu. Jestli jsou řádky vidět i na TMEP, zkontroluj v grafech testovacích čidel.

> **Co test na desce odhalil (28. 12. 2026):** po dlouhém výpadku server odmítl novější data, protože šla ve druhém POSTu
> hned po hodinových záznamech, a firmware je zahodil. Opraveno, všechna čekající data teď jdou v jednom POSTu
> ([sekce 10](#chování-po-obnovení-wifi)). Zahozené řádky se v testu počítají jako nedoručené.
> Druhý běh na desce opravu potvrdil: doručeno 91 z 91 měření.

> **Spotřeba při výpadku:** dokud WiFi nejde, stanice s plnou baterií zkouší připojení při každém měření a čeká až
> 10 s (`WIFI_TIMEOUT_SEC`). Je tak vzhůru asi třikrát déle než běžně.

> Pro první testování zapni na desce v4.1+ testovací režim tlačítkem (růžová zóna, [sekce 14](#testovací-režim)), `TEST_MODE` nech vypnutý.
> Na v3.5/v3.6 bez tlačítka odkomentuj `#define TEST_MODE` a pro ostrý provoz ho zase zakomentuj.

> **CLEAR_BUFFERS** je jednorázové — po nahrání hned zakomentuj a nahraj znovu bez něj. Viz [sekce 15 — Stará data v NVS blokují odesílání](#stará-data-v-nvs-blokují-odesílání).

### 4.4 Ostatní parametry `config.h`

| Konstanta | Výchozí | Doporučení pro produkci | Popis |
|---|---|---|---|
| `SLEEP_SEC` | `60` | `60` | Perioda měření v sekundách |
| `BOOT_OVERHEAD_MS` | `60` | beze změny | Start čipu, o který se zkracuje spánek, aby perioda seděla (ms) |
| `SLEEP_MIN_SEC` | `30` | `30` | Minimální spánek při překročení SLEEP_SEC |
| `SENSOR_POWER_UP_MS` | `10` | beze změny | Čekání po zapnutí napájení čidel |
| `PORTAL_SSID` | `"MeteoMini"` | dle libosti | Název sítě pro první nastavení WiFi ([sekce 6](#6-první-spuštění--nastavení-wifi)) |
| `PORTAL_PASSWORD` | `"mojestanice"` | vlastní | Heslo té sítě, 8 až 63 znaků |
| `PORTAL_TIMEOUT_SEC` | `180` | `180` | Jak dlouho síť pro nastavení čeká |
| `WIFI_TIMEOUT_SEC` | `10` | `10` | Max. čekání na WiFi připojení |
| `HTTP_TIMEOUT_SEC` | `8` | `8` | Max. čekání na jednu fázi HTTP (spojení / TLS handshake / odpověď); při překročení vrací `-1` |
| `WIFI_FAST_TIMEOUT_MS` | `4000` | `4000` | Max. čekání na rychlé připojení k WiFi, pak následuje běžné |
| `NET_BUDGET_SEC` | `45` | `45` | Časový limit na síť v jednom bootu (WiFi + NTP + všechny POSTy) |
| `NET_MIN_POST_MS` | `3000` | beze změny | Když z limitu zbývá méně, další POST se nespustí |
| `NTP_SYNC_INTERVAL_SEC` | `3600` | `3600` | Jak často se srovnávají hodiny přes NTP |
| `NTP_RETRY_BOOTS` | `10` | `10` | Po neúspěšném NTP zkusit znovu až po tolika připojeních k WiFi |
| `SEND_LEVELS` | tabulka | dle baterie | Četnost odesílání podle napětí ([sekce 18](#18-šetření-baterie)) |
| `BAT_HYST_V` | `0.05` | `0.05` | O kolik V nad prahem se četnost vrátí zpět |
| `BAT_FILTER_ALPHA` | `0.3` | `0.3` | Vyhlazení napětí (1.0 = bez vyhlazení) |
| `BAT_VALID_MIN` | `2.5` | `2.5` | Nižší napětí se bere jako chybné měření |
| `UV_SKIP_ALS_BELOW` | `500` | dle dat z TMEP | Pod touto hodnotou „Světlo ALS“ se UV neměří a uloží se 0; `0` = měřit vždy |
| `LTR_TIMEOUT_MS` | `600` | `600` | Max. čekání na jednu hodnotu z LTR390 |
| `HTTP_REUSE` | `1` | `1` | `1` = všechny tři servery přes jedno TLS spojení, `0` = pro každý POST nové ([sekce 18](#18-šetření-baterie)) |
| `SERIAL_BAUD` | `115200` | beze změny | Rychlost sériové linky |
| `SERIAL_TX_BUF` | `4096` | `4096` | Vyrovnávací paměť výpisu, aby Serial nebrzdil (B) |
| `DEBUG_LEVEL` | `3` | `2` | Výchozí debug level (s USB kabelem) |
| `TIMEZONE` | `CET-1CEST,...` | dle umístění | POSIX TZ string |
| `HTTP_STALE_RESPONSE` | `"older than last known value"` | beze změny | Řetězec hledaný v HTTP 400 odpovědi; shoda = přeskočit nejstarší záznam a okamžitě retryovat; `""` = vypnuto |
| `PCB_TEMP_OFFSET` | `0.0` | dle kalibrace | Offset interního teplotního senzoru ESP32 v °C (přičte se k surové hodnotě); viz sekce 8 |
| `BOARD_VERSION` | `41` | dle desky | Verze desky × 10 (`35` = v3.5/v3.6, `41` = v4.1+); při ≥ 41 se automaticky aktivují `HAS_BUTTON` a `HAS_NEOPIXEL` |
| `BTN_ZONE_STEP_MS` | `1500` | beze změny | Délka jedné zóny tlačítka v ms; jen při `BOARD_VERSION >= 41` |
| `BTN_ALT_MS` | `250` | beze změny | Rychlost střídání barev u dvoubarevných zón (ms) |
| `TRANSPORT_WAIT_SEC` | `600` | `600` | Přenos ven: jak dlouho stanice neměří a neodesílá (s) |
| `TRANSPORT_BLINK_SEC` | `2` | beze změny | Přenos ven: jak často při čekání blikne modrá LED (s) |
| `TRANSPORT_CANCEL_MS` | `1500` | beze změny | Přenos ven: jak dlouho po rozsvícení LED držet tlačítko, aby se režim odvolal (ms) |
| `TEST_MIN_BATTERY_V` | `3.80f` | beze změny | Celý test jde tlačítkem spustit jen s baterií nad touto hodnotou (V) |
| `BTN_CONFIRM_MS` | `5000` | beze změny | Délka potvrzovacího blikání před provedením akce (ms); jen při `BOARD_VERSION >= 41` |

> Kratší `SLEEP_SEC` (třeba 15) je jen pro testování, baterie by nevydržela. Pro venkovní provoz nech **60** (1 měření/min).

---

## 5. Nahrání firmwaru

1. Připoj desku USB-C kabelem k počítači
2. Vyber správný port: **Tools → Port → COMx** (Windows) nebo `/dev/ttyACM0` (Linux/Mac)
3. Klikni na **Upload** (šipka doprava)
4. Počkej na `Done uploading`

> Pokud nahrání selže s chybou `Failed to connect`, poddrž tlačítko **BOOT** na desce a zkus znovu.

---

## 6. První spuštění — nastavení WiFi

WiFi se nastavuje přes **konfigurační portál** (knihovna WiFiManager): stanice vytvoří vlastní síť, ve které zadáš údaje ke své WiFi.

> **Na nové desce se portál sám neotevře.** Po nahrání, RESETu i připojení baterie firmware předpokládá, že je WiFi už uložená.
> Když není, v logu je `TIMEOUT` a měření se zahodí. Portál otevřeš na v4.1+ **modrou zónou** tlačítka (10,5–12 s),
> na v3.5/v3.6 dočasnou úpravou kódu. Obojí popisuje [sekce 9.3](#93-reset-wifi-konfigurace-volitelné).

### Postup

1. Otevři portál (viz výše) a na telefonu nebo počítači otevři seznam WiFi sítí
2. Připoj se na síť **`MeteoMini`** (heslo: `mojestanice`)
3. Automaticky se otevře konfigurační stránka (nebo přejdi na `192.168.4.1`)
4. Klikni na **Configure WiFi**
5. Vyber svou WiFi síť a zadej heslo
6. Klikni na **Save** — stanice se připojí a pokračuje v měření

> Portál je aktivní **180 sekund**. Pokud se nikdo nepřipojí, deska přejde do deep sleep a po probuzení ho otevře znovu.
> Po RESETu nebo odpojení baterie už ne, pak ho otevři znovu tlačítkem.

> Název sítě, heslo a dobu čekání změníš v `config.h` (`PORTAL_SSID`, `PORTAL_PASSWORD`, `PORTAL_TIMEOUT_SEC`). Heslo musí mít 8 až 63 znaků.
>
> **Změna 2. 1. 2027:** starší firmware vytvářel síť `LaskaKitMeteo` s heslem `meteostation`. Už nastavené stanice se změna netýká, domácí WiFi zůstává uložená.

> WiFi přihlašovací údaje jsou uložené v trvalé flash paměti — po výpadku napájení se obnoví automaticky.

---

## 7. Ověření funkčnosti

### 7.1 Serial monitor

Otevři **Tools → Serial Monitor**, nastav **115200 baud**.

Po bootu uvidíš (při `DEBUG_LEVEL=2`):

```
╔══════════════════════════════════════╗
║  Meteo Mini [EXPERIMENT+TEST]        ║
║  Boot #1      Reset: power-on       ║
║  RTC:   0/112   NVS:   0/150          ║
║  Čas:  nesynchronizováno             ║
║  [!] VÝPADEK NAPÁJENÍ — RTC resetován ║
╚══════════════════════════════════════╝

[Konfigurace] TESTOVACÍ servery
  S1 → xxxxxx-xxxxxx.tmep.cz
  S2 → yyyyyy-yyyyyy.tmep.cz
  S3 → zzzzzz-zzzzzz.tmep.cz

[Měření]
  Baterie: 2240 mV → 4.000 V
  ESP32 PCB: 24.3°C
  SHT40:  T=22.45°C  RH=58.32%  AH=11.40 g/m³
  Odesílání: L0, každé 1. měření  (vyhlazené napětí 4.000 V)
  BME280: P=1003.21 hPa
  LTR390: ALS... 1024.00
  LTR390: UVS... 12.00
  Senzory: SHT40:OK  BME280:OK  LTR390:OK

[WiFi]
  WiFi OK  (kanál 6, 1850 ms od zapnutí)
  MojeWifi  RSSI:-58  IP:192.168.1.105

[NTP]
  NTP OK: 2026-03-01 14:23:05  (85 ms)

[Buffer]
  RTC: 1/112  [1×1m  0×10m]
  NVS: 0/150  (hodinové průměry)
  Sent RTC: S1:0 S2:0 S3:0
  Sent NVS: S1:0 S2:0 S3:0

[Odesílání]
[RTC fronta] 1/112  [1×1m 0×10m]  (S1:0 S2:0 S3:0 | čeká: 1)
    [T0] 2026-03-01 14:23:05  T=22.4°C  RH=58.3%  P=1003.2 hPa  PCB=24.3°C  BAT=4.000V

  [S1 T+RH+P] 1 řádků → https://xxxxxx-xxxxxx.tmep.cz
    → HTTP 200 OK  (834 ms, nové spojení)
  [S1 T+RH+P] vše odesláno
  [S2 ALS+UV+AH] 1 řádků → https://yyyyyy-yyyyyy.tmep.cz
    → HTTP 200 OK  (212 ms, stejné spojení)
  [S2 ALS+UV+AH] vše odesláno
  [S3 diagnostika] 1 řádků → https://zzzzzz-zzzzzz.tmep.cz
    → HTTP 200 OK  (198 ms, stejné spojení)
  [S3 diagnostika] vše odesláno
  [RTC] Uvolněno 1 slotů, zbývá 0

[Časy] měření 1080 ms | čekání na síť 1240 ms | odeslání 1250 ms | vypnutí WiFi 20 ms

[Spánek] běh:3590 ms → spánek:56350 ms
```

Čísla jsou jen ukázka. Řádek `VÝPADEK NAPÁJENÍ` je po nahrání, RESETu i připojení baterie v pořádku, po probuzení ze spánku tam není.
V ostrém režimu je v záhlaví jen `Meteo Mini [EXPERIMENT]` a pod ním `[Konfigurace] ostrá data`.

### 7.2 Co zkontrolovat

| Co vidíš | Co to znamená |
|---|---|
| `SHT40:OK  BME280:OK  LTR390:OK` | Všechny senzory fungují |
| `SHT40:CHYBA` | Zkontroluj pájení I2C sběrnice (SDA=GPIO19, SCL=GPIO18) |
| `WiFi OK` + IP adresa | WiFi připojeno |
| `WiFi TIMEOUT` | Špatné heslo nebo slabý signál |
| `HTTP 200 OK` | Data úspěšně odeslána na TMEP |
| `HTTP 400` | Špatný formát URL nebo dat — zkontroluj URL v `secrets.h` |
| `HTTP -1` | Nelze se připojit — zkontroluj URL (https://, bez lomítka na konci) |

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

### 9.1 Přepnout na ostré servery

- **Deska v4.1+:** tlačítkem. [Přenos ven](#přenos-ven) (zelená + bílá, 4,5–6 s) zapne ostrý režim, začne počítat od nuly
  a dá ti 10 minut na odnesení stanice. Chceš-li jen přepnout servery, použij růžovou zónu (1,5–3 s).
- **Deska v3.5/v3.6:** v `FW_experimental.ino` zakomentuj `#define TEST_MODE` a nahraj.

Na obou deskách musí být `TEST_MODE` v kódu zakomentovaný, jinak jdou data vždy na testovací servery.

### 9.2 Zkontrolovat `config.h`

```cpp
#define SLEEP_SEC   60   // 1 měření za minutu (výchozí)
```

> `DEBUG_LEVEL` není nutné měnit — při odpojení USB se automaticky přepne na `0` (viz sekce 12).

### 9.3 Reset WiFi konfigurace (volitelné)

Pokud chceš smazat uloženou WiFi síť (např. při přesunu na jiné místo):

**Na v4.1+ použij boot tlačítko** (bez nutnosti přenahrávat firmware):
1. Restartuj desku a drž tlačítko IO5
2. Podrž do **modré zóny** (10,5–12 s, jen modrá bez druhé barvy)
3. Uvolni → potvrď blikáním (nebo zruš opětovným stiskem)
4. Deska se restartuje a spustí konfigurační portál `MeteoMini`

Viz [sekce 14 — Boot tlačítko](#14-boot-tlačítko-pouze-v41).

**Na v3.5/v3.6** (bez tlačítka) je nutné přenahrát firmware s dočasnou změnou:
- Přidej do `setup()` hned za řádek `bootCount++;`:
  ```cpp
  if (bootCount == 1) { WiFiManager wm; wm.resetSettings(); wifiConfigured = false; }
  ```
- Nahraj, spustí se portál `MeteoMini`, nastav novou síť
- Odstraň řádek a nahraj znovu, jinak se WiFi smaže při každém RESETu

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

Po obnovení spojení pošle `sendBuffered()` všechno najednou. Na každý server jde **jeden POST**, v něm nejdřív
hodinové záznamy z NVS a za nimi desetiminutová a minutová data z RTC, od nejstarších.

> **Proč jeden POST:** TMEP podle záznamu z desky (28. 12. 2026) odmítne data s datem starším, než kdy přijal předchozí
> POST (HTTP 400, `older than last known value`). Nezáleží na datu posledního přijatého řádku. Dřív se posílala NVS a RTC
> data zvlášť, takže druhá dávka byla po každém výpadku delším než asi 8 hodin odmítnutá a firmware ji zahodil. V testu tak
> zmizelo 16 měření z 91. V ostrém provozu by šlo až o posledních asi 7 až 8 hodin dat před návratem WiFi. Pravidlo je odvozené
> z chování serveru, v dokumentaci TMEP jsem ho nenašel.
>
> Řádek odmítnutý jako starý server už nikdy nepřijme, proto ho firmware dál přeskakuje, jinak by se fronta zasekla.
> V logu je pak `Zahozeno: řádek …` a odpověď serveru.
>
> Oprava je ověřená na desce v testu výpadku WiFi (8 řádků v dávce), ne po skutečném výpadku trvajícím mnoho hodin.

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
| S2 | světlo ALS (surové) | UV (surové) | abs. vlhkost (g/m³) | voltage, rssi |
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

> Platí s nastavením **USB CDC On Boot = Enabled**. Když je vypnuté a výpis jde přes převodník na sériové lince,
> firmware kabel nepozná a `DEBUG_LEVEL` platí vždy.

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
║  Meteo Mini [EXPERIMENT+TEST]        ║  ← testovací režim je zapnutý
║  Boot #42     Reset: sleep          ║   ← 42. probuzení, důvod startu: spánek
║  RTC:  87/112   NVS:  23/150          ║    ← RTC buffer + NVS flash
║  Čas:  2026-03-01 14:23:05           ║  ← lokální čas
╚══════════════════════════════════════╝
```

Pokud nastane výpadek napájení, přibyde řádek:
```
║  [!] VÝPADEK NAPÁJENÍ — RTC resetován ║
```

Po akci tlačítka je tam místo něj její název, například:
```
║  [Button] přenos ven (odvolán)       ║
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
   ├─ WiFi OFF, ADC input, Serial init
   ├─ delay(100) jen při USB CDC On Boot (enumerace)
   ├─ debugLevel = Serial ? DEBUG_LEVEL : 0
   ├─ [checkBootButton()]  ← jen při HAS_BUTTON + HAS_NEOPIXEL
   │   ├─ VSENSOR ON, IO5 HIGH → přeskoč (VSENSOR zůstane pro senzory)
   │   ├─ IO5 LOW → zobraz zónu barvou LED, čekej na uvolnění
   │   │   barvy a časy zón viz sekce 14 (krok BTN_ZONE_STEP_MS)
   │   ├─ zóna 0 nebo 11 (zelená), 4–6 (rezerva) → bez akce
   │   └─ zóna 1–3, 7–10 → potvrzovací blikání 5s; stisk = zrušení, timeout = akce + restart
   ├─ sensorsPowerOn() — I2C power ON, Wire.begin
   ├─ Detekce výpadku napájení (rtcMagic)
   │   ├─ výpadek: reset RTC proměnných, načti nvsCount z NVS
   │   └─ probíhá přenos ven → transportWait(): 10 min modré blikání, pak restart;
   │       podržení tlačítka → odvolat, testovací režim, restart
   ├─ bootCount++, TZ nastavit
   ├─ [Záhlaví] Boot #, RTC count, NVS count, čas
   │
   ├─ [Měření]  ← WiFi ještě vypnutá
   │   ├─ readBatVoltage() — analogReadMilliVolts × ADC_TO_BATV
   │   ├─ m.timestamp = getCurrentTimestamp()  ← může být 0 (před NTP)
   │   ├─ readSHT40()      — T, RH, AH (abs. vlhkost dopočítána)
   │   ├─ updateSendLevel() + decideSend() → odesílat v tomto bootu?
   │   ├─ startWiFi()      — jen když se má odesílat; připojuje se na pozadí
   │   ├─ readBME280()     — P (forced mode)
   │   └─ readLTR390()     — ALS, pak UVS (čeká jen na hotovou hodnotu); při malém světle UVS přeskočí → 0
   │
   ├─ [WiFi + NTP]  ← jen když se má odesílat; PŘED uložením do bufferu (aby timestamp byl platný)
   │   ├─ první boot → openSetupPortal(): WiFiManager portál (PORTAL_TIMEOUT_SEC)
   │   ├─ ostatní   → connectWiFi() počká na rychlé připojení (uložený kanál + BSSID), po selhání běžné
   │   ├─ [NTP]  syncNTP() jen 1× za NTP_SYNC_INTERVAL_SEC → aktualizuje lastNTPTime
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
   │   └─ sendBuffered()  ← jeden POST na server: hodinová data z NVS + data z RTC, od nejstarších
   │       ├─ per-server offsety: nvs1–3Sent (NVS), s1–3Sent (RTC)
   │       └─ uvolni záznamy přijaté všemi třemi (memmove + dekrementuj Sent)
   │
   ├─ uzavřít TLS spojení, WiFi.disconnect()
   ├─ I2C power OFF
   └─ sleepFor(): deep sleep na max(30s, SLEEP_SEC×1000 - elapsed_ms)
```

Veškerá logika je v `setup()`. `loop()` je prázdný — po `esp_deep_sleep_start()` se nikdy nedostane.

### RTC RAM — co přežije deep sleep

```cpp
RTC_DATA_ATTR uint32_t    rtcMagic;        // detekce výpadku napájení
RTC_DATA_ATTR uint16_t    bufferCount;     // počet záznamů v RTC bufferu
RTC_DATA_ATTR uint32_t    bootCount;       // čítač probuzení
RTC_DATA_ATTR uint32_t    lastNTPTime;     // Unix timestamp posledního NTP syncu
RTC_DATA_ATTR uint8_t     ntpSkipBoots;    // po neúspěšném NTP: kolik připojení ještě nezkoušet
RTC_DATA_ATTR uint8_t     sendLevel;       // aktuální řádek SEND_LEVELS
RTC_DATA_ATTR float       batFilt;         // vyhlazené napětí baterie
RTC_DATA_ATTR uint8_t     measSinceSend;   // počet měření od posledního pokusu o odeslání
RTC_DATA_ATTR uint8_t     wifiChannel, wifiBssid[6];  // poslední AP pro rychlé připojení
RTC_DATA_ATTR bool        wifiConfigured;  // příznak prvního WiFi nastavení
RTC_DATA_ATTR uint8_t     s1Sent, s2Sent, s3Sent;         // per-server offsety (RTC)
RTC_DATA_ATTR uint8_t     nvs1Sent, nvs2Sent, nvs3Sent;   // per-server offsety (NVS)
RTC_DATA_ATTR uint8_t     nvsCount;        // cache počtu NVS záznamů
RTC_DATA_ATTR uint8_t     lastRunDuration; // délka předchozího cyklu, kódovaná (viz sekce 17)
RTC_DATA_ATTR uint8_t     powerLossCnt;    // počet výpadků napájení (z NVS)
RTC_DATA_ATTR bool        testMode;        // testovací režim (z NVS)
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
klíč "testmode" → bool  — testovací režim zapnutý tlačítkem (persistentní)
klíč "btnact" → uint8_t  — akce z tlačítka, smaže se po provedení; přenos ven až po skončení čekání
```

Data se načítají **lazy** — jen při `flashAppend()` nebo `sendBuffered()`.
Zápis probíhá ~1× za hodinu (při vzniku nového hodinového průměru).

### Timestampy bez RTC

Čas drží systémové hodiny ESP32, které běží i v deep sleepu. NTP je srovná 1× za hodinu
(`NTP_SYNC_INTERVAL_SEC`). Odchylku od minulého srovnání vypíše log: `Odchylka hodin: +2 s`.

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
| 0–1,5 s | zelená | normální boot — žádná akce |
| 1,5–3 s | růžová | zapnutí / vypnutí testovacího režimu |
| 3–4,5 s | modrá + červená | **celý test**, asi 30 minut (jen v testovacím režimu a s baterií nad 3,80 V) |
| 4,5–6 s | zelená + bílá | [**přenos ven**](#přenos-ven) — ostrý režim, vynulování počítadel a neodeslaných dat, 10 minut čekání |
| 6–7,5 s | růžová + cyan | rezerva — zatím bez funkce |
| 7,5–9 s | červená + bílá | rezerva — zatím bez funkce |
| 9–10,5 s | modrá + zelená | rezerva — zatím bez funkce |
| 10,5–12 s | modrá | reset WiFi přihlašovacích údajů (spustí konfigurační portál) |
| 12–13,5 s | cyan | smazání RTC + NVS bufferů |
| 13,5–15 s | bílá | factory reset bez WiFi — buffery + reset bootCount + NTP (testovací režim zůstane, jak byl) |
| 15–16,5 s | červená | factory reset úplný — buffery + bootCount + NTP + WiFi přihlašovací údaje + vypnutí testovacího režimu |
| 16,5+ s | zelená | přestřelil jsi — žádná akce |

> Barvy jsou voleny pro dobrou rozlišitelnost na SMD LED. Žlutá a oranžová jsou na SK6812 špatně rozlišitelné, proto se nepoužívají. Zóny 2–6 místo toho střídají dvě barvy.
>
> **Pozor, změna pořadí (28. 12. 2026):** resety jsou nově až na konci a úplný tovární reset je poslední. Kdo tlačítko
> podrží ještě déle (nad 16,5 s), nespustí nic. Pořadí určuje tabulka `BTN_ZONES` v `FW_experimental.ino`.
>
> Rezervní zóny po potvrzení nic nemění ani nemažou, deska jen pokračuje v normálním bootu.

### Potvrzovací fáze

Po uvolnění v akční zóně LED **5 sekund bliká** (250 ms střídání). Tato fáze slouží jako pojistka:

- **Nestiskneš nic** → po 5 sekundách se akce provede a ESP restartuje (rezervní zóny nic neprovedou).
- **Stiskneš tlačítko** (kdykoli během blikání) → akce se **zruší**, boot pokračuje normálně.

### Celý test

Modročervená zóna spustí [celý test se závěrečnou tabulkou](#43-přepínače-v-fw_experimentalino). Po potvrzení se deska restartuje a běží
odpočet 30 s. Po skončení LED každé 3 s krátce blikne zeleně (vše prošlo) nebo červeně (chyba) a stanice čeká na RESET.

Když se test spustit nesmí, nic se nesmaže a stanice pokračuje v normálním bootu. LED důvod ukáže:

| LED | Důvod | Co udělat |
|---|---|---|
| 3× dlouze růžová | stanice je v ostrém režimu, vymyšlená data by šla mezi ostrá | zapni testovací režim (růžová zóna) |
| 3× dlouze červená | baterie nemá víc než 3,80 V | nabij baterii |

Firmware nepozná, jestli je deska napájená z USB, takže napětí kontroluje vždy, i když je připojená k PC.

### Přenos ven

Zelenobílá zóna připraví stanici na přenesení ven, aby se neodeslala data z tepla domova. Po potvrzení:

1. Zapne se **ostrý režim** (testovací režim se vypne).
2. Smažou se všechna neodeslaná data (RTC i NVS) a vynuluje se počet bootů i počítadlo výpadků napájení.
   Uložená WiFi zůstane.
3. Deska se restartuje a **10 minut** neměří ani neodesílá. Každé 2 s krátce blikne **modrá** LED.
4. Pak se sama restartuje a začne běžný provoz od bootu č. 1, první měření jde na ostré servery.

- RESET nebo odpojení baterie během čekání spustí celých 10 minut znovu. Baterii tak můžeš při skládání odpojit.
  Takové odpojení se nezapočítá do výpadků napájení.
- Režim je vyzkoušený na desce (2. 1. 2027).
- Dobu čekání mění `TRANSPORT_WAIT_SEC` v `config.h`. Když se stanice venku nestihne vychladit, první hodnoty
  teploty budou vyšší; pak dobu prodluž.
- Se zapnutým přepínačem `TEST_MODE` v `FW_experimental.ino` jdou data dál na testovací servery.

**Odvolání během čekání:** podrž uživatelské tlačítko (IO5, ne RESET). Do 2 s se modrá rozsvítí trvale, drž dál,
dokud se barva nezmění na růžovou (celkem asi 4 s). Zapne se **testovací režim** a stanice po restartu hned měří
a odesílá na **testovací servery**, i když před přenosem ven běžela v ostrém režimu. Na ostré servery se vrátíš
růžovou zónou nebo novým přenosem ven.

- Smazaná data a vynulovaná počítadla odvolání nevrátí.
- Když tlačítko pustíš dřív, čekání pokračuje.
- Samotný RESET režim neodvolá. Čip ESP32-C3 ho nerozezná od připojení baterie, a to má čekání spustit znovu.
- Stejně čekání ukončí i RESET a růžová zóna: taky zapne testovací režim.
- Odvolání zatím není potvrzené na desce.

### Testovací režim

Růžová zóna přepíná odesílání mezi ostrými a testovacími URL ze `secrets.h`. Po potvrzení LED
2 s svítí: **růžová** = testovací režim zapnut, **zelená** = vypnut (ostrá data).

- Nastavení je v NVS — přežije restart i odpojení baterie. Vypne se stejnou zónou, úplným factory resetem (červená) nebo přenosem ven (zelená + bílá). Factory reset bez WiFi (bílá) režim nemění.
- Neodeslané hodinové průměry ostrých dat v NVS počkají a odešlou se po návratu do ostrého režimu.
- Při testování se do NVS nic neukládá — při výpadku WiFi delším než ~7 h se nejstarší testovací data zahodí.
- Přepnutí restartuje desku, takže se ztratí neodeslaná data v RTC RAM (stejně jako u ostatních akcí).

Co udělají ostatní akce s testovacím režimem a s neodeslanými daty v NVS:

| Akce | Testovací režim | Neodeslaná data v NVS |
|---|---|---|
| obyčejný restart, odpojení baterie | beze změny | zůstanou |
| modrá — reset WiFi | beze změny | zůstanou |
| cyan — smazání bufferů | beze změny | **smažou se** |
| bílá — factory reset bez WiFi | beze změny | **smažou se** |
| modrá + červená — celý test | beze změny (musí být zapnutý) | zůstanou |
| zelená + bílá — přenos ven | **vypne se** | **smažou se** |
| červená — factory reset úplný | **vypne se** | **smažou se** |

> **Pozor:** Cyan, bílá, červená a přenos ven (zelená + bílá) mažou všechna neodeslaná data. V testovacím režimu tak smažou i ostrá data,
> která v NVS čekají na návrat do ostrého režimu. Chceš-li o ně nepřijít, nejdřív testovací režim vypni
> a nech stanici data odeslat.

### Použití

```
1. Připoj USB kabel (volitelné, pro sledování na Serial Monitoru)
2. Stiskni RESET nebo odpoj a připoj napájení
3. Podržuj tlačítko IO5 — LED změní barvu podle délky stisku
4. V požadované zóně tlačítko uvolni
5. Sleduj blikání (5 s) — chceš-li zrušit, stiskni znovu
6. Po provedení akce se ESP automaticky restartuje
```

> Pro v4.1+ nastav `#define BOARD_VERSION 41` v `config.h` — `HAS_BUTTON` a `HAS_NEOPIXEL` se aktivují automaticky.
> Na starších deskách (v3.5/v3.6) nastav `BOARD_VERSION 35`, výchozí je `41`.

---

## 15. Řešení problémů

### Senzor hlásí CHYBA

| Problém | Možná příčina | Řešení |
|---|---|---|
| `SHT40:CHYBA` | Špatná I2C adresa nebo zapojení | Zkontroluj pájení SDA(GPIO19)/SCL(GPIO18) |
| `BME280:CHYBA` | I2C adresa 0x76 místo 0x77 | Změn `BME280_ADDR` na `0x76` |
| `LTR390:CHYBA` | Nedostatečné napájení | Zkontroluj GPIO4 (I2C power) |

### WiFi se stále připojuje přes portál

Po resetu WiFi (modrá nebo červená zóna) se portál otevírá při každém probuzení, dokud v něm nenastavíš síť.
Pak si ji stanice zapamatuje.

### Portál se neotevře, v logu je `TIMEOUT`

Na desce není uložená žádná WiFi, nebo síť není v dosahu. Na nové desce je to normální: otevři portál
modrou zónou tlačítka ([sekce 6](#6-první-spuštění--nastavení-wifi)).

### HTTP 400 Bad Request

- Zkontroluj URL v `secrets.h` — nesmí mít `/index.php` ani jiné přípony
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
3. Před záhlavím se vypíše: `[clearAllBuffers] RTC buffer + NVS smazány.`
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
| LTR390 | světlo (ALS) a UV záření, surové hodnoty | 0x53 |
| LiPol 900 mAh (původní) / cca 3000 mAh (teď osazená) | napájení | — |
| Solární panel 5V/4W | dobíjení přes BQ24074 na desce v4.1 (výchozí proud 0,5 A podle [LaskaKitu](https://github.com/LaskaKit/Meteo_Mini)) | — |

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
| Deep sleep | 23 µA (údaj výrobce desky, neměřeno) |
| Aktivní měření | ~20–40 mA |
| WiFi přenos | ~80–150 mA |
| Typický průměr (60s cyklus) | nezměřeno; závisí hlavně na délce a četnosti WiFi ([sekce 18](#18-šetření-baterie)) |

Výdrž bez slunce není změřená. Pesimistický výpočet vychází na **asi 7 dní** s baterií 900 mAh
a **asi 22 dní** s baterií 3000 mAh, podrobně v [sekci 18](#odhad-výdrže-bez-slunce).

---

## 17. Referenční tabulky

### Paměťová mapa

**RTC RAM** (přežije deep sleep):
```
Proměnné (metadata):     ~60 B
Buffer (112 × 40 B):   4 480 B
───────────────────────────────
Celkem:                4 540 B
Limit ESP32-C3 RTC:    8 192 B
Volné:                 3 652 B
```

**NVS flash** (přežije výpadek napájení):
```
nvsLocalBuf (150 × 40 B):  6 000 B   ← statická globální proměnná, načtena lazy
NVS klíče: viz sekce 13                ← namespace "meteo" v Preferences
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
| `als` | `float` | 4 B | Světlo, surová hodnota LTR390 (-1 = nedostupný) |
| `uvs` | `float` | 4 B | UV, surová hodnota LTR390 (-1 = nedostupný) |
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
| Arduino ESP32 core | ≥ 2.0 | Boards Manager |

---

## 18. Šetření baterie

Měří se pořád každou minutu. Baterii nejvíc vybíjí WiFi, proto se zapíná co nejméně a na co nejkratší dobu.

### Četnost odesílání podle napětí

| Úroveň | Napětí baterie | Odeslání |
|---|---|---|
| L0 | od 3.80 V | každou minutu |
| L1 | pod 3.80 V | po 2 min |
| L2 | pod 3.70 V | po 5 min |
| L3 | pod 3.55 V | po 10 min |
| L4 | pod 3.45 V | po 15 min |
| L5 | pod 3.30 V | po 30 min |

- Hodnoty jsou výchozí odhad pro LiPol. Změníš je v `config.h` v tabulce `SEND_LEVELS`.
- **Data se neztrácejí ani neprůměrují.** Čekají v RTC bufferu s původním časem a odejdou najednou.
  Buffer udrží aspoň 60 minutových záznamů, tedy i nejdelší interval s jedním nepovedeným pokusem.
- Napětí se vyhlazuje, aby jeden výkyv četnost nezměnil. Zpět k častějšímu odesílání se stanice vrátí
  až 0.05 V nad prahem.
- Po nepovedeném pokusu se další koná až za celý interval, ne hned v další minutě.
- Po výpadku napájení nebo akci tlačítka se odesílá hned, protože stanice potřebuje zjistit čas.

> **Pozor — TMEP:** data přijdou opožděně, až o 30 minut. Pokud máš na TMEP e-mailové upozornění na
> nedostupné čidlo, nastav ho na delší dobu, jinak bude při slabé baterii hlásit výpadek.

> **Pozor — výpadek napájení:** neodeslaná data v RTC bufferu zmizí. Při delším intervalu tak můžeš
> přijít až o 30 minut měření místo jedné minuty.

> **Pozor — téměř prázdná baterie:** firmware se při nízkém napětí nevypíná. Podle dat ze stanice běží i kolem
> 3,2 V. Kdyby se při vysílání WiFi začala restartovat (v logu `BROWNOUT (!)`), každý restart smaže neodeslaná
> data v RTC bufferu i čas a WiFi se zapne hned znovu.

### Odhad výdrže bez slunce

**Je to výpočet, ne měření**, a schválně spíš pesimistický. Počítá se od plné baterie do úplného vybití,
bez jakéhokoli dobíjení ze solárního panelu.

| Úroveň | Napětí | Nabití baterie | Spotřeba za den | 900 mAh (původní) | 3000 mAh (teď osazená) |
|---|---|---|---|---|---|
| L0 (každou minutu) | 4,20 → 3,80 V | 100 → 40 % | 145 mAh | 3,0 dne | 10,0 dne |
| L1 (po 2 min) | 3,80 → 3,70 V | 40 → 12,5 % | 93 mAh | 2,1 dne | 7,1 dne |
| L2 (po 5 min) | 3,70 → 3,55 V | 12,5 → 4 % | 65 mAh | 0,9 dne | 3,2 dne |
| L3 (po 10 min) | 3,55 → 3,45 V | 4 → 2,5 % | 50 mAh | 0,2 dne | 0,7 dne |
| L4 (po 15 min) | 3,45 → 3,30 V | 2,5 → 0,5 % | 45 mAh | 0,3 dne | 1,1 dne |
| L5 (po 30 min) | pod 3,30 V | 0,5 → 0 % | 42 mAh | 0,1 dne | 0,3 dne |
| **Celkem** | | | | **asi 7 dní** | **asi 22 dní** |
| Pro srovnání: pořád každou minutu | | | 145 mAh | asi 5 dní | asi 16 dní |

**Zkušenost z provozu:** s baterií 3000 mAh a předchozím firmwarem (odesílání každou minutu, cyklus asi 6,4 s)
stanice vydržela asi 2 týdny. Bylo to v prosinci, pořád v mlze nebo pod mrakem a s panelem na severní straně,
takže panel nejspíš skoro nedobíjel. Výpočet se stejnými proudy dává pro tehdejší cyklus jen asi 9 dní, skutečná
výdrž proto bude pravděpodobně delší než v tabulce.

Z čeho výpočet vychází:

- **Baterie:** počítá se jen 80 % kapacity (720 mAh z 900, 2400 mAh z 3000) kvůli stárnutí a chladu.
  Kapacita 3000 mAh je přibližný údaj. Při jiné kapacitě se výdrž mění ve stejném poměru.
- **Cyklus s odesláním:** podle testu na desce (28. 12. 2026). Čím víc řádků se posílá najednou, tím déle server odpovídá:
  L0 2,9 s, L1 3,1 s, L2 3,9 s, L3 4,3 s, L4 4,4 s, L5 6,5 s (průměry z prvního běhu testu, ve druhém
  vyšlo podobně, L5 5,5 s). K tomu 0,3 s na start čipu, který
  log neměří (odhad). Celý cyklus se počítá se zapnutou WiFi při 120 mA, start při 40 mA. Proudy jsou odhad.
- **Cyklus bez odeslání:** 2 s při 40 mA. Na desce změřeno 1,4–1,6 s (28. 12. 2026), s odhadem 0,3 s na start čipu
  je to nejvýš 1,9 s. Výpočet zůstává na 2 s, protože rozdíl změní celkovou výdrž jen asi o 1 %.
- **Omezení:** časy jsou z několika cyklů s dobrou sítí. Horší signál, opakované pokusy a hodinové srovnání času
  přes NTP spotřebu zvýší.
- **Spánek:** 23 µA podle výrobce desky, neměřeno. Na výdrž má malý vliv, za den je to jen asi 0,6 mAh.
- **Převod napětí na nabití:** obecná vybíjecí křivka LiPol. Konkrétní baterie se může lišit, hlavně pod 3,7 V.
- **Vybito:** kolem 3,2–3,3 V, pod 3,3 V už zbývá méně než 1 % energie.

### UV jen za světla

Nejdřív se změří světlo (ALS). Pod `UV_SKIP_ALS_BELOW` (500) se UV neměří a uloží se **0**.
Je to platná nula: odešle se na TMEP a počítá se do průměrů. „Nedostupné“ (prázdná hodnota) zůstává
jen pro chybu čidla. Měření je pak o 0,6 s kratší.

Práh je ve stejných jednotkách jako „Světlo ALS“ na TMEP. Bez krytu nad čidlem odpovídá 500 asi 50 lx.
Když kryt hodně stíní, porovnej na TMEP, při jakém ALS se hodnota UV začíná zvedat od nuly, a práh nastav níž.

### Kratší čas na síti

| Změna | Jak funguje |
|---|---|
| Rychlé připojení k WiFi | Stanice si pamatuje kanál a adresu routeru, takže síť nehledá. Když to do 4 s nevyjde, připojí se běžně. |
| Časový limit 45 s | Platí pro WiFi, NTP a všechny POSTy dohromady. TLS handshake měl dřív limit 120 s. Po vyčerpání se vypíše kód `-3` a data zůstanou v bufferu. Poslední POST může limit o několik sekund přetáhnout. |
| NTP 1× za hodinu | Když server neodpoví, další pokus je až po 10 připojeních k WiFi. |

### Souběh a jedno spojení

| Změna | Jak funguje |
|---|---|
| WiFi se připojuje během měření | Napětí baterie, teplota čipu a SHT40 se změří první, při vypnuté WiFi. Pak se spustí připojování a na pozadí se měří tlak a světlo. |
| LTR390 bez pevného čekání | Čeká se jen na hotovou hodnotu. První hodnota po přepnutí režimu se zahodí, protože mohla začít se starým nastavením. |
| Jedno TLS spojení pro S1, S2 i S3 | Druhý a třetí POST jde po už otevřeném spojení, mění se jen adresa serveru v hlavičce. Použije se jen pro servery na stejné IP adrese. Když to server odmítne nebo spojení zavře, naváže se nové. |
| Výpis na pozadí | Serial už nezdržuje měření ani síť. |

> **Ověř po nahrání:** v logu má být u S2 a S3 `stejné spojení` a na TMEP musí hodnoty přijít do správných
> čidel. Zkus to nejdřív v testovacím režimu. Kdyby ne, nastav `HTTP_REUSE` na `0`.

### Jak ověřit přínos

V logu je před spánkem řádek `[Časy]` s délkou měření, čekání na síť, odeslání a vypnutí WiFi.

Na TMEP u serveru S3 (diagnostika) je třetí hodnota délka předchozího cyklu v sekundách. Porovnej ji
před nahráním a po něm. Cykly bez odesílání by měly být výrazně kratší než s odesíláním.
