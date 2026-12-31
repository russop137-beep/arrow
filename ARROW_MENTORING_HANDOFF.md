# Arrow – Mentoring Handoff

Handoff notes for continuing a C mentoring session in a new LLM chat.
File under work:
- Windows 11: `C:\wrk\arrow\arrow.c` (current machine)
- Linux: `~/sandbox/arrow.c` (`/home/sistemi/sandbox/arrow.c`)

Snapshot date: 2026-12-18.

---

## 1. Project

"arrow": a light, simple C alternative to the Python library python-can, wrapping Linux can-utils (`cansend`).
The goal is **learning**. The user is a beginner in systems programming and writes ALL the code by hand.

The user verified on a `vcan` interface that `cansend`/`candump` send the payload bytes exactly as typed.
The wire itself has no endianness. Endianness only matters when a **signal value** is interpreted inside the frame.

## 2. Rules for the mentor (must follow)

- Do NOT write the solution code and do NOT edit `arrow.c`. Act as a mentor.
- Explain precisely WHY each change is needed. Small generic C snippets are fine (e.g. `b &= ~(1 << k);`),
  but never the solution to the user's task.
- Work ONE point at a time. Don't dump everything at once.
- If a decision is unclear, ASK, preferably with structured multiple-choice questions.
- Discuss doubts honestly: agree when the user is right, correct precisely when not.
- Keep answers concise. Workflow: the user implements, then the mentor re-reads the file, reviews it and picks the next point.
- Explain with **concrete worked examples** (payload bytes, bit drawings, step-by-step traces). Abstract explanations
  confused the user several times. They want to understand *what* we are doing and *why* before writing code.
- Compile check:
  - Windows (MSYS2 UCRT64), from PowerShell:
    `$env:MSYSTEM='UCRT64'; $env:CHERE_INVOKING='1'; cd C:\wrk\arrow; C:\msys64\usr\bin\bash.exe -lc 'gcc -Wall -Wextra -c arrow.c -o /tmp/arrow.o'`
  - Linux: `gcc -Wall -Wextra -c arrow.c -o /tmp/arrow.o`
- No sanitizer/valgrind on Windows. Memory checks (`-fsanitize=address`, `valgrind --leak-check=full`) are deferred
  to the Linux machine.

## 3. Design decisions (agreed)

- **Frame** = ordered byte payload, 1..64 bytes (CAN FD). Struct `CAN_frame`: `ref_count`, `can_id`, `is_fd`,
  `payload_len` (bytes), `payload` (heap), `head` (linked list of signals).
- **Signal** = definition on a frame: `bit_start` (uint16_t, global payload bit 0..511), `bit_len`,
  `is_little_endian` flag **per signal**, owned copy of `name`, `next`. New signals are pushed at the list head
  (so they iterate in reverse definition order).
- **Signals are owned by the frame.** `CAN_signal *` returned by `defSignal` become dangling after the frame is freed.
- Global payload bit numbering: bit `n` = bit `n % 8` of byte `n / 8`, bit 0 is the LSB of byte 0.
- **Value input convention**: `value` is a byte array, byte 0 = least significant byte, bit 0 of each byte = LSB.
  `setSignal` reads `ceil(bit_len / 8)` bytes, only the low `bit_len` bits are used.
- **Endianness (implemented, user considers it tested and valid)**: big-endian = byte-order reversal mirrored
  **within the signal's byte window** (`byte_pos = first + last - byte_pos`), never bit reversal inside a byte.
  The DBC Motorola "walk" rule (start bit = MSB, non-contiguous bits for unaligned signals) was discussed but NOT
  adopted. Revisit only if the user asks (it also affects `defSignal` range checks).
- **Ownership / ref_count (agreed concept)**: `ref_count` counts **holders**, not sends.
  - The user holds 1 at creation. A one-shot send (`cansend` once) does not take a reference.
  - A future **cyclic/periodic sender** takes a reference when started (acquire/retain) and drops it when stopped.
  - The user's "is being sent" flag idea was discussed: a counter generalizes it (several senders sharing a frame).
  - Example: create = 1, start periodic = 2, user release = 1 (still sent), sender stops = 0 → freed.
  - No acquire/retain function exists yet, so currently release behaves like free.
- `freeCanFrame` is `static` (internal linkage): only `releaseCanFrame` is public, so the count can't be bypassed.
  It only has a real effect once the code is split into `arrow.h` + `arrow.c` + a separate file with `main`.
