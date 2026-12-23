#include "DashboardHtml.h"
/*
  ESP32-S3-PrintServer.ino
  Версия: FirmwareVersion.h (PRINTSERVER_VERSION); VERSION.txt, CHANGELOG.md.
  ----------------------------------------------------------------
  WiFi -> USB Host мост для сетевого принтера (протестировано на HP-подобных
  USB-принтерах класса 0x07, обобщённое устройство "ESP32 Print Server") на плате ESP32-S3 N16R8 с двумя USB-C.

  Поддерживает:
    - RAW / JetDirect / AppSocket  -> TCP порт 9100
    - LPR / LPD (RFC 1179)         -> TCP порт 515
    - IPP / AirPrint (PWG Raster/URF -> PCL XL, PCL 5, PS) -> TCP порт 631
    - Веб-портал RU/EN, mDNS, SSDP/UPnP, SNMP, USB-статус и расходники
    - Умный дом: IPP и BTHome BLE (телеметрия)
    - Автономная настройка WiFi через точку доступа, если не
      удалось подключиться к сохранённой сети (WiFiManager-style)
    - Сброс сохранённых WiFi-настроек удержанием кнопки (см. RESET_HOLD_MS)
    - Индикация состояния через адресный RGB-светодиод (WS2812)

  Библиотеки:
    EspUsbHost (tanakamasayuki)
      Arduino IDE -> Library Manager -> "EspUsbHost"
      https://github.com/tanakamasayuki/EspUsbHost
    Adafruit NeoPixel
      Arduino IDE -> Library Manager -> "Adafruit NeoPixel"

  ----------------------------------------------------------------
  ЛОГИКА ЗАПУСКА:
  1. Пытаемся подключиться к WiFi с сохранёнными в NVS (Preferences)
     данными. Таймаут WIFI_CONNECT_TIMEOUT_MS.
  2. Если данных нет или подключиться не удалось за это время —
     поднимаем точку доступа AP_SSID / AP_PASSWORD и HTTP-страницу
     конфигурации на 192.168.4.1. Вводите SSID/пароль вашей сети,
     жмём "Сохранить" — плата сохранит их в NVS и перезагрузится.
  3. Кнопка на пине RESET_BUTTON_PIN (замкнута на GND) — если
     удерживать 30 секунд, сохранённые WiFi-данные стираются и
     плата уходит в режим точки доступа заново.

  ----------------------------------------------------------------
  ИНДИКАЦИЯ RGB-СВЕТОДИОДОМ:
    Жёлтый, мигает   — идёт подключение к сохранённой WiFi-сети
    Синий, мигает    — режим точки доступа, ждём ввода WiFi-настроек
    Жёлтый, горит    — WiFi подключен, ждём подключения принтера
    Зелёный, горит   — всё готово, принтер на связи, простой
    Зелёный, мигает  — идёт приём/печать задания
    Красный, мигает  — удерживается кнопка сброса конфигурации

  ВАЖНО: RGB_LED_PIN ниже — это ПРЕДПОЛОЖЕНИЕ (GPIO48, распространённый
  пин встроенного WS2812 на платах ESP32-S3-DevKitC-1). На вашей
  конкретной плате (Lonely Binary N16R8) он может отличаться —
  сверьтесь со схемой/маркировкой платы и поправьте константу.
  ----------------------------------------------------------------

  Настройки платы в Arduino IDE (Tools):
    Board            : ESP32S3 Dev Module
    USB CDC On Boot  : Disabled
    USB Mode         : USB-OTG (TinyUSB)   <-- обязательно!
    Upload Mode      : UART0 / Hardware CDC
    PSRAM            : OPI PSRAM
    Flash Size       : 16MB
    Partition Scheme : 16M Flash (3MB APP/9.9MB FATFS) или аналог

  ПЕРВЫЙ ЗАПУСК — РЕЖИМ USB-ДИАГНОСТИКИ:
  Если не уверены в номере интерфейса принтера, включите
  SCAN_ONLY_MODE = true, подключите принтер, смотрите Serial
  Monitor — printAllDeviceInfo() покажет все интерфейсы и их
  классы. Найдите bInterfaceClass = 0x07, впишите номер в
  PRINTER_INTERFACE_NUMBER, верните SCAN_ONLY_MODE = false.
  ----------------------------------------------------------------
*/

#include "PortalPacked.h"
#include <esp_heap_caps.h>
#include <stdlib.h>
// Optional legacy WPA2-Enterprise PEAP/TLS 1.0 compatibility (e.g. old Cisco ACS).
// Disabled by default; install ChulaWiFi separately before enabling.
// #define USE_LEGACY_EAP_TLS
#ifdef USE_LEGACY_EAP_TLS
#include <ChulaWiFi.h>
#endif

#include <WiFi.h>
#include <WiFiUdp.h>
#include <ESPmDNS.h>
// Optional verbose network/USB profiling. 0 = normal production log; 1 = debug.
#ifndef PRINTSERVER_DEBUG
#define PRINTSERVER_DEBUG 0
#endif
#include "MobilePrint.h"
#include "SmartHomeBle.h"
#include "PrinterDiscovery.h"
#include "SupplyDiag.h"
#include "PortalLocale.h"
#include "SupplyUsbS3.h"
#include "UsbStreamPolicy.h"
#include <Preferences.h>
#include <WebServer.h>
#include <Adafruit_NeoPixel.h>
#include "esp_eap_client.h" // WPA2-Enterprise (PEAP/TTLS+MSCHAPv2) — актуальный заголовок для IDF 5.1+;
                            // старый esp_wpa2.h убран из SDK и даёт ошибку компиляции "Use esp_eap_client.h instead"

// ==================== OLED-ДИСПЛЕЙ (опционально) ====================
// Поставьте 0, если дисплей физически не подключён — тогда весь связанный
// код и обе библиотеки ниже не понадобятся вообще (можно даже не
// устанавливать Adafruit_SSD1306/Adafruit_GFX через Library Manager).
#define ENABLE_OLED_DISPLAY 1

#if ENABLE_OLED_DISPLAY
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
// Выбор начертания шрифта на OLED: 1 — жирный, 0 — обычный. Оба файла
// шрифтов из одного комплекта Adafruit_GFX, просто разной насыщенности.
#define OLED_FONT_BOLD 0

#if OLED_FONT_BOLD
#include <Fonts/FreeSansBold9pt7b.h>
#define OLED_FONT FreeSansBold9pt7b
#else
#include <Fonts/FreeSans9pt7b.h>
#define OLED_FONT FreeSans9pt7b
#endif
#endif

#include "EspUsbHost.h"
#include "LedTypes.h"

// ==================== НАСТРОЙКИ ====================

const char *MDNS_HOSTNAME = "ESP32-PrintServer"; // доступ по ESP32-PrintServer.local

const uint16_t RAW_PORT   = 9100;         // JetDirect/AppSocket
const uint16_t LPR_PORT   = 515;          // LPD (RFC 1179)

// Номер USB-интерфейса принтера (класс 0x07). Обычно 0.
// Если не уверены — включите SCAN_ONLY_MODE и проверьте по Serial.
const uint8_t PRINTER_INTERFACE_NUMBER = 0;
const bool SCAN_ONLY_MODE = false;

const size_t CHUNK_SIZE = 4096;
const uint32_t IO_TIMEOUT_MS = 10000;
#ifndef RAW_LPR_DRAIN_BULK_IN_ON_STALL
#define RAW_LPR_DRAIN_BULK_IN_ON_STALL 1
#endif
#ifndef RAW_LPR_AUTO_ZLP
#define RAW_LPR_AUTO_ZLP 0  // 0: only terminate the final full USB packet
#endif
#ifndef IPP_AUTO_ZLP
#define IPP_AUTO_ZLP 0  // same stream framing as RAW/LPR, configurable for A/B tests
#endif
static constexpr uint32_t STREAM_USB_STALL_MS = 30000;
static bool streamIsIpp = false;
static bool ippSlotLogged = false;
static bool streamAutoZlp = false;
static bool mobileUsbFailed = false;
static bool mobileFlushDone = false;
static bool mobileFlushResult = false;

static bool streamUsbActive = false;
static uint8_t streamUsbAddress = 0;
static uint32_t streamUsbGeneration = 0;
static WiFiClient* rawReplyClient = nullptr;
static const char* streamName() { return streamIsIpp ? "IPP" : rawReplyClient ? "RAW" : "LPR"; }
static bool rawReplyFailed = false;
static bool streamWriteTimedOut = false;
static usbstream::Tail streamTail;
static uint32_t streamReplyBytes = 0;

// ---- WiFi fallback / автонастройка ----
const uint32_t WIFI_CONNECT_TIMEOUT_MS = 30000; // 30с на подключение
const char *AP_SSID     = "ESP32-PrintServer";
const char *AP_PASSWORD = "12345678";
const IPAddress AP_IP(192, 168, 4, 1);

// ---- Кнопка сброса конфигурации ----
// Пин замыкается на GND при нажатии (используется внутренний pull-up).
// GPIO0 — часто это штатная кнопка BOOT на платах ESP32-S3, но
// проверьте распиновку своей конкретной платы перед использованием.
const int RESET_BUTTON_PIN = 0;
const uint32_t RESET_HOLD_MS = 10000; // держать 10с для сброса

// ---- SSDP / UPnP — обнаружение в сети + постоянный веб-портал ----
const uint16_t SSDP_PORT = 1900;
const IPAddress SSDP_MULTICAST_IP(239, 255, 255, 250);
const uint16_t HTTP_PORT = 80;
const char *UPNP_DESCRIPTION_PATH = "/upnp/description.xml";
const uint32_t SSDP_REANNOUNCE_INTERVAL_MS = 5UL * 60UL * 1000UL; // повторный анонс раз в 5 минут

const int RGB_LED_PIN   = 48;
const int RGB_LED_COUNT = 1;
// RGB_BRIGHTNESS не объявляем — на платах ESP32-S3 с готовой поддержкой
// встроенного адресного светодиода эта константа уже определена в
// pins_arduino.h конкретного board-варианта (обычно 64). Объявление
// своей же константы с тем же именем даёт ошибку переопределения —
// используем готовую из ядра.

#if ENABLE_OLED_DISPLAY
// 0.91" I2C OLED на SSD1306, разрешение 128x32 — самый распространённый
// вариант именно у дисплеев этого размера (0.96" обычно уже 128x64).
// Пины SDA/SCL — под конкретную плату может понадобиться поменять,
// GPIO8/9 просто свободны и не пересекаются с RESET_BUTTON_PIN (0) и
// RGB_LED_PIN (48) из этого проекта.
const int OLED_SDA_PIN = 8;
const int OLED_SCL_PIN = 9;
const int OLED_SCREEN_WIDTH = 128;
const int OLED_SCREEN_HEIGHT = 32;
const int OLED_RESET_PIN = -1;      // большинство модулей 0.91" не имеют отдельного пина сброса
const uint8_t OLED_I2C_ADDRESS = 0x3C; // самый частый адрес; на некоторых модулях — 0x3D
#endif

// ==================== ГЛОБАЛЬНЫЕ ОБЪЕКТЫ ====================

// One IPP engine; platform callbacks keep USB ownership in the main loop.
bool mobileWrite(const uint8_t *data, size_t len);
bool mobileReady();
bool mobileFlush();
void mobileActivity(bool active);
// Explicit declarations also work around Arduino's prototype scanner on the
// large raw HTML/JavaScript strings below.
void handleUpnpDescription();
void checkPrinterStatusPeriodic();
void handleManualPjlStatus();
void servePrintClients();
mobileprint::Server mobileIpp(mobileWrite, mobileReady, mobileFlush, mobileActivity);

EspUsbHost usb;
WiFiServer rawServer(RAW_PORT);
WiFiServer lprServer(LPR_PORT);
WebServer configServer(80); // теперь работает ПОСТОЯННО — и AP-настройка, и статус-портал
Preferences prefs;
bool airprintEnabled = true;
String mobileProfile = "auto", mobileDuplex = "auto", mobileLanguage = "auto";
Adafruit_NeoPixel pixel(RGB_LED_COUNT, RGB_LED_PIN, NEO_GRB + NEO_KHZ800);

#if ENABLE_OLED_DISPLAY
Adafruit_SSD1306 oled(OLED_SCREEN_WIDTH, OLED_SCREEN_HEIGHT, &Wire, OLED_RESET_PIN);
bool oledReady = false;
uint8_t oledDetectedAddress = 0;
String oledLastShown;
bool oledTestActive = false;
unsigned long oledTestStarted = 0;

// Защита от выгорания: статичный текст (IP-адрес) на одном и том же
// месте экрана долгие часы/дни способен "выжечь" пиксели OLED-матрицы.
// Через OLED_BURN_IN_PROTECT_MS после включения экран гасится и больше
// не перерисовывается до следующей перезагрузки платы. Гасить именно
// через clearDisplay()/display() достаточно — в OLED, в отличие от LCD
// с подсветкой, чёрный пиксель физически не потребляет ток и не
// "горит", так что отдельная команда аппаратного отключения матрицы
// не нужна.
const unsigned long OLED_BURN_IN_PROTECT_MS = 30UL * 60UL * 1000UL; // 30 минут
unsigned long oledOnSinceMs = 0;
bool oledBurnInProtected = false;
#endif

// ---- SSDP / UPnP ----
WiFiUDP ssdpUdp;
WiFiUDP discoveryUdp;
String printerDeviceId;
std::vector<supplydiag::Interface> supplyInterfaces;
supplydiag::Snapshot supplySnapshot;
supplydiag::HpCache hpSupplyCache;
std::string supplyRaw;
String supplyResult="Not queried";
uint16_t supplyVid=0;
uint32_t supplyUpdated=0;
volatile uint32_t supplyGeneration=0;
uint32_t supplyCacheGeneration=0;
pjlcap::Cache pjlCapabilities;
uint32_t ippProfileRevision=0;
bool capabilityAuto=true;
uint32_t capabilityGeneration=0,capabilityAttachedAt=0,capabilityLastJob=0;
uint32_t capabilitySupplyAttempt=0;
unsigned capabilityNext=0;
bool capabilityCountRequested=false,capabilitySupplyRequested=false,capabilityAutoBlocked=false;
void capabilityTick();
void handleCapabilitySettings();
void handleCapabilities();
void handleCapabilityRead();
void handleCapabilityRaw();
uint32_t supplyInterfacesGeneration=0;
void handleSupplyStatus();
void handleSupplyRefresh();
smarthome::Status smartStatus();
void smartTick(bool allowUsb=true);
void smartLoad();
void handleSmartHome();
void handleSmartSave();
bool smartBle=false, smartIpp=true;
unsigned smartSeconds=10, smartMinutes=0;
uint32_t smartLastPoll=0;
smarthome::Beacon smartBeacon;
std::vector<smarthome::Marker> smartMarkers;
void handleSupplyApi();
SupplyUsbS3 supplyUsb;
uint8_t activePrinterInterface=0;

bool deviceIdPending=false;
String deviceUuid;              // стабильный uuid, хранится в NVS — используется как UPnP UDN
uint32_t lastSsdpAnnounceMs = 0;
char ssdpRecvBuf[600];
bool portalStarted = false;     // чтобы не регистрировать маршруты повторно при реконнектах

volatile bool printerReady = false;
volatile uint8_t printerAddress = 0;
bool printerHasIssue = false;       // выставляется по результату PJL-опроса статуса (включая "статус не определён")
bool printerIsBusyPrinting = false; // принтер сейчас физически печатает (по PJL DISPLAY)
uint32_t lastKnownWriteErrors = 0;  // базовая линия для usb.vendorWriteStats().errors — см. sendToPrinter()
int usbPortStatus = -1; // GET_PORT_STATUS, -1 if unavailable
String lastPrinterStatusRaw = "";   // сырой текст последнего ответа @PJL INFO STATUS
long lastLoggedPjlCode = -999;      // сентинел "ещё не логировали" — гарантирует лог первого опроса после подключения
int pjlIdProbesLeft = 0;            // попытки @PJL INFO ID, если USB Product string пуст (напр. HP CP2025)

// Настоящие строковые дескрипторы USB устройства (не PJL, не Device ID —
// это то же самое, что читает демо-скетч EspUsbHostDeviceInfo.ino:
// стандартные iManufacturer/iProduct/iSerialNumber, которые библиотека
// и так получает при обычной перечислении устройства). Заполняются
// сразу при подключении, без сетевых round-trip'ов.
String printerManufacturer = "";
String printerProduct = "";
String printerSerial = "";

uint8_t chunkBuffer[CHUNK_SIZE];

String savedSsid;
String savedPassword;
bool savedIsEnterprise = false; // true — WPA2-Enterprise (PEAP/TTLS + MSCHAPv2), иначе обычный WPA2-Personal
String savedEapIdentity;        // внешняя identity (часто совпадает с username, но не всегда)
String savedEapUsername;        // внутренний username для MSCHAPv2

uint32_t resetButtonPressStart = 0;
uint32_t resetButtonLastReport = 0;
bool resetButtonWasDown = false;
bool resetHeldOverrideLed = false; // true, пока кнопка сброса зажата — красный мигает поверх всего

// ==================== RGB-ИНДИКАЦИЯ ====================

volatile LedState currentLedState = LED_STATE_OFF;

// Параметр здесь намеренно int, а не LedState: Arduino IDE автоматически
// генерирует forward-declaration для каждой функции и вставляет его в
// самое начало файла — ДО того как компилятор дойдёт до объявления
// пользовательских типов (даже до #include, если они идут после
// начального блока комментариев). Если в СИГНАТУРЕ функции стоит
// пользовательский enum, это ломает компиляцию с ошибкой вида
// "'LedState' was not declared in this scope". Внутри тела функции и
// как тип обычных переменных LedState использовать можно свободно —
// проблема именно с параметрами/возвращаемым типом функций.
void setLedState(int s) {
  currentLedState = (LedState)s;
}

// Вызывать часто (каждую итерацию любого цикла, включая блокирующие
// while-циклы ожидания WiFi/AP-портала/печати), чтобы анимация мигания
// была плавной независимо от того, где сейчас выполнение.
void updateLed() {
  LedState effective = resetHeldOverrideLed ? LED_STATE_RESET_HELD : currentLedState;

  uint32_t color = 0;
  uint32_t altColor = 0; // если не 0 — мигание идёт между color и altColor, а не color/выкл
  bool blink = false;
  uint32_t periodMs = 300;

  switch (effective) {
    case LED_STATE_WIFI_CONNECTING:
      color = pixel.Color(0, 255, 0);     // зелёный
      altColor = pixel.Color(255, 0, 0);  // ...чередуется с красным
      blink = true; periodMs = 300;
      break;
    case LED_STATE_AP_CONFIG:
      color = pixel.Color(0, 80, 255);    // синий
      blink = true; periodMs = 400;
      break;
    case LED_STATE_WAITING_PRINTER:
      color = pixel.Color(255, 0, 0);     // красный, горит — принтер выключен/не подключен
      blink = false;
      break;
    case LED_STATE_IDLE_READY:
      color = pixel.Color(0, 255, 0);     // зелёный
      blink = false;
      break;
    case LED_STATE_PRINTING:
      color = pixel.Color(0, 255, 0);     // зелёный
      blink = true; periodMs = 150;       // мигает быстрее — видно активность
      break;
    case LED_STATE_RESET_HELD:
      color = pixel.Color(255, 0, 0);     // красный
      blink = true; periodMs = 200;
      break;
    case LED_STATE_PRINTER_ERROR:
      color = pixel.Color(255, 200, 0);   // жёлтый — ошибка ИЛИ статус не определён
      blink = true; periodMs = 350;
      break;
    case LED_STATE_OFF:
    default:
      color = 0;
      blink = false;
      break;
  }

  bool on = true;
  if (blink) {
    on = (millis() % (periodMs * 2)) < periodMs;
  }

  uint32_t finalColor;
  if (blink && altColor != 0) {
    finalColor = on ? color : altColor; // чередование двух цветов, никогда не гаснет
  } else {
    finalColor = on ? color : 0;
  }

  pixel.setPixelColor(0, finalColor);
  pixel.show();
}

