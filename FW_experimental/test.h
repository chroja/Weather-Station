#pragma once

// Celý test (rychlé kontroly → výpadek WiFi → simulace baterie, asi 30 minut) se spouští:
//   a) tlačítkem, zóna „celý test“ (viz README, sekce 14) — funguje v běžném firmwaru s vypnutými přepínači, nebo
//   b) sám po nahrání nebo resetu, když jsou zapnuté přepínače níže. Zapnout jde i jen některé.
// Na konci se vypíše jedna tabulka výsledků v Markdownu, stanice se zastaví a bliká LED až do resetu.

// Rychlé kontroly, jen jednou po nahrání nebo resetu (ne po každém probuzení).
// PŘED COMMITEM A OSTRÝM PROVOZEM ZAKOMENTUJ:
//#define TEST_ALL

// Perioda měření během obou simulací místo SLEEP_SEC: 1 min testu = 10 min ostrého běhu.
// Když běh trvá déle (čekání na WiFi při výpadku), začne další hned po nejkratším spánku.
#define SIM_PERIOD_SEC    6
#define SIM_MIN_SLEEP_MS  1000

// Simulace vybíjení a nabíjení baterie na desce, jen v testovacím režimu. Trvá asi SIM_PERIOD_SEC × 200.
// Projde všechny úrovně SEND_LEVELS dolů a zpět, skutečně měří, spí i odesílá, jen napětí je vymyšlené.
// PŘED COMMITEM A OSTRÝM PROVOZEM ZAKOMENTUJ:
//#define TEST_BATTERY_SIM
#define SIM_SENDS         2   // kolik odeslání proběhne na každé úrovni

// Výpadek WiFi s plně nabitou baterií, jen v testovacím režimu, asi 10 minut. Stanice se při „výpadku“
// připojuje k síti, která neexistuje; router ani uložené nastavení WiFi se nemění.
// Když je zapnutý i TEST_BATTERY_SIM, proběhne nejdřív výpadek a hned po něm simulace baterie.
// PŘED COMMITEM A OSTRÝM PROVOZEM ZAKOMENTUJ:
//#define TEST_WIFI_OUTAGE
#define OUT_ONLINE        2   // měření s funkční WiFi před výpadkem a po něm
#define OUT_SHORT        10   // krátký výpadek: počet měření, vše zůstane po minutách
#define OUT_LONG         75   // dlouhý výpadek: počet měření, dojde na průměry i hodinový záznam (od 72)
#define OUT_TIER0        12   // v dlouhém výpadku místo TIER0_MAX, aby se nečekalo hodiny
#define OUT_TIER1         7   // v dlouhém výpadku místo TIER1_MAX
#define OUT_REAL_WAIT     3   // tolik prvních měření krátkého výpadku čeká na WiFi stejně dlouho jako ostrý běh
#define OUT_QUICK_WAIT_MS 2000   // ostatní měření při výpadku čekají na WiFi jen takhle dlouho
// Se skutečnými limity bufferu: OUT_LONG 500, OUT_TIER0 70, OUT_TIER1 42 → test trvá asi 52 min

// Jednotlivé testy — odkomentuj pro spuštění, po použití zakomentuj (běží po každém probuzení)
//#define TEST_SEND           // diagnostika: odeslat pevný CSV řádek místo bufferu
//#define TEST_ADJSENT        // jednotkový test: ověří opravu adjSent po tieredCompact/flashAppend
//#define TEST_RUNDURATION    // jednotkový test: ověří nelineární encoding runDuration
//#define TEST_POWERSAVE      // jednotkový test: interval NTP, limit na síť, četnost odesílání, UV (bez WiFi)

// ----------------------------------------

#if defined(TEST_ALL) || defined(TEST_BATTERY_SIM) || defined(TEST_WIFI_OUTAGE)
#define TEST_AUTOSTART   // testy se spustí samy po nahrání nebo resetu
#pragma message("Testy v test.h jsou zapnute - pred commitem a ostrym provozem je zakomentuj")
#endif
#if defined(TEST_AUTOSTART) || (defined(HAS_BUTTON) && defined(HAS_NEOPIXEL))
#define TEST_SUITE       // celý test je součástí firmwaru
#endif

#ifdef TEST_SUITE
#define TEST_END_BLINK_SEC   3   // po skončení testů blikne LED každé 3 s
#define TEST_START_WAIT_SEC 30   // odpočet před prvním testem, aby se stihl spustit záznam sériovky

enum { PLAN_QUICK = 1, PLAN_BATTERY = 2, PLAN_OUTAGE = 4, PLAN_ALL = 7 };
enum { SIM_NEW = 0, SIM_WAIT, SIM_RUN, SIM_DONE };
// Stav testů musí přežít deep sleep. Po resetu i po pádu je nulový, takže se nic nespustí omylem znovu
RTC_DATA_ATTR uint8_t testPlan  = 0;         // které testy běží (PLAN_*), 0 = běžný provoz
RTC_DATA_ATTR bool    testByButton = false;
RTC_DATA_ATTR uint8_t simState = SIM_NEW;    // simulace baterie
RTC_DATA_ATTR uint8_t outState = SIM_NEW;    // výpadek WiFi

// Volá se na začátku bootu. Vrací true, když testy právě začínají (po odpočtu)
bool testPlanInit() {
    esp_reset_reason_t r = esp_reset_reason();
    if (r == ESP_RST_SW) {
        // tlačítko uložilo akci a restartovalo desku; samotnou akci smaže až setup()
        Preferences p;
        p.begin("meteo", true);
        testByButton = p.getUChar("btnact", 0) == ACT_FULL_TEST;
        p.end();
        if (testByButton) testPlan = PLAN_ALL;
    }
#ifdef TEST_AUTOSTART
    else if (r == ESP_RST_POWERON || r == ESP_RST_EXT || r == ESP_RST_UNKNOWN) {
#ifdef TEST_ALL
        testPlan |= PLAN_QUICK;
#endif
#ifdef TEST_BATTERY_SIM
        testPlan |= PLAN_BATTERY;
#endif
#ifdef TEST_WIFI_OUTAGE
        testPlan |= PLAN_OUTAGE;
#endif
    }
    if (testPlan == 0 && r != ESP_RST_DEEPSLEEP)
        Serial.println("\n[TEST] Neběží: restart po pádu nebo tlačítkem. Znovu ho spustí reset desky.");
#endif
    if (testPlan == 0 || r == ESP_RST_DEEPSLEEP) return false;

    simState = (testPlan & PLAN_BATTERY) ? SIM_WAIT : SIM_DONE;
    outState = (testPlan & PLAN_OUTAGE)  ? SIM_WAIT : SIM_DONE;
    Serial.println("\n════════ ODPOČET PŘED TESTY ════════");
    for (int i = TEST_START_WAIT_SEC; i > 0; i--) {
        if (i % 5 == 0 || i < 5) Serial.printf("  Testy začnou za %d s...\n", i);
        delay(1000);
    }
    return true;
}
#endif

