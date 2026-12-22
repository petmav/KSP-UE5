# WP-29f progress (branch wp29f)
- items 1-4 implemented (stand-in ignores, impact collider route, local suspension position, PutShipToGround -> OnPutToGround)
- item 5 scenario, item 2 / 3 gates in tests/test_wheel_damage.cpp: WP-29f* 7 cases / 251 assertions pass
- item 6: leak already fixed (InputFixture); listener guard added. item 7: root cause fixed in the host (WP-UE-03), listener now resets env.CurrentGame
- next: whole-binary comparison with the baseline, fresh suite, rs=11/27, WSL syntax, pr_review, STATUS, progress.csv, PR
