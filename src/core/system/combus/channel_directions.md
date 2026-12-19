# Channel Directions

A channel is written by one board and read by others. Its direction says which, seen from the board that declares it: does this board produce the value, receive it, or share it? The links then carry each channel only the way its direction allows.

## The Idea

A direction works like the permissions of a shared file, seen from a link:

- `uplink` is read-only for the link: the board writes, the other end reads;
- `downlink` is writable by the link: the other end writes, the board reads;
- `both` is read-write: either end may write it;
- `none` is protected: the channel never leaves the board.

So a received frame can only change the channels that the other end is allowed to write.

## Choosing a Direction

| My board… | I write |
|---|---|
| produces and shares the value | `uplink` |
| receives the value | `downlink` |
| exchanges it both ways | `both` |
| keeps it to itself | `none` |
| shares an alarm that every board may raise | `both_or` |

`both_or` is for an alarm that belongs to the whole node, such as the [failsafe](../modules/failsafe/README.md#shared-across-the-node): any board may raise it, and it stays raised as long as one board raises it.

`uplink_or` and `downlink_or` are accepted too, but only `both_or` is merged. Every `*_or` direction is for a digital channel.

## Inside the Node

Between the boards of a node, each scope travels its own way:

- **`SYSTEM`**: declared once, on the board that produces it, with `boardDirection: uplink`. The builder gives the other boards of the node the mirror direction: an `uplink` becomes a `downlink` there.
- **`BASE`**: the profile of the machine (its models are picked from the [catalogue](../../config/combus/channels/README.md)) writes no direction. The **main board** (`IS_MAINBOARD`) produces it, and the extension boards receive it: a frame between the boards never overwrites what the main board produces. The channels a coupler brings are broadcast the same way: the extensions take the couplers of the main board, so that every board of the node has the same contract. One exception: a `both_or` channel of a coupler stays shared by OR between all the boards.
- **`BOARD`**: never leaves its board.

The remote and the couplers belong to the main board: a build refuses `HAS_REMOTE`, `HAS_REMOTE_*` or `HAS_COUPLER_*` on any other board. A board alone is the main board of its node.

A channel has a single producer. The builder checks that the directions declared by the boards are consistent:

- two boards that declare `uplink` for the same channel are refused;
- `both` cannot be mixed with `uplink` or `downlink` on the same channel;
- a channel received but produced by nobody is a dead channel: the build warns.

## Between Nodes: `nodeDirection`

What leaves the node goes through a coupler. A coupler is shared by two machines, so its `.coupler` is written once, from the socket side, the machine that carries, and the builder gives the plug side the opposite directions:

- `uplink`: the machine computes the value and sends it to the plug (the brake of a trailer);
- `downlink`: the machine receives it from the plug (the tilt of a bucket);
- `both_or`: a fault shared by the whole convoy.

Only the channels of the coupler travel on the link, through its table. The machine computes what it sends to the plug: the [remote](../../../remotes/README.md) only sends its inputs.

## Going Further

- [`.cb` syntax](../../../../doc/configuration/cb_syntax.md): writing a channel
- [ComBus](README.md): the layers and their access rules
- [ComBus transmission](protocol/README.md): where the channels are sent and received
- [Failsafe module](../modules/failsafe/README.md): how a `both_or` alarm is merged across the node
- [ComBus Builder](../../../../scripts/combus_builder/README.md#direction-inside-the-node): how the directions are computed for each board
