# Force weld and Demon Essence

## Demon Essence

What demon lords leave behind, and what force welds are paid with. One item (`essence` in `zones/generic/essence.itm`) holds any number of them. Use one stack on another to put them together, use a stack with an empty hand to take one off. It can be traded, sold and stored like the stones. Code: `src/essence.c`.

A monster's `CDT_DEAD` driver calls `essence_drop(cn, co, n)`: `cn` the dying monster, `co` who killed it, `n` how many. They lie in the body like any other loot, and a `TEL ... ev=essence` line counts them (docs/telemetry.md). `essence_create(n)` makes the item for any other source.
