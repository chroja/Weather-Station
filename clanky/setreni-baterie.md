# Mlha, zima a prázdná baterie mě donutily překopat meteostanici

Na zdi domu pracuje od léta 2024 malá meteostanice, kterou jsem si sám postavil. Každou minutu změří počasí a výsledek pošle přes WiFi na internet, kde se z něj kreslí grafy. Jen záznamů teploty už tam má víc než 1,1 milionu. Nevede k ní žádný kabel, napájí ji jen baterie a solární panel.

V prosinci 2026 to přestalo stačit. Panel míří na sever, venku byla mlha a baterie vydržela jen asi 2 týdny. Chodit ke stanici každý týden s powerbankou se mi nechtělo. Upravil jsem proto její firmware, tedy program, který ji řídí.

Nejdřív ti bez odborných slov ukážu, co jsem změnil a jak to dopadlo. Technické podrobnosti jsou zvlášť na konci.

Jak stanice vznikla a z čeho je postavená, popisuju v článku [Meteostanice z obchodu mi nestačily. Tak jsem si postavil vlastní](stavba-meteostanice.md).

![Meteostanice v bílém lamelovém krytu na držáku na zdi domu, vedle ní solární panel a zespodu anténa](soubory/stanice-na-miste.jpg)

*Stanice na svém místě: kryt s lamelami, vlevo solární panel při pohledu zespodu.*

## Co mi vyžíralo baterii?

Skoro celou minutu stanice spí a nespotřebuje téměř nic. Baterii vybíjí hlavně chvíle, kdy se probudí a připojí k WiFi. A to dělala 1440krát za den.

Ušetřit se tedy dalo dvěma způsoby: být na WiFi kratší dobu, nebo se k ní připojovat méně často. Udělal jsem obojí.

## Šest vteřin vzhůru? Stačí necelé tři

Stanice posílá data na tři místa stejného serveru. Dřív se k němu pokaždé připojila znovu. Jako bys na poště po každém dopise odešel a vystál frontu od začátku. Teď zůstane u přepážky a podá všechny tři dopisy za sebou.

Spolu s několika menšími úpravami to stačilo, aby byla při odesílání vzhůru jen 2,9 vteřiny místo 6,4. V grafu je to vidět na žluté čáře:

![Graf z TMEP za 24 hodin: délka runu před polednem klesne zhruba z 6,5 s na 3 s](soubory/graf-delka-runu.png)

*Žlutá je doba, po kterou je stanice vzhůru. Před polednem 28. prosince spadla zhruba z 6,5 s na 3 s. Pozdější špičky jsou z testování.*

A drží se tam i další dny:

![Graf z TMEP za 3 dny: délka runu 28. prosince klesne zhruba z 6,5 s na 3 s a drží se, počet výpadků se od večera nemění](soubory/graf-3-dny.png)

*Stejný graf za 3 dny. Žlutá zůstává kolem 3 s, jen s občasnými krátkými špičkami. Modrá počítá výpadky a restarty: rostla při testování 28. prosince a od toho večera se nezměnila.*

## Trik, který znáš z telefonu

Když telefonu dochází baterie, začne šetřit. Stanice to teď umí taky. Čím slabší má baterii, tím méně často data odesílá, v krajním případě jen jednou za 30 minut.

O žádné měření přitom nepřijdu. Stanice měří pořád stejně, výsledky si zapamatuje a pak je pošle najednou. Graf se doplní zpětně, jen na něj chvíli počkám.

## Kam zmizelo 16 měření?

Čekat, až se baterie opravdu vybije, by trvalo dny. Naučil jsem proto stanici, aby vybitou baterii a výpadek WiFi jen předstírala. Zkouška trvá asi půl hodiny a spouští se tlačítkem přímo na desce. Když vše projde, LED bliká zeleně, při chybě červeně.

Šetření fungovalo, ale po dlouhém výpadku WiFi chybělo 16 z 91 měření. Stanice totiž uložená data posílala nadvakrát a server druhou zásilku odmítl. Teď posílá všechno v jedné a při další zkoušce dorazila všechna měření.

## 22 dní bez slunce? Zatím jen na papíře