#if ENABLE_OLED_DISPLAY
// Инициализация дисплея — вызывается один раз из setup(). Если дисплей
// физически не подключён (или не тот I2C-адрес), begin() вернёт false —
// в этом случае просто оставляем oledReady=false и дальше по коду
// молча пропускаем все попытки что-то на него вывести, без зависаний.
bool oledProbe(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}
void initOled() {
  Wire.begin(OLED_SDA_PIN, OLED_SCL_PIN);
  Wire.setTimeOut(50);
  oledDetectedAddress = oledProbe(0x3C) ? 0x3C : oledProbe(0x3D) ? 0x3D : 0;
  oledReady = oledDetectedAddress && oled.begin(SSD1306_SWITCHCAPVCC, oledDetectedAddress, true, false);
  oledTestActive = false;
  oledBurnInProtected = false;
  oledLastShown = "";
  if (!oledReady) {
    Serial.println("[OLED] Дисплей не найден на шине I2C — пропускаем (проверьте подключение/адрес).");
    return;
  }
  // ВАЖНО: без явного setTextColor() ничего не будет видно на экране,
  // даже если begin() отработал успешно и весь остальной код рисования
  // верен — Adafruit_GFX по умолчанию не гарантирует, что цвет текста
  // отличается от цвета фона (в некоторых версиях библиотеки оба
  // изначально совпадают), и текст рисуется буквально тем же цветом,
  // что и фон, то есть невидимым. Для монохромного SSD1306 есть только
  // один "цвет" — SSD1306_WHITE (включенный пиксель).
  oled.setTextColor(SSD1306_WHITE);
  // На всякий случай явно снимаем "приглушённый" режим — публичный API
  // библиотеки не даёт выставить контраст произвольным числом (нужная
  // команда 0x81 спрятана как защищённый метод), но dim(false)
  // принудительно возвращает контраст к тому "полному" значению,
  // которое сама же begin() подобрала для текущего режима питания.
  oled.dim(false);
  // Переключаемся на пропорциональный шрифт из комплекта библиотеки —
  // встроенный "классический" шрифт слишком грубый (только целые
  // множители x1/x2/x3... одной и той же сетки 6px/символ), из-за чего
  // для длинных IP-адресов x2 просто не влезает по ширине, а x1
  // выглядит очень мелко. У этого шрифта цифры уже, и высота не
  // привязана к шагам по 8px — getTextBounds() ниже сам всё измерит
  // уже для него.
  oled.setFont(&OLED_FONT);
  oled.clearDisplay();
  oled.display();
  Serial.printf("[OLED] Дисплей отвечает по адресу 0x%02X.\n", oledDetectedAddress);
  oledOnSinceMs = millis();
  showOledSplash();
}

// Заставка на старте — показывается сразу после успешной инициализации,
// до того как появится реальный IP-адрес (WiFi ещё только подключается,
// либо плата поднимает собственную точку доступа). Использует ту же
// логику единой строки, что и updateOledIp().
void showOledSplash() {
  if (!oledReady) return;
  oled.clearDisplay();
  drawOledIpLineAutoSize("PrintServer");
  oled.display();
}

// Отображает текущий IP-адрес, подобрав максимально крупный размер
// шрифта, который ещё помещается по ширине экрана — короткие адреса
// (например "10.0.0.5") показываются одной строкой покрупнее, длинные
// разбиваются на две строки, чтобы использовать всю высоту 32 пикселя.
// Стандартный встроенный шрифт Adafruit_GFX — 6x8 пикселей на символ
// при размере 1 (это фиксированная метрика самой библиотеки).
void drawOledIpLine(const String &text, int size, int y) {
  oled.setTextSize(size);
  oled.setTextWrap(false); // иначе getTextBounds()/print() сами перенесут строку, если она не влезает
  int16_t x1, y1;
  uint16_t w, h;
  oled.getTextBounds(text.c_str(), 0, 0, &x1, &y1, &w, &h);
  int x = (OLED_SCREEN_WIDTH - (int)w) / 2 - x1;
  if (x < 0) x = 0;
  oled.setCursor(x, y);
  oled.print(text);
}

// Общая логика для сплэша и для показа IP: строго одна строка,
// подбираем наибольший размер шрифта, который одновременно проходит
// и по ширине экрана (строка не вылезет за края), и по высоте (символы
// не обрежутся сверху/снизу) — итоговый размер это минимум из двух
// ограничений. Реальные ширину/высоту строки при каждом размере узнаём
// через getTextBounds() самой библиотеки, а не считаем вручную —
// точнее и не завязано на то, какой именно шрифт сейчас активен. Сама
// отрисовка на экран (clearDisplay/display) — на совести вызывающего
// кода, эта функция только считает размер и рисует текст в буфер.
void drawOledIpLineAutoSize(const String &text) {
  const int marginPx = 0; // отступ по краям — 0, у видимой области дисплея и так есть свой запас
  const int maxWidthPx = OLED_SCREEN_WIDTH - marginPx;
  const int maxHeightPx = OLED_SCREEN_HEIGHT - marginPx;

  oled.setTextWrap(false); // иначе getTextBounds() для не влезающей по ширине
                           // строки вернёт уже "перенесённые" (заниженные) размеры
  int16_t x1, y1;
  uint16_t w, h;

  int sizeByWidth = 1;
  for (int s = 2; s <= 10; s++) {
    oled.setTextSize(s);
    oled.getTextBounds(text.c_str(), 0, 0, &x1, &y1, &w, &h);
    if ((int)w > maxWidthPx) break;
    sizeByWidth = s;
  }
  int sizeByHeight = 1;
  for (int s = 2; s <= 10; s++) {
    oled.setTextSize(s);
    oled.getTextBounds(text.c_str(), 0, 0, &x1, &y1, &w, &h);
    if ((int)h > maxHeightPx) break;
    sizeByHeight = s;
  }
  int size = min(sizeByWidth, sizeByHeight);
  if (size < 1) size = 1;

  oled.setTextSize(size);
  oled.getTextBounds(text.c_str(), 0, 0, &x1, &y1, &w, &h);
  int y = (OLED_SCREEN_HEIGHT - (int)h) / 2 - y1;
  drawOledIpLine(text, size, y);
}

void updateOledIp(const String &ip) {
  if (!oledReady) return;
  if (oledTestActive) {
    if (millis() - oledTestStarted < 500) return;
    oledTestActive = false;
    oledLastShown = "";
  }
  if (oledBurnInProtected) return;

  if (millis() - oledOnSinceMs >= OLED_BURN_IN_PROTECT_MS) {
    oledBurnInProtected = true;
    oled.clearDisplay();
    oled.display();
    Serial.println("[OLED] Прошло 30 минут — гасим экран (защита от выгорания).");
    return;
  }

  // Перерисовываем, только когда IP реально изменился — не дёргаем
  // шину I2C впустую на каждой итерации loop().
  if (ip == oledLastShown) return;
  oledLastShown = ip;

  oled.clearDisplay();
  drawOledIpLineAutoSize(ip);
  oled.display();
}
#endif

// Пересчитывает "фоновое" состояние индикации по факту WiFi/принтера.
// Используется после подключения WiFi, после (от)ключения принтера,
// после завершения печати — то есть везде, где нет более приоритетного
// временного состояния (AP-портал, подключение к WiFi, печать, ресет).
void recomputeIdleLedState() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!printerReady) {
      setLedState(LED_STATE_WAITING_PRINTER);
    } else if (printerHasIssue) {
      setLedState(LED_STATE_PRINTER_ERROR);
    } else if (printerIsBusyPrinting) {
      setLedState(LED_STATE_PRINTING);
    } else {
      setLedState(LED_STATE_IDLE_READY);
    }
  } else {
    setLedState(LED_STATE_WIFI_CONNECTING);
  }
}

// ==================== NVS: ХРАНЕНИЕ WiFi-НАСТРОЕК ====================

bool loadWifiCredentials() {
  prefs.begin("wifi", true); // read-only
  savedSsid = prefs.getString("ssid", "");
  savedPassword = prefs.getString("pass", "");
  savedIsEnterprise = prefs.getBool("ent", false);
  savedEapIdentity = prefs.getString("eapId", "");
  savedEapUsername = prefs.getString("eapUser", "");
  prefs.end();
  return savedSsid.length() > 0;
}

// enterprise=true — WPA2-Enterprise (PEAP/TTLS+MSCHAPv2): identity — внешняя
// identity (если оставить пустой, используется значение username),
// username — логин для MSCHAPv2, pass — соответствующий пароль.
// Для обычной домашней сети (enterprise=false) identity/username не нужны.
void saveWifiCredentials(const String &ssid, const String &pass, bool enterprise,
                          const String &identity, const String &username) {
  prefs.begin("wifi", false);
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.putBool("ent", enterprise);
  prefs.putString("eapId", identity);
  prefs.putString("eapUser", username);
  prefs.end();
  savedIsEnterprise = enterprise;
  savedEapIdentity = identity;
  savedEapUsername = username;
  Serial.printf("[NVS] Сохранены новые WiFi-настройки: SSID=\"%s\"%s\n",
                ssid.c_str(), enterprise ? " (WPA2-Enterprise)" : "");
}

void clearWifiCredentials() {
  prefs.begin("wifi", false);
  prefs.clear();
  prefs.end();
  Serial.println("[NVS] WiFi-настройки очищены.");

  // Сброс кнопкой (или через веб-портал) — это, по сути, "аварийный
  // выход" на случай, если что-то настроено неправильно и нормальным
  // путём (зайдя на портал) уже не попасть. Пароль портала в этой
  // ситуации тоже должен слетать, иначе человек физически сбросит
  // WiFi, но всё равно не сможет зайти на портал заново для повторной
  // настройки, если забыл пароль портала.
  savePortalPassword("");
}

// ==================== NVS: ХРАНЕНИЕ ЯЗЫКА ИНТЕРФЕЙСА ====================

String uiLanguage = "ru"; // по умолчанию русский, пока не прочитали NVS / не сохранили другой

void loadUiLanguage() {
  prefs.begin("ui", true); // read-only
  uiLanguage = prefs.getString("lang", "ru");
  prefs.end();
  if (uiLanguage != "ru" && uiLanguage != "en") uiLanguage = "ru"; // защита от мусора в NVS
}

void saveUiLanguage(const String &lang) {
  uiLanguage = (lang == "en") ? "en" : "ru";
  prefs.begin("ui", false);
  prefs.putString("lang", uiLanguage);
  prefs.end();
  Serial.printf("[NVS] Язык интерфейса сохранён: %s\n", uiLanguage.c_str());
}

// ==================== NVS: ПАРОЛЬ ПОРТАЛА ====================
// Логин зафиксирован как "admin" (HTTP Basic Auth всё равно требует пару
// логин+пароль, а отдельное поле для логина только усложнило бы форму
// без реальной пользы для одного устройства). Пустой пароль = защита
// портала выключена — это сохраняет обратную совместимость с уже
// работающими прошивками, где портал открыт для всех в сети.

const char *PORTAL_AUTH_USER = "admin";
String portalPassword = ""; // пусто = аутентификация не требуется

void loadPortalPassword() {
  prefs.begin("portal", true); // read-only
  portalPassword = prefs.getString("pass", "");
  prefs.end();
}

void savePortalPassword(const String &pass) {
  portalPassword = pass;
  prefs.begin("portal", false);
  prefs.putString("pass", pass);
  prefs.end();
  Serial.println(pass.length() > 0 ? "[NVS] Пароль портала установлен."
                                    : "[NVS] Пароль портала снят.");
}

// Вызывать первой строкой в каждом обработчике, который должен быть
// защищён. Возвращает false и сама отправляет HTTP 401 с заголовком
// WWW-Authenticate, если аутентификация не пройдена — в этом случае
// обработчик обязан немедленно завершиться (return), ничего больше не
// отправляя. Если пароль портала не задан — пропускает всех без проверки.
bool requirePortalAuth() {
  if (portalPassword.length() == 0) return true;
  if (configServer.authenticate(PORTAL_AUTH_USER, portalPassword.c_str())) return true;
  configServer.requestAuthentication();
  return false;
}

// ==================== КНОПКА СБРОСА ====================

void setupResetButton() {
  pinMode(RESET_BUTTON_PIN, INPUT_PULLUP);
}

// Вызывать регулярно из любого loop() / блокирующего цикла.
// При удержании RESET_HOLD_MS -> стирает конфиг и перезагружает плату.
// Также обновляет RGB-индикацию (красный мигает, пока кнопка зажата).
void checkResetButton() {
  bool down = (digitalRead(RESET_BUTTON_PIN) == LOW);

  if (down) {
    if (!resetButtonWasDown) {
      resetButtonWasDown = true;
      resetButtonPressStart = millis();
      resetButtonLastReport = resetButtonPressStart; // отсчёт от момента нажатия
      resetHeldOverrideLed = true;
      Serial.printf("[RESET] Кнопка нажата, удерживайте %lu с для сброса WiFi-настроек...\n",
                    (unsigned long)RESET_HOLD_MS / 1000);
    } else {
      uint32_t held = millis() - resetButtonPressStart;
      if (millis() - resetButtonLastReport > 5000) {
        resetButtonLastReport = millis();
        Serial.printf("[RESET] Удержание: %lu / %lu с\n",
                      (unsigned long)held / 1000, (unsigned long)RESET_HOLD_MS / 1000);
      }
      if (held >= RESET_HOLD_MS) {
        Serial.printf("[RESET] %lu с удержания — сброс WiFi-настроек и перезагрузка!\n",
                      (unsigned long)RESET_HOLD_MS / 1000);
        clearWifiCredentials();
        delay(200);
        ESP.restart();
      }
    }
  } else {
    if (resetButtonWasDown) {
      Serial.println("[RESET] Кнопка отпущена, сброс отменён.");
    }
    resetButtonWasDown = false;
    resetHeldOverrideLed = false;
  }

  updateLed();
}

// ==================== HTTP-ПОРТАЛ НАСТРОЙКИ WiFi (режим AP) ====================

// Страница первоначальной настройки WiFi (режим AP) — в том же тёмном
// карточном стиле, что и основной дашборд, с той же кнопкой
// переключения языка (сохраняется в NVS через /set-lang так же, как
// и везде — язык общий для всего портала, не только для дашборда).
String buildWifiSetupHtml() {
  bool en = (uiLanguage == "en");
  String title      = en ? "WiFi Setup"                              : "Настройка WiFi";
  String heading    = en ? "WiFi setup for the print server"         : "Настройка WiFi для принт-сервера";
  String scanBtn    = en ? "Scan networks"                           : "Сканировать сети";
  String scanning   = en ? "Scanning..."                             : "Сканирование...";
  String chooseNet  = en ? "Choose a network"                        : "Выберите сеть";
  String chooseHint = en ? "Press \u201cScan networks\u201d to see what's available."
                          : "Нажмите «Сканировать сети», чтобы увидеть доступные сети.";
  String manualLabel = en ? "Or enter manually (SSID)"                : "Или введите вручную (SSID)";
  String manualHint  = en ? "Fill in if the network is hidden or wasn't found by the scan."
                           : "Заполните, если сеть скрыта или не найдена при сканировании.";
  String netTypeLabel = en ? "Network type"                          : "Тип сети";
  String personalOpt  = en ? "Regular (password or open)"            : "Обычная (пароль или открытая)";
  String enterpriseOpt = en ? "WPA2-Enterprise (802.1X)"              : "WPA2-Enterprise (802.1X)";
  String passLabel  = en ? "Network password"                        : "Пароль сети";
  String passHint   = en ? "Leave blank to keep the currently saved password. For an open network with no "
                           "password, check the box below."
                         : "Оставьте пустым, чтобы сохранить текущий сохранённый пароль. Для открытой сети "
                           "без пароля отметьте галочку ниже.";
  String openLabel  = en ? "This is an open network (no password)"   : "Это открытая сеть (без пароля)";
  String saveBtn    = en ? "Save and connect"                        : "Сохранить и подключиться";
  String macLabel   = en ? "MAC address"                             : "MAC-адрес";
  String nextLang      = en ? "ru" : "en";
  String nextLangLabel = en ? "\u0420\u0443\u0441\u0441\u043a\u0438\u0439" : "English";
  String entLabel   = en ? "This is a WPA2-Enterprise network (802.1X, e.g. eduroam / corporate WiFi)"
                          : "Это сеть WPA2-Enterprise (802.1X, например eduroam / корпоративный WiFi)";
  String identityLabel = en ? "Identity" : "Identity";
  String identityHint  = en ? "Usually matches your username. Format depends on your organization (e.g. "
                              "user@domain or DOMAIN\\user). Blank = keep the current value."
                            : "Обычно совпадает с именем пользователя. Формат зависит от организации "
                              "(например, user@domain или DOMAIN\\user). Пустое поле = оставить текущее значение.";
  String usernameLabel = en ? "Username" : "Имя пользователя";
  String entPassLabel  = en ? "Password" : "Пароль";
  String entPassHint   = en ? "Blank = keep the currently saved password. PEAP/MSCHAPv2 without a CA "
                              "certificate is supported; if the network requires EAP-TLS or server "
                              "certificate validation, this won't work."
                            : "Пустое поле = оставить текущий сохранённый пароль. Поддерживаются "
                              "PEAP/MSCHAPv2 без CA-сертификата; если сеть требует EAP-TLS или проверку "
                              "сертификата сервера — эта схема не подойдёт.";
  String portalPassLabel = en ? "Portal password (optional)" : "Пароль портала (необязательно)";
  String portalPassHint2 = en ? "Protects this web interface with a login prompt (login: admin). Leave "
                                "blank to leave the portal unprotected — you can always set this later "
                                "from the dashboard."
                              : "Защищает этот веб-интерфейс запросом логина/пароля (логин: admin). "
                                "Оставьте пустым, чтобы не защищать портал — это всегда можно будет "
                                "настроить позже на дашборде.";

  String html;
  html += "<!DOCTYPE html><html lang=\"" + uiLanguage + "\"><head><meta charset=\"utf-8\">"
          "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
          "<title>" + title + "</title><style>"
          "*{margin:0;padding:0;box-sizing:border-box}"
          "body{font-family:-apple-system,BlinkMacSystemFont,\"Segoe UI\",sans-serif;"
          "background:#0f172a;color:#e2e8f0;min-height:100vh}"
          ".wrap{max-width:460px;margin:0 auto;padding:20px}"
          ".topbar{display:flex;justify-content:space-between;align-items:flex-start;gap:10px;margin-bottom:18px}"
          "h1{font-size:1.15rem;font-weight:600;line-height:1.4}"
          ".card{background:#1e293b;border:1px solid #334155;border-radius:12px;padding:20px;margin-bottom:14px}"
          "label{display:block;margin-top:14px;font-size:.85rem;color:#94a3b8}"
          "input[type=text],input[type=password]{width:100%;padding:10px;font-size:1rem;box-sizing:border-box;"
          "margin-top:6px;background:#0f172a;border:1px solid #475569;border-radius:8px;color:#e2e8f0}"
          "input:focus{outline:none;border-color:#3b82f6}"
          ".hint{font-size:.78rem;color:#64748b;margin-top:6px}"
          "button{margin-top:20px;width:100%;padding:10px 14px;font:600 .9rem system-ui;"
          "background:#1d4ed8;color:#fff;border:1px solid #60a5fa;border-radius:8px;cursor:pointer}"
          "button:not(.btn-lang):hover,button:not(.btn-lang):focus-visible{background:#1e40af;outline:2px solid #93c5fd;outline-offset:2px}"
          "button:disabled{opacity:.6;cursor:default}"
          ".btn-lang{background:#991b1b;color:#fff;padding:8px 16px;border:none;border-radius:8px;"
          "font-size:.85rem;font-weight:600;cursor:pointer;white-space:nowrap;flex-shrink:0}"
          ".btn-lang:hover{background:#7f1d1d}"
          ".mac-row{display:flex;justify-content:space-between;font-size:.82rem;color:#94a3b8;margin-bottom:10px}"
          ".mac-row b{color:#e2e8f0}"
          ".chk-row{display:flex;align-items:center;gap:8px;margin-top:16px}"
          ".chk-row input[type=checkbox]{width:auto;margin:0}"
          ".chk-row label{margin:0;font-size:.85rem;color:#94a3b8}"
          ".radio-row{margin-top:8px;display:flex;align-items:center;gap:8px}"
          ".radio-row input[type=radio]{width:auto;margin:0}"
          ".radio-row label{margin:0;font-size:.9rem;color:#e2e8f0}"
          "#netList{margin-top:10px}"
          ".net-row{display:flex;justify-content:space-between;align-items:center;padding:8px 0;"
          "border-bottom:1px solid #293548;cursor:pointer;font-size:.9rem}"
          ".net-row:last-child{border-bottom:none}"
          ".net-rssi{color:#64748b;font-size:.78rem;white-space:nowrap;margin-left:10px}"
          "#entFields{display:none}"
          "</style></head><body><div class=\"wrap\">"
          "<div class=\"topbar\"><h1>&#x1F5A8; " + heading + "</h1>"
          "<form method=\"POST\" action=\"/set-lang\">"
          "<input type=\"hidden\" name=\"lang\" value=\"" + nextLang + "\">"
          "<button type=\"submit\" class=\"btn-lang\">" + nextLangLabel + "</button>"
          "</form></div>"

          "<div class=\"mac-row\"><span>" + macLabel + "</span><b>" + WiFi.softAPmacAddress() + "</b></div>"

          "<form action=\"/save\" method=\"POST\">"

          "<div class=\"card\">"
          "<button type=\"button\" onclick=\"scanNets(this)\">" + scanBtn + "</button>"
          "<div style=\"margin-top:16px\">"
          "<label style=\"margin-top:0\">" + chooseNet + "</label>"
          "<div class=\"hint\" id=\"scanHint\">" + chooseHint + "</div>"
          "<div id=\"netList\"></div>"
          "</div>"
          "<label>" + manualLabel + "</label>"
          "<input type=\"text\" name=\"ssid\" id=\"ssidField\">"
          "<div class=\"hint\">" + manualHint + "</div>"
          "</div>"

          "<div class=\"card\">"
          "<label style=\"margin-top:0\">" + netTypeLabel + "</label>"
          "<div class=\"radio-row\">"
          "<input type=\"radio\" id=\"typePersonal\" name=\"nettype\" value=\"personal\" checked "
          "onchange=\"toggleNetType()\">"
          "<label for=\"typePersonal\">" + personalOpt + "</label>"
          "</div>"
          "<div class=\"radio-row\">"
          "<input type=\"radio\" id=\"typeEnterprise\" name=\"nettype\" value=\"enterprise\" "
          "onchange=\"toggleNetType()\">"
          "<label for=\"typeEnterprise\">" + enterpriseOpt + "</label>"
          "</div>"

          "<div id=\"personalFields\">"
          "<label>" + passLabel + "</label>"
          "<input type=\"password\" name=\"pass\" id=\"passFld\">"
          "<div class=\"hint\">" + passHint + "</div>"
          "<div class=\"chk-row\">"
          "<input type=\"checkbox\" id=\"openChk\" name=\"open\" value=\"1\" "
          "onchange=\"document.getElementById('passFld').disabled=this.checked;\">"
          "<label for=\"openChk\">" + openLabel + "</label>"
          "</div>"
          "</div>"

          "<div id=\"entFields\">"
          "<input type=\"hidden\" id=\"entHidden\" name=\"enterprise\" value=\"\">"
          "<label>" + identityLabel + "</label>"
          "<input type=\"text\" name=\"identity\">"
          "<div class=\"hint\">" + identityHint + "</div>"
          "<label>" + usernameLabel + "</label>"
          "<input type=\"text\" name=\"eapuser\">"
          "<label>" + entPassLabel + "</label>"
          "<input type=\"password\" name=\"eappass\">"
          "<div class=\"hint\">" + entPassHint + "</div>"
          "</div>"
          "</div>"

          "<div class=\"card\">"
          "<label style=\"margin-top:0\">" + portalPassLabel + "</label>"
          "<input type=\"password\" name=\"portalpass\">"
          "<div class=\"hint\">" + portalPassHint2 + "</div>"
          "</div>"

          "<div class=\"card\">"
          "<button type=\"submit\">" + saveBtn + "</button>"
          "</div>"
          "</form>"

          "<script>"
          "function toggleNetType(){"
          "var ent = document.getElementById('typeEnterprise').checked;"
          "document.getElementById('entFields').style.display = ent ? 'block' : 'none';"
          "document.getElementById('personalFields').style.display = ent ? 'none' : 'block';"
          "document.getElementById('entHidden').value = ent ? '1' : '';"
          "}"
          "function pickNet(ssid){"
          "document.getElementById('ssidField').value = ssid;"
          "}"
          "function scanNets(btn){"
          "btn.disabled = true; var oldTxt = btn.textContent; btn.textContent = " + jsStrLit(scanning) + ";"
          "fetch('/api/wifi-scan').then(function(r){return r.json()}).then(function(nets){"
          "nets.sort(function(a,b){return b.rssi-a.rssi});"
          "var box = document.getElementById('netList');"
          "box.innerHTML = '';"
          "nets.forEach(function(n){"
          "var row = document.createElement('div');"
          "row.className = 'net-row';"
          "row.onclick = function(){ pickNet(n.ssid); };"
          "var left = document.createElement('span');"
          "left.textContent = n.ssid + (n.secure ? ' \\uD83D\\uDD12' : '');"
          "var right = document.createElement('span');"
          "right.className = 'net-rssi';"
          "right.textContent = n.rssi + ' dBm';"
          "row.appendChild(left); row.appendChild(right);"
          "box.appendChild(row);"
          "});"
          "document.getElementById('scanHint').style.display = 'none';"
          "btn.disabled = false; btn.textContent = oldTxt;"
          "}).catch(function(){ btn.disabled = false; btn.textContent = oldTxt; });"
          "}"
          "</script>"
          "</div></body></html>";
  return html;
}

