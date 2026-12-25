// ===================================================================
//  CuddleBuddy - Valentinstags-Edition (Firmware 1.0, DE / EN)
//  Board: Waveshare ESP32-S3-Touch-AMOLED-1.75 (CO5300, 466x466, QSPI)
//  Verbindung: Reiner Direktfunk (ESP-NOW) von Buddy zu Buddy
//              OHNE Bluetooth, OHNE WLAN-Passwort, OHNE Server/Cloud.
//
//  Bedienung am CuddleBuddy
//   Streicheln (Augen-Seite)            = Freude (wenn Emotionen An & Akku > 20%)
//   Kurzes Antippen (Augen-Seite)       = Suesses Reagieren (Herzen, Zwinkern ...)
//   Schuetteln (QMI8658 IMU)            = Kringel-Augen (Schwindel-Effekt)
//   Wischen links / rechts              = Augen <-> Wir <-> Tag <-> Geheim <-> Woche <-> Monat <-> Erfolge
//   Hoch- / Runter-Wischen              = Einstellungen (1/2 <-> 2/2, nochmal = Zurueck)
//   Doppeltippen (Augen/Wir/Erfolge)    = Paar-Uebersicht / Datum-Overlay
//   BOOT-Taste kurz / mittel / lang     = Augenform / Farbe / Drehung (90 Grad)
// ===================================================================
#include <Arduino_GFX_Library.h>
#include <Preferences.h>
#include <Wire.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>
#include <time.h>
#include <sys/time.h>
#include "TouchDrv.hpp"  // SensorLib: CST92xx Touch-Treiber
#ifndef CST92XX_SLAVE_ADDRESS
#define CST92XX_SLAVE_ADDRESS 0x5A
#endif
#define RTC_ADDR     0x51  // PCF85063 RTC auf dem gemeinsamen I2C-Bus
#define AXP2101_ADDR 0x34  // X-Powers AXP2101 PMIC auf dem gemeinsamen I2C-Bus

// ---------------------------------------------------- Hardware
#define LCD_CS    12
#define LCD_SCLK  38
#define LCD_SDIO0 4
#define LCD_SDIO1 5
#define LCD_SDIO2 6
#define LCD_SDIO3 7
#define LCD_RST   39
#define TP_INT    11
#define TP_RST    40
#define I2C_SDA   15
#define I2C_SCL   14
static const int16_t W = 466, H = 466;
// Falls das Bild leicht verschoben wirkt: hier 0 oder 6 probieren
#define COL_OFFSET 6
#define BOOT_PIN 0

Arduino_DataBus *bus = new Arduino_ESP32QSPI(LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3);
Arduino_CO5300 *panel = new Arduino_CO5300(bus, LCD_RST, 0, W, H, COL_OFFSET, 0, 0, 0);
Arduino_Canvas *gfx = nullptr;
TouchDrvCST92xx touch;

// ---------------------------------------------------- Display- & Augen-Konstanten
#define COL_BLACK 0x0000
#define COL_WHITE 0xFFFF
#define COL_GREY  0x7BEF
#define CX 233
#define CY 233
#define EYES_Y  (CY - 22)
#define MOUTH_Y (CY + 95)
#define EYE_DIST 92
#define EYE_RX   46
#define EYE_RY   62
#define BLINK_CLOSE 90
#define BLINK_HOLD  45
#define BLINK_OPEN  150

struct Rgb { uint8_t r, g, b; };
static const Rgb PALETTE[] = {
  {255, 110, 165},  // 0: Rose (Valentinstag Standard)
  {255, 122, 95},   // 1: Koralle
  {245, 58, 88},    // 2: Rubinrot
  {185, 118, 255},  // 3: Violett
  {70, 220, 255},   // 4: Cyan
  {255, 208, 70},   // 5: Warmgold
  {95, 240, 185},   // 6: Mint
  {255, 255, 255},  // 7: Weiss
};
static const int PAL_N = sizeof(PALETTE) / sizeof(PALETTE[0]);

static const char *PAL_NAMES_DE[8] = {"Ros\303\251", "Koralle", "Rubinrot", "Violett", "Cyan", "Warmgold", "Mint", "Wei\303\237"};
static const char *PAL_NAMES_EN[8] = {"Rose", "Coral", "Ruby Red", "Violet", "Cyan", "Warm Gold", "Mint", "White"};

static const int SPEC_COL_BASE = PAL_N;  // 8=Rosegold, 9=Sonnenuntergang, 10=Regenbogen
static const int SPEC_COL_N = 3;
static const char *SPEC_COL_NAMES_DE[3] = {"Ros\303\251gold", "Sunset", "Regenbogen"};
static const char *SPEC_COL_NAMES_EN[3] = {"Rose Gold", "Sunset", "Rainbow"};
static const uint8_t SPEC_COL_REQ[3] = {2, 4, 6};

static const int ACC_N = 6;  // 0=Keins, 1=Herz-Brille, 2=Herzen, 3=Rose, 4=Krone, 5=Halo
static const char *ACC_NAMES_DE[6] = {"Keins", "Herz-Brille", "Herzen", "Rose", "Krone", "Halo"};
static const char *ACC_NAMES_EN[6] = {"None", "Heart Glasses", "Hearts", "Rose", "Crown", "Halo"};
static const uint8_t ACC_REQ_LVL[6] = {1, 2, 3, 4, 5, 7};

static const int SHAPE_N = 4;
static const int MOUTH_N = 7;
static const char *SHAPE_NAMES_DE[4] = {"Oval", "Kreis", "Kapsel", "Katze"};
static const char *SHAPE_NAMES_EN[4] = {"Oval", "Circle", "Capsule", "Cat"};
static const char *MOUTH_LABELS_DE[7] = {"Katze", "Fledermaus", "L\303\244cheln", "Grinsen", "Zunge", "Staunen", "Flach"};
static const char *MOUTH_LABELS_EN[7] = {"Cat", "Bat", "Smile", "Grin", "Tongue", "Wow", "Flat"};

static const uint8_t BRI_VALS[3] = {90, 165, 255};
static const char *BRI_LABELS_DE[3] = {"Eco", "Mittel", "Hell"};
static const char *BRI_LABELS_EN[3] = {"Eco", "Medium", "Bright"};

static const char *MON_FULL_DE[12] = {"JANUAR", "FEBRUAR", "M\303\204RZ", "APRIL", "MAI", "JUNI", "JULI", "AUGUST", "SEPTEMBER", "OKTOBER", "NOVEMBER", "DEZEMBER"};
static const char *MON_FULL_EN[12] = {"JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY", "JUNE", "JULY", "AUGUST", "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER"};
static const char *WD_FULL_DE[7] = {"SONNTAG", "MONTAG", "DIENSTAG", "MITTWOCH", "DONNERSTAG", "FREITAG", "SAMSTAG"};
static const char *WD_FULL_EN[7] = {"SUNDAY", "MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY", "FRIDAY", "SATURDAY"};

static const char *IMPULSE_SHORT_DE[4] = {"Denk an dich", "Umarmung!", "Vermiss dich", "Zeit f\303\274r uns"};
static const char *IMPULSE_SHORT_EN[4] = {"Thinking of you", "Big Hug!", "Miss you", "Time for us"};
static const char *IMPULSE_MSG_DE[4] = {"Ich denk gerade an dich!", "Eine Riesen-Umarmung!", "Ich vermiss dich sehr!", "Zeit f\303\274r uns zwei!"};
static const char *IMPULSE_MSG_EN[4] = {"Thinking of you right now!", "Sending a giant hug!", "I miss you so much!", "Time for just us two!"};

enum Expr {
  E_NEUTRAL, E_HAPPY, E_SQUINT, E_STAR, E_SPIRAL, E_CROSS,
  E_SURPRISED, E_SKEPTIC, E_SLEEPY, E_ANGRY, E_SAD,
  E_LOVE, E_WINK, E_BLUSH, E_CURIOUS, E_LAUGH, E_SPARKLE,
  E_EXHAUSTED, E_COUNT
};
enum Page { P_EYES, P_PARTNER, P_DAILY, P_SECRET, P_WEEKLY, P_MONTHLY, P_ACHIEV, P_SETTINGS, P_COUNT };
static const int MAIN_PAGE_N = 7;  // Augen, Wir, Tag, Geheim, Woche, Monat, Erfolge

// ---------------------------------------------------- Paar-Level & 12 Erfolge
static const int LVL_N = 10;
static const int ACH_N = 12;
static const uint32_t LVL_XP[10] = {0, 80, 220, 420, 680, 1000, 1400, 1850, 2400, 3000};
static const char *LVL_TITLES_DE[10] = {
  "Funkenflug", "Lieblingsmensch", "Herz-Team", "Kuschel-Duo", "Alltags-Zauber",
  "Seelen-Partner", "Sternen-Paar", "Goldenes Herz", "Unzertrennlich", "Traumpaar"
};
static const char *LVL_TITLES_EN[10] = {
  "First Spark", "Favorite Person", "Heart Team", "Cuddle Duo", "Daily Magic",
  "Soul Partners", "Star Couple", "Golden Hearts", "Inseparable", "Dream Couple"
};

struct AchDef {
  const char *title;
  const char *desc;
};
static const AchDef ACH_DEFS_DE[12] = {
  {"Erster Schritt", "1. Paar-Quest erledigt"},
  {"Herz-Bote", "1. Herz gesendet"},
  {"Verbunden", "Partner-Buddy gekoppelt"},
  {"Amor-Geheimnis", "1. Geheim-Mission erledigt"},
  {"Tages-Trio", "Alle 3 Tages-Quests an 1 Tag"},
  {"Date-Profi", "1. Wochen-Quest erledigt"},
  {"Monats-Highlight", "1. Monats-Quest erledigt"},
  {"Fleissiges Duo", "5 Quests gemeinsam erledigt"},
  {"Herzens-Sammler", "15 Quests erledigt"},
  {"Liebes-Welle", "10 Herzen geteilt"},
  {"Seelen-Level", "Paar-Level 5 erreicht"},
  {"Traumpaar", "Level 10 oder 30 Quests"},
};
static const AchDef ACH_DEFS_EN[12] = {
  {"First Step", "1st couple quest done"},
  {"Heart Sender", "1st heart sent"},
  {"Connected", "Partner Buddy paired"},
  {"Secret Cupid", "1st secret mission done"},
  {"Daily Trio", "All 3 daily quests in 1 day"},
  {"Date Pro", "1st weekly quest done"},
  {"Monthly Star", "1st monthly quest done"},
  {"Cozy Duo", "5 quests completed"},
  {"Love Collector", "15 quests completed"},
  {"Heart Wave", "10 hearts shared"},
  {"Soul Level", "Reached couple level 5"},
  {"Dream Couple", "Level 10 or 30 quests"},
};

// ---------------------------------------------------- ESP-NOW Protokoll
static const uint32_t COUPLE_MAGIC = 0x43425544UL;  // "CBUD"
enum PacketType : uint8_t {
  PKT_PAIR_REQ   = 1,
  PKT_PAIR_ACK   = 2,
  PKT_PING       = 3,
  PKT_HEART      = 4,
  PKT_QUEST_SYNC = 5,
  PKT_DAYS_SYNC  = 6,
  PKT_DAY_ADV    = 7,
};
struct __attribute__((packed)) CouplePacket {
  uint32_t magic;
  uint8_t  type;
  uint8_t  val1;   // impulseIdx / kind (0=daily,1=weekly,2=monthly)
  uint8_t  val2;   // slot / dailyMask
  uint8_t  flags;
  uint32_t seed;   // pairSeed oder Absender-Info
  uint32_t data;   // daysTogether / periodKey
};
struct RxSlot {
  uint8_t src[6];
  CouplePacket pkt;
  bool used;
};
static const int RX_Q_N = 4;
static const uint8_t BROADCAST_MAC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// ---------------------------------------------------- Globaler Zustand
Preferences prefs;
static uint8_t lang = 0;
static bool langSetupActive = false;
static uint8_t rotK = 1;
static uint8_t colIdx = 0, eyeShape = 0, mouthSel = 0, accIdx = 0;
static uint8_t briLevel = 2;
static uint8_t page = P_EYES, setPage = 0, prevMainPage = P_EYES;
static Expr cur = E_NEUTRAL, nxt = E_NEUTRAL;
static bool blinking = false, swapPending = false, keepSide = false, touchOk = false, touching = false;
static bool rtcOk = false;
static bool pmuOk = false, battPresent = false, battCharging = false, lowBattMode = false;
static uint8_t battPct = 100, lowBattHits = 0;
static bool imuOk = false;
static uint8_t imuAddr = 0x6B;
static bool emotionsOn = true, mouthOn = false;
static float lid = 1.0f;
static int skepSide = 1;
static uint32_t blinkT0 = 0, nextBlink = 2500, exprUntil = 3000, nextGaze = 1000, lastFrame = 0, joyUntil = 0;
static float gx = 0, gy = 0, tx = 0, ty = 0;
static int lxLog = CX, lyLog = CY;

// Overlays & Meldungen
static bool dayOverlayActive = false;
static uint32_t dayOverlayAt = 0, lastGlobalTap = 0;
static uint8_t lastTapPage = P_EYES;
static bool heartOverlayActive = false;
static uint8_t heartImpulseIdx = 0;
static uint32_t heartOverlayAt = 0;
static bool questConfirmActive = false;
static uint8_t confirmKind = 0, confirmSlot = 0;  // kind: 0=daily, 1=weekly, 2=monthly, 3=secret
static bool secretRevealed = false;
static uint8_t prevPageDrawn = 255;
static uint32_t questCelebUntil = 0;
static uint16_t questCelebXp = 0;
static uint8_t questCelebOldLvl = 1, questCelebNewLvl = 1;
static char questCelebNote[48] = {0};
static char questCelebAch[48] = {0};
static char toastMsg[48] = {0};
static uint32_t toastUntil = 0;

// ESP-NOW Partner-Zustand
static bool espNowOk = false;
static bool paired = false;
static uint8_t myMac[6] = {0};
static uint8_t partnerMac[6] = {0};
static uint32_t pairSeed = 0;
static bool pairingActive = false;
static uint32_t pairingUntil = 0, lastPairTx = 0, lastPingTx = 0, lastPartnerSeen = 0;
static bool partnerOnline = false;
static uint8_t partnerDailyMask = 0;
static uint8_t partnerWeeklyDone = 0, partnerMonthlyDone = 0;
static int32_t partnerDailyDay = 0, partnerWeeklyKey = 0, partnerMonthlyKey = 0;
static bool partnerBadgePulse = false;
static uint32_t partnerBadgeUntil = 0;
static portMUX_TYPE espMux = portMUX_INITIALIZER_UNLOCKED;
static RxSlot rxQueue[RX_Q_N];
static volatile uint8_t rxWrite = 0, rxRead = 0;

// Paar-Fortschritt & Quests
static uint32_t qXp = 0;
static uint16_t qDoneD = 0, qDoneW = 0, qDoneM = 0, qDoneS = 0;
static uint16_t qHeartsSent = 0, qHeartsRecv = 0;
static uint16_t daysTogether = 1;
static uint16_t qAchBits = 0;
static uint8_t qDailyDoneMask = 0, qSecretDone = 0;
static uint8_t qWeeklyDone = 0, qMonthlyDone = 0;
static int32_t qLastD = 0, qLastW = 0, qLastM = 0, qLastS = 0;
static uint16_t qOffD = 0, qOffW = 0, qOffM = 0, qOffS = 0;
static uint8_t qSkipD[3] = {0, 0, 0};
static uint8_t qSkipW = 0, qSkipM = 0, qSkipS = 0;
static uint8_t achPage = 0;

