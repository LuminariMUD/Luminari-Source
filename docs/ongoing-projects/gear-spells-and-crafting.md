# Gear spells and player crafting

Design and implementation plan, 2026-11-29. Source baseline `77d9b032d`.

OEDIT calls these **Weapon Spells**. Item identification calls them **Gear Spells**.
A gear spell is a spell stored on an object that can cast automatically. Builders
can author up to three. The proposed craft lets a player add **one** to an
individual item whose **three gear-spell slots are all empty**. Body, arms,
legs and helmet accept defensive spells. Weapons accept offensive spells.

See the [crafting spell catalog](spells-through-third-circle.md) for the individual spell names and effects.

## How an authored spell reaches play today

1. **Edit and store.** OEDIT option `F` edits the three rows in `obj_data.wpn_spells`. Each
   occupied slot has a spell ID, caster level, roll percentage and `inCombat`
   mode. Zero spell ID means empty. OEDIT prompts for a positive level, a
   percentage from 1 through 50 and mode 0 or 1. Its Set indicator reads a
   separate `has_spells` flag. The struct also has `uses_left`, which the
   separate channelled-spell path uses. Gear-spell rolls spend no charges.
   [Object structure](../../src/core/structs.h) and [editor](../../src/olc/oedit.c).
2. **Save and spawn.** `oedit_save_internally()` calls `add_object()`.
   `save_objects()` writes an `S` block for each occupied slot in order,
   followed by the four integers. World boot accepts up to three blocks and
   loads them onto the prototype. `read_object()` copies the prototype onto a
   new instance. A live prototype edit compares the old definition with each
   instance in `follow_prototype()`. Today it compares the array and the flag
   separately. [World loading](../../src/core/db.c) and [OLC propagation and saving](../../src/olc/genobj.c).
3. **Defensive, mode 0.** Every five real seconds, `PULSE_LUMINARI` runs
   `process_character_environment_and_recovery()`, which calls
   `idle_weapon_spells()`. It walks worn slots in equipment order, then spell
   slots in array order. Each eligible row rolls 1-100 against its percentage.
   The wearer is both caster and target, during and outside combat. An active
   copy is skipped, including the underlying individual effect for supported
   mass buffs. The first cast attempt ends the scan for the whole wearer.
   Removing the item stops future rolls. An applied timed spell has its own
   lifetime. [Scheduler](../../src/events/character_periodic.c), [pulse constants](../../src/core/structs.h),
   [recovery](../../src/core/limits.c) and [proc dispatch](../../src/combat/fight.c).
4. **Offensive, mode 1.** `handle_successful_attack()` passes the weapon used
   for the attack and the surviving victim to `weapon_spells()`. Each
   offensive row on that weapon gets its own percentage roll. Multiple authored
   rows can fire on one hit. The attacker and target must be in the same room.
   No-magic rooms and room anti-magic effects suppress gear spells. Both modes
   delegate to `call_magic(..., CAST_WEAPON_SPELL)` at the stored level
   (the existing accessor falls back to `LVL_IMMORT / 2` for zero). Normal
   spell resolution determines the effect. Offensive and defensive gear spells
   are distinct from item activations, channelled charges, oils, special
   abilities and object special procedures. [Combat](../../src/combat/fight.c),
   [accessors](../../src/core/utils.h) and [spell dispatch](../../src/magic/spell_parser.c).
5. **Inspect, modify and reload.** Item stats and group lore display the rows.
   Staff scoring adds 250 per populated row. Applying weapon oil checks
   `HAS_SPELLS`. Downgrade clears all gear-spell rows. Character, house, pet
   and sheath object records can store instance-specific fields such as
   activated spells and special abilities. Their writers and readers currently
   omit `wpn_spells`. A freshly loaded copy therefore normally starts with its
   prototype's spells, including after a previous instance-only change.
   [Item commands](../../src/obj/act.item.c), [scoring](../../src/act/act.wizard.c)
   and [object persistence](../../src/obj/objsave.c).

