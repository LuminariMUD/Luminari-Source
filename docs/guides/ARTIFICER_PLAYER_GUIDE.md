# LuminariMUD Artificer Player Guide

The Artificer uses Weird Science devices to release Wizard and Cleric spells. One activation can deliver several effects in a single standard action. Between fights, devices slowly recharge. You also get strong crafting and harvesting bonuses, can brew potions, and can build a permanent golem companion starting at Artificer level 10.

## Start playing

1. Choose Artificer during character creation. The premade build is a good starting point if you want the game to handle your feat and skill choices.

2. Find a safe place. At level 1 you have one 1st-circle spell slot across all your devices. Choose `magic missile` for damage, `cure light` for healing, or `mage armor` for a defensive buff. For a solo first character, start with the missile device and keep your starting mace or another simple weapon equipped.

3. Build your first device. Wait for the game to tell you it has finished, then get its number from `device list`.

   ```text
   device spells arcane
   device usage
   device create "magic missile"
   device list
   device info 1
   ```

4. Use `device use 1 <enemy>` to open a fight or `device use 1` once you're fighting. At level 1, the device has one safe use, or two for a Rock Gnome. Give it time to recharge out of combat.

5. At level 2, use your second 1st-circle slot for `device create "cure light"`. With the missile device still in slot 1, `device use 2` heals you and `device use 2 <ally>` heals an ally in the room. Get comfortable checking `device list` before a pull.

Replace names in angle brackets with the actual in-game keyword. Use the spell names shown by `device spells arcane` and `device spells divine`. The first healing spell is called `cure light` in those lists.

## Build your character

Artificer has a d6 Hit Die, medium base attack, good Fortitude and Will saves, and five skill points plus your Intelligence modifier per level. The class accepts any alignment and grants simple weapon, light armor, and shield proficiency. Its class level cap is 20.

- **Intelligence** improves device spell save DCs and gives you more skill points. Make it your first priority if you want offensive effects that call for saving throws.
- **Dexterity and Constitution** help you survive in light armor. Use a shield and the best light armor you can get if you expect to solo frequently.
- **Use Magic Device (UMD)** governs device overcharging and many consumable checks. It uses **Charisma**. At a trainer, use `train use magic device`. Magical Aptitude is an early feat choice in the premade build.
- **Alchemy** is the brewing skill. Visit a craft trainer and use `apprentice alchemy` to see the terms before committing. An apprenticeship takes six real-world hours during which the character is out of play. `craftscore` shows your craft and harvest ranks.
- **Arcana** is used for constructing and repairing golems. Invest in it before level 10 if you want a companion as soon as it unlocks.
- **Rock Gnome** is the race with Gnomish Tinkering and Brilliance and Blunder. You get one extra safe use per device, a two-point reduction to its overcharge DC, and room for a fourth spell on a device. If a device breaks when you overcharge it, the explosion deals force damage to you and grouped players in the room. The damage scales with the sum of the spell circles in that device.

## Plan and operate your devices

### Spell slots and activation

`device usage` shows the shared spell capacity by circle. Each installed spell occupies one slot in its circle, whether you put it on a fresh device or add it to an existing one. A spell on both lists generally takes its lower circle, with the other circle available when that is what makes the build fit. Devices can hold up to three spells, or four with Brilliance and Blunder. The character can keep up to ten devices. The spell lists filter out effects that require an object or typed arguments the device cannot supply.

Keep violent and nonviolent spells on separate devices. Nonviolent devices default to you. Violent devices default to the opponent you are fighting. For an explicit target, use a visible character in the room. Each activation spends one use and runs the effects in the order you installed them, on the same selected target. Each effect still follows its own spell rules. If the target dies or leaves the room, the remaining effects stop. The spell effects use your Artificer class level as caster level.

A combined damage device is efficient when a target can survive several hits. Separate devices are better when you want to choose which effect to use or save a heal for later. Start with separate jobs, then combine effects you routinely want on the same target at the same time.

### Charges, overcharging, and repairs

Each device gets `1 + floor(Artificer level / 2)` safe uses, plus one with Gnomish Tinkering. That is 1 at level 1, 3 at level 5, 6 at level 11, and 11 at level 20 before racial bonuses. While you're out of combat, every 30 seconds the game processes the first eligible device in your list. It clears 4 points of instability if present, or restores one use. Broken devices are skipped until repaired. Two fully spent level-5 devices with three safe uses each need six recharge ticks to refill both. In a stretch of quick pulls, keep that shared recharge rate in mind.

You can activate an empty device by passing a UMD check. The first overcharge on a stable device starts at DC 20, or DC 18 with Gnomish Tinkering. Each overcharge attempt adds 4 points of instability, even when it works. Each successful use past the safe limit also raises the next DC by the number of spells in that device. A failed check produces no spells and has a one-in-four chance to break the device. Save overcharging for situations where the next action is worth the risk.

