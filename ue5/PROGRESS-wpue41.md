# WP-UE-41 progress (branch wpue41)

- Done, compiles: `KspEditor.h` facade over `kspcore_editor.h`; `KspShell` editor camera, scene (neutral hall, markers, ghost/highlight), part icons, screen
  controller; `KspUi/KspEditorUi` widgets; scene director (main menu entries, `-KspEditor=VAB|SPH`, pause menu revert); `fly.ps1 -Editor VAB` (or SPH);
  materials commandlet `KspCreateEditorMaterials`; tests `KspUe5.Editor.BuildAndLaunch`, `KspUe5.Editor.StockCraft`.
- The four editor materials are generated and committed. Next (branch `uenext`, ue5/FIRST-RUN.md): run the tests, look at the pictures, then action groups,
  resource amounts, variants and options (`kspcore_editor.h`, "appended, WP-40d").
