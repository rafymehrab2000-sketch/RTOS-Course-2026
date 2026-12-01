# RTS Final Project – "Simon Says" Memory Game with FreeRTOS

**Student:** Md Mehrab Hasan Rafy (solo project, approved by the lecturer)
**Board:** ESP32-S3 DevKitC-1 · Arduino IDE 2.x / Wokwi simulator
**Code:** [`Simon_Memory_Game/Simon_Memory_Game.ino`](Simon_Memory_Game/Simon_Memory_Game.ino) · Wokwi wiring: [`diagram.json`](Simon_Memory_Game/diagram.json)

---
## 1. What the system does
A classic memory game. The ESP32 plays a sequence of coloured LEDs with matching tones, and the player has to repeat it with the four coloured buttons.
- Every correct round adds one more step, and the sequence gets faster from level 5 and level 10.
- **Wrong button:** "WRONG! was GREEN" and an error buzz. The game is over.
- **No answer within 5 s:** "TIMEOUT!" and the game is over.
- **START/RESET** starts a new game at any time, even in the middle of a round.
- The LCD shows the level, the best score and a live countdown of the time left.

## 2. Hardware
| Part | ESP32-S3 pin |
|---|---|
| Red / Green / Blue / Yellow LED | GPIO 15 / 16 / 17 / 18 |
| Red / Green / Blue / Yellow button (to GND) | GPIO 4 / 5 / 6 / 7 (INPUT_PULLUP) |
| START / RESET button (to GND) | GPIO 12 |
| Passive buzzer | GPIO 21 |
| 16×2 LCD, I2C (address 0x27) | SDA GPIO 8, SCL GPIO 9 |

**How to use:** press **START** → watch the sequence → repeat it → the next level starts automatically. Press START again after a game over.

**Run in Wokwi:** create a new ESP32-S3 project, paste the `.ino`, replace `diagram.json`, add the library *LiquidCrystal I2C* (or `libraries.txt`), then press ▶.

## 3. Task diagram
```mermaid
flowchart LR
    BTN[(5 buttons)] -->|poll every 10 ms| IN[InputTask<br/>prio 3]
    IN -->|ButtonEvent<br/>inputQueue| GAME[GameTask<br/>prio 2<br/>state machine]
    GAME -->|FeedbackCmd<br/>feedbackQueue| FB[FeedbackTask<br/>prio 2]
    FB --> HW[(LEDs + buzzer)]
    GAME -->|writes| ST[(GameStatus)]
    ST -->|copies| STAT[StatusTask<br/>prio 1]
    GAME -->|line 1| LCD[(LCD)]
    STAT -->|line 2| LCD
    M1{{stateMutex}} -.protects.- ST
    M2{{lcdMutex}} -.protects.- LCD
```

## 4. FreeRTOS design
### Tasks (4, each with one job)
| Task | Priority | Responsibility |
|---|---|---|
| **InputTask** | **3 (highest)** | Reads all 5 buttons every 10 ms with `vTaskDelayUntil`, debounces them (stable for 30 ms), and sends one `ButtonEvent {id, time}` per press to `inputQueue`. |
| **GameTask** | 2 | The game logic (state machine IDLE → SHOWING → WAITING_INPUT → GAME_OVER). It generates the random sequence, checks the answers, handles timeout, wrong answer and reset, and writes the main LCD line. |
| **FeedbackTask** | 2 | Receives `FeedbackCmd {led, freq, duration}` from `feedbackQueue` and plays the LED and tone for the given time. |
| **StatusTask** | 1 (lowest) | Every 250 ms, copies the shared game status and shows the level, best score and countdown on LCD line 2. |

### Why these priorities
- **Input is highest** because a button press is a short event that must never be missed or delayed, even while the game logic or display is busy. It only runs for microseconds every 10 ms, so it can't starve the others.
- **Game and Feedback are equal (2)**. Both matter for gameplay, and they mostly block on their queues, so time-slicing is fine.
- **Status is lowest** because the countdown display is only cosmetic. If it's late by a few ms, nothing breaks.

### Queues
- `inputQueue` (10 × ButtonEvent) decouples button scanning from game logic. The GameTask waits on it with **`xQueueReceive(…, 5000 ms)`**. If it returns without data, that **is** the timeout, so no extra timer is needed. The queue is cleared after the sequence is shown, so presses made during the show are ignored.
- `feedbackQueue` (10 × FeedbackCmd) lets the GameTask hand over "play this LED/tone for X ms" without blocking on the sound itself.

### Mutexes
- **`lcdMutex`**: the LCD is one shared I2C device used by two tasks (GameTask line 1, StatusTask line 2). Without the mutex, two `setCursor/print` sequences could interleave and print garbage. The protected section is only the cursor + print.
- **`stateMutex`**: GameTask writes `GameStatus` (level, best, deadline) and StatusTask reads it. The reader **copies** the struct inside the mutex and formats and prints **after** releasing it, so the lock is held for a very short time.

### Timing
- `vTaskDelayUntil` for the fixed-period tasks (Input 10 ms, Status 250 ms).
- `vTaskDelay` for show and feedback durations.
- **No `delay()`** anywhere. `loop()` deletes itself because all work runs in tasks.
- Failure checks for queue, mutex and task creation are in `setup()`.

### Special situations handled
1. **Wrong answer** shows the correct colour, plays an error tone and ends the game.
2. **Timeout** (5 s with no input) is detected via the queue receive timeout.
3. **Reset** with START during a game restarts immediately. The press is pushed back to the front of the queue and reused as the new START.

## 5. Testing
| Test | Expected | Result |
|---|---|---|
| Power-on | "LCD found at 0x27", "All 4 tasks started", LCD shows "Press START" | ✅ |
| Press START | "Level 1: watch", one LED + tone, then "Level 1: repeat" | ✅ |
| Repeat correctly | `correct 1/2 … Level 2 complete`, sequence grows | ✅ |
| Press the wrong colour | `WRONG: pressed RED, expected BLUE`, error buzz, game over | ✅ |
| Wait 5 s | countdown on LCD line 2, `TIMEOUT at level 2` | ✅ |
| Press START mid-game | `RESET by player`, new game starts | ✅ |

Serial Monitor log from my Wokwi test:
```
LCD found at 0x27
All 4 tasks started
[Game] Ready - press START
[Game] New game
[Game] correct 1/1 (BLUE)
[Game] Level 1 complete
[Game] correct 1/2 (BLUE)
[Game] correct 2/2 (BLUE)
[Game] Level 2 complete
[Game] WRONG: pressed RED, expected BLUE
[Game] New game
[Game] correct 1/1 (GREEN)
[Game] Level 1 complete
[Game] TIMEOUT at level 2
```

![Wokwi running](Simon_Memory_Game/images/wokwi-running.png)


## 6. Use of AI
I used Claude to help design the task structure and write the code. I tested every situation in the table above in Wokwi myself, and I can explain each task, queue and mutex.
