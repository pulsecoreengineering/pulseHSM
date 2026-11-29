# Industrial machine controller

**Demonstrates:** safety-critical E-stop via superstate event bubbling, deep
hierarchy, `initialChild`, timed start-up sequence, `isInHierarchy()` for
real-time status output, `update()` for continuous monitoring.

## The problem

An industrial machine has a multi-step start-up, several operating sub-modes,
and a hard safety requirement: **any E-stop event must halt everything
immediately**, regardless of which sub-mode is active. A flat FSM duplicates the
E-stop handler in every state. An HSM puts it once in the `RUNNING` superstate.

## State diagram

```
MACHINE  (root superstate — E-stop handler here)
├── IDLE          (initial leaf; waiting for START command)
├── RUNNING       (superstate — all operational substates)
│   ├── STARTING  (initial; waits for EVT_READY, then → OPERATING)
│   ├── OPERATING (superstate — normal production)
│   │   ├── NORMAL    (initial; steady-state)
│   │   └── BOOSTING  (temporary high-speed run; timeout → NORMAL)
│   └── PAUSED    (operator paused; awaiting RESUME)
└── FAULT         (E-stop or error; awaiting RESET)
```

**Events:**
- `EVT_START`: IDLE → RUNNING (→ STARTING via `initialChild`)
- `EVT_READY`: STARTING → OPERATING (→ NORMAL via `initialChild`)
- `EVT_BOOST`: NORMAL → BOOSTING
- `EVT_PAUSE`: any RUNNING child → PAUSED
- `EVT_RESUME`: PAUSED → OPERATING (→ NORMAL)
- `EVT_ESTOP`: **any state** → FAULT (handled at MACHINE superstate)
- `EVT_RESET`: FAULT → IDLE

## Full example

