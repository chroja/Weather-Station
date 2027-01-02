/* Meteo Mini — firmware meteostanice, EXPERIMENTÁLNÍ VERZE
 * Čidla: SHT40 (teplota, vlhkost), BME280 (tlak), LTR390 (světlo, UV)
 *
 * EXPERIMENTÁLNÍ FUNKCE:
 *  - Dvouúrovňový buffer:
 *      RTC RAM  — vrstva0 (1min) + vrstva1 (10min), pokrytí ~7 hodin
 *                 přežije deep sleep, reset při výpadku napájení
 *      NVS flash — vrstva2 (1hod), pokrytí 150 dní
 *                 přežije výpadek napájení, lazy load
 *  - Batch CSV POST (HTTPS) pro všechny 3 servery
 *  - Per-server buffer tracking (každý server ví co mu bylo odesláno)
 *  - Debug levely 0-3, detekce USB připojení
 *
 * Deska v Arduino IDE: ESP32-C3 Dev Module
 * Nastavení: config.h, adresy serverů: secrets.h
 */

// testovací provoz
//#define TEST_MODE           // natrvalo zapne testovací URL (za běhu: tlačítko, růžová zóna)
//#define CLEAR_BUFFERS     // jednorázové vymazání všech bufferů (RTC + NVS); po nahrání zakomentuj

// Interní kód: HTTP 400 + staré datum → přeskočit nejstarší záznam (viz HTTP_STALE_RESPONSE)
#define HTTP_STALE  (-2)
// Interní kód: vyčerpán časový limit na síť → POST se nespustil, data zůstávají v bufferu
#define HTTP_BUDGET (-3)

#include "config.h"
#include "pinout.h"
#ifdef HAS_NEOPIXEL
#include <Adafruit_NeoPixel.h>
#endif
#include <Wire.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <esp_sntp.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include "Adafruit_SHT4x.h"
#include <Adafruit_BME280.h>
#include "Adafruit_LTR390.h"
#include <time.h>

// hardwarové konstanty
#define BME280_ADDR  0x77
#define BME_MEASURE_MS 10     // čekání na změření tlaku (ms)
#define ADC_TO_BATV  1.7857f   // kalibrováno: 2240 mV ADC = 4.0 V
#define RTC_MAGIC    0x4D45544AUL  // "METJ" — detekce výpadku napájení (zvýšit při změně struktury)

// sizeof = 40 B (4+1+1+1+1 + 8×4)
struct Measurement {
    uint32_t timestamp;    // Unix UTC (0 = neznámý)
    uint8_t  tier;         // vrstva: 0=1min  1=10min  2=1h
    uint8_t  powerLossCnt; // počet výpadků napájení od prvního spuštění (z NVS, max 255)
    uint8_t  runDuration;  // délka předchozího boot cyklu v 0.1 s (0 = první boot / neznámý; max 25.5 s)
    uint8_t  _pad;         // padding na 4 B hranici
    float    temperature;  // °C   (-100 = nedostupný)
    float    relHumidity;  // % RH (  -1 = nedostupný)
    float    pressure;     // hPa  (  -1 = nedostupný)
    float    absHumidity;  // g/m³ (  -1 = nedostupný)
    float    als;          // ALS  (  -1 = nedostupný)
    float    uvs;          // UVS  (  -1 = nedostupný)
    float    batVoltage;   // V
    float    pcbTemp;      // °C   interní teplota ESP32 čipu (-100 = nedostupný)
};

// RTC RAM — přežije deep sleep, reset při výpadku napájení
RTC_DATA_ATTR uint32_t    rtcMagic       = 0;      // detekce výpadku napájení
RTC_DATA_ATTR uint16_t    bufferCount    = 0;
RTC_DATA_ATTR uint32_t    bootCount      = 0;
RTC_DATA_ATTR uint32_t    lastNTPTime    = 0;      // Unix čas posledního NTP syncu (0 = čas neznámý)
RTC_DATA_ATTR uint8_t     ntpSkipBoots   = 0;      // po neúspěšném syncu: kolik připojení ještě NTP nezkoušet
// Četnost odesílání podle baterie
RTC_DATA_ATTR uint8_t     sendLevel      = 0;      // aktuální řádek SEND_LEVELS
RTC_DATA_ATTR float       batFilt        = 0.f;    // vyhlazené napětí baterie (0 = zatím neměřeno)
RTC_DATA_ATTR uint8_t     measSinceSend  = 0;      // počet měření od posledního pokusu o odeslání
RTC_DATA_ATTR bool        wifiConfigured = false;
RTC_DATA_ATTR uint8_t     wifiChannel    = 0;      // kanál posledního AP (0 = neznámý → běžné připojení)
RTC_DATA_ATTR uint8_t     wifiBssid[6]   = {0};    // BSSID posledního AP (pro rychlé připojení)
// Per-server offsety pro RTC buffer
RTC_DATA_ATTR uint8_t     s1Sent         = 0;
RTC_DATA_ATTR uint8_t     s2Sent         = 0;
RTC_DATA_ATTR uint8_t     s3Sent         = 0;
// Per-server offsety pro NVS buffer (přežijí deep sleep; reset po výpadku = odešle vše znovu)
RTC_DATA_ATTR uint8_t     nvs1Sent       = 0;
RTC_DATA_ATTR uint8_t     nvs2Sent       = 0;
RTC_DATA_ATTR uint8_t     nvs3Sent       = 0;
RTC_DATA_ATTR uint8_t     nvsCount       = 0;      // cache počtu záznamů v NVS
// Diagnostika
RTC_DATA_ATTR uint8_t     lastRunDuration = 0;  // délka předchozího cyklu v 0.1 s (uložena před spánkem)
RTC_DATA_ATTR uint8_t     powerLossCnt    = 0;  // počet výpadků napájení (načten z NVS při powerLoss)
// Testovací režim (tlačítko, růžová zóna) — trvale uložen v NVS ("testmode"), načten při powerLoss
RTC_DATA_ATTR bool        testMode        = false;
// Per-server statistiky selhání
RTC_DATA_ATTR uint8_t     s1Fail         = 0;
RTC_DATA_ATTR uint8_t     s2Fail         = 0;
RTC_DATA_ATTR uint8_t     s3Fail         = 0;
RTC_DATA_ATTR int16_t     s1LastCode     = 0;
RTC_DATA_ATTR int16_t     s2LastCode     = 0;
RTC_DATA_ATTR int16_t     s3LastCode     = 0;
RTC_DATA_ATTR Measurement buffer[BUFFER_MAX];

// NVS flash buffer — hodinové průměry, lazy load
static Measurement nvsLocalBuf[FLASH_MAX];  // 5 400 B, načten z NVS při potřebě
static bool        nvsLoaded = false;

// senzory
Adafruit_SHT4x  sht4;
Adafruit_BME280 bme;
Adafruit_LTR390 ltr;

// debug: 0 = ticho | 1 = chyby + souhrn | 2 = normal | 3 = verbose
static uint8_t debugLevel = 0;

#define DLOG(lvl, ...)  do { if (debugLevel >= (lvl)) Serial.printf(__VA_ARGS__); } while(0)
#define DLOGLN(lvl, s)  do { if (debugLevel >= (lvl)) Serial.println(s); } while(0)
#define DPRINT(lvl, s)  do { if (debugLevel >= (lvl)) Serial.print(s); } while(0)

// ----------------------------------------
// Testovací režim — výběr URL

// true = data jdou na testovací servery (přepínač TEST_MODE nebo tlačítko)
bool useTestServers() {
#ifdef TEST_MODE
    return true;
#else
    return testMode;
#endif
}

const char* serverUrl(uint8_t srv) {
    bool t = useTestServers();
    switch (srv) {
        case 1:  return t ? testServer1 : prodServer1;
        case 2:  return t ? testServer2 : prodServer2;
        default: return t ? testServer3 : prodServer3;
    }
}

// Akce tlačítka. Čísla se při restartu předávají přes NVS ("btnact"), pořadí zón na nich nezávisí
enum BtnAction : uint8_t {
    ACT_NONE = 0, ACT_TEST_MODE, ACT_WIFI, ACT_BUFFERS, ACT_FACTORY, ACT_FACTORY_ALL, ACT_FULL_TEST,
    ACT_TRANSPORT,        // přenos ven: čekání ještě neskončilo (v NVS zůstává i po výpadku napájení)
    ACT_TRANSPORT_DONE,   // přenos ven: čekání skončilo, první běžné měření
    ACT_TRANSPORT_CANCEL  // přenos ven: odvolán tlačítkem, zapnul se testovací režim
};

#include "test.h"
#ifdef TEST_SUITE
// Dlouhý výpadek WiFi se testuje s menšími limity bufferu (viz test.h)
static const uint8_t REAL_TIER0 = TIER0_MAX, REAL_TIER1 = TIER1_MAX;
#undef  TIER0_MAX
#undef  TIER1_MAX
#define TIER0_MAX  (outShortTiers() ? OUT_TIER0 : REAL_TIER0)
#define TIER1_MAX  (outShortTiers() ? OUT_TIER1 : REAL_TIER1)
#define NVS_SPACE  testNvsSpace()
#define NVS_IN_TEST_MODE  testNvsActive()
#else
#define NVS_SPACE  "meteo"
#define NVS_IN_TEST_MODE  false
#endif

// ----------------------------------------
// Timestamp

// Systémové hodiny ESP32 běží i v deep sleepu, NTP je jen občas srovná.
// Po výpadku napájení nebo restartu je lastNTPTime 0 → čas neznámý, dokud neproběhne sync.
uint32_t getCurrentTimestamp() {
    if (lastNTPTime == 0) return 0;
    return (uint32_t)time(nullptr);
}