// Součet přes všechny testy (pro souhrn TEST_ALL)
static uint16_t testsRun = 0, testsFailed = 0;

// Vypíše výsledek jednoho testu a přičte ho do souhrnu
__attribute__((unused)) static void testResult(uint8_t fails, uint8_t total) {
    Serial.printf("  → Výsledek: %s (%u/%u testů OK)\n\n",
                  fails == 0 ? "VSE PROSEL" : "CHYBY!", total - fails, total);
    testsRun    += total;
    testsFailed += fails;
}

// ----------------------------------------

#if defined(TEST_SEND) || defined(TEST_SUITE)
extern int httpPostCsv(const char*, const char*, const String&, uint16_t, uint8_t&, int16_t&);

// Pošle jeden pevný řádek se starým datem na server 1. Vrací true, když server odpověděl, jak má:
// 200, nebo 400 kvůli starému datu (spojení i formát jsou v pořádku, server už má novější data)
bool sendTest() {
    uint8_t fail = 0; int16_t last = 0;   // vlastní počítadla, ať test nemění statistiky selhání
    int code = httpPostCsv("TEST_SEND", serverUrl(1),
                           "2026-03-01 16:30:00;23.17;54.43;1004.07;4.084;-44", 1, fail, last);
    if (code == HTTP_STALE) Serial.println("  Server odmítl jen staré datum testovacího řádku, spojení funguje.");
    return code == 200 || code == HTTP_STALE;
}
#endif

// ----------------------------------------

// Záznamy testů mají v NVS vlastní místo, skutečné hodinové průměry se nepřepisují
#define TEST_NVS_SPACE "simvypadek"

// unit testy adjSent
#if defined(TEST_ADJSENT) || defined(TEST_SUITE)
static bool adjSentNvs = false;   // test běží → do NVS se píše do vlastního místa, neodeslaná data zůstanou

void testAdjSent() {
    uint8_t fails = 0;
    adjSentNvs = true;

    // test1: doCompact — s*Sent za kompakcí → posunout zpět
    // 70 tier0, S1+S3 odeslaly 69, S2 nic → bc=61, s1=60, s2=0, s3=60
    bufferCount = 70;
    for (uint8_t i = 0; i < 70; i++) {
        buffer[i] = {}; buffer[i].tier = 0;
        buffer[i].timestamp = 1700000000UL + i * 60;
    }
    s1Sent = 69; s2Sent = 0; s3Sent = 69;
    tieredCompact();
    if (bufferCount != 61 || s1Sent != 60 || s2Sent != 0 || s3Sent != 60) {
        Serial.printf("  [FAIL] test1: bc=%u s1=%u s2=%u s3=%u  (exp 61/60/0/60)\n",
                      bufferCount, s1Sent, s2Sent, s3Sent);
        fails++;
    } else { Serial.println("  [PASS] test1: doCompact — posun zpět"); }

    // test2: doCompact — s*Sent uvnitř kompakcí → zarovnat na startIdx
    // 70 tier0, S1 odeslal 5, S3 vše, S2 nic → s1=0, s2=0, s3=60
    bufferCount = 70;
    for (uint8_t i = 0; i < 70; i++) {
        buffer[i] = {}; buffer[i].tier = 0;
        buffer[i].timestamp = 1700000000UL + i * 60;
    }
    s1Sent = 5; s2Sent = 0; s3Sent = 69;
    tieredCompact();
    if (bufferCount != 61 || s1Sent != 0 || s2Sent != 0 || s3Sent != 60) {
        Serial.printf("  [FAIL] test2: bc=%u s1=%u s2=%u s3=%u  (exp 61/0/0/60)\n",
                      bufferCount, s1Sent, s2Sent, s3Sent);
        fails++;
    } else { Serial.println("  [PASS] test2: doCompact — zarovnání uvnitř"); }

    // test3: flashAppend — s*Sent >= 6 → posunout zpět
    // 42 tier1, S1+S3 odeslaly 40, S2 nic → bc=36, s1=34, s2=0, s3=34
    bufferCount = 42;
    for (uint8_t i = 0; i < 42; i++) {
        buffer[i] = {}; buffer[i].tier = 1;
        buffer[i].timestamp = 1700000000UL + i * 600;
    }
    s1Sent = 40; s2Sent = 0; s3Sent = 40;
    nvsLoaded = true; nvsCount = 0;  // lazy load přeskočit, NVS zapíše 1 testovací záznam
    tieredCompact();
    if (bufferCount != 36 || s1Sent != 34 || s2Sent != 0 || s3Sent != 34) {
        Serial.printf("  [FAIL] test3: bc=%u s1=%u s2=%u s3=%u  (exp 36/34/0/34)\n",
                      bufferCount, s1Sent, s2Sent, s3Sent);
        fails++;
    } else { Serial.println("  [PASS] test3: flashAppend — posun zpět"); }

    // test4: flashAppend — s*Sent < 6 → zarovnat na 0
    // 42 tier1, S1 odeslal 3, S2 nic, S3 vše → s1=0, s2=0, s3=34
    bufferCount = 42;
    for (uint8_t i = 0; i < 42; i++) {
        buffer[i] = {}; buffer[i].tier = 1;
        buffer[i].timestamp = 1700000000UL + i * 600;
    }
    s1Sent = 3; s2Sent = 0; s3Sent = 40;
    nvsLoaded = true; nvsCount = 0;
    tieredCompact();
    if (bufferCount != 36 || s1Sent != 0 || s2Sent != 0 || s3Sent != 34) {
        Serial.printf("  [FAIL] test4: bc=%u s1=%u s2=%u s3=%u  (exp 36/0/0/34)\n",
                      bufferCount, s1Sent, s2Sent, s3Sent);
        fails++;
    } else { Serial.println("  [PASS] test4: flashAppend — zarovnání pod 6"); }

    testResult(fails, 4);

    // Reset pro normální provoz — smazat testovací záznamy
    bufferCount = 0; s1Sent = s2Sent = s3Sent = 0;
    nvs1Sent = nvs2Sent = nvs3Sent = 0;
    Preferences p;
    p.begin(TEST_NVS_SPACE, false);
    p.clear();
    p.end();
    adjSentNvs = false;
    p.begin("meteo", true);
    nvsCount = p.getUChar("cnt", 0);   // zpět skutečná fronta
    p.end();
    nvsLoaded = false;
}
#endif