// ---------------------------------------------------- Zweisprachige Quest-Datenbank (PROGMEM)
static const char * const Q_DAILY_DE[] PROGMEM = {
  "Haltet euch heute 3 Minuten lang ganz ruhig nur im Arm.",
  "Gebt euch einen langsamen Kuss ohne Handy in der Hand.",
  "Schaut euch 60 Sekunden lang tief in die Augen und l\303\244chelt.",
  "Sitzt 10 Minuten lang ganz eng aneinander auf dem Sofa.",
  "Massiert euch gegenseitig je 5 Minuten die Schultern.",
  "Sagt euch drei Dinge, die ihr am anderen besonders liebt.",
  "Geht heute bewusst Hand in Hand durch den Tag.",
  "Begr\303\274\303\237t euch beim Wiedersehen mit einer langen Umarmung.",
  "Schreibt euch eine liebe Kurznachricht einfach zwischendurch.",
  "Kuschelt euch 15 Minuten unter eine gemeinsame Decke.",
  "Bedankt euch f\303\274r eine kleine Sache aus dieser Woche.",
  "Streicht euch sanft durch die Haare oder \303\274ber die Wange.",
  "Macht euch ein ehrliches Kompliment \303\274ber euren Charakter.",
  "Tanzt im Wohnzimmer ganz langsam zu einem Lieblingslied.",
  "Legt euch den Kopf auf die Schulter und atmet gemeinsam aus.",
  "Sagt einander heute einmal bewusst, wie sicher ihr euch f\303\274hlt.",
  "Fl\303\274stert euch ein s\303\274\303\237es Wort ins Ohr, bevor ihr losgeht.",
  "W\303\244rmt euch gegenseitig die kalten H\303\244nde oder F\303\274\303\237e auf.",
  "Halte heute eine extra lange Gute-Nacht-Umarmung fest.",
  "Macht eine gemeinsame Kuschelpause nach einem langen Tag.",
  "Nehmt euch 5 Minuten nur f\303\274r N\303\244he, ohne \303\274ber Pl\303\244ne zu reden.",
  "Dr\303\274ckt euch fest, wenn einer kurz gestresst wirkt.",
  "Teilt euch heute ein Kissen beim Entspannen oder Lesen.",
  "Schenkt euch ein echtes L\303\244cheln, bevor das erste Wort f\303\244llt.",
  "Haltet beim Fernsehen oder Musikh\303\266ren die ganze Zeit H\303\244ndchen.",
  "Sagt dem anderen, was ihr an seinem Lachen am meisten m\303\266gt.",
  "Schlaft heute bewusst ein St\303\274ckchen n\303\244her beieinander ein.",
  "Gebt euch einen kleinen Stirnkuss als Zeichen von Geborgenheit.",
  "Genie\303\237t zusammen 5 Minuten Stille und sp\303\274rt nur eure N\303\244he.",
  "Sagt euch am Abend einen Satz, der heute gl\303\274cklich gemacht hat.",
  "Spielt eine schnelle Runde Schere, Stein, Papier um eine Aufgabe.",
  "Erz\303\244hlt euch den schlechtesten Witz, den ihr heute findet.",
  "Macht zusammen ein richtig albernes Grimassen-Selfie.",
  "Schlagt euch ein lustiges Geheimwort f\303\274r eure n\303\244chste Woche aus.",
  "Fordert euch zu 3 Minuten Blickduell ohne Lachen heraus.",
  "Erfindet gemeinsam einen ulkigen Spitznamen f\303\274r heute.",
  "Macht zusammen eine 1-Minuten-Tanzparty in der K\303\274che.",
  "Zeigt euch gegenseitig ein Video, das euch sicher zum Lachen bringt.",
  "Spielt eine Runde Stadt-Land-Fluss oder Ich sehe was, was du nicht.",
  "Macht einen verr\303\274ckten Handschlag als neues Paar-Begr\303\274\303\237ungsritual.",
  "Imitiert kurz liebevoll eine witzige Angewohnheit des anderen.",
  "Baut zusammen das h\303\266chste Kartenhaus oder Kissenfort.",
  "R\303\244t reihum das Lieblingslied des anderen nach 3 Sekunden Summen.",
  "Probiert heute eine kleine Zauber- oder Fang-Challenge zusammen.",
  "Malt euch in 60 Sekunden gegenseitig ein lustiges Strich-Portr\303\244t.",
  "Spielt eine Runde Tik-Tak-Toe auf Papier oder mit Gegenst\303\244nden.",
  "Erfindet eine kurze Quatsch-Geschichte, immer abwechselnd ein Satz.",
  "Singt ein bekanntes Lied absichtlich v\303\266llig \303\274bertrieben mit.",
  "Testet gemeinsam einen lustigen Zungenbrecher auf Zeit.",
  "Veranstaltet eine 2-Minuten-Kissen- oder Socken-Schlacht.",
  "Macht ein gemeinsames Foto im witzigsten Spiegel im Haus.",
  "\303\234berlegt euch ein gemeinsames Superhelden-Team-Motto.",
  "Spielt eine Runde Wortkette zu einem gemeinsamen Lieblingsthema.",
  "Lacht heute einmal bewusst \303\274ber einen kleinen Alltags-Patzer.",
  "Tanzt beim Aufr\303\244umen zu einem eurer alten Lieblingshits.",
  "Schreibt euch gegenseitig eine Mini-Reimzeile auf einen Zettel.",
  "Macht einen kurzen Wettbewerb: Wer balanciert ein Buch am l\303\244ngsten?",
  "\303\234berlegt euch einen witzigen Filmtitel f\303\274r euren heutigen Tag.",
  "Probiert eine witzige Foto-Pose, die ihr noch nie gemacht habt.",
  "Nehmt eine kurze Sprachnachricht mit \303\274bertriebenem Radio-Ton auf.",
  "Geht heute 20 Minuten zusammen spazieren, ganz ohne festes Ziel.",
  "Schaut euch gemeinsam den Sonnenuntergang oder die Abendwolken an.",
  "Macht einen kurzen Abstecher in eine Stra\303\237e, die ihr kaum kennt.",
  "Setzt euch 10 Minuten auf eine Parkbank und beobachtet die Welt.",
  "Sucht euch drau\303\237en einen sch\303\266nen Baum oder Ort als Paar-Foto.",
  "Dehnt euch heute zusammen 8 Minuten lang ganz entspannt.",
  "Geht zusammen ein Eis, einen Kaffee oder ein warmes Getr\303\244nk holen.",
  "Macht nach dem Abendessen eine kleine Runde um den Block.",
  "Atmet zusammen 3 Minuten tief auf dem Balkon oder am Fenster.",
  "Spielt drau\303\237en kurz Frisbee, Ball oder macht einen Zielwurf.",
  "Entdeckt heute eine Kleinigkeit im Viertel, die euch neu auff\303\244llt.",
  "Steigt gemeinsam irgendwo die Treppe hoch statt den Aufzug zu nutzen.",
  "Schaut euch abends zusammen die Sterne oder den Mond an.",
  "Macht einen kurzen Spaziergang zu zweit ohne Musik oder Podcasts.",
  "Sammelt unterwegs zwei h\303\274bsche Bl\303\244tter oder Steine als Andenken.",
  "Macht zusammen 15 lockere Kniebeugen oder eine kurze Yoga-Pause.",
  "Schaut in einem kleinen Laden oder Buchgesch\303\244ft nur zum St\303\266bern vorbei.",
  "Setzt euch bewusst ans Wasser, in den Garten oder ans offene Fenster.",
  "Geht heute mal zusammen einkaufen und lasst jeden ein Extra w\303\244hlen.",
  "Probiert eine neue kurze Lauf- oder Spazierroute in der N\303\244he aus.",
  "Macht eine kleine Fototour: jeder macht 3 Bilder vom anderen.",
  "Lauft heute barfu\303\237 ein paar Minuten \303\274ber Teppich oder Rasen.",
  "G\303\266nnt euch eine gemeinsame Sonnenpause drau\303\237en f\303\274r 10 Minuten.",
  "Geht Hand in Hand eine andere Seite des Parks oder Blocks entlang.",
  "Legt 15 Minuten die Handys weg und macht eine gemeinsame Mini-Wanderung.",
  "Besucht einen sch\303\266nen Aussichtspunkt oder eine Br\303\274cke ganz in der N\303\244he.",
  "Macht zusammen eine kurze Morgen- oder Abend-Streckrunde.",
  "Sucht euch eine Bank f\303\274r eine kurze gemeinsame Tagtr\303\244umer-Pause.",
  "Geht zu Fu\303\237 zu eurem n\303\244chsten kleinen Erledigungspunkt heute.",
  "Macht ein gemeinsames Schatten-Foto bei tiefstehender Sonne.",
  "Erz\303\244hlt euch eure sch\303\266nste Erinnerung aus eurem ersten Monat.",
  "Schaut zusammen 10 alte Fotos auf dem Handy an und schwelgt kurz.",
  "Fragt euch: Wor\303\274ber hast du dich diese Woche am meisten gefreut?",
  "Plant im Geiste euren perfekten freien Tag ohne Budget-Grenze.",
  "Sagt euch, welches Lied euch sofort an den anderen erinnert.",
  "\303\234berlegt gemeinsam ein kleines Ziel f\303\274r die n\303\244chsten 3 Monate.",
  "Teilt eine Sache, die euch heute ein wenig Mut gekostet hat.",
  "Nennt ein Abenteuer oder Reiseziel, das ihr zusammen erleben wollt.",
  "Erz\303\244hlt euch jeweils eine lustige Kindheitsgeschichte.",
  "Fragt euch ehrlich: Womit kann ich dir morgen den Tag vers\303\274\303\237en?",
  "Schreibt gemeinsam 3 Dinge auf, die ihr an eurem Team-Gef\303\274hl m\303\266gt.",
  "Tauscht eure Top-3-Filme oder -Serien f\303\274r gem\303\274tliche Abende aus.",
  "Erinnert euch an ein Hindernis, das ihr gemeinsam stark gemeistert habt.",
  "Sagt euch, wann ihr euch zuletzt besonders stolz auf einander f\303\274hltet.",
  "Spielt 3 Fragen: Was m\303\266chtest du dieses Jahr noch neu lernen?",
  "\303\234berlegt euch ein gemeinsames Ritual f\303\274r Sonntagmorgen.",
  "Teilt einen Traum, den ihr in den letzten Jahren hattet.",
  "Fragt euch: Was gibt dir nach einem harten Tag am meisten Ruhe?",
  "Schreibt heute eine gemeinsame Mini-Wunschliste f\303\274r den Fr\303\274hling.",
  "Erz\303\244hlt euch, was euer erster Eindruck vom anderen damals war.",
  "Sagt einander ein ehrliches Dankesch\303\266n f\303\274r etwas Selbstverst\303\244ndliches.",
  "W\303\244hlt zusammen einen Tag n\303\244chsten Monat f\303\274r einen kleinen Ausflug.",
  "Fragt euch: Welcher Moment zwischen uns bringt dich immer zum L\303\244cheln?",
  "\303\234berlegt gemeinsam, welches Rezept oder Restaurant ihr bald testet.",
  "Redet 15 Minuten bei Tee oder Wasser ganz ohne Bildschirme.",
  "Teilt eine kleine Sorge und h\303\266rt einander einfach nur liebevoll zu.",
  "Nennt 3 Eigenschaften, f\303\274r die ihr euch gegenseitig bewundert.",
  "Tr\303\244umt kurz gemeinsam \303\274ber euer Traum-Wochenende zu zweit.",
  "Lasst die Woche Revue passieren: Was war euer gemeinsames Highlight?",
  "Erz\303\244hlt euch vor dem Schlafen drei Dinge, f\303\274r die ihr dankbar seid.",
  "Bereitet euch zusammen eine sch\303\266ne Tasse Tee, Kakao oder Kaffee zu.",
  "Esst heute mindestens eine Mahlzeit zusammen am Tisch ohne Handy.",
  "Z\303\274ndet am Abend eine Kerze an und dimmt das Licht gem\303\274tlich.",
  "Teilt euch einen kleinen Lieblingssnack oder ein St\303\274ck Schokolade.",
  "H\303\266rt gemeinsam ein ganzes Album oder eine Playlist ganz in Ruhe.",
  "Kocht oder schneidet heute eine Mahlzeit Hand in Hand zusammen.",
  "R\303\244umt zusammen 10 Minuten auf, damit es danach richtig gem\303\274tlich ist.",
  "Legt eine gemeinsame Wohlf\303\274hl-Playlist mit 5 Lieblingssongs an.",
  "Macht euch ein sch\303\266nes Abend-Ritual mit Musik und warmem Licht.",
  "Deckt heute den Tisch einmal extra h\303\274bsch mit Servietten.",
  "Probiert zusammen ein Obst, Gew\303\274rz oder Getr\303\244nk, das ihr selten habt.",
  "Teilt euch eine ruhige Lese- oder Entspannungsstunde nebeneinander.",
  "Macht euch zusammen eine schnelle, liebevolle Fr\303\274hst\303\274cks-Sch\303\274ssel.",
  "Schaltet f\303\274r 30 Minuten alle Benachrichtigungen auf stumm.",
  "H\303\244ngt gemeinsam die Decken oder Kissen besonders gem\303\274tlich zurecht.",
  "G\303\266nnt euch ein kleines Picknick auf dem Wohnzimmerteppich.",
  "Schreibt euch eine gemeinsame Einkaufsliste mit einem Spa\303\237-Artikel.",
  "Genie\303\237t zusammen ein Fu\303\237bad, eine Handcreme oder eine kleine Pflegezeit.",
  "Macht abends zusammen die Fenster auf und l\303\274ftet f\303\274r frische Nachtluft.",
  "W\303\244hlt heute abwechselnd 2 Lieder aus, die gerade zur Stimmung passen.",
  "Stellt euch gegenseitig ein gro\303\237es Glas Wasser mit Zitrone hin.",
  "Schaut gemeinsam eine kurze Doku oder etwas Inspirierendes an.",
  "Probiert eine warme Abendmilch, Kr\303\244utertee oder goldene Milch zu zweit.",
  "Plant zusammen euer Lieblingsessen f\303\274r den n\303\244chsten freien Abend.",
  "Macht einen kleinen Couch-Kino-Abend mit Popcorn oder N\303\274ssen.",
  "Legt eure Handys 1 Stunde vor dem Schlafen gemeinsam weg.",
  "Verwandelt das Wohnzimmer kurz in euer Lieblings-Caf\303\251 mit Musik.",
  "R\303\244umt zusammen einen kleinen Wohlf\303\274hl-Platz auf, der euch Ruhe schenkt.",
  "Schneidet euch gemeinsam frisches Obst als kleinen bunten Teller.",
  "Genie\303\237t zusammen die letzten 10 Minuten des Tages ganz entspannt.",
};

static const char * const Q_DAILY_EN[] PROGMEM = {
  "Hold each other quietly in a warm hug for 3 full minutes.",
  "Share a slow kiss with no phones anywhere nearby.",
  "Look into each other's eyes for 60 seconds and smile.",
  "Sit close together on the couch for 10 calm minutes.",
  "Give each other a 5-minute shoulder massage.",
  "Name three things you especially love about each other.",
  "Make a point of holding hands today when you walk.",
  "Greet each other with an extra-long hug when reunited.",
  "Send a sweet short message just because in the middle of the day.",
  "Snuggle under one shared blanket for 15 minutes.",
  "Thank each other for one small thing from this week.",
  "Gently stroke each other's hair or cheek.",
  "Give an honest compliment about your partner's character.",
  "Slow-dance in the living room to a favorite song.",
  "Rest a head on a shoulder and exhale slowly together.",
  "Tell each other how safe you feel together today.",
  "Whisper something sweet before heading out today.",
  "Warm each other's cold hands or feet.",
  "Share an extra-long goodnight hug before sleep.",
  "Take a quick cuddle break after a busy day.",
  "Spend 5 minutes just being close with zero talk about plans.",
  "Offer a tight hug if one of you feels a bit stressed.",
  "Share one pillow while relaxing or reading today.",
  "Give a genuine smile before speaking your first word.",
  "Hold hands throughout a show or song today.",
  "Tell your partner what you love most about their laugh.",
  "Drift off a little closer together tonight.",
  "Share a gentle forehead kiss as a sign of warmth.",
  "Enjoy 5 minutes of quiet just feeling close.",
  "Before sleep, share one sentence about what felt good today.",
  "Play a quick round of rock, paper, scissors for a tiny chore.",
  "Share the cheesiest joke you can find today.",
  "Take one wonderfully goofy silly-face selfie together.",
  "Pick a funny secret code word for the week.",
  "Challenge each other to a 3-minute no-laugh staring contest.",
  "Invent a lighthearted nickname for each other just for today.",
  "Have a 1-minute spontaneous kitchen dance party.",
  "Show each other a clip guaranteed to get a laugh.",
  "Play a quick round of I Spy or a simple word game.",
  "Create a goofy secret handshake as your couple greeting.",
  "Playfully imitate one cute habit of each other.",
  "Build a mini pillow fort or card tower together.",
  "Hum 3 seconds of a song and guess the title in turns.",
  "Try a quick playful tossing or catching challenge.",
  "Sketch a funny 60-second stick-figure portrait of each other.",
  "Play a best-of-three game of tic-tac-toe on paper.",
  "Tell a silly story taking turns adding one sentence each.",
  "Belt out a familiar chorus way too dramatically together.",
  "Try a tricky tongue twister together on a timer.",
  "Have a gentle 2-minute pillow or rolled-sock battle.",
  "Snap a playful photo in the funniest mirror at home.",
  "Come up with your duo superhero team name and power.",
  "Play a word-chain game around a favorite topic.",
  "Laugh off one small everyday mishap together today.",
  "Tidy up for 5 minutes while dancing to throwback hits.",
  "Write a goofy two-line rhyme for each other on a scrap note.",
  "Mini contest: who can balance a book on their head longer?",
  "Invent a funny movie title for how your day went.",
  "Strike a totally new silly photo pose together.",
  "Record a playful voice note using an exaggerated radio voice.",
  "Take a relaxed 20-minute walk together with no strict destination.",
  "Watch the sunset or evening clouds side by side.",
  "Take a quick detour down a street you rarely walk.",
  "Sit on a park bench for 10 minutes just watching the world.",
  "Pick a pretty tree or spot outside for a quick couple photo.",
  "Do an easy 8-minute stretching session together.",
  "Go grab an ice cream, coffee, or warm drink together.",
  "Take a short evening loop around the block after dinner.",
  "Take 3 deep breaths together by an open window or balcony.",
  "Toss a ball or frisbee for a few playful minutes outside.",
  "Spot one small detail in your neighborhood you never noticed.",
  "Take the stairs together instead of the elevator today.",
  "Step out tonight to spot the moon or stars together.",
  "Take a short walk together with zero podcasts or music.",
  "Pick up two neat leaves or pebbles as a tiny keepsake.",
  "Do 15 easy squats or a short yoga flow side by side.",
  "Browse a small local shop or bookstore just for fun.",
  "Sit near water, in a garden, or beside an open window.",
  "Shop for groceries together and each pick one fun treat.",
  "Try a fresh short walking route near home today.",
  "Mini photo walk: each snap 3 candid shots of the other.",
  "Walk barefoot on soft grass or carpet for a few minutes.",
  "Share a quick 10-minute sunshine break outdoors.",
  "Explore the opposite side of your favorite park together.",
  "Leave phones tucked away for a 15-minute mini adventure.",
  "Visit a nearby bridge or little viewpoint together.",
  "Share a short morning or bedtime stretch routine.",
  "Find a quiet bench and spend 10 minutes daydreaming together.",
  "Walk together to your next quick errand today.",
  "Snap a cute shadow photo together in golden light.",
  "Share your favorite memory from your very first month together.",
  "Scroll through 10 old photos on your phone and reminisce.",
  "Ask each other: what made you smile most this week?",
  "Daydream your perfect free day together with no limits.",
  "Name one song that instantly reminds you of each other.",
  "Pick one small goal to look forward to in the next 3 months.",
  "Share one small thing that took a bit of courage today.",
  "Name a trip or adventure you want to take together someday.",
  "Swap one funny story from each of your childhoods.",
  "Ask honestly: what would make tomorrow easier or sweeter?",
  "List 3 things you love about being a team together.",
  "Share your top 3 cozy movies or shows for lazy nights.",
  "Recall a challenge you already overcame together.",
  "Share a recent moment you felt really proud of each other.",
  "Ask: what new skill or hobby would you love to try this year?",
  "Design a cozy Sunday morning ritual just for you two.",
  "Share a dream you have been carrying for a while.",
  "Ask: what helps you unwind fastest after a long day?",
  "Jot down a tiny shared bucket list for the coming season.",
  "Tell each other your honest first impression when you met.",
  "Say a heartfelt thank you for something easily overlooked.",
  "Pick one day next month to save for a mini outing.",
  "Ask: what shared moment always makes you smile?",
  "Choose a new recipe or cafe you want to try soon.",
  "Talk for 15 minutes over tea or water with zero screens.",
  "Share one small worry and just listen warmly without fixing.",
  "Name 3 traits you genuinely admire in each other.",
  "Picture your ideal relaxing weekend getaway together.",
  "Look back at the week: what was your favorite moment together?",
  "Before sleep, share 3 small things you are grateful for today.",
  "Brew a cozy cup of tea, cocoa, or coffee together.",
  "Share at least one meal at the table with no phones.",
  "Light a candle tonight and dim the lights for cozy vibes.",
  "Split a favorite snack or a square of chocolate together.",
  "Listen peacefully to a favorite playlist or album side by side.",
  "Prep or cook one meal together as a kitchen team.",
  "Tidy for 10 minutes together so your space feels extra calm.",
  "Build a feel-good shared playlist with 5 favorite songs.",
  "Create a soothing evening vibe with soft music and warm light.",
  "Set the table a little nicer today just for the two of you.",
  "Try a fruit, spice, or drink you rarely have together.",
  "Enjoy a calm parallel reading or resting hour side by side.",
  "Whip up a quick, loving breakfast bowl together.",
  "Mute all notifications for 30 peaceful minutes together.",
  "Fluff the blankets and pillows for an extra-cozy couch.",
  "Have a cute mini picnic right on the living room rug.",
  "Add one fun surprise treat to your shared grocery list.",
  "Share a quick hand-cream break or relaxing pamper moment.",
  "Open the windows together tonight for crisp fresh air.",
  "Take turns picking 2 songs that match the mood right now.",
  "Pour each other a cool glass of water with lemon.",
  "Watch a short inspiring clip or mini documentary together.",
  "Share a mug of herbal tea or warm spiced milk tonight.",
  "Plan your favorite comfort meal for your next free night.",
  "Host a mini couch cinema night with popcorn or nuts.",
  "Park both phones away together 1 hour before bed.",
  "Turn the living room into your favorite cafe with soft jazz.",
  "Refresh one tiny corner at home that brings you calm.",
  "Slice up fresh fruit into a colorful plate to share.",
  "Wind down the last 10 minutes of the day calmly together.",
};

static const char * const Q_SECRET_DE[] PROGMEM = {
  "Verstecke heute einen kleinen lieben Zettel in Tasche oder Portemonnaie.",
  "Mach deinem Partner ungefragt sein Lieblingsgetr\303\244nk fertig.",
  "Schreib ein unerwartetes, ganz ehrliches Kompliment per Nachricht.",
  "\303\234bernimm heimlich eine l\303\244stige Mini-Aufgabe, die anstand.",
  "Besorge beim Einkaufen seine liebste kleine S\303\274\303\237igkeit oder Frucht.",
  "Lege heute ein kleines Herz aus Papier oder M\303\274nzen auf den Nachttisch.",
  "Stell eine h\303\274bsche Blume oder einen Zweig in ein kleines Glas.",
  "Schick deinem Partner ein altes gemeinsames Lieblingsfoto mit einem Satz.",
  "Leg abends die Kuscheldecke schon ordentlich f\303\274r euch bereit.",
  "Schreib auf den Badezimmerspiegel oder einen Post-it: Ich liebe dich.",
  "Biete heute von dir aus eine 10-Minuten-R\303\274ckenmassage an.",
  "Stelle heute abends das Ladeger\303\244t und ein Glas Wasser ans Bett.",
  "\303\234berrasche deinen Partner mit seinem absoluten Lieblingssnack.",
  "Lass deinen Partner heute ohne Diskussion den Film oder das Essen w\303\244hlen.",
  "Mach einen kleinen extra Handgriff in der K\303\274che, bevor er es merkt.",
  "H\303\266r heute extra aufmerksam zu, ohne zu unterbrechen oder Tipps zu geben.",
  "Schick heute eine kurze Sprachnachricht, nur um seine Stimme zu loben.",
  "W\303\244rme das Handtuch oder die Hausschuhe kurz vor, bevor er kommt.",
  "Lobe deinen Partner heute vor Freunden, Familie oder per Nachricht.",
  "Speichere drei neue Lieder ab, die deinem Partner sicher gefallen.",
  "Bereite morgens heimlich den Kaffee oder Tee schon fertig vor.",
  "Erinnere deinen Partner an etwas Tolles, das er k\303\274rzlich geschafft hat.",
  "R\303\244um kurz heimlich seinen Jacken-, Schuh- oder Schreibtisch-Platz auf.",
  "Plan ein kleines Mini-Date f\303\274rs n\303\244chste freie Wochenende im Kopf vor.",
  "Lege heute einen kleinen Zettel in die Schuhe oder unter das Kissen.",
  "Frag heute einfach: Was kann ich dir abnehmen, damit du durchatmest?",
  "\303\234berrasche deinen Partner mit einer unerwarteten langen Umarmung von hinten.",
  "Bestelle oder koche heute heimlich eines seiner Lieblingsgerichte.",
  "Sammel 3 Gr\303\274nde auf Papier, warum du stolz auf ihn bist.",
  "Mach heute ein sch\303\266nes ungestelltes Foto von deinem Partner beim Lachen.",
  "Schick mitten am Tag: Ich freue mich schon riesig auf dich heute Abend.",
  "Biete eine gemeinsame Fahrt oder Erledigung an, damit er Pause hat.",
  "Schenk deinem Partner heute 30 Minuten ungest\303\266rte Me-Time.",
  "Erstelle eine kleine Playlist mit 5 Songs, die an euch erinnern.",
  "Stell heute eine Kerze oder h\303\274bsches Licht f\303\274r seine R\303\274ckkehr an.",
  "Sag heute einmal extra laut Danke f\303\274r eine Sache, die oft untergeht.",
  "Schmier deinem Partner heimlich ein leckeres Brot oder Snack-Teller.",
  "Versteck einen kleinen Gutschein f\303\274r einmal Kochen oder Massage.",
  "Lass deinen Partner heute zuerst unter die warme Decke schl\303\274pfen.",
  "Bring heute ohne Anlass eine kleine Aufmerksamkeit vom Weg mit.",
  "Schreib auf, was dich als Erstes an deinem Partner fasziniert hat.",
  "\303\234berrasche ihn mit einem ehrlichen: Mit dir f\303\274hlt sich alles leichter an.",
  "Mach heute eine Sache fertig, die du schon l\303\244nger aufgeschoben hast.",
  "Halt deinem Partner heute ganz charmant die T\303\274r und den Mantel auf.",
  "\303\234berrasch ihn nach Feierabend mit seinem Lieblingslied \303\274ber die Box.",
  "Streichele deinem Partner heute 3 Minuten lang ganz sanft den R\303\274cken.",
  "Notiere eine lustige Erinnerung an euch und erz\303\244hl sie abends.",
  "Richte die Kissen im Bett oder Sofa extra flauschig her.",
  "L\303\244chle deinem Partner heute bewusst lange zu, wenn er etwas erz\303\244hlt.",
  "Pack heimlich eine kleine Nascherei in seine Arbeits- oder Sporttasche.",
  "Sag deinem Partner heute, wie gut er in einem Outfit aussieht.",
  "Nimm deinem Partner heute das Aufr\303\244umen nach dem Essen ab.",
  "Reiche deinem Partner heute unaufgefordert ein gro\303\237es Glas Wasser.",
  "Schick ein s\303\274\303\237es Meme, das perfekt zu eurem Humor passt.",
  "Sag abends vor dem Einschlafen leise, warum du ihn heute mochtest.",
  "Finde einen kleinen Spruch oder Vers und steck ihn in ein Buch.",
  "\303\234bernimm heute die komplette Planung f\303\274rs n\303\244chste gemeinsame Essen.",
  "Gib deinem Partner heute einfach so einen langen Kuss auf die Stirn.",
  "Frag nach einem Detail aus seinem Tag, \303\274ber das er noch nicht sprach.",
  "Organisiere heute schon alles f\303\274r ein gem\303\274tliches n\303\244chstes Wochenende.",
  "Stell die Schuhe deines Partners ordentlich bereit und w\303\244rm sie leicht.",
  "Schreib deinem Partner heute drei Worte, die euch beschreiben.",
  "Lass deinen Partner heute den besten Platz auf dem Sofa haben.",
  "\303\234berrasche ihn beim Heimkommen mit einem richtig fr\303\266hlichen Empfang.",
  "W\303\244hle heute ein Getr\303\244nk, das ihr schon lange nicht mehr zusammen hattet.",
  "Erinnere deinen Partner sanft daran, heute kurz durchzuatmen.",
  "G\303\266nn ihm heute beim Aufwachen 10 Minuten extra Ruhe.",
  "Hinterlasse eine kleine positive Nachricht am K\303\274hlschrank oder Spiegel.",
  "Kauf oder pfl\303\274ck eine einzelne Blume, einfach nur weil heute heute ist.",
  "Sag deinem Partner heute: Ich bin richtig froh, dass wir uns haben.",
  "Mach heute abends schon das Bett gem\303\274tlich und l\303\274fte vorher durch.",
  "\303\234berrasche ihn mit einem kleinen selbst gemachten Nachtisch.",
  "Schenk deinem Partner heute eine besonders ruhige, volle Aufmerksamkeit.",
  "Nimm dir heute bewusst vor, kein einziges Mal mit dem Handy zu st\303\266ren.",
  "Plan eine kleine \303\234berraschung f\303\274r den n\303\244chsten Tag, die er erst morgen merkt.",
};

