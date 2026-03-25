#include <M5Unified.hpp>
#include <Adafruit_BME680.h>
#include <FastLED.h>
#include <Wire.h>
#include <images.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

#define LED_PIN   0
#define NUM_LEDS  37 * 2
#define BRIGHTNESS 0 
#define SEALEVELPRESSURE_HPA (1013.25)

const char* ssid = "AII5";
const char* password = "wifiACEa25";
const char* url = "https://ianisfcn-gjcmggecd4bba2dr.francecentral-01.azurewebsites.net/api/InsertSensorData?code=XIvSWykHSin97sPPZXYNy5eGTT7xB9av3kXIRL1VxGzJAzFuus_GMw==";

CRGB leds[NUM_LEDS];
Adafruit_BME680 bme;

// ====== STATE ======
enum State { STATE_MENU, STATE_FP, STATE_HR, STATE_SENS };
State currentState = STATE_MENU;

// ====== BUTTONS ======
LGFX_Button btnFP, btnHR, btnSENS;

// ====== SCREEN SIZE ======
int w, h;

// ====== ENV ======
float lastHumidity = -1;

// ================= IAQ FUNCTION =================
float calculateIAQPercent(float gas_resistance, float humidity) {
    static float gasBaseline = 0;
    static int readingsCount = 0;

    if (readingsCount < 10) {
        gasBaseline = gasBaseline * 0.8 + gas_resistance * 0.2;
        readingsCount++;
    } else {
        gasBaseline = gasBaseline * 0.99 + gas_resistance * 0.01;
    }

    float gasScore = (gas_resistance / gasBaseline) * 100.0;
    gasScore = constrain(gasScore, 5, 95);

    float humScore;
    if (humidity >= 38 && humidity <= 42) humScore = 100;
    else humScore = 100 - abs(humidity - 40) * 2;
    humScore = constrain(humScore, 5, 95);

    float iaqScore = (gasScore * 0.75) + (humScore * 0.25);
    float iaqPercent = constrain(iaqScore, 0, 100);
    return iaqPercent;
}

// ================= LED FUNCTION =================
void updateLEDs(float iaqPercent) {
    CRGB color;
    if (iaqPercent > 80) color = CRGB::Green;
    else if (iaqPercent > 60) color = CRGB::Yellow;
    else if (iaqPercent > 40) color = CRGB::Orange;
    else color = CRGB::Red;

    fill_solid(leds, NUM_LEDS, color);
    FastLED.show();
}

// ================= FETCH FUNCTION =================
void fetchSensorData() {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("WiFi not connected!");
        return;
    }

    if (!bme.performReading()) return;

    StaticJsonDocument<256> doc;
    doc["Temperature"] = bme.temperature;
    doc["Humidity"] = bme.humidity;
    doc["Pressure"] = bme.pressure / 100.0;
    doc["GasResistance"] = bme.gas_resistance;
    doc["Altitude"] = bme.readAltitude(SEALEVELPRESSURE_HPA);
    doc["AirQuality"] = calculateIAQPercent(bme.gas_resistance, bme.humidity);

    String jsonPayload;
    serializeJson(doc, jsonPayload);

    HTTPClient http;
    http.begin(url);
    http.addHeader("Content-Type", "application/json");

    int httpCode = http.POST(jsonPayload);
    if (httpCode > 0) {
        String payload = http.getString();
        Serial.println("Response from Azure Function:");
        Serial.println(payload);
    } else {
        Serial.printf("HTTP POST Error: %d\n", httpCode);
    }

    http.end();
}

// ================= TASK =================
void sensorTask(void* pvParameters) {
    while (true) {
        fetchSensorData();
        vTaskDelay(pdMS_TO_TICKS(900000)); // 15 minute delay
    }
}

// ================= SETUP =================
void setup() {
    auto cfg = M5.config();
    M5.begin(cfg);
    M5.Lcd.setBrightness(25);

    Serial.begin(115200);

    WiFi.begin(ssid, password);
    Serial.print("Conectare la Wi-Fi");
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }
    Serial.println();
    Serial.println("Conectat la Wi-Fi!");
    Serial.print("IP: "); Serial.println(WiFi.localIP());

    FastLED.addLeds<WS2812B, LED_PIN, GRB>(leds, NUM_LEDS);
    FastLED.setBrightness(BRIGHTNESS);
    FastLED.clear();
    FastLED.show();

    delay(100);

    fill_solid(leds, NUM_LEDS, CRGB::Red); FastLED.show(); delay(500);
    fill_solid(leds, NUM_LEDS, CRGB::Green); FastLED.show(); delay(500);
    fill_solid(leds, NUM_LEDS, CRGB::Blue); FastLED.show(); delay(500);

    if (!bme.begin(0x77)) {
        M5.Lcd.println("BME688 error!");
        while (1);
    }

    bme.setTemperatureOversampling(BME680_OS_8X);
    bme.setHumidityOversampling(BME680_OS_2X);
    bme.setPressureOversampling(BME680_OS_4X);
    bme.setGasHeater(320, 150);

    M5.Lcd.setRotation(1);
    w = M5.Lcd.width();
    h = M5.Lcd.height();

    drawMenu();
    clearRightPanel(TFT_BLACK);

    // Creează task-ul FreeRTOS pentru fetch-ul senzorului
    xTaskCreate(sensorTask, "Sensor Task", 4096, NULL, 1, NULL);
}

