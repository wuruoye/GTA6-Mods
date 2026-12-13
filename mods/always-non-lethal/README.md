# AlwaysNonLethal (`v1.1.0`)

[English](./README.md) | [简体中文](./README.zh-CN.md)

Engine-level non-lethal takedown and anti-evil (Temperament protection) plugin for **GTA VI Story Mode (v1.0.2.1, Build `1794606036`)**.

## How It Works

Verifies the 1.0.2.1 PE timestamp, image size, and 16 exact byte signatures relative to `getGameBase()` before placing 8 near-page (`±1.4 GB`) 5-byte `call`/`jmp` trampoline hooks (restored cleanly on disable or unload):

1. **Instant-Kill Interception**: Converts headshot and execution instant-kills into native knockout flags (`SHOULD_KNOCK_OUT`).
2. **Primary & Sub-Damage Pipeline Conversion**: Redirects lethal health reductions in both firearm and melee damage paths to native `ApplyKnockOutHit`.
3. **Bleedout Prevention**: Intercepts downed bleedout health-zeroing and forced death transitions so injured NPCs stay knocked out instead of dying.
4. **Master Death-State Chokepoint**: Guards `CPedHealthComponent::SetDeathState` so any bypass (vehicle impact, secondary hits, fire, scripts) clamps eligible human NPCs back to `DeathState=4` (knocked out) with living health.
5. **Anti-Evil (Temperament) Guard**: Intercepts both engine `ApplyTemperamentDelta` call sites and drops negative deltas (`delta < 0`) so combat knockouts never degrade your criminal profile toward reckless/maniac tiers, while preserving positive gains.
6. **Strict Safety Boundaries**: Always lets protagonists (`Jason` / `Lucia`) and animals behave normally; already-dead bodies are never resurrected; all toggles persist to `AlwaysNonLethal.ini`.

## Installation & Configuration

1. Install [ViceHook 0.3.2+](https://github.com/0x000NULL/vicehook/releases) and [Kerosene 0.10.1+](https://github.com/ACDevkit/Kerosene/releases).
2. Copy `AlwaysNonLethal.asi` into your launcher's `mods\` folder (Vodka / Larp / Nerr / VIctory).
3. Open Kerosene (`F4` / `F7`) → **Addons → 杀人永远非致命** to toggle:
   - Master switch (disable temporarily if a story mission explicitly requires a target death check)
   - Block negative Temperament (evil score)
   - Scope (`All Human NPCs` vs `Player Damage Only`)
   - Protect already knocked-out NPCs / Prevent downed bleedout
   - Live Temperament tier readout and interception counters

## Building

See [BUILDING.md](../../BUILDING.md) or run `build.cmd` inside this directory.