// Небольшой помощник: превращает произвольную строку в безопасный JS-литерал
// (нужен для подстановки переведённых UI-строк прямо в тело <script>).
String jsStrLit(const String &s) {
  String out = "'";
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '\'' || c == '\\') out += '\\';
    out += c;
  }
  out += "'";
  return out;
}

// Статус-страница показывается вместо формы настройки, когда плата уже
// подключена к WiFi — портал теперь работает постоянно, не только в
// режиме первоначальной настройки.
// Отдаёт живые данные для дашборда в формате JSON — сама страница
// (см. buildDashboardHtml) статична и просто периодически дёргает этот
// адрес через JS, обновляя цифры без перезагрузки страницы.
// Экранирует спецсимволы (кавычки, переносы строк, обратный слэш),
// прежде чем подставить произвольный текст в JSON-строку. Без этого
// сырой PJL-ответ вида DISPLAY="Non HP supplyin use" с кавычками и
// переносами строк ломает синтаксис JSON, и fetch(...).json() в
// браузере падает с ошибкой парсинга — страница застревает на
// плейсхолдерах "—", ничего не обновляя.
String jsonEscape(const String &s) {
  String out;
  out.reserve(s.length() + 8);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if (c == '\n') out += "\\n";
    else if (c == '\r') out += "\\r";
    else if (c == '\t') out += "\\t";
    else if ((uint8_t)c < 0x20) { /* прочие управляющие символы пропускаем */ }
    else out += c;
  }
  return out;
}

void handleOledTest() {
  if (!requirePortalAuth()) return;
#if ENABLE_OLED_DISPLAY
  if (mobileIpp.busy() || printerIsBusyPrinting) {
    configServer.send(409, "application/json", "{\"ok\":false,\"reason\":\"busy\"}");
    return;
  }
  // Recover a disconnected or newly connected display on explicit request.
  if (!oledReady || !oledProbe(oledDetectedAddress)) initOled();
  if (!oledReady || !oledProbe(oledDetectedAddress)) {
    oledReady = false;
    configServer.send(503, "application/json", "{\"ok\":false,\"reason\":\"not_found\"}");
    return;
  }
  if (oledTestActive) {
    configServer.send(409, "application/json", "{\"ok\":false,\"reason\":\"busy\"}");
    return;
  }
  oledBurnInProtected = false;
  oledOnSinceMs = millis();
  oledLastShown = "";
  oled.fillScreen(SSD1306_WHITE);
  oled.display();
  oledTestStarted = millis();
  oledTestActive = true;
  configServer.send(200, "application/json", "{\"ok\":true}");
#else
  configServer.send(503, "application/json", "{\"ok\":false,\"reason\":\"disabled\"}");
#endif
}

// Auto only claims color for the supported CP2025 family; other printers
// keep the mono backend. User can override the profile and physical duplex.
String discoveredPrinterModel() {
  auto idModel=printerdiscovery::modelFromId(printerDeviceId.c_str());
  if(!idModel.empty())return String(idModel.c_str());
  if(printerProduct.length())return printerProduct;
  return String(MDNS_HOSTNAME);
}

void snmpDiscoveryTrace(uint8_t op,const printerdiscovery::Oid &key,bool found) {
  if(capabilityAuto && printerReady && key.size()>=8 &&
      key[0]==1 && key[1]==3 && key[2]==6 && key[3]==1 && key[4]==2 && key[5]==1 && key[6]==43){
    const uint32_t now=millis();
    if(key[7]==10 && (pjlCapabilities.generation!=supplyGeneration ||
        pjlCapabilities.replies[3].state.empty()||uint32_t(now-pjlCapabilities.replies[3].at)>=60000))
      capabilityCountRequested=true;
    if((key[7]==11||key[7]==12) && (supplyCacheGeneration!=supplyGeneration ||
        !supplyUpdated||uint32_t(now-supplyUpdated)>=300000) &&
        (!capabilitySupplyAttempt||uint32_t(now-capabilitySupplyAttempt)>=300000))
      capabilitySupplyRequested=true;
  }
  if(PRINTSERVER_DEBUG)Serial.printf("[SNMP] %s %s -> %s\n",op==0xA0?"GET":op==0xA1?"GETNEXT":"GETBULK",
                printerdiscovery::oidText(key).c_str(),found?"OK":"not found");
}

// SNMP discovery only on trusted station LAN, no SET or printer I/O.
void pollPrinterDiscovery() {
  if(WiFi.status()!=WL_CONNECTED) return;
  int n=discoveryUdp.parsePacket();
  if(n<=0) return;
  if(n>1472) { discoveryUdp.flush(); return; }
  uint8_t packet[1472];
  int got=discoveryUdp.read(packet,n);
  if(got!=n) return;
  String actualModel=discoveredPrinterModel();
  if(PRINTSERVER_DEBUG) Serial.printf("[SNMP] RX %d bytes from %s\n",got,discoveryUdp.remoteIP().toString().c_str());
  printerdiscovery::Extra extra;
  const uint32_t generation=supplyGeneration;
  if(printerReady && pjlCapabilities.generation==generation)extra.details=&pjlCapabilities.details;
  if(printerReady && pjlCapabilities.generation==generation &&
      pjlCapabilities.replies[3].state=="complete")
    extra.countKnown=pjlcap::pageCount(pjlCapabilities.replies[3].raw,extra.pageCount);
  if(printerReady && supplyCacheGeneration==generation && supplyUpdated &&
      uint32_t(millis()-supplyUpdated)<86400000UL){
    for(const auto& l:supplySnapshot.levels){
      if(l.percent<0||l.percent>100)continue;
      if(supplyVid==0x03f0){
        const auto* cached=hpSupplyCache.find(l.name);
        if(!cached||cached->percent.stale)continue;
      }
      extra.supplies.push_back({l.name,unsigned(l.percent)});
    }
  }
  if(generation!=supplyGeneration || !printerReady)extra={};
  auto reply=printerdiscovery::respond(packet,size_t(got),{
    actualModel.c_str(), printerSerial.c_str(), printerDeviceId.c_str(),
    printerReady, mobileIpp.busy(), usbPortStatus, uint32_t(millis()/10), &extra
  },snmpDiscoveryTrace);
  if(!reply.empty()) {
    discoveryUdp.beginPacket(discoveryUdp.remoteIP(),discoveryUdp.remotePort());
    discoveryUdp.write(reply.data(),reply.size());
    int ok=discoveryUdp.endPacket(); if(PRINTSERVER_DEBUG || !ok) Serial.printf("[SNMP] TX %u bytes (%d)\n",unsigned(reply.size()),ok);
  } else if(PRINTSERVER_DEBUG) Serial.println("[SNMP] No reply: unsupported or malformed request");
}

void refreshMobilePrintProfile() {
  if (mobileIpp.busy() || printerIsBusyPrinting) return;
  String actualModel=discoveredPrinterModel();
  String model=actualModel; model.toLowerCase();
  const bool cp = model.indexOf("cp2025") >= 0;
  bool color = mobileProfile == "color" || (mobileProfile == "auto" && cp);
  bool duplex = mobileDuplex == "on" || (mobileDuplex == "auto" &&
    (model.indexOf("p2015") >= 0 || model.indexOf("cp2025dn") >= 0 || model.indexOf("cp2025d") >= 0));
  if(mobileDuplex=="auto" && printerReady && pjlCapabilities.generation==supplyGeneration){
    const auto& d=pjlCapabilities.details;
    if(d.duplex)duplex=true;
    else if(d.configKnown&&d.variablesKnown)duplex=false;
  }
  static String cachedLanguageId;
  static printerdiscovery::Languages capabilities;
  if(cachedLanguageId!=printerDeviceId) {
    cachedLanguageId=printerDeviceId;
    capabilities=printerdiscovery::languagesFromId(printerDeviceId.c_str());
  }
  auto language=printerdiscovery::selectOutputLanguage(capabilities,mobileLanguage.c_str());
  // PCL5 remains the preferred legacy backend; no manufacturer restriction.
  // PCL5c explicitly declares color; generic color support is a user setting.
  if(mobileProfile=="auto" && capabilities.pcl5c) color=true;
  // Positive CMY evidence from this device only; never carry over from another USB printer.
  if(mobileProfile=="auto" && printerReady && supplyCacheGeneration==supplyGeneration &&
     supplyUpdated && uint32_t(millis()-supplyUpdated)<86400000UL){
    for(const auto& l:supplySnapshot.levels) {
      if(strcmp(l.name,"Cyan")==0||strcmp(l.name,"Magenta")==0||strcmp(l.name,"Yellow")==0||strcmp(l.name,"Color")==0){
        if(l.percent>=0&&l.percent<=100)color=true;
      }
    }
  }
  static uint32_t seenGeneration=UINT32_MAX,seenRevision=UINT32_MAX,profileRevision=0;
  static bool seenReady=false;
  bool valid=printerReady && pjlCapabilities.generation==supplyGeneration;
  if(seenGeneration!=supplyGeneration||seenRevision!=ippProfileRevision||seenReady!=valid){
    seenGeneration=supplyGeneration;seenRevision=ippProfileRevision;seenReady=valid;++profileRevision;
  }
  mobileIpp.configure(airprintEnabled, color, duplex, actualModel.c_str(), printerDeviceId.c_str(), language, capabilities.pjl,
      valid?&pjlCapabilities.details:nullptr,profileRevision);
}

static const char PORTAL_BUTTON_CSS[] PROGMEM = ".menu-actions{display:flex;flex-wrap:wrap;gap:8px;margin:10px 0 12px}.menu-btn,.menu-btn:visited{display:inline-block;padding:10px 14px;border:1px solid #60a5fa;border-radius:8px;background:#1d4ed8;color:#fff;text-decoration:none;font:600 .9rem system-ui;cursor:pointer}.menu-btn:hover,.menu-btn:focus-visible{background:#1e40af;outline:2px solid #93c5fd;outline-offset:2px}";

void handleAirPrintSettings() {
  if (!requirePortalAuth()) return;
  String page = "<!doctype html><html><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'><title>AirPrint / IPP</title>"
    "<style>body{background:#121820;color:#dfe8ef;font:16px system-ui;max-width:560px;margin:32px auto;padding:16px}a{color:#8ed0ff}label{display:block;margin:20px 0}select,button{padding:10px;font:inherit}"; page+=PORTAL_BUTTON_CSS; page+="</style>"
    "<a class='menu-btn' href='/'><span data-ru='← Панель'>← Dashboard</span></a><h1>AirPrint / IPP</h1><form action='/airprint' method='POST'><label><input type='checkbox' name='air' value='1' ";
  if (airprintEnabled) page += "checked";
  page += "> AirPrint (URF / Bonjour)</label><label><span data-ru='Цветность'>Color mode</span><br><select name='profile'>";
  for (const char* v : {"auto", "mono", "color"}) {
    page += "<option value='" + String(v) + "'";
    if (mobileProfile == v) page += " selected";
    page += strcmp(v,"auto")==0 ? " data-ru='Авто'" : strcmp(v,"mono")==0 ? " data-ru='Чёрно-белый'" : " data-ru='Цветной'";
    page += ">";
    page += strcmp(v,"auto")==0 ? "Auto" : strcmp(v,"mono")==0 ? "Monochrome" : "Color";
    page += "</option>";
  }
  page += "</select></label><label><span data-ru='Язык печати IPP'>Output language</span><br><select name='language'>";
  for(const char* v : {"auto","pcl5","pcl6","ps"}) {
    page += "<option value='" + String(v) + "'";
    if(mobileLanguage==v) page += " selected";
    if(strcmp(v,"auto")==0) page += " data-ru='Авто (PCL XL &gt; PCL 5 &gt; PS)'";
    page += ">";
    page += strcmp(v,"auto")==0 ? "Auto (PCL XL > PCL 5 > PS)" : strcmp(v,"pcl5")==0 ? "PCL 5" : strcmp(v,"pcl6")==0 ? "PCL XL (PCL 6)" : "PostScript";
    page += "</option>";
  }
  page += "</select><br><span data-ru='Выбран'>Active</span>: " + (mobileIpp.outputLanguage()==mobileprint::OutputLanguage::None?portalLabel("None","Не выбран"):String(mobileprint::outputLanguageName(mobileIpp.outputLanguage()))) +
    "<br><small><span data-ru='Авто по USB; если язык не найден, выберите поддерживаемый вручную.'>Auto uses USB command set. If none is detected, select a supported language manually.</span></small></label><label><span data-ru='Двусторонняя печать'>Duplex</span><br><select name='duplex'>";

  for (const char* v : {"auto", "off", "on"}) {
    page += "<option value='" + String(v) + "'";
    if (mobileDuplex == v) page += " selected";
    page += strcmp(v,"auto")==0 ? " data-ru='Авто'" : strcmp(v,"off")==0 ? " data-ru='Нет'" : " data-ru='Да'";
    page += ">";
    page += strcmp(v,"auto")==0 ? "Auto" : strcmp(v,"off")==0 ? "Off" : "On";
    page += "</option>";
  }
  page += "</select></label>";
  page += "<button class='menu-btn'><span data-ru='Сохранить'>Save</span></button></form>"
    "<h2><span data-ru='Диагностика принтера'>Printer diagnostics</span></h2><p><span data-ru='Статус USB опрашивается автоматически. PJL может разбудить принтер.'>USB status is polled automatically. PJL can wake the printer.</span></p>"
    "<form action='/printer-pjl' method='POST'><button class='menu-btn'><span data-ru='Опросить PJL'>PJL status</span></button></form>"
    "<p><a class='menu-btn' href='/supplies'><span data-ru='Расходные материалы'>Supplies</span></a> "
    "<a class='menu-btn' href='/capabilities'><span data-ru='Возможности принтера'>Printer capabilities</span></a></p>";
  const auto& ippProfile=mobileIpp.printerProfile();
  page+="<h3><span data-ru='Активные возможности IPP'>Active IPP capabilities</span></h3><p><span data-ru='Разрешение'>Resolution</span>: ";

  if(ippProfile.supports(600))page+="600 ";
  if(ippProfile.supports(1200))page+="1200 ";
  page+=ippProfile.dpiMask?String("dpi"):portalLabel("Unavailable","Недоступно");
  page+="<br><span data-ru='Формат'>Media</span>: ";
  page+=ippProfile.a4?String("A4"):portalLabel("Unavailable","Недоступно");
  page+="<br><span data-ru='Дуплекс'>Duplex</span>: ";
  page+=mobileIpp.duplexEnabled()?portalLabel("Yes","Да"):portalLabel("No","Нет");
  page+="<br><span data-ru='Лотки (выбор автоматически)'>Trays (automatic selection)</span>: ";
  if(ippProfile.inputs.empty())page+=portalLabel("Unknown","Нет данных");
  else for(const auto& name:ippProfile.inputs)page+=String(name.c_str())+" ";
  page+="</p><p><small><span data-ru='Только совместимые с конвертером возможности; фактический размер бумаги в лотке неизвестен.'>Only capabilities supported by the converter; actual loaded paper size is unknown.</span></small></p>";
  auto langs=printerdiscovery::languagesFromId(printerDeviceId.c_str());
  String langList=String(langs.declared.c_str());
  langList.replace("&","&amp;"); langList.replace("<","&lt;"); langList.replace(">","&gt;");
  page += "<h3><span data-ru='Языки принтера (IEEE 1284)'>Printer languages (IEEE 1284)</span></h3><p style='overflow-wrap:anywhere'>" + (langList.length()?langList:String("<span data-ru='Нет данных'>Unknown</span>")) + "</p>";
  page += "<p>PCL 5: ";
  if(langs.pcl5) page += "<span data-ru='Заявлен'>Declared</span>";
  else if(langs.pcl) page += "<span data-ru='PCL, версия не указана'>PCL, version unspecified</span>";
  else if(langs.declared.empty()) page += "<span data-ru='Нет данных'>Unknown</span>";
  else page += "<span data-ru='Не заявлен'>Not declared</span>";
  page += "</p><p>PCL XL / PCL 6: ";
  page += langs.pclXL ? "<span data-ru='Заявлен'>Declared</span>" : langs.declared.empty() ? "<span data-ru='Нет данных'>Unknown</span>" : "<span data-ru='Не заявлен'>Not declared</span>";
  page += "<br>PostScript: ";
  page += langs.postscript ? "<span data-ru='Заявлен'>Declared</span>" : langs.declared.empty() ? "<span data-ru='Нет данных'>Unknown</span>" : "<span data-ru='Не заявлен'>Not declared</span>";
  page += "</p><p><span data-ru='Данные принтера; совместимость языка проверяется печатью.'>Reported capabilities only; raster compatibility requires a print test.</span></p>";
  String id=printerDeviceId; id.replace("&","&amp;"); id.replace("<","&lt;"); id.replace(">","&gt;");
  page += "<h3><span data-ru='Идентификатор устройства IEEE 1284'>IEEE 1284 Device ID</span></h3><pre style='white-space:pre-wrap;overflow-wrap:anywhere'>" + (id.length()?id:String("<span data-ru='Нет данных'>Unavailable</span>")) + "</pre>";
  portalFinishLocale(page,uiLanguage.c_str());
  configServer.send(200, "text/html; charset=utf-8", page);
}

