// ScaleTask - the scale in its own FreeRTOS task, the application in loop().
//
// This is how a real device uses the library (e.g. a grind-by-weight grinder): BLE
// connecting can block for a moment, so manage() gets its own task. All other calls are
// thread-safe, so loop() just reads the weight and requests a tare/timer whenever it likes.
//
// The demo: when the weight passes a target, the timer stops and the scale beeps (where
// supported). Type "t" + Enter to tare and start a new run.
//
// Board: any ESP32 with Bluetooth LE. Library dependency: NimBLE-Arduino >= 2.5.0.

#include <Arduino.h>
#include <BLEScale.h>

BLEScale scale(false);
const float TARGET_GRAMS = 18.0f;

// Scale task: the only place that calls manage()
void scaleTask(void*) {
    NimBLEDevice::init("");
    for(;;) {
        if(scale.manage(true, true)) {
            Serial.printf("Scale connected: %s (%s)\n", scale.connected_name.c_str(), BLEScale::typeName(scale.getType()));
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println("BLEScale - ScaleTask example. Type t + Enter to tare and start.");
    xTaskCreatePinnedToCore(scaleTask, "scale", 8192, nullptr, 1, nullptr, 0);   // core 0
}

void loop() {
    static bool running = false;

    if(Serial.available() && Serial.read() == 't') {
        scale.requestTare();
        scale.requestTimer(ScaleTimer::START);   // one timer request at a time: the last one counts
        running = true;
        Serial.println("Tared - go!");
    }

    if(!scale.isConnected()) {
        running = false;
        delay(50);
        return;
    }

    if(scale.newWeightAvailable()) {
        const float g = scale.getWeight();
        if(running && g >= TARGET_GRAMS) {
            running = false;
            scale.requestTimer(ScaleTimer::STOP);
            scale.requestBeep();
            Serial.printf("Target reached: %.1f g\n", g);
        }
    }

    // Safety: never act on stale weights (scale switched off, out of range ...)
    if(running && scale.msSinceWeight() > 1000) {
        running = false;
        Serial.println("Lost the scale - stopped.");
    }
    delay(5);
}
