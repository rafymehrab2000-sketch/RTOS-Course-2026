# Dual-Core Data Acquisition and Processing

**Course:** Real Time Systems (4_EFS8050), Lecture 12: Multicore Systems
**Platform:** ESP32-S3 DevKitC-1 (Wokwi, Arduino-ESP32), Serial Monitor 115200 baud
**Files:**

```
Lecture12-DualCore/
├── Dual_Core_Data_Pipeline/
│   ├── Dual_Core_Data_Pipeline.ino
│   └── images/
│       └── serial-monitor-output.png   <- ADD YOUR SCREENSHOT
└── README.md
```

## 1. Architecture

```
Producer Task (Core 0) ──[ queue: SensorReading x8 ]──> Consumer Task (Core 1)
                                                              │ writes (mutex)
                                                              ▼
                                                      SharedStatistics
                                                              ▲ reads (same mutex)
                                                       Monitor = loop()
```

Three parts each have one job. The Producer creates data, the Consumer processes it, and the Monitor reports. Data moves forward through a queue. The only shared memory is the statistics structure, and it is protected by one mutex.

## 2. Producer task (Core 0)

Every 500 ms (`vTaskDelayUntil`, so the period does not drift) it creates a `SensorReading` with a sequence number, a simulated temperature and a timestamp, and sends it to the queue. If the queue stays full for 100 ms, it does not block forever. It drops the reading and increments the dropped-sample counter.

## 3. Consumer task (Core 1)

It blocks on `xQueueReceive` until a reading arrives, so it uses no CPU while there is nothing to do. For each reading it updates the shared statistics: count, running average, min, max, and the alarm state. It copies a snapshot while holding the mutex, releases the mutex, and only then prints.

## 4. Monitor (Arduino `loop()`)

Every 3 seconds it takes the same mutex, copies the whole statistics structure, releases the mutex, and prints the copy. It shows the overall system state: count, average, min, max, alarm count and state, dropped samples, and queue fill level.

## 5. Why the Producer and Consumer use different cores

Pinning them to separate cores lets data acquisition and processing run truly in parallel. A slow processing step on Core 1 cannot delay sampling on Core 0, so the sample timing stays regular. It also makes the design explicit and testable: the output proves which core each task runs on.

## 6. Why a queue

The queue safely copies each complete reading from one task to the other, even across cores. It also decouples the two tasks: the producer does not need to know when the consumer is ready, and short bursts are buffered (8 slots). The consumer blocks instead of polling. Readings stay in order, so sequence numbers reveal any lost data.

## 7. Why the shared statistics need a mutex

The consumer writes several fields (count, sum, average, min, max) that belong together. The Monitor reads them, possibly at the same moment on another core. Without a lock, the monitor could read a half-updated structure, for example a new count with an old average. Both sides use the same mutex and copy the whole structure inside a short critical section. No printing, delays or queue waits happen while the mutex is held, so the other side is never blocked for long. A mutex is used rather than a binary semaphore because it has an owner and priority inheritance.

## 8. What I changed from the lecture demo

1. **Threshold alarm:** readings above 27.0 °C are counted, and the consumer prints `ALARM` when the value crosses the threshold and `alarm cleared` when it drops back. The alarm state and count are part of the shared statistics.
2. **Dropped-sample counter:** when the queue is full, the producer increments `droppedCount` (protected by the mutex). The Monitor prints it.
3. **Different signal:** a slow sine wave between about 22 and 28 °C (period 20 s) with ±0.2 °C random noise, instead of a stepped ramp. This makes the alarm switch on and off regularly.
4. **Queue-pressure demo:** `CONSUMER_EXTRA_DELAY_MS`. With 0 the queue stays almost empty. With 700 (longer than the 500 ms producer period) the queue fills to 8/8 and the producer starts dropping samples, which the dropped counter shows.
5. The Consumer is created before the Producer, so it is already waiting when the first reading arrives. Task-creation failures are still checked for both.

## 9. How to compile, upload and test