static const char * const Q_SECRET_EN[] PROGMEM = {
  "Slip a tiny sweet note into their bag, coat pocket, or wallet.",
  "Make your partner's favorite drink before they even ask.",
  "Send an unexpected, deeply honest compliment by message.",
  "Secretly finish one small chore that was waiting to be done.",
  "Grab their favorite little treat or fruit while out shopping.",
  "Leave a tiny paper heart or folded note on their nightstand.",
  "Put one pretty flower or green sprig in a small glass.",
  "Send a favorite old photo of you two with one loving line.",
  "Have the cozy blanket neatly laid out and ready tonight.",
  "Leave a sticky note on the mirror saying I love you.",
  "Offer a relaxed 10-minute back massage out of nowhere.",
  "Set out a fresh glass of water and their charger by the bed.",
  "Surprise them with their absolute favorite snack today.",
  "Let them pick tonight's movie or dinner with zero debate.",
  "Knock out one small kitchen chore before they notice.",
  "Listen extra closely today without interrupting or fixing.",
  "Send a short voice note just to praise something about them.",
  "Warm up their towel or slippers shortly before they get back.",
  "Praise your partner kindly to a friend or family member today.",
  "Queue up 3 new songs you know your partner will adore.",
  "Prep morning coffee or tea quietly before they wake up.",
  "Remind your partner of something awesome they pulled off lately.",
  "Quietly tidy up their coat, shoe, or desk corner.",
  "Brainstorm a cute mini-date idea for your next free weekend.",
  "Tuck a little loving note under their pillow or inside a shoe.",
  "Simply ask: what can I take off your plate so you can breathe?",
  "Surprise them with an unexpected long hug from behind.",
  "Cook or order one of their all-time favorite meals.",
  "Write down 3 reasons you are truly proud of your partner.",
  "Snap a candid photo of your partner laughing genuinely.",
  "Send midday: I am really looking forward to seeing you tonight.",
  "Offer to run one errand so your partner gets a real break.",
  "Gift your partner 30 minutes of uninterrupted me-time today.",
  "Build a mini playlist of 5 songs that remind you of them.",
  "Light a candle or warm lamp right before they walk in.",
  "Say a warm extra thank you for something that often goes unnoticed.",
  "Make them a tasty snack plate or sandwich out of the blue.",
  "Hide a tiny homemade voucher for one dinner or massage.",
  "Let your partner have the warmest side of the blanket tonight.",
  "Pick up a tiny thoughtful treat on your way home just because.",
  "Write down the first thing that ever fascinated you about them.",
  "Surprise them with: everything feels lighter with you around.",
  "Finish one small task you have been putting off for a while.",
  "Charmingly hold the door and grab their jacket today.",
  "Play their favorite song as they walk through the door.",
  "Give your partner a calm, gentle 3-minute back rub.",
  "Write down a funny memory of you two and tell it tonight.",
  "Fluff the bed or couch pillows extra cozy just for them.",
  "Hold a warm smile while they tell you about their day.",
  "Sneak a little favorite treat into their work or gym bag.",
  "Tell your partner sincerely how great their outfit looks.",
  "Take care of cleanup after dinner all by yourself today.",
  "Bring them a big glass of water without being asked.",
  "Send a cute meme that matches your inside humor perfectly.",
  "Whisper before sleep one reason you loved them today.",
  "Slip a sweet quote or tiny line inside a book they read.",
  "Handle the full plan for your next meal together.",
  "Give them a gentle lingering forehead kiss just because.",
  "Ask about one detail of their day they haven't mentioned yet.",
  "Prep one small thing ahead for a relaxed weekend together.",
  "Line up their shoes neatly right by the door.",
  "Send them just three words that describe you two best.",
  "Give your partner the very best spot on the couch tonight.",
  "Greet them at the door with genuine big excitement.",
  "Surprise them with a drink you two haven't had in ages.",
  "Gently remind your partner to pause and take a deep breath.",
  "Let them enjoy 10 extra quiet minutes waking up today.",
  "Leave a cheerful note on the fridge or bathroom mirror.",
  "Bring or pick a single flower just because today is today.",
  "Tell them sincerely: I am so glad it is you and me.",
  "Air out the bedroom and turn down the blankets nicely tonight.",
  "Surprise them with a quick homemade little dessert.",
  "Give your partner calm, undivided attention with no screen.",
  "Silently vow not to check your phone once while talking tonight.",
  "Set up a tiny surprise they will only discover tomorrow morning.",
};

static const char * const Q_WEEKLY_DE[] PROGMEM = {
  "Plant einen gemeinsamen handyfreien Date-Abend diese Woche.",
  "Kocht zusammen ein Rezept, das ihr noch nie ausprobiert habt.",
  "Geht zusammen in ein neues Caf\303\251 oder eine neue B\303\244ckerei.",
  "Macht einen entspannten Spieleabend zu zweit.",
  "Geht zusammen mindestens 45 Minuten in der Natur spazieren.",
  "Gestaltet gemeinsam einen kleinen Kino-Abend mit Wunschfilm.",
  "Schreibt euch beide einen kurzen Brief f\303\274rs n\303\244chste Quartal.",
  "Macht eine gemeinsame Fototour und druckt oder w\303\244hlt euer Lieblingsbild.",
  "Backt zusammen etwas S\303\274\303\237es oder Herzhaftes nach Lust und Laune.",
  "Fr\303\274hst\303\274ckt an einem Morgen ganz entspannt und ausgedehnt zusammen.",
  "Erstellt zusammen eure pers\303\266nliche Paar-Bucket-List mit 10 Punkten.",
  "Besucht einen Markt, Flohmarkt oder kleinen Kunsthandwerker-Laden.",
  "Tauscht eure Handys f\303\274r eine Stunde gegen ein Buch oder Musik.",
  "G\303\266nnt euch zusammen ein kleines Wellness-Programm zu Hause.",
  "Entdeckt einen Park, See oder Stadtteil, in dem ihr selten seid.",
  "Schaut zusammen Fotos aus einem fr\303\274heren Urlaub oder Jahr an.",
  "Macht ein Picknick - drau\303\237en bei Sonne oder drinnen auf Decken.",
  "Probiert gemeinsam ein neues Hobby oder ein kleines DIY-Projekt.",
  "Macht einen Themenabend (z. B. Italien, Tapas oder Retro-Filme).",
  "Legt diese Woche gemeinsam 30 Minuten lang eure Lieblingsmusik auf.",
  "Schreibt auf Zettel 5 Dinge, f\303\274r die ihr euch diese Woche dankt.",
  "Geht abends noch einmal raus f\303\274r einen kurzen Nachtspaziergang.",
  "Ladet gemeinsam Freunde ein oder genie\303\237t bewusst einen Abend nur zu zweit.",
  "Sucht zusammen eine neue Serie oder Doku aus, die ihr teilt.",
  "Macht zusammen einen kleinen Fr\303\274hjahrs- oder Gem\303\274tlichkeits-Putz mit Musik.",
  "Probiert diese Woche ein Restaurant oder Lieferessen aus einem neuen Land.",
  "Plant im Kalender schon ein gemeinsames Highlight f\303\274r n\303\244chsten Monat.",
  "Lest euch gegenseitig 10 Minuten aus einem Buch oder Artikel vor.",
  "Macht eine gemeinsame Fahrrad-, Roller- oder lange Spaziertour.",
  "Schaut gemeinsam den Sonnenaufgang oder Sonnenuntergang bewusst an.",
  "\303\234berrascht euch gegenseitig mit einem kleinen Budget-Limit (z. B. 5 Euro).",
  "Macht diese Woche einen bewussten Dankbarkeits-Talk bei Kerzenschein.",
  "Probiert zusammen ein kreatives Mini-Projekt (Malen, Basteln, Foto).",
  "G\303\266nnt euch einen komplett faulen Nachmittag ohne Wecker und Pflichten.",
  "Entdeckt gemeinsam ein neues Brett-, Karten- oder Kooperationsspiel.",
  "Schlie\303\237t die Woche ab, indem ihr euch drei sch\303\266ne Momente erz\303\244hlt.",
};

static const char * const Q_WEEKLY_EN[] PROGMEM = {
  "Plan one shared phone-free date night this week.",
  "Cook a brand-new recipe together that neither has tried.",
  "Visit a new cafe or cozy bakery together.",
  "Host a relaxed game night just for the two of you.",
  "Take at least a 45-minute nature walk side by side.",
  "Throw a cozy home movie night with a picked favorite.",
  "Both write a short letter to read next season.",
  "Go on a mini photo walk and pick your favorite shot.",
  "Bake something sweet or savory together from scratch.",
  "Enjoy a slow, unhurried breakfast together one morning.",
  "Create a shared couple bucket list with 10 ideas.",
  "Stroll through a local market, flea market, or little shop.",
  "Trade screens for books, vinyl, or soft music for an hour.",
  "Do an easy at-home spa or relaxation evening together.",
  "Explore a park, lake, or neighborhood you rarely visit.",
  "Flip through old vacation or throwback photos together.",
  "Have a picnic outdoors in the sun or inside on blankets.",
  "Try a tiny new hobby or fun DIY project together.",
  "Pick a fun themed dinner night like Italy or tapas.",
  "Spin your favorite records or playlist for 30 calm minutes.",
  "Write down 5 moments from this week you thank each other for.",
  "Step out for a quiet, cozy late-evening walk together.",
  "Host a friend or protect one night purely for just you two.",
  "Start a brand-new show or documentary you only watch together.",
  "Do a quick upbeat home reset together with loud music.",
  "Try food from a cuisine neither of you had recently.",
  "Put one fun shared outing on the calendar for next month.",
  "Take turns reading aloud for 10 minutes from a book.",
  "Go on a relaxed bike, scooter, or long scenic walk.",
  "Catch a sunrise or sunset intentionally side by side.",
  "Surprise each other with a tiny gift under a small budget.",
  "Share a warm gratitude chat by candlelight this week.",
  "Try a quick creative session together like sketching or crafts.",
  "Take one totally lazy afternoon with no alarms or chores.",
  "Try a new card, board, or cooperative game together.",
  "Close the week sharing three happy moments you shared.",
};

static const char * const Q_MONTHLY_DE[] PROGMEM = {
  "Macht einen gemeinsamen Tagesausflug an einen neuen Ort.",
  "Feiert euren Monatstag mit einem besonderen Abendessen.",
  "W\303\244hlt euer Foto des Monats und sammelt es in einem Album.",
  "Probiert gemeinsam ein Erlebnis aus, das keiner bisher gemacht hat.",
  "Macht eine gro\303\237e Paar-Check-in-Runde: Was w\303\274nschen wir uns als N\303\244chstes?",
  "Besucht zusammen ein Museum, eine Ausstellung oder ein Konzert.",
  "Richtet eine kleine Wohlf\303\274hl-Ecke in eurem Zuhause gemeinsam neu ein.",
  "Verbringt einen ganzen Tag bewusst langsam und ohne gro\303\237e Termine.",
  "Plant euer n\303\244chstes gemeinsames Wochenende oder euren n\303\244chsten Urlaub.",
  "Kocht zusammen ein richtig festliches 3-G\303\244nge-Lieblingsmen\303\274.",
  "Tut gemeinsam jemand anderem oder einem Projekt etwas richtig Gutes.",
  "Blickt auf den Monat zur\303\274ck und feiert eure sch\303\266nsten 3 Momente.",
};

static const char * const Q_MONTHLY_EN[] PROGMEM = {
  "Take a shared day trip somewhere new to both of you.",
  "Celebrate your month together with a special dinner.",
  "Pick your photo of the month and save it in a shared album.",
  "Try one fun experience neither of you has ever done before.",
  "Hold a cozy monthly check-in: what do we dream of next?",
  "Visit a museum, gallery, show, or live concert together.",
  "Refresh one small cozy corner of your home as a team.",
  "Spend one whole day moving slowly with zero rush or errands.",
  "Plan your next weekend getaway or dream trip together.",
  "Cook a festive 3-course favorite meal side by side.",
  "Do one kind act together for someone else or a good cause.",
  "Look back over the month and celebrate your top 3 moments.",
};

static const int Q_DAILY_N   = sizeof(Q_DAILY_DE)   / sizeof(Q_DAILY_DE[0]);
static const int Q_SECRET_N  = sizeof(Q_SECRET_DE)  / sizeof(Q_SECRET_DE[0]);
static const int Q_WEEKLY_N  = sizeof(Q_WEEKLY_DE)  / sizeof(Q_WEEKLY_DE[0]);
static const int Q_MONTHLY_N = sizeof(Q_MONTHLY_DE) / sizeof(Q_MONTHLY_DE[0]);

// ---------------------------------------------------- AB HIER ERST FUNKTIONEN (Arduino Prototyp-Sicherheit!)
static inline const char *tr(const char *de, const char *en) {
  return (lang == 1) ? en : de;
}
static bool hasValidTime() {
  return time(nullptr) > 1700000000;
}
static bool getLocalTm(struct tm &ti) {
  if (!hasValidTime()) return false;
  time_t t = time(nullptr);
  localtime_r(&t, &ti);
  return true;
}
static int32_t todayDateKey() {
  struct tm ti;
  if (!getLocalTm(ti)) return 0;
  return (ti.tm_year + 1900) * 10000 + (ti.tm_mon + 1) * 100 + ti.tm_mday;
}
static uint32_t localDaySerial(const struct tm &ti) {
  int y = ti.tm_year + 1900;
  int m = ti.tm_mon + 1;
  int d = ti.tm_mday;
  y -= (m <= 2);
  int era = (y >= 0 ? y : y - 399) / 400;
  int yoe = y - era * 400;
  int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (uint32_t)(era * 146097 + doe - 719468);
}
static int32_t weekPeriodKey() {
  struct tm ti;
  if (!getLocalTm(ti)) return 0;
  int wd = (ti.tm_wday == 0) ? 7 : ti.tm_wday;
  int32_t monday = (int32_t)localDaySerial(ti) - (wd - 1);
  return monday;
}
static int32_t monthPeriodKey() {
  struct tm ti;
  if (!getLocalTm(ti)) return 0;
  return (ti.tm_year + 1900) * 100 + (ti.tm_mon + 1);
}
static int isoWeekNumber(const struct tm &ti) {
  int wd = (ti.tm_wday == 0) ? 7 : ti.tm_wday;
  int doy = ti.tm_yday + 1;
  int w = (doy - wd + 10) / 7;
  if (w < 1) return 52;
  if (w > 52) return 52;
  return w;
}
static void setToast(const char *msg, uint32_t now, uint32_t durMs = 3000) {
  snprintf(toastMsg, sizeof(toastMsg), "%s", msg ? msg : "");
  toastUntil = now + durMs;
}

// ---------------------------------------------------- Deterministische Paar- & Geraete-Seeds
static uint32_t hashMix32(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7FEB352Du;
  x ^= x >> 15;
  x *= 0x846CA68Bu;
  x ^= x >> 16;
  return x;
}
static uint32_t myDeviceSeed() {
  uint64_t m = ESP.getEfuseMac();
  return hashMix32((uint32_t)(m & 0xFFFFFFFFULL) ^ (uint32_t)(m >> 32) ^ 0xA51E43F1u);
}
static uint32_t computePairSeed(const uint8_t a[6], const uint8_t b[6]) {
  int cmp = memcmp(a, b, 6);
  const uint8_t *lo = (cmp <= 0) ? a : b;
  const uint8_t *hi = (cmp <= 0) ? b : a;
  uint32_t h = 2166136261u;
  for (int i = 0; i < 6; i++) { h ^= lo[i]; h *= 16777619u; }
  for (int i = 0; i < 6; i++) { h ^= hi[i]; h *= 16777619u; }
  return hashMix32(h);
}
static uint32_t activeCoupleSeed() {
  return paired && pairSeed != 0 ? pairSeed : myDeviceSeed();
}
static uint32_t permPick(uint32_t idx, uint32_t n, uint32_t seed, uint32_t salt) {
  if (n <= 1) return 0;
  uint32_t cycle = idx / n;
  uint32_t pos = idx % n;
  uint32_t step = (hashMix32(seed ^ (cycle * 0x9E3779B9u) ^ salt) % (n - 1)) + 1;
  while (true) {
    uint32_t a = step, b = n;
    while (b != 0) { uint32_t t = a % b; a = b; b = t; }
    if (a == 1) break;
    step++;
    if (step >= n) step = 1;
  }
  uint32_t off = hashMix32(seed ^ (cycle * 0x85EBCA6Bu) ^ (salt * 131u)) % n;
  return (off + pos * step) % n;
}

// ---------------------------------------------------- Level, Farben & Extras
static uint8_t questLevel() {
  for (int i = LVL_N - 1; i >= 0; i--) {
    if (qXp >= LVL_XP[i]) return (uint8_t)(i + 1);
  }
  return 1;
}
static bool isSpecColUnlocked(uint8_t c) {
  if (c < SPEC_COL_BASE || c >= SPEC_COL_BASE + SPEC_COL_N) return false;
  return questLevel() >= SPEC_COL_REQ[c - SPEC_COL_BASE];
}
static bool isAccUnlocked(uint8_t a) {
  if (a >= ACC_N) return false;
  return questLevel() >= ACC_REQ_LVL[a];
}
static uint8_t nextUnlockedColor(uint8_t curCol) {
  int total = SPEC_COL_BASE + SPEC_COL_N;
  for (int step = 1; step <= total; step++) {
    uint8_t cand = (uint8_t)((curCol + step) % total);
    if (cand < PAL_N || isSpecColUnlocked(cand)) return cand;
  }
  return 0;
}
static uint8_t nextUnlockedAcc(uint8_t curAcc) {
  for (int step = 1; step <= ACC_N; step++) {
    uint8_t cand = (uint8_t)((curAcc + step) % ACC_N);
    if (isAccUnlocked(cand)) return cand;
  }
  return 0;
}
static const char *colLabel() {
  if (colIdx < PAL_N) return tr(PAL_NAMES_DE[colIdx], PAL_NAMES_EN[colIdx]);
  int si = colIdx - SPEC_COL_BASE;
  if (si >= 0 && si < SPEC_COL_N) return tr(SPEC_COL_NAMES_DE[si], SPEC_COL_NAMES_EN[si]);
  return tr(PAL_NAMES_DE[0], PAL_NAMES_EN[0]);
}

static Rgb pastelRainbowRgb(uint32_t ms) {
  float h = fmodf(ms * 0.00018f, 1.0f) * 6.0f;
  int i = (int)floorf(h);
  float f = h - i;
  float q = 1.0f - f;
  float r = 1, g = 1, b = 1;
  switch (i % 6) {
    case 0: r = 1; g = f; b = 0; break;
    case 1: r = q; g = 1; b = 0; break;
    case 2: r = 0; g = 1; b = f; break;
    case 3: r = 0; g = q; b = 1; break;
    case 4: r = f; g = 0; b = 1; break;
    default: r = 1; g = 0; b = q; break;
  }
  return {(uint8_t)(120 + r * 135), (uint8_t)(120 + g * 135), (uint8_t)(120 + b * 135)};
}
static Rgb eyeRgb() {
  if (colIdx == SPEC_COL_BASE && isSpecColUnlocked(colIdx)) {  // Rosegold
    float s = 0.5f + 0.5f * sinf(millis() * 0.0028f);
    return {255, (uint8_t)(165 + s * 42), (uint8_t)(148 + s * 46)};
  }
  if (colIdx == SPEC_COL_BASE + 1 && isSpecColUnlocked(colIdx)) {  // Sunset
    float s = 0.5f + 0.5f * sinf(millis() * 0.0018f);
    return {255, (uint8_t)(82 + s * 118), (uint8_t)(152 - s * 90)};
  }
  if (colIdx == SPEC_COL_BASE + 2 && isSpecColUnlocked(colIdx)) {  // Regenbogen
    return pastelRainbowRgb(millis());
  }
  if (colIdx >= PAL_N) return PALETTE[0];
  return PALETTE[colIdx];
}
static uint16_t eyeColor() {
  Rgb c = eyeRgb();
  return gfx->color565(c.r, c.g, c.b);
}
static uint16_t eyeShade(float darkMul, float whiteMix) {  // 3D-Abstufung fuer plastische Augen
  Rgb c = eyeRgb();
  float lum = (0.299f * c.r + 0.587f * c.g + 0.114f * c.b) / 255.0f;
  float r = c.r * darkMul;
  float g = c.g * darkMul;
  float b = c.b * darkMul;
  if (lum > 0.85f && darkMul < 0.99f) {
    r *= 0.92f;
    g *= 0.96f;
    b = min(255.0f, b * 1.04f);
  }
  if (whiteMix > 0.0f) {
    r = r + (255.0f - r) * whiteMix;
    g = g + (255.0f - g) * whiteMix;
    b = b + (255.0f - b) * whiteMix;
  }
  return gfx->color565((uint8_t)constrain((int)roundf(r), 0, 255),
                       (uint8_t)constrain((int)roundf(g), 0, 255),
                       (uint8_t)constrain((int)roundf(b), 0, 255));
}

