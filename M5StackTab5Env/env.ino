#include <M5Unified.hpp>
#include <Adafruit_BME680.h>
#include <FastLED.h>
#include <Wire.h>
#include <images.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

#define LED_PIN              0
#define NUM_LEDS             37 * 2
#define BRIGHTNESS           10
#define SEALEVELPRESSURE_HPA (1013.25)

#define PICKER_X  450
#define PICKER_Y  150
#define PICKER_W  560
#define PICKER_H  60
#define PREVIEW_X 600
#define PREVIEW_Y 300
#define PREVIEW_R 80

const char* ssid      = "";
const char* password  = "";
const char* url       = "";
const char* openaiKey = "";

CRGB leds[NUM_LEDS];
Adafruit_BME680 bme;

enum State { STATE_MENU, STATE_FP, STATE_HR, STATE_SENS };
State currentState = STATE_MENU;

LGFX_Button btnFP, btnHR, btnSENS, btnGetQuote;

int w, h;
float lastHumidity             = -1;
unsigned long lastSensorUpdate = 0;
const unsigned long SENSOR_INTERVAL = 1000;

CRGB    selectedColor       = CRGB::Red;
bool    fpColorPickerActive  = false;
uint8_t currentBrightness    = BRIGHTNESS;


void drawMenu();
void drawFP();
void drawHR();
void drawSensorScreen();
void clearRightPanel(uint16_t color);
void drawRainbowBar();
void drawBrightnessBar(int brightness);
void applyColorToLEDs(CRGB color);
void handleFPTouch(int tx, int ty);
void updateSensorValues();
void updateHumidityPie(float humidity);
void drawHumidityPie(int cx, int cy, int r, float humidity);
void updateLEDs(float iaqPercent);
float calculateIAQPercent(float gas_resistance, float humidity);
void fetchSensorData();
void showMotivationalQuote();
void displayQuote(String quote);

void display_info(int x = 450,int y = 700){
    M5.Lcd.setTextColor(TFT_BLACK, TFT_WHITE);
    M5.Lcd.setTextSize(2.5);
    M5.Lcd.drawString("Facultatea: Inginerie Mecanica si Electrica ", 450, 400);
    M5.Lcd.drawString("Departament: Automatica Calculatoare si Electronica", 450, 420);
    M5.Lcd.drawString("Specializarea: Calculatoare", 450, 440);
    M5.Lcd.drawString("Grupa: 10217", 450, 460);
    M5.Lcd.drawString("Profesor coordonator: Conf. Dr. Ing. Cosmina Rosca", 450, 480);
    M5.Lcd.drawString("Studenti: Bostiog Ianis Andrei, Pirvan Ioan David ", 450, 500);
}

float calculateIAQPercent(float gas_resistance, float humidity) {
    static float gasBaseline   = 0;
    static int   readingsCount = 0;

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

    return constrain((gasScore * 0.75) + (humScore * 0.25), 0, 100);
}

void updateLEDs(float iaqPercent) {
    CRGB color;
    if      (iaqPercent > 80) color = CRGB::Green;
    else if (iaqPercent > 60) color = CRGB::Yellow;
    else if (iaqPercent > 40) color = CRGB::Orange;
    else                      color = CRGB::Red;

    fill_solid(leds, NUM_LEDS, color);
    FastLED.show();
}

void applyColorToLEDs(CRGB color) {
    fill_solid(leds, NUM_LEDS, color);
    FastLED.show();
}

void fetchSensorData() {
    if (WiFi.status() != WL_CONNECTED) return;
    if (!bme.performReading()) return;

    StaticJsonDocument<256> doc;
    doc["Temperature"]   = bme.temperature;
    doc["Humidity"]      = bme.humidity;
    doc["Pressure"]      = bme.pressure / 100.0;
    doc["GasResistance"] = bme.gas_resistance;
    doc["Altitude"]      = bme.readAltitude(SEALEVELPRESSURE_HPA);
    doc["AirQuality"]    = calculateIAQPercent(bme.gas_resistance, bme.humidity);

    String jsonPayload;
    serializeJson(doc, jsonPayload);

    HTTPClient http;
    http.begin(url);
    http.addHeader("Content-Type", "application/json");
    int httpCode = http.POST(jsonPayload);
    if (httpCode > 0) Serial.println(http.getString());
    else Serial.printf("HTTP POST Error: %d\n", httpCode);
    http.end();
}

