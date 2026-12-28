#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>

#define SEALEVELPRESSURE_HPA (1013.25)

Adafruit_BME280 bme; // I2C

void setup() {
  Serial.begin(9600);
  while (!Serial) { delay(10); }

  Serial.println("BME280 Sensor Test");

  // সাধারণত 0x76 বা 0x77 I2C address হয়
  bool status = bme.begin(0x76);
  if (!status) {
    status = bme.begin(0x77);
  }

  if (!status) {
    Serial.println("BME280 sensor pawa jayni! Wiring ar I2C address check korun.");
    while (1) { delay(1000); }
  }

  Serial.println("Sensor connected!");
  Serial.println();
}

void loop() {
  float temperature = bme.readTemperature();
  float humidity    = bme.readHumidity();
  float pressure    = bme.readPressure() / 100.0F; // Pa -> hPa
  float altitude    = bme.readAltitude(SEALEVELPRESSURE_HPA);

  Serial.print("Temperature = ");
  Serial.print(temperature);
  Serial.println(" *C");

  Serial.print("Humidity    = ");
  Serial.print(humidity);
  Serial.println(" %");

  Serial.print("Pressure    = ");
  Serial.print(pressure);
  Serial.println(" hPa");

  Serial.print("Approx. Alt = ");
  Serial.print(altitude);
  Serial.println(" m");

  Serial.println("--------------------------------");
  delay(2000);
}