// ---------------------------------------------------- Zeichen-Helfer & Umlaut-Font
static void fEll(int cx, int cy, int rx, int ry, uint16_t c) {
  if (rx < 1 || ry < 1) return;
  gfx->fillEllipse(cx, cy, rx, ry, c);
}
static void fCirc(int cx, int cy, int r, uint16_t c) {
  if (r < 1) return;
  gfx->fillCircle(cx, cy, r, c);
}
static void fTri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) {
  gfx->fillTriangle(x0, y0, x1, y1, x2, y2, c);
}
static void fRect(int x0, int y0, int x1, int y1, uint16_t c) {
  gfx->fillRect(min(x0, x1), min(y0, y1), abs(x1 - x0) + 1, abs(y1 - y0) + 1, c);
}
static void fLine(int x0, int y0, int x1, int y1, int t, uint16_t c) {
  float dx = x1 - x0, dy = y1 - y0;
  float L = sqrtf(dx * dx + dy * dy);
  if (L < 1) { fCirc(x0, y0, max(1, t / 2), c); return; }
  float nx = -dy / L * t / 2, ny = dx / L * t / 2;
  fTri(x0 + nx, y0 + ny, x0 - nx, y0 - ny, x1 + nx, y1 + ny, c);
  fTri(x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, c);
  fCirc(x0, y0, max(1, t / 2), c);
  fCirc(x1, y1, max(1, t / 2), c);
}
static void fArc(int cx, int cy, int rx, int ry, float a0, float a1, int t, uint16_t c) {
  int steps = 20;
  int px = cx + (int)(cosf(a0) * rx);
  int py = cy + (int)(sinf(a0) * ry);
  for (int i = 1; i <= steps; i++) {
    float a = a0 + (a1 - a0) * i / steps;
    int nx = cx + (int)(cosf(a) * rx);
    int ny = cy + (int)(sinf(a) * ry);
    fLine(px, py, nx, ny, t, c);
    px = nx; py = ny;
  }
}
static void fHeart(int cx, int cy, float s, uint16_t c, bool shine = true) {
  int r = max(2, (int)roundf(s * 0.50f));
  int dx = (int)roundf(s * 0.44f);
  int ly = cy - (int)roundf(s * 0.24f);
  fCirc(cx - dx, ly, r, c);
  fCirc(cx + dx, ly, r, c);
  fTri(cx - (int)roundf(s * 0.94f), cy - (int)roundf(s * 0.04f),
       cx + (int)roundf(s * 0.94f), cy - (int)roundf(s * 0.04f),
       cx, cy + (int)roundf(s * 0.92f), c);
  fCirc(cx, cy - (int)roundf(s * 0.08f), max(2, (int)roundf(s * 0.28f)), c);
  if (shine) fCirc(cx - (int)roundf(s * 0.48f), cy - (int)roundf(s * 0.34f), max(2, (int)roundf(s * 0.14f)), COL_WHITE);
}
static void fHeartOutline(int cx, int cy, float s, uint16_t col, uint16_t innerCol) {
  fHeart(cx, cy, s, col, false);
  fHeart(cx, cy, s * 0.72f, innerCol, false);
}
static void fSparkle4(int cx, int cy, int r, uint16_t c) {
  int w = max(2, r / 4);
  fTri(cx, cy - r, cx + w, cy, cx - w, cy, c);
  fTri(cx, cy + r, cx + w, cy, cx - w, cy, c);
  fTri(cx - r, cy, cx, cy - w, cx, cy + w, c);
  fTri(cx + r, cy, cx, cy - w, cx, cy + w, c);
}
static void fStar(int cx, int cy, float R, uint16_t c) {
  int px[10], py[10];
  float r = R * 0.45f;
  for (int i = 0; i < 10; i++) {
    float a = -PI / 2 + i * PI / 5;
    float rad = (i % 2 == 0) ? R : r;
    px[i] = cx + (int)(cosf(a) * rad);
    py[i] = cy + (int)(sinf(a) * rad);
  }
  for (int i = 0; i < 10; i++) {
    int j = (i + 1) % 10;
    fTri(cx, cy, px[i], py[i], px[j], py[j], c);
  }
}

static const uint8_t UMLAUT_5X7[7][5] PROGMEM = {
  {0x20, 0x55, 0x54, 0x55, 0x78},  // ae
  {0x38, 0x45, 0x44, 0x45, 0x38},  // oe
  {0x3C, 0x41, 0x40, 0x21, 0x7C},  // ue
  {0x70, 0x29, 0x24, 0x29, 0x70},  // Ae
  {0x38, 0x45, 0x44, 0x45, 0x38},  // Oe
  {0x3C, 0x41, 0x40, 0x41, 0x3C},  // Ue
  {0x7E, 0x01, 0x49, 0x4D, 0x32},  // ss
};
static int umlautGlyphIdx(uint8_t b2) {
  switch (b2) {
    case 0xA4: return 0;
    case 0xB6: return 1;
    case 0xBC: return 2;
    case 0x84: return 3;
    case 0x96: return 4;
    case 0x9C: return 5;
    case 0x9F: return 6;
    default: return -1;
  }
}
static int textVisualLen(const char *s) {
  if (!s) return 0;
  int len = 0;
  const uint8_t *p = (const uint8_t *)s;
  while (*p) {
    if (p[0] == 0xC3 && p[1] != 0 && umlautGlyphIdx(p[1]) >= 0) p += 2;
    else if ((p[0] & 0xC0) == 0x80) { p++; continue; }
    else p++;
    len++;
  }
  return len;
}
static void drawUmlautGlyph(int x, int y, uint8_t gi, int sz, uint16_t col) {
  if (gi >= 7) return;
  for (int cx = 0; cx < 5; cx++) {
    uint8_t bits = pgm_read_byte(&UMLAUT_5X7[gi][cx]);
    for (int cy = 0; cy < 7; cy++) {
      if ((bits >> cy) & 1) gfx->fillRect(x + cx * sz, y + cy * sz, sz, sz, col);
    }
  }
}
static void drawTextDE(int x, int y, const char *s, int sz, uint16_t col) {
  if (!s) return;
  int curX = x;
  const uint8_t *p = (const uint8_t *)s;
  gfx->setTextSize(sz);
  gfx->setTextColor(col);
  while (*p) {
    if (p[0] == 0xC3 && p[1] != 0) {
      int gi = umlautGlyphIdx(p[1]);
      if (gi >= 0) {
        drawUmlautGlyph(curX, y, (uint8_t)gi, sz, col);
        curX += 6 * sz;
        p += 2;
        continue;
      }
    }
    gfx->setCursor(curX, y);
    gfx->write(*p);
    curX += 6 * sz;
    p++;
  }
}
static void drawCentered(const char *s, int size, int y, uint16_t col) {
  int w = textVisualLen(s) * 6 * size;
  drawTextDE(CX - w / 2, y, s, size, col);
}
static void drawWrappedAt(const char *s, int size, uint16_t col, int maxc, int centerY, int maxLines = 8) {
  String lines[8];
  if (maxLines > 8) maxLines = 8;
  int n = 0;
  String cur_ = "", word = "";
  String t = String(s) + " ";
  for (unsigned i = 0; i < t.length(); i++) {
    char c = t[i];
    if (c != ' ') { word += c; continue; }
    while (textVisualLen(word.c_str()) > maxc) {
      if (cur_.length()) { if (n < maxLines) lines[n++] = cur_; cur_ = ""; }
      int cut = min((int)word.length(), maxc);
      if (n < maxLines) lines[n++] = word.substring(0, cut);
      word = word.substring(cut);
    }
    int curLen = textVisualLen(cur_.c_str());
    int wordLen = textVisualLen(word.c_str());
    if (curLen + wordLen + (curLen ? 1 : 0) > maxc && curLen > 0) {
      if (n < maxLines) lines[n++] = cur_;
      cur_ = word;
    } else if (word.length()) {
      cur_ += (cur_.length() ? " " : "") + word;
    }
    word = "";
  }
  if (cur_.length() && n < maxLines) lines[n++] = cur_;
  int lh = size * 8 + 8;
  int y = centerY - (n * lh) / 2;
  for (int i = 0; i < n; i++) drawCentered(lines[i].c_str(), size, y + i * lh, col);
}
static void drawBtn(int x, int y, int w, int h, uint16_t fill, uint16_t border, const char *label, int txtSize, uint16_t txtCol) {
  gfx->fillRoundRect(x, y, w, h, 10, fill);
  gfx->drawRoundRect(x, y, w, h, 10, border);
  int tw = textVisualLen(label) * 6 * txtSize;
  int th = 8 * txtSize;
  drawTextDE(x + (w - tw) / 2, y + (h - th) / 2, label, txtSize, txtCol);
}
static void drawTwoLineBtn(int x, int y, int w, int h, uint16_t fill, uint16_t border, const char *top, const char *bot) {
  gfx->fillRoundRect(x, y, w, h, 10, fill);
  gfx->drawRoundRect(x, y, w, h, 10, border);
  int tw1 = textVisualLen(top) * 6;
  drawTextDE(x + (w - tw1) / 2, y + 10, top, 1, gfx->color565(195, 185, 205));
  int bsz = (textVisualLen(bot) * 12 <= w - 12) ? 2 : 1;
  int tw2 = textVisualLen(bot) * 6 * bsz;
  drawTextDE(x + (w - tw2) / 2, y + (bsz == 2 ? 28 : 32), bot, bsz, COL_WHITE);
}
static bool hitRect(int px, int py, int x, int y, int w, int h) {
  return px >= x && px < (x + w) && py >= y && py < (y + h);
}
static void drawPageDots(int activeIdx) {
  int total = MAIN_PAGE_N;
  int gap = 14;
  int startX = CX - ((total - 1) * gap) / 2;
  for (int i = 0; i < total; i++) {
    uint16_t c = (i == activeIdx) ? eyeColor() : gfx->color565(75, 70, 88);
    fCirc(startX + i * gap, 424, (i == activeIdx) ? 4 : 3, c);
  }
}

// ---------------------------------------------------- Paar-Quests & Erfolge
static void syncQuestPeriods() {
  if (hasValidTime()) {
    int32_t td = todayDateKey();
    int32_t wk = weekPeriodKey();
    int32_t mo = monthPeriodKey();
    if (td != qLastD) {
      qLastD = td; qDailyDoneMask = 0; qSkipD[0] = qSkipD[1] = qSkipD[2] = 0;
      prefs.putInt("qlD", qLastD); prefs.putUChar("qdm", 0);
      prefs.putUChar("qs0", 0); prefs.putUChar("qs1", 0); prefs.putUChar("qs2", 0);
    }
    if (td != qLastS) {
      qLastS = td; qSecretDone = 0; qSkipS = 0;
      prefs.putInt("qlS", qLastS); prefs.putUChar("qsd", 0); prefs.putUChar("qss", 0);
    }
    if (wk != qLastW) {
      qLastW = wk; qWeeklyDone = 0; qSkipW = 0;
      prefs.putInt("qlW", qLastW); prefs.putUChar("qwd", 0); prefs.putUChar("qsw", 0);
    }
    if (mo != qLastM) {
      qLastM = mo; qMonthlyDone = 0; qSkipM = 0;
      prefs.putInt("qlM", qLastM); prefs.putUChar("qmd", 0); prefs.putUChar("qsm", 0);
    }
  }
}
static void loadCoupleState() {
  qXp = prefs.getUInt("qxp", 0);
  qDoneD = prefs.getUShort("qnd", 0);
  qDoneW = prefs.getUShort("qnw", 0);
  qDoneM = prefs.getUShort("qnm", 0);
  qDoneS = prefs.getUShort("qns", 0);
  qHeartsSent = prefs.getUShort("qhs", 0);
  qHeartsRecv = prefs.getUShort("qhr", 0);
  daysTogether = prefs.getUShort("days", 1);
  if (daysTogether < 1) daysTogether = 1;
  qAchBits = prefs.getUShort("qab", 0);
  qDailyDoneMask = prefs.getUChar("qdm", 0);
  qSecretDone = prefs.getUChar("qsd", 0);
  qWeeklyDone = prefs.getUChar("qwd", 0);
  qMonthlyDone = prefs.getUChar("qmd", 0);
  qLastD = prefs.getInt("qlD", 0);
  qLastW = prefs.getInt("qlW", 0);
  qLastM = prefs.getInt("qlM", 0);
  qLastS = prefs.getInt("qlS", 0);
  qOffD = prefs.getUShort("qod", 0);
  qOffW = prefs.getUShort("qow", 0);
  qOffM = prefs.getUShort("qom", 0);
  qOffS = prefs.getUShort("qos", 0);
  qSkipD[0] = prefs.getUChar("qs0", 0);
  qSkipD[1] = prefs.getUChar("qs1", 0);
  qSkipD[2] = prefs.getUChar("qs2", 0);
  qSkipW = prefs.getUChar("qsw", 0);
  qSkipM = prefs.getUChar("qsm", 0);
  qSkipS = prefs.getUChar("qss", 0);
  paired = prefs.getBool("paired", false);
  if (paired) {
    size_t n = prefs.getBytes("pmac", partnerMac, 6);
    pairSeed = prefs.getUInt("pseed", 0);
    if (n != 6 || pairSeed == 0) paired = false;
  }
}
static int achUnlockedCount() {
  int c = 0;
  for (int i = 0; i < ACH_N; i++) if (qAchBits & (1u << i)) c++;
  return c;
}
static uint16_t checkNewAchievements() {
  uint16_t newly = 0;
  uint32_t total = (uint32_t)qDoneD + qDoneW + qDoneM + qDoneS;
  uint8_t lvl = questLevel();
  bool cond[ACH_N] = {
    (total >= 1),
    (qHeartsSent >= 1),
    paired,
    (qDoneS >= 1),
    ((qDailyDoneMask & 0x07) == 0x07),
    (qDoneW >= 1),
    (qDoneM >= 1),
    (total >= 5),
    (total >= 15),
    ((qHeartsSent + qHeartsRecv) >= 10),
    (lvl >= 5),
    (lvl >= 10 || total >= 30),
  };
  for (int i = 0; i < ACH_N; i++) {
    uint16_t bit = (uint16_t)(1u << i);
    if (cond[i] && !(qAchBits & bit)) {
      qAchBits |= bit;
      newly |= bit;
    }
  }
  if (newly) prefs.putUShort("qab", qAchBits);
  return newly;
}
static bool isSlotDone(uint8_t kind, uint8_t slot) {
  syncQuestPeriods();
  if (kind == 0) return (qDailyDoneMask & (1u << slot)) != 0;
  if (kind == 1) return qWeeklyDone != 0;
  if (kind == 2) return qMonthlyDone != 0;
  return qSecretDone != 0;
}
static bool isPartnerSlotDone(uint8_t kind, uint8_t slot) {
  if (!paired) return false;
  int32_t td = hasValidTime() ? todayDateKey() : (int32_t)qOffD;
  int32_t wk = hasValidTime() ? weekPeriodKey() : (int32_t)qOffW;
  int32_t mo = hasValidTime() ? monthPeriodKey() : (int32_t)qOffM;
  if (kind == 0 && partnerDailyDay == td) return (partnerDailyMask & (1u << slot)) != 0;
  if (kind == 1 && partnerWeeklyKey == wk) return partnerWeeklyDone != 0;
  if (kind == 2 && partnerMonthlyKey == mo) return partnerMonthlyDone != 0;
  return false;
}
static const char *questText(uint8_t kind, uint8_t slot) {
  if (kind == 3) {  // Geheime Mission: eigener Seed, unabhaengig vom Partner!
    uint32_t seed = myDeviceSeed();
    uint32_t base = qOffS;
    if (hasValidTime()) { struct tm ti; getLocalTm(ti); base = localDaySerial(ti); }
    uint32_t qi = permPick(base + qSkipS, Q_SECRET_N, seed, 0x777u);
    return tr(Q_SECRET_DE[qi], Q_SECRET_EN[qi]);
  }
  uint32_t seed = activeCoupleSeed();
  if (kind == 0) {
    uint32_t seq = qOffD;
    if (hasValidTime()) { struct tm ti; getLocalTm(ti); seq = localDaySerial(ti); }
    uint32_t cat = permPick((seq * 3u + slot) % 5u, 5u, seed, 0x21u);
    uint32_t inCat = permPick(seq + slot * 7u + qSkipD[slot], 30u, seed, 0x100u + cat);
    uint32_t qi = cat * 30u + inCat;
    return tr(Q_DAILY_DE[qi], Q_DAILY_EN[qi]);
  }
  if (kind == 1) {
    uint32_t seq = qOffW + qSkipW;
    if (hasValidTime()) { struct tm ti; getLocalTm(ti); seq = (localDaySerial(ti) + 3u) / 7u + qSkipW; }
    uint32_t qi = permPick(seq, Q_WEEKLY_N, seed, 0x200u);
    return tr(Q_WEEKLY_DE[qi], Q_WEEKLY_EN[qi]);
  }
  uint32_t seq = qOffM + qSkipM;
  if (hasValidTime()) { struct tm ti; getLocalTm(ti); seq = (uint32_t)((ti.tm_year + 1900) * 12 + ti.tm_mon) + qSkipM; }
  uint32_t qi = permPick(seq, Q_MONTHLY_N, seed, 0x300u);
  return tr(Q_MONTHLY_DE[qi], Q_MONTHLY_EN[qi]);
}
static uint8_t dailyDoneCount() {
  uint8_t m = qDailyDoneMask;
  return (uint8_t)(((m & 1) ? 1 : 0) + ((m & 2) ? 1 : 0) + ((m & 4) ? 1 : 0));
}

