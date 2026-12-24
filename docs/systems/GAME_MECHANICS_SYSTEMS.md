# LuminariMUD Game Mechanics Systems

## Overview

LuminariMUD implements a comprehensive Pathfinder/D&D 3.5-based game mechanics system featuring character classes, races, skills, feats, spells, and combat mechanics. The system provides authentic tabletop RPG mechanics adapted for the MUD environment with extensive customization and progression options.

## Character Creation System

### Race System

#### Core Races

```c
// Race definitions in race.c
struct race_data {
  char *name;                    // Race name
  char *abbrev;                  // Abbreviation
  int ability_mods[NUM_ABILITIES]; // Ability score modifiers
  int size;                      // Character size
  int favored_class;             // Favored class
  bitvector_t racial_traits;     // Special racial abilities
  int languages[MAX_LANGUAGES];  // Known languages
};

// Example: Human race
race_list[RACE_HUMAN] = {
  .name = "Human",
  .abbrev = "Hum",
  .ability_mods = {0, 0, 0, 0, 0, 0}, // No racial modifiers
  .size = SIZE_MEDIUM,
  .favored_class = CLASS_UNDEFINED,    // Any class
  .racial_traits = RACIAL_EXTRA_FEAT | RACIAL_EXTRA_SKILL_POINTS,
  .languages = {LANG_COMMON, -1}
};
```

#### Racial Abilities Implementation

```c
// Apply racial bonuses during character creation
void apply_racial_bonuses(struct char_data *ch) {
  int race = GET_RACE(ch);
  int i;

  // Apply ability score modifiers
  for (i = 0; i < NUM_ABILITIES; i++) {
    GET_REAL_ABILITY(ch, i) += race_list[race].ability_mods[i];
  }

  // Apply special racial traits
  if (IS_SET(race_list[race].racial_traits, RACIAL_DARKVISION)) {
    SET_BIT(AFF_FLAGS(ch), AFF_INFRAVISION);
  }

  if (IS_SET(race_list[race].racial_traits, RACIAL_EXTRA_FEAT)) {
    GET_FEAT_POINTS(ch) += 1;
  }

  // Set racial languages
  for (i = 0; race_list[race].languages[i] != -1; i++) {
    SET_BIT(GET_LANGUAGES(ch), race_list[race].languages[i]);
  }
}
```

### Class System

#### Class Structure

```c
struct class_data {
  char *name;                    // Class name
  char *abbrev;                  // Abbreviation
  int hit_die;                   // Hit die size (d6, d8, d10, d12)
  int skill_points;              // Skill points per level
  int bab_type;                  // Base attack bonus progression
  int fort_save;                 // Fortitude save progression
  int ref_save;                  // Reflex save progression
  int will_save;                 // Will save progression
  int spellcaster_type;          // Spellcasting ability
  int spell_stat;                // Primary spellcasting ability
  bitvector_t class_feats;       // Automatic class feats
  int class_skills[MAX_SKILLS];  // Class skill list
};

// Example: Fighter class
class_list[CLASS_FIGHTER] = {
  .name = "Fighter",
  .abbrev = "Fig",
  .hit_die = 10,
  .skill_points = 2,
  .bab_type = BAB_HIGH,          // Full BAB progression
  .fort_save = SAVE_HIGH,        // Good fortitude save
  .ref_save = SAVE_LOW,          // Poor reflex save
  .will_save = SAVE_LOW,         // Poor will save
  .spellcaster_type = SPELL_TYPE_NONE,
  .spell_stat = ABILITY_NONE,
  .class_feats = CFEAT_WEAPON_PROFICIENCY_MARTIAL,
  .class_skills = {SKILL_CLIMB, SKILL_INTIMIDATE, SKILL_JUMP, -1}
};
```

#### Level Advancement

```c
void advance_level(struct char_data *ch) {
  int class = GET_CLASS(ch);
  int new_level = GET_LEVEL(ch) + 1;
  int hp_gain, skill_points;

  // Calculate hit point gain
  hp_gain = dice(1, class_list[class].hit_die);
  if (GET_CON_BONUS(ch) > 0) {
    hp_gain += GET_CON_BONUS(ch);
  }

  // Minimum 1 HP per level
  if (hp_gain < 1) hp_gain = 1;

  GET_MAX_HIT(ch) += hp_gain;
  GET_HIT(ch) += hp_gain;

  // Calculate skill points
  skill_points = class_list[class].skill_points + GET_INT_BONUS(ch);
  if (skill_points < 1) skill_points = 1;

  // Humans get extra skill point
  if (GET_RACE(ch) == RACE_HUMAN) {
    skill_points++;
  }

  GET_SKILL_POINTS(ch) += skill_points;

  // Update saves and BAB
  update_char_saves(ch);
  update_char_bab(ch);

  // Grant class features
  grant_class_features(ch, new_level);

  GET_LEVEL(ch) = new_level;
  GET_EXP(ch) = level_exp(new_level);

  send_to_char(ch, "You have advanced to level %d!\r\n", new_level);
  send_to_char(ch, "You gain %d hit points and %d skill points.\r\n",
               hp_gain, skill_points);
}
```

## Skill System

### Skill Structure

