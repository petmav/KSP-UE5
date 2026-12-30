# WP-UE-11f: the scene's light on by default (done 2026-12-30)

- [x] Cause of the Surfaces failure: four of them, see `STATUS.md` "Scene light" (picture target, sun direction in the test, cast shadows,
  the sun's colour bytes)
- [x] No post-process pass any more: every lit master works out its shadowed and its lit value (`KspMaterialLight.h`)
- [x] The terrain shader's own highlight (`Tools/print_shader.py` reads which formula the game compiled in)
- [x] Space center with the light of its scene; the lamps and the glow of the air follow the light's unit
- [x] Pictures before / after in `Saved/Shots/wpue11f`; rendered groups pass; state hashes unchanged
- [ ] A look by a person; a comparison with pictures of the running game