// Je čas na NTP sync? (neznámý čas vždy, jinak 1× za NTP_SYNC_INTERVAL_SEC)
bool ntpSyncDue() {
    if (lastNTPTime == 0) return true;
    uint32_t now = getCurrentTimestamp();
    if (now < lastNTPTime) return true;   // skok času zpět
    return (now - lastNTPTime) >= NTP_SYNC_INTERVAL_SEC;
}

// ----------------------------------------
// Četnost odesílání podle napětí baterie

// Vyhladí napětí a vybere řádek SEND_LEVELS. Dolů hned při poklesu pod práh,
// nahoru až o BAT_HYST_V nad prahem, aby se úroveň na hranici nepřepínala sem a tam.
uint8_t updateSendLevel(float v) {
    if (v < BAT_VALID_MIN) {
        DLOG(1, "  [!] Napětí %.2f V mimo rozsah — četnost odesílání beze změny\n", v);
        return sendLevel;
    }
    batFilt = (batFilt < BAT_VALID_MIN) ? v : batFilt + BAT_FILTER_ALPHA * (v - batFilt);

    uint8_t lvl = sendLevel;
    while (lvl + 1 < (int)SEND_LEVEL_COUNT && batFilt < SEND_LEVELS[lvl + 1].vBelow) lvl++;
    while (lvl > 0 && batFilt > SEND_LEVELS[lvl].vBelow + BAT_HYST_V) lvl--;
    sendLevel = lvl;
    DLOG(2, "  Odesílání: L%u, každé %u. měření  (vyhlazené napětí %.3f V)\n",
         lvl, SEND_LEVELS[lvl].sendEvery, batFilt);
    return lvl;
}

// Odesílat v tomto bootu? Každé sendEvery-té měření; vždy, když není známý čas nebo je
// potřeba portál. Počítadlo se nuluje i při nepovedeném pokusu.
bool decideSend(uint8_t sendEvery) {
    if (measSinceSend < 255) measSinceSend++;
    bool want = (measSinceSend >= sendEvery) || lastNTPTime == 0 || !wifiConfigured;
    if (want) measSinceSend = 0;
    return want;
}

// Málo světla → UV se neměří (nedostupné ALS = -1 → UV se měří)
bool uvSkipByAls(float als) {
    return als >= 0.f && als < UV_SKIP_ALS_BELOW;
}

// ----------------------------------------
// Časový limit na síť (WiFi + NTP + POSTy v jednom bootu)

static unsigned long netDeadlineMs = 0;

void netBudgetStart() {
    netDeadlineMs = millis() + NET_BUDGET_SEC * 1000UL;
}

uint32_t netTimeLeftMs() {
    long left = (long)(netDeadlineMs - millis());
    return left > 0 ? (uint32_t)left : 0;
}

String formatTimestamp(uint32_t ts) {
    if (ts == 0) return "?";
    struct tm t;
    time_t tt = (time_t)ts;
    localtime_r(&tt, &t);
    char buf[24];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &t);
    return String(buf);
}

// ----------------------------------------
// Baterie

// Napětí baterie ve voltech. Na pinu je jen jeho část z děliče, zpět ho přepočítá ADC_TO_BATV
float readBatVoltage() {
    const uint32_t pinMv = analogReadMilliVolts(PIN_ADC);
    const float    volts = pinMv / 1000.0f * ADC_TO_BATV;
    DLOG(2, "  Baterie: %u mV → %.3f V\n", pinMv, volts);
    return volts;
}

// ----------------------------------------
// Senzory

void readSHT40(Measurement& m) {
    sht4.setPrecision(SHT4X_HIGH_PRECISION);
    sensors_event_t humidity, temp;
    sht4.getEvent(&humidity, &temp);
    m.temperature = temp.temperature;
    m.relHumidity = humidity.relative_humidity;
    float es = 6.112f * expf((17.67f * m.temperature) / (m.temperature + 243.5f));
    float e  = (m.relHumidity / 100.0f) * es;
    m.absHumidity = (e * 1000.0f) / (461.5f * (m.temperature + 273.15f)) * 100.0f;
    DLOG(2, "  SHT40:  T=%.2f°C  RH=%.2f%%  AH=%.4f g/m³\n",
         m.temperature, m.relHumidity, m.absHumidity);
}

// Z BME280 se bere jen tlak: vlhkost měří SHT40, teplotu potřebuje čidlo samo k výpočtu tlaku
void readBME280(Measurement& m) {
    using Bme = Adafruit_BME280;
    const auto tempOs = Bme::SAMPLING_X1, pressOs = Bme::SAMPLING_X4, humOs = Bme::SAMPLING_NONE;
    bme.setSampling(Bme::MODE_FORCED, tempOs, pressOs, humOs, Bme::FILTER_X4);   // spustí jedno měření
    delay(BME_MEASURE_MS);
    const float pa = bme.readPressure();
    m.pressure = pa / 100.0f;   // Pa → hPa
    DLOG(2, "  BME280: P=%.2f hPa\n", m.pressure);
}

// Přepne LTR390 do režimu a počká na hodnotu. První převod po přepnutí se zahodí: mohl začít
// ještě se starým režimem nebo zesílením. false = hodnota nepřišla včas
bool ltrMeasure(ltr390_mode_t mode, uint32_t& val) {
    ltr.setMode(mode);
    ltr.newDataAvailable();   // vyčistí případný starý DATA_STATUS
    for (uint8_t i = 0; i < 2; i++) {
        unsigned long t0 = millis();
        while (!ltr.newDataAvailable()) {
            if (millis() - t0 >= LTR_TIMEOUT_MS) return false;
            delay(5);
        }
        val = (mode == LTR390_MODE_ALS) ? ltr.readALS() : ltr.readUVS();
    }
    return true;
}

void readLTR390(Measurement& m) {
    ltr.setGain(LTR390_GAIN_6);
    ltr.setResolution(LTR390_RESOLUTION_18BIT);
    uint32_t raw = 0;
    // ALS první — podle světla se rozhodne, jestli má smysl měřit UV
    DPRINT(2, "  LTR390: ALS...");
    if (ltrMeasure(LTR390_MODE_ALS, raw)) {
        m.als = raw;
        DLOG(2, " %.2f\n", m.als);
    } else { DLOGLN(2, " žádná data"); }

    if (uvSkipByAls(m.als)) {
        m.uvs = 0.f;     // opravdová nula, ne „nedostupné“ — počítá se i do průměrů
        DLOGLN(2, "  LTR390: UVS... málo světla → 0");
        return;
    }
    DPRINT(2, "  LTR390: UVS...");
    if (ltrMeasure(LTR390_MODE_UVS, raw)) {
        m.uvs = raw;
        DLOG(2, " %.2f\n", m.uvs);
    } else { DLOGLN(2, " žádná data"); }
}

// ----------------------------------------
// WiFi

// Uloží kanál + BSSID připojeného AP do RTC pro rychlé připojení v dalším bootu
void saveWiFiChannel() {
    const uint8_t* b = WiFi.BSSID();
    int32_t ch = WiFi.channel();
    if (b && ch > 0 && ch <= 14) {
        memcpy(wifiBssid, b, 6);
        wifiChannel = (uint8_t)ch;
    } else {
        wifiChannel = 0;
    }
}

// Čeká na připojení do timeoutMs od okamžiku t0. abortOnFail = skončit hned při „AP nenalezen / selhalo“
bool waitWiFi(unsigned long t0, uint32_t timeoutMs, bool abortOnFail) {
    do {
        wl_status_t st = WiFi.status();
        if (st == WL_CONNECTED) return true;
        if (abortOnFail && (st == WL_NO_SSID_AVAIL || st == WL_CONNECT_FAILED)) return false;
        delay(10);
    } while (millis() - t0 < timeoutMs);
    return false;
}

static char          wifiSsid[33]  = {0};
static char          wifiPass[65]  = {0};
static bool          wifiHaveCreds = false;
static bool          wifiFast      = false;   // běží rychlé připojení
static unsigned long wifiT0        = 0;

// Spustí připojování a hned se vrátí — mezitím se měří tlak a světlo. Dokončí ho connectWiFi().
// Volat až po změření napětí baterie a teplot, ať je WiFi neovlivní.
void startWiFi() {
    if (!wifiConfigured) return;   // první nastavení řeší portál v connectWiFi()
    netBudgetStart();
    wifiT0 = millis();
    WiFi.mode(WIFI_STA);

    // Uložené přihlašovací údaje (do NVS je uložil WiFiManager) — čtou se přímo z driveru,
    // WiFi.SSID() je před připojením prázdné
    wifi_config_t conf = {};
    wifiHaveCreds = (esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK && conf.sta.ssid[0] != 0);
    if (wifiHaveCreds) {
        memcpy(wifiSsid, conf.sta.ssid,     32);
        memcpy(wifiPass, conf.sta.password, 64);
        // Další změny konfigurace jen v RAM — údaje v NVS se nepřepisují a nezamknou na jedno AP
        esp_wifi_set_storage(WIFI_STORAGE_RAM);
    }

#ifdef TEST_SUITE
    // Simulovaný výpadek: jen v RAM jiný název sítě, takže proběhne skutečný neúspěšný pokus
    if (outDown()) strcpy(wifiSsid, "VYPADEK-SIMULACE");
#endif

    // Známý kanál + BSSID → bez hledání sítě na všech kanálech
    wifiFast = wifiHaveCreds && wifiChannel != 0;
    if      (wifiFast)      WiFi.begin(wifiSsid, wifiPass, wifiChannel, wifiBssid);
    else if (wifiHaveCreds) WiFi.begin(wifiSsid, wifiPass);
    else                    WiFi.begin();
}

