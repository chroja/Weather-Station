
// ── TMEP.cz server URLs ───────────────────────────────────────────────────────
// URL jsou uloženy v secrets.h (není v gitu).
// Zkopíruj secrets.h.example → secrets.h a vyplň své domény z tmep.cz.
//
// Soubor se vkládá dvakrát, aby firmware znal ostré i testovací URL zároveň a mohl
// mezi nimi přepínat za běhu (tlačítko, růžová zóna). secrets.h se nemění;
// nesmí ale obsahovat #pragma once.
#pragma push_macro("TEST_MODE")
#undef  TEST_MODE
#define serverName1 prodServer1
#define serverName2 prodServer2
#define serverName3 prodServer3
#include "secrets.h"          // blok #else → ostré URL
#undef  serverName1
#undef  serverName2
#undef  serverName3
#define TEST_MODE
#define serverName1 testServer1
#define serverName2 testServer2
#define serverName3 testServer3
#include "secrets.h"          // blok #ifdef TEST_MODE → testovací URL
#undef  serverName1
#undef  serverName2
#undef  serverName3
#undef  TEST_MODE
#pragma pop_macro("TEST_MODE")

// ── Hardware verze ────────────────────────────────────────────────────────────
// Nastav číslo své desky (verze × 10, tedy v3.5 = 35, v4.1 = 41).
// Desky v4.1+ mají tlačítko (IO5) a SK6812 RGB LED (IO9) — firmware je aktivuje automaticky.
#define BOARD_VERSION  41   // LaskaKit Meteo Mini: 35 = v3.5  |  41 = v4.1+

#if BOARD_VERSION >= 41
#define HAS_BUTTON    // tlačítko na IO5 (aktivní LOW, ext. pull-up 10 kΩ na 3V3, 1 µF debounce)
#define HAS_NEOPIXEL  // SK6812 RGB LED na IO9 (napájení přes VSENSOR / PIN_I2C_PWR)
#endif

// Zóny tlačítka (platné pouze s HAS_BUTTON + HAS_NEOPIXEL)
// Každá zóna trvá BTN_ZONE_STEP_MS; zóna N začíná po N × BTN_ZONE_STEP_MS od stisku.
//    0: zelená           — normální boot (žádná akce)
//    1: růžová           — přepnout testovací režim (testovací URL) zapnuto/vypnuto
//    2: modrá            — reset WiFi přihlašovacích údajů
//    3: cyan             — smaž RTC + NVS buffery
//    4: bílá             — factory reset bez WiFi (buffery + bootCount reset)
//    5: červená          — factory reset úplný (buffery + bootCount + WiFi)
//    6: modrá + červená  — rezerva (bez funkce)
//    7: zelená + bílá    — rezerva (bez funkce)
//    8: růžová + cyan    — rezerva (bez funkce)
//    9: červená + bílá   — rezerva (bez funkce)
//   10: modrá + zelená   — rezerva (bez funkce)
//   11: zelená           — přestřelil jsi (žádná akce)
#define BTN_ZONE_COUNT   10  // počet zón s nastavením (barvy: ZONE_COLORS v .ino)
#define BTN_ZONE_STEP_MS 1500  // ms: délka jedné zóny
#define BTN_ALT_MS       250   // ms: rychlost střídání barev u dvoubarevných zón
#define BTN_CONFIRM_MS 5000  // ms: délka potvrzovacího blikání před provedením akce

// ── Konfigurace chování ───────────────────────────────────────────────────────
#define SLEEP_SEC        60   // cílová perioda měření v sekundách (včetně doby běhu)
#define SLEEP_MIN_SEC    30   // minimální spánek při překročení SLEEP_SEC (sekundy)
#define BOOT_OVERHEAD_MS 60   // boot čas před millis() (ROM bootloader z deep sleep) — kompenzace driftu
#define WIFI_TIMEOUT_SEC 10   // max. čekání na WiFi připojení (sekundy)
#define HTTP_TIMEOUT_SEC  8   // max. čekání na odpověď HTTP serveru (sekundy)

// ── RTC RAM buffer (přežije deep sleep, NE výpadek napájení) ─────────────────
//
// Obsahuje pouze nejnovější záznamy — vrstva0 (1min) a vrstva1 (10min).
// Při naplnění TIER1_MAX se nejstarší desetiminutové záznamy průměrují
// do hodinového průměru a přesunou se do NVS flash bufferu.
//
//   vrstva │ granularita │ slotů │ min. pokrytí  │ výpočet
//   ───────┼─────────────┼───────┼───────────────┼──────────────────
//      0   │    1 min    │   70  │    1 hodina   │ (70-10)×1min
//      1   │   10 min    │   42  │    6 hodin    │ (42-6)×10min
//   ───────┼─────────────┼───────┼───────────────┼──────────────────
//   celkem │             │  112  │    7 hodin    │
//
// Paměť: 112 × 40 B = 4 480 B  (limit RTC RAM: ~8 192 B)
//
#define TIER0_MAX        70   // vrstva 0: max minutových záznamů před kompakcí 10→1
#define TIER1_MAX        42   // vrstva 1: max desetiminutových záznamů před kompakcí 6→NVS
#define BUFFER_MAX      112   // celkem RTC slotů: TIER0_MAX + TIER1_MAX

// ── NVS flash buffer (přežije výpadek napájení) ───────────────────────────────
//
// Hodinové průměry (tier2) vzniklé kompakcí vrstva1.
// Uloženy v NVS flash (Preferences), načítány lazy — jen při potřebě.
// Při plném bufferu se zahazuje nejstarší záznam (FIFO).
//
//   granularita │ slotů │ pokrytí
//   ────────────┼───────┼──────────
//      1 hod    │  150  │  150 hod (~6 dní)
//
// RAM při načtení: 150 × 40 B = 6 000 B (statická globální proměnná)
// NVS flash zápisy: ~1×/hodinu → opotřebení zanedbatelné (wear-leveling, výdrž staletí)
//
#define FLASH_MAX       150   // max hodinových průměrů v NVS

// ── HTTP chování ──────────────────────────────────────────────────────────────
// Pokud server vrátí HTTP 400 a odpověď obsahuje tento řetězec, nejstarší záznam
// v bufferu se přeskočí (datum je starší než poslední přijatá hodnota na serveru).
// Nastav na "" pro vypnutí automatického přeskakování.
#define HTTP_STALE_RESPONSE "older than last known value"

// ── Kalibrace senzorů ─────────────────────────────────────────────────────────
// Interní teplotní senzor ESP32 má ±3–5°C odchylku. Změř rozdíl vůči referenci
// a nastav offset (přičte se k surové hodnotě). Kladný = senzor podhodnocuje.
#define PCB_TEMP_OFFSET   0.0f   // °C offset interního teplotního senzoru ESP32

// ── Debug ─────────────────────────────────────────────────────────────────────
// 0 = ticho (produkce bez USB) | 1 = chyby + souhrn | 2 = normální | 3 = verbose (CSV)
// Pokud USB CDC není připojeno, debug level se automaticky nastaví na 0.
#define DEBUG_LEVEL       3

// ── Časová zóna (POSIX TZ string) ────────────────────────────────────────────
// CET-1CEST = střední Evropa: zimní čas UTC+1, letní čas UTC+2
// M3.5.0    = přechod na letní čas: poslední neděle v březnu
// M10.5.0/3 = přechod na zimní čas: poslední neděle v říjnu ve 3:00
#define TIMEZONE "CET-1CEST,M3.5.0,M10.5.0/3"
