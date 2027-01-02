# Layout Rules

This document defines how formatting elements are assembled and organised within files.

If [`formatting.md`](formatting.md) defines the visual vocabulary, this document defines the rules used to compose it, similarly to paragraphs and tabulations in a word processor.

This document intentionally avoids semantic C/C++ decisions. Those belong to [`coding.md`](coding.md).

Whenever practical, these rules should remain simple and compatible with automated formatting tools.

---

## 1. General Principles

The layout of a file shall prioritise:

* consistency;
* readability;
* predictable navigation;
* minimal visual noise.

---

## 2. Global Spacing

* Indentation uses tabs, displayed 4 columns wide. A file still indented with spaces moves to tabs when it is next reviewed, in a commit of its own.
* Spaces only align, after the indentation: parameters under an opening parenthesis, trailing comments.
* Maximum line length is 120 columns.

Blank lines shall be used consistently:

* One blank line separates a Doxygen block (`/** ... */`) from the code it documents.
* Two blank lines separate major logical blocks (e.g. functions, declarations, Doxygen+code groups).
* Three blank lines are used instead when the block that has just been closed (Doxygen block and code together) is taller than a page, about 40 lines.
* At least one blank line shall appear before and after a section separator.
* One blank line shall precede a code comment introducing a logical step, except right after an opening brace.
* No blank line separates such comments from the code they describe.
* Inside a function, one blank line separates local declarations from the loop or condition that uses them, and precedes a final `return`.

Example (documented declarations, each shorter than a page):

```cpp
/**
 * @brief Kind of communication port.
 */

enum class PortType : uint8_t {
	NONE,
	UART
};


/**
 * @brief UART port parameters.
 */

struct UartCfg {
	uint8_t index;
};
```

Refer to the [templates](../template/) for representative spacing patterns.

---

## 3. Header File Layout (`.h`)

Recommended order:

```text
{file_banner}

#pragma once

{system_includes}
{project_includes}

{forward_declarations}

{declarations}

{eof_marker}
```

---

## 4. Source File Layout (`.cpp`)

Recommended order:

```text
{file_banner}

{system_includes}
{project_includes}

{definitions}

{eof_marker}
```

Source files should mirror the semantic order of their associated headers whenever practical.

---

## 5. Section Separators

Rules:

* Section separators delimit major themes within a file.
* At least one blank line shall appear before and after a separator.
* In practice, two blank lines will often precede a separator because the previous logical block already ends with its own separation.
* Consecutive separators are forbidden.
* Numbering is strongly encouraged when a natural progression exists.
* Numbering remains optional.

Visual form:

```cpp
// =============================================================================
// 1. CONFIGURATION
// =============================================================================
```

Refer to the [templates](../template/) for typical usage patterns.

---

## 6. Code Comments

### 6.1 Descriptive Comments

Any standalone `//` or `///` comment that describes the code immediately following it shall be indented exactly one tab deeper than that code.

This convention visually associates the comment with the statement or block it introduces and makes comment ownership immediately obvious.

The comment must remain directly attached to the code it describes. No blank line shall separate a descriptive comment from its target code.

This rule applies to:

* Step comments (`// 1. Description`)
* Sub-step comments (`// 1.1 Description`)
* Phase comments (`// Resolve effective configuration`)
* Block descriptions (`// Internal bookkeeping`)
* Compact Doxygen descriptions on their own line above a declaration (`/// Description`)
* Multi-line descriptive comment groups

This rule does **not** apply to:

* End-of-line comments (`code;  // explanation`, `member;  ///< explanation`)
* Section separators (`// === SECTION ===`)
* Configuration entry labels (`// STEERING`)
* File banners and Doxygen blocks (`/** ... */`), which stay at the level of the code they document

### Example

```cpp
void function()
{
		// 1. Validate inputs
	if (!ptr) {
		return;
	}

		// 2. Resolve effective configuration
		//    dynCfg takes precedence when active
	const Cfg* eff = dynActive ? dynCfg : cfg;

		// 3. Apply behaviour
		// 3.1 Compute delta
	uint32_t dt = now - last;

		// 3.2 Update accumulator
	accumulator += dt;
}
```

A compact Doxygen description follows the same rule, including at file scope, where the code is at column 0:

```cpp
	/// Protocol of the extension link: 115200 baud, 50 frames per second, lost after 250 ms of silence.
inline constexpr ComProtocolCfg kComProtoExt = { 115200u, 50u, 250u };
```