`device repair <#>` fully recharges an unstable or broken device and clears its penalty. Repair takes 30 seconds, plus 10 seconds for each point of instability and 20 more if broken. Let minor instability clear naturally between pulls when you have time. Repairs are especially useful once the device has broken.

### Command reference

- `device` shows the command list.
- `device spells arcane` and `device spells divine` list eligible Wizard and Cleric spells up to your cap. `device usage` shows your remaining capacity.
- `device create <spell> [spell] [spell]` builds a device. Use double quotes around each multiword spell. Creation takes 30 seconds per assigned spell level. A 2nd-circle spell listed at spell level 3 contributes 90 seconds.
- `device add <#> <spell>` adds a spell to a device. Enter the full multiword name after the number, as in `device add 1 scorching ray`. The added spell needs a free circle slot and must match the device's violent or nonviolent type.
- `device list` shows device numbers, charges, and status. `device info <#>` shows the details for one device. `device rename <#> <name>` gives it a readable label.
- `device use <#> [target]` activates a device and spends a standard action.
- `device repair <#>` repairs or stabilizes a damaged device. `device create cancel` and `device repair cancel` stop the corresponding work. Most commands are blocked during this work. You can still cancel or use basic commands such as `look` and `help`.
- `device destroy <#>` prints a confirmation code. Repeat the command with that code as instructed to reclaim the slots. Destruction shifts later device numbers down and starts a 20-minute cooldown on creating another device. `device cooldown` shows the time remaining. Refresh `device list` and update any client aliases that refer to device numbers.

## Leveling and combat strategy

### Levels 1-4

Use a weapon on ordinary opponents and spend charges on hard pulls or emergencies. At level 3 you have two 1st-circle slots and one 2nd-circle slot. For an offensive pair, put `scorching ray` on the `magic missile` device. For defense, make a separate `mirror image` device. If you are healing for a group, `cure moderate` is another good use of the single 2nd-circle slot. At level 4 you gain another 1st-circle slot, which is a good time to add a pre-fight buff or another utility spell.

### Levels 5-10

Level 5 gives you your first 3rd-circle slot. `haste` is a good default for groups or weapon-focused solo play. `lightning bolt` strengthens a damage device, and `cure serious` improves your emergency healing. These compete for the same slot at level 5, so choose for the role you play most. By level 10 you have four 1st-circle, three 2nd-circle, and three 3rd-circle slots. This is enough to carry damage, healing, and a buff without making every activation spend effects you may not need. Build a small wood golem at level 10 if you have the materials and Arcana.

### Levels 11-20

Your first 4th-circle slot arrives at level 11. `stone skin` and `cure critical` are good choices for keeping someone alive through a difficult fight. Pick one first. At level 14 you have two 4th-circle slots and can carry both. By level 20 you have five slots in each of the four circles. A practical setup is a multi-spell damage device for durable enemies, a pre-fight buff device, and a dedicated heal. Use any remaining capacity for the effects your group rarely brings.

**Solo:** Buff before the pull, use your weapon or golem for steady damage, and spend a damage activation when it will shorten a dangerous fight. Keep a heal ready and take a break between pulls when your list is running low.

**Group:** Buff the front line before engagement and call out when your healing device is empty. Use `device use <#> <ally>` for targeted support. Put effects on the same device when they share a target and timing. Avoid overcharging a Rock Gnome device around allies when you have a safe alternative.

## Brew, craft, and salvage

**Brewing.** Artificer Item Creation arrives at level 2 and lets the brew command emulate eligible spells within your Wizard and Cleric circle cap. The Brew Potion feat is granted at level 3. Brewing uses gold, elemental motes, and an Alchemy check. Start with one spell before paying the higher cost and DC for a blend.

**Imbuing.** At Artificer level 1, `craft imbue list` shows both 1st- and
2nd-circle [gear spell recipes](../ongoing-projects/spells-through-third-circle.md).
Use Alchemy rank 1 and one magical essence to place one spell on a carried
item with empty gear-spell slots. The recipient of a finished item can use
its spell regardless of class.

```text
craftscore
craftmaterials
brew "cure light"
```

`brew` by itself shows the usage. You can give up to three spell names. Two spells cost 1.5 times their combined base cost, and three cost twice the combined base cost. Each extra spell also adds 3 to the brewing DC. Physical mode produces a potion you can carry or give away. With stored consumables enabled, brewing credits each spell separately to your stored potions. Use `quaff <potion-keyword>` in physical mode or `quaff cure light` in stored mode. Keep a potion for fights where you expect to run out of device healing.

**Equipment crafting.** Start with `craft` to see the project editor, `craft tools` to check tools, and `craftmaterials` to check balances. Choose the item type, specific type, and variant, then allocate the materials and enter descriptions. `craft show` reviews the project, `craft check` checks readiness, and `craft start` begins the work. The variant determines your skill, tool, and station. Consult `help crafting` for the material and description rules.

