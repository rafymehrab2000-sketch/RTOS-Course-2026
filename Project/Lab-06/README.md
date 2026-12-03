# Lab 6 – Mutex Challenge: Protect a Task Parameter

**Course:** Real Time Systems, Savonia 2026 – Lecture 6 assignment
**Board:** ESP32-S3 DevKitC-1 (simulated in Wokwi)
**Wokwi:** the project can be recreated by pasting the `.ino` file and `diagram.json` into a new ESP32-S3 project on [wokwi.com](https://wokwi.com/projects/new/esp32-s3).

## Objective

The starter sketch (DigiKey / Shawn Hymel, *FreeRTOS Mutex Challenge*) reads a delay value
into a **local variable** in `setup()` and passes its **address** to a new `blinkLED` task.
`setup()` then returns immediately. If `blinkLED` has not copied the value yet, it reads memory
that is no longer valid. The task is to use a **mutex** so that `setup()` cannot finish before
`blinkLED` has copied the parameter, while keeping `delay_arg` as a local variable.

## Hardware and software

| Item | Used |
|---|---|
| Microcontroller | ESP32-S3 DevKitC-1 (`board-esp32-s3-devkitc-1` in Wokwi) |
| LED | Red LED (`wokwi-led`) |
| Resistor | 220 Ω (`wokwi-resistor`) |
| Framework | Arduino core for ESP32 (built-in FreeRTOS) |
| Libraries | None (`freertos/semphr.h` is part of the core) |

### Circuit connections

| From | To |
|---|---|
| ESP32-S3 GPIO 4 | 220 Ω resistor |
| Resistor | LED anode (A) |
| LED cathode (C) | ESP32-S3 GND |
| ESP32-S3 TX / RX | Wokwi Serial Monitor (115200 baud) |

An external LED is used instead of `LED_BUILTIN`, because on the ESP32-S3 DevKitC-1
`LED_BUILTIN` is the addressable RGB LED. The starter code itself says to change the pin if
the board has no simple built-in LED. See [`diagram.json`](diagram.json).

## Implementation

File: [`esp32-freertos-06-challenge-task-parameters.ino`](esp32-freertos-06-challenge-task-parameters.ino)

### The mutex handoff

```cpp
// setup()  (runs as a task with priority 1 on core 1)
int delay_arg;                          // local, on setup()'s stack
delay_arg = Serial.parseInt();

mutex = xSemaphoreCreateMutex();        // 1. create the mutex first

xTaskCreatePinnedToCore(blinkLED, "Blink LED", 2048,
                        (void *)&delay_arg, 2, NULL, app_cpu);   // 2. start the task

xSemaphoreTake(mutex, portMAX_DELAY);   // 4. wait for the handoff
Serial.println("setup(): mutex taken -> parameter has been copied");
xSemaphoreGive(mutex);
Serial.println("Done!");
```

```cpp
// blinkLED()  (priority 2)
xSemaphoreTake(mutex, portMAX_DELAY);   // 3a. take the mutex before reading
num = *(int *)parameters;               // 3b. copy into the task's own variable
xSemaphoreGive(mutex);                  // 3c. give it back after copying
```

1. `setup()` creates the mutex **before** the task that uses it.
2. `blinkLED` is created with priority **2**, one higher than `setup()`, on the same core.
   Because it has a higher priority, the scheduler switches to it immediately, so it is
   guaranteed to take the mutex before `setup()` gets another chance to run.
3. `blinkLED` takes the mutex, copies `*parameters` into its own local variable `num`, and only
   then gives the mutex back.
4. `setup()` continues and calls `xSemaphoreTake()`. While `blinkLED` holds the mutex,
   `setup()` is blocked; it can only get the mutex after the copy is finished. Only then does
   it print `Done!` and return.

### Changes compared to the starter code

| Change | Reason |
|---|---|
| `long int delay_arg` → `int delay_arg` | The task reads the parameter as `int *`, so the types now match (assignment requirement). |
| Added mutex take/give in `blinkLED` and `setup()` | Protects the parameter copy (the actual challenge). |
| `blinkLED` priority 1 → 2 | Makes sure the task takes the mutex before `setup()` does (explained below). |
| Task stack 1024 → 2048 bytes | 1024 also ran in the Wokwi test, but the task calls `Serial.print()`, so 2048 gives a safety margin. |
| `LED_BUILTIN` → GPIO 4 | External LED, see the circuit section. |

### Why not the original DigiKey solution?

In the DigiKey video solution, `setup()` takes the mutex, and `blinkLED` gives it after copying.
I tried this first in Wokwi on the ESP32-S3. As soon as `blinkLED` gave the mutex, the board
crashed and rebooted:

```
Sending: 500

assert failed: xTaskPriorityDisinherit tasks.c:5156 (pxTCB == pxCurrentTCBs[ xPortGetCoreID() ])
```

The current ESP-IDF FreeRTOS checks mutex **ownership**: only the task that took a mutex may
give it back. The lecture material also says this ("the task that takes it should give it
back"). That is why in my solution `blinkLED` both takes **and** gives the mutex, as the
assignment instructions ask, and `setup()` also takes and gives it itself.

## Testing procedure

1. Start the simulation and wait for `Enter a number for delay (milliseconds)`.
2. Type a delay value in the Serial Monitor input and press Enter.
3. Check the order of the output lines and that the LED blinks.
4. Restart and repeat with a second value.

## Results (Wokwi simulation)

Tested with **500 ms** and **200 ms**. In both runs the output was:

```
---FreeRTOS Mutex Challenge---
Enter a number for delay (milliseconds)
Sending: 500
Received: 500
setup(): mutex taken -> parameter has been copied
Done!
```

(and the same with `200`). `Received:` (printed by `blinkLED` after its copy) always appears
**before** `Done!`, which shows that `setup()` did not finish before the task copied the
parameter. The LED on GPIO 4 was seen switching on and off in both runs (the exact blink
period was not measured).

**Delay 500 ms**

![Serial Monitor – 500 ms](screenshots/delay_500ms.jpg)

**Delay 200 ms**

![Serial Monitor – 200 ms](screenshots/delay_200ms.jpg)

## Answers to the questions

**Why can passing the address of a local variable to a task be unsafe?**
A local variable lives on the stack of the function that declared it. Here `delay_arg` lives
on `setup()`'s stack. The new task only gets a pointer to it. If `setup()` returns before the
task reads the value, that stack memory is no longer reserved and can be overwritten by other
code. The task would then read a wrong value through a "dangling" pointer. Whether it works
depends on timing, which makes this a race condition.

**When does `blinkLED` copy the parameter?**
At the very start of the task, right after it has taken the mutex:
`num = *(int *)parameters;`. After this line the task only uses its own local copy `num`, so
it no longer depends on `setup()`'s variable. It gives the mutex back immediately after the copy.

**How does the mutex make `setup()` wait?**
`blinkLED` holds the mutex while it copies the value. After creating the task, `setup()` calls
`xSemaphoreTake(mutex, portMAX_DELAY)`. A task that tries to take a mutex that another task
holds is put into the Blocked state, so `setup()` cannot continue to `Done!` (and cannot
return) until `blinkLED` gives the mutex back, which it only does after the copy. Because
`blinkLED` has the higher priority, it is guaranteed to get the mutex first.

**Why is this described as a demonstration hack? What would be a better design?**
A mutex is meant to protect a shared resource (mutual exclusion), not to signal "I am done" from
one task to another. Here it is used as a one-time synchronisation signal, and it only works
because of the specific order and priorities of the two tasks. The original video version even
gives the mutex from a task that does not own it, which the current ESP-IDF does not allow.
Better designs:
- pass the value itself instead of a pointer (cast the `int` to `void *`), or give the task data
  with a lifetime that outlives `setup()` (for example a `static` or heap-allocated variable);
- send the value through a **queue** (`xQueueSend` / `xQueueReceive`), which copies it;
- use a **binary semaphore** or a **task notification** when one task really needs to signal
  another that something has happened.

## Real-time concepts used

- Mutex: `xSemaphoreCreateMutex`, `xSemaphoreTake`, `xSemaphoreGive`
- Task priorities and preemption (`xTaskCreatePinnedToCore` with priority 2 vs. 1)
- Blocked state with `portMAX_DELAY`
- Variable lifetime / scope and race conditions between tasks
- Mutex ownership and priority inheritance (why the original hack asserts on ESP-IDF)

## Conclusion

With the mutex handoff, `setup()` cannot print `Done!` and return until `blinkLED` has copied
the parameter. This was verified in Wokwi with 500 ms and 200 ms: the received value was always
correct and the LED blinked. The exercise also showed in practice why a
mutex is the wrong tool for signalling: the original version crashes on the current ESP-IDF.
