/*
* Конфигурация TTGO T-Audio
*/
// пины I2C от TTGO T-Audio (обычно 19 и 18 или 21 и 22)
#define PCB_VERSION 16      // Использована версия платы 1.6
// Конфигурация разъема I2C для подключения дисплея
// она же используется для WM8978
#define I2C_SDA 19
#define I2C_SCL 18
// подключение WM8978 по I2S
#define I2S_BCK 33
#define I2S_WS 25
#define I2S_DOUT 26     // Выход звука на кодек
#define I2S_DIN 27      // Вход с микрофона
#define I2S_MCLK 0
// Кнопки на корпусе 
#define BUTTON1 34      // Кнопка [<]
#define BUTTON2 36      // Кнопка [>]
#define BUTTON3 39      // Кнопка [*]
// Конфигурация SPI для microSD
#define SPI_CS  13
#define SPI_MOSI 15
#define SPI_MISO 2
#define SPI_SCK 14
// Подключение адресной ленты
#define LED_PIN 22      // Пин для подключения адресной ленты
#define NUM_LEDS 19     // Число адресных светодиодов на плате