void handleAirPrintSave() {
  if (!requirePortalAuth()) return;
  if (mobileIpp.busy() || printerIsBusyPrinting) { configServer.send(409, "text/plain", "Print job active"); return; }
  String p = configServer.arg("profile"), d = configServer.arg("duplex"), lang = configServer.arg("language");
  if (!(p == "auto" || p == "mono" || p == "color") || !(d == "auto" || d == "off" || d == "on") || !(lang=="auto" || lang=="pcl5" || lang=="pcl6" || lang=="ps")) {
    configServer.send(400, "text/plain", "Bad settings"); return;
  }
  airprintEnabled = configServer.hasArg("air"); mobileProfile = p; mobileDuplex = d; mobileLanguage=lang;
  prefs.begin("mobileprint", false);
  prefs.putBool("air", airprintEnabled); prefs.putString("profile", p); prefs.putString("duplex", d); prefs.putString("language",lang); prefs.remove("jpeg"); prefs.end();
  refreshMobilePrintProfile();
  configServer.sendHeader("Location", "/airprint"); configServer.send(303);
}

void handleApiStatus() {
  if (!requirePortalAuth()) return;
  String printerState;
  if (!printerReady) printerState = "disconnected";
  else if (printerHasIssue) printerState = "issue";
  else if (printerIsBusyPrinting) printerState = "printing";
  else printerState = "ready";

  String j = "{";
  j += "\"printer\":{";
  j += "\"state\":\"" + printerState + "\",";
  j += "\"manufacturer\":\"" + jsonEscape(printerManufacturer) + "\",";
  j += "\"product\":\"" + jsonEscape(printerProduct) + "\",";
  j += "\"serial\":\"" + jsonEscape(printerSerial) + "\",";
  j += "\"deviceId\":\"" + jsonEscape(printerDeviceId) + "\",";
  auto langs=printerdiscovery::languagesFromId(printerDeviceId.c_str());
  j += "\"languages\":\"" + jsonEscape(String(langs.declared.c_str())) + "\",";
  j += "\"ippLanguageSetting\":\"" + jsonEscape(mobileLanguage) + "\",";
  j += "\"ippOutputLanguage\":\"" + String(mobileprint::outputLanguageName(mobileIpp.outputLanguage())) + "\",";
  j += "\"pcl5Declaration\":\"" + String(langs.pcl5Declaration()) + "\",";
  j += "\"pclXLDeclared\":" + String(langs.pclXL?"true":"false") + ",";
  j += "\"postscriptDeclared\":" + String(langs.postscript?"true":"false") + ",";
  j += "\"portStatus\":" + String(usbPortStatus) + ",";
  j += "\"pjlRaw\":\"" + jsonEscape(lastPrinterStatusRaw) + "\"";
  j += "},";
  j += "\"usb\":{";
  j += "\"attached\":" + String(printerReady ? "true" : "false") + ",";
  j += "\"address\":" + String((int)printerAddress) + ",";
  j += "\"epOut\":\"0x" + String(usb.vendorOutEndpoint(printerAddress), HEX) + "\",";
  j += "\"epIn\":\"0x" + String(usb.vendorInEndpoint(printerAddress), HEX) + "\",";
  j += "\"mps\":" + String(usb.vendorOutPacketSize(printerAddress));
  j += "},";
  j += "\"wifi\":{";
  j += "\"ssid\":\"" + jsonEscape(savedSsid) + "\",";
  j += "\"ip\":\"" + WiFi.localIP().toString() + "\",";
  j += "\"mac\":\"" + WiFi.macAddress() + "\",";
  j += "\"rssi\":" + String(WiFi.RSSI());
  j += "},";
  j += "\"oled\":{";
#if ENABLE_OLED_DISPLAY
  const bool oledResponding = oledDetectedAddress && oledProbe(oledDetectedAddress);
  j += "\"enabled\":true,";
  j += "\"responding\":" + String(oledResponding ? "true" : "false") + ",";
  j += "\"ready\":" + String(oledReady && oledResponding ? "true" : "false") + ",";
  j += "\"address\":\"" + (oledResponding ? String("0x") + String(oledDetectedAddress, HEX) : String("")) + "\",";
  j += "\"state\":\"" + String(!oledResponding ? "not_found" : !oledReady ? "init_error" : oledTestActive ? "testing" : oledBurnInProtected ? "sleep" : "on") + "\"";
#else
  j += "\"enabled\":false,\"responding\":false,\"ready\":false,\"address\":\"\",\"state\":\"disabled\"";
#endif
  j += "},";
  j += "\"system\":{";
  j += "\"uptime\":" + String(millis() / 1000) + ",";
  j += "\"freeHeap\":" + String(ESP.getFreeHeap());
  j += "}";
  j += "}";

  configServer.send(200, "application/json; charset=utf-8", j);
}

