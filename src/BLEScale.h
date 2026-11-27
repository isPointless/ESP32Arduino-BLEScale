// ESP32-BLEScale - BLE coffee scale client for ESP32
// Copyright (C) 2025-2026 isPointless and contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This program is free software: you can redistribute it and/or modify it under the terms of
// the GNU General Public License as published by the Free Software Foundation, either version 3
// of the License, or (at your option) any later version. It is distributed WITHOUT ANY
// WARRANTY; see the LICENSE file or <https://www.gnu.org/licenses/>.
#pragma once

#include <Arduino.h>
#include <string>
#include <utility>
#include <vector>

#include <NimBLEDevice.h>

// Supported scales. Most protocols (services, message layouts, command bytes) follow the scale
// drivers of the open-source Beanconqueror app - https://github.com/graphefruit/Beanconqueror,
// src/classes/devices (GPL-3.0, like this library) - with thanks to its authors.
// Acaia, Bookoo and Felicita are field-tested here.
enum class ScaleType : uint8_t {
    UNKNOWN,
    ACAIA_NEW,        // Acaia Pearl S / Lunar 2021 / Pyxis / Cinco ... (49535343 service)
    ACAIA_OLD,        // older Acaia (service 1820, char 2a80)
    BOOKOO,           // Bookoo Themis (mini / ultra)
    FELICITA,         // Felicita Arc / Incline / Parallel
    DECENT,           // Decent Scale
    ESPRESSI,         // Espressi Scale
    HIROIA_JIMMY,     // Hiroia Jimmy
    SKALE,            // Atomax Skale 2
    EUREKA_PRECISA,   // Eureka Precisa (CFS-9002 / LSJ-001)
    SMARTCHEF,        // SmartChef
    DIFLUID,          // DiFluid Microbalance
    DIFLUID_TI,       // DiFluid Microbalance Ti
    VARIA_AKU,        // Varia Aku / Aku Mini
    TIMEMORE,         // Timemore "Timemore Scale" (181D / 2A9D)
    TIMEMORE_BASIC,   // Timemore Basic 3 / Dot (A5 5A framed protocol)
    BLACKCOFFEE,      // Blackcoffee.io
    FUTULA,           // Futula / LFSmart (Lefu)
    WEIGHMYBRU,       // WeighMyBru (DIY)
    WEIGHMASTER,      // WeighMaster ECS-02 / Mantabrew
    DIY_PYTHON,       // DIY "mpy-coffee"
    DIY_RUST          // DIY "coffee-scale"
};

enum class ScaleTimer : uint8_t { START, STOP, RESET };

// BLE coffee scale client for ESP32 (NimBLE-Arduino 2.x).
//
// Threading model - everything that touches the BLE client runs in ONE task, the one that
// calls manage() (call it every few ms from a task or loop()):
//   - manage()                         : that task only (scan, connect, keep-alive, queued commands)
//   - requestTare/Timer/Beep/Disconnect: any task; carried out by the next manage() call
//   - isConnected/getWeight/...        : any task (plain flags/values)
//   - NimBLE callbacks only set flags or values; they never free anything manage() may be using.
// "Connected" means: link up, scale identified, handshake done (weights can arrive).
//
// Scales without a tare command (SmartChef, Blackcoffee, DIY scales) are tared in software:
// the current weight becomes the zero point. supportsTare() tells which kind you have.
class BLEScale {
public:
    explicit BLEScale(bool debug = false);

    // connect = look for / connect to a scale, maintain = keep an existing connection.
    // mac = only this scale ("" = any supported scale). Returns true once, right after a new
    // connection is ready (connected_name / connected_mac / getType() are set).
    bool manage(bool connect, bool maintain, String mac = "");

    // Thread-safe requests, carried out by the next manage() call (one pending request of each
    // kind: a second requestTimer() before manage() ran replaces the first)
    void requestTare();
    void requestTimer(ScaleTimer cmd);   // no-op on scales without a timer
    void requestBeep();                  // short audible signal where possible (Bookoo, WeighMaster)
    void requestDisconnect();

    bool newWeightAvailable();           // true once per new weight (clears the flag)
    float getWeight();                   // grams (after a software tare, relative to it)
    unsigned long msSinceWeight();       // time since the last weight message
    bool isConnected();
    bool isConnecting();
    unsigned long getTimer();            // Acaia timer (s), 0 elsewhere
    int getBatteryLevel();               // 0..100 %, -1 = not reported (yet)
    ScaleType getType();
    bool supportsTare();                 // false = tared in software
    bool supportsTimer();
    static const char* typeName(ScaleType type);
    static ScaleType typeFromName(const std::string& advertisedName);   // detection by BLE name

    String connected_name;               // written by the manage() task
    String connected_mac;

private:
    struct Driver {
        ScaleType type;
        const char* name;
        const char* service;
        const char* notifyChr;
        const char* writeChr;    // nullptr = scale takes no commands
        bool writeResponse;      // write with (true) or without (false) response
    };
    static const Driver* driverFor(ScaleType type);

