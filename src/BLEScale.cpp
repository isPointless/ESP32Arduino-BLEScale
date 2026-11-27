// ESP32-BLEScale - Copyright (C) 2025-2026 isPointless and contributors
// SPDX-License-Identifier: GPL-3.0-or-later (see BLEScale.h and LICENSE)
#include "BLEScale.h"

#include <string.h>

// ---------------------------------------------------------------- tuning ----

static constexpr size_t kAcaiaBufferMax = 256;               // Acaia stream: more = garbage
static constexpr uint8_t kAcaiaMaxPayload = 64;
static constexpr unsigned long kSilentReconnectMs = 5000;    // connected, no weights this long = reconnect
// After a disconnect the scale needs a moment to tear the old link down; connecting again
// right away fails ("already connected", MTU exchange rc=7, reason 531/520).
static constexpr unsigned long kReconnectCooldownMs = 1500;
static constexpr unsigned long kAcaiaIdentRepeatMs = 500;    // re-identify at most this often
static constexpr unsigned long kDecentKeepAliveMs = 2000;
static constexpr unsigned long kRepeatMs = 200;              // "send twice" scales: second copy after
// BLE supervision timeout (x10 ms): a scale that goes off / out of range is noticed after 1 s.
static constexpr uint16_t kSupervisionTimeout = 100;

// ---------------------------------------------------------------- driver table ----
// Service / characteristics / write type per scale. Shared services (FFF0 ...) are told apart
// by the advertised name (typeFromName).

const BLEScale::Driver* BLEScale::driverFor(ScaleType type) {
    static const Driver DRIVERS[] = {
        {ScaleType::ACAIA_NEW, "Acaia", "49535343-fe7d-4ae5-8fa9-9fafd205e455",
         "49535343-1e4d-4bd9-ba61-23c647249616", "49535343-8841-43f4-a8d4-ecbe34729bb3", true},
        {ScaleType::ACAIA_OLD, "Acaia (old)", "1820", "2a80", "2a80", false},
        {ScaleType::BOOKOO, "Bookoo", "0ffe", "ff11", "ff12", true},
        {ScaleType::FELICITA, "Felicita", "ffe0", "ffe1", "ffe1", true},
        {ScaleType::DECENT, "Decent", "fff0", "fff4", "36f5", true},
        {ScaleType::ESPRESSI, "Espressi", "fff0", "fff4", "36f5", true},
        {ScaleType::HIROIA_JIMMY, "Hiroia Jimmy", "06c31822-8682-4744-9211-febc93e3bece",
         "06c31824-8682-4744-9211-febc93e3bece", "06c31823-8682-4744-9211-febc93e3bece", true},
        {ScaleType::SKALE, "Skale", "ff08", "ef81", "ef80", true},
        {ScaleType::EUREKA_PRECISA, "Eureka Precisa", "fff0", "fff1", "fff2", false},
        {ScaleType::SMARTCHEF, "SmartChef", "fff0", "fff1", nullptr, false},
        {ScaleType::DIFLUID, "DiFluid Microbalance", "00ee", "aa01", "aa01", true},
        {ScaleType::DIFLUID_TI, "DiFluid Microbalance Ti", "00dd", "aa01", "aa01", true},
        {ScaleType::VARIA_AKU, "Varia Aku", "fff0", "fff1", "fff2", false},
        {ScaleType::TIMEMORE, "Timemore", "181d", "2a9d", "553f4e49-bf21-4468-9c6c-0e4fb5b17697", true},
        {ScaleType::TIMEMORE_BASIC, "Timemore Basic/Dot", "fff0", "fff1", "fff2", false},
        {ScaleType::BLACKCOFFEE, "Blackcoffee", "ffb0", "ffb2", nullptr, false},
        {ScaleType::FUTULA, "Futula", "fff0", "fff4", "fff1", true},
        {ScaleType::WEIGHMYBRU, "WeighMyBru", "6e400001-b5a3-f393-e0a9-e50e24dcca9e",
         "6e400004-b5a3-f393-e0a9-e50e24dcca9e", "6e400003-b5a3-f393-e0a9-e50e24dcca9e", true},
        {ScaleType::WEIGHMASTER, "WeighMaster", "fff0", "fff4", "fff1", false},
        {ScaleType::DIY_PYTHON, "mpy-coffee", "1815", "2a59", nullptr, false},
        {ScaleType::DIY_RUST, "coffee-scale", "181d", "2a9d", nullptr, false},
    };
    for(const Driver& d : DRIVERS) {
        if(d.type == type) {
            return &d;
        }
    }
    return nullptr;
}

const char* BLEScale::typeName(ScaleType type) {
    const Driver* d = driverFor(type);
    return d ? d->name : "Unknown";
}

static bool startsWith(const std::string& s, const char* prefix) {
    return s.compare(0, strlen(prefix), prefix) == 0;
}

static bool contains(const std::string& s, const char* part) {
    return s.find(part) != std::string::npos;
}

// Detection by advertised name (Beanconqueror's test() rules; first match wins).
// Acaia family is returned as ACAIA_NEW and resolved to new/old by its services on connect.
ScaleType BLEScale::typeFromName(const std::string& advertisedName) {
    if(advertisedName.empty()) {
        return ScaleType::UNKNOWN;
    }
    std::string n = advertisedName;
    for(char& c : n) {
        c = (char)tolower((unsigned char)c);
    }
    static const char* const ACAIA[] = {"acaia", "lunar", "pyxis", "proch", "pearl", "cinco"};
    for(const char* p : ACAIA) {
        if(startsWith(n, p)) return ScaleType::ACAIA_NEW;
    }
    if(contains(n, "bookoo_sc")) return ScaleType::BOOKOO;
    if(contains(n, "felic")) return ScaleType::FELICITA;
    if(startsWith(n, "decent")) return ScaleType::DECENT;
    if(startsWith(n, "espressiscale")) return ScaleType::ESPRESSI;
    if(startsWith(n, "hiroia")) return ScaleType::HIROIA_JIMMY;
    if(startsWith(n, "skale")) return ScaleType::SKALE;
    if(advertisedName == "CFS-9002" || advertisedName == "LSJ-001") return ScaleType::EUREKA_PRECISA;
    if(contains(n, "smartchef")) return ScaleType::SMARTCHEF;
    if(contains(n, "microbalance ti") || contains(n, "mb ti")) return ScaleType::DIFLUID_TI;
    if(contains(n, "microbalance")) return ScaleType::DIFLUID;
    if(contains(n, "varia aku") || contains(n, "aku mini")) return ScaleType::VARIA_AKU;
    if(contains(n, "timemore scale")) return ScaleType::TIMEMORE;
    if(contains(n, "basic3") || contains(n, "basic 3") || (contains(n, "timemore") && contains(n, "basic"))) {
        return ScaleType::TIMEMORE_BASIC;
    }
    // Timemore Dot: Beanconqueror accepts any name containing "dot"; that would also try to
    // connect to e.g. an "Echo Dot", so only its model code, a Timemore name or a "dot" prefix.
    if(contains(n, "tes017") || (contains(n, "timemore") && contains(n, "dot")) || startsWith(n, "dot")) {
        return ScaleType::TIMEMORE_BASIC;
    }
    if(contains(n, "blackcoffee") || contains(n, "my_scale")) return ScaleType::BLACKCOFFEE;
    if(contains(n, "lfsmart scale") || contains(n, "lefu")) return ScaleType::FUTULA;
    if(contains(n, "weighmybru")) return ScaleType::WEIGHMYBRU;
    if(contains(n, "weighmaster") || contains(n, "mantabrew")) return ScaleType::WEIGHMASTER;
    if(contains(n, "mpy-coffee")) return ScaleType::DIY_PYTHON;
    if(contains(n, "coffee-scale")) return ScaleType::DIY_RUST;
    return ScaleType::UNKNOWN;
}