// ----------------------------------------

// unit test: nelineární encoding runDuration
#if defined(TEST_RUNDURATION) || defined(TEST_SUITE)
void testRunDuration() {
    uint8_t fails = 0;

    // pomocná lambda: encode ms → uint8_t (kopie produkční logiky)
    auto enc = [](unsigned long ms) -> uint8_t {
        uint32_t tenths = ms / 100UL;
        return (tenths <= 150)
            ? (uint8_t)tenths
            : (uint8_t)min(135UL + ms / 1000UL, 255UL);
    };
    // pomocná lambda: decode uint8_t → float sekund
    auto dec = [](uint8_t v) -> float {
        return (v <= 150) ? v / 10.0f : (float)(v - 135);
    };

    struct { unsigned long ms; float expS; const char* label; } cases[] = {
        {     0,   0.0f, "0 ms"},
        {   100,   0.1f, "100 ms"},
        {  3700,   3.7f, "3.7 s"},
        { 15000,  15.0f, "15.0 s (hranice)"},
        { 16000,  16.0f, "16 s"},
        { 41000,  41.0f, "41 s (worst case)"},
        {120000, 120.0f, "120 s (max)"},
        {180000, 120.0f, "180 s → clamp na 120 s"},
    };

    for (auto& c : cases) {
        uint8_t v = enc(c.ms);
        float got = dec(v);
        if (fabsf(got - c.expS) > 0.05f) {
            Serial.printf("  [FAIL] %s: enc=%u dec=%.1f exp=%.1f\n",
                          c.label, v, got, c.expS);
            fails++;
        } else {
            Serial.printf("  [PASS] %s: %.1f s\n", c.label, got);
        }
    }
    testResult(fails, sizeof(cases) / sizeof(cases[0]));
}
#endif

// ----------------------------------------

// unit test: interval NTP, limit na síť, četnost odesílání podle baterie, UV podle světla.
// Nic neposílá. Maže RTC buffer; na konci nastaví čas jako neznámý → sync při dalším připojení.
#if defined(TEST_POWERSAVE) || defined(TEST_SUITE)
#include <sys/time.h>
extern bool     ntpSyncDue();
extern uint32_t netTimeLeftMs();
extern void     netBudgetStart();
extern uint32_t getCurrentTimestamp();
extern uint8_t  updateSendLevel(float v);
extern bool     decideSend(uint8_t sendEvery);
extern bool     uvSkipByAls(float als);
extern int      httpPostCsv(const char*, const char*, const String&, uint16_t, uint8_t&, int16_t&);

void testPowerSave() {
    uint8_t fails = 0, total = 0;
    auto check = [&](bool ok, const char* label) {
        Serial.printf("  [%s] %s\n", ok ? "PASS" : "FAIL", label);
        total++; if (!ok) fails++;
    };
    auto setClock = [](uint32_t t) { struct timeval tv = {(time_t)t, 0}; settimeofday(&tv, nullptr); };
    const uint32_t T = 1800000000UL;

    lastNTPTime = 0;
    setClock(T);
    check(getCurrentTimestamp() == 0 && ntpSyncDue(), "bez syncu: čas neznámý, sync potřeba");
    lastNTPTime = T;
    check(getCurrentTimestamp() - T <= 1 && !ntpSyncDue(), "hned po syncu: sync není potřeba");
    setClock(T + NTP_SYNC_INTERVAL_SEC - 10);
    check(!ntpSyncDue(), "těsně před koncem intervalu: sync není potřeba");
    setClock(T + NTP_SYNC_INTERVAL_SEC);
    check(ntpSyncDue(), "po uplynutí intervalu: sync potřeba");
    setClock(T - 100);
    check(ntpSyncDue(), "skok času zpět: sync potřeba");

    // limit ještě neběží (= vyčerpán) → POST se nesmí spustit
    uint8_t fail = 0; int16_t last = 0;
    int code = httpPostCsv("TEST", "https://localhost", "x", 1, fail, last);
    check(code == HTTP_BUDGET && last == HTTP_BUDGET && fail == 1, "vyčerpaný limit: POST se nespustí, počítá se jako selhání");
    netBudgetStart();
    uint32_t left = netTimeLeftMs();
    check(left > NET_BUDGET_SEC * 1000UL - 100 && left <= NET_BUDGET_SEC * 1000UL, "nový limit: k dispozici celý čas");

    // četnost odesílání podle napětí
    auto settle = [](float v) { uint8_t l = 0; for (int i = 0; i < 40; i++) l = updateSendLevel(v); return l; };
    sendLevel = 0; batFilt = 0.f;
    check(updateSendLevel(4.10f) == 0, "plná baterie: L0");
    updateSendLevel(3.30f);
    check(sendLevel < SEND_LEVEL_COUNT - 1, "jeden výkyv napětí neskočí na nejnižší úroveň");
    bool down = true, hyst = true;
    for (uint8_t i = 1; i < SEND_LEVEL_COUNT; i++) {
        down &= settle(SEND_LEVELS[i].vBelow - 0.02f) == i;               // pod prahem
        hyst &= settle(SEND_LEVELS[i].vBelow + BAT_HYST_V - 0.02f) == i;  // těsně nad prahem: beze změny
    }
    check(down, "pokles pod každý práh: správná úroveň");
    check(hyst, "těsně nad prahem: úroveň se nevrací");
    float f = batFilt; uint8_t l = sendLevel;
    check(updateSendLevel(1.0f) == l && batFilt == f, "chybné napětí: beze změny");
    check(settle(4.10f) == 0, "nabití: zpět na L0");

    // odeslání přesně každé N-té měření; bez času vždy
    lastNTPTime = T; wifiConfigured = true;
    bool every = true, fits = true;
    for (uint8_t i = 0; i < SEND_LEVEL_COUNT; i++) {
        uint8_t n = SEND_LEVELS[i].sendEvery;
        measSinceSend = 0;
        for (int k = 1; k <= 3 * n; k++) every &= decideSend(n) == (k % n == 0);
        fits &= 2 * n < TIER0_MAX;
    }
    check(every, "odeslání přesně každé N-té měření");
    check(fits, "dva intervaly odeslání se vejdou do bufferu bez průměrování");
    bufferCount = 0; s1Sent = s2Sent = s3Sent = 0;
    for (int k = 0; k < 60; k++) {
        buffer[bufferCount] = {}; buffer[bufferCount++].timestamp = T + k * 60;
        tieredCompact();
    }
    bool minute = bufferCount == 60;
    for (int k = 0; k < 60 && minute; k++) minute = buffer[k].tier == 0 && buffer[k].timestamp == T + k * 60;
    check(minute, "60 neodeslaných měření zůstane po minutách");
    bufferCount = 0;
    lastNTPTime = 0; measSinceSend = 0;
    check(decideSend(30), "neznámý čas: odesílá se hned");

    // UV podle světla
    check(uvSkipByAls(0.f) && uvSkipByAls(UV_SKIP_ALS_BELOW - 1), "málo světla: UV se neměří");
    check(!uvSkipByAls(UV_SKIP_ALS_BELOW) && !uvSkipByAls(-1.f), "dost světla nebo bez ALS: UV se měří");

    sendLevel = 0; batFilt = 0.f; measSinceSend = 0; lastNTPTime = 0;
    testResult(fails, total);
}
#endif

