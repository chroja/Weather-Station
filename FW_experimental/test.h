#pragma once

// Testovací přepínače — odkomentuj pro spuštění, po použití zakomentuj
//#define TEST_SEND           // diagnostika: odeslat pevný CSV řádek místo bufferu
//#define TEST_ADJSENT        // jednotkový test: ověří opravu adjSent po tieredCompact/flashAppend
//#define TEST_RUNDURATION    // jednotkový test: ověří nelineární encoding runDuration
//#define TEST_UNIT           // jednotkové testy úspor energie (úrovně napájení, čas, NTP, odesílání,
                              // rozpočet, sloučený POST, UV v noci) — bez sítě, pár sekund, pak stop
//#define TEST_SIM            // simulace: skutečné deep-sleep cykly, simulované napětí baterie,
                              // periody zkrácené SIM_TIME_SCALE× — pár minut, na konci vyhodnocení
//#define SIM_REAL_SEND       // (jen s TEST_SIM) skutečně odesílat na servery — doporučeno jen s TEST_MODE
//#define SIM_SENSORS         // testovací deska bez čidel: náhodná data místo SHT40/BME280/LTR390
                              // (jinak normální provoz — WiFi, buffer, odesílání); vyžaduje TEST_MODE
//
// POZOR: TEST_UNIT i TEST_SIM mažou RTC i NVS buffery (neodeslaná data se ztratí).

#if defined(TEST_UNIT) && defined(TEST_SIM)
#error "TEST_UNIT a TEST_SIM nelze zapnout současně"
#endif
#if (defined(TEST_UNIT) || defined(TEST_SIM)) && DEBUG_LEVEL == 0
#error "TEST_UNIT / TEST_SIM potřebují DEBUG_LEVEL > 0 (výstup na Serial)"
#endif

#if defined(SIM_SENSORS) && !defined(TEST_MODE)
#error "SIM_SENSORS posílá vymyšlená data — povol jen s TEST_MODE (testovací servery)"
#endif

// ========================================================================
// SIM_SENSORS — náhodná data místo čidel (testovací deska bez senzorů)
// ========================================================================
// Hodnoty mají denní průběh podle místního času (teplota max. ve 14 h, světlo 6–18 h)
// + šum, aby grafy na TMEP vypadaly rozumně. Bez času (před NTP) se bere bootCount × 1 min.
#ifdef SIM_SENSORS
bool uvSkipByAls(float als);

static float simNoise(float a) {   // náhodné číslo v rozsahu ±a
    return ((float)(esp_random() % 20001) / 10000.f - 1.f) * a;
}

void simSensors(Measurement& m) {
    uint32_t ts = m.timestamp ? m.timestamp : bootCount * 60UL;
    time_t tt = (time_t)ts;
    struct tm t;
    localtime_r(&tt, &t);
    float h   = t.tm_hour + t.tm_min / 60.f;
    float day = cosf((h - 14.f) / 24.f * 2.f * PI);   // +1 ve 14:00, −1 ve 2:00
    float sun = sinf((h - 6.f) / 12.f * PI);          // > 0 mezi 6 a 18 h
    if (sun < 0.f) sun = 0.f;

    m.temperature = 8.f + 6.f * day + simNoise(0.3f);
    m.relHumidity = constrain(70.f - 20.f * day + simNoise(2.f), 5.f, 100.f);
    float es = 6.112f * expf((17.67f * m.temperature) / (m.temperature + 243.5f));
    float e  = (m.relHumidity / 100.0f) * es;
    m.absHumidity = (e * 1000.0f) / (461.5f * (m.temperature + 273.15f)) * 100.0f;
    m.pressure    = 1013.f + 6.f * sinf(ts / (3.f * 86400.f) * 2.f * PI) + simNoise(0.2f);
    m.als         = sun * 20000.f * (0.7f + simNoise(0.3f));   // oblačnost = šum
    m.uvs         = uvSkipByAls(m.als) ? 0.f : sun * sun * 800.f * (0.7f + simNoise(0.3f));

    // deska bez baterie → ADC nesmysl; dosadit nabitou baterii (L0 = odesílání každé měření)
    if (m.batVoltage < BAT_VALID_MIN) m.batVoltage = 3.95f + simNoise(0.02f);

    DLOG(2, "  [SIM_SENSORS] T=%.2f°C RH=%.1f%% AH=%.2f P=%.1f ALS=%.0f UVS=%.0f Ubat=%.2f V\n",
         m.temperature, m.relHumidity, m.absHumidity, m.pressure, m.als, m.uvs, m.batVoltage);
}
#endif  // SIM_SENSORS

