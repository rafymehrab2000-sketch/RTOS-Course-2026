/*
 * RTS Final Project - "Simon Says" Memory Game with FreeRTOS
 * Author : Md Mehrab Hasan Rafy (solo project, approved by the lecturer)
 * Board  : ESP32-S3 DevKitC-1 (Wokwi or real hardware), Arduino IDE 2.x
 *
 * The game shows a growing sequence of coloured LEDs + tones.
 * The player repeats it with 4 buttons. Correct -> next level.
 * Wrong button -> GAME OVER. No answer within 5 s -> TIMEOUT.
 * START/RESET button starts a new game at any time.
 *
 * FreeRTOS design (see README):
 *   InputTask    (prio 3) - scans buttons every 10 ms, debounces, sends ButtonEvent -> inputQueue
 *   GameTask     (prio 2) - game state machine, waits on inputQueue with a timeout,
 *                           sends FeedbackCmd -> feedbackQueue, writes LCD line 1
 *   FeedbackTask (prio 2) - plays LED + buzzer commands from feedbackQueue
 *   StatusTask   (prio 1) - refreshes LCD line 2 (level / best / time left) every 250 ms
 *   lcdMutex   protects the LCD (shared by GameTask and StatusTask)
 *   stateMutex protects the shared game status (written by GameTask, read by StatusTask)
 */
#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ------------------------------ Pins ---------------------------------------
const uint8_t BTN_PINS[4] = {4, 5, 6, 7};        // red, green, blue, yellow buttons
const uint8_t LED_PINS[4] = {15, 16, 17, 18};    // red, green, blue, yellow LEDs
const uint8_t START_PIN   = 12;                  // START / RESET button
const uint8_t BUZZER_PIN  = 21;
const uint8_t SDA_PIN = 8, SCL_PIN = 9;          // I2C LCD 16x2 (ESP32-S3 default I2C pins)
const uint16_t TONES[4] = {262, 330, 392, 523};  // C4 E4 G4 C5
const char *COLOR_NAMES[4] = {"RED", "GREEN", "BLUE", "YELLOW"};

// ------------------------------ Settings -----------------------------------
const TickType_t SCAN_PERIOD   = pdMS_TO_TICKS(10);
const TickType_t ANSWER_TIMEOUT_MS = 5000;
const uint8_t    MAX_LEVEL     = 32;
const uint8_t    START_ID      = 4;               // button id used for START

// ------------------------------ Types --------------------------------------
struct ButtonEvent {          // InputTask -> GameTask
  uint8_t  id;                // 0..3 colour buttons, 4 = START
  uint32_t timeMs;
};
struct FeedbackCmd {          // GameTask -> FeedbackTask
  int8_t   led;               // 0..3, or -1 = all LEDs
  uint16_t freq;              // 0 = silent
  uint16_t durationMs;
};
enum GameState : uint8_t { IDLE, SHOWING, WAITING_INPUT, GAME_OVER };
struct GameStatus {           // shared between GameTask (writer) and StatusTask (reader)
  GameState state;
  uint8_t   level;
  uint8_t   best;
  uint32_t  deadlineMs;       // when the current answer times out
};

// ------------------------------ RTOS objects -------------------------------
QueueHandle_t     inputQueue;
QueueHandle_t     feedbackQueue;
SemaphoreHandle_t lcdMutex;
SemaphoreHandle_t stateMutex;
LiquidCrystal_I2C lcd(0x27, 16, 2);
GameStatus status = {IDLE, 0, 0, 0};