```c
struct skill_data {
  char *name;                    // Skill name
  int ability;                   // Key ability
  bool trainable;                // Can be trained by anyone
  bool armor_check;              // Subject to armor check penalty
  char *description;             // Skill description
};

// Example skills
skill_list[SKILL_CLIMB] = {
  .name = "Climb",
  .ability = ABILITY_STR,
  .trainable = TRUE,
  .armor_check = TRUE,
  .description = "Scale walls and cliffs"
};

skill_list[SKILL_SPELLCRAFT] = {
  .name = "Spellcraft",
  .ability = ABILITY_INT,
  .trainable = FALSE,            // Class skill only
  .armor_check = FALSE,
  .description = "Identify and understand magical effects"
};
```

### Skill Checks

```c
int skill_check(struct char_data *ch, int skill, int difficulty) {
  int roll, total, ranks, ability_mod, misc_mod = 0;

  // Base d20 roll
  roll = dice(1, 20);

  // Get skill ranks
  ranks = GET_SKILL(ch, skill);

  // Get ability modifier
  ability_mod = GET_ABILITY_MOD(ch, skill_list[skill].ability);

  // Check for armor check penalty
  if (skill_list[skill].armor_check) {
    misc_mod += GET_ARMOR_CHECK_PENALTY(ch);
  }

  // Calculate total
  total = roll + ranks + ability_mod + misc_mod;

  // Check for natural 1 or 20
  if (roll == 1) {
    return SKILL_CHECK_CRITICAL_FAILURE;
  } else if (roll == 20) {
    return SKILL_CHECK_CRITICAL_SUCCESS;
  }

  // Compare to difficulty
  if (total >= difficulty) {
    return SKILL_CHECK_SUCCESS;
  } else {
    return SKILL_CHECK_FAILURE;
  }
}
```

### Skill Training

```c
ACMD(do_practice) {
  struct char_data *trainer = NULL;
  int skill, cost;
  char arg[MAX_INPUT_LENGTH];

  one_argument(argument, arg);

  if (!*arg) {
    list_skills(ch);
    return;
  }

  // Find trainer in room
  for (trainer = world[IN_ROOM(ch)].people; trainer; trainer = trainer->next_in_room) {
    if (IS_NPC(trainer) && MOB_FLAGGED(trainer, MOB_TRAINER)) {
      break;
    }
  }

  if (!trainer) {
    send_to_char(ch, "There is no trainer here.\r\n");
    return;
  }

  skill = find_skill_num(arg);
  if (skill < 1) {
    send_to_char(ch, "That is not a valid skill.\r\n");
    return;
  }

  // Check if skill can be trained
  if (!can_train_skill(ch, skill)) {
    send_to_char(ch, "You cannot train that skill.\r\n");
    return;
  }

  // Calculate training cost
  cost = skill_training_cost(ch, skill);

  if (GET_SKILL_POINTS(ch) < cost) {
    send_to_char(ch, "You don't have enough skill points.\r\n");
    return;
  }

  // Train the skill
  GET_SKILL(ch, skill)++;
  GET_SKILL_POINTS(ch) -= cost;

  send_to_char(ch, "You train your %s skill.\r\n", skill_list[skill].name);
  act("$n practices $s skills with the trainer.", TRUE, ch, 0, 0, TO_ROOM);
}
```

## Feat System

### Feat Structure

```c
struct feat_data {
  char *name;                    // Feat name
  bool in_game;                  // Available in game
  bool can_learn;                // Can be learned normally
  bool can_stack;                // Can be taken multiple times
  char *prerequisites;           // Prerequisite description
  char *description;             // Feat description
  int feat_type;                 // Combat, metamagic, etc.
};

// Example feats
feat_list[FEAT_POWER_ATTACK] = {
  .name = "Power Attack",
  .in_game = TRUE,
  .can_learn = TRUE,
  .can_stack = FALSE,
  .prerequisites = "Str 13, base attack bonus +1",
  .description = "Trade attack bonus for damage bonus",
  .feat_type = FEAT_TYPE_COMBAT
};

feat_list[FEAT_WEAPON_FOCUS] = {
  .name = "Weapon Focus",
  .in_game = TRUE,
  .can_learn = TRUE,
  .can_stack = TRUE,             // Can take for different weapons
  .prerequisites = "Proficiency with weapon, base attack bonus +1",
  .description = "+1 attack bonus with chosen weapon",
  .feat_type = FEAT_TYPE_COMBAT
};
```

### Feat Prerequisites

```c
bool meets_feat_prereqs(struct char_data *ch, int feat) {
  switch (feat) {
    case FEAT_POWER_ATTACK:
      if (GET_STR(ch) < 13) return FALSE;
      if (GET_BAB(ch) < 1) return FALSE;
      break;

    case FEAT_WEAPON_FOCUS:
      if (GET_BAB(ch) < 1) return FALSE;
      // Additional weapon proficiency check would go here
      break;

    case FEAT_COMBAT_EXPERTISE:
      if (GET_INT(ch) < 13) return FALSE;
      break;

    case FEAT_WHIRLWIND_ATTACK:
      if (!HAS_FEAT(ch, FEAT_COMBAT_EXPERTISE)) return FALSE;
      if (!HAS_FEAT(ch, FEAT_DODGE)) return FALSE;
      if (!HAS_FEAT(ch, FEAT_MOBILITY)) return FALSE;
      if (!HAS_FEAT(ch, FEAT_SPRING_ATTACK)) return FALSE;
      if (GET_DEX(ch) < 13) return FALSE;
      if (GET_INT(ch) < 13) return FALSE;
      if (GET_BAB(ch) < 4) return FALSE;
      break;
  }

  return TRUE;
}
```

### Feat Effects

