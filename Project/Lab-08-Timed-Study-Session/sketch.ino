// Lecture 8 assignment: Timed Study Session
// ESP32-S3-DevKitC-1 + SSD1306 OLED (I2C 0x3C) + onboard addressable RGB LED.
// Serial Monitor 115200 baud. Send "s" to start a 10-second session.
//
// Structure:
//   - auto-reload software timer, 1000 ms  -> notifies the app task: "update"
//   - one-shot software timer, 10000 ms    -> notifies the app task: "complete"
//   - application task: Serial input, session state, OLED and LED
// Timer callbacks only set a notification bit. They do not print, draw or block.

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"

// ---------- Hardware ----------
static const int OLED_SDA = 8;           // ESP32-S3 default I2C pins (Wire)
static const int OLED_SCL = 9;
static const uint8_t OLED_ADDR = 0x3C;
static const int SCREEN_W = 128, SCREEN_H = 64;
Adafruit_SSD1306 display(SCREEN_W, SCREEN_H, &Wire, -1);

// Onboard addressable RGB LED (WS2812). In the Wokwi ESP32-S3-DevKitC-1 it is on
// GPIO 38 (as on DevKitC-1 v1.1 boards). Tested: RGB_BUILTIN (GPIO 48) did not
// light the LED in Wokwi. On a v1.0 board, change this to 48.
static const int LED_RGB = 38;

// ---------- Session settings ----------
static const uint32_t SESSION_MS = 10000;
static const uint32_t UPDATE_MS  = 1000;

// Different notification bits for the two events
static const uint32_t EVT_UPDATE   = (1UL << 0);
static const uint32_t EVT_COMPLETE = (1UL << 1);

TimerHandle_t updateTimer  = nullptr;    // auto-reload
TimerHandle_t sessionTimer = nullptr;    // one-shot
TaskHandle_t  appTaskHandle = nullptr;

// Owned only by the application task
static bool     sessionActive = false;
static uint32_t sessionStartMs = 0;
static int      lastShownSeconds = -1;

// ---------- Timer callbacks (run in the timer service task) ----------
void updateTimerCallback(TimerHandle_t) {
  xTaskNotify(appTaskHandle, EVT_UPDATE, eSetBits);     // short, non-blocking
}

void sessionTimerCallback(TimerHandle_t) {
  xTaskNotify(appTaskHandle, EVT_COMPLETE, eSetBits);   // short, non-blocking
}

// ---------- Helpers used by the application task ----------
void ledOn()  { rgbLedWrite(LED_RGB, 0, 0, 60); }       // blue, moderate brightness
void ledOff() { rgbLedWrite(LED_RGB, 0, 0, 0); }

// Two text lines: a title (size 2) and a message (size 1).
void showScreen(const char *title, const char *message) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);
  display.setCursor(0, 8);
  display.println(title);
  display.setTextSize(1);
  display.setCursor(0, 44);
  display.println(message);
  display.display();
}

void showReady()    { showScreen("Ready", "Send s to start"); }
void showComplete() { showScreen("Done", "Session complete"); }

void showRemaining(int seconds) {
  char text[24];
  snprintf(text, sizeof(text), "Remaining: %d s", seconds);
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 8);
  display.println("Session running");
  display.setTextSize(1);
  display.setCursor(0, 44);
  display.println(text);
  display.display();
  lastShownSeconds = seconds;
}

// Remaining time is calculated from elapsed time, not by counting events.
int remainingSeconds() {
  uint32_t elapsed = millis() - sessionStartMs;
  if (elapsed >= SESSION_MS) return 0;
  return (int)((SESSION_MS - elapsed + 999) / 1000);    // round up: 10..1
}

void fatal(const char *msg) {
  Serial.println(msg);
  while (true) vTaskDelay(pdMS_TO_TICKS(1000));
}

void startSession() {
  // Clear old notification bits so a late event from the previous session is ignored.
  ulTaskNotifyValueClear(nullptr, 0xFFFFFFFFUL);

  // Record the start time and start both timers first, so the slow OLED
  // update below does not shift the session timing.
  sessionStartMs = millis();
  if (xTimerStart(sessionTimer, pdMS_TO_TICKS(100)) != pdPASS ||
      xTimerStart(updateTimer,  pdMS_TO_TICKS(100)) != pdPASS) {
    xTimerStop(updateTimer, 0);
    xTimerStop(sessionTimer, 0);
    Serial.println("ERROR: could not start timers, session not started");
    return;                                  // stay in the Ready state
  }
  sessionActive = true;
  ledOn();
  showRemaining(10);
  Serial.printf("[%lu ms] Session started, LED on, Remaining: 10 s\n", millis());
}

void finishSession() {
  if (xTimerStop(updateTimer, pdMS_TO_TICKS(100)) != pdPASS)
    Serial.println("WARNING: could not stop update timer");
  sessionActive = false;
  ledOff();
  showComplete();
  Serial.printf("[%lu ms] Session complete after %lu ms, LED off\n",
                millis(), millis() - sessionStartMs);
}

// ---------- Application task ----------
void appTask(void *) {
  while (true) {
    uint32_t events = 0;
    // Wait for timer events, but at most 20 ms so Serial input is still checked.
    xTaskNotifyWait(0, 0xFFFFFFFFUL, &events, pdMS_TO_TICKS(20));

    // Completion first: if both bits arrive together, the update is ignored.
    if ((events & EVT_COMPLETE) && sessionActive) {
      finishSession();
    } else if ((events & EVT_UPDATE) && sessionActive) {
      int sec = remainingSeconds();
      if (sec > 0 && sec != lastShownSeconds) {
        showRemaining(sec);
        Serial.printf("[%lu ms] Remaining: %d s\n", millis(), sec);
      }
    }
    // An update that arrives after completion is ignored because sessionActive is false.

    while (Serial.available() > 0) {
      char c = (char)Serial.read();
      if (c != 's') continue;                    // ignore other characters and line endings
      if (sessionActive) {
        Serial.printf("[%lu ms] 's' ignored: session already running (Remaining: %d s)\n",
                      millis(), remainingSeconds());
      } else {
        startSession();
      }
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("Timed Study Session - send s to start");

  ledOff();

  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR))
    fatal("ERROR: SSD1306 not found at 0x3C. Check SDA/SCL wiring.");
  showReady();

  // Both timers are created dormant (not started here).
  updateTimer  = xTimerCreate("update",  pdMS_TO_TICKS(UPDATE_MS),  pdTRUE,  nullptr, updateTimerCallback);
  sessionTimer = xTimerCreate("session", pdMS_TO_TICKS(SESSION_MS), pdFALSE, nullptr, sessionTimerCallback);
  if (updateTimer == nullptr || sessionTimer == nullptr)
    fatal("ERROR: timer creation failed");

  if (xTaskCreate(appTask, "app", 4096, nullptr, 2, &appTaskHandle) != pdPASS)
    fatal("ERROR: application task creation failed");

  Serial.println("Ready: timers created (dormant), LED off");
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));   // all work is done in appTask
}