// ---------------------------------------------------- ESP-NOW Direktfunk (Buddy <-> Buddy)
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
static void onEspNowSent(const wifi_tx_info_t *info, esp_now_send_status_t status) {
  (void)info; (void)status;
}
#else
static void onEspNowSent(const uint8_t *mac, esp_now_send_status_t status) {
  (void)mac; (void)status;
}
#endif
static void onEspNowRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (!info || !data || len != (int)sizeof(CouplePacket)) return;
  CouplePacket p;
  memcpy(&p, data, sizeof(CouplePacket));
  if (p.magic != COUPLE_MAGIC) return;
  portENTER_CRITICAL_ISR(&espMux);
  uint8_t nextW = (uint8_t)((rxWrite + 1) % RX_Q_N);
  if (nextW != rxRead) {
    memcpy(rxQueue[rxWrite].src, info->src_addr, 6);
    rxQueue[rxWrite].pkt = p;
    rxQueue[rxWrite].used = true;
    rxWrite = nextW;
  }
  portEXIT_CRITICAL_ISR(&espMux);
}
static void ensurePeer(const uint8_t mac[6]) {
  if (esp_now_is_peer_exist(mac)) return;
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = 1;
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;
  esp_now_add_peer(&peer);
}
static void sendPacketTo(const uint8_t mac[6], const CouplePacket &p) {
  if (!espNowOk) return;
  ensurePeer(mac);
  esp_now_send(mac, (const uint8_t *)&p, sizeof(CouplePacket));
}
static void sendQuestSync(uint8_t kind, uint8_t slot) {
  if (!paired) return;
  CouplePacket p = {};
  p.magic = COUPLE_MAGIC;
  p.type = PKT_QUEST_SYNC;
  p.val1 = kind;
  p.val2 = (kind == 0) ? qDailyDoneMask : slot;
  p.seed = pairSeed;
  if (kind == 0) p.data = (uint32_t)(hasValidTime() ? todayDateKey() : qOffD);
  else if (kind == 1) p.data = (uint32_t)(hasValidTime() ? weekPeriodKey() : qOffW);
  else p.data = (uint32_t)(hasValidTime() ? monthPeriodKey() : qOffM);
  sendPacketTo(partnerMac, p);
}
static void sendDaysSync() {
  if (!paired) return;
  CouplePacket p = {};
  p.magic = COUPLE_MAGIC;
  p.type = PKT_DAYS_SYNC;
  p.seed = pairSeed;
  p.data = daysTogether;
  sendPacketTo(partnerMac, p);
}
static void sendDayAdvance() {
  if (!paired) return;
  CouplePacket p = {};
  p.magic = COUPLE_MAGIC;
  p.type = PKT_DAY_ADV;
  p.seed = pairSeed;
  p.data = qOffD;
  sendPacketTo(partnerMac, p);
}
static void sendHeartImpulse(uint8_t impulseIdx, uint32_t now) {
  qHeartsSent++;
  prefs.putUShort("qhs", qHeartsSent);
  uint16_t newly = checkNewAchievements();
  if (paired) {
    CouplePacket p = {};
    p.magic = COUPLE_MAGIC;
    p.type = PKT_HEART;
    p.val1 = impulseIdx % 4;
    p.seed = pairSeed;
    sendPacketTo(partnerMac, p);
    setToast(tr("Herz gesendet!", "Heart sent!"), now, 2600);
  } else {
    setToast(tr("Erst Partner koppeln!", "Pair partner first!"), now, 2600);
  }
  if (newly) {
    for (int i = 0; i < ACH_N; i++) {
      if (newly & (1u << i)) {
        char buf[48];
        snprintf(buf, sizeof(buf), tr("Erfolg: %s", "Unlocked: %s"), tr(ACH_DEFS_DE[i].title, ACH_DEFS_EN[i].title));
        setToast(buf, now, 3500);
        break;
      }
    }
  }
}
static void startPairing(uint32_t now) {
  pairingActive = true;
  pairingUntil = now + 45000;
  lastPairTx = 0;
  setToast(tr("Suche Partner-Buddy...", "Searching partner..."), now, 4000);
}
static void finishPairingWith(const uint8_t src[6], uint32_t now) {
  memcpy(partnerMac, src, 6);
  pairSeed = computePairSeed(myMac, partnerMac);
  paired = true;
  pairingActive = false;
  lastPartnerSeen = now;
  partnerOnline = true;
  prefs.putBool("paired", true);
  prefs.putBytes("pmac", partnerMac, 6);
  prefs.putUInt("pseed", pairSeed);
  ensurePeer(partnerMac);
  CouplePacket ack = {};
  ack.magic = COUPLE_MAGIC;
  ack.type = PKT_PAIR_ACK;
  ack.seed = pairSeed;
  ack.data = daysTogether;
  sendPacketTo(partnerMac, ack);
  checkNewAchievements();
  setToast(tr("Partner verbunden!", "Partner paired!"), now, 4000);
  if (emotionsOn && !lowBattMode) {
    cur = E_LOVE; nxt = E_NEUTRAL; swapPending = false; blinking = false; lid = 1.0f; exprUntil = now + 3500;
  }
}
static void initEspNow() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_ps(WIFI_PS_NONE);
  esp_wifi_get_mac(WIFI_IF_STA, myMac);
  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW Init fehlgeschlagen");
    espNowOk = false;
    return;
  }
  esp_now_register_send_cb(onEspNowSent);
  esp_now_register_recv_cb(onEspNowRecv);
  ensurePeer(BROADCAST_MAC);
  if (paired) ensurePeer(partnerMac);
  espNowOk = true;
  Serial.println("ESP-NOW bereit");
}
static void processEspNow(uint32_t now) {
  if (!espNowOk) return;
  if (pairingActive) {
    if ((int32_t)(pairingUntil - now) <= 0) {
      pairingActive = false;
      setToast(tr("Kein Partner gefunden", "No partner found"), now, 3000);
    } else if (lastPairTx == 0 || (now - lastPairTx) >= 600) {
      lastPairTx = now;
      CouplePacket req = {};
      req.magic = COUPLE_MAGIC;
      req.type = PKT_PAIR_REQ;
      req.seed = myDeviceSeed();
      sendPacketTo(BROADCAST_MAC, req);
    }
  } else if (paired && (lastPingTx == 0 || (now - lastPingTx) >= 12000)) {
    lastPingTx = now;
    CouplePacket ping = {};
    ping.magic = COUPLE_MAGIC;
    ping.type = PKT_PING;
    ping.seed = pairSeed;
    ping.val1 = qDailyDoneMask;
    ping.data = (uint32_t)(hasValidTime() ? todayDateKey() : qOffD);
    sendPacketTo(partnerMac, ping);
  }
  partnerOnline = paired && lastPartnerSeen > 0 && ((now - lastPartnerSeen) < 35000);

  while (true) {
    RxSlot slot;
    bool got = false;
    portENTER_CRITICAL(&espMux);
    if (rxRead != rxWrite) {
      slot = rxQueue[rxRead];
      rxRead = (uint8_t)((rxRead + 1) % RX_Q_N);
      got = slot.used;
    }
    portEXIT_CRITICAL(&espMux);
    if (!got) break;

    const CouplePacket &p = slot.pkt;
    if (p.type == PKT_PAIR_REQ && pairingActive) {
      if (memcmp(slot.src, myMac, 6) != 0) finishPairingWith(slot.src, now);
      continue;
    }
    if (p.type == PKT_PAIR_ACK && (pairingActive || (paired && memcmp(slot.src, partnerMac, 6) == 0))) {
      if (memcmp(slot.src, myMac, 6) != 0) {
        if (!paired || pairingActive) finishPairingWith(slot.src, now);
        else { lastPartnerSeen = now; partnerOnline = true; }
      }
      continue;
    }
    if (!paired || memcmp(slot.src, partnerMac, 6) != 0) continue;
    lastPartnerSeen = now;
    partnerOnline = true;

    if (p.type == PKT_PING) {
      partnerDailyDay = (int32_t)p.data;
      partnerDailyMask = p.val1;
    } else if (p.type == PKT_HEART) {
      qHeartsRecv++;
      prefs.putUShort("qhr", qHeartsRecv);
      checkNewAchievements();
      heartImpulseIdx = p.val1 % 4;
      heartOverlayActive = true;
      heartOverlayAt = now;
      if (emotionsOn && !lowBattMode) {
        cur = E_LOVE; nxt = E_NEUTRAL; swapPending = false; blinking = false; lid = 1.0f; exprUntil = now + 4500;
      }
    } else if (p.type == PKT_QUEST_SYNC) {
      uint8_t kind = p.val1;
      bool bonus = false;
      if (kind == 0) {
        uint8_t newly = (uint8_t)(p.val2 & ~partnerDailyMask);
        partnerDailyDay = (int32_t)p.data;
        partnerDailyMask = p.val2;
        if (newly & qDailyDoneMask) bonus = true;
      } else if (kind == 1) {
        partnerWeeklyKey = (int32_t)p.data;
        if (!partnerWeeklyDone && qWeeklyDone) bonus = true;
        partnerWeeklyDone = 1;
      } else if (kind == 2) {
        partnerMonthlyKey = (int32_t)p.data;
        if (!partnerMonthlyDone && qMonthlyDone) bonus = true;
        partnerMonthlyDone = 1;
      }
      partnerBadgePulse = true;
      partnerBadgeUntil = now + 8000;
      if (bonus) {
        qXp += 10;
        prefs.putUInt("qxp", qXp);
        checkNewAchievements();
        setToast(tr("Partner auch fertig! +10 XP", "Partner done too! +10 XP"), now, 4000);
      } else {
        setToast(tr("Partner hat gequestet!", "Partner finished a quest!"), now, 3500);
      }
    } else if (p.type == PKT_DAYS_SYNC) {
      if (p.data >= 1 && p.data < 60000) {
        daysTogether = (uint16_t)p.data;
        prefs.putUShort("days", daysTogether);
      }
    } else if (p.type == PKT_DAY_ADV) {
      if (!hasValidTime() && (uint16_t)p.data > qOffD) {
        qOffD = (uint16_t)p.data;
        qDailyDoneMask = 0; qSkipD[0] = qSkipD[1] = qSkipD[2] = 0;
        prefs.putUShort("qod", qOffD); prefs.putUChar("qdm", 0);
        prefs.putUChar("qs0", 0); prefs.putUChar("qs1", 0); prefs.putUChar("qs2", 0);
        setToast(tr("Neuer Paar-Tag!", "New couple day!"), now, 3000);
      }
    }
  }
}

static void completeQuest(uint8_t kind, uint8_t slot, uint32_t now) {
  if (isSlotDone(kind, slot)) return;
  uint8_t oldLvl = questLevel();
  uint16_t gain = (kind == 0) ? 20 : ((kind == 3) ? 30 : ((kind == 1) ? 50 : 100));
  if (kind == 0) {
    qDailyDoneMask |= (uint8_t)(1u << slot);
    qDoneD++;
    prefs.putUChar("qdm", qDailyDoneMask);
    prefs.putUShort("qnd", qDoneD);
    if (isPartnerSlotDone(0, slot)) gain += 10;
    sendQuestSync(0, slot);
  } else if (kind == 1) {
    qWeeklyDone = 1; qDoneW++;
    prefs.putUChar("qwd", 1); prefs.putUShort("qnw", qDoneW);
    if (isPartnerSlotDone(1, 0)) gain += 10;
    sendQuestSync(1, 0);
  } else if (kind == 2) {
    qMonthlyDone = 1; qDoneM++;
    prefs.putUChar("qmd", 1); prefs.putUShort("qnm", qDoneM);
    if (isPartnerSlotDone(2, 0)) gain += 10;
    sendQuestSync(2, 0);
  } else {
    qSecretDone = 1; qDoneS++;
    prefs.putUChar("qsd", 1); prefs.putUShort("qns", qDoneS);
  }
  qXp += gain;
  prefs.putUInt("qxp", qXp);
  uint8_t newLvl = questLevel();
  uint16_t newly = checkNewAchievements();

  questCelebXp = gain;
  questCelebOldLvl = oldLvl;
  questCelebNewLvl = newLvl;
  questCelebNote[0] = 0;
  questCelebAch[0] = 0;
  if (newLvl > oldLvl) {
    if (newLvl == 2) snprintf(questCelebNote, sizeof(questCelebNote), "%s", tr("NEU: Herz-Brille & Ros\303\251gold!", "NEW: Heart Glasses & Rose Gold!"));
    else if (newLvl == 3) snprintf(questCelebNote, sizeof(questCelebNote), "%s", tr("NEU: Doppel-Herzen!", "NEW: Twin Hearts!"));
    else if (newLvl == 4) snprintf(questCelebNote, sizeof(questCelebNote), "%s", tr("NEU: Rose & Sunset!", "NEW: Rose & Sunset!"));
    else if (newLvl == 5) snprintf(questCelebNote, sizeof(questCelebNote), "%s", tr("NEU: Krone-Extra!", "NEW: Crown Extra!"));
    else if (newLvl == 6) snprintf(questCelebNote, sizeof(questCelebNote), "%s", tr("NEU: Regenbogen-Farbe!", "NEW: Rainbow Color!"));
    else if (newLvl == 7) snprintf(questCelebNote, sizeof(questCelebNote), "%s", tr("NEU: Heiligenschein!", "NEW: Halo Extra!"));
    else snprintf(questCelebNote, sizeof(questCelebNote), tr("PAAR-LEVEL %d!", "COUPLE LEVEL %d!"), (int)newLvl);
  }
  if (newly) {
    for (int i = 0; i < ACH_N; i++) {
      if (newly & (1u << i)) {
        snprintf(questCelebAch, sizeof(questCelebAch), tr("ERFOLG: %s", "UNLOCKED: %s"), tr(ACH_DEFS_DE[i].title, ACH_DEFS_EN[i].title));
        break;
      }
    }
  }
  questCelebUntil = now + 4200;
  if (emotionsOn && !lowBattMode) {
    cur = E_LOVE; nxt = E_NEUTRAL; swapPending = false; blinking = false; lid = 1.0f; exprUntil = now + 3500;
  }
}

// ---------------------------------------------------- 3D-Augen, Mund & Romantische Extras
static inline int sc(float v, float scale) { return max(1, (int)roundf(v * scale)); }

static uint16_t eyeLut[256];
static uint8_t eyeLutR = 0, eyeLutG = 0, eyeLutB = 0;
static bool eyeLutReady = false;
static float sqrtLut[256];
static bool sqrtLutReady = false;

static void buildEyeLut() {
  if (!sqrtLutReady) {
    for (int i = 0; i < 256; i++) {
      float v = 1.0f - (float)i / 255.0f;
      sqrtLut[i] = (v > 0.0f) ? sqrtf(v) : 0.0f;
    }
    sqrtLutReady = true;
  }
  Rgb c = eyeRgb();
  if (eyeLutReady && c.r == eyeLutR && c.g == eyeLutG && c.b == eyeLutB) return;
  eyeLutR = c.r; eyeLutG = c.g; eyeLutB = c.b;
  float lum = (0.299f * c.r + 0.587f * c.g + 0.114f * c.b) / 255.0f;
  bool isWhiteLike = (lum > 0.85f);
  for (int i = 0; i < 256; i++) {
    float r, g, b;
    if (i <= 180) {
      float t = (float)i / 180.0f;
      float m = 0.58f + 0.42f * t;
      r = c.r * m;
      g = c.g * m;
      b = c.b * m;
      if (isWhiteLike) {
        float tint = 1.0f - t;
        r *= (1.0f - 0.10f * tint);
        g *= (1.0f - 0.05f * tint);
        b = min(255.0f, b * (1.0f + 0.03f * tint));
      }
    } else {
      float w = ((float)(i - 180) / 75.0f) * 0.42f;
      r = c.r + (255.0f - c.r) * w;
      g = c.g + (255.0f - c.g) * w;
      b = c.b + (255.0f - c.b) * w;
    }
    eyeLut[i] = gfx->color565((uint8_t)constrain((int)roundf(r), 0, 255),
                              (uint8_t)constrain((int)roundf(g), 0, 255),
                              (uint8_t)constrain((int)roundf(b), 0, 255));
  }
  eyeLutReady = true;
}

static inline uint16_t scale565(uint16_t col, float f) {
  int fi = constrain((int)roundf(f * 256.0f), 0, 256);
  uint32_t r = (((col >> 11) & 0x1F) * fi) >> 8;
  uint32_t g = (((col >> 5) & 0x3F) * fi) >> 8;
  uint32_t b = ((col & 0x1F) * fi) >> 8;
  return (uint16_t)((r << 11) | (g << 5) | b);
}

static void drawClosedSlit(int ex, int ey, int rx) {
  buildEyeLut();
  uint16_t col = eyeLut[210];
  int hr = 2;
  int len = max(4, rx - hr);
  fRect(ex - len, ey - hr, ex + len, ey + hr, col);
  fCirc(ex - len, ey, hr, col);
  fCirc(ex + len, ey, hr, col);
}

static void drawSmooth3DEye(int ex, int ey, int rx, int ry, uint8_t shape, float lidVal) {
  buildEyeLut();
  float effLid = constrain(lidVal, 0.0f, 1.0f);
  int rxS = max(4, (int)roundf(rx * (1.0f + 0.07f * (1.0f - effLid))));
  int ryS = max(3, (int)roundf(ry * effLid));
  if (ryS <= 4) {
    drawClosedSlit(ex, ey, rxS);
    return;
  }

  int yMin = max(-ryS, -ey);
  int yMax = min(ryS, (int)H - 1 - ey);
  float invRx = 1.0f / (float)rxS;
  float invRy = 1.0f / (float)ryS;
  bool isCapsule = (shape == 2 && ryS > rxS);
  bool isCat = (shape == 3);
  float capR = (float)rxS;
  float mid = isCapsule ? (float)(ryS - rxS) : 0.0f;
  float gOffX = constrain(gx * 0.004f, -0.14f, 0.14f);
  float gOffY = constrain(gy * 0.004f, -0.10f, 0.10f);

  gfx->startWrite();
  for (int y = yMin; y <= yMax; y++) {
    int py = ey + y;
    float v = (float)y * invRy;
    float vy = v;
    float hwF;
    if (isCapsule) {
      float ay = fabsf((float)y);
      if (ay <= mid) {
        hwF = (float)rxS;
        vy = 0.0f;
      } else {
        float dy = (ay - mid) / capR;
        if (dy >= 1.0f) continue;
        hwF = capR * sqrtf(1.0f - dy * dy);
        vy = (y < 0) ? -dy : dy;
      }
    } else {
      float vv = v * v;
      if (vv >= 1.0f) continue;
      hwF = (float)rxS * sqrtf(1.0f - vv);
      if (isCat) {
        float taper = 1.0f - 0.16f * vv;
        hwF *= taper;
      }
    }
    int hw = (int)floorf(hwF);
    if (hw < 1) continue;
    int xMin = max(-hw, -ex);
    int xMax = min(hw, (int)W - 1 - ex);
    float invHw = (hwF > 0.5f) ? (1.0f / hwF) : 1.0f;
    float vy2 = vy * vy;
    float nyLight = vy - gOffY;

    for (int x = xMin; x <= xMax; x++) {
      float u = (float)x * invHw;
      float r2 = u * u + vy2;
      if (r2 > 1.0f) continue;
      int lutR = constrain((int)(r2 * 255.0f), 0, 255);
      float nz = sqrtLut[lutR];
      float nx = u - gOffX;
      float ndl = (-0.18f * nx) + (-0.28f * nyLight) + (0.94f * nz);
      if (ndl < 0.0f) ndl = 0.0f;
      float nh = (-0.10f * nx) + (-0.20f * nyLight) + (0.974f * nz);
      float spec = 0.0f;
      if (nh > 0.0f) {
        float nh2 = nh * nh;
        float nh4 = nh2 * nh2;
        spec = nh4 * nh4;
      }
      int idx = constrain((int)roundf(ndl * 182.0f + spec * 73.0f), 0, 255);
      uint16_t col = eyeLut[idx];
      if (r2 > 0.93f) {
        float edge = (1.0f - r2) / 0.07f;
        col = scale565(col, edge);
      }
      gfx->writePixel(ex + x, py, col);
    }
  }
  gfx->endWrite();
}

static void baseEye(int ex, int ey, uint16_t c, float scale = 1.0f, float lidVal = 1.0f) {
  (void)c;
  switch (eyeShape) {
    case 1: drawSmooth3DEye(ex, ey, sc(55, scale), sc(55, scale), 1, lidVal); break;
    case 2: drawSmooth3DEye(ex, ey, sc(46, scale), sc(62, scale), 2, lidVal); break;
    case 3: drawSmooth3DEye(ex, ey, sc(48, scale), sc(60, scale), 3, lidVal); break;
    default: drawSmooth3DEye(ex, ey, sc(48, scale), sc(60, scale), 0, lidVal); break;
  }
}

