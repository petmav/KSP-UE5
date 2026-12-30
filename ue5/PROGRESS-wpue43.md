# WP-UE-43: flight information panels in Unreal

- bridge `KspPanels`, widget `KspUi/KspFlightPanels`, host `KspShell/KspPanelsHost`, wired into `KspSimSubsystem`: written
- crew list of WP-UE-32 removed (portraits hold the EVA button); `KspEvaTests` updated
- tests `KspUe5.Panels.*` written (`KspPanelsTests.cpp`)
- next: build, run Panels + Eva, look at `ue5/Saved/Panels/*.png`, then Hud / FlightScreen / Menu / Input, docs, PR
- all panels built, tests pass; docs done; PR #158; merged with main (WP-UE-50) and WP-FIX-25
