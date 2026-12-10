# ComBus Processors: The Rules

A processor is one small step of a chain: it takes the value of the pipeline, does one thing to it, and hands it on. A chain assembles processors the way a machine type assembles channels. These are the rules every processor follows, so that a chain can be read, tested and replaced without opening its steps.

The vision of the framework (stages, future uses) is in [the roadmap and inventory](~README.md). This page is the contract.

---

## What a Processor Is

A processor is a function and a few plain structures:

```text
void cb_<name>_fn(CbProc* proc, int32_t& value, bool& claimed);
```

| It reads | Where |
|---|---|
| the pipeline value | `value` |
| a secondary input | `proc->inValue`, injected by the runner from `inCh` |
| its configuration | `proc->cfg`, or `proc->dynCfg` when set |
| its own memory | `proc->state` |
| the hour | `cb_now_ms()` |

| It writes | Where |
|---|---|
| the pipeline value | `value` |
| the claim: the rest of the chain is skipped | `claimed` |
| a secondary output | `proc->outValue`, committed by the runner to `outCh` |
| its own memory | `proc->state` |

It writes **nothing else**, and it never reads the bus or the clock by itself: the runner gives it its input, and `cb_time.h` gives it the hour.

---

## Values in a Chain

The bus holds **16 bits, unsigned**. A chain computes in **32 bits, signed**. The runner (`proc_chain.cpp`) converts at both ends, so that a processor never has to know where the neutral of the bus is.

```text
 bus (16 bits, unsigned)          chain (32 bits, signed)              bus (16 bits, unsigned)

   input channel ──► read ──► value ──► processor ──► processor ──► write ──► output channel
                     │                                                │
                     centred channel: subtract CbusNeutral            centred channel: add CbusNeutral
                     other channel: as it is                          then hold the value in 0..CbusMaxVal
```

**Reading.** The `zeroAt` of the channel says where its zero is. A centred channel (`zeroAt: neutral`: a stick, a speed with a direction) is read with 0 at the neutral; the sign is the direction. Any other channel (a brake level, an engine speed, a gear) is read as it is.

| Centred channel on the bus | What the processor gets |
|---|---|
| 0 | -32767 (`-CbusNeutral`): full travel backwards |
| 32767 (`CbusNeutral`) | 0: at rest |
| 65535 (`CbusMaxVal`) | +32768 (`+CbusSide`): full travel forward |

**Computing.** Ordinary signed integers, with ample room: `abs(-16384)` is 16384, doubling it does not overflow, `value < 0` means backwards. 0 is rest, on every centred channel.

**Writing.** The runner adds the neutral back for a centred channel, then **holds** the value within what the bus can carry: it is never truncated.

| Value written to an uncentred channel | On the bus |
|---|---|
| -5 | 0 |
| 1234 | 1234 |
| 70000 | 65535 |

The secondary input (`inCh`, `inValue`) and output (`outCh`, `outValue`) of a step are converted the same way, each according to its own channel.

### Writing a Processor

- Take `value` as signed. On a centred channel, compare with 0, never with `CbusNeutral`.
- A processor that expects a magnitude (a brake force, an engine speed) says so in its contract, and counts a negative value as 0.
- Never cast `value` to an unsigned type before testing its sign.

### Crossing Between a Centred and an Uncentred Channel

A chain that copies a centred channel to an uncentred one loses the negative half, unless a step adds the neutral. The bypass does it on claim (`offsetOnClaim`): the direct drive of the dumper truck uses it, since `ESC_RPM_BUS`, an engine speed, then carries the raw position of the stick.

---

## The Rules

**1. The configuration is constant.** `cfg` is a plain structure of integers, booleans, enumerations and `std::optional`, in flash. A field has a default or is written by the chain; the processor never evaluates anything else.

**2. `dynCfg` is the same configuration, in RAM.** An optional pointer to a copy of `cfg`, for a configuration edited on the fly. The processor reads `dynCfg` when it is set, `cfg` otherwise. Only an editor (console, dashboard, remote) or the module that owns the processor writes it. It is never a link to the configuration of another processor.

**3. The state is private and starts at zero.** `state` belongs to one line of one chain. A zero-initialised state (`{}`) is a valid first state. An edge, a memory, a latch lives here, never on the bus.

**4. The hour comes from `cb_now_ms()`.** A time window is a **flag and a start**, compared with `now - start < duration`. An absolute deadline is never stored, and `0` is never a marker. This is what keeps a window right when `millis()` goes back to zero, after 49.7 days. A test installs its own hour with `cb_time_set_source()`.

**5. A step is pure.** It writes only what the table above lists. Processors that must write in each other's configuration or state are not independent steps: they belong to a **module**, one unit with a common state, whose contract is its channels. Nothing of it shows in a chain. The traction (ramp, brake, cruise, gearbox) is such a module, still to be built: until then, its processors write in each other's `CbRampCfg` and `CbRampState`, an exception that stays marked in the code.

**6. A shared datum has one producer.** As for a `SYSTEM` channel. A second writer is refused, so no priority between processors is needed.

**7. A chain of the `source` stage holds stateless processors only.** Their output depends on the pipeline value, their configuration and their secondary input, nothing else: no `state`, no hour.

**8. The structures sit at the head of the processor's header.** `Cfg` and `State` next to the function they serve. The folder `include/struct/combus/processors/` is deprecated; its structures move to their headers when each processor is next reviewed.

**9. A processor has its test.** Every processor is pinned in `test_processors` (`pio test -e test_processors`): what it writes for a fixed input, with its configuration, and its behaviour across the wrap of `millis()`. A change of behaviour fails there.

---

## Adding a Processor

1. Write the header: the `Cfg` and `State` structures, then the function, with its contract in the Doxygen block.
2. Write the function in the `.cpp`, following the rules above.
3. Add its cases to `test/test_processors/test_processors.cpp`, and the source file to the env `test_processors` of `platformio.ini`.
4. Check that a zero `State` is a valid first state, and that a window of time holds across the wrap.

---

## Going Further

- [Roadmap and inventory](~README.md): what processors are for, the stages, the vision
- [Tests](../../../../test/README.md): the suite `test_processors` and how to run it
- [ComBus](../README.md): the channels the processors read and write
