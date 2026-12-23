# WP-UE-16e smoke and flames as visible as in KSP (branch wpue16e)

- [x] cause measured: CPU reference of the game's display-value blending (`Tests/KspFxReference.h`) against the real pictures of the Kerbal X's climb
- [x] module `KspFxRender`: the particles are drawn onto the tone mapped picture with the game's blend functions, scene depth and sea hide them
- [x] shell: `KspEffectsDraw.cpp` builds one list of billboards for both kinds of emitters; soft edges where smoke meets something solid
- [x] engine lights follow the sunlight (intensity and falloff in display values in the dark)
- [x] main engine: the flame starts at the nozzle; its first metres were lost in linear light
- [x] tests `KspUe5.Effects.Blend` (synthetic) and `KspUe5.Effects.Climb` (game's parts, local)
- [ ] pictures before / after, cost, old masters removed
- [ ] STATUS, progress.csv, suites, PR
