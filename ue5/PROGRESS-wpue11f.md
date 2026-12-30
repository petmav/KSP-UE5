# WP-UE-11f: the scene's light on by default

- Cause of the Surfaces failure (read from the recorded numbers of the last run and the engine's source; to be confirmed by the new test):
  the picture helper's sRGB target made the tone mapper encode twice (0.06 shown as 0.026), the test left MPC_Ksp.Sun at its default,
  and a cast shadow took light away in linear light.
- Design: no post-process pass any more. Every lit master works out its shadowed and its lit value in gamma space (KspMaterialLight.h).
- Code written (generators, UKspSceneLight, space center, lamps, tests). Next: first build, materials, Surfaces + ShaderFormula.
