/*
Real Time Systems (4_EFS8050) - Lecture 12: Multicore Systems
Assignment: Dual-Core Data Acquisition and Processing

Board: ESP32-S3 DevKitC-1 (Wokwi or real board)
Serial Monitor: 115200 baud

Based on the lecture demo (https://wokwi.com/projects/481405643761155073).

Architecture:

  Producer Task (Core 0) --[ FreeRTOS queue of SensorReading ]--> Consumer Task (Core 1)
                                                                       |
                                                                       | writes (mutex)
                                                                       v
                                                              SharedStatistics
                                                                       ^
                                                                       | reads (same mutex)
                                                               Monitor = Arduino loop()

EXTENSIONS beyond the lecture demo:
  1. Threshold alarm: the consumer counts readings above ALARM_THRESHOLD_C
     and reports ALARM / alarm cleared when the state changes.
  2. Dropped-sample counter: the producer counts readings it could not queue.
     The count is shared with the monitor (protected by the same mutex).
  3. Different simulated signal: a slow sine wave (22-28 C) plus small
     pseudo-random noise, instead of the stepped ramp.
  4. Controlled consumer delay (CONSUMER_EXTRA_DELAY_MS) to demonstrate
     queue pressure: set it above the producer period to watch the queue
     fill up and samples get dropped.
*/

#include <Arduino.h>
#include <math.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

// ------------------------------------------------------------
// Configuration
// ------------------------------------------------------------

constexpr UBaseType_t QUEUE_LENGTH          = 8;
constexpr uint32_t    PRODUCER_PERIOD_MS    = 500;
constexpr uint32_t    QUEUE_WAIT_MS         = 100;
constexpr uint32_t    MUTEX_WAIT_MS         = 50;
constexpr uint32_t    MONITOR_PERIOD_MS     = 3000;
constexpr uint32_t    PRODUCER_STACK        = 4096;
constexpr uint32_t    CONSUMER_STACK        = 4096;

constexpr float       ALARM_THRESHOLD_C     = 27.0f;  // extension 1

// Extension 4: 0 = normal. Try 700 (> producer period) to create queue pressure.
constexpr uint32_t    CONSUMER_EXTRA_DELAY_MS = 0;

// ------------------------------------------------------------
// Data transferred through the queue
// ------------------------------------------------------------

struct SensorReading {
  uint32_t   sequence;
  float      value;        // simulated temperature in C
  TickType_t producedAt;
};

// ------------------------------------------------------------
// Shared data (written by consumer + producer, read by monitor)
// ------------------------------------------------------------

struct SharedStatistics {
  uint32_t sampleCount;
  float    sum;
  float    runningAverage;
  float    minimum;
  float    maximum;
  uint32_t alarmCount;     // extension 1: readings above threshold
  bool     alarmActive;    // extension 1: current alarm state
  uint32_t droppedCount;   // extension 2: readings the producer could not queue
};

QueueHandle_t     readingQueue    = nullptr;
SemaphoreHandle_t statisticsMutex = nullptr;

SharedStatistics statistics = {0, 0.0f, 0.0f, 0.0f, 0.0f, 0, false, 0};

// ------------------------------------------------------------
// Helpers
// ------------------------------------------------------------

void fatalError(const char *message) {
  Serial.printf("FATAL: %s\n", message);
  Serial.flush();
  while (true) {
    delay(1000);
  }
}

// Extension 3: slow sine wave between 22 and 28 C plus +-0.2 C noise.
// One full period = 40 samples = 20 s at 500 ms per sample.
float makeSimulatedReading(uint32_t sequence) {
  const float base  = 25.0f;
  const float amp   = 3.0f;
  const float phase = 2.0f * PI * static_cast<float>(sequence % 40U) / 40.0f;
  const float noise = static_cast<float>(random(-20, 21)) / 100.0f;
  return base + amp * sinf(phase) + noise;
}

// ============================================================
// TASK 1: SENSOR PRODUCER - pinned to Core 0
// ============================================================

