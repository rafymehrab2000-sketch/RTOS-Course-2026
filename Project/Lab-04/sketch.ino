/*
 * Lecture 4 - Lab 1: Memory Detective
 * Real Time Systems (Savonia, 2026)
 *
 * Based on the in-class "Memory Watch" demo code from Moodle.
 * Goal: see how the task stack size affects the free heap on an ESP32.
 *
 * How to run the experiment:
 *   Run 1: TASK_STACK_SIZE = 4096  -> record the three heap values
 *   Run 2: TASK_STACK_SIZE = 8192  -> record the same three values
 *
 * Note: on the ESP32 (ESP-IDF FreeRTOS) the stack depth passed to
 * xTaskCreate() is given in BYTES, not in words.
 */

#include <Arduino.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Change this value between the two runs (4096 -> 8192)
#define TASK_STACK_SIZE 4096

TaskHandle_t taskAHandle = NULL;
TaskHandle_t taskBHandle = NULL;

// Print the current amount of free heap memory with a label
void printFreeHeap(const char* message)
{
  Serial.print(message);
  Serial.print(": ");
  Serial.print(xPortGetFreeHeapSize());
  Serial.println(" bytes");
}

// Task A: prints a message every 2 seconds
void taskA(void *parameter)
{
  while (1)
  {
    Serial.println("Task A is running");
    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}

// Task B: prints a message every 2 seconds
void taskB(void *parameter)
{
  while (1)
  {
    Serial.println("Task B is running");
    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}

void setup()
{
  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("=== RTOS Memory Demo ===");
  Serial.print("Task stack size: ");
  Serial.print(TASK_STACK_SIZE);
  Serial.println(" bytes");

  // 1. Check memory before creating our tasks
  printFreeHeap("Free heap before tasks");

  // 2. Create Task A
  Serial.println();
  Serial.println("Creating Task A...");

  BaseType_t resultA = xTaskCreate(
    taskA,            // task function
    "TaskA",          // task name
    TASK_STACK_SIZE,  // stack size (bytes on ESP32)
    NULL,             // parameter
    1,                // priority
    &taskAHandle      // task handle
  );

  if (resultA == pdPASS)
  {
    Serial.println("Task A created.");
  }
  else
  {
    Serial.println("Task A creation FAILED.");
  }

  printFreeHeap("Free heap after Task A");

  delay(1000);

  // 3. Create Task B
  Serial.println();
  Serial.println("Creating Task B...");

  BaseType_t resultB = xTaskCreate(
    taskB,
    "TaskB",
    TASK_STACK_SIZE,
    NULL,
    1,
    &taskBHandle
  );

  if (resultB == pdPASS)
  {
    Serial.println("Task B created.");
  }
  else
  {
    Serial.println("Task B creation FAILED.");
  }

  printFreeHeap("Free heap after Task B");

  Serial.println();
  Serial.println("=== Demo finished ===");
}

void loop()
{
  delay(1000);
}
