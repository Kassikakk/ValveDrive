//The state machine. 

#include "driver/gpio.h"
//#include "esp32-hal.h"
#include <Arduino.h>

const uint8_t pins[4] = {17, 19, 20, 18};


struct State {
    uint8_t outputs[4];
    uint32_t duration_us;
};

State states[] = {
    {{0,0,1,0}, 100000},
    {{0,0,0,0}, 250000},
    {{1,0,0,0}, 500000},
    {{0,1,0,1}, 1000000}
};

constexpr size_t NUM_STATES =
    sizeof(states) / sizeof(states[0]);

volatile size_t currentState = 0;
volatile bool running = false;

hw_timer_t *timer = nullptr;
portMUX_TYPE timerMux = portMUX_INITIALIZER_UNLOCKED;

void applyState(size_t index)
{
    for (int i = 0; i < 4; i++) {
        //digitalWrite(pins[i], states[index].outputs[i]);
        gpio_set_level((gpio_num_t)pins[i], states[index].outputs[i]);
    }
}

void ARDUINO_ISR_ATTR onTimer()
{
    if (!running)
        return;

    //Serial.println(currentState);

    portENTER_CRITICAL_ISR(&timerMux);

    currentState = currentState + 1;
    if (currentState >= NUM_STATES)
        currentState = 0;

    applyState(currentState);
    
    // ESP32-C6 Arduino timer:
    // rearming a one-shot alarm from the ISR requires
    // resetting the counter first, otherwise the timer
    // may immediately retrigger.
    timerWrite(timer, 0);
    timerAlarm(timer,
               states[currentState].duration_us,
               false,
               0);
    

    portEXIT_CRITICAL_ISR(&timerMux);
    
}

void processCommand(String line)
{
    uint32_t d0, d1, d2, d3;

    if (sscanf(line.c_str(),
               "SET %u %u %u %u",
               &d0, &d1, &d2, &d3) == 4)
    {
        states[0].duration_us = d0 * 1000;
        states[1].duration_us = d1 * 1000;
        states[2].duration_us = d2 * 1000;
        states[3].duration_us = d3 * 1000;

        Serial.printf(
            "OK %u %u %u %u\n",
            d0, d1, d2, d3
        );
    }
}


void setup() {

    for (int i = 0; i < 4; i++) {
        pinMode(pins[i], OUTPUT);
    }

    applyState(0);
    Serial.begin(115200);
    
    

    timer = timerBegin(1000000); // 1 MHz tick
    if (timer == nullptr) {
        Serial.println("timerBegin FAILED");
        while (true) {}
        }
    Serial.println("timerBegin OK");

    timerAttachInterrupt(timer, &onTimer);

    running = true;
    

    timerAlarm(timer,
               states[0].duration_us,
               false,
               0);
     /*timerAlarm(timer,
               1000000,
               false,
               0);*/
               
}

void loop() {
    
    //Serial comm
    if (Serial.available())
    {
        String line = Serial.readStringUntil('\n');
        line.trim();

        processCommand(line);
    }

}