```c
// Apply feat bonuses during combat
int apply_feat_bonuses(struct char_data *ch, int bonus_type) {
  int bonus = 0;

  switch (bonus_type) {
    case BONUS_TYPE_ATTACK:
      if (HAS_FEAT(ch, FEAT_WEAPON_FOCUS)) {
        // Check if using focused weapon
        struct obj_data *weapon = GET_EQ(ch, WEAR_WIELD);
        if (weapon && is_focused_weapon(ch, weapon)) {
          bonus += 1;
        }
      }

      if (HAS_FEAT(ch, FEAT_WEAPON_SPECIALIZATION)) {
        struct obj_data *weapon = GET_EQ(ch, WEAR_WIELD);
        if (weapon && is_specialized_weapon(ch, weapon)) {
          bonus += 2; // Weapon Specialization gives damage, not attack
        }
      }
      break;

    case BONUS_TYPE_DAMAGE:
      if (HAS_FEAT(ch, FEAT_WEAPON_SPECIALIZATION)) {
        struct obj_data *weapon = GET_EQ(ch, WEAR_WIELD);
        if (weapon && is_specialized_weapon(ch, weapon)) {
          bonus += 2;
        }
      }
      break;

    case BONUS_TYPE_AC:
      if (HAS_FEAT(ch, FEAT_DODGE)) {
        bonus += 1;
      }
      break;
  }

  return bonus;
}
```

### Racial Innate Feats and Spell-Like Abilities

Race-level abilities are feats, not race checks. Every racial innate (including
the other-derived set added in 2026) is registered with `feato()` as
`in_game = TRUE`, `can_learn = FALSE`, `FEAT_TYPE_INNATE_ABILITY`, and the
mechanic that consumes it tests `HAS_FEAT()`; `GET_RACE()` is never the gate.
Races receive innates through `feat_race_assignment(race, feat, level, stacks)`
in `assign_races()`, so a new race is data plus feat grants. Feats that exist
but are assigned to no race are inert until a race grants them.
`process_race_level_feats()` grants a race's feats for the level just reached,
reading `GET_REAL_RACE()` so a disguise or wild shape cannot trade them away,
and a character keeps only what it was granted then: a feat added to a race
later never reaches saved characters. Two checks therefore keep their race
test beside the feat. `compute_damtype_reduction()` gives 20 percent less
`DAM_MENTAL` damage for `FEAT_PSIONIC_RESISTANCE` or a Trelux, and full cold
immunity for `FEAT_COLD_IMMUNITY` or a Lich (Lich electric immunity stays a
race check). `FEAT_DAMAGE_REDUCTION` (epic damage reduction) is DR 3/- per
rank from `update_feat_damage_reduction()` in `src/character/class.c`, which
study and race grants both call. Its DR entry has spell 0, which the player
file's DR save skips as a duplicate, so `load_char()` rebuilds it from the
feat's real ranks.

Active racial abilities share one table-driven handler: `racial_sla_table[]`
and `do_racial_sla` in `src/act/act.other.c`, with one `cmd_info[]` row per verb
whose subcommand indexes the table (`SCMD_RSLA_*` in `src/core/interpreter.h`).
Daily uses are `get_daily_uses()` cases in `src/core/utils.c` backed by persisted
cooldown events in `src/events/mud_event.h` and `src/events/mud_event_list.c`. The handler
spends the action and the daily use only when the ability commits: a
`call_magic()` fizzle returns early, a teleport must move the caster, a summon
must add a follower, and mass dispel applies `perform_dispel()` directly with
`aoeOK()`, `CAN_SEE()`, and `pvp_ok()` filtering so it never starts a fight.
Verbs are renamed when they collide with an existing command prefix
(`onslaught`, `battlehaste`, `shadowdoor`, `throwlightning`); keep that rule
when adding one.

Racial summons are ordinary `MAG_SUMMONS` rows (for example
`ABILITY_SUMMON_WARG` and `ABILITY_SUMMON_HORDE`) whose prototypes are
installed by `python3 scripts/world/install_pet_constructs.py`. Caution: the
`// N` index comments on the summon message tables in `src/magic/magic.c`
skip 18, so from the dire wolf onward each comment reads one higher than the
real index; the warg and horde rows are real indexes 36 and 37 and are
annotated as such.

Racial casting speed is two stackable innates, `FEAT_FAST_CASTING` and
`FEAT_SLOW_CASTING`, applied through `scale_casting_time()` once in
`cast_spell()` right after the base casting time is read. The cast takes
`base x rate / 100` ticks, where `rate = 100 + 10 x (slow ranks - fast ranks)`
floored at 0, so each rank is 10 percent of the spell's own casting time and
the two feats net rank for rank. Whole ticks are kept and the fractional
remainder becomes one more tick with that percent chance; no roll is made when
the remainder is zero. A race's ranks therefore reproduce its Duris
`spellcast.pulse.racial.<Race>` multiplier in both `spellcasting_time_mode`
settings: in standard-action mode (every non-ritual cast is one tick) three
fast ranks make a cast instant 30 percent of the time, and ten make every cast
instant. A cast that reaches zero completes at once but is not a quickened
cast: in standard-action mode it still costs a standard and a move action. The
adjustment precedes the sorcerer metamagic surcharge, quicken, and the other
instant-cast overrides, so a quickened spell is never delayed.
`scale_casting_time(casting_time, percent)` holds no feat logic; use it for any
percentage change to a casting time.