void sensorTask(void* pvParameters) {
    while (true) {
        fetchSensorData();
        vTaskDelay(pdMS_TO_TICKS(900000));
    }
}
void setup() {
    auto cfg = M5.config();
    M5.begin(cfg);
    M5.Lcd.setBrightness(25);
    Serial.begin(115200);

    WiFi.begin(ssid, password);
    Serial.print("Conectare la Wi-Fi");
    while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
    Serial.println("\nConectat! IP: " + WiFi.localIP().toString());

    FastLED.addLeds<WS2812B, LED_PIN, GRB>(leds, NUM_LEDS);
    FastLED.setBrightness(BRIGHTNESS);
    FastLED.clear();
    FastLED.show();

    fill_solid(leds, NUM_LEDS, CRGB::Red);   FastLED.show(); delay(500);
    fill_solid(leds, NUM_LEDS, CRGB::Green); FastLED.show(); delay(500);
    fill_solid(leds, NUM_LEDS, CRGB::Blue);  FastLED.show(); delay(500);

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

    xTaskCreate(sensorTask, "Sensor Task", 4096, NULL, 1, NULL);
}

void loop() {
    M5.update();
    auto t = M5.Touch.getDetail();

    if (t.wasPressed()) {

        btnFP.press(btnFP.contains(t.x, t.y));
        btnHR.press(btnHR.contains(t.x, t.y));
        btnSENS.press(btnSENS.contains(t.x, t.y));

        if (btnFP.justPressed()) {
            currentState = STATE_FP;
            fpColorPickerActive = false;
            drawFP();
        }

        if (btnHR.justPressed()) {
            currentState = STATE_HR;
            fpColorPickerActive = false;
            drawHR();
        }

        if (btnSENS.justPressed()) {
            currentState = STATE_SENS;
            fpColorPickerActive = false;
            lastHumidity = -1;
            lastSensorUpdate = 0;
            drawSensorScreen();
        }

        if (currentState == STATE_HR && btnGetQuote.contains(t.x, t.y)) {
            showMotivationalQuote();
        }

        if (currentState == STATE_FP) {
            handleFPTouch(t.x, t.y);
        }
    }

    if (t.isPressed() && currentState == STATE_FP) {
        handleFPTouch(t.x, t.y);
    }

    if (currentState == STATE_SENS) {
        unsigned long now = millis();
        if (now - lastSensorUpdate >= SENSOR_INTERVAL) {
            lastSensorUpdate = now;
            updateSensorValues();
        }
    }
}

void drawMenu() {
    M5.Lcd.fillRect(0, 0, 425, 720, TFT_WHITE);

    btnFP.initButton(&M5.Lcd,   200, 250, 350, 100, TFT_WHITE, TFT_BLUE, TFT_WHITE, "Unit HEX",    3); btnFP.drawButton();
    btnHR.initButton(&M5.Lcd,   200, 375, 350, 100, TFT_WHITE, TFT_BLUE, TFT_WHITE, "Quote",  3); btnHR.drawButton();
    btnSENS.initButton(&M5.Lcd, 200, 500, 350, 100, TFT_WHITE, TFT_BLUE, TFT_WHITE, "ENV Sensors", 3); btnSENS.drawButton();

    M5.Lcd.drawPng(contec_banner, contec_banner_len, 0,   0, 0, 0, 0, 0, 1.25, 1.25);
    M5.Lcd.drawPng(contec_logo,   contec_logo_len,   0, 610, 0, 0, 0, 0, 0.5,  0.5);
}

void clearRightPanel(uint16_t color) {
    M5.Lcd.fillRect(425, 0, 855, 720, color);
}

void drawSensorScreen() {
    clearRightPanel(TFT_WHITE);
    M5.Lcd.setTextColor(TFT_BLACK, TFT_WHITE);
    M5.Lcd.setTextSize(3);
    M5.Lcd.drawString("BME688 SENSOR", 450, 20);
    display_info();
}