// První nastavení: stanice vytvoří vlastní WiFi síť se stránkou, kde se zadá domácí síť.
// Název, heslo a limit jsou v config.h (PORTAL_*). Vrací true, když je stanice připojená
bool openSetupPortal() {
    DLOG(1, "  WiFi není nastavená – připoj se k síti '%s', heslo '%s'\n", PORTAL_SSID, PORTAL_PASSWORD);
    WiFi.mode(WIFI_STA);
    WiFiManager portal;
    portal.setConfigPortalTimeout(PORTAL_TIMEOUT_SEC);
    wifiConfigured = portal.autoConnect(PORTAL_SSID, PORTAL_PASSWORD);
    if (wifiConfigured) saveWiFiChannel();
    netBudgetStart();   // limit na NTP + POSTy počítat až od konce portálu
    return wifiConfigured;
}

// Dokončí připojení spuštěné ve startWiFi() (nebo otevře portál prvního nastavení)
bool connectWiFi() {
    if (!wifiConfigured) return openSetupPortal();

    DPRINT(1, "  WiFi");
    unsigned long t0 = wifiT0;
    uint32_t fastMs = WIFI_FAST_TIMEOUT_MS, normalMs = WIFI_TIMEOUT_SEC * 1000UL;
#ifdef TEST_SUITE
    if (outQuickWait()) fastMs = normalMs = OUT_QUICK_WAIT_MS;   // zkrácení testu
#endif
    if (wifiFast) {
        if (waitWiFi(t0, fastMs, true)) {
            DLOG(1, " OK  (rychlé, kanál %u, %lu ms od zapnutí)\n", wifiChannel, millis() - wifiT0);
            return true;
        }
        DPRINT(1, " rychlé selhalo →");
        WiFi.disconnect();
        wifiChannel = 0;   // router změnil kanál nebo není dostupný → příště rovnou běžné připojení
        WiFi.begin(wifiSsid, wifiPass);
        t0 = millis();
    }
    if (waitWiFi(t0, normalMs, false)) {
        saveWiFiChannel();
        DLOG(1, " OK  (kanál %u, %lu ms od zapnutí)\n", wifiChannel, millis() - wifiT0);
        return true;
    }
    DLOGLN(1, " TIMEOUT");
    return false;
}

// ----------------------------------------
// NTP

// Čeká na skutečnou odpověď NTP serveru. Samotné time() nestačí: hodiny běží i v deep
// sleepu, takže po prvním syncu vrací platný čas hned, i když žádná odpověď nepřišla.
void syncNTP() {
    uint32_t est    = getCurrentTimestamp();   // dosavadní čas (0 = neznámý)
    uint32_t waitMs = (est == 0) ? 6000 : 3000;
    unsigned long t0 = millis();
    sntp_set_sync_status(SNTP_SYNC_STATUS_RESET);
    configTzTime(TIMEZONE, "pool.ntp.org", "time.nist.gov");
    DPRINT(2, "  NTP");
    bool ok = false;
    while (!ok && millis() - t0 < waitMs && netTimeLeftMs() > 0) {
        delay(20);
        ok = (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED);
    }
    if (ok) {
        uint32_t estNow = est + (millis() - t0) / 1000UL;
        lastNTPTime  = (uint32_t)time(nullptr);
        ntpSkipBoots = 0;
        DLOG(1, " OK: %s  (%lu ms)\n", formatTimestamp(lastNTPTime).c_str(), millis() - t0);
        if (est > 0)   // o kolik se hodiny od minulého syncu rozešly (kladné = zpožďovaly se)
            DLOG(1, "  Odchylka hodin: %+ld s\n", (long)((int64_t)lastNTPTime - (int64_t)estNow));
    } else {
        ntpSkipBoots = NTP_RETRY_BOOTS;   // uplatní se, jen když už je čas známý
        DLOGLN(1, " SELHALO");
    }
}

// ----------------------------------------
// NVS flash buffer — hodinové průměry

// Načte záznamy z NVS do nvsLocalBuf (lazy — volej před přístupem k nvsLocalBuf)
void nvsEnsureLoaded() {
    if (nvsLoaded) return;
    if (nvsCount > 0) {
        Preferences p;
        p.begin(NVS_SPACE, true);
        p.getBytes("buf", nvsLocalBuf, nvsCount * sizeof(Measurement));
        p.end();
        DLOG(2, "  [NVS] Načteno %u záznamů z flash\n", nvsCount);
    }
    nvsLoaded = true;
}

// Zapíše nvsLocalBuf + nvsCount do NVS (volej po každé změně)
void nvsFlush() {
    Preferences p;
    p.begin(NVS_SPACE, false);
    p.putUChar("cnt", nvsCount);
    if (nvsCount > 0)
        p.putBytes("buf", nvsLocalBuf, nvsCount * sizeof(Measurement));
    p.end();
}

// ----------------------------------------
// Buffer — tiered průměrování

// průměr n záznamů od startIdx → nový záznam s daným tier
Measurement computeAverage(uint8_t startIdx, uint8_t n, uint8_t toTier) {
    float tSum=0, rhSum=0, pSum=0, ahSum=0, alsSum=0, uvsSum=0, batSum=0, pcbSum=0;
    uint8_t vT=0, vRH=0, vP=0, vAH=0, vALS=0, vUVS=0, vPCB=0;
    uint16_t rdSum = 0;
    for (uint8_t i = 0; i < n; i++) {
        const Measurement& r = buffer[startIdx + i];
        batSum += r.batVoltage;
        rdSum  += r.runDuration;
        if (r.temperature > -99.f) { tSum   += r.temperature;  vT++;   }
        if (r.relHumidity  >= 0.f) { rhSum  += r.relHumidity;  vRH++;  }
        if (r.pressure     >= 0.f) { pSum   += r.pressure;     vP++;   }
        if (r.absHumidity  >= 0.f) { ahSum  += r.absHumidity;  vAH++;  }
        if (r.als          >= 0.f) { alsSum += r.als;          vALS++; }
        if (r.uvs          >= 0.f) { uvsSum += r.uvs;          vUVS++; }
        if (r.pcbTemp      > -99.f){ pcbSum += r.pcbTemp;      vPCB++; }
    }
    Measurement avg = {};
    avg.tier         = toTier;
    avg.timestamp    = ((uint64_t)buffer[startIdx].timestamp + buffer[startIdx + n - 1].timestamp) / 2;
    avg.batVoltage   = batSum / n;
    avg.runDuration  = (uint8_t)(rdSum / n);
    avg.powerLossCnt = buffer[startIdx + n - 1].powerLossCnt;  // poslední (nejvyšší) hodnota
    avg.temperature  = vT   ? tSum   / vT   : -100.f;
    avg.relHumidity  = vRH  ? rhSum  / vRH  : -1.f;
    avg.pressure     = vP   ? pSum   / vP   : -1.f;
    avg.absHumidity  = vAH  ? ahSum  / vAH  : -1.f;
    avg.als          = vALS ? alsSum / vALS : -1.f;
    avg.uvs          = vUVS ? uvsSum / vUVS : -1.f;
    avg.pcbTemp      = vPCB ? pcbSum / vPCB : -100.f;
    return avg;
}

// Přesune 6 nejstarších tier1 záznamů z RTC bufferu jako hodinový průměr do NVS
void flashAppend() {

    if (bufferCount < 6)
        return;  // ochrana

    // ověř, že prvních 6 jsou opravdu tier1
    for (uint8_t i = 0; i < 6; i++) {
        if (buffer[i].tier != 1)
            return;  // nekonzistence → raději nic nedělat
    }

    Measurement avg = computeAverage(0, 6, 2);

    // bezpečné odebrání prvních 6 prvků
    uint16_t remaining = bufferCount - 6;

    if (remaining > 0) {
        memmove(buffer, buffer + 6, remaining * sizeof(Measurement));
    }

    bufferCount = remaining;

    // ochrana proti přetečení
    if (bufferCount > BUFFER_MAX)
        bufferCount = BUFFER_MAX;

    // Opravit per-server offsety po odebrání prvních 6 tier1 záznamů z čela bufferu
    if (s1Sent >= 6) s1Sent -= 6; else s1Sent = 0;
    if (s2Sent >= 6) s2Sent -= 6; else s2Sent = 0;
    if (s3Sent >= 6) s3Sent -= 6; else s3Sent = 0;

    // V testovacím režimu se do NVS nezapisuje — zůstávají tam neodeslaná ostrá data
    if (testMode && !NVS_IN_TEST_MODE) {
        DLOGLN(1, "  [NVS] Testovací režim — hodinový průměr zahozen");
        return;
    }

    // ---- NVS část zůstává stejná ----
    nvsEnsureLoaded();

    if (nvsCount >= FLASH_MAX) {
        memmove(nvsLocalBuf,
                nvsLocalBuf + 1,
                (nvsCount - 1) * sizeof(Measurement));
        nvsCount--;
        if (nvs1Sent > 0) nvs1Sent--;
        if (nvs2Sent > 0) nvs2Sent--;
        if (nvs3Sent > 0) nvs3Sent--;
    }

    nvsLocalBuf[nvsCount++] = avg;
    nvsFlush();
}