```cpp
#define PULSEHSM_MAX_EVENTS 16
#include "PulseHSM.h"

extern PulseHSM fsm;   // defined below, after the state table

// ---- State indices -------------------------------------------------------
enum StateID : int8_t {
    ST_MACHINE = 0, ST_IDLE, ST_FAULT, ST_RUNNING,
    ST_STARTING, ST_PAUSED, ST_OPERATING, ST_NORMAL, ST_BOOSTING,
    ST_COUNT
};

// ---- Events -------------------------------------------------------------
enum Events : uint8_t {
  EVT_START  = 1,
  EVT_READY,
  EVT_BOOST,
  EVT_PAUSE,
  EVT_RESUME,
  EVT_ESTOP,
  EVT_RESET,
};

// ---- Hardware stubs -----------------------------------------------------
void hw_spinUp()     { Serial.println("[HW] Spinning up…"); }
void hw_startProd()  { Serial.println("[HW] Production running."); }
void hw_boost()      { Serial.println("[HW] BOOST mode."); }
void hw_normalSpeed(){ Serial.println("[HW] Normal speed."); }
void hw_pause()      { Serial.println("[HW] Paused — drives held."); }
void hw_shutdown()   { Serial.println("[HW] EMERGENCY STOP — all drives off."); }
void hw_reset()      { Serial.println("[HW] Reset complete."); }

// ---- MACHINE (root superstate) -----------------------------------------
// E-stop fires here for ANY child, regardless of depth.
bool machineEvent(uint8_t e) {
  if (e == EVT_ESTOP) {
    hw_shutdown();
    fsm.transitionTo(ST_FAULT);
    return true;
  }
  return false;
}

// ---- IDLE ---------------------------------------------------------------
void idleEntry() { Serial.println("IDLE — send START."); }

bool idleEvent(uint8_t e) {
  if (e == EVT_START) {
    fsm.transitionTo(ST_RUNNING);   // → STARTING (initial substate)
    return true;
  }
  return false;
}

// ---- RUNNING (superstate) -----------------------------------------------
void running_entry() { Serial.println("RUNNING superstate entered."); }
void running_exit()  { Serial.println("RUNNING superstate exited."); }

bool running_event(uint8_t e) {
  if (e == EVT_PAUSE) {
    fsm.transitionTo(ST_PAUSED);
    return true;
  }
  return false;
}

// ---- STARTING -----------------------------------------------------------
void starting_entry() {
  Serial.println("STARTING — waiting for hardware ready…");
  hw_spinUp();
}

bool starting_event(uint8_t e) {
  if (e == EVT_READY) {
    fsm.transitionTo(ST_OPERATING);   // → NORMAL (initial substate)
    return true;
  }
  return false;
}

// ---- OPERATING (superstate) --------------------------------------------
void operating_entry() { hw_startProd(); }

bool operating_event(uint8_t e) {
  if (e == EVT_RESUME) {
    // Re-entering OPERATING lands in NORMAL (initial substate)
    // This event fires when coming back from PAUSED.
    fsm.transitionTo(ST_OPERATING);
    return true;
  }
  return false;
}

// ---- NORMAL -------------------------------------------------------------
void normal_entry() { hw_normalSpeed(); }

bool normal_event(uint8_t e) {
  if (e == EVT_BOOST) {
    fsm.transitionTo(ST_BOOSTING);
    return true;
  }
  return false;
}

// ---- BOOSTING -----------------------------------------------------------
//  Timeout of 10 s returns to NORMAL automatically
void boosting_entry()   { hw_boost(); }
void boosting_exit()    { hw_normalSpeed(); }

// ---- PAUSED -------------------------------------------------------------
void paused_entry() { hw_pause(); }

bool paused_event(uint8_t e) {
  if (e == EVT_RESUME) {
    // Going back to OPERATING re-enters at NORMAL (initial substate)
    fsm.transitionTo(ST_OPERATING);
    return true;
  }
  return false;
}

// ---- FAULT --------------------------------------------------------------
void fault_entry() {
  Serial.print("** FAULT ** — was in: ");
  Serial.println(fsm.getPreviousName());
  Serial.println("Send RESET to clear.");
}

bool fault_event(uint8_t e) {
  if (e == EVT_RESET) {
    hw_reset();
    fsm.transitionTo(ST_IDLE);
    return true;
  }
  return false;
}

// ---- Status display (runs every second, independent of state) -----------
void printStatus() {
  Serial.print("State: ");
  Serial.print(fsm.getCurrentName());
  if (fsm.isInHierarchy(ST_RUNNING))    Serial.print("  [RUNNING]");
  if (fsm.isInHierarchy(ST_OPERATING)) Serial.print("  [OPERATING]");
  Serial.print("  uptime in state: ");
  Serial.print(fsm.getStateElapsed() / 1000);
  Serial.println("s");
}

// ---- Forward declarations ------------------------------------------------
bool machineEvent(uint8_t e);
void idleEntry();    bool idleEvent(uint8_t e);
void fault_entry();  bool fault_event(uint8_t e);
void running_entry(); void running_exit(); bool running_event(uint8_t e);
void starting_entry(); bool starting_event(uint8_t e);
void paused_entry();  bool paused_event(uint8_t e);
void operating_entry(); bool operating_event(uint8_t e);
void normal_entry();   bool normal_event(uint8_t e);
void boosting_entry(); void boosting_exit();

// ---- State table ---------------------------------------------------------
//                                    name           upd   entry           exit           ms      next       event          parent        initChild
constexpr PulseHSM::StaticState TABLE[ST_COUNT] PULSEHSM_TABLE = {
    [ST_MACHINE]   = { PULSEHSM_NAME("MACHINE"),   nullptr, nullptr,        nullptr,       0,     -1,        machineEvent,  -1,          ST_IDLE     },
    [ST_IDLE]      = { PULSEHSM_NAME("IDLE"),      nullptr, idleEntry,      nullptr,       0,     -1,        idleEvent,     ST_MACHINE,  -1          },
    [ST_FAULT]     = { PULSEHSM_NAME("FAULT"),     nullptr, fault_entry,    nullptr,       0,     -1,        fault_event,   ST_MACHINE,  -1          },
    [ST_RUNNING]   = { PULSEHSM_NAME("RUNNING"),   nullptr, running_entry,  running_exit,  0,     -1,        running_event, ST_MACHINE,  ST_STARTING },
    [ST_STARTING]  = { PULSEHSM_NAME("STARTING"),  nullptr, starting_entry, nullptr,       0,     -1,        starting_event,ST_RUNNING,  -1          },
    [ST_PAUSED]    = { PULSEHSM_NAME("PAUSED"),    nullptr, paused_entry,   nullptr,       0,     -1,        paused_event,  ST_RUNNING,  -1          },
    [ST_OPERATING] = { PULSEHSM_NAME("OPERATING"), nullptr, operating_entry,nullptr,       0,     -1,        operating_event,ST_RUNNING, ST_NORMAL   },
    [ST_NORMAL]    = { PULSEHSM_NAME("NORMAL"),    nullptr, normal_entry,   nullptr,       0,     -1,        normal_event,  ST_OPERATING,-1          },
    [ST_BOOSTING]  = { PULSEHSM_NAME("BOOSTING"),  nullptr, boosting_entry, boosting_exit, 10000, ST_NORMAL, nullptr,       ST_OPERATING,-1          },
};
PULSEHSM_VALIDATE_TABLE(TABLE, ST_COUNT);

PulseHSM fsm(TABLE, ST_COUNT);

// ---- setup / loop -------------------------------------------------------
void setup() {
  Serial.begin(115200);
  fsm.begin(ST_MACHINE);   // → IDLE (initialChild)
}

void loop() {
  if (Serial.available()) {
    switch (Serial.read()) {
      case 's': fsm.sendEvent(EVT_START);   break;
      case 'r': fsm.sendEvent(EVT_READY);   break;
      case 'b': fsm.sendEvent(EVT_BOOST);   break;
      case 'p': fsm.sendEvent(EVT_PAUSE);   break;
      case 'g': fsm.sendEvent(EVT_RESUME);  break;
      case 'e': fsm.sendEvent(EVT_ESTOP);   break;
      case 'x': fsm.sendEvent(EVT_RESET);   break;
    }
  }

  static unsigned long lastStatus = 0;
  if (millis() - lastStatus >= 1000) { lastStatus = millis(); printStatus(); }

  fsm.update();
}
```