// ----------------------------------------

#ifdef TEST_SUITE
// Výsledky rychlých testů pro závěrečnou tabulku, musí přežít deep sleep
enum { QT_ADJ = 0, QT_NVS, QT_RUN, QT_POWER, QT_SEND, QT_COUNT };
struct QuickRes { uint8_t run, failed; };
RTC_DATA_ATTR QuickRes quickRes[QT_COUNT] = {};

// Uloží, co přibylo v součtech od posledního volání
static void quickSave(uint8_t i) {
    static uint16_t lastRun = 0, lastFailed = 0;
    quickRes[i].run    = testsRun - lastRun;
    quickRes[i].failed = testsFailed - lastFailed;
    lastRun = testsRun; lastFailed = testsFailed;
}

static bool testAllActive = false;   // testy v tomto bootu běžely → na konci vypsat souhrn

// Spustí testy bez sítě. Odeslání se zkouší až po připojení WiFi, souhrn vypíše testAllFinish()
void testAllStart() {
    testAllActive = true;
    Serial.println("\n════════ RYCHLÉ KONTROLY ════════");

    uint8_t dbg = debugLevel;
    debugLevel = min(debugLevel, (uint8_t)1);   // bez stovek řádků z vnitřku testů

    // Otisk skutečných hodinových průměrů v NVS: po testu se musí shodovat
    auto readNvs = [](uint8_t& cnt, uint8_t*& data, size_t& size) {
        Preferences p;
        p.begin("meteo", true);
        cnt  = p.getUChar("cnt", 0);
        size = min((size_t)cnt, (size_t)FLASH_MAX) * sizeof(Measurement);
        data = size ? (uint8_t*)malloc(size) : nullptr;
        bool ok = size == 0 || (data && p.getBytes("buf", data, size) == size);
        p.end();
        return ok;
    };
    uint8_t cnt = 0, cnt2 = 0; uint8_t *before = nullptr, *after = nullptr; size_t size = 0, size2 = 0;
    bool same = readNvs(cnt, before, size);
    Serial.println("\n[1/4 TEST_ADJSENT] posun odeslaných záznamů po průměrování");
    testAdjSent();
    quickSave(QT_ADJ);
    same = readNvs(cnt2, after, size2) && same && cnt == cnt2 && (size == 0 || memcmp(before, after, size) == 0);
    free(before); free(after);
    Serial.printf("  [%s] skutečné hodinové průměry v NVS zůstaly beze změny (%u)\n", same ? "PASS" : "FAIL", cnt);
    testsRun++; if (!same) testsFailed++;
    quickSave(QT_NVS);

    Serial.println("\n[2/4 TEST_RUNDURATION] ukládání délky cyklu");
    testRunDuration();
    quickSave(QT_RUN);
    Serial.println("[3/4 TEST_POWERSAVE] NTP, limit na síť, četnost odesílání, UV");
    testPowerSave();
    quickSave(QT_POWER);
    debugLevel = dbg;
    rtcMagic = 0;   // testy změnily RTC proměnné → dál jako po zapnutí
    Serial.println("[4/4 TEST_SEND] poběží po připojení k WiFi, teď pokračuje běžné měření");
}

// Zavolat před odesláním dat (wifiConnected = WiFi připojená)
void testAllSend(bool wifiConnected) {
    if (!testAllActive) return;
    Serial.println("\n[4/4 TEST_SEND] testovací řádek na server 1");
    if (!useTestServers()) {
        Serial.println("  PŘESKOČENO — stanice je v ostrém režimu, testovací řádek by šel mezi ostrá data");
        return;
    }
    bool ok = wifiConnected && sendTest();
    if (!wifiConnected) Serial.println("  WiFi se nepřipojila");
    Serial.printf("  [%s] odeslání na testovací server\n", ok ? "PASS" : "FAIL");
    testsRun++; if (!ok) testsFailed++;
    quickSave(QT_SEND);
}

void testAllFinish() {
    if (!testAllActive) return;
    Serial.println("\n════════ SOUHRN TESTŮ ════════");
    Serial.printf("  %s: %u z %u kontrol OK, chyb: %u\n",
                  testsFailed == 0 ? "VŠE PROŠLO" : "CHYBY",
                  testsRun - testsFailed, testsRun, testsFailed);
    Serial.println("══════════════════════════════");
}
#endif

// ----------------------------------------

// Společné pro simulace, které běží přes deep sleep (baterie, výpadek WiFi)
#ifdef TEST_SUITE
static uint8_t  simStale = 0;          // řádky, které server v tomto bootu odmítl jako staré
static uint16_t simSkipped[3] = {0};   // kolik měření tím přišel každý server (průměr z 10 = 10, hodinový = 60)

// Firmware zahodil řádek, který server odmítl: nesmí se počítat jako doručený
void testRowSkipped(uint8_t srv, uint8_t tier) {
    simSkipped[srv - 1] += tier == 0 ? 1 : tier == 1 ? 10 : 60;
}
static uint16_t testLost() { return max(simSkipped[0], max(simSkipped[1], simSkipped[2])); }

// Simulace smí běžet jen v testovacím režimu, jinak ji ukončí
static void simGate(uint8_t& state, const char* name) {
    if ((state == SIM_WAIT || state == SIM_RUN) && !useTestServers()) {
        state = SIM_DONE;
        Serial.printf("\n[%s] NESPUŠTĚNO — stanice je v ostrém režimu, vymyšlená data by šla mezi ostrá.\n", name);
        Serial.println("  Přepni ji tlačítkem do testovacího režimu (růžová) a dej reset.");
    }
}

// Test začíná až se známým časem a prázdným bufferem
static bool simReady(const char* name) {
    if (lastNTPTime > 0 && bufferCount == 0) return true;
    Serial.printf("\n[%s] Čekám na čas z NTP a prázdný buffer, začne v některém z dalších cyklů.\n", name);
    return false;
}
#endif

