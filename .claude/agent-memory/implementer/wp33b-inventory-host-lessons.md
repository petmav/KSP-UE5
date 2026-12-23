---
name: wp33b-inventory-host-lessons
description: "Intermittent host crashes: build one capi test with AddressSanitizer on MSVC; C# Behaviour.enabled is not the KSPField isEnabled; destroyed parts must outlive the frame"
metadata:
  type: feedback
---

An intermittent access violation in a hosted capi test is best found with a separate AddressSanitizer tree, not with printf.

**Why:** WP-33b had four uses of freed memory; printf tracing took hours and found one, ASan named all of them with file:line.

**How to apply:** under `core/build/asan`, vcvars64, `-DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS="/fsanitize=address /Zi /EHsc /bigobj" -DCMAKE_EXE_LINKER_FLAGS=/DEBUG`, `CCACHE_DISABLE=1`, build only the one target; run with the MSVC `bin/Hostx64/x64` folder on PATH. A C host test must call `kspcore_sim_destroy` before `kspcore_game_shutdown`, or static destructors report noise.

Porting traps behind them: C# `Modules[i].enabled = false` is Unity's Behaviour.enabled, not the persistent `isEnabled`; `Object.Destroy` acts at the end of the frame and a destroyed object compares equal to null, so a raw pointer in the port needs a deferred list or a weak reference.
