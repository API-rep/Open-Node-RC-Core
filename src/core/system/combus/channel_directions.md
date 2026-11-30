# Channel Directions

A channel is written by one board and read by others. Its `direction` says which, seen from the board that declares it: does this board produce the value, receive it, or share it? The links then carry each channel only the way its direction allows.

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
| receives it and passes it on to the other boards of its node (`BASE` only) | `downlink_pt` |

`both_or` is for an alarm that belongs to the whole node, such as the [failsafe](../failsafe/failsafe_module.md#shared-across-the-node): any board may raise it, and it stays raised as long as one board raises it.

`uplink_or` and `downlink_or` are accepted too, but only `both_or` is merged. Every `*_or` direction is for a digital channel.

## One Producer per Channel

A channel has a single producer. The builder checks that the directions declared by the boards are consistent:

- two boards that declare `uplink` for the same channel are refused;
- `both` cannot be mixed with `uplink` or `downlink` on the same channel;
- a channel received but produced by nobody is a dead channel: the build warns.

The layer of the channel decides where the direction applies:

- **`BASE`**: the direction is that of the link between nodes. Inside the node, a `BASE` channel does not travel, unless it is relayed.
- **`SYSTEM`**: declared once, on the board that produces it. The builder gives the other boards of the node the mirror direction: an `uplink` becomes a `downlink` there.
- **`BOARD`**: always `none`.

A coupler is shared by two machines, so its `.cb` is written once, from the socket side, the machine that carries. The builder gives the plug side the opposite directions.

## Relaying: `downlink_pt`

A `BASE` channel arrives on the board connected to the other node, for example the board that receives the remote. When the other boards of the node need it too, it is declared `downlink_pt`: the connected board receives it, then passes it on to them.

A relayed value has a single source, so `both_pt` does not exist. And a `SYSTEM` channel is already shared by the whole node: the relay is for `BASE` only.

## Going Further

- [`.cb` syntax](../../../../doc/configuration/cb_syntax.md): writing a channel
- [ComBus](README.md): the layers and their access rules
- [ComBus transmission](protocol/README.md): where the channels are sent and received
- [Failsafe module](../failsafe/failsafe_module.md): how a `both_or` alarm is merged across the node
- [ComBus Builder](../../../../scripts/combus_builder/README.md#direction-inside-the-node): how the directions are computed for each board
