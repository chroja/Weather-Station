# Meteostanice z obchodu mi nestačily. Tak jsem si postavil vlastní

Každou minutu se na zdi domu probudí malá krabička. Změří vzduch, světlo a tlak, pošle čísla na internet a za tři vteřiny zase spí. Nevede k ní žádné napájení, žije jen z baterie a ze slunce. Běží od léta 2024 a každá zima znovu prověří, jestli jsem ji naprogramoval dobře.

Tohle je její příběh: proč vznikla, jak funguje, co se na ní pokazilo a co ji ještě čeká. Žádné znalosti k němu nepotřebuješ. Podrobnosti pro ty, kdo programují nebo pájejí, jsou zvlášť na konci.

![Meteostanice v bílém lamelovém krytu na kovovém rameni na zdi domu, vedle ní solární panel a zespodu anténa](soubory/stanice-na-miste.jpg)

*Stanice na svém místě: vpravo lamelový kryt s anténou, vlevo solární panel při pohledu zespodu.*

## Co mi v obchodě nikdo nenabídl

Koupit stanici v obchodě by bylo rychlejší. Jenže já chtěl mít poslední slovo v tom, co bude měřit. Chtěl jsem jí taky kdykoli přidat další čidlo. A když se v ní něco rozbije, chci vyměnit jednu součástku, ne celou stanici.

Pak jsou tu data. Jedno číslo na displeji mi nestačí, zajímá mě křivka: co se dělo přes noc, za týden, za celou zimu. K tomu potřebuju mít naměřené hodnoty ve svých rukou a moct s nimi dál pracovat.

Nic z toho mi běžné komerční stanice nenabízely. IoT je ale můj koníček už 10 let a pořád se při něm učím něco nového, takže další krok byl jasný. Postavil jsem si vlastní.

## Co se skrývá v krabičce na zdi