// ------------------------------ Helpers ------------------------------------
void lcdLine(uint8_t row, const char *text) {      // thread-safe LCD write
  char buf[17];
  snprintf(buf, sizeof(buf), "%-16s", text);        // pad to clear old characters
  if (xSemaphoreTake(lcdMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
    lcd.setCursor(0, row);
    lcd.print(buf);
    xSemaphoreGive(lcdMutex);                       // keep the critical section short
  }
}

void setStatus(GameState s, uint8_t level, uint32_t deadline) {
  xSemaphoreTake(stateMutex, portMAX_DELAY);
  status.state = s;
  status.level = level;
  if (level > status.best) status.best = level;
  status.deadlineMs = deadline;
  xSemaphoreGive(stateMutex);
}

void feedback(int8_t led, uint16_t freq, uint16_t ms) {
  FeedbackCmd c = {led, freq, ms};
  if (xQueueSend(feedbackQueue, &c, pdMS_TO_TICKS(50)) != pdTRUE) {
    Serial.println("[Game] feedback queue full - command dropped");
  }
}

void clearInputQueue() { xQueueReset(inputQueue); } // ignore presses made during the show

// ------------------------------ Tasks --------------------------------------
// Highest priority: user input must never be missed while other tasks are busy.
void InputTask(void *) {
  bool lastRaw[5] = {}, stable[5] = {};
  uint8_t sameCount[5] = {};
  const uint8_t pins[5] = {BTN_PINS[0], BTN_PINS[1], BTN_PINS[2], BTN_PINS[3], START_PIN};
  TickType_t lastWake = xTaskGetTickCount();

  for (;;) {
    for (uint8_t i = 0; i < 5; i++) {
      bool pressed = digitalRead(pins[i]) == LOW;          // INPUT_PULLUP -> LOW = pressed
      if (pressed == lastRaw[i]) { if (sameCount[i] < 3) sameCount[i]++; }
      else { sameCount[i] = 0; lastRaw[i] = pressed; }
      if (sameCount[i] == 3 && pressed != stable[i]) {     // stable for 30 ms = debounced
        stable[i] = pressed;
        if (pressed) {                                     // send only the press edge
          ButtonEvent ev = {i, millis()};
          if (xQueueSend(inputQueue, &ev, 0) != pdTRUE)
            Serial.println("[Input] queue full - press dropped");
        }
      }
    }
    vTaskDelayUntil(&lastWake, SCAN_PERIOD);               // exact 10 ms period
  }
}

void GameTask(void *) {
  uint8_t sequence[MAX_LEVEL];
  uint8_t level = 0;
  ButtonEvent ev;

  lcdLine(0, "SIMON (FreeRTOS)");
  lcdLine(1, "Press START");
  Serial.println("[Game] Ready - press START");

  for (;;) {
    // ---------- IDLE / GAME_OVER: wait for START ----------
    do { xQueueReceive(inputQueue, &ev, portMAX_DELAY); } while (ev.id != START_ID);

    Serial.println("[Game] New game");
    randomSeed(esp_random());
    level = 0;
    bool playing = true;

    while (playing) {
      // ---------- add one step and SHOW the sequence ----------
      sequence[level] = random(4);
      level++;
      setStatus(SHOWING, level, 0);
      char line[17]; snprintf(line, sizeof(line), "Level %u: watch", level);
      lcdLine(0, line);
      vTaskDelay(pdMS_TO_TICKS(600));

      uint16_t stepMs = level < 5 ? 450 : (level < 10 ? 330 : 240);  // gets faster
      for (uint8_t i = 0; i < level; i++) {
        feedback(sequence[i], TONES[sequence[i]], stepMs);
        vTaskDelay(pdMS_TO_TICKS(stepMs + 120));          // let FeedbackTask play it
      }
      clearInputQueue();

      // ---------- WAITING_INPUT: player repeats the sequence ----------
      snprintf(line, sizeof(line), "Level %u: repeat", level);
      lcdLine(0, line);
      for (uint8_t i = 0; i < level && playing; i++) {
        setStatus(WAITING_INPUT, level, millis() + ANSWER_TIMEOUT_MS);

        if (xQueueReceive(inputQueue, &ev, pdMS_TO_TICKS(ANSWER_TIMEOUT_MS)) != pdTRUE) {
          // ----- special situation 1: TIMEOUT -----
          Serial.printf("[Game] TIMEOUT at level %u\n", level);
          lcdLine(0, "TIMEOUT! 5s gone");
          feedback(-1, 150, 800);
          playing = false;
        } else if (ev.id == START_ID) {
          // ----- special situation 2: RESET during the game -----
          Serial.println("[Game] RESET by player");
          lcdLine(0, "RESET");
          xQueueSendToFront(inputQueue, &ev, 0);           // reuse the press to start again
          playing = false;
        } else if (ev.id != sequence[i]) {
          // ----- special situation 3: WRONG answer -----
          Serial.printf("[Game] WRONG: pressed %s, expected %s\n",
                        COLOR_NAMES[ev.id], COLOR_NAMES[sequence[i]]);
          snprintf(line, sizeof(line), "WRONG! was %s", COLOR_NAMES[sequence[i]]);
          lcdLine(0, line);
          feedback(-1, 120, 900);
          playing = false;
        } else {
          feedback(ev.id, TONES[ev.id], 180);              // correct press: echo it
          Serial.printf("[Game] correct %u/%u (%s)\n", i + 1, level, COLOR_NAMES[ev.id]);
        }
      }

      if (playing) {
        Serial.printf("[Game] Level %u complete\n", level);
        vTaskDelay(pdMS_TO_TICKS(400));
        if (level == MAX_LEVEL) { lcdLine(0, "YOU WIN!"); playing = false; }
      }
    }
    setStatus(GAME_OVER, level ? level - 1 : 0, 0);        // score = completed levels
    vTaskDelay(pdMS_TO_TICKS(1000));
    lcdLine(1, "Press START");
  }
}

// Same priority as GameTask: plays sounds while GameTask waits.
void FeedbackTask(void *) {
  FeedbackCmd c;
  for (;;) {
    if (xQueueReceive(feedbackQueue, &c, portMAX_DELAY) == pdTRUE) {
      for (uint8_t i = 0; i < 4; i++)
        digitalWrite(LED_PINS[i], (c.led == -1 || c.led == i) ? HIGH : LOW);
      if (c.freq) tone(BUZZER_PIN, c.freq);
      vTaskDelay(pdMS_TO_TICKS(c.durationMs));
      noTone(BUZZER_PIN);
      for (uint8_t i = 0; i < 4; i++) digitalWrite(LED_PINS[i], LOW);
    }
  }
}

// Lowest priority: purely cosmetic, may be delayed without harm.
void StatusTask(void *) {
  TickType_t lastWake = xTaskGetTickCount();
  for (;;) {
    GameStatus s;
    xSemaphoreTake(stateMutex, portMAX_DELAY);  // copy, then release quickly
    s = status;
    xSemaphoreGive(stateMutex);

    char line[17];
    if (s.state == WAITING_INPUT) {
      int32_t left = (int32_t)(s.deadlineMs - millis());
      if (left < 0) left = 0;
      snprintf(line, sizeof(line), "L%-2u Best%-2u T%lu.%lus", s.level, s.best,
               left / 1000, (left % 1000) / 100);
      lcdLine(1, line);
    } else if (s.state == SHOWING) {
      snprintf(line, sizeof(line), "L%-2u Best%-2u ...", s.level, s.best);
      lcdLine(1, line);
    } else if (s.state == GAME_OVER) {
      snprintf(line, sizeof(line), "Score %-2u Best %-2u", s.level, s.best);
      lcdLine(1, line);
    }
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(250));
  }
}