void updateSensorValues() {
    if (!bme.performReading()) return;
    float altitude   = bme.readAltitude(SEALEVELPRESSURE_HPA);
    float iaqPercent = calculateIAQPercent(bme.gas_resistance, bme.humidity);

    M5.Lcd.setTextColor(TFT_BLACK, TFT_WHITE);
    M5.Lcd.setTextSize(2);
    M5.Lcd.setCursor(450,  90); M5.Lcd.printf("Temp:        %.2f C",    bme.temperature);
    M5.Lcd.setCursor(450, 130); M5.Lcd.printf("Humidity:    %.2f %%",   bme.humidity);
    M5.Lcd.setCursor(450, 170); M5.Lcd.printf("Pressure:    %.2f hPa",  bme.pressure / 100.0);
    M5.Lcd.setCursor(450, 210); M5.Lcd.printf("Gas:         %.2f KOhm", bme.gas_resistance / 1000.0);
    M5.Lcd.setCursor(450, 250); M5.Lcd.printf("Altitude:    %.2f m",    altitude);
    M5.Lcd.setCursor(450, 290); M5.Lcd.printf("Air Quality: %.0f %%",   iaqPercent);

    updateLEDs(iaqPercent);
    updateHumidityPie(bme.humidity);
}

void drawHumidityPie(int cx, int cy, int r, float humidity) {
    humidity = constrain(humidity, 0, 100);
    int angle = (int)(humidity * 360.0 / 100.0);

    M5.Lcd.fillCircle(cx, cy, r, TFT_DARKGREY);
    for (int i = 0; i < angle; i++) {
        float rad = (i - 90) * DEG_TO_RAD;
        M5.Lcd.drawLine(cx, cy, cx + cos(rad) * r, cy + sin(rad) * r, TFT_BLUE);
    }
    M5.Lcd.fillCircle(cx, cy, r - 20, TFT_WHITE);
    M5.Lcd.setTextColor(TFT_BLACK, TFT_WHITE);
    M5.Lcd.setTextSize(3);
    M5.Lcd.drawString("Humidity", 940, 40);
    M5.Lcd.drawCentreString(String((int)humidity) + "%", cx, cy - 10);
}

void updateHumidityPie(float humidity) {
    if (abs(humidity - lastHumidity) < 1.0) return;
    lastHumidity = humidity;
    drawHumidityPie(1000, 200, 120, humidity);
}

void drawFP() {
    clearRightPanel(TFT_WHITE);
    fpColorPickerActive = true;

    M5.Lcd.setTextColor(TFT_BLACK, TFT_WHITE);
    M5.Lcd.setTextSize(3);
    M5.Lcd.drawString("LED COLOR PICKER", 450, 60);

    drawRainbowBar();
    applyColorToLEDs(selectedColor);
    display_info();
}

void drawRainbowBar() {
    M5.Lcd.setTextColor(TFT_BLACK, TFT_WHITE);
    M5.Lcd.setTextSize(2);
    M5.Lcd.drawString("Selecteaza culoarea:", PICKER_X, PICKER_Y - 35);
    M5.Lcd.drawRect(PICKER_X - 2, PICKER_Y - 2, PICKER_W + 4, PICKER_H + 4, TFT_BLACK);

    for (int i = 0; i < PICKER_W; i++) {
        CHSV hsv((float)i / PICKER_W * 255, 255, 255);
        CRGB rgb;
        hsv2rgb_rainbow(hsv, rgb);
        M5.Lcd.drawFastVLine(PICKER_X + i, PICKER_Y, PICKER_H, M5.Lcd.color565(rgb.r, rgb.g, rgb.b));
    }

    M5.Lcd.drawString("Luminozitate:", PICKER_X, PICKER_Y + PICKER_H + 20);
    drawBrightnessBar(currentBrightness);
}

void drawBrightnessBar(int brightness) {
    int by = PICKER_Y + PICKER_H + 50;
    M5.Lcd.drawRect(PICKER_X - 2, by - 2, PICKER_W + 4, 44, TFT_BLACK);

    for (int i = 0; i < PICKER_W; i++) {
        uint8_t val = map(i, 0, PICKER_W, 0, 255);
        M5.Lcd.drawFastVLine(PICKER_X + i, by, 40, M5.Lcd.color565(val, val, val));
    }

    int indicatorX = PICKER_X + map(brightness, 0, 255, 0, PICKER_W);
    M5.Lcd.drawFastVLine(indicatorX, by - 5, 50, TFT_WHITE);
}

