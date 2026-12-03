# Lab 5 – FreeRTOS Queue

**Course:** Real Time Systems, Savonia 2026 – Lecture 5, Lab 1
**Board:** ESP32-S3 DevKitC-1 (simulated in Wokwi)
**Wokwi:** the project can be recreated by pasting the `.ino` file and `diagram.json` into a new ESP32-S3 project on [wokwi.com](https://wokwi.com/projects/new/esp32-s3).

## 1. Purpose

This program demonstrates the **Producer → Queue → Consumer** pattern in FreeRTOS.
A *Sensor Task* simulates a temperature sensor and sends values into a queue, and a
*Display Task* takes the values out of the queue and prints them to the Serial Monitor.
The two tasks never share a variable directly – all data goes through the queue.

```
Sensor Task
     |
     | temperature (int)
     v
   Queue (5 x int)
     |
     | temperature (int)
     v
Display Task
```

## Hardware and software

| Item | Used |
|---|---|
| Microcontroller | ESP32-S3 DevKitC-1 (`board-esp32-s3-devkitc-1` in Wokwi) |
| External parts | None – output goes to the Serial Monitor (115200 baud) |
| Framework | Arduino core for ESP32 (built-in FreeRTOS) |
| Libraries | None |

**Circuit:** no external wiring, only TX/RX to the Wokwi Serial Monitor ([`diagram.json`](diagram.json)).

## 2. How it works

The code is in [`rtos_queue_assignment.ino`](rtos_queue_assignment.ino) and is based on the
Moodle starter code (TODO 1–7 completed).

**Queue (TODO 5)** – created in `setup()` before the tasks:

```cpp
temperatureQueue = xQueueCreate(5, sizeof(int));
```

It can hold 5 integers. The program checks that the result is not `NULL`.

**Sensor Task – producer (TODO 1, 2, 6)**

```cpp
int temperature = 20;
while (1) {
  xQueueSend(temperatureQueue, &temperature, pdMS_TO_TICKS(100));
  temperature++;
  vTaskDelay(pdMS_TO_TICKS(1000));
}
```

- `xQueueSend()` **copies** the current value into the queue. If the queue were full, the task
  would wait at most 100 ms and then print `Queue full - value not sent`.
- The temperature is increased by 1, and the task sleeps for 1 second.

**Display Task – consumer (TODO 3, 4, 7)**

```cpp
if (xQueueReceive(temperatureQueue, &receivedTemperature, portMAX_DELAY) == pdPASS) {
  Serial.print("Temperature: ");
  Serial.print(receivedTemperature);
  Serial.println(" C");
}
```

- `xQueueReceive()` with `portMAX_DELAY` puts the task in the **Blocked** state until a value
  arrives, so the Display Task uses no CPU time while the queue is empty.
- When a value arrives it is copied into `receivedTemperature` and printed.

Both tasks are created with `xTaskCreate()` with priority 1 and a 2048-byte stack.

## Testing procedure

1. Start the simulation in Wokwi.
2. Watch the Serial Monitor: a new line should appear once per second, starting at 20 C and
   increasing by 1 each time.
3. Check that no `Queue full` message appears and no value is skipped.

## 3. Serial Monitor

Result from the Wokwi simulation – the values start at 20 C and increase by 1 every second
(20 → 39 C visible), with no skipped values and no "Queue full" messages:

![Serial Monitor output](screenshots/serial_monitor.jpg)

```
Temperature: 20 C
Temperature: 21 C
Temperature: 22 C
Temperature: 23 C
Temperature: 24 C
...
```

## 4. Reflection

**Why is the queue useful in this program?**
The queue lets the Sensor Task and the Display Task exchange data safely without sharing a
global variable, because FreeRTOS copies each value into and out of the queue in a thread-safe
way. It also decouples the two tasks: the sensor does not need to know when or how the value
is displayed, and the Display Task simply sleeps until new data arrives instead of polling.
If the Display Task is briefly slower, the queue buffers up to 5 values so no reading is lost.

## Real-time concepts used

- Inter-task communication with a FreeRTOS queue (`xQueueCreate`, `xQueueSend`, `xQueueReceive`)
- Producer–consumer pattern
- Blocking on a queue with a timeout (`portMAX_DELAY`, `pdMS_TO_TICKS`)
- Periodic task timing with `vTaskDelay`

## Conclusion

The program meets the requirements: two FreeRTOS tasks, one queue of 5 integers, and the
three queue functions. The Serial Monitor shows `Temperature: XX C` once per second, starting
at 20 C, which confirms that every value produced by the Sensor Task reached the Display Task
through the queue.