// ----------------------------------------

#ifdef TEST_SUITE

#define SIM_STEPS      (2 * (int)SEND_LEVEL_COUNT - 1)   // L0 → nejnižší → L0
#define SIM_MAX_SETTLE 60   // do kolika měření se musí úroveň přepnout, jinak krok neprošel

struct SimStep {
    uint8_t meas;      // počet měření v kroku
    uint8_t sends;     // počet odeslání na cílové úrovni
    uint8_t badSend;   // odesláno / neodesláno v nesprávnou chvíli
    uint8_t badData;   // odeslání, při kterém nedošly všechny řádky na všechny servery
    bool    reached;   // úroveň se přepnula na cílovou
    uint8_t  posts;    // všechna odeslání v kroku, i během přechodu
    uint16_t rows;     // doručené řádky
    uint32_t msSend;   // součet doby běhu při odeslání
    uint32_t msIdle;   // součet doby běhu bez odeslání
};
RTC_DATA_ATTR uint8_t  simStep  = 0;
RTC_DATA_ATTR uint8_t  simSince = 0;         // měření od posledního odeslání, počítáno nezávisle na firmwaru
RTC_DATA_ATTR uint16_t simMeas  = 0, simRows = 0, simLost = 0;   // naměřeno / doručeno na všechny servery / zahozeno
RTC_DATA_ATTR SimStep  simRes[SIM_STEPS] = {};

bool simRunning() { return simState == SIM_RUN; }
bool simFast()    { return simState == SIM_RUN || simState == SIM_WAIT; }   // zkrácená perioda

static uint8_t simTarget(uint8_t step) {
    return step < SEND_LEVEL_COUNT ? step : SIM_STEPS - 1 - step;
}

// Napětí uprostřed pásma cílové úrovně; cestou nahoru se počítá i s hysterezí
static float simVolt(uint8_t step) {
    uint8_t t  = simTarget(step);
    bool    up = step >= SEND_LEVEL_COUNT;
    float hi = t == 0 ? 4.10f : SEND_LEVELS[t].vBelow;
    float lo = t + 1 < (int)SEND_LEVEL_COUNT ? SEND_LEVELS[t + 1].vBelow : hi - 0.20f;
    if (up) lo += BAT_HYST_V;
    return (hi + lo) / 2.f;
}

// Začátek bootu
void simBegin() {
    if (outState != SIM_DONE) return;   // nejdřív kratší výpadek WiFi
    simGate(simState, "SIMULACE");
    if (simState != SIM_WAIT || !simReady("SIMULACE")) return;
    simState = SIM_RUN;
    sendLevel = 0; batFilt = 0.f; measSinceSend = 0;
    Serial.printf("\n════════ SIMULACE BATERIE: %d kroků, měření každých %d s ════════\n", SIM_STEPS, SIM_PERIOD_SEC);
    Serial.printf("  1 minuta testu odpovídá %d minutám ostrého běhu\n", SLEEP_SEC / SIM_PERIOD_SEC);
}

// Po rozhodnutí o odeslání: porovná ho s vlastním počítáním
void simCheckDecision(bool wantSend) {
    if (!simRunning()) return;
    SimStep& st = simRes[simStep];
    uint8_t  t  = simTarget(simStep), n = SEND_LEVELS[sendLevel].sendEvery;
    st.meas++; simMeas++; simSince++;
    if (sendLevel == t) st.reached = true;
    bool expect = simSince >= n;
    if (wantSend != expect) st.badSend++;
    Serial.printf("\n[SIMULACE] krok %u/%d %s → L%u | napětí %.3f V, vyhlazené %.3f V | teď L%u%s\n",
                  simStep + 1, SIM_STEPS, simStep < SEND_LEVEL_COUNT ? "dolů" : "nahoru", t,
                  simVolt(simStep), batFilt, sendLevel, sendLevel == t ? "" : " (přechod)");
    Serial.printf("           měření %u z %u → %s%s | odesláno na této úrovni %u/%d | celkem měření %u (ostrý běh: %lu min)\n",
                  simSince, n, wantSend ? "ODESÍLÁ" : "neodesílá",
                  wantSend == expect ? "" : "  [FAIL] mělo být naopak", st.sends, SIM_SENDS, simMeas,
                  (unsigned long)simMeas * SLEEP_SEC / 60UL);
}

static bool simStepOk(const SimStep& st) {
    return st.reached && st.sends >= SIM_SENDS && st.badSend == 0 && st.badData == 0;
}

static void simSummary() {
    uint8_t bad = 0;
    Serial.println("\n════════ SOUHRN SIMULACE BATERIE ════════");
    for (int i = 0; i < SIM_STEPS; i++) {
        const SimStep& st = simRes[i];
        bool ok = simStepOk(st);
        if (!ok) bad++;
        Serial.printf("  [%s] %s L%u (po %u. měření): měření %u, odeslání %u, chyb v časování %u, nedoručeno %u%s\n",
                      ok ? "PASS" : "FAIL", i < (int)SEND_LEVEL_COUNT ? "dolů  " : "nahoru", simTarget(i),
                      SEND_LEVELS[simTarget(i)].sendEvery, st.meas, st.sends, st.badSend, st.badData,
                      st.reached ? "" : ", úroveň nenastala");
    }
    bool rows = simRows == simMeas;
    if (!rows) bad++;
    Serial.printf("  [%s] doručeno %u z %u naměřených řádků na všechny tři servery\n",
                  rows ? "PASS" : "FAIL", simRows, simMeas);
    Serial.printf("  %s\n", bad == 0 ? "VŠE PROŠLO" : "CHYBY — viz řádky FAIL");
    Serial.println("═════════════════════════════════════════");
}

// Po odeslání: rows = kolik řádků čekalo v bufferu. Posune krok, na konci vypíše souhrn
void simCheckSent(bool wantSend, bool wifiConnected, uint16_t rows) {
    if (!simRunning()) return;
    SimStep& st = simRes[simStep];
    bool settled = sendLevel == simTarget(simStep);
    if (wantSend) {
        // v bufferu musela být všechna dosud nedoručená měření a po odeslání nesmí nic zbýt
        bool ok = wifiConnected && bufferCount == 0 && simStale == 0 && rows == simMeas - simRows - simLost;
        if (!ok) st.badData++;
        if (wifiConnected) {
            uint16_t done = rows - bufferCount - testLost();
            simRows += done; st.rows += done; simLost += testLost();
        }
        Serial.printf("[SIMULACE] [%s] odesláno %u řádků, v bufferu zbývá %u\n", ok ? "PASS" : "FAIL", rows, bufferCount);
        simSince = 0;
        if (settled) st.sends++;
        st.posts++;
        st.msSend += millis();
    } else st.msIdle += millis();
    if (st.sends < SIM_SENDS && !(st.meas >= SIM_MAX_SETTLE && !st.reached)) return;
    if (++simStep < SIM_STEPS) return;
    simSummary();
    simState = SIM_DONE;
    sendLevel = 0; batFilt = 0.f; measSinceSend = 0;   // dál podle skutečného napětí
}
#endif