BLEScale::BLEScale(bool debug)
    : _clientCallbacks(this),
      _scanCallbacks(this) {
    _debug = debug;
}

// ---------------------------------------------------------------- thread-safe API ----

void BLEScale::requestTare() { _tareReq = true; }
void BLEScale::requestTimer(ScaleTimer cmd) { _timerReq = (int8_t)cmd; }
void BLEScale::requestBeep() { _beepReq = true; }
void BLEScale::requestDisconnect() { _disconnectReq = true; }

bool BLEScale::newWeightAvailable() {
    const bool available = _weightAvailable;
    _weightAvailable = false;
    return available;
}

float BLEScale::getWeight() { return _weight; }
unsigned long BLEScale::msSinceWeight() { return millis() - _lastWeightAt; }
bool BLEScale::isConnected() { return _connected; }
bool BLEScale::isConnecting() { return _isConnecting; }
unsigned long BLEScale::getTimer() { return _timer; }
int BLEScale::getBatteryLevel() { return _batteryLevel; }
ScaleType BLEScale::getType() { return _type; }

bool BLEScale::supportsTare() {
    switch(_type) {
        case ScaleType::SMARTCHEF:
        case ScaleType::BLACKCOFFEE:
        case ScaleType::DIY_PYTHON:
        case ScaleType::DIY_RUST:
            return false;
        default:
            return true;
    }
}

bool BLEScale::supportsTimer() {
    switch(_type) {
        case ScaleType::ACAIA_NEW:
        case ScaleType::ACAIA_OLD:
        case ScaleType::BOOKOO:
        case ScaleType::FELICITA:
        case ScaleType::DECENT:
        case ScaleType::ESPRESSI:
        case ScaleType::EUREKA_PRECISA:
        case ScaleType::DIFLUID:
        case ScaleType::DIFLUID_TI:
        case ScaleType::VARIA_AKU:
        case ScaleType::TIMEMORE:
        case ScaleType::TIMEMORE_BASIC:
        case ScaleType::WEIGHMYBRU:
        case ScaleType::WEIGHMASTER:
            return true;
        default:
            return false;
    }
}

// ---------------------------------------------------------------- manage() task ----

void BLEScale::setConnectMac(const String& mac) {
    if(strcmp(_connectMac, mac.c_str()) == 0) return;
    portENTER_CRITICAL(&_macMux);
    strlcpy(_connectMac, mac.c_str(), sizeof(_connectMac));
    portEXIT_CRITICAL(&_macMux);
}

void BLEScale::freeAdvDevice() {
    if(advDevice) {
        delete advDevice;
        advDevice = nullptr;
    }
}

// Forget everything about the current link.
void BLEScale::resetLink() {
    _ready = false;
    _connected = false;
    _pChrREAD = nullptr;
    _pChrWRITE = nullptr;
    _type = ScaleType::UNKNOWN;
    _tareReq = false;
    _beepReq = false;
    _timerReq = -1;
    _weightAvailable = false;
    _acaiaIdentReq = false;
    _batteryLevel = -1;     // the next scale reports its own
    _tareOffset = 0.f;
    _scheduled.len = 0;
    _jimmyMode = -1;
    _jimmyOunces = false;
    _reconnectAfter = millis() + kReconnectCooldownMs;
}

bool BLEScale::manage(bool connect, bool maintain, String mac) {
    static unsigned long lastCall = 0;
    if(millis() - lastCall < 50) {
        return false;
    }
    lastCall = millis();

    NimBLEScan* pScan = NimBLEDevice::getScan();
    static bool scanConfigured = false;
    if(!scanConfigured) {
        pScan->setActiveScan(false);
        pScan->setScanCallbacks(&_scanCallbacks, false);
        scanConfigured = true;
    }

    setConnectMac(mac);

    // Link dropped (reported by the BLE host task, or noticed here): clean up in this task
    if(_linkLost || (_ready && !(_pClient && _pClient->isConnected()))) {
        _linkLost = false;
        if(_ready && _debug) {
            Serial.println("Scale link lost");
        }
        resetLink();
    }
    _connected = _ready;

    // Disconnect on request, or when nobody needs the scale any more
    if(_disconnectReq || (!maintain && !connect)) {
        _disconnectReq = false;
        if(_ready || _isConnecting || doConnect || (_pClient && _pClient->isConnected())) {
            disconnect();
        }
        if(pScan->isScanning()) {
            pScan->stop();
        }
        return false;
    }

    // Connected but silent: the scale stopped streaming or the link is half dead. All supported
    // scales send several weights per second, so 5 s of nothing = reconnect.
    if(_connected && millis() - _lastWeightAt > kSilentReconnectMs) {
        Serial.printf("[%lu] scale silent for %lu ms: reconnecting\n", millis(), millis() - _lastWeightAt);
        disconnect();
        return false;
    }

    // Debug: one summary line every 5 s while connected (instead of a line per weight)
    if(_debug && _connected) {
        static unsigned long lastSummary = 0;
        static uint32_t lastCount = 0;
        if(millis() - lastSummary >= 5000) {
            Serial.printf("[%lu] scale ok (%s): %.1f weights/s, last %.2f g, battery %d%%\n", millis(),
                          typeName(_type), (_weightCount - lastCount) / ((millis() - lastSummary) / 1000.0f),
                          (float)_weight, (int)_batteryLevel);
            lastSummary = millis();
            lastCount = _weightCount;
        }
    }

    // Queued commands from other tasks, scheduled repeats, keep-alive
    if(_connected) {
        runScheduledWrite();
        if(_tareReq) {
            _tareReq = false;
            tare();
        }
        if(_timerReq >= 0) {
            const ScaleTimer cmd = (ScaleTimer)_timerReq;
            _timerReq = -1;
            timer(cmd);
        }
        if(_beepReq) {
            _beepReq = false;
            beep();
        }
        if(maintain) {
            keepAlive();
        }
    } else {
        _tareReq = false;
        _beepReq = false;
        _timerReq = -1;
    }

    // The scan found a candidate: connect (blocking, in this task) - after the cooldown
    if(doConnect && (int32_t)(millis() - _reconnectAfter) < 0) {
        return false;   // keep the candidate, try once the cooldown has passed
    }
    if(doConnect) {
        if(!connect) {   // no longer wanted
            freeAdvDevice();
            _isConnecting = false;
            doConnect = false;
            return false;
        }
        const bool ok = connectToServer();
        freeAdvDevice();
        _isConnecting = false;
        doConnect = false;   // cleared last: only now may onResult touch advDevice again
        if(ok) {
            _lastWeightAt = millis();   // grace period until the first weight
            _ready = true;
            _connected = true;
            if(_debug) {
                Serial.printf("[%lu] scale ready: %s\n", millis(), typeName(_type));
            }
            return true;
        }
        if(_debug) {
            Serial.println("Failed to connect");
        }
        _reconnectAfter = millis() + kReconnectCooldownMs;   // give the scale a moment before the next try
        return false;
    }

    if(!_connected && !_isConnecting && connect && !pScan->isScanning()) {
        pScan->start(5000);
    }
    return false;
}

