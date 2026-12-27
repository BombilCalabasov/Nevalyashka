Libs ib project:

I2C adresses:
* WM8978 (audiocodec): 0x1A
* OLED SH1106 (1,3" OLED 128x64): 0x3C
* MPU-9250 (гироскоп/компас): 0x68 (или 0x69)
* AK8963 (maghnitometer): 0x0C

Copyrights
* [LilyGO/TTGO-TAudio](https://github.com/LilyGO/TTGO-TAudio)
* [CelliesProjects/wm8978-esp32](https://github.com/CelliesProjects/wm8978-esp32)
* [ESP32-audioI2S](https://github.com/schreibfaul1/ESP32-audioI2S)

Логика работы:
```mermaid 
stateDiagram-v2
    [*] --> MainMenu: Старт устройства

    state "Глобальные действия (работают везде)" as Global {
        [*] --> LedToggle: [<] Долгое -> Вкл/Выкл RGB-ленту
    }

    MainMenu --> Radio_Play: [*] на "Интернет-радио"
    MainMenu --> BT_Play: [*] на "BT-динамик"
    MainMenu --> SD_Play: [*] на "SD-плеер"

    state "Режим: Интернет-радио" as Radio {
        Radio_Play --> Radio_Settings: [>] Долгое
        Radio_Settings --> Wifi_Setup: [*] на "Настройка Wi-Fi"
        Wifi_Setup --> Radio_Settings: [*] Готово / Назад
        Radio_Settings --> Radio_Play: [*] Назад
    }

    state "Режим: BT-динамик" as BT {
        BT_Play --> BT_Settings: [>] Долгое
        BT_Settings --> BT_Pairing: [*] на "Пэринг нового устройства"
        BT_Pairing --> BT_Play: Успешное сопряжение / [*]
        BT_Settings --> BT_Play: [*] Назад
    }

    state "Режим: SD-плеер" as SD {
        SD_Play --> SD_Settings: [>] Долгое
        SD_Settings --> SD_Play: [*] Назад
    }

    Radio --> MainMenu: [*] Долгое
    BT --> MainMenu: [*] Долгое
    SD --> MainMenu: [*] Долгое
