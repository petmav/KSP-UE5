# WP-UE-32: kerbals outside their ship, in Unreal

Branch `wpue32`, worktree `D:/Projects/wt-wpue32`, from `int16`; main (`94e49fa4`) merged.

- Extraction tool with record, and a pose reference in Python that shares neither code nor files with it: all 8 kerbals, 0 missing.
- `KspEvaPose` agrees with the reference: at most 6.4e-5 cm apart. Two faults found on the way were in the check itself (single precision).
- Core: `kspcore_eva_get_look`, `kspcore_eva_jet_groups`, `kspcore_eva_board_decline`; `capi.eva` checks them.
- Shell: view, jets, lamp, visor, flags; hatch, crew list, question, prompts, refusals.
- Tests `KspUe5.Eva.*` written.
