# API reference

## Callback types

```cpp
using Action  = void (*)();
using EventCb = bool (*)(uint8_t event);
```

`Action` is the type for `entry`, `exit` and `update` callbacks. An `EventCb` returns `true` when it consumed the event, which stops it bubbling. It returns `false` to pass the event to the parent.

---

## StaticState struct

```cpp
struct StaticState {
    const char*   name;          // human-readable label (or nullptr / PULSEHSM_NAME)
    Action        update;        // called every tick; nullptr to opt out
    Action        entry;         // called on entry; nullptr to opt out
    Action        exit;          // called on exit; nullptr to opt out
    unsigned long timeoutMs;     // 0 = no timeout
    int8_t        timeoutNext;   // state index to go to on timeout; -1 = none
    EventCb       onEvent;       // event handler; nullptr to opt out (event bubbles)
    int8_t        parent;        // parent state index; -1 for a root state
    int8_t        initialChild;  // default substate index; -1 for a leaf
};
```


Two macros help with tables:

| Macro | Use |
|---|---|
| `PULSEHSM_NAME("label")` | Expands to `"label"`. Removed when `PULSEHSM_NAMES=0` |
| `PULSEHSM_TABLE` | Placement attribute: `PROGMEM` on AVR, empty elsewhere. Put it on every table declaration |

A typical table:

```cpp
enum StateID : int8_t { ST_A = 0, ST_B, ST_COUNT };

constexpr PulseHSM::StaticState TABLE[ST_COUNT] PULSEHSM_TABLE = {
    [ST_A] = { PULSEHSM_NAME("A"), nullptr, entryA, nullptr, 0,    -1,   nullptr, -1, -1 },
    [ST_B] = { PULSEHSM_NAME("B"), nullptr, entryB, nullptr, 500, ST_A,  nullptr, -1, -1 },
};
```

---

## PULSEHSM_VALIDATE_TABLE()

```cpp
PULSEHSM_VALIDATE_TABLE(table, count)
```

This macro runs `static_assert` checks on `table` at compile time. It fails the build if:

- the declared element count does not match the actual number of rows
- a state has an out-of-range or self-referencing `parent`
- the parent/child links form a cycle or exceed `PULSEHSM_MAX_DEPTH`
- a composite state has an `initialChild` that is not a direct child of it
- a leaf state has `initialChild` set to anything other than `-1`
- `timeoutMs` and `timeoutNext` are not both set or both unset (a half-wired timeout can never fire)

Put it right after the table and before the `PulseHSM` instance. Anything that used to hang at runtime is now a compile error.

---

## PulseHSM constructor

```cpp
PulseHSM(const StaticState* stateTable, uint8_t count);
```

Builds a state machine over the given table. `count` must equal the number of elements in `stateTable`, which is `ST_COUNT` in the example above.

---

## begin()

```cpp
bool begin(int startState);
```

Starts the machine in `startState`. It runs the entry callbacks from the root down to the resolved leaf, and it resets the event queue and the dropped-events counter.

`startState` can be a leaf, which is entered directly, or a composite with `initialChild` set, which is resolved recursively down to the deepest initial leaf.

It returns `false` if `startState` is out of range, or if it is a composite with `initialChild == -1`. The second case is a programming error that `PULSEHSM_VALIDATE_TABLE` catches.

Call it once before the first `update()`.

---

## update()

```cpp
void update();
```

The scheduler tick. Call it once per `loop()`. Each tick does four things in this order:

1. Dequeues events one at a time (up to `PULSEHSM_MAX_EVENTS`) and dispatches each through `onEvent` bubbling. If a handler calls `transitionTo()`, the transition executes before the next event is dequeued.
2. Checks the current leaf's timeout. If it has elapsed, the transition becomes pending.
3. Runs the `update()` callbacks from the outermost ancestor down to the current leaf.
4. Applies a pending transition that was requested by a timeout or an `update()` callback.

Only the current leaf's `timeoutMs` is checked. A `timeoutMs` set on a superstate (a state with children) is never checked and never fires; use an external inactivity check in `loop()` with `sendEvent()` instead.

---

## transitionTo()

```cpp
void transitionTo(int newState);
```

Requests a transition to `newState`. When it is called from `onEvent()`, the transition runs immediately after that event is dispatched and before the next queued event. When it is called from an `update()` callback, the rest of the callback still runs and the transition is applied at step 4 of the same `update()` call. If you call it more than once, the last call wins.

A request made from `exit()` is discarded. A request made from `entry()` is applied after the new state's first `update()` callback: in the same `update()` call if an event caused the entry, and in the next call if a timeout or an `update()` request did.

`newState` can be a leaf or a composite with `initialChild` set.

---

## sendEvent()

```cpp
bool sendEvent(uint8_t event, int32_t data = 0);
```

Puts an event in the interrupt-safe ring buffer. `data` is an optional 32-bit payload that the handler reads with `getEventData()`.

Returns `true` if the event was queued and `false` if the queue was full and the event was dropped. The queue holds `PULSEHSM_MAX_EVENTS` events.

It is safe to call from an ISR. Interrupt-safety details for each platform are in [Events & Payloads](../guide/events.md).

---

## getCurrentState()

```cpp
int getCurrentState() const;
```

Returns the index of the current leaf state.

---

## getCurrentName()

```cpp
const char* getCurrentName() const;
```

Returns the `name` of the current leaf state. It never returns `nullptr`. For an unnamed state, or when `PULSEHSM_NAMES=0`, it returns `""`.

---

## getStateName()

```cpp
const char* getStateName(int idx) const;
```

Returns the `name` of the state at index `idx`. It returns `""` if the index is out of range, the state is unnamed, or `PULSEHSM_NAMES=0`.

---

## getStateElapsed()

```cpp
unsigned long getStateElapsed() const;
```

Returns the milliseconds since the machine last entered the current state. Use it inside `update()` when you need finer timing control than `timeoutMs` gives you.

---

## getPreviousState()

```cpp
int getPreviousState() const;
```

Returns the index of the state the machine was in before the last transition, or `-1` if no transition has happened yet.

---

## getPreviousName()

```cpp
const char* getPreviousName() const;
```

Returns the `name` of the previous state. It returns `""` before the first transition or when `PULSEHSM_NAMES=0`.

---

## getEventData()

```cpp
int32_t getEventData() const;
```

Returns the `int32_t` payload of the event most recently dispatched. Read it inside `onEvent()`, where it always belongs to the event being handled. It keeps its value until the next event is dispatched, and `begin()` resets it to 0, so outside `onEvent()` you may be reading an old payload.

---

## getDroppedEvents()

```cpp
uint8_t getDroppedEvents() const;
```

Returns how many `sendEvent()` calls were rejected because the queue was full since the last `begin()`. The count stops at 255. Check it to detect queue overflow at runtime.

```cpp
if (fsm.getDroppedEvents() > 0) {
    Serial.print("Events dropped: ");
    Serial.println(fsm.getDroppedEvents());
}
```

---

## isInHierarchy()

```cpp
bool isInHierarchy(int state) const;
```

Returns `true` if `state` is the current leaf or any active ancestor of it.

```cpp
// While in state STARTING (child of RUNNING):
fsm.isInHierarchy(ST_STARTING) == true
fsm.isInHierarchy(ST_RUNNING)  == true   // active ancestor
fsm.isInHierarchy(ST_FAULT)    == false  // not in the active chain
```

Handy for status displays and for logic outside the state machine.