void sensorProducerTask(void *parameter) {
  (void)parameter;
  uint32_t sequence = 0;
  TickType_t lastWake = xTaskGetTickCount();

  for (;;) {
    SensorReading reading;
    reading.sequence   = sequence++;
    reading.value      = makeSimulatedReading(reading.sequence);
    reading.producedAt = xTaskGetTickCount();

    // The producer only talks to the consumer through the queue.
    if (xQueueSend(readingQueue, &reading, pdMS_TO_TICKS(QUEUE_WAIT_MS)) == pdPASS) {
      Serial.printf("[Producer | Core %d] seq=%lu value=%.2f queued=%u\n",
                    xPortGetCoreID(),
                    static_cast<unsigned long>(reading.sequence),
                    reading.value,
                    static_cast<unsigned>(uxQueueMessagesWaiting(readingQueue)));
    } else {
      // Extension 2: count the dropped sample (short critical section).
      uint32_t dropped = 0;
      if (xSemaphoreTake(statisticsMutex, pdMS_TO_TICKS(MUTEX_WAIT_MS)) == pdTRUE) {
        statistics.droppedCount++;
        dropped = statistics.droppedCount;
        xSemaphoreGive(statisticsMutex);
      }
      // Print AFTER releasing the mutex.
      Serial.printf("[Producer | Core %d] queue full, DROPPED seq=%lu (total dropped=%lu)\n",
                    xPortGetCoreID(),
                    static_cast<unsigned long>(reading.sequence),
                    static_cast<unsigned long>(dropped));
    }

    // Fixed period, no drift.
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(PRODUCER_PERIOD_MS));
  }
}

// ============================================================
// TASK 2: DATA CONSUMER - pinned to Core 1
// ============================================================

void dataConsumerTask(void *parameter) {
  (void)parameter;
  SensorReading reading;

  for (;;) {
    // Blocks while the queue is empty (no polling).
    if (xQueueReceive(readingQueue, &reading, portMAX_DELAY) != pdPASS) {
      continue;
    }

    SharedStatistics snapshot;
    bool updated = false;
    bool alarmChanged = false;

    // ---- critical section: keep it short, no printing ----
    if (xSemaphoreTake(statisticsMutex, pdMS_TO_TICKS(MUTEX_WAIT_MS)) == pdTRUE) {
      if (statistics.sampleCount == 0) {
        statistics.minimum = reading.value;
        statistics.maximum = reading.value;
      } else {
        if (reading.value < statistics.minimum) statistics.minimum = reading.value;
        if (reading.value > statistics.maximum) statistics.maximum = reading.value;
      }

      statistics.sampleCount++;
      statistics.sum += reading.value;
      statistics.runningAverage = statistics.sum / statistics.sampleCount;

      // Extension 1: threshold alarm with state change detection.
      const bool above = reading.value > ALARM_THRESHOLD_C;
      if (above) statistics.alarmCount++;
      if (above != statistics.alarmActive) {
        statistics.alarmActive = above;
        alarmChanged = true;
      }

      snapshot = statistics;  // consistent copy while protected
      updated = true;
      xSemaphoreGive(statisticsMutex);
    }
    // ---- end of critical section ----

    if (updated) {
      Serial.printf("[Consumer | Core %d] seq=%lu value=%.2f avg=%.2f min=%.2f max=%.2f count=%lu\n",
                    xPortGetCoreID(),
                    static_cast<unsigned long>(reading.sequence),
                    reading.value,
                    snapshot.runningAverage,
                    snapshot.minimum,
                    snapshot.maximum,
                    static_cast<unsigned long>(snapshot.sampleCount));
      if (alarmChanged) {
        if (snapshot.alarmActive) {
          Serial.printf("[Consumer | Core %d] *** ALARM: %.2f C > %.1f C (seq=%lu) ***\n",
                        xPortGetCoreID(), reading.value, ALARM_THRESHOLD_C,
                        static_cast<unsigned long>(reading.sequence));
        } else {
          Serial.printf("[Consumer | Core %d] alarm cleared (seq=%lu)\n",
                        xPortGetCoreID(), static_cast<unsigned long>(reading.sequence));
        }
      }
    } else {
      Serial.printf("[Consumer | Core %d] mutex timeout for seq=%lu\n",
                    xPortGetCoreID(), static_cast<unsigned long>(reading.sequence));
    }

    // Extension 4: optional artificial processing time (outside the mutex).
    if (CONSUMER_EXTRA_DELAY_MS > 0) {
      vTaskDelay(pdMS_TO_TICKS(CONSUMER_EXTRA_DELAY_MS));
    }
  }
}