static void coverTop(int ex, int cutY, int ey, float es = 1.0f) {
  fRect(ex - sc(74, es), ey - sc(108, es), ex + sc(74, es), cutY, COL_BLACK);
}
static void drawEye(int side, int ex, int ey, uint32_t now, float es, float lidVal = 1.0f) {
  uint16_t c = eyeColor();
  float ps = es;  // beide Augen exakt synchron & symmetrisch
  if (lidVal <= 0.08f) {
    drawClosedSlit(ex, ey, sc(50, es));
    return;
  }
  float ies = es * (0.55f + 0.45f * lidVal);
  switch (cur) {
    case E_NEUTRAL: baseEye(ex, ey, c, ps, lidVal); break;
    case E_HAPPY:
      fEll(ex, ey + sc(12, ies), sc(52, ies), sc(44, ies), c);
      fEll(ex, ey + sc(34, ies), sc(52, ies), sc(44, ies), COL_BLACK);
      break;
    case E_SQUINT: {
      int a = ex + side * sc(36, ies), tip = ex - side * sc(30, ies);
      fLine(a, ey - sc(40, ies), tip, ey, sc(14, ies), c);
      fLine(tip, ey, a, ey + sc(40, ies), sc(14, ies), c);
      break;
    }
    case E_STAR:
      fStar(ex, ey, (50.0f + 4.0f * sinf(now / 180.0f)) * ies, c);
      fStar(ex, ey, 18.0f * ies, COL_WHITE);
      break;
    case E_SPIRAL: {
      float ph = now * 0.0065f * side;
      for (int i = 0; i < 150; i++) {
        float a = ph + i * 0.17f;
        float r = (2.0f + i * 0.25f) * es;
        fCirc(ex + (int)(cosf(a) * r), ey + (int)(sinf(a) * r), sc(4, es), c);
      }
      break;
    }
    case E_CROSS:
      fLine(ex - sc(34, ies), ey - sc(34, ies), ex + sc(34, ies), ey + sc(34, ies), sc(14, ies), c);
      fLine(ex - sc(34, ies), ey + sc(34, ies), ex + sc(34, ies), ey - sc(34, ies), sc(14, ies), c);
      break;
    case E_SURPRISED:
      drawSmooth3DEye(ex, ey, sc(54, es), sc(68, es), 0, lidVal);
      if (lidVal > 0.40f) fArc(ex, ey - sc(76, es), sc(34, es), sc(14, es), 1.15f * PI, 1.85f * PI, sc(8, es), c);
      break;
    case E_SKEPTIC:
      baseEye(ex, ey, c, ps, lidVal);
      if (side == skepSide && lidVal > 0.40f) coverTop(ex, ey - sc(8, es), ey, es);
      break;
    case E_SLEEPY:
      baseEye(ex, ey, c, ps, lidVal);
      if (lidVal > 0.40f) coverTop(ex, ey + sc(8, es), ey, es);
      if (side == 1) {
        int zy = ey - sc(58, es) - (int)((now / 45) % 28);
        gfx->setTextSize(3); gfx->setTextColor(c); gfx->setCursor(ex + sc(46, es), zy); gfx->print("z");
        gfx->setTextSize(2); gfx->setCursor(ex + sc(64, es), zy - 18); gfx->print("Z");
      }
      break;
    case E_ANGRY: {
      baseEye(ex, ey, c, ps, lidVal);
      if (lidVal > 0.40f) {
        int rx = sc(EYE_RX + 10, es), ry = sc(EYE_RY + 10, es);
        int outer = ex + side * rx, inner = ex - side * rx;
        fTri(outer, ey - ry, inner, ey - sc(4, es), inner, ey - ry, COL_BLACK);
        fLine(outer, ey - sc(74, es), inner, ey - sc(38, es), sc(10, es), c);
      }
      break;
    }
    case E_SAD: {
      baseEye(ex, ey, c, ps, lidVal);
      if (lidVal > 0.40f) {
        int rx = sc(EYE_RX + 10, es), ry = sc(EYE_RY + 10, es);
        int outer = ex + side * rx, inner = ex - side * rx;
        fTri(outer, ey - sc(6, es), inner, ey - ry, outer, ey - ry, COL_BLACK);
        fLine(outer, ey - sc(44, es), inner, ey - sc(72, es), sc(9, es), c);
      }
      int ty2 = ey + sc(EYE_RY - 10, es) + (int)((now / 25) % 60);
      fEll(ex + side * sc(30, es), ty2, sc(8, es), sc(12, es), gfx->color565(90, 170, 255));
      break;
    }
    case E_LOVE: {
      float hs = (46.0f + 5.0f * sinf(now / 150.0f)) * ies;
      fHeart(ex, ey, hs, gfx->color565(255, 72, 130));
      break;
    }
    case E_WINK:
      if (side == skepSide) fArc(ex, ey + sc(14, ies), sc(44, ies), sc(34, ies), 1.12f * PI, 1.88f * PI, sc(12, ies), c);
      else baseEye(ex, ey, c, ps * 1.05f, lidVal);
      break;
    case E_BLUSH: {
      baseEye(ex, ey, c, ps * 0.96f, lidVal);
      if (side == 1) {
        int dy = (int)(3.0f * sinf(now / 140.0f));
        uint16_t drop = gfx->color565(120, 220, 255);
        int dx = ex + sc(58, es), dy0 = ey - sc(34, es) + dy;
        fCirc(dx, dy0 + sc(10, es), sc(8, es), drop);
        fTri(dx - sc(8, es), dy0 + sc(9, es), dx + sc(8, es), dy0 + sc(9, es), dx, dy0 - sc(8, es), drop);
      }
      break;
    }
    case E_CURIOUS:
      if (side == skepSide) {
        baseEye(ex, ey - sc(4, es), c, ps * 1.12f, lidVal);
        if (lidVal > 0.40f) fArc(ex, ey - sc(80, es), sc(32, es), sc(12, es), 1.15f * PI, 1.85f * PI, sc(7, es), c);
      } else {
        baseEye(ex, ey + sc(4, es), c, ps * 0.84f, lidVal);
        if (lidVal > 0.40f) fLine(ex - sc(26, es), ey - sc(56, es), ex + sc(26, es), ey - sc(56, es), sc(7, es), c);
      }
      break;
    case E_LAUGH: {
      int bob = (int)(4.0f * sinf(now / 70.0f));
      fArc(ex, ey + sc(18, ies) + bob, sc(46, ies), sc(36, ies), 1.15f * PI, 1.85f * PI, sc(13, ies), c);
      break;
    }
    case E_SPARKLE: {
      baseEye(ex, ey, c, ps * 1.06f, lidVal);
      if (lidVal > 0.35f) {
        int sp = sc(14, es) + (int)(4.0f * sinf(now / 120.0f + side));
        fSparkle4(ex - sc(20, es), ey - sc(22, es), sp, COL_WHITE);
        fSparkle4(ex + sc(22, es), ey + sc(16, es), max(6, sp - sc(5, es)), COL_WHITE);
      }
      break;
    }
    case E_EXHAUSTED: {
      int sigh = (int)(3.0f * sinf(now / 750.0f));
      int eyS = ey + sc(6, es) + sigh;
      baseEye(ex, eyS, c, ps * 0.90f, lidVal);
      if (lidVal > 0.40f) {
        int hw = sc(68, es), hh = sc(100, es);
        fRect(ex - hw, eyS - hh, ex + hw, eyS - sc(12, es), COL_BLACK);
        int outer = ex + side * hw, inner = ex - side * hw;
        fTri(inner, eyS - sc(14, es), outer, eyS + sc(8, es), outer, eyS - sc(14, es), COL_BLACK);
        fLine(inner + side * sc(8, es), eyS - sc(8, es), outer - side * sc(6, es), eyS + sc(8, es), sc(7, es), c);
        fArc(ex, eyS + sc(54, es), sc(42, es), sc(14, es), 0.12f * PI, 0.88f * PI, sc(5, es), gfx->color565(95, 105, 128));
      }
      break;
    }
    default: break;
  }
}
static void drawMouthIdx(int idx, int mx, int my, uint16_t c) {
  uint16_t pink = gfx->color565(255, 110, 150);
  uint16_t darkPink = gfx->color565(210, 65, 110);
  switch (idx) {
    case 0:
      fArc(mx - 28, my - 8, 28, 22, 0.05f * PI, 0.95f * PI, 9, c);
      fArc(mx + 28, my - 8, 28, 22, 0.05f * PI, 0.95f * PI, 9, c);
      break;
    case 1:
      fArc(mx, my - 10, 58, 28, 0.08f * PI, 0.92f * PI, 9, c);
      fTri(mx - 34, my + 8, mx - 18, my + 12, mx - 26, my + 32, COL_WHITE);
      fTri(mx + 34, my + 8, mx + 18, my + 12, mx + 26, my + 32, COL_WHITE);
      break;
    case 2: fArc(mx, my - 12, 60, 30, 0.08f * PI, 0.92f * PI, 10, c); break;
    case 3:
      fEll(mx, my - 4, 58, 36, c);
      fRect(mx - 60, my - 42, mx + 60, my - 4, COL_BLACK);
      fEll(mx, my + 20, 24, 10, pink);
      break;
    case 4:
      fEll(mx + 22, my + 24, 16, 22, pink);
      fLine(mx + 22, my + 14, mx + 22, my + 34, 3, darkPink);
      fArc(mx, my - 12, 58, 28, 0.08f * PI, 0.92f * PI, 10, c);
      break;
    case 5:
      fEll(mx, my + 8, 24, 20, c);
      fEll(mx, my + 8, 14, 11, COL_BLACK);
      break;
    default: fLine(mx - 48, my + 4, mx + 48, my + 4, 9, c);
  }
}
static void drawMouthFor(int mx, int my, uint16_t c) {
  switch (cur) {
    case E_SQUINT: case E_SPIRAL: case E_CROSS: {
      int xs[5] = {-54, -27, 0, 27, 54}, ys[5] = {5, -7, 5, -7, 5};
      for (int i = 0; i < 4; i++) fLine(mx + xs[i], my + ys[i], mx + xs[i + 1], my + ys[i + 1], 8, c);
      break;
    }
    case E_STAR: case E_LAUGH: case E_LOVE: drawMouthIdx(3, mx, my, c); break;
    case E_SURPRISED: fEll(mx, my + 6, 26, 22, c); fEll(mx, my + 6, 17, 13, COL_BLACK); break;
    case E_SKEPTIC: fLine(mx - 44, my + 8, mx + 44, my - 4, 8, c); break;
    case E_SLEEPY: fEll(mx, my + 6, 18, 16, c); fEll(mx, my + 6, 9, 7, COL_BLACK); break;
    case E_CURIOUS: fEll(mx, my + 6, 16, 14, c); fEll(mx, my + 6, 7, 5, COL_BLACK); break;
    case E_BLUSH:
      fArc(mx - 18, my - 2, 18, 14, 0.05f * PI, 0.95f * PI, 8, c);
      fArc(mx + 18, my - 2, 18, 14, 0.05f * PI, 0.95f * PI, 8, c);
      break;
    case E_ANGRY: case E_SAD: fArc(mx, my + 26, 52, 24, 1.12f * PI, 1.88f * PI, 9, c); break;
    case E_EXHAUSTED:
      fArc(mx, my + 24, 48, 22, 1.15f * PI, 1.85f * PI, 8, c);
      fEll(mx + 22, my + 12, 10, 12, c);
      fEll(mx + 22, my + 12, 4, 6, COL_BLACK);
      break;
    default: drawMouthIdx(mouthSel, mx, my, c);
  }
}
static void drawAccessory(int exL, int exR, int ey, uint32_t now) {
  if (accIdx == 0 || !isAccUnlocked(accIdx)) return;
  uint16_t gold = gfx->color565(255, 208, 60);
  uint16_t rose = gfx->color565(255, 72, 128);
  int cx = (exL + exR) / 2;
  if (accIdx == 1) {  // Herz-Brille
    fLine(exL + 26, ey - 8, exR - 26, ey - 8, 8, rose);
    fHeartOutline(exL, ey, 68.0f, rose, COL_BLACK);
    fHeartOutline(exR, ey, 68.0f, rose, COL_BLACK);
  } else if (accIdx == 2) {  // Schwebende Doppel-Herzen
    int bob = (int)(5.0f * sinf(now / 260.0f));
    fHeart(cx - 88, ey - 100 + bob, 18.0f, rose);
    fHeart(cx + 88, ey - 94 - bob, 20.0f, gfx->color565(255, 130, 175));
  } else if (accIdx == 3) {  // Rote Rose oben rechts
    int rx = cx + 76, ry = ey - 104 + (int)(2.5f * sinf(now / 500.0f));
    uint16_t leaf = gfx->color565(65, 205, 110);
    uint16_t red = gfx->color565(240, 45, 78);
    fEll(rx - 18, ry + 14, 13, 6, leaf);
    fEll(rx + 18, ry + 14, 13, 6, leaf);
    for (int i = 0; i < 6; i++) {
      float a = i * (PI / 3.0f);
      fCirc(rx + (int)(cosf(a) * 11), ry + (int)(sinf(a) * 11), 10, red);
    }
    fCirc(rx, ry, 8, gfx->color565(175, 20, 48));
    fCirc(rx - 2, ry - 2, 3, gfx->color565(255, 120, 150));
  } else if (accIdx == 4) {  // Krone
    int by = ey - 92 + (int)(2.5f * sinf(now / 420.0f));
    fRect(cx - 38, by - 12, cx + 38, by, gold);
    fTri(cx - 38, by - 12, cx - 32, by - 40, cx - 12, by - 12, gold);
    fTri(cx - 16, by - 12, cx, by - 48, cx + 16, by - 12, gold);
    fTri(cx + 12, by - 12, cx + 32, by - 40, cx + 38, by - 12, gold);
    fCirc(cx, by - 42, 4, rose);
  } else if (accIdx == 5) {  // Heiligenschein
    int hy = ey - 108 + (int)(3.0f * sinf(now / 450.0f));
    fEll(cx, hy, 56, 14, gold);
    fEll(cx, hy, 42, 7, COL_BLACK);
  }
}

// ---------------------------------------------------- Augen-Animation
static void startBlink(uint32_t now) { blinking = true; blinkT0 = now; }
static void showExpr(Expr e, uint32_t now, uint32_t durMs = 4200, int side = 0) {
  nxt = e; swapPending = true;
  if (side == -1 || side == 1) { skepSide = side; keepSide = true; }
  else keepSide = false;
  startBlink(now);
  exprUntil = now + durMs;
  joyUntil = 0;
}
static bool blinkable(Expr e) {
  return e == E_NEUTRAL || e == E_SURPRISED || e == E_SKEPTIC || e == E_SLEEPY ||
         e == E_ANGRY || e == E_SAD || e == E_BLUSH || e == E_CURIOUS || e == E_SPARKLE ||
         e == E_EXHAUSTED;
}
static Expr pickExpr() {  // E_SPIRAL nur noch durch Schuetteln!
  static const Expr list[] = {
    E_HAPPY, E_LOVE, E_SURPRISED, E_SKEPTIC, E_SQUINT, E_STAR, E_SLEEPY, E_CROSS,
    E_ANGRY, E_SAD, E_WINK, E_BLUSH, E_CURIOUS, E_LAUGH, E_SPARKLE
  };
  static const uint8_t w[] = {16, 14, 7, 6, 4, 6, 5, 2, 2, 2, 9, 8, 6, 6, 7};  // Summe 100
  int r = random(100), acc = 0;
  for (int i = 0; i < (int)(sizeof(list) / sizeof(list[0])); i++) {
    acc += w[i];
    if (r < acc) return list[i];
  }
  return E_LOVE;
}
static void updateFace(uint32_t now) {
  static bool wasJoy = false;
  bool joy = !lowBattMode && emotionsOn && (joyUntil != 0) && ((int32_t)(joyUntil - now) > 0);
  if (lowBattMode) {
    joyUntil = 0; wasJoy = false; swapPending = false;
    cur = nxt = E_EXHAUSTED;
  } else if (!emotionsOn) {
    joyUntil = 0; wasJoy = false;
    if (cur != E_NEUTRAL) { cur = nxt = E_NEUTRAL; swapPending = false; }
  } else if (joy) {
    cur = E_HAPPY; blinking = false; lid = 1.0f; swapPending = false; exprUntil = joyUntil;
  } else if (wasJoy) {
    joyUntil = 0; nxt = E_NEUTRAL; keepSide = false; swapPending = true; startBlink(now);
    exprUntil = now + random(3500, 7500);
  }
  if (emotionsOn) wasJoy = joy;

  if (blinking) {
    uint32_t t = now - blinkT0;
    if (t < BLINK_CLOSE) { float p = t / (float)BLINK_CLOSE; lid = 0.5f * (1.0f + cosf(p * PI)); }
    else if (t < BLINK_CLOSE + BLINK_HOLD) {
      lid = 0.0f;
      if (swapPending) {
        cur = emotionsOn ? nxt : E_NEUTRAL;
        if (!keepSide && (cur == E_SKEPTIC || cur == E_WINK || cur == E_CURIOUS)) skepSide = random(2) ? -1 : 1;
        keepSide = false; swapPending = false;
      }
    } else if (t < BLINK_CLOSE + BLINK_HOLD + BLINK_OPEN) {
      float p = (t - BLINK_CLOSE - BLINK_HOLD) / (float)BLINK_OPEN;
      lid = 0.5f * (1.0f - cosf(p * PI));
    } else { blinking = false; lid = 1.0f; }
  } else if (emotionsOn && !lowBattMode && (int32_t)(now - nextBlink) >= 0) {
    if (blinkable(cur)) startBlink(now);
    nextBlink = now + random(2600, 6200);
  }

  if (!lowBattMode && emotionsOn && !touching && (int32_t)(now - exprUntil) >= 0) {
    nxt = (cur == E_NEUTRAL) ? pickExpr() : E_NEUTRAL;
    swapPending = true;
    startBlink(now);
    exprUntil = now + ((nxt == E_NEUTRAL) ? random(4200, 9000) : random(2600, 4800));
  }
  if ((int32_t)(now - nextGaze) >= 0) {
    if (!lowBattMode && cur != E_SPIRAL && cur != E_EXHAUSTED) {
      tx = random(-28, 29); ty = random(-14, 15);
    } else { tx = 0; ty = 0; }
    nextGaze = now + random(1800, 4200);
  }
  gx += (tx - gx) * 0.10f;
  gy += (ty - gy) * 0.10f;
}

// ---------------------------------------------------- Seiten-Renderer
static void drawEyesPage(uint32_t now) {
  float es = mouthOn ? 0.88f : 1.0f;
  int exL = CX - (int)roundf(EYE_DIST * es) + (int)(gx * 0.42f);
  int exR = CX + (int)roundf(EYE_DIST * es) + (int)(gx * 0.42f);
  int ey = (mouthOn ? (EYES_Y - 12) : EYES_Y) + (int)(gy * 0.34f);

  float curLid = blinking ? lid : 1.0f;
  drawEye(-1, exL, ey, now, es, curLid);
  drawEye(1, exR, ey, now, es, curLid);

  if (cur == E_BLUSH || cur == E_LOVE) {
    uint16_t pink = gfx->color565(255, 105, 150);
    fEll(exL - sc(4, es), ey + sc(66, es), sc(30, es), sc(12, es), pink);
    fEll(exR + sc(4, es), ey + sc(66, es), sc(30, es), sc(12, es), pink);
  }
  if (mouthOn) drawMouthFor(CX + (int)(gx * 0.60f), MOUTH_Y + (int)(gy * 0.40f), eyeColor());
  drawAccessory(exL, exR, ey, now);

  if (partnerBadgePulse && (int32_t)(partnerBadgeUntil - now) > 0) {
    float s = 12.0f + 3.0f * sinf(now / 130.0f);
    fHeart(CX, 28, s, gfx->color565(255, 85, 140));
  } else if (partnerOnline) {
    fHeart(CX, 26, 9.0f, gfx->color565(255, 95, 150), false);
  }
  if (toastUntil > 0 && (int32_t)(toastUntil - now) > 0 && toastMsg[0]) {
    drawBtn(73, 366, 320, 42, gfx->color565(32, 22, 34), eyeColor(), toastMsg, 2, COL_WHITE);
  }
}

static void drawPartnerPage(uint32_t now) {
  uint16_t accent = eyeColor();
  uint16_t cardBg = gfx->color565(30, 22, 34);
  uint16_t cardBd = gfx->color565(92, 62, 86);
  uint16_t green = gfx->color565(70, 220, 140);
  uint16_t rose = gfx->color565(255, 82, 140);

  drawCentered(tr("WIR", "US"), 3, 34, accent);

  const char *stLbl = pairingActive ? tr("Suche Partner...", "Searching...")
                    : (partnerOnline ? tr("Partner nah", "Partner nearby")
                    : (paired ? tr("Gekoppelt (wartet)", "Paired (standby)")
                    : tr("Nicht gekoppelt", "Not paired yet")));
  uint16_t stBd = pairingActive ? gfx->color565(255, 208, 70)
                : (partnerOnline ? green : (paired ? accent : cardBd));
  drawBtn(103, 74, 260, 36, cardBg, stBd, stLbl, 2, COL_WHITE);

  // Gemeinsam-Zaehler
  gfx->fillRoundRect(58, 122, 350, 74, 14, cardBg);
  gfx->drawRoundRect(58, 122, 350, 74, 14, cardBd);
  char dbuf[40];
  snprintf(dbuf, sizeof(dbuf), tr("%u Tage", "%u Days"), (unsigned)daysTogether);
  drawTextDE(78, 134, tr("GEMEINSAM SEIT", "TOGETHER"), 1, gfx->color565(215, 190, 210));
  drawTextDE(78, 154, dbuf, 3, COL_WHITE);
  drawBtn(262, 136, 42, 46, gfx->color565(44, 30, 46), cardBd, "-", 3, COL_WHITE);
  drawBtn(310, 136, 42, 46, gfx->color565(44, 30, 46), accent, "+", 3, COL_WHITE);
  drawBtn(358, 136, 40, 46, gfx->color565(44, 30, 46), cardBd, "+10", 1, COL_WHITE);

  if (paired) {
    drawCentered(tr("Herz-Impuls senden:", "Send a heart impulse:"), 2, 208, gfx->color565(225, 195, 215));
    drawBtn(54, 236, 172, 54, gfx->color565(68, 22, 42), rose, tr("Denk an dich", "Thinking"), 2, COL_WHITE);
    drawBtn(240, 236, 172, 54, gfx->color565(68, 22, 42), rose, tr("Umarmung!", "Big Hug!"), 2, COL_WHITE);
    drawBtn(54, 300, 172, 54, gfx->color565(68, 22, 42), rose, tr("Vermiss dich", "Miss you"), 2, COL_WHITE);
    drawBtn(240, 300, 172, 54, gfx->color565(68, 22, 42), rose, tr("Zeit f\303\274r uns", "Us Time"), 2, COL_WHITE);
    char stats[40];
    snprintf(stats, sizeof(stats), tr("Herzen: %u  |  Lvl %u", "Hearts: %u  |  Lvl %u"),
             (unsigned)(qHeartsSent + qHeartsRecv), (unsigned)questLevel());
    drawCentered(stats, 2, 372, COL_GREY);
  } else {
    gfx->fillRoundRect(58, 218, 350, 152, 16, gfx->color565(44, 22, 36));
    gfx->drawRoundRect(58, 218, 350, 152, 16, rose);
    fHeart(CX, 246, 18.0f, rose);
    drawCentered(tr("Tippe auf BEIDEN Buddys", "Tap Pair on BOTH Buddys"), 2, 276, COL_WHITE);
    drawCentered(tr("um sie direkt zu koppeln!", "to link them directly!"), 2, 298, gfx->color565(225, 195, 215));
    drawBtn(103, 322, 260, 42, pairingActive ? gfx->color565(80, 62, 18) : rose, COL_WHITE,
            pairingActive ? tr("Suche l\303\244uft...", "Searching...") : tr("Partner koppeln", "Pair Partner"), 2, COL_WHITE);
  }
  if (toastUntil > 0 && (int32_t)(toastUntil - now) > 0 && toastMsg[0]) {
    drawBtn(73, 366, 320, 42, gfx->color565(32, 22, 34), accent, toastMsg, 2, COL_WHITE);
  }
  drawPageDots(1);
}

static void drawDailyPage() {
  syncQuestPeriods();
  uint16_t accent = eyeColor();
  uint16_t cardBg = gfx->color565(28, 22, 34);
  uint16_t doneBg = gfx->color565(18, 72, 46);
  uint16_t doneBd = gfx->color565(75, 228, 145);
  uint16_t rose = gfx->color565(255, 85, 140);

  drawCentered(tr("PAAR-TAGESQUESTS", "DAILY COUPLE QUESTS"), 2, 42, accent);
  for (int i = 0; i < 3; i++) {
    int y = 76 + i * 96;
    bool done = isSlotDone(0, (uint8_t)i);
    bool pDone = isPartnerSlotDone(0, (uint8_t)i);
    gfx->fillRoundRect(46, y, 374, 86, 12, done ? doneBg : cardBg);
    gfx->drawRoundRect(46, y, 374, 86, 12, done ? doneBd : accent);
    const char *qt = questText(0, (uint8_t)i);
    drawWrappedAt(qt, 2, done ? gfx->color565(200, 255, 220) : COL_WHITE, 27, y + 44, 3);
    if (pDone) fHeart(402, y + 18, 9.0f, rose);
    if (done) fCirc(62, y + 18, 6, doneBd);
  }
  if (!hasValidTime() && dailyDoneCount() == 3) {
    drawBtn(128, 368, 210, 42, cardBg, accent, tr("Neuer Tag >", "New Day >"), 2, COL_WHITE);
  } else {
    char st[40];
    snprintf(st, sizeof(st), tr("Erledigt: %u/3  |  %lu XP", "Done: %u/3  |  %lu XP"), (unsigned)dailyDoneCount(), (unsigned long)qXp);
    drawCentered(st, 2, 376, COL_GREY);
  }
  drawPageDots(2);
}