### Rationale

The additional indentation level distinguishes descriptive comments from executable code while preserving their visual attachment to the block they document.

Comments should be read as annotations of the following code, not as independent statements.

### 6.2 Control Flow Comments

Inside a step, a small loop or condition carries a one-line comment saying what it is for (`// Check ...`, `// Set ...`), so that the function reads through its comments alone. A step comment already covers the statement right below it: do not stack a second one.

```cpp
uint8_t combus_frame_crc8(const uint8_t* data, uint8_t len) {
	uint8_t crc = 0x00;

		// Mix each byte of the buffer
	for (uint8_t i = 0; i < len; ++i) {
		uint8_t byte = data[i];

			// Each bit of the byte, LSB first
		for (uint8_t b = 0; b < 8u; ++b) {
				// Compare the low bit of the CRC with the data bit, then shift the CRC
			uint8_t mix = (crc ^ byte) & 0x01u;
			crc >>= 1u;

				// Apply the polynomial when they differ
			if (mix) {
				crc ^= 0x8Cu;
			}

				// Next data bit
			byte >>= 1u;
		}
	}

	return crc;
}
```


---

## 7. Documentation Placement

Rules:

* Documentation immediately precedes its target.
* No unrelated code may separate them.
* Rich documentation uses Doxygen blocks.
* Compact Doxygen blocks may be used when extensive documentation would reduce readability.

Refer to [`doxygen.md`](doxygen.md).

---

## 8. Include Organisation

Rules:

* Separate system and project includes.
* Include annotations are encouraged whenever they improve understanding.
* Include comments explain purpose rather than repeating filenames.
* A shared header that only needs the ComBus channel IDs as a type declares them ahead, with their underlying type (`enum class AnalogComBusID : uint8_t;`), and never includes the generated headers: the size is enough to lay out a structure, and the generated headers would bring back include cycles.

Example:

```cpp
#include <PS4Controller.h>  // DualShock 4 Bluetooth protocol support.
```

---

## 9. Vertical Alignment

Vertical alignment is encouraged whenever it improves scanability.

Typical candidates include:

* structure members;
* container fields;
* enum values;
* designated initialisers.

Examples:

```cpp
const char* infoName;
uint8_t     count;
State*      state;
```

```cpp
UNDEFINED = 0,
STARTING  = 1,
RUNNING   = 2,
```

Alignment decisions shall favour readability over mechanical consistency.

---

## 10. Configuration Arrays

Rules:

* Preserve enum declaration order.
* Group entries according to the associated enum structure.
* Entry identification comments are encouraged.
* Compact and expanded entry layouts may coexist within the same file when readability benefits.
* A compact entry holds a few flat fields only: never a nested `{ ... }`. An entry with a nested structure is expanded.

Expanded, for a device:

```cpp
// CABIN_LEFT_MOTOR
{
	.ID       = CABIN_LEFT_MOTOR,
	.infoName = "cabin left motor",
	.channel  = AnalogComBusID::TRACTION_BUS,
	.spec     = { .type = DcDevType::DC_MOTOR, .usage = DevUsage::TRACT_WHEEL, .inverted = true },
	.port     = &boardPorts[PORT_M_1B],
	.cfg      = kWheelCfg
},
```

Compact, for short flat entries (the outputs of a group of bridges):

```cpp
static const DcDrvPins drvM1A = { .ctrlPin = GPIO32, .common = &drvCommonA };
static const DcDrvPins drvM2A = { .ctrlPin = GPIO27, .common = &drvCommonA };
static const DcDrvPins drvM3A = { .ctrlPin = GPIO14, .common = &drvCommonA };
```

---

## 11. Enum Grouping

Long enumerations may be subdivided using enum group separators.

Example:

```cpp
// --- Traction (0x10–0x1F) ---
TRACT_WHEEL = 0x10,
TRACT_TRACK = 0x11,
```

Use only when meaningful categories improve readability.

---

## 12. Debug Log Placement

Debug statements follow the indentation level of the surrounding scope.

Example:

```cpp
if (ready) {
	sys_log_info("[HW] Initialised.\n");
}
```

The logging functions are in `src/core/system/debug/logging/debug.h`.

---

## 13. EOF Marker Placement

The EOF marker shall be the final non-empty line of the file.

No additional content may follow it.

Example:

```cpp
// EOF module.cpp
```