Podle výpočtu asi 22 dní úplně bez slunce. Starému firmwaru vychází stejným výpočtem jen asi 9 dní. Ve skutečnosti ale vydržel asi 2 týdny. Nový tedy možná vydrží déle, než jsem spočítal, ale změřené to zatím nemám. Jestli se obejdu bez powerbanky, ukáže až zima.

Dalším krokem bude nahrávání firmwaru na dálku, abych k němu nepotřeboval kabel.

## Technické podrobnosti

Odsud dál je text pro ty, kdo si chtějí firmware nahrát nebo vědět, jak funguje uvnitř.

### Deska, čidla a paměť

Základem je deska [LaskaKit Meteo Mini](https://www.laskakit.cz/laskakit-meteo-mini/?variantId=10473) ve verzi 4.1 s čipem ESP32-C3. Čidlo [SHT40](https://www.laskakit.cz/laskakit-sht40-senzor-teploty-a-vlhkosti-vzduchu/) měří teplotu a vlhkost, [BME280](https://www.laskakit.cz/arduino-senzor-tlaku--teploty-a-vlhkosti-bme280/) tlak a [LTR390](https://www.laskakit.cz/laskakit-ltr390-uv-senzor/) světlo a UV záření. Z LTR390 se posílají surové hodnoty čidla, ne luxy ani UV index. Data jdou přes WiFi na [TMEP.cz](https://tmep.cz). Stanici napájí jen LiPol baterie (původně 900 mAh, teď přibližně 3000 mAh) a solární panel 5 V / 4 W.

Paměť je navržená asi na 7 dní bez WiFi. Starší data se v ní postupně průměrují po deseti minutách a po hodinách, každý záznam si nese původní čas. Tohle uměl firmware už dřív.

![Rozebraná meteostanice na stole, červená deska LaskaKit Meteo Mini v bílé krabičce](soubory/rozebrana-stanice.jpg)

*Rozebraná stanice na stole: deska LaskaKit Meteo Mini v krabičce, vedle ní čidla.*

### Šest úprav, které zkrátily cyklus

- **Rychlejší připojení k WiFi.** Stanice si pamatuje kanál a adresu routeru, takže síť nemusí hledat. Když to do 4 s nevyjde, připojí se běžným způsobem.
- **WiFi se připojuje už během měření.** Napětí baterie, teplota a vlhkost se změří ještě s vypnutou WiFi. Tlak a světlo se měří, zatímco se stanice připojuje.
- **Jedno zabezpečené spojení místo tří.** Data jdou na tři adresy TMEP. Dřív se pro každou navazovalo nové spojení HTTPS, teď druhá a třetí využijí to první.
- **Bez měření UV za šera.** Nejdřív se změří světlo. Když je ho málo, uloží se pro UV nula a měření je asi o 0,6 s kratší.
- **Přesný čas jednou za hodinu.** Mezi synchronizacemi stačí hodiny v ESP32, které běží i ve spánku.
- **Limit 45 s na síť.** Při potížích s připojením stanice pokus ukončí a data si nechá na později. Nevybíjí se tak dlouhým čekáním.

Celý cyklus je kratší o 55 %. Největší rozdíl udělalo společné spojení pro všechny tři adresy.

| Změřeno na desce | Před zrychlením | Po zrychlení |
| --- | --- | --- |
| Celý cyklus | 6433 ms | asi 2900 ms |
| Odeslání na všechny tři adresy | 3493 ms | asi 1200 ms |
| – první adresa | 1345 ms | 1084 ms |
| – druhá adresa | 1065 ms | 41 ms |
| – třetí adresa | 1083 ms | 61 ms |

Čísla jsou z výpisů několika cyklů s odesíláním na zkušební čidla, s nabitou baterií, dobrým signálem a při slabém světle. Hodnota 6433 ms už zahrnuje rychlejší připojení k WiFi a vynechané UV. Start samotného čipu výpis neměří. Ve dne bude cyklus kvůli měření UV o něco delší.

### Jak napětí baterie řídí odesílání

| Napětí baterie | Odeslání |
| --- | --- |
| od 3,80 V | každou minutu |
| pod 3,80 V | po 2 minutách |
| pod 3,70 V | po 5 minutách |
| pod 3,55 V | po 10 minutách |
| pod 3,45 V | po 15 minutách |
| pod 3,30 V | po 30 minutách |

Když stanice jen měří a k WiFi se nepřipojuje, je vzhůru asi 1,5 s. S odesláním to jsou zhruba 3 s a při větší dávce dat i víc.

Napětí se vyhlazuje a návrat k častějšímu odesílání přijde až o 0,05 V nad hranicí, aby stanice mezi úrovněmi nepřeskakovala. Všechny hranice se dají změnit v jedné tabulce v `config.h`.

### Jak jsem počítal výdrž

Výpočet je spíš pesimistický: bere jen 80 % kapacity baterie, odhadnutý odběr a panel, který vůbec nedobíjí.

| Výpočet pro nový firmware | 900 mAh | 3000 mAh |
| --- | --- | --- |
| Odesílání stále každou minutu | asi 5 dní | asi 16 dní |
| Odesílání podle napětí | asi 7 dní | asi 22 dní |

Prosincové asi 2 týdny a k nim vypočtených asi 9 dní platí pro starší firmware s baterií přibližně 3000 mAh.

### Testovací režim, menu a průběh testu

**Testovací režim** přepne odesílání na druhou sadu čidel na TMEP.

Nastavení přežije restart i odpojení baterie. Hodinové průměry ostrých dat, které ještě nebyly odeslané, počkají v paměti flash na návrat do ostrého režimu. Data z posledních hodin v paměti RTC se ale při přepnutí ztratí, protože se deska restartuje.

**Menu na jednom tlačítku** využívá tlačítko a barevnou LED na desce v4.1. Tlačítko se podrží při startu a LED každých 1,5 s změní barvu. Po uvolnění se vybraná akce ohlásí pětisekundovým blikáním. Dalším stiskem se dá během blikání zrušit. Menu má deset pozic, tři z nich jsou zatím volné:

| Délka stisku | Barva | Akce |
| --- | --- | --- |
| 0–1,5 s | zelená | běžný start |
| 1,5–3 s | růžová | zapnout nebo vypnout testovací režim |
| 3–4,5 s | střídavě modrá a červená | spustit celý test |
| 4,5–6 s | střídavě zelená a bílá | přenos ven: 10 minut počkat a pak začít měřit |
| 6–10,5 s | dvě střídající se barvy | tři volné pozice pro další funkce |
| 10,5–12 s | modrá | smazat přihlášení k WiFi |
| 12–13,5 s | azurová | smazat neodeslaná data |
| 13,5–15 s | bílá | tovární nastavení, WiFi zůstane |
| 15–16,5 s | červená | úplné tovární nastavení |

Dřív mělo menu čtyři akce. Resety a mazání jsou teď schválně až na konci. Výjimkou je přenos ven, který taky smaže neodeslaná data. Kdo tlačítko podrží ještě déle, nespustí nic. Žlutou a oranžovou jsem vynechal, protože se na této LED špatně rozeznávají.

![Animace: LED na desce při držení tlačítka postupně mění barvy podle pozice v menu](soubory/menu-led.gif)

*Výběr v menu při držení tlačítka. Barvy mění LED vlevo a na konci se vrátí na zelenou, kdy se nespustí nic. Zelená LED vpravo patří k nabíjení.*

[Celé video s výběrem v menu (MP4)](soubory/menu-led.mp4)

**Přenos ven** je pro chvíli, kdy stanici doma složím a nesu zpátky na zeď. Doma je tepleji, takže by první měření zkreslila graf. Po potvrzení se zapne ostrý režim, smažou se neodeslaná data a vynuluje se počet startů i výpadků napájení. Uložená WiFi zůstane.

Deska pak 10 minut neměří ani neodesílá, jen každé 2 s krátce blikne modře. Potom se sama restartuje a začne běžně měřit. RESET nebo odpojení baterie během čekání spustí celých 10 minut znovu. Čip totiž RESET nerozezná od připojení baterie.

Čekání se dá i odvolat. Během modrého blikání stačí podržet uživatelské tlačítko asi 4 s, dokud se modrá nezmění na růžovou. Stanice se restartuje, zapne testovací režim a hned začne posílat na testovací čidla. Když tlačítko pustím dřív, čekání běží dál. Smazaná data ani vynulovaná počítadla se už nevrátí. Zpátky do ostrého režimu vede růžová pozice v menu nebo nový přenos ven.

Přenos ven i jeho odvolání mám na desce vyzkoušené a obojí funguje.

**Celý test** jde spustit jen v testovacím režimu a s baterií nad 3,8 V. Nejdřív proběhnou rychlé kontroly, pak krátký a dlouhý výpadek WiFi a nakonec vybití a nabití baterie přes všechny úrovně odesílání. Výsledkem je tabulka ve výpisu.

Stanice při tom opravdu měří, odesílá a uspává se, simulované je jen napětí a výpadek WiFi. Aby test netrval hodiny, měří se každých 6 s místo 60 s a při dlouhém výpadku se data průměrují dřív než v běžném provozu.

Výpis z dlouhých testů ukládá do textového souboru malý nástroj pro Windows, který kvůli nim vznikl. Dnes je z něj samostatný projekt, zatím jen pro vlastní potřebu.

![Okno programu Záznam sériovky s výpisem jednoho cyklu stanice](soubory/zaznam-seriovky.png)

*Záznamník s výpisem jednoho cyklu. Stanice byla vzhůru 2845 ms, druhá a třetí adresa využily stejné spojení. Adresy čidel jsou začerněné.*

### Proč server data odmítl

Podle výpisu to vypadá, že TMEP porovnává čas dat s časem, kdy přijal předchozí dávku. Je to můj závěr z chování serveru, v dokumentaci TMEP jsem to nenašel. V testu šel nejdřív hodinový průměr z paměti flash a hned za ním druhá dávka s novějšími daty z paměti RTC. Teď všechna čekající data odcházejí na každou adresu v jedné dávce, od nejstarších.

V běžném provozu by se chyba projevila po výpadku delším než asi 8 hodin.

### Kompletní výsledky testu

Tabulka je z testu po opravě, prošlo všech 23 řádků. Deska byla při testu napájená z USB a doba běhu nezahrnuje start čipu, odhadem 0,3 s:

| Test | Podmínky | Průběh | Průměrná doba běhu desky | Výsledek |
| --- | --- | --- | --- | --- |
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

Čím víc řádků se posílá najednou, tím déle je stanice vzhůru. Víc odeslání na úrovni 3,750 V je v pořádku: napětí se vyhlazuje, takže se četnost změní až po několika měřeních.

![Graf napětí baterie z TMEP se třemi simulovanými propady na 3,2 V mezi 14. a 17. hodinou](soubory/graf-napeti-simulace.png)

*Napětí baterie na TMEP. Tři propady na 3,2 V mezi 14. a 17. hodinou jsou simulace, baterie se při nich doopravdy nevybíjela. Simulované vybití a nabití je z každého běhu testu jedno.*

Největší dávka v testu měla 30 řádků, do paměti se jich vejde až 262. Tak velkou dávku zatím vyzkoušenou nemám, stejně jako baterii, která slábne doopravdy.

### Než si firmware nahraješ

Firmware i s podrobným popisem je na GitHubu: [chroja/Weather-Station](https://github.com/chroja/Weather-Station/tree/main/FW_experimental). Ve vlastní stanici počítej s tímhle:

- **Upozornění na TMEP.** Při slabé baterii přicházejí data až s půlhodinovým zpožděním. Hlídání nedostupného čidla je potřeba nastavit na delší dobu.
- **Výpadek napájení.** Data, která čekají v paměti RTC, se při něm ztratí. Při nejdelším intervalu to může být až 30 minut měření.
- **Skoro prázdná baterie.** Firmware se při nízkém napětí sám nevypne.
- **Mazání dat tlačítkem.** Přenos ven, azurová, bílá a červená pozice smažou všechna neodeslaná data, i ta ostrá, která čekají na konec testovacího režimu.

Kód vychází z ukázkového firmwaru [LaskaKit Weather Station Mini](https://github.com/LaskaKit/Weather_Station_Mini), od té doby je z velké části přepsaný. Stejně jako on je pod licencí [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/deed.cs): můžeš ho používat, upravovat a sdílet, když uvedeš autora, nepoužiješ ho komerčně a upravenou verzi zveřejníš pod stejnou licencí.

Díky patří [LaskaKitu](https://www.laskakit.cz) za desku a čidla a Michalu Ševčíkovi za službu [TMEP.cz](https://tmep.cz).

**Jan Chromec (chroja)**