void BLEScale::disconnect() {
    if(_pClient && _pClient->isConnected()) {
        _pClient->disconnect();
    }
    resetLink();
    freeAdvDevice();
    _isConnecting = false;
    doConnect = false;
}

// ---------------------------------------------------------------- writes ----

void BLEScale::logTx(const char* what, const uint8_t* data, size_t len, bool ok) {
    if(!_debug) {
        return;
    }
    Serial.printf("[%lu] scale tx %s%s:", millis(), what, ok ? "" : " FAILED");
    for(size_t i = 0; i < len && i < 20; i++) {
        Serial.printf(" %02X", data[i]);
    }
    Serial.println();
}

bool BLEScale::write(const uint8_t* data, size_t len, const char* what) {
    const Driver* d = driverFor(_type);
    if(!_pChrWRITE || !d) {
        return false;
    }
    const bool ok = _pChrWRITE->writeValue(data, len, d->writeResponse);
    logTx(what, data, len, ok);
    return ok;
}

// Some scales want commands twice, 200 ms apart (Decent, Espressi, Jimmy, Skale). The second
// copy is scheduled, so manage() is not blocked.
void BLEScale::writeTwice(const uint8_t* data, size_t len, const char* what) {
    write(data, len, what);
    scheduleWrite(data, len, kRepeatMs, what);
}

void BLEScale::scheduleWrite(const uint8_t* data, size_t len, uint32_t delayMs, const char* what) {
    if(len > sizeof(_scheduled.data)) {
        return;
    }
    memcpy(_scheduled.data, data, len);
    _scheduled.len = (uint8_t)len;
    _scheduled.at = millis() + delayMs;
    _scheduled.what = what;
}

void BLEScale::runScheduledWrite() {
    if(_scheduled.len && (int32_t)(millis() - _scheduled.at) >= 0) {
        const uint8_t len = _scheduled.len;
        _scheduled.len = 0;
        write(_scheduled.data, len, _scheduled.what);
    }
}

// ---------------------------------------------------------------- connect + handshake ----

// Which driver applies, now that the services are known. A name match is checked against
// its service; without a usable name (MAC filter, nameless Felicita) the unique services
// are probed. Scales on the shared FFF0 service can only be recognised by name.
ScaleType BLEScale::resolveType(ScaleType byName) {
    if(byName == ScaleType::ACAIA_NEW || byName == ScaleType::ACAIA_OLD) {
        if(_pClient->getService(driverFor(ScaleType::ACAIA_NEW)->service)) return ScaleType::ACAIA_NEW;
        if(_pClient->getService(driverFor(ScaleType::ACAIA_OLD)->service)) return ScaleType::ACAIA_OLD;
        return ScaleType::UNKNOWN;
    }
    if(byName != ScaleType::UNKNOWN) {
        return _pClient->getService(driverFor(byName)->service) ? byName : ScaleType::UNKNOWN;
    }
    static const ScaleType PROBE[] = {
        ScaleType::ACAIA_NEW, ScaleType::ACAIA_OLD, ScaleType::BOOKOO, ScaleType::FELICITA,
        ScaleType::SKALE, ScaleType::HIROIA_JIMMY, ScaleType::WEIGHMYBRU, ScaleType::DIFLUID,
        ScaleType::DIFLUID_TI, ScaleType::BLACKCOFFEE, ScaleType::DIY_PYTHON,
    };
    for(ScaleType t : PROBE) {
        if(_pClient->getService(driverFor(t)->service)) return t;
    }
    // 181D: Timemore Scale has its own write characteristic, the DIY Rust scale does not
    if(NimBLERemoteService* svc = _pClient->getService("181d")) {
        return svc->getCharacteristic(driverFor(ScaleType::TIMEMORE)->writeChr) ? ScaleType::TIMEMORE
                                                                                : ScaleType::DIY_RUST;
    }
    return ScaleType::UNKNOWN;
}

// Connect to advDevice, identify the scale and do its handshake. Only a fully set up scale
// counts: an unknown device or a failed handshake is disconnected again.
bool BLEScale::connectToServer() {
    if(!advDevice) {
        return false;
    }

    NimBLEClient* client = nullptr;
    bool linkUp = false;

    // Reuse the client of a scale we talked to before
    if(NimBLEDevice::getCreatedClientCount()) {
        client = NimBLEDevice::getClientByPeerAddress(advDevice->getAddress());
        if(client) {
            if(client->isConnected()) {   // the stack still holds the old link: close it, retry later
                if(_debug) {
                    Serial.println("Old link still open, closing it first");
                }
                client->disconnect();
                return false;
            }
            if(!client->connect(advDevice, false)) {
                if(_debug) {
                    Serial.println("Reconnect failed");
                }
                return false;
            }
            linkUp = true;   // must not connect() a second time below
            if(_debug) {
                Serial.println("Reconnected existing client");
            }
        } else {
            client = NimBLEDevice::getDisconnectedClient();
        }
    }

    if(!client) {
        if(NimBLEDevice::getCreatedClientCount() >= 3) {
            if(_debug) {
                Serial.println("Max clients reached - no more connections available");
            }
            return false;
        }
        client = NimBLEDevice::createClient();
        if(!client) {
            Serial.println("createClient() returned nullptr (init missing or OOM)");
            return false;
        }
        NimBLEDevice::setMTU(23);
        client->setConnectionParams(12, 24, 0, kSupervisionTimeout);
        client->setConnectTimeout(450);
        if(_debug) {
            Serial.println("New client created");
        }
    }
    client->setClientCallbacks(&_clientCallbacks, false);

    if(!linkUp) {
        if(_debug) {
            Serial.printf("Trying to connect. AddrType=%d\n", advDevice->getAddressType());
        }
        if(!client->connect(advDevice)) {
            if(_debug) {
                Serial.println("Connect failed with advertised-device overload");
            }
            if(!client->connect(advDevice->getAddress(), advDevice->getAddressType())) {
                if(_debug) {
                    Serial.println("Connect failed (explicit type). Deleting client.");
                }
                NimBLEDevice::deleteClient(client);
                return false;
            }
        }
    }

    _pClient = client;
    _linkLost = false;   // a disconnect of an earlier link is no longer relevant
    dataBuffer.clear();

    const std::string advName = advDevice->getName();
    _type = resolveType(_candidateType != ScaleType::UNKNOWN ? _candidateType : typeFromName(advName));
    const bool ok = _type != ScaleType::UNKNOWN && handshake();
    if(!ok) {
        if(_debug) {
            Serial.println(_type == ScaleType::UNKNOWN ? "Not a known scale, disconnecting" : "Handshake failed, disconnecting");
        }
        _pClient->disconnect();
        resetLink();
        return false;
    }

    connected_name = advName.empty() ? typeName(_type) : advName.c_str();
    connected_mac = _pClient->getPeerAddress().toString().c_str();
    if(_debug) {
        Serial.printf("Connected to: %s (%s) with addr: %s\n", connected_name.c_str(), typeName(_type),
                      connected_mac.c_str());
    }
    return true;
}

