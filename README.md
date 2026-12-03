# TTRPG

A system-neutral virtual tabletop built in Unreal Engine. The DM owns the
authoritative campaign; players use configurable tools and may prepare changes
offline for DM approval.

The initial presentation is a top-down 2D tabletop. The architecture should allow
a later TaleSpire-like 3D view and optional per-user VR controls without replacing
the campaign model. One application serves players and DMs; premium campaign
capacity is a proposed commercial model, with exact entitlements still undecided.

## Repository and Unreal workspace

This repository is the source of truth for product code, design, and reusable
authored assets. The current Unreal template is a disposable development host:

```text
TestProject/
  TestProject.uproject       # Local Unreal host; not part of this repository
  Content/                  # Existing template content
  Source/                   # Existing template module
  GPT/                      # This Git checkout
    Overview/               # Original product outline
    Docs/                   # Accepted decisions, architecture, milestones
    Plugins/TTRPGCore/      # Product code, built directly by the host
    Scripts/                # Repeatable host setup, build, and tests
```

There is no code copy/synchronization step. `Connect-UnrealProject.ps1` adds this
checkout's `Plugins` directory to the host's `AdditionalPluginDirectories` and
enables `TTRPGCore`. The script preserves a descriptor backup before changing it.
Run it again when moving the checkout or using a different Unreal host.

Keep product-specific assets under plugin `Content` directories so they travel
with the repository. The current template's maps and assets remain in the local
host. Before adding substantial binary content, select Git LFS or another versioned
asset store and validate a clean restore. A complete distributable host project
will be added before packaging; this initial checkout is not a standalone game.

## Development

Current baseline: Unreal Engine 5.8.3, Windows, Visual Studio C++ tools.
From this checkout, using PowerShell 7:

```powershell
./Scripts/Connect-UnrealProject.ps1 -ProjectPath ../TestProject.uproject
./Scripts/Build.ps1 -ProjectPath ../TestProject.uproject -EngineRoot D:/EpicGames/UE_5.8 -Target TestProjectEditor
./Scripts/Test.ps1 -ProjectPath ../TestProject.uproject -EngineRoot D:/EpicGames/UE_5.8
```

Engine and project paths are arguments, not product-code constants. Close the
editor before a full build. Tests run headlessly and store reports in the host's
`Saved/TTRPGAutomation` directory. Build before testing after code changes.

Read [the accepted direction](Docs/Product-Decisions.md),
[the architecture](Docs/Architecture.md), and
[the first milestone](Docs/Milestone-1.md).

## Current implementation

The plugin includes the original in-memory campaign review model and a playable
top-down tabletop. Build offers wall brushes, area editing, layout undo and map
exchange. Play keeps dice, macros, sheets and encounter controls close to the
board. Token Edit and Script retain dedicated workspaces, and a DM can preview a
player's view.

Build's terrain palette paints colored floor materials and stamps modeled props
with a brush or rectangle. River Crossing and Ruined Hall provide editable
Diorama starters. Token Edit imports static STL and OBJ miniatures into a local
library for use on character tokens.

Choose **3D Space** to build stacked floors and stairs, orbit the board, and
run encounters with flying or floating tokens. **Skybridge (3D)** is an editable
starter with a raised crossing and open air underneath.

The prototype has multiple square/hex maps, player assignments, image backgrounds,
wall-blocked sight/lights, map duplication/deletion, movement budgets, initiative
and DM-reviewed forced moves. Token defaults and instance attributes support
system-neutral sheets, conditions and resource bars. Lua macros and map/token
events run in a bounded local runtime with role-appropriate data and commands.
Session format v3 preserves these records and imports older saves without running
saved scripts. Lua source is bundled with its upstream license; there is no
runtime download or paid service dependency.

See [the prototype guide](Docs/Tabletop-Prototype.md) for launch instructions,
controls and limits, [the Lua guide](Docs/Tabletop-Scripting.md) for the script API,
and [validation](Docs/Validation.md) for recorded build/test results.

Direct friend play uses a DM listen host with participant invites and filtered
board state. Map packages carry portable layouts and optional images. Internet
lobbies, background delivery to guests, full campaign persistence and the
offline proposal workflow remain open.

Work takes place on development branches, with pull requests for review. The
original `Overview/Outline.txt` is retained; newer accepted decisions are recorded
explicitly in `Docs/Product-Decisions.md`.