    // manage() task only
    bool connectToServer();
    ScaleType resolveType(ScaleType byName);
    bool handshake();
    bool tare();
    bool timer(ScaleTimer cmd);
    void beep();
    void keepAlive();
    void disconnect();
    void resetLink();
    void freeAdvDevice();
    void setConnectMac(const String& mac);
    bool write(const uint8_t* data, size_t len, const char* what);
    void writeTwice(const uint8_t* data, size_t len, const char* what);   // again after 200 ms
    void scheduleWrite(const uint8_t* data, size_t len, uint32_t delayMs, const char* what);
    void runScheduledWrite();
    bool subscribe(NimBLERemoteCharacteristic* chr, bool battery = false);
    void logTx(const char* what, const uint8_t* data, size_t len, bool ok);

    // Notifications (BLE host task)
    void handleNotification(const uint8_t* data, size_t length);
    void handleBatteryNotification(const uint8_t* data, size_t length);
    void setRawWeight(float grams);

    // Acaia
    static void cleanupJunkData(std::vector<uint8_t>& buf);
    static std::pair<uint8_t, uint8_t> checksumAcaia(const uint8_t* payload, size_t len);
    bool decodeAndHandleAcaia();
    void handleAcaiaEventPayload(const uint8_t* payload, size_t len);
    void handleAcaiaStatusPayload(const uint8_t* payload, size_t len);
    float decodeWeightAcaiaEvent(const uint8_t* w);
    void sendIdentifyAcaiaNew();
    void sendHeartbeatAcaia();

    // Timemore Basic / Dot framing
    static uint16_t crc16Ibm(const uint8_t* data, size_t len);
    void sendTimemoreFrame(uint8_t cmdId, const uint8_t* payload, uint16_t payloadLen, const char* what);
    void parseTimemoreBasic(const uint8_t* data, size_t len);

    NimBLEClient* _pClient = nullptr;
    NimBLERemoteCharacteristic* _pChrREAD = nullptr;
    NimBLERemoteCharacteristic* _pChrWRITE = nullptr;
    volatile ScaleType _type = ScaleType::UNKNOWN;
    ScaleType _candidateType = ScaleType::UNKNOWN;   // from the advertised name (scan callback)
    std::vector<uint8_t> dataBuffer;                 // Acaia (new) stream, BLE host task only

    // State shared between the manage() task, the BLE host task and the app
    volatile bool _connected = false;
    volatile bool _ready = false;
    volatile bool _isConnecting = false;
    volatile bool doConnect = false;
    volatile bool _linkLost = false;
    volatile bool _tareReq = false;
    volatile bool _beepReq = false;
    volatile int8_t _timerReq = -1;        // ScaleTimer, -1 = none
    volatile bool _disconnectReq = false;
    volatile bool _acaiaIdentReq = false;
    bool _debug = false;

    volatile float _weight = 0.f;
    volatile float _rawWeight = 0.f;
    volatile float _tareOffset = 0.f;      // software tare
    volatile bool _weightAvailable = false;
    volatile uint32_t _weightCount = 0;
    volatile unsigned long _lastWeightAt = 0;
    volatile unsigned long _timer = 0;
    volatile int _batteryLevel = -1;

    // Per-scale state
    uint8_t _decentTareCount = 0;
    volatile int _jimmyMode = -1;          // from notifications; 1 = scale only
    volatile bool _jimmyOunces = false;
    uint8_t _jimmyFixTries = 0;
    unsigned long _jimmyFixAt = 0;

    unsigned long _lastIdentAt = 0;
    unsigned long _reconnectAfter = 0;
    uint32_t lastHeartbeat = 0;

    struct ScheduledWrite {
        uint8_t data[20];
        uint8_t len = 0;
        unsigned long at = 0;
        const char* what = "";
    } _scheduled;

    char _connectMac[24] = "";
    portMUX_TYPE _macMux = portMUX_INITIALIZER_UNLOCKED;
    NimBLEAdvertisedDevice* advDevice = nullptr;

    class ClientCallbacks : public NimBLEClientCallbacks {
        BLEScale* _parent;

    public:
        explicit ClientCallbacks(BLEScale* parent) : _parent(parent) {}
        void onConnect(NimBLEClient* pClient) override;
        void onDisconnect(NimBLEClient* pClient, int reason) override;
    };

    class ScanCallbacks : public NimBLEScanCallbacks {
        BLEScale* _parent;

    public:
        explicit ScanCallbacks(BLEScale* parent) : _parent(parent) {}
        void onResult(const NimBLEAdvertisedDevice* advertisedDevice) override;
        void onScanEnd(const NimBLEScanResults& results, int reason) override;
    };

    ClientCallbacks _clientCallbacks{this};
    ScanCallbacks _scanCallbacks{this};
};
