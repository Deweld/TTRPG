# Product decisions

Accepted by the owner on October 4, 2026. This document records clarifications
to the original outline; proposed implementation choices are identified below.

## Accepted direction

- Milestone 1: a DM hosts, a player joins, role-appropriate tools appear, the
  player edits a sheet, rolls dice, and moves an owned token; the DM can save
  and reload the campaign.
- Begin with a top-down 2D tabletop. The long-term target includes TaleSpire-like
  3D interaction and an optional VR interface selected by each user.
- Plan for one app for both DMs and players. A premium purchase for multiple DM
  campaigns is a possibility, not a finalized pricing or entitlement specification.
- Players receive only the campaign files/data relevant to them and can modify
  their local copy while offline.
- Offline changes are submitted to the DM for approval. The DM has filters and
  a change log, with DM-configurable distinctions between minor and major edits.
- The repository stores code and structural design; the paired local Unreal
  project provides the working development environment.
- GPT-assisted development should automate reasonable routine operations.

## Initial engineering defaults

- Windows and mouse/keyboard first, using the installed UE 5.8.3 baseline.
- Keep the checkout inside the temporary host's GPT directory. Load product
  plugins directly from it instead of duplicating source files.
- DM-hosted authoritative sessions; start with direct/LAN connectivity before
  adding Steam session discovery and transport integration.
- System-neutral records with a small sample ruleset rather than hard-coded
  commercial TTRPG rules.
- Submission envelopes carry a campaign ID, stable submission ID, and base
  revisions. The receiving host supplies the authenticated author identity.
- All edits require manual review by default. The DM may opt specific fields
  into automatic acceptance when permissions and revisions still match.
- Stale submissions are flagged for reconciliation; no silent last-writer-wins
  overwrite. Start with conservative record-level conflicts.
- Add bounded property/dice macros later. Arbitrary native or shell execution
  is outside the initial scripting scope.
- Commit and push development branches, with PR review before main changes.

These defaults can be revised as the first playable workflow is tested.

## Open decisions that do not block the foundation

- Exact free/premium limits, purchase enforcement, and Steam distribution setup.
- Initial sample sheet fields and the first external import format.
- Maximum lobby size and supported minimum hardware.
- Which fields should be considered minor in the default sample ruleset.
- Long-term asset storage and the permanent host project's name/location.
- Whether GPT is also wanted inside the product; currently only the development
  workflow is assumed to use it.

## Deferred features

Workshop publishing, broad imports, a visual macro editor, production Internet
connectivity, 3D scene authoring, and VR are later milestones. None is required
to verify the first hosted 2D campaign session.

## October 6 prototype expansion

The owner requested multiple DM maps with individual player assignment, per-token
vision with walls/lights, image-backed square/hex grids, movement/turn limits,
and a basic player sheet. These are implemented first in the local interface
prototype for hands-on review, keeping multiplayer acceptance unchanged.

Implementation defaults for this basic version:
- Two selectable local player identities; each is assigned to one map at a time.
  Transferring an identity moves all owned tokens, and is deferred until combat
  has ended on the source and destination maps.
- Map dimensions and grid scale are independent. Square diagonal distance is
  Euclidean; hex adjacency costs one distance unit times scale.
- Cell-based sight combines the selected player's owned characters. Walls block
  light and sight; darkness, directional cones, ranges, and darkvision are
  configurable. There is no explored fog memory yet.
- Out-of-combat distance limits are cumulative until the DM refreshes them.
  Combat movement uses sheet speed and the optional stricter map cap; exceptions
  retain that cap. DM repositioning is unrestricted by turns/distance.
- System-neutral sheet: name, HP, max HP, defense, speed, notes. Max HP, defense,
  and speed are DM-controlled. This field set can change when a ruleset is chosen.
- PNG/JPEG backgrounds are managed copies under the host Saved directory, not
  repository assets. Local session format v2 imports the previous map format
  without overwriting the original file.

These are prototype engineering choices, not decisions about final campaign
limits, player licensing, initiative rules, or network authority. Exact ruleset,
party/shared vision policy, cross-map transfers during combat, initiative editing,
and more complete sheet fields remain open.

## October 11 workspace and scripting overhaul

The owner requested explicit entry roles and separate Map Editor, Game Play,
Token Edit and Script workspaces. These expand the local prototype without
changing the hosted-session acceptance scenario.

Accepted feature direction:
- Entry as DM or player; only the DM can preview a player's view and return.
- Map preparation tools grouped around layout, tokens, lighting and triggers,
  including new, duplicate and delete map operations.
- Game Play can lock map editing and present macros, reference links, conditions,
  status bars, initiative and movement review controls.
- Token defaults are distinct from instance properties, ownership and associated
  sheets. Bars bind to attributes rather than hard-coded resource names.
- Scripts use a common language inside a restricted runtime, can inspect
  role-appropriate attributes, and can bind to map or token events.
- The owner accepted Lua and asked for simple, easy-to-learn scripting. Provide
  one-line starter actions and an inline reference before more complex examples.
- Players on their turn may propose forced movement of others for DM approval.

Implementation defaults for this iteration:
- A role entry lasts until the prototype restarts. DM player-preview is reversible;
  standalone Player entry has no DM switch. This is a local workflow boundary,
  not an authenticated multiplayer identity provider.
- Game Play begins with layout editing locked. Map Editor permits DM authoring;
  gameplay event scripts do not fire while preparing the map.
