#include <Arduino.h>
#include <Wire.h>

constexpr uint8_t SDP_ADDRESS = 0x25;

// Continuous differential-pressure measurement,
// no averaging, 0.5 ms sensor update period
constexpr uint16_t CMD_START_CONTINUOUS = 0x361E;

// SDP810-125Pa nominal scale factor
constexpr float PRESSURE_SCALE = 240.0f;

// Temperature scale factor
constexpr float TEMPERATURE_SCALE = 200.0f;

constexpr int SDA_PIN = 6;
constexpr int SCL_PIN = 7;


// ------------------------------------------------------------
// Sensirion CRC-8
//
// Polynomial: 0x31
// Initial value: 0xFF
// Final XOR: 0x00
// ------------------------------------------------------------
uint8_t sensirionCRC8(const uint8_t *data, uint8_t len)
{
    uint8_t crc = 0xFF;

    for (uint8_t i = 0; i < len; i++) {
        crc ^= data[i];

        for (uint8_t bit = 0; bit < 8; bit++) {
            if (crc & 0x80)
                crc = (crc << 1) ^ 0x31;
            else
                crc <<= 1;
        }
    }

    return crc;
}


// ------------------------------------------------------------
// Send a 16-bit command to the sensor
// ------------------------------------------------------------
bool sendCommand(uint16_t command)
{
    Wire.beginTransmission(SDP_ADDRESS);

    Wire.write((uint8_t)(command >> 8));
    Wire.write((uint8_t)(command & 0xFF));

    return Wire.endTransmission() == 0;
}


// ------------------------------------------------------------
// Read pressure + temperature + scale factor
//
// Returns true if a valid complete reading was received.
// ------------------------------------------------------------
bool readSDP(float &pressurePa, float &temperatureC, uint16_t &scaleFactor)
{
    // 3 words × 3 bytes = 9 bytes
    uint8_t bytesReceived = Wire.requestFrom(SDP_ADDRESS, (uint8_t)9);

    if (bytesReceived != 9) {
        return false;
    }

    uint8_t data[9];

    for (int i = 0; i < 9; i++) {
        data[i] = Wire.read();
    }

    // Check CRC for each 16-bit word
    if (sensirionCRC8(&data[0], 2) != data[2])
        return false;

    if (sensirionCRC8(&data[3], 2) != data[5])
        return false;

    if (sensirionCRC8(&data[6], 2) != data[8])
        return false;

    // Pressure and temperature are signed 16-bit values
    int16_t pressureRaw =
        (int16_t)((uint16_t)data[0] << 8 | data[1]);

    int16_t temperatureRaw =
        (int16_t)((uint16_t)data[3] << 8 | data[4]);

    scaleFactor =
        (uint16_t)data[6] << 8 | data[7];

    // The sensor actually supplies its pressure scale factor,
    // so use that rather than hard-coding 240.
    if (scaleFactor == 0)
        return false;

    pressurePa = (float)pressureRaw / (float)scaleFactor;
    temperatureC = (float)temperatureRaw / TEMPERATURE_SCALE;

    return true;
}


// ------------------------------------------------------------

void setup()
{
    Serial.begin(115200);

    // For ESP32 you can alternatively specify pins:
    //
    Wire.begin(SDA_PIN, SCL_PIN);
    //
    // If using the board's default I2C pins:
    //Wire.begin();

    // The SDP8xx supports 400 kHz or higher I2C operation.
    Wire.setClock(400000);

    delay(30);   // sensor power-up time

    Serial.println("Starting SDP810-125Pa");

    if (!sendCommand(CMD_START_CONTINUOUS)) {
        Serial.println("ERROR: sensor did not acknowledge start command");
        while (true) {
            delay(1000);
        }
    }

    // First result is available after about 8 ms.
    // Allow a little extra settling time.
    delay(20);

    Serial.println("timestamp_us,pressure_Pa,temperature_C");
}


// ------------------------------------------------------------

void loop()
{
    uint32_t timestamp_us = micros();

    float pressure;
    float temperature;
    uint16_t scaleFactor;

    if (readSDP(pressure, temperature, scaleFactor)) {

        Serial.print(timestamp_us);
        Serial.print(',');

        Serial.print(pressure, 4);
        Serial.print(',');

        Serial.println(temperature, 2);

    } else {
        // Usually better not to print an error every 0.5 ms,
        // since that can swamp the serial interface.
        Serial.println("ERROR: failed to read sensor");
    }

    // Sensor has a new pressure sample every ~0.5 ms.
    //
    // 1000 us gives ~1000 samples/s and leaves comfortable
    // time for Serial output.
    delayMicroseconds(1000);
}

/*
const uint32_t SAMPLE_INTERVAL_US = 1000;
uint32_t nextSample = 0;

void loop()
{
    uint32_t now = micros();

    if ((int32_t)(now - nextSample) >= 0) {

        nextSample += SAMPLE_INTERVAL_US;

        float pressure;
        float temperature;
        uint16_t scaleFactor;

        if (readSDP(pressure, temperature, scaleFactor)) {
            Serial.print(now);
            Serial.print(',');
            Serial.println(pressure, 4);
        }
    }

    // Other loop activities can happen here
}
*/