// Карточный дашборд в духе современных веб-панелей: статичная разметка
// со стилями, данные подгружаются через /api/status раз в 2 секунды
// без перезагрузки страницы. WiFi-опрос статуса и мигание светодиода
// на самом принтере (реальный физический опрос по USB, см.
// checkPrinterStatusPeriodic) при этом никак не меняются — здесь
// только визуальное отображение уже собранных данных.
String buildDashboardHtml() {
  // PSRAM staging if available; free the temporary buffer before substitutions.
  char* page=static_cast<char*>(heap_caps_malloc(DASHBOARD_SIZE+1,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  if(!page)page=static_cast<char*>(malloc(DASHBOARD_SIZE+1));
  if(!page)return String();
  if(!portalpacked::unpack(DASHBOARD_PACKED,sizeof(DASHBOARD_PACKED),reinterpret_cast<uint8_t*>(page),DASHBOARD_SIZE)){
    free(page);return String();
  }
  page[DASHBOARD_SIZE]=0;
  String html(page);
  free(page);
  if(html.length()!=DASHBOARD_SIZE)return String();

  html.replace("__LANG__", uiLanguage);
  html.replace("__HTMLLANG__", uiLanguage);
  if (uiLanguage == "en") {
    html.replace("__NEXTLANG__", "ru");
    html.replace("__NEXTLANGLABEL__", "\u0420\u0443\u0441\u0441\u043a\u0438\u0439"); // "Русский"
  } else {
    html.replace("__NEXTLANG__", "en");
    html.replace("__NEXTLANGLABEL__", "English");
  }
  return html;
}

void handleConfigRoot() {
  if (!requirePortalAuth()) return;
  if (WiFi.status() == WL_CONNECTED) {
    String html=buildDashboardHtml();
    if(!html.length()){configServer.send(503,"text/plain","Not enough memory or invalid portal asset");return;}
    configServer.send(200, "text/html; charset=utf-8", html);
    return;
  }
  configServer.send(200, "text/html; charset=utf-8", buildWifiSetupHtml());
}

// Сканирование доступных сетей для страницы первоначальной настройки.
// Синхронный WiFi.scanNetworks() блокирует на ~1-3 секунды, что здесь
// не проблема — этот запрос происходит только по явному нажатию кнопки
// пользователем, пока плата и так просто ждёт ввода в форме, а не
// занята приёмом задания печати.
void handleWifiScanApi() {
  if (!requirePortalAuth()) return;
  int n = WiFi.scanNetworks();
  String j = "[";
  for (int i = 0; i < n; i++) {
    if (i > 0) j += ",";
    j += "{\"ssid\":\"" + jsonEscape(WiFi.SSID(i)) + "\",";
    j += "\"rssi\":" + String(WiFi.RSSI(i)) + ",";
    j += "\"secure\":" + String(WiFi.encryptionType(i) != WIFI_AUTH_OPEN ? "true" : "false") + "}";
  }
  j += "]";
  WiFi.scanDelete();
  configServer.send(200, "application/json; charset=utf-8", j);
}

void handleConfigSave() {
  if (!requirePortalAuth()) return;
  String ssid = configServer.arg("ssid");
  String pass = configServer.arg("pass");
  // ВАЖНО: поле "enterprise" — скрытый <input type="hidden">, которым
  // управляет JS (переключение радиокнопок "Обычная"/"WPA2-Enterprise"),
  // а не чекбокс. Скрытое поле всегда присутствует в отправленных
  // данных формы, даже когда его значение — пустая строка (обычная
  // сеть) — поэтому hasArg("enterprise") здесь был бы true ВСЕГДА,
  // независимо от реального выбора. Нужно явно сравнивать значение.
  bool enterprise = (configServer.arg("enterprise") == "1");
  String identity = configServer.arg("identity");
  String eapUser = configServer.arg("eapuser");
  String eapPass = configServer.arg("eappass");
  // А вот "open" — настоящий чекбокс, при снятой галочке браузер вообще
  // не включает его в отправку, так что hasArg() тут работает корректно.
  bool openNetwork = configServer.hasArg("open");
  String portalPass = configServer.arg("portalpass");
  bool en = (uiLanguage == "en");

  if (ssid.length() == 0) {
    configServer.send(400, "text/plain; charset=utf-8", en ? "SSID cannot be empty" : "SSID не может быть пустым");
    return;
  }

  // Пароль портала на этой же странице — необязательное поле: заполнили
  // при первой настройке — задаём его тут же, оставили пустым — портал
  // остаётся как был (не защищённым, если ещё не защищали, либо со
  // старым паролем, если защита уже когда-то была настроена с дашборда).
  if (portalPass.length() > 0) {
    savePortalPassword(portalPass);
  }

  // Пустое поле означает "оставить как было сохранено" — так не нужно
  // вслепую перепечатывать длинный пароль/Identity, если меняется что-то
  // одно (например, просто выбрали другую сеть из списка). Явное
  // намерение задать ИМЕННО пустой пароль для открытой сети выражается
  // отдельной галочкой "Это открытая сеть".
  if (enterprise) {
    String finalIdentity = identity.length() > 0 ? identity : savedEapIdentity;
    String finalUser = eapUser.length() > 0 ? eapUser : savedEapUsername;
    String finalPass = eapPass.length() > 0 ? eapPass : savedPassword;

    if (finalUser.length() == 0) {
      configServer.send(400, "text/plain; charset=utf-8",
        en ? "Username is required for a WPA2-Enterprise network"
           : "Для сети WPA2-Enterprise нужно указать Username");
      return;
    }
    saveWifiCredentials(ssid, finalPass, true, finalIdentity, finalUser);
  } else {
    String finalPass = openNetwork ? "" : (pass.length() > 0 ? pass : savedPassword);
    saveWifiCredentials(ssid, finalPass, false, "", "");
  }

  String msg = en
    ? "<h3>Saved. Rebooting...</h3><p>If the network is available, the board will "
      "connect to it. The access point will shut down.</p>"
    : "<h3>Сохранено. Перезагрузка...</h3><p>Если сеть доступна, плата подключится к ней. "
      "Точка доступа отключится.</p>";

  configServer.send(200, "text/html; charset=utf-8",
    "<!DOCTYPE html><html lang=\"" + uiLanguage + "\"><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
    "<style>body{font-family:-apple-system,BlinkMacSystemFont,\"Segoe UI\",sans-serif;"
    "background:#0f172a;color:#e2e8f0;min-height:100vh;display:flex;align-items:center;"
    "justify-content:center;text-align:center;padding:20px}"
    "div{max-width:360px}h3{margin-bottom:10px}p{color:#94a3b8;font-size:.9rem}</style>"
    "</head><body><div>" + msg + "</div></body></html>");

  delay(1000);
  ESP.restart();
}

// Позволяет сбросить сохранённые WiFi-настройки прямо со статус-страницы
// в браузере, без необходимости физически держать кнопку 30 секунд.
void handleResetWifiRequest() {
  if (!requirePortalAuth()) return;
  bool en = (uiLanguage == "en");
  String msg = en ? "<h3>WiFi settings reset. Rebooting...</h3>"
                   : "<h3>WiFi-настройки сброшены. Перезагрузка...</h3>";
  configServer.send(200, "text/html; charset=utf-8",
    "<!DOCTYPE html><html lang=\"" + uiLanguage + "\"><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
    "<style>body{font-family:-apple-system,BlinkMacSystemFont,\"Segoe UI\",sans-serif;"
    "background:#0f172a;color:#e2e8f0;min-height:100vh;display:flex;align-items:center;"
    "justify-content:center;text-align:center;padding:20px}</style>"
    "</head><body>" + msg + "</body></html>");
  delay(500);
  clearWifiCredentials();
  delay(500);
  ESP.restart();
}

// Переключение языка интерфейса — без перезагрузки платы. Сохраняем в
// NVS и сразу редиректим обратно на "/", чтобы страница перерисовалась
// уже в новом языке.
void handleSetLanguage() {
  if (!requirePortalAuth()) return;
  String lang = configServer.arg("lang");
  saveUiLanguage(lang);
  configServer.sendHeader("Location", "/");
  configServer.send(303);
}

void handleConfigNotFound() {
  if (configServer.uri().startsWith("/StableWSDiscoveryEndpoint/")) {
    configServer.send(404, "text/plain", "WSD not supported");
    return;
  }
  handleConfigRoot();
}

// Установка/снятие пароля портала. Сама эта операция тоже защищена
// requirePortalAuth() — если пароль уже задан, для его смены нужно
// сначала пройти аутентификацию текущим. Если пароль ещё не задан —
// пускает без проверки (иначе некому было бы задать самый первый пароль).
void handlePortalPasswordSave() {
  if (!requirePortalAuth()) return;
  String newPass = configServer.arg("portalpass");
  savePortalPassword(newPass);
  configServer.sendHeader("Location", "/");
  configServer.send(303);
}

// Регистрирует маршруты портала и запускает сервер. Вызывается из
// connectWiFi() (успешное STA-подключение) и startConfigPortal()
// (режим AP) — но реально выполняется только один раз благодаря
// флагу portalStarted, т.к. WiFi может переподключаться много раз
// за время работы платы, а маршруты регистрировать повторно незачем.
void ensurePortalRunning() {
  if (portalStarted) return;

  configServer.on("/", HTTP_GET, handleConfigRoot);
  configServer.on("/save", HTTP_POST, handleConfigSave);
  configServer.on("/reset-wifi", HTTP_POST, handleResetWifiRequest);
  configServer.on("/set-lang", HTTP_POST, handleSetLanguage);
  configServer.on("/set-portal-pass", HTTP_POST, handlePortalPasswordSave);
  configServer.on("/api/wifi-scan", HTTP_GET, handleWifiScanApi);
  configServer.on("/api/status", HTTP_GET, handleApiStatus);
  configServer.on("/airprint", HTTP_GET, handleAirPrintSettings);
  configServer.on("/airprint", HTTP_POST, handleAirPrintSave);
  configServer.on("/printer-pjl", HTTP_POST, handleManualPjlStatus);
  configServer.on("/capabilities", HTTP_GET, handleCapabilities);
  configServer.on("/capabilities/read", HTTP_POST, handleCapabilityRead);
  configServer.on("/capabilities/settings", HTTP_POST, handleCapabilitySettings);
  configServer.on("/api/capabilities", HTTP_GET, handleCapabilityRaw);
  configServer.on("/smart-home", HTTP_GET, handleSmartHome);
  configServer.on("/smart-home", HTTP_POST, handleSmartSave);
  configServer.on("/supplies", HTTP_GET, handleSupplyStatus);
  configServer.on("/supplies-refresh", HTTP_POST, handleSupplyRefresh);
  configServer.on("/api/supplies", HTTP_GET, handleSupplyApi);
  configServer.on("/api/oled-test", HTTP_POST, handleOledTest);
  configServer.on(UPNP_DESCRIPTION_PATH, HTTP_GET, handleUpnpDescription);
  configServer.onNotFound(handleConfigNotFound);
  configServer.begin();

  portalStarted = true;
  Serial.println("[Portal] Веб-портал запущен (работает постоянно).");
}

// Поднимает точку доступа и HTTP-портал, блокирует выполнение,
// пока пользователь не введёт данные (после чего плата перезагрузится).
void startConfigPortal() {
  Serial.println("========================================");
  Serial.printf("[AP] Не удалось подключиться к WiFi. Поднимаю точку доступа.\n");
  Serial.printf("[AP] SSID: %s   Пароль: %s\n", AP_SSID, AP_PASSWORD);

  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(AP_IP, AP_IP, IPAddress(255, 255, 255, 0));
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  mobileIpp.begin();
  MDNS.end();
  if (MDNS.begin(MDNS_HOSTNAME)) mobileIpp.advertise(MDNS_HOSTNAME);

  Serial.printf("[AP] MAC-адрес платы (Wi-Fi): %s\n", WiFi.softAPmacAddress().c_str());
  Serial.printf("[AP] Откройте http://%s в браузере, подключившись к сети \"%s\".\n",
                AP_IP.toString().c_str(), AP_SSID);

  ensurePortalRunning();

  setLedState(LED_STATE_AP_CONFIG);

  while (true) {
    configServer.handleClient();
    checkResetButton(); // также обновляет LED каждую итерацию
    readPrinterDeviceId();
    checkPrinterStatusPeriodic(); // статус принтера опрашивается и без домашнего WiFi
    refreshMobilePrintProfile();
  mobileIpp.poll();
    smartTick();
    servePrintClients();          // печать работает и через собственную точку доступа 192.168.4.1
    capabilityTick();
#if ENABLE_OLED_DISPLAY
    updateOledIp(WiFi.softAPIP().toString());
#endif
    delay(2);
  }
}

// ==================== UPnP: генерация и хранение UUID устройства ====================

String loadOrCreateDeviceUuid() {
  prefs.begin("device", false);
  String uuid = prefs.getString("uuid", "");
  if (uuid.length() == 0) {
    // Не настоящий криптографически случайный UUID, а стабильный
    // идентификатор на основе MAC-адреса чипа — этого достаточно для
    // целей UPnP UDN (главное — стабильность и уникальность).
    uint64_t mac = ESP.getEfuseMac();
    char buf[40];
    snprintf(buf, sizeof(buf), "%08x-%04x-%04x-%04x-%012llx",
             (uint32_t)(mac >> 32), (uint16_t)(mac >> 16), (uint16_t)(mac),
             (uint16_t)(mac >> 8), (unsigned long long)mac);
    uuid = String(buf);
    prefs.putString("uuid", uuid);
    Serial.printf("[UPnP] Сгенерирован новый device UUID: %s\n", uuid.c_str());
  }
  prefs.end();
  return uuid;
}

// ==================== UPnP: XML-описание устройства ====================
//
// Отдаётся по адресу UPNP_DESCRIPTION_PATH. Ключевое поле —
// <presentationURL>: именно на него ведёт ссылка "Просмотр веб-страницы
// устройства" в Проводнике Windows ("Сеть"). У нас это корень "/", тот
// же самый постоянно работающий портал (статус-страница/настройка WiFi).
String buildUpnpDescriptionXml() {
  String ip = WiFi.localIP().toString();
  return
    "<?xml version=\"1.0\"?>"
    "<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
    "<specVersion><major>1</major><minor>0</minor></specVersion>"
    "<URLBase>http://" + ip + "/</URLBase>"
    "<device>"
    "<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>"
    "<friendlyName>ESP32 Print Server</friendlyName>"
    "<manufacturer>ESP32 DIY</manufacturer>"
    "<manufacturerURL>http://" + ip + "/</manufacturerURL>"
    "<modelDescription>WiFi -&gt; USB print bridge</modelDescription>"
    "<modelName>ESP32 Print Server</modelName>"
    "<modelNumber>1</modelNumber>"
    "<UDN>uuid:" + deviceUuid + "</UDN>"
    "<presentationURL>/</presentationURL>"
    "</device>"
    "</root>";
}

void handleUpnpDescription() {
  configServer.send(200, "text/xml", buildUpnpDescriptionXml());
}

// ==================== SSDP: анонс и ответ на поиск ====================

void sendSsdpNotifyAlive() {
  if (WiFi.status() != WL_CONNECTED) return;

  String location = "http://" + WiFi.localIP().toString() + String(UPNP_DESCRIPTION_PATH);
  String uuidUsn = "uuid:" + deviceUuid;

  // Два отдельных уведомления — под upnp:rootdevice (по этому ключу
  // Windows обычно строит список устройств в "Сети") и "голый" UDN.
  const char *ntList[2]    = {"upnp:rootdevice", uuidUsn.c_str()};
  String usnList[2] = {uuidUsn + "::upnp:rootdevice", uuidUsn};

  for (int i = 0; i < 2; i++) {
    String msg =
      "NOTIFY * HTTP/1.1\r\n"
      "HOST: 239.255.255.250:1900\r\n"
      "CACHE-CONTROL: max-age=1800\r\n"
      "LOCATION: " + location + "\r\n"
      "NT: " + String(ntList[i]) + "\r\n"
      "NTS: ssdp:alive\r\n"
      "SERVER: ESP32/1.0 UPnP/1.0 ESP32-Print-Server/1.0\r\n"
      "USN: " + usnList[i] + "\r\n"
      "\r\n";
    ssdpUdp.beginPacket(SSDP_MULTICAST_IP, SSDP_PORT);
    ssdpUdp.write((const uint8_t *)msg.c_str(), msg.length());
    ssdpUdp.endPacket();
  }

  if(PRINTSERVER_DEBUG) Serial.println("[SSDP] Отправлен NOTIFY ssdp:alive.");
}

void setupSsdp() {
  if (!ssdpUdp.beginMulticast(SSDP_MULTICAST_IP, SSDP_PORT)) {
    Serial.println("[SSDP] Не удалось начать multicast-прослушивание.");
  } else {
    Serial.printf("[SSDP] Слушаю multicast %s:%u, UUID=%s\n",
                  SSDP_MULTICAST_IP.toString().c_str(), SSDP_PORT, deviceUuid.c_str());
  }
  sendSsdpNotifyAlive();
  lastSsdpAnnounceMs = millis();
}

// Вызывать часто из loop(). Неблокирующая: проверяет входящие M-SEARCH
// и периодически (раз в SSDP_REANNOUNCE_INTERVAL_MS) шлёт повторный
// ssdp:alive, как того требует протокол (объявления имеют TTL/max-age
// и должны обновляться, иначе клиенты сочтут устройство пропавшим).
void loopSsdp() {
  if (WiFi.status() != WL_CONNECTED) return;

  if (millis() - lastSsdpAnnounceMs > SSDP_REANNOUNCE_INTERVAL_MS) {
    sendSsdpNotifyAlive();
    lastSsdpAnnounceMs = millis();
  }

  int packetSize = ssdpUdp.parsePacket();
  if (packetSize <= 0) return;

  IPAddress remoteIp = ssdpUdp.remoteIP();
  uint16_t remotePort = ssdpUdp.remotePort();

  int len = ssdpUdp.read(ssdpRecvBuf, sizeof(ssdpRecvBuf) - 1);
  if (len <= 0) return;
  ssdpRecvBuf[len] = '\0';

  if (strncmp(ssdpRecvBuf, "M-SEARCH", 8) != 0) return; // не поисковый запрос — игнорируем

  // Простой построчный разбор заголовка ST: (Search Target).
  String st = "";
  char *stLine = strstr(ssdpRecvBuf, "ST:");
  if (!stLine) stLine = strstr(ssdpRecvBuf, "st:");
  if (stLine) {
    stLine += 3;
    while (*stLine == ' ') stLine++;
    char *lineEnd = strstr(stLine, "\r\n");
    st = lineEnd ? String(stLine).substring(0, lineEnd - stLine) : String(stLine);
    st.trim();
  }

  String myUuidSt = "uuid:" + deviceUuid;
  bool interested = st == "ssdp:all" || st == "upnp:rootdevice" ||
                    st.indexOf("device:Basic") >= 0 || st == myUuidSt;
  if (!interested) return;

  if(PRINTSERVER_DEBUG) Serial.printf("[SSDP] M-SEARCH от %s:%u, ST=\"%s\" -> отвечаю\n",
                remoteIp.toString().c_str(), remotePort, st.c_str());

  String location = "http://" + WiFi.localIP().toString() + String(UPNP_DESCRIPTION_PATH);
  String usn = (st == myUuidSt) ? myUuidSt : (myUuidSt + "::" + st);

  String response =
    "HTTP/1.1 200 OK\r\n"
    "CACHE-CONTROL: max-age=1800\r\n"
    "EXT:\r\n"
    "LOCATION: " + location + "\r\n"
    "SERVER: ESP32/1.0 UPnP/1.0 ESP32-Print-Server/1.0\r\n"
    "ST: " + st + "\r\n"
    "USN: " + usn + "\r\n"
    "\r\n";

  ssdpUdp.beginPacket(remoteIp, remotePort);
  ssdpUdp.write((const uint8_t *)response.c_str(), response.length());
  ssdpUdp.endPacket();
}


// ==================== USB CALLBACKS ====================

void onUsbDeviceConnected(const EspUsbHostDeviceInfo &device) {
  Serial.println("========================================");
  Serial.println("[USB] Обнаружено устройство:");
  espUsbHostPrint(device);

  if (!device.supported) {
    Serial.println("[USB] Устройство не поддерживается библиотекой на уровне enumeration.");
  }

  if (SCAN_ONLY_MODE) {
    Serial.println("[USB] SCAN_ONLY_MODE включен -> подробный дамп интерфейсов:");
    usb.printAllDeviceInfo(Serial);
    Serial.println("[USB] Найдите строку с bInterfaceClass = 0x07 (Printer),");
    Serial.println("      впишите её номер интерфейса в PRINTER_INTERFACE_NUMBER.");
    return;
  }

  ++supplyGeneration;supplyVid=device.vid;
  EspUsbHostInterfaceInfo inf[ESP_USB_HOST_MAX_INTERFACES];
  size_t count=usb.getInterfaces(device.address,inf,ESP_USB_HOST_MAX_INTERFACES);
  activePrinterInterface=PRINTER_INTERFACE_NUMBER;
  bool preferred=false;
  for(size_t n=0;n<count;n++){
    const auto& it=inf[n];
    Serial.printf("[USB] Interface %u alt=%u class=%02X/%02X/%02X endpoints=%u\n",it.number,it.alternate,it.interfaceClass,it.interfaceSubClass,it.interfaceProtocol,it.endpointCount);
    if(it.alternate==0&&it.interfaceClass==7&&it.interfaceSubClass==1&&it.interfaceProtocol==2){
      if(!preferred||it.number==PRINTER_INTERFACE_NUMBER){activePrinterInterface=it.number;preferred=true;}
    }
  }
  bool ok = usb.vendorOpen(device.address, activePrinterInterface,
                            ESP_USB_HOST_VENDOR_READ_ON_DEMAND);

  if (ok) {
    printerAddress = device.address;
    printerReady = true;
    printerHasIssue = false; // сбрасываем — реальный статус узнаем при первом опросе
    lastPrinterStatusRaw = "";
    usbPortStatus = -1;
    lastLoggedPjlCode = -999; // чтобы первый же опрос после подключения точно попал в лог

    // Настоящие строковые дескрипторы USB — те же самые, что видно в
    // самом первом логе "Обнаружено устройство" (espUsbHostPrint) и в
    // демо-скетче EspUsbHostDeviceInfo.ino. В отличие от PJL DISPLAY
    // (который у HP склеивает слова без пробелов) — это чистое,
    // читаемое имя прямо от производителя, без единого сетевого
    // запроса к принтеру.
    printerManufacturer = String(device.manufacturer);
    printerProduct = String(device.product);
    printerSerial = String(device.serial);
    printerDeviceId = ""; deviceIdPending=true;

    // Idle/PJL use automatic ZLP; print streams temporarily select their own policy.
    usb.vendorSetAutoZlp(true,device.address);

    // ВАЖНО: простой синхронный vendorWrite() внутри себя ждёт
    // подтверждения ровно 1000мс и это никак не настроить через его
    // сигнатуру. На крупных заданиях (особенно с изображениями)
    // принтер иногда "задумывается" на внутреннюю обработку дольше
    // секунды — и раньше это выглядело как "ошибка записи", хотя
    // принтер был всего лишь занят. Переходим на асинхронную очередь
    // записи библиотеки — у неё таймаут ожидания свободного слота
    // задаётся явно (см. sendToPrinter), что даёт принтеру гораздо
    // больше времени "отдышаться", не рискуя при этом задвоить уже
    // ушедшие на шину данные (в отличие от прежнего retry с нуля).
    // 8 KiB for IPP by default, while RAW/LPR retain their 4 KiB
    // network chunk. Retry the previously tested DMA size on allocation failure.
    size_t dmaSlot=mobileprint::RasterOutputBlock;
    bool queueOk=usb.vendorWriteQueueBegin(4,dmaSlot,device.address);
    if(!queueOk && dmaSlot>CHUNK_SIZE){
      usb.vendorWriteQueueEnd(device.address);
      dmaSlot=CHUNK_SIZE;
      queueOk=usb.vendorWriteQueueBegin(4,dmaSlot,device.address);
    }
    if(queueOk)Serial.printf("[USB] Write queue: 4 slots, requested %u bytes/slot\n",unsigned(dmaSlot));
    if (!queueOk) {
      Serial.println("[USB] Не удалось создать очередь записи — печать может быть менее устойчивой "
                      "к медленным ответам принтера.");
    }
    lastKnownWriteErrors = 0;
    pjlIdProbesLeft = 3; // @PJL INFO ID, если USB Product string пуст

    uint8_t inEp = usb.vendorInEndpoint(device.address);
    Serial.printf("[USB] Принтер готов. address=%u interface=%u OUT EP=0x%02X (MPS=%u) "
                  "IN EP=0x%02X (MPS=%u)\n",
                  device.address, activePrinterInterface,
                  usb.vendorOutEndpoint(device.address),
                  usb.vendorOutPacketSize(device.address),
                  inEp, usb.vendorInPacketSize(device.address));
    if (inEp == 0) {
      Serial.println("[USB] !! У интерфейса нет bulk IN эндпоинта — чтение статуса "
                      "(PJL, vendorReadSync) физически невозможно, только отправка данных.");
    }
  } else {
    Serial.println("[USB] Не удалось открыть интерфейс принтера.");
    Serial.println("      Проверьте PRINTER_INTERFACE_NUMBER (включите SCAN_ONLY_MODE).");
  }

  recomputeIdleLedState();
}

void onUsbDeviceDisconnected(const EspUsbHostDeviceInfo &device) {
  Serial.println("[USB] Устройство отключено.");
  if (device.address == printerAddress) {
    ++supplyGeneration;
    usb.vendorWriteQueueEnd(printerAddress);
    printerReady = false;
    printerAddress = 0;
    usbPortStatus = -1;
    lastPrinterStatusRaw = "";
    printerHasIssue = false;
    printerIsBusyPrinting = false;
    printerManufacturer = "";
    printerProduct = "";
    printerSerial = ""; printerDeviceId = ""; deviceIdPending=false;
    recomputeIdleLedState();
  }
}

// Do not reset the USB bus or replay an already submitted prefix on timeout.
static void logUsbWriteQueue(const char* reason, uint8_t addr) {
  const auto st=usb.vendorWriteStats(addr);
  Serial.printf("[USB] %s: addr=%u ready=%u pending=%u free=%u submitted=%u completed=%u errors=%u bytes=%llu zlp=%u\n",
      reason,unsigned(addr),unsigned(usb.vendorWriteQueueReady(addr)),
      unsigned(usb.vendorWritePending(addr)),unsigned(usb.vendorWriteQueueFree(addr)),
      unsigned(st.submitted),unsigned(st.completed),unsigned(st.errors),
      (unsigned long long)st.bytes,unsigned(st.zlp));
}
static bool printQueueIdle() {
  const uint8_t addr=printerAddress;
  return printerReady && addr && usb.vendorWriteQueueReady(addr) &&
         usb.vendorWritePending(addr)==0;
}
static bool streamDeviceValid(uint8_t addr) {
  return printerReady && printerAddress==addr && (!streamUsbActive ||
      (streamUsbAddress==addr && streamUsbGeneration==supplyGeneration));
}
static void beginUsbStream(WiFiClient* rawClient, bool ipp = false) {
  streamUsbActive=true;streamUsbAddress=printerAddress;streamUsbGeneration=supplyGeneration;
  rawReplyClient=rawClient;rawReplyFailed=false;streamWriteTimedOut=false;streamTail.reset();streamReplyBytes=0;
  streamIsIpp=ipp;streamAutoZlp=ipp ? IPP_AUTO_ZLP!=0 : RAW_LPR_AUTO_ZLP!=0;
  usb.vendorSetAutoZlp(streamAutoZlp,streamUsbAddress);
  Serial.printf("[USB] %s stream: auto ZLP=%u, IN on stall=%u\n",
      streamName(),unsigned(streamAutoZlp),unsigned(RAW_LPR_DRAIN_BULK_IN_ON_STALL!=0));
}
static void endUsbStream() {
  capabilityLastJob=millis();
  if(streamDeviceValid(streamUsbAddress))usb.vendorSetAutoZlp(true,streamUsbAddress);
  rawReplyClient=nullptr;streamUsbActive=false;streamUsbAddress=0;streamIsIpp=false;
  streamTail.reset();
}
// Read only unsolicited responses; no new query is sent to the printer.
// RAW is a transparent bidirectional stream: forward replies to its own client.
// LPR must never receive arbitrary USB reply bytes in place of its ACK.
static size_t streamDrainReply(uint8_t addr) {
#if RAW_LPR_DRAIN_BULK_IN_ON_STALL
  if(!streamUsbActive || !streamDeviceValid(addr) || !usb.vendorInEndpoint(addr))return 0;
  uint8_t buf[64];size_t total=0;
  const uint32_t started=millis();
  for(unsigned i=0;i<8 && uint32_t(millis()-started)<250 && streamDeviceValid(addr);++i) {
    size_t n=0;
    if(!usb.vendorReadSync(buf,sizeof(buf),&n,100,addr)||!n)break;
    if(!streamDeviceValid(addr)||n>sizeof(buf))break;
    total+=n;
    if(streamIsIpp) {
      // Unsolicited language errors may explain an OUT stall. Do not mix
      // those bytes into the IPP response or issue PJL queries mid-job.
      Serial.print("[IPP] USB IN hex:");
      for(size_t k=0;k<n;++k)Serial.printf(" %02x",unsigned(buf[k]));
      Serial.println();
    }
    if(rawReplyClient && rawReplyClient->connected()) {
      if(rawReplyClient->write(buf,n)!=n) {rawReplyFailed=true;break;}
    }
  }
  streamReplyBytes+=total;
  if(total)Serial.printf("[%s] Bulk IN reply: %u bytes (%s)\n",
      streamName(),unsigned(total),
      rawReplyFailed?"TCP write failed":rawReplyClient&&rawReplyClient->connected()?"forwarded":"drained");
  return total;
#else
  return 0;
#endif
}
static uint8_t* acquirePrintSlot(size_t* capacity,uint8_t addr) {
  if(!streamUsbActive)return usb.vendorWriteAcquire(capacity,10000,addr);
  uint32_t lastProgress=millis(), lastRead=lastProgress;
  auto completed=usb.vendorWriteStats(addr).completed;
  bool reported=false;
  while(streamDeviceValid(addr) && !rawReplyFailed && usb.vendorWriteQueueReady(addr)) {
    if(auto* slot=usb.vendorWriteAcquire(capacity,250,addr))return slot;
    auto st=usb.vendorWriteStats(addr);
    if(st.errors>lastKnownWriteErrors)return nullptr;
    const uint32_t now=millis();
    if(st.completed!=completed){completed=st.completed;lastProgress=now;}
    if(uint32_t(now-lastProgress)>=STREAM_USB_STALL_MS){streamWriteTimedOut=true;break;}
    if(uint32_t(now-lastProgress)>=1000 && uint32_t(now-lastRead)>=1000) {
      if(!reported){logUsbWriteQueue(streamIsIpp?"IPP OUT stalled":rawReplyClient?"RAW OUT stalled":"LPR OUT stalled",addr);reported=true;}
      lastRead=now;streamDrainReply(addr);
    }
  }
  return nullptr;
}

bool sendToPrinter(const uint8_t *data, size_t len) {
  // ВАЖНО: раньше здесь было "return true", т.е. при отсутствующем
  // принтере данные молча отбрасывались, а вызывающий код (и,
  // соответственно, ОС) думал, что всё прошло успешно — из-за этого
  // Windows показывала задание как "Напечатано", хотя физически оно
  // никуда не дошло. Теперь честно возвращаем false: RAW/LPR-обработчики
  // уже проверяют результат этого вызова и прерывают job/рвут
  // соединение при ошибке — так ОС увидит обрыв передачи и, как при
  // реально отключённом сетевом принтере, не должна пометить задание
  // как успешно напечатанное.
  if (!printerReady) return false;
  if (len == 0) return true;

  // ВАЖНО (пересмотрено дважды):
  // 1) Раньше здесь был retry поверх простого vendorWrite() — при
  //    неудаче мы несколько раз слепо повторяли отправку ТОГО ЖЕ
  //    чанка целиком. Но при таймауте часть данных чанка МОГЛА уже
  //    физически уйти на устройство на уровне USB-пакетов — "false"
  //    от vendorWrite() означает лишь "мы не дождались подтверждения",
  //    а не "ничего не долетело". Повтор с начала в таком случае
  //    склеивал на входе принтера задвоенный, испорченный кусок прямо
  //    посреди потока — задание выглядело успешным, но печатался
  //    битый файл (так ломались JPEG-картинки в PCL XL заданиях, без
  //    единой видимой ошибки в логе).
  // 2) Простой vendorWrite() имеет зашитый внутри таймаут ожидания
  //    подтверждения ровно 1000мс, не настраиваемый через его
  //    сигнатуру — принтер, задумавшийся дольше секунды на разбор
  //    растра/JPEG, воспринимался как "ошибка", хотя был всего лишь
  //    занят. Переходим на асинхронную очередь записи библиотеки
  //    (vendorWriteQueueBegin/Acquire/Submit) — у неё ожидание
  //    свободного слота задаётся явным таймаутом, и submit() не
  //    блокирует поток, так что задвоение исключено в принципе:
  //    каждый чанк копируется в СВОЙ собственный буфер очереди и
  //    отправляется ровно один раз.

  const uint8_t addr=printerAddress;
  size_t offset = 0;
  while (offset < len) {
    if(!streamDeviceValid(addr) || !usb.vendorWriteQueueReady(addr) || (streamUsbActive&&rawReplyFailed))return false;
    size_t capacity = 0;
    uint8_t *buf = acquirePrintSlot(&capacity, addr);
    if (!buf) {
      logUsbWriteQueue("Write slot unavailable; job aborted",addr);
      Serial.println("[USB] Таймаут ожидания свободного слота очереди записи — прерываем задание.");
      return false;
    }

    if(streamIsIpp && !ippSlotLogged){
      Serial.printf("[USB] IPP DMA slot=%u bytes\n",unsigned(capacity));ippSlotLogged=true;
    }
    size_t n = (len - offset) < capacity ? (len - offset) : capacity;
    memcpy(buf, data + offset, n);

    if (!usb.vendorWriteSubmit(buf, n, addr)) {
      Serial.println("[USB] Не удалось поставить чанк в очередь записи — прерываем задание.");
      usb.vendorWriteRelease(buf, addr);
      return false;
    }
    if(streamUsbActive)streamTail.submitted(n);
    offset += n;

    // submit() не ждёт завершения передачи, поэтому реальный сбой шины
    // (устройство ответило ошибкой уже ПОСЛЕ того как мы отправили
    // следующий чанк) виден только здесь — по росту счётчика ошибок
    // относительно последней известной нам базовой линии.
    EspUsbHostVendorWriteStats stats = usb.vendorWriteStats(addr);
    if (stats.errors > lastKnownWriteErrors) {
      Serial.printf("[USB] Обнаружена ошибка на шине (errors=%u) — прерываем задание.\n",
                    (unsigned)stats.errors);
      lastKnownWriteErrors = stats.errors;
      return false;
    }
  }
  return true;
}

// End one RAW job / LPR data file without inserting a ZLP after every
// internal TCP chunk. A final short packet already ends the transfer.
static bool finishStreamFile() {
  const uint8_t addr=streamUsbAddress;
  if(!streamUsbActive || !streamDeviceValid(addr) || rawReplyFailed)return false;
  const size_t mps=usb.vendorOutPacketSize(addr);
  const bool needed=streamTail.needsZlp(mps,streamAutoZlp);
  streamTail.reset();
  if(!needed)return true;
  size_t capacity=0;
  uint8_t* slot=acquirePrintSlot(&capacity,addr);
  if(!slot)return false;
  if(!usb.vendorWriteSubmit(slot,0,addr)){usb.vendorWriteRelease(slot,addr);return false;}
  Serial.println("[USB] Final stream ZLP queued");
  return true;
}

// Дожидается, пока ранее поставленные в очередь передачи реально
// завершатся на шине, и сверяет итоговый счётчик ошибок. Обязательно
// вызывать в конце КАЖДОГО задания печати (после того как клиент
// прислал все данные) — иначе можно посчитать задание успешным, пока
// хвост данных ещё физически летит по USB или вот-вот провалится.
bool flushPrinterQueue(uint32_t timeoutMs) {
  if (!printerReady) return false;
  const uint8_t addr=printerAddress;
  if(!addr || !streamDeviceValid(addr) || !usb.vendorWriteQueueReady(addr))return false;
  bool flushed = false;
  if(!streamUsbActive)flushed=usb.vendorWriteFlush(timeoutMs,addr);
  else if(streamWriteTimedOut)flushed=usb.vendorWriteFlush(1000,addr); // do not repeat a 30 s stall
  else {
    uint32_t lastProgress=millis(),lastRead=lastProgress;
    auto completed=usb.vendorWriteStats(addr).completed;
    while(streamDeviceValid(addr)) {
      if(usb.vendorWriteFlush(250,addr)){flushed=true;break;}
      const auto st=usb.vendorWriteStats(addr);
      const uint32_t now=millis();
      if(st.completed!=completed){completed=st.completed;lastProgress=now;}
      if(uint32_t(now-lastProgress)>=STREAM_USB_STALL_MS)break;
      if(uint32_t(now-lastProgress)>=1000 && uint32_t(now-lastRead)>=1000){lastRead=now;streamDrainReply(addr);}
    }
  }
  if(!streamDeviceValid(addr))return false;
  EspUsbHostVendorWriteStats stats = usb.vendorWriteStats(addr);
  bool hadNewErrors = stats.errors > lastKnownWriteErrors;
  lastKnownWriteErrors = stats.errors;
  if (!flushed) {
    logUsbWriteQueue("Flush timeout; pending USB data not cleared",addr);
    Serial.println("[USB] Таймаут ожидания завершения очереди записи в конце задания.");
  }
  if (hadNewErrors) {
    Serial.printf("[USB] По завершении задания в очереди обнаружены ошибки (errors=%u).\n",
                  (unsigned)stats.errors);
  }
  return flushed && !hadNewErrors && (!streamUsbActive||!rawReplyFailed);
}

// Можно ли сейчас принимать новое задание печати: принтер должен быть
// подключён, без известных проблем (бумага/замятие/статус не определён)
// и не занят печатью другого задания (по последнему PJL-опросу).
bool printerCanAcceptJob() {
  return printQueueIdle() && !printerHasIssue && !printerIsBusyPrinting && !mobileIpp.busy();
}

// ==================== PJL: опрос статуса принтера ====================
//
// ВНИМАНИЕ: формат ответа @PJL INFO STATUS проверен вживую на конкретно
// используемом при разработке PJL-принтере — реальные примеры: "CODE=0 DISPLAY=\"Non HP supplyin
// use\" ONLINE=TRUE" (норма), "CODE=41900 DISPLAY=\"Load paper\"",
// "CODE=40021 DISPLAY=\"Door open\"", "CODE=10023 DISPLAY=\"Printingdocument\"".
// Решение "можно ли принять новое задание" опирается ИСКЛЮЧИТЕЛЬНО на
// числовой CODE: 0/10001 — готов, 10003/10023 — рабочие состояния
// (см. pjlStatusIsReady; 10001 = "готов" на части HP, напр. CP2025).
const uint32_t PRINTER_STATUS_INTERVAL_MS = 5000; // тихий запрос USB EP0 раз в 5 секунд
uint32_t lastPrinterStatusCheckMs = 0;

// Часть принтеров (напр. HP CP2025) не имеет USB Product string
// (iProduct=0) — модель через дескрипторы узнать невозможно вообще. Но
// PJL-приборы отвечают на @PJL INFO ID строкой вида "HP Color LaserJet
// CP2025" — используем её как фолбэк имени модели. true — модель получена.
bool queryPrinterModelViaPjl() {
  if (!printerReady || printerProduct.length() > 0) return false;
  if (usb.vendorInEndpoint(printerAddress) == 0) return false;

  const char pjlQuery[] = "\x1b%-12345X@PJL INFO ID\r\n\x1b%-12345X";
  if (!usb.vendorWrite((const uint8_t *)pjlQuery, strlen(pjlQuery), printerAddress)) return false;

  uint8_t resp[256];
  size_t len = 0;
  // CP2025 (и ряд других HP) отвечает на INFO ID медленно, секунды —
  // ждём дольше, иначе ответ останется в буфере принтера и позже будет
  // прочитан опросом STATUS как «чужой» пакет.
  if (!usb.vendorReadSync(resp, sizeof(resp), &len, 3000, printerAddress) || len == 0) return false;

  // Ответ выглядит как "@PJL INFO ID\r\n\"HP Color LaserJet CP2025\"\r\n" —
  // берём содержимое первых кавычек.
  String response((const char *)resp, len);
  int q1 = response.indexOf('"');
  if (q1 < 0) return false;
  int q2 = response.indexOf('"', q1 + 1);
  if (q2 <= q1) return false;
  String clean;
  for (int i = q1 + 1; i < q2; i++) {
    const char c = response[i];
    clean += (c >= 32 && c < 127) ? c : '?';
  }
  clean.trim();
  if (clean.length() == 0) return false;
  printerProduct = clean;
  return true;
}

bool queryPrinterStatus(String &statusOut) {
  if (!printerReady) return false;

  if (usb.vendorInEndpoint(printerAddress) == 0) {
    Serial.println("[PJL] Пропускаю опрос: у интерфейса нет bulk IN эндпоинта.");
    return false;
  }

  const char pjlQuery[] = "\x1b%-12345X@PJL INFO STATUS\r\n\x1b%-12345X";
  bool wrote = usb.vendorWrite((const uint8_t *)pjlQuery, strlen(pjlQuery), printerAddress);
  if (!wrote) {
    Serial.println("[PJL] Ошибка vendorWrite при отправке запроса статуса.");
    return false;
  }

  uint8_t resp[512];
  size_t len = 0;
  bool ok = usb.vendorReadSync(resp, sizeof(resp), &len, 1000, printerAddress);
  if (!ok || len == 0) return false;

  statusOut = String((const char *)resp, len);
  return true;
}

// CP2025: 0/10001 — готов, 10003 — инициализация, 10023 — печать.
// Два последних кода не ошибки, но приём новых заданий ждёт готовности.
bool pjlStatusIsReady(long code) {
  return code == 0 || code == 10001 || code == 10003 || code == 10023;
}

// Достаёт числовое значение CODE=... из ответа @PJL INFO STATUS.
// Интерпретация значения — см. pjlStatusIsReady() выше.
// Возвращает -1, если CODE вообще не нашёлся (трактуем как "не определён").
long extractPjlStatusCode(const String &status) {
  int idx = status.indexOf("CODE=");
  if (idx < 0) return -1;
  idx += strlen("CODE=");
  int end = idx;
  while (end < (int)status.length() && isDigit(status[end])) end++;
  if (end == idx) return -1;
  return status.substring(idx, end).toInt();
}

// "Занят печатью" определяем по DISPLAY-тексту статуса — принтер
// склеивает слова без пробелов ("Printingdocument"), поэтому ищем
// именно "PRINTING" как подстроку, без пробела после неё. Используется
// только для более информативного лога/различения "занят" vs "ошибка" —
// на решение "можно ли принять задание" не влияет (там важен сам факт
// коды печати и инициализации также учитываются).
bool statusTextIndicatesBusy(const String &status) {
  String s = status;
  s.toUpperCase();
  return s.indexOf("PRINTING") >= 0;
}

// Вызывать периодически из loop(). Сам решает, не рано ли ещё опрашивать
// (см. PRINTER_STATUS_INTERVAL_MS), поэтому дёргать можно на каждой
// итерации без опасений. В лог пишет только при смене CODE — иначе при
// опросе раз в 2 секунды Serial захлёбывался бы повторами одного и
// того же значения.
// USB Printer Class 1.1 GET_PORT_STATUS: interface recipient, EP0 IN.
// No bulk OUT/PJL data is sent, so a status query is not a print job.
// Bit 3: NOT ERROR, bit 4: SELECTED, bit 5: PAPER EMPTY.
// Deferred to the Arduino loop rather than the USB callback.
void readPrinterDeviceId() {
  if(!deviceIdPending||!printerReady||mobileIpp.busy()||printerIsBusyPrinting)return;
  deviceIdPending=false; uint8_t addr=printerAddress;
  uint8_t raw[1024];size_t got=0;
  bool ok=usb.vendorControlTransfer(0xA1,0,0,uint16_t(activePrinterInterface)<<8,raw,sizeof(raw),&got,addr,1000);
  if(!printerReady||printerAddress!=addr)return;
  if(ok)printerDeviceId=String(printerdiscovery::deviceId(raw,got).c_str());
  supplyInterfaces.clear();
  uint32_t cfgGeneration=supplyGeneration;
  size_t cfgLen=0;
  if(usb.vendorControlTransfer(0x80,6,0x0200,0,raw,9,&cfgLen,addr,1000)&&cfgLen==9){
    uint16_t total=uint16_t(raw[2]|(raw[3]<<8));
    if(total>=9&&total<=sizeof(raw)&&usb.vendorControlTransfer(0x80,6,0x0200,0,raw,total,&cfgLen,addr,1000)&&cfgLen==total)
      supplyInterfaces=supplydiag::interfaces(raw,cfgLen);
  }
  if(printerReady&&printerAddress==addr&&supplyGeneration==cfgGeneration)supplyInterfacesGeneration=cfgGeneration;
  for(const auto& i:supplyInterfaces)Serial.printf("[USB] Interface %u alt=%u class=%02X/%02X/%02X OUT=%02X IN=%02X\n",i.number,i.alt,i.cls,i.sub,i.proto,i.out,i.in);
  Serial.printf("[USB] IEEE1284 Device ID: %s\n",printerDeviceId.c_str());
  {
    auto langs=printerdiscovery::languagesFromId(printerDeviceId.c_str());
    Serial.printf("[USB] Languages (declared): %s | PCL5: %s | PCL XL: %s | PS: %s\n",
                  langs.declared.empty() ? "unknown" : langs.declared.c_str(),
                  langs.pcl5Declaration(), langs.pclXL?"yes":"not declared", langs.postscript?"yes":"not declared");
  }
}

void checkPrinterStatusPeriodic() {
  if (!printerReady || mobileIpp.busy()) return;
  if (millis() - lastPrinterStatusCheckMs < PRINTER_STATUS_INTERVAL_MS) return;
  lastPrinterStatusCheckMs = millis();
  uint8_t raw = 0;
  size_t got = 0;
  const uint8_t addr = printerAddress;
  const bool ok = usb.vendorControlTransfer(0xA1, 0x01, 0, activePrinterInterface,
                                            &raw, 1, &got, addr, 500) && got == 1;
  if (!printerReady || printerAddress != addr) return;
  const int state = ok ? raw : -1;
  if (state != usbPortStatus || lastPrinterStatusRaw.length() == 0) {
    usbPortStatus = state;
    if (ok) {
      char msg[100];
      snprintf(msg, sizeof(msg), "USB GET_PORT_STATUS=0x%02X | selected=%u | no_error=%u | paper_empty=%u",
               unsigned(raw), unsigned(!!(raw & 0x10)), unsigned(!!(raw & 0x08)), unsigned(!!(raw & 0x20)));
      lastPrinterStatusRaw = msg;
    } else lastPrinterStatusRaw = "USB GET_PORT_STATUS unavailable (attached; status unknown)";
    Serial.println(lastPrinterStatusRaw);
  }
  // An unsupported control request is not a printer fault. Printing remains
  // available for devices which cannot report status over the class request.
  const bool issue = ok && ((raw & 0x38) != 0x18);
  bool changed = issue != printerHasIssue || printerIsBusyPrinting;
  printerHasIssue = issue;
  printerIsBusyPrinting = false; // physical printing activity is not in this status byte
  if (changed) recomputeIdleLedState();
}

// Optional, explicit PJL request; never run it periodically.
bool collectSupplyRaw(bool canon,const supplydiag::Interface* ews,std::string& raw,const std::string& req){
  if(!canon)return ews&&supplyUsb.query(printerAddress,*ews,raw,req);
  if(!usb.vendorInEndpoint(printerAddress))return false;
  uint8_t buf[512];uint32_t start=millis();
  while(millis()-start<6000&&raw.size()<16384){
    size_t n=0;
    if(!printerReady||!usb.vendorReadSync(buf,sizeof(buf),&n,raw.empty()?1000:300,printerAddress)||!n)break;
    raw.append((const char*)buf,n);
    if(supplydiag::complete(raw,true))break;
  }
  return !raw.empty();
}

// Manual read only; no background queries or PJL/print commands.
String supplyHtmlEscape(String t){t.replace("&","&amp;");t.replace("<","&lt;");t.replace(">","&gt;");return t;}
bool supplyCacheValid(){return printerReady&&supplyCacheGeneration==supplyGeneration;}
bool isCanonSupply(){
  String id=printerDeviceId;id.toUpperCase();return supplyVid==0x04a9&&id.indexOf("IVEC")>=0;
}
void logEwsReply(const char* kind,const std::string& req,const std::string& raw){
  Serial.printf("[Supplies] EWS request: %s (%u bytes); %s\n",kind,unsigned(req.size()),supplydiag::ewsSummary(raw).c_str());
  if(PRINTSERVER_DEBUG){
    Serial.printf("[Supplies] EWS head: %s\n",supplydiag::ewsSample(raw,false).c_str());
    Serial.printf("[Supplies] EWS tail: %s\n",supplydiag::ewsSample(raw,true).c_str());
  }
}
bool smartReadSupplies(){
  if(!printQueueIdle() || printerIsBusyPrinting || mobileIpp.busy() || currentLedState==LED_STATE_PRINTING)return false;
  smartLastPoll=millis();
  auto generation=supplyGeneration;bool canon=isCanonSupply();
  const auto* ep=supplyVid==0x03f0&&supplyInterfacesGeneration==generation?supplydiag::ews(supplyInterfaces):nullptr;
  if(supplyCacheGeneration!=generation)hpSupplyCache.clear();
  supplySnapshot={};supplyRaw.clear();supplyUpdated=0;supplyCacheGeneration=generation;
  if(!canon&&!ep)supplyResult="No compatible supplies interface detected / Интерфейс не найден";
  else{
    auto req=canon?std::string():supplydiag::hplipRequest(true);
    bool got=collectSupplyRaw(canon,ep,supplyRaw,req);
    if(!printerReady||generation!=supplyGeneration){supplyRaw.clear();return false;}
    if(got)supplySnapshot=canon?supplydiag::canon(supplyRaw):supplydiag::hp(supplyRaw);
    const char* hpKind="info_ssp.xml (HPLIP LF)";
    if(!canon&&!supplydiag::hpHasNumbers(supplySnapshot)){
      logEwsReply(hpKind,req,supplyRaw);
      // Older HP models may expose only the device-status endpoint.
      delay(100);
      if(!printerReady||generation!=supplyGeneration)return false;
      supplyRaw.clear();supplySnapshot={};req=supplydiag::hplipRequest();
      hpKind="info_device_status.xml (HPLIP LF fallback)";
      got=collectSupplyRaw(false,ep,supplyRaw,req);
      if(!printerReady||generation!=supplyGeneration){supplyRaw.clear();return false;}
      if(got)supplySnapshot=supplydiag::hp(supplyRaw);
    }
    supplyResult=supplySnapshot.levels.empty()?"No valid levels / Нет данных":supplySnapshot.partial?"Partial USB reply / Неполный ответ USB":"OK";
    if(canon?!supplySnapshot.levels.empty():supplydiag::hpHasNumbers(supplySnapshot))supplyUpdated=millis();
    Serial.printf("[Supplies] %s: %u bytes, %u levels\n",canon?"Canon IVEC":"HP EWS",unsigned(supplyRaw.size()),unsigned(supplySnapshot.levels.size()));
    if(!canon){
      logEwsReply(hpKind,req,supplyRaw);
      if(supplydiag::hpColorFieldsComplete(supplyRaw)){
        supplyResult="All CMYK fields received";
        if(supplySnapshot.partial)supplySnapshot.detail="All cartridge values received; XML trailer incomplete.";
      }
      hpSupplyCache.update(supplySnapshot,millis());
      supplySnapshot.levels=hpSupplyCache.levels();
      supplySnapshot.partial=supplySnapshot.partial||hpSupplyCache.stale();
      if(hpSupplyCache.stale()){
        if(supplyResult=="OK")supplyResult="Partial USB reply / Неполный ответ USB";
        if(PRINTSERVER_DEBUG)Serial.println("[Supplies] Stored older field(s); not fresh USB values");
      }
    }
  }

  return true;
}
void handleSupplyRefresh(){
  if(!requirePortalAuth())return;
  if(!smartReadSupplies()){configServer.send(409,"text/plain","Printer unavailable or print job active");return;}
  configServer.sendHeader("Location","/supplies");configServer.send(303);
}
smarthome::Status smartStatus(){
  smarthome::Status st;
  static uint32_t markerGeneration=UINT32_MAX;
  if(markerGeneration!=supplyGeneration){markerGeneration=supplyGeneration;smartMarkers.clear();}
  st.connected=printerReady;st.port=printerReady?usbPortStatus:-1;st.running=printerIsBusyPrinting || mobileIpp.busy() || currentLedState==LED_STATE_PRINTING;
  for(auto& m:smartMarkers)m.level=-2;
  if(supplyCacheValid()&&supplyUpdated&&uint32_t(millis()-supplyUpdated)<86400000UL){
    for(const auto& l:supplySnapshot.levels){
      auto it=std::find_if(smartMarkers.begin(),smartMarkers.end(),[&](const smarthome::Marker& m){return m.name==l.name;});
      if(it==smartMarkers.end()){
        smartMarkers.push_back({l.name,smarthome::color(l.name),"unknown",-2});
        it=smartMarkers.end()-1;
      }
      int level=l.percent>=0&&l.percent<=100?l.percent:-2;
      if(const auto* cached=hpSupplyCache.find(l.name)){if(supplyVid==0x03f0&&cached->percent.stale)level=-2;}
      it->level=level;
    }
  }
  st.markers=smartMarkers;return st;
}
smarthome::Status smartIppStatus(){auto st=smartStatus();if(!smartIpp)for(auto& m:st.markers)m.level=-2;return st;}
void smartLoad(){
  prefs.begin("smarthome",true);
  smartBle=prefs.getBool("ble",false);smartIpp=prefs.getBool("ipp",true);
  smartSeconds=constrain(prefs.getUInt("seconds",10),5u,60u);
  smartMinutes=prefs.getUInt("minutes",0);if(smartMinutes&&(smartMinutes<15||smartMinutes>120))smartMinutes=0;
  prefs.end();smartLastPoll=millis();
  mobileIpp.setTelemetry(smartIppStatus);
}
void smartTick(bool allowUsb){
  if(allowUsb&&smartMinutes&&printQueueIdle()&&!(printerIsBusyPrinting || mobileIpp.busy() || currentLedState==LED_STATE_PRINTING)&&usbPortStatus>=0&&(usbPortStatus&0x38)==0x18
     && uint32_t(millis()-smartLastPoll)>=smartMinutes*60000UL)smartReadSupplies();
  static uint32_t lastTick=0;
  if((smartBle||smartBeacon.active())&&(!allowUsb||uint32_t(millis()-lastTick)>=250)){
    lastTick=millis();smartBeacon.update(smartBle,smartSeconds,smartStatus());
  }
}
void handleSmartHome(){
  if(!requirePortalAuth())return;
  String page=R"SMART(<!doctype html><html><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title data-title-ru="Умный дом">Smart Home</title><style>body{font:16px system-ui;max-width:780px;margin:24px auto;padding:16px;background:#0f172a;color:#e2e8f0})SMART"; page+=PORTAL_BUTTON_CSS; page+=R"SMART(label{display:block;margin:16px 0}input{font:inherit}</style><nav class="menu-actions"><a class="menu-btn" href="/"><span data-ru="Панель">Dashboard</span></a> <a class="menu-btn" href="/supplies"><span data-ru="Расходные материалы">Supplies</span></a></nav><h2><span data-ru="Умный дом">Smart Home</span></h2><form method="post" action="/smart-home"><label><input type="checkbox" name="ipp" value="1" )SMART";
  if(smartIpp)page+="checked";
  page+="><span data-ru='Расходники через IPP'>IPP supplies</span></label><label><input type='checkbox' name='ble' value='1' ";
  if(smartBle)page+="checked";
  page+="><span data-ru='BTHome BLE (открытая рассылка)'>BTHome BLE (unencrypted broadcast)</span></label><label><span data-ru='Обновление BLE, сек (5–60)'>BLE refresh, seconds (5–60)</span> <input type='number' name='seconds' min='5' max='60' value='"+String(smartSeconds)+"'></label><label><span data-ru='Автоопрос USB, мин (0 — выкл.; 15–120)'>USB auto refresh, min (0 = off; 15–120)</span> <input type='number' name='minutes' min='0' max='120' value='"+String(smartMinutes)+"'></label><p><span data-ru='Автоопрос может разбудить принтер. IPP и BLE читают только кеш.'>Auto refresh may wake the printer. IPP and BLE only read cached values.</span></p><button class='menu-btn'><span data-ru='Сохранить'>Save</span></button></form>";
  portalFinishLocale(page,uiLanguage.c_str());
  configServer.send(200,"text/html; charset=utf-8",page);
}
void handleSmartSave(){
  if(!requirePortalAuth())return;
  if(!configServer.hasArg("seconds")||!configServer.hasArg("minutes")){configServer.send(400,"text/plain","Missing interval");return;}
  unsigned sec=configServer.arg("seconds").toInt(),min=configServer.arg("minutes").toInt();
  if(sec<5||sec>60||(min!=0&&(min<15||min>120))){configServer.send(400,"text/plain","Invalid interval");return;}
  smartIpp=configServer.hasArg("ipp");smartBle=configServer.hasArg("ble");
  smartSeconds=sec;smartMinutes=min;smartLastPoll=millis();
  prefs.begin("smarthome",false);prefs.putBool("ipp",smartIpp);prefs.putBool("ble",smartBle);
  prefs.putUInt("seconds",sec);prefs.putUInt("minutes",min);prefs.end();
  smartTick(false);
  configServer.sendHeader("Location","/smart-home");configServer.send(303);
}
void handleSupplyStatus(){
  if(!requirePortalAuth())return;
  String page="<!doctype html><html><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'><title data-title-ru='Расходные материалы'>Supplies</title><style>body{font:16px system-ui;max-width:780px;margin:24px auto;padding:12px;background:#0f172a;color:#e2e8f0}pre{white-space:pre-wrap;overflow-wrap:anywhere;background:#1e293b;padding:12px;border-radius:8px}progress{appearance:none;-webkit-appearance:none;width:160px;max-width:42vw;height:13px;border:1px solid #94a3b8;border-radius:4px;overflow:hidden;vertical-align:middle;background:#334155;--ink:#64748b}progress::-webkit-progress-bar{background:#334155}progress::-webkit-progress-value{background:var(--ink)}progress::-moz-progress-bar{background:var(--ink)}progress.k{--ink:#030712;border-color:#94a3b8;background:#94a3b8}progress.k::-webkit-progress-bar{background:#94a3b8}progress.c{--ink:#22d3ee}progress.m{--ink:#e879f9}progress.y{--ink:#facc15}progress.color{--ink:linear-gradient(90deg,#22d3ee,#e879f9,#facc15)}"; page+=PORTAL_BUTTON_CSS; page+="</style><nav class='menu-actions'><a class='menu-btn' href='/'><span data-ru='Панель'>Dashboard</span></a><a class='menu-btn' href='/airprint'>AirPrint / IPP</a></nav><h2><span data-ru='Расходные материалы'>Supplies</span></h2><form action='/supplies-refresh' method='POST'><button class='menu-btn'><span data-ru='Обновить'>Refresh</span></button></form><p><span data-ru='По умолчанию ручной опрос USB; автоопрос настраивается в «Умный дом». Может разбудить принтер.'>Manual USB read by default; auto refresh in Smart Home. May wake printer.</span></p>";
  page+="<p>"+portalStatusLabel(supplyCacheValid()?supplyResult:String("Not queried"))+"</p>";
  if(supplyCacheValid()){
    for(const auto& l:supplySnapshot.levels){
      page+=String("<p>")+portalCartridgeLabel(l.name)+": ";
      if(l.percent>=0)page+=String("<progress class='")+portalCartridgeColor(l.name)+"' max='100' value='"+l.percent+"'></progress> "+l.percent+"%";
      else page+="<span data-ru='Неизвестно'>Unknown</span>";
      if(l.pages>=0)page+=String(" &mdash; ~")+l.pages+" <span data-ru='стр.'>pages</span>";
      else if(supplySnapshot.source=="HP EWS XML"&&l.percent>=0)page+=" &mdash; <span data-ru='остаток страниц неизвестен'>page estimate unknown</span>";
      if(supplyVid==0x03f0){
        const auto* c=hpSupplyCache.find(l.name);
        if(c&&c->percent.stale)page+=String(" <span data-ru='(уровень из кэша, с: '>(cached level, s: </span>")+unsigned((millis()-c->percent.readAt)/1000)+")";
        if(c&&c->pages.stale)page+=String(" <span data-ru='(страницы из кэша, с: '>(cached pages, s: </span>")+unsigned((millis()-c->pages.readAt)/1000)+")";
      }
      page+="</p>";
    }
    if(!supplySnapshot.detail.empty())page+="<p>"+portalSupplyDetail(supplySnapshot.detail)+"</p>";
    if(!supplyRaw.empty())page+="<details><summary><span data-ru='Сырой ответ USB'>Raw USB reply</span></summary><pre>"+supplyHtmlEscape(String(supplyRaw.c_str()))+"</pre></details>";
  }
  page+="<h3><span data-ru='Интерфейсы USB'>USB interfaces</span></h3><pre>";
  if(printerReady&&supplyInterfacesGeneration==supplyGeneration)for(const auto& i:supplyInterfaces){char b[110];snprintf(b,sizeof(b),"IF %u alt %u class %02X/%02X/%02X OUT %02X (%u) IN %02X (%u)\n",i.number,i.alt,i.cls,i.sub,i.proto,i.out,i.outMps,i.in,i.inMps);page+=b;}
  page+="</pre><p><a class='menu-btn' href='/api/supplies'><span data-ru='JSON'>JSON</span></a></p>";
  portalFinishLocale(page,uiLanguage.c_str());
  configServer.send(200,"text/html; charset=utf-8",page);
}
void handleSupplyApi(){
  if(!requirePortalAuth())return;
  bool valid=supplyCacheValid();
  String j="{\"status\":\""+jsonEscape(valid?supplyResult:String("Not queried"))+"\",\"source\":\""+jsonEscape(valid?String(supplySnapshot.source.c_str()):String(""))+"\",\"levels\":[";
  bool first=true;
  if(valid)for(const auto& l:supplySnapshot.levels){
    if(!first)j+=",";first=false;
    j+=String("{\"name\":\"")+l.name+"\",\"percent\":"+(l.percent<0?String("null"):String(l.percent))+",\"pagesRemaining\":"+(l.pages<0?String("null"):String(l.pages));
    const auto* c=supplyVid==0x03f0?hpSupplyCache.find(l.name):nullptr;
    if(c){
      j+=String(",\"percentStale\":")+(c->percent.stale?"true":"false")+",\"pagesStale\":"+(c->pages.stale?"true":"false");
      j+=String(",\"percentAgeSeconds\":")+(c->percent.value<0?String("null"):String((millis()-c->percent.readAt)/1000));
      j+=String(",\"pagesAgeSeconds\":")+(c->pages.value<0?String("null"):String((millis()-c->pages.readAt)/1000));
    }
    j+="}";
  }
  j+=String("],\"partial\":")+(valid&&supplySnapshot.partial?"true":"false")+",\"raw\":\""+jsonEscape(valid?String(supplyRaw.c_str()):String(""))+"\"}";
  configServer.send(200,"application/json; charset=utf-8",j);
}


// One read-only query in the main loop, never inside SNMP response handling.
bool capabilityIdle(){
  return printQueueIdle() && !streamUsbActive && !mobileIpp.busy() &&
      !printerIsBusyPrinting && currentLedState!=LED_STATE_PRINTING &&
      usbPortStatus>=0 && (usbPortStatus&0x38)==0x18;
}
bool capabilityPjl(){
  return printerReady && printerdiscovery::languagesFromId(printerDeviceId.c_str()).pjl &&
      usb.vendorInEndpoint(printerAddress);
}
bool capabilityRead(int i){
  if(i<0||i>=7||!capabilityIdle()||!capabilityPjl())return false;
  const uint8_t addr=printerAddress;
  const uint32_t generation=supplyGeneration;
  if(pjlCapabilities.generation!=generation)pjlCapabilities.reset(generation);
  auto& r=pjlCapabilities.replies[i];r={};r.at=millis();
  std::string command="\x1b%-12345X@PJL INFO ";
  command+=pjlcap::categories[i];command+="\r\n\x1b%-12345X";
  const auto errors=usb.vendorWriteStats(addr).errors;
  bool sent=usb.vendorWrite((const uint8_t*)command.data(),command.size(),addr);
  if(sent && printerReady && printerAddress==addr && generation==supplyGeneration)
    sent=usb.vendorWriteFlush(1500,addr)&&usb.vendorWriteStats(addr).errors==errors;
  const uint32_t start=millis();uint32_t last=start;
  r.state=sent?"no reply":"OUT failed";
  uint8_t buf[512];std::string body;
  while(sent && printerReady && printerAddress==addr && generation==supplyGeneration &&
      uint32_t(millis()-start)<6500 && uint32_t(millis()-last)<(r.raw.empty()?4500u:1500u) &&
      r.raw.size()<8192){
    size_t n=0;
    bool ok=usb.vendorReadSync(buf,sizeof(buf),&n,r.raw.empty()?3000:1000,addr);
    if(!ok || n>sizeof(buf)){r.state=r.raw.empty()?"IN timeout":"partial";break;}
    if(n){
      size_t take=std::min(n,size_t(8192-r.raw.size()));
      r.raw.append((const char*)buf,take);last=millis();r.state="partial";
      if(pjlcap::body(r.raw,pjlcap::categories[i],body)){r.state="complete";break;}
    }else delay(15);
  }
  if(!printerReady || printerAddress!=addr || generation!=supplyGeneration){
    pjlCapabilities.reset(supplyGeneration);
    return false;
  }
  Serial.printf("[Capabilities] INFO %s: %u bytes, %s, %lu ms\n",pjlcap::categories[i],
      unsigned(r.raw.size()),r.state.c_str(),(unsigned long)(millis()-start));
  if(r.state=="complete" && (i==1||i==2||i==5)){
    pjlcap::Details d;
    pjlcap::parseConfig(pjlCapabilities.replies[1].raw,d);
    pjlcap::parseMemory(pjlCapabilities.replies[2].raw,d);
    pjlcap::parseVariables(pjlCapabilities.replies[5].raw,d);
    pjlCapabilities.details=std::move(d);++ippProfileRevision;
  }
  return r.state=="complete";
}
void capabilityTick(){
  const uint32_t now=millis(),generation=supplyGeneration;
  if(capabilityGeneration!=generation){
    capabilityGeneration=generation;capabilityAttachedAt=now;capabilityNext=0;
    capabilitySupplyAttempt=0;capabilityCountRequested=false;capabilitySupplyRequested=false;
    capabilityAutoBlocked=false;
    if(pjlCapabilities.generation!=generation)pjlCapabilities.reset(generation);
  }
  if(!capabilityAuto||!capabilityIdle()||uint32_t(now-capabilityAttachedAt)<5000 ||
     (capabilityLastJob && uint32_t(now-capabilityLastJob)<10000))return;
  if(capabilityPjl() && !capabilityAutoBlocked){
    // Each category at most once on attach; serve pending print connections
    // between commands. An unsuccessful read stops the automatic PJL sequence.
    if(capabilityNext<7){
      int i=capabilityNext++;
      if(pjlCapabilities.replies[i].state.empty()&&!capabilityRead(i))capabilityAutoBlocked=true;
      if(i==3)capabilityCountRequested=false;
      return;
    }
    const auto& count=pjlCapabilities.replies[3];
    if(!count.state.empty()&&uint32_t(now-count.at)<60000)capabilityCountRequested=false;
    if(capabilityCountRequested && (count.state.empty()||uint32_t(now-count.at)>=60000)){
      capabilityCountRequested=false;
      if(!capabilityRead(3))capabilityAutoBlocked=true;
      return;
    }
  }
  if(capabilitySupplyRequested && supplyCacheGeneration==generation && supplyUpdated &&
      uint32_t(now-supplyUpdated)<300000)capabilitySupplyRequested=false;
  // Existing compatible EWS/IVEC transport; do not query unsupported printers.
  if(capabilitySupplyRequested && (isCanonSupply() ||
      (supplyVid==0x03f0&&supplyInterfacesGeneration==generation&&supplydiag::ews(supplyInterfaces)))){
    if((!supplyUpdated||supplyCacheGeneration!=generation||uint32_t(now-supplyUpdated)>=300000) &&
        (!capabilitySupplyAttempt||uint32_t(now-capabilitySupplyAttempt)>=300000)){
      capabilitySupplyRequested=false;capabilitySupplyAttempt=now;smartReadSupplies();
    }
  }
}
void handleCapabilitySettings(){
  if(!requirePortalAuth())return;
  capabilityAuto=configServer.hasArg("auto");
  prefs.begin("capability",false);prefs.putBool("auto",capabilityAuto);prefs.end();
  if(capabilityAuto){capabilityAttachedAt=millis();capabilityNext=0;capabilityAutoBlocked=false;}
  configServer.sendHeader("Location","/capabilities");configServer.send(303);
}
void handleCapabilityRead(){
  if(!requirePortalAuth())return;
  int i=pjlcap::category(configServer.arg("category").c_str());
  if(i<0){configServer.send(400,"text/plain","Unknown INFO category");return;}
  if(!capabilityIdle()||!capabilityPjl()){configServer.send(409,"text/plain","Printer not ready / PJL not declared");return;}
  capabilityRead(i);
  configServer.sendHeader("Location","/capabilities?category="+String(pjlcap::categories[i]));configServer.send(303);
}
void handleCapabilityRaw(){
  if(!requirePortalAuth())return;
  int i=pjlcap::category(configServer.arg("category").c_str());
  if(i<0){configServer.send(400,"text/plain","Unknown INFO category");return;}
  if(!printerReady || pjlCapabilities.generation!=supplyGeneration ||
      pjlCapabilities.replies[i].state.empty()){
    configServer.send(404,"text/plain","Not queried for this device");return;
  }
  const auto& r=pjlCapabilities.replies[i];
  configServer.sendHeader("X-PJL-State",r.state.c_str());
  configServer.send(200,"application/octet-stream",String(r.raw.data(),r.raw.size()));
}
void handleCapabilities(){
  if(!requirePortalAuth())return;
  if(pjlCapabilities.generation!=supplyGeneration)pjlCapabilities.reset(supplyGeneration);
  String page=R"CAP(<!doctype html><html><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title data-title-ru="Возможности принтера">Printer capabilities</title><style>body{font:16px system-ui;max-width:780px;margin:24px auto;padding:12px;background:#0f172a;color:#e2e8f0})CAP"; page+=PORTAL_BUTTON_CSS; page+=R"CAP(form{display:inline-block;margin:4px}pre{white-space:pre-wrap;overflow-wrap:anywhere;background:#1e293b;padding:12px;border-radius:8px}td{padding:5px}</style><nav class="menu-actions"><a class="menu-btn" href="/"><span data-ru="Панель">Dashboard</span></a> <a class="menu-btn" href="/airprint">AirPrint / IPP</a> <a class="menu-btn" href="/supplies"><span data-ru="Расходные материалы">Supplies</span></a></nav><h2><span data-ru="Возможности принтера">Printer capabilities</span></h2><p><span data-ru="Опрос PJL может разбудить принтер. Для ручного опроса дождитесь окончания физической печати.">PJL queries may wake the printer. For manual queries wait for physical printing to finish.</span></p>)CAP";
  page+="<form action='/capabilities/settings' method='POST'><label><input type='checkbox' name='auto' ";
  if(capabilityAuto)page+="checked";
  page+="><span data-ru='Автоопрос при подключении и по SNMP'>Automatic attach and SNMP refresh</span></label> <button class='menu-btn'><span data-ru='Сохранить'>Save</span></button></form>";
  if(capabilityAutoBlocked)page+="<p><span data-ru='Автоопрос PJL остановлен после ошибки; доступен ручной опрос.'>PJL auto query stopped after a failure; manual queries remain available.</span></p>";
  page+="<p>"+supplyHtmlEscape(discoveredPrinterModel())+"</p><pre>"+supplyHtmlEscape(printerDeviceId)+"</pre>";
  page+="<p><span data-ru='Память по IEEE1284'>Memory from IEEE1284</span>: ";
  auto mem=pjlcap::memoryKiB(printerDeviceId.c_str());page+=mem?String(mem)+" KiB":String("<span data-ru='Неизвестно'>Unknown</span>");page+="</p>";
  const auto& d=pjlCapabilities.details;
  auto list=[&](const std::vector<std::string>& values){String out;for(const auto& v:values){if(out.length())out+=", ";out+=supplyHtmlEscape(String(v.c_str()));}return out;};
  if(d.installedBytes)page+="<p><span data-ru='Установленная память (PJL)'>Installed memory (PJL)</span>: "+String(d.installedBytes)+" B</p>";
  if(d.availableBytes)page+="<p><span data-ru='Память PJL TOTAL / LARGEST'>PJL memory TOTAL / LARGEST</span>: "+String(d.availableBytes)+" / "+String(d.largestBytes)+" B</p>";
  if(d.configKnown){
    page+="<p><span data-ru='Входные лотки'>Input trays</span>: ";
    for(const auto& t:d.inputs)page+=supplyHtmlEscape(String(t.name.c_str())+" "+t.kind.c_str())+"; ";
    page+="</p><p><span data-ru='Выходные лотки'>Output trays</span>: ";
    for(const auto& t:d.outputs)page+=supplyHtmlEscape(String(t.name.c_str())+" "+t.kind.c_str())+"; ";
    page+="</p><p><span data-ru='Форматы бумаги'>Paper sizes</span>: "+list(d.papers)+"</p>";
    page+="<p><span data-ru='Языки печати (PJL)'>PJL languages</span>: "+list(d.languages)+"</p>";
  }
  if(d.configKnown||d.variablesKnown)page+="<p><span data-ru='Дуплекс'>Duplex</span>: "+(d.duplex?portalLabel("Declared","Заявлен"):portalLabel("Not declared","Не заявлен"))+"</p>";
  if(d.defaultDpi){page+="<p><span data-ru='Разрешение'>Resolution</span>: "+String(d.defaultDpi)+" dpi; ";for(auto dpi:d.resolutions)page+=String(dpi)+" ";page+="</p>";}
  uint32_t count=0;bool countKnown=pjlcap::pageCount(pjlCapabilities.replies[3].raw,count);
  page+="<p><span data-ru='Счётчик страниц'>Page count</span>: ";
  page+=countKnown?String(count):String("<span data-ru='Неизвестно'>Unknown</span>");page+="</p><table>";
  for(unsigned i=0;i<7;++i){
    const char* cat=pjlcap::categories[i];
    page+="<tr><td><form action='/capabilities/read' method='POST'><button class='menu-btn' name='category' value='"+String(cat)+"'>INFO "+String(cat)+"</button></form></td><td>";
    const auto& r=pjlCapabilities.replies[i];
    if(r.state.empty())page+="<span data-ru='Не запрашивалось'>Not queried</span>";
    else {
      page+=(r.state=="complete"?portalLabel("Complete","Полный ответ"):r.state=="partial"?portalLabel("Partial","Неполный ответ"):r.state=="no reply"?portalLabel("No reply","Нет ответа"):r.state=="OUT failed"?portalLabel("OUT failed","Ошибка OUT"):portalLabel("IN timeout","Таймаут IN"));
      page+=" ("+String(r.raw.size())+" B) ";
      page+="<a class='menu-btn' href='/capabilities?category="+String(cat)+"'><span data-ru='Ответ'>Reply</span></a> ";
      page+="<a class='menu-btn' href='/api/capabilities?category="+String(cat)+"'>RAW</a>";
    }
    page+="</td></tr>";
  }
  page+="</table>";
  int selected=pjlcap::category(configServer.arg("category").c_str());
  if(selected>=0 && !pjlCapabilities.replies[selected].state.empty()){
    const auto& r=pjlCapabilities.replies[selected];
    page+="<h3>INFO "+String(pjlcap::categories[selected])+"</h3><pre>";
    String raw;for(char c:r.raw){if(c=='\f')raw+="[FF]";else if(c==27)raw+="[ESC]";else if((uint8_t)c>=32||c=='\n'||c=='\r'||c=='\t')raw+=c;}
    page+=supplyHtmlEscape(raw)+"</pre>";
  }
  portalFinishLocale(page,uiLanguage.c_str());
  configServer.send(200,"text/html; charset=utf-8",page);
}

void handleManualPjlStatus() {
  if (!requirePortalAuth()) return;
  if (!printerReady || mobileIpp.busy() || printerIsBusyPrinting) {
    configServer.send(409, "text/plain", "Printer unavailable or print job active"); return;
  }
  if (printerProduct.length() == 0) queryPrinterModelViaPjl();
  String response;
  if (!queryPrinterStatus(response)) {
    configServer.send(503, "text/plain", "PJL response unavailable"); return;
  }
  configServer.send(200, "text/plain; charset=utf-8", response);
}

// ==================== WiFi (штатное подключение) ====================

// Пытается подключиться сохранёнными данными. true = успех.
bool connectWiFi() {
  if (savedSsid.length() == 0) {
    Serial.println("[WiFi] Сохранённых настроек нет.");
    return false;
  }

  Serial.printf("[WiFi] Подключение к \"%s\" ...\n", savedSsid.c_str());
  setLedState(LED_STATE_WIFI_CONNECTING);
  WiFi.disconnect(true); // сбрасываем любое предыдущее состояние (в т.ч. EAP), прежде чем настраивать заново
  WiFi.mode(WIFI_STA);
  // В режиме клиента включаем энергосбережение Wi-Fi: это снижает
  // энергопотребление и в этой конфигурации не мешает сетевой печати.
  // Режим точки доступа настраивается отдельно и этой настройкой не затрагивается.
  WiFi.setSleep(true);
  delay(100); // без паузы radio ещё не готово, macAddress() вернёт нули
  Serial.printf("[WiFi] MAC-адрес платы: %s\n", WiFi.macAddress().c_str());

  if (savedIsEnterprise) {
    // WPA2-Enterprise (PEAP/TTLS + MSCHAPv2) — тот же механизм, что и у
    // корпоративных/университетских сетей вроде eduroam. Пароль от точки
    // доступа тут не нужен, WiFi.begin() вызывается без него — вся
    // аутентификация идёт через отдельно настроенный EAP-клиент.
    String identity = savedEapIdentity.length() > 0 ? savedEapIdentity : savedEapUsername;
    esp_eap_client_set_identity((const uint8_t *)identity.c_str(), identity.length());
    esp_eap_client_set_username((const uint8_t *)savedEapUsername.c_str(), savedEapUsername.length());
    esp_eap_client_set_password((const uint8_t *)savedPassword.c_str(), savedPassword.length());
    esp_err_t entErr = esp_wifi_sta_enterprise_enable();
    if (entErr != ESP_OK) {
      Serial.printf("[WiFi] esp_wifi_sta_enterprise_enable() вернул ошибку: %s\n", esp_err_to_name(entErr));
    }
    WiFi.begin(savedSsid.c_str());
  } else {
    // Обычная домашняя сеть WPA2-Personal — на случай, если до этого
    // подключались к Enterprise-сети, явно выключаем EAP-клиент, иначе
    // его состояние может помешать обычной PSK-аутентификации.
    esp_wifi_sta_enterprise_disable();
    WiFi.begin(savedSsid.c_str(), savedPassword.c_str());
  }

  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
    Serial.print(".");
    checkResetButton(); // также обновляет LED
    if (millis() - start > WIFI_CONNECT_TIMEOUT_MS) {
      Serial.println("\n[WiFi] Таймаут подключения.");
      return false;
    }
  }

  Serial.println();
  Serial.printf("[WiFi] Подключено. IP: %s\n", WiFi.localIP().toString().c_str());

  MDNS.end();
  if (MDNS.begin(MDNS_HOSTNAME)) {
    MDNS.addService("jetdirect", "tcp", RAW_PORT);
    MDNS.addService("printer", "tcp", LPR_PORT);
    mobileIpp.advertise(MDNS_HOSTNAME);
    Serial.printf("[mDNS] Доступно как %s.local\n", MDNS_HOSTNAME);
  } else {
    Serial.println("[mDNS] Не удалось запустить mDNS (не критично).");
  }

  ensurePortalRunning();
  setupSsdp();
  discoveryUdp.stop();
  Serial.printf("[SNMP] UDP 161 listen: %s\n",discoveryUdp.begin(161)?"OK":"FAILED");

  recomputeIdleLedState();
  return true;
}

// ==================== ВСПОМОГАТЕЛЬНЫЕ ФУНКЦИИ ЧТЕНИЯ (RAW/LPR) ====================

bool readExact(WiFiClient &client, uint8_t *buf, size_t len, uint32_t timeoutMs) {
  size_t got = 0;
  uint32_t start = millis();
  while (got < len) {
    if (!client.connected() && client.available() == 0) return false;
    int avail = client.available();
    if (avail > 0) {
      int toRead = (size_t)avail > (len - got) ? (int)(len - got) : avail;
      int n = client.read(buf + got, toRead);
      if (n > 0) {
        got += n;
        start = millis();
        continue;
      }
    }
    if (millis() - start > timeoutMs) return false;
    delay(1);
  }
  return true;
}

int readLine(WiFiClient &client, char *buf, size_t maxLen, uint32_t timeoutMs) {
  size_t pos = 0;
  uint32_t start = millis();
  while (true) {
    if (!client.connected() && client.available() == 0) return -1;
    int avail = client.available();
    if (avail > 0) {
      int c = client.read();
      if (c < 0) continue;
      if (c == '\n') {
        buf[pos] = '\0';
        return (int)pos;
      }
      if (pos < maxLen - 1) {
        buf[pos++] = (char)c;
      }
      start = millis();
    } else {
      if (millis() - start > timeoutMs) return -1;
      delay(1);
    }
  }
}

void sendAck(WiFiClient &client) {
  uint8_t zero = 0x00;
  client.write(&zero, 1);
}

bool mobileWrite(const uint8_t *data, size_t len) {
  // A failed submission may have reached USB in part. Never send more
  // raster/trailer bytes after that failure and never replay the prefix.
  if(mobileUsbFailed || mobileFlushDone || !streamIsIpp || !streamUsbActive)return false;
  if(!sendToPrinter(data,len)){mobileUsbFailed=true;return false;}
  return true;
}
bool mobileReady() { return printerReady && (mobileIpp.busy() || printQueueIdle()) && !printerHasIssue && !printerIsBusyPrinting; }
bool mobileFlush() {
  // MobilePrint may call flush again on its error/abort path.
  // Cache the result so that neither a ZLP nor a long wait is repeated.
  if(mobileFlushDone)return mobileFlushResult;
  if(!streamIsIpp || !streamUsbActive)return false;
  if(!mobileUsbFailed && !finishStreamFile())mobileUsbFailed=true;
  const bool drained=flushPrinterQueue(10000);
  mobileFlushDone=true;mobileFlushResult=drained && !mobileUsbFailed;
  return mobileFlushResult;
}
void mobileActivity(bool active) {
  if(active) {
    mobileUsbFailed=false;mobileFlushDone=false;mobileFlushResult=false;ippSlotLogged=false;
    beginUsbStream(nullptr,true);
    logUsbWriteQueue("IPP start",streamUsbAddress);
    setLedState(LED_STATE_PRINTING);
  } else {
    if(streamUsbActive && streamIsIpp) {
      if(streamDeviceValid(streamUsbAddress))logUsbWriteQueue("IPP end",streamUsbAddress);
      Serial.printf("[IPP] Bulk IN total: %u bytes\n",unsigned(streamReplyBytes));
      endUsbStream();
    }
    recomputeIdleLedState();
  }
}

// ==================== RAW / JetDirect (порт 9100) ====================

void handleRawClient(WiFiClient &client) {
  Serial.printf("[RAW] Клиент подключился: %s\n", client.remoteIP().toString().c_str());
  setLedState(LED_STATE_PRINTING);smartTick(false);

  beginUsbStream(&client);
  logUsbWriteQueue("RAW start",streamUsbAddress);
  uint32_t jobBytes = 0;
  bool jobOk = true;
  uint32_t lastDataMs = millis(),lastReplyTry=lastDataMs;

  while (client.connected() || client.available() > 0) {
    if(!streamDeviceValid(streamUsbAddress)){jobOk=false;break;}
    int avail = client.available();
    if (avail > 0) {
      int toRead = avail > (int)CHUNK_SIZE ? (int)CHUNK_SIZE : avail;
      int n = client.read(chunkBuffer, toRead);
      if (n > 0) {
        lastDataMs = millis();
        jobBytes += n;
        if (!sendToPrinter(chunkBuffer, n)) {
          jobOk = false;
          Serial.println("[USB] Ошибка записи в принтер, прерываем job.");
          break;
        }
        lastDataMs=millis(); // USB backpressure is not TCP idle
      }
    } else {
      const uint32_t now=millis();
      if(jobBytes && uint32_t(now-lastDataMs)>=250 && uint32_t(now-lastReplyTry)>=1000) {
        lastReplyTry=now;
        if(streamDrainReply(streamUsbAddress))lastDataMs=millis();
        if(rawReplyFailed){jobOk=false;break;}
      }
      if (millis() - lastDataMs > 15000) {
        jobOk = false;
        Serial.println("[RAW] Таймаут простоя соединения, закрываем.");
        break;
      }
      delay(2);
    }
    updateLed();
  }

  if(jobOk && jobBytes && !finishStreamFile())jobOk=false;

  // Ждём реального завершения всех уже отправленных в очередь передач
  // и сверяем итоговый статус ошибок — до этого момента "jobBytes"
  // отражает только то, что мы прочитали из TCP, а не то, что точно
  // без ошибок доехало до принтера по USB.
  bool flushOk = flushPrinterQueue(10000);
  if(streamDeviceValid(streamUsbAddress))logUsbWriteQueue("RAW end",streamUsbAddress);
  Serial.printf("[RAW] Bulk IN total: %u bytes\n",unsigned(streamReplyBytes));
  endUsbStream();
  client.stop();
  Serial.printf("[RAW] Клиент отключился. Job: %u байт. %s\n", jobBytes,
                (jobOk && flushOk) ? "Очередь USB подтвердила успешную отправку." :
                          "Задание не подтверждено: ошибка передачи или таймаут.");
  recomputeIdleLedState();
}

// ==================== LPR / LPD, RFC 1179 (порт 515) ====================

// RFC 1179: zero is success; nonzero rejects the current operation.
static void sendLprNack(WiFiClient &client) {
  uint8_t error = 1;
  client.write(&error, 1);
}

void lprHandleReceiveJob(WiFiClient &client) {
  char lineBuf[256];
  if (readLine(client, lineBuf, sizeof(lineBuf), IO_TIMEOUT_MS) <= 0 ||
      !printerCanAcceptJob()) {
    sendLprNack(client);
    return;
  }
  Serial.printf("[LPR] Очередь: \"%s\".\n", lineBuf);
  sendAck(client);
  uint32_t jobBytes = 0;
  bool jobOk = true;
  bool usbPending = false;
  logUsbWriteQueue("LPR start",printerAddress);
  while (client.connected() || client.available() > 0) {
    uint8_t subcmd = 0;
    if (!readExact(client, &subcmd, 1, IO_TIMEOUT_MS)) {
      if (client.connected()) jobOk = false;
      break;
    }
    if (subcmd == 0x01) {
      // Already submitted USB bytes cannot be recalled.
      jobOk = false;
      break;
    }
    if (subcmd != 0x02 && subcmd != 0x03) {
      sendLprNack(client);
      jobOk = false;
      break;
    }
    if (readLine(client, lineBuf, sizeof(lineBuf), IO_TIMEOUT_MS) < 0) {
      sendLprNack(client);
      jobOk = false;
      break;
    }
    // Parse the decimal size without signed overflow. Preserve the existing
    // Windows streaming fallback for zero or implausibly large data sizes.
    const char *p = lineBuf;
    const uint32_t limit = 200UL * 1024 * 1024;
    uint32_t size = 0;
    bool digits = (*p >= '0' && *p <= '9');
    bool oversized = false;
    while (*p >= '0' && *p <= '9') {
      uint32_t d = uint32_t(*p++ - '0');
      if (size > (limit - d) / 10) oversized = true;
      if (!oversized) size = size * 10 + d;
    }
    if (!digits || *p != ' ' || !p[1] ||
        (subcmd == 0x02 && (oversized || size == 0))) {
      sendLprNack(client);
      jobOk = false;
      break;
    }
    const bool control = subcmd == 0x02;
    const bool streaming = !control && (oversized || size == 0);
    if (!control && !printerReady) {
      sendLprNack(client);
      jobOk = false;
      break;
    }
    sendAck(client); // header accepted, not a completion confirmation
    if (!control) {streamTail.reset();setLedState(LED_STATE_PRINTING);smartTick(false);}
    uint32_t remaining = size;
    uint32_t lastDataMs = millis();
    while (streaming || remaining > 0) {
      int avail = client.available();
      if (avail > 0) {
        size_t nWant = (size_t)avail;
        if (nWant > CHUNK_SIZE) nWant = CHUNK_SIZE;
        if (!streaming && nWant > remaining) nWant = remaining;
        int n = client.read(chunkBuffer, nWant);
        if (n > 0) {
          lastDataMs = millis();
          if (!streaming) remaining -= (uint32_t)n;
          if (!control) {
            jobBytes += (uint32_t)n;
            usbPending = true; // even a failed submit may have sent a prefix
            if (!sendToPrinter(chunkBuffer, (size_t)n)) {
              jobOk = false;
              break;
            }
            lastDataMs = millis(); // USB backpressure is not TCP idle
          }
        }
      } else if (!client.connected()) {
        if (!streaming) jobOk = false;
        break;
      }
      if (millis() - lastDataMs > IO_TIMEOUT_MS) {
        jobOk = false;
        break;
      }
      updateLed();
      delay(1);
    }
    if (!streaming && jobOk) {
      uint8_t term = 0xff;
      if (!readExact(client, &term, 1, IO_TIMEOUT_MS) || term != 0) jobOk = false;
    }
    // Wait for USB completion BEFORE acknowledging the data file.
    // Always drain an attempted transfer, including on failure.
    if (usbPending) {
      if(jobOk && !finishStreamFile())jobOk=false;
      bool flushed = flushPrinterQueue(10000);
      usbPending = false;
      jobOk = jobOk && flushed;
    }
    if (!jobOk) {
      sendLprNack(client);
      break;
    }
    if (streaming) {
      // No unambiguous file terminator in the legacy Windows fallback.
      // Never send a final success ACK for this non-framed mode.
      Serial.println("[LPR] Потоковый режим: USB завершён, финальный ACK не отправлен.");
      break;
    }
    sendAck(client);
  }
  if (usbPending) {
    bool flushed = flushPrinterQueue(10000);
    jobOk = jobOk && flushed;
  }
  if(printerReady)logUsbWriteQueue("LPR end",printerAddress);
  Serial.printf("[LPR] Job: %u байт. %s\n", jobBytes,
                jobOk ? "USB-передача без обнаруженных ошибок." : "Задание не подтверждено (ошибка/обрыв/таймаут).");
}

void handleLprClient(WiFiClient &client) {
  Serial.printf("[LPR] Клиент подключился: %s\n", client.remoteIP().toString().c_str());

  uint8_t cmd = 0;
  if (!readExact(client, &cmd, 1, IO_TIMEOUT_MS)) {
    Serial.println("[LPR] Таймаут при чтении команды.");
    client.stop();
    return;
  }

  if (cmd == 0x02) {
    beginUsbStream(nullptr);
    lprHandleReceiveJob(client);
    endUsbStream();
  } else {
    Serial.printf("[LPR] Команда 0x%02X не поддерживается, закрываем соединение.\n", cmd);
  }

  client.stop();
  Serial.println("[LPR] Соединение закрыто.");
  recomputeIdleLedState();
}

// ==================== SETUP / LOOP ====================

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n\n=== ESP32 Print Server (WiFi -> USB) ===");
#ifdef USE_LEGACY_EAP_TLS
  Serial.printf("[WiFi] Legacy EAP TLS build: %s\n", ChulaWiFiClass::tlsInfo());
#endif

  pixel.begin();
  pixel.setBrightness(RGB_BRIGHTNESS);
  pixel.show(); // выключен по умолчанию

#if ENABLE_OLED_DISPLAY
  initOled();
#endif

  setupResetButton();

  usb.onDeviceConnected(onUsbDeviceConnected);
  usb.onDeviceDisconnected(onUsbDeviceDisconnected);

  if (!usb.begin()) {
    Serial.printf("[USB] usb.begin() failed: %s\n", usb.lastErrorName());
  } else {
    Serial.println("[USB] USB Host запущен, ждём подключения принтера...");
  }

  smartLoad();
  prefs.begin("capability",true);capabilityAuto=prefs.getBool("auto",true);prefs.end();
  prefs.begin("mobileprint", true);
  airprintEnabled = prefs.getBool("air", true);
  mobileProfile = prefs.getString("profile", "auto");
  mobileDuplex = prefs.getString("duplex", "auto"); mobileLanguage=prefs.getString("language","auto"); prefs.end();
  refreshMobilePrintProfile();
  loadWifiCredentials();
  loadUiLanguage(); // читаем сохранённый язык интерфейса (по умолчанию — русский)
  loadPortalPassword(); // читаем сохранённый пароль портала (по умолчанию — пусто, защита выключена)
  deviceUuid = loadOrCreateDeviceUuid(); // нужен и для UPnP UDN, и ни от чего сетевого не зависит

  // ВАЖНО: WiFi.mode() должен быть вызван хотя бы раз, прежде чем
  // WiFiServer::begin() сможет создать слушающий сокет — иначе
  // внутренний сетевой стек (lwIP/FreeRTOS-очереди, на которых он
  // держится) ещё не инициализирован, и begin() падает с
  // "assert failed: xQueueSemaphoreTake" прямо на старте. Включаем
  // сразу оба режима (AP+STA) — это не мешает дальнейшей логике
  // (connectWiFi() и startConfigPortal() ниже переключают режим
  // повторно под свои нужды), зато гарантирует, что стек уже жив
  // к моменту запуска серверов печати.
  WiFi.mode(WIFI_AP_STA);

  // Поднимаем серверы печати ДО попытки подключения к домашнему WiFi —
  // так печать через Raw/LPR работает и в собственной точке доступа
  // платы (192.168.4.1), даже если домашняя сеть ещё не настроена
  // (или недоступна) и startConfigPortal() ниже уйдёт в свой
  // блокирующий цикл на неопределённое время.
  rawServer.begin();
  rawServer.setNoDelay(true);
  Serial.printf("[TCP] RAW print server слушает порт %u\n", RAW_PORT);

  lprServer.begin();
  lprServer.setNoDelay(true);
  Serial.printf("[TCP] LPR/LPD print server слушает порт %u\n", LPR_PORT);

  mobileIpp.begin();
  bool connected = connectWiFi();
  if (!connected) {
    // Блокирующий вызов — вернётся только через ESP.restart()
    // после успешного сохранения новых настроек. Печать при этом уже
    // работает через собственную точку доступа — см. servePrintClients()
    // внутри цикла startConfigPortal().
    startConfigPortal();
  }
}

