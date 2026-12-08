# The Catalogue of BASE Channels

A channel shared by a whole machine type is written **once**, here, and picked by whoever needs it.

Before the catalogue, the brake of a trailer was written three times: in the tractor, in the trailer and in the coupler between them, each copy free to drift (a different theme, another safe value). Now a machine type and a coupler **pick** a model by its name, like an `#include`: the name has one type and one safe value everywhere, by construction.

---

## What Is a Model

A model is the complete definition of one `BASE` channel, a `.cb` file in this folder: its name, type, safe value (`value`, `zeroAt` for an analog one), theme and label. Nothing else. A model carries no `requires`, no `candidate` and no direction: those belong to the use, not to the channel. Two models never share a name.

The catalogue is read apart, like the couplers: nothing in it enters a node until someone picks it. A model nobody picks leaves no trace in the generated files.

`BASE` is the only scope the catalogue holds. `SYSTEM` and `BOARD` channels are created by the modules and processors that produce them, and stay in their folders.

---

## Who Picks, and How

| Who | Where | What it adds |
|---|---|---|
| A machine type | `base:` of its `<type>.mtype` | the models, as names. A type picks, it writes no direction |
| A coupler | `base:` of its `<name>.coupler` | the models that travel through it, each with its `nodeDirection`, seen from the socket |

The `BASE` of a node is the models its type picks, plus those of the couplers the node declares (`HAS_COUPLER_SOCKET_<NAME>`, `HAS_COUPLER_PLUG_<NAME>`). A model picked by both is a single channel, which takes the direction of the coupler. A coupler the type only supports, without the node declaring it, adds nothing. The extension boards take what the main board has.

A choice redefines nothing: a name only, plus the direction for a coupler. The builder refuses an unknown name, a name picked twice, and any field of the model written in the choice.

---

## Adding a Model

1. Write the channel in a `.cb` file of this folder, with `scope: BASE`.
2. Pick it in the `base:` of the `.mtype` that uses it, and in the `.coupler` that carries it if any.

A `BASE` channel written anywhere else is refused, unless it is marked `candidate: true`: a channel on trial, which becomes a model once validated. The catalogue is not the place to try an idea.

**Changing a model is a breaking change.** Every type and coupler that picks it sees its fingerprints change, so two firmwares built before and after no longer agree: reflash them together.

---

## Going Further

- [`.cb` syntax](../../../../../doc/configuration/cb_syntax.md): the fields of a channel, the errors of the builder
- [Machine families](../../machines/README.md): the `.mtype` that picks, and the steps to create a family
- [Linking nodes](../../../../../doc/linking_nodes.md): the couplers and what travels through them
- [Channel Directions](../../../system/combus/channel_directions.md): the `nodeDirection` of a coupler
- [ComBus Builder](../../../../../scripts/combus_builder/README.md): how the catalogue is read
