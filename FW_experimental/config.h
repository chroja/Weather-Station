
// ── TMEP.cz server URLs ───────────────────────────────────────────────────────
// URL jsou uloženy v secrets.h (není v gitu).
// Zkopíruj secrets.h.example → secrets.h a vyplň své domény z tmep.cz.
#include "secrets.h"

// ── Hardware verze ────────────────────────────────────────────────────────────
// Nastav číslo své desky (verze × 10, tedy v3.5 = 35, v4.1 = 41).
// Desky v4.1+ mají tlačítko (IO5) a SK6812 RGB LED (IO9) — firmware je aktivuje automaticky.
#define BOARD_VERSION  41   // LaskaKit Meteo Mini: 35 = v3.5  |  41 = v4.1+

#if BOARD_VERSION >= 41
#define HAS_BUTTON    // tlačítko na IO5 (aktivní LOW, ext. pull-up 10 kΩ na 3V3, 1 µF debounce)
#define HAS_NEOPIXEL  // SK6812 RGB LED na IO9 (napájení přes VSENSOR / PIN_I2C_PWR)
#endif

// Časování zón tlačítka (ms od stisku; platné pouze s HAS_BUTTON + HAS_NEOPIXEL)
//   0–ZONE1: zelená  — normální boot (žádná akce)
//   ZONE1–ZONE2: modrá — reset WiFi přihlašovacích údajů
//   ZONE2–ZONE3: cyan  — smaž RTC + NVS buffery
//   ZONE3–ZONE4: bílá  — factory reset bez WiFi (buffery + bootCount reset)
//   ZONE4–ZONE5: červená — factory reset úplný (buffery + bootCount + WiFi)
//   ZONE5+: zelená — přestřelil jsi (žádná akce)
#define BTN_MS_ZONE1  2000   // ms: začátek modré zóny (reset WiFi)
#define BTN_MS_ZONE2  4000   // ms: začátek cyan zóny (smaž buffery)
#define BTN_MS_ZONE3  6000   // ms: začátek bílé zóny (factory bez WiFi)
#define BTN_MS_ZONE4  8000   // ms: začátek červené zóny (factory úplný)
#define BTN_MS_ZONE5 10000   // ms: začátek zelené zóny (přestřeleno — bez akce)
#define BTN_CONFIRM_MS 5000  // ms: délka potvrzovacího blikání před provedením akce

// ── Konfigurace chování ───────────────────────────────────────────────────────
#define SLEEP_SEC        60   // výchozí perioda měření v sekundách (včetně doby běhu); při nízké
                              // baterii se použije perioda z POWER_LEVELS níže
#define SLEEP_MIN_SEC    30   // minimální spánek při překročení periody měření (sekundy)
#define BOOT_OVERHEAD_MS 60   // boot čas před millis() (ROM bootloader z deep sleep) — kompenzace driftu
#define WIFI_TIMEOUT_SEC 10   // max. čekání na WiFi připojení (sekundy)
#define WIFI_FAST_TIMEOUT_MS 4000  // rychlé připojení (uložený kanál + BSSID); po selhání → běžné připojení
#define NTP_SYNC_INTERVAL_SEC 3600 // NTP sync jen jednou za tuto dobu (mezi tím odhad ze součtu délek cyklů);
                                   // drift se vypíše při každém syncu (debug 1) — podle něj lze interval upravit
#define HTTP_TIMEOUT_SEC  8   // max. čekání na jednu fázi HTTP (TCP connect / TLS handshake / odpověď)
#define NET_BUDGET_SEC   45   // celkový časový rozpočet na síť v jednom bootu (WiFi + NTP + všechny POSTy);
                              // po vyčerpání se odesílání ukončí jako neúspěšné, data zůstanou v bufferu
#define NET_MIN_POST_MS 3000  // nezačínat nový POST, pokud z rozpočtu zbývá méně (ms)

