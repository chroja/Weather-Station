#pragma once

// Testovací přepínače — odkomentuj pro spuštění, po použití zakomentuj
//#define TEST_SEND           // diagnostika: odeslat pevný CSV řádek místo bufferu
//#define TEST_ADJSENT        // jednotkový test: ověří opravu adjSent po tieredCompact/flashAppend
//#define TEST_RUNDURATION    // jednotkový test: ověří nelineární encoding runDuration
//#define TEST_POWERSAVE      // jednotkový test: interval NTP, limit na síť, četnost odesílání, UV (bez WiFi)

// ----------------------------------------

#ifdef TEST_SEND
void sendTest() {
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.begin(client, serverUrl(1));
    http.addHeader("Content-Type", "text/csv");
    String csv = "2026-03-01 16:30:00;23.17;54.43;1004.07;4.084;-44";
    int code = http.POST(csv);
    Serial.printf("TEST_SEND: HTTP %d\n", code);
    Serial.println(http.getString());
    http.end();
}
#endif

// ----------------------------------------

// unit testy adjSent
#ifdef TEST_ADJSENT
void testAdjSent() {
    uint8_t fails = 0;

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

    Serial.printf("  → Výsledek: %s (%u/%u testů OK)\n\n",
                  fails == 0 ? "VSE PROSEL" : "CHYBY!", 4 - fails, 4);

    // Reset pro normální provoz — vymazat i testovací záznamy z NVS flash
    bufferCount = 0; s1Sent = s2Sent = s3Sent = 0;
    nvs1Sent = nvs2Sent = nvs3Sent = 0;
    nvsLoaded = true; nvsCount = 0;
    nvsFlush();       // zapíše cnt=0 do NVS → testovací záznamy se nepřenesou do reálného provozu
    nvsLoaded = false;
}
#endif

// ----------------------------------------

// unit test: nelineární encoding runDuration
#ifdef TEST_RUNDURATION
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
    Serial.printf("  → Výsledek: %s (%u/%u testů OK)\n\n",
                  fails == 0 ? "VSE PROSEL" : "CHYBY!",
                  (uint8_t)(sizeof(cases)/sizeof(cases[0])) - fails,
                  (uint8_t)(sizeof(cases)/sizeof(cases[0])));
}
#endif

// ----------------------------------------

// unit test: interval NTP, limit na síť, četnost odesílání podle baterie, UV podle světla.
// Nic neposílá. Maže RTC buffer; na konci nastaví čas jako neznámý → sync při dalším připojení.
#ifdef TEST_POWERSAVE
#include <sys/time.h>
extern bool     ntpSyncDue();
extern uint32_t netTimeLeftMs();
extern void     netBudgetStart();
extern uint32_t getCurrentTimestamp();
extern uint8_t  updateSendLevel(float v);
extern bool     decideSend(uint8_t sendEvery);
extern bool     uvSkipByAls(float als);
extern int      httpPostCsv(const char*, const char*, const String&, uint8_t, uint8_t&, int16_t&);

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
    Serial.printf("  → Výsledek: %s (%u/%u testů OK)\n\n",
                  fails == 0 ? "VSE PROSEL" : "CHYBY!", total - fails, total);
}
#endif
