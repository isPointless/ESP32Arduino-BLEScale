// Same as examples/BasicScale/BasicScale.ino (kept in sync by hand).
// BasicScale - connect to the first supported BLE scale and print its weight.
//
// Everything runs in loop(): call scale.manage() often (it returns quickly) and read the
// values whenever you like. Open the Serial Monitor at 115200 baud and type a command
// (letter + Enter) to try the scale functions:
//
//   t = tare     s = start timer   p = stop timer   r = reset timer
//   b = beep     d = disconnect (it reconnects by itself)
//
// Board: any ESP32 with Bluetooth LE. Library dependency: NimBLE-Arduino >= 2.5.0.

#include <Arduino.h>
#include <BLEScale.h>

// true = log scale events, every command sent and a status line every 5 s
BLEScale scale(true);

// Leave empty to connect to any supported scale, or put a MAC address here
// (as printed after "addr:" on connect) to only use that one scale.
String onlyThisScale = "";

void handleSerial() {
    while(Serial.available()) {
        switch(Serial.read()) {
            case 't': scale.requestTare(); Serial.println("> tare"); break;
            case 's': scale.requestTimer(ScaleTimer::START); Serial.println("> timer start"); break;
            case 'p': scale.requestTimer(ScaleTimer::STOP); Serial.println("> timer stop"); break;
            case 'r': scale.requestTimer(ScaleTimer::RESET); Serial.println("> timer reset"); break;
            case 'b': scale.requestBeep(); Serial.println("> beep"); break;
            case 'd': scale.requestDisconnect(); Serial.println("> disconnect"); break;
            default: break;
        }
    }
}

void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println("BLEScale - BasicScale example");

    NimBLEDevice::init("");   // the library uses NimBLE, but leaves initialising it to you
}

void loop() {
    // connect = true: look for a scale; maintain = true: keep the connection
    if(scale.manage(true, true, onlyThisScale)) {
        Serial.printf("Connected: %s (%s), addr: %s, tare: %s, timer: %s\n", scale.connected_name.c_str(),
                      BLEScale::typeName(scale.getType()), scale.connected_mac.c_str(),
                      scale.supportsTare() ? "scale" : "software", scale.supportsTimer() ? "yes" : "no");
    }

    // Print the weight at most 5x per second (scales send up to ~10 per second)
    static unsigned long lastPrint = 0;
    if(scale.newWeightAvailable() && millis() - lastPrint >= 200) {
        lastPrint = millis();
        Serial.printf("%8.2f g   battery %d%%\n", scale.getWeight(), scale.getBatteryLevel());
    }

    // While connected, no weight for a while means trouble (scale off, out of range)
    static bool warned = false;
    if(scale.isConnected() && scale.msSinceWeight() > 1000) {
        if(!warned) Serial.println("No weight for over 1 s!");
        warned = true;
    } else {
        warned = false;
    }

    handleSerial();
    delay(5);
}
