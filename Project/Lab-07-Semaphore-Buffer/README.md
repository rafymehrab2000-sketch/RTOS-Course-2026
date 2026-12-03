# Lab 7 – Sharing a Buffer with Semaphores

**Course:** Real Time Systems, Savonia 2026 – Lecture 7 assignment
**Board:** ESP32-S3 DevKitC-1 (simulated in Wokwi)
**Wokwi:** the project can be recreated by pasting the `.ino` file and `diagram.json` into a new ESP32-S3 project on [wokwi.com](https://wokwi.com/projects/new/esp32-s3).

## Objective

Five producer tasks write values into a shared circular buffer with **5 places**, and two
consumer tasks read them. Every producer writes its own ID (0–4) three times, so exactly
**15 values** must be read and every value must appear **3 times**. The task is to complete
TODO 1–5 of the starter code with two **counting semaphores** and one **mutex** so that:

- a producer waits when the buffer is full,
- a consumer waits when the buffer is empty,
- only one task at a time changes the buffer, `head` or `tail`.

## Hardware and software

| Item | Used |
|---|---|
| Microcontroller | ESP32-S3 DevKitC-1 (`board-esp32-s3-devkitc-1` in Wokwi) |
| External parts | None – output goes to the Serial Monitor (115200 baud) |
| Framework | Arduino core for ESP32 (built-in FreeRTOS) |
| Libraries | None (`freertos/semphr.h` is part of the core) |

**Pins / circuit:** no external wiring, only TX/RX to the Wokwi Serial Monitor
([`diagram.json`](diagram.json)).

## Real-time concepts used

- Counting semaphores (`xSemaphoreCreateCounting`) to count free and filled places
- Mutex (`xSemaphoreCreateMutex`) for mutual exclusion around the shared buffer
- Bounded-buffer producer–consumer problem
- Blocking with `portMAX_DELAY` (a waiting task uses no CPU time)
- Circular buffer indices (`head`, `tail`) as shared data / critical section

## Implementation

File: [`sketch.ino`](sketch.ino). Everything except TODO 1–5 is the teacher's starter code.
I added one optional diagnostic line in `putValue()` that prints `Producer N waiting: buffer full`
when no free place is left (it only reads the semaphore count, it does not take anything).

### TODO 1 – create the objects

```cpp
emptySlots  = xSemaphoreCreateCounting(CAPACITY, CAPACITY); // max 5, start 5
filledSlots = xSemaphoreCreateCounting(CAPACITY, 0);        // max 5, start 0
bufferMutex = xSemaphoreCreateMutex();                      // starts available
```

### TODO 2 and 3 – producer side (`putValue`)

```cpp
xSemaphoreTake(emptySlots, portMAX_DELAY);   // 1. reserve one free place
xSemaphoreTake(bufferMutex, portMAX_DELAY);  // 2. exclusive access to buffer/head
buffer[head]=value;
head=(head+1)%CAPACITY;
xSemaphoreGive(bufferMutex);                 // 3. release the buffer
xSemaphoreGive(filledSlots);                 // 4. one more value is ready
```

### TODO 4 and 5 – consumer side (`getValue`)

```cpp
xSemaphoreTake(filledSlots, portMAX_DELAY);  // 1. claim one ready value
xSemaphoreTake(bufferMutex, portMAX_DELAY);  // 2. exclusive access to buffer/tail
/* read buffer[tail], move tail, update counts (starter code) */
xSemaphoreGive(bufferMutex);                 // 3. release the buffer
xSemaphoreGive(emptySlots);                  // 4. one more place is free
```

### Why this order (synchronization)

The counting semaphore is always taken **before** the mutex. If a producer took the mutex first
and then blocked on `emptySlots` because the buffer is full, it would hold the mutex while
waiting – no consumer could get the mutex to free a place, and the program would deadlock. With
the counting semaphore first, a task only takes the mutex when it already knows it can finish
its work, so the mutex is held only for a few instructions. The consumer's `vTaskDelay()` is
outside `getValue()`, so the consumers never sleep while holding the mutex.

## Testing procedure

The starter's `monitor` task checks the result automatically: it waits (max 30 s) for the
"all consumed" signal and then prints `TOTAL`, the count of each value and `PASS` or `FAIL`.

| Test | Change | What was checked |
|---|---|---|
| 1 | `CONSUMER_DELAY_MS = 400` (starter value) | 15 values, each value 3 times, `PASS` |
| 2 | `CONSUMER_DELAY_MS = 1000` (slower consumers; delay kept **outside** the mutex) | Same result, producers have to wait for free places |

Both tests were run in Wokwi by restarting the simulation after changing the constant.

**Prediction written before test 2:** the consumers become even slower than the producers, so
the buffer fills up and producers block on `emptySlots` ("waiting: buffer full"). The run should
take longer, but the total should still be 15 with every value 3 times, so it should still pass.

## Results (Wokwi simulation)

### Test 1 – consumer delay 400 ms: **PASS**

Full log: [`serial_log_test1_consumer_400ms.txt`](serial_log_test1_consumer_400ms.txt)

```
Semaphore buffer challenge
Consumer 0 read 0 (total=1)
Consumer 1 read 1 (total=2)
Producer 2 waiting: buffer full
Producer 4 waiting: buffer full
...
Consumer 0 read 3 (total=15)
TOTAL=15 expected=15 invalid=0
Value 0: count=3 expected=3
Value 1: count=3 expected=3
Value 2: count=3 expected=3
Value 3: count=3 expected=3
Value 4: count=3 expected=3
PASS: total and all frequencies correct
```

![Serial Monitor – test 1, consumer delay 400 ms](screenshots/test1_consumer_400ms.jpg)

### Test 2 – consumer delay 1000 ms: **PASS**

Full log: [`serial_log_test2_consumer_1000ms.txt`](serial_log_test2_consumer_1000ms.txt)

```
TOTAL=15 expected=15 invalid=0
Value 0: count=3 expected=3
...
Value 4: count=3 expected=3
PASS: total and all frequencies correct
```

![Serial Monitor – test 2, consumer delay 1000 ms](screenshots/test2_consumer_1000ms.jpg)

### What happened in test 2

The result was still `PASS` (15 values, each 3 times, 0 invalid), as predicted. The printed
lines were **the same in the same order** as in test 1, including the 8 "waiting: buffer full"
messages. This makes sense: already with 400 ms the two consumers (together at most about
5 values per second) are slower than the five producers (each one value per 100 ms), so the
buffer was full in test 1 too. Making the consumers slower does not change the order in which
tasks are woken, it only makes every step take longer – the producers stay blocked on
`emptySlots` for longer. The serial log has no timestamps, so I did not measure the exact run
time; from the code, the 15 reads in test 2 need at least about 7 seconds (2 consumers, one read
per second each).

## Answers to the questions

**What does `emptySlots` count?**
The number of **free places** in the buffer. A producer takes one before writing; a consumer
gives one back after reading.

**What does `filledSlots` count?**
The number of places that contain a value that has **not been read yet**. A producer gives one
after writing; a consumer takes one before reading.

**What does the mutex protect?**
The shared data: the `buffer[]` array and the indices `head` and `tail` (and in the consumer
also the shared counters `consumed` and `counts[]`). Without it, two producers could read the
same `head`, write to the same place and one value would be lost, or two consumers could read
the same `tail` and count one value twice.

**What changed in test 2, and what happened?**
Only `CONSUMER_DELAY_MS` changed from 400 to 1000 (the delay stays outside the mutex). The
program still passed: 15 values, each value exactly 3 times. The producers spent more time
blocked waiting for a free place, but no value was lost or duplicated. The order of the lines
was the same as in test 1 (explained above).

**Why does `emptySlots` start at 5 and `filledSlots` at 0?**
At the start the buffer is empty: all 5 places are free and no place contains data. So the
"free" counter starts at the capacity and the "filled" counter starts at zero. Their sum is
always 5 (except for the short moment between a Take and the matching Give).

**Where does the producer wait when the buffer is full?**
In `putValue()` at `xSemaphoreTake(emptySlots, portMAX_DELAY)`. When the count is 0, the
producer goes to the Blocked state there until a consumer gives `emptySlots`.

**Where does the consumer wait when the buffer is empty?**
In `getValue()` at `xSemaphoreTake(filledSlots, portMAX_DELAY)`. When no value is ready, the
consumer is blocked there until a producer gives `filledSlots`.

## Use of AI assistance

I used an AI assistant (Claude) to help complete the TODOs, to run the tests in the Wokwi
simulator and to draft this README. I checked the result by running both tests in Wokwi and
reading the Serial Monitor: the starter's own automatic check printed `PASS` in both runs.
The logs and screenshots in this folder are the real outputs of those runs.

## Conclusion

Two counting semaphores handle the *waiting* (full / empty buffer) and the mutex handles the
*mutual exclusion* (one task at a time in the buffer). Taking the counting semaphore before the
mutex avoids a deadlock. Both tests in Wokwi passed: all 15 values were read and each value
appeared exactly 3 times, also when the consumers were made much slower.