// ----------------------------------------

#ifdef TEST_SUITE
extern void nvsEnsureLoaded();

enum { OUT_ON = 0, OUT_DOWN_SHORT, OUT_DOWN_LONG };
static const struct { uint8_t type; uint16_t meas; const char* name; } OUT_STEPS[] = {
    { OUT_ON,         OUT_ONLINE, "WiFi funguje" },
    { OUT_DOWN_SHORT, OUT_SHORT,  "krátký výpadek" },
    { OUT_ON,         OUT_ONLINE, "WiFi zpět po krátkém výpadku" },
    { OUT_DOWN_LONG,  OUT_LONG,   "dlouhý výpadek" },
    { OUT_ON,         OUT_ONLINE, "WiFi zpět po dlouhém výpadku" },
};
#define OUT_STEP_COUNT  (int)(sizeof(OUT_STEPS) / sizeof(OUT_STEPS[0]))

struct OutStep {
    uint16_t meas;      // počet měření v kroku
    uint16_t bad;       // počet neúspěšných kontrol
    uint16_t rows;      // odeslané řádky na jeden server
    uint8_t  hours;     // z toho hodinové záznamy z NVS
    uint32_t awakeMs;   // součet doby běhu
    uint32_t awakeMax;  // nejdelší cyklus
};
RTC_DATA_ATTR uint8_t  outStep  = 0;
RTC_DATA_ATTR uint16_t outMeas  = 0, outPend = 0, outDone = 0, outLost = 0;   // naměřeno / čeká / doručeno / zahozeno (v měřeních)
RTC_DATA_ATTR OutStep  outRes[OUT_STEP_COUNT] = {};
RTC_DATA_ATTR uint32_t outRamMin = UINT32_MAX;   // nejmenší volná RAM v cyklech s odesláním
RTC_DATA_ATTR uint32_t outWaitMs[OUT_REAL_WAIT] = {};   // doba běhu při výpadku se skutečným čekáním na WiFi
RTC_DATA_ATTR uint8_t  outRealNvs[4] = {0};   // odložený stav skutečné NVS fronty: počet, S1, S2, S3

bool outRunning() { return outState == SIM_RUN; }
bool outDown()    { return outRunning() && OUT_STEPS[outStep].type != OUT_ON; }
// Kromě prvních měření krátkého výpadku se čeká na WiFi jen krátce. Volá se před započtením měření
bool outQuickWait() {
    return outDown() && !(OUT_STEPS[outStep].type == OUT_DOWN_SHORT && outRes[outStep].meas < OUT_REAL_WAIT);
}
// Krátké limity bufferu platí i pro první cyklus po dlouhém výpadku, než se fronta odešle
bool outShortTiers() {
    return outRunning() && (OUT_STEPS[outStep].type == OUT_DOWN_LONG
                         || (outStep > 0 && OUT_STEPS[outStep - 1].type == OUT_DOWN_LONG));
}
// Hodinové záznamy testu mají v NVS vlastní místo, skutečné se nepřepisují
bool testNvsActive() { return outRunning() || adjSentNvs; }
const char* testNvsSpace() { return testNvsActive() ? TEST_NVS_SPACE : "meteo"; }

static void outClearNvs() {
    Preferences p;
    p.begin(TEST_NVS_SPACE, false);
    p.clear();
    p.end();
}

void outBegin() {
    simGate(outState, "VÝPADEK");
    if (outState != SIM_WAIT || !simReady("VÝPADEK")) return;
    outClearNvs();
    outRealNvs[0] = nvsCount; outRealNvs[1] = nvs1Sent; outRealNvs[2] = nvs2Sent; outRealNvs[3] = nvs3Sent;
    nvsCount = nvs1Sent = nvs2Sent = nvs3Sent = 0;
    nvsLoaded = false;
    outState = SIM_RUN;
    sendLevel = 0; batFilt = 0.f; measSinceSend = 0;
    int total = 0;
    for (auto& s : OUT_STEPS) total += s.meas;
    Serial.printf("\n════════ VÝPADEK WIFI: %d měření po %d s, plná baterie ════════\n", total, SIM_PERIOD_SEC);
    Serial.printf("  1 minuta testu odpovídá %d minutám ostrého běhu\n", SLEEP_SEC / SIM_PERIOD_SEC);
    Serial.printf("  První %d měření výpadku čekají na WiFi jako v ostrém běhu (až %d s), další jen %d s\n",
                  OUT_REAL_WAIT, WIFI_TIMEOUT_SEC, OUT_QUICK_WAIT_MS / 1000);
}

// Kolik měření představují záznamy v bufferu a NVS (průměr z 10 = 10, hodinový = 60)
static uint16_t outWeight() {
    uint16_t w = nvsCount * 60;
    for (uint16_t i = 0; i < bufferCount; i++) w += buffer[i].tier == 0 ? 1 : 10;
    return w;
}

// Časy ve frontě (nejdřív NVS, pak RTC) musí jen růst: žádný duplicitní ani přeházený řádek
static bool outOrdered() {
    uint32_t last = 0;
    if (nvsCount > 0) nvsEnsureLoaded();
    for (uint8_t i = 0; i < nvsCount; i++) {
        if (nvsLocalBuf[i].timestamp <= last) return false;
        last = nvsLocalBuf[i].timestamp;
    }
    for (uint16_t i = 0; i < bufferCount; i++) {
        if (buffer[i].timestamp <= last) return false;
        last = buffer[i].timestamp;
    }
    return true;
}

static void outCheck(bool ok, const char* what) {
    if (!ok) { outRes[outStep].bad++; Serial.printf("[VÝPADEK] [FAIL] %s\n", what); }
}

static uint16_t outRowsWaiting = 0, outHoursWaiting = 0;

