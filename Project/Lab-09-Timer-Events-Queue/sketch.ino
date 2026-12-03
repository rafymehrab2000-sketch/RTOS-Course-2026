// Lecture 9 assignment: Timer Events in a Queue
// ESP32-S3-DevKitC-1, Arduino-ESP32 core 3.x, Serial0 (UART port) at 115200 baud.
// No external wiring.
//
// A hardware timer interrupt runs every 100 ms. The ISR numbers each interrupt
// (1, 2, 3, ...) and sends a copy of the number to a 4-slot FreeRTOS queue.
// A task receives the numbers and prints one per line, then waits TASK_DELAY_MS.
//   Run A: TASK_DELAY_MS = 20   (task is faster than the interrupts)
//   Run B: TASK_DELAY_MS = 500  (task is slower than the interrupts)
// Timer setup follows the course demo (Demo 2, hardware-interrupt-demo2).

#include <Arduino.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

constexpr uint32_t TASK_DELAY_MS = 20;        // Run A: 20, Run B: 500
constexpr uint32_t TIMER_HZ      = 1000000;   // 1 MHz counter -> 1 tick = 1 us
constexpr uint64_t ALARM_TICKS   = 100000;    // 100 000 ticks = 100 ms
constexpr UBaseType_t QUEUE_LEN  = 4;         // four uint32_t slots

QueueHandle_t eventQueue   = nullptr;
TaskHandle_t  printTaskHandle = nullptr;
hw_timer_t   *eventTimer   = nullptr;

void ARDUINO_ISR_ATTR onTimer() {
    // The sequence counter belongs to the ISR only (static local variable).
    static uint32_t sequence = 0;
    ++sequence;                       // advanced on every ISR call, even if the queue is full

    BaseType_t taskWoken = pdFALSE;
    // Sends a copy of the number. If the queue is full this returns errQUEUE_FULL
    // immediately and the new item is dropped (an ISR must never wait).
    xQueueSendFromISR(eventQueue, &sequence, &taskWoken);

    if (taskWoken == pdTRUE) {
        portYIELD_FROM_ISR();         // switch to the woken task when the ISR ends
    }
}

void printTask(void *) {
    uint32_t received = 0;
    while (true) {
        if (xQueueReceive(eventQueue, &received, portMAX_DELAY) == pdTRUE) {
            Serial0.println(received);                  // one sequence number per line
            vTaskDelay(pdMS_TO_TICKS(TASK_DELAY_MS));   // simulated processing time
        }
    }
}

void setup() {
    Serial0.begin(115200);
    delay(200);
    Serial0.printf("Timer events in a queue: task delay %lu ms\n", (unsigned long)TASK_DELAY_MS);

    // 1. Queue and consumer task first ...
    eventQueue = xQueueCreate(QUEUE_LEN, sizeof(uint32_t));
    if (eventQueue == nullptr) {
        Serial0.println("Queue creation failed.");
        return;
    }
    if (xTaskCreate(printTask, "Printer", 4096, nullptr, 2, &printTaskHandle) != pdPASS) {
        Serial0.println("Task creation failed.");
        return;
    }

    // 2. ... then the hardware timer and its alarm.
    eventTimer = timerBegin(TIMER_HZ);
    if (eventTimer == nullptr) {
        Serial0.println("Timer creation failed.");
        return;
    }
    timerAttachInterrupt(eventTimer, onTimer);
    timerAlarm(eventTimer, ALARM_TICKS, true, 0);  // auto-reload, unlimited: every 100 ms
}

void loop() {
    delay(1000);
}
