```mermaid
stateDiagram-v2
    direction TB

    %% ================= СТАРТ И ПРОВЕРКА РЕЖИМА =================
    [*] --> BootCheck: Включение / Выход из Sleep
    state BootCheck <<choice>>
    BootCheck --> WorkingModeSelect: WorkingMode == 0
    BootCheck --> Mode_1_Radio: WorkingMode == 1
    BootCheck --> Mode_2_BT: WorkingMode == 2
    BootCheck --> Mode_3_SD: WorkingMode == 3
    BootCheck --> Mode_4_BabySitter: WorkingMode == 4

    %% ================= ГЛАВНОЕ МЕНЮ И НАСТРОЙКИ =================
    state "WorkingModeSelect() [Главное меню]" as WorkingModeSelect {
        [*] --> IconCarousel
        IconCarousel: Карусель полноэкранных иконок\n([<] / [>] листать по кругу)
    }

    WorkingModeSelect --> Mode_1_Radio: [*] Выбор (1)
    WorkingModeSelect --> Mode_2_BT: [*] Выбор (2)
    WorkingModeSelect --> Mode_3_SD: [*] Выбор (3)
    WorkingModeSelect --> Mode_4_BabySitter: [*] Выбор (4)
    WorkingModeSelect --> DeviceSettings: [>] Долгое

    state "DeviceSettings() [Общие настройки]" as DeviceSettings {
        [*] --> SettingsList
        SettingsList: 1. Режим RGB-ленты (USB / Всегда)\n2. Гироскоп для громкости (ON/OFF)\n3. Таймер неактивности\n4. Другое\n([<]/[>] выбор, [*] изменить)
    }
    DeviceSettings --> WorkingModeSelect: [*] Долгое (Сохранить и выйти)

    %% ================= ОБЩИЙ МОДУЛЬ WI-FI =================
    state "Модуль подключения Wi-Fi" as WiFiModule {
        state CheckWiFiCfg <<choice>>
        [*] --> CheckWiFiCfg
        CheckWiFiCfg --> WiFiConnectingDialog: isWiFiConfigured == true
        CheckWiFiCfg --> AddNewWiFiDialog: isWiFiConfigured == false (нет сетей)

        WiFiConnectingDialog: Экран подключения к точке\n(Имя сети и прогресс)
        WiFiConnectingDialog --> WiFiSetupDialog: [>] Долгое

        WiFiSetupDialog: Список сохранённых сетей + [Добавить...]\n([*] выбор сети, [>] Долгое -> Удалить?)
        WiFiSetupDialog --> WiFiConnectingDialog: [*] Выбор сети
        WiFiSetupDialog --> AddNewWiFiDialog: [*] Выбор "Добавить..."

        AddNewWiFiDialog: 1. Режим\n2. SSID\n3. PassKey\n4. Сохранить и выйти
        AddNewWiFiDialog --> WiFiSetupDialog: [*] Сохранить и выйти
    }
    WiFiConnectingDialog --> Mode_1_Radio: isWiFiConnected == true (из Режима 1)
    WiFiConnectingDialog --> Mode_4_BabySitter: isWiFiConnected == true (из Режима 4)

    %% ================= РЕЖИМ 1: INTERNET RADIO =================
    state "Режим #1: InternetRadio" as Mode_1_Radio {
        state RadioInit <<choice>>
        [*] --> RadioInit: skipInit?
        RadioInit --> RadioCheckNet: skipInit == false (BT OFF)
        RadioInit --> InternetRadioDialog: skipInit == true

        state RadioCheckNet <<choice>>
        RadioCheckNet --> InternetRadioDialog: isWiFiConnected == true
        RadioCheckNet --> WiFiModule: isWiFiConnected == false

        InternetRadioDialog: Название станции и метаданные\n([*] Pause/Play, [<]/[>] Станция)
        NetRadioSettings: Настройки серверов и потока
        NRS_Error: Ошибка потокового вещания

        InternetRadioDialog --> NetRadioSettings: [>] Долгое
        NetRadioSettings --> InternetRadioDialog: [*] Назад
        InternetRadioDialog --> NRS_Error: Ошибка потока
        NRS_Error --> InternetRadioDialog: [*] Повтор / Назад
        InternetRadioDialog --> WiFiModule: Потеря Wi-Fi
    }

    %% ================= РЕЖИМ 2: BLUETOOTH SPEAKER =================
    state "Режим #2: Bluetooth Speaker" as Mode_2_BT {
        state BTInit <<choice>>
        [*] --> BTInit: skipInit?
        BTInit --> BTCheckPair: skipInit == false (WiFi OFF, BT ON)
        BTInit --> BT_Speaker: skipInit == true

        state BTCheckPair <<choice>>
        BTCheckPair --> BT_Speaker: isBTPairingEst == true
        BTCheckPair --> BTPairingDialog: isBTPairingEst == false

        BT_Speaker: Приём аудио по Bluetooth\n([*] Mute / Unmute)
        BTPairingDialog: Сопряжение с устройством\n(Разрыв текущей связи / Ожидание)

        BT_Speaker --> BTPairingDialog: [>] Долгое
        BTPairingDialog --> BT_Speaker: [*] Выход / Успешный пэринг
    }

    %% ================= РЕЖИМ 3: SDCARD PLAYER =================
    state "Режим #3: SDcard Player" as Mode_3_SD {
        state SDInit <<choice>>
        [*] --> SDInit: skipInit?
        SDInit --> SDMountCheck: skipInit == false (WiFi OFF, BT OFF)
        SDInit --> FileSelectDialog: skipInit == true

        state SDMountCheck <<choice>>
        SDMountCheck --> FileSelectDialog: SD карта OK
        SDMountCheck --> SDCardError: Ошибка SD карты

        SDCardError: Ошибка инициализации microSD
        FileSelectDialog: Браузер папок и файлов ([..])\n([<]/[>] Список, [*] Открыть/Играть)
        FileMgrSettings: Настройки файлового менеджера
        SDCardPlayer: Трек, автор, альбом, прогресс-бар\n([*] Pause/Play, [<]/[>] Prev/Next)
        PlayModeSettings: >1<, Loop, RND, 10s, Timer, TMode, >BS

        FileSelectDialog --> FileMgrSettings: [>] Долгое
        FileMgrSettings --> FileSelectDialog: [*] Назад
        FileSelectDialog --> SDCardPlayer: [*] Выбор аудиофайла
        SDCardPlayer --> FileSelectDialog: [*] Двойной клик / Конец файла (>1< ON)
        SDCardPlayer --> PlayModeSettings: [>] Удержание
        PlayModeSettings --> SDCardPlayer: [>] Удержание (Save & Exit)
    }
    SDCardPlayer --> Mode_4_BabySitter: Завершение по опции >BS

    %% ================= РЕЖИМ 4: BABY SITTER =================
    state "Режим #4: BabySitter (Радионяня)" as Mode_4_BabySitter {
        state BSInit <<choice>>
        [*] --> BSInit: skipInit?
        BSInit --> BSCheckNet: skipInit == false (BT OFF)
        BSInit --> BabySitterDialog: skipInit == true

        state BSCheckNet <<choice>>
        BSCheckNet --> BabySitterDialog: isWiFiConnected == true
        BSCheckNet --> WiFiModule: isWiFiConnected == false

        BabySitterDialog: IP-адрес, уровень микрофона, таймер\n([*] Выкл/Вкл экран, [<]/[>] Вкл экран)
        BSSettings: DispTimer (60с), SleepTimer (3ч), AutoTimerOff

        BabySitterDialog --> BSSettings: [>] Удержание
        BSSettings --> BabySitterDialog: [>] Удержание (Save & Exit)
    }
    BabySitterDialog --> SleepMode: Сработал SleepTimer (WorkingMode = 0)

    %% ================= ГЛОБАЛЬНЫЕ СОБЫТИЯ И ПЕРЕХОДЫ =================
    Mode_1_Radio --> WorkingModeSelect: [*] Долгое (skipInit=true при возврате)
    Mode_2_BT --> WorkingModeSelect: [*] Долгое (skipInit=true при возврате)
    Mode_3_SD --> WorkingModeSelect: [*] Долгое (skipInit=true при возврате)
    Mode_4_BabySitter --> WorkingModeSelect: [*] Долгое (skipInit=true при возврате)

    state "Глобальные фоновые события (работают из любого места)" as GlobalEvents {
        BatteryLow: BatteryLow()\n"Батарея разряжена! Подключите зарядку"\n(Блокировка до подключения USB)
        SleepMode: Режим сна / Гашение экрана\n(Выход по нажатию кнопки или MPU-9250)
        LedControl: [<] Долгое -> Переключение RGB-ленты\n(Игнорируется в BabySitter)
    }
