# The Handshake

Two firmwares at the two ends of a link may not have the same ComBus set, or the same version. If one believes that channel 3 is the brake and the other the steering, the machine does anything at all. The handshake detects it before the slightest movement: **as long as both ends do not agree, no data is applied.**

It is a consistency check, not a safety measure.

## The Contract

The contract of a link is the MD5 of the set of channels it carries, computed by the builder:

- **between the boards of a node**, the `SYSTEM` view, the same for every board of the node;
- **between nodes**, the table of the link: a coupler, or the link to a remote.

A table has two sides, and each end announces the MD5 of its own side and expects the one of the other side. Two sockets, or two plugs, linked by mistake therefore refuse each other.

The major version of the project is also part of the contract. The minor and development versions are only logged.

## The Frame

26 bytes long, it uses the reserved slot `seq == 0`:

| Byte | Size | Field |
|---|---|---|
| 0 | 1 | `SOF` = `0xAA` |
| 1, 2 | 2 | `nAnalog` = 0, `nDigital` = 0 |
| 3 | 1 | `seq` = 0 |
| 4 | 1 | `flags`: bit 0 = `ack` or `request`; bit 1 = `Combus-next` or `legacy` channel table |
| 5 to 20 | 16 | announced MD5 |
| 21, 22, 23 | 3 | project version: major, minor, development |
| 24, 25 | 2 | CRC-16/CCITT-FALSE over the previous bytes, as in the [data frame](../frame/README.md) |

## The Sequence

A link always starts `UNKNOWN`. Each end first sends a short **burst** of requests, so that one lost frame does not delay the contract, then one request at a regular pace, whatever the state of the contract.

A makes sure that B receives it:

```text
                End A                          End B
                  │                              │
                  │ ── request, MD5 of A ──────► │  answers, agreeing or not
                  │ ◄────────── ACK, MD5 of B ── │
 same MD5: STABLE │                              │
```

Then B, the same way:

```text
                End A                          End B
                  │                              │
                  │ ◄────── request, MD5 of B ── │
          answers │ ── ACK, MD5 of A ──────────► │
                  │                              │  same MD5: STABLE
```

To become `STABLE`, each end needs a proof:

- **A two-way end** waits for the ACK of its own request: it then knows that the other end receives it.
- **A receive-only end** listens as to a radio broadcast: it cannot answer, so the request of the sender is enough.

The contract falls back to `UNKNOWN` on:

- a refused handshake: MD5 and major version are compared every time, not only at the start;
- a silence longer than the timeout of the link, after data;
- on a two-way end, no ACK for several requests: the other end no longer receives us;
- a reset of the transport;
- a link through a coupler that is uncoupled.

The link is then no longer alive, and the [supervisor](../link/README.md#at-runtime-the-supervisor) reports its loss.

## Candidate Channels

A candidate channel is a channel added on trial, after the stable channels. It lets two firmwares of neighbouring versions talk to each other. This is what bit 1 of the [flags](#the-frame) is for: a *next* handshake announces the MD5 with the candidates, a *legacy* handshake the MD5 of the stable channels only. These modes only concern the links between nodes: a link between the boards of a node carries its candidates in its single set.

| Mode | When | Channels sent |
|---|---|---|
| **next** | both ends have the same candidates | all of them |
| **stable** | the candidates differ | the stable ones only; the candidates keep their default value |
| **legacy** | this end has no candidate | all of them: there are only stable ones |
1
How it works: an end with candidates first tries *next*: if the other end announces the same candidates, the link runs in next mode, otherwise it falls back to stable. A next handshake only chooses **the mode, never the contract**: it cannot drop a link. After a loss, the end tries *next* again.

The candidates always follow the stable channels on the wire: a next frame read in stable mode stays right on its stable part.

## Going Further

| File | Content |
|---|---|
| `combus_handshake.h`, `.cpp` | Constants, per-link context, shared helpers |
| `combus_handshake_rx.h`, `.cpp` | Decode a frame, compare, update the contract |
| `combus_handshake_tx.h`, `.cpp` | The burst, the periodic requests and the ACKs |

Around the handshake:

- [ComBus transmission](../README.md): the overview
- [Data frame](../frame/README.md): what the contract protects
- [Coupling and pairing](../coupling/README.md): the other frame of the `seq == 0` slot
- [Linking nodes](../../../../../../doc/linking_nodes.md): why both ends must agree