static void drawSecretPage() {
  syncQuestPeriods();
  uint16_t accent = eyeColor();
  uint16_t rose = gfx->color565(255, 82, 140);
  uint16_t darkRose = gfx->color565(56, 20, 38);
  uint16_t green = gfx->color565(75, 228, 145);

  drawCentered(tr("GEHEIM-MISSION", "SECRET MISSION"), 2, 46, rose);
  if (!secretRevealed) {
    gfx->fillRoundRect(56, 108, 354, 240, 20, darkRose);
    gfx->drawRoundRect(56, 108, 354, 240, 20, rose);
    fHeart(CX, 168, 30.0f, rose);
    drawCentered(tr("Nur f\303\274r DEINE Augen!", "For YOUR eyes only!"), 2, 224, COL_WHITE);
    drawCentered(tr("Kleine \303\234berraschung", "A sweet surprise"), 2, 254, gfx->color565(235, 195, 215));
    drawCentered(tr("f\303\274r deinen Partner.", "for your partner."), 2, 278, gfx->color565(235, 195, 215));
    drawBtn(113, 304, 240, 36, rose, COL_WHITE, tr("Tippen zum \303\226ffnen", "Tap to reveal"), 2, COL_BLACK);
  } else {
    bool done = isSlotDone(3, 0);
    gfx->fillRoundRect(46, 102, 374, 184, 16, done ? gfx->color565(18, 72, 46) : darkRose);
    gfx->drawRoundRect(46, 102, 374, 184, 16, done ? green : rose);
    drawWrappedAt(questText(3, 0), 2, COL_WHITE, 27, 194, 5);
    if (!done) {
      drawBtn(68, 306, 196, 52, gfx->color565(22, 128, 76), green, tr("ERLEDIGT! +30", "DONE! +30"), 2, COL_WHITE);
      drawBtn(274, 306, 124, 52, gfx->color565(34, 24, 38), accent, tr("Tauschen", "Swap"), 2, COL_WHITE);
    } else if (!hasValidTime()) {
      drawBtn(118, 306, 230, 52, gfx->color565(34, 24, 38), rose, tr("Neue Mission >", "New Mission >"), 2, COL_WHITE);
    } else {
      drawBtn(113, 306, 240, 52, gfx->color565(18, 72, 46), green, tr("GEHEIMNIS ERF\303\234LLT!", "SECRET DONE!"), 2, COL_WHITE);
    }
    drawCentered(tr("Wird beim Verlassen verdeckt", "Hides automatically on leave"), 1, 378, COL_GREY);
  }
  drawPageDots(3);
}

static void drawSingleQuestPage(uint8_t kind) {
  syncQuestPeriods();
  uint16_t accent = eyeColor();
  uint16_t green = gfx->color565(75, 228, 145);
  uint16_t rose = gfx->color565(255, 85, 140);
  bool done = isSlotDone(kind, 0);
  bool pDone = isPartnerSlotDone(kind, 0);

  drawCentered(kind == 1 ? tr("WOCHEN-DATE (+50 XP)", "WEEKLY DATE (+50 XP)")
                         : tr("MONATS-HIGHLIGHT (+100)", "MONTHLY STAR (+100)"), 2, 62, accent);
  gfx->fillRoundRect(46, 122, 374, 158, 16, done ? gfx->color565(18, 72, 46) : gfx->color565(28, 22, 34));
  gfx->drawRoundRect(46, 122, 374, 158, 16, done ? green : accent);
  drawWrappedAt(questText(kind, 0), 2, COL_WHITE, 27, 200, 5);
  if (pDone) fHeart(398, 144, 11.0f, rose);

  if (!done) {
    drawBtn(68, 302, 196, 54, gfx->color565(22, 128, 76), green, tr("ERLEDIGT!", "COMPLETE!"), 2, COL_WHITE);
    drawBtn(274, 302, 124, 54, gfx->color565(34, 24, 38), accent, tr("Tauschen", "Swap"), 2, COL_WHITE);
  } else if (!hasValidTime()) {
    drawBtn(118, 302, 230, 54, gfx->color565(34, 24, 38), accent,
            kind == 1 ? tr("Neue Woche >", "New Week >") : tr("Neuer Monat >", "New Month >"), 2, COL_WHITE);
  } else {
    drawBtn(118, 302, 230, 54, gfx->color565(18, 72, 46), green, tr("GESCHAFFT!", "DONE!"), 2, COL_WHITE);
  }
  drawCentered(pDone ? tr("Partner hat schon fertig!", "Partner already completed!")
                     : tr("Gemeinsam schafft ihr alles!", "Together you shine brightest!"), 2, 374, pDone ? rose : COL_GREY);
  drawPageDots(kind == 1 ? 4 : 5);
}

static void drawAchievPage() {
  uint16_t accent = eyeColor();
  uint16_t gold = gfx->color565(255, 208, 65);
  uint16_t cardBg = gfx->color565(28, 22, 34);
  uint16_t cardBd = gfx->color565(72, 58, 80);
  uint8_t lvl = questLevel();
  char hdr[48];
  snprintf(hdr, sizeof(hdr), "LVL %u  -  %s", (unsigned)lvl, tr(LVL_TITLES_DE[lvl - 1], LVL_TITLES_EN[lvl - 1]));
  drawCentered(hdr, 2, 40, accent);

  // XP-Balken
  int bx = 83, by = 68, bw = 300, bh = 16;
  gfx->fillRoundRect(bx, by, bw, bh, 8, gfx->color565(42, 32, 48));
  float frac = 1.0f;
  if (lvl < LVL_N) {
    uint32_t lo = LVL_XP[lvl - 1], hi = LVL_XP[lvl];
    frac = (hi > lo) ? constrain((float)(qXp - lo) / (float)(hi - lo), 0.0f, 1.0f) : 1.0f;
  }
  int fw = (int)roundf(bw * frac);
  if (fw > 4) gfx->fillRoundRect(bx, by, fw, bh, 8, accent);

  char sub[40];
  snprintf(sub, sizeof(sub), tr("Erfolge: %d/%d  |  %lu XP", "Unlocked: %d/%d  |  %lu XP"), achUnlockedCount(), ACH_N, (unsigned long)qXp);
  drawCentered(sub, 2, 92, COL_GREY);

  int base = achPage * 3;
  for (int i = 0; i < 3; i++) {
    int idx = base + i;
    int y = 122 + i * 70;
    bool got = (qAchBits & (1u << idx)) != 0;
    gfx->fillRoundRect(58, y, 350, 62, 10, got ? gfx->color565(56, 40, 22) : cardBg);
    gfx->drawRoundRect(58, y, 350, 62, 10, got ? gold : cardBd);
    fHeart(84, y + 31, got ? 11.0f : 8.0f, got ? gold : gfx->color565(85, 72, 92), false);
    drawTextDE(108, y + 12, tr(ACH_DEFS_DE[idx].title, ACH_DEFS_EN[idx].title), 2, got ? COL_WHITE : COL_GREY);
    drawTextDE(108, y + 36, tr(ACH_DEFS_DE[idx].desc, ACH_DEFS_EN[idx].desc), 1, got ? gfx->color565(245, 222, 170) : gfx->color565(135, 128, 145));
  }
  char pLbl[16];
  snprintf(pLbl, sizeof(pLbl), "%d/4 >", (int)achPage + 1);
  drawBtn(68, 342, 104, 48, cardBg, cardBd, pLbl, 2, COL_WHITE);
  drawBtn(178, 342, 114, 48, cardBg, accIdx ? gold : cardBd, tr(ACC_NAMES_DE[accIdx], ACC_NAMES_EN[accIdx]), 1, COL_WHITE);
  drawBtn(298, 342, 100, 48, cardBg, accent, colLabel(), 1, COL_WHITE);
  drawPageDots(6);
}

static void drawQuestConfirmOverlay() {
  uint16_t accent = eyeColor();
  uint16_t green = gfx->color565(75, 228, 145);
  gfx->fillRoundRect(42, 74, 382, 318, 22, gfx->color565(28, 20, 32));
  gfx->drawRoundRect(42, 74, 382, 318, 22, accent);
  const char *hdr = (confirmKind == 0) ? tr("TAGES-QUEST", "DAILY QUEST")
                  : (confirmKind == 1) ? tr("WOCHEN-DATE", "WEEKLY DATE")
                  : (confirmKind == 2) ? tr("MONATS-HIGHLIGHT", "MONTHLY STAR")
                                       : tr("GEHEIM-MISSION", "SECRET MISSION");
  drawCentered(hdr, 2, 98, accent);
  drawWrappedAt(questText(confirmKind, confirmSlot), 2, COL_WHITE, 26, 186, 5);
  drawBtn(72, 266, 322, 54, gfx->color565(22, 128, 76), green, tr("ERLEDIGT BEST\303\204TIGEN", "CONFIRM COMPLETE"), 2, COL_WHITE);
  drawBtn(72, 330, 154, 44, gfx->color565(42, 32, 48), accent, tr("Tauschen", "Swap"), 2, COL_WHITE);
  drawBtn(240, 330, 154, 44, gfx->color565(42, 32, 48), COL_GREY, tr("Zur\303\274ck", "Back"), 2, COL_WHITE);
}

static void drawQuestCelebOverlay(uint32_t now) {
  uint16_t accent = eyeColor();
  uint16_t gold = gfx->color565(255, 210, 65);
  float pulse = 1.0f + 0.14f * sinf(now / 130.0f);
  fHeart(CX, 140, 44.0f * pulse, gfx->color565(255, 72, 130));
  for (int i = 0; i < 10; i++) {
    float a = i * (2.0f * PI / 10.0f) + now * 0.002f;
    fHeart(CX + (int)(cosf(a) * 145), CY + (int)(sinf(a) * 125), 9.0f, (i % 2) ? gold : accent, false);
  }
  drawCentered(tr("GESCHAFFT!", "COMPLETE!"), 3, 224, COL_WHITE);
  char xpBuf[32];
  snprintf(xpBuf, sizeof(xpBuf), "+%u XP", (unsigned)questCelebXp);
  drawCentered(xpBuf, 3, 268, gold);
  if (questCelebNewLvl > questCelebOldLvl && questCelebNote[0]) drawCentered(questCelebNote, 2, 312, accent);
  if (questCelebAch[0]) drawCentered(questCelebAch, 2, 340, gold);
  drawCentered(tr("Tippen zum Weitergehen", "Tap to continue"), 2, 378, COL_GREY);
}

static void drawHeartOverlay(uint32_t now) {
  uint16_t rose = gfx->color565(255, 65, 128);
  uint16_t soft = gfx->color565(255, 145, 185);
  gfx->fillScreen(gfx->color565(34, 8, 20));
  float s = 54.0f + 8.0f * sinf(now / 150.0f);
  for (int i = 0; i < 8; i++) {
    float a = i * (PI / 4.0f) + now * 0.0012f;
    int px = CX + (int)(cosf(a) * 150);
    int py = CY - 10 + (int)(sinf(a) * 135);
    fHeart(px, py, 10.0f, (i % 2 == 0) ? soft : rose, false);
  }
  fHeart(CX, 162, s, rose);
  drawCentered(tr("VON DEINEM SCHATZ", "FROM YOUR PARTNER"), 2, 248, soft);
  drawWrappedAt(tr(IMPULSE_MSG_DE[heartImpulseIdx], IMPULSE_MSG_EN[heartImpulseIdx]), 2, COL_WHITE, 26, 304, 2);
  drawCentered(tr("Tippen = Schlie\303\237en", "Tap to close"), 2, 376, COL_GREY);
}

static void drawDayOverlay() {
  uint16_t accent = eyeColor();
  uint16_t paperBg = gfx->color565(30, 22, 34);
  fCirc(CX, CY, 222, paperBg);
  for (int r = 219; r <= 224; r++) gfx->drawCircle(CX, CY, r, accent);
  fRect(CX - 104, 38, CX + 104, 92, gfx->color565(215, 58, 92));
  struct tm ti;
  if (getLocalTm(ti)) {
    char buf[40];
    snprintf(buf, sizeof(buf), "%s %d", tr(MON_FULL_DE[ti.tm_mon % 12], MON_FULL_EN[ti.tm_mon % 12]), ti.tm_year + 1900);
    drawCentered(buf, 2, 58, COL_WHITE);
    drawCentered(tr(WD_FULL_DE[ti.tm_wday % 7], WD_FULL_EN[ti.tm_wday % 7]), 2, 114, accent);
    snprintf(buf, sizeof(buf), "%02d", ti.tm_mday);
    drawCentered(buf, 7, 152, COL_WHITE);
    snprintf(buf, sizeof(buf), tr("KW %02d  |  %02d:%02d", "WK %02d  |  %02d:%02d"), isoWeekNumber(ti), ti.tm_hour, ti.tm_min);
    drawCentered(buf, 2, 242, COL_GREY);
  } else {
    drawCentered("CUDDLEBUDDY", 2, 58, COL_WHITE);
    fHeart(CX, 168, 36.0f, gfx->color565(255, 78, 138));
  }
  char db[40];
  snprintf(db, sizeof(db), tr("Gemeinsam: %u Tage", "Together: %u Days"), (unsigned)daysTogether);
  drawCentered(db, 2, 286, COL_WHITE);
  char hb[40];
  snprintf(hb, sizeof(hb), tr("Herzen: %u  |  Lvl %u", "Hearts: %u  |  Lvl %u"),
           (unsigned)(qHeartsSent + qHeartsRecv), (unsigned)questLevel());
  drawCentered(hb, 2, 318, accent);
  drawCentered(partnerOnline ? tr("Partner ist in der N\303\244he!", "Partner is nearby!")
                             : (paired ? tr("Partner gekoppelt", "Partner paired") : tr("Noch nicht gekoppelt", "Not paired yet")),
               2, 348, partnerOnline ? gfx->color565(75, 228, 145) : COL_GREY);
  drawCentered(tr("Tippen = Schlie\303\237en", "Tap to close"), 2, 384, COL_GREY);
}

static void drawMiniFlag(int x, int y, int w, int h, bool isEN) {
  if (!isEN) {
    int sh = h / 3;
    gfx->fillRect(x, y, w, sh, COL_BLACK);
    gfx->fillRect(x, y + sh, w, sh, gfx->color565(220, 42, 42));
    gfx->fillRect(x, y + sh * 2, w, h - sh * 2, gfx->color565(255, 204, 0));
  } else {
    gfx->fillRect(x, y, w, h, gfx->color565(18, 48, 128));
    gfx->fillRect(x + w / 2 - 6, y, 12, h, COL_WHITE);
    gfx->fillRect(x, y + h / 2 - 6, w, 12, COL_WHITE);
    gfx->fillRect(x + w / 2 - 3, y, 6, h, gfx->color565(215, 36, 46));
    gfx->fillRect(x, y + h / 2 - 3, w, 6, gfx->color565(215, 36, 46));
  }
  gfx->drawRect(x, y, w, h, COL_WHITE);
}
static void drawLangPicker() {
  uint16_t accent = eyeColor();
  uint16_t cardBg = gfx->color565(30, 22, 34);
  gfx->drawCircle(CX, CY, 224, accent);
  gfx->drawCircle(CX, CY, 221, accent);
  drawCentered("SPRACHE / LANGUAGE", 2, 66, accent);
  drawCentered("Bitte w\303\244hlen / Choose", 2, 98, COL_WHITE);
  gfx->fillRoundRect(68, 148, 330, 84, 16, cardBg);
  gfx->drawRoundRect(68, 148, 330, 84, 16, accent);
  drawMiniFlag(92, 168, 66, 44, false);
  drawTextDE(184, 178, "DEUTSCH", 3, COL_WHITE);
  gfx->fillRoundRect(68, 252, 330, 84, 16, cardBg);
  gfx->drawRoundRect(68, 252, 330, 84, 16, accent);
  drawMiniFlag(92, 272, 66, 44, true);
  drawTextDE(184, 282, "ENGLISH", 3, COL_WHITE);
  drawCentered("Im Men\303\274 \303\244nderbar", 2, 360, COL_GREY);
  drawCentered("Changeable in Menu", 2, 386, COL_GREY);
}
static void drawSettingsPage(uint32_t now) {
  uint16_t accent = eyeColor();
  uint16_t cardBg = gfx->color565(28, 22, 34);
  uint16_t cardBd = gfx->color565(74, 58, 82);
  uint16_t greenBd = gfx->color565(70, 220, 140);
  if (setPage == 0) {
    drawCentered(tr("CUDDLEBUDDY 1/2", "CUDDLEBUDDY 1/2"), 2, 42, accent);
    char pBtn[40];
    if (pairingActive) {
      int leftS = max(0, (int)((pairingUntil - now) / 1000));
      snprintf(pBtn, sizeof(pBtn), tr("Suche Partner... %ds", "Searching... %ds"), leftS);
    } else if (partnerOnline) snprintf(pBtn, sizeof(pBtn), "%s", tr("Partner nah (Neu koppeln)", "Partner near (Re-pair)"));
    else if (paired) snprintf(pBtn, sizeof(pBtn), "%s", tr("Gekoppelt (Neu koppeln)", "Paired (Re-pair)"));
    else snprintf(pBtn, sizeof(pBtn), "%s", tr("Partner koppeln", "Pair Partner"));
    drawBtn(63, 82, 340, 54, cardBg, partnerOnline ? greenBd : (pairingActive ? gfx->color565(255, 208, 70) : accent), pBtn, 2, COL_WHITE);
    const char *onLbl = tr("An", "On"), *offLbl = tr("Aus", "Off");
    drawTwoLineBtn(58, 148, 170, 54, cardBg, emotionsOn ? greenBd : cardBd, tr("EMOTIONEN", "EMOTIONS"), emotionsOn ? onLbl : offLbl);
    drawTwoLineBtn(238, 148, 170, 54, cardBg, mouthOn ? greenBd : cardBd, tr("MUND", "MOUTH"), mouthOn ? onLbl : offLbl);
    drawTwoLineBtn(58, 214, 170, 54, cardBg, accent, tr("SPRACHE", "LANGUAGE"), (lang == 1) ? "English" : "Deutsch");
    drawTwoLineBtn(238, 214, 170, 54, cardBg, accent, tr("HELLIGKEIT", "BRIGHTNESS"), tr(BRI_LABELS_DE[briLevel], BRI_LABELS_EN[briLevel]));
    drawBtn(123, 282, 220, 50, cardBg, accent, tr("Aussehen >", "Look >"), 2, COL_WHITE);
    if (toastUntil > 0 && (int32_t)(toastUntil - now) > 0 && toastMsg[0]) {
      drawCentered(toastMsg, 2, 350, accent);
    } else if (battPresent) {
      char bmsg[32];
      snprintf(bmsg, sizeof(bmsg), battCharging ? tr("Akku: %d%% (l\303\244dt)", "Batt: %d%% (chg)") : tr("Akku: %d%%", "Batt: %d%%"), (int)battPct);
      drawCentered(bmsg, 2, 350, lowBattMode ? gfx->color565(245, 70, 75) : accent);
    } else {
      drawCentered(tr("ESP-NOW Direktfunk aktiv", "ESP-NOW direct radio on"), 2, 350, COL_GREY);
    }
    drawCentered(tr("^ Aussehen | v Zur\303\274ck", "^ Look | v Back"), 2, 382, COL_GREY);
  } else {
    drawCentered(tr("AUSSEHEN 2/2", "LOOK 2/2"), 2, 42, accent);
    drawTwoLineBtn(63, 106, 164, 64, cardBg, cardBd, tr("AUGENFORM", "EYE SHAPE"), tr(SHAPE_NAMES_DE[eyeShape], SHAPE_NAMES_EN[eyeShape]));
    gfx->fillRoundRect(239, 106, 164, 64, 10, cardBg);
    gfx->drawRoundRect(239, 106, 164, 64, 10, cardBd);
    const char *cl = tr("FARBE", "COLOR");
    drawTextDE(239 + (164 - textVisualLen(cl) * 6) / 2, 115, cl, 1, gfx->color565(195, 185, 205));
    fCirc(239 + 82, 148, 12, accent);
    gfx->drawCircle(239 + 82, 148, 13, COL_WHITE);
    drawTwoLineBtn(63, 186, 164, 64, cardBg, cardBd, tr("MUND-FORM", "MOUTH"), tr(MOUTH_LABELS_DE[mouthSel], MOUTH_LABELS_EN[mouthSel]));
    drawTwoLineBtn(239, 186, 164, 64, cardBg, accIdx ? accent : cardBd, "EXTRA", tr(ACC_NAMES_DE[accIdx], ACC_NAMES_EN[accIdx]));
    drawBtn(123, 280, 220, 52, cardBg, accent, tr("< Zur\303\274ck (1/2)", "< Back (1/2)"), 2, COL_WHITE);
    drawCentered(tr("v Seite 1 | ^ Zur\303\274ck", "v Page 1 | ^ Back"), 2, 382, COL_GREY);
  }
}