Racial spell power needs no new feat: `FEAT_ENHANCED_SPELL_DAMAGE` is granted
through the ordinary race level-feat path without its class prerequisites,
stacks per grant, and `mag_damage()` reads it through `HAS_FEAT()` for every
spell-number damage roll. Price it from the race point table when a race takes
it; spell DCs are left to the existing focus feats.

Arms are a count. `arm_count()` in `src/core/utils.c` is the only source for
arm-dependent equipment and combat; nothing tests a race or an arm feat
directly. It starts at 2, adds a PC race's signed `race_data.arm_adjust` (0
for every race today; the wild-shape disguise race while its feats are in
use; an NPC's `GET_RACE()` is a `RACE_TYPE_*` family, so NPCs start at 2),
2 for `FEAT_FOUR_ARMS` and 1 per rank of the stackable `FEAT_EXTRA_ARMS`,
and clamps at 0. NPCs and wild shapes read mob feats; other PCs read their
own feats and also `APPLY_FEAT` items, but only items worn in positions the
intrinsic count already opens: an item never sustains its own position or
unlocks one for another provider. Each item adds at most one Extra Arms
rank, and Four Arms adds its two arms once across every source. Extra Arms
adds no attack of its own. `hands_have()` (exported from `src/act/act.h`) is
the count plus one for the vestigial arm (an alchemist discovery from
alchemist level 9), which holds an item but opens no position and makes no
attack. Two Extra Arms ranks and Four Arms each give a two-armed race four
arms, and both together give six, so a race describes an extra pair with one
of them, never both. Thri-Kreen, through its level-one Four Arms, is the only
race with more than two arms, and no injury or arm-loss mechanic exists.

`eq slots` uses `character_can_use_wear_slot()` to show every normal equipment
position the character's anatomy supports, including empty positions. The list
includes alternative uses of the same hands. Plain `eq` shows only worn items.
Both views leave harvesting and crafting tools to `craft tools`.

`wear_slot_arms_needed()` gives each position's requirement: one arm for the
primary weapon, both held positions, shield, gloves, sleeves, right wrist and
rings; two for the offhand weapon, both two-hand positions and the left wrist;
three for `WEAR_WIELD_3`, `WEAR_HANDS_2`, `WEAR_ARMS_2` and `WEAR_WRIST_R2`;
four for `WEAR_WIELD_4`, `WEAR_WIELD_2H_2` and `WEAR_WRIST_L2`. The seven
lower positions sit after the tail (`NUM_WEARS` 51) and reuse the wield, arms,
hands and wrist wear flags. `character_wear_slot_restriction()` checks the
count for NPCs too, reporting "You do not have enough arms to use that
equipment slot.", then applies the base position's race anatomy
(`four_arm_slot_base()`). Arms past four open nothing; they only add hands.
Fewer than two arms follow the same requirements: one arm opens only the
one-arm positions and its single hand holds one item, so a shield or held
item replaces the weapon (the vestigial arm allows a weapon and a shield or
two held items there, never an offhand weapon or two-hand position); with no
arms the character fights with the unarmed or natural routine, and a monk
keeps its unarmed attacks and flurry.
`hands_used()` charges every hand position, a bow or crossbow two hands even
in a one-hand position. Weapons form two pairs; from three arms up a pair
holds its one-handers or its two-hander, never both
(`wield_pair_conflicts()`), and the second pair takes melee weapons only
(`second_pair_rejects_object()`). Both rules hold in `perform_wear_impl()` and
again in `equip_char()` so zone loads and object restoration cannot bypass
them. With two arms or fewer the first pair keeps its old lenient placement.
The wear command picks only open positions, charges the exact hand cost of
the resolved position, routes a size-required two-hand item to its pair's
two-hand position, and reports a full set at every count. Lower sleeves join
`apply_ac()`, enhancement, spell failure, armor penalty, max Dexterity, sleeve
proficiency and whole-body conflicts. A first-pair one-hander doubles its item
bonuses only with an actual spare hand (`is_weapon_wielded_two_handed()`), and
a lone third-hand one-hander only with a hand left once the first pair takes
its share (`second_pair_spare_hands()`). `do_unsheath()` draws each sheathed
item only into an open, empty first-pair position with the hands to spare,
leaving the rest sheathed for a later `unsheath`.