// ── Úrovně napájení podle napětí baterie ──────────────────────────────────────
// Při poklesu napětí se prodlužuje interval odesílání (WiFi = největší spotřeba),
// při dalším poklesu i perioda měření. Napětí se měří při startu (WiFi vypnutá),
// vyhlazuje se EMA filtrem a přechody mají hysterezi (návrat o úroveň výš až při
// napětí > práh + BAT_HYST_V).
//
//   vBelow    = úroveň platí, když filtrované napětí klesne pod tento práh (V)
//   periodSec = perioda měření (s)
//   sendEvery = odeslat každé N-té měření (mezi tím jen uložit do bufferu)
//
// Pozn.: tier0 kompakce (10→1) počítá záznamy, ne minuty — při delší periodě měření
// tier1 záznam pokrývá delší úsek. Kompakce nastává jen u neodeslaných dat.
struct PowerLevel {
    float    vBelow;
    uint16_t periodSec;
    uint8_t  sendEvery;
};
static const PowerLevel POWER_LEVELS[] = {
    // vBelow  perioda  odeslat    → interval odesílání
    {  99.0f, SLEEP_SEC,  1 },   // L0  ≥ 3.90 V : měření 1 min,  odeslání 1 min
    {   3.90f, SLEEP_SEC,  2 },  // L1  < 3.90 V : měření 1 min,  odeslání 2 min
    {   3.80f, SLEEP_SEC,  5 },  // L2  < 3.80 V : měření 1 min,  odeslání 5 min
    {   3.75f, SLEEP_SEC,  7 },  // L3  < 3.75 V : měření 1 min,  odeslání 7 min
    {   3.70f, SLEEP_SEC, 10 },  // L4  < 3.70 V : měření 1 min,  odeslání 10 min
    {   3.60f,   300,     2 },   // L5  < 3.60 V : měření 5 min,  odeslání 10 min
    {   3.50f,   900,     1 },   // L6  < 3.50 V : měření 15 min, odeslání 15 min
};
#define POWER_LEVEL_COUNT  (sizeof(POWER_LEVELS) / sizeof(POWER_LEVELS[0]))
#define BAT_HYST_V         0.05f  // hystereze návratu na vyšší úroveň (V)
#define BAT_FILTER_ALPHA   0.3f   // EMA filtr napětí (1.0 = bez filtru)
#define BAT_VALID_MIN      2.5f   // napětí pod touto hodnotou = chybné měření → úroveň se nemění
#define PLOSS_MIN_BAT_V    2.80f  // výpadek napájení se nezapočítá do powerLossCnt, pokud je napětí
                                  // při startu pod touto hodnotou (restart při vybité baterii / brownout)

// ── OTA — aktualizace firmwaru z internetu ────────────────────────────────────
// URL souboru .bin je v secrets.h (#define OTA_URL). Bez OTA_URL je OTA vypnuté.
// .bin vytvoří Arduino IDE: Sketch → Export Compiled Binary (FW_experimental.ino.bin).
// Nový firmware se pozná podle hlavičky ETag / Last-Modified (při jejich absenci podle velikosti)
// — stačí na URL nahrát nový soubor. Kontrola jen v odesílacím bootu (WiFi už je připojená).
// Partition scheme musí mít 2 OTA oddíly (výchozí „Default 4MB with spiffs“ je má).
#define OTA_ENABLE                    // zakomentovat = OTA úplně vypnuto
#define OTA_CHECK_INTERVAL_SEC 1800   // kontrola nového firmwaru 1× za 30 min
//#define OTA_CHECK_EVERY_BOOT        // VÝVOJ: kontrola při každém bootu (vynutí i připojení WiFi)
#define OTA_MIN_BAT_V        3.70f    // pod tímto (filtrovaným) napětím se OTA neprovádí
#define OTA_TIMEOUT_SEC        90     // max. doba stahování firmwaru
#define FW_BUILD  __DATE__ " " __TIME__   // datum sestavení — vypíše se v záhlaví (ověření po OTA)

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

// NVS (hodinové) + RTC data se posílají jedním POSTem na server, chronologicky.
// Při delší frontě se rozdělí na více POSTů po max. SEND_MAX_ROWS řádcích
// (150 = dosavadní maximum jednoho POSTu z NVS fronty; limit TMEP není znám).
#define SEND_MAX_ROWS   150

// ── Kalibrace senzorů ─────────────────────────────────────────────────────────
// Interní teplotní senzor ESP32 má ±3–5°C odchylku. Změř rozdíl vůči referenci
// a nastav offset (přičte se k surové hodnotě). Kladný = senzor podhodnocuje.
#define PCB_TEMP_OFFSET   0.0f   // °C offset interního teplotního senzoru ESP32

// ── LTR390 ────────────────────────────────────────────────────────────────────
#define LTR_DATA_TIMEOUT_MS 300   // max. čekání na jedno měření (18bit = 100 ms integrace)
#define UV_SKIP_ALS_BELOW  10.0f  // ALS pod touto hodnotou = noc → UV se neměří, uloží se 0
                                  // (0 = vypnuto, UV se měří vždy)

// ── Debug ─────────────────────────────────────────────────────────────────────
// 0 = ticho (produkce bez USB) | 1 = chyby + souhrn | 2 = normální | 3 = verbose (CSV)
// Pokud USB CDC není připojeno, debug level se automaticky nastaví na 0.
// DEBUG_LEVEL 0 navíc úplně vypne Serial a čekání na USB (úspora ~100 ms každý boot) — pro venkovní provoz.
#define DEBUG_LEVEL       3
#define USB_CDC_WAIT_MS 100   // max. čekání na USB CDC (při připojeném USB skončí dřív)

// ── Časová zóna (POSIX TZ string) ────────────────────────────────────────────
// CET-1CEST = střední Evropa: zimní čas UTC+1, letní čas UTC+2
// M3.5.0    = přechod na letní čas: poslední neděle v březnu
// M10.5.0/3 = přechod na zimní čas: poslední neděle v říjnu ve 3:00
#define TIMEZONE "CET-1CEST,M3.5.0,M10.5.0/3"