## Why this hierarchy works

**E-stop at the root**  
`machineEvent` is the `onEvent` of `ST_MACHINE`. Since every other state is a
descendant of `ST_MACHINE`, any unhandled `EVT_ESTOP` bubbles up to this handler.
You add one state, one handler, and the safety behaviour covers the entire machine.

**Nested `initialChild` fields**  
`begin(ST_MACHINE)` resolves: `ST_MACHINE` → `ST_IDLE` (leaf).  
`transitionTo(ST_RUNNING)` resolves: `ST_RUNNING` → `ST_STARTING` (leaf).  
`transitionTo(ST_OPERATING)` resolves: `ST_OPERATING` → `ST_NORMAL` (leaf).

**`STARTING` driven entirely by `EVT_READY`**  
`STARTING` has no automatic timeout (`timeoutMs = 0`). The transition to
`OPERATING` only happens when `EVT_READY` is sent, i.e. when the hardware
explicitly confirms it is ready. If you want a safety timeout (e.g. go to
`ST_FAULT` after 5 s with no confirmation), set `timeoutMs = 5000` and
`timeoutNext = ST_FAULT`.

**`isInHierarchy()` for the status line**  
The display code asks "is the machine currently running?" without caring which
specific sub-mode it is in. `isInHierarchy(ST_RUNNING)` returns `true` for
`STARTING`, `OPERATING`, `NORMAL`, `BOOSTING`, and `PAUSED` alike.
