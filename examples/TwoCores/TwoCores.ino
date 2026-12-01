// TwoCores — checks that sendEvent() is safe from the other core.
//
// On an ESP32 a FreeRTOS task on the other core, and on a Raspberry Pi Pico
// loop1() on the second core, send 20000 numbered events while loop() runs
// update() on this core. Every event must arrive exactly once and in order.
// Open the Serial Monitor at 115200 baud: the last line is PASS or FAIL.
// On a board with one core it says so and does nothing else.
//
// Compatible: ESP32, RP2040 (two cores). Builds everywhere.

#include "PulseHSM.h"

enum StateID : int8_t { ST_RUN = 0, ST_COUNT };
enum Evt : uint8_t { EVT_NUMBER = 1 };

bool runEvent(uint8_t e);

//                         name               update   entry    exit     ms  next  event     parent initialChild
constexpr PulseHSM::StaticState TABLE[ST_COUNT] PULSEHSM_TABLE = {
    [ST_RUN] = { PULSEHSM_NAME("run"), nullptr, nullptr, nullptr, 0,  -1,   runEvent, -1,    -1 },
};
PULSEHSM_VALIDATE_TABLE(TABLE, ST_COUNT);

PulseHSM fsm(TABLE, ST_COUNT);

const uint32_t N = 20000;
volatile bool started = false;
volatile uint32_t sent = 0;
uint32_t received = 0, outOfOrder = 0;
int32_t last = -1;

bool runEvent(uint8_t e) {
    if (e != EVT_NUMBER) return false;
    int32_t v = fsm.getEventData();
    if (v != last + 1) outOfOrder++;    // lost, doubled or out of order
    last = v;
    received++;
    return true;
}

// Runs on the other core: send 0..N-1, waiting whenever the queue is full.
void produce() {
    for (uint32_t i = 0; i < N; i++) {
        while (!fsm.sendEvent(EVT_NUMBER, (int32_t)i)) { }
        sent = i + 1;
    }
}

#if defined(ESP32) && !CONFIG_FREERTOS_UNICORE
void producerTask(void*) { while (!started) { } produce(); vTaskDelete(nullptr); }
#define TWO_CORES 1
#elif defined(ARDUINO_ARCH_RP2040) && !defined(ARDUINO_ARCH_MBED)   // arduino-pico runs loop1() on core 1
// Explicit declarations prevent arduino-cli from generating conflicting static prototypes.
// The RP2040 core (RP2040Support.h) declares loop1()/setup1() extern "C"; the sketch must match.
void setup1();
void loop1();
void setup1() { }
void loop1() { static bool done = false; if (started && !done) { produce(); done = true; } }
#define TWO_CORES 1
#endif

void setup() {
    Serial.begin(115200);
    delay(2000);
#if defined(TWO_CORES)
    fsm.begin(ST_RUN);
  #if defined(ESP32)
    xTaskCreatePinnedToCore(producerTask, "producer", 4096, nullptr, 1, nullptr, 1 - xPortGetCoreID());
  #endif
    Serial.println(F("Sending 20000 events from the other core..."));
    started = true;
#else
    Serial.println(F("This test needs a board with two cores (ESP32, Raspberry Pi Pico)."));
#endif
}

void loop() {
#if defined(TWO_CORES)
    static bool reported = false;
    fsm.update();
    if (!reported && (received == N || millis() > 30000)) {
        reported = true;
        Serial.print(F("received ")); Serial.print(received);
        Serial.print(F(" of ")); Serial.print(N);
        Serial.print(F(", out of order or lost: ")); Serial.println(outOfOrder);
        Serial.println(received == N && outOfOrder == 0 ? F("PASS") : F("FAIL"));
    }
#endif
}