// ------------------------------ Setup --------------------------------------
void setup() {
  Serial.begin(115200);
  for (uint8_t i = 0; i < 4; i++) {
    pinMode(BTN_PINS[i], INPUT_PULLUP);
    pinMode(LED_PINS[i], OUTPUT);
  }
  pinMode(START_PIN, INPUT_PULLUP);
  pinMode(BUZZER_PIN, OUTPUT);

  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.beginTransmission(0x27);
  Serial.println(Wire.endTransmission() == 0 ? "LCD found at 0x27" : "LCD NOT found at 0x27");
  lcd.init();
  lcd.backlight();

  inputQueue    = xQueueCreate(10, sizeof(ButtonEvent));
  feedbackQueue = xQueueCreate(10, sizeof(FeedbackCmd));
  lcdMutex      = xSemaphoreCreateMutex();
  stateMutex    = xSemaphoreCreateMutex();
  if (!inputQueue || !feedbackQueue || !lcdMutex || !stateMutex) {
    Serial.println("FATAL: could not create queue/mutex");
    while (true) vTaskDelay(portMAX_DELAY);
  }

  bool ok = true;
  ok = ok && xTaskCreatePinnedToCore(InputTask,    "Input",    3072, NULL, 3, NULL, 1) == pdPASS;
  ok = ok && xTaskCreatePinnedToCore(GameTask,     "Game",     4096, NULL, 2, NULL, 1) == pdPASS;
  ok = ok && xTaskCreatePinnedToCore(FeedbackTask, "Feedback", 3072, NULL, 2, NULL, 1) == pdPASS;
  ok = ok && xTaskCreatePinnedToCore(StatusTask,   "Status",   3072, NULL, 1, NULL, 1) == pdPASS;
  Serial.println(ok ? "All 4 tasks started" : "FATAL: task creation failed");
}

void loop() {
  vTaskDelete(NULL);   // all work is done in FreeRTOS tasks
}