**Passive bonuses.** Artificer's Lore gives +2 to Appraise, Lore, History, Religion, and Survival. Elbow Grease adds +2 to craft and harvest checks at level 1, +4 at level 6, and +6 at level 10. Jack of All Trades adds +3 to skills at level 1, rises to +6 at level 13, and becomes half your Artificer level at level 20. The two lines stack on craft and harvest checks. Craft Wonderous Item at level 4 adds +5 to miscellaneous equipment project checks. Craft Magical Arms and Armor at level 5 adds +5 to weapon and armor project checks.

**Salvage.** At level 5, `salvage <item>` destroys a loose item in your inventory for 15% of its base gold cost, with a chance to recover crafting materials or motes. Use it on spare gear. Empty any container first. If you are choosing between selling and salvaging, compare what a vendor offers against the gold and uncertain crafting yield.

**Scroll scribing.** The level 2 feat grants access to `scribe`. `scribe <spellbook> <spell>` uses a matching Wizard scroll in your inventory to copy the spell into a book. Scribing onto a blank scroll requires the Wizard spell prepared in memory.

## Use metamagic on consumables

At level 6, Metamagic Science lets you apply a metamagic feat you know to wands and staves. At level 11, Improved Metamagic Science extends this to scrolls and potions. Use it when the extra effect matters. Extend can make a buff last longer. Empower can make a damage wand hit harder and costs three charges total. Scrolls and potions require a UMD check of `20 + 3 x (spell circle + metamagic level adjustment)`. An extended 1st-circle potion has DC 26.

Here are physical-item examples. Turn off stored-consumable mode with `usestoredconsumables` if it is currently on. Hold the wand or staff before using it. Replace the item and target names with matching keywords.

```text
use wand empowered <enemy>
use staff extended
quaff potion extended
recite scroll extended <ally>
```

Use `store <item>` and `store list potions` to manage stored items. Stored consumables use a swift action and are selected by spell name. A physical potion uses a move action and can provoke an attack of opportunity, so decide how to carry your emergency healing before a fight.

UMD can also qualify you to activate a physical wand or staff with a DC 20 check. The physical scroll's ordinary access and deciphering checks still apply. At levels 7 and 12, the Craft Wand and Craft Staff feats enable `recharge <item>` for carried physical wands and staves, respectively. Take the item into your inventory and have 5,000 gold on hand. This refills the item to its maximum charges.

## Build and maintain a golem

Golem crafting and maintenance use the motes crafting system. You unlock **wood at level 10, stone at level 15, and iron at level 20**. Wood favors accuracy and agility. Stone is tougher and has damage reduction 5. Iron trades up to heavier melee damage and damage reduction 8. Each comes in small, medium, large, and huge. Every step up in size adds 5 to the Arcana DC and raises the material requirements. Start small to learn the process and keep repair costs down.

```text
craft golem type wood
craft golem size small
craft golem show
craft golem start
```

Read `craft golem show` before starting. It lists the materials, motes, and Arcana DC. A small wood golem starts at DC 15, small stone at DC 25, and small iron at DC 35. Gather the resources and make sure your Arcana is high enough for the project. A failed construction roll consumes the materials and motes.

- `pets` shows your companion and its assigned ID. `order <golem> <command>` directs it while it is in the room. Accepted orders use your swift action. You have one golem slot and a crafted golem has no natural expiry.
- `golemrepair <golem>` uses its primary material to restore missing health. Both of you must be out of combat. The cost scales with the amount of health missing. A failed Arcana check still spends the materials.
- `destroygolem <golem>` dismantles your golem and recovers half the original recipe materials. Retrieve its carried and worn gear first. `dismiss <golem>` releases it without recovering materials.

## Troubleshooting

- **The spell exists but will not fit.** Check `device usage` for the spell's circle. Upgrading an existing device spends a slot just like building a second one. Use the exact name shown by `device spells arcane` or `device spells divine`.
- **The device is empty or unstable.** Check `device info <#>` and leave combat to recharge. An earlier eligible device can be taking the recharge ticks. Use `device repair <#>` if the device is broken or you have time for a full repair.
- **A violent device asks for a target.** Name a visible enemy or use it once already fighting. Nonviolent spells default to you, so name the ally explicitly when you're supporting someone else.
- **A legacy device contains a spell that is now refused.** Destroy that device and rebuild with spells shown by `device spells`. Check the 20-minute creation cooldown before replacing a working setup.
- **Golem crafting cannot finish.** Check `craft golem show` for the recipe and `pets` for your golem allowance. `help golem-maintenance` covers repairs and dismantling.

In-game references: `help artificer`, `help device`, `help use-magic-device`, `help consumables`, `help crafting`, and `help golem-maintenance`.

For more on [class feats and multiclass rules](PLAYER_CLASSES_REFERENCE.md#artificer), [race traits](PLAYER_RACES_REFERENCE.md), and [the starting areas](NEW_PLAYER_GUIDE_LEVEL_1-5.md), see the other player guides.