- **Wokwi:** open the lecture project, replace `sketch.ino` with `Dual_Core_Data_Pipeline.ino`, and press Run.
- **Arduino IDE 2.x:** board "ESP32S3 Dev Module", upload, Serial Monitor at 115200 baud. With the native USB port, set *Tools > USB CDC On Boot > Enabled*.
- Let it run for at least 20 readings (about 10 s, ideally 30 s to see the alarm turn on and off).
- Optional: set `CONSUMER_EXTRA_DELAY_MS` to 700 and run again to see queue pressure and dropped samples.

## 10. Serial Monitor screenshot

![Serial Monitor output](Dual_Core_Data_Pipeline/images/serial-monitor-output.png)

I ran the sketch in Wokwi for 23 readings (seq 0–22). The output shows:
- `[Producer | Core 0]` for every reading: the producer really runs on **Core 0**. `queued=1` means the consumer empties the queue immediately, so no samples were dropped (`dropped=0`).
- `[Consumer | Core 1]` for every reading: the consumer runs on **Core 1**. The running average, min and max update after every sample (avg goes from 25.01 to 26.60, max 28.20).
- **Extension (threshold alarm):** at seq=5 the value 27.18 °C crossed the 27.0 °C limit, so `*** ALARM ***` was printed once. It was printed only when the state *changed*, not on every reading. At seq=15 (26.94 °C) `alarm cleared` was printed. In total, 10 readings (seq 5–14) were above the limit (`alarms=10`).
- **Extension (sine signal):** the values follow the slow sine wave: rising from 25 to about 28 °C, then falling back to about 24 °C.
- `[Monitor | Core 1]` every 3 s, with a consistent copy of all statistics. The Monitor is Arduino `loop()`, which runs on **Core 1** in Arduino-ESP32.

Text excerpt (at least 20 readings):

```
setup() is running on core 1
Alarm threshold = 27.0 C, consumer extra delay = 0 ms
Tasks created. Watch the core IDs below.
[Producer | Core 0] seq=0 value=25.01 queued=1
[Consumer | Core 1] seq=0 value=25.01 avg=25.01 min=25.01 max=25.01 count=1
[Producer | Core 0] seq=1 value=25.63 queued=1
[Consumer | Core 1] seq=1 value=25.63 avg=25.32 min=25.01 max=25.63 count=2
...
[Monitor  | Core 1] count=4 avg=25.78 min=25.01 max=26.56 alarms=0 alarm=off dropped=0 queue=0/8
[Producer | Core 0] seq=5 value=27.18 queued=1
[Consumer | Core 1] seq=5 value=27.18 avg=26.16 min=25.01 max=27.18 count=6
[Consumer | Core 1] *** ALARM: 27.18 C > 27.0 C (seq=5) ***
...
[Monitor  | Core 1] count=10 avg=26.74 min=25.01 max=27.97 alarms=5 alarm=ON dropped=0 queue=0/8
[Producer | Core 0] seq=10 value=28.20 queued=1
[Consumer | Core 1] seq=10 value=28.20 avg=26.87 min=25.01 max=28.20 count=11
...
[Producer | Core 0] seq=15 value=26.94 queued=1
[Consumer | Core 1] seq=15 value=26.94 avg=27.11 min=25.01 max=28.20 count=16
[Consumer | Core 1] alarm cleared (seq=15)
[Monitor  | Core 1] count=16 avg=27.11 min=25.01 max=28.20 alarms=10 alarm=off dropped=0 queue=0/8
...
[Producer | Core 0] seq=21 value=24.38 queued=1
[Consumer | Core 1] seq=21 value=24.38 avg=26.70 min=24.38 max=28.20 count=22
[Monitor  | Core 1] count=22 avg=26.70 min=24.38 max=28.20 alarms=10 alarm=off dropped=0 queue=0/8
[Producer | Core 0] seq=22 value=24.20 queued=1
[Consumer | Core 1] seq=22 value=24.20 avg=26.60 min=24.20 max=28.20 count=23
```

## Use of AI

ADD YOUR OWN WORDS HERE. For example: *I used an AI assistant (Claude) to help extend the lecture demo and draft this README. I ran and tested the program myself, checked that the producer and consumer run on the expected cores, and can explain every part of the code.*
