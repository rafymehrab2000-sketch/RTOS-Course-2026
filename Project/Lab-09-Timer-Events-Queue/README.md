# Lab 9 – Timer Events in a Queue (hardware timer ISR → FreeRTOS task)

**Course:** Real Time Systems, Savonia 2026 – Lecture 9 assignment
**Board:** ESP32-S3 DevKitC-1 (simulated in Wokwi)
**Wokwi:** the project can be recreated by pasting the `.ino` file and `diagram.json` into a new ESP32-S3 project on [wokwi.com](https://wokwi.com/projects/new/esp32-s3).

## Objective

A hardware timer interrupt (ISR) runs every 100 ms and passes a sequence number to a FreeRTOS
task through a **queue with 4 slots**. The task prints every number it receives. Two runs show
what happens when the task is fast enough (Run A, 20 ms per item) and when it cannot keep up
with the interrupt rate (Run B, 500 ms per item).

## Board setup

| Item | Used |
|---|---|
| Microcontroller | ESP32-S3-DevKitC-1 (`board-esp32-s3-devkitc-1` in Wokwi) |
| External parts / wiring | None – only the Serial Monitor is used ([`diagram.json`](diagram.json)) |
| Framework | Arduino core for ESP32 **3.x** (new timer API: `timerBegin(frequency)`, `timerAlarm()`) |
| Libraries | None |
| Serial | `Serial0` (the UART port) at **115200 baud**, as in the course demo |

On a real DevKitC-1, connect the USB cable to the **UART** port, select *ESP32S3 Dev Module* in
Arduino IDE 2.x and open the Serial Monitor at 115200 baud.

## Real-time concepts used

- Hardware timer interrupt (1 MHz counter, auto-reload alarm)
- Interrupt service routine (`ARDUINO_ISR_ATTR`) kept short
- ISR-safe queue API: `xQueueSendFromISR()` with the "higher priority task woken" flag and
  `portYIELD_FROM_ISR()`
- Deferred processing in a task with `xQueueReceive()` (blocking, `portMAX_DELAY`)
- Queue capacity, overflow and lost events (producer faster than consumer)

## Implementation

File: [`sketch.ino`](sketch.ino). The timer setup is taken from the course demo
(*Demo 2 – package counter*, `timerBegin(1000000)` + `timerAlarm(timer, 100000, true, 0)`).

### ISR

```cpp
void ARDUINO_ISR_ATTR onTimer() {
    static uint32_t sequence = 0;     // owned by the ISR only
    ++sequence;                       // advanced on every ISR call, even if the queue is full

    BaseType_t taskWoken = pdFALSE;
    xQueueSendFromISR(eventQueue, &sequence, &taskWoken);  // full queue -> item dropped
    if (taskWoken == pdTRUE) {
        portYIELD_FROM_ISR();
    }
}
```

- The counter is a `static` local variable inside the ISR, so no other code can change it.
- It is incremented on **every** interrupt before sending, so the first number is 1 and a
  dropped item still uses up its number. A missing number in the output = a dropped event.
- `xQueueSendFromISR()` copies the value. It never blocks: if the queue is full it returns
  `errQUEUE_FULL` and the new item is simply not stored.
- If sending wakes the printing task (which has a higher priority than the interrupted task),
  `portYIELD_FROM_ISR()` makes the scheduler switch to it directly when the ISR ends.

### Task

```cpp
if (xQueueReceive(eventQueue, &received, portMAX_DELAY) == pdTRUE) {
    Serial0.println(received);                  // one number per line
    vTaskDelay(pdMS_TO_TICKS(TASK_DELAY_MS));   // Run A: 20 ms, Run B: 500 ms
}
```

### Setup order

1. `Serial0.begin(115200)` and a header line with the task delay.
2. `xQueueCreate(4, sizeof(uint32_t))` – checked for `nullptr`.
3. `xTaskCreate(printTask, …, priority 2)` – checked for `pdPASS`.
4. Only then: `timerBegin(1000000)` (1 MHz → 1 tick = 1 µs, checked), `timerAttachInterrupt()`,
   and `timerAlarm(timer, 100000, true, 0)` → auto-reload every 100 000 ticks = **100 ms**.

So the queue and the consumer exist before the first interrupt can happen.

## Testing procedure

1. Run A: `TASK_DELAY_MS = 20`, start the simulation, collect the output.
2. Write down the prediction for Run B (before running it).
3. Run B: change to `TASK_DELAY_MS = 500`, **restart** the simulation, collect the output.

Both runs were done in Wokwi. The simulation was paused after a while and the whole Serial
output was copied into the log files.

## Results (Wokwi simulation)

### Run A – task delay 20 ms

Full log (179 values): [`serial_log_runA_20ms.txt`](serial_log_runA_20ms.txt)

```
Timer events in a queue: task delay 20 ms
1
2
3
4
5
6
7
8
9
10
11
12
13
14
...
177
178
179
```

**No gap:** all 179 numbers from 1 to 179 arrived, in order (checked with a script over the whole
log). The task needs only about 20 ms per item, which is much less than the 100 ms between
interrupts, so it is always waiting in `xQueueReceive()` when the next number arrives. The queue
never holds more than one item.

![Run A – Serial Monitor](screenshots/runA_20ms.jpg)

### Prediction before Run B

Written before Run B was started (also saved as [`prediction_before_runB.txt`](prediction_before_runB.txt)):

> Yes, the queue will fill. The timer ISR produces 10 numbers per second, but the task can take
> only about 2 per second, and the queue has only 4 slots. 1 is received at once. While the task
> waits 500 ms, interrupts 2, 3, 4 and 5 fill the four slots and the next ones are dropped. So
> the first numbers should be 1, 2, 3, 4, 5 without a gap, then the first gap. After that each
> receive frees one slot, the next interrupt fills it, and the printed numbers should jump by
> about 5 each time.

### Run B – task delay 500 ms

Full log (59 values): [`serial_log_runB_500ms.txt`](serial_log_runB_500ms.txt)

```
Timer events in a queue: task delay 500 ms
1
2
3
4
5
6
11    <-- FIRST GAP: 7, 8, 9 and 10 are missing (dropped by the ISR, queue full)
16
21
26
31
36
41
...
261
266
271
```

![Run B – Serial Monitor](screenshots/runB_500ms.jpg)

### Comparison

| | Run A (20 ms) | Run B (500 ms) |
|---|---|---|
| Values collected | 179 | 59 |
| Gaps | none | first gap after **6** (7–10 missing), then every step |
| Pattern | 1, 2, 3, … 179 | 1–6, then 11, 16, 21, … (+5 each time) |
| Lost events | 0 | 4 of every 5 events after the queue filled |

**Prediction vs. result:** the prediction was correct that the queue fills and that afterwards
only every 5th number is printed. It was wrong by one at the start: **6** also arrived before
the first gap, not only 1–5. My explanation: the task printed 1 at about 100 ms and then slept
500 ms, so it woke up at about 600 ms – the same moment as interrupt 6. In the simulation the task
was slightly earlier: it took 2 out of the queue just before interrupt 6, so there was one free
slot and 6 still fitted. Interrupts 7–10 then found the queue full (3, 4, 5, 6) and were dropped.
The same timing continues: each time the task takes one number, the next interrupt fills the
freed slot, so 11, 16, 21, … are stored and the four numbers between them are lost.

## Why older numbers appear before a gap

The queue is **FIFO** and it drops only the **new** item that does not fit. The items already
waiting in the queue are not affected. In Run B the numbers 7–10 were lost at about
0.7–1.0 s, but at that time the queue still held 3, 4, 5 and 6. The task prints those four older
numbers first (one every 500 ms), so the gap only becomes visible in the output at about 3 s,
when 11 follows 6. The output therefore shows the loss later than it happened, and every number
printed in Run B is about 2 s old (4 items × 500 ms waiting time in the queue). A queue
can smooth short bursts, but if the consumer is slower on average than the producer, it only
delays the loss: once the queue is full, events are lost at the producer's side.

## Use of AI assistance

I used an AI assistant (Claude) to help write the sketch (based on the course demo's timer
setup), run both tests in the Wokwi simulator and draft this README. I checked the results by
running both runs in Wokwi. A script checked the whole Run A log for gaps, and I compared the
Run B output with the written prediction. The logs and screenshots are the real outputs.

## Conclusion

The ISR-to-task transfer works: the ISR only counts and sends a copy into the queue, and the task
does the slow printing. With a 20 ms task delay every event was received (1–179, no gaps).
With a 500 ms delay the 4-slot queue filled after the first few events. After that only every
5th number got through (first gap: 6 → 11), because the ISR must not wait and drops new items
when the queue is full.
