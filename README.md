# Meteo Mini — Weather Station

Firmware pro vlastní meteostanici s deskou [LaskaKit Meteo Mini](https://www.laskakit.cz/laskakit-meteo-mini/?variantId=10473) (ESP32-C3) a s odesíláním dat na [TMEP.cz](https://tmep.cz).
Zvládne výpadek WiFi až **~7 dní** bez ztráty dat díky dvouúrovňovému offline bufferu.

---

## 📖 Články o stanici

| [<img src="clanky/soubory/stanice-na-miste.jpg" alt="Meteostanice na zdi domu" width="400">](clanky/stavba-meteostanice.md) | [<img src="clanky/soubory/rozebrana-stanice.jpg" alt="Rozebraná stanice na stole" width="400">](clanky/setreni-baterie.md) |
|---|---|
| **[Meteostanice z obchodu mi nestačily. Tak jsem si postavil vlastní](clanky/stavba-meteostanice.md)** | **[Mlha, zima a prázdná baterie mě donutily překopat meteostanici](clanky/setreni-baterie.md)** |
| Celá stanice od začátku: proč vznikla, z čeho je a jak funguje. | Jak mi zima ukázala, kdo je tu pánem: šetření baterie, menu na tlačítku a výsledky testů. |

---

## Poděkování

Velké díky patří dvěma projektům, bez kterých by tato meteostanice nevznikla:

### 🛠️ [LaskaKit](https://www.laskakit.cz)

Česká dílna, která navrhla a vyrábí desku **LaskaKit Meteo Mini** — kompaktní
ESP32-C3 modul se solárním nabíjením, LiPol konektorem a I2C sběrnicí připravenou
pro meteo senzory. Skvělý hardware s dobrou dokumentací a ochotnou podporou.
Pokud hledáš hotový základ pro vlastní IoT projekt, LaskaKit je správné místo.

Použité moduly od LaskaKit:
- **[LaskaKit Meteo Mini Meteostanice](https://www.laskakit.cz/laskakit-meteo-mini-meteostanice/?variantId=18737)** — kompletní kit s deskou, senzory a krabičkou
- **[LaskaKit Meteo Mini](https://www.laskakit.cz/laskakit-meteo-mini/?variantId=10473)** — samotná deska (ESP32-C3, solární nabíjení, LiPol)
- **[SHT40](https://www.laskakit.cz/laskakit-sht40-senzor-teploty-a-vlhkosti-vzduchu/)** — senzor teploty a relativní vlhkosti
- **[BME280](https://www.laskakit.cz/arduino-senzor-tlaku--teploty-a-vlhkosti-bme280/)** — senzor atmosferického tlaku
- **[LTR390](https://www.laskakit.cz/laskakit-ltr390-uv-senzor/)** — senzor UV záření a okolního světla
- **[μŠup / JST SH 4-pin kabel](https://www.laskakit.cz/--sup--stemma-qt--qwiic-jst-sh-4-pin-kabel-5cm/)** — propojení senzorů přes I2C (dostupný v různých délkách)

### 🌤️ [TMEP.cz](https://tmep.cz)

Český server pro sběr a vizualizaci dat z meteostanicí a IoT senzorů — provozovaný
jedním člověkem, **Michalem Ševčíkem**, a přesto na úrovni, které by se nemusela stydět
komerční služba. Přehledné grafy, dlouhá historie měření, mobilní aplikace (iOS + Android),
mapa senzorů, podpora desítek zařízení různých výrobců. První tři měsíce zdarma,
pak symbolický příspěvek 100 Kč/rok za první čidlo (50 Kč za každé další) —
na úrovni „káva pro autora".

Co ale oceňuji nejvíc, je **podpora**: rychlá, ochotná a vždy věcná. Ať jde o dotaz
na API, nestandardní případ nebo technický problém — odpověď přijde a je k věci.
Takový přístup není samozřejmost, zvláště u bezplatné komunitní služby.

Pokud stavíš vlastní meteostanici nebo senzorový uzel a chceš někam posílat data,
TMEP.cz je to nejlepší místo, které jsem našel. Díky!

---

## Hardware

| Komponenta | Funkce | I2C adresa |
|---|---|---|
| ESP32-C3 (LaskaKit Meteo Mini) | MCU, WiFi | — |
| SHT40 | teplota, relativní vlhkost | 0x44 |
| BME280 | atmosferický tlak | 0x77 |
| LTR390 | světlo (ALS) a UV záření, surové hodnoty | 0x53 |
| LiPol 900 mAh (původní) / cca 3000 mAh (teď osazená) | napájení | — |
| Solární panel 5V/4W | dobíjení | — |

## Struktura repozitáře

```
Weather-Station/
├── FW_experimental/      ← aktivní firmware (vyvíjet zde)
│   ├── FW_experimental.ino
│   ├── config.h          ← konfigurace (perioda, buffer, debug level)
│   ├── test.h            ← testy a jejich přepínače
│   ├── pinout.h          ← piny podle verze desky
│   ├── secrets.h         ← URL serverů (gitignore, spravuje uživatel)
│   ├── secrets.h.example ← šablona pro secrets.h
│   └── README.md         ← detailní dokumentace firmwaru
├── FW_old/               ← původní referenční firmware (neupravovat)
├── clanky/               ← články o stanici a jejich obrázky
│   ├── stavba-meteostanice.md ← celá stanice od začátku
│   ├── setreni-baterie.md     ← úpravy, aby stanice vydržela na baterii
│   └── soubory/
├── LICENSE               ← licence (CC BY-NC-SA 4.0)
├── TODO.md               ← plán vývoje
└── README.md             ← tento soubor
```

## Klíčové vlastnosti

- **Dvouúrovňový offline buffer** — RTC RAM (~7 h) + NVS flash (~6 dní);
  data přežijí výpadek WiFi i výpadek napájení v různé granularitě
- **Batch HTTPS POST** na TMEP.cz — tři servery, per-server tracking bez duplicit
- **Čas bez externího RTC** — hodiny ESP32 běží i v deep sleepu, NTP je srovná 1× za hodinu
- **Měření PCB teploty** — interní teplotní senzor ESP32 čipu
- **Deep sleep** — průměrná spotřeba podle výpočtu asi 6 mA při odesílání každou minutu a asi 1,8 mA
  při odesílání po 30 min (není změřeno, viz [sekce 18](FW_experimental/README.md#18-šetření-baterie))
- **Odesílání podle napětí baterie** — měří se každou minutu, při nižším napětí se odesílá méně často (až po 30 min)
- **Menu na tlačítku s barevnou LED** (deska v4.1+) — testovací režim, celý test desky, přenos ven a resety
  ([sekce 14](FW_experimental/README.md#14-boot-tlačítko-pouze-v41))
- **Přenos ven** — tlačítkem zapneš ostré servery, vynuluješ data a máš 10 minut na odnesení stanice, než začne měřit.
  Podržením tlačítka asi na 4 s se čekání odvolá a zapne se testovací režim ([popis](FW_experimental/README.md#přenos-ven))
- **Nastavení WiFi z telefonu** — stanice vytvoří síť `MeteoMini`, ve které zadáš svou WiFi
  ([sekce 6](FW_experimental/README.md#6-první-spuštění--nastavení-wifi))
- **Celý test na desce** — asi 30 minut, simuluje vybíjení baterie a výpadek WiFi a na konci vypíše tabulku
  ([výsledky](FW_experimental/README.md#43-přepínače-v-fw_experimentalino))
- **Debug levely 0–3**, automatická detekce USB připojení

Při testování vznikl i interní pomocný nástroj, který ukládá výpis ze sériové linky do txt. Vede se jako samostatný projekt.

## Rychlý start

Viz [FW_experimental/README.md](FW_experimental/README.md) — kompletní návod:
instalace Arduino IDE, nastavení TMEP.cz, konfigurace, první nastavení WiFi, kalibrace baterie, debug výstup.

## Plán vývoje

Viz [TODO.md](TODO.md).

## Licence

© 2026 Jan Chromec (chroja)

Projekt je pod licencí [Creative Commons BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/deed.cs),
úplné znění je v souboru [LICENSE](LICENSE). Stručně: můžeš ho používat, upravovat a sdílet, když uvedeš autora
a vyznačíš své změny, nepoužiješ ho komerčně a upravenou verzi zveřejníš pod stejnou licencí.

Výchozím bodem byl ukázkový firmware [LaskaKit Weather Station Mini](https://github.com/LaskaKit/Weather_Station_Mini)
od [LaskaKitu](https://www.laskakit.cz), který je pod stejnou licencí. Od té doby je kód z velké části přepsaný a rozšířený.

Použité knihovny mají vlastní licence.