#if defined(TEST_UNIT) || defined(TEST_SIM)
#define TEST_HOOKS

// Simulovaný HTTP server: vrací HTTP kód, do resp může zapsat tělo odpovědi
typedef int (*HttpMockFn)(const char* label, const String& csv, uint8_t rows, String& resp);
static HttpMockFn httpMock = nullptr;

// Dopředné deklarace funkcí z FW_experimental.ino
uint32_t getCurrentTimestamp();
String   formatTimestamp(uint32_t ts);
uint8_t  updatePowerLevel(float v);
bool     ntpSyncDue();
bool     decideSend(uint8_t sendEvery);
bool     uvSkipByAls(float als);
bool     countPowerLoss(float v);
bool     otaDue();
int      httpPostCsv(const char* label, const char* url, const String& csvBody,
                     uint8_t rowCount, uint8_t& failCount, int16_t& lastCode);
void     sendAllBuffered(int rssi);
void     clearAllBuffers();
static void netBudgetSet(uint32_t ms);
static void netBudgetStart();
#endif

// ----------------------------------------

#ifdef TEST_SEND
void sendTest() {
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.begin(client, serverName1);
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

// ========================================================================
// TEST_UNIT — jednotkové testy úspor energie (bez sítě)
// ========================================================================
#ifdef TEST_UNIT

static uint8_t utFails = 0, utTotal = 0;

static void utCheck(bool ok, const char* name) {
    utTotal++;
    if (!ok) utFails++;
    Serial.printf("  [%s] %s\n", ok ? "PASS" : "FAIL", name);
}

// opakované měření stejného napětí → filtr se ustálí
static uint8_t utConverge(float v) {
    uint8_t lvl = 0;
    for (uint8_t i = 0; i < 40; i++) lvl = updatePowerLevel(v);
    return lvl;
}

// 1) Úrovně napájení: prahy, hystereze, filtr, chybné měření
static void testPowerLevels() {
    Serial.println("\n[TEST] Úrovně napájení (prahy z POWER_LEVELS)");
    powerLevel = 0; batFilt = 0.f;
    utCheck(updatePowerLevel(4.10f) == 0,        "4.10 V → L0");
    utCheck(fabsf(batFilt - 4.10f) < 0.001f,     "filtr se inicializuje prvním měřením");
    utCheck(utConverge(3.85f) == 1,              "3.85 V → L1");
    utCheck(utConverge(3.72f) == 3,              "3.72 V → L3 (přeskočí L2)");
    utCheck(utConverge(3.45f) == 6,              "3.45 V → L6 (nejnižší)");
    utCheck(utConverge(3.53f) == 6,              "3.53 V → zůstává L6 (hystereze: návrat až > 3.55 V)");
    utCheck(utConverge(3.57f) == 5,              "3.57 V → L5");
    utCheck(utConverge(3.62f) == 5,              "3.62 V → zůstává L5 (hystereze: návrat až > 3.65 V)");
    utCheck(utConverge(4.00f) == 0,              "4.00 V → zpět L0");
    float f = batFilt;
    utCheck(updatePowerLevel(1.0f) == 0 && batFilt == f,
                                                 "1.0 V (chybné měření) → úroveň i filtr beze změny");
    utCheck(updatePowerLevel(3.30f) < 6,         "jednorázový pokles na 3.30 V → filtr zabrání skoku na L6");
    powerLevel = 0; batFilt = 0.f;
}

// 2) Časová razítka: součet skutečných délek cyklů
static void testTimestamp() {
    Serial.println("\n[TEST] Časová razítka (msSinceNTP)");
    lastNTPTime = 1700000000UL; msSinceNTP = 0;
    utCheck(getCurrentTimestamp() == 1700000000UL, "bez cyklů = čas NTP");

    const uint32_t cycles[] = {60000, 60000, 300000, 900000, 45500};  // 1min, 1min, 5min, 15min, přetažený
    uint64_t sum = 0;
    for (uint32_t c : cycles) { msSinceNTP += c; sum += c; }
    utCheck(getCurrentTimestamp() == 1700000000UL + (uint32_t)(sum / 1000ULL),
            "proměnné cykly 1/1/5/15 min + přetažený → přesný součet");

    msSinceNTP = 0;
    for (uint8_t i = 0; i < 10; i++) msSinceNTP += 60060;
    utCheck(getCurrentTimestamp() == 1700000000UL + 600, "zbytky ms se neztrácejí (10× 60.06 s = 600 s)");

    lastNTPTime = 0;
    utCheck(getCurrentTimestamp() == 0, "bez NTP → 0 (neznámý čas)");
    msSinceNTP = 0;
}

// 3) NTP jen jednou za NTP_SYNC_INTERVAL_SEC
static void testNtpDue() {
    Serial.println("\n[TEST] Interval NTP syncu");
    lastNTPTime = 0;
    utCheck(ntpSyncDue(), "bez času → sync");
    lastNTPTime = 1700000000UL;
    msSinceNTP = (uint64_t)(NTP_SYNC_INTERVAL_SEC - 1) * 1000ULL;
    utCheck(!ntpSyncDue(), "interval − 1 s → bez syncu");
    msSinceNTP = (uint64_t)NTP_SYNC_INTERVAL_SEC * 1000ULL;
    utCheck(ntpSyncDue(), "interval uplynul → sync");
    lastNTPTime = 0; msSinceNTP = 0;
}

// 4) Odesílání každé N-té měření
static void testSendEvery() {
    Serial.println("\n[TEST] Interval odesílání (decideSend)");
    lastNTPTime = 1700000000UL; wifiConfigured = true; measSinceSend = 0;

    bool pattern = true; uint8_t sends = 0;
    for (uint8_t i = 1; i <= 15; i++) {
        bool s = decideSend(5);
        if (s) sends++;
        if (s != (i % 5 == 0)) pattern = false;
    }
    utCheck(pattern && sends == 3, "sendEvery=5 → odeslání při 5., 10., 15. měření");

    measSinceSend = 0; pattern = true;
    for (uint8_t i = 0; i < 5; i++) if (!decideSend(1)) pattern = false;
    utCheck(pattern, "sendEvery=1 → odeslání při každém měření");

    measSinceSend = 7;
    utCheck(decideSend(2), "počítadlo 7 a nová úroveň s sendEvery=2 → odeslat hned");
    utCheck(measSinceSend == 0, "po pokusu se počítadlo vynuluje");

    lastNTPTime = 0; measSinceSend = 0;
    utCheck(decideSend(10), "bez času (NTP) → odeslat vždy");
    lastNTPTime = 1700000000UL; wifiConfigured = false; measSinceSend = 0;
    utCheck(decideSend(10), "potřeba portálu → odeslat vždy");

    wifiConfigured = true; lastNTPTime = 0; measSinceSend = 0;
}

// 5) UV se v noci neměří
static void testUvSkip() {
    Serial.println("\n[TEST] UV v noci (UV_SKIP_ALS_BELOW)");
    utCheck(!uvSkipByAls(-1.f), "ALS nedostupné (−1) → UV měřit");
    if (UV_SKIP_ALS_BELOW > 0.f) {
        utCheck(uvSkipByAls(0.f),                       "ALS = 0 (noc) → UV přeskočit");
        utCheck(uvSkipByAls(UV_SKIP_ALS_BELOW - 0.1f),  "ALS těsně pod prahem → UV přeskočit");
        utCheck(!uvSkipByAls(UV_SKIP_ALS_BELOW),        "ALS = práh → UV měřit");
    } else {
        utCheck(!uvSkipByAls(0.f),                      "UV_SKIP_ALS_BELOW = 0 → UV měřit vždy");
    }
}

// 5b) Výpadek napájení při vybité baterii se nepočítá
static void testPowerLossCount() {
    Serial.println("\n[TEST] Počítání výpadků (PLOSS_MIN_BAT_V)");
    utCheck(!countPowerLoss(0.f),                     "bez baterie / chybné ADC → nepočítat");
    utCheck(!countPowerLoss(PLOSS_MIN_BAT_V - 0.01f), "těsně pod prahem → nepočítat");
    utCheck(countPowerLoss(PLOSS_MIN_BAT_V),          "práh → počítat");
    utCheck(countPowerLoss(4.1f),                     "nabitá baterie → počítat");
}

// 5c) Interval kontroly OTA
static void testOtaDue() {
    Serial.println("\n[TEST] Interval OTA kontroly");
#ifdef OTA_CHECK_EVERY_BOOT
    utCheck(otaDue(), "OTA_CHECK_EVERY_BOOT → kontrola vždy");
#else
    lastNTPTime = 1700000000UL; msSinceNTP = 0; lastOtaCheck = 0;
    utCheck(otaDue(), "ještě nekontrolováno → kontrola");
    lastOtaCheck = getCurrentTimestamp();
    msSinceNTP = (uint64_t)(OTA_CHECK_INTERVAL_SEC - 1) * 1000ULL;
    utCheck(!otaDue(), "interval − 1 s → bez kontroly");
    msSinceNTP = (uint64_t)OTA_CHECK_INTERVAL_SEC * 1000ULL;
    utCheck(otaDue(), "interval uplynul → kontrola");
    lastOtaCheck = getCurrentTimestamp() + 100;
    utCheck(otaDue(), "čas skočil zpět → kontrola");
    lastNTPTime = 0; msSinceNTP = 0; lastOtaCheck = 0;
#endif
}

// 6) Časový rozpočet na síť
static void testHttpBudget() {
    Serial.println("\n[TEST] Časový rozpočet (NET_BUDGET_SEC)");
    httpMock = nullptr;   // musí skončit dřív, než by se otevřelo spojení
    uint8_t fail = 0; int16_t code = 0;
    netBudgetSet(0);
    unsigned long t = millis();
    int r = httpPostCsv("TEST", "https://budget.invalid", "x", 1, fail, code);
    utCheck(r == HTTP_BUDGET && fail == 1 && code == HTTP_BUDGET && millis() - t < 50,
            "vyčerpaný rozpočet → POST se nespustí, počítá se jako selhání");
    netBudgetSet(NET_MIN_POST_MS - 1);
    r = httpPostCsv("TEST", "https://budget.invalid", "x", 1, fail, code);
    utCheck(r == HTTP_BUDGET && fail == 2, "zbývá méně než NET_MIN_POST_MS → POST se nespustí");
}

// 7) Sloučený POST NVS + RTC (simulovaný server)
struct MockCall { uint8_t srv; uint8_t rows; bool rowsOk; bool chrono; };
static MockCall mockCalls[16];
static uint8_t  mockN = 0, mockS2Calls = 0;
static bool     mockS3Ok = false;

static int mockHttp(const char* label, const String& csv, uint8_t rows, String& resp) {
    uint8_t srv = label[1] - '0';   // label "S1 …" / "S2 …" / "S3 …"
    // řádky musí být chronologicky (timestamp "YYYY-MM-DD HH:MM:SS" lze porovnat jako text)
    bool chrono = true; uint8_t lines = 0;
    String prev;
    int pos = 0;
    while (pos < (int)csv.length()) {
        int nl = csv.indexOf('\n', pos);
        if (nl < 0) nl = csv.length();
        String ts = csv.substring(pos, pos + 19);
        if (prev.length() > 0 && ts <= prev) chrono = false;
        prev = ts; lines++;
        pos = nl + 1;
    }
    if (mockN < 16) mockCalls[mockN++] = { srv, rows, lines == rows, chrono };

    if (srv == 1) return 200;
    if (srv == 2) {                       // S2: první POST "staré datum", pak OK
        if (++mockS2Calls == 1) { resp = HTTP_STALE_RESPONSE; return 400; }
        return 200;
    }
    return mockS3Ok ? 200 : 500;          // S3: nejdřív výpadek serveru
}

static bool mockRowsAre(uint8_t from, const uint8_t* exp, uint8_t n) {
    if (mockN != from + n) return false;
    for (uint8_t i = 0; i < n; i++) if (mockCalls[from + i].rows != exp[i]) return false;
    return true;
}

static void testMergedSend() {
    Serial.println("\n[TEST] Sloučený POST NVS + RTC (simulovaný server)");
    // plná NVS fronta (hodinové) + plný RTC buffer (minutové), všechno neodeslané
    nvsLoaded = true; nvsCount = FLASH_MAX;
    for (uint8_t i = 0; i < FLASH_MAX; i++) {
        nvsLocalBuf[i] = {}; nvsLocalBuf[i].tier = 2;
        nvsLocalBuf[i].timestamp = 1700000000UL + i * 3600UL;
    }
    bufferCount = BUFFER_MAX;
    for (uint8_t i = 0; i < BUFFER_MAX; i++) {
        buffer[i] = {}; buffer[i].tier = 0;
        buffer[i].timestamp = 1700000000UL + FLASH_MAX * 3600UL + i * 60UL;
    }
    s1Sent = s2Sent = s3Sent = 0; nvs1Sent = nvs2Sent = nvs3Sent = 0;
    s1Fail = s2Fail = s3Fail = 0;
    mockN = 0; mockS2Calls = 0; mockS3Ok = false;
    httpMock = mockHttp;
    netBudgetStart();

    sendAllBuffered(-50);

    // S1: 150 NVS | 112 RTC   S2: 150 (stale) | 149 NVS + 1 RTC | 111 RTC   S3: 150 → chyba
    const uint8_t exp1[] = {150, 112, 150, 150, 111, 150};
    utCheck(mockRowsAre(0, exp1, 6),     "rozdělení po SEND_MAX_ROWS + přeskočení starého řádku");
    bool rowsOk = true, chrono = true;
    for (uint8_t i = 0; i < mockN; i++) { rowsOk &= mockCalls[i].rowsOk; chrono &= mockCalls[i].chrono; }
    utCheck(rowsOk,                      "počet řádků v CSV odpovídá");
    utCheck(chrono,                      "řádky jsou chronologicky (NVS před RTC)");
    utCheck(nvs1Sent == 150 && s1Sent == 112,  "S1: vše odesláno");
    utCheck(nvs2Sent == 150 && s2Sent == 112 && s2Fail == 0,
                                         "S2: starý řádek přeskočen, zbytek odeslán, nepočítá se jako selhání");
    utCheck(nvs3Sent == 0 && s3Sent == 0, "S3: NVS selhalo → RTC se neposílá (žádná ztráta starších dat)");
    utCheck(s3Fail == 1 && s3LastCode == 500, "S3: selhání započítáno");
    utCheck(nvsCount == FLASH_MAX && bufferCount == BUFFER_MAX,
                                         "nic se nesmazalo, dokud S3 nepotvrdí");

    // další odesílací boot: S3 už funguje
    mockS3Ok = true;
    uint8_t before = mockN;
    sendAllBuffered(-50);
    const uint8_t exp2[] = {150, 112};
    utCheck(mockRowsAre(before, exp2, 2), "S3 dožene frontu, S1/S2 nic znovu neposílají");
    utCheck(nvsCount == 0 && bufferCount == 0 &&
            nvs1Sent == 0 && nvs2Sent == 0 && nvs3Sent == 0 &&
            s1Sent == 0 && s2Sent == 0 && s3Sent == 0,
                                         "po potvrzení všemi servery se NVS i RTC vyprázdní");
    httpMock = nullptr;
}

// Spustí všechny testy, pak už jen opakuje souhrn (nevrací se)
void runUnitTests() {
    for (unsigned long t0 = millis(); !Serial && millis() - t0 < 5000; ) delay(10);  // čekej na monitor
    debugLevel = 1;
    Serial.println("\n╔══════════════════════════════════════╗");
    Serial.println("║  TEST_UNIT — úspory energie          ║");
    Serial.println("╚══════════════════════════════════════╝");
    Serial.println("  (RTC + NVS buffery se mažou)");

    testPowerLevels();
    testTimestamp();
    testNtpDue();
    testSendEvery();
    testUvSkip();
    testPowerLossCount();
    testOtaDue();
    testHttpBudget();
    testMergedSend();

    clearAllBuffers();
    powerLevel = 0; batFilt = 0.f; measSinceSend = 0;
    lastNTPTime = 0; msSinceNTP = 0;
    digitalWrite(PIN_I2C_PWR, LOW);

    while (true) {
        Serial.printf("\n[TEST_UNIT] %s — %u/%u testů OK  (vypni TEST_UNIT a nahraj znovu)\n",
                      utFails == 0 ? "VŠE PROŠLO" : "CHYBY!", utTotal - utFails, utTotal);
        delay(10000);
    }
}

#endif  // TEST_UNIT

// ========================================================================
// TEST_SIM — simulace na skutečných deep-sleep cyklech
// ========================================================================
//
// Napětí baterie se simuluje podle kroku: pokles SIM_V_START → SIM_V_MIN,
// pak vzestup na SIM_V_END a pár kroků držení. Periody měření (i min. spánek a
// interval NTP) jsou zkráceny SIM_TIME_SCALE× — při 60× trvá 1 min jen 1 s
// a 15 min jen 15 s. Celá simulace zabere zhruba 3–4 minuty.
// WiFi se připojuje skutečně (ověří se rychlé připojení a NTP), HTTP je simulované
// (pokud není SIM_REAL_SEND). Funguje i bez WiFi — pak se ověří jen logika.
// Po posledním kroku se vypíše tabulka a vyhodnocení (opakuje se každých 15 s).
// Simulace se znovu spustí resetem desky.
#ifdef TEST_SIM

#define SIM_TIME_SCALE    60       // zkrácení period (60 = 1 min → 1 s)
#define SIM_V_START       4.05f    // počáteční napětí (V)
#define SIM_V_MIN         3.40f    // nejnižší napětí (V)
#define SIM_V_END         4.10f    // konečné napětí (V)
#define SIM_V_STEP_DOWN   0.02f    // pokles na krok (V)
#define SIM_V_STEP_UP     0.04f    // vzestup na krok (V)
#define SIM_HOLD_STEPS    4        // kroků na konečném napětí (ustálení filtru)
#define SIM_MAX_STEPS     64
#define SIM_HTTP_DELAY_MS 150      // simulovaná doba odpovědi serveru

#define SIM_F_SEND     0x01   // pokus o odeslání
#define SIM_F_WIFI     0x02   // WiFi připojena
#define SIM_F_NTP      0x04   // NTP sync proběhl
#define SIM_F_FAST     0x08   // rychlé WiFi připojení
#define SIM_F_OVERRUN  0x10   // běh překročil periodu → min. spánek

struct SimRec {
    float    v;          // simulované napětí
    float    filt;       // filtrované napětí po kroku
    uint32_t ts;         // časové razítko měření
    uint32_t cycleMs;    // délka cyklu (běh + overhead + spánek)
    uint32_t elapsedMs;  // doba běhu
    uint8_t  lvl;        // úroveň napájení
    uint8_t  flags;
};
RTC_DATA_ATTR uint16_t simBoot = 0;
RTC_DATA_ATTR SimRec   simLog[SIM_MAX_STEPS];

static uint16_t simDownSteps() {
    return (uint16_t)((SIM_V_START - SIM_V_MIN) / SIM_V_STEP_DOWN + 0.999f);
}

static uint16_t simTotalSteps() {
    uint16_t up = (uint16_t)((SIM_V_END - SIM_V_MIN) / SIM_V_STEP_UP + 0.999f);
    uint16_t n  = simDownSteps() + 1 + up + SIM_HOLD_STEPS;
    return n > SIM_MAX_STEPS ? SIM_MAX_STEPS : n;
}

float simVoltage(uint16_t i) {
    uint16_t nd = simDownSteps();
    if (i <= nd) {
        float v = SIM_V_START - i * SIM_V_STEP_DOWN;
        return v < SIM_V_MIN ? SIM_V_MIN : v;
    }
    float v = SIM_V_MIN + (i - nd) * SIM_V_STEP_UP;
    return v > SIM_V_END ? SIM_V_END : v;
}

static int simHttpMock(const char*, const String&, uint8_t, String&) {
    delay(SIM_HTTP_DELAY_MS);
    return 200;
}

// První krok: čistý výchozí stav
void simBegin() {
    if (simBoot != 0) return;
    for (unsigned long t0 = millis(); !Serial && millis() - t0 < 3000; ) delay(10);
    Serial.printf("\n[SIM] START — %u kroků, periody zkráceny %u×, buffery se mažou\n",
                  simTotalSteps(), (unsigned)SIM_TIME_SCALE);
    clearAllBuffers();
    powerLevel = 0; batFilt = 0.f; measSinceSend = 0;
    // pevný výchozí čas → odesílání se řídí jen úrovní (ne chybějícím NTP);
    // msSinceNTP = interval → při prvním připojení proběhne skutečný NTP sync
    if (lastNTPTime == 0) lastNTPTime = 1767225600UL;   // 2026-01-01 00:00 UTC
    msSinceNTP = (uint64_t)NTP_SYNC_INTERVAL_SEC * 1000ULL;
}

static void simPrintTable(uint16_t n) {
    Serial.println("\n  krok  napětí  filtr   L   odesl  WiFi    NTP  běh ms  cyklus ms  čas");
    for (uint16_t i = 0; i < n; i++) {
        const SimRec& r = simLog[i];
        Serial.printf("  %3u   %.2f   %.3f  L%u   %-5s  %-6s  %-3s  %6lu  %8lu  %s%s\n",
                      i + 1, r.v, r.filt, r.lvl,
                      (r.flags & SIM_F_SEND) ? "ano" : "-",
                      (r.flags & SIM_F_WIFI) ? ((r.flags & SIM_F_FAST) ? "rychlá" : "OK")
                                             : ((r.flags & SIM_F_SEND) ? "chyba" : "-"),
                      (r.flags & SIM_F_NTP) ? "ano" : "-",
                      (unsigned long)r.elapsedMs, (unsigned long)r.cycleMs,
                      formatTimestamp(r.ts).c_str(),
                      (r.flags & SIM_F_OVERRUN) ? "  [přetaženo]" : "");
    }
}

static uint8_t simEvaluate(uint16_t n) {
    uint8_t fails = 0;
    auto chk = [&](bool ok, const char* name) {
        Serial.printf("  [%s] %s\n", ok ? "PASS" : "FAIL", name);
        if (!ok) fails++;
    };
    uint16_t nd = simDownSteps();

    // úroveň při poklesu jen roste, při vzestupu jen klesá
    bool monoDown = true, monoUp = true;
    uint8_t maxL = 0;
    for (uint16_t i = 0; i < n; i++) {
        if (simLog[i].lvl > maxL) maxL = simLog[i].lvl;
        if (i == 0) continue;
        if (i <= nd) { if (simLog[i].lvl < simLog[i - 1].lvl) monoDown = false; }
        else         { if (simLog[i].lvl > simLog[i - 1].lvl) monoUp   = false; }
    }
    chk(monoDown, "pokles napětí → úroveň jen roste");
    chk(monoUp,   "vzestup napětí → úroveň jen klesá");
    chk(maxL == POWER_LEVEL_COUNT - 1, "dosažena nejnižší úroveň (nejdelší perioda)");
    chk(simLog[n - 1].lvl == 0, "na konci zpět na L0");

    // přechody odpovídají prahům a hysterezi
    bool thrOk = true;
    for (uint16_t i = 1; i < n; i++) {
        uint8_t a = simLog[i - 1].lvl, b = simLog[i].lvl;
        float f = simLog[i].filt;
        if (b > a && !(f < POWER_LEVELS[b].vBelow)) thrOk = false;
        if (b < a && !(f > POWER_LEVELS[a].vBelow + BAT_HYST_V)) thrOk = false;
    }
    chk(thrOk, "přechody odpovídají prahům (dolů) a prahům + hysterezi (nahoru)");

    // odesílání přesně každé N-té měření podle aktuální úrovně
    bool sendOk = true; uint8_t cnt = 0; uint16_t attempts = 0;
    for (uint16_t i = 0; i < n; i++) {
        cnt++;
        bool expect = cnt >= POWER_LEVELS[simLog[i].lvl].sendEvery;
        bool did    = simLog[i].flags & SIM_F_SEND;
        if (expect != did) sendOk = false;
        if (did) { cnt = 0; attempts++; }
    }
    chk(sendOk, "odesílání každé N-té měření podle úrovně");
    Serial.printf("         (pokusů o odeslání: %u z %u měření)\n", attempts, n);

    // délka cyklu = perioda úrovně (zkrácená)
    bool perOk = true;
    for (uint16_t i = 0; i < n; i++) {
        if (simLog[i].flags & SIM_F_OVERRUN) continue;
        uint32_t expect = (uint32_t)POWER_LEVELS[simLog[i].lvl].periodSec * 1000UL / SIM_TIME_SCALE;
        if (simLog[i].cycleMs != expect) perOk = false;
    }
    chk(perOk, "délka cyklu odpovídá periodě úrovně");

    // časová razítka rostou o skutečnou délku cyklu
    bool tsOk = true;
    for (uint16_t i = 1; i < n; i++) {
        if (simLog[i - 1].flags & SIM_F_NTP) continue;   // po NTP syncu se čas může posunout
        int32_t d = (int32_t)(simLog[i].ts - simLog[i - 1].ts);
        int32_t e = (int32_t)(simLog[i - 1].cycleMs / 1000UL);
        if (d < e - 1 || d > e + 1) tsOk = false;
    }
    chk(tsOk, "časová razítka rostou o skutečnou délku cyklu (±1 s)");

    // rozpočet na síť
    uint32_t maxRun = 0;
    for (uint16_t i = 0; i < n; i++) if (simLog[i].elapsedMs > maxRun) maxRun = simLog[i].elapsedMs;
    chk(maxRun <= (NET_BUDGET_SEC + HTTP_TIMEOUT_SEC) * 1000UL,
        "žádný boot nepřekročil rozpočet na síť");
    Serial.printf("         (nejdelší běh: %lu ms)\n", (unsigned long)maxRun);

    // WiFi: rychlé připojení + NTP (jen pokud byla WiFi dostupná)
    uint16_t conn = 0, later = 0, fast = 0, ntp = 0;
    for (uint16_t i = 0; i < n; i++) {
        if (simLog[i].flags & SIM_F_NTP) ntp++;
        if (!(simLog[i].flags & SIM_F_WIFI)) continue;
        if (conn > 0) { later++; if (simLog[i].flags & SIM_F_FAST) fast++; }
        conn++;
    }
    if (conn == 0) {
        Serial.println("  [----] WiFi nedostupná — rychlé připojení a NTP neověřeno");
    } else {
        if (later > 0) chk(fast == later, "další připojení používají rychlou cestu (uložený kanál)");
        chk(ntp >= 1, "NTP sync proběhl");
        Serial.printf("         (připojení: %u, rychlých: %u/%u, NTP synců: %u)\n", conn, fast, later, ntp);
    }
    return fails;
}

static void simFinish() {
    uint16_t n = simBoot;
    simBoot = 0;   // reset desky spustí simulaci znovu
    clearAllBuffers();
    while (true) {
        for (unsigned long t0 = millis(); !Serial && millis() - t0 < 2000; ) delay(10);
        Serial.println("\n╔══════════════════════════════════════╗");
        Serial.println("║  TEST_SIM — výsledek simulace        ║");
        Serial.println("╚══════════════════════════════════════╝");
        simPrintTable(n);
        Serial.println();
        uint8_t fails = simEvaluate(n);
        Serial.printf("\n[TEST_SIM] %s  (reset = znovu, vypni TEST_SIM a nahraj pro běžný provoz)\n",
                      fails == 0 ? "VŠE PROŠLO" : "CHYBY!");
        delay(15000);
    }
}

// Záznam kroku — volá se před spánkem; po posledním kroku vyhodnotí a zastaví se
void simRecord(float v, bool sent, bool wifi, bool ntp, bool fast, bool overrun,
               uint32_t elapsedMs, uint32_t ts) {
    if (simBoot < SIM_MAX_STEPS) {
        SimRec& r  = simLog[simBoot];
        r.v         = v;
        r.filt      = batFilt;
        r.ts        = ts;
        r.cycleMs   = lastCycleMs;
        r.elapsedMs = elapsedMs;
        r.lvl       = powerLevel;
        r.flags     = (sent ? SIM_F_SEND : 0) | (wifi ? SIM_F_WIFI : 0) | (ntp ? SIM_F_NTP : 0)
                    | (fast ? SIM_F_FAST : 0) | (overrun ? SIM_F_OVERRUN : 0);
    }
    simBoot++;
    if (simBoot >= simTotalSteps()) {
        digitalWrite(PIN_I2C_PWR, LOW);
        simFinish();
    }
}

#endif  // TEST_SIM