- **Sending**: build the `cansend` command as text, then (on Linux) run it with `system()`.
  - Format: `cansend <iface> <ID>#<hex payload>`. ID `%03X` for 11-bit, `%08X` for 29-bit (`can_id > 0x7FF`).
    CAN FD: `<ID>##<flags digit><hex payload>` (flag `1` = BRS).
  - Payload bytes are binary → converted to 2 hex chars per byte with `%02X`.
  - Built with a single write cursor `n`: `n += snprintf(cmd + n, sizeof(cmd) - n, ...)`. No hard-coded indexes.
  - Fixed buffer (~200 chars covers worst case: 64 bytes FD + 8-digit ID + iface name). No malloc.
  - The interface name is a parameter (`can0`, `vcan0`, ...). On Windows, print the command instead of `system()`.
  - `system()` goes through a shell: untrusted interface names could inject commands → validate the name.
    Long-term option: write directly to a SocketCAN socket (no shell, no can-utils dependency).
- Invariant: frames are always created via `createCanFrameObj` before `defSignal` (no null-frame guard there).
- Library errors currently `exit(1)`. Switching to error codes is planned.

## 4. Done so far

- `createCanFrameObj`: checks `payload_len` (parameter) for 0 and > 64 before allocating; payload zeroed; `ref_count = 1`.
- `defSignal`: validates bit_len, bit_start, fit in frame and NULL name before any allocation; copies the name.
- `setSignal`: bit-by-bit loop with clear (`& ~(1U << bit_pos)`) + set; big-endian mirrored inside the signal window.
- `freeCanFrame` (static): walks the signal list saving `next` before freeing (name, signal), then payload, then frame. Correct.
- `releaseCanFrame`: NULL-safe, `assert(ref_count > 0)`, decrement, free at 0. Correct.
- `main` creates a 3-byte frame (ID 0x101) with three 8-bit Intel signals (0x56, 0xAA, 0xFF), prints names and payload
  (`56 AA FF`), then calls `releaseCanFrame`. Output verified byte-by-byte. The "extra newline" the user saw was the
  terminal, not the program.

## 5. Current state of arrow.c – known problems (as of this snapshot)

The file currently does **not compile** because `sendCanFrame` is in progress. All of the points below were already explained to the user:

`sendCanFrame(CAN_frame *frame, char chn[])` (~line 241):
1. `chn " "`: string concatenation only works with literals → use format `"%s "` with `chn`. (compile error)
2. `can_id` printed with `"%s"` → must be `%03X` / `%08X` (extended). (would crash)
3. `##`/`#` lines use `sizeof(chn) - n` (pointer size) → must be `sizeof(cmd) - n`.
4. FD flags digit after `##` missing.
5. Payload loop: the stale old statement `snprintf(frame->payload[i], sizeof(frame->playload), ...)` is still on the same
   line as the correct one → delete it. The loop bound is `cmd_len` (200) → must be `frame->payload_len`; `i` should be `size_t`.
6. `char cmd[cmd_len]` is a VLA → use `char cmd[200]` or a `#define`; drop `cmd_len`.
7. Optional: if `n >= sizeof(cmd)` → truncated, error instead of sending.

`checkChannel(char chn[], size_t len)` (~line 137):
8. **Bug**: called as `checkChannel(chn, strlen(chn))`, so `strlen(NULL)` crashes before the NULL check. Pass only `chn`
   and compute the length inside after the NULL check. `len` is currently unused (warning).
9. Add checks: empty name, max length (Linux iface names ≤ 15 chars).
10. Suggested: `const char *chn` in both functions.

Other:
11. Comment on `freeCanFrame` says "garbage collection" → should say use-after-free (C has no GC).
12. `main` doesn't call `sendCanFrame` yet.

## 6. Immediate next step (where we stopped)

User fixes points 1–10 above. Then in `main`, before `releaseCanFrame(trial)`, call `sendCanFrame(trial, "can0")`.
Expected printed output: `cansend can0 101#56AAFF`.
Then test an FD frame and an extended ID (e.g. `0x18DAF110` → `18DAF110#...`).

## 7. Remaining roadmap (one at a time)

1. Finish and test `sendCanFrame` + `checkChannel` (above). On Linux: swap `printf` for `system(cmd)`, test on `vcan0` with `candump`.
2. Memory check on Linux: run with and without `releaseCanFrame` under ASan/valgrind to confirm leaks appear/disappear.
3. Split into `arrow.h` (public API), `arrow.c` (library), and a test/demo file with `main` (makes `static` meaningful).
4. `ref_count` acquire/retain function when cyclic sending is introduced (periodic sender holds a reference).
5. `setSignal` doesn't validate that the signal belongs to/fits the given frame.
6. Possibly return error codes instead of `exit()` (testability). Check for leaks on error paths when this happens.
7. Tests: single-bit signal, unaligned signal spanning two bytes, signal ending at the payload boundary,
   both endiannesses, other signals preserved after setting one.
8. Tidy-ups: remove unused `MIN_MASK_SIZE`/`MAX_MASK_SIZE`, fix typos, `const char *name` in `defSignal`.
9. Later: SocketCAN directly instead of `cansend` + `system()`.