// Po uložení měření do bufferu, před odesláním
void outBeforeSend(bool wantSend, bool wifiConnected) {
    if (!outRunning()) return;
    OutStep& st = outRes[outStep];
    st.meas++; outMeas++; outPend++;
    uint8_t cnt1 = 0;
    for (uint16_t i = 0; i < bufferCount; i++) if (buffer[i].tier != 0) cnt1++;
    Serial.printf("\n[VÝPADEK] krok %u/%d %s | měření %u z %u | celkem %u (ostrý běh: %lu min)\n",
                  outStep + 1, OUT_STEP_COUNT, OUT_STEPS[outStep].name, st.meas, OUT_STEPS[outStep].meas,
                  outMeas, (unsigned long)outMeas * SLEEP_SEC / 60UL);
    Serial.printf("          WiFi %s | čeká %u měření: %u po minutě, %u průměrů z 10, %u hodinových\n",
                  wifiConnected ? "připojená" : "nepřipojená", outPend, bufferCount - cnt1, cnt1, nvsCount);
    outCheck(wantSend, "s plnou baterií se má odesílat při každém měření");
    outCheck(wifiConnected != outDown(), outDown() ? "při výpadku se WiFi neměla připojit" : "WiFi se měla připojit");
    outCheck(outWeight() == outPend, "ve frontě chybí nebo přebývá měření");
    outCheck(outOrdered(), "řádky ve frontě nejsou seřazené podle času");
    if (!outShortTiers()) outCheck(cnt1 == 0 && nvsCount == 0, "krátký výpadek se neměl průměrovat");
    outRowsWaiting = bufferCount + nvsCount; outHoursWaiting = nvsCount;
}

static void outSummary() {
    uint8_t bad = 0;
    Serial.println("\n════════ SOUHRN VÝPADKU WIFI ════════");
    for (int i = 0; i < OUT_STEP_COUNT; i++) {
        const OutStep& st = outRes[i];
        if (st.bad) bad++;
        Serial.printf("  [%s] %s: měření %u, chyb %u", st.bad ? "FAIL" : "PASS", OUT_STEPS[i].name, st.meas, st.bad);
        if (OUT_STEPS[i].type == OUT_ON) Serial.printf(", odesláno řádků %u (hodinových %u)", st.rows, st.hours);
        if (OUT_STEPS[i].type == OUT_ON) Serial.printf(", běh průměrně %.1f s, nejdéle %.1f s",
                      st.meas ? st.awakeMs / 1000.f / st.meas : 0.f, st.awakeMax / 1000.f);
        Serial.println();
    }
    uint32_t sum = 0;
    for (int i = 1; i < OUT_REAL_WAIT; i++) sum += outWaitMs[i];
    Serial.printf("  Běh při výpadku se skutečným čekáním na WiFi: první %.1f s, další průměrně %.1f s\n",
                  outWaitMs[0] / 1000.f, sum / 1000.f / (OUT_REAL_WAIT - 1));
    bool all = outDone == outMeas;
    if (!all) bad++;
    Serial.printf("  [%s] doručeno %u z %u měření na všechny tři servery (samostatně nebo v průměru)\n",
                  all ? "PASS" : "FAIL", outDone, outMeas);
    if (outLost) Serial.printf("  Server odmítl a firmware zahodil %u měření\n", outLost);
    Serial.printf("  Nejmenší volná RAM při odesílání: %lu B\n", (unsigned long)outRamMin);
    Serial.printf("  %s\n", bad == 0 ? "VŠE PROŠLO" : "CHYBY — viz řádky FAIL");
    Serial.println("═════════════════════════════════════");
}

// Po odeslání, před spánkem
void outAfterSend(bool wifiConnected) {
    if (!outRunning()) return;
    OutStep& st = outRes[outStep];
    if (wifiConnected) {
        bool ok = bufferCount == 0 && nvsCount == 0 && simStale == 0;
        outCheck(ok, "fronta se neodeslala celá na všechny tři servery");
        outRamMin = min(outRamMin, (uint32_t)ESP.getMinFreeHeap());
        uint16_t left = outWeight(), lost = testLost();
        if (ok) { st.rows += outRowsWaiting; st.hours += outHoursWaiting; }
        if (ok) Serial.printf("[VÝPADEK] [PASS] doručeno, čekalo %u měření\n", outPend);
        else    Serial.printf("[VÝPADEK] doručeno %u z %u měření, server odmítl %u, dál čeká %u\n",
                              outPend - left - lost, outPend, lost, left);
        outDone += outPend - left - lost;
        outLost += lost;
        outPend = left;
    }
    uint32_t awake = millis();
    st.awakeMs += awake;
    if (awake > st.awakeMax) st.awakeMax = awake;
    if (OUT_STEPS[outStep].type == OUT_DOWN_SHORT && st.meas <= OUT_REAL_WAIT) outWaitMs[st.meas - 1] = awake;
    if (st.meas < OUT_STEPS[outStep].meas) return;
    if (outStep + 1 < OUT_STEP_COUNT) { outStep++; return; }
    outSummary();
    outState = SIM_DONE;
    // zpět skutečná NVS fronta a skutečné napětí; nedoručené zbytky testu zahodit
    if (outPend > 0) { bufferCount = 0; s1Sent = s2Sent = s3Sent = 0; }
    outClearNvs();
    nvsCount = outRealNvs[0]; nvs1Sent = outRealNvs[1]; nvs2Sent = outRealNvs[2]; nvs3Sent = outRealNvs[3];
    nvsLoaded = false;
    sendLevel = 0; batFilt = 0.f; measSinceSend = 0;
}
#endif

// ----------------------------------------

// Napojení simulací na setup()
#ifdef TEST_SUITE
void boardSimBegin(float& batVoltage) {
    if (testPlan == 0) return;
    outBegin();
    simBegin();
    if (simRunning()) batVoltage = simVolt(simStep);   // vymyšlené napětí místo změřeného
    if (outRunning()) batVoltage = 4.15f;              // plně nabitá baterie
}

bool boardSimFast() {   // zkrácená perioda měření
    return simFast() || outState == SIM_WAIT || outState == SIM_RUN;
}

bool boardSimSkipNvs() {   // skutečné hodinové průměry se během simulace baterie neodesílají
    return simRunning();   // výpadek má v NVS vlastní záznamy
}
#endif

// ----------------------------------------

// Závěrečná tabulka přes všechny zapnuté testy v Markdownu. Neobsahuje název WiFi ani adresy serverů.
#ifdef TEST_SUITE
extern uint32_t getCurrentTimestamp();
extern String   formatTimestamp(uint32_t ts);
RTC_DATA_ATTR uint32_t repStart  = 0;       // čas prvního cyklu se známým časem
static uint8_t repRows = 0, repBad = 0;

static String repNum(float v, uint8_t dec) {
    String s(v, (unsigned int)dec);
    s.replace('.', ',');
    return s;
}

static String repSec(uint32_t sumMs, uint16_t n) {
    return n ? repNum(sumMs / 1000.f / n, 1) + " s" : String("–");
}