**Reference item.** The local mystical elven cloak, vnum 132106, has
`278 30 3 0` (Death Ward), then `263 30 3 0` (Barkskin). Slot three is
empty. Death Ward gets the first opportunity. Both can be active after
different checks. At level 30 their base durations are 360 and 6,000 rounds,
respectively. Barkskin gives +5 natural armor AC. This about-body cloak is a
regression fixture for authored gear outside the crafting slots. A scan of the
local indexed object files found 98 prototypes with 159 rows, 52 defensive and
107 offensive. Authored levels reached 100. See the local object definition
in `lib/world/obj/1321.obj` and the registered effects. [Spell effects](../../src/magic/magic.c).

## Player crafting contract

Apply these rules to the selected inventory **instance**. Found, bought and
player-made gear use the same eligibility check. Ordinary stat bonuses or an
activated spell do not occupy a gear-spell slot.

- **Defensive.** Accept wear flags `ITEM_WEAR_BODY`, `ITEM_WEAR_ARMS`,
  `ITEM_WEAR_LEGS` or `ITEM_WEAR_HEAD`. Head is the helmet slot. Once
  equipped, a crafted defensive spell rolls only in the corresponding actual
  positions, including `WEAR_ARMS_2` where available. A dual-position item
  worn on the shoulders, about the body or in a hand gets no defensive roll.
- **Offensive.** Accept a valid `ITEM_WEAPON` with `ITEM_WEAR_WIELD`.
  Include one-handed, offhand, two-handed, extra-hand, launcher and throwable
  weapons along the attacks the combat engine already supports. An arrow,
  shield, held implement or pair of gloves cannot receive an offensive spell.
  A wieldable weapon takes the offensive category even if it also has a wear
  flag for armor. [Equipment mapping](../../src/obj/act.item.c) and
  [projectile types](../../src/combat/projectiles.c).
- **One addition.** Check the spell IDs in **all three rows** before starting
  and again at completion. Any occupied row rejects the craft, including an
  authored entry in slot two or three with slot one empty. Success sets the
  first row, leaves the other two empty and belongs to that copy across trade
  and reload. A second attempt refuses before spending resources.
- **Selection.** Players choose a spell by its displayed name from a fixed
  recipe list filtered by the crafter's class. Each recipe defines its circle,
  mode, caster level and chance. Exact multiword names work. Unknown names, numeric IDs, wrong-mode spells and extra numeric
  parameters receive a diagnostic. Builders retain the full OEDIT spell list.

### Crafting spell eligibility

The [gear-spell catalog](spells-through-third-circle.md) defines the complete
recipe list. Use its circle and its defensive or offensive heading for each
entry. A spell with several class or domain assignments has the single
crafting circle shown in the catalog.

