# Engine1999 documentation

Engine1999 is a 2D game engine in C on top of SDL2. It emulates a retro computer — a layered
80x25 text / tile / graphics / sprite display, a synthesizer, files and devices — and has a built-in BASIC dialect (tokenizer → compiler → code generator → VM)
for writing games; `BUILD` makes standalone executables. It is a work in progress: see [roadmap.md](roadmap.md) for what is open.
Players and BASIC programmers: start with the [README](../README.md). Engine contributors: [contributing.md](contributing.md).

| Document | Contents |
|---|---|
| [architecture.md](architecture.md) | Module map, data flow, how the pieces fit together |
| [sound.md](sound.md) | Software synthesizer (`synth`, `sdlaudio`): channels, wave types, timed events, proposal for `SOUND`/`PLAY`, FM plans |
| [display-engine.md](display-engine.md) | Layers, text/tile/sprite screens, SDL threading/event model, audio |
| [basic-language.md](basic-language.md) | Tokenized line format, binary program file (`.e99`) format, token set, literals, grammar summary |
| [compiler-and-vm.md](compiler-and-vm.md) | Program store, syntax tree, node types, code generator, instruction set, variable memory |
| [grammar.md](grammar.md) | **The language at a glance**: the whole syntax as a quick reference card, generated from `data/bascomp.ebnf` (also [grammar.html](grammar.html), with colors and links) |
| [vm-instructions.md](vm-instructions.md) | **VM instruction reference**: encoding, every instruction with code, stack effect, flags and details; generated from `src/basic/instset.h` by `tools/instref.pl` (`make vmref`, `make vmref-check`) |
| [build-and-test.md](build-and-test.md) | Building, executables, test programs, tooling |
| [noise.md](noise.md) | `HASH`, `NOISE`, `FBM`: pure hash and gradient / fractal noise for procedural worlds (implemented) |
| [3d-mesh-subsystem.md](3d-mesh-subsystem.md) | the M3D mesh renderer (software and OpenGL): objects, textures, lamps, fog, sky, collision, the `M3D` statements and `M3D(...)` queries |
| [world-model.md](world-model.md) | the JSON world model of the W3D sector renderer (`W3D WORLD`, `demos/deqq2.world.json`) |
| [town-map.md](town-map.md) | the town map of Deqq's House II |
| [claude-tools-quickref.md](claude-tools-quickref.md) | **Quick reference for checking work without a playtest**: headless window, scripted and recorded input, PNG screenshots, state dumps, `ASSERT`, pixel compare, fixed step clock |
| [known-bugs.txt](known-bugs.txt), [ideas-and-suggestions.txt](ideas-and-suggestions.txt), [concept.txt](concept.txt) | notes: known bugs, ideas, the original design |
| [world-subsystem.md](world-subsystem.md) | the static world of the 1987 game: world file (1000 x 1000 chunks of 500 m), RANDPATH seed field, threaded creation (steps 1 + 2 done) |
| [json-subsystem.md](json-subsystem.md) | JSON trees from BASIC: `JSON LOAD` / `SAVE` / `SET` / `GET` ..., paths like `a.b.c` (implemented) |
| [deqq2.md](deqq2.md) | **Deqq's House II**: the implementation guide and reference manual of the real-time 3D adventure on the mesh renderer: rules, architecture, the world document, things and puzzles, Deqq's AI, cars, light, sound, tests, procedure and variable reference |
| [1987.md](1987.md) | **1987**: the implementation guide of the third-person adventure toy (John, his bicycle, the countryside) on the mesh renderer: world, the skeleton-animated figure, the bicycle's physics, the camera, the test mode |
| [3d-subsystem.md](3d-subsystem.md) | the software 3D sector renderer `W3D` (Doom / Duke Nukem 3D style): sectors, walls, portals, things, movement, shots, the demos (implemented) |
| [graphics-subsystem.md](graphics-subsystem.md) | BASIC statements for layers, palettes, the graphics layer, tiles, sprites, `DESIGN` pictures, collisions and text screen areas; the `sdlscr_*` API (implemented) |
| [console-host.md](console-host.md) | The console host `engine1999c`: the BASIC system without a window for scripts and pipes (input, output, exit status, what the display statements do) |
| [security-policy.md](security-policy.md) | The security policy (implemented): what a running program may do (its folder, `Permission denied`), the questions, grants, `NAME.perm`, `--allow` / `--deny` |
| [library-support.md](library-support.md) | Library support (implemented): `LOAD LIBRARY` in programs, `LIBRARY` files, `SAVE LIBRARY`, `LIBRARIES`, compile order, names, `BUILD`, the shared libraries of the demos |
| [io-subsystem.md](io-subsystem.md) | I/O subsystem: virtual device drivers (`file:`, `mem:`, ...), `driver:name` prefixes, `OPEN`/`CLOSE`, `ADDRESS`; phases and the open sandboxing issue |
| [controller-support.md](controller-support.md) | Game controllers and joysticks (implemented): what works on a PC (Xbox, PS4, Switch pads), SDL's game controller API, `JOY()` / `ON JOY`, design points, how it is tested (also without hardware), trying a real pad |
| [ui-subsystem.md](ui-subsystem.md) | The UI subsystem (implemented): the `UI` statements, widgets (buttons, lists, scroll bars, canvas, windows), events, `ON UI`, the file requester, the editors built on it |
| [contributing.md](contributing.md) | **For contributors**: who contributed, how to build and test, how a new statement goes in, conventions, the license of contributions |
| [screen-editor-proposal.md](screen-editor-proposal.md) | **Proposal (not implemented)**: a C-64 style screen editor for text screen 0: understanding, evaluation, design and the decisions needed |
| [roadmap.md](roadmap.md) | **Open work**: the overview and priorities of everything that is still to do; the details are in the parts in [roadmap/](roadmap/) (language, sound, hosts, I/O and VM, graphics and UI, projects, done) |
| [refactoring.md](refactoring.md) | **Current in-progress refactor**: goal, status, known bugs, remaining work, limits table |

Primary sources of truth in the code: `docs/concept.txt` (display design), `data/bascomp.ebnf` (grammar),
`instset.h` (instruction set), `nodetype.h` (syntax tree nodes), `vars.h` (variable memory layout).
Where this documentation was inferred from code rather than stated in the code, it says so.
