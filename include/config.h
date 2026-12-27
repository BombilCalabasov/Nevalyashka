/*
* Конфигурация TTGO T-Audio
*/

// Отладочный вывод через Serial (i2cScan, события кнопок и т.п.).
// Можно переопределить из platformio.ini: -DDEBUG=0
#ifndef DEBUG
#define DEBUG 1
#endif

// Единый макрос отладки для всех модулей: при DEBUG == 0 - пустая операция.
#if DEBUG == 1
#define DBG(...) Serial.printf(__VA_ARGS__)
#else
#define DBG(...) do {} while (0)
#endif

// Пин индикаторного светодиода: одиночный светодиод на плате подключён
// параллельно адресной ленте, т.е. к тому же пину LED_PIN (IO22).
#define STATUS_LED_PIN LED_PIN

// пины I2C от TTGO T-Audio (обычно 19 и 18 или 21 и 22)
#define PCB_VERSION 16      // Использована версия платы 1.6
// Внутренняя шина I2C платы v1.6: аудиокодек WM8978 и IMU MPU-9250.
#define I2C_SDA 19
#define I2C_SCL 18
// Вторая шина I2C (разъём JP2, выводы 11/12): внешний дисплей SH1106.
// На схеме: SCL/IO5 (вывод 11), SDA/IO23 (вывод 12).
#define DISPLAY_I2C_SDA 23
#define DISPLAY_I2C_SCL 5
// подключение WM8978 по I2S
#define I2S_BCK 33
#define I2S_WS 25
#define I2S_DOUT 26     // Выход звука на кодек
#define I2S_DIN 27      // Вход с микрофона
#define I2S_MCLK 0
// Кнопки на корпусе 
#define BUTTON1 34      // Кнопка [>]
#define BUTTON2 36      // Кнопка [<]
#define BUTTON3 39      // Кнопка [*]
// Конфигурация SPI для microSD
#define SPI_CS  13
#define SPI_MOSI 15
#define SPI_MISO 2
#define SPI_SCK 14
// Подключение адресной ленты
#define LED_PIN 22      // Пин для подключения адресной ленты; 
                        // к нему же подключен одиночный светодиод на плате
#define NUM_LEDS 19     // Число адресных светодиодов на плате
// Пин проверки заряда батареи (GPIO 35, канал ADC1_CH7 модуля ESP32-WROVER)
#define BAT_CHK_PIN 35 // На этот пин подключен вывод делителя напряжения с батареи
// Пин определения внешнего питания (GPIO 32): высокий уровень - питание от USB.
// См. docs/PowerSystem_summary.md. Доработка платы (пайка делителя от ME6211)
// ещё не выполнена - см. п.1 укрупнённого плана в docs/SSDP.md.
#define USB_DETECT_PIN 32

// Распределение задач по ядрам ESP32:
//   CORE_SERVICE - все служебные задачи: питание, кнопки, дисплей, blink,
//                  loopTask, а также системные задачи WiFi/BT (ядро 0);
//   CORE_AUDIO   - аудио-тракт (будущие задачи воспроизведения), чтобы
//                  звук не прерывался служебной активностью.
#define CORE_SERVICE 0
#define CORE_AUDIO   1
// Энкодер не используется: ENCODER_B (IO22) конфликтует с LED_PIN (IO22)
// по схеме TTGO-TAudio v1.6. Дефайны удалены (см. Release_plan.md, журнал решений).
