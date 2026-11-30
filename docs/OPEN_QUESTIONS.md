# Open questions

**Claude: don't resolve these yourself.** Use the value currently in the spec and ask the user when the question becomes blocking. When resolved, move the answer to DECISIONS.md and update the relevant doc. "Rec." is Claude's recommendation, not a decision.

| # | Question | Current placeholder | Blocking at |
|---|---|---|---|
| 1 | Verify against the Rev 3 technical manual: oscillator frequency knob span and stepping (currently ±24 semitones, semitone steps) | as in 01-parameters.md | milestone 4 tuning |
| 4 | Envelope time ranges (A 1 ms–10 s, D/R 1 ms–15 s): check against hardware measurements if available | P5X values | milestone 4 |
| 6 | Add a filter-cutoff destination for aftertouch? | Wheel-Mod amount only | after milestone 6 |
| 9 | Factory preset list: names and categories for the 40 patches | none yet | milestone 6 |
| 10 | Milestone 7 SSM2040 mode needs its own spec (filter model + envelope curve differences) before starting | – | milestone 7 |
| 36 | Art source: the user is hand-modelling the instrument in Blender (scripted meshes were a topological mess). This replaces "all geometry built by code; no hand-edited .blend committed" (13-art-pipeline.md, CLAUDE.md locked decisions). Open: commit the user's .blend as the geometry source (size? Git LFS?), materials applied by script (option A) or in the .blend (option B), and how the determinism test applies | scripts build everything | milestone 5a |
| 37 | Art determinism: Cycles renders are bit-identical without the denoiser, but OpenImageDenoise varies a few pixels by 1/255 between runs (8 of 2 M panel pixels; even single-threaded). 13 § Tests wants identical hashes. Rec.: compare images with a max difference of 1/255 instead of hashes (or drop the denoiser and raise samples ~4x) | identical hashes | milestone 5 sign-off |
