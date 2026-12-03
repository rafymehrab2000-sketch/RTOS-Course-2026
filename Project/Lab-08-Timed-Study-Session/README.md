# Lab 8 – Timed Study Session (FreeRTOS software timers)

**Course:** Real Time Systems, Savonia 2026 – Lecture 8 assignment
**Board:** ESP32-S3 DevKitC-1 (simulated in Wokwi)
**Wokwi:** the project can be recreated by pasting `sketch.ino`, `diagram.json` and `libraries.txt` into a new ESP32-S3 project on [wokwi.com](https://wokwi.com/projects/new/esp32-s3).

## Objective

A 10-second study session timer. Sending `s` in the Serial Monitor starts a session: the OLED
shows a countdown and the onboard LED is on. After 10 seconds the OLED shows
*Session complete* and the LED turns off. Two FreeRTOS **software timers** are used together –
an auto-reload timer for the countdown updates and a one-shot timer for the end of the session.
The timer callbacks stay short and an **application task** manages the user interface.

## Hardware and software

| Item | Used |
|---|---|
| Microcontroller | ESP32-S3-DevKitC-1 (`board-esp32-s3-devkitc-1` in Wokwi) |
| Display | SSD1306 OLED 128×64, I²C address **0x3C** (`board-ssd1306` in Wokwi) |
| LED | Onboard addressable RGB LED (WS2812), driven with `rgbLedWrite()` |
| Framework | Arduino core for ESP32 **3.x** (`rgbLedWrite()` needs core 3.0 or newer) |
| Libraries | **Adafruit SSD1306**, **Adafruit GFX Library** (see [`libraries.txt`](libraries.txt)) |
| Serial Monitor | 115200 baud |

### Wiring

| SSD1306 pin | ESP32-S3 pin |
|---|---|
| VCC | 3V3 |
| GND | GND |
| **SDA** | **GPIO 8** |
| **SCL** | **GPIO 9** |

GPIO 8 / 9 are the default I²C pins of the ESP32-S3 in the Arduino core; the sketch also sets
them explicitly with `Wire.begin(8, 9)`. If your OLED from the earlier exercises is wired to
other pins, change `OLED_SDA` / `OLED_SCL` at the top of the sketch. See [`diagram.json`](diagram.json).

**Onboard LED:** the DevKitC-1 has an addressable RGB LED, so it is switched with
`rgbLedWrite(pin, r, g, b)` (blue when on, `0,0,0` when off). In the Wokwi board the LED is on
**GPIO 38**. I first used the core's `RGB_BUILTIN` (GPIO 48) and the LED did **not** light in
Wokwi; with GPIO 38 it lit up. (GPIO 38 is the RGB LED pin on DevKitC-1 v1.1 boards, GPIO 48 on
v1.0 – on a real board, use the one that matches your board.)

### Board settings (Arduino IDE 2.x)

- Board: **ESP32S3 Dev Module**
- Upload / Serial port: the board's COM port, Serial Monitor at **115200 baud**
- Install *Adafruit SSD1306* with the Library Manager (it also installs *Adafruit GFX Library*)

## Real-time concepts used

- FreeRTOS software timers: auto-reload (`pdTRUE`) and one-shot (`pdFALSE`) with `xTimerCreate`
- Timer commands `xTimerStart` / `xTimerStop` and checking their return values
- The timer service (daemon) task that runs the callbacks
- Direct-to-task notifications as event bits (`xTaskNotify` with `eSetBits`, `xTaskNotifyWait`)
- Dormant timers, and a non-blocking application task with a wait timeout

## Implementation

File: [`sketch.ino`](sketch.ino)

| Component | Responsibility in this program |
|---|---|
| `updateTimer` – auto-reload, 1000 ms | Callback sets notification bit `EVT_UPDATE` |
| `sessionTimer` – one-shot, 10 000 ms | Callback sets notification bit `EVT_COMPLETE` |
| `appTask` (priority 2) | Reads Serial, keeps the session state, draws the OLED, controls the LED |

### Callbacks

```cpp
void updateTimerCallback(TimerHandle_t) {
  xTaskNotify(appTaskHandle, EVT_UPDATE, eSetBits);     // short, non-blocking
}
void sessionTimerCallback(TimerHandle_t) {
  xTaskNotify(appTaskHandle, EVT_COMPLETE, eSetBits);   // short, non-blocking
}
```

The callbacks only set a bit in the application task's notification value. They do not print,
draw on the OLED, delay or wait for anything.

### Setup

1. Initialise Serial, switch the LED off, start I²C and the OLED, show the **Ready** screen.
2. Create both timers with `pdMS_TO_TICKS()` periods and check that neither handle is `nullptr`.
   They are **not** started, so they stay dormant.
3. Create the application task and check the result. Any failure prints an error and stops.

### Application task

```cpp
xTaskNotifyWait(0, 0xFFFFFFFF, &events, pdMS_TO_TICKS(20));   // never waits forever
if ((events & EVT_COMPLETE) && sessionActive)      finishSession();   // completion first
else if ((events & EVT_UPDATE) && sessionActive)   /* show remaining time */;
/* then read all waiting Serial characters */
```

- The task waits for timer events for at most **20 ms**, so it also checks Serial input
  regularly.
- **Start (`s` while not running):** clear old notification bits, record `sessionStartMs`, start
  the one-shot and the auto-reload timer (both return values checked; if one fails the session
  is not started), then LED on and *Session running / Remaining: 10 s*.
- **Update:** the remaining time is **calculated from elapsed time**
  (`ceil((10000 − (millis() − sessionStartMs)) / 1000)`), not by subtracting 1 per event, so a
  late update cannot make the session longer.
- **Completion:** stop the auto-reload timer (return value checked), LED off, *Session complete*.
  The one-shot timer becomes dormant by itself.
- **Both events at the same time:** completion is handled first and the update is dropped.
  A late update after completion is ignored because `sessionActive` is already `false`, so it
  cannot overwrite the completion screen.
- **Serial:** only `s` is used. Other characters, including `\r` and `\n`, are ignored. An `s`
  during a session is ignored (only a message is printed); the timers are not touched.

The task also prints a timestamped line for each event. This is only for testing and documentation.

## Testing procedure

The tests were run in Wokwi on the final version of the code, in one simulation run:
reset → wait → `s` → three more `s` during the session → let it finish → wait → `s` again.
`s` was typed into the Wokwi Serial Monitor input and sent with Enter.

## Results (Wokwi simulation)

Full log: [`serial_log_final_run.txt`](serial_log_final_run.txt)

```
Timed Study Session - send s to start
Ready: timers created (dormant), LED off
[19427 ms] Session started, LED on, Remaining: 10 s
[20427 ms] Remaining: 9 s
[20867 ms] 's' ignored: session already running (Remaining: 9 s)
[21427 ms] Remaining: 8 s
[21867 ms] 's' ignored: session already running (Remaining: 8 s)
[22427 ms] Remaining: 7 s
[23427 ms] Remaining: 6 s
[24107 ms] 's' ignored: session already running (Remaining: 6 s)
[24427 ms] Remaining: 5 s
...
[28427 ms] Remaining: 1 s
[29427 ms] Session complete after 10036 ms, LED off
[43643 ms] Session started, LED on, Remaining: 10 s
[44643 ms] Remaining: 9 s
...
[52643 ms] Remaining: 1 s
[53643 ms] Session complete after 10036 ms, LED off
```

### Test table

| # | Test | Expected result | Observed result (Wokwi) | Pass/Fail |
|---|---|---|---|---|
| 1 | Restart the board and wait over 10 seconds | Ready screen remains visible; LED stays off | At 17.8 s simulation time the OLED still showed *Ready / Send s to start*, RGB LED off. No timer events in the log. | **Pass** |
| 2 | Send `s` | Session starts, countdown appears and LED turns on | OLED changed to *Session running / Remaining: 10 s*, then 9 s, …; RGB LED lit blue. | **Pass** |
| 3 | Send `s` repeatedly during the session | Original session continues without extending | Three extra `s` at 9 s, 8 s and 6 s remaining were ignored. The countdown continued 1 s per step and the session still ended 10 s after the first `s` (19427 → 29427 ms). | **Pass** |
| 4 | Allow the session to finish | Completion screen appears and LED turns off after approximately 10 seconds | *Session complete* shown and LED off 10.0 s after the start (see timing note). | **Pass** |
| 5 | Wait after completion | Completion screen remains visible | The completion screen was still shown about 14 s later (simulation time 43.4 s); no more updates in the log. | **Pass** |
| 6 | Send `s` again | A new session starts with the full duration | New session at 43643 ms started at *Remaining: 10 s*, counted down to 1 s and completed after 10 s (53643 ms). LED on during the session, off afterwards. | **Pass** |

**Timing note:** each timestamp is printed after the OLED has been redrawn. Redrawing the OLED
over I²C took about 36 ms in the simulation, so the start line shows 19427 ms although the start
time was recorded about 36 ms earlier. That is why the program reports *after 10036 ms*: the
start and completion lines are exactly 10 000 ms apart, and the extra ~36 ms is the time for
drawing the completion screen before `millis()` was read for the print. (In an earlier test
version, which drew the OLED *before* starting the timers, the session took 10 072 ms; starting
the timers first fixed that.)

### Screenshots

The screenshots are cropped from the Wokwi window (simulation time at the top, the board and
OLED in the middle, the Serial Monitor at the bottom) and enlarged.

| | |
|---|---|
| **1 – Ready after reset (LED off)**<br>![Test 1](screenshots/test1_ready_after_reset.jpg) | **2 – Session started (LED blue)**<br>![Test 2](screenshots/test2_session_started.jpg) |
| **3 – Extra `s` ignored**<br>![Test 3](screenshots/test3_extra_s_ignored.jpg) | **4 – Session complete (LED off)**<br>![Test 4](screenshots/test4_session_complete.jpg) |
| **5 – Completion screen stays**<br>![Test 5](screenshots/test5_complete_stays.jpg) | **6 – New session started**<br>![Test 6](screenshots/test6_new_session.jpg) |
| **6 – New session completed**<br>![Test 6 complete](screenshots/test6_new_session_complete.jpg) | |

## Answers to the questions

**Why does this system need both a one-shot and an auto-reload timer?**
They do two different jobs. The session has to end exactly once, 10 s after it starts – that is
a one-shot timer. The display has to be refreshed again and again, once per second, while the
session runs – that is an auto-reload timer. Using the one-shot timer for the end also means the
end time does not depend on how many update events were handled or how late they were.

**Which task executes the timer callbacks?**
The FreeRTOS **timer service task** (also called the timer daemon task, `Tmr Svc`). It is created
by FreeRTOS, not by my code. Timer commands such as `xTimerStart` are sent to it through the
timer command queue, and it calls the callbacks when timers expire.

**Why do OLED updates belong in the application task?**
All software timers share the one timer service task. If a callback drew on the OLED (a slow
I²C transfer) or printed to Serial, it would block the timer service task and delay every other
timer and timer command. The callbacks should only signal an event. The application task owns the
display, Serial and LED, so only one task uses them and no mutex is needed. It can also
decide what to show (for example, completion has priority over an update).

**When are the timers dormant?**
Both timers are dormant after creation until the first `s`. After completion the one-shot timer
is dormant again automatically, and the auto-reload timer is dormant because the program
stops it in `finishSession()`. So in the *Ready* and *Session complete* states both timers are
dormant, and they run only during a session.

**How does your program prevent extra `s` commands from extending the session?**
The application task keeps a `sessionActive` flag. When an `s` arrives and `sessionActive` is
true, the program only prints an "ignored" message. It does not call `xTimerStart` or
`xTimerReset` and does not change `sessionStartMs`. Calling `xTimerStart` again on a running
timer would restart it, so this is avoided. Because the remaining time is calculated from
`sessionStartMs`, the countdown also cannot be changed. Test 3 shows this: three extra `s`
commands and the session still ended exactly 10 s after the first one.

## Use of AI assistance

I used an AI assistant (Claude) to help write the code, run the tests in the Wokwi simulator
and draft this README. I checked the result by running all six tests in Wokwi and comparing the
OLED, the LED and the timestamped Serial output with the expected behaviour. During testing
this way, two problems were found and fixed: the LED did not light on `RGB_BUILTIN` (fixed by using
GPIO 38), and the session timing was shifted by the OLED draw time (fixed by starting the timers
before drawing). The test results above are from the final code.

## Conclusion

The study timer works as required in the Wokwi simulation: a 10 s session starts only with `s`,
the countdown is updated every second from the elapsed time, extra `s` commands are ignored, and
the completion screen stays until the next session. The two software timers only send
notification bits, and all slow work (OLED, Serial, LED) is done in the application task.