bool BLEScale::subscribe(NimBLERemoteCharacteristic* chr, bool battery) {
    if(!chr || !chr->canNotify()) {
        return false;
    }
    if(battery) {
        return chr->subscribe(true, [this](NimBLERemoteCharacteristic*, uint8_t* data, size_t len, bool) {
            handleBatteryNotification(data, len);
        });
    }
    return chr->subscribe(true, [this](NimBLERemoteCharacteristic*, uint8_t* data, size_t len, bool) {
        handleNotification(data, len);
    });
}

// Characteristics from the driver table, notifications on, then the scale's own init.
bool BLEScale::handshake() {
    const Driver* d = driverFor(_type);
    NimBLERemoteService* svc = d ? _pClient->getService(d->service) : nullptr;
    if(!svc) {
        return false;
    }
    _pChrREAD = svc->getCharacteristic(d->notifyChr);
    _pChrWRITE = d->writeChr ? svc->getCharacteristic(d->writeChr) : nullptr;
    if(!_pChrREAD || (d->writeChr && !_pChrWRITE)) {
        if(_debug) {
            Serial.printf("%s: characteristics missing\n", d->name);
        }
        return false;
    }
    if(!subscribe(_pChrREAD)) {
        if(_debug) {
            Serial.printf("%s: cannot subscribe to notifications\n", d->name);
        }
        return false;
    }
    lastHeartbeat = 0;
    _decentTareCount = 0;
    _jimmyFixTries = 0;

    switch(_type) {
        case ScaleType::ACAIA_OLD: {
            const uint8_t identifyOld[20] = {0xef, 0xdd, 0x0b, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36,
                                             0x37, 0x38, 0x39, 0x30, 0x31, 0x32, 0x33, 0x34, 0x9a, 0x6d};
            const uint8_t notificationRequest[14] = {0xef, 0xdd, 0x0c, 0x09, 0x00, 0x01, 0x01,
                                                     0x02, 0x02, 0x05, 0x03, 0x04, 0x15, 0x06};
            write(identifyOld, sizeof(identifyOld), "Acaia identify");
            write(notificationRequest, sizeof(notificationRequest), "Acaia notify req");
            break;
        }
        case ScaleType::ACAIA_NEW:
            delay(10);
            sendIdentifyAcaiaNew();
            break;
        case ScaleType::BOOKOO: {
            const uint8_t req1[] = {0x02, 0x00};
            const uint8_t req2[] = {0x00};
            write(req1, sizeof(req1), "Bookoo init");
            write(req2, sizeof(req2), "Bookoo init");
            break;
        }
        case ScaleType::FELICITA: {   // field-tested init (Beanconqueror sends nothing here)
            const uint8_t identify[20] = {0xef, 0xdd, 0x0b, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36,
                                          0x37, 0x38, 0x39, 0x30, 0x31, 0x32, 0x33, 0x34, 0x9a, 0x6d};
            const uint8_t notificationRequest[14] = {0xef, 0xdd, 0x0c, 0x09, 0x00, 0x01, 0x01,
                                                     0x02, 0x02, 0x05, 0x03, 0x04, 0x15, 0x06};
            write(identify, sizeof(identify), "Felicita init");
            write(notificationRequest, sizeof(notificationRequest), "Felicita init");
            break;
        }
        case ScaleType::DECENT: {   // LEDs on (weight + timer), twice
            const uint8_t led[] = {0x03, 0x0a, 0x01, 0x01, 0x00, 0x00, 0x09};
            write(led, sizeof(led), "Decent LED");
            delay(kRepeatMs);
            write(led, sizeof(led), "Decent LED");
            break;
        }
        case ScaleType::HIROIA_JIMMY:
            _jimmyFixAt = millis() + 500;   // unit / mode are corrected from its notifications (keepAlive)
            break;
        case ScaleType::SKALE: {   // LED on, show weight, grams - each twice
            const uint8_t cmds[] = {0xED, 0xEC, 0x03};
            for(uint8_t c : cmds) {
                write(&c, 1, "Skale init");
                delay(kRepeatMs);
                write(&c, 1, "Skale init");
            }
            break;
        }
        case ScaleType::DIFLUID:
        case ScaleType::DIFLUID_TI: {
            const uint8_t grams[] = {0xDF, 0xDF, 0x01, 0x04, 0x01, 0x00, 0xC4};
            const uint8_t autoNotify[] = {0xDF, 0xDF, 0x01, 0x00, 0x01, 0x01, 0xC1};
            delay(100);
            write(grams, sizeof(grams), "DiFluid grams");
            delay(100);
            write(autoNotify, sizeof(autoNotify), "DiFluid auto-notify");
            break;
        }
        case ScaleType::TIMEMORE_BASIC: {
            const uint8_t unitGram[] = {0x00};
            const uint8_t standardMode[] = {0x01, 0x00};
            delay(500);
            sendTimemoreFrame(0x06, unitGram, sizeof(unitGram), "Timemore grams");
            delay(200);
            sendTimemoreFrame(0x08, standardMode, sizeof(standardMode), "Timemore mode");
            break;
        }
        case ScaleType::FUTULA: {
            if(NimBLERemoteService* bat = _pClient->getService("180f")) {
                subscribe(bat->getCharacteristic("2a19"), true);   // optional
            }
            const uint8_t unitGram[] = {0xFD, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF9};
            write(unitGram, sizeof(unitGram), "Futula grams");
            break;
        }
        default:
            break;   // notifications only
    }
    return true;
}

// ---------------------------------------------------------------- commands ----