// Kompakce RTC bufferu:
//   tier0 (70) → tier1  : 10 nejstarších tier0 průměruje do 1 tier1 (zůstane v RTC)
//   tier1 (42) → NVS    : 6 nejstarších tier1 průměruje do 1 tier2 (zapíše do NVS)
void tieredCompact() {
    // Průměrování N tier0 záznamů od startIdx → 1 tier1 v RTC bufferu
    auto doCompact = [&](uint8_t startIdx, uint8_t n) {
        if (bufferCount < startIdx + n)
            return;  // ochrana proti underflow

        Measurement avg = computeAverage(startIdx, n, 1);

        uint16_t moveSrc = startIdx + n;
        uint16_t moveDst = startIdx + 1;
        uint16_t moveLen = bufferCount - moveSrc;

        if (moveLen > 0) {
            memmove(buffer + moveDst,
                    buffer + moveSrc,
                    moveLen * sizeof(Measurement));
        }

        buffer[startIdx] = avg;
        bufferCount -= (n - 1);

        if (bufferCount > BUFFER_MAX)
            bufferCount = BUFFER_MAX;

        // Opravit per-server offsety — memmove posunul záznamy, indexy by jinak stály
        auto adjSent = [&](uint8_t& sent) {
            if (sent <= startIdx)     return;           // před kompakcí → beze změny
            if (sent >= startIdx + n) sent -= (n - 1); // za kompakcí → posunout zpět
            else                      sent  = startIdx; // uvnitř → tier1 avg ještě neodesláno
        };
        adjSent(s1Sent); adjSent(s2Sent); adjSent(s3Sent);

        DLOG(1, "  [RTC] Kompakce tier0→tier1  (%u×→1×)  buffer: %u/%u\n",
             n, bufferCount, (uint8_t)BUFFER_MAX);
    };

    bool changed = true;
    while (changed) {
        changed = false;

        uint8_t cnt0 = 0, cnt1 = 0;
        for (uint16_t i = 0; i < bufferCount; i++) {
            if      (buffer[i].tier == 0) cnt0++;
            else if (buffer[i].tier == 1) cnt1++;
        }
        uint8_t base0 = cnt1;  // tier0 záznamy začínají za tier1

        if (cnt0 >= TIER0_MAX) {
            doCompact(base0, 10);  // 10 nejstarších tier0 → 1 tier1
            changed = true;
            continue;
        }
        if (cnt1 >= TIER1_MAX) {
            flashAppend();         // 6 nejstarších tier1 → NVS
            changed = true;
            continue;
        }
    }
}

// ----------------------------------------
// Odeslání — HTTPS batch POST

String buildCsvRow(uint32_t ts,
                   const String& guid1, const String& guid2, const String& guid3,
                   float voltage, int rssi) {
    return formatTimestamp(ts)
         + ";" + guid1 + ";" + guid2 + ";" + guid3
         + ";" + String(voltage, 3)
         + ";" + String(rssi)
         + "\n";
}

// Připojí ke CSV záznamy from..to-1 z RTC nebo NVS bufferu. Vrací false, když na řádek nestačí paměť
bool appendCsv(String& csv, const Measurement* buf, uint8_t from, uint8_t to, uint8_t srv, int rssi) {
    for (uint8_t i = from; i < to; i++) {
        const Measurement& m = buf[i];
        String row;
        if (srv == 1)
            row = buildCsvRow(m.timestamp,
                              m.temperature > -99.f ? String(m.temperature, 2) : "",
                              m.relHumidity  >= 0.f ? String(m.relHumidity, 2) : "",
                              m.pressure     >= 0.f ? String(m.pressure, 2)    : "",
                              m.batVoltage, rssi);
        else if (srv == 2)
            row = buildCsvRow(m.timestamp,
                              m.als         >= 0.f ? String(m.als, 2)         : "",
                              m.uvs         >= 0.f ? String(m.uvs, 2)         : "",
                              m.absHumidity >= 0.f ? String(m.absHumidity, 4) : "",
                              m.batVoltage, rssi);
        else  // srv == 3: diagnostika (PCB temp + výpadky napájení + délka runu)
            row = buildCsvRow(m.timestamp,
                              m.pcbTemp > -99.f ? String(m.pcbTemp, 1) : "",
                              String(m.powerLossCnt),
                              (m.runDuration <= 150)
                                  ? String(m.runDuration / 10.0f, 1)
                                  : String((int)(m.runDuration - 135)),
                              m.batVoltage, rssi);
        if (!row.endsWith("\n") || !csv.concat(row)) return false;
    }
    return true;
}

// Vypíše náhled CSV: ≤4 řádky celé, jinak první 2 + "... N dalších ..." + poslední 2
// Volej jen uvnitř bloku (debugLevel >= 3).
void printCsvPreview(const String& csv, uint16_t rowCount) {
    if (rowCount <= 4) {
        Serial.println(csv);
        return;
    }
    // první 2 řádky
    int pos = 0;
    for (uint8_t i = 0; i < 2; i++) {
        int nl = csv.indexOf('\n', pos);
        if (nl < 0) break;
        Serial.println(csv.substring(pos, nl));
        pos = nl + 1;
    }
    Serial.printf("  ... %u dalších ...\n", rowCount - 4);
    // poslední 2 řádky (csv je trimmed → bez trailing \n)
    int last2 = csv.length();
    for (uint8_t i = 0; i < 2; i++) {
        int nl = csv.lastIndexOf('\n', last2 - 1);
        if (nl < 0) { last2 = 0; break; }
        last2 = nl + 1;
    }
    Serial.println(csv.substring(last2));
}

// Jedno TLS spojení pro všechny servery. TLS handshake je nejdelší část POSTu; servery mají na TMEP
// stejnou IP adresu, takže stačí jednou navázat spojení a v dalších POSTech měnit jen hlavičku Host.
class KeepHttp : public HTTPClient {
public:
    // HTTPClient při změně hostitele spojení zavře — nastavit předem, aby změnu neviděl
    void keepFor(const String& host) { _host = host; }
};
static WiFiClientSecure netClient;
static KeepHttp         netHttp;
static IPAddress        netIp;                        // IP, na kterou je netClient připojený
static bool             netReuse = HTTP_REUSE != 0;   // vypne se do konce bootu, když to server odmítne

IPAddress resolveHost(const String& host) {
    IPAddress ip;
    return WiFi.hostByName(host.c_str(), ip) ? ip : IPAddress();
}

// Jeden POST. reuse = poslat po otevřeném spojení, jinak otevřít nové
int httpPostOnce(const char* url, const String& host, const String& body, uint32_t toMs,
                 bool reuse, String& resp) {
    if (reuse) netHttp.keepFor(host);
    else       netClient.stop();
    netClient.setInsecure();
    // Výchozí limit TLS handshaku je 120 s — při slabém signálu by jeden POST visel 2 minuty
    netClient.setHandshakeTimeout(max(1UL, (unsigned long)(toMs / 1000UL)));
    netHttp.begin(netClient, url);
    netHttp.setConnectTimeout(toMs);
    netHttp.setTimeout(toMs);
    netHttp.addHeader("Content-Type", "text/csv");
    int code = netHttp.POST(body);
    resp = netHttp.getString();
    netHttp.end();   // spojení nechá otevřené, pokud ho server nezavřel
    return code;
}

int httpPostCsv(const char* label, const char* url, const String& csvBody,
                uint16_t rowCount, uint8_t& failCount, int16_t& lastCode) {
    DLOG(1, "  [%s] %u řádků → %s\n", label, rowCount, url);

    // Časový limit na síť — když zbývá málo, POST nespouštět (= neúspěch, data zůstanou v bufferu)
    uint32_t left = netTimeLeftMs();
    if (left < NET_MIN_POST_MS) {
        failCount++;
        lastCode = HTTP_BUDGET;
        DLOG(1, "    → limit %u s na síť vyčerpán, neodesláno  selhání #%u\n",
             (unsigned)NET_BUDGET_SEC, failCount);
        return HTTP_BUDGET;
    }
    uint32_t toMs = min(left, (uint32_t)(HTTP_TIMEOUT_SEC * 1000UL));

    if (debugLevel >= 3) {
        DLOGLN(3, "  ── CSV ──────────────────────────────────────");
        printCsvPreview(csvBody, rowCount);
        DLOGLN(3, "  ─────────────────────────────────────────────");
    }
    unsigned long t = millis();
    String host(url);
    host.remove(0, host.indexOf("//") + 2);
    int slash = host.indexOf('/');
    if (slash >= 0) host.remove(slash);

    // Otevřené spojení použít jen pro server na stejné IP adrese
    IPAddress ip = resolveHost(host);
    bool reuse = netReuse && (uint32_t)ip != 0 && ip == netIp && netClient.connected();
    String resp;
    int code = httpPostOnce(url, host, csvBody, toMs, reuse, resp);
    // Server spojení mezitím zavřel (-2 až -5) nebo ho pro jiný název odmítl (421) → jednou znovu přes nové
    if (reuse && (code == 421 || (code <= HTTPC_ERROR_SEND_HEADER_FAILED && code >= HTTPC_ERROR_CONNECTION_LOST))
              && netTimeLeftMs() >= NET_MIN_POST_MS) {
        DLOG(1, "    → otevřené spojení nejde použít (%d), navazuji nové\n", code);
        if (code == 421) netReuse = false;
        reuse = false;
        toMs  = min(netTimeLeftMs(), toMs);
        code  = httpPostOnce(url, host, csvBody, toMs, false, resp);
    }
    netIp = ip;
    const char* conn = reuse ? "stejné spojení" : "nové spojení";

    lastCode = (int16_t)code;
    if (code == 200) {
        failCount = 0;
        DLOG(1, "    → HTTP 200 OK  (%lu ms, %s)\n", millis() - t, conn);
    } else {
        // Staré datum — server odmítl záznam, přeskočit (nevykazovat jako selhání)
        if (code == 400
                && sizeof(HTTP_STALE_RESPONSE) > 1
                && resp.indexOf(HTTP_STALE_RESPONSE) >= 0) {
            DLOG(1, "    → HTTP 400 staré datum — přeskočuji nejstarší záznam  (%lu ms)\n", millis() - t);
            DLOG(2, "    Odpověď: %.200s\n", resp.c_str());
#ifdef TEST_SUITE
            simStale++;
#endif
            return HTTP_STALE;
        }
        failCount++;
        DLOG(1, "    → HTTP %d  (%lu ms)  selhání #%u\n", code, millis() - t, failCount);
        if (debugLevel >= 2 && resp.length() > 0) {
            if (resp.length() > 120)
                DLOG(2, "    Odpověď: %.120s…\n", resp.c_str());
            else
                DLOG(2, "    Odpověď: %s\n", resp.c_str());
        }
    }
    DLOG(1, "\n\n");
    return code;
}

