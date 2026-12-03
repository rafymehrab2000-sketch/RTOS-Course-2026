# Lab 4 – Memory Detective

**Course:** Real Time Systems, Savonia 2026 – Lecture 4, Lab 1
**Board:** ESP32-S3 DevKitC-1 (simulated in Wokwi)
**Wokwi:** the project can be recreated by pasting the `.ino` file and `diagram.json` into a new ESP32-S3 project on [wokwi.com](https://wokwi.com/projects/new/esp32-s3).

## Objective

Investigate how the task stack size affects the free heap memory on an ESP32.
The in-class *Memory Watch* program creates two FreeRTOS tasks and prints the free heap
before and after each task is created. The program was run twice: once with a task
stack size of **4096** and once with **8192**.

## Hardware and software

| Item | Used |
|---|---|
| Microcontroller | ESP32-S3 DevKitC-1 (`board-esp32-s3-devkitc-1` in Wokwi) |
| External parts | None – only the Serial Monitor is used |
| Framework | Arduino core for ESP32 (FreeRTOS is built in) |
| Simulator | [Wokwi](https://wokwi.com) |
| Libraries | None (only `Arduino.h` and the built-in FreeRTOS headers) |

**Circuit:** no external wiring. The board's TX/RX are connected to the Wokwi Serial Monitor
(115200 baud), see [`diagram.json`](diagram.json).

## Implementation

The code in [`sketch.ino`](sketch.ino) is the Moodle *Memory Watch* demo. The only change is
that the stack size is a single constant at the top of the file, so it can be switched between
the two runs without touching the `xTaskCreate()` calls:

```cpp
#define TASK_STACK_SIZE 4096   // run 1: 4096, run 2: 8192
```

`setup()` does the following:

1. Prints the free heap with `xPortGetFreeHeapSize()` (**before tasks**).
2. Creates **Task A** with `xTaskCreate(taskA, "TaskA", TASK_STACK_SIZE, NULL, 1, &taskAHandle)` and prints the free heap again.
3. Waits 1 s, creates **Task B** the same way and prints the free heap again.

Both tasks only print "Task X is running" every 2 seconds with `vTaskDelay(pdMS_TO_TICKS(2000))`.

> On the ESP32 (ESP-IDF version of FreeRTOS) the stack size given to `xTaskCreate()` is in
> **bytes**, not in words as in standard FreeRTOS.

## Testing procedure

1. Load the sketch and circuit into a Wokwi ESP32-S3 project and start the simulation with `TASK_STACK_SIZE 4096`.
2. Read the three heap values from the Serial Monitor.
3. Stop the simulation, change the value to `8192`, start again and read the same three values.

## Results (Wokwi simulation)

### Run 1 – stack size 4096

| Measurement | Free heap (bytes) | Change (bytes) |
|---|---:|---:|
| Free heap before tasks | 359 084 | – |
| Free heap after Task A | 354 356 | −4 728 |
| Free heap after Task B | 349 628 | −4 728 |

![Serial Monitor – stack 4096](screenshots/run1_stack_4096.jpg)

### Run 2 – stack size 8192

| Measurement | Free heap (bytes) | Change (bytes) |
|---|---:|---:|
| Free heap before tasks | 359 084 | – |
| Free heap after Task A | 350 004 | −9 080 |
| Free heap after Task B | 341 180 | −8 824 |

![Serial Monitor – stack 8192](screenshots/run2_stack_8192.jpg)

### Comparison

| | Stack 4096 | Stack 8192 |
|---|---:|---:|
| Heap used by Task A | 4 728 | 9 080 |
| Heap used by Task B | 4 728 | 8 824 |
| Heap used by both tasks | 9 456 | 17 904 |

These numbers come from the Wokwi simulator. A real ESP32-S3 board with a different core
version may show slightly different absolute values, but the same trend.

## Answers to the questions

**a. Did the free heap change when you increased the task stack size?**
Yes. The free heap before the tasks was the same in both runs (359 084 bytes), but after
creating the two tasks there was 349 628 bytes left with 4096 and only 341 180 bytes left
with 8192 – about 8.4 KB less.

**b. What happened to the free heap?**
It went down more for every task. With 4096 each task used 4 728 bytes of heap; with 8192 a
task used about 8 800–9 100 bytes. So the drop is roughly *stack size + a few hundred bytes*.
The extra few hundred bytes are the task's control block (TCB) and the heap allocator's own
bookkeeping. In the 8192 run Task A used 256 bytes more than Task B; I think this comes from
how the heap allocator placed the blocks, but I did not investigate it further.

**c. Why does a task need stack memory?**
Each task runs its own code independently, so it needs its own stack to store its local
variables, function parameters and return addresses when it calls functions. When the
scheduler switches away from a task, the task's CPU registers (its context) are also saved on
its stack, so the task can continue from the same point later.

**d. Why does creating a FreeRTOS task use RAM?**
`xTaskCreate()` allocates memory dynamically from the heap: one block for the task's stack
(the size we pass as a parameter) and one for the Task Control Block, where FreeRTOS keeps
the task's state, priority, name and saved stack pointer. This RAM stays reserved for as long
as the task exists, even when the task is only sleeping in `vTaskDelay()`. That is why a bigger
stack size directly means less free heap for the rest of the program, and why the stack size
should be big enough to be safe but not much bigger than needed.

## Real-time concepts used

- FreeRTOS task creation (`xTaskCreate`) and task handles
- Task stack and Task Control Block (TCB)
- Dynamic memory allocation from the FreeRTOS heap (`xPortGetFreeHeapSize`)
- Blocking delay with `vTaskDelay` so the tasks do not waste CPU time

## Conclusion

Creating a FreeRTOS task always costs RAM, and most of that cost is the stack. Doubling the
stack size from 4096 to 8192 bytes roughly doubled the heap used per task (4 728 → ~9 000
bytes). On a microcontroller with limited RAM the stack size of every task should be chosen
carefully.
