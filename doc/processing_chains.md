# Processing Chains

## From a Stick to a Machine

In classic RC, a stick drives a servo directly: push the stick, the servo moves, at once and as far. A real machine does not behave like that. A truck takes time to gather speed, and keeps rolling when you let go. Pulling the stick back while it moves forward brakes it first, and only then reverses. A steering ram moves at its own pace, not at the pace of your thumb.

Between the command and what the machine does, there is a behaviour. In Open RC Node, that behaviour is written in **processing chains**.

---

## One Subsystem, One Chain

A machine is made of **subsystems**: the steering, the brake, the traction, the dump body, the horn. Each one has **its chain**. The chain takes a command (a stick, a button) and writes the value the machine obeys: the steering position, the brake force, the speed of the wheels.

A chain is a short list of **steps**. Each step is a small generic tool: take the absolute value, scale a range, follow a ramp. Assembled in a few lines, they make the behaviour of a subsystem, and the same tools serve every machine.

When a behaviour is too specific for a list of tools (the brake of a reversal, the inertia of the wheels), a chain uses a **block** instead: a piece of logic written once for that task, which the chain plugs in like a step.

A chain is not programmed: like a channel, it is **declared**, in a small text file next to the machine it belongs to.

---

## Two Levels: Minimal and Simulation

The same machine can be driven two ways, switched from the remote:

* **minimal**: the command goes straight to the machine. The stick drives the wheels, the steering follows the stick. Simple, immediate, handy to test a machine;
* **simulation**: the machine behaves like the real one. The wheels gather speed and slow down, pulling the stick back brakes before it reverses, the rams move at their own pace.

Both levels live in the same chain. Its first part runs in both, and is the whole of the minimal level. The simulation adds its parts after it, and refines what the first part wrote. A subsystem is written once, whatever the level.

---

## Every Loop, the Same Order

A machine runs its chains many times a second, always in the same order:

```text
  the inputs        the chains                       the outputs
  of this loop ───► first parts ─► simulation ─────► motors, lights,
  (remote, faults)                 (sim level only)  link, dashboard
```

The chains do not wait for one another. When a chain needs the value of another one (the traction reads the brake, the brake reads the direction of the traction), it reads it as it was at the end of the previous loop. So the order in which the chains run never matters, and a new chain never has to find its place among the others. The price is small: a few hundredths of a second between two chains, far below what a driver can feel.

---

## Written Once, Tuned Where Needed

A chain can be written at several places, from the most generic to the closest to the machine:

* **the core**, for what every machine shares;
* **the machine type**, for what all dump trucks share;
* **the machine**, for what only this truck does.

The closest one wins. A machine writes only what it changes (its own simulation of the traction, a heavier steering) and keeps the rest of its type.

Some chains must not be rewritten freely. A chain can **protect** itself: it then lets a machine tune its settings, never change its steps.

---

## The Chains of the Core

That protection is what the core uses for safety. The **run level** of a machine (idle, running, turning off, asleep, shut down) and its **ignition key** are chains of the core, protected. Every machine gets them; a machine only tunes them, for instance how long the key must be held to stop. The **failsafe**, which stops the machine when a link or the battery fails, works with them.

A machine type adds the behaviour of its subsystems; the core keeps the rules that make it safe.

---

## Learn More

* [`.cbchain` syntax](configuration/cbchain_syntax.md): writing a chain.
* [Processing Chains in Depth](../src/core/system/combus/processors/chains.md): how the chains run, read each other and replace each other.
* [ComBus Processors](../src/core/system/combus/processors/README.md): the steps and the blocks.
* [Run level module](../src/core/system/modules/runlevel/README.md) and [Key module](../src/core/system/modules/key/README.md): the protected chains of the core.
* [Failsafe module](../src/core/system/modules/failsafe/README.md): the faults and how serious they are.
* [ComBus](combus.md): the channels the chains read and write.
