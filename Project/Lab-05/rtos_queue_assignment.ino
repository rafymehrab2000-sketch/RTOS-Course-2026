/*
 * Lecture 5 - Lab 1: FreeRTOS Queue
 * Real Time Systems (Savonia, 2026)
 *
 * Producer - Queue - Consumer example:
 *
 *   Sensor Task  --(temperature)-->  Queue  --(temperature)-->  Display Task
 *
 * The Sensor Task simulates a temperature sensor. It starts at 20 C and
 * increases the value by 1 every second. Each value is sent to a queue.
 * The Display Task waits for values in the queue and prints them.
 */

#include <Arduino.h>

QueueHandle_t temperatureQueue;


// --------------------------------------------------
// Sensor Task (producer)
// --------------------------------------------------

void sensorTask(void *parameter)
{
  int temperature = 20;

  while (1)
  {
    // TODO 1:
    // Send the temperature to the queue.
    // xQueueSend() copies the value into the queue. If the queue is full,
    // wait at most 100 ms for free space instead of blocking forever.
    if (xQueueSend(temperatureQueue, &temperature, pdMS_TO_TICKS(100)) != pdPASS)
    {
      Serial.println("Queue full - value not sent");
    }

    // TODO 2:
    // Increase the temperature by 1
    temperature++;

    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}


// --------------------------------------------------
// Display Task (consumer)
// --------------------------------------------------

void displayTask(void *parameter)
{
  int receivedTemperature;

  while (1)
  {
    // TODO 3:
    // Receive a temperature value from the queue.
    // portMAX_DELAY = the task sleeps (Blocked state) until a value arrives,
    // so it uses no CPU time while the queue is empty.
    if (xQueueReceive(temperatureQueue, &receivedTemperature, portMAX_DELAY) == pdPASS)
    {
      // TODO 4:
      // If a value was received, print:
      // Temperature: XX C
      Serial.print("Temperature: ");
      Serial.print(receivedTemperature);
      Serial.println(" C");
    }

    vTaskDelay(pdMS_TO_TICKS(100));
  }
}


// --------------------------------------------------
// Setup
// --------------------------------------------------

void setup()
{
  Serial.begin(115200);
  delay(1000);

  // TODO 5:
  // Create a queue that can store 5 integers
  temperatureQueue = xQueueCreate(5, sizeof(int));

  if (temperatureQueue == NULL)
  {
    Serial.println("Error: could not create the queue");
    while (1)
    {
      delay(1000);
    }
  }

  // TODO 6:
  // Create the Sensor Task
  xTaskCreate(
    sensorTask,      // task function
    "Sensor Task",   // name
    2048,            // stack size (bytes on ESP32)
    NULL,            // parameter
    1,               // priority
    NULL             // task handle (not needed)
  );

  // TODO 7:
  // Create the Display Task
  xTaskCreate(
    displayTask,
    "Display Task",
    2048,
    NULL,
    1,
    NULL
  );
}


void loop()
{
  // Nothing to do here - the two FreeRTOS tasks do all the work
}