// ---------------------------------------------------- Touch-Steuerung
static void touchToLogical(int &x, int &y) {
  int ox = x, oy = y;
  switch (rotK & 3) {
    case 1: x = oy; y = H - 1 - ox; break;
    case 2: x = W - 1 - ox; y = H - 1 - oy; break;
    case 3: x = W - 1 - oy; y = ox; break;
    default: break;
  }
  x = constrain(x, 0, W - 1);
  y = constrain(y, 0, H - 1);
}
static void handlePageTap(int x, int y, uint32_t now) {
  if (page == P_PARTNER) {
    if (hitRect(x, y, 262, 136, 42, 46) && daysTogether > 1) {
      daysTogether--; prefs.putUShort("days", daysTogether); sendDaysSync();
    } else if (hitRect(x, y, 310, 136, 42, 46)) {
      daysTogether++; prefs.putUShort("days", daysTogether); sendDaysSync();
    } else if (hitRect(x, y, 358, 136, 40, 46)) {
      daysTogether += 10; prefs.putUShort("days", daysTogether); sendDaysSync();
    } else if (paired) {
      if (hitRect(x, y, 54, 236, 172, 54)) sendHeartImpulse(0, now);
      else if (hitRect(x, y, 240, 236, 172, 54)) sendHeartImpulse(1, now);
      else if (hitRect(x, y, 54, 300, 172, 54)) sendHeartImpulse(2, now);
      else if (hitRect(x, y, 240, 300, 172, 54)) sendHeartImpulse(3, now);
      else if (hitRect(x, y, 103, 74, 260, 36)) startPairing(now);
    } else if (hitRect(x, y, 58, 218, 350, 152) || hitRect(x, y, 103, 74, 260, 36)) {
      startPairing(now);
    }
  } else if (page == P_DAILY) {
    for (int i = 0; i < 3; i++) {
      if (hitRect(x, y, 46, 76 + i * 96, 374, 86)) {
        if (!isSlotDone(0, (uint8_t)i)) { confirmKind = 0; confirmSlot = (uint8_t)i; questConfirmActive = true; }
        return;
      }
    }
    if (!hasValidTime() && dailyDoneCount() == 3 && hitRect(x, y, 128, 368, 210, 42)) {
      qOffD++; qDailyDoneMask = 0; qSkipD[0] = qSkipD[1] = qSkipD[2] = 0;
      prefs.putUShort("qod", qOffD); prefs.putUChar("qdm", 0);
      prefs.putUChar("qs0", 0); prefs.putUChar("qs1", 0); prefs.putUChar("qs2", 0);
      sendDayAdvance();
    }
  } else if (page == P_SECRET) {
    if (!secretRevealed) {
      if (hitRect(x, y, 56, 108, 354, 240)) secretRevealed = true;
    } else {
      bool done = isSlotDone(3, 0);
      if (!done && hitRect(x, y, 68, 306, 196, 52)) completeQuest(3, 0, now);
      else if (!done && hitRect(x, y, 274, 306, 124, 52)) { qSkipS++; prefs.putUChar("qss", qSkipS); }
      else if (done && !hasValidTime() && hitRect(x, y, 118, 306, 230, 52)) {
        qOffS++; qSecretDone = 0; qSkipS = 0;
        prefs.putUShort("qos", qOffS); prefs.putUChar("qsd", 0); prefs.putUChar("qss", 0);
      }
    }
  } else if (page == P_WEEKLY || page == P_MONTHLY) {
    uint8_t kind = (page == P_WEEKLY) ? 1 : 2;
    bool done = isSlotDone(kind, 0);
    if (!done && hitRect(x, y, 68, 302, 196, 54)) { confirmKind = kind; confirmSlot = 0; questConfirmActive = true; }
    else if (!done && hitRect(x, y, 46, 122, 374, 158)) { confirmKind = kind; confirmSlot = 0; questConfirmActive = true; }
    else if (!done && hitRect(x, y, 274, 302, 124, 54)) {
      if (kind == 1) { qSkipW++; prefs.putUChar("qsw", qSkipW); }
      else { qSkipM++; prefs.putUChar("qsm", qSkipM); }
    } else if (done && !hasValidTime() && hitRect(x, y, 118, 302, 230, 54)) {
      if (kind == 1) { qOffW++; qWeeklyDone = 0; qSkipW = 0; prefs.putUShort("qow", qOffW); prefs.putUChar("qwd", 0); prefs.putUChar("qsw", 0); }
      else { qOffM++; qMonthlyDone = 0; qSkipM = 0; prefs.putUShort("qom", qOffM); prefs.putUChar("qmd", 0); prefs.putUChar("qsm", 0); }
    }
  } else if (page == P_ACHIEV) {
    if (hitRect(x, y, 68, 342, 104, 48)) achPage = (uint8_t)((achPage + 1) % 4);
    else if (hitRect(x, y, 178, 342, 114, 48)) { accIdx = nextUnlockedAcc(accIdx); prefs.putUChar("acc", accIdx); }
    else if (hitRect(x, y, 298, 342, 100, 48)) { colIdx = nextUnlockedColor(colIdx); prefs.putUChar("col", colIdx); }
  } else if (page == P_SETTINGS) {
    if (setPage == 0) {
      if (hitRect(x, y, 63, 82, 340, 54)) startPairing(now);
      else if (hitRect(x, y, 58, 148, 170, 54)) {
        emotionsOn = !emotionsOn; prefs.putBool("emo", emotionsOn);
        if (!emotionsOn) { cur = nxt = E_NEUTRAL; joyUntil = 0; swapPending = false; }
      } else if (hitRect(x, y, 238, 148, 170, 54)) { mouthOn = !mouthOn; prefs.putBool("mon", mouthOn); }
      else if (hitRect(x, y, 58, 214, 170, 54)) { lang = (lang == 0) ? 1 : 0; prefs.putUChar("lang", lang); }
      else if (hitRect(x, y, 238, 214, 170, 54)) {
        briLevel = (uint8_t)((briLevel + 1) % 3); prefs.putUChar("bri", briLevel); panel->setBrightness(BRI_VALS[briLevel]);
      } else if (hitRect(x, y, 123, 282, 220, 50)) setPage = 1;
    } else {
      if (hitRect(x, y, 63, 106, 164, 64)) { eyeShape = (uint8_t)((eyeShape + 1) % SHAPE_N); prefs.putUChar("shape", eyeShape); }
      else if (hitRect(x, y, 239, 106, 164, 64)) { colIdx = nextUnlockedColor(colIdx); prefs.putUChar("col", colIdx); }
      else if (hitRect(x, y, 63, 186, 164, 64)) { mouthSel = (uint8_t)((mouthSel + 1) % MOUTH_N); prefs.putUChar("mouth", mouthSel); }
      else if (hitRect(x, y, 239, 186, 164, 64)) { accIdx = nextUnlockedAcc(accIdx); prefs.putUChar("acc", accIdx); }
      else if (hitRect(x, y, 123, 280, 220, 52)) setPage = 0;
    }
  } else if (page == P_EYES && emotionsOn && !lowBattMode) {
    static const Expr react[] = {E_LOVE, E_WINK, E_LOVE, E_SPARKLE, E_LAUGH, E_BLUSH, E_CURIOUS};
    showExpr(react[random(sizeof(react) / sizeof(react[0]))], now, 3200, (x < CX) ? -1 : 1);
  }
}
static void handleTouch(uint32_t now) {
  static uint32_t lastPoll = 0, lastSeen = 0, t0 = 0;
  static uint8_t missCnt = 2;
  static bool down = false;
  static int sx = 0, sy = 0, mx = 0, my = 0, sxL = 0, syL = 0;
  if (now - lastPoll < 25) return;
  lastPoll = now;

  if (touchOk) {
    TouchPoints tp = touch.getTouchPoints();
    if (tp.hasPoints()) {
      const TouchPoint &p = tp.getPoint(0);
      lastSeen = now; missCnt = 0; mx = p.x; my = p.y;
    } else if (missCnt < 2) missCnt++;
  }
  bool pressed = (missCnt < 2);
  if (pressed) {
    int lx = mx, ly = my;
    touchToLogical(lx, ly);
    lxLog = lx; lyLog = ly;
    if (!down) { down = true; t0 = now; sx = mx; sy = my; sxL = lx; syL = ly; }
    touching = true;
    if (!dayOverlayActive && !heartOverlayActive && !lowBattMode && emotionsOn && page == P_EYES && now - t0 >= 250) {
      joyUntil = now + 2000;
    }
  } else touching = false;

  if (!pressed && down) {
    down = false;
    uint32_t dur = (lastSeen >= t0) ? (lastSeen - t0) : 0;
    int moved = abs(mx - sx) + abs(my - sy);
    int dxl = lxLog - sxL, dyl = lyLog - syL;
    int ax = abs(dxl), ay = abs(dyl);

    if (langSetupActive) {
      if (dur < 550 && ax < 60 && ay < 60) {
        if (hitRect(lxLog, lyLog, 58, 140, 350, 100)) { lang = 0; prefs.putUChar("lang", 0); langSetupActive = false; }
        else if (hitRect(lxLog, lyLog, 58, 244, 350, 100)) { lang = 1; prefs.putUChar("lang", 1); langSetupActive = false; }
      }
      lastGlobalTap = 0; return;
    }
    if (heartOverlayActive) {
      if ((now - heartOverlayAt) > 350) heartOverlayActive = false;
      lastGlobalTap = 0; return;
    }
    if ((int32_t)(questCelebUntil - now) > 0) { questCelebUntil = 0; lastGlobalTap = 0; return; }
    if (dayOverlayActive) { if ((now - dayOverlayAt) > 350) dayOverlayActive = false; lastGlobalTap = 0; return; }
    if (questConfirmActive) {
      lastGlobalTap = 0;
      if (ax >= ay && ax > 90 && dur < 800) { questConfirmActive = false; return; }
      if (dur < 450 && moved < 55) {
        if (hitRect(lxLog, lyLog, 72, 266, 322, 54)) { questConfirmActive = false; completeQuest(confirmKind, confirmSlot, now); }
        else if (hitRect(lxLog, lyLog, 72, 330, 154, 44)) {
          if (confirmKind == 0) { qSkipD[confirmSlot]++; prefs.putUChar(confirmSlot == 0 ? "qs0" : (confirmSlot == 1 ? "qs1" : "qs2"), qSkipD[confirmSlot]); }
          else if (confirmKind == 1) { qSkipW++; prefs.putUChar("qsw", qSkipW); }
          else if (confirmKind == 2) { qSkipM++; prefs.putUChar("qsm", qSkipM); }
          questConfirmActive = false;
        } else if (hitRect(lxLog, lyLog, 240, 330, 154, 44)) questConfirmActive = false;
      }
      return;
    }
    if (ay > ax && ay > 70 && dur < 800) {
      lastGlobalTap = 0;
      if (page == P_SETTINGS) {
        if (dyl < 0) { if (setPage == 0) setPage = 1; else { page = prevMainPage; setPage = 0; } }
        else { if (setPage == 1) setPage = 0; else { page = prevMainPage; setPage = 0; } }
      } else { prevMainPage = page; page = P_SETTINGS; setPage = 0; joyUntil = 0; secretRevealed = false; }
      return;
    }
    if (ax >= ay && ax > 90 && dur < 800) {
      lastGlobalTap = 0;
      if (page == P_SETTINGS) page = prevMainPage;
      else { page = (uint8_t)((page + (dxl < 0 ? 1 : MAIN_PAGE_N - 1)) % MAIN_PAGE_N); prevMainPage = page; }
      setPage = 0; joyUntil = 0; secretRevealed = false;
      return;
    }
    bool isShortTap = (dur < 450 && moved < 55);
    bool allowDbl = (page == P_EYES || page == P_PARTNER || page == P_ACHIEV || page == P_SETTINGS);
    if (allowDbl && isShortTap && lastGlobalTap > 0 && t0 >= lastGlobalTap && (t0 - lastGlobalTap) <= 650 && lastTapPage == page) {
      lastGlobalTap = 0; dayOverlayActive = true; dayOverlayAt = now; joyUntil = 0; return;
    }
    if (allowDbl && isShortTap) { lastGlobalTap = lastSeen; lastTapPage = page; }
    else lastGlobalTap = 0;
    if (isShortTap) handlePageTap(lxLog, lyLog, now);
  }
}

// ---------------------------------------------------- BOOT-Taste
static void handleButton(uint32_t now) {
  static bool down = false;
  static uint32_t t0 = 0;
  bool b = (digitalRead(BOOT_PIN) == LOW);
  if (b && !down) { down = true; t0 = now; }
  if (!b && down) {
    down = false;
    uint32_t d = now - t0;
    if (langSetupActive && d > 30 && d <= 900) { lang = 0; prefs.putUChar("lang", 0); langSetupActive = false; return; }
    if (d > 3000) { rotK = (rotK + 1) & 3; prefs.putUChar("rot", rotK); delay(100); ESP.restart(); }
    else if (d > 900) { colIdx = nextUnlockedColor(colIdx); prefs.putUChar("col", colIdx); }
    else if (d > 30) { eyeShape = (uint8_t)((eyeShape + 1) % SHAPE_N); prefs.putUChar("shape", eyeShape); }
  }
}

// ---------------------------------------------------- RTC, PMIC (AXP2101) & IMU (QMI8658)
static uint8_t bcd2dec(uint8_t v) { return ((v >> 4) * 10) + (v & 0x0F); }
static bool rtcLoadToSystem() {
  Wire.beginTransmission(RTC_ADDR);
  Wire.write((uint8_t)0x04);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)RTC_ADDR, (size_t)7) != 7) return false;
  uint8_t b[7]; for (int i = 0; i < 7; i++) b[i] = Wire.read();
  rtcOk = true;
  if (b[0] & 0x80) return false;
  int ss = bcd2dec(b[0] & 0x7F), mm = bcd2dec(b[1] & 0x7F), hh = bcd2dec(b[2] & 0x3F);
  int dd = bcd2dec(b[3] & 0x3F), mo = bcd2dec(b[5] & 0x1F), yy = 2000 + bcd2dec(b[6]);
  if (yy < 2024 || mo < 1 || mo > 12 || dd < 1 || dd > 31 || hh > 23 || mm > 59 || ss > 59) return false;
  int y = yy - (mo <= 2);
  int era = (y >= 0 ? y : y - 399) / 400;
  int yoe = y - era * 400;
  int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + dd - 1;
  int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  time_t ep = (time_t)((int64_t)(era * 146097 + doe - 719468) * 86400LL + hh * 3600LL + mm * 60LL + ss);
  struct timeval tv = {ep, 0};
  settimeofday(&tv, nullptr);
  return true;
}
static bool i2cReadReg(uint8_t addr, uint8_t reg, uint8_t &out) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)addr, (size_t)1) != 1) return false;
  out = Wire.read();
  return true;
}
static bool i2cWriteReg(uint8_t addr, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(val);
  return (Wire.endTransmission() == 0);
}
static void initPMU() {
  uint8_t id = 0;
  if (i2cReadReg(AXP2101_ADDR, 0x03, id) && id == 0x4A) {
    i2cWriteReg(AXP2101_ADDR, 0x30, 0x0F);
    pmuOk = true;
  }
}
static void pollBattery(uint32_t now) {
  static uint32_t lastBatPoll = 0;
  if (!pmuOk || (lastBatPoll != 0 && (now - lastBatPoll < 3000))) return;
  lastBatPoll = now;
  uint8_t st1 = 0, st2 = 0, pct = 0;
  if (!i2cReadReg(AXP2101_ADDR, 0x00, st1) || !i2cReadReg(AXP2101_ADDR, 0x01, st2)) return;
  if (!i2cReadReg(AXP2101_ADDR, 0xA4, pct)) return;
  battPresent = ((st1 & 0x08) != 0) && pct <= 100;
  battCharging = ((st2 & 0x60) == 0x20);
  if (battPresent) {
    battPct = pct;
    if (pct <= 20) {
      if (lowBattHits < 3) lowBattHits++;
      if (lowBattHits >= 2 && !lowBattMode) { lowBattMode = true; cur = nxt = E_EXHAUSTED; swapPending = false; joyUntil = 0; }
    } else {
      lowBattHits = 0;
      if (lowBattMode && pct >= 23) { lowBattMode = false; cur = nxt = E_NEUTRAL; swapPending = false; }
    }
  } else { battPct = 100; lowBattHits = 0; lowBattMode = false; }
}
static void initIMU() {
  static const uint8_t ADDRS[2] = {0x6B, 0x6A};
  for (int i = 0; i < 2; i++) {
    imuAddr = ADDRS[i];
    uint8_t id = 0;
    if (i2cReadReg(imuAddr, 0x00, id) && id == 0x05) {
      if (i2cWriteReg(imuAddr, 0x02, 0x60) &&
          i2cWriteReg(imuAddr, 0x03, 0x23) &&
          i2cWriteReg(imuAddr, 0x08, 0x01)) {
        imuOk = true;
        Serial.println("QMI8658 IMU bereit");
        return;
      }
    }
  }
  imuOk = false;
}
static void pollShakeImu(uint32_t now) {
  static uint32_t lastPoll = 0, lastPeakAt = 0, windowStart = 0, lastShakeAt = 0;
  static float prevAx = 0.0f, prevAy = 0.0f, prevAz = 1.0f;
  static bool hasPrev = false;
  static uint8_t peaks = 0;
  if (!imuOk || (now - lastPoll < 30)) return;
  lastPoll = now;
  Wire.beginTransmission(imuAddr);
  Wire.write((uint8_t)0x35);
  if (Wire.endTransmission(false) != 0) return;
  if (Wire.requestFrom((uint8_t)imuAddr, (size_t)6) != 6) return;
  uint8_t b[6]; for (int i = 0; i < 6; i++) b[i] = Wire.read();
  float ax = (int16_t)((uint16_t)b[0] | ((uint16_t)b[1] << 8)) / 4096.0f;
  float ay = (int16_t)((uint16_t)b[2] | ((uint16_t)b[3] << 8)) / 4096.0f;
  float az = (int16_t)((uint16_t)b[4] | ((uint16_t)b[5] << 8)) / 4096.0f;
  if (!hasPrev) { prevAx = ax; prevAy = ay; prevAz = az; hasPrev = true; return; }
  float jerk = fabsf(ax - prevAx) + fabsf(ay - prevAy) + fabsf(az - prevAz);
  float dev = fabsf(sqrtf(ax * ax + ay * ay + az * az) - 1.0f);
  prevAx = ax; prevAy = ay; prevAz = az;
  if (peaks > 0 && (now - windowStart) > 700) peaks = 0;
  if ((jerk > 1.45f || dev > 1.05f) && (now - lastPeakAt) > 80) {
    lastPeakAt = now;
    if (peaks == 0) windowStart = now;
    peaks++;
    if (peaks >= 3 && (lastShakeAt == 0 || (now - lastShakeAt) > 4500)) {
      peaks = 0; lastShakeAt = now;
      if (page == P_EYES && emotionsOn && !lowBattMode && !langSetupActive && !dayOverlayActive && !heartOverlayActive) {
        cur = E_SPIRAL; nxt = E_NEUTRAL; swapPending = false; blinking = false; lid = 1.0f; joyUntil = 0; exprUntil = now + 3800;
      }
    }
  }
}

// ---------------------------------------------------- Setup / Loop
void setup() {
  Serial.begin(115200);
  randomSeed((uint32_t)micros() ^ (uint32_t)ESP.getEfuseMac());
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
  tzset();
  pinMode(BOOT_PIN, INPUT_PULLUP);
  prefs.begin("couplebuddy", false);
  rotK = prefs.getUChar("rot", 1) & 3;
  uint8_t savedLang = prefs.getUChar("lang", 255);
  if (savedLang > 1) { lang = 0; langSetupActive = true; }
  else { lang = savedLang; langSetupActive = false; }
  loadCoupleState();
  colIdx = prefs.getUChar("col", 0);
  if (colIdx >= PAL_N && !isSpecColUnlocked(colIdx)) colIdx = 0;
  accIdx = prefs.getUChar("acc", 0);
  if (!isAccUnlocked(accIdx)) accIdx = 0;
  eyeShape = prefs.getUChar("shape", 0) % SHAPE_N;
  mouthSel = prefs.getUChar("mouth", 0) % MOUTH_N;
  briLevel = (uint8_t)constrain((int)prefs.getUChar("bri", 2), 0, 2);
  emotionsOn = prefs.getBool("emo", true);
  mouthOn = prefs.getBool("mon", false);

  gfx = new Arduino_Canvas(W, H, panel, 0, 0, rotK);
  if (!gfx->begin()) Serial.println("Display-Init fehlgeschlagen");
  panel->setBrightness(BRI_VALS[briLevel]);
  gfx->setTextWrap(false);
  gfx->fillScreen(COL_BLACK);
  gfx->flush();

  Wire.begin(I2C_SDA, I2C_SCL);
  initPMU();
  initIMU();
  rtcLoadToSystem();
  touch.setPins(TP_RST, TP_INT);
  touchOk = touch.begin(Wire, CST92XX_SLAVE_ADDRESS, I2C_SDA, I2C_SCL);

  initEspNow();
}

void loop() {
  uint32_t now = millis();
  processEspNow(now);
  pollBattery(now);
  pollShakeImu(now);
  handleButton(now);
  handleTouch(now);

  if (page != P_SECRET && prevPageDrawn == P_SECRET) secretRevealed = false;
  prevPageDrawn = page;

  if (heartOverlayActive && (now - heartOverlayAt > 25000)) heartOverlayActive = false;
  if (dayOverlayActive && (now - dayOverlayAt > 30000)) dayOverlayActive = false;

  if (now - lastFrame < 20) return;
  lastFrame = now;
  updateFace(now);
  gfx->fillScreen(COL_BLACK);
  if (langSetupActive) drawLangPicker();
  else if (heartOverlayActive) drawHeartOverlay(now);
  else if ((int32_t)(questCelebUntil - now) > 0) drawQuestCelebOverlay(now);
  else if (dayOverlayActive) drawDayOverlay();
  else if (questConfirmActive) drawQuestConfirmOverlay();
  else if (page == P_PARTNER) drawPartnerPage(now);
  else if (page == P_DAILY) drawDailyPage();
  else if (page == P_SECRET) drawSecretPage();
  else if (page == P_WEEKLY) drawSingleQuestPage(1);
  else if (page == P_MONTHLY) drawSingleQuestPage(2);
  else if (page == P_ACHIEV) drawAchievPage();
  else if (page == P_SETTINGS) drawSettingsPage(now);
  else drawEyesPage(now);
  gfx->flush();
}