bool BLEScale::tare() {
    if(!_connected) {
        return false;
    }
    if(!supportsTare()) {   // software tare: the current weight becomes zero
        _tareOffset = _rawWeight;
        _weight = 0.f;
        _weightAvailable = true;
        if(_debug) {
            Serial.printf("[%lu] software tare at %.2f g\n", millis(), (float)_rawWeight);
        }
        return true;
    }
    switch(_type) {
        case ScaleType::ACAIA_NEW:
        case ScaleType::ACAIA_OLD: {
            const uint8_t cmd[] = {0xef, 0xdd, 0x04, 0x00, 0x00, 0x00};
            return write(cmd, sizeof(cmd), "tare");
        }
        case ScaleType::BOOKOO: {
            const uint8_t cmd[] = {0x03, 0x0a, 0x01, 0x00, 0x00, 0x08};
            return write(cmd, sizeof(cmd), "tare");
        }
        case ScaleType::FELICITA: {
            const uint8_t cmd[] = {0x54};
            return write(cmd, sizeof(cmd), "tare");
        }
        case ScaleType::DECENT:
        case ScaleType::ESPRESSI: {   // 03 0F FD <count> 00 01 <xor of bytes 0..5>, twice
            uint8_t cmd[] = {0x03, 0x0f, 0xfd, _decentTareCount++, 0x00, 0x01, 0x00};
            for(int i = 0; i < 6; i++) cmd[6] ^= cmd[i];
            writeTwice(cmd, sizeof(cmd), "tare");
            return true;
        }
        case ScaleType::HIROIA_JIMMY: {
            const uint8_t cmd[] = {0x07, 0x00};
            writeTwice(cmd, sizeof(cmd), "tare");
            return true;
        }
        case ScaleType::SKALE: {
            const uint8_t cmd[] = {0x10};
            writeTwice(cmd, sizeof(cmd), "tare");
            return true;
        }
        case ScaleType::EUREKA_PRECISA: {
            const uint8_t cmd[] = {0xAA, 0x02, 0x31, 0x31};
            return write(cmd, sizeof(cmd), "tare");
        }
        case ScaleType::DIFLUID:
        case ScaleType::DIFLUID_TI: {
            const uint8_t cmd[] = {0xDF, 0xDF, 0x03, 0x02, 0x01, 0x01, 0xC5};
            return write(cmd, sizeof(cmd), "tare");
        }
        case ScaleType::VARIA_AKU: {
            const uint8_t cmd[] = {0xFA, 0x82, 0x01, 0x01, 0x82};
            return write(cmd, sizeof(cmd), "tare");
        }
        case ScaleType::TIMEMORE: {
            const uint8_t cmd[] = {0x00};
            return write(cmd, sizeof(cmd), "tare");
        }
        case ScaleType::TIMEMORE_BASIC:
            sendTimemoreFrame(0x0D, nullptr, 0, "tare");
            return true;
        case ScaleType::FUTULA: {
            const uint8_t cmd[] = {0xFD, 0x32, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xCF};
            return write(cmd, sizeof(cmd), "tare");
        }
        case ScaleType::WEIGHMYBRU: {
            const uint8_t cmd[] = {0x03, 0x0a, 0x01, 0x01, 0x00};
            return write(cmd, sizeof(cmd), "tare");
        }
        case ScaleType::WEIGHMASTER: {   // tare, then a short buzz 300 ms later
            const uint8_t cmd[] = {0x02};
            const uint8_t buzz[] = {0x05, 0x00};
            const bool ok = write(cmd, sizeof(cmd), "tare");
            scheduleWrite(buzz, sizeof(buzz), 300, "buzz");
            return ok;
        }
        default:
            return false;
    }
}

bool BLEScale::timer(ScaleTimer cmd) {
    const int i = (int)cmd;   // START, STOP, RESET
    switch(_type) {
        case ScaleType::ACAIA_NEW:
        case ScaleType::ACAIA_OLD: {
            static const uint8_t c[3][7] = {{0xef, 0xdd, 0x0d, 0x00, 0x00, 0x00, 0x00},
                                            {0xef, 0xdd, 0x0d, 0x00, 0x02, 0x00, 0x02},
                                            {0xef, 0xdd, 0x0d, 0x00, 0x01, 0x00, 0x01}};
            return write(c[i], 7, "timer");
        }
        case ScaleType::BOOKOO: {
            static const uint8_t c[3][6] = {{0x03, 0x0a, 0x04, 0x00, 0x00, 0x0a},
                                            {0x03, 0x0a, 0x05, 0x00, 0x00, 0x0d},
                                            {0x03, 0x0a, 0x06, 0x00, 0x00, 0x0c}};
            return write(c[i], 6, "timer");
        }
        case ScaleType::FELICITA: {
            static const uint8_t c[3] = {0x52, 0x53, 0x43};
            return write(&c[i], 1, "timer");
        }
        case ScaleType::DECENT:
        case ScaleType::ESPRESSI: {
            static const uint8_t c[3][7] = {{0x03, 0x0b, 0x03, 0x00, 0x00, 0x00, 0x0b},
                                            {0x03, 0x0b, 0x00, 0x00, 0x00, 0x00, 0x08},
                                            {0x03, 0x0b, 0x02, 0x00, 0x00, 0x00, 0x0a}};
            writeTwice(c[i], 7, "timer");
            return true;
        }
        case ScaleType::EUREKA_PRECISA: {
            static const uint8_t c[3][4] = {{0xAA, 0x02, 0x33, 0x33}, {0xAA, 0x02, 0x34, 0x34}, {0xAA, 0x02, 0x35, 0x35}};
            return write(c[i], 4, "timer");
        }
        case ScaleType::DIFLUID:
        case ScaleType::DIFLUID_TI: {
            static const uint8_t c[2][7] = {{0xDF, 0xDF, 0x03, 0x02, 0x01, 0x00, 0xC4},
                                            {0xDF, 0xDF, 0x03, 0x01, 0x01, 0x00, 0xC3}};
            return cmd == ScaleTimer::RESET ? false : write(c[i], 7, "timer");   // no reset command
        }
        case ScaleType::VARIA_AKU: {   // reset frame copied literally from the source
            static const uint8_t c[3][5] = {{0xFA, 0x88, 0x01, 0x01, 0x88},
                                            {0xFA, 0x89, 0x01, 0x01, 0x89},
                                            {0xFA, 0x8A, 0x01, 0x01, 0x89}};
            return write(c[i], 5, "timer");
        }
        case ScaleType::TIMEMORE: {
            static const uint8_t c[3] = {0x08, 0x09, 0x0a};
            return write(&c[i], 1, "timer");
        }
        case ScaleType::TIMEMORE_BASIC: {
            const uint8_t state = (uint8_t)(i + 1);   // 1 start, 2 stop, 3 reset
            sendTimemoreFrame(0x02, &state, 1, "timer");
            return true;
        }
        case ScaleType::WEIGHMYBRU: {
            static const uint8_t c[3][5] = {{0x03, 0x0a, 0x02, 0x01, 0x00},
                                            {0x03, 0x0a, 0x03, 0x01, 0x00},
                                            {0x03, 0x0a, 0x04, 0x01, 0x00}};
            return write(c[i], 5, "timer");
        }
        case ScaleType::WEIGHMASTER: {
            static const uint8_t c[3][7] = {{0x52, 0x0b, 0x01, 0x00, 0x00, 0x00, 0x00},
                                            {0x52, 0x0b, 0x00, 0x00, 0x00, 0x00, 0x00},
                                            {0x52, 0x0b, 0x02, 0x00, 0x00, 0x00, 0x00}};
            return write(c[i], 7, "timer");
        }
        default:
            return false;
    }
}