| Crafter | Available recipes | Defensive gear | Weapons |
| -- | -- | -- | -- |
| No Artificer levels | [Listed 1st-circle spells](spells-through-third-circle.md#1st-circle) | 25 | 20 |
| At least one Artificer level | Listed 1st-circle spells plus [listed 2nd-circle spells](spells-through-third-circle.md#2nd-circle) | 50 | 36 |

Use `CLASS_LEVEL(ch, CLASS_ARTIFICER) > 0` on the character performing the
craft. A multiclass Artificer qualifies. Class and domain annotations explain
the spell's ordinary casting progression. Crafting access comes from the
catalog and the crafter's Artificer levels. The wearer can use a finished
item after trade regardless of class.

At implementation, key recipes by their registered spell IDs and record the
listed circle and mode explicitly. Use the same lookup for listing, starting
and completing a craft. The catalog includes Strength as a defensive spell
and True Strike as an offensive spell. With the current on-hit targeting,
True Strike grants its attack bonus to the struck opponent. Include that
interaction in playtesting. [Weapon spell dispatch](../../src/combat/fight.c)
and [spell effects](../../src/magic/magic.c).

### Proposed playtest values and cost

Start at caster level 5 and a 1% chance per eligible roll for both crafting
circles. A missing defensive spell on a single equipped item rolls every five
seconds, for an average wait of about 8 minutes 20 seconds. Measure uptime
with four occupied armor slots and offensive casts per combat round on
multiattack characters before tuning individual recipes.

Proposed cost is one carried magical essence (`MAGICAL_ESSENCE`), with
Alchemy rank 1 required. The kit `disenchant` operation produces
this reagent. Reuse its Alchemy timing formula. A
qualified completion succeeds deterministically. The random roll controls
when the finished item casts. Keeping payment in inventory lets the reagent
and the finished item share the same object save. [Disenchant](../../src/craft/craft.c)
and [crafting economy](../world_game-data/CRAFTING_SYSTEM_NOTES.md).

## Implementation order and proof

Worktree `/home/aiwithapex/projects/luminari-gear-spell-crafting`, branch
`branch/gear-spell-crafting`. Review the authored-spell fixes first,
then stack persistence and crafting in that order.

### 1. Make the three rows authoritative

**Implementation scope.** Keep the existing four-step OEDIT flow with a
single pending row. Keep both proc dispatchers and the four-integer world
format. The indexed development world has 159 rows on 98 prototypes. Two
use the retired Armor registration (vnums 226 and 40606). Preserve their
rows and log the vnum and slot. Reject out-of-range rows during world load.

Replace reads of the mutable presence flag with a bounded check for a nonzero
spell ID. Remove its independent writes and prototype propagation after
converting all consumers. OEDIT currently clears the flag when removing one
row even if another row survives. Stage an edited row until all four fields
are valid, and make clearing one row and abandoning an edit unambiguous.
Validate a registered spell before indexing its name. Inventory existing
world rows before tightening loader validation, preserve the existing
four-integer format and caster-level fallback, and identify a bad row by
vnum and slot. Keep the combat and periodic dispatchers. Replace misleading
player-facing combat yes/no text with "periodic self-cast" or "on weapon hit".

**Implemented in [PR #296](https://github.com/LuminariMUD/Luminari-Source/pull/296).** Presence now comes from the three
spell IDs. OEDIT F accepts a row number, with 0 to return. Enter -1 at the spell
prompt to clear the selected row or Q at any step to cancel a pending edit.
World saves preserve an empty slot before an occupied slot using an all-zero
S row. Identify and group lore display the actual trigger. Live editor saves
resynchronize a wearer. The dispatchers suppress magic in all indexed
no-magic rooms, including the first and last rooms. The authored cloak
regression verifies row priority and the one-cast limit using fixed chances.
The production-linked suite passed all 2,093 tests against isolated MariaDB.

**Regression plan.** Use 132106 and a three-row weapon for world and OEDIT round trips. Clear
the first, middle and final row separately. Check OEDIT, identify, group lore,
oil eligibility and scoring. Verify defensive ordering, duplicate-effect
suppression, at most one defensive cast per wearer check, offensive multi-row
rolls, a dead target, and magic suppression. Cover PC and NPC wearers,
including an NPC already wearing gear when a builder adds a defensive row.
Resynchronize the wearer's periodic work on live OEDIT changes where needed.

### 2. Round-trip per-item changes before enabling a craft

**Implemented in [PR #297](https://github.com/LuminariMUD/Luminari-Source/pull/297).** It stacks on the foundation branch
`branch/gear-spell-crafting`. The object record has three writer paths
(player/house and file mirror, pet, and sheath) and four readers (file,
player/house, pet, and sheath). Reuse one bounded tagged payload for all
paths. A single line can contain the marker, count, positions and rows and
can be validated before any object fields change. The GSpL tag is written
immediately after the vnum so every writer reserves room before variable
fields. It stores the source (1 for an instance override, 2 for a crafted
spell), the row count and then each occupied position and its four values.
An IEDIT change to gear-spell rows makes the spell list builder-authored.
The writers use the existing SQL columns and save transactions. File,
player, house and sheath readers discard malformed override records. The
pet reader refuses the snapshot through its existing malformed-record path.

The production-linked round-trip test exercises inherited, crafted, empty and
sparse lists through all five storage contexts, including legacy records.
The live prototype test changes an inheriting copy while preserving the
crafted sibling. A lower-arm test covers dual-position armor and changes to
its wear flags. Player trade, shop buyback, downgrade and reload proof is recorded in section 4.

Represent instance spells as an optional override of the prototype's ordered
rows. Record whether the one installed row is player-crafted so that only it
uses the new equipment-slot restrictions. An absent override inherits the
current prototype. A present empty override explicitly clears authored spells
after downgrade. An OEDIT save can update inheriting instances, while a crafted
copy retains its installed spell even if a builder later edits that vnum.

Extend the existing tagged object record in `objsave.c`. Use a bounded
full-list override including the crafted marker, row count, slot positions
and four values. Reserve space in all writers, validate a whole override before
applying it, and treat malformed or truncated records through the loader's
record-error path. The same encoder and decoder must serve the file mirror,
player and house records, pet equipment and sheathed weapons, including nested
items. Old records load by inheritance. Use the existing serialized columns.
Update `follow_prototype()`, downgrade and the shop's `same_obj()` comparison
together. The shop uses that comparison to collapse stock into a produced
prototype. Recheck the actual equipped position and current item type for
crafted rolls after reforge or a builder changes wear flags.
[Object records](../../src/obj/objsave.c), [houses](../../src/obj/house.c),
[shops](../../src/obj/shop.c) and [reforge](../../src/craft/craft.c).

**Proof.** Round-trip inherited, crafted and explicitly empty copies of one
vnum through the production readers and writers. Include an old record, a
malformed count, an invalid spell and a near-full record. Change the prototype
with a customized copy both online and saved offline. Exercise player trade,
shop sale and buyback, house storage, pet gear, sheath storage and downgrade
followed by relog. Assert row order, mode, ownership and sibling-copy isolation.

### 3. Add the inventory craft

**Implementation scope.** Stack the command on the persistence branch
`branch/gear-spell-crafting-persistence`. Use a fixed table of registered
spell IDs and the existing targeted crafting activity. The spell rows and
essence spend are one strict inventory snapshot. Reuse the inventory writer
and its transaction. Stage the mirror until commit and append a receipt
to the existing database save header so a locking read can identify an
unanswered commit. Until reconciliation, keep the target and reagent
out of circulation and prevent another save from replacing that receipt.
The database remains authoritative if the process exits first.

**Implemented in [PR #298](https://github.com/LuminariMUD/Luminari-Source/pull/298).** The public entry points share the
same 86 registered recipes. Alchemy rank 1 and one magical essence are
required. Resolution uses caster level 5 and a 1% chance for both circles.
Tests compare the full listing, exercise Artificer admission, check a
numbered target and reject a same-vnum reagent replacement. The MariaDB test
refuses an individual item row, loses a commit before it executes, then
loses the reply after a commit and reconciles the save. All 2,097 tests and
installation passed with isolated MariaDB. Player and OEDIT help entries
were applied and verified in that database and are included in the help
file and SQL component.

Expose `craft imbue list` and `craft imbue <item> <spell name>` through the
project editor. Any eligible crafter can use `craft imbue 2.helm resistance`
on the second matching carried helm. An Artificer can also choose Protection
from Arrows.
Show the crafting circle, mode, caster level, chance, required rank and cost.
Route the exact subcommand through `newcraft_create()`, shared by `craft` and
`newcraft`. Preserve existing abbreviations and project contents. Reuse the
inventory-targeted `PRIMARY_ACTIVITY_CRAFT` pattern from reforge. Bind the
actual target and reagent by generation-aware object handles. Use one
eligibility routine at admission, recheck and completion. A replacement object
with the same keywords or vnum must never inherit an in-flight craft.

Admit one job while standing, out of combat, and able to use hands and
attention. On movement, damage, combat, cancel, target loss or disconnect,
end the job with both items intact. At completion recheck ownership, rank,
class access to the recipe, equipment eligibility, empty rows and the
reserved reagent.
Install the row and consume precisely one essence as one inventory change.
Use a checked inventory save before reporting success. The current
`Crash_crashsave()` can report failure after a partial snapshot has committed.
For this operation require an all-or-nothing snapshot. Reject any unwritten
object before commit, retain the prior recoverable snapshot, and reconcile
an uncertain commit before retrying. Stage the reagent until the outcome is
known. A retry must never consume a second essence. [Craft command](../../src/craft/crafts.c),
[targeted crafting](../../src/craft/crafting_new.c), [activity lifecycle](../systems/CRAFT_ACTIVITY_LIFECYCLE.md)
and [inventory save](../../src/obj/objsave.c).

**Proof.** Run the real command and advance the activity clock. Exercise each
of the four permitted armor slots and a wieldable weapon, both modes with the
wrong item, a blank cloak, an already-spelled item, every recipe, a spell
outside the list, insufficient rank, missing reagent, repeated commands and
a same-vnum swap. Interrupt just before completion. Inject a refused inventory
record or failed commit and retry. Compare spell rows, reagent counts and the
second copy immediately and after reload.

Compare the displayed names and modes against every catalog entry for both
crafter types. Test a non-Artificer crafting Resistance and Magic Missile
and refusing Barkskin and Shocking Grasp, including by direct command.
Repeat with one Artificer level and verify all four recipes succeed on the
appropriate gear. Refuse unlisted spells from either circle, cantrips,
3rd-circle spells, psionics and warlock invocations for both crafters.
Trade a finished 2nd-circle item to a non-Artificer and verify it still casts.

### 4. Verify the player journey and document it

**Review and rollout.** The proof branch
`branch/gear-spell-crafting-proof` stacks on PR #298. Review the plan in
[PR #295](https://github.com/LuminariMUD/Luminari-Source/pull/295), then the
authored spell foundation, persistence, and command in stack order. The
implementation is ready for review. Use a build with the persistence
reader when rolling back after players have created overrides.

**Live verification.** The command build ran through autorun on port 4100
in a private network namespace with isolated MariaDB. Two players logged in
and completed the timed crafts. The non-Artificer was refused Shocking
Grasp and installed Magic Missile on a dagger. The Artificer installed
Barkskin on the second matching helm and transferred it to the non-Artificer.
The recipient wore both pieces, saved, quit, and logged back in with both
still equipped. The saved rows showed level 5, a 1% chance and the correct
triggers. The maker retained an untouched helm of the same prototype, and
each crafter paid one essence.

A separate trigger check temporarily set the two sandbox item copies to
100% chance to make rare casts deterministic. After login the helm cast
Barkskin on its wearer out of combat. The dagger's on-hit proc inflicted
three Magic Missile damage events on a training dummy. The shipped recipe
chance is 1%.

**Production-linked tests.** The authored world reader exercises the cloak's
ordered rows and legacy zero-level fallback. A real OEDIT save adds and
removes periodic scheduling for an NPC already wearing the item. Room
checks exercise the defensive one-cast limit and duplicate suppression,
a dual-position item, and the secondary arms slot. Weapon hits exercise
offhand, two-handed and lower-arm attacks, as well as a launcher and a
thrown weapon. A cross-room shot deals damage without firing a gear spell,
and a same-room shot uses the launcher's spell. True Strike reaches the
struck target. Shop sale and buyback return the same imbued instance.
The downgrade confirmation test verifies the stripped instance and the
intact prototype. The persistence tests prove an empty override reloads. The final stack
passed all 2,102 CuTests and the repository gates with isolated MariaDB,
followed by `make install`.

On a development checkout with isolated MariaDB, log in two players. Imbue a
helm and a weapon through the command, identify both, equip them, observe a
self-cast outside combat and a victim cast on a successful hit, trade them,
relog and repeat. Check a dual-position item worn in an excluded slot and
an authored cloak worn about the body. Exercise offhand, two-handed, lower-arm
and projectile attacks. Verify the launcher and its ammo take distinct roles
and a cross-room attack follows the existing same-room rule. Use seeded rolls
in production-linked CuTests for rare outcomes so acceptance does not depend
on a lucky manual session.

Extend the existing [crafting](../../unittests/CuTest/test_crafting_projects.c),
[persistence](../../unittests/CuTest/test_database_persistence.c),
[thrown weapon](../../unittests/CuTest/test_thrown_weapons.c) and
[four-arm](../../unittests/CuTest/test_four_arms.c) suites.
Run `make -j$(nproc) test`, then `make install`. For the local login journey
read `APP_ENV` first and use `MUD_PORT=4100 ./scripts/autorun/autorun.sh`.
During implementation, update the crafting reference, OEDIT guidance and the
local help entries in MariaDB and `lib/text/help/help.hlp` with the actual
recipes, cost and trigger timing. Ship the reader and writer support before
the first player can create an override. A rollback after that point must
use a build that can preserve saved overrides.
