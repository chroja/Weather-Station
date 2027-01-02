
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
// Pořadí, barvy a názvy akcí: tabulka BTN_ZONES v .ino. Resety jsou na konci, úplný jako poslední.
//    0: zelená           — normální boot (žádná akce)
//    1: růžová           — přepnout testovací režim (testovací URL) zapnuto/vypnuto
//    2: modrá + červená  — celý test (jen v testovacím režimu a s baterií nad TEST_MIN_BATTERY_V)
//    3: zelená + bílá    — přenos ven: ostrý režim, vynulovat počítadla a data, 10 min počkat
//    4: růžová + cyan    — rezerva (bez funkce)
//    5: červená + bílá   — rezerva (bez funkce)
//    6: modrá + zelená   — rezerva (bez funkce)
//    7: modrá            — reset WiFi přihlašovacích údajů
//    8: cyan             — smaž RTC + NVS buffery
//    9: bílá             — factory reset bez WiFi (buffery + bootCount reset)
//   10: červená          — factory reset úplný (buffery + bootCount + WiFi)
//   11: zelená           — přestřelil jsi (žádná akce)
#define BTN_ZONE_COUNT   10  // počet zón s nastavením (tabulka BTN_ZONES v .ino)
#define BTN_ZONE_STEP_MS 1500  // ms: délka jedné zóny
#define BTN_ALT_MS       250   // ms: rychlost střídání barev u dvoubarevných zón
#define BTN_CONFIRM_MS 5000  // ms: délka potvrzovacího blikání před provedením akce
#define TRANSPORT_WAIT_SEC  600  // přenos ven: jak dlouho po zapnutí režimu neměřit a neodesílat (s)
#define TRANSPORT_BLINK_SEC 2    // přenos ven: jak často při čekání blikne modrá LED (s)
#define TRANSPORT_CANCEL_MS 1500  // přenos ven: jak dlouho po rozsvícení LED držet tlačítko, aby se režim odvolal (ms)
#define TEST_MIN_BATTERY_V 3.80f  // celý test jde tlačítkem spustit jen s baterií nad touto hodnotou (V)

// ── Konfigurace chování ───────────────────────────────────────────────────────
#define SLEEP_SEC        60   // cílová perioda měření v sekundách (včetně doby běhu)
#define SENSOR_POWER_UP_MS 10 // čekání po zapnutí napájení čidel (ms)
#define SLEEP_MIN_SEC    30   // minimální spánek při překročení SLEEP_SEC (sekundy)
#define BOOT_OVERHEAD_MS 60   // boot čas před millis() (ROM bootloader z deep sleep) — kompenzace driftu
#define PORTAL_SSID      "MeteoMini"     // první nastavení WiFi: název sítě, kterou stanice vytvoří
#define PORTAL_PASSWORD  "mojestanice"   // její heslo (aspoň 8 znaků, jinak se síť nevytvoří správně)
#define PORTAL_TIMEOUT_SEC 180           // jak dlouho čeká na nastavení (s)
#define WIFI_TIMEOUT_SEC 10   // max. čekání na WiFi připojení (sekundy)
#define WIFI_FAST_TIMEOUT_MS 4000  // rychlé připojení (uložený kanál + BSSID); po selhání → běžné připojení
#define HTTP_TIMEOUT_SEC  8   // max. čekání na jednu fázi HTTP (TCP spojení / TLS handshake / odpověď)
#define NET_BUDGET_SEC   45   // časový limit na síť v jednom bootu (WiFi + NTP + všechny POSTy);
                              // po vyčerpání se odesílání ukončí, data zůstanou v bufferu
#define NET_MIN_POST_MS 3000  // nezačínat nový POST, pokud z limitu zbývá méně (ms)
#define HTTP_REUSE        1   // 1 = všechny tři servery přes jedno TLS spojení, 0 = pro každý POST nové
#define NTP_SYNC_INTERVAL_SEC 3600 // NTP sync jen jednou za tuto dobu; mezi tím běží hodiny ESP32
#define NTP_RETRY_BOOTS  10   // po neúspěšném syncu zkusit znovu až po tolika připojeních k WiFi (čas už je známý)

// ── Četnost odesílání podle napětí baterie ────────────────────────────────────
// Měří se pořád stejně (SLEEP_SEC). Při nižším napětí se jen méně často zapíná WiFi;
// naměřená data zatím čekají v RTC bufferu a odejdou najednou, s původním časem.
//
//   vBelow    = řádek platí, když vyhlazené napětí klesne pod tuto hodnotu (V)
//   sendEvery = odeslat každé N-té měření
//
// Řádky řaď od nejvyššího napětí. sendEvery nech nejvýš 30: do bufferu se vejde aspoň
// 60 minutových záznamů, takže se i po jednom nepovedeném odeslání nic nezprůměruje.
struct SendLevel {
    float   vBelow;
    uint8_t sendEvery;
};
static const SendLevel SEND_LEVELS[] = {
    { 99.0f,  1 },   // L0: od 3.80 V    → každou minutu
    { 3.80f,  2 },   // L1: pod 3.80 V   → po 2 min
    { 3.70f,  5 },   // L2: pod 3.70 V   → po 5 min
    { 3.55f, 10 },   // L3: pod 3.55 V   → po 10 min
    { 3.45f, 15 },   // L4: pod 3.45 V   → po 15 min
    { 3.30f, 30 },   // L5: pod 3.30 V   → po 30 min
};
#define SEND_LEVEL_COUNT  (sizeof(SEND_LEVELS) / sizeof(SEND_LEVELS[0]))
#define BAT_HYST_V        0.05f  // návrat k častějšímu odesílání až při napětí o tolik nad prahem (V)
#define BAT_FILTER_ALPHA  0.3f   // vyhlazení napětí: váha nového měření (1.0 = bez vyhlazení)
#define BAT_VALID_MIN     2.5f   // nižší napětí = chybné měření → četnost se nemění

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

// ── LTR390 — UV jen za světla ─────────────────────────────────────────────────
// Když je ALS pod touto hodnotou, UV se neměří a uloží se 0.
// Jednotky jsou stejné jako „Světlo ALS“ na TMEP; bez krytu nad čidlem 500 ≈ 50 lx
// (soumrak, UV index prakticky nulový). 0 = vypnuto, UV se měří vždy.
#define UV_SKIP_ALS_BELOW 500.0f
#define LTR_TIMEOUT_MS    600   // max. čekání na jednu hodnotu z LTR390 (běžně asi 200 ms)

// ── Debug ─────────────────────────────────────────────────────────────────────
// 0 = ticho (produkce bez USB) | 1 = chyby + souhrn | 2 = normální | 3 = verbose (CSV)
// Pokud USB CDC není připojeno, debug level se automaticky nastaví na 0.
#define DEBUG_LEVEL       3
#define SERIAL_BAUD  115200   // rychlost sériové linky
#define SERIAL_TX_BUF  4096   // výpis se posílá na pozadí a nebrzdí měření ani síť (B)

// ── Časová zóna (POSIX TZ string) ────────────────────────────────────────────
// CET-1CEST = střední Evropa: zimní čas UTC+1, letní čas UTC+2
// M3.5.0    = přechod na letní čas: poslední neděle v březnu
// M10.5.0/3 = přechod na zimní čas: poslední neděle v říjnu ve 3:00
#define TIMEZONE "CET-1CEST,M3.5.0,M10.5.0/3"