// ================= LOOP =================
void loop() {
    M5.update();
    auto t = M5.Touch.getDetail();

    if (t.wasPressed()) {
        btnFP.press(btnFP.contains(t.x, t.y));
        btnHR.press(btnHR.contains(t.x, t.y));
        btnSENS.press(btnSENS.contains(t.x, t.y));

        if (btnFP.justPressed()) { currentState = STATE_FP; drawFP(); }
        if (btnHR.justPressed()) { currentState = STATE_HR; drawHR(); }
        if (btnSENS.justPressed()) { currentState = STATE_SENS; drawSensorScreen(); }
    }

    if (currentState == STATE_SENS) {
        updateSensorValues();
        delay(1000);
    }
}

// ================= UI =================
void drawMenu() {
    M5.Lcd.fillRect(0, 0, 425, 720, TFT_WHITE);

    btnFP.initButton(&M5.Lcd, 200, 250, 350, 100,
                     TFT_WHITE, TFT_BLUE, TFT_WHITE, "FINGERPRINT", 3); btnFP.drawButton();
    btnHR.initButton(&M5.Lcd, 200, 375, 350, 100,
                     TFT_WHITE, TFT_BLUE, TFT_WHITE, "HEART RATE", 3); btnHR.drawButton();
    btnSENS.initButton(&M5.Lcd, 200, 500, 350, 100,
                       TFT_WHITE, TFT_BLUE, TFT_WHITE, "ENV Sensors", 3); btnSENS.drawButton();

    M5.Lcd.drawPng(contec_banner, contec_banner_len, 0, 0, 0, 0, 0, 0, 1.25, 1.25);
    M5.Lcd.drawPng(contec_logo, contec_logo_len, 0, 610, 0, 0, 0, 0, 0.5, 0.5);
}

void clearRightPanel(uint16_t color) {
    M5.Lcd.fillRect(425, 0, 855, 720, color);
}

void drawSensorScreen() {
    clearRightPanel(TFT_BLACK);
    M5.Lcd.setTextColor(TFT_WHITE, TFT_BLACK);
    M5.Lcd.setTextSize(3);
    M5.Lcd.drawString("BME688 SENSOR", 450, 20);
}

// ================= SENSOR =================
void updateSensorValues() {
    if (!bme.performReading()) return;
    float altitude = bme.readAltitude(SEALEVELPRESSURE_HPA);
    float iaqPercent = calculateIAQPercent(bme.gas_resistance, bme.humidity);

    M5.Lcd.fillRect(425, 80, 400, 350, TFT_BLACK);
    M5.Lcd.setTextColor(TFT_WHITE, TFT_BLACK);
    M5.Lcd.setTextSize(2);

    M5.Lcd.setCursor(450, 90);  M5.Lcd.printf("Temp:     %.2f C", bme.temperature);
    M5.Lcd.setCursor(450, 130); M5.Lcd.printf("Humidity: %.2f %%", bme.humidity);
    M5.Lcd.setCursor(450, 170); M5.Lcd.printf("Pressure: %.2f hPa", bme.pressure / 100.0);
    M5.Lcd.setCursor(450, 210); M5.Lcd.printf("Gas:      %.2f KOhm", bme.gas_resistance / 1000.0);
    M5.Lcd.setCursor(450, 250); M5.Lcd.printf("Altitude: %.2f m", altitude);
    M5.Lcd.setCursor(450, 290); M5.Lcd.printf("Air Quality: %.0f %%", iaqPercent);

    updateLEDs(iaqPercent);
    updateHumidityPie(bme.humidity);
}

// ====== FP ======
void drawFP() {
    clearRightPanel(TFT_WHITE);
    M5.Lcd.setTextColor(TFT_BLACK, TFT_WHITE);
    M5.Lcd.setTextSize(3);
    M5.Lcd.drawString("FINGERPRINT PANEL", 450, 50);
}

// ====== HR ======
void drawHR() {
    clearRightPanel(TFT_WHITE);
    M5.Lcd.setTextColor(TFT_BLACK, TFT_WHITE);
    M5.Lcd.setTextSize(3);
    M5.Lcd.drawString("HEART RATE PANEL", 450, 50);
}

// ====== PIE ======
void drawHumidityPie(int cx, int cy, int r, float humidity) {
    humidity = constrain(humidity, 0, 100);
    int angle = (int)(humidity * 360.0 / 100.0);
    M5.Lcd.fillCircle(cx, cy, r, TFT_DARKGREY);
    for (int i = 0; i < angle; i++) {
        float rad = (i - 90) * DEG_TO_RAD;
        int x = cx + cos(rad) * r;
        int y = cy + sin(rad) * r;
        M5.Lcd.drawLine(cx, cy, x, y, TFT_BLUE);
    }
    M5.Lcd.fillCircle(cx, cy, r - 20, TFT_BLACK);
    M5.Lcd.setTextColor(TFT_WHITE, TFT_BLACK);
    M5.Lcd.setTextSize(3);
    M5.Lcd.drawCentreString(String((int)humidity) + "%", cx, cy - 10);
}

void updateHumidityPie(float humidity) {
    if (abs(humidity - lastHumidity) < 1.0) return;
    lastHumidity = humidity;
    M5.Lcd.drawString("Humidity", 525, 345);
    drawHumidityPie(600, 525, 120, humidity);
}