- Duplicating a map copies layout, links and unowned tokens, resets combat, and
  leaves player characters and scripts on the original. Delete requires a local
  confirmation and refuses the final map, assigned players or active combat.
- One session-wide token creation template stores sheet values, attributes,
  bars and vision. Existing instances change only on explicit apply. Ownership,
  position, conditions, initiative and movement are instance values.
- System-neutral conditions are labels; mechanics come from the chosen ruleset
  or explicit scripts. Owners can update current bars on their own tokens while
  their maxima and mechanical fields remain DM-controlled.
- Combat sorts by descending initiative, then token ID for ties. Mid-combat
  initiative edits preserve the active actor. Forced-move requests are explicit,
  bounded proposals and revalidate current state at DM approval. They do not
  calculate ruleset-specific shove range, strength or attack consequences.
- Lua 5.4 source is bundled under its upstream license. The runtime exposes
  bounded attribute/condition commands and read-only snapshots, with no OS shell,
  files, network, package loading, native handles or Unreal object access. Scripts
  have source, memory, instruction, command and log limits.
- DM-authored automatic events are `move`, `turn_start` and `condition_added`;
  manual scripts are macros. Scripts have map and optional token scope, an
  enabled flag and an optional required token condition. Player-authored scripts
  are manual. A player invoking a shared macro uses player permissions.
- Local DM entry supplies the automatic-event host context, including DM preview
  of a player. Standalone Player entry has no authenticated host and does not run
  DM automatic events. Production multiplayer will dispatch events on its host.
- Format v3 persists new properties, links and source without executing scripts
  on load. V1/V2 remain importable. Entry authority and workspace remain runtime
  state. Pending movement approvals are cleared on load rather than replayed.

These defaults do not settle a final ruleset, token library/schema format,
production script threat model, multiplayer synchronization, trigger ordering
across network commands, script sharing/import trust, or commercial limits.
See [prototype controls](Tabletop-Prototype.md) and [Lua details](Tabletop-Scripting.md).

## December 2 board building and friend play

The owner asked for distinct map-building and play interfaces, with a miniature
tabletop feel and quicker access to DM encounter tools, macros, and dice. The
TaleSpire screenshots are visual references for material depth, light and
tabletop readability. Divinity Original Sin 2's DM mode is a reference for
running encounters while keeping attention on the board. Wayfarer uses its own
interface and procedural board art. The owner also asked for selectable map
fidelity. Tactical is the existing-save default and Diorama is an angled view
with raised walls and torch shading. Presentation is a saved map property and
independent of movement, campaign state, and scripting.

- Build puts the map library, wall tools, and lighting and background controls
  around the board. Wall and light edit history is per map, bounded, and local to
  the current run. Rectangles fill an inclusive column/row range on either grid.
- Play keeps dice and the first four enabled, accessible manual macros in reach.
  Quick slots follow the current map's macro order. The table's side panels can
  collapse independently. Lua retains existing authority and execution limits.
- Map exchange starts with a versioned Wayfarer layout package. A package can
  carry its PNG/JPEG; imported layouts get new IDs. Token ownership, saved sheets,
  hidden pieces, links, scripts and active encounters stay in the original session.
- Direct friend play starts with a DM listen host and a bearer invite bound to an
  existing test participant. It targets trusted local networks and direct addresses.
  Scope includes live moves, dice, sheet updates, forced-move requests and shared
  macros on the host. Guests receive their assigned map and filtered state.

Open decisions include the first third-party map adapter, managed distribution of
background art to guests, Internet lobby/relay and account identity, offline
review integration, and VR.

## Terrain kit and character miniatures

The owner asked for a fast, block-based creation workflow with colored shapes
and more natural tabletop models. Build supports two independent decorative
layers in each square or hex cell. Floors offer materials such as grass, water,
and lava. A cell can also hold a rotated, tinted tree, boulder, pillar, arch,
stair or platform. Brushes and area rectangles share layout undo/redo. River
Crossing and Ruined Hall start as new editable maps with Diorama selected.

Built-in adventurers, guards, crates and chests use original faceted meshes in
Diorama. The first imported character asset formats are STL and geometry-only
OBJ, matching the static miniature workflow. Imported geometry is normalized and
managed in the local miniature library, separate from campaign JSON. A snapshot
can carry simplified geometry for visible models. Tactical uses clear token
markers. Map packages carry terrain layout and optional artwork, while token
miniatures stay attached to their session records.

Terrain palette pieces are decorative. Automatic terrain effects and textured
or animated character imports remain open.

## 3D maps and flight

The owner asked for flight, floating objects, and maps that play across all
three axes. **3D Space** opts a map into grid-based elevation. A square or hex
map has 12 levels numbered 0–11 with a shared map scale and space for up to
8,192 authored tile records. Build can paint floors, walls and stairs by level,
decorate the upper floors with the existing palette, and orbit or cut away the
view to reach interior spaces. Level 0 uses the existing ground plane.

The DM sets each token's movement to Grounded, Flying, or Floating. Grounded
tokens need floor support and use stairs to change levels. Both air modes can
end a move in open air, use the same path and movement budget rules, and are
available to props. Leaving 3D Space requires tokens at ground level and removal
of the 3D tiles. Ground-level tokens return to Grounded when the mode changes.
Player transfers between maps start on the destination ground.

Session saves, map layout packages, and visibility-filtered friend play carry
the spatial data. Wayfarer still uses a discrete grid for play. Continuous
physics, navigation on arbitrary imported scene geometry, and separate rules
for flying and floating are open.
