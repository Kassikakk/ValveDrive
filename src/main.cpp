#include <Arduino.h>
#include <Wire.h>

constexpr uint8_t SDP_ADDRESS = 0x25;
constexpr uint16_t CMD_START_CONTINUOUS = 0x361E;

constexpr int SDA_PIN = 6;
constexpr int SCL_PIN = 7;

constexpr int TRIGGER_PIN = 10;   // change as required

constexpr uint32_t SAMPLE_INTERVAL_US = 1000;   // 1 kHz

// Maximum permitted shot length: 10 s
constexpr uint32_t MAX_ACQ_TIME_US = 10000000;

// 10 s × 1 kHz + a little margin
constexpr size_t MAX_SAMPLES =
    MAX_ACQ_TIME_US / SAMPLE_INTERVAL_US + 10;

struct Sample {
    uint32_t t_us;
    float pressure_Pa;
};

Sample samples[MAX_SAMPLES];


// ------------------------------------------------------------
// Sensirion CRC-8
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
// Send SDP810 command
// ------------------------------------------------------------

bool sendCommand(uint16_t command)
{
    Wire.beginTransmission(SDP_ADDRESS);

    Wire.write((uint8_t)(command >> 8));
    Wire.write((uint8_t)(command & 0xFF));

    return Wire.endTransmission() == 0;
}


// ------------------------------------------------------------
// Read pressure only
// ------------------------------------------------------------

bool readPressure(float &pressurePa)
{
    uint8_t n = Wire.requestFrom(SDP_ADDRESS, (uint8_t)3);

    if (n != 3)
        return false;

    uint8_t data[3];

    data[0] = Wire.read();
    data[1] = Wire.read();
    data[2] = Wire.read();

    if (sensirionCRC8(data, 2) != data[2])
        return false;

    int16_t raw =
        (int16_t)(((uint16_t)data[0] << 8) | data[1]);

    // SDP810-125Pa
    pressurePa = (float)raw / 240.0f;

    return true;
}


// ------------------------------------------------------------
// Perform one acquisition
// ------------------------------------------------------------

void acquire(uint32_t acquisitionTimeUs,
             uint32_t fallTimeUs)
{
    size_t sampleCount = 0;

    // Ensure defined initial state.
    digitalWrite(TRIGGER_PIN, LOW);

    delayMicroseconds(10);

    // --------------------------------------------------------
    // ZERO TIME
    // --------------------------------------------------------

    digitalWrite(TRIGGER_PIN, HIGH);

    uint32_t t0 = micros();
    uint32_t nextSample = t0;

    bool pinLowered = false;

    while (true) {

        uint32_t now = micros();
        uint32_t elapsed = now - t0;

        // GPIO falling edge
        if (!pinLowered && elapsed >= fallTimeUs) {
            digitalWrite(TRIGGER_PIN, LOW);
            pinLowered = true;
        }

        // End of shot
        if (elapsed >= acquisitionTimeUs)
            break;

        // Sampling point
        if ((int32_t)(now - nextSample) >= 0) {

            nextSample += SAMPLE_INTERVAL_US;

            uint32_t sampleTime = micros() - t0;

            float pressure;

            if (readPressure(pressure)) {

                if (sampleCount < MAX_SAMPLES) {

                    samples[sampleCount].t_us =
                        sampleTime;

                    samples[sampleCount].pressure_Pa =
                        pressure;

                    sampleCount++;
                }
            }

            // Check GPIO again immediately after I2C transaction,
            // in case the requested transition occurred during it.
            now = micros();
            elapsed = now - t0;

            if (!pinLowered && elapsed >= fallTimeUs) {
                digitalWrite(TRIGGER_PIN, LOW);
                pinLowered = true;
            }
        }
    }

    digitalWrite(TRIGGER_PIN, LOW);

    // --------------------------------------------------------
    // Only now start serial transmission
    // --------------------------------------------------------

    Serial.println("BEGIN");

    for (size_t i = 0; i < sampleCount; i++) {

        Serial.print(samples[i].t_us);
        Serial.print('\t');

        Serial.println(samples[i].pressure_Pa, 5);
    }

    Serial.println("END");
}


// ------------------------------------------------------------
// Parse:
// START <total_us> <fall_us>
// ------------------------------------------------------------

void processCommand(String line)
{
    line.trim();

    uint32_t totalUs;
    uint32_t fallUs;

    if (sscanf(line.c_str(),
               "START %lu %lu",
               &totalUs,
               &fallUs) != 2) {

        Serial.println("ERROR invalid command");
        return;
    }

    if (totalUs == 0 ||
        totalUs > MAX_ACQ_TIME_US) {

        Serial.println("ERROR invalid acquisition time");
        return;
    }

    if (fallUs > totalUs) {
        Serial.println("ERROR fall time exceeds acquisition time");
        return;
    }

    Serial.println("ACK");

    acquire(totalUs, fallUs);
}


// ------------------------------------------------------------

void setup()
{
    Serial.begin(115200);

    pinMode(TRIGGER_PIN, OUTPUT);
    digitalWrite(TRIGGER_PIN, LOW);

    Wire.begin(SDA_PIN, SCL_PIN);
    Wire.setClock(400000);

    delay(30);

    if (!sendCommand(CMD_START_CONTINUOUS)) {
        Serial.println("ERROR SDP810 start failed");

        while (true)
            delay(1000);
    }

    delay(20);

    Serial.println("READY");
}


// ------------------------------------------------------------

void loop()
{
    if (Serial.available()) {

        String line =
            Serial.readStringUntil('\n');

        processCommand(line);
    }
}