// Zobrazí souhrn fronty: 2 nejstarší + "... N dalších ..." + 2 nejnovější
void printQueueSummary(const Measurement* buf, uint8_t from, uint8_t total) {
    if (total == 0) return;
    auto printRow = [&](uint8_t i) {
        const Measurement& m = buf[i];
        DLOG(2, "    [T%u] %s  T=%.1f°C  RH=%.1f%%  P=%.1f hPa  PCB=%.1f°C  BAT=%.3fV\n",
             m.tier,
             formatTimestamp(m.timestamp).c_str(),
             m.temperature, m.relHumidity, m.pressure, m.pcbTemp, m.batVoltage);
    };
    uint8_t end = from + total;
    if (total <= 4) {
        for (uint8_t i = from; i < end; i++) printRow(i);
    } else {
        printRow(from);
        printRow(from + 1);
        DLOG(2, "    ... %u dalších ...\n", total - 4);
        printRow(end - 2);
        printRow(end - 1);
    }
}

// Odešle všechna čekající data: hodinové průměry z NVS a za nimi RTC buffer, od nejstaršího.
// Na každý server jde JEDEN POST. TMEP odmítne řádek s datem starším, než kdy přijal předchozí POST
// (HTTP 400, viz README sekce 10). Při dvou POSTech za sebou by tak druhou dávku celou zahodil.
// withNvs = false: hodinové průměry vynechat (v testovacím režimu jsou v NVS ostrá data, ta počkají).
void sendBuffered(int rssi, bool withNvs) {
    if (testMode && !NVS_IN_TEST_MODE) withNvs = false;
    uint8_t nvsTotal = withNvs ? nvsCount : 0;
    if (nvsTotal > 0) {
        nvsEnsureLoaded();
        uint8_t minNvs = min({nvs1Sent, nvs2Sent, nvs3Sent});
        DLOG(1, "[NVS fronta] %u/%u  (S1:%u S2:%u S3:%u odesláno | čeká: %u)\n",
             nvsCount, (uint8_t)FLASH_MAX, nvs1Sent, nvs2Sent, nvs3Sent, nvsCount - minNvs);
        if (debugLevel >= 2 && nvsCount > minNvs) printQueueSummary(nvsLocalBuf, minNvs, nvsCount - minNvs);
    }

    uint8_t minSent = min({s1Sent, s2Sent, s3Sent});
    uint8_t cnt0 = 0, cnt1 = 0;
    for (uint16_t i = 0; i < bufferCount; i++) {
        if      (buffer[i].tier == 0) cnt0++;
        else if (buffer[i].tier == 1) cnt1++;
    }
    DLOG(1, "[RTC fronta] %u/%u  [%u×1m %u×10m]  (S1:%u S2:%u S3:%u | čeká: %u)\n",
         bufferCount, (uint8_t)BUFFER_MAX, cnt0, cnt1,
         s1Sent, s2Sent, s3Sent, bufferCount - minSent);
    if (debugLevel >= 2 && bufferCount > minSent) {
        printQueueSummary(buffer, minSent, bufferCount - minSent);
        DLOGLN(2, "");
    }

    auto sendServer = [&](uint8_t srv, const char* label, const char* url,
                          uint8_t& nSent, uint8_t& sent, uint8_t& fail, int16_t& lastCode) {
        while (nSent < nvsTotal || sent < bufferCount) {
            // Kdyby na celou dávku nestačila paměť, zkusit jen starší polovinu
            uint16_t nvsRows = nSent < nvsTotal ? nvsTotal - nSent : 0;
            uint16_t rows    = nvsRows + (bufferCount - sent);
            String   csv;
            for (;; rows /= 2) {
                if (rows == 0) { DLOG(1, "  [%s] málo paměti, neodesláno\n", label); return; }
                uint16_t n = min(rows, nvsRows);
                csv = String();
                if (csv.reserve(rows * 60)
                        && appendCsv(csv, nvsLocalBuf, nSent, nSent + n, srv, rssi)
                        && appendCsv(csv, buffer, sent, sent + (rows - n), srv, rssi)) break;
            }
            csv.trim();
            int code = httpPostCsv(label, url, csv, rows, fail, lastCode);
            if (code == 200) {
                uint16_t n = min(rows, nvsRows);
                nSent += n;
                sent  += rows - n;
            } else if (code == HTTP_STALE) {
                // Server má novější data, tenhle řádek už nikdy nepřijme → přeskočit, jinak by se fronta zasekla
                const Measurement& lost = nvsRows ? nvsLocalBuf[nSent] : buffer[sent];
                DLOG(1, "    Zahozeno: řádek %s\n", formatTimestamp(lost.timestamp).c_str());
#ifdef TEST_SUITE
                testRowSkipped(srv, lost.tier);
#endif
                if (nvsRows) nSent++; else sent++;
            } else return;   // jiná chyba → příští boot
        }
        DLOG(2, "  [%s] vše odesláno\n", label);
    };

    sendServer(1, "S1 T+RH+P",      serverUrl(1), nvs1Sent, s1Sent, s1Fail, s1LastCode);
    sendServer(2, "S2 ALS+UV+AH",  serverUrl(2), nvs2Sent, s2Sent, s2Fail, s2LastCode);
    sendServer(3, "S3 diagnostika", serverUrl(3), nvs3Sent, s3Sent, s3Fail, s3LastCode);

    if (s1Fail > 0 || s2Fail > 0 || s3Fail > 0)
        DLOG(1, "  Selhání: S1=%u×(%d) S2=%u×(%d) S3=%u×(%d)\n",
             s1Fail, s1LastCode, s2Fail, s2LastCode, s3Fail, s3LastCode);

    // Uvolnit záznamy vyřízené u všech tří serverů
    uint8_t compact = nvsTotal > 0 ? min({nvs1Sent, nvs2Sent, nvs3Sent}) : 0;
    if (compact > 0) {
        memmove(nvsLocalBuf, nvsLocalBuf + compact,
                (nvsCount - compact) * sizeof(Measurement));
        nvsCount -= compact;
        nvs1Sent -= compact; nvs2Sent -= compact; nvs3Sent -= compact;
        nvsFlush();
        DLOG(2, "  [NVS] Uvolněno %u hodinových záznamů, zbývá %u\n", compact, nvsCount);
    }
    compact = min({s1Sent, s2Sent, s3Sent});
    if (compact > 0) {
        memmove(buffer, buffer + compact, (bufferCount - compact) * sizeof(Measurement));
        bufferCount -= compact;
        s1Sent -= compact; s2Sent -= compact; s3Sent -= compact;
        DLOG(2, "  [RTC] Uvolněno %u slotů, zbývá %u\n", compact, bufferCount);
    }
}

// ----------------------------------------
// Vymazání bufferů — voláno z CLEAR_BUFFERS i z checkBootButton()

void clearAllBuffers() {
    bufferCount = 0;
    s1Sent = s2Sent = s3Sent = 0;
    nvs1Sent = nvs2Sent = nvs3Sent = 0;
    lastRunDuration = 0;
    nvsLoaded = true; nvsCount = 0;
    nvsFlush();       // zapíše cnt=0 do NVS
    nvsLoaded = false;
    Serial.println("[clearAllBuffers] RTC buffer + NVS smazány.");
}

// ----------------------------------------
// Boot tlačítko + NeoPixel

#if defined(HAS_BUTTON) && defined(HAS_NEOPIXEL)

static Adafruit_NeoPixel btnLed(1, PIN_LED, NEO_GRB + NEO_KHZ800);

// Barvy zón (SK6812 RGB): dvě stejné = svítí stále, různé = střídají se po BTN_ALT_MS
#define C_GREEN  { 0, 50,  0}
#define C_BLUE   { 0,  0, 50}
#define C_CYAN   { 0, 30, 30}
#define C_WHITE  {50, 50, 50}
#define C_RED    {50,  0,  0}
#define C_PINK   {50,  0, 50}
// Zóny podle délky stisku. Jiné pořadí = jen přehodit řádky (a opravit config.h a README, sekce 14)
struct BtnZone { BtnAction action; uint8_t color[2][3]; };
static const BtnZone BTN_ZONES[BTN_ZONE_COUNT + 2] = {
    {ACT_NONE,        {C_GREEN, C_GREEN}},  //  0: normální boot
    {ACT_TEST_MODE,   {C_PINK,  C_PINK }},  //  1: testovací režim
    {ACT_FULL_TEST,   {C_BLUE,  C_RED  }},  //  2: celý test
    {ACT_TRANSPORT,   {C_GREEN, C_WHITE}},  //  3: přenos ven
    {ACT_NONE,        {C_PINK,  C_CYAN }},  //  4: rezerva
    {ACT_NONE,        {C_RED,   C_WHITE}},  //  5: rezerva
    {ACT_NONE,        {C_BLUE,  C_GREEN}},  //  6: rezerva
    {ACT_WIFI,        {C_BLUE,  C_BLUE }},  //  7: reset WiFi
    {ACT_BUFFERS,     {C_CYAN,  C_CYAN }},  //  8: smaž buffery
    {ACT_FACTORY,     {C_WHITE, C_WHITE}},  //  9: factory bez WiFi
    {ACT_FACTORY_ALL, {C_RED,   C_RED  }},  // 10: factory úplný
    {ACT_NONE,        {C_GREEN, C_GREEN}},  // 11: přestřeleno, nic se nestane
};

