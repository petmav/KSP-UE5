# WP-UE-68 progress

- extraction tool ue5/Tools/extract_menu_assets.py (skin, loading, menu) written and run; output in ue5/GameAssets/{skin,loading,menu}
- KspStyle takes the skin; career windows and editor use it
- menu scene (KspShell/KspMenuScene), loading screen (KspUi/KspLoadingScreen), gauge pointer sprites (KspNeedle)
- tests KspUe5.Menu.GameLook / PlainLook; atmosphere gauge: left (core has no atmDensity in its API and the HUD has no such gauge)
- merged origin/main (with wpue63); 22 tests of Menu, Hud, FlightScreen, Input, Shell.SceneFlow, Tutorial.List pass with rendering; PR opened