void handleFPTouch(int tx, int ty) {
    int brightnessBarY       = PICKER_Y + PICKER_H + 50;
    const int MIN_BRIGHTNESS = 45;

    if (tx >= PICKER_X && tx <= PICKER_X + PICKER_W &&
        ty >= PICKER_Y && ty <= PICKER_Y + PICKER_H) {

        float hue = (float)(tx - PICKER_X) / PICKER_W;
        CHSV  hsv(hue * 255, 255, currentBrightness);
        CRGB  rgb;
        hsv2rgb_rainbow(hsv, rgb);
        selectedColor = rgb;

        applyColorToLEDs(selectedColor);
        drawRainbowBar();
        M5.Lcd.drawFastVLine(tx, PICKER_Y - 5, PICKER_H + 10, TFT_WHITE);
    }

    if (tx >= PICKER_X && tx <= PICKER_X + PICKER_W &&
        ty >= brightnessBarY && ty <= brightnessBarY + 40) {

        currentBrightness = constrain(map(tx - PICKER_X, 0, PICKER_W, 0, 255), MIN_BRIGHTNESS, 255);
        FastLED.setBrightness(currentBrightness);
        FastLED.show();
        drawBrightnessBar(currentBrightness);
    }
}

void drawHR() {
    clearRightPanel(TFT_WHITE);
    M5.Lcd.setTextColor(TFT_BLACK, TFT_WHITE);
    M5.Lcd.setTextSize(5);
    M5.Lcd.drawString("AI Motivational Quote", 520, 50);

    btnGetQuote.initButton(&M5.Lcd, 820, 340, 420, 70,
                           TFT_WHITE, TFT_BLUE, TFT_WHITE, "Motiveaza!", 2);
    btnGetQuote.drawButton();
    display_info();
}

void displayQuote(String quote) {
    M5.Lcd.fillRect(425, 100, 855, 510, TFT_WHITE);
    M5.Lcd.setTextColor(TFT_BLACK, TFT_WHITE);
    M5.Lcd.setTextSize(3);

    const int startX       = 435;
    const int charWidth    = 18;
    const int lineHeight   = 30;
    const int maxY         = 590;
    const int charsPerLine = (1270 - startX) / charWidth;

    int cursorY = 130;

    while (quote.length() > 0 && cursorY < maxY) {
        String line = "";

        if ((int)quote.length() <= charsPerLine) {
            line  = quote;
            quote = "";
        } else {
            int cutAt = charsPerLine;
            while (cutAt > 0 && quote.charAt(cutAt) != ' ') cutAt--;
            if (cutAt == 0) cutAt = charsPerLine;

            line  = quote.substring(0, cutAt);
            quote = quote.substring(cutAt + 1);
        }

        M5.Lcd.setCursor(startX, cursorY);
        M5.Lcd.print(line);
        cursorY += lineHeight;
    }

    btnGetQuote.drawButton();
}

void showMotivationalQuote() {
    if (WiFi.status() != WL_CONNECTED) return;

    M5.Lcd.fillRect(425, 90, 855, 510, TFT_WHITE);
    M5.Lcd.setTextColor(TFT_DARKGREY, TFT_WHITE);
    M5.Lcd.setTextSize(5);
    M5.Lcd.drawCentreString("Se incarca...", 855, 330);

    HTTPClient http;
    http.begin("https://api.openai.com/v1/chat/completions");
    http.addHeader("Content-Type", "application/json");
    http.addHeader("Authorization", String("Bearer ") + openaiKey);
    http.setTimeout(10000);

    String body = R"({
        "model": "gpt-4o-mini",
        "max_tokens": 80,
        "messages": [{"role": "user", "content": "Give me a short motivational quote in Romanian. Respond WITHOUT any diacritics (no special characters like a with comma, s with comma, etc). Only the quote, no explanation.Generate the message to have at least 20 words and make it unique.I don't want something basic."}]
    })";

    int    httpCode = http.POST(body);
    String quote    = "";

    if (httpCode == 200) {
        DynamicJsonDocument doc(2048);
        deserializeJson(doc, http.getString());
        quote = doc["choices"][0]["message"]["content"].as<String>();
        quote.trim();
    } else {
        quote = "Eroare la conectare. Incearca din nou.";
    }

    http.end();
    displayQuote(quote);
}