// Общий приём и обработка клиентов RAW/LPR — вызывается и из обычного
// loop() (когда подключены к домашней сети), и из блокирующего цикла
// startConfigPortal() (когда WiFi ещё не настроен и плата сидит в
// собственной точке доступа 192.168.4.1). Так печать работает в любом
// режиме — не только после успешного подключения к чужой сети.
void servePrintClients() {
  WiFiClient rawClient = rawServer.available();
  if (rawClient) {
    if (printerCanAcceptJob()) {
      handleRawClient(rawClient);
    } else {
      Serial.println("[RAW] Принтер не готов принять задание (ошибка/занят/не подключён) — отклоняю соединение.");
      rawClient.stop();
    }
  }

  WiFiClient lprClient = lprServer.available();
  if (lprClient) {
    if (printerCanAcceptJob()) {
      handleLprClient(lprClient);
    } else {
      Serial.println("[LPR] Принтер не готов принять задание (ошибка/занят/не подключён) — отклоняю соединение.");
      lprClient.stop();
    }
  }
}

void loop() {
  checkResetButton(); // также обновляет LED каждую итерацию

  if (WiFi.status() != WL_CONNECTED) {
    mobileIpp.abort();
    Serial.println("[WiFi] Соединение потеряно, переподключаемся...");
    if (!connectWiFi()) {
      startConfigPortal(); // не вернётся, кроме как через reboot
    }
  }

  configServer.handleClient(); // портал теперь работает постоянно, не только в AP-режиме
  loopSsdp();                  // SSDP: отвечает на M-SEARCH, периодически шлёт ssdp:alive

  readPrinterDeviceId();
  checkPrinterStatusPeriodic(); // USB class GET_PORT_STATUS, не PJL

  refreshMobilePrintProfile();
  mobileIpp.poll();
    smartTick();
  pollPrinterDiscovery();
  servePrintClients();
  capabilityTick();

#if ENABLE_OLED_DISPLAY
  updateOledIp(WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : WiFi.softAPIP().toString());
#endif

  delay(mobileIpp.busy()?1:5);
}
