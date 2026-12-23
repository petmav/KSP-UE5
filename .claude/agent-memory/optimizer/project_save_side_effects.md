---
name: save-side-effects
description: A save changes a flight only through KSP's own debris rule; our own faults there were reads of freed memory, which only AddressSanitizer in WSL shows; traps of that build
metadata:
  type: project
---

A save (`Game::Updated`) replaces and frees every loaded vessel's `ProtoVessel`. The C# keeps the old object for whoever still points at it, our raw pointers do not. A bit-for-bit comparison of two runs does not show this: freed memory mostly still holds the old bytes.

**Why:** in WP-FIX-14 (2026-12-24) all frames were equal with and without saves (but for KSP's `DECLUTTER_KSC`, FlightState.cs:57), and AddressSanitizer still found five reads of freed objects: coroutines that keep a raw `this` or argument, a `const std::string&` into an object that the callee destroys, lists of parts on a stage that was unloaded.

**How to apply:**
- Lifetime question: build a copy of the tree in the WSL file system with `-fsanitize=address` and fly stock craft with every part button pressed. A larger `quarantine_size_mb` names who freed an object that was freed long ago ("wild pointer" without it).
- After copying changed sources there, `touch` them: `rsync -a` keeps the Windows time, which is older than the objects, and ninja then builds nothing. Two runs here tested old code that way.
- A Unity `part != null` on a list that can outlive a stage needs a look into `Part::allParts`. A new call in a destructor can reach such a list: rerun the sanitizer after the fix, not only before.
- `capi.save_twin_*` guards the bit side. See [[determinism-faults]], [[delayed-calls-and-destroyed]].
