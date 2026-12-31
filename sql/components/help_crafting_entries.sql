-- Player crafting help and exact command aliases, mirrored in lib/text/help/help.hlp.
START TRANSACTION;

INSERT INTO help_entries (tag, entry, min_level, auto_generated) VALUES
('crafting', 'START HERE

Use CRAFTSCORE to see your craft and harvest ranks. CRAFTMATERIALS shows
what you own. In the wilderness, type HARVEST to see what you can collect
at your location. For equipment projects, start at the Crafting Benches
in the Sanctus III crafting district. The benches have crafting stations,
and nearby Jufus sells tools and materials.

YOUR FIRST PROJECT: AN ASH CLUB

Find a carpentry table. Have 5 ash and 1 low grade hide in CRAFTMATERIALS.
Woodworking uses the table and needs no worn crafting tool. If your wood
or hide is a physical item, use CRAFTMATERIALS STORE <item> first.
Run these commands with no other equipment project or supply order open:

  craft itemtype weapon
  craft specifictype club
  craft variant club
  craft materials add ash
  craft materials add low grade hide
  craft keywords ash club
  craft shortdesc an ash club
  craft roomdesc An ash club lies here.
  craft check
  craft start

CRAFT CHECK tells you what is missing and whether your roll can reach the
difficulty. A ready project can still fail its roll. CRAFT SHOW displays
the recipe, required skill, materials, item level, and difficulty. For
other recipes, list choices with CRAFT SPECIFICTYPE and CRAFT VARIANT
after setting the previous step. Use the exact variant phrase and primary
material in all three descriptions.

Use HELP COLORCODES for colors in SHORTDESC and ROOMDESC. Keep keywords
plain. Color codes count toward the 100 and 120 character limits. The
visible text must still include the exact material and variant. For example:

  craft shortdesc an @@Gash@@n club
  craft roomdesc An @@Gash@@n club lies here.

Use @@n to end a color. Any remaining color resets at the end of the text.
Type two at-signs for a literal at-sign.

YOUR NEXT STEP

  HELP HARVEST          Find materials and motes in the wilderness or at nodes.
  HELP CRAFTING-TOOLS   Find the tools and stations a project needs.
  HELP CRAFTSCORE       Read your ranks and XP. See TALENTS and APPRENTICE.
  HELP CRAFT-MATERIALS  Store, allocate, and recover materials.
  HELP CRAFT-BONUSES    Set item bonuses. See CRAFT-ENHANCEMENT and MOTES.
  HELP CRAFT-INSTRUMENT Set instrument properties. See CRAFT-LEVELADJUST
                        to tune the level and difficulty of an item.
  HELP CRAFTING-KIT     Use molds, rename or resize gear, or work with essences.
  HELP CRAFT-CATALOG   Find catalog recipes and use blueprints.
  HELP SUPPLYORDER     Make items for the quartermaster.
  HELP BREW            Brew potions. See ALCHEMY for rank and XP.
  HELP CRAFT-IMBUE     Add a spell to eligible gear.
  HELP CRAFT-GOLEM     Build a golem. See BONE-GOLEM for corpse animation.

Adding materials or motes reserves them from your balances immediately.
ACTIVITY CANCEL stops the work. For an equipment project, the setup and
allocations stay available to retry. CRAFT RESET gives up the project and
returns its allocations if your balances can hold them. A supply order
uses its own reset command. See ACTIVITY, CRAFT-RESET, and SUPPLYORDER.

NEWCRAFT also opens the equipment editor. The CRAFTING command lists
catalog recipes. Use CRAFT CATALOG for the same catalog.

Special thanks to Ellyanor for the original crafting help contribution.', 0, FALSE),

('craft-itemtype', 'Usage: craft itemtype <weapon|armor|instrument|misc>
       newcraft itemtype <weapon|armor|instrument|misc>

This selects the broad type for an ordinary equipment project. Jewelry-oriented
recipes are miscellaneous subtypes, so use MISC rather than JEWELRY.

ITEMTYPE does not accept GOLEM. Golem work uses the separate CRAFT GOLEM or
NEWCRAFT GOLEM workflow.

See Also: CRAFTING GOLEM-MAINTENANCE BONE-GOLEM', 0, FALSE),

('craft-materials', 'Usage: craftmaterials
       craftmaterials store <item>
       craftmaterials unstore <quantity> <material>
       craft materials <add|remove> <material>

CRAFTMATERIALS shows stored materials and elemental motes. Wilderness and
zone-node harvests can credit these balances directly. Eligible loot or
shop stock you receive as a physical material can be deposited with
CRAFTMATERIALS STORE. UNSTORE turns units back into a bundle that keeps
its material and grade. Fossil eggs and gems stay as physical objects.

For an equipment project, select an item type, specific type, and
variant. CRAFT SHOW lists the required material groups. CRAFT MATERIALS
ADD reserves the needed quantity from your balance. Repeat it once per
group. REMOVE returns the allocation. Molds and catalog recipes can
draw materials from your balance when their work completes.

CRAFT RESET MATERIALS returns allocations and clears descriptions. RESET
DESCRIPTIONS also clears allocations. Re-add the primary material before
writing descriptions again. If a refund would overflow a balance, the
allocation stays with the project until the refund can fit.

See Also: CRAFTING CRAFT-SHOW CRAFT-RESET MOTES HARVEST SALVAGE CRAFT-CATALOG', 0, FALSE),

('crafting-recipes-materials', 'Topic: Crafting Materials, Tools, and Skills

SKILLS
Crafting skills are the crafting and harvesting abilities: alchemy,
armorsmithing, jewelcrafting, leatherworking, metalworking, tailoring,
weaponsmithing, woodworking, forestry, gathering, hunting, and mining. CRAFTSCORE
shows them; APPRENTICE trainers and finished work advance them; talents spend
the points ranks grant. There is no separate list of old crafting skills.

A project''s skill comes from its recipe variant, and CRAFT SHOW names it.
Items made mainly of hides, such as leather and hide armor, boots, gloves,
belts, bracers, whips, saps, and slings, use leatherworking; cloth garments
use tailoring.

MATERIALS
CRAFTMATERIALS lists material and elemental-mote balances. STORE deposits a
material item into its balance: node logs store as their wood (alderwood as
ash, yew as maple, oak as mahagony, darkwood as ironwood), studded and
perfectly-cured leather keep their medium and high grade, velvet stores as
cotton, burlap as hemp, and ore bars and cloth as themselves. Fossil eggs and
gems are not storable; catalog recipes use them as objects. UNSTORE recreates
a bundle that stores back into the same balance.

CRAFT MATERIALS ADD allocates a project''s materials from those balances, and
CRAFT MOLD or a kit''s CREATE takes a mold''s units from the balance of the
material named in the item description. Catalog recipes take their ordinary
material requirements from the balances too. SALVAGE (Salvage or Scavenger)
destroys an eligible carried item for gold and possible materials and motes;
if a balance cannot hold the result the item is not salvaged.

TOOLS
CRAFT TOOLS lists the crafting tool worn in each skill''s tool slot, the tool a
project of that skill needs. A crafting tool for another skill, or any other
object, in the slot does not count. Woodworking needs no tool and has no row.
Leatherworking and hunting share the skinning knife slot, so wear the tool the
work needs. Jufus the materials vendor sells the sewing needle, the
leatherworker''s knife, the armorsmith''s and weaponsmith''s hammers, jeweler''s
pliers, and an alchemy set in the Sanctus III crafting district. Harvest tools
are separate: see HARVEST-TOOLS.

Enhancement and object bonuses are funded with motes. MOTES lists mote types and
the bonuses associated with a selected type.

See Also: CRAFTING CRAFTING-STATIONS CRAFT-MATERIALS HARVEST
          HARVEST-TOOLS CRAFTSCORE TALENTS APPRENTICE', 0, FALSE),

('crafts', 'Usage: craft catalog
       craft catalog <recipe or carried blueprint>
       crafting [recipe or carried blueprint]

The catalog contains authored recipes and special objects. With no
argument, the command lists recipes that your ranks qualify you to see
without a blueprint. Use a carried blueprint for a blueprint-only
recipe. The recipe sets the rank and components needed.

Ordinary materials such as ore, hides, logs, and cloth come from your
CRAFTMATERIALS balance. Exact objects such as gems, fossil eggs, and
unique components are checked in your inventory or the room as the
recipe requires.

The action takes the recipe''s time. Success spends its required
components, creates the item, and grants XP. A struggle can retry after
a delay. Failure spends the components that the recipe does not
preserve on failure. Cancelling spends nothing.

See Also: CRAFTING CRAFT-MATERIALS CRAFTING-KIT CRAFT-MOLD ACTIVITY', 0, FALSE),

('vessels-and-advanced-crafting', 'At a sailing port, SAIL lists destinations, fares, and travel times.
SAIL <destination> pays the fare and starts scheduled travel. The Sailor
background waives the fare. SHIPDISEMBARK leaves a docked legacy ship.
See VESSELS for ship commands.

NOCRAFTPROGRESS toggles crafting progress messages.
REFINE is not an available player command.
SPLITENCHANTMENT primes the Wizard perk of the same name for the next
enchantment-school spell. It has a cooldown.

See Also: VESSELS CRAFTING HARVEST SALVAGE CRAFT-MATERIALS CRAFTSCORE', 0, FALSE),

('newcraft', 'NEWCRAFT opens the same equipment project editor as CRAFT. Use HELP
CRAFTING for a complete first project and links to each crafting path.

See Also: CRAFTING CRAFT-SHOW CRAFT-CHECK CRAFT-CATALOG CRAFT-MOLD
          CRAFT-IMBUE CRAFT-GOLEM', 0, FALSE),

('convert', 'CONVERT is not a player command. The old crafting kit''s convert branch was
removed with the crafting consolidation; the materials-and-motes refining
handlers remain unreachable by any registered command.

See Also: CRAFTING CRAFT-MATERIALS', 0, FALSE),

('craft-show', 'Usage: craft show
       newcraft show

Displays the current materials-and-motes equipment project, including
item type, variant, descriptions, materials, bonuses, and related settings.
Once a variant is set, it also shows the required skill, the project DC, and
the object level.

See Also: CRAFTING NEWCRAFT CRAFT-CHECK', 0, FALSE),

('craft-check', 'Usage: craft show
       craft check
       craft start

CRAFT CHECK lists the blockers for the current equipment project. It
checks descriptions, materials, motes, station, worn tool, and whether
your roll can reach the difficulty. CRAFT SHOW also displays the choices
and values set so far. CRAFT START repeats the checks, starts the timer,
and rolls when work completes. Passing CHECK means you can attempt the
project. Your roll still determines whether it succeeds.

See Also: CRAFTING CRAFT-SHOW CRAFT-RESET CRAFTING-TOOLS ACTIVITY', 0, FALSE),

('craft-bonuses', 'Usage: craft bonuses <slot 1-6> <location> <type> <modifier> [specific]
       newcraft bonuses <slot 1-6> <location> <type> <modifier> [specific]

Adds one of up to six object affects. Valid slots are 1 through 6. The location
is an APPLY name. Use Enhancement for the type. Armor Class also accepts
Natural and Deflection. SPECIFIC identifies a skill or spell-slot class
when that location requires one.

For Armor Class, select up to +6 Enhancement or +5 Natural or Deflection.
A critical success can raise an Armor Class apply to +7. Further critical
successes cannot raise that apply above +7. Enhancement and Natural use
earth motes. Deflection uses fire motes.

For example, CRAFT BONUSES 1 ARMOR-CLASS ENHANCEMENT 6 costs 25 earth
motes. Type MOTES EARTH for sources and CRAFT MOTES ADD 1 to fund it.
For a skill, include its name, as in CRAFT BONUSES 2 SKILL-BONUS
ENHANCEMENT 1 MINING.

Crafting cannot grant feats or stacking bonuses such as Universal, Dodge
or Circumstance. Use CRAFT BONUSES <slot> RESET to clear a disabled bonus
and recover its assigned motes before continuing a saved project.

Fund each slot afterwards with CRAFT MOTES ADD <slot> (or NEWCRAFT MOTES ADD
<slot>). CRAFT CHECK fails until every bonus slot has its motes.

See Also: CRAFTING NEWCRAFT CRAFT-ENHANCEMENT CRAFTING-MOTES', 0, FALSE),

('craft-enhancement', 'Usage: craft enhancement <modifier>
       newcraft enhancement <modifier>

For weapons, armor, and shields, this sets a separate enhancement bonus funded
with motes. Weapons apply it to hit and damage. Armor and shields apply it to
armor class; body, arms, legs, and head use the average of those four slots.
This is independent of the six CRAFT BONUSES slots.

See Also: CRAFTING NEWCRAFT CRAFT-BONUSES CRAFTING-MOTES', 0, FALSE),

('craft-specific-type', 'Usage: craft specifictype <type>
       newcraft specifictype <type>

Sets the concrete subtype after ITEMTYPE. For weapons it is a weapon type; for
armor it is an armor piece; for MISC it is a wear slot; and for instruments it
is the instrument type. Run the command without a value to list choices; the
weapon and armor lists show only the types a recipe can build.

See Also: CRAFTING NEWCRAFT CRAFT-ITEMTYPE CRAFT-VARIANT', 0, FALSE),

('craft-variant', 'Usage: craft variant <variant name>
       newcraft variant <variant name>

Sets the recipe variant after item type and specific type. The variant selects
material groups, quantities, the crafting skill (and with it the tool and the
crafting station), and an exact phrase used by the description validators.

Allocate the selected primary material before setting keywords, shortdesc, or
roomdesc. All three must contain both the exact variant phrase and the selected
primary-material description.

See Also: CRAFTING NEWCRAFT CRAFT-MATERIALS', 0, FALSE),

('supplyorder', 'Supply orders are paid contracts to craft a quantity of an item from your
crafting materials.

  supplyorder list|available          (the open offers, numbered)
  supplyorder select|choose <number>  (take a listed offer)
  supplyorder request
  supplyorder show|status|info
  supplyorder start|begin
  supplyorder material add <material> (full name, e.g. ADD LOW GRADE HIDE)
  supplyorder material remove         (MATERIALS is also accepted)
  supplyorder complete|finish
  supplyorder reset|abandon|cancel
  supplyorder cooldown|cooldowns|timers

WHERE TO FIND IT
The crafting quartermaster stands in the central Crafting Benches room of the
Sanctus III crafting district (room 372, east of the Slanting Passageway and
south of the master artisan), together with a forge, a loom, a tanning rack,
an alchemy lab, a carpentry table and a jewelcrafting station. Every step of
an order can be done in that room. Builders can add more quartermasters with
the QUARTERMASTER mobile flag, or bind the "New Supply Orders" mobile special
so the mobile intercepts SUPPLYORDER itself; the flag is still required.

LIST, SELECT, REQUEST, and COMPLETE require a quartermaster in the room. START
requires the crafting station for the contract recipe skill, and timed work
rechecks that station. LIST, SELECT, and COOLDOWN refresh eligible empty offer
slots and replace an offer that has no recipe variant; SHOW does not.

LIST shows each open offer with the number SELECT takes: its type, the item and
quantity, the materials it needs, and its time limit and pay. An order pays 10
artisan points per item, plus gold and bonus experience set by the materials
and your skill when you COMPLETE it. Artisan points are tracked in
CRAFTSCORE. Rank increases from skill XP award crafting talent points.
A taken offer''s slot opens again an hour later.

If you have a quest to complete a supply order, collect your pay with
SUPPLYORDER COMPLETE or SUPPLYORDER FINISH. Each paid order counts once,
regardless of the number of items you made. Check QUEST PROGRESS for active
quests and QUEST HISTORY for completed quests. QUEST LIST still shows
completed quests with Yes in the Done column.

Each item takes its materials only when every group can pay for it, and
COMPLETE needs exactly the ordered quantity. A quality contract accepts only
materials graded above its tier, and a selected contract keeps its type and
tier when you log out.

Supply orders share one project record with CRAFT, so you hold one or the
other. REQUEST and SELECT refuse while a crafting project exists, and project
subcommands refuse while an order is held; CRAFTSCORE and the golem commands
still work, but golem construction cannot start. RESET, ABANDON, and CANCEL
give up the order and return the materials no finished item used. Every new
order starts with no progress.

THE OLD SUPPLY-ORDER OFFICE
The room-370 office and its AUTOCRAFT kit command are closed. An order held
there when the office closed was settled once at your next login: a completed
order paid its gold, reputation, and experience, and an unfinished one was
cancelled with the material units of its finished installments returned to
CRAFTMATERIALS.

See Also: CRAFTING CRAFTING-STATIONS CRAFT-MATERIALS CRAFTSCORE TALENTS', 0, FALSE),

('restring', 'RESTRING renames an item through a carried crafting kit:
  restring <new name>

Put exactly one item in a crafting kit you are carrying. If the item has a
material, include its lowercase name. For example, try the following.
  restring a polished steel dagger

Empty bags and ammo pouches first. You cannot rename spellbooks. RESTRING
changes the item name, keywords and room description. If the item has an
extra description, renaming resets it. Use REDESC after renaming to add
details.

Both commands cost gold and take time. You pay only when the work finishes.
Neither requires a crafting skill or grants skill XP. You can still earn
character XP. Use HELP COLORCODES for colors. The material name must
remain visible. Swapping the item cancels the rename.

See Also: CRAFTING CRAFTING-KIT', 0, FALSE),

('reforge', 'Usage: reforge <item name> <new type>       (an inventory item flagged REFORGEABLE)
       reforge <new type>                   (the only item inside a carried kit)

Both forms are one operation with one set of rules. The item must be a weapon,
armor, or shield; the room must hold the crafting station for the item''s
material (for example, a forge for steel); the new type must be valid for the
item (armor keeps its wear slot; a shield becomes another shield); and the
work costs half the item''s value in gold. Both forms accept an abbreviated
type name. See WEAPONLIST and ARMORLISTFULL for the type names.

The change happens when the timed work completes: the item takes the new
type, keeps its cost and enhancement bonus, and keeps its material when the
new type uses the same material family. An item with a builder-set restring
identifier keeps its descriptions with the type word replaced; any other item
becomes "a reforged <type>". Completion pays weaponsmithing or armorsmithing
experience. Cancelling changes nothing and takes no gold.

A kit you carry takes over REFORGE for the item inside it; use the inventory
form when the item is in your hands.

See Also: CRAFTING CRAFTING-KIT RESTRING', 0, FALSE),

('craftedit', '	n
-- Craftedit Menu : [1]             	WID number	n
1) Craft Name     : <No Name>       	WThe name of this craft	n
2) Craft Timer    : 0 seconds       	WHow long to create	n
3) Craft Item     : "None"          	WThe result product (vnum)	n
4) Craft Self Msg : "You craft $p." 	WMessage for crafting item $p	n
5) Craft Room Msg : "$n crafts $p." 	WTo-room for crafting item $p	n
S) Craft Skill    : No Skill (0)    	WSkill required to create this	n
F) Flags          : None            	WSet flags here, see below	n
R) Requirements   :                 	WList of req. objs, see below	n
  None
X) Delete                           	WThis options will delete this	n
Q) Quit                             	WThis options will exit	n
	n
	WFLAGS:	n
	c"Needs recipe"	n - does this particular craft require you have the recipe?
                   a recipe is a object of ''blueprint'' type that refers to
                   the ID number of this craft
	c--more flags to come soon!--	n
	n
	WREQUIREMENTS:	n
Here you enter a list of requirements to create the object. Requirements can
include components to assemble or an in-room component such as a forge. Items
can be destroyed or preserved depending on failure or success. Requirement
flags are:
	c"INROOM"	n - This requirement must be in your room. It is consumed like other
           components; add "!REMOVE" for a permanent station, such as a forge.
	c"SAVEonFAIL"	n - A failed craft normally loses all components; this flag
                 preserves this item when the craft fails.
	c"!REMOVE"	n - Components are normally consumed; this item is not consumed.
	n
	WNotes:	n
	c*There is no VNUM system for this crafting system, only a reference ID.	n
	c*You can use > show craft <name> to display info on a craft. 	n
	cThe information varies for recipe (blueprint) and non-recipe crafts.	n
	c*Typing "crafting" displays the crafts list and color-codes which crafts	n
	cyou have the goods to create.	n
	n', 0, FALSE),

('alchemy', 'Alchemy is the crafting skill used for BREW, DISENCHANT, and AUGMENT.
It has its own base rank in CRAFTSCORE. Alchemist class levels grant
class abilities and extracts. The crafting rank comes from Alchemy XP.

You can brew or disenchant at rank 0. Brewing uses a skill roll and
awards XP on successes and failed rolls. DISENCHANT can yield an
essence even at rank 0. Success consumes the item. On failure the item
has a 50% chance to survive in the kit. Either outcome grants XP. An
APPRENTICE contract can also advance Alchemy. Rank 1 takes 1,000 XP
and unlocks CRAFT IMBUE when you have a magical essence.

Use TALENTS ALCHEMY to see Alchemy talents. Insightful Alchemy adds
Alchemy XP to the activities and training that award it.

See Also: CRAFTING CRAFTSCORE BREW DISENCHANT ESSENCE AUGMENT CRAFT-IMBUE
          TALENTS APPRENTICE CLASS-ALCHEMIST', 0, FALSE),

('brew', 'Usage: brew <spell> [spell] [spell]
Example: brew ''cure light wounds''

Use quotes around spell names that contain spaces. You can combine up
to three spells in one potion. Spells that deal direct damage are
ineligible. BREW checks spell access and available slots. An
Alchemist''s eligibility also depends on the spell''s wizard level,
capped at one-third of Alchemist level, rounded down with a minimum
of 1. Artificer Item Creation can emulate eligible spells without
spell slots.

Each recipe needs gold and motes. The spell''s school determines the
mote type. The command reports missing resources and, when it starts,
the cost, difficulty, and time. Two spells multiply the cost by 1.5
and three by 2. The highest circle and extra spells raise the DC.

You can brew at Alchemy rank 0. The roll adds your base Alchemy
rank and any applicable Artificer skill bonus. A successful brew
spends the resources, makes the potion, and earns Alchemy XP.
A normal single-spell first-circle success gives 20 XP. Failed
rolls still award XP and can cost gold or motes. A natural 20 on
a successful roll makes two potions. Moving, taking damage, entering
combat, or cancelling interrupts the work.

See Also: ALCHEMY MOTES HARVEST CRAFTSCORE CRAFTING ACTIVITY CLASS-ARTIFICER', 0, FALSE),

('craft-golem', 'Usage: craft golem
       craft golem type <wood|stone|iron>
       craft golem size <small|medium|large|huge>
       craft golem show
       craft golem start
       craft golem reset

Choose a type and size, then use SHOW to see the requirements. You
need the Construct feat for that type, the listed materials and motes,
and room for a controlled golem. The work uses Arcana. A failed
ritual can consume its resources. Use CRAFT GOLEM with no
arguments for its command help.

CRAFT GOLEM ANIMATE <corpse> is a separate bone-golem path. See
BONE-GOLEM for its requirements. To repair or dismantle a crafted
golem, see GOLEM-MAINTENANCE.

See Also: CRAFTING CRAFT-MATERIALS MOTES GOLEM-MAINTENANCE BONE-GOLEM ACTIVITY', 0, FALSE),

('craft-instrument', 'Usage: craft itemtype instrument
       craft instrument <quality|effectiveness|breakability> <amount>
       craft motes add <quality|effectiveness|breakability>

Choose the instrument''s specific type and variant, then add its materials
and descriptions as for an equipment project. The three instrument
properties are optional. CRAFT SHOW shows the values and mote
requirements, and CRAFT CHECK lists any remaining blockers.

See Also: CRAFTING CRAFT-VARIANT CRAFT-MOTES CRAFT-CHECK INSTRUMENTS', 0, FALSE),

('craft-leveladjust', 'Usage: craft leveladjust <-5 to 5>

Adjust an equipment project''s item level relative to the recipe''s
calculated level. The adjustment also changes the project difficulty.
Use CRAFT SHOW to inspect both values and CRAFT CHECK before starting.

See Also: CRAFTING CRAFT-SHOW CRAFT-CHECK', 0, FALSE),

('craft-reset', 'Usage: craft reset
       craft reset <materials|descriptions|motes|enhancement|instrument|bonuses>

With no argument, reset gives up the current equipment project and returns
its allocated materials and motes. A refund that would overflow a balance
leaves the project as it was. Stop active work with ACTIVITY CANCEL first.

RESET MATERIALS and RESET DESCRIPTIONS both clear the descriptions and
return the allocated materials. Re-add the primary material before
writing descriptions again. RESET MOTES returns allocated motes and clears
bonus definitions as well. An unrecognized reset argument resets the
whole project. Use SUPPLYORDER RESET for a supply order.

See Also: CRAFTING CRAFT-MATERIALS CRAFT-BONUSES SUPPLYORDER ACTIVITY', 0, FALSE),

('craft-score', 'Usage: craftscore
       craft score

BASE is the rank earned with crafting or harvesting XP. MODS shows the
proficient talent bonus, and TOTAL includes that bonus. Recipes that
require a rank, such as CRAFT IMBUE, check BASE. Each activity determines
which bonuses it applies to its roll.

EXP is your cumulative XP in that skill. TNL is the cumulative total for
the next rank. Rank 1 needs 1,000 XP, rank 2 needs 3,000, and rank 3 needs
6,000. The amount left is TNL minus EXP. Each craft or harvest rank you
earn grants one talent point to spend in TALENTS. XP from APPRENTICE
training counts toward the same ranks.

CRAFTSCORE also displays artisan points. Supply orders award them as a
separate total.

Older characters may have received ranks and talent points from the
one-time conversion of legacy crafting skills.

See Also: CRAFTING TALENTS APPRENTICE HARVEST ALCHEMY SUPPLYORDER', 0, FALSE),

('crafting-kit', 'A crafting kit is a carried container for the physical items used by
these commands. New players receive a kit. Put the required items inside
it, then type the command:

  create <description>   make an item from a mold (see CREATE and MOLD)
  checkcraft             preview a mold project
  resize <size>          resize armor or a weapon
  restring <new name>    rename one item (see RESTRING)
  redesc <text>          replace an item''s extra description
  augment                combine two essences
  disenchant             try to extract one essence from a magic item
  bonearmor <text>       convert armor to bone with the Bone Armor feat
  reforge <type>         change the type of a weapon, armor, or shield

A mold, crystal, and essence go in the kit. Ordinary crafting materials
come from CRAFTMATERIALS, so deposit physical materials there first.
CRAFT MOLD and the kit''s CREATE use the same workflow. CHECKCRAFT is
the kit preview. CRAFT CHECK is for the separate equipment editor.

The kit changes its contents when timed work completes. Cancellation
leaves those items in the kit. RESTRING is available by default. See
HELP RESTRING for naming rules.

See Also: CRAFTING CRAFT-MOLD CREATE CHECKCRAFT CRAFT-MATERIALS ALCHEMY
          AUGMENT DISENCHANT RESIZE RESTRING BONE-ARMOR REFORGE ACTIVITY', 0, FALSE),

('crafting-motes', 'Usage: motes
       motes <mote type>
       craft motes <add|remove> <property or slot>

Type MOTES AIR or MOTES FIRE to see sources and uses. CRAFTMATERIALS
shows your balances. Brewing, golem crafting and magical gear use motes.

AIR AND FIRE
Type SURVEY outside Kobold Caverns to check your coordinates.
  Fire   (-145, -164)  MINE CRYSTAL at the wilderness entrance.
  Air    (-145, -165)  Go one step south, then MINE CRYSTAL again.
Wait one full round at each spot. See HELP CRYSTAL for more on mining.

FINDING MOTES
Use SURVEY MAP CRYSTAL 15 to find deposits and HARVEST to check your
spot. Always type MINE CRYSTAL. The spot determines which crystal you
find, so move if you want a different element.

  Air        arcanite
  Dark       nethermote, voidshards
  Fire       sunstone, bloodstone
  Ice        frostgem
  Light      dreamquartz
  Lightning  stormcrystal

For a direct yield, use HARVEST CLAY for earth, HARVEST WATER for water,
GATHER HERBS for light or MINE SALT for ice. A stone resource also yields
earth when the command does not target stone as a crafting material.

A successful wilderness material harvest, such as HARVEST HEMP, has a
20% chance to give bonus motes of any one random element. A natural 100
always gives this bonus. SALVAGE can recover motes from magical gear.

TRADING AND USING MOTES
To trade motes, use CRAFTMATERIALS UNSTORE 5 EARTH and GIVE BUNDLE <player>.
The recipient uses CRAFTMATERIALS STORE BUNDLE. See HELP CRAFT-MATERIALS.

For equipment, set the bonus first. Use CRAFT MOTES ADD with ENHANCEMENT,
QUALITY, EFFECTIVENESS, BREAKABILITY or a slot number to reserve motes.
For example, CRAFT MOTES ADD 1 funds slot 1. CRAFT MOTES REMOVE 1 returns
those motes. Use CRAFT SHOW and CRAFT CHECK to see what you still need.

See also: CRYSTAL SURVEY HARVEST SALVAGE CRAFT-MATERIALS CRAFT-BONUSES
          CRAFT-ENHANCEMENT CRAFT-INSTRUMENT BREW CRAFT-GOLEM CRAFTING', 0, FALSE),

('create', 'The create command makes new gear from an authored mold, through a carried
CRAFTING-KIT (CRAFT MOLD does the same from the crafting menu):

1)  Buy or find a MOLD with the design you want.
2)  Deposit the material you will use with CRAFTMATERIALS STORE; the mold''s
    weight decides how many units it takes (at least five, halved with Elven
    Crafting), and the material must suit the mold: cloth for cloth, hides for
    leather, wood for wood, hard metals for hard metals, precious metals for
    precious metals. Bone Armor masters may substitute bone.
3)  Optionally put a CRYSTAL in the kit to enchant the item, and an ESSENCE for
    a chance at a masterwork.
4)  Put the mold in the kit and type:  create <new item description>
    The description must name the material, for example
    "a steel breastplate" or "an ash wood buckler".

CHECKCRAFT previews the item, the material and units it will take, the skill
and rank it uses, the time, and the gold. The work runs on the activity
system; the mold, crystal, essence, materials, and gold are all untouched
until it completes, and cancelling returns nothing because nothing was taken.
Completion makes the item, spends the units and the gold, and pays experience
to the mold''s ability (jewelcrafting, armorsmithing, leatherworking,
tailoring, or weaponsmithing by wear location and material).

See Also:  CRAFTING-KIT CHECKCRAFT MOLD CRYSTAL ESSENCE CRAFTMATERIALS CRAFTING', 0, FALSE),

('disenchant', 'Put one magical item of level 5 or higher in a carried CRAFTING-KIT.
Type DISENCHANT. The game shows the odds, possible essence levels and
base Alchemy XP as work starts. ACTIVITY CANCEL stops work before the
roll, leaving the item in the kit and awarding no XP.

At Alchemy rank 0 a level-5 item has a 25% chance to yield an essence.
Add 15 percentage points per base Alchemy rank and subtract 5 for each
item level above 5. The base chance ranges from 5% to 100%. Each rank
of Proficient Alchemy then adds 2 percentage points, up to 10 extra
points. The final chance cannot exceed 100%.

Success consumes the item and gives one magical essence. Its level is
random from 1 through half the item level, rounded down. Failure gives
no essence and has a 50% chance to destroy the item. If it survives,
it stays in the kit and you can try again.

Every completed attempt earns 50 base Alchemy XP per item level, even
if the item survives. A level-5 item gives 250 base XP per attempt.
CRAFT IMBUE requires base Alchemy rank 1 and a magical essence.

See Also: CRAFTING-KIT ALCHEMY CRAFTSCORE ESSENCE AUGMENT CRAFT-IMBUE', 0, FALSE),

('essence', 'Essences are obtained by disenchanting magic items with a crafting kit: the
magical essence of the item condensed into a physical mass. Two essences can be
combined with AUGMENT to raise the level of one of them.

An essence placed in the kit with a mold gives the creation a chance to become
a masterwork item with an extra inherent bonus; the Masterwork, Dwarven, and
Draconic Crafting feats raise that chance. Disenchanting and augmenting use the
alchemy ability (the old chemistry skill).

See Also: ALCHEMY DISENCHANT AUGMENT CRYSTAL CREATE CRAFT-IMBUE', 0, FALSE),

('gathering', 'Gathering is the harvesting skill used by wilderness vegetation such
as cloth plants and by some mote resources, such as herbs and water.
Use GATHER or HARVEST in the wilderness to list what is available.
See HARVEST for how to collect it and MOTES for elemental resources.

See Also: HARVEST HARVEST-TOOLS MOTES CRAFTSCORE TALENTS', 0, FALSE),

('golem-maintenance', 'GOLEM MAINTENANCE

Usage: golemrepair <golem>
       destroygolem <golem>

Material recipes create dedicated constructs in small, medium, large, and huge
sizes. Wood favors accurate attacks and agility; stone gains armor, durability,
and damage reduction 5; iron gains heavier melee damage and damage reduction 8.
They retain native construct defenses. Each uses the ordinary one-golem allowance,
has no natural expiry, and supports ordinary equipment, ORDER, and DISMISS.
Acquisition still requires the recipe''s class feat, materials, motes, crafting
time, and Arcana check. No additional daily cooldown is added.

These commands require the motes crafting system to be enabled.
Repair requires your controlled golem to be alive, present, and out of combat.
You must also be out of combat. A successful Arcana check restores all missing
hit points; a failed check still consumes the repair materials.

Each started 10 percent of missing health costs 10 percent of the recipe''s
primary material requirement. Even one lost hit point requires materials.
Wood repairs require enough units of a single wood type. Full-health golems
need no repair. Golems pending destruction cannot be repaired or dismantled.

Destroygolem recovers half of the original recipe materials and removes the
golem. Repeating the command cannot recover materials from the same golem.
Retrieve equipment before dismantling. To release it without material recovery,
use DISMISS instead.

Crafting completion retains materials and motes if the required creature is
unavailable or your golem allowance is full. An otherwise valid failed ritual
consumes its authored materials and motes. Crafted golem corpses cannot be
animated, including after control is lost.

See Also: CRAFT-GOLEM BONE-GOLEM PETS DISMISS CRAFTING', 0, FALSE),

('mold', 'A mold is the pattern and extraneous pieces required to craft a complete
item. Molds are sold in crafting shops and found in the world; every new
character starts with one.

A mold is made into an item with CREATE through a crafting kit or with CRAFT
MOLD from the crafting menu. The mold decides the item, its wear location, its
level, and which material family it takes; the units come from your
CRAFTMATERIALS balance of the material you name in the description.

See Also: CRAFT-MOLD CHECKCRAFT CRAFTING-KIT CRAFTING', 0, FALSE),

('salvage', 'Usage: salvage <carried item>

You need the Salvage feat or the Scavenger talent. Salvage dismantles
an eligible item for gold and may recover stored crafting materials
and motes. An ammo pouch or quiver is destroyed with its contents.
If the full reward will not fit, salvage leaves the item intact.

Check CRAFTMATERIALS for the recovered resources. To turn magic gear
into a physical essence or earn Alchemy XP, see DISENCHANT.

See Also: CRAFTING CRAFT-MATERIALS MOTES DISENCHANT TALENTS', 0, FALSE),

('talents', 'Usage: talents
       talents <category>
       talents available
       talents all
       talents info <number or name>
       talents learn <number>

Each base rank earned in a crafting or harvesting skill gives one
crafting talent point. All the skills contribute to the same pool.
See CRAFTSCORE for your points and XP, and APPRENTICE for paid skill
training.

TALENTS lists categories. For example, TALENTS ALCHEMY shows the
Alchemy talents, their numbers, ranks, and next costs. TALENTS
AVAILABLE shows choices you can afford. Use TALENTS INFO to inspect
a choice and TALENTS LEARN with its displayed number to buy one
rank. Each rank costs talent points and gold on hand, and later
ranks cost more.

Talents can improve checks, time, yield, or XP for specific work.
They are separate from the base ranks recipes use. For example,
Insightful Alchemy increases Alchemy XP. It does not directly grant
the Alchemy rank needed by CRAFT IMBUE.

See Also: CRAFTSCORE CRAFTING APPRENTICE HARVEST ALCHEMY', 0, FALSE)
ON DUPLICATE KEY UPDATE entry = VALUES (entry), min_level = VALUES (min_level),
auto_generated = VALUES (auto_generated);

INSERT IGNORE INTO help_entries (tag, entry, min_level, auto_generated) VALUES
('craft-extradesc', 'Usage: craft keywords (string)
     : craft shortdesc (string)
     : craft roomdesc (string)
     : craft extradesc (string)

These commands will set the various descriptions for the crafted item.
Keywords - these are the words used to target the item with commands.
Shortdesc - this is what is displayed as the object''s name.
Roomdesc - displayed when the object is listed when one looks in a room.
Extradesc - optional, displayed when someone looks at the item.', 0, FALSE);

-- Preserve local crafting instructions and aliases when adding color examples.
UPDATE help_entries
SET entry = CONCAT(RTRIM(entry), CHAR(10), CHAR(10), 'Use HELP COLORCODES for colors in SHORTDESC and ROOMDESC. Keep keywords
plain. Color codes count toward the 100 and 120 character limits. The
visible text must still include the exact material and variant. For example:

  craft shortdesc an @@Gash@@n lyre
  craft roomdesc An @@Gash@@n lyre lies here.

Use @@n to end a color. Any remaining color resets at the end of the text.
Type two at-signs for a literal at-sign.')
WHERE
  tag = 'craft-extradesc'
  AND entry NOT LIKE '%Use HELP COLORCODES for colors in SHORTDESC%';

-- These commands now have dedicated player topics. Keep unrelated keywords.
DELETE FROM help_keywords
WHERE
  (help_tag = 'crafting' AND UPPER(keyword) = 'BREW')
  OR (help_tag = 'socials-and-roleplay' AND UPPER(keyword) = 'TALENTS')
  OR (help_tag = 'vessels-and-advanced-crafting' AND UPPER(keyword) IN ('CRAFTMATERIALS', 'CRAFTSCORE', 'SALVAGE'));

UPDATE help_entries
SET alternate_keywords = TRIM(REGEXP_REPLACE(alternate_keywords, '(?i)(^|[[:space:]])BREW(?=[[:space:]]|$)', ''))
WHERE
  tag = 'crafting'
  AND alternate_keywords IS NOT NULL;

UPDATE help_entries
SET alternate_keywords = TRIM(REGEXP_REPLACE(alternate_keywords, '(?i)(^|[[:space:]])TALENTS(?=[[:space:]]|$)', ''))
WHERE
  tag = 'socials-and-roleplay'
  AND alternate_keywords IS NOT NULL;

UPDATE help_entries
SET alternate_keywords = TRIM(REGEXP_REPLACE(alternate_keywords, '(?i)(^|[[:space:]])(CRAFTMATERIALS|CRAFTSCORE|SALVAGE)(?=[[:space:]]|$)', ''))
WHERE
  tag = 'vessels-and-advanced-crafting'
  AND alternate_keywords IS NOT NULL;

INSERT IGNORE INTO help_keywords (help_tag, keyword) VALUES
('craft-extradesc', 'CRAFT-EXTRADESC'),
('craft-extradesc', 'CRAFT-KEYWORDS'),
('craft-extradesc', 'CRAFT-ROOMDESC'),
('craft-extradesc', 'CRAFT-SHORTDESC'),
('crafting', 'CRAFT'),
('crafting', 'CRAFTING'),
('craft-itemtype', 'CRAFT-ITEMTYPE'),
('craft-materials', 'CRAFT-MATERIALS'),
('craft-materials', 'CRAFTMATERIALS'),
('craft-materials', 'WILDERNESS-MAT'),
('craft-materials', 'WILDERNESS-MATERIALS'),
('craft-materials', 'WILDERNESSMAT'),
('crafting-recipes-materials', 'CRAFT-TOOLS'),
('crafting-recipes-materials', 'CRAFTING-TOOLS'),
('crafting-recipes-materials', 'CRAFTING-MATERIAL'),
('crafting-recipes-materials', 'CRAFTING-RECIPES-MATERIALS'),
('crafting-recipes-materials', 'CRAFTING-SKILLS'),
('crafting-recipes-materials', 'ENHANCEMENT'),
('crafting-recipes-materials', 'ENHANCEMENT-BONUS'),
('crafting-recipes-materials', 'ENHANCEMENTS'),
('crafting-recipes-materials', 'MATERIALS'),
('crafting-recipes-materials', 'RESOURCE'),
('crafting-recipes-materials', 'RESOURCES'),
('crafting-recipes-materials', 'TOOLS'),
('crafts', 'CRAFT-CATALOG'),
('crafts', 'CRAFTS'),
('vessels-and-advanced-crafting', 'NOCRAFTPROGRESS'),
('vessels-and-advanced-crafting', 'REFINE'),
('vessels-and-advanced-crafting', 'SAIL'),
('vessels-and-advanced-crafting', 'SHIPDISEMBARK'),
('vessels-and-advanced-crafting', 'SPLITENCHANTMENT'),
('vessels-and-advanced-crafting', 'VESSELS-AND-ADVANCED-CRAFTING'),
('newcraft', 'NEWCRAFT'),
('convert', 'CONVERT'),
('craft-show', 'CRAFT-SHOW'),
('craft-check', 'CRAFT-CHECK'),
('craft-check', 'CRAFT-START'),
('craft-bonuses', 'CRAFT-BONUSES'),
('craft-enhancement', 'CRAFT-ENHANCEMENT'),
('craft-specific-type', 'CRAFT-SPECIFIC-TYPE'),
('craft-specific-type', 'CRAFT-SPECIFICTYPE'),
('craft-variant', 'CRAFT-VARIANT'),
('supplyorder', 'AUTOCRAFT'),
('supplyorder', 'AUTOCRAFTING'),
('supplyorder', 'SUPPLY-OFFICE'),
('supplyorder', 'SUPPLYOFFICE'),
('supplyorder', 'SUPPLYORDER'),
('restring', 'RESTRING'),
('reforge', 'CHANGING-ARMOR-TYPES'),
('reforge', 'CHANGING-SHIELD-TYPES'),
('reforge', 'CHANGING-WEAPON-TYPES'),
('reforge', 'REFORGE'),
('reforge', 'REFORGING-ITEMS'),
('craftedit', 'CRAFTEDIT'),
('alchemy', 'ALCHEMY'),
('alchemy', 'CRAFT-ALCHEMY'),
('brew', 'BREW'),
('brew', 'BREW-POTION'),
('brew', 'BREWING'),
('craft-golem', 'CRAFT-GOLEM'),
('craft-golem', 'GOLEM-CRAFTING'),
('craft-instrument', 'CRAFT-INSTRUMENT'),
('craft-leveladjust', 'CRAFT-LEVELADJUST'),
('craft-reset', 'CRAFT-RESET'),
('craft-score', 'CRAFT-SCORE'),
('craft-score', 'CRAFTSCORE'),
('crafting-kit', 'CRAFTING-KIT'),
('crafting-kit', 'CRAFTINGKIT'),
('crafting-kit', 'KIT'),
('crafting-kit', 'REDESC'),
('crafting-motes', 'AIR-MOTE'),
('crafting-motes', 'AIR-MOTES'),
('crafting-motes', 'CRAFT-MOTES'),
('crafting-motes', 'CRAFTING-MOTES'),
('crafting-motes', 'FIRE-MOTE'),
('crafting-motes', 'FIRE-MOTES'),
('crafting-motes', 'MOTE'),
('crafting-motes', 'MOTES'),
('create', 'CRAFT-MOLD'),
('create', 'CREATE'),
('disenchant', 'DISENCHANT'),
('essence', 'ESSENCE'),
('gathering', 'GATHERING'),
('golem-maintenance', 'DESTROYGOLEM'),
('golem-maintenance', 'GOLEM-MAINTENANCE'),
('golem-maintenance', 'GOLEMREPAIR'),
('mold', 'MOLD'),
('salvage', 'SALVAGE'),
('talents', 'CRAFTING-TALENTS'),
('talents', 'TALENT-POINTS'),
('talents', 'TALENTS');

COMMIT;