// ============================================================
// SETUP
// ============================================================

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println();
  Serial.println("Dual-Core Data Pipeline - producer/consumer/monitor + alarm + drop counter");
  Serial.printf("setup() is running on core %d\n", xPortGetCoreID());
  Serial.printf("Alarm threshold = %.1f C, consumer extra delay = %lu ms\n",
                ALARM_THRESHOLD_C, static_cast<unsigned long>(CONSUMER_EXTRA_DELAY_MS));

  randomSeed(esp_random());

  readingQueue = xQueueCreate(QUEUE_LENGTH, sizeof(SensorReading));
  if (readingQueue == nullptr) {
    fatalError("Could not create reading queue");
  }

  statisticsMutex = xSemaphoreCreateMutex();
  if (statisticsMutex == nullptr) {
    vQueueDelete(readingQueue);
    readingQueue = nullptr;
    fatalError("Could not create statistics mutex");
  }

  // Consumer first, so it is already waiting when data arrives.
  BaseType_t consumerCreated = xTaskCreatePinnedToCore(
      dataConsumerTask, "DataConsumer", CONSUMER_STACK, nullptr, 2, nullptr, 1);
  if (consumerCreated != pdPASS) {
    fatalError("Could not create consumer task on Core 1");
  }

  BaseType_t producerCreated = xTaskCreatePinnedToCore(
      sensorProducerTask, "SensorProducer", PRODUCER_STACK, nullptr, 2, nullptr, 0);
  if (producerCreated != pdPASS) {
    fatalError("Could not create producer task on Core 0");
  }

  Serial.println("Tasks created. Watch the core IDs below.");
}

// ============================================================
// MONITOR - Arduino loop()
// Reads SharedStatistics with the SAME mutex as the consumer.
// ============================================================

void loop() {
  static uint32_t lastMonitorTime = 0;

  if (millis() - lastMonitorTime >= MONITOR_PERIOD_MS) {
    lastMonitorTime = millis();

    SharedStatistics snapshot;
    bool copied = false;

    if (xSemaphoreTake(statisticsMutex, pdMS_TO_TICKS(MUTEX_WAIT_MS)) == pdTRUE) {
      snapshot = statistics;  // copy the whole structure while protected
      copied = true;
      xSemaphoreGive(statisticsMutex);
    }

    // Print AFTER releasing the mutex.
    if (copied) {
      Serial.printf("[Monitor  | Core %d] count=%lu avg=%.2f min=%.2f max=%.2f "
                    "alarms=%lu alarm=%s dropped=%lu queue=%u/%u\n",
                    xPortGetCoreID(),
                    static_cast<unsigned long>(snapshot.sampleCount),
                    snapshot.runningAverage,
                    snapshot.minimum,
                    snapshot.maximum,
                    static_cast<unsigned long>(snapshot.alarmCount),
                    snapshot.alarmActive ? "ON" : "off",
                    static_cast<unsigned long>(snapshot.droppedCount),
                    static_cast<unsigned>(uxQueueMessagesWaiting(readingQueue)),
                    static_cast<unsigned>(QUEUE_LENGTH));
    } else {
      Serial.printf("[Monitor  | Core %d] mutex timeout\n", xPortGetCoreID());
    }
  }

  delay(10);  // loop() should not busy-spin
}
