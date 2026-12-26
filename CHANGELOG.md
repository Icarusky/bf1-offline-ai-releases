## BF1 Offline AI Tuning v2.1.0

### Highlights
- **Operations Mode Stability & Pacing**: Isolated Conquest vs Operations navigation paths to prevent objective stalls, accelerated 3-flag sector deadlock balancing, and added real-time dynamic balance compensation when attackers have heavy vehicle/air crew drain (fully orthogonal to manual attacker/defender sliders).
- **Dedicated Local Server Support**: Fast automatic attachment for local `-server` matches, reliable round-start custom bot naming, and clean transitional process handling.
- **Vehicle Seat Management**: Atomic same-frame driver seat priority for human players (preventing driver bailouts) plus automatic passenger-to-driver promotion when the driver exits or switches to a gunner seat.
- **Team Balance**: Automatic next-round team rebalance after mid-match team switches (resolving 31v33 carryover imbalance).

### Packages
- `BF1BotAI-Portable-v2.1.0.zip` — Full portable archive (extract and run).
- `bf1-ai-patch-v2.1.0.zip` — Incremental update archive (automatically fetched by the built-in updater with SHA-256 verification).
