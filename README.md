# nitinol

A native re-implementation of the end-4 "illogical-impulse" desktop shell for Hyprland: C++ user interface on a fork of the Noctalia engine, with services moving to Rust. The goal is the same look as the Quickshell original without Qt in memory.

**Status: early work in progress. Nothing here is usable as a daily shell yet.**

- Plan and phase status: [`plans/`](./plans/)
- Porting reference (read-only, GPL-3.0): [`reference/end4/`](./reference/end4/)
- Building: [`BUILDING.md`](./BUILDING.md) (inherited from Noctalia; being updated)

## Scope

Hyprland only. Not included: the AI chat tab, the `waffle` panel family, Noctalia's Luau plugin system.

## License

GPL-3.0-or-later, see [`LICENSE`](./LICENSE). Portions derived from Noctalia remain available under the MIT license in [`licenses/NOCTALIA-MIT.txt`](./licenses/NOCTALIA-MIT.txt). See [`CREDITS.md`](./CREDITS.md).