// phase 0/1 = první/druhá barva zóny
static void btnLedSet(uint8_t zone, uint8_t phase) {
    const uint8_t* c = BTN_ZONES[zone].color[phase & 1];
    btnLed.setPixelColor(0, btnLed.Color(c[0], c[1], c[2]));
    btnLed.show();
}

static void btnLedOff() {
    btnLed.setPixelColor(0, 0);
    btnLed.show();
}

static uint8_t getButtonZone(unsigned long ms) {
    return (uint8_t)min(ms / BTN_ZONE_STEP_MS, (unsigned long)(BTN_ZONE_COUNT + 1));
}

// Celý test jen v testovacím režimu a s nabitou baterií. Jinak se nic nesmaže a boot pokračuje normálně
static bool fullTestAllowed() {
    bool on = useTestServers();
#ifndef TEST_MODE
    Preferences p;                        // po resetu ještě není testMode v RTC načtený
    p.begin("meteo", true);
    on = p.getBool("testmode", false);
    p.end();
#endif
    if (!on) {
        Serial.println("[Button] Celý test NESPUŠTĚN: stanice je v ostrém režimu, vymyšlená data by šla mezi ostrá.");
        Serial.println("         Nejdřív zapni testovací režim (růžová zóna).");
        ledSignal(255, 0, 255, 1000, 3);   // 3× dlouze růžově = zapni testovací režim
        return false;
    }
    float v = readBatVoltage();
    if (!(v > TEST_MIN_BATTERY_V)) {
        Serial.printf("[Button] Celý test NESPUŠTĚN: baterie má %.2f V, potřebuje víc než %.2f V.\n", v, TEST_MIN_BATTERY_V);
        ledSignal(255, 0, 0, 1000, 3);     // 3× dlouze červeně = nabij baterii
        return false;
    }
    return true;
}

void checkBootButton() {
    // VSENSOR musí být zapnuto před čtením tlačítka — pull-up IO5 je na VSENSOR railu
    pinMode(PIN_I2C_PWR, OUTPUT);
    digitalWrite(PIN_I2C_PWR, HIGH);
    delay(5);  // čas pro stabilizaci napájení

    pinMode(PIN_BTN, INPUT);
    if (digitalRead(PIN_BTN) == HIGH) return;  // tlačítko nestisknuto → přeskoč
    // (VSENSOR zůstane zapnutý — setup() ho stejně potřebuje pro I2C senzory)

    btnLed.begin();
    btnLed.setBrightness(40);
    btnLedSet(0, 0);  // zelená — tlačítko detekováno

    unsigned long pressStart = millis();
    uint8_t zone = 0, phase = 0;

    // Sleduj zónu dokud je tlačítko stisknuté
    while (digitalRead(PIN_BTN) == LOW) {
        unsigned long held = millis() - pressStart;
        uint8_t z  = getButtonZone(held);
        uint8_t ph = (held % BTN_ZONE_STEP_MS / BTN_ALT_MS) & 1;
        if (z != zone || ph != phase) { zone = z; phase = ph; btnLedSet(zone, phase); }
        delay(10);
    }

    // Krátký stisk nebo přestřeleno = žádná akce
    if (zone == 0 || zone > BTN_ZONE_COUNT) {
        btnLedOff();
        return;
    }

    // Potvrzovací fáze: BTN_CONFIRM_MS blikání, stisk = zrušení
    bool cancelled = false;
    bool blinkOn = true;
    phase = 0;
    btnLedSet(zone, phase);
    unsigned long lastBlink = millis();
    unsigned long confirmStart = millis();

    while (millis() - confirmStart < BTN_CONFIRM_MS) {
        if (digitalRead(PIN_BTN) == LOW) { cancelled = true; break; }
        if (millis() - lastBlink >= 250) {
            blinkOn = !blinkOn;
            if (blinkOn) btnLedSet(zone, ++phase);  // dvoubarevná zóna: bliká střídavě oběma barvami
            else         btnLedOff();
            lastBlink = millis();
        }
        delay(10);
    }

    btnLedOff();

    if (cancelled) {
        DLOGLN(1, "[Button] Akce zrušena.");
        while (digitalRead(PIN_BTN) == LOW) delay(10);  // čekej na uvolnění
        return;
    }

    // Rezervní zóny: zatím bez funkce → nic neměnit, nerestartovat, pokračovat v bootu
    BtnAction action = BTN_ZONES[zone].action;
    if (action == ACT_NONE) {
        DLOG(1, "[Button] Zóna %u zatím nemá funkci — nic se nemění.\n", zone);
        return;
    }
    if (action == ACT_FULL_TEST && !fullTestAllowed()) return;

    // Proveď akci
    switch (action) {
        case ACT_TEST_MODE: {
            // Stav číst z NVS — po resetu ještě není testMode v RTC načtený
            Preferences p;
            p.begin("meteo", false);
            bool on = !p.getBool("testmode", false);
            p.putBool("testmode", on);
            p.end();
            DLOG(1, "[Button] Testovací režim %s.\n", on ? "ZAPNUT" : "VYPNUT");
            btnLedSet(on ? zone : 0, 0);  // 2 s svítí: růžová = zapnuto, zelená = vypnuto
            delay(2000);
            btnLedOff();
            break;
        }
        case ACT_WIFI:
            DLOGLN(1, "[Button] Reset WiFi přihlašovacích údajů.");
            wifiConfigured = false;
            { WiFiManager wm; wm.resetSettings(); }
            break;
        case ACT_BUFFERS:
            DLOGLN(1, "[Button] Smazání RTC + NVS bufferů.");
            clearAllBuffers();
            break;
        case ACT_FACTORY:
            DLOGLN(1, "[Button] Factory reset bez WiFi (buffery + bootCount).");
            clearAllBuffers();
            bootCount = 0; lastNTPTime = 0;
            break;
        case ACT_FACTORY_ALL:
            DLOGLN(1, "[Button] Factory reset úplný (buffery + bootCount + WiFi).");
            clearAllBuffers();
            bootCount = 0; lastNTPTime = 0;
            wifiConfigured = false;
            { WiFiManager wm; wm.resetSettings(); }
            break;
        case ACT_FULL_TEST:
            DLOGLN(1, "[Button] Celý test: po restartu začne odpočet.");
            break;
        case ACT_TRANSPORT:
            DLOGLN(1, "[Button] Přenos ven: ostrý režim, buffery a počítadla smazány, WiFi zůstává.");
            clearAllBuffers();
            bootCount = 0; lastNTPTime = 0;
            break;
        case ACT_TRANSPORT_DONE:   // jen vnitřní stavy, v BTN_ZONES nejsou
        case ACT_TRANSPORT_CANCEL:
        case ACT_NONE:
            break;
    }

    // Ulož akci do NVS — přežije restart spolehlivě (RTC zápisy nemusí být flushed)
    // rtcMagic = 0 → powerLoss detekce → zaručený reset bootCount přes powerLoss blok
    {
        Preferences p;
        p.begin("meteo", false);
        p.putUChar("btnact", action);
        // factory reset a přenos ven → nuluj čítač výpadků
        if (action == ACT_FACTORY || action == ACT_FACTORY_ALL || action == ACT_TRANSPORT) p.putUChar("ploss", 0);
        // jen úplný reset a přenos ven → zpět na ostré servery
        if (action == ACT_FACTORY_ALL || action == ACT_TRANSPORT) p.putBool("testmode", false);
        p.end();
    }
    rtcMagic = 0;

    Serial.flush();
    delay(200);
    esp_restart();
}

// Blikne modře a zjistí, jestli uživatel drží tlačítko (TRANSPORT_CANCEL_MS bez přerušení = odvolat).
// Pull-up tlačítka je na VSENSOR, takže stav jde přečíst jen při zapnutém napájení LED
static bool transportBlink() {
    digitalWrite(PIN_I2C_PWR, HIGH);
    delay(5);
    btnLed.begin();
    btnLed.setBrightness(40);
    btnLed.setPixelColor(0, btnLed.Color(0, 0, 255));
    btnLed.show();
    delay(100);
    unsigned long t0 = millis();
    bool held = false;
    while (!held && digitalRead(PIN_BTN) == LOW) {   // při držení modrá svítí trvale
        held = millis() - t0 >= TRANSPORT_CANCEL_MS;
        delay(10);
    }
    btnLedOff();
    if (!held) digitalWrite(PIN_I2C_PWR, LOW);
    return held;
}

// Přenos ven: TRANSPORT_WAIT_SEC neměřit ani neodesílat, jen modře blikat. Pak restart do běžného provozu.
// Akce se v NVS přepíše až na konci, takže reset nebo odpojení baterie spustí čekání znovu od začátku.
// Tlačítko RESET čekání odvolat nemůže: ESP32-C3 ho nerozezná od připojení baterie (obojí je power-on)
void transportWait() {
    DLOG(1, "\n[Přenos ven] %u min bez měření a odesílání, modrá LED bliká.\n", (unsigned)(TRANSPORT_WAIT_SEC / 60));
    Wire.end();
    digitalWrite(PIN_I2C_PWR, LOW);
    Serial.flush();
    // Piny si v lehkém spánku nechají úroveň (stejně jako v testEndLoop)
    gpio_sleep_sel_dis((gpio_num_t)PIN_I2C_PWR);
    gpio_sleep_sel_dis((gpio_num_t)PIN_LED);
    gpio_sleep_sel_dis((gpio_num_t)TX);
    pinMode(PIN_BTN, INPUT);
    esp_sleep_enable_timer_wakeup(TRANSPORT_BLINK_SEC * 1000000ULL);
    bool cancelled = false;
    unsigned long t0 = millis();   // běží i během lehkého spánku
    while (millis() - t0 < TRANSPORT_WAIT_SEC * 1000UL) {
        cancelled = transportBlink();
        if (cancelled) break;
        esp_light_sleep_start();
    }
    Preferences p;
    p.begin("meteo", false);
    if (cancelled) p.putBool("testmode", true);   // stanice je nejspíš ještě doma → data jen na testovací servery
    p.putUChar("btnact", cancelled ? ACT_TRANSPORT_CANCEL : ACT_TRANSPORT_DONE);   // po restartu se nezapočítá výpadek napájení
    p.end();
    if (cancelled) {
        DLOGLN(1, "[Přenos ven] Odvoláno tlačítkem, testovací režim ZAPNUT.");
        btnLed.setPixelColor(0, btnLed.Color(255, 0, 255));
        btnLed.show();   // 2 s svítí růžová = testovací režim zapnut
        delay(2000);
        while (digitalRead(PIN_BTN) == LOW) delay(10);   // po restartu by držené tlačítko otevřelo menu
        btnLedOff();
        delay(50);
    }
    rtcMagic = 0;                               // po restartu znovu načíst stav z NVS
    if (!cancelled) DLOGLN(1, "[Přenos ven] Konec čekání, začíná běžný provoz.");
    Serial.flush();
    esp_restart();
}