enum { REP_OK, REP_FAIL, REP_NONE };
static void repRow(const char* test, const String& cond, const String& done, const String& awake, uint8_t res) {
    Serial.printf("| %s | %s | %s | %s | %s |\n", test, cond.c_str(), done.c_str(), awake.c_str(),
                  res == REP_OK ? "prošlo" : res == REP_FAIL ? "**CHYBA**" : "**neproběhlo**");
    repRows++;
    if (res != REP_OK) repBad++;
}

static void repQuick() {
    static const char* const COND[QT_COUNT] = {
        "Pořadí neodeslaných dat se při průměrování nepoškodí",
        "Neodeslaná data v trvalé paměti zůstanou při testu beze změny",
        "Ukládání délky běhu desky",
        "Pravidla šetření baterie: čas, limit sítě, četnost odesílání, UV",
        "Spojení s testovacím serverem",
    };
    for (int i = 0; i < QT_COUNT; i++) {
        const QuickRes& q = quickRes[i];
        repRow("Rychlé kontroly", COND[i], String(q.run - q.failed) + " z " + q.run + " v pořádku", "–",
               q.run == 0 ? REP_NONE : q.failed ? REP_FAIL : REP_OK);
    }
}

static void repBattery() {
    uint32_t msSend = 0, msIdle = 0; uint16_t posts = 0;
    for (int i = 0; i < SIM_STEPS; i++) {
        const SimStep& st = simRes[i];
        uint8_t n = SEND_LEVELS[simTarget(i)].sendEvery;
        String cond = repNum(simVolt(i), 3) + " V, odesílá se " + (n == 1 ? String("každé měření") : "po " + String(n) + " měřeních");
        String done = String(st.meas) + " měření, " + st.posts + "× odesláno, doručeno " + st.rows + " z " + st.meas + " řádků";
        String awake = "s odesláním " + repSec(st.msSend, st.posts);
        if (st.meas > st.posts) awake += ", bez odeslání " + repSec(st.msIdle, st.meas - st.posts);
        repRow(i < (int)SEND_LEVEL_COUNT ? "Baterie se vybíjí" : "Baterie se nabíjí", cond, done, awake,
               st.meas == 0 ? REP_NONE : simStepOk(st) ? REP_OK : REP_FAIL);
        msSend += st.msSend; msIdle += st.msIdle; posts += st.posts;
    }
    repRow("Baterie celkem", "Všechny úrovně dolů i nahoru",
           String(simMeas) + " měření, doručeno " + simRows + " z " + simMeas + " řádků",
           "s odesláním " + repSec(msSend, posts) + ", bez odeslání " + repSec(msIdle, simMeas - posts),
           simMeas == 0 ? REP_NONE : simRows == simMeas ? REP_OK : REP_FAIL);
}

static void repOutage() {
    static const char* const COND[OUT_STEP_COUNT] = {
        "WiFi funguje", "Krátký výpadek", "WiFi zpět po krátkém výpadku", "Dlouhý výpadek", "WiFi zpět po dlouhém výpadku" };
    for (int i = 0; i < OUT_STEP_COUNT; i++) {
        const OutStep& st = outRes[i];
        String done = String(st.meas) + " měření, ", awake = "–";
        if (OUT_STEPS[i].type == OUT_ON) {
            done += "doručeno " + String(st.rows) + " řádků";
            if (st.hours) done += " (z toho " + String(st.hours) + "× hodinový průměr)";
            awake = "s odesláním " + repSec(st.awakeMs, st.meas);
        } else {
            done += "data čekala ve stanici";
            if (OUT_STEPS[i].type == OUT_DOWN_SHORT && st.meas >= OUT_REAL_WAIT) {
                uint32_t sum = 0;
                for (int k = 1; k < OUT_REAL_WAIT; k++) sum += outWaitMs[k];
                awake = "marné hledání WiFi " + repSec(sum, OUT_REAL_WAIT - 1) + ", poprvé " + repSec(outWaitMs[0], 1);
            }
        }
        repRow("Výpadek WiFi", COND[i], done, awake, st.meas == 0 ? REP_NONE : st.bad ? REP_FAIL : REP_OK);
    }
    repRow("Výpadek WiFi celkem", "Nic se neztratilo ani nezdvojilo",
           String("doručeno ") + outDone + " z " + outMeas + " měření, samostatně nebo v průměru", "–",
           outMeas == 0 ? REP_NONE : outDone == outMeas ? REP_OK : REP_FAIL);
}

// Volá se na konci každého cyklu, tabulku vypíše jednou po posledním testu.
// Vrací true, když testy skončily a stanice se má zastavit. V ostrém režimu se nezastavuje nikdy.
bool testReport() {
    if (testPlan == 0) return false;
    if (repStart == 0) repStart = getCurrentTimestamp();
    if (simState != SIM_DONE || outState != SIM_DONE) return false;
    uint8_t plan = testPlan;
    testPlan = 0;
    uint32_t now = getCurrentTimestamp();
    Serial.println("\n════════ TABULKA VÝSLEDKŮ – ZAČÁTEK ════════\n");
    Serial.println("| Test | Podmínky | Průběh | Průměrná doba běhu desky | Výsledek |");
    Serial.println("|---|---|---|---|---|");
    if (plan & PLAN_QUICK)   repQuick();
    if (plan & PLAN_OUTAGE)  repOutage();
    if (plan & PLAN_BATTERY) repBattery();
    Serial.printf("\nVýsledek: %s (%u z %u řádků tabulky v pořádku).",
                  repBad == 0 ? "vše prošlo" : "CHYBY", repRows - repBad, repRows);
    if (now && repStart) Serial.printf(" Dokončeno %s, od začátku uplynulo %lu min.",
                                       formatTimestamp(now).c_str(), (unsigned long)(now - repStart + 30) / 60UL);
    Serial.println("\n\n════════ TABULKA VÝSLEDKŮ – KONEC ════════");
#ifdef TEST_AUTOSTART
    Serial.println("  Před commitem zakomentuj v test.h všechny zapnuté přepínače TEST_ a nahraj znovu.");
#endif
    if (!useTestServers()) return false;
#ifdef TEST_AUTOSTART
    const char* next = "spustí testy znovu";
#else
    const char* next = "ji vrátí do normálního provozu";
#endif
    Serial.printf("  TEST SKONČIL. Stanice stojí, neměří ani neodesílá. RESET %s.\n", next);
#ifdef HAS_NEOPIXEL
    Serial.printf("  LED bliká %s.\n", repBad == 0 ? "zeleně (vše prošlo)" : "červeně (chyba, viz tabulka)");
#endif
    return true;
}
#endif
