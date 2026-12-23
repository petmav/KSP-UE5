---
name: wp40c-editor-leftovers-lessons
description: WP-40c editor leftovers - scripted-gate pattern, C# default quaternions, cite lines from the file itself, long commands on Windows
metadata:
  type: project
---

- Editor gates: extend `tools/wp40/session_ref_lib.py` (sessions) or write a small scripted reference like `compound_reference.py`; new behaviour passed bit-exact first time when the Python was written from the C#.
- C# `Quaternion` fields without an initialiser are (0,0,0,0), not identity; a gate on state after Awake catches this.
- Take cite line numbers from `grep -n` on the decompiled file (piping through `tr -d` + `awk`/`sed` ranges gave offsets); `tools/wp28/check_cites.py --cs-root D:/Projects/KSP-UE5/decompiled/KSP-Decompiled/Assembly-CSharp --fix` repairs them. `pr_review.py` compares commits: commit before running it.
- Windows: Bash calls over about 180 s move to the background whatever `timeout` says; a `-Ci` incremental build takes 4-6 min under multi-agent load.
- WSL `g++ -fsyntax-only` on tests needs `-Itools/support -Itools/golden_runner` and the `KSPCORE_*` path defines.