Srdcem stanice je [LaskaKit Meteo Mini](https://www.laskakit.cz/laskakit-meteo-mini/?variantId=10473), česká deska velká asi jako krabička od zápalek, navržená přímo pro meteostanice. Je na ní malý počítač s WiFi i nabíječka baterie, ke které stačí připojit solární panel. K tomu tři čidla a zdroj energie:

| Díl | K čemu slouží |
| --- | --- |
| [LaskaKit Meteo Mini v4.1](https://www.laskakit.cz/laskakit-meteo-mini/?variantId=10473) | řízení, WiFi, nabíjení, tlačítko a barevná LED |
| [SHT40](https://www.laskakit.cz/laskakit-sht40-senzor-teploty-a-vlhkosti-vzduchu/) | teplota a vlhkost vzduchu |
| [BME280](https://www.laskakit.cz/arduino-senzor-tlaku--teploty-a-vlhkosti-bme280/) | atmosférický tlak |
| [LTR390](https://www.laskakit.cz/laskakit-ltr390-uv-senzor/) | intenzita světla a UV záření |
| LiPol baterie | původně 900 mAh, teď přibližně 3000 mAh |
| Solární panel 5 V / 4 W | dobíjení |

Krabičku má stanice na míru, protože větší baterie potřebovala víc místa. Bílému krytu z lamel se říká radiační štít a vychází z běžného modelu z internetu, který jsem si upravil. Stíní čidla před sluncem a deštěm, ale vzduch pustí dovnitř. Bez něj by teploměr v létě měřil hlavně to, jak se sám rozpálil.

Čidla sedí přímo na krabičce a před vlhkostí je chrání lak. Jen samotné snímače zůstaly volné, aby se k nim dostal vzduch.

![Otevřená bílá krabička s červenou deskou LaskaKit Meteo Mini, připojeným USB kabelem, baterií, solárním vstupem a čidly](soubory/rozebrana-stanice.jpg)

*Otevřená krabička na stole. Nahoře vstup ze solárního panelu a konektor antény, vlevo USB kabel pro nahrání firmwaru, vpravo čidla.*

Tím je hardware hotový. Zbývá to, kvůli čemu celá stanice vznikla: data.

## Devět čísel každou minutu

O křivky se stará česká služba [TMEP.cz](https://tmep.cz). Kreslí grafy, drží historii a ušetří mi spoustu práce. Jen záznamů teploty už tam mám víc než 1,1 milionu, takže je v čem listovat. Stanice jí posílá devět hodnot, rozdělených do tří skupin:

| Skupina | První hodnota | Druhá hodnota | Třetí hodnota |
| --- | --- | --- | --- |
| Počasí | teplota | relativní vlhkost | tlak |
| Světlo | intenzita světla | UV záření | absolutní vlhkost |
| Diagnostika | teplota čipu | počet výpadků napájení | délka předchozího běhu |

První dvě skupiny jsou o počasí. Třetí je o stanici samotné a je stejně důležitá. Když se v grafu prodlouží délka běhu, něco se nejspíš děje s WiFi. Když přibude výpadek napájení, mohla vynechat baterie. Ke stanici na zdi se s počítačem nedostanu, tohle je moje okno dovnitř.

Jenže každé odeslání stojí energii. A té má krabička na zdi jen tolik, kolik jí dá baterie a slunce.

## Tři vteřiny práce, zbytek spánek

Celý trik je v tom, že stanice skoro pořád spí. Probudí se, změří, uloží si výsledek, případně ho odešle a znovu usne. A tak dokola, 1440krát za den.

![Schéma jednoho cyklu: probuzení, měření, uložení a podle času buď odeslání přes WiFi, nebo spánek](soubory/cyklus-stanice.png)

*Jeden cyklus stanice, zjednodušeně. Kdy je čas odeslat, určuje napětí baterie.*

S odesláním je vzhůru zhruba 3 vteřiny, bez něj asi 1,5. Obojí je změřené na desce s dobrým signálem. Zbytek minuty nespotřebuje skoro nic.

## Vypadla WiFi? Stanici to nerozhodí

Stanice výpadek nebere jako tragédii. Měří dál a výsledky si pamatuje. Jakmile se připojí, pošle je i s původním časem. Díra v grafu se zpětně zaplní.

Paměť má malou, proto si počíná podobně jako člověk. Poslední hodinu zná minutu po minutě, dnešek v hrubších rysech a minulé dny už jen v přehledu:

| Jak staré je měření | Co si stanice pamatuje |
| --- | --- |
| přibližně poslední hodina | každou minutu |
| dalších asi 6 hodin | průměr za 10 minut |
| dalších asi 6 dnů | průměr za hodinu |

Podle výpočtu tak vydrží bez připojení asi týden. Opravdu týdenní výpadek vyzkoušený není, na desce prošel zkrácený test.

Bez internetu se tedy stanice týden obejde. Bez energie ne. Tím se dostáváme k zimě.

## Zima neodpouští ani vteřinu

V létě je slunce dost. V zimě se ale každá zbytečně probdělá vteřina počítá, protože energii není odkud doplnit. Teprve tehdy se ukáže, jak dobře je napsaný firmware, tedy program uvnitř stanice. Podle toho ho rok co rok vylepšuju. Motivaci mám jednoduchou: nechci k ní každý týden chodit s powerbankou.

Prosinec 2026 byl samá mlha a mraky a solární panel mířil na sever, takže skoro nedobíjel. S baterií kolem 3000 mAh stanice vydržela asi 2 týdny. Nejvíc energie přitom bere WiFi. Nový firmware ji proto šetří dvěma způsoby:

- **Pospíší si.** Celé probuzení i s odesláním se zkrátilo z 6,4 na 2,9 vteřiny.
- **Pozná, že jí docházejí síly.** S nabitou baterií odesílá každou minutu, se slábnoucí postupně až jednou za půl hodiny.

Podle výpočtu teď stanice vydrží úplně bez slunce asi 22 dní. Jestli to platí, ukáže až provoz. Podrobně jsem úpravy popsal v článku [Mlha, zima a prázdná baterie mě donutily překopat meteostanici](setreni-baterie.md).

## Čtyři chyby, které se dobře schovaly

Úspora energie je jen polovina práce. Druhou polovinou jsou chyby, které se u stolu neukážou. Tyhle čtyři jsou z posledního roku:

1. **Stanice žila v jiném čase.** Každé probuzení trvalo o chloupek déle, než s čím počítala. Za 16 hodin se rozešla se skutečným časem asi o minutu.
2. **Místo UV chodila nula.** Program si pro výsledek přišel dřív, než ho čidlo stihlo změřit.
3. **Jedno staré měření ucpalo frontu.** Server ho odmítl jako zastaralé, stanice ho poslala znovu a tak pořád dokola. Naučil jsem ji proto odmítnuté měření přeskočit.
4. **Oprava schovala další chybu.** Po dlouhém výpadku WiFi stanice posílala data nadvakrát. Druhou dávku server odmítl jako starou a stanice ji přeskočila, přesně jak jsem ji to naučil. Data tiše zmizela.

Ta čtvrtá je nejzákeřnější, protože v grafu vypadá jen jako o něco delší výpadek. Našel ji až test, při kterém si stanice výpadek WiFi i vybitou baterii sama zahraje. Zmizelo v něm 16 z 91 měření. Po opravě dorazila všechna.

Každá taková oprava má ale háček: stanici musím sundat ze zdi a připojit kabelem k počítači.

## Příště už bez sundávání ze zdi

Proto je dalším krokem aktualizace na dálku. Není to tak snadné, jak to zní. Stanice skoro pořád spí, takže jí nejde nic poslat, kdykoli se mi zachce. Musí se po probuzení sama zeptat, jestli na ni něco nečeká. A kdyby se nová verze nepovedla, musí se umět vrátit k té staré, jinak ji stejně budu sundávat.

Do té doby má sundávání usnadnit nový režim přenos ven. Než stanici doma složím a odnesu zpátky na zeď, naměřila by teplo z pokoje. Stačí podržet tlačítko a stanice 10 minut neměří, jen krátce bliká modře. Teprve potom začne posílat data. Když si to rozmyslím, podržím tlačítko znovu. Čekání skončí a stanice hned posílá data na zkušební čidla místo ostrých. Obojí už mám na desce vyzkoušené a funguje to.

Přemýšlím také, že bych stanici ovládal z Home Assistantu, tedy z domácí automatizace. Vzdálenější nápad je vynechat venku WiFi úplně a posílat data úsporněji do druhé krabičky v domě. Zatím jsou to plány, ve firmwaru nic z toho není.

Nejbližší úkol je přitom nejjednodušší: nechat stanici běžet a zjistit, jestli zvládne zbytek zimy bez powerbanky.

## Chceš si postavit podobnou?

Firmware i s podrobným návodem je volně na GitHubu: [chroja/Weather-Station](https://github.com/chroja/Weather-Station). Tři rady předem:

- **Panel namiř na jih.** Severní strana v prosinci nestačila ani s větší baterií.
- **Zkoušej nanečisto.** Založ si na TMEP druhou sadu čidel jen pro testy, ať se pokusy nemíchají mezi skutečná měření.
- **Změř si baterii voltmetrem.** Každá deska měří napětí trochu jinak a stanice se podle něj rozhoduje, jak často odesílat.

## Technické podrobnosti

### Deska a čidla

Deska je ve verzi 4.1 s čipem ESP32-C3 a externí anténou. Čidla visí na jedné sběrnici I2C, propojená [kabely μŠup](https://www.laskakit.cz/--sup--stemma-qt--qwiic-jst-sh-4-pin-kabel-5cm/) kompatibilními s Qwiic a STEMMA QT, takže se další dá přidat bez pájení. Jejich napájení spíná jeden pin a ve spánku jsou úplně vypnutá.

BME280 umí i teplotu a vlhkost, obojí ale beru z SHT40 a z BME280 jen tlak.

### Co přesně stanice odesílá

Na každou ze tří adres jde CSV přes HTTPS, jeden řádek na měření. V každém řádku je i napětí baterie a síla signálu. Absolutní vlhkost (g/m³) se dopočítává z teploty a relativní vlhkosti.

Světlo a UV jsou surová čísla z LTR390, ne luxy a UV index. Na průběh dne stačí, s předpovědí je srovnávat nejde.

### Spánek a přesný čas

Program nemá žádnou hlavní smyčku. Celý běží v `setup()` a končí uspáním do deep sleep, po kterém čip startuje znovu od začátku. Co má spánek přežít, musí být v paměti RTC nebo ve flash.

Ve spánku deska odebírá 23 µA, to je údaj výrobce, sám jsem ho neměřil. Čas drží hodiny v čipu, které běží i ve spánku. Jednou za hodinu se srovnají přes NTP.

### Paměť na 262 záznamů

Jeden záznam má 40 bajtů. Do paměti RTC se jich vejde 112 (70 minutových a 42 desetiminutových), do flash dalších 150 hodinových. Když se vrstva naplní, 10 nejstarších minut se sloučí do jednoho záznamu a 6 desetiminutovek do hodiny. Flash přežije i vybitou baterii, RTC ne.

Každá adresa na TMEP má vlastní počítadlo přijatých řádků. Když jedna data nepřijme, opakuje se jen ona a u ostatních nevzniknou duplicity.

### Jak napětí baterie řídí odesílání

Četnost odesílání určuje jedna tabulka v `config.h`. První číslo je hranice napětí ve voltech, druhé říká, po kolika měřeních se odesílá:

```cpp
static const SendLevel SEND_LEVELS[] = {
    { 99.0f,  1 },   // od 3.80 V: každou minutu
    { 3.80f,  2 },
    { 3.70f,  5 },
    { 3.55f, 10 },
    { 3.45f, 15 },
    { 3.30f, 30 },   // pod 3.30 V: po 30 minutách
};
```

### Jak jsem se spletl v odhadu spotřeby

O firmwaru [psal v březnu 2026 Petr Šrámek na Chiptronu](https://chiptron.cz/dalsi-meteostanice-s-vymazlenym-firmware-se-spoustou-vylepseni/). V mé dokumentaci tehdy stál průměrný odběr 0,3 až 0,5 mA a výdrž v měsících. Dnešní výpočet dává při odesílání každou minutu asi 6 mA, tedy víc než desetkrát tolik. I to je ale výpočet s odhadnutými proudy, odběr změřený nemám.

### Příčiny a opravy čtyř chyb

**Čas** se počítal jako počet probuzení × 60 s, bez asi 60 ms startu čipu. Teď se čte přímo ze systémových hodin.

**UV:** LTR390 po přepnutí ze světla na UV ještě hlásilo hotový předchozí převod. První hodnota po přepnutí se teď zahazuje.

**Fronta:** TMEP na stará data vrací HTTP 400 s textem `older than last known value`. Podle něj firmware pozná, co má přeskočit.

**Dvě dávky:** hodinové průměry a novější data šly ve dvou POSTech. Podle chování serveru se čas řádků srovnává s časem přijetí předchozí dávky, v dokumentaci jsem to nenašel. Teď jde všechno v jednom POSTu od nejstarších.

### Plány

Na dálku půjde o OTA s návratem k předchozí verzi. Povely a výpis logu by šly přes MQTT. Úsporným přenosem do domu je myšlené ESP-NOW s vnitřní bránou v zásuvce.

### Licence a poděkování

Kód vychází z ukázky [LaskaKit Weather Station Mini](https://github.com/LaskaKit/Weather_Station_Mini) a je pod licencí [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/deed.cs). Můžeš ho používat, upravovat a sdílet, když uvedeš autora, nepoužiješ ho komerčně a upravenou verzi zveřejníš pod stejnou licencí.

Díky patří [LaskaKitu](https://www.laskakit.cz) za desku a čidla a Michalu Ševčíkovi za [TMEP.cz](https://tmep.cz) a za rychlou a věcnou podporu.

**Jan Chromec (chroja)**
