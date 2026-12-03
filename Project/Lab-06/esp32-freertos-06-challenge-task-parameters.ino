/**
 * FreeRTOS Mutex Challenge - Protect a Task Parameter
 * Real Time Systems, Lecture 6 assignment (Savonia, 2026)
 *
 * Starter code: "FreeRTOS Mutex Challenge" by Shawn Hymel (DigiKey),
 * January 20, 2021, License: 0BSD.
 *
 * Problem in the starter code:
 *   setup() passes the ADDRESS of its local variable delay_arg to the
 *   blinkLED task, prints "Done!" and returns. After setup() returns, its
 *   local variables are no longer valid. If blinkLED has not copied the
 *   value yet, it may read garbage.
 *
 * Solution in this file (mutex handoff):
 *   1. setup() creates the mutex BEFORE creating the task.
 *   2. blinkLED takes the mutex, copies *parameters into its own local
 *      variable "num", and then gives the mutex back.
 *   3. After creating the task, setup() calls xSemaphoreTake(). It can only
 *      get the mutex when blinkLED has given it back, i.e. after the copy.
 *      Only then does setup() print "Done!" and return.
 *
 *   blinkLED is created with priority 2 (setup() runs at priority 1), so
 *   blinkLED starts immediately and is guaranteed to take the mutex before
 *   setup() tries to take it.
 *
 * Changes compared to the starter code:
 *   - delay_arg is an int (was long int) so it matches the int the task reads.
 *   - A mutex protects the parameter copy (the actual assignment).
 *   - blinkLED priority 1 -> 2 (see above).
 *   - Task stack 1024 -> 2048 bytes. 1024 also ran in the Wokwi test, but
 *     the task calls Serial.print(), so 2048 gives a safety margin.
 *   - The LED is an external LED on GPIO 4 with a 220 ohm resistor.
 */

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

// Use only core 1 for demo purposes
#if CONFIG_FREERTOS_UNICORE
  static const BaseType_t app_cpu = 0;
#else
  static const BaseType_t app_cpu = 1;
#endif

// Pins: external LED (with 220 ohm resistor) on GPIO 4
static const int led_pin = 4;

// Mutex that protects the handoff of the task parameter
static SemaphoreHandle_t mutex;

//*****************************************************************************
// Tasks

// Blink LED based on rate passed by parameter
void blinkLED(void *parameters) {

  int num;

  // Take the mutex BEFORE reading the parameter
  xSemaphoreTake(mutex, portMAX_DELAY);

  // Critical section: copy the parameter into a local variable.
  // setup() cannot finish while we hold the mutex, so delay_arg is valid.
  num = *(int *)parameters;

  // Give the mutex AFTER the value has been copied
  xSemaphoreGive(mutex);

  // Print the parameter
  Serial.print("Received: ");
  Serial.println(num);

  // Configure the LED pin
  pinMode(led_pin, OUTPUT);

  // Blink forever and ever
  while (1) {
    digitalWrite(led_pin, HIGH);
    vTaskDelay(num / portTICK_PERIOD_MS);
    digitalWrite(led_pin, LOW);
    vTaskDelay(num / portTICK_PERIOD_MS);
  }
}

//*****************************************************************************
// Main (runs as its own task with priority 1 on core 1)

void setup() {

  // Local variable - stays local on purpose (the point of the exercise).
  // Type is int so it matches what blinkLED reads.
  int delay_arg;

  // Configure Serial
  Serial.begin(115200);

  // Wait a moment to start (so we don't miss Serial output)
  vTaskDelay(1000 / portTICK_PERIOD_MS);
  Serial.println();
  Serial.println("---FreeRTOS Mutex Challenge---");
  Serial.println("Enter a number for delay (milliseconds)");

  // Wait for input from Serial
  while (Serial.available() <= 0);

  // Read integer value
  delay_arg = Serial.parseInt();
  Serial.print("Sending: ");
  Serial.println(delay_arg);

  // Create the mutex before the task that uses it
  mutex = xSemaphoreCreateMutex();
  if (mutex == NULL) {
    Serial.println("Mutex creation failed");
    return;
  }

  // Start task 1 (priority 2 > setup's priority 1, so it runs right away
  // and takes the mutex first)
  xTaskCreatePinnedToCore(blinkLED,
                          "Blink LED",
                          2048,
                          (void *)&delay_arg,
                          2,
                          NULL,
                          app_cpu);

  // Wait for the handoff: this blocks while blinkLED holds the mutex and
  // returns only after blinkLED has copied the value and given the mutex.
  xSemaphoreTake(mutex, portMAX_DELAY);
  Serial.println("setup(): mutex taken -> parameter has been copied");
  xSemaphoreGive(mutex);

  // Show that we accomplished our task of passing the stack-based argument
  Serial.println("Done!");
}

void loop() {

  // Do nothing but allow yielding to lower-priority tasks
  vTaskDelay(1000 / portTICK_PERIOD_MS);
}
