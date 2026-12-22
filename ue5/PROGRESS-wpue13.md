# WP-UE-13 KSC pad scenery rendering

- [x] loader / view (KspSceneryView), subsystem hook, ground master, tests (KspSceneryTests) written
- [x] core build (own tree), editor build, create_materials
- [x] tests, parity, numbers (no screenshots; see ue5/STATUS.md)
- [x] STATUS, progress.csv
- [ ] pr_review, PR
- [x] ground material compile fix, material and colour tests (after review of PR #75)
- [x] intermittent render-thread crash: cause (mip list changed after the resource request), fix (KspTexture), tests, runs; see ue5/STATUS.md
