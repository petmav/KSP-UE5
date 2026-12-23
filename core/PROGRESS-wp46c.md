# WP-46c progress (branch wp46c)

1. Science result dialog (host/science_dialog), flight autosave, editor part purchase, recovery dialog data, kspcore_career.h: done.
2. Command number check (tools/ci/check_command_numbers.py, ctest capi.command_numbers): done.
3. capi.career_dialogs + reference, unit test of the questions, capi.career_real (optional, local prefab file): written; passing.
4. STATUS.md section, full suite (108/108), random orders 11 and 27 (1247/1247), pr_review: done; origin/main merged; PR.

Facts: KSP has no save on EVA in the C# (FlightEVA / KerbalEVA have none). The career limits at launch (part count, mass, size) were
already refusals from #102. kspcore_career.h commands: 112-121. The autosave is opt-in: the save snapshot moves the flight state.
