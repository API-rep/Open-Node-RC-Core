# Coupling and Pairing

A link through a coupler only exists when two elements are hitched (`LinkActivation::ON_COUPLING`). When several machines are in range, the question is **who is hitched to whom**.
This document describes the mechanics. For the principle (coupler, socket, plug, what happens when hitching), start with [Linking nodes](../../../../../../doc/linking_nodes.md).

Vocabulary: the **socket** (`SOCKET`) is the side that carries, the **plug** (`PLUG`) the side that is carried, as on a real truck: the socket is on the truck, the plug on the cable of the trailer.

## The Idea

The trigger of the coupler, for example a hitch sensor, starts a pairing on both sides at the same moment. Both ends then make sure they are talking to each other, and not to another machine in range. If a second candidate answers, the pairing ends in a conflict, and the link stays off.

## The Coupling Frame

It comes before the handshake: while pairing, nothing else passes, and the handshake only starts once the link is coupled. It does not make a link alive and does not touch the contract. It shares the header of the [data frame](../frame/README.md#telling-frames-apart), with a frame counter of 0 and its own flag. It carries a request or an answer, its number, the address of the sender and the age of its hitching; its layout is described in [`combus_coupling.h`](combus_coupling.h).

A firmware that does not know this frame takes it for a broken handshake: the CRC fails, and it [searches for the next frame](../frame/README.md#finding-frames-in-the-bytes), without touching the contract.
## Pairing

Both pairing triggers rise at the same moment, so each end measures the **age of its hitching**: two machines really hitched together announce almost the same one. The socket asks several times who is hitched to it, and the pairing compares the ages of the answers with its own.

```text
         trigger true for engageMs
   DETACHED ───────────────────▶ PAIRING
       ▲                           │
       │                           ├── one candidate, enough answers ───────────▶ COUPLED
       │                           ├── two candidates, mixed coupling requests ─▶ CONFLICT
       │                           └── not enough answers (socket) ─────────────▶ FAILED
       │
       └── trigger false for releaseMs, from any state
```

| State | The link |
|---|---|
| `DETACHED` | is off |
| `PAIRING` | trigger rises: only decodes coupling frames, the others are dropped |
| `COUPLED` | works normally |
| `CONFLICT` | stays off until the trigger falls and rises again |
| `FAILED` | stays off; the socket retries as long as the trigger stays true |

**Socket side**: it sends a few requests, at irregular intervals, then listens one last time. An answer counts if both hitched at the same moment, within a small tolerance.

- No answer, or not enough of them: `FAILED`, retried a few times while the trigger stays true.
- Two identities, or mixed coupling requests (another socket asks with a matching age): `CONFLICT`, never retried.
- A single identity, answering almost every request: `COUPLED`.

**Plug side**: it listens and answers every request whose age matches, after a short random delay, so that two plugs do not answer over each other.

- A single socket, over almost every request: `COUPLED`.
- Two sockets: `CONFLICT`, and it no longer answers.
- Fewer requests: it starts listening again.

The number of requests, the delays and the retries are the constants of [`combus_pairing.h`](combus_pairing.h).

## Once Coupled

The address of the peer is kept and handed to the port: a port with several possible peers, such as a radio, then only listens to this one.

The link then starts like the others: [handshake](../handshake/README.md), then data.

## Loss

A coupled link has its own failsafe contributor, named by its `CouplingDev` (for example `TRAILER_LINK_FAIL`), never `NODE_LINK_FAIL`: the machine puts it in the chain of its choice. It is at fault only when hitched without a healthy link: a pairing that failed or conflicts, a paired link lost, or a link [refused at boot](../link/README.md#at-runtime-the-supervisor), which can never pair. A short loss of contact, under `releaseMs`, is tolerated: it does not release the coupling.

The `CouplingDev` can also name a `coupled` channel, true once paired, for the chains that need to know that the element is there.

## The Passive Coupler

A coupler without a node on the other side, such as a tool, has nobody to talk to. Its trigger is its presence detector: `COUPLED` once the detector has settled, without pairing.

## Going Further

- [ComBus transmission](../README.md): the overview
- [Link manager](../link/README.md): how a link is described and supervised
- [Handshake](../handshake/README.md): what follows pairing
- [Failsafe module](../../../failsafe/failsafe_module.md): where the contributor of a coupler goes