#endif  // HAS_BUTTON && HAS_NEOPIXEL

// ----------------------------------------
// Signalizace a konec testů

#ifdef TEST_SUITE
// Blikne LED count× dané barvy. LED i čidla mají společné napájení, zapne se jen na dobu blikání
void ledSignal(uint8_t r, uint8_t g, uint8_t b, uint16_t ms, uint8_t count) {
#ifdef HAS_NEOPIXEL
    pinMode(PIN_I2C_PWR, OUTPUT);
    digitalWrite(PIN_I2C_PWR, HIGH);
    delay(5);
    btnLed.begin();
    btnLed.setBrightness(40);
    for (uint8_t i = 0; i < count; i++) {
        if (i) delay(ms / 2);
        btnLed.setPixelColor(0, btnLed.Color(r, g, b));
        btnLed.show();
        delay(ms);
        btnLedOff();
    }
    digitalWrite(PIN_I2C_PWR, LOW);
#endif
}

// Konec testů: stanice neměří ani neodesílá, jen bliká (zelená = vše prošlo, červená = chyba) až do resetu.
// Mezi bliknutími lehký spánek. Hluboký by po každém probuzení vypsal hlášku ROM za tabulku.
void testEndLoop(bool ok) {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    Wire.end();
    Serial.flush();
#ifdef HAS_NEOPIXEL
    // Piny si ve spánku nechají úroveň: jinak by se mohla rozsvítit LED nebo přijít nesmysly do záznamu
    gpio_sleep_sel_dis((gpio_num_t)PIN_I2C_PWR);
    gpio_sleep_sel_dis((gpio_num_t)PIN_LED);
    gpio_sleep_sel_dis((gpio_num_t)TX);
    esp_sleep_enable_timer_wakeup(TEST_END_BLINK_SEC * 1000000ULL);
    for (;;) {
        ledSignal(ok ? 0 : 255, ok ? 255 : 0, 0, 100, 1);
        esp_light_sleep_start();
    }
#else
    digitalWrite(PIN_I2C_PWR, LOW);
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    esp_deep_sleep_start();   // bez LED: spát až do resetu
#endif
}
#endif

// ----------------------------------------
// Zapnutí a uspání desky

void startSerial() {
    Serial.setTxBufferSize(SERIAL_TX_BUF);   // musí být před begin()
    Serial.begin(SERIAL_BAUD);
#if ARDUINO_USB_CDC_ON_BOOT
    delay(100);  // čas pro USB CDC enumeraci (přes převodník CH9102F není potřeba)
#endif
    debugLevel = Serial ? DEBUG_LEVEL : 0;
}

// Čidla mají spínané napájení (PIN_I2C_PWR), po zapnutí potřebují chvíli na rozběh
void sensorsPowerOn() {
    pinMode(PIN_I2C_PWR, OUTPUT);
    digitalWrite(PIN_I2C_PWR, HIGH);
    delay(SENSOR_POWER_UP_MS);
    Wire.begin(PIN_SDA, PIN_SCL);
}

// Hluboký spánek. Nevrací se: po probuzení běží program znovu od setup()
void sleepFor(uint64_t us) {
    if (debugLevel > 0) Serial.flush();   // poslední řádky, spánek by je uřízl
    esp_sleep_enable_timer_wakeup(us);
    esp_deep_sleep_start();
}

// ----------------------------------------
// setup / loop

