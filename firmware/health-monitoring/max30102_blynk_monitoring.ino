/*
 Project: Medibot
 Module: MAX30102 Health Monitoring
 Controller: ESP32 DevKit V1
 IoT Platform: Blynk

 Features:
 - IR sensor data acquisition
 - Finger detection
 - Heart rate estimation (BPM)
 - Wi-Fi and Blynk connectivity
 - Live dashboard monitoring
 
 Blynk Datastreams:
 V0 - Heart Rate
 V1 - IR Sensor Reading
 V2 - Sensor Status
 
 Note: Experimental prototype. Not medically validated.
 SpO2 calculation is not implemented.
 */

// BLYNK CONFIGURATION 
// Replace these placeholders with your Blynk Template ID, Template Name and Device Authentication Token.
#define BLYNK_TEMPLATE_ID "YOUR_TEMPLATE_ID"
#define BLYNK_TEMPLATE_NAME "Medibot"
#define BLYNK_AUTH_TOKEN "YOUR_AUTH_TOKEN" 

#define BLYNK_PRINT Serial

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>

#include <Wire.h>
#include "MAX30105.h"
#include "heartRate.h"

// WIFI CONFIGURATION
// Replace these placeholders with your Wi-Fi network name (SSID) and Wi-Fi password.
char ssid[] = "YOUR_WIFI_NAME";
char pass[] = "YOUR_WIFI_PASSWORD";

// MAX30102 CONFIGURATION
#define I2C_SDA 21
#define I2C_SCL 22

#define FINGER_THRESHOLD 50000

MAX30105 particleSensor;

uint32_t irValue = 0;

bool fingerPresent = false;

unsigned long lastBeatTime = 0; // Heart Rate Variables

float bpm = 0;
float averageBPM = 0;

const byte RATE_SIZE = 4;

byte rates[RATE_SIZE] = {0};

byte rateSpot = 0;
byte rateCount = 0;

BlynkTimer timer; // Blynk Timer

// RESET HEART RATE
void resetHeartRate()
{
  lastBeatTime = 0;

  bpm = 0;
  averageBPM = 0;

  rateSpot = 0;
  rateCount = 0;
}

// Read IR samples from the MAX30102 FIFO and estimate BPM.
void readMAX30102()
{
  particleSensor.check(); // Check the sensor FIFO for new samples

  while (particleSensor.available()) // Process all available samples
  {
    irValue = particleSensor.getFIFOIR(); // Read the latest IR sample

    fingerPresent = (irValue >= FINGER_THRESHOLD); // Detect finger presence

    if (!fingerPresent)
    {
      resetHeartRate();
      particleSensor.nextSample();
      continue;
    }

    if (checkForBeat((long)irValue)) // Detect heartbeat from the IR sample
    {
      unsigned long currentTime = millis();

      if (lastBeatTime != 0)
      {
        unsigned long interval = currentTime - lastBeatTime;

        if (interval > 0)
        {
          float candidateBPM = 60000.0 / interval; // Calculate BPM from the interval between beats

          if (candidateBPM >= 40 && candidateBPM <= 180) // Accept BPM estimates within the configured range
          {
            bpm = candidateBPM;

            // Store recent readings for moving average calculation
            rates[rateSpot] = (byte)(bpm + 0.5);
            rateSpot = (rateSpot + 1) % RATE_SIZE;

            if (rateCount < RATE_SIZE)
              rateCount++;

            unsigned int sum = 0;

            for (byte i = 0; i < rateCount; i++)
              sum += rates[i];

            averageBPM = (float)sum / rateCount;
          }
        }
      }

      lastBeatTime = currentTime;

      Serial.print("BEAT DETECTED: ");
      Serial.println(bpm);
    }

    particleSensor.nextSample(); // Move to the next FIFO sample
  }

  // Reset if no heartbeat is detected for 3 seconds
  if (lastBeatTime != 0 &&
      millis() - lastBeatTime > 3000)
  {
    resetHeartRate();
  }
}

// SEND REAL SENSOR DATA TO BLYNK
void sendBlynkData()
{
  if (!Blynk.connected())
  {
    Serial.println("BLYNK DISCONNECTED");
    return;
  }

  float bpmToSend = 0;
  const char* sensorStatus;

  if (!fingerPresent) // Check finger presence and BPM availability
  {
    sensorStatus = "NO FINGER";
  }
  else if (rateCount < 2 || averageBPM <= 0)
  {
    sensorStatus = "COLLECTING";
  }
  else
  {
    bpmToSend = averageBPM;
    sensorStatus = "MEASURING";
  }

  // Send actual sensor readings
  Blynk.virtualWrite(V0, bpmToSend);
  Blynk.virtualWrite(V1, (int)irValue);
  Blynk.virtualWrite(V2, sensorStatus);

  // Serial Monitor output
  Serial.println("\n--- MEDIBOT HEALTH DATA ---");

  Serial.print("IR VALUE: ");
  Serial.println(irValue);

  Serial.print("HEART RATE: ");
  Serial.println(bpmToSend);

  Serial.print("SENSOR STATUS: ");
  Serial.println(sensorStatus);

  Serial.println("---------------------------");
}

// SETUP
void setup()
{
  Serial.begin(115200);

  delay(1000);

  Serial.println();
  Serial.println("MEDIBOT HEALTH MONITORING");

  Wire.begin(I2C_SDA, I2C_SCL); // Initialize I2C

  Serial.println("Starting MAX30102..."); // Initialize MAX30102

  if (!particleSensor.begin(Wire, I2C_SPEED_STANDARD))
  {
    Serial.println("MAX30102 NOT DETECTED!");

    while (1)
    {
      delay(1000);
    }
  }

  // Sensor configuration
  byte ledBrightness = 0x1F;
  byte sampleAverage = 4;
  byte ledMode = 2;

  int sampleRate = 100;
  int pulseWidth = 411;
  int adcRange = 4096;

  particleSensor.setup(
    ledBrightness,
    sampleAverage,
    ledMode,
    sampleRate,
    pulseWidth,
    adcRange
  );

  particleSensor.setPulseAmplitudeRed(0x1F);
  particleSensor.setPulseAmplitudeIR(0x1F);

  Serial.println("MAX30102 READY");

  // Connect ESP32 to Wi-Fi and Blynk.
  Serial.println("Connecting to Blynk...");

  Blynk.begin(BLYNK_AUTH_TOKEN, ssid, pass);

  Serial.println("BLYNK CONNECTED!");

  // Transmit sensor readings every 2 seconds.
  timer.setInterval(2000L, sendBlynkData);

  Serial.println("HEALTH MONITORING READY");
}

// MAIN LOOP
void loop()
{
  Blynk.run();

  timer.run();

  readMAX30102();
}