// A short audible signal: Bookoo beeps on timer start/stop, WeighMaster has a buzzer.
void BLEScale::beep() {
    if(_type == ScaleType::BOOKOO) {
        timer(ScaleTimer::START);
        vTaskDelay(pdMS_TO_TICKS(25));
        timer(ScaleTimer::STOP);
    } else if(_type == ScaleType::WEIGHMASTER) {
        const uint8_t buzz[] = {0x05, 0x00};
        write(buzz, sizeof(buzz), "buzz");
    }
}

void BLEScale::keepAlive() {
    switch(_type) {
        case ScaleType::ACAIA_NEW:
            // Keeps sending "info" (cmd 07) until it accepts the identify: identify again
            if(_acaiaIdentReq && millis() - _lastIdentAt >= kAcaiaIdentRepeatMs) {
                _acaiaIdentReq = false;
                sendIdentifyAcaiaNew();
            }
            sendHeartbeatAcaia();
            break;
        case ScaleType::ACAIA_OLD:
            sendHeartbeatAcaia();
            break;
        case ScaleType::DECENT:
            if(millis() - lastHeartbeat >= kDecentKeepAliveMs) {
                lastHeartbeat = millis();
                const uint8_t ka[] = {0x03, 0x0a, 0x03, 0xff, 0xff, 0x00, 0x0a};
                write(ka, sizeof(ka), "keep-alive");
            }
            break;
        case ScaleType::HIROIA_JIMMY:
            // Grams and "scale only" mode: toggled until its notifications report them (max 8x)
            if(_jimmyMode >= 0 && _jimmyFixTries < 8 && (int32_t)(millis() - _jimmyFixAt) >= 0) {
                if(_jimmyOunces) {
                    const uint8_t toggleUnit[] = {0x0b, 0x00};
                    write(toggleUnit, sizeof(toggleUnit), "Jimmy unit");
                    _jimmyFixTries++;
                } else if(_jimmyMode != 1) {
                    const uint8_t toggleMode[] = {0x04, 0x00};
                    write(toggleMode, sizeof(toggleMode), "Jimmy mode");
                    _jimmyFixTries++;
                }
                _jimmyFixAt = millis() + 250;
            }
            break;
        default:
            break;
    }
}

// ---------------------------------------------------------------- notifications (BLE host task) ----

void BLEScale::setRawWeight(float grams) {
    _rawWeight = grams;
    _weight = grams - _tareOffset;
    _weightAvailable = true;
    _weightCount++;
    _lastWeightAt = millis();
}

static int16_t be16(const uint8_t* p) { return (int16_t)((p[0] << 8) | p[1]); }
static int16_t le16(const uint8_t* p) { return (int16_t)((p[1] << 8) | p[0]); }
static int32_t be32(const uint8_t* p) { return (int32_t)(((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | (p[2] << 8) | p[3]); }

void BLEScale::handleNotification(const uint8_t* data, size_t len) {
    switch(_type) {
        case ScaleType::ACAIA_NEW:
            dataBuffer.insert(dataBuffer.end(), data, data + len);
            if(dataBuffer.size() > kAcaiaBufferMax) {
                dataBuffer.clear();   // lost sync: start over with the next frame
                return;
            }
            while(decodeAndHandleAcaia()) {
            }
            return;

        case ScaleType::ACAIA_OLD:
            if(len == 10 || len == 14) {
                static const float pow10[] = {1, 10, 100, 1000, 10000, 100000};
                const uint16_t raw = (data[3] << 8) | data[2];
                const float div = data[6] < 6 ? pow10[data[6]] : 1.0f;
                setRawWeight(raw / div * ((data[7] & 0x02) ? -1 : 1));
            }
            return;

        case ScaleType::BOOKOO:   // weight message only: 03 0B, sign [6], grams x100 [7..9], battery [13]
            if(len >= 10 && data[0] == 0x03 && data[1] == 0x0B) {
                int32_t raw = (data[7] << 16) | (data[8] << 8) | data[9];
                if(data[6] == 45) raw = -raw;
                if(len >= 14 && data[13] <= 100) _batteryLevel = data[13];
                setRawWeight(raw / 100.0f);
            } else if(_debug) {
                Serial.printf("Bookoo: non-weight message (%u bytes)\n", (unsigned)len);
            }
            return;

        case ScaleType::FELICITA: {   // 18 bytes, ASCII digits [3..8] (grams x100), battery [15]
            if(len < 18) return;
            for(int i = 3; i <= 8; i++) {
                if(data[i] < '0' || data[i] > '9') return;
            }
            int32_t v = 0;
            for(int i = 3; i <= 8; i++) v = v * 10 + (data[i] - '0');
            if(data[2] == 0x2D) v = -v;
            const int raw = data[15];   // 129 = empty .. 158 = full
            if(raw >= 120 && raw <= 170) _batteryLevel = constrain((raw - 129) * 100 / (158 - 129), 0, 100);
            setRawWeight(v / 100.0f);
            return;
        }

        case ScaleType::DECENT:
        case ScaleType::ESPRESSI:   // [1] = CE stable / CA unstable, int16 BE [2..3] / 10
            if(len >= 4 && (data[1] == 0xCE || data[1] == 0xCA)) setRawWeight(be16(data + 2) / 10.0f);
            return;

        case ScaleType::HIROIA_JIMMY: {
            if(len < 7) return;
            int mode = data[0];
            float w = 256.0f * data[5] + data[4];
            if(data[6] == 0xFF) w = (65536.0f - w) * -1.0f;
            if(mode > 0x08) {   // ounces: reported, and corrected to grams by keepAlive()
                _jimmyOunces = true;
                mode -= 8;
                setRawWeight(w / 1000.0f * 28.3495f);
            } else {
                _jimmyOunces = false;
                setRawWeight(w / 10.0f);
            }
            _jimmyMode = mode;
            return;
        }

        case ScaleType::SKALE:
            // int16 LE [1..2] / 10. (Beanconqueror converts values > 2001 byte-wise as int8, which
            // breaks weights over 200.1 g; plain two's complement covers negatives correctly.)
            if(len >= 3) setRawWeight(le16(data + 1) / 10.0f);
            return;

        case ScaleType::EUREKA_PRECISA:   // sign [6], uint16 LE [7..8] / 10
            if(len >= 9) {
                const float w = ((data[8] << 8) | data[7]) / 10.0f;
                setRawWeight(data[6] ? -w : w);
            }
            return;

        case ScaleType::SMARTCHEF:   // uint16 BE [5..6] / 10, negative if [3] > 10
            if(len > 8) {
                const float w = ((data[5] << 8) | data[6]) / 10.0f;
                setRawWeight(data[3] > 10 ? -w : w);
            }
            return;

        case ScaleType::DIFLUID:
        case ScaleType::DIFLUID_TI:   // weight report: [3] == 0, int32 BE [5..8] / 10
            if(len >= 19 && data[3] == 0x00) setRawWeight(be32(data + 5) / 10.0f);
            return;

        case ScaleType::VARIA_AKU:   // [1] == 01: sign bit 0x10 in [3], 20-bit magnitude [3..5] / 100
            if(len >= 6 && data[1] == 0x01) {
                const float w = (((data[3] & 0x0F) << 16) | (data[4] << 8) | data[5]) / 100.0f;
                setRawWeight((data[3] & 0x10) ? -w : w);
            }
            return;

        case ScaleType::TIMEMORE:   // int16 LE [1..2] / 10
            if(len >= 3) setRawWeight(le16(data + 1) / 10.0f);
            return;

        case ScaleType::TIMEMORE_BASIC:
            parseTimemoreBasic(data, len);
            return;

        case ScaleType::BLACKCOFFEE:   // negative if high nibble of [2] is 8 or C; 28 bits [3..6] / 1000
            if(len > 14) {
                const uint8_t hi = data[2] >> 4;
                const uint32_t v = ((uint32_t)(data[3] & 0x0F) << 24) | ((uint32_t)data[4] << 16) | (data[5] << 8) | data[6];
                const float w = v / 1000.0f;
                setRawWeight((hi == 0x8 || hi == 0xC) ? -w : w);
            }
            return;

        case ScaleType::FUTULA:   // negative if [5] > 0, uint16 LE [3..4] / 10
            if(len >= 9) {
                const float w = ((data[4] << 8) | data[3]) / 10.0f;
                setRawWeight(data[5] > 0 ? -w : w);
            }
            return;

        case ScaleType::WEIGHMYBRU:   // float32 LE [0..3], grams
            if(len >= 4) {
                float w;
                memcpy(&w, data, sizeof(w));
                if(!isnan(w) && !isinf(w)) setRawWeight(w);
            }
            return;

        case ScaleType::WEIGHMASTER:   // 01 02 00 <status> <w h m l>: negative if status & 0x10, / 10
            if(len >= 7 && data[0] == 0x01 && data[1] == 0x02) {
                const float w = ((data[4] << 16) | (data[5] << 8) | data[6]) / 10.0f;
                setRawWeight((data[3] & 0x10) ? -w : w);
            }
            return;

        case ScaleType::DIY_PYTHON:   // int16 BE [0..1] / 100
            if(len >= 2) setRawWeight(be16(data) / 100.0f);
            return;

        case ScaleType::DIY_RUST:   // int32 BE [0..3] / 100
            if(len >= 4) setRawWeight(be32(data) / 100.0f);
            return;

        default:
            return;
    }
}

void BLEScale::handleBatteryNotification(const uint8_t* data, size_t len) {   // standard 2A19: percent
    if(len >= 1 && data[0] <= 100) {
        _batteryLevel = data[0];
    }
}

// ---------------------------------------------------------------- Acaia ----

void BLEScale::cleanupJunkData(std::vector<uint8_t>& buf) {
    size_t start = 0;
    while(start + 1 < buf.size() && !(buf[start] == 0xEF && buf[start + 1] == 0xDD)) {
        start++;
    }
    if(start > 0) {
        buf.erase(buf.begin(), buf.begin() + start);
    }
    if(buf.size() == 1 && buf[0] != 0xEF) {
        buf.clear();
    }
}

std::pair<uint8_t, uint8_t> BLEScale::checksumAcaia(const uint8_t* payload, size_t len) {
    uint8_t cksum1 = 0;
    uint8_t cksum2 = 0;
    for(size_t i = 0; i < len; i++) {
        if(i % 2 == 0) {
            cksum1 += payload[i];
        } else {
            cksum2 += payload[i];
        }
    }
    return {cksum2, cksum1};   // {odd sum, even sum}
}

// Decodes one frame from dataBuffer; returns true if another attempt may succeed.
//
// Frame: EF DD <cmd> <len> <len-1 data bytes> <ck1> <ck2>  ->  len + 5 bytes in total.
// The length byte counts itself. The checksum runs over the len bytes from the length byte
// on: ck1 = sum of the even positions, ck2 = sum of the odd ones (verified against the
// notification request EF DD 0C 09 00 01 01 02 02 05 03 04 15 06, the identify and the heartbeat).
bool BLEScale::decodeAndHandleAcaia() {
    static constexpr size_t kMinFrame = 6;   // EF DD cmd len ck1 ck2 (len = 1, no data)

    cleanupJunkData(dataBuffer);
    if(dataBuffer.size() < kMinFrame) {
        return false;
    }

    // A corrupt length byte must be dropped now, not after waiting for that many bytes
    const uint8_t len = dataBuffer[3];
    if(len < 1 || len > kAcaiaMaxPayload) {
        dataBuffer.erase(dataBuffer.begin());
        return dataBuffer.size() >= kMinFrame;
    }

    const size_t frameLen = len + 5;
    if(dataBuffer.size() < frameLen) {
        return false;   // rest of the frame still to come
    }

    const uint8_t* frame = dataBuffer.data();
    const auto ck = checksumAcaia(frame + 3, len);
    const uint8_t c1 = frame[3 + len];
    const uint8_t c2 = frame[4 + len];
    if(ck.second != c1 || ck.first != c2) {
        if(_debug) {
            Serial.printf("Acaia checksum fail: calc[%02X %02X] recv[%02X %02X]\n", ck.second, ck.first, c1, c2);
        }
        dataBuffer.erase(dataBuffer.begin());   // resync on the next EF DD
        return dataBuffer.size() >= kMinFrame;
    }

    const uint8_t cmd = frame[2];
    if(cmd == 0x0C) {
        handleAcaiaEventPayload(frame + 4, len - 1);    // [event type, event data...]
    } else if(cmd == 0x07) {
        _acaiaIdentReq = true;   // "info": the scale is waiting for our identify
    } else if(cmd == 0x08 || cmd == 0x02) {
        handleAcaiaStatusPayload(frame + 3, len);       // [len, battery, units, ...]
    } else if(_debug) {
        Serial.printf("Acaia: unhandled cmd %02X len=%u\n", cmd, len);
    }

    dataBuffer.erase(dataBuffer.begin(), dataBuffer.begin() + frameLen);
    return dataBuffer.size() >= kMinFrame;
}

float BLEScale::decodeWeightAcaiaEvent(const uint8_t* w) {
    float value = float((w[1] << 8) | w[0]);
    switch(w[4]) {
        case 1: value /= 10.f; break;
        case 2: value /= 100.f; break;
        case 3: value /= 1000.f; break;
        case 4: value /= 10000.f; break;
        default: return 0.f;
    }
    return (w[5] & 0x02) ? -value : value;
}

void BLEScale::handleAcaiaEventPayload(const uint8_t* p, size_t len) {
    if(len < 2) {
        return;
    }
    const uint8_t* e = p + 1;
    switch(p[0]) {
        case 0x05:   // weight
            if(len >= 7 && e[4] >= 1 && e[4] <= 4) {
                setRawWeight(decodeWeightAcaiaEvent(e));
            }
            break;
        case 0x07:   // timer
            if(len >= 3) {
                _timer = (unsigned long)(e[0] * 60 + e[1]);
            }
            break;
        case 0x06:   // battery
            _batteryLevel = (int)(e[0] & 0x7F);
            break;
        case 0x0B:   // heartbeat acknowledgement
            break;
        default:
            if(_debug) {
                Serial.printf("Acaia: unknown event %02X\n", p[0]);
            }
            break;
    }
}

void BLEScale::handleAcaiaStatusPayload(const uint8_t* p, size_t len) {
    if(len >= 3) {
        _batteryLevel = (int)(p[1] & 0x7F);
    }
}

// Identify + notification request
void BLEScale::sendIdentifyAcaiaNew() {
    const uint8_t identifyNew[20] = {0xef, 0xdd, 0x0b, 0x2d, 0x2d, 0x2d, 0x2d, 0x2d, 0x2d, 0x2d,
                                     0x2d, 0x2d, 0x2d, 0x2d, 0x2d, 0x2d, 0x2d, 0x2d, 0x68, 0x3b};
    const uint8_t notificationRequest[14] = {0xef, 0xdd, 0x0c, 0x09, 0x00, 0x01, 0x01,
                                             0x02, 0x02, 0x05, 0x03, 0x04, 0x15, 0x06};
    write(identifyNew, sizeof(identifyNew), "Acaia identify");
    write(notificationRequest, sizeof(notificationRequest), "Acaia notify req");
    _lastIdentAt = millis();
}

void BLEScale::sendHeartbeatAcaia() {
    if(millis() - lastHeartbeat < 2750) {
        return;
    }
    lastHeartbeat = millis();
    const uint8_t heartbeat[7] = {0xef, 0xdd, 0x00, 0x02, 0x00, 0x02, 0x00};
    write(heartbeat, sizeof(heartbeat), "Acaia heartbeat");
    if(_type == ScaleType::ACAIA_NEW) {
        const uint8_t notificationRequest[14] = {0xef, 0xdd, 0x0c, 0x09, 0x00, 0x01, 0x01,
                                                 0x02, 0x02, 0x05, 0x03, 0x04, 0x15, 0x06};
        write(notificationRequest, sizeof(notificationRequest), "Acaia notify req");
    }
}

// ---------------------------------------------------------------- Timemore Basic / Dot ----
// Frame: A5 5A <opcode> <cmdId> <len BE16> <data> <CRC16 BE>, CRC-16/IBM (poly 0xA001
// reflected, init 0xFFFF) over everything before the CRC. Commands use opcode 03.

uint16_t BLEScale::crc16Ibm(const uint8_t* data, size_t len) {
    uint16_t crc = 0xFFFF;
    for(size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for(int b = 0; b < 8; b++) {
            crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
        }
    }
    return crc;
}

void BLEScale::sendTimemoreFrame(uint8_t cmdId, const uint8_t* payload, uint16_t payloadLen, const char* what) {
    uint8_t f[20];
    if(payloadLen > sizeof(f) - 8) {
        return;
    }
    size_t n = 0;
    f[n++] = 0xA5;
    f[n++] = 0x5A;
    f[n++] = 0x03;
    f[n++] = cmdId;
    f[n++] = payloadLen >> 8;
    f[n++] = payloadLen & 0xFF;
    for(uint16_t i = 0; i < payloadLen; i++) f[n++] = payload[i];
    const uint16_t crc = crc16Ibm(f, n);
    f[n++] = crc >> 8;
    f[n++] = crc & 0xFF;
    write(f, n, what);
}

void BLEScale::parseTimemoreBasic(const uint8_t* data, size_t len) {
    size_t i = 0;
    while(i + 6 <= len) {
        if(data[i] != 0xA5 || data[i + 1] != 0x5A) {
            i++;
            continue;
        }
        const uint8_t opcode = data[i + 2];
        const uint8_t cmdId = data[i + 3];
        const uint16_t dataLen = (data[i + 4] << 8) | data[i + 5];
        const uint8_t* d = data + i + 6;
        const bool complete = i + 6 + dataLen <= len;
        if(complete && (opcode == 0x01 || opcode == 0x02)) {
            if(cmdId == 0x01 && dataLen >= 8) {
                setRawWeight(be32(d) / 10.0f);
            } else if(cmdId == 0x05 && dataLen >= 2 && d[1] <= 100) {
                _batteryLevel = d[1];
            }
        }
        i += max((size_t)8, (size_t)(6 + dataLen + 2));
    }
}

// ---------------------------------------------------------------- NimBLE callbacks (BLE host task) ----
// Only flags here: the manage() task owns the client, the characteristics and advDevice.

void BLEScale::ClientCallbacks::onConnect(NimBLEClient* /*pClient*/) {
    if(_parent && _parent->_debug) {
        Serial.println("Client connected (handshake follows)");
    }
}

void BLEScale::ClientCallbacks::onDisconnect(NimBLEClient* /*pClient*/, int reason) {
    if(_parent) {
        _parent->_connected = false;   // stop using it right away; manage() cleans up
        _parent->_linkLost = true;
        Serial.printf("[%lu] scale disconnected, reason=%d (0x%X)\n", millis(), reason, reason);
    }
}

void BLEScale::ScanCallbacks::onResult(const NimBLEAdvertisedDevice* advertisedDevice) {
    if(!_parent) {
        return;
    }
    // A candidate is already being connected (or we are connected): leave advDevice alone
    if(_parent->doConnect || _parent->_isConnecting || _parent->_ready) {
        return;
    }

    char wanted[sizeof(_parent->_connectMac)];
    portENTER_CRITICAL(&_parent->_macMux);
    memcpy(wanted, _parent->_connectMac, sizeof(wanted));
    portEXIT_CRITICAL(&_parent->_macMux);

    const std::string devName = advertisedDevice->getName();
    const ScaleType byName = BLEScale::typeFromName(devName);

    bool match = false;
    if(wanted[0]) {   // only the stored scale
        match = advertisedDevice->getAddress().toString() == wanted;
    } else if(byName != ScaleType::UNKNOWN) {
        match = true;
    } else if(devName.empty() && advertisedDevice->haveServiceUUID() &&
              (advertisedDevice->isAdvertisingService(NimBLEUUID((uint16_t)0xFFE0)) ||
               advertisedDevice->isAdvertisingService(NimBLEUUID("0000FFE0-0000-1000-8000-00805F9B34FB")))) {
        match = true;   // Felicita without a name: resolved by its service on connect
    }
    if(!match) {
        return;
    }
    Serial.printf("Found scale: %s (%s)\n", devName.empty() ? "(no name)" : devName.c_str(),
                  BLEScale::typeName(byName));

    NimBLEDevice::getScan()->stop();
    _parent->freeAdvDevice();   // safe: doConnect is false, manage() does not use it now
    _parent->advDevice = new NimBLEAdvertisedDevice(*advertisedDevice);
    _parent->_candidateType = byName;
    _parent->_isConnecting = true;
    _parent->doConnect = true;   // set last: hands advDevice over to manage()
}

void BLEScale::ScanCallbacks::onScanEnd(const NimBLEScanResults& results, int reason) {
    if(_parent && _parent->_debug) {
        Serial.printf("Scan ended. reason=%d, devices=%d\n", reason, results.getCount());
    }
}