void setup() {
    unsigned long startMs = millis();

    WiFi.mode(WIFI_OFF);   // WiFi se zapne až po změření baterie a teplot
    pinMode(PIN_ADC, INPUT);
    startSerial();

#if defined(HAS_BUTTON) && defined(HAS_NEOPIXEL)
    checkBootButton();
#endif

#ifdef CLEAR_BUFFERS
    clearAllBuffers();
#endif
#ifdef TEST_SUITE
    if (testPlanInit()) {
        if (testPlan & PLAN_QUICK) testAllStart();
        startMs = millis();   // odpočet a testy nepočítat do délky cyklu
    }
#endif
#ifdef TEST_ADJSENT
    Serial.println("\n[TEST_ADJSENT] Spouštím testy adjSent...");
    testAdjSent();
#endif
#ifdef TEST_RUNDURATION
    Serial.println("\n[TEST_RUNDURATION] Spouštím testy runDuration encoding...");
    testRunDuration();
#endif
#ifdef TEST_POWERSAVE
    Serial.println("\n[TEST_POWERSAVE] Spouštím testy NTP intervalu a limitu na síť...");
    testPowerSave();
#endif

    sensorsPowerOn();

    // detekce výpadku napájení
    bool    powerLoss = (rtcMagic != RTC_MAGIC);
    uint8_t btnAction = 0;   // != 0 pokud byl restart vyvolán tlačítkem (BtnAction)
    if (powerLoss) {
        rtcMagic      = RTC_MAGIC;
        bufferCount   = 0;
        bootCount     = 0;
        lastNTPTime   = 0;
        ntpSkipBoots  = 0;
        sendLevel     = 0;
        batFilt       = 0.f;
        measSinceSend = 0;
        s1Sent = s2Sent = s3Sent = 0;
        s1Fail = s2Fail = s3Fail = 0;
        s1LastCode = s2LastCode = s3LastCode = 0;
        nvs1Sent = nvs2Sent = nvs3Sent = 0;
        wifiConfigured  = true;  // předpokládáme uložené WiFi credentials z NVS
        wifiChannel     = 0;     // kanál neznámý → první připojení běžné
        lastRunDuration = 0;
        Preferences p;
        p.begin("meteo", false);
        nvsCount  = p.getUChar("cnt",    0);
        testMode  = p.getBool("testmode", false);
        btnAction = p.getUChar("btnact", 0);
#if defined(HAS_BUTTON) && defined(HAS_NEOPIXEL)
        if (btnAction == ACT_TRANSPORT) {
            p.end();
            transportWait();   // nevrací se, končí restartem
        }
#endif
        if (btnAction != 0) {
            p.remove("btnact");
            powerLossCnt = p.getUChar("ploss", 0);  // neinkrementuj — nebyl výpadek
            if (btnAction == ACT_WIFI || btnAction == ACT_FACTORY_ALL) wifiConfigured = false;
        } else {
            powerLossCnt = p.getUChar("ploss", 0);
            if (powerLossCnt < 255) powerLossCnt++;
            p.putUChar("ploss", powerLossCnt);
        }
        p.end();
    }

    bootCount++;
    setenv("TZ", TIMEZONE, 1);
    tzset();

    // záhlaví
    auto resetStr = [] {
        switch (esp_reset_reason()) {
            case ESP_RST_POWERON:   return "power-on";
            case ESP_RST_DEEPSLEEP: return "sleep";
            case ESP_RST_SW:        return "restart";
            case ESP_RST_EXT:       return "ext. reset";
            case ESP_RST_BROWNOUT:  return "BROWNOUT (!)";
            case ESP_RST_PANIC:     return "PANIC (!)";
            case ESP_RST_INT_WDT:   return "WDT-INT (!)";
            case ESP_RST_TASK_WDT:  return "WDT-TASK (!)";
            case ESP_RST_WDT:       return "WDT (!)";
            default:                return "?";
        }
    };
    DLOGLN(1, "");
    DLOGLN(1, "╔══════════════════════════════════════╗");
    if (useTestServers())
        DLOGLN(1, "║  Meteo Mini [EXPERIMENT+TEST]        ║");
    else
        DLOGLN(1, "║  Meteo Mini [EXPERIMENT]             ║");
    DLOG(1,   "║  Boot #%-5lu  Reset: %-14s ║\n", (unsigned long)bootCount, resetStr());
    DLOG(1,   "║  RTC: %3u/%-3u   NVS: %3u/%-3u          ║\n",
         bufferCount, (uint8_t)BUFFER_MAX, nvsCount, (uint8_t)FLASH_MAX);
    if (lastNTPTime > 0)
        DLOG(1, "║  Čas:  %-29s ║\n", formatTimestamp(getCurrentTimestamp()).c_str());
    else
        DLOGLN(1, "║  Čas:  nesynchronizováno             ║");
    if (powerLoss && btnAction == 0)
        DLOGLN(1, "║  [!] VÝPADEK NAPÁJENÍ — RTC resetován ║");
    if (btnAction != 0) {
        static const char* const BTN_NAMES[] =
            {"", "přepnutí test. režimu", "reset WiFi", "smazání bufferů",
             "factory bez WiFi", "factory úplný", "celý test", "přenos ven", "přenos ven (konec)",
             "přenos ven (odvolán)"};
        DLOG(1, "║  [Button] %-26s ║\n", btnAction <= ACT_TRANSPORT_CANCEL ? BTN_NAMES[btnAction] : "?");
    }
    DLOGLN(1, "╚══════════════════════════════════════╝");

    // konfigurace
    if (debugLevel >= 2) {
        if (useTestServers())
            DLOGLN(2, "\n[Konfigurace] TESTOVACÍ servery");
        else
            DLOGLN(2, "\n[Konfigurace] ostrá data");
        auto host = [](const char* url) -> String {
            String s(url); int a = s.indexOf("//") + 2, b = s.indexOf("/", a);
            return (b > a) ? s.substring(a, b) : s.substring(a);
        };
        DLOG(2, "  S1 → %s\n", host(serverUrl(1)).c_str());
        DLOG(2, "  S2 → %s\n", host(serverUrl(2)).c_str());
        DLOG(2, "  S3 → %s\n", host(serverUrl(3)).c_str());
    }

    // měření — baterie a teploty první, dokud je WiFi vypnutá
    DLOGLN(2, "\n[Měření]");
    bool shtOK = sht4.begin();
    Measurement m = {};
    m.tier          = 0;
    m.powerLossCnt  = powerLossCnt;     // počet výpadků napájení z NVS
    m.runDuration   = lastRunDuration;  // délka předchozího cyklu (0 při prvním bootu)
    m.temperature   = -100.0f;
    m.pcbTemp       = -100.0f;
    m.relHumidity   = m.pressure = m.absHumidity = m.als = m.uvs = -1.0f;
    m.batVoltage    = readBatVoltage();
#ifdef TEST_SUITE
    boardSimBegin(m.batVoltage);
#endif
    m.pcbTemp       = temperatureRead() + PCB_TEMP_OFFSET;
    DLOG(2, "  ESP32 PCB: %.1f°C\n", m.pcbTemp);
    m.timestamp     = getCurrentTimestamp();
    if (shtOK) readSHT40(m);

    // četnost odesílání podle baterie
    uint8_t sendEvery = SEND_LEVELS[updateSendLevel(m.batVoltage)].sendEvery;
    bool    wantSend  = decideSend(sendEvery);
#ifdef TEST_SUITE
    simCheckDecision(wantSend);
#endif
    if (wantSend) startWiFi();   // připojuje se na pozadí, zatím se měří tlak a světlo

    bool bmeOK = bme.begin(BME280_ADDR);
    bool ltrOK = ltr.begin();
    if (bmeOK) readBME280(m);
    if (ltrOK) readLTR390(m);
    DLOG(2, "  Senzory: SHT40:%s  BME280:%s  LTR390:%s\n",
         shtOK ? "OK" : "CHYBA", bmeOK ? "OK" : "CHYBA", ltrOK ? "OK" : "CHYBA");
    if (!shtOK || !bmeOK || !ltrOK)
        DLOG(1, "  [!] Senzor nedostupný: %s%s%s\n",
             shtOK ? "" : "SHT40 ", bmeOK ? "" : "BME280 ", ltrOK ? "" : "LTR390");
    unsigned long tMeas = millis();

    // WiFi + NTP před uložením do bufferu, aby timestamp byl platný
    DLOGLN(2, "\n[WiFi]");
    //WiFiManager wm; wm.resetSettings();
    //wifiConfigured = false;

    bool wifiConnected = false;
    if (wantSend) wifiConnected = connectWiFi();
    else DLOG(1, "  Vypnutá — odeslání za %u měření, data čekají v bufferu\n", sendEvery - measSinceSend);
    int rssi = 0;
    if (wifiConnected) {
        rssi = WiFi.RSSI();
        DLOG(1, "  %s  RSSI:%d  IP:%s\n",
             WiFi.SSID().c_str(), rssi, WiFi.localIP().toString().c_str());
        // NTP jen 1× za NTP_SYNC_INTERVAL_SEC; po neúspěchu až po NTP_RETRY_BOOTS připojeních
        if (lastNTPTime > 0 && ntpSkipBoots > 0) ntpSkipBoots--;
        else if (ntpSyncDue()) {
            DLOGLN(2, "\n[NTP]");
            syncNTP();
        }
        // Opravit timestamp měření pokud při měření nebyl znám (lastNTPTime==0)
        if (m.timestamp == 0 && lastNTPTime > 0)
            m.timestamp = lastNTPTime;
    } else if (wantSend) {
        DLOG(1, "  Offline — RTC: %u/%u  NVS: %u/%u\n",
             bufferCount, (uint8_t)BUFFER_MAX, nvsCount, (uint8_t)FLASH_MAX);
    }

    unsigned long tNet = millis();

    // buffer — timestamp==0 zahazujeme (WiFi selhala, NTP nikdy neprovedl)
    DLOGLN(2, "\n[Buffer]");
    // Validace fyzikálně smysluplných hodnot
    bool invalidT  = (m.temperature  < -60.f || m.temperature  > 85.f);
    bool invalidRH = (m.relHumidity  > 105.f);
    if (invalidT)  DLOG(1, "  [!] Teplota mimo rozsah (%.1f°C) — ukládám jako nedostupnou\n", m.temperature);
    if (invalidRH) DLOG(1, "  [!] Vlhkost mimo rozsah (%.1f%%) — ukládám jako nedostupnou\n", m.relHumidity);
    if (invalidT)  { m.temperature = -100.f; m.relHumidity = -1.f; m.absHumidity = -1.f; }
    if (invalidRH) { m.relHumidity = -1.f; m.absHumidity = -1.f; }

    if (m.timestamp == 0) {
        DLOGLN(1, "  [!] Měření zahozeno — žádný čas (WiFi nedostupná při prvním bootu)");
    } else {
        if (bufferCount < BUFFER_MAX) {
            buffer[bufferCount++] = m;
            tieredCompact();
        } else {
            DLOGLN(1, "  [!] RTC buffer overflow – záznam zahazuji");
        }
    }

    if (debugLevel >= 2) {
        uint8_t cnt0 = 0, cnt1 = 0;
        for (uint16_t i = 0; i < bufferCount; i++) {
            if      (buffer[i].tier == 0) cnt0++;
            else if (buffer[i].tier == 1) cnt1++;
        }
        DLOG(2, "  RTC: %u/%u  [%u×1m  %u×10m]\n",
             bufferCount, (uint8_t)BUFFER_MAX, cnt0, cnt1);
        DLOG(2, "  NVS: %u/%u  (hodinové průměry)\n", nvsCount, (uint8_t)FLASH_MAX);
        DLOG(2, "  Sent RTC: S1:%u S2:%u S3:%u\n", s1Sent, s2Sent, s3Sent);
        DLOG(2, "  Sent NVS: S1:%u S2:%u S3:%u\n", nvs1Sent, nvs2Sent, nvs3Sent);
    }

    // odesílání
#ifdef TEST_SUITE
    uint16_t simRowsWaiting = bufferCount;
    outBeforeSend(wantSend, wifiConnected);
    testAllSend(wifiConnected);
#endif
    if (wifiConnected) {
        DLOGLN(1, "\n[Odesílání]");
#ifdef TEST_SEND
        sendTest();
#else
        bool withNvs = true;
#ifdef TEST_SUITE
        withNvs = !boardSimSkipNvs();   // při simulaci baterie posílat jen simulovaná data
#endif
        sendBuffered(rssi, withNvs);    // všechno čekající najednou, od nejstaršího
#endif 
    }
    unsigned long tSent = millis();
    if (wantSend) {
        netClient.stop();
        WiFi.disconnect(true);
    }

#ifdef TEST_SUITE
    testAllFinish();
#endif
    uint32_t periodMs = SLEEP_SEC * 1000UL, minSleepMs = SLEEP_MIN_SEC * 1000UL;
#ifdef TEST_SUITE
    if (boardSimFast()) { periodMs = SIM_PERIOD_SEC * 1000UL; minSleepMs = SIM_MIN_SLEEP_MS; }
    simCheckSent(wantSend, wifiConnected, simRowsWaiting);
    outAfterSend(wifiConnected);
    if (testReport()) testEndLoop(repBad == 0);   // po posledním testu tabulka a konec, dál jen reset
#endif

    // spánek
    digitalWrite(PIN_I2C_PWR, LOW);
    if (debugLevel > 0) Serial.flush();   // dopsat výpis z bufferu ještě do změřeného času
    unsigned long elapsedMs = millis() - startMs;
    {   // nelineární encoding: 0–150 = 0.0–15.0 s (0.1 s kroky), 151–255 = 16–120 s (1 s kroky)
        uint32_t tenths = elapsedMs / 100UL;
        lastRunDuration = (tenths <= 150)
            ? (uint8_t)tenths
            : (uint8_t)min(135UL + elapsedMs / 1000UL, 255UL);
    }
    uint64_t sleepUs = (periodMs > elapsedMs + BOOT_OVERHEAD_MS)
                       ? ((uint64_t)(periodMs - elapsedMs - BOOT_OVERHEAD_MS)) * 1000ULL
                       : (uint64_t)minSleepMs * 1000ULL;
#ifdef TEST_SUITE
    if (boardSimFast()) sleepUs = max(sleepUs, (uint64_t)minSleepMs * 1000ULL);   // i když běh skončí těsně před koncem periody
#endif
    DLOG(1, "\n[Časy] měření %lu ms | čekání na síť %lu ms | odeslání %lu ms | vypnutí WiFi %lu ms\n",
         tMeas - startMs, tNet - tMeas, tSent - tNet, millis() - tSent);
    DLOG(1, "\n[Spánek] běh:%lu ms → spánek:%llu ms\n\n", elapsedMs, sleepUs / 1000ULL);
    sleepFor(sleepUs);
}

void loop() {}   // prázdná schválně, každý cyklus proběhne v setup() a skončí spánkem