Losses are reconciled by `limb_reconcile()` from `affect_total()`: positions
the count closes empty into inventory (lower positions, then two-arm, then
one-arm ones, the primary weapon last), re-reading the count after every
displacement because a displaced provider can close more; from three arms a
two-hander sharing its pair with one-handers is removed; and when the hands
fell since the last completed check (`limb_last_hands`) or a position closed,
held items, the offhand weapon, the shield, the two-hander and last the
primary weapon go until the hands fit. An unchanged body is never audited.
`save_char()` brackets its unequip/re-equip cycle with
`limb_defer_begin()`/`limb_defer_end()`, re-equips positions the count
currently opens first and retries the rest once, so a temporarily removed
provider never moves gear. On restore, `auto_equip()` holds any saved
position the count closes, `crash_restore_records()` retries it once the
whole record set is loaded, and `limb_restore_validate()` then trims an
over-budget loadout even on a fresh character. Combat: `ATTACK_TYPE_THIRD` and `ATTACK_TYPE_FOURTH` are the second pair's
attacks. `get_wielded()` resolves them to WIELD_3/WIELD_2H_2 and
WIELD_4 (or the lower double weapon), and every pair-specific rule (two-hand
strength, power attack, the spare-hand bonus, two-weapon penalties via
`second_pair_dual_wielding_penalty()`, weapon-finesse) reads the attacking
weapon's own pair through `attack_pair_two_hand_slot()`; the first pair's
two-hander no longer rewrites a THIRD or FOURTH attack. In
`perform_attacks()`, `perform_second_pair_attacks()` runs from three arms up
after every ordinary attack of the round (Vital Strike, wild shapes and
polymorphs plan no second-pair candidates in `plan_second_pair()`, and the
ranged routines return before it): it mirrors the planned base,
offhand, haste, bonus and trained-offhand opportunities with stable ordinals
and iterative penalties, rolls each once in its own phase (50 percent, +25
with two-weapon training, +25 with improved training, `is_skilled_dualer()`),
adds the floor of the summed chances in count mode, and prints rows in display
mode. The ordinals hold for the whole round because `draw_attack_round_plan()`
draws the extra-attack procs once per round into `char_specials.attack_round`
(cleared when `perform_violence()` begins phase 1), and phases 2 and 3 replay
the draw and phase 1's second-pair candidate list (`plan_second_pair()`) and
numbering; a candidate the character no longer has keeps its ordinal and does
not swing, and none is added mid-round. The third hand needs a weapon,
or an empty third position on a `MONK_TYPE()` character passing
`monk_gear_ok()`, which strikes unarmed with monk dice; the fourth hand needs
four arms and a weapon (or the lower double weapon's other end). Other
characters' empty lower hands make no swing, and whole-character bare-hand
bonuses such as monk gloves still need every hand empty (`is_bare_handed()`).
An unarmed strike fills a hand no position counts, so
`spare_hand_for_attack()` gives the unarmed third hand the free-hand strength
bonus only when a hand remains after the equipped positions, the primary's
strike and support hand (`second_pair_spare_hands()`), and its own strike.
Some consumers read only the first pair by design: the parry message weapon in
`skill_message()`, the monk weapon armor-class pick, reach-weapon detection,
sunder's attacking weapon,
and the explicit slot checks in `mob_spells.c`, `spec_abilities.c`, `magic.c`,
`feats.c`, `perks.c`, and the
`spec_rol_*` procedures. The stochastic ranger Wilderness Warrior offhand
procs are not mirrored, and NPCs get no trained extra fourth-hand swings,
matching the first pair. The design study behind issue #168 is preserved at
[THRI_KREEN_FOUR_ARMS.md](https://github.com/LuminariMUD/Luminari-Source/blob/e33ed0d6f98d28d4218c98aa57b16de9742ac8c5/docs/ongoing-projects/THRI_KREEN_FOUR_ARMS.md).

When `NUM_FEATS` moves, regenerate `scripts/world/wtool_constants.json` with
`python3 scripts/world/wtool.py constants sync --write`. Player-facing text
lives in both `lib/text/help/help.hlp` and the help database; the other set is
tracked as `sql/components/help_other_racial_innate_entries.sql`, and race
point pricing is in `docs/guides/PLAYER_RACES_REFERENCE.md`. Production-linked
coverage is `unittests/CuTest/test_racial_innate_feats.c`.

## Spell System

### Spell Structure

```c
struct spell_info_type {
  byte min_level[NUM_CLASSES];   // Minimum level for each class
  int mana_min;                  // Minimum mana cost
  int mana_max;                  // Maximum mana cost
  int mana_change;               // Mana cost change per level
  int min_position;              // Minimum position to cast
  int targets;                   // Valid targets
  int violent;                   // Violent spell flag
  int routines;                  // Spell effect routines
  char *name;                    // Spell name
  char *wear_off_msg;            // Message when spell ends
  int comp_flags;                // Component requirements
  int school;                    // School of magic
  int domain;                    // Divine domain
  int cast_time;                 // Casting time
};

// Example spell
spell_info[SPELL_MAGIC_MISSILE] = {
  .min_level = {1, LVL_IMMORT, 1, LVL_IMMORT, LVL_IMMORT, LVL_IMMORT},
  .mana_min = 15,
  .mana_max = 15,
  .mana_change = 0,
  .min_position = POS_FIGHTING,
  .targets = TAR_CHAR_ROOM | TAR_FIGHT_VICT,
  .violent = TRUE,
  .routines = MAG_DAMAGE,
  .name = "magic missile",
  .wear_off_msg = NULL,
  .comp_flags = COMP_VERBAL | COMP_SOMATIC,
  .school = SCHOOL_EVOCATION,
  .domain = DOMAIN_UNDEFINED,
  .cast_time = 1
};
```

### Spell Preparation System

```c
// Prepare spells (for prepared casters like wizards)
ACMD(do_prepare) {
  int spell, slot_level;
  char spell_name[MAX_INPUT_LENGTH], slot_arg[MAX_INPUT_LENGTH];

  two_arguments(argument, spell_name, slot_arg);

  if (!*spell_name) {
    show_prepared_spells(ch);
    return;
  }

  spell = find_skill_num(spell_name);
  if (spell < 1 || spell > MAX_SPELLS) {
    send_to_char(ch, "That is not a valid spell.\r\n");
    return;
  }

  // Check if character knows the spell
  if (GET_SKILL(ch, spell) == 0) {
    send_to_char(ch, "You don't know that spell.\r\n");
    return;
  }

  slot_level = atoi(slot_arg);
  if (slot_level < 1 || slot_level > 9) {
    send_to_char(ch, "Invalid spell slot level.\r\n");
    return;
  }

  // Check if character has available slots
  if (GET_SPELL_SLOTS(ch, slot_level) <= GET_PREPARED_SPELLS(ch, slot_level)) {
    send_to_char(ch, "You have no available level %d spell slots.\r\n", slot_level);
    return;
  }

  // Prepare the spell
  add_prepared_spell(ch, spell, slot_level);
  send_to_char(ch, "You prepare %s in a level %d slot.\r\n",
               spell_info[spell].name, slot_level);
}
```

### Spell Effects

```c
// Magic missile spell implementation
ASPELL(spell_magic_missile) {
  int dam, missiles, i;

  if (victim == NULL || ch == NULL) return;

  // Calculate number of missiles (1 + 1 per 2 caster levels, max 5)
  missiles = MIN(5, 1 + (GET_LEVEL(ch) / 2));

  for (i = 0; i < missiles; i++) {
    // Each missile does 1d4+1 damage
    dam = dice(1, 4) + 1;

    // Magic missiles always hit
    damage(ch, victim, dam, SPELL_MAGIC_MISSILE);

    if (DEAD(victim)) break;
  }

  act("$n points at $N and launches glowing missiles!",
      FALSE, ch, 0, victim, TO_NOTVICT);
  act("You point at $N and launch glowing missiles!",
      FALSE, ch, 0, victim, TO_CHAR);
  act("$n points at you and launches glowing missiles!",
      FALSE, ch, 0, victim, TO_VICT);
}
```

## Combat Mechanics

### Attack Resolution

```c
int perform_attack(struct char_data *ch, struct char_data *victim,
                   struct obj_data *weapon, int attack_number) {
  int attack_roll, damage_roll, ac, bab, attack_bonus = 0;

  // Calculate base attack bonus
  bab = GET_BAB(ch);

  // Apply iterative attack penalties
  attack_bonus = bab - (attack_number * 5);

  // Apply ability modifiers
  if (weapon && GET_OBJ_TYPE(weapon) == ITEM_WEAPON) {
    if (IS_RANGED_WEAPON(weapon)) {
      attack_bonus += GET_DEX_BONUS(ch);
    } else {
      attack_bonus += GET_STR_BONUS(ch);
    }
  } else {
    // Unarmed attack
    attack_bonus += GET_STR_BONUS(ch);
  }

  // Apply feat bonuses
  attack_bonus += apply_feat_bonuses(ch, BONUS_TYPE_ATTACK);

  // Apply magic bonuses
  attack_bonus += apply_magic_bonuses(ch, BONUS_TYPE_ATTACK);

  // Roll attack
  attack_roll = dice(1, 20) + attack_bonus;

  // Get target AC
  ac = GET_AC(victim);

  // Check for hit
  if (attack_roll >= ac || attack_roll == 20) {
    // Calculate damage
    damage_roll = calculate_damage(ch, victim, weapon);

    // Apply damage
    damage(ch, victim, damage_roll, TYPE_HIT);

    return TRUE; // Hit
  } else {
    // Miss
    act("$n misses $N with $s attack.", FALSE, ch, 0, victim, TO_NOTVICT);
    act("You miss $N with your attack.", FALSE, ch, 0, victim, TO_CHAR);
    act("$n misses you with $s attack.", FALSE, ch, 0, victim, TO_VICT);

    return FALSE; // Miss
  }
}
```

### Damage Calculation

```c
int calculate_damage(struct char_data *ch, struct char_data *victim,
                     struct obj_data *weapon) {
  int damage = 0, str_bonus;

  if (weapon && GET_OBJ_TYPE(weapon) == ITEM_WEAPON) {
    // Weapon damage
    damage = dice(GET_OBJ_VAL(weapon, 1), GET_OBJ_VAL(weapon, 2));

    // Add strength bonus
    if (IS_RANGED_WEAPON(weapon)) {
      // Ranged weapons don't add STR (except composite bows)
      if (GET_OBJ_VAL(weapon, 3) == WEAPON_TYPE_COMPOSITE_BOW) {
        str_bonus = MIN(GET_STR_BONUS(ch), GET_OBJ_VAL(weapon, 4));
        damage += str_bonus;
      }
    } else {
      // Melee weapons add STR bonus
      str_bonus = GET_STR_BONUS(ch);

      // Two-handed weapons get 1.5x STR bonus
      if (IS_TWO_HANDED_WEAPON(weapon)) {
        damage += (str_bonus * 3) / 2;
      } else {
        damage += str_bonus;
      }
    }
  } else {
    // Unarmed damage (1d3 + STR bonus)
    damage = dice(1, 3) + GET_STR_BONUS(ch);
  }

  // Apply feat bonuses
  damage += apply_feat_bonuses(ch, BONUS_TYPE_DAMAGE);

  // Apply magic bonuses
  damage += apply_magic_bonuses(ch, BONUS_TYPE_DAMAGE);

  // Minimum 1 damage
  if (damage < 1) damage = 1;

  return damage;
}
```

### Armor Class Calculation

```c
int calculate_ac(struct char_data *ch) {
  int ac = 10; // Base AC
  struct obj_data *armor, *shield;

  // Add DEX bonus (limited by armor)
  int dex_bonus = GET_DEX_BONUS(ch);
  armor = GET_EQ(ch, WEAR_BODY);

  if (armor && GET_OBJ_TYPE(armor) == ITEM_ARMOR) {
    int max_dex = GET_OBJ_VAL(armor, 2);
    if (max_dex > 0) {
      dex_bonus = MIN(dex_bonus, max_dex);
    }

    // Add armor bonus
    ac += GET_OBJ_VAL(armor, 0);
  }

  ac += dex_bonus;

  // Add shield bonus
  shield = GET_EQ(ch, WEAR_SHIELD);
  if (shield && GET_OBJ_TYPE(shield) == ITEM_ARMOR) {
    ac += GET_OBJ_VAL(shield, 0);
  }

  // Add natural armor bonus
  ac += GET_NATURAL_ARMOR(ch);

  // Add deflection bonuses (from spells/magic items)
  ac += GET_DEFLECTION_BONUS(ch);

  // Add feat bonuses
  ac += apply_feat_bonuses(ch, BONUS_TYPE_AC);

  return ac;
}
```

## Saving Throws

### Save Calculation

```c
int calculate_save(struct char_data *ch, int save_type) {
  int base_save = 0, ability_mod = 0, total;

  // Get base save from class
  switch (save_type) {
    case SAVE_FORT:
      base_save = GET_SAVE_BASE(ch, SAVE_FORT);
      ability_mod = GET_CON_BONUS(ch);
      break;
    case SAVE_REFLEX:
      base_save = GET_SAVE_BASE(ch, SAVE_REFLEX);
      ability_mod = GET_DEX_BONUS(ch);
      break;
    case SAVE_WILL:
      base_save = GET_SAVE_BASE(ch, SAVE_WILL);
      ability_mod = GET_WIS_BONUS(ch);
      break;
  }

  total = base_save + ability_mod;

  // Add resistance bonuses (from spells/items)
  total += GET_RESISTANCE_BONUS(ch, save_type);

  // Add feat bonuses
  if (HAS_FEAT(ch, FEAT_GREAT_FORTITUDE) && save_type == SAVE_FORT) {
    total += 2;
  }
  if (HAS_FEAT(ch, FEAT_LIGHTNING_REFLEXES) && save_type == SAVE_REFLEX) {
    total += 2;
  }
  if (HAS_FEAT(ch, FEAT_IRON_WILL) && save_type == SAVE_WILL) {
    total += 2;
  }

  return total;
}
```

### Save Execution

```c
bool make_saving_throw(struct char_data *ch, int save_type, int difficulty) {
  int roll, save_bonus, total;

  roll = dice(1, 20);
  save_bonus = calculate_save(ch, save_type);
  total = roll + save_bonus;

  // Natural 1 always fails
  if (roll == 1) {
    return FALSE;
  }

  // Natural 20 always succeeds
  if (roll == 20) {
    return TRUE;
  }

  return (total >= difficulty);
}
```

## Reward API

`src/character/rewards.h` and `src/character/rewards.c` are the single entry point for gameplay changes to
experience, quest points, account experience, gold, bank gold, and the progression pools that
staff can award. Combat, quests, missions, hunts, treasure and lootboxes, scripts, crafting,
shops, vessels, clans, and staff commands all call this API. Production-linked regressions
live in `unittests/CuTest/test_rewards_production.c`; command, sale, quest, and vessel payout
flows are covered in `unittests/CuTest/test_gameplay_e2e.c`, and kill experience in
`unittests/CuTest/test_combat_production.c`.

### Award Types

The `AWARD_*` constants share their order with `award_types[]` in `src/core/constants.c`, which the
staff `award` command lists and parses. `MAX_QUEST_POINTS` and `MAX_ACCOUNT_EXPERIENCE` live in
`src/core/structs.h` beside `MAX_GOLD` and `MAX_BANK`; the pool limits are the ranges of their fields.

| Constant | Balance | Limit | Applies to |
| -- | -- | -- | -- |
| `AWARD_EXPERIENCE` | `GET_EXP()` | `LONG_MAX` | Any character |
| `AWARD_QUEST_POINTS` | `GET_QUESTPOINTS()` | `MAX_QUEST_POINTS` (100,000,000) | Players |
| `AWARD_ACCOUNT_EXPERIENCE` | Account `experience` | `MAX_ACCOUNT_EXPERIENCE` (100,000,000) | Players with a connected account |
| `AWARD_GOLD` | `GET_GOLD()` | `MAX_GOLD` | Any character |
| `AWARD_BANK_GOLD` | `GET_BANK_GOLD()` | `MAX_BANK` | Players |
| `AWARD_SKILL_POINTS` | `GET_TRAINS()` | `INT_MAX` | Players |
| `AWARD_FEATS` | `GET_FEAT_POINTS()` | 127 | Players |
| `AWARD_CLASS_FEATS` | `GET_CLASS_FEATS()` for the current class | 127 | Players |
| `AWARD_EPIC_FEATS` | `GET_EPIC_FEAT_POINTS()` | 127 | Players |
| `AWARD_EPIC_CLASS_FEATS` | `GET_EPIC_CLASS_FEATS()` for the current class | 127 | Players |
| `AWARD_ABILITY_BOOSTS` | `GET_BOOSTS()` | 255 | Players |

### Functions

```c
long award_points(struct char_data *ch, int type, long amount);
long award_set_points(struct char_data *ch, int type, long value);
long award_capacity(struct char_data *ch, int type);
int award_experience(struct char_data *ch, int gain, int mode);
int award_experience_for_kill(struct char_data *ch, int gain, int mode, int64_t level_gap);
int award_experience_uncapped(struct char_data *ch, int gain, bool is_ress);
int award_gold(struct char_data *ch, int amount);
int award_bank_gold(struct char_data *ch, int amount);
int award_quest_points(struct char_data *ch, int amount);
int award_account_experience(struct char_data *ch, int amount);
```

- `award_points()` applies a signed change of any type with no bonuses, clipped only by the
  balance limits, and returns the change it applied. Negative amounts are costs, penalties, and
  transfers out.
- `award_set_points()` assigns a balance. Staff `set`, respec restores, race-change resets,
  corpse and transfer zeroing, save rollbacks, and NPC experience and gold values use it.
- `award_capacity()` returns the largest credit a balance can accept in full: its limit minus the
  current balance, clamped to `[0, limit]`, or 0 when the type does not apply to the character.
- `award_experience()` is earned experience. It applies leadership, newbie, feat, and happy-hour
  bonuses, the caps selected by its `AWARD_EXP_MODE_*` argument, and the per-gain maximum.
  Callers pass the gain without happy hour; the bonus is added once, after the mode caps. A
  negative gain is a death or drain loss capped by `CONFIG_MAX_EXP_LOSS`. NPCs keep half of a
  gain, and charmed followers gain nothing.
- `award_experience_for_kill()` uses the same caps and bonuses, then reduces the award for
  weaker victims. At `exp_level_difference` (default 5), the kill pays 25% of the capped award.
  Each additional level of difference halves it again, rounding down to a minimum of 1 XP
  for a positive award. Solo kills use the killer's credited level. Group kills use the
  rounded-down average of group members in the room, excluding pets. Penalized kills use
  the reduced award to calculate account XP.
- `award_experience_uncapped()` applies experience without earned caps for staff `advance` and
  resurrection. Unless restoring a resurrection, it adds the happy-hour bonus and advances every
  level the new total reaches.
- `award_gold()`, `award_bank_gold()`, `award_quest_points()`, and
  `award_account_experience()` are exact single-balance forms of `award_points()`.

Every function follows the same contract:

- A NULL character returns 0 with no side effects.
- Except for `award_capacity()`, the return value is the signed change actually applied to the
  balance. Reward messages report that amount, so a death loss reports only the experience that
  existed to lose, and resurrection restores that amount.
- Balances stay within `[0, limit]`. A credit never lowers a balance and a debit never raises
  one, so a value loaded above a limit is kept until it is spent.
- A type that does not apply to the character changes nothing and returns 0: an unknown type,
  quest points or bank gold or pools on an NPC, a class index out of range, or account
  experience without a connected account.
- A gold or bank credit that reaches its limit tells the character.
- Account experience changes persist through `save_account()`, which also updates other
  descriptors that share the account.

### Transfers and Payouts

A limit never destroys value that moves between balances or pays for something. Every flow that
takes something in return for a credit checks the destination first:

- `give`, bank `deposit` and `withdraw`, `cexchange`, `split`, shop `sell`, `salvage`, `retainer sell`, trade-master sales, `clan withdraw`, and freight contract delivery refuse a credit that
  `award_capacity()` says will not fit, before anything is taken.
- `steal` and thieving NPCs take only what the thief can carry. Coins handed to a monster or a
  master stay with the source, or fall to the floor, when they do not fit.
- Settled vessel insurance claims stay pending until the whole settlement fits.
- Auction payouts and refunds, and coins picked up beyond the limit, arrive as a pile of coins in
  the inventory.
- A shopkeeper buying an item pays from the shop bank whatever the keeper's purse cannot cover.

Pure rewards, such as quest, mission, hunt, and supply-order rewards, still stop at the limit and
report the amount actually applied.

### Staff Commands

`award <player> <type> <amount>` resolves the type from `award_types[]` and makes one
`award_points()` call. The target must be connected and playing. The command reports the amount
actually applied and changes nothing when the balance is already at its limit. Staff `set` routes
gold, bank, quest points, and experience through `award_set_points()`. `set accexp` assigns and
`set addaccexp` adds account experience; both require a connected target.

### Direct Writes

Only record construction writes experience, gold, bank gold, quest points, and account
experience directly: player-file defaults and parsing in `src/player/players.c`, world parsing and
first-player setup in `src/core/db.c`, and account loading and descriptor sync in `src/player/account.c`. The
following command lists direct writes of those balances, including macro arguments with one
nested call; any file it prints bypasses the API:

```sh
grep -rnE 'GET_(EXP|GOLD|BANK_GOLD|QUESTPOINTS)\(([^()]|\([^()]*\))*\)\s*(\+\+|--|[-+*/%]?=[^=])|(points\.(gold|bank_gold|exp)|saved\.questpoints|account->experience|GET_ACCEXP(_DESC)?\(([^()]|\([^()]*\))*\))\s*(\+\+|--|[-+*/%]?=[^=])' src |
  grep -vE '^src/(rewards|players|db|account)\.c:'
```

The progression pools follow their own rules outside this audit: leveling and study commit
trains, feat points, and boosts; guild services spend boosts; premade builds reset the pools; and
staff `set` assigns them. Only the staff `award` command changes them through `award_points()`.

Item rewards are generated and delivered by the `award_*` item functions in `src/obj/treasure.c`,
such as `award_magic_item()`; their coin grants use `award_gold()`.

---

*This documentation covers the core game mechanics systems. For specific implementation details and advanced mechanics, refer to the individual source files and the [Developer Guide](../guides/DEVELOPER_GUIDE_AND_API.md).*
