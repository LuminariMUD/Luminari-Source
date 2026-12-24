/**************************************************************************
 *  File: magic.c                                      Part of LuminariMUD *
 *  Usage: Low-level functions for magic; spell template code.             *
 *                                                                         *
 *  All rights reserved.  See license for complete information.            *
 *                                                                         *
 *  Copyright (C) 1993, 94 by the Trustees of the Johns Hopkins University *
 *  CircleMUD is based on DikuMUD, Copyright (C) 1990, 1991.               *
 **************************************************************************/

#include "conf.h"
#include "events/character_periodic.h"
#include "core/sysdep.h"
#include "core/structs.h"
#include "core/utils.h"
#include "combat/tactical_effects.h"
#include "core/comm.h"
#include "spells.h"
#include "core/handler.h"
#include "core/db.h"
#include "core/interpreter.h"
#include "core/constants.h"
#include "dgscript/dg_scripts.h"
#include "character/class.h"
#include "character/abilities.h"
#include "combat/fight.h"
#include "core/utils.h"
#include "events/mud_event.h"
#include "act/act.h" /* perform_wildshapes */
#include "events/actions.h"
#include "config/pet_vnums.h"
#include "core/mudlim.h"
#include "character/rewards.h"
#include "olc/oasis.h" // mob autoroller
#include "combat/assign_wpn_armor.h"
#include "domains_schools.h"
#include "character/feats.h"
#include "character/race.h"
#include "craft/alchemy.h"
#include "quest/missions.h"
#include "psionics.h"
#include "combat/combat_modes.h"
#include "character/evolutions.h"
#include "events/domain_event_runtime.h"
#include "events/domain_event_types.h"
#include "events/domain_event_world.h"
#include "combat/combat_state.h"
#include "wilderness/wilderness.h"
#include "character/perks.h"
#include "character/bardic_performance.h"
#include "core/perfmon.h"
#include "events/affected_owners.h"
#include "database/mysql.h"
#include "events/point_update_periodic.h"

// external

static uint64_t next_phenomenon_id = 1U;

static void publish_coordinate_phenomenon(struct char_data *source,
                                          enum domain_world_phenomenon_kind kind, int source_x,
                                          int source_y, int source_z, int visual_range,
                                          int audio_range, double intensity,
                                          const char *visual_description,
                                          const char *audio_description)
{
  struct domain_world_phenomenon phenomenon = {0};
  enum domain_event_status status;

  if (source == NULL || next_phenomenon_id == 0U)
    return;
  phenomenon.phenomenon_id = next_phenomenon_id++;
  phenomenon.source = domain_event_character_handle(source);
  phenomenon.source_room = domain_event_room_handle(IN_ROOM(source));
  phenomenon.kind = kind;
  phenomenon.source_faction = GET_FACTION(source);
  phenomenon.source_x = source_x;
  phenomenon.source_y = source_y;
  phenomenon.source_z = source_z;
  phenomenon.visual_range = visual_range;
  phenomenon.audio_range = audio_range;
  phenomenon.intensity = intensity;
  phenomenon.channels = (visual_description != NULL ? DOMAIN_WORLD_PHENOMENON_VISUAL : 0U) |
                        (audio_description != NULL ? DOMAIN_WORLD_PHENOMENON_AUDIBLE : 0U);
  phenomenon.propagation = DOMAIN_WORLD_PROPAGATE_COORDINATES;
  phenomenon.audio_frequency = DOMAIN_WORLD_AUDIO_LOW;
  phenomenon.visual_description = visual_description;
  phenomenon.audio_description = audio_description;
  status =
      DOMAIN_EVENT_PUBLISH(domain_event_runtime_bus(), DOMAIN_EVENT_WORLD_PHENOMENON, &phenomenon);
  if (status != DOMAIN_EVENT_OK)
    log("SYSERR: Unable to publish wilderness phenomenon: %s", domain_event_status_name(status));
}

static int paralyzing_touch_duration(void)
{
  return dice(1, 4) + 1;
}

static int cyclone_damage_percent(bool player_caster, int wind_speed)
{
  return player_caster && wind_speed <= 25 ? 50 : 100;
}

static bool is_fire_elemental_target(struct char_data *victim)
{
  if (victim == NULL)
    return FALSE;

  return (IS_ELEMENTAL(victim) && HAS_SUBRACE(victim, SUBRACE_FIRE)) ||
         GET_RACE(victim) == RACE_SMALL_FIRE_ELEMENTAL ||
         GET_RACE(victim) == RACE_MEDIUM_FIRE_ELEMENTAL ||
         GET_RACE(victim) == RACE_LARGE_FIRE_ELEMENTAL ||
         GET_RACE(victim) == RACE_HUGE_FIRE_ELEMENTAL ||
         GET_RACE(victim) == RACE_GARGANTUAN_FIRE_ELEMENTAL ||
         GET_RACE(victim) == RACE_COLOSSAL_FIRE_ELEMENTAL;
}

static int adjust_lich_touch_damage(struct char_data *victim, int damage)
{
  if (victim == NULL || damage <= 0)
    return MAX(0, damage);

  if (is_fire_elemental_target(victim))
    damage += damage / 4;
  if (AFF_FLAGGED(victim, AFF_CSHIELD))
    damage /= 2;
  if (AFF_FLAGGED(victim, AFF_FSHIELD))
    damage += 50;

  return MAX(0, damage);
}

static bool lava_burst_should_ignite(int damage_result, int hit_before, int hit_after,
                                     bool already_burning)
{
  return damage_result != -1 && hit_after < hit_before && !already_burning;
}

static bool is_necromancer_touch_ability(int spellnum)
{
  switch (spellnum)
  {
  case ABILITY_PARALYZING_TOUCH:
  case ABILITY_WEAKENING_TOUCH:
  case ABILITY_DEGENERATIVE_TOUCH:
  case ABILITY_DESTRUCTIVE_TOUCH:
  case ABILITY_DEATHLESS_TOUCH:
    return true;
  default:
    return false;
  }
}

static int resolve_affect_cast_level(struct char_data *ch, int spellnum, int supplied_level,
                                     int modified_level, int casttype)
{
  if (casttype != CAST_INNATE)
    return modified_level;
  if (is_necromancer_touch_ability(spellnum))
    return supplied_level;
  return GET_LEVEL(ch);
}

#ifdef LUMINARI_CUTEST
static int bard_crescendo_damage_applications;
static int bard_crescendo_save_applications;
static int last_savingthrow_challenge;

void test_reset_bard_crescendo_observations(void)
{
  bard_crescendo_damage_applications = 0;
  bard_crescendo_save_applications = 0;
}

int test_get_bard_crescendo_damage_applications(void)
{
  return bard_crescendo_damage_applications;
}

int test_get_bard_crescendo_save_applications(void)
{
  return bard_crescendo_save_applications;
}

void test_reset_savingthrow_observation(void)
{
  last_savingthrow_challenge = 0;
}

int test_get_last_savingthrow_challenge(void)
{
  return last_savingthrow_challenge;
}

int test_paralyzing_touch_duration(void)
{
  return paralyzing_touch_duration();
}

int test_cyclone_damage_percent(bool player_caster, int wind_speed)
{
  return cyclone_damage_percent(player_caster, wind_speed);
}

int test_adjust_lich_touch_damage(struct char_data *victim, int damage)
{
  return adjust_lich_touch_damage(victim, damage);
}

bool test_lava_burst_should_ignite(int damage_result, int hit_before, int hit_after,
                                   bool already_burning)
{
  return lava_burst_should_ignite(damage_result, hit_before, hit_after, already_burning);
}

int test_resolve_affect_cast_level(struct char_data *ch, int spellnum, int supplied_level,
                                   int modified_level, int casttype)
{
  return resolve_affect_cast_level(ch, spellnum, supplied_level, modified_level, casttype);
}
#endif

/* local file scope function prototypes */
static int mag_materials(struct char_data *ch, IDXTYPE item0, IDXTYPE item1, IDXTYPE item2,
                         int extract, int verbose);
static void perform_mag_groups(int level, struct char_data *ch, struct char_data *tch,
                               struct obj_data *obj, int spellnum, int savetype, int casttype);

/**
 * compute_spell_res() - Calculate a character's total spell resistance value
 *
 * This function computes the spell resistance (SR) value for a character.
 * Spell resistance is a special defensive ability that allows a character to
 * avoid the effects of spells and spell-like abilities. When a spell is cast
 * on a character with SR, the caster must make a caster level check (1d20 +
 * caster level) to overcome the SR value.
 *
 * @param ch       The caster attempting to overcome SR, OR the viewer for informational purposes
 *                 - In combat: The spellcaster trying to affect vict
 *                 - In stat/score commands: The person viewing the information (often same as vict)
 *                 - Currently only affects calculation for SPELL_HOLY_AURA (vs evil casters)
 * @param vict     The character whose spell resistance we're calculating
 * @param modifier Additional modifier to be added to the final SR value
 *
 * @return         The total spell resistance value (0-99)
 *
 * HOW SPELL RESISTANCE WORKS IN D&D/PATHFINDER:
 * - SR is expressed as a number (e.g., SR 25)
 * - To affect a creature with SR, caster rolls: 1d20 + caster level
 * - If the roll equals or exceeds the SR value, the spell works normally
 * - If the roll is less than SR, the spell has no effect on that creature
 * - SR does NOT affect all spells - some spells bypass SR entirely
 */
int compute_spell_res(struct char_data *ch, struct char_data *vict, int modifier)
{
  int resist = 0;

  /* Safety check: If there's no victim, there's no spell resistance to calculate */
  if (!vict)
    return 0;

  /* Start with the character's base spell resistance value
   * This could come from race, class features, or equipment */
  resist = GET_SPELL_RES(vict);

  /* NOTE: The 'ch' parameter serves dual purposes:
   * 1. In combat - represents the caster trying to overcome this SR
   * 2. In informational commands - represents the viewer (often staff or the character themselves)
   *
   * Currently, 'ch' only affects the calculation for SPELL_HOLY_AURA (grants SR vs evil casters).
   * When ch is NULL or when viewing for information only, Holy Aura won't provide its bonus.
   * This could be expanded for other conditional SR (e.g., SR vs specific classes/races) */

  /* === FEAT-BASED SPELL RESISTANCE === */

  /* Diamond Soul (Monk ability): Grants SR equal to 10 + monk level
   * This represents the monk's ki-enhanced spiritual defenses */
  if (HAS_FEAT(vict, FEAT_DIAMOND_SOUL))
    resist = MAX(resist, 10 + MONK_TYPE(vict));

  /* Drow Spell Resistance: Full drow get SR = 10 + character level
   * This is a racial ability of the drow (dark elves) */
  if (!IS_NPC(vict) && HAS_FEAT(vict, FEAT_DROW_SPELL_RESISTANCE))
    resist = MAX(resist, 10 + GET_LEVEL(vict));

  /* Half-Drow Spell Resistance: Weaker version that scales with level
   * - Levels 1-19:  SR = 5 + (level/2)
   * - Levels 20-29: SR = 10 + (level/2)
   * - Level 30+:    SR = 15 + (level/2) */
  if (HAS_FEAT(vict, FEAT_HALF_DROW_SPELL_RESISTANCE))
  {
    if (GET_LEVEL(vict) >= 30)
      resist = MAX(resist, 15 + GET_LEVEL(vict) / 2);
    else if (GET_LEVEL(vict) >= 20)
      resist = MAX(resist, 10 + GET_LEVEL(vict) / 2);
    else
      resist = MAX(resist, 5 + GET_LEVEL(vict) / 2);
  }

  /* === EVOLUTION-BASED SPELL RESISTANCE (Summoner Eidolon abilities) === */

  /* Basic Evolution Spell Resistance
   * If the eidolon also has celestial/fiendish appearance, it gets stronger SR */
  if (HAS_EVOLUTION(vict, EVOLUTION_SPELL_RESISTANCE))
  {
    if (HAS_EVOLUTION(vict, EVOLUTION_FIENDISH_APPEARANCE) ||
        HAS_EVOLUTION(vict, EVOLUTION_CELESTIAL_APPEARANCE))
      resist = MAX(resist, 15 + GET_LEVEL(vict)); /* Enhanced SR for outsider-type eidolons */
    else
      resist = MAX(resist, 10 + GET_LEVEL(vict)); /* Standard SR for basic eidolons */
  }

  /* Celestial/Fiendish Appearance grants additional SR based on eidolon level
   * Higher level eidolons (12+) get better base SR */
  if (HAS_EVOLUTION(vict, EVOLUTION_CELESTIAL_APPEARANCE) ||
      HAS_EVOLUTION(vict, EVOLUTION_FIENDISH_APPEARANCE))
  {
    if (GET_CALL_EIDOLON_LEVEL(vict) >= 12)
      resist = MAX(resist, 10 + GET_CALL_EIDOLON_LEVEL(vict));
    else
      resist = MAX(resist, 5 + GET_CALL_EIDOLON_LEVEL(vict));
  }

  /* === CREATURE TYPE SPELL RESISTANCE === */

  /* Liches are powerful undead with strong spell resistance */
  if (HAS_FEAT(vict, FEAT_LICH_SPELL_RESIST))
    resist = MAX(resist, 15 + GET_LEVEL(vict));

  /* Dragons naturally have spell resistance
   * Base dragon SR is a flat 25 (powerful but doesn't scale) */
  if (IS_DRAGON(vict))
    resist = MAX(resist, 25);

  /* Draconic heritage provides weaker scaling SR */
  if (HAS_FEAT(vict, FEAT_DRACONIC_RESISTANCE))
    resist = MAX(resist, 5 + GET_LEVEL(vict));

  /* Draconians (dragon-blooded humanoids) get moderate SR */
  if (HAS_FEAT(vict, FEAT_DRACONIAN_SPELL_RESISTANCE))
    resist = MAX(resist, 10 + GET_LEVEL(vict));

  /* Fae creatures (faeries, pixies) have natural magical resistance */
  if (HAS_FEAT(vict, FEAT_FAE_RESISTANCE))
    resist = MAX(resist, 15 + GET_LEVEL(vict));
  else if (IS_PIXIE(vict))
    resist = MAX(resist, 15); /* Base pixie SR doesn't scale */

  /* === FEAT AND ABILITY ENHANCEMENTS === */

  /* Improved Spell Resistance feat: Each rank gives +2 SR
   * This feat can be taken multiple times */
  if (!IS_NPC(vict) && HAS_FEAT(vict, FEAT_IMPROVED_SPELL_RESISTANCE))
    resist = MAX(resist, 2 * HAS_FEAT(vict, FEAT_IMPROVED_SPELL_RESISTANCE));

  /* Armor Mastery with shield: Defensive fighting style grants SR 25 */
  if (!IS_NPC(vict) && GET_EQ(vict, WEAR_SHIELD) && HAS_FEAT(vict, FEAT_ARMOR_MASTERY_2))
    resist = MAX(resist, 25);

  /* === SPELL AND EFFECT BONUSES === */

  /* Protect from Spells: Abjuration spell that adds flat +10 SR */
  if (affected_by_spell(vict, SPELL_PROTECT_FROM_SPELLS))
    resist += 10; /* Note: This ADDS rather than using MAX */

  /* Inner Fire: Psionic ability granting moderate SR */
  if (affected_by_spell(vict, SKILL_INNER_FIRE))
    resist = MAX(resist, 25);

  /* Holy Aura: Protects good creatures from evil casters
   * Only provides SR against evil-aligned spellcasters
   * NOTE: This is where the 'ch' parameter is used - to check if the caster is evil */
  if (affected_by_spell(vict, SPELL_HOLY_AURA) && ch && IS_EVIL(ch))
    resist = MAX(resist, 25);

  /* General spell resistance affect (could be from items or temporary effects) */
  if (IS_AFFECTED(vict, AFF_SPELL_RESISTANT))
    resist = MAX(resist, 12 + GET_LEVEL(vict));

  /* Apply any external modifier passed to the function
   * This allows spells or abilities to temporarily adjust SR */
  resist += modifier;

  /* Blackguard: Blasphemous Warding - bonus SR vs divine spells/good casters
   * Note: This function doesn't currently receive spellnum, so we check caster alignment */
  if (!IS_NPC(vict) && ch)
  {
    /* For now, apply bonus if caster is good-aligned or has divine casting classes */
    int warding_bonus = get_blackguard_blasphemous_warding_sr(vict, ch, -1);
    resist += warding_bonus;
  }

  /* Cap the result between 0 and 99
   * SR can never be negative, and 99 is the system maximum
   * (SR 99 means only natural 20s can penetrate it) */
  return MIN(99, MAX(0, resist));
}

// TRUE = reisted
// FALSE = Failed to resist
int mag_resistance(struct char_data *ch, struct char_data *vict, int modifier)
{
  if (HAS_FEAT(vict, FEAT_IRON_GOLEM_IMMUNITY) || HAS_FEAT(vict, FEAT_STONE_GOLEM_IMMUNITY) ||
      HAS_FEAT(vict, FEAT_WOOD_GOLEM_IMMUNITY))
    return TRUE;

  int challenge = d20(ch), resist = compute_spell_res(ch, vict, modifier);

  // should be modified - zusuk
  challenge += CASTER_LEVEL(ch);

  if (affected_by_spell(ch, AFFECT_PRESCIENCE))
  {
    challenge += 2;
  }
  if (affected_by_spell(ch, AFFECT_PRESCIENCE_DEBUFF))
  {
    challenge -= 2;
  }

  if (affected_by_spell(ch, SPELL_EFFECT_GRAND_DESTINY))
    challenge += 4;

  if (is_judgement_possible(ch, vict, INQ_JUDGEMENT_PIERCING))
    challenge += get_judgement_bonus(ch, INQ_JUDGEMENT_PIERCING);

  // insert challenge bonuses here (ch)
  if (!IS_NPC(ch) && HAS_FEAT(ch, FEAT_SPELL_PENETRATION))
    challenge += 2;
  if (!IS_NPC(ch) && HAS_FEAT(ch, FEAT_GREATER_SPELL_PENETRATION))
    challenge += 3;
  if (!IS_NPC(ch) && HAS_FEAT(ch, FEAT_EPIC_SPELL_PENETRATION))
    challenge += 4;
  challenge += get_spell_penetration_bonus(ch);
  /* Blackguard: Warding Malice - reduce caster's penetration vs blackguard */
  if (!IS_NPC(vict) && has_blackguard_warding_malice(vict) && ch)
  {
    challenge -= get_blackguard_warding_malice_penalty(vict, ch);
  }
  /* Psionicist: Psionic Disruptor I applies +1 manifester level vs PR for Telepathy powers */
  if (ch)
  {
    int current_spellnum = CASTING_SPELLNUM(ch);
    if (is_spellnum_psionic(current_spellnum) &&
        psionic_powers[current_spellnum].power_type == TELEPATHY)
    {
      challenge += get_psionic_telepathy_penetration_bonus(ch);
    }
  }

  /* Paladin Spell Penetration perk */
  if (!IS_NPC(ch) && has_paladin_spell_penetration(ch) && CLASS_LEVEL(ch, CLASS_PALADIN) > 0)
    challenge += 4;

  /* Inquisitor Spell Penetration perk: +1 per rank (max +3) */
  if (!IS_NPC(ch) && CLASS_LEVEL(ch, CLASS_INQUISITOR) > 0)
  {
    int inq_spell_pen = get_inquisitor_spell_penetration(ch);
    if (inq_spell_pen > 0)
      challenge += inq_spell_pen;

    /* Rank 3: Ignore first 5 points of spell resistance */
    if (has_inquisitor_spell_penetration_ignore(ch))
      resist -= 5;
  }

  if (!IS_NPC(ch) && CLASS_LEVEL(ch, CLASS_SPELLSWORD) > 0 && WEAPON_SPELL_PROC(ch) == TRUE)
  {
    challenge += HAS_REAL_FEAT(ch, FEAT_IMPROVED_CHANNELLING) * 2;
    challenge += HAS_REAL_FEAT(ch, FEAT_ADVANCED_CHANNELLING) * 2;
    challenge += HAS_REAL_FEAT(ch, FEAT_GREATER_CHANNELLING) * 2;
  }

  // success?
  if (resist > challenge)
  {
    send_combat_roll_info(vict, "\tW*(Resist:%d>Challenge:%d) You Resist!*\tn", resist, challenge);
    if (ch)
    {
      send_combat_roll_info(ch, "\tR*(Challenge:%d<Resist:%d) Resisted!*\tn", challenge, resist);
    }
    return TRUE;
  }
  // failed to resist the spell
  return FALSE;
}

/* Saving Throws, ch is challenger, vict is resistor, modifier applys to vict
     using modifier of MAX_GOLD as signal for calculating cap
 */
int compute_mag_saves(struct char_data *vict, int type, int modifier)
{
  int saves = 0;

  /* specific saves and related bonuses/penalties */
  switch (type)
  {
  case SAVING_FORT:
    saves += GET_CON_BONUS(vict);
    if (!IS_NPC(vict) && HAS_FEAT(vict, FEAT_GREAT_FORTITUDE))
      saves += 2;
    if (!IS_NPC(vict) && GET_SKILL(vict, SKILL_EPIC_FORTITUDE))
      saves += 3;
    if (HAS_REAL_FEAT(vict, FEAT_DEATHLESS_VIGOR))
      saves += 4;
    break;
  case SAVING_REFL:
    saves += GET_DEX_BONUS(vict);
    if (!IS_NPC(vict) && HAS_FEAT(vict, FEAT_LIGHTNING_REFLEXES))
      saves += 2;
    if (!IS_NPC(vict) && HAS_FEAT(vict, FEAT_GRACE))
      saves += 2;
    if (!IS_NPC(vict) && GET_SKILL(vict, SKILL_EPIC_REFLEXES))
      saves += 3;
    /* monk reflex save bonus from perks */
    if (MONK_TYPE(vict))
    {
      int monk_bonus = get_monk_reflex_save_bonus(vict);
      if (monk_bonus > 0)
        saves += monk_bonus;
    }
    /* bard swashbuckler reflex save bonus from perks */
    if (!IS_NPC(vict) && CLASS_LEVEL(vict, CLASS_BARD))
    {
      int bard_reflex_bonus = get_bard_fencers_footwork_reflex_bonus(vict);
      if (bard_reflex_bonus > 0)
        saves += bard_reflex_bonus;
      bard_reflex_bonus = get_bard_fencers_footwork_ii_reflex_bonus(vict);
      if (bard_reflex_bonus > 0)
        saves += bard_reflex_bonus;
    }
    break;

  case SAVING_WILL:
    saves += GET_WIS_BONUS(vict);
    if (!IS_NPC(vict) && HAS_FEAT(vict, FEAT_IRON_WILL))
      saves += 2;
    if (!IS_NPC(vict) && GET_SKILL(vict, SKILL_EPIC_WILL))
      saves += 3;
    break;
  default:
    break;
  }

  /* universal bonuses/penalties */
  if (!IS_NPC(vict) && HAS_FEAT(vict, FEAT_LUCK_OF_HEROES))
    saves += 1;
  if (!IS_NPC(vict) && HAS_FEAT(vict, FEAT_KENDER_LUCK))
    saves += 1;
  if (!IS_NPC(vict) && HAS_FEAT(vict, FEAT_LUCKY))
    saves += 1; /* halfling feat */
  if (!IS_NPC(vict) && HAS_FEAT(vict, FEAT_DIVINE_GRACE))
    saves += GET_CHA_BONUS(vict);
  if (!IS_NPC(vict) && HAS_FEAT(vict, FEAT_UNHOLY_RESILIENCE))
    saves += GET_CHA_BONUS(vict);
  if (!IS_NPC(vict) && GET_SKILL(vict, SKILL_LUCK_OF_HEROES))
    saves++;
  if (!IS_NPC(vict) && HAS_FEAT(vict, FEAT_GRACE))
    saves += GET_CHA_BONUS(vict);
  if (char_has_mud_event(vict, eSPELLBATTLE) && SPELLBATTLE(vict) > 0)
    saves += SPELLBATTLE(vict);
  if (HAS_FEAT(vict, FEAT_SAVES))
    saves += get_domain_power_level(vict) / 6;
  if (!IS_NPC(vict) && IS_DAYLIT(IN_ROOM(vict)) && HAS_FEAT(vict, FEAT_LIGHT_BLINDNESS))
    saves -= 1;
  if (!IS_NPC(vict) && HAS_FEAT(vict, FEAT_SHADOW_MASTER) && IS_SHADOW_CONDITIONS(vict))
    saves += 2;
  saves -= get_char_affect_modifier(vict, AFFECT_LEVEL_DRAIN, APPLY_SPECIAL);
  if (AFF_FLAGGED(vict, AFF_SHAKEN))
    saves -= 2;
  saves += get_shield_ally_bonus(vict);
  if (has_one_thought(vict))
    saves += 1;

  /* Paladin Divine Grace perk bonus */
  if (!IS_NPC(vict) && CLASS_LEVEL(vict, CLASS_PALADIN) > 0)
  {
    int divine_grace_bonus = get_paladin_divine_grace_bonus(vict);
    if (divine_grace_bonus > 0)
      saves += divine_grace_bonus;
  }

  /* determine base, add/minus bonus/penalty and return */
  if (IS_NPC(vict))
    saves += (GET_LEVEL(vict) / 3) + 1;
  else
    saves += saving_throws(vict, type);

  /* display mode (used in handler for stat caps) */
  if (modifier == MAX_GOLD)
  {
    ;
  }
  else
  {
    saves += GET_SAVE(vict, type);
    saves += modifier;
  }

  return MIN(99, saves);
}

// TRUE = resisted
// FALSE = Failed to resist
// modifier applies to victim, higher the better (for the victim)
int savingthrow(struct char_data *ch, struct char_data *vict, int type, int modifier, int casttype,
                int level, int school)
{
  return savingthrow_full(ch, vict, type, modifier, casttype, level, school, 0);
}

/* Returns true if the spell/power applies a negative modifier to a core ability score. */
static bool spell_has_ability_penalty(int spellnum)
{
  /* Cover all poison types in a single range check. */
  if (spellnum >= POISON_TYPE_START && spellnum <= POISON_TYPE_END)
    return TRUE;

  switch (spellnum)
  {
  case SPELL_POISON:
  case SPELL_ENFEEBLEMENT:
  case SPELL_RAY_OF_ENFEEBLEMENT:
  case SPELL_LICH_TOUCH:
  case PSIONIC_DECELERATION:
  case PSIONIC_DEMORALIZE:
  case MOB_ABILITY_CORRUPTION:
  case ABILITY_SCORE_DAMAGE:
    return TRUE;
  default:
    return FALSE;
  }
}

const char *save_names[NUM_SAVINGS] = {"Fort", "Refl", "Will", "Poison", "Death"};
/* TRUE = resisted
   FALSE = Failed to resist
     modifier applies to victim, higher the better (for the victim) */
int savingthrow_full(struct char_data *ch, struct char_data *vict, int type, int modifier,
                     int casttype, int level, int school, int spellnum)
{
  int challenge = SAVING_THROW_BASE_DC, diceroll = d20(vict), stat_bonus = 0, savethrow = 0;
  struct affected_type *af = NULL;

  /* Irresistible Magic perk - auto-fail saving throw for victim */
  if (ch && affected_by_spell(ch, AFFECT_WIZARD_IRRESISTIBLE_MAGIC))
  {
    send_to_char(ch, "\tMYour irresistible magic overwhelms all defenses!\tn\r\n");
    send_to_char(vict, "\tRYou are unable to resist the overwhelming arcane power!\tn\r\n");
    act("\tM$n's spell bypasses all resistances with unstoppable force!\tn", FALSE, ch, NULL, vict,
        TO_NOTVICT);

    /* Remove the irresistible magic affect after use */
    affect_from_char(ch, AFFECT_WIZARD_IRRESISTIBLE_MAGIC);

    return FALSE; /* Victim automatically fails the save */
  }

  /* Berserker Indomitable Will - auto-success on first mind-affecting save per rage */
  if (!IS_NPC(vict) && has_berserker_indomitable_will(vict) &&
      (type == SAVING_WILL || school == ENCHANTMENT) && affected_by_spell(vict, SKILL_RAGE))
  {
    /* Check if they haven't used their auto-success this rage */
    if (!affected_by_spell(vict, AFFECT_BERSERKER_INDOMITABLE_WILL))
    {
      struct affected_type iw_af;

      /* Mark that they've used their auto-success */
      new_affect(&iw_af);
      iw_af.spell = AFFECT_BERSERKER_INDOMITABLE_WILL;
      iw_af.duration = 9999; /* Will be removed when rage ends */
      affect_to_char(vict, &iw_af);

      send_to_char(
          vict,
          "\tYYour indomitable will allows you to completely resist the mental assault!\tn\r\n");
      if (ch)
        send_to_char(ch,
                     "\tR%s's indomitable will allows %s to completely resist your magic!\tn\r\n",
                     GET_NAME(vict), HMHR(vict));

      return TRUE; /* Automatically succeed */
    }
    else
    {
      /* Already used auto-success, give +4 bonus instead */
      savethrow += 4;
    }
  }

  if (has_teamwork_feat(vict, FEAT_DUCK_AND_COVER) && type == SAVING_REFL)
    diceroll = MAX(diceroll, d20(vict));

  savethrow += compute_mag_saves(vict, type, modifier) + diceroll;

  /* Inquisitor Legendary Resilience: +3 vs ability-penalty effects */
  if (!IS_NPC(vict) && has_inquisitor_legendary_resilience(vict) &&
      spell_has_ability_penalty(spellnum))
    savethrow += 3;

  /* Paladin Sacred Defender perk: Bulwark of Defense - +1 to all saves per rank when wielding shield */
  if (!IS_NPC(vict))
    savethrow += get_paladin_bulwark_saves_bonus(vict);

  /* Bard Spellsinger support applies only from an active grouped performer. */
  if (casttype == CAST_SPELL)
    savethrow += get_bard_protective_chorus_save_bonus(vict);
  savethrow += get_bard_aria_stasis_ally_saves_bonus(vict);
  savethrow += get_bard_banner_verse_save_bonus(vict);
  if (type == SAVING_FORT)
    savethrow += get_bard_anthem_fortitude_save_bonus(vict);

  if (type == SAVING_WILL && (school == ENCHANTMENT || is_spell_mind_affecting(spellnum)))
    savethrow += get_active_bardic_resonant_voice_bonus(vict);

  /* Paladin Sacred Defender perk: Aura of Protection - +2 to all saves for allies in aura */
  if (group_has_paladin_aura_of_protection(vict))
    savethrow += 2;

  if (ch && ARCANE_LEVEL(ch) > 0)
  {
    if (IS_GOOD(ch))
      savethrow += weather_info.moons.solinari_st;
    else if (IS_NEUTRAL(ch))
      savethrow += weather_info.moons.lunitari_st;
    else
      savethrow += weather_info.moons.nuitari_st;
  }

  if (ch && type == SAVING_REFL && (get_speed(vict, false) - 10) > get_speed(ch, false))
  {
    savethrow += 1;
  }

  /* Blackguard: Profane Fortitude and Fell Ward */
  if (!IS_NPC(vict))
  {
    savethrow += get_blackguard_profane_fortitude_bonus(vict, ch);

    if (has_blackguard_fell_ward(vict) && ch)
    {
      int caster_class = CLASS_UNDEFINED;
      if (!IS_NPC(ch))
        caster_class = GET_CASTING_CLASS(ch);
      else
        caster_class = GET_CLASS(ch);

      if (caster_class != CLASS_UNDEFINED && is_divine_spellcasting_class(caster_class))
        savethrow += 2;
    }
  }

  if (GET_POS(vict) == POS_DEAD)
    return (FALSE); /* Guess you failed, since you are DEAD. */

  /* compute DC of savingthrow here, note we already have base of 10 */
  switch (casttype)
  {
  case CAST_POTION:
  case CAST_WAND:
  case CAST_STAFF:
  case CAST_SCROLL:
  case CAST_INNATE:
  case CAST_WEAPON_SPELL:
    challenge += level;
    if (HAS_FEAT(vict, FEAT_SPELL_HARDINESS))
      savethrow += 2;
    if (HAS_FEAT(vict, FEAT_STRONG_SPELL_HARDINESS))
      savethrow += 4;
    break;
  case CAST_WEAPON_POISON:
    challenge += level;
    if (ch)
    {
      /* weapon poison is going to be the primary equilizer for rogue; so we have given it a nice boost */
      challenge += IS_ROGUE_TYPE(ch) / 5; /* bonus */
      challenge += GET_INT_BONUS(ch);     /* bonus */
    }
    break;
  case CAST_BOMB:
    if (ch)
    {
      challenge += CLASS_LEVEL(ch, CLASS_ALCHEMIST) / 2;
      stat_bonus = GET_INT_BONUS(ch);
      challenge += stat_bonus;
      challenge += get_alchemist_bomb_dc_bonus(ch);
    }
    break;
  case CAST_CRUELTY:
    if (ch)
    {
      challenge += (CLASS_LEVEL(ch, CLASS_BLACKGUARD) / 2);
      stat_bonus = GET_CHA_BONUS(ch);
      challenge += stat_bonus;
    }
    break;
  case CAST_DEVICE:
    challenge += level;
    if (ch)
      challenge += GET_INT_BONUS(ch);
    break;
  case CAST_SPELL:
  default:
    if (ch)
    {
      if (spell_info[spellnum].effective_level)
        challenge += level; /* this is a spell-like ability */
      else
        challenge += (DIVINE_LEVEL(ch) + MAGIC_LEVEL(ch)) / 2; /* caster level */

      stat_bonus = GET_WIS_BONUS(ch);
      if (GET_CHA_BONUS(ch) > stat_bonus)
        stat_bonus = GET_CHA_BONUS(ch);
      if (GET_INT_BONUS(ch) > stat_bonus)
        stat_bonus = GET_INT_BONUS(ch);

      challenge += stat_bonus;

      challenge += get_spell_dc_bonus(ch);

      /* Add domain focus bonus for domain spells */
      if (is_domain_spell_of_ch(ch, spellnum))
        challenge += get_cleric_domain_focus_bonus(ch);
    }
    break;
  }

  if (ch && casttype == CAST_WEAPON_SPELL && CLASS_LEVEL(ch, CLASS_SPELLSWORD) > 0)
  {
    challenge += HAS_REAL_FEAT(ch, FEAT_IMPROVED_CHANNELLING);
    challenge += HAS_REAL_FEAT(ch, FEAT_ADVANCED_CHANNELLING);
    challenge += HAS_REAL_FEAT(ch, FEAT_GREATER_CHANNELLING);
  }

  if (is_spellnum_psionic(spellnum))
  {
    if (ch && HAS_FEAT(ch, FEAT_EPIC_PSIONICS))
    {
      challenge += HAS_FEAT(ch, FEAT_EPIC_PSIONICS) *
                   (affected_by_spell(ch, PSIONIC_ABILITY_PSIONIC_FOCUS) ? 2 : 1);
    }
    /* Psionicist: Mind Spike I applies +1 DC to Telepathy powers */
    if (ch && psionic_powers[spellnum].power_type == TELEPATHY)
    {
      challenge += get_psionic_telepathy_dc_bonus(ch);
    }
  }

  if (ch && IS_UNDEAD(ch) && HAS_FEAT(vict, FEAT_ONE_OF_US))
    challenge += 4;

  if (ch && HAS_FEAT(ch, FEAT_FEY_BLOODLINE_ARCANA) && school == ENCHANTMENT)
    challenge += 2;

  if (ch && HAS_FEAT(ch, FEAT_SPELL_FOCUS) &&
      HAS_SCHOOL_FEAT(ch, feat_to_sfeat(FEAT_SPELL_FOCUS), school))
  {
    /*deubg*/
    // send_to_char(ch, "Bingo!\r\n");
    challenge += 2;
  }
  if (ch && HAS_FEAT(ch, FEAT_GREATER_SPELL_FOCUS) &&
      HAS_SCHOOL_FEAT(ch, feat_to_sfeat(FEAT_GREATER_SPELL_FOCUS), school))
  {
    /*deubg*/
    // send_to_char(ch, "Bingo 2!\r\n");
    challenge += 2;
  }
  if (ch && HAS_FEAT(ch, FEAT_EPIC_SPELL_FOCUS) &&
      HAS_SCHOOL_FEAT(ch, feat_to_sfeat(FEAT_EPIC_SPELL_FOCUS), school))
  {
    /*deubg*/
    // send_to_char(ch, "Bingo 2!\r\n");
    challenge += 3;
  }

  /* Controller perk tree - Spell Focus (Enchantment) and Greater Spell Focus */
  if (ch && school == ENCHANTMENT)
  {
    challenge += get_enchantment_spell_dc_bonus(ch);
    /* Master Enchanter adds +3 DC to enchantment spells */
    challenge += get_master_enchanter_dc_bonus(ch);
  }

  /* Inquisitor Spell Focus: Divination adds +1 per rank to divination spell DC */
  if (ch && school == DIVINATION)
  {
    challenge += get_inquisitor_divination_dc_bonus(ch);
  }

  /* Master Transmuter adds +3 DC to transmutation spells */
  if (ch && school == TRANSMUTATION)
  {
    challenge += get_master_transmuter_dc_bonus(ch);
  }

  /* Master Illusionist adds +3 DC to illusion spells */
  if (ch && school == ILLUSION)
  {
    challenge += get_master_illusionist_dc_bonus(ch);
  }

  /* Bard Spellsinger Tree - Enchanter's Guile applies to Enchantment and Illusion */
  if (ch && (school == ENCHANTMENT || school == ILLUSION))
  {
    challenge += get_bard_enchanters_guile_dc_bonus(ch);
  }

  /* Bard Spellsinger Tree - Spellsong Maestra adds +2 DC to bard spells while performing */
  if (ch && !IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_BARD && casttype == CAST_SPELL)
  {
    challenge += get_bard_spellsong_maestra_dc_bonus(ch);
  }

  /* Archmage of Control adds +5 DC to control spells (charm, confuse, daze, sleep) */
  /* These are typically enchantment school spells */
  if (ch && school == ENCHANTMENT)
  {
    challenge += get_archmage_control_dc_bonus(ch);
  }

  /* Spell Mastery adds +2 DC to all spells */
  if (ch)
  {
    challenge += get_spell_mastery_dc_bonus(ch);
  }

  if (ch && !IS_NPC(ch) && GET_SPECIALTY_SCHOOL(ch) == school)
  {
    /*deubg*/
    // send_to_char(ch, "Bingo 3!\r\n");
    challenge += 2;
  }
  if (ch && HAS_REAL_FEAT(ch, FEAT_SCHOOL_POWER) && GET_BLOODLINE_SUBTYPE(ch) == school)
  {
    challenge += 2;
  }

  if (IN_ROOM(vict) != NOWHERE && ROOM_AFFECTED(IN_ROOM(vict), RAFF_SACRED_SPACE) && IS_EVIL(vict))
    challenge += 1;

  if (ch && HAS_FEAT(ch, FEAT_WIZ_DEBUFF) && !rand_number(0, 2))
  {
    send_to_char(ch, "\tW*You flare with magical power!*\tn ");
    challenge += 20;
  }

  if (ch && spellnum >= WARLOCK_POWER_START && spellnum <= WARLOCK_POWER_END)
  {
    if (HAS_FEAT(ch, FEAT_IMPROVED_ELDRITCH_POWER))
      challenge++;
    if (HAS_FEAT(ch, FEAT_ADVANCED_ELDRITCH_POWER))
      challenge++;
    if (HAS_FEAT(ch, FEAT_GREATER_ELDRITCH_POWER))
      challenge++;
    if (HAS_FEAT(ch, FEAT_EPIC_ELDRITCH_POWER))
      challenge++;
    if (HAS_FEAT(ch, FEAT_ELDRITCH_MASTER))
      challenge++;
  }

  if (ch && affected_by_spell(ch, AFFECT_PRESCIENCE))
  {
    savethrow += 2;
  }
  if (affected_by_spell(vict, AFFECT_PRESCIENCE_DEBUFF))
  {
    savethrow -= 2;
  }


  if (ch)
  {
    challenge += GET_DC_BONUS(ch);
    GET_DC_BONUS(ch) = 0;
    challenge += GET_CRESCENDO_DC(ch);
#ifdef LUMINARI_CUTEST
    if (GET_CRESCENDO_DC(ch) != 0)
      bard_crescendo_save_applications++;
#endif
  }

  if (ch && AFF_FLAGGED(vict, AFF_PROTECT_GOOD) && IS_GOOD(ch))
    savethrow += 2;
  if (ch && AFF_FLAGGED(vict, AFF_PROTECT_EVIL) && IS_EVIL(ch))
    savethrow += 2;

  /* Blackguard: Profane Fortitude - save bonus vs good casters */
  if (!IS_NPC(vict))
  {
    int pf_bonus = get_blackguard_profane_fortitude_bonus(vict, ch);
    if (pf_bonus > 0)
    {
      savethrow += pf_bonus;
    }
  }

  /* Inquisitor: True Seeing - save bonus vs illusions */
  if (!IS_NPC(vict) && school == ILLUSION && has_inquisitor_true_seeing(vict))
  {
    savethrow += 4;
  }

  if (ch && casttype == CAST_WEAPON_POISON)
    savethrow += get_poison_save_mod(ch, vict);
  if (ch && is_poison_spell(spellnum))
    savethrow += get_poison_save_mod(ch, vict);
  if (ch && IS_FRIGHTENED(ch))
    savethrow -= 2;
  if (affected_by_aura_of_despair(vict))
    savethrow -= 2;
  if (AFF_FLAGGED(vict, AFF_SICKENED))
    savethrow -= 2;
  if (ch && IS_UNDEAD(ch) && affected_by_spell(vict, SPELL_VEIL_OF_POSITIVE_ENERGY))
    savethrow += 2;
  if (ch && (GET_HIT(ch) * 2) < GET_MAX_HIT(ch) && !IS_NPC(vict) &&
      HAS_FEAT(vict, FEAT_ASTRAL_MAJESTY))
    savethrow += 1;
  if (affected_by_spell(vict, SPELL_EFFECT_GRAND_DESTINY))
    savethrow += 4;

  // vampire bonuses / penalties for feeding
  if (ch)
    challenge += vampire_last_feeding_adjustment(ch);

  // vampire bonuses / penalties for feeding
  savethrow += vampire_last_feeding_adjustment(vict);

  if (has_teamwork_feat(vict, FEAT_PHALANX_FIGHTER))
  {
    if ((ch && IS_EVIL(vict) && !IS_EVIL(ch)) || (ch && !IS_EVIL(vict) && IS_EVIL(ch)))
      savethrow += has_teamwork_feat(vict, FEAT_PHALANX_FIGHTER);
  }

  if (has_teamwork_feat(vict, FEAT_SHAKE_IT_OFF))
    savethrow += MIN(4, has_teamwork_feat(vict, FEAT_SHAKE_IT_OFF));

  /* rrakkma (Sep 2026 racial innate): +2 per other grouped ally here with the feat */
  savethrow += 2 * racial_rrakkma_allies(vict);

  if (is_judgement_possible(vict, ch, INQ_JUDGEMENT_PURITY))
  {
    savethrow += get_judgement_bonus(vict, INQ_JUDGEMENT_PURITY);
    if (CLASS_LEVEL(vict, CLASS_INQUISITOR) >= 10)
    {
      switch (spellnum)
      {
      case SPELL_POISON:
      case SPELL_POISON_BREATHE:
      case WEAPON_POISON_BLACK_ADDER_VENOM:
      case SPELL_CONTAGION:
      case SPELL_CURSE:
        // bonus is doubled against poisons, curses and diseases at inquisitor level 10
        savethrow += get_judgement_bonus(vict, INQ_JUDGEMENT_PURITY);
        break;
      default:
        break;
      }
    }
  }

  if (school == ENCHANTMENT)
  {
    if (affected_by_aura_of_depravity(vict))
      savethrow -= 4;
    if (affected_by_aura_of_righteousness(vict))
      savethrow += 4;
  }

  /* Berserker Pain Tolerance - bonus vs poison, disease, and mind-affecting (enchantment) */
  if (!IS_NPC(vict) && has_berserker_pain_tolerance(vict))
  {
    /* Poison saves */
    if (type == SAVING_POISON || casttype == CAST_WEAPON_POISON || is_poison_spell(spellnum))
      savethrow += 4;

    /* Disease (contagion spell) */
    if (spellnum == SPELL_CONTAGION)
      savethrow += 4;

    /* Mind-affecting effects (enchantment school) */
    if (school == ENCHANTMENT)
      savethrow += 4;
  }

  if (type == SAVING_WILL && affected_by_spell(vict, PSIONIC_PSYCHIC_BODYGUARD))
  {
    for (af = vict->affected; af; af = af->next)
    {
      if (af->spell == PSIONIC_PSYCHIC_BODYGUARD && af->location == APPLY_SPECIAL)
      {
        af->modifier--;
        if (af->modifier <= 0)
        {
          affect_from_char(vict, PSIONIC_PSYCHIC_BODYGUARD);
          break;
        }
      }
    }
  }

  savethrow = MAX(1, savethrow);

#ifdef LUMINARI_CUTEST
  last_savingthrow_challenge = challenge;
#endif

  /* Inquisitor Legendary Resilience: 10% chance to auto-succeed, once per 5 minutes */
  if (!IS_NPC(vict) && has_inquisitor_legendary_resilience(vict) &&
      !char_has_mud_event(vict, eLEGENDARY_RESILIENCE_USED))
  {
    if (dice(1, 100) <= 10)
    {
      send_to_char(vict, "\tYYour legendary resilience allows you to automatically succeed on this "
                         "saving throw!\tn\r\n");
      if (ch && vict != ch)
      {
        send_to_char(ch,
                     "\tR%s's legendary resilience allows them to automatically succeed!\tn\r\n",
                     GET_NAME(vict));
      }
      attach_mud_event(new_mud_event(eLEGENDARY_RESILIENCE_USED, vict, NULL), (long)300 RL_SEC);
      return (TRUE);
    }
  }

  /* quick thinking (Sep 2026 racial innate): a failed will save may be rerolled once */
  if (diceroll != 20 && (savethrow < challenge || diceroll == 1) &&
      rand_number(1, 100) <= racial_quick_thinking_chance(vict, type))
  {
    int reroll = d20(vict);

    send_combat_roll_info(vict, "\tW*Quick Thinking, rerolling!*\tn ");
    savethrow += reroll - diceroll;
    diceroll = reroll;
  }

  if (diceroll != 1 && (savethrow >= challenge || diceroll == 20))
  {
    if (diceroll == 20)
    {
      send_combat_roll_info(vict, "\tW*Save Roll Twenty!\tn ");
      if (ch && vict && vict != ch)
      {
        send_combat_roll_info(ch, "\tR*Save Roll Twenty!\tn ");
      }
    }
    else
    {
      send_combat_roll_info(vict, "\tW*(%s:%d>=Challenge:%d) Saved!*\tn ", save_names[type],
                            savethrow, challenge);
      if (ch && vict && vict != ch)
      {
        send_combat_roll_info(ch, "\tR*(Challenge:%d<%s:%d) Opponent Saved!*\tn ", challenge,
                              save_names[type], savethrow);
      }
    }

    /* Blackguard's Reprisal: on successful save vs spell, mark next-attack bonus */
    if (!IS_NPC(vict))
      trigger_blackguard_reprisal_on_save(vict, casttype);

    /* Persistent Spell perk - target must succeed on TWO saves to resist */
    if (ch && is_persistent_spell_active(ch))
    {
      static bool in_persistent_save = FALSE;

      /* Prevent infinite recursion */
      if (!in_persistent_save)
      {
        in_persistent_save = TRUE;
        clear_persistent_spell_active(ch);

        send_to_char(ch, "\tM[Persistent Spell: Target must save again to resist!]\tn\r\n");
        send_to_char(vict, "\tY[You saved once, but the spell persists - save again!]\tn\r\n");

        /* Make the second save call - if they fail this one, spell affects them */
        int second_save =
            savingthrow_full(ch, vict, type, modifier, casttype, level, school, spellnum);

        in_persistent_save = FALSE;
        return second_save;
      }
    }

    if (HAS_FEAT(vict, FEAT_EATER_OF_MAGIC) && affected_by_spell(vict, SKILL_RAGE))
    {
      GET_HIT(vict) += 2 * CLASS_LEVEL(vict, CLASS_BERSERKER) + 10 + GET_STR_BONUS(vict) +
                       GET_DEX_BONUS(vict) + GET_CON_BONUS(vict);
      send_to_char(vict, "\tWResisting the spell restores some of your vitality!\tn\r\n");
    }

    /* Overwhelm perk - force a second save if victim passes first one */
    if (ch && type == SAVING_WILL && psionic_powers[spellnum].power_type == TELEPATHY &&
        has_overwhelm(ch) && !overwhelm_used_this_combat(ch))
    {
      static bool in_overwhelm_save = FALSE;

      /* Prevent infinite recursion */
      if (!in_overwhelm_save)
      {
        in_overwhelm_save = TRUE;

        send_to_char(ch, "\tY[Overwhelm: Target must save again!]\tn\r\n");
        send_to_char(
            vict,
            "\tR[Overwhelm: Your mind is hit with another psychic assault - save again!]\tn\r\n");

        /* Make the second save call - if they fail this one, spell affects them */
        int second_save =
            savingthrow_full(ch, vict, type, modifier, casttype, level, school, spellnum);

        if (!second_save)
        {
          /* Mark Overwhelm as used this combat */
          set_overwhelm_cooldown(ch);
        }

        in_overwhelm_save = FALSE;
        return second_save;
      }
    }

    /* Mental Backlash perk - chip damage even on successful save */
    if (ch && vict && vict != ch && is_spellnum_psionic(spellnum) &&
        psionic_powers[spellnum].power_type == TELEPATHY && has_psionic_mental_backlash(ch))
    {
      int backlash = get_psionic_mental_backlash_damage(ch, level);
      if (backlash > 0)
        damage(ch, vict, backlash, spellnum, DAM_MENTAL, FALSE);
    }

    return (TRUE);
  }

  /* failed! */
  if (diceroll == 1)
  {
    send_combat_roll_info(vict, "\tR*Save Roll One!\tn ");
    if (ch && vict && vict != ch)
    {
      send_combat_roll_info(ch, "\tW*Save Roll One!\tn ");
    }
  }
  else
  {
    send_combat_roll_info(vict, "\tR*(%s:%d<Challenge:%d) Failed Save!*\tn ", save_names[type],
                          savethrow, challenge);
    if (ch && vict && vict != ch)
    {
      send_combat_roll_info(ch, "\tW*(Challenge:%d>%s:%d) Opponent Failed Save!*\tn ", challenge,
                            save_names[type], savethrow);
    }
  }

  return (FALSE);
}

/* added this function to add special wear off handling -zusuk */
static bool spec_wear_off(struct char_data *ch, int skillnum)
{
  if (skillnum >= TOP_SKILL_DEFINE)
    return FALSE;
  if (skillnum <= 0)
    return FALSE;

  switch (skillnum)
  {
  case SPELL_ANIMAL_SHAPES:
    send_to_char(ch, "As the spell wears off you feel yourself "
                     "transform back to your normal form...\r\n");
    IS_MORPHED(ch) = 0;
    SUBRACE(ch) = 0;
    break;
  default:
    return FALSE;
  }

  /* Sucess! */
  return TRUE;
}

/* added this function to add wear off messages for skills -zusuk
   wondering why i didn't just add this to skillo() or whatnot? */
static bool alt_wear_off_msg(struct char_data *ch, int skillnum)
{
  if (skillnum <= SPELL_RESERVED_DBC)
    return FALSE;
  if (skillnum >= MAX_SKILLS)
    return FALSE;

  switch (skillnum)
  {
    /*special spells*/
  case SPELL_PRISMATIC_SPRAY:
    send_to_char(ch, "The effects from the prismatic spray fade away.\r\n");
    break;
  case SPELL_FAERIE_FIRE:
    send_to_char(ch, "The effects from faerie fire fade away.\r\n");
    break;
  case SPELL_WAIL_OF_THE_BANSHEE:
    send_to_char(ch, "The effects from Wail of the Banshee fade away.\r\n");
    break;
  case SPELL_THUNDERCLAP:
    send_to_char(ch, "The effects from the Thunderclap fade away.\r\n");
    break;

  /*skills */
  /* all fallthrough */
  case SKILL_DEAFENING_SONG:
  case SKILL_SONG_OF_FOCUSED_MIND:
  case SKILL_SONG_OF_FEAR:
  case SKILL_SONG_OF_ROOTING:
  case SKILL_SONG_OF_THE_MAGI:
  case SKILL_SONG_OF_FLIGHT:
  case SKILL_SONG_OF_HEROISM:
  case SKILL_ORATORY_OF_REJUVENATION:
  case SKILL_ACT_OF_FORGETFULNESS:
  case SKILL_SONG_OF_REVELATION:
  case SKILL_SONG_OF_DRAGONS:
  case SKILL_DANCE_OF_PROTECTION:
    /* we don't send a message here because it fades so often */
    // send_to_char(ch, "The effects from song fade away.\r\n");
    break;
  case ALC_DISC_AFFECT_PSYCHOKINETIC:
    send_to_char(ch, "The effects of the psychokinetic fade away.\r\n");
    break;
  case SKILL_MUTAGEN:
    send_to_char(ch, "The effects of the mutagen fade away.\r\n");
    break;
  case SKILL_SACRED_FLAMES:
    send_to_char(ch, "Your sacred flames fade away.\r\n");
    break;
  case SKILL_CHARGE:
    send_to_char(ch, "You complete your charge.\r\n");
    break;
  case SKILL_RAGE_FATIGUE:
    send_to_char(ch, "You recover from your fatigue.\r\n");
    break;
  case SKILL_BLOODLUST:
    send_to_char(ch, "The red haze of bloodlust lifts from your eyes.\r\n");
    break;
  case SKILL_FEINT:
    send_to_char(ch, "You are no longer off balance from the feint!\r\n");
    break;
  case SKILL_COME_AND_GET_ME:
    send_to_char(ch, "You no longer SMASH!\r\n");
    break;
  case SKILL_DEFENSIVE_STANCE:
    clear_defensive_stance(ch);
    break;
  case SKILL_RAGE:
    clear_rage(ch);
    break;
  case SKILL_SPELLBATTLE:
    send_to_char(ch, "Your spellbattle has faded...\r\n");
    SPELLBATTLE(ch) = 0;
    break;
  case SKILL_PERFORM:
    send_to_char(ch, "Your bard-song morale has faded...\r\n");
    SONG_AFF_VAL(ch) = 0;
    break;
  case SKILL_DESTRUCTIVE_AURA:
    send_to_char(ch, "Your destructive aura has faded...\r\n");
    break;
  case SKILL_AURA_OF_PROTECTION:
    send_to_char(ch, "Your protective aura has faded...\r\n");
    break;
  case SKILL_CRIP_STRIKE:
    send_to_char(ch, "You have recovered from the crippling strike...\r\n");
    break;
  case SKILL_CRIPPLING_CRITICAL:
    send_to_char(ch, "You have recovered from the crippling critical...\r\n");
    break;
  case SKILL_WILDSHAPE:
    send_to_char(ch, "You are unable to maintain your wildshape and "
                     "transform back to your normal form...\r\n");
    IS_MORPHED(ch) = 0;
    SUBRACE(ch) = 0;
    break;
  case SKILL_DIRT_KICK:
    send_to_char(ch, "Your vision clears.\r\n");
    break;
  default: /* nothing found! */
    return FALSE;
  }

  /* sucess! */
  return TRUE;
}

void rem_room_aff(struct raff_node *raff)
{
  struct raff_node *temp;
  struct raff_node *remaining;
  long affection;
  room_rnum room;
  int spell;

  room = raff->room;
  affection = raff->affection;
  spell = raff->spell;
  tactical_room_hazard_source_removed(raff);
  affected_room_owner_remove(raff);
  REMOVE_FROM_LIST(raff, raff_list, next)
  free(raff);

  /* Keep a shared room bit active until its last contributing spell expires. */
  for (remaining = raff_list; remaining; remaining = remaining->next)
    if (remaining->room == room && remaining->affection == affection)
      return;

  /* this room affection has expired */
  send_to_room(room, "%s", get_wearoff(spell));
  send_to_room(room, "\r\n");
  REMOVE_BIT(world[(int)room].room_affections, affection);
}

/* Dispatch wear-off side effects only after the affect traversal has released
 * every expiring node. Some handlers add or remove other affects. */
static void dispatch_affect_wearoff(struct char_data *ch, int spell)
{
  const char *wearoff;

  if (spell <= 0 || spell >= TOP_SPELL_DEFINE)
    return;

  /* Skill and special handlers can perform required cleanup in addition to
   * sending text. Run them before the generic generated wear-off message. */
  if (alt_wear_off_msg(ch, spell) || spec_wear_off(ch, spell))
  {
    ;
  }
  else if ((wearoff = get_wearoff(spell)) != NULL)
  {
    send_to_char(ch, "%s\r\n", wearoff);
  }
  else
  {
    send_to_char(ch, "Please send to staff: Missing wear-off message for: (%d)\r\n", spell);
  }
}

size_t affect_update_character_one(struct char_data *ch)
{
  struct affected_type *af, *next;
  int *wearoff_spells;
  size_t expired_count, wearoff_count, wearoff_index;
  size_t processed_affects = 0U;
  bool update_position_after_expiry;

  if (ch == NULL)
    return 0U;
  expired_count = 0U;
  for (af = ch->affected; af; af = af->next)
  {
    processed_affects++;
    if (af->duration == 0)
      expired_count++;
  }

  wearoff_spells = NULL;
  if (expired_count > 0U)
    CREATE(wearoff_spells, int, expired_count);
  wearoff_count = 0U;

  /* Expiring either end of an embodiment must remove its linked components
   * before individual removal loses the counterpart ID. Restart this read-only
   * scan after removal because self-cast links can remove later list entries. */
  for (af = ch->affected; af; af = next)
  {
    next = af->next;
    if (af->duration == 0 && rol_elemental_embodiment_affect_is_transient(af->spell))
    {
      if (wearoff_count < expired_count)
        wearoff_spells[wearoff_count++] = af->spell;
      remove_rol_elemental_embodiment_affect(ch, af->spell);
      next = ch->affected;
    }
  }

  for (af = ch->affected; af; af = next)
  {
    next = af->next;
    if (tactical_bleeding_affect(af))
      continue;
    if (af->duration >= 1)
      af->duration--;
    else if (af->duration <= -1)
      ;
    else
    {
      update_position_after_expiry = FALSE;
      if (af->spell == SPELL_DEATH_PACT)
        update_position_after_expiry = TRUE;

      if (af->spell > 0 && af->spell < TOP_SPELL_DEFINE && wearoff_count < expired_count &&
          (!af->next || af->next->spell != af->spell || af->next->duration > 0))
        wearoff_spells[wearoff_count++] = af->spell;

      affect_remove(ch, af);
      if (update_position_after_expiry)
        update_pos(ch);
    }
  }

  for (wearoff_index = 0U; wearoff_index < wearoff_count; wearoff_index++)
    dispatch_affect_wearoff(ch, wearoff_spells[wearoff_index]);
  free(wearoff_spells);
  return processed_affects;
}

static size_t update_room_lifetimes(struct room_data *room, uint64_t round, bool elapsed)
{
  struct raff_node *raff;
  struct raff_node *next;
  uint64_t rounds;
  size_t processed = 0U;

  if (room == NULL)
    return 0U;
  for (raff = room->affected_head; raff != NULL; raff = next)
  {
    next = raff->room_next;
    processed++;
    rounds = 1U;
    if (elapsed)
    {
      rounds = raff->lifetime_initialized && round > raff->lifetime_round
                   ? round - raff->lifetime_round
                   : 0U;
      raff->lifetime_round = u64_max(raff->lifetime_round, round);
      raff->lifetime_initialized = true;
    }
    if (raff->timer <= 0 || rounds >= (uint64_t)raff->timer)
      rem_room_aff(raff);
    else
      raff->timer -= (int)rounds;
  }
  return processed;
}

size_t affect_update_room_until(struct room_data *room, uint64_t round)
{
  return update_room_lifetimes(room, round, true);
}

size_t affect_update_room_one(struct room_data *room)
{
  return update_room_lifetimes(room, 0U, false);
}

/* Legacy rollback path: expire every affected owner on the round heartbeat. */

/* Checks for up to 3 vnums (spell reagents) in the player's inventory. If
 * multiple vnums are passed in, the function ANDs the items together as
 * requirements (ie. if one or more are missing, the spell will not fail).
 * @param ch The caster of the spell.
 * @param item0 The first required item of the spell, NOTHING if not required.
 * @param item1 The second required item of the spell, NOTHING if not required.
 * @param item2 The third required item of the spell, NOTHING if not required.
 * @param extract TRUE if mag_materials should consume (destroy) the items in
 * the players inventory, FALSE if not. Items will only be removed on a
 * successful cast.
 * @param verbose TRUE to provide some generic failure or success messages,
 * FALSE to send no in game messages from this function.
 * @retval int TRUE if ch has all materials to cast the spell, FALSE if not.
 */
static int mag_materials(struct char_data *ch, IDXTYPE item0, IDXTYPE item1, IDXTYPE item2,
                         int extract, int verbose)
{
  /* Begin Local variable definitions. */
  /*------------------------------------------------------------------------*/
  /* Used for object searches. */
  struct obj_data *tobj = NULL;
  /* Points to found reagents. */
  struct obj_data *obj0 = NULL, *obj1 = NULL, *obj2 = NULL;
  /*------------------------------------------------------------------------*/
  /* End Local variable definitions. */

  /* Begin success checks. Checks must pass to signal a success. */
  /*------------------------------------------------------------------------*/
  /* Check for the objects in the players inventory. */
  for (tobj = ch->carrying; tobj; tobj = tobj->next_content)
  {
    if ((item0 != NOTHING) && (GET_OBJ_VNUM(tobj) == item0))
    {
      obj0 = tobj;
      item0 = NOTHING;
    }
    else if ((item1 != NOTHING) && (GET_OBJ_VNUM(tobj) == item1))
    {
      obj1 = tobj;
      item1 = NOTHING;
    }
    else if ((item2 != NOTHING) && (GET_OBJ_VNUM(tobj) == item2))
    {
      obj2 = tobj;
      item2 = NOTHING;
    }
  }

  /* If we needed items, but didn't find all of them, then the spell is a
   * failure. */
  if ((item0 != NOTHING) || (item1 != NOTHING) || (item2 != NOTHING))
  {
    /* Generic spell failure messages. */
    if (verbose)
    {
      switch (rand_number(0, 2))
      {
      case 0:
        send_to_char(ch, "A wart sprouts on your nose.\r\n");
        break;
      case 1:
        send_to_char(ch, "Your hair falls out in clumps.\r\n");
        break;
      case 2:
        send_to_char(ch, "A huge corn develops on your big toe.\r\n");
        break;
      default:
        break;
      }
    }
    /* Return fales, the material check has failed. */
    return (FALSE);
  }
  /*------------------------------------------------------------------------*/
  /* End success checks. */

  /* From here on, ch has all required materials in their inventory and the
   * material check will return a success. */

  /* Begin Material Processing. */
  /*------------------------------------------------------------------------*/
  /* Extract (destroy) the materials, if so called for. */
  if (extract)
  {
    if (obj0 != NULL)
      extract_obj(obj0);
    if (obj1 != NULL)
      extract_obj(obj1);
    if (obj2 != NULL)
      extract_obj(obj2);
    /* Generic success messages that signals extracted objects. */
    if (verbose)
    {
      send_to_char(ch, "A puff of smoke rises from your pack.\r\n");
      act("A puff of smoke rises from $n's pack.", TRUE, ch, NULL, NULL, TO_ROOM);
    }
  }

  /* Don't extract the objects, but signal materials successfully found. */
  if (!extract && verbose)
  {
    send_to_char(ch, "Your pack rumbles.\r\n");
    act("Something rumbles in $n's pack.", TRUE, ch, NULL, NULL, TO_ROOM);
  }
  /*------------------------------------------------------------------------*/
  /* End Material Processing. */

  /* Signal to calling function that the materials were successfully found
   * and processed. */
  return (TRUE);
}

void mag_loops(int level, struct char_data *ch, struct char_data *victim, struct obj_data *wpn,
               int spellnum, int metamagic, int savetype, int casttype)

{
  int i = 0;
  int num_times = 0;
  bool dam = false, affect = false, points = false, needs_touch = false;

  switch (spellnum)
  {
  case SPELL_BLINDING_RAY:
    num_times = 1 + MIN(3, (level - 3) / 4);
    dam = true;
    affect = true;
    needs_touch = true;
    break;
  case SPELL_MAGIC_MISSILE:
    num_times = MAX(1, MIN(5, (level + 1) / 2));
    dam = true;
    break;
  case SPELL_LESSER_MISSILE_STORM:
    num_times = MIN(10, level);
    dam = true;
    break;
  case SPELL_MISSILE_STORM:
    num_times = MIN(20, level);
    dam = true;
    break;
  case SPELL_SCORCHING_RAY:
    num_times = MIN(3, 1 + ((level - 3) / 4));
    dam = true;
    break;
  case SPELL_FLAME_ARROW:
    num_times = (level - 2) / 3;
    dam = true;
    break;
  case SPELL_MINUTE_METEORS:
    num_times = MAX(1, MIN(5, level / 5));
    dam = true;
    break;
  case SPELL_SHADOW_BOLT:
    num_times = MAX(1, MIN(5, level / 3));
    dam = true;
    break;
    /*   case SPELL_MAGIC_STONE:
        num_times = MIN(5, (level + 1) / 2);
        dam = true;
        break; */
  default:
    break;
  }

  for (i = 0; i < num_times; i++)
  {
    if (needs_touch)
      if (attack_roll(ch, victim, ATTACK_TYPE_RANGED, TRUE, 1) < 0) // missed ranged attack roll
        continue;
    if (dam)
      mag_damage(level, ch, victim, wpn, spellnum, metamagic, savetype, casttype);
    if (affect)
      mag_affects(level, ch, victim, wpn, spellnum, savetype, casttype, metamagic);
    if (points)
      mag_points(level, ch, victim, wpn, spellnum, savetype, casttype);
  }
}

// save = -1  ->  you get no save
// default    ->  magic resistance
// returns damage, -1 if dead

static int mag_damage_scaled(int level, struct char_data *ch, struct char_data *victim,
                             struct obj_data *wpn __attribute__((unused)), int spellnum,
                             int metamagic, int savetype, int casttype, int damage_percent)
{
  int dam = 0, element = 0, num_dice = 0, save = savetype, size_dice = 0, min_dice_roll = 0,
      bonus = 0, mag_resist = TRUE, spell_school = NOSCHOOL, save_negates = FALSE,
      mag_resist_bonus = 0, dc_mod = 0, crescendo_sonic_dam = 0, result, hit_before = 0;
  bool apply_crescendo;
  char desc[200];
  struct domain_entity_handle caster_handle, victim_handle;
  room_rnum caster_room, victim_room;

  if (victim == NULL || ch == NULL)
    return (0);

  if (ARCANE_LEVEL(ch) > 0)
  {
    if (IS_GOOD(ch))
      level += weather_info.moons.solinari_lv;
    else if (IS_NEUTRAL(ch))
      level += weather_info.moons.lunitari_lv;
    else
      level += weather_info.moons.nuitari_lv;
  }

  spell_school = spell_info[spellnum].schoolOfMagic;

  if (spellnum >= WARLOCK_POWER_START && spellnum <= WARLOCK_POWER_END &&
      HAS_REAL_FEAT(ch, FEAT_ELDRITCH_MASTER))
    min_dice_roll = 3;

  /* level should be determined in call_magic() */

  /* need to include:
   * 1)  save = SAVING_x   -1 means no saving throw
   * 2)  mag_resist = TRUE/FALSE (TRUE - default, resistable or FALSE - not)
   * 3)  element = DAM_x
   */
  switch (spellnum)
  {
    /*******************************************\
      || ------------ SPECIAL SPELLS ----------- ||
      \*******************************************/

    /*******************************************\
      || ------------ POISONS ----------- ||
      \*******************************************/

  case SPELL_POISON:
    save = SAVING_FORT;
    if (casttype != CAST_INNATE)
      mag_resist = TRUE;
    element = DAM_POISON;
    num_dice = 1;
    size_dice = 8;
    bonus = 0;
    break;

  case WEAPON_POISON_BLACK_ADDER_VENOM:
    if (!can_poison(victim))
      return 0;
    save = SAVING_FORT;
    element = DAM_POISON;
    num_dice = 3;
    size_dice = 4;
    bonus = 0;
    break;

  case POISON_TYPE_SCORPION_WEAK:
  case POISON_TYPE_SNAKE_WEAK:
  case POISON_TYPE_SPIDER_WEAK:
  case POISON_TYPE_CENTIPEDE_WEAK:
  case POISON_TYPE_WASP_WEAK:
  case POISON_TYPE_FUNGAL_WEAK:
  case POISON_TYPE_COCKATRICE:
  case POISON_TYPE_KAPAK:
    if (!can_poison(victim))
      return 0;
    save = SAVING_FORT;
    element = DAM_POISON;
    num_dice = 1;
    size_dice = 6;
    bonus = 0;
    break;

  case POISON_TYPE_SCORPION_NORMAL:
  case POISON_TYPE_SNAKE_NORMAL:
  case POISON_TYPE_SPIDER_NORMAL:
  case POISON_TYPE_CENTIPEDE_NORMAL:
  case POISON_TYPE_WASP_NORMAL:
  case POISON_TYPE_FUNGAL_NORMAL:
  case POISON_TYPE_WYVERN:
    if (!can_poison(victim))
      return 0;
    save = SAVING_FORT;
    element = DAM_POISON;
    num_dice = 2;
    size_dice = 6;
    bonus = 0;
    break;

  case POISON_TYPE_SCORPION_STRONG:
  case POISON_TYPE_SNAKE_STRONG:
  case POISON_TYPE_SPIDER_STRONG:
  case POISON_TYPE_CENTIPEDE_STRONG:
  case POISON_TYPE_WASP_STRONG:
  case POISON_TYPE_FUNGAL_STRONG:
  case POISON_TYPE_PURPLE_WORM:
    if (!can_poison(victim))
      return 0;
    save = SAVING_FORT;
    element = DAM_POISON;
    num_dice = 3;
    size_dice = 6;
    bonus = 0;
    break;

  case MOB_ABILITY_CORRUPTION:
    save = SAVING_FORT;
    element = DAM_NEGATIVE;
    num_dice = 1;
    size_dice = 6;
    bonus = 0;
    break;

    /*******************************************\
      || ------ UNASSIGNED DAMAGE SPELLS ------ ||
      \*******************************************/

  case SPELL_SANDBLAST:
    save = SAVING_REFL;
    element = DAM_EARTH;
    num_dice = MIN(15, MAX(1, level));
    size_dice = 8;
    bonus = level / 2;
    break;

  case SPELL_FELL_FROST:
    save = SAVING_FORT;
    element = DAM_COLD;
    num_dice = MIN(20, MAX(1, level));
    size_dice = 8;
    bonus = level / 2;
    break;

  case SPELL_NERVE_DANCE:
    if (!IS_LIVING(victim) || IS_ELEMENTAL(victim) || IS_INCORPOREAL(victim))
    {
      act("$N has no vulnerable nerves for your spell to torment.", FALSE, ch, NULL, victim,
          TO_CHAR);
      return 0;
    }
    save = SAVING_FORT;
    element = DAM_NEGATIVE;
    num_dice = MIN(15, MAX(1, level));
    size_dice = 8;
    bonus = level / 2;
    break;

  case SPELL_SPECTRAL_HAND:
    save = SAVING_FORT;
    element = DAM_NEGATIVE;
    num_dice = MIN(12, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_RAIN_OF_BLOOD:
    save = SAVING_REFL;
    element = DAM_UNHOLY;
    num_dice = MIN(18, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_ROT:
    if (!IS_LIVING(victim) || IS_INCORPOREAL(victim))
      return 0;
    save = SAVING_FORT;
    element = DAM_NEGATIVE;
    num_dice = MIN(15, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_ICE_TOMB:
    save = SAVING_FORT;
    element = DAM_COLD;
    num_dice = MIN(20, MAX(1, level));
    size_dice = 8;
    bonus = level / 2;
    break;

  case SPELL_CONSTRICTION:
    save = SAVING_FORT;
    element = DAM_FORCE;
    num_dice = MIN(15, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_SANDSTORM:
    save = SAVING_REFL;
    element = DAM_EARTH;
    num_dice = MIN(18, MAX(1, level));
    size_dice = 8;
    bonus = level / 2;
    break;

  case SPELL_BLACKLIGHT_BURST:
    save = SAVING_WILL;
    element = DAM_UNHOLY;
    num_dice = MIN(12, MAX(1, level));
    if (IS_UNDEAD(victim))
      num_dice = MAX(1, num_dice / 2);
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_MINUTE_METEORS:
    save = SAVING_REFL;
    element = DAM_FIRE;
    num_dice = 1;
    size_dice = 6;
    bonus = 2;
    break;

  case SPELL_THUNDER_LANCE:
    save = SAVING_REFL;
    element = DAM_ELECTRIC;
    num_dice = MIN(15, MAX(1, level));
    size_dice = 8;
    bonus = level / 2;
    break;

  case SPELL_SHADOW_BOLT:
    save = SAVING_WILL;
    element = DAM_ILLUSION;
    num_dice = 1;
    size_dice = 6;
    bonus = 2;
    break;

  case SPELL_SHADOW_BURST:
    save = SAVING_WILL;
    element = DAM_ILLUSION;
    num_dice = MIN(12, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_SHADOW_MAGIC:
    save = SAVING_WILL;
    element = DAM_ILLUSION;
    num_dice = MIN(10, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_PHANTASMAL_BLADES:
    save = SAVING_WILL;
    element = DAM_SLASHING;
    num_dice = MIN(16, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_NEEDLE_SWARM:
    save = SAVING_REFL;
    element = DAM_PUNCTURE;
    num_dice = MIN(12, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_SNAPPING_TEETH:
    save = SAVING_REFL;
    element = DAM_SLASHING;
    num_dice = MIN(12, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_BELTYNS_BURNING_BLOOD:
    if (!can_bleed(victim) || GET_HIT(victim) >= GET_MAX_HIT(victim))
    {
      act("$N has no open wounds through which your spell can ignite living blood.", FALSE, ch,
          NULL, victim, TO_CHAR);
      return 0;
    }
    save = SAVING_FORT;
    element = DAM_FIRE;
    num_dice = MIN(15, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_EARTHBLOOD:
    if (!can_bleed(victim) || IS_INCORPOREAL(victim))
    {
      act("$N's body cannot be transmuted into elemental earth.", FALSE, ch, NULL, victim, TO_CHAR);
      return 0;
    }
    save = SAVING_FORT;
    element = DAM_EARTH;
    num_dice = MIN(18, MAX(1, level));
    size_dice = 8;
    bonus = level / 2;
    break;

  case SPELL_SOUL_TEMPEST:
    save = SAVING_WILL;
    element = DAM_FORCE;
    num_dice = MIN(18, MAX(1, level));
    size_dice = 8;
    bonus = level / 2;
    break;

  case SPELL_CYCLONE:
    save = SAVING_REFL;
    element = DAM_AIR;
    num_dice = MIN(40, MAX(1, level));
    size_dice = 12;
    bonus = 0;
    break;

  case SPELL_LICH_TOUCH:
    /* The source save gates the debuffs, not the initial touch damage. */
    save = -1;
    element = DAM_UNHOLY;
    num_dice = MIN(50, MAX(1, level));
    size_dice = 16;
    bonus = 0;
    break;

  case SPELL_LAVA_BURST:
    save = SAVING_REFL;
    element = DAM_FIRE;
    num_dice = MIN(45, MAX(1, level));
    size_dice = 13;
    bonus = 0;
    break;

  case SPELL_TAZRIKS_FRENZIED_HOUND:
    /* The source hound's bite has neither a save nor a magic-resistance check. */
    save = -1;
    mag_resist = FALSE;
    element = DAM_PUNCTURE;
    num_dice = MIN(40, MAX(1, level));
    size_dice = 12;
    bonus = 0;
    break;

  case SPELL_DUST_DEVIL:
    save = SAVING_REFL;
    element = DAM_AIR;
    num_dice = MIN(10, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_SUFFOCATE:
    save = SAVING_FORT;
    element = DAM_AIR;
    num_dice = MIN(15, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_BLACKTHORNS:
    save = SAVING_REFL;
    element = DAM_PUNCTURE;
    num_dice = MIN(10, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_SHADECHILL:
    save = SAVING_WILL;
    element = DAM_COLD;
    num_dice = MIN(16, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_AIR_BLAST:
    save = SAVING_REFL;
    element = DAM_AIR;
    num_dice = MIN(8, MAX(1, level));
    size_dice = 6;
    bonus = level / 2;
    break;

  case SPELL_POLTERGEIST:
    save = SAVING_REFL;
    element = DAM_FORCE;
    num_dice = MIN(4, MAX(1, level));
    size_dice = 6;
    bonus = level / 4;
    break;

    /*******************************************\
      || ------------ WARLOCK POWERS ----------- ||
      \*******************************************/
  case WARLOCK_ELDRITCH_DOOM:
  case WARLOCK_ELDRITCH_CHAIN:
  case WARLOCK_ELDRITCH_BLAST:
  case WARLOCK_ELDRITCH_CONE:
  case WARLOCK_ELDRITCH_SPEAR:
  case WARLOCK_CRITICAL_ELDRITCH_BLAST:
    save = -1; // by default there's no save
    mag_resist = TRUE;
    if ((HAS_REAL_FEAT(ch, FEAT_ELDRITCH_BLAST) + HAS_REAL_FEAT(ch, FEAT_EPIC_ELDRITCH_BLAST)) >=
        10)
      mag_resist =
          FALSE; // Unmodified Eldritch Blasts of +10d6 damage or more skip Spell Resistance.
    element = DAM_FORCE;
    size_dice = 6;
    num_dice = HAS_FEAT(ch, FEAT_ELDRITCH_BLAST) + HAS_FEAT(ch, FEAT_EPIC_ELDRITCH_BLAST);
    if (GET_ELDRITCH_ESSENCE(ch) == WARLOCK_HELLRIME_BLAST)
      element = DAM_COLD;
    else if (GET_ELDRITCH_ESSENCE(ch) == WARLOCK_UTTERDARK_BLAST)
      element = DAM_NEGATIVE;
    else if (GET_ELDRITCH_ESSENCE(ch) == WARLOCK_BRIMSTONE_BLAST)
      element = DAM_FIRE;
    if (GET_ELDRITCH_SHAPE(ch) == WARLOCK_ELDRITCH_CONE)
      size_dice = 8;
    break;

  case WARLOCK_TENACIOUS_PLAGUE:
    act("$n is tore into by swarms of insects.", TRUE, victim, 0, ch, TO_ROOM);
    act("Swarms of insects bite and bore into your skin.", FALSE, victim, 0, ch, TO_CHAR);
    element = DAM_ENERGY;
    size_dice = 6;
    num_dice = (level / 3) * 2;
    bonus = GET_CHA_BONUS(ch);
    mag_affects(level, ch, victim, NULL, spellnum, SAVING_WILL, CAST_INNATE, metamagic);
    break;

  case WARLOCK_RETRIBUTIVE_INVISIBILITY:
    mag_resist = TRUE;
    element = DAM_SOUND;
    size_dice = 6;
    num_dice = 4;
    if (!savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, NOSCHOOL))
    {
      change_position(victim, POS_SITTING);
      act("You have been knocked down!", FALSE, victim, 0, ch, TO_CHAR);
      act("$n is knocked down!", TRUE, victim, 0, ch, TO_ROOM);
      if (!OUTDOORS(victim))
      {
        act("You have been slammed hard against the wall!", FALSE, victim, 0, ch, TO_CHAR);
        act("$n is slammed hard against the wall!", TRUE, victim, 0, ch, TO_ROOM);
        damage(ch, victim, min_dice(num_dice, size_dice, min_dice_roll) + bonus, spellnum,
               DAM_FORCE, FALSE);
      }
    }
    break;

    /*******************************************\
      || ------------ PSIONIC POWERS ----------- ||
      \*******************************************/

  case PSIONIC_CRYSTAL_SHARD: /* 1st circle */
    if (!attack_roll(ch, victim, ATTACK_TYPE_PSIONICS, TRUE, 0))
    {
      act("A crystal shard fired by $n at $N goes wide.", FALSE, ch, 0, victim, TO_NOTVICT);
      act("A crystal shard fired by $n at YOU goes wide.", FALSE, ch, 0, victim, TO_VICT);
      act("A crystal shard you fired at $N goes wide.", FALSE, ch, 0, victim, TO_CHAR);
      return 0;
    }

    save = -1; // no save
    mag_resist = FALSE;
    element = DAM_PUNCTURE;
    num_dice = 1 + GET_AUGMENT_PSP(ch);
    num_dice += get_kinetic_edge_bonus(ch);
    num_dice += get_kinetic_edge_ii_bonus(ch);
    num_dice += get_kinetic_edge_iii_bonus(ch);
    size_dice = 6;
    bonus = 0;

    break;

  case PSIONIC_MIND_THRUST: /* 1st circle */

    if (is_immune_mind_affecting(ch, victim, TRUE))
      return 0;
    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_MENTAL;
    num_dice = 1 + GET_AUGMENT_PSP(ch);
    size_dice = 10;
    bonus = 0;
    save_negates = TRUE;
    break;

  case PSIONIC_IMPALE_MIND: // Epic

    if (is_immune_mind_affecting(ch, victim, TRUE))
      return 0;
    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_MENTAL;
    num_dice = 40 + GET_AUGMENT_PSP(ch);
    size_dice = 10;
    bonus = 0;
    save_negates = TRUE;
    break;

  case PSIONIC_PSYCHOKINETIC_THRASHING: // Epic
    save = -1;
    mag_resist = TRUE;
    element = DAM_FORCE;
    num_dice = 30 + (GET_AUGMENT_PSP(ch) / 2);
    size_dice = 6;
    bonus = 0;
    break;

  case PSIONIC_RAZOR_STORM: // Epic
    save = -1;              // no save
    mag_resist = FALSE;
    element = DAM_SLICE;
    num_dice = 20 + GET_AUGMENT_PSP(ch);
    size_dice = 4;
    bonus = 0;
    break;

  case PSIONIC_ENERGY_RAY: /* 1st circle */
  {
    int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
    if (energy_type == DAM_ELECTRIC || energy_type == DAM_SOUND)
      GET_TEMP_ATTACK_ROLL_BONUS(ch) = 4;
  }
    if (!attack_roll(ch, victim, ATTACK_TYPE_PSIONICS, TRUE, 0))
    {
      int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
      snprintf(desc, sizeof(desc), "$n fires a ray of %s at $N, but it goes wide.",
               damtypes[energy_type]);
      act(desc, FALSE, ch, 0, victim, TO_NOTVICT);
      snprintf(desc, sizeof(desc), "You fire a ray of %s at $N, but it goes wide.",
               damtypes[energy_type]);
      act(desc, FALSE, ch, 0, victim, TO_CHAR);
      snprintf(desc, sizeof(desc), "$n fires a ray of %s at YOU, but it goes wide.",
               damtypes[energy_type]);
      act(desc, FALSE, ch, 0, victim, TO_VICT);
      return 0;
    }

    save = -1; // no save
    mag_resist = TRUE;
    element = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
    num_dice = 1 + GET_AUGMENT_PSP(ch);
    num_dice += get_kinetic_edge_bonus(ch);
    num_dice += get_kinetic_edge_ii_bonus(ch);
    num_dice += get_kinetic_edge_iii_bonus(ch);
    size_dice = 6;
    {
      int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
      bonus = (energy_type != DAM_ELECTRIC && energy_type != DAM_SOUND) ? num_dice : 0;
    }

    /* Kinetic Edge III: +2 DC for energy ray */
    GET_DC_BONUS(ch) += get_kinetic_edge_iii_dc_bonus(ch, PSIONIC_ENERGY_RAY);

    break;

  case PSIONIC_CONCUSSION_BLAST: /* 2nd circle */ /* AoE */
    save = -1;                                    // no save
    mag_resist = TRUE;
    element = DAM_FORCE;
    num_dice = 1 + (GET_AUGMENT_PSP(ch) / 2);
    num_dice += get_kinetic_edge_bonus(ch);
    num_dice += get_kinetic_edge_ii_bonus(ch);
    num_dice += get_kinetic_edge_iii_bonus(ch);
    size_dice = 6;
    bonus = 0;
    break;

  case PSIONIC_ENERGY_PUSH: /* 2nd circle */
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
    num_dice = 2 + (GET_AUGMENT_PSP(ch) / 2);
    num_dice += get_kinetic_edge_bonus(ch);
    num_dice += get_kinetic_edge_ii_bonus(ch);
    num_dice += get_kinetic_edge_iii_bonus(ch);
    size_dice = 6;
    {
      int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
      bonus = (energy_type != DAM_ELECTRIC && energy_type != DAM_SOUND) ? num_dice : 0;
    }

    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    /* Kinetic Edge III: +2 DC for energy push */
    GET_DC_BONUS(ch) += get_kinetic_edge_iii_dc_bonus(ch, PSIONIC_ENERGY_PUSH);
    {
      int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
      int extra_force_damage = 0;
      GET_DC_BONUS(ch) += (energy_type == DAM_ELECTRIC || energy_type == DAM_SOUND) ? 2 : 0;
      GET_DC_BONUS(ch) +=
          get_vector_shove_movement_bonus(ch); /* Vector Shove +2 to movement check */
      mag_resist_bonus = (energy_type == DAM_ELECTRIC || energy_type == DAM_SOUND) ? -2 : 0;
      if (!savingthrow(ch, victim, energy_type == DAM_COLD ? SAVING_FORT : SAVING_REFL, 0, casttype,
                       level, NOSCHOOL) &&
          !power_resistance(ch, victim, mag_resist_bonus) &&
          ((GET_SIZE(victim) - GET_SIZE(ch)) <= 1))
      {
        /* Kinetic Crush: enhanced prone effect on failed save */
        if (has_kinetic_crush(ch) && !MOB_FLAGGED(victim, MOB_NOBASH))
        {
          change_position(victim, POS_RESTING); /* more severe knockdown */
          act("The kinetic force \tRslams you prone\tn with devastating effect!", FALSE, victim, 0,
              ch, TO_CHAR);
          act("$n is \tRslammed prone\tn by the kinetic force!", TRUE, victim, 0, ch, TO_ROOM);
        }
        else
        {
          change_position(victim, POS_SITTING);
          act("You have been knocked down!", FALSE, victim, 0, ch, TO_CHAR);
          act("$n is knocked down!", TRUE, victim, 0, ch, TO_ROOM);
        }

        if (!OUTDOORS(victim))
        {
          act("You have been slammed hard against the wall!", FALSE, victim, 0, ch, TO_CHAR);
          act("$n is slammed hard against the wall!", TRUE, victim, 0, ch, TO_ROOM);
          extra_force_damage =
              dice(get_vector_shove_damage_bonus(ch), 6); /* +1 die force on success */
          /* Kinetic Crush: add collision damage = manifester level */
          extra_force_damage += get_kinetic_crush_collision_damage(ch);
          damage(ch, victim, dice(num_dice, size_dice) + bonus + extra_force_damage, spellnum,
                 DAM_FORCE, FALSE);
        }
      }
    }
    // we do this again because it will have been set to zero in the savingthrow we just called
    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    {
      int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
      GET_DC_BONUS(ch) += (energy_type == DAM_ELECTRIC || energy_type == DAM_SOUND) ? 2 : 0;
    }
    break;

  case PSIONIC_ENERGY_STUN: /* 2nd circle */
  {
    int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
    if (energy_type == DAM_COLD)
      save = SAVING_FORT;
    else
      save = SAVING_REFL;
  }
    mag_resist = TRUE;
    element = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
    num_dice = 1 + GET_AUGMENT_PSP(ch);
    size_dice = 6;
    {
      int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
      bonus = (energy_type != DAM_ELECTRIC && energy_type != DAM_SOUND) ? num_dice : 0;
    }

    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    {
      int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
      GET_DC_BONUS(ch) += (energy_type == DAM_ELECTRIC || energy_type == DAM_SOUND) ? 2 : 0;
    }
    {
      int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
      mag_resist_bonus = (energy_type == DAM_ELECTRIC || energy_type == DAM_SOUND) ? -2 : 0;
    }
    break;

  case PSIONIC_RECALL_AGONY: /* 2nd circle */
    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_TEMPORAL;
    num_dice = 1 + GET_AUGMENT_PSP(ch);
    size_dice = 6;
    bonus = 0;

    break;

  case PSIONIC_SWARM_OF_CRYSTALS: /* 2nd circle */ /* AoE */
    save = -1;                                     // no save
    mag_resist = FALSE;
    element = DAM_SLICE;
    num_dice = 1 + GET_AUGMENT_PSP(ch);
    size_dice = 4;
    bonus = 0;
    break;

  case PSIONIC_ENERGY_BURST: /* 3rd circle */ /* AoE */
  {
    int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
    if (energy_type == DAM_COLD)
      save = SAVING_FORT;
    else
      save = SAVING_REFL;
  }
    element = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
    mag_resist = TRUE;
    num_dice = 5 + GET_AUGMENT_PSP(ch);
    /* Kinetic Edge II: splash +1 die */
    num_dice += get_kinetic_edge_ii_bonus(ch);
    /* Kinetic Edge III: splash +1 die (total +2 with Tier II) */
    num_dice += get_kinetic_edge_iii_bonus(ch);
    size_dice = 8;
    {
      int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
      bonus = (energy_type != DAM_ELECTRIC && energy_type != DAM_SOUND) ? num_dice : 0;
    }
    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    {
      int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
      GET_DC_BONUS(ch) += (energy_type == DAM_ELECTRIC || energy_type == DAM_SOUND) ? 2 : 0;
    }
    {
      int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
      mag_resist_bonus = (energy_type == DAM_ELECTRIC || energy_type == DAM_SOUND) ? -2 : 0;
    }
    break;

  case PSIONIC_DEADLY_FEAR: /* 4th circle */
    if (is_immune_death_magic(ch, victim, TRUE))
      return (0);
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return (0);
    if (is_immune_fear(ch, victim, 0))
      return (0);
    // saving throw is handled special below
    bonus = GET_AUGMENT_PSP(ch) / 2;
    if (affected_by_aura_of_cowardice(victim))
      bonus -= 4;
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_MENTAL;
    num_dice = 1;
    size_dice = 1;
    break;

  case PSIONIC_PSYCHIC_CRUSH: /* 5th circle Psi */
    if (is_immune_death_magic(ch, victim, TRUE))
      return (0);
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return (0);
    // saving throw is handled special below

    bonus = GET_AUGMENT_PSP(ch) / 2;
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_MENTAL;
    num_dice = 1;
    size_dice = 1;
    break;

  case PSIONIC_SHRAPNEL_BURST: /* 5th circle Psi */ /* AoE */
    bonus = 0;
    save = SAVING_REFL;
    mag_resist = FALSE;
    element = DAM_PUNCTURE;
    num_dice = 9 + GET_AUGMENT_PSP(ch) / 2;
    size_dice = 10;
    break;

  case PSIONIC_UPHEAVAL: /* 5th circle Psi */ /* AoE */
    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    bonus = 0;
    save = SAVING_REFL;
    mag_resist = FALSE;
    element = DAM_EARTH;
    num_dice = 10;
    size_dice = 10;
    break;

  case PSIONIC_BREATH_OF_THE_BLACK_DRAGON: /* 6th circle Psi */ /* AoE */
    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    bonus = 0;
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_ACID;
    num_dice = 11 + GET_AUGMENT_PSP(ch) / 2;
    size_dice = 10;

    break;

  case PSIONIC_DISINTEGRATION: /* 6th circle Psi */
    if (!attack_roll(ch, victim, ATTACK_TYPE_PSIONICS, TRUE, 0))
    {
      act("$n fires a ray of disintigration at $N, but it goes wide.", FALSE, ch, 0, victim,
          TO_NOTVICT);
      act("You fire a ray of disintigration at $N, but it goes wide.", FALSE, ch, 0, victim,
          TO_CHAR);
      act("$n fires a ray of disintigration at YOU, but it goes wide.", FALSE, ch, 0, victim,
          TO_VICT);
      return 0;
    }

    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_CHAOS;
    num_dice = 22 + (GET_AUGMENT_PSP(ch) * 2);
    size_dice = 8;
    bonus = 0;

    break;

  case PSIONIC_ULTRABLAST: /* 7th circle Psi */
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return (0);
    bonus = 14;
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_MENTAL;
    num_dice = 14 + GET_AUGMENT_PSP(ch);
    size_dice = 10;
    break;

  case PSIONIC_RECALL_DEATH: /* 8th circle Psi */
    if (is_immune_death_magic(ch, victim, TRUE))
      return (0);
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return (0);
    save = SAVING_WILL;
    mag_resist = FALSE;
    element = DAM_MENTAL;
    num_dice = 1;
    size_dice = 1;
    break;

  case PSIONIC_ASSIMILATE: /* 9th circle Psi */
    if (!attack_roll(ch, victim, ATTACK_TYPE_PSIONICS, TRUE, 0))
    {
      act("You attempt to assimilate $N, but $E dodges your attack.", FALSE, ch, 0, victim,
          TO_CHAR);
      act("$n attempts to assimilate YOU, but you dodge $s attack.", FALSE, ch, 0, victim, TO_VICT);
      act("$n attempts to assimilate $N, but $E dodges $s attack.", FALSE, ch, 0, victim,
          TO_NOTVICT);
      return 0;
    }
    bonus = 0;
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_CHAOS;
    num_dice = 18;
    size_dice = 12;
    break;

    /*******************************************\
      || ------------- MAGIC SPELLS ------------ ||
      \*******************************************/

  case SPELL_ACID_ARROW: // conjuration
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_ACID;
    num_dice = 4;
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_BLINDING_RAY: // evocation
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_LIGHT;
    if (victim && HAS_FEAT(victim, FEAT_LIGHT_BLINDNESS))
    {
      num_dice = MIN(5, level / 2);
      size_dice = 4;
    }
    else
    {
      num_dice = 2;
      size_dice = 1;
    }
    bonus = 0;
    break;

  case SPELL_MOONBEAM: // conjuration
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_LIGHT;
    num_dice = 2;
    size_dice = 10;
    bonus = 0;
    break;

  case SPELL_ACID_SPLASH:
    save = SAVING_REFL;
    element = DAM_ACID;
    num_dice = 2;
    size_dice = 4;
    if (level >= 7)
      num_dice++;
    if (level >= 15)
      num_dice++;
    if (level >= 22)
      num_dice++;
    if (level >= 30)
      num_dice++;
    break;

  case SPELL_RAY_OF_FROST:
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_COLD;
    num_dice = 2;
    size_dice = 4;
    if (level >= 7)
      num_dice++;
    if (level >= 15)
      num_dice++;
    if (level >= 22)
      num_dice++;
    if (level >= 30)
      num_dice++;
    break;

  case SPELL_JOLT:
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_ELECTRIC;
    num_dice = 2;
    size_dice = 4;
    if (level >= 7)
      num_dice++;
    if (level >= 15)
      num_dice++;
    if (level >= 22)
      num_dice++;
    if (level >= 30)
      num_dice++;
    break;

  case SPELL_DISRUPT_UNDEAD:
    if (!IS_UNDEAD(victim))
    {
      send_to_char(ch, "Your disrupt undead spell has no effect on living creatures.\r\n");
      return (0);
    }
    save = -1;
    mag_resist = TRUE;
    element = DAM_HOLY;
    num_dice = 1;
    size_dice = 10;
    if (level >= 7)
      num_dice++;
    if (level >= 15)
      num_dice++;
    if (level >= 22)
      num_dice++;
    if (level >= 30)
      num_dice++;
    break;

  case SPELL_FIRE_BOLT:
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = 2;
    size_dice = 4;
    if (level >= 7)
      num_dice++;
    if (level >= 15)
      num_dice++;
    if (level >= 22)
      num_dice++;
    if (level >= 30)
      num_dice++;
    bonus = 0;
    break;

  case SPELL_BALL_OF_LIGHTNING: // evocation
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_ELECTRIC;
    num_dice = MIN(22, level);
    size_dice = 10;
    bonus = 0;
    break;

  case SPELL_BLIGHT: // evocation
    if (!IS_PLANT(victim))
    {
      send_to_char(ch, "Your blight spell will only effect plant life.\r\n");
      return (0);
    }
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_EARTH;
    num_dice = MIN(level, 15); // maximum 15d6
    size_dice = 6;
    bonus = MIN(level, 15);
    break;

  case SPELL_BURNING_HANDS: // evocation
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = MIN(8, level);
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_CORROSIVE_TOUCH: // conjuration
    save = -1;                // no save
    mag_resist = TRUE;
    element = DAM_ACID;
    num_dice = MIN(8, level);
    size_dice = 4;
    bonus = 0;
    break;

  case SPELL_HELLISH_REBUKE: // evocation
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = 2 + (level / 10);
    size_dice = 10;
    bonus = 0;
    break;

  case SPELL_CHILL_TOUCH: // necromancy
    // *note chill touch also has an effect, only save on effect
    save = -1;
    mag_resist = TRUE;
    element = DAM_COLD;
    num_dice = MIN(level, 5);
    size_dice = 4;
    bonus = 0;
    break;

  case SPELL_CLENCHED_FIST: // evocation
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_FORCE;
    num_dice = MIN(28, level);
    size_dice = 11;
    bonus = level + 5;

    // 33% chance of causing a wait-state to victim
    if (!rand_number(0, 2))
      attach_mud_event(new_mud_event(eFISTED, victim, NULL), 1000);

    break;

  case SPELL_COLOR_SPRAY: // illusion
    //  has effect too
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_ILLUSION;
    num_dice = 1;
    size_dice = 4;
    bonus = 0;
    break;

  case SPELL_CONE_OF_COLD: // abjuration
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_COLD;
    num_dice = MIN(22, level);
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_ENERGY_SPHERE: // abjuration
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_ENERGY;
    num_dice = MIN(10, level);
    size_dice = 8;
    bonus = 0;
    break;

  case SPELL_FINGER_OF_DEATH: // necromancy
    if (is_immune_death_magic(ch, victim, TRUE))
      return (0);
    // saving throw is handled special below
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_UNHOLY;
    num_dice = 1;
    size_dice = 1;
    bonus = level * 10;
    break;

  case ABILITY_DEATHLESS_TOUCH: // necromancy
    if (is_immune_death_magic(ch, victim, TRUE))
      return (0);
    // saving throw is handled special below
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_UNHOLY;
    num_dice = 1;
    size_dice = 1;
    bonus = MIN(600, GET_HIT(victim) + 40);
    break;

  case ABILITY_BOZAK_DRACONIAN_DEATH_THROES:
    save = SAVING_REFL;
    mag_resist = FALSE;
    element = DAM_PIERCING;
    num_dice = 2;
    size_dice = 10;
    bonus = level / 3;
    break;

  case SPELL_FIREBALL: // evocation
    // Nashak: make this dissipate obscuring mist when finished
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = MIN(10, level);
    size_dice = 6;
    bonus = 0;
    break;

  case AFFECT_CAUSTIC_BLOOD_DAMAGE: // transmutation
    act("Caustic blood sputs from your body, covering $N in acid!", FALSE, ch, 0, victim, TO_CHAR);
    act("Caustic blood sputs from $n's body, covering You in acid!", FALSE, ch, 0, victim, TO_VICT);
    act("Caustic blood sputs from $n's body, covering $N in acid!", FALSE, ch, 0, victim,
        TO_NOTVICT);
    save = SAVING_REFL;
    mag_resist = FALSE;
    element = DAM_ACID;
    num_dice = MIN(15, level);
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_SEARING_LIGHT: // evocation
    save = -1;
    mag_resist = TRUE;
    element = DAM_LIGHT;
    if (IS_UNDEAD(victim))
    {
      num_dice = MIN(10, level);
      size_dice = 6;
    }
    else if (IS_CONSTRUCT(victim))
    {
      num_dice = MIN(5, level / 2);
      size_dice = 6;
    }
    else
    {
      num_dice = MIN(5, level / 2);
      size_dice = 8;
    }
    bonus = 0;
    break;

  case ABILITY_CHANNEL_POSITIVE_ENERGY:
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_HOLY;
    bonus = 0;
    num_dice = (compute_channel_energy_level(ch) + 1) / 2;
    size_dice = 6;
    if (HAS_FEAT(ch, FEAT_HOLY_CHAMPION))
    {
      num_dice = 1;
      size_dice = 1;
      bonus = ((compute_channel_energy_level(ch) + 1) / 2) * 7;
    }
    else if (HAS_FEAT(ch, FEAT_HOLY_WARRIOR))
    {
      bonus = (compute_channel_energy_level(ch) + 1) / 2;
    }
    /* Battle Cleric perks increase channel energy level */
    if (!IS_NPC(ch))
    {
      /* Channel Energy: Harm increases level by 2 */
      if (has_channel_energy_harm(ch))
        level += 2;

      /* Channel Energy: Greater Harm increases level by additional 4 (total +6) */
      if (has_perk(ch, PERK_CLERIC_CHANNEL_ENERGY_GREATER_HARM))
        level += 4;

      /* Divine Wrath increases channel harm damage by 2 more levels */
      if (has_divine_wrath(ch))
        level += 2;
    }
    break;

  case ABILITY_CHANNEL_NEGATIVE_ENERGY:
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_UNHOLY;
    num_dice = (compute_channel_energy_level(ch) + 1) / 2;
    size_dice = 6;
    bonus = 0;
    if (HAS_FEAT(ch, FEAT_UNHOLY_CHAMPION))
    {
      num_dice = 1;
      size_dice = 1;
      bonus = ((compute_channel_energy_level(ch) + 1) / 2) * 7;
    }
    else if (HAS_FEAT(ch, FEAT_UNHOLY_WARRIOR))
    {
      bonus = (compute_channel_energy_level(ch) + 1) / 2;
    }
    /* Battle Cleric perks increase channel energy level */
    if (!IS_NPC(ch))
    {
      /* Channel Energy: Harm increases level by 2 */
      if (has_channel_energy_harm(ch))
        level += 2;

      /* Channel Energy: Greater Harm increases level by additional 4 (total +6) */
      if (has_perk(ch, PERK_CLERIC_CHANNEL_ENERGY_GREATER_HARM))
        level += 4;

      /* Divine Wrath increases channel harm damage by 2 more levels */
      if (has_divine_wrath(ch))
        level += 2;
    }
    break;

  case SPELL_FIREBRAND: // transmutation
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = MIN(22, level);
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_AFFECT_CREEPING_DOOM_BITE: // conjuration
    save = SAVING_FORT;
    mag_resist = FALSE;
    element = DAM_PIERCING;
    num_dice = 8;
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_FLAME_BLADE: // evocation
    if (SECT(ch->in_room) == SECT_UNDERWATER)
    {
      send_to_char(ch, "Your flame blade immediately burns out underwater.");
      return (0);
    }
    save = -1;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = 1;
    size_dice = 8;
    bonus = MIN(level / 2, 10);
    break;

  case SPELL_FREEZING_SPHERE: // evocation
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_COLD;
    num_dice = MIN(24, level);
    size_dice = 10;
    bonus = level / 2;
    break;

  case SPELL_GRASPING_HAND: // evocation
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_FORCE;
    num_dice = MIN(26, level);
    size_dice = 6;
    bonus = level;
    break;

  case SPELL_GREATER_RUIN: // epic spell
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_PUNCTURE;
    num_dice = level + 6;
    size_dice = 12;
    bonus = level + 35;
    break;

  case SPELL_HORIZIKAULS_BOOM: // evocation
    // *note also has an effect
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_SOUND;
    num_dice = MIN(8, level);
    size_dice = 4;
    bonus = num_dice;
    break;

  case SPELL_ICE_DAGGER: // conjurations
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_COLD;
    num_dice = MIN(7, level);
    size_dice = 8;
    bonus = 0;
    break;

  case SPELL_LIGHTNING_BOLT: // evocation
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_ELECTRIC;
    num_dice = MIN(15, level);
    size_dice = 10;
    bonus = 0;
    break;

  case SPELL_MAGIC_MISSILE: // evocation
    if (affected_by_spell(victim, SPELL_SHIELD))
    {
      send_to_char(ch, "Your target is shielded by magic!\r\n");
    }
    else
    {
      mag_resist = TRUE;
      save = -1;
      num_dice = 1;
      size_dice = 4;
      bonus = 1;
    }
    element = DAM_ENERGY;
    break;

  case SPELL_LESSER_MISSILE_STORM: // evocation
    mag_resist = TRUE;
    save = -1;
    num_dice = 1;
    size_dice = 6;
    bonus = 0;
    element = DAM_ENERGY;
    break;

  case SPELL_MISSILE_STORM: // evocation
    save = -1;
    mag_resist = TRUE;
    element = DAM_ENERGY;
    num_dice = 2;
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_NEGATIVE_ENERGY_RAY: // necromancy
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_NEGATIVE;
    num_dice = 2;
    size_dice = 6;
    bonus = 3;
    break;

  case SPELL_NIGHTMARE: // illusion
    // *note nightmare also has an effect, only save on effect
    save = -1;
    mag_resist = TRUE;
    element = DAM_ILLUSION;
    num_dice = level;
    size_dice = 4;
    bonus = 10;
    break;

  case SPELL_POWER_WORD_KILL: // divination
    if (is_immune_death_magic(ch, victim, TRUE))
      return (0);
    save = -1;
    mag_resist = TRUE;
    element = DAM_MENTAL;
    num_dice = 10;
    size_dice = 8;
    if (GET_HIT(victim) <= 121)
      bonus = GET_HIT(victim) + 10;
    else
      bonus = 0;
    break;

  case SPELL_PRODUCE_FLAME: // evocation
    if (SECT(ch->in_room) == SECT_UNDERWATER)
    {
      send_to_char(ch, "You are unable to produce a flame while underwater.");
      return (0);
    }
    save = -1;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = 1;
    size_dice = 6;
    bonus = MIN(level, 5);
    break;

  case SPELL_SCORCHING_RAY: // evocation
    save = -1;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = 4;
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_FLAME_ARROW: // evocation
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = 4;
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_SHOCKING_GRASP: // evocation
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_ELECTRIC;
    num_dice = MIN(10, level);
    size_dice = 8;
    bonus = 0;
    break;

  case SPELL_TELEKINESIS: // transmutation
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_FORCE;
    num_dice = MIN(20, level);
    size_dice = 4;
    bonus = 0;
    // 60% chance of knockdown, target can't be more than 2 size classes bigger
    if (dice(1, 100) < 60 && (GET_SIZE(ch) + 2) >= GET_SIZE(victim))
    {
      act("Your telekinetic wave knocks $N over!", FALSE, ch, 0, victim, TO_CHAR);
      act("The force of the telekinetic slam from $n knocks you over!\r\n", FALSE, ch, 0, victim,
          TO_VICT | TO_SLEEP);
      act("A wave of telekinetic energy originating from $n knocks $N to "
          "the ground!",
          FALSE, ch, 0, victim, TO_NOTVICT);
      change_position(victim, POS_SITTING);
    }
    break;

  case SPELL_VAMPIRIC_TOUCH: // necromancy
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_UNHOLY;
    num_dice = MIN(15, level);
    size_dice = 5;
    bonus = 0;
    break;

  case SPELL_WEIRD: // enchantment
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_ILLUSION;
    num_dice = level;
    size_dice = 12;
    bonus = level + 10;
    break;

  case WARLOCK_WALL_OF_PERILOUS_FLAME: // evocation
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = 2;
    size_dice = 6;
    bonus = level * 2;
    break;

  case SPELL_WALL_OF_FIRE: // evocation
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = 2;
    size_dice = 6;
    bonus = level;
    if (bonus <= 10) /* this is both a divine and magic spell */
      bonus = level;
    break;

    /*******************************************\
      || ------------ DIVINE SPELLS ------------ ||
      \*******************************************/

  case SPELL_CALL_LIGHTNING:
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_ELECTRIC;
    num_dice = MIN(24, level);
    size_dice = 8;
    bonus = num_dice + 10;
    break;

  case SPELL_CALL_LIGHTNING_STORM:
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_ELECTRIC;
    num_dice = MIN(24, level);
    size_dice = 12;
    bonus = num_dice + 20;
    break;

  case SPELL_CAUSE_CRITICAL_WOUNDS:
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_HOLY;
    num_dice = 4;
    size_dice = 12;
    bonus = MIN(30, level);
    break;

  case SPELL_CAUSE_LIGHT_WOUNDS:
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_HOLY;
    num_dice = 1;
    size_dice = 12;
    bonus = MIN(7, level);
    break;

  case SPELL_CAUSE_MODERATE_WOUNDS:
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_HOLY;
    num_dice = 2;
    size_dice = 12;
    bonus = MIN(15, level);
    break;

  case SPELL_CAUSE_SERIOUS_WOUNDS:
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_HOLY;
    num_dice = 3;
    size_dice = 12;
    bonus = MIN(22, level);
    break;

  case SPELL_DESTRUCTION:
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_NEGATIVE;
    num_dice = MIN(26, level);
    size_dice = 8;
    bonus = num_dice + level;
    break;

  case SPELL_DISPEL_EVIL:
    if (IS_EVIL(ch))
    {
      victim = ch;
    }
    else if (IS_GOOD(victim))
    {
      act("The gods protect $N.", FALSE, ch, 0, victim, TO_CHAR);
      return (0);
    }
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_HOLY;
    num_dice = level;
    size_dice = 9;
    bonus = level;
    break;

  case SPELL_DISPEL_GOOD:
    if (IS_GOOD(ch))
    {
      victim = ch;
    }
    else if (IS_EVIL(victim))
    {
      act("The gods protect $N.", FALSE, ch, 0, victim, TO_CHAR);
      return (0);
    }
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_UNHOLY;
    num_dice = level;
    size_dice = 9;
    bonus = level;
    break;

  case SPELL_ENERGY_DRAIN:
    //** Magic AND Divine
    if (AFF_FLAGGED(victim, AFF_DEATH_WARD))
    {
      act("$N is warded against death magic.", FALSE, ch, 0, victim, TO_CHAR);
      return (0);
    }
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_NEGATIVE;
    if (GET_LEVEL(victim) < CASTER_LEVEL(ch))
      num_dice = 2;
    else
      num_dice = 1;
    size_dice = 200;
    award_experience(ch, (dice(2, 200) * 10), AWARD_EXP_MODE_EDRAIN);
    award_experience(victim, -(dice(2, 200) * 10), AWARD_EXP_MODE_EDRAIN);
    bonus = 0;
    break;

  case SPELL_FLAME_STRIKE:
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = MIN(20, level);
    size_dice = 8;
    bonus = 0;
    break;

  case SPELL_HARM:
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_HOLY;
    num_dice = MIN(22, level);
    size_dice = 8;
    bonus = num_dice;
    break;

  case SPELL_WALL_OF_THORNS: // conjuration
    save = SAVING_FORT;
    mag_resist = FALSE;
    element = DAM_EARTH;
    num_dice = 2;
    size_dice = 6;
    bonus = level;
    break;

    /* trying to keep the AOE together */
    /****************************************\
      || -------- NPC AoE SPELLS ------------ ||
      \****************************************/

  case SPELL_FIRE_BREATHE:
    // AoE
    save = SAVING_REFL;
    mag_resist = FALSE;
    element = DAM_FIRE;
    num_dice = GET_LEVEL(ch);
    size_dice = 16;
    break;

  case SPELL_GAS_BREATHE:
    // AoE
    save = SAVING_REFL;
    mag_resist = FALSE;
    element = DAM_POISON;
    num_dice = GET_LEVEL(ch);
    size_dice = 16;
    break;

  case SPELL_FROST_BREATHE:
    // AoE
    save = SAVING_REFL;
    mag_resist = FALSE;
    element = DAM_COLD;
    num_dice = GET_LEVEL(ch);
    size_dice = 16;
    break;

  case SPELL_LIGHTNING_BREATHE:
    // AoE
    save = SAVING_REFL;
    mag_resist = FALSE;
    element = DAM_ELECTRIC;
    num_dice = GET_LEVEL(ch);
    size_dice = 16;
    break;
  case SPELL_ACID_BREATHE:
    // AoE
    save = SAVING_REFL;
    mag_resist = FALSE;
    element = DAM_ACID;
    num_dice = GET_LEVEL(ch);
    size_dice = 16;
    break;
  case SPELL_POISON_BREATHE:
    // AoE
    if (AFF_FLAGGED(victim, AFF_WIND_WALL))
    {
      send_to_char(ch, "The wall of wind surrounding you blows away the poison cloud.\r\n");
      act("A wall of wind surrounding $n dissipates the poison cloud.", FALSE, ch, 0, 0, TO_ROOM);
      return (0);
    }
    save = SAVING_REFL;
    mag_resist = FALSE;
    element = DAM_POISON;
    num_dice = GET_LEVEL(ch);
    size_dice = 16;
    break;

    /****************************************\
      || --------Magic AoE SPELLS------------ ||
      \****************************************/

  case SPELL_DRACONIC_BLOODLINE_BREATHWEAPON:
    // AoE
    save = SAVING_REFL;
    mag_resist = FALSE;
    element = draconic_heritage_energy_types[GET_BLOODLINE_SUBTYPE(ch)];
    num_dice = CLASS_LEVEL(ch, CLASS_SORCERER);
    size_dice = 6;
    break;

  case SPELL_DRAGONBORN_ANCESTRY_BREATH:
    // AoE
    save = SAVING_REFL;
    mag_resist = FALSE;
    element = draconic_heritage_energy_types[GET_DRAGONBORN_ANCESTRY(ch)];
    num_dice = GET_LEVEL(ch);
    size_dice = 6;
    break;

  case SPELL_ACID: // acid fog (conjuration)
    if (is_flying(victim) || AFF_FLAGGED(victim, AFF_LEVITATE))
    {
      act("You avoid being burned by the pool of acid as you are not touching the ground.", TRUE,
          victim, 0, 0, TO_CHAR);
      act("$n avoids being burned by the pool of acid as $e is not touching the ground.", TRUE,
          victim, 0, 0, TO_ROOM);
      return (0);
    }
    // AoE
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_ACID;
    num_dice = 2;
    size_dice = 10;
    bonus = 5;
    break;

  case SPELL_CHAIN_LIGHTNING: // evocation
    // AoE
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_ELECTRIC;
    num_dice = MIN(28, CASTER_LEVEL(ch));
    size_dice = 9;
    bonus = CASTER_LEVEL(ch);
    break;

  case SPELL_DEATHCLOUD: // cloudkill (conjuration)
    // AoE
    if (AFF_FLAGGED(victim, AFF_WIND_WALL))
    {
      send_to_char(ch, "The wall of wind surrounding you blows away deathly cloud.\r\n");
      act("A wall of wind surrounding $n dissipates the deathly cloud.", FALSE, ch, 0, 0, TO_ROOM);
      return (0);
    }
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_POISON;
    num_dice = level;
    size_dice = 4;
    bonus = 0;
    break;

  case SPELL_POISON_BREATH: // evocation
    // AoE - 4d6 + 2d6 per size above small
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_POISON;
    {
      int size_bonus = MAX(0, GET_SIZE(ch) - SIZE_SMALL);
      num_dice = 4 + (size_bonus * 2);
      size_dice = 6;
      bonus = 0;
    }
    break;

  case SPELL_FLAMING_SPHERE: // evocation
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = 2;
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_HELLBALL:
    // AoE
    save = -1;
    mag_resist = FALSE;
    element = DAM_ENERGY;
    num_dice = level + 16;
    size_dice = 16;
    bonus = level + 100;
    break;

  case SPELL_HORRID_WILTING: // horrid wilting, necromancy
    // AoE
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_NEGATIVE;
    num_dice = MIN(28, level);
    size_dice = 8;
    bonus = level / 2;
    break;

  case SPELL_ICE_STORM: // evocation
    // AoE
    save = -1;
    mag_resist = TRUE;
    element = DAM_COLD;
    num_dice = MIN(15, CASTER_LEVEL(ch));
    size_dice = 8;
    bonus = 0;
    break;

  case SPELL_SPLINTER_STORM: // evocation
    // AoE - 6d6 slashing damage, 6d8 in forest/taiga
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_SLICE;
    num_dice = 6;
    // Increase damage die to d8 if in forest or taiga
    if (SECT(IN_ROOM(ch)) == SECT_FOREST || SECT(IN_ROOM(ch)) == SECT_TAIGA)
      size_dice = 8;
    else
      size_dice = 6;
    bonus = 0;
    break;

  case SPELL_SHOCKWAVE: // transmutation
    // AoE - 10d6 bludgeoning damage with knockdown
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_FORCE;
    num_dice = 10;
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_INCENDIARY: // incendiary cloud (conjuration)
    // AoE
    if (AFF_FLAGGED(victim, AFF_WIND_WALL))
    {
      send_to_char(ch, "The wall of wind surrounding you blows away the incendiary cloud.\r\n");
      act("A wall of wind surrounding $n dissipates the incendiary cloud.", FALSE, ch, 0, 0,
          TO_ROOM);
      return (0);
    }
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = level;
    size_dice = 5;
    bonus = level;
    break;

  case SPELL_METEOR_SWARM:
    // AoE
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = level + 4;
    size_dice = 12;
    bonus = level + 8;
    break;

  case SPELL_PRISMATIC_SPRAY: // illusion
    //  has effect too
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_ILLUSION;
    num_dice = MIN(26, level);
    size_dice = 4;
    bonus = 0;
    break;

  case SPELL_SUNBEAM: // evocation [light]
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_LIGHT;
    num_dice = 4;
    size_dice = 6;
    bonus = level;
    break;

  case SPELL_SUNBURST: // divination
    //  has effect too
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = MIN(26, level);
    size_dice = 5;
    bonus = level;
    break;

  case SPELL_SYMBOL_OF_PAIN: // necromancy
    // AoE
    save = SAVING_WILL;
    mag_resist = TRUE;
    element = DAM_UNHOLY;
    num_dice = MIN(17, level);
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_THUNDERCLAP: // abjuration
    //  has effect too
    // no save
    save = -1;
    // no resistance
    mag_resist = FALSE;
    element = DAM_SOUND;
    num_dice = 1;
    size_dice = 10;
    bonus = level;
    break;

  case SPELL_WAIL_OF_THE_BANSHEE: // necromancy
    if (is_immune_death_magic(ch, victim, TRUE))
      return (0);
    //  has effect too
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_SOUND;
    num_dice = level + 2;
    size_dice = 5;
    bonus = level + 10;
    break;

  case SPELL_CIRCLE_OF_DEATH: // necromancy
    // AoE
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_NEGATIVE;
    num_dice = MIN(level, 20);
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_UNDEATH_TO_DEATH: // necromancy
    // AoE
    save = SAVING_FORT;
    mag_resist = TRUE;
    element = DAM_HOLY;
    num_dice = MIN(level, 20);
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_GRASP_OF_THE_DEAD: // necromancy
    // AoE
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_SLICE;
    num_dice = level;
    size_dice = 6;
    bonus = 0;
    break;

    /***********************************************\
      || ------------ DIVINE AoE SPELLS ------------ ||
      \***********************************************/

  case SPELL_BLADES: // blade barrier damage (divine spell)
    // AoE
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_SLICE;
    num_dice = level;
    size_dice = 6;
    bonus = 2;
    break;

  case SPELL_EARTHQUAKE:
    // AoE
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_EARTH;
    num_dice = level;
    size_dice = 8;
    bonus = num_dice + 30;
    break;

  case SPELL_FIRE_STORM:
    // AoE
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_FIRE;
    num_dice = MIN(level, 20);
    size_dice = 6;
    bonus = 0;
    break;

  case SPELL_INSECT_PLAGUE: // conjuration
    if (AFF_FLAGGED(victim, AFF_WIND_WALL))
    {
      send_to_char(ch, "The wall of wind surrounding you blows away the plague of insects.\r\n");
      act("A wall of wind surrounding $n dissipates the plague of insects.", FALSE, ch, 0, 0,
          TO_ROOM);
      return (0);
    }
    mag_resist = FALSE;
    save = -1;
    element = DAM_NEGATIVE;
    num_dice = MIN(level / 3, 6);
    size_dice = 6;
    bonus = level;
    break;

  case SPELL_SUMMON_SWARM: // conjuration
    if (AFF_FLAGGED(victim, AFF_WIND_WALL))
    {
      send_to_char(ch, "The wall of wind surrounding you blows away the swarm of insects.\r\n");
      act("A wall of wind surrounding $n blows aside the swarm of insects.", FALSE, ch, 0, 0,
          TO_ROOM);
    }
    mag_resist = FALSE;
    save = -1;
    element = DAM_NEGATIVE;
    num_dice = 1;
    size_dice = 6;
    bonus = MAX(level, 5);
    break;

  case SPELL_WHIRLWIND: // evocation
    save = SAVING_REFL;
    mag_resist = TRUE;
    element = DAM_AIR;
    num_dice = level + dice(1, 3);
    size_dice = 6;
    bonus = level;
    break;

  default:
    break;
  } /* end switch(spellnum) */
  /**************************/

  /* Apply Master of Elements element override for fire/cold/lightning */
  if (!IS_NPC(ch))
  {
    element = get_master_of_elements_override(ch, element);
  }

  /* Apply Energy Specialization DC bonus for energy-type powers */
  if (!IS_NPC(ch) && (spellnum >= PSIONIC_POWER_START && spellnum <= PSIONIC_POWER_END))
  {
    GET_DC_BONUS(ch) += get_energy_specialization_dc_bonus(ch, element);
  }

  /* Check for Druid Elemental Mastery */
  if (!IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_DRUID && GET_ELEMENTAL_MASTERY_ACTIVE(ch) &&
      (element == DAM_FIRE || element == DAM_COLD || element == DAM_ELECTRIC ||
       element == DAM_ACID))
  {
    /* Apply maximize metamagic for this spell */
    SET_BIT(metamagic, METAMAGIC_MAXIMIZE);
    /* Deactivate elemental mastery and set cooldown */
    GET_ELEMENTAL_MASTERY_ACTIVE(ch) = FALSE;
    GET_ELEMENTAL_MASTERY_COOLDOWN(ch) = time(0) + 300; /* 5 minutes */
    send_to_char(ch, "\tC[Elemental Mastery] Your spell deals maximum damage!\tn\r\n");
  }

  if (IS_SPECIALTY_SCHOOL(ch, spellnum))
    size_dice++;

  if (IS_SET(metamagic, METAMAGIC_MAXIMIZE))
  {
    dam = (num_dice * size_dice) + bonus;
  }
  else
  {
    dam = min_dice(num_dice, size_dice, min_dice_roll) + bonus;
  }
  if (IS_SET(metamagic, METAMAGIC_EMPOWER))
  {
    dam = (int)(dam * 1.5);
  }

  /* Store initial dice damage for Hunter's Precision reroll */
  int base_spell_dice_damage = dam;

  if (spellnum >= WARLOCK_POWER_START && spellnum <= WARLOCK_POWER_END)
  {
    if (HAS_FEAT(ch, FEAT_EPIC_ELDRITCH_MASTER))
      dam += dam / 2;
  }

  if (HAS_FEAT(ch, FEAT_ARCANE_BLOODLINE_ARCANA) && metamagic > 0)
    GET_DC_BONUS(ch) += 1;

  if (spellnum > 0 && spellnum < NUM_SPELLS)
  {
    if (HAS_FEAT(ch, FEAT_ENHANCED_SPELL_DAMAGE))
      dam += num_dice * HAS_FEAT(ch, FEAT_ENHANCED_SPELL_DAMAGE);
  }
  else if (spellnum >= WARLOCK_POWER_START && spellnum <= WARLOCK_POWER_END)
  {
    if (HAS_FEAT(ch, FEAT_IMPROVED_ELDRITCH_DAMAGE))
      dam += num_dice;
    if (HAS_FEAT(ch, FEAT_ADVANCED_ELDRITCH_DAMAGE))
      dam += num_dice;
    if (HAS_FEAT(ch, FEAT_GREATER_ELDRITCH_DAMAGE))
      dam += num_dice;
    if (HAS_FEAT(ch, FEAT_EPIC_ELDRITCH_DAMAGE))
      dam += num_dice;
    if (HAS_FEAT(ch, FEAT_ELDRITCH_MASTER))
      dam += num_dice;
  }
  else if (spellnum >= PSIONIC_POWER_START && spellnum <= PSIONIC_POWER_END)
  {
    if (HAS_FEAT(ch, FEAT_ENHANCED_POWER_DAMAGE))
      dam += num_dice * HAS_FEAT(ch, FEAT_ENHANCED_POWER_DAMAGE);

    if (HAS_FEAT(ch, FEAT_EPIC_POWER_DAMAGE))
      dam += num_dice * 3;
    // each rank of epic psionics increases psi power damage by 10%, or 20% if under psionic focus affect
    if (HAS_FEAT(ch, FEAT_EPIC_PSIONICS))
      dam = dam *
            (100 + (HAS_FEAT(ch, FEAT_EPIC_PSIONICS) *
                    (affected_by_spell(ch, PSIONIC_ABILITY_PSIONIC_FOCUS) ? 20 : 10))) /
            100;

    /* Mind Spike II Tier 2 perk - adds +1 damage die to Telepathy damage powers */
    if (psionic_powers[spellnum].power_type == TELEPATHY &&
        has_mind_spike_ii_bonus(ch, GET_AUGMENT_PSP(ch)))
    {
      dam += dice(1, size_dice);
    }
  }

  // vampire bonuses / penalties for feeding
  dam = dam * (10 + vampire_last_feeding_adjustment(ch)) / 10;

  if (HAS_FEAT(ch, FEAT_DRACONIC_BLOODLINE_ARCANA) &&
      element == draconic_heritage_energy_types[GET_BLOODLINE_SUBTYPE(ch)])
    dam += num_dice;

  /* Add divine spell power bonus for divine casters with Domain Master perks */
  if (!IS_NPC(ch) && is_divine_spellcasting_class(GET_CASTING_CLASS(ch)))
    dam += get_cleric_divine_spell_power_bonus(ch);

  /* Add wizard spell power bonus for arcane casters with Evoker perks */
  if (!IS_NPC(ch))
  {
    int casting_class = GET_CASTING_CLASS(ch);
    /* Check if casting class is arcane: wizard, sorcerer, summoner, bard, warlock */
    if (casting_class == CLASS_WIZARD || casting_class == CLASS_SORCERER ||
        casting_class == CLASS_SUMMONER || casting_class == CLASS_BARD ||
        casting_class == CLASS_WARLOCK)
    {
      dam += get_wizard_spell_power_bonus(ch);

      /* Apply elemental damage percentage bonus for elemental spells */
      int elem_bonus = get_wizard_elemental_damage_bonus(ch, element);
      if (elem_bonus > 0)
      {
        dam = dam * (100 + elem_bonus) / 100;
      }
    }
  }

  /* Add druid spell power bonus from Season's Herald perks */
  if (!IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_DRUID)
  {
    int spell_power_bonus = get_druid_spell_power_bonus(ch);
    if (spell_power_bonus > 0 && num_dice > 0)
    {
      dam += num_dice * spell_power_bonus;
    }

    /* Add elemental manipulation bonus dice for fire/cold/lightning/acid spells */
    if (element == DAM_FIRE || element == DAM_COLD || element == DAM_ELECTRIC ||
        element == DAM_ACID)
    {
      int elemental_dice = get_druid_elemental_damage_dice(ch);
      if (elemental_dice > 0)
      {
        dam += dice(elemental_dice, 6);
      }
    }

    /* Check for spell critical */
    if (check_druid_spell_critical(ch))
    {
      double crit_multiplier = get_druid_spell_critical_multiplier(ch);
      dam = (int)(dam * crit_multiplier);
      if (crit_multiplier >= 2.0)
        send_to_char(ch, "\tY[Spell Critical - Double Damage!]\tn\r\n");
      else
        send_to_char(ch, "\tY[Spell Critical!]\tn\r\n");
    }
  }

  if (spellnum == SPELL_LICH_TOUCH)
    dam = adjust_lich_touch_damage(victim, dam);

  damage_percent = MAX(0, MIN(100, damage_percent));
  if (damage_percent != 100)
    dam = dam * damage_percent / 100;

  if (spellnum == SPELL_CIRCLE_OF_DEATH && !IS_LIVING(victim))
  {
    act("You ignore the spell affect, as it only affects the living.", TRUE, ch, 0, victim,
        TO_VICT);
    act("$N ignores the spell affect, as it only affects the living.", TRUE, ch, 0, victim,
        TO_ROOM);
    return 1;
  }

  if (spellnum == SPELL_UNDEATH_TO_DEATH && !IS_UNDEAD(victim))
  {
    act("You ignore the spell affect, as it only affects undead.", TRUE, ch, 0, victim, TO_VICT);
    act("$N ignores the spell affect, as it only affects undead.", TRUE, ch, 0, victim, TO_ROOM);
    return 1;
  }

  if (process_iron_golem_immunity(ch, victim, element, dam))
    return 1;

  if (process_wood_golem_immunity(ch, victim, element, dam))
    return 1;

  // resistances to magic, message in mag_resistance
  if (dam && mag_resist && casttype != CAST_DEVICE)
  {
    if (process_iron_golem_immunity(ch, victim, element, dam) ||
        (HAS_FEAT(victim, FEAT_WOOD_GOLEM_IMMUNITY) && element == DAM_FIRE))
      ;
    else
    {
      if (is_spellnum_psionic(spellnum))
      {
        int pr_bonus = mag_resist_bonus;

        if (psionic_powers[spellnum].power_type == TELEPATHY)
          pr_bonus += get_psionic_piercing_will_bonus(ch);

        if (power_resistance(ch, victim, pr_bonus))
          return 0;
      }
      else
      {
        if (mag_resistance(ch, victim, mag_resist_bonus))
          return 0;
      }
    }
  }

  if (spellnum >= PSIONIC_POWER_START && spellnum <= PSIONIC_POWER_END)
  {
    switch (element)
    {
    case DAM_FIRE:
      if (affected_by_spell(ch, PSIONIC_ABILITY_PSIONIC_FOCUS) &&
          HAS_FEAT(ch, FEAT_ELEMENTAL_FOCUS_FIRE))
        bonus += num_dice;
      GET_DC_BONUS(ch)++;
      break;
    case DAM_ACID:
      if (affected_by_spell(ch, PSIONIC_ABILITY_PSIONIC_FOCUS) &&
          HAS_FEAT(ch, FEAT_ELEMENTAL_FOCUS_ACID))
        bonus += num_dice;
      GET_DC_BONUS(ch)++;
      break;
    case DAM_COLD:
      if (affected_by_spell(ch, PSIONIC_ABILITY_PSIONIC_FOCUS) &&
          HAS_FEAT(ch, FEAT_ELEMENTAL_FOCUS_COLD))
        bonus += num_dice;
      GET_DC_BONUS(ch)++;
      break;
    case DAM_SOUND:
      if (affected_by_spell(ch, PSIONIC_ABILITY_PSIONIC_FOCUS) &&
          HAS_FEAT(ch, FEAT_ELEMENTAL_FOCUS_SOUND))
        bonus += num_dice;
      GET_DC_BONUS(ch)++;
      break;
    case DAM_ELECTRIC:
      if (affected_by_spell(ch, PSIONIC_ABILITY_PSIONIC_FOCUS) &&
          HAS_FEAT(ch, FEAT_ELEMENTAL_FOCUS_ELECTRICITY))
        bonus += num_dice;
      GET_DC_BONUS(ch)++;
      break;
    default:
      break;
    }

    if (affected_by_spell(ch, PSIONIC_ABILITY_PSIONIC_FOCUS))
      dam = (int)(dam * 0.10);
  }

  // dwarven racial bonus to magic, gnomes to illusion
  int race_bonus = 0;

  if (element == DAM_POISON)
    race_bonus += get_poison_save_mod(ch, victim);

  /* Elemental Attunement I - bonus to saves vs elemental damage */
  if (!IS_NPC(victim) && (element == DAM_FIRE || element == DAM_COLD || element == DAM_ACID ||
                          element == DAM_ELECTRIC))
  {
    int elemental_attunement_rank = get_monk_elemental_attunement_i_rank(victim);
    race_bonus += elemental_attunement_rank;
  }

  /* Druid Nature's Focus - bonus to spell save DC */
  if (!IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_DRUID)
  {
    int druid_dc_bonus = get_druid_spell_dc_bonus(ch);
    if (druid_dc_bonus > 0)
    {
      dc_mod += druid_dc_bonus;
    }
  }

  if (is_spell_mind_affecting(spellnum))
  {
    if (victim && HAS_REAL_FEAT(victim, FEAT_STUBBORN_MIND))
      dc_mod -= 2;
    if (victim && HAS_REAL_FEAT(victim, FEAT_UNBREAKABLE_WILL))
      dc_mod -= 2 * HAS_REAL_FEAT(victim, FEAT_UNBREAKABLE_WILL);
    if (victim && HAS_REAL_FEAT(victim, FEAT_HONORBOUND))
      dc_mod -= 2;
    if (victim && has_perk(victim, PERK_FIGHTER_STALWART))
      dc_mod -= 2;
    if (victim && HAS_REAL_FEAT(victim, FEAT_HONORABLE_WILL))
      dc_mod -= CLASS_LEVEL(victim, CLASS_KNIGHT_OF_SOLAMNIA);
  }

  if (element == DAM_POISON && KNOWS_DISCOVERY(ch, ALC_DISC_CELESTIAL_POISONS))
    element = DAM_CELESTIAL_POISON;

  // figure saving throw for finger of death here, because it's not half damage
  if (spellnum == SPELL_FINGER_OF_DEATH)
  {
    if (savingthrow(ch, victim, save, race_bonus, casttype, level, NECROMANCY))
    {
      if (IS_SET(metamagic, METAMAGIC_MAXIMIZE))
      {
        dam = (18) + MIN(25, level);
      }
      else
      {
        dam = dice(3, 6) + MIN(25, level);
      }
    }
  }
  else if (spellnum == PSIONIC_DEADLY_FEAR)
  {
    GET_DC_BONUS(ch) += bonus;
    if (!savingthrow(ch, victim, save, race_bonus + dc_mod, SAVING_WILL, level, NOSCHOOL))
    {
      GET_DC_BONUS(ch) += bonus;
      if (savingthrow(ch, victim, save, race_bonus + dc_mod, SAVING_FORT, level, NOSCHOOL))
        dam = dice(3, 6);
      else
        dam = GET_HIT(victim) + 100;
    }
  }
  else if (spellnum == PSIONIC_PSYCHIC_CRUSH)
  {
    GET_DC_BONUS(ch) += bonus - 4;
    if (savingthrow(ch, victim, save, race_bonus + dc_mod, SAVING_WILL, level, NOSCHOOL))
      dam = dice(3 + bonus, 6);
    else
      dam = GET_HIT(victim) + 100;
  }
  else if (spellnum == PSIONIC_DISINTEGRATION)
  {
    // on a fort save, disintigrate will always do 5d6 damage
    if (savingthrow(ch, victim, save, race_bonus, savetype, level, NOSCHOOL))
      dam = dice(5, 6);
    // otherwise we'll let things proceeed as normal
  }
  else if (spellnum == PSIONIC_RECALL_DEATH)
  {
    if (savingthrow(ch, victim, save, race_bonus + dc_mod, savetype, level, NOSCHOOL))
      dam = dice(5, 6);
    else
      dam = GET_HIT(victim) + 100;
  }
  else if (spellnum == WARLOCK_ELDRITCH_CHAIN)
    dam /= 2;
  else if (spellnum == WARLOCK_CRITICAL_ELDRITCH_BLAST)
    dam *= 2;
  else if (dam && (save != -1))
  {
    // saving throw for half damage if applies
    if (savingthrow(ch, victim, save, race_bonus + dc_mod, casttype, level, spell_school))
    {
      if (save_negates ||
          ((!IS_NPC(victim)) && save != SAVING_REFL && (HAS_FEAT(victim, FEAT_STALWART))))
      {
        dam = 0;
      }
      else
      {
        if ((!IS_NPC(victim)) && save == SAVING_REFL && // evasion
            (HAS_FEAT(victim, FEAT_EVASION) || (HAS_FEAT(victim, FEAT_IMPROVED_EVASION))))
          dam /= 2;
        dam /= 2;
      }
    }
    else if ((!IS_NPC(victim)) && save == SAVING_REFL && // evasion
             (HAS_FEAT(victim, FEAT_IMPROVED_EVASION)))
      dam /= 2;
  }

  if (IS_SET(spell_info[spellnum].routines, MAG_AREAS))
    dam = adjust_area_damage_for_spell_wards(victim, dam);

  /* blinking between prime and ethereal planes - 20% dodge AoE spells */
  if (IS_SET(spell_info[spellnum].routines, MAG_AREAS) && AFF_FLAGGED(victim, AFF_BLINKING) &&
      rand_number(1, 100) <= 20)
  {
    act("$n watches as $N blinks out of existence to avoid the spell!", FALSE, ch, NULL, victim,
        TO_NOTVICT);
    act("You watch as $N briefly blinks out of existence to avoid your spell!", FALSE, ch, NULL,
        victim, TO_CHAR);
    act("You quickly blink out of existence avoiding the harmful spell from $n!", FALSE, ch, NULL,
        victim, TO_VICT);
    return 0;
  }

  /* surprise spell feat */
  if (HAS_FEAT(ch, FEAT_SURPRISE_SPELLS) &&
      (!KNOWS_DISCOVERY(victim, ALC_DISC_PRESERVE_ORGANS) || dice(1, 4) > 1) &&
      (compute_concealment(victim, ch) == 0) &&
      ((AFF_FLAGGED(victim, AFF_FLAT_FOOTED)) /* Flat-footed */
       || !(has_dex_bonus_to_ac(ch, victim))  /* No dex bonus to ac */
       || is_flanked(ch, victim)              /* Flanked */
       ))
  {
    dam += dice(HAS_FEAT(ch, FEAT_SNEAK_ATTACK), 6);

    send_to_char(ch, "[\tDSURPRISE SPELL\tn] ");
    send_to_char(victim, "[\tRSURPRISE SPELL\tn] ");
  }

  dam = dam * get_spell_potency_bonus(ch) / 100;

  /* Check for Spell Critical - arcane casters with Evoker perk */
  if (!IS_NPC(ch) && dam > 0)
  {
    int casting_class = GET_CASTING_CLASS(ch);
    /* Check if casting class is arcane: wizard, sorcerer, summoner, bard, warlock */
    if (casting_class == CLASS_WIZARD || casting_class == CLASS_SORCERER ||
        casting_class == CLASS_SUMMONER || casting_class == CLASS_BARD ||
        casting_class == CLASS_WARLOCK)
    {
      int crit_chance = get_wizard_spell_critical_chance(ch);
      if (crit_chance > 0 && rand_number(1, 100) <= crit_chance)
      {
        int multiplier = get_wizard_spell_critical_multiplier(ch);
        dam = (dam * multiplier) / 100;
        send_to_char(
            ch, "\tY[\tWCRITICAL SPELL!\tY] Your spell strikes with devastating power!\tn\r\n");
      }

      /* Arcane Annihilation: +3d6 damage */
      int annihilation_dice = get_arcane_annihilation_bonus_dice(ch);
      if (annihilation_dice > 0)
      {
        dam += dice(annihilation_dice, 6);
      }
    }
  }

  if (!element) // want to make sure all spells have some sort of damage category
    log("SYSERR: %d is lacking DAM_", spellnum);
  if (element == DAM_NEGATIVE && IS_UNDEAD(victim))
  {
    // Undead are healed by negative energy
    const int heal_amount = MIN(GET_MAX_HIT(victim) - GET_HIT(victim), dam);
    GET_HIT(victim) += heal_amount;
    return (0);
  }
  else
  {
    /* Hunter's Precision: reroll spell damage and keep the higher result */
    if (!IS_NPC(ch) && num_dice > 0)
    {
      int precision_chance = get_inquisitor_hunters_precision_chance(ch);
      if (precision_chance > 0 && rand_number(1, 100) <= precision_chance)
      {
        int reroll_base = 0;

        /* Reroll the base dice damage (with same metamagic modifiers) */
        if (IS_SET(metamagic, METAMAGIC_MAXIMIZE))
        {
          reroll_base = (num_dice * size_dice) + bonus;
        }
        else
        {
          reroll_base = min_dice(num_dice, size_dice, min_dice_roll) + bonus;
        }

        if (IS_SET(metamagic, METAMAGIC_EMPOWER))
        {
          reroll_base = (int)(reroll_base * 1.5);
        }

        /* If reroll is better, replace base damage and recalculate total */
        if (reroll_base > base_spell_dice_damage)
        {
          dam = dam - base_spell_dice_damage + reroll_base;
          send_to_char(ch, "\tMYour hunter's precision maximizes your spell's power!\tn\r\n");
        }
      }
    }

    /* Bard Spellsinger: Crescendo - add sonic damage once per target for this cast. */
    apply_crescendo = !IS_NPC(ch) && GET_CRESCENDO_DICE(ch) > 0 &&
                      GET_CRESCENDO_CAST_SERIAL(ch) != 0 &&
                      GET_CRESCENDO_LAST_CAST_SERIAL(victim) != GET_CRESCENDO_CAST_SERIAL(ch);
    if (apply_crescendo)
    {
      GET_CRESCENDO_LAST_CAST_SERIAL(victim) = GET_CRESCENDO_CAST_SERIAL(ch);
      crescendo_sonic_dam = dice(GET_CRESCENDO_DICE(ch), 6);
    }

    hit_before = GET_HIT(victim);
    caster_handle = domain_event_character_handle(ch);
    victim_handle = domain_event_character_handle(victim);
    caster_room = IN_ROOM(ch);
    victim_room = IN_ROOM(victim);
    result = damage(ch, victim, dam, spellnum, element, FALSE);
    if (!combat_state_character_context_valid(caster_handle, caster_room) ||
        !combat_state_character_context_valid(victim_handle, victim_room))
      return result;

    if (spellnum == SPELL_LAVA_BURST && result != -1 &&
        lava_burst_should_ignite(result, hit_before, GET_HIT(victim),
                                 AFF_FLAGGED(victim, AFF_ON_FIRE)))
    {
      struct affected_type burning;

      new_affect(&burning);
      burning.spell = SPELL_LAVA_BURST;
      burning.duration = 5;
      SET_BIT_AR(burning.bitvector, AFF_ON_FIRE);
      affect_to_char(victim, &burning);
      send_to_char(victim, "Molten lava clings to you and continues to burn!\r\n");
      act("Molten lava clings to $n and continues to burn!", FALSE, victim, NULL, NULL, TO_ROOM);
    }

    if (spellnum == SPELL_THUNDER_LANCE && result != -1)
    {
      bool shattered;

      shattered = FALSE;
      if (affected_by_spell(victim, SPELL_MINOR_GLOBE))
      {
        affect_from_char(victim, SPELL_MINOR_GLOBE);
        shattered = TRUE;
      }
      if (affected_by_spell(victim, SPELL_RESIST_ENERGY))
      {
        affect_from_char(victim, SPELL_RESIST_ENERGY);
        shattered = TRUE;
      }
      if (affected_by_spell(victim, SPELL_PROTECTION_FROM_ENERGY))
      {
        affect_from_char(victim, SPELL_PROTECTION_FROM_ENERGY);
        shattered = TRUE;
      }
      if (shattered)
      {
        act("The thunder lance shatters $N's lesser protective magic!", FALSE, ch, NULL, victim,
            TO_CHAR);
        act("The thunder lance shatters your lesser protective magic!", FALSE, ch, NULL, victim,
            TO_VICT);
      }
    }

    /* Apply Crescendo sonic damage as additional damage */
    if (crescendo_sonic_dam > 0)
    {
#ifdef LUMINARI_CUTEST
      bard_crescendo_damage_applications++;
#endif
      damage(ch, victim, crescendo_sonic_dam, spellnum, DAM_SOUND, FALSE);
    }

    /* Shard Volley: crystal shard gains +1 projectile when augmented by ≥2 PSP */
    if (spellnum == PSIONIC_CRYSTAL_SHARD &&
        should_add_extra_shard_projectile(ch, GET_AUGMENT_PSP(ch)))
    {
      if (attack_roll(ch, victim, ATTACK_TYPE_PSIONICS, TRUE, 0))
      {
        int extra_dam = min_dice(num_dice, size_dice, min_dice_roll) + bonus;
        damage(ch, victim, extra_dam, spellnum, element, FALSE);
        send_to_char(ch, "\tM[Shard Volley] An additional shard strikes true!\tn\r\n");
      }
    }

    /* Shardstorm Option 2: Augmented AoE Mode for Crystal Shard */
    if (spellnum == PSIONIC_CRYSTAL_SHARD && !IS_NPC(ch) && has_shardstorm(ch) &&
        GET_AUGMENT_PSP(ch) >= 4)
    {
      /* Convert to AoE: hit all enemies in the room */
      struct char_data *tch_aoe, *next_tch;
      int aoe_count = 0;
      send_to_char(ch, "\tM[Shardstorm] Crystal shards explode in all directions!\tn\r\n");
      for (tch_aoe = world[IN_ROOM(ch)].people; tch_aoe; tch_aoe = next_tch)
      {
        next_tch = tch_aoe->next_in_room;
        if (tch_aoe == ch)
          continue;
        /* Skip charmed, sleeping, or dead targets */
        if (AFF_FLAGGED(tch_aoe, AFF_CHARM) || !AWAKE(tch_aoe) || GET_POS(tch_aoe) <= POS_DEAD)
          continue;
        if (attack_roll(ch, tch_aoe, ATTACK_TYPE_PSIONICS, TRUE, 0))
        {
          int aoe_dam = dice(num_dice, size_dice) + bonus;
          damage(ch, tch_aoe, aoe_dam, spellnum, element, FALSE);
          aoe_count++;
          /* Apply bleed rider: Fortitude save negates */
          if (!savingthrow(ch, tch_aoe, SAVING_FORT, 0, casttype, level, NOSCHOOL))
          {
            struct affected_type af;
            memset(&af, 0, sizeof(af));
            af.spell = PSIONIC_CRYSTAL_SHARD;
            af.duration = 10;
            af.modifier = 1;
            af.location = APPLY_NONE;
            SET_BIT_AR(af.bitvector, AFF_BLEED);
            affect_to_char(tch_aoe, &af);
            send_to_char(tch_aoe, "\tRYou begin bleeding from the shards!\tn\r\n");
          }
        }
      }
      if (aoe_count > 0)
        send_to_char(ch, "\tM[Shardstorm] %d targets struck!\tn\r\n", aoe_count);
      return 0; /* Already handled damage and riders */
    }
    /* Single-target Shardstorm rider for non-augmented or Swarm */
    if (!IS_NPC(ch) && has_shardstorm(ch) && dam > 0 && result != -1 &&
        spellnum == PSIONIC_CRYSTAL_SHARD && GET_AUGMENT_PSP(ch) < 4)
    {
      /* Fortitude save negates bleed rider */
      if (!savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, NOSCHOOL))
      {
        struct affected_type af;
        memset(&af, 0, sizeof(af));
        af.spell = PSIONIC_CRYSTAL_SHARD;
        af.duration = 10;
        af.modifier = 1;
        af.location = APPLY_NONE;
        SET_BIT_AR(af.bitvector, AFF_BLEED);
        affect_to_char(victim, &af);
        send_to_char(ch, "\tM[Shardstorm] Bleeding rider takes hold!\tn\r\n");
        send_to_char(victim, "\tRYou begin bleeding from the shards!\tn\r\n");
      }
      else
      {
        send_to_char(ch, "Your target resists the Shardstorm rider.\r\n");
      }
    }
    else if (spellnum == PSIONIC_SWARM_OF_CRYSTALS && !IS_NPC(ch) && has_shardstorm(ch) &&
             dam > 0 && result != -1)
    {
      /* Reflex save negates attack penalty rider */
      if (!savingthrow(ch, victim, SAVING_REFL, 0, casttype, level, NOSCHOOL))
      {
        struct affected_type af;
        memset(&af, 0, sizeof(af));
        af.spell = PSIONIC_SWARM_OF_CRYSTALS;
        af.duration = 10;
        af.modifier = -2;
        af.location = APPLY_HITROLL;
        af.bonus_type = BONUS_TYPE_CIRCUMSTANCE;
        affect_to_char(victim, &af);
        send_to_char(ch, "\tM[Shardstorm] Crystalline barrage hampers attacks!\tn\r\n");
        send_to_char(victim, "\tYShards hamper your ability to strike!\tn\r\n");
      }
      else
      {
        send_to_char(ch, "Targets resist the Shardstorm rider.\r\n");
      }
    }

    /* Psychic Sundering: telepathy damage inflicts vulnerability debuff */
    if (is_spellnum_psionic(spellnum) && psionic_powers[spellnum].power_type == TELEPATHY &&
        has_psychic_sundering(ch) && dam > 0 && result != -1)
    {
      apply_psychic_sundering_debuff(ch, victim);
    }

    /* Absolute Geas: telepathy powers have 10% chance to apply debuffs */
    if (is_spellnum_psionic(spellnum) && psionic_powers[spellnum].power_type == TELEPATHY &&
        has_psionic_absolute_geas(ch) && dam > 0 && result != -1)
    {
      apply_absolute_geas_debuffs(ch, victim, GET_PSIONIC_LEVEL(ch));
    }

    /* Storm Caller: Lightning spells have 25% chance to hit again at half damage */
    if (!IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_DRUID && has_druid_storm_caller(ch) &&
        element == DAM_ELECTRIC && dam > 0 && rand_number(1, 100) <= 25)
    {
      int storm_dam = dam / 2;
      if (storm_dam > 0)
      {
        send_to_char(ch, "\tC[Storm Caller] Lightning arcs again!\tn\r\n");
        send_to_char(victim, "\tC[Storm Caller] Lightning arcs to strike you again!\tn\r\n");
        damage(ch, victim, storm_dam, spellnum, element, FALSE);
      }
    }

    return result;
  }
}

int mag_damage(int level, struct char_data *ch, struct char_data *victim, struct obj_data *wpn,
               int spellnum, int metamagic, int savetype, int casttype)
{
  return mag_damage_scaled(level, ch, victim, wpn, spellnum, metamagic, savetype, casttype, 100);
}
/* Affect durations are combat rounds and update once per PULSE_VIOLENCE. */

static bool passed_poison_checks(struct char_data *ch, struct char_data *victim, int casttype,
                                 int level)
{
  if (!can_poison(victim))
  {
    send_to_char(ch, "Your opponent doesn't seem susceptible to poison.\r\n");
    return true;
  }
  if (casttype != CAST_INNATE && casttype != CAST_DEVICE && mag_resistance(ch, victim, 0))
    return true;
  int bonus = get_poison_save_mod(ch, victim);
  if (savingthrow(ch, victim, SAVING_FORT, bonus, casttype, level, ENCHANTMENT))
  {
    send_to_char(ch, "Your victim seems to resist the poison!\r\n");
    return true;
  }
  return false;
}

/* all spells, spell-like affects, alchemy, psionics, etc that puts on an affect should be going through here */
void mag_affects(int level, struct char_data *ch, struct char_data *victim, struct obj_data *wpn,
                 int spellnum, int savetype, int casttype, int metamagic)
{
  mag_affects_full(level, ch, victim, wpn, spellnum, savetype, casttype, metamagic, false);
}


void mag_affects_full(int level, struct char_data *ch, struct char_data *victim,
                      struct obj_data *wpn, int spellnum, int savetype, int casttype, int metamagic,
                      bool recursive_call)
{
  struct affected_type af[MAX_SPELL_AFFECTS];
  int supplied_level = level;
  bool accum_affect = FALSE, accum_duration = FALSE;
  const char *to_vict = NULL, *to_room = NULL, *to_caster = NULL;
  int i, j, x, spell_school = NOSCHOOL, dc_mod = 0;
  int enchantment_bonus = 0, illusion_bonus = 0, paralysis_bonus = 0, success = 0, misc_bonus = 0;
  /* bool is_mind_affect = FALSE; */ /* Unused variable - only assigned, never read */
  struct damage_reduction_type *new_dr = NULL, *dr = NULL, *temp = NULL, *next_dr = NULL;
  bool is_immune_sleep = FALSE;
  bool is_immune_to_ability_drain = FALSE;

  if (victim == NULL || ch == NULL)
    return;

  if (ARCANE_LEVEL(ch) > 0)
  {
    if (IS_GOOD(ch))
      level += weather_info.moons.solinari_lv;
    else if (IS_NEUTRAL(ch))
      level += weather_info.moons.lunitari_lv;
    else
      level += weather_info.moons.nuitari_lv;
  }

  /* Beast Master: Shared Spells perk - beneficial spells cast on ranger also affect companion
   * Only shares non-violent (beneficial) spells cast on self to animal companions.
   * Uses recursive_call flag to prevent infinite loops when applying to companion.
   */
  if (!recursive_call && !IS_NPC(ch) && has_shared_spells(ch) && ch == victim &&
      !spell_info[spellnum].violent)
  {
    struct follow_type *fol;
    for (fol = ch->followers; fol; fol = fol->next)
    {
      /* Check for animal companion: must be NPC, have MOB_C_ANIMAL flag, and be charmed */
      if (IS_NPC(fol->follower) && MOB_FLAGGED(fol->follower, MOB_C_ANIMAL) &&
          AFF_FLAGGED(fol->follower, AFF_CHARM))
      {
        mag_affects_full(level, ch, fol->follower, wpn, spellnum, savetype, casttype, metamagic,
                         true);
        send_to_char(ch, "\tG[Shared Spells: Companion buffed]\tn ");
      }
    }
  }

  if (spell_info[spellnum].violent)
    if (HAS_FEAT(ch, FEAT_ARCANE_BLOODLINE_ARCANA) && metamagic > 0)
      GET_DC_BONUS(ch) += 1;

  if (is_spell_mind_affecting(spellnum))
  {
    if (victim && HAS_REAL_FEAT(victim, FEAT_STUBBORN_MIND))
      dc_mod -= 2;
    if (victim && HAS_REAL_FEAT(victim, FEAT_HONORBOUND))
      dc_mod -= 2;
    if (victim && HAS_REAL_FEAT(victim, FEAT_HONORABLE_WILL))
      dc_mod -= CLASS_LEVEL(victim, CLASS_KNIGHT_OF_SOLAMNIA);
  }

  /* Hive Commander perk: victim marked grants +3 DC bonus to further Telepathy powers */
  if (ch && victim && is_spellnum_psionic(spellnum) &&
      psionic_powers[spellnum].power_type == TELEPATHY &&
      affected_by_spell(victim, SPELL_HIVE_COMMANDER_MARK))
  {
    dc_mod += 3;
  }

  /* elven drow resistance to certain enchantments such as sleep */
  if (HAS_FEAT(victim, FEAT_SLEEP_ENCHANTMENT_IMMUNITY))
  {
    is_immune_sleep = TRUE;
  }
  if (HAS_REAL_FEAT(victim, FEAT_ESSENCE_OF_UNDEATH))
  {
    is_immune_sleep = TRUE;
    is_immune_to_ability_drain = TRUE;
  }

  for (i = 0; i < MAX_SPELL_AFFECTS; i++)
  { // init affect array
    new_affect(&(af[i]));
    af[i].spell = spellnum;
  }

  /* caster level is used for calculating bonuses - be aware that certain
     cast types coming in here are not even related to magic (hack) */
  level = resolve_affect_cast_level(ch, spellnum, supplied_level, level, casttype);

  /* various bonus/penalty; added IS_NPC check to prevent NPCs from getting incorrect bonuses,
   * since RACE_TYPE_HUMAN = RACE_ELF, etc. -Nashak */
  if (!IS_NPC(ch))
  {
    switch (GET_RACE(ch))
    {                /* caster */
    case RACE_GNOME: // illusions
    default:
      break;
    }

    /* racial victim resistance */
    switch (GET_RACE(victim))
    { /* target */
    case RACE_H_ELF:
    case RACE_DROW:
    case RACE_ELF:          // enchantments
    case RACE_ARCANA_GOLEM: // enchantments, penalty
    case RACE_GNOME:        // illusions
    default:
      break;
    }
  }

  /* we are putting some feats here that affect either bonus/penalties to checks */
  /* caster / ch */
  if (HAS_FEAT(ch, FEAT_ILLUSION_AFFINITY))
  {
    illusion_bonus -= 2; /* gnome */
  }
  /* target / victim */
  if (HAS_FEAT(victim, FEAT_STILL_MIND))
  {
    enchantment_bonus += 2;
  }
  if (HAS_FEAT(victim, FEAT_RESISTANCE_TO_ENCHANTMENTS))
  {
    enchantment_bonus += 2; /* elf, drow, etc */
  }
  if (HAS_FEAT(victim, FEAT_ENCHANTMENT_VULNERABILITY))
  {
    enchantment_bonus -= 2; /* arcana golem */
  }
  if (HAS_FEAT(victim, FEAT_RESISTANCE_TO_ILLUSIONS))
  {
    illusion_bonus += 2; /* gnome */
  }
  if (HAS_FEAT(victim, FEAT_PARALYSIS_RESIST))
  {
    paralysis_bonus += 4; /* duergar*/
  }

  illusion_bonus += GET_RESISTANCES(victim, DAM_ILLUSION);
  enchantment_bonus += GET_RESISTANCES(victim, DAM_MENTAL);

  /****/

  /* note, hopefully we have calculated the proper level for this spell
     in call_magic() */

  spell_school = spell_info[spellnum].schoolOfMagic;

  if (is_poison_spell(spellnum))
    if (passed_poison_checks(ch, victim, casttype, level))
      return;

  switch (spellnum)
  {
    // poisons

  case POISON_TYPE_SCORPION_WEAK:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_CON;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 2));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_SCORPION_NORMAL:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_CON;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 4));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_SCORPION_STRONG:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_CON;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 6));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_SNAKE_WEAK:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_STR;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 2));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_SNAKE_NORMAL:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_STR;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 4));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_SNAKE_STRONG:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_STR;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 6));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_SPIDER_WEAK:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_DEX;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 2));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_SPIDER_NORMAL:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_DEX;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 4));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_SPIDER_STRONG:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_DEX;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 6));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_CENTIPEDE_WEAK:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_INT;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 2));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_CENTIPEDE_NORMAL:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_INT;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 4));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_CENTIPEDE_STRONG:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_INT;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 6));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;


  case POISON_TYPE_WASP_WEAK:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_WIS;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 2));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_WASP_NORMAL:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_WIS;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 4));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_WASP_STRONG:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_WIS;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 6));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_FUNGAL_WEAK:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_CHA;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 2));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_FUNGAL_NORMAL:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_CHA;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 4));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_FUNGAL_STRONG:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_CHA;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 6));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;


  case POISON_TYPE_DROW_WEAK:
    if (!can_stun(victim) || !can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].duration = dice(1, 3);
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    SET_BIT_AR(af[0].bitvector, AFF_STUN);
    to_vict = "The poison stuns you.";
    to_room = "$n looks stunned.";
    accum_duration = TRUE;
    break;

  case POISON_TYPE_DROW_NORMAL:
    if (!can_stun(victim) || !can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 2, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].duration = dice(1, 3) + 1;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    SET_BIT_AR(af[0].bitvector, AFF_STUN);
    to_vict = "The poison stuns you.";
    to_room = "$n looks stunned.";
    accum_duration = TRUE;
    break;

  case POISON_TYPE_DROW_STRONG:
    if (!can_stun(victim) || !can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 4, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].duration = dice(1, 3) + 2;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    SET_BIT_AR(af[0].bitvector, AFF_STUN);
    to_vict = "The poison stuns you.";
    to_room = "$n looks stunned.";
    accum_duration = TRUE;
    break;

  case POISON_TYPE_WYVERN:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_STR;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 4));
    af[1].location = APPLY_CON;
    af[1].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[1].duration = (int)(af[1].duration * 1.5);
    af[1].modifier = -(dice(1, 4));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_PURPLE_WORM:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_STR;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 4));
    af[1].location = APPLY_CON;
    af[1].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[1].duration = (int)(af[1].duration * 1.5);
    af[1].modifier = -(dice(1, 6));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case POISON_TYPE_COCKATRICE:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_DEX;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 3));
    af[1].location = APPLY_CON;
    af[1].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[1].duration = (int)(af[1].duration * 1.5);
    af[1].modifier = -(dice(1, 3));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    if (can_stun(victim))
    {
      af[2].duration = dice(1, 3);
      if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
        af[2].duration = (int)(af[2].duration * 1.5);
      SET_BIT_AR(af[2].bitvector, AFF_STUN);
      to_vict = "The poison stuns you.";
      to_room = "$n looks stunned.";
    }
    accum_duration = TRUE;
    break;

  case POISON_TYPE_KAPAK:
    if (!can_poison(victim) ||
        savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_DEX;
    af[0].duration = 10;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -(dice(1, 6));
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    accum_duration = TRUE;
    break;

    // misc

  case MOB_ABILITY_CORRUPTION:
    if (savingthrow_full(ch, victim, SAVING_FORT, 0, casttype, level, ENCHANTMENT, spellnum))
    {
      return;
    }
    af[0].location = APPLY_DEX;
    af[0].duration = 1;
    af[0].modifier = -2;
    af[1].location = APPLY_CON;
    af[1].duration = 1;
    af[1].modifier = -2;
    af[1].location = APPLY_DEX;
    af[1].duration = 1;
    af[1].modifier = -2;
    to_vict = "You feel corruption tearing apart your very essence.";
    to_room = "$n looks seriously ill!";
    break;

  case SPELL_MINOR_RAPID_BUFF:
    if (GET_LEVEL(ch) > 10)
    {
      send_to_char(ch, "This has no effect on those higher than level 10.\r\n");
      return;
    }
    af[0].location = APPLY_SPECIAL;
    af[0].duration = 30;
    af[0].modifier = 0;
    SET_BIT_AR(af[0].bitvector, AFF_RAPID_BUFF);
    break;

  case SPELL_RAPID_BUFF:
    if (GET_LEVEL(ch) > 20)
    {
      send_to_char(ch, "This has no effect on those higher than level 20.\r\n");
      return;
    }
    af[0].location = APPLY_SPECIAL;
    af[0].duration = 30;
    af[0].modifier = 0;
    SET_BIT_AR(af[0].bitvector, AFF_RAPID_BUFF);
    break;

  case SPELL_GREATER_RAPID_BUFF:
    af[0].location = APPLY_SPECIAL;
    af[0].duration = 30;
    af[0].modifier = 0;
    SET_BIT_AR(af[0].bitvector, AFF_RAPID_BUFF);
    break;

    // psionic powers 1st

  case PSIONIC_BROKER:

    // we need to correct the psp cost below, because the power only
    // benefits from 2 augment points at a time.

    af[0].location = APPLY_SKILL;
    af[0].duration = level;
    af[0].modifier = 2 + (GET_AUGMENT_PSP(ch) / 2);
    af[0].specific = ABILITY_DIPLOMACY;

    af[1].location = APPLY_SKILL;
    af[1].duration = level;
    af[1].modifier = 2 + (GET_AUGMENT_PSP(ch) / 2);
    af[1].specific = ABILITY_APPRAISE;

    accum_duration = FALSE;
    to_vict = "Your dipomatic and appraising abilities have been enhanced.";
    break;

  case PSIONIC_CALL_TO_MIND:

    // we need to correct the psp cost below, because the power only
    // benefits from 2 augment points at a time.

    af[0].location = APPLY_SKILL;
    af[0].duration = level;
    af[0].modifier = 4 + (GET_AUGMENT_PSP(ch) / 2);
    af[0].specific = ABILITY_LORE;

    to_vict = "Your knowledge and lore expertise have been enhanced.";
    break;

  case PSIONIC_CATFALL:
    af[0].location = APPLY_DEX;
    af[0].duration = 120;
    af[0].modifier = 2;
    SET_BIT_AR(af[0].bitvector, AFF_SAFEFALL);
    to_vict = "You gain the ability to fall safely like a cat.";
    break;

  case PSIONIC_DECELERATION:

    // we need to correct the psp cost below, because the power only
    // benefits from 2 augment points at a time.

    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    if (GET_SIZE(victim) > (SIZE_MEDIUM + (GET_AUGMENT_PSP(ch) / 2)))
    {
      send_to_char(ch, "Your attempt to decelerate your foe fails, as they are too large.\r\n");

      return;
    }
    if (power_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, NOSCHOOL))
      return;
    af[0].location = APPLY_DEX;
    af[0].duration = level * 12;
    af[0].modifier = -2;
    to_room = "$N starts to move much more slowly.";
    to_vict = "You start to move much more slowly.";
    break;

  case PSIONIC_DEMORALIZE:

    // we need to correct the psp cost below, because the power only
    // benefits from 2 augment points at a time.

    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;

    if (is_immune_fear(ch, victim, TRUE))
      return;
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;
    if (power_resistance(ch, victim, get_psionic_piercing_will_bonus(ch)))
      return;
    if (savingthrow(ch, victim, SAVING_WILL,
                    dc_mod + (affected_by_aura_of_cowardice(victim) ? -4 : 0), casttype, level,
                    NOSCHOOL))
      return;
    af[0].location = APPLY_WIS;
    af[0].duration = level * 12;
    af[0].modifier = -1;
    SET_BIT_AR(af[0].bitvector, AFF_SHAKEN);
    to_room = "$N looks shaken and demoralized.";
    to_vict = "You feel shaken and demoralized.";
    break;

  case PSIONIC_FORCE_SCREEN:
    if (affected_by_spell(ch, PSIONIC_FORCE_SCREEN) && ch == victim)
    {
      send_to_char(
          ch, "This power can't stack.  Use the revoke command if you wish to replace it.\r\n");
      return;
    }

    // we need to correct the psp cost below, because the power only
    // benefits from 2 augment points at a time.
    af[0].location = APPLY_AC_NEW;
    af[0].bonus_type = BONUS_TYPE_SHIELD;
    af[0].duration = level * 12;
    af[0].duration += (af[0].duration * get_force_screen_duration_bonus(ch)) / 100;
    af[0].modifier = 4 + (GET_AUGMENT_PSP(ch) / 4);
    af[0].modifier += get_force_screen_ac_bonus(ch);
    /* Force Aegis: +3 AC vs ranged/spells */
    af[0].modifier += get_force_aegis_ranged_ac_bonus(ch);

    /* Deflective Screen: +2 Reflex while active */
    if (has_deflective_screen(ch))
    {
      af[1].location = APPLY_SAVING_REFL;
      af[1].bonus_type = BONUS_TYPE_RESISTANCE;
      af[1].duration = af[0].duration;
      af[1].modifier = get_deflective_screen_reflex_bonus(ch);
    }

    /* Force Aegis: grant temp HP = manifester level */
    if (has_force_aegis(ch))
    {
      int temp_hp = get_force_aegis_temp_hp_bonus(ch);
      GET_HIT(ch) += temp_hp;
      send_to_char(ch, "You gain %d temporary hit points!\r\n", temp_hp);
    }

    accum_duration = accum_affect = FALSE;
    to_vict = "You feel an invisible shield of force appear in front of you.";
    break;

  case PSIONIC_FORTIFY:

    // we need to correct the psp cost below, because the power only
    // benefits from 2 augment points at a time.

    af[0].location = APPLY_SAVING_FORT;
    af[0].bonus_type = BONUS_TYPE_RESISTANCE;
    af[0].duration = level * 12;
    af[0].modifier = 2 + (GET_AUGMENT_PSP(ch) / 2);

    af[1].location = APPLY_SAVING_WILL;
    af[1].bonus_type = BONUS_TYPE_RESISTANCE;
    af[1].duration = level * 12;
    af[1].modifier = 2 + (GET_AUGMENT_PSP(ch) / 2);

    af[2].location = APPLY_SAVING_REFL;
    af[2].bonus_type = BONUS_TYPE_RESISTANCE;
    af[2].duration = level * 12;
    af[2].modifier = 2 + (GET_AUGMENT_PSP(ch) / 2);

    accum_duration = FALSE;
    to_vict = "You feel your resistances become fortified.";
    break;

  case PSIONIC_INERTIAL_ARMOR:
    if (affected_by_spell(ch, PSIONIC_INERTIAL_ARMOR) && ch == victim)
    {
      send_to_char(
          ch, "This power can't stack.  Use the revoke command if you wish to replace it.\r\n");
      return;
    }

    // we need to correct the psp cost below, because the power only
    // benefits from 2 augment points at a time.

    af[0].location = APPLY_AC_NEW;
    af[0].bonus_type = BONUS_TYPE_ARMOR;
    af[0].duration = level * 600;
    af[0].duration += (af[0].duration * get_force_screen_duration_bonus(ch)) / 100;
    af[0].modifier = 4 + (GET_AUGMENT_PSP(ch) / 2);
    af[0].modifier += get_force_screen_ac_bonus(ch);
    /* Force Aegis: +3 AC vs ranged/spells */
    af[0].modifier += get_force_aegis_ranged_ac_bonus(ch);

    /* Deflective Screen: +2 Reflex while active */
    if (has_deflective_screen(ch))
    {
      af[1].location = APPLY_SAVING_REFL;
      af[1].bonus_type = BONUS_TYPE_RESISTANCE;
      af[1].duration = af[0].duration;
      af[1].modifier = get_deflective_screen_reflex_bonus(ch);
    }

    /* Force Aegis: grant temp HP = manifester level */
    if (has_force_aegis(ch))
    {
      int temp_hp = get_force_aegis_temp_hp_bonus(ch);
      GET_HIT(ch) += temp_hp;
      send_to_char(ch, "You gain %d temporary hit points!\r\n", temp_hp);
    }

    accum_duration = accum_affect = FALSE;
    to_vict = "You feel an invisible armor of force surround you.";
    break;

  case PSIONIC_INEVITABLE_STRIKE:

    af[0].location = APPLY_HITROLL;
    af[0].bonus_type = BONUS_TYPE_INSIGHT;
    af[0].duration = 600;
    af[0].modifier = MIN(25, 20 + (GET_AUGMENT_PSP(ch) * 2));

    accum_duration = FALSE;
    to_vict = "You feel your hand-eye coordination and accuracy soar!";
    break;

  case PSIONIC_DEFENSIVE_PRECOGNITION:
    if (affected_by_spell(ch, PSIONIC_OFFENSIVE_PRECOGNITION))
    {
      send_to_char(ch, "You are already benefitting from a precognition effect.\r\n");
      return;
    }

    // we need to correct the psp cost below, because the power only
    // benefits from 3 augment points at a time.

    af[0].location = APPLY_AC_NEW;
    af[0].bonus_type = BONUS_TYPE_INSIGHT;
    af[0].duration = 10 + level;
    af[0].modifier = 2 + (GET_AUGMENT_PSP(ch) / 3);

    af[1].location = APPLY_SAVING_WILL;
    af[1].bonus_type = BONUS_TYPE_INSIGHT;
    af[1].duration = 10 + level;
    af[1].modifier = 2 + (GET_AUGMENT_PSP(ch) / 3);

    af[2].location = APPLY_SAVING_FORT;
    af[2].bonus_type = BONUS_TYPE_INSIGHT;
    af[2].duration = 10 + level;
    af[2].modifier = 2 + (GET_AUGMENT_PSP(ch) / 3);

    af[3].location = APPLY_SAVING_REFL;
    af[3].bonus_type = BONUS_TYPE_INSIGHT;
    af[3].duration = 10 + level;
    af[3].modifier = 2 + (GET_AUGMENT_PSP(ch) / 3);

    accum_affect = accum_duration = FALSE;
    to_vict = "You gain the ability to sense attacks moments before they occur.";
    break;

  case PSIONIC_OFFENSIVE_PRECOGNITION:
    if (affected_by_spell(ch, PSIONIC_DEFENSIVE_PRECOGNITION))
    {
      send_to_char(ch, "You are already benefitting from a precognition effect.\r\n");
      return;
    }

    // we need to correct the psp cost below, because the power only
    // benefits from 3 augment points at a time.

    af[0].location = APPLY_HITROLL;
    af[0].bonus_type = BONUS_TYPE_INSIGHT;
    af[0].duration = 10 + level;
    af[0].modifier = 2 + (GET_AUGMENT_PSP(ch) / 3);

    accum_affect = accum_duration = FALSE;
    to_vict = "You gain the ability to sense openings in your opponents defenses moments before "
              "they occur.";
    break;

  case PSIONIC_OFFENSIVE_PRESCIENCE:

    // we need to correct the psp cost below, because the power only
    // benefits from 3 augment points at a time.

    af[0].location = APPLY_DAMROLL;
    af[0].bonus_type = BONUS_TYPE_INSIGHT;
    af[0].duration = 10 + level;
    af[0].modifier = 2 + (GET_AUGMENT_PSP(ch) / 3);

    accum_affect = accum_duration = FALSE;
    to_vict = "You gain the ability to sense your opponent's weak spots.";
    break;

  case PSIONIC_SLUMBER:

    if (GET_LEVEL(victim) > (4 + GET_AUGMENT_PSP(ch)) || is_immune_sleep)
    {
      send_to_char(ch, "The target is too powerful for you to make it slumber!\r\n");
      return;
    }
    if (sleep_immunity(victim))
    {
      send_to_char(ch, "Your target is unfazed.\r\n");
      return;
    }
    if (power_resistance(ch, victim, get_psionic_piercing_will_bonus(ch)))
      return;
    if (!CONFIG_PK_ALLOWED && !IS_NPC(ch) && !IS_NPC(victim))
      return;
    if (MOB_FLAGGED(victim, MOB_NOSLEEP))
    {
      send_to_char(ch, "Your victim doesn't seem vulnerable to your manifestation.");
      return;
    }
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      misc_bonus = get_evolution_appearance_save_bonus(victim);
    if (affected_by_spell(victim, SPELL_LULLABY))
      misc_bonus -= 2;
    if (savingthrow(ch, victim, SAVING_WILL, misc_bonus, casttype, level, NOSCHOOL))
    {
      return;
    }

    af[0].duration = (level * 12);
    SET_BIT_AR(af[0].bitvector, AFF_SLEEP);

    if (GET_POS(victim) > POS_SLEEPING)
    {
      send_to_char(victim, "You feel very sleepy...  Zzzz......\r\n");
      act("$n goes to sleep.", TRUE, victim, 0, 0, TO_ROOM);
      if (FIGHTING(victim))
        stop_fighting(victim);
      change_position(victim, POS_SLEEPING);
      if (FIGHTING(ch) == victim)
        stop_fighting(ch);
    }

    accum_duration = FALSE;
    break;

  case PSIONIC_VIGOR:
    if (affected_by_spell(ch, PSIONIC_VIGOR) && ch == victim)
    {
      send_to_char(
          ch, "This power can't stack.  Use the revoke command if you wish to replace it.\r\n");
      return;
    }

    af[0].location = APPLY_HIT;
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;
    af[0].duration = 12 * level;
    af[0].modifier = 5 + ((GET_AUGMENT_PSP(ch) / 3) * 5);

    GET_HIT(victim) += af[0].modifier;

    accum_duration = FALSE;
    accum_affect = FALSE;
    to_vict = "You feel enhanced vigor and durability.";
    break;

  case PSIONIC_BIOFEEDBACK:

    if (affected_by_spell(ch, PSIONIC_BIOFEEDBACK) && ch == victim)
    {
      send_to_char(
          ch, "This power can't stack.  Use the revoke command if you wish to replace it.\r\n");
      return;
    }
    af[0].location = APPLY_DR;
    af[0].modifier = 2 + (GET_AUGMENT_PSP(ch) / 3);
    af[0].duration = 12 * level;

    to_vict = "Your skin becomes much more dense through psychic biofeedback.";

    CREATE(new_dr, struct damage_reduction_type, 1);

    new_dr->duration = 600; /* Initialize duration field - CRITICAL FIX */
    new_dr->bypass_cat[0] = DR_BYPASS_CAT_NONE;
    new_dr->bypass_val[0] = 0;

    new_dr->bypass_cat[1] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[1] = 0; /* Unused. */

    new_dr->bypass_cat[2] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[2] = 0; /* Unused. */

    new_dr->amount = 2 + (GET_AUGMENT_PSP(ch) / 3);
    new_dr->max_damage = -1;
    new_dr->spell = PSIONIC_BIOFEEDBACK;
    new_dr->feat = FEAT_UNDEFINED;
    new_dr->next = GET_DR(victim);
    GET_DR(victim) = new_dr;

    accum_duration = FALSE;
    break;

  case PSIONIC_BODY_EQUILIBRIUM:
    af[0].duration = 100 * level;
    SET_BIT_AR(af[0].bitvector, AFF_WATERWALK);
    af[1].duration = 100 * level;
    SET_BIT_AR(af[1].bitvector, AFF_LEVITATE);
    to_vict = "You gain the ability to walk on water and levitate in mid-air.";
    break;

  case PSIONIC_BREACH:

    af[0].location = APPLY_SKILL;
    af[0].duration = level * 12;
    af[0].modifier = 2 + GET_AUGMENT_PSP(ch);
    af[0].specific = ABILITY_SLEIGHT_OF_HAND;

    accum_duration = FALSE;
    to_vict = "Your sleight of hand abilities have been enhanced.";
    break;

  case PSIONIC_CONCEALING_AMORPHA:

    if (ch != victim &&
        (GET_AUGMENT_PSP(ch) < 3 || max_augment_psp_allowed(ch, PSIONIC_CONCEALING_AMORPHA) < 3))
    {
      send_to_char(
          ch, "You need to augment this power with 3 psp points to use it on another being.\r\n");
      return;
    }
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 20;
    af[0].duration = level * 12;

    accum_duration = FALSE;
    to_vict = "You have been covered in a film of transulcent, amorphous membrane.";
    break;

  case PSIONIC_DETECT_HOSTILE_INTENT:
    af[0].duration = level * 120;
    SET_BIT_AR(af[0].bitvector, AFF_DANGERSENSE);
    accum_duration = FALSE;
    to_vict = "You have gained the ability to sense danger in a specified direction.";
    break;

  case PSIONIC_ELFSIGHT:
    af[0].duration = level * 120;
    af[0].location = APPLY_SKILL;
    af[0].modifier = 2;
    af[0].specific = ABILITY_PERCEPTION;
    SET_BIT_AR(af[0].bitvector, AFF_INFRAVISION);
    accum_duration = FALSE;
    to_vict = "Your vision has improved tremendously.";
    break;

  case PSIONIC_ENERGY_ADAPTATION_SPECIFIED:
  {
    af[0].duration = level * 120;
    /* NPCs default to fire resistance to avoid accessing player-only data */
    int energy_type = DAM_FIRE;
    if (!IS_NPC(ch))
    {
      energy_type = GET_PSIONIC_ENERGY_TYPE(ch);
    }
    af[0].location = damage_type_to_resistance_type(energy_type);
    af[0].modifier = (level >= 11) ? 60 : (level >= 7) ? 40 : 20;
    accum_duration = FALSE;
    switch (energy_type)
    {
    case DAM_FIRE:
      to_vict = "Your resistance to fire has improved.";
      break;
    case DAM_COLD:
      to_vict = "Your resistance to cold has improved.";
      break;
    case DAM_ACID:
      to_vict = "Your resistance to acid has improved.";
      break;
    case DAM_ELECTRIC:
      to_vict = "Your resistance to lightning has improved.";
      break;
    case DAM_SOUND:
      to_vict = "Your resistance to sonic damage has improved.";
      break;
    default:
      break;
    }
    break;
  }

  case PSIONIC_ENERGY_ADAPTATION:
    af[0].duration = level * 120;
    af[0].location = APPLY_RES_ACID;
    af[0].modifier = (level >= 11) ? 60 : (level >= 7) ? 40 : 20;
    af[1].duration = level * 120;
    af[1].location = APPLY_RES_FIRE;
    af[1].modifier = (level >= 11) ? 60 : (level >= 7) ? 40 : 20;
    af[2].duration = level * 120;
    af[2].location = APPLY_RES_COLD;
    af[2].modifier = (level >= 11) ? 60 : (level >= 7) ? 40 : 20;
    af[3].duration = level * 120;
    af[3].location = APPLY_RES_ELECTRIC;
    af[3].modifier = (level >= 11) ? 60 : (level >= 7) ? 40 : 20;
    af[4].duration = level * 120;
    af[4].location = APPLY_RES_SOUND;
    af[4].modifier = (level >= 11) ? 60 : (level >= 7) ? 40 : 20;
    accum_duration = FALSE;
    to_vict = "Your elemental resistances have improved!";
    break;

  case PSIONIC_ENERGY_STUN:
    if (!can_stun(victim))
    {
      send_to_char(ch, "It seems your opponent cannot be stunned.\r\n");
      return;
    }

    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    {
      int energy_type = IS_NPC(ch) ? DAM_MENTAL : GET_PSIONIC_ENERGY_TYPE(ch);
      GET_DC_BONUS(ch) += (energy_type == DAM_ELECTRIC || energy_type == DAM_SOUND) ? 2 : 0;
    }
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      misc_bonus += get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_WILL, misc_bonus, casttype, level, NOSCHOOL))
      return;
    af[0].duration = 1;
    SET_BIT_AR(af[0].bitvector, AFF_STUN);
    accum_duration = FALSE;
    to_vict = "You have been stunned!";
    to_room = "$n has been stunned!";
    break;

  case PSIONIC_INFLICT_PAIN:
    if (power_resistance(ch, victim, get_psionic_piercing_will_bonus(ch)))
      return;

    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    if (savingthrow(ch, victim, SAVING_WILL, 0, casttype, level, NOSCHOOL))
    {
      af[0].modifier = -2;
    }
    else
    {
      af[0].modifier = -4;
    }
    af[0].duration = level;
    af[0].location = APPLY_HITROLL;
    accum_duration = FALSE;
    to_vict = "You have been struck with intense pain!";
    to_room = "$n has been struck with intense pain!";
    break;

  case PSIONIC_MENTAL_DISRUPTION:
    if (power_resistance(ch, victim, get_psionic_piercing_will_bonus(ch)))
      return;
    if (!can_daze(victim))
      return;

    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    if (savingthrow(ch, victim, SAVING_WILL, 0, casttype, level, NOSCHOOL))
      return;
    af[0].duration = 1 + (GET_AUGMENT_PSP(ch) / 4);
    SET_BIT_AR(af[0].bitvector, AFF_DAZED);
    GET_NODAZE_COOLDOWN(victim) = NODAZE_COOLDOWN_TIMER;
    character_periodic_sync(victim);
    to_vict = "An assault on your mind has left you dazed!";
    to_room = "$n suddenly looks shocked and dazed!";
    break;

  case PSIONIC_PSYCHIC_BODYGUARD:

    af[0].bonus_type = BONUS_TYPE_INSIGHT;
    af[0].location = APPLY_SAVING_WILL;
    af[0].modifier =
        MAX(0, compute_mag_saves(ch, SAVING_WILL, 0) - compute_mag_saves(victim, SAVING_WILL, 0));
    af[0].duration = 600;

    af[1].location = APPLY_SPECIAL;
    af[1].duration = 600;
    if (GET_AUGMENT_PSP(ch) >= 8)
      af[1].modifier = 100;
    else
      af[1].modifier = 1 + (GET_AUGMENT_PSP(ch) / 2);

    break;

  case PSIONIC_THOUGHT_SHIELD:

    af[0].duration = 1 + GET_AUGMENT_PSP(ch);
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 13 + GET_AUGMENT_PSP(ch);
    accum_duration = FALSE;
    to_vict = "Your resistance against mind affecting powersm has increased.";

    break;

  case PSIONIC_ENDORPHIN_SURGE:

    af[0].location = APPLY_STR;
    af[0].modifier = 2 + (GET_AUGMENT_PSP(ch) >= 6 ? 2 : 0);
    af[0].bonus_type = BONUS_TYPE_MORALE;
    af[0].duration = 10 + GET_CON_BONUS(ch);

    af[1].location = APPLY_CON;
    af[1].modifier = 2 + (GET_AUGMENT_PSP(ch) >= 6 ? 2 : 0);
    af[1].bonus_type = BONUS_TYPE_MORALE;
    af[1].duration = 10 + GET_CON_BONUS(ch);

    af[2].location = APPLY_SAVING_WILL;
    af[2].modifier = 1 + (GET_AUGMENT_PSP(ch) >= 6 ? 1 : 0);
    af[2].bonus_type = BONUS_TYPE_MORALE;
    af[2].duration = 10 + GET_CON_BONUS(ch);

    // this is a penalty
    af[3].location = APPLY_AC_NEW;
    af[3].modifier = -2;
    af[3].duration = 10 + GET_CON_BONUS(ch);

    af[4].location = APPLY_HIT;
    af[4].modifier = (2 + (GET_AUGMENT_PSP(ch) >= 6 ? 2 : 0)) * 2;
    af[4].bonus_type = BONUS_TYPE_MORALE;
    af[4].duration = 10 + GET_CON_BONUS(ch);

    GET_HIT(victim) += af[4].modifier;

    to_vict = "You go into a \tRR\trA\tRG\trE\tn!";
    to_room = "$n goes into a \tRR\trA\tRG\trE\tn!";

    break;

  case PSIONIC_ENERGY_RETORT:

    af[0].duration = (level + GET_AUGMENT_PSP(ch)) * 10;
    af[0].location = APPLY_SPECIAL;
    /* NPCs default to electric damage for energy retort */
    if (!IS_NPC(ch))
    {
      af[0].modifier = GET_PSIONIC_ENERGY_TYPE(ch);
    }
    else
    {
      af[0].modifier = DAM_ELECTRIC;
    }
    accum_duration = FALSE;
    to_vict = "You are surrounded by a psychic shield of elemental energy.";
    to_room = "$n is surrounded by a psychic shield of elemental energy.";

    break;

  case PSIONIC_HEIGHTENED_VISION:
    af[0].duration = level * 120;
    SET_BIT_AR(af[0].bitvector, AFF_ULTRAVISION);
    accum_duration = FALSE;
    to_vict = "You can now see in the dark as well as in the light.";
    break;

  case PSIONIC_MENTAL_BARRIER:

    af[0].duration = (1 + GET_AUGMENT_PSP(ch)) * 10;
    af[0].location = APPLY_AC_NEW;
    af[0].modifier = 4 + (GET_AUGMENT_PSP(ch) / 4);
    af[0].bonus_type = BONUS_TYPE_DEFLECTION;
    accum_duration = FALSE;
    to_vict = "You create a psychic barrier of deflective force around you.";

    break;

  case PSIONIC_MIND_TRAP:

    af[0].duration = (1 + GET_AUGMENT_PSP(ch));
    af[0].location = APPLY_NONE;
    to_vict = "You create a psychic trap against mental attacks.";

    break;

  case PSIONIC_PSIONIC_BLAST:
  {
    /* Innate uses never spend power points, even after an interrupted manifest. */
    int augment = casttype == CAST_SPELL ? GET_AUGMENT_PSP(ch) / 2 : 0;

    if (!can_stun(victim))
    {
      act("$N is immune to your psionic blast.", FALSE, ch, NULL, victim, TO_CHAR);
      return;
    }

    if (power_resistance(ch, victim, get_psionic_piercing_will_bonus(ch)))
    {
      act("$N resists your psionic blast.", FALSE, ch, NULL, victim, TO_CHAR);
      act("You resist $n's psionic blast.", FALSE, ch, NULL, victim, TO_VICT);
      return;
    }
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      misc_bonus += get_evolution_appearance_save_bonus(victim);
    /* savingthrow consumes the bonus. A resistant target must not pass it to the next. */
    GET_DC_BONUS(ch) += augment;
    if (savingthrow(ch, victim, SAVING_WILL, misc_bonus, casttype, level, NOSCHOOL))
    {
      act("$N saves against your psionic blast.", FALSE, ch, NULL, victim, TO_CHAR);
      act("You withstand $n's psionic blast.", FALSE, ch, NULL, victim, TO_VICT | TO_SLEEP);
      return;
    }
    if (affected_by_spell(victim, spellnum) || (IS_NPC(victim) && AFF_FLAGGED(victim, AFF_STUN)))
    {
      act("$N is already stunned.", FALSE, ch, NULL, victim, TO_CHAR);
      act("You are already stunned.", FALSE, ch, NULL, victim, TO_VICT | TO_SLEEP);
      return;
    }
    to_caster = "Your psionic blast stuns $n!";
    af[0].duration = 1 + augment;
    SET_BIT_AR(af[0].bitvector, AFF_STUN);
    to_vict = "You have been stunned by $N's psionic blast!";
    to_room = "$n has been stunned by $N's psionic blast!";
    break;
  }

  case PSIONIC_SHARPENED_EDGE:
    af[0].duration = (level * 10 * SECS_PER_REAL_MIN) / (PULSE_VIOLENCE / PASSES_PER_SEC);
    af[0].location = APPLY_SPECIAL;
    to_vict = "Any slashing or piercing weapon you wield becomes extremely sharp through your "
              "psychic abilities.";
    break;

  case PSIONIC_UBIQUITUS_VISION:
    af[0].duration = level * 120;
    af[0].location = APPLY_SPECIAL;
    to_vict = "You gain the ability to see 360 degrees around you.";
    break;

  case PSIONIC_DEATH_URGE:
    if (power_resistance(ch, victim, get_psionic_piercing_will_bonus(ch)))
      return;
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;

    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;

    if (savingthrow(ch, victim, SAVING_WILL, dc_mod, casttype, level, NOSCHOOL))
      return;
    af[0].duration = 2 + (GET_AUGMENT_PSP(ch) / 4);
    af[0].location = APPLY_SPECIAL;
    to_vict = "You suddenly have an unavoidable urge to harm yourself!";
    to_room = "$n becomes crazed and begins to harm $mself!";
    break;

  case PSIONIC_EMPATHIC_FEEDBACK:
    af[0].duration = level * 120;
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = MIN(10, 6 + (GET_AUGMENT_PSP(ch) * 2 / 3));
    to_vict = "You gain the ability reflect melee damage back on your attacker as psychic damage.";

    break;

  case PSIONIC_INCITE_PASSION:
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;
    if (power_resistance(ch, victim, get_psionic_piercing_will_bonus(ch)))
      return;
    if (savingthrow(ch, victim, SAVING_WILL, dc_mod, casttype, level, NOSCHOOL))
      return;

    af[0].duration = level;
    af[0].location = APPLY_HITROLL;
    af[0].modifier = -2;
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    af[1].duration = level;
    af[1].location = APPLY_INT;
    af[1].modifier = -4;
    af[1].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    af[2].duration = level;
    af[2].location = APPLY_AC_NEW;
    af[2].modifier = -2;
    af[2].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    disable_combat_mode(victim, MODE_TOTAL_DEFENSE);
    disable_combat_mode(victim, MODE_COMBAT_EXPERTISE);

    to_vict =
        "Your passions become extremely incited and your ability to reason and oncentrate reduced.";
    to_room = "$n gets an intense gleam in $s eyes.";
    break;

  case PSIONIC_INTELLECT_FORTRESS:
    af[0].duration = level * 12;
    af[0].location = APPLY_RES_MENTAL;
    af[0].modifier = 50;
    to_vict = "Your resistance against psionic damage improves.";
    break;

  case PSIONIC_MOMENT_OF_TERROR:

    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;
    if (is_immune_fear(ch, victim, 0))
      return;
    if (power_resistance(ch, victim, get_psionic_piercing_will_bonus(ch)))
      return;
    if (GET_AUGMENT_PSP(ch) < 4 &&
        savingthrow(ch, victim, SAVING_WILL,
                    dc_mod + (affected_by_aura_of_cowardice(victim) ? -4 : 0), casttype, level,
                    NOSCHOOL))
      return;
    change_position(victim, POS_SITTING);
    af[0].duration = 600;
    af[0].location = APPLY_SAVING_WILL;
    af[0].modifier = -2;
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;
    to_vict = "You fall to the ground, your mind filled with thoughts of terror!";
    to_room =
        "$n falls to the ground and begins to frantically look about with eyes filled with terror!";
    break;

  case PSIONIC_POWER_LEECH:
    to_vict = "You reach out to your opponent and begin to drain $s psychic energies.";
    to_room = "$N reaches out to $N opponent and begin to drain $s psychic energies.";
    for (x = 0; x < GET_PSIONIC_LEVEL(ch); x++)
    {
      NEW_EVENT(ePOWERLEECH, ch, NULL, ((long)(x * 6) * PASSES_PER_SEC));
    }
    break;

  case PSIONIC_SLIP_THE_BONDS:
    af[0].duration = level * 120;
    SET_BIT_AR(af[0].bitvector, AFF_FREE_MOVEMENT);
    accum_duration = FALSE;
    to_vict = "You are now free from movement impairing affects.";
    break;

  case PSIONIC_WITHER:

    if (power_resistance(ch, victim, 0))
      return;
    af[0].duration = level;
    af[0].location = APPLY_STR;
    af[0].modifier = -dice(2 + (GET_AUGMENT_PSP(ch) / 4), 4);
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;
    if (savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, NOSCHOOL))
      af[0].modifier /= 2;
    to_vict = "You feel your body and strength wither!";
    to_room = "$n begins to wither before your eyes!";
    break;

  case PSIONIC_PIERCE_VEIL:
    af[0].duration = level * 12;
    SET_BIT_AR(af[0].bitvector, AFF_TRUE_SIGHT);
    accum_duration = FALSE;
    to_vict = "You are now able to see the true forms of all beings.";
    break;

  case PSIONIC_POWER_RESISTANCE:
    af[0].duration = level * 12;
    af[0].modifier = 12 + level;
    af[0].location = APPLY_POWER_RES;
    accum_duration = FALSE;
    to_vict = "You are now resistant to psionic manifestations.";
    break;

  case PSIONIC_TOWER_OF_IRON_WILL:
    af[0].duration = level + (GET_AUGMENT_PSP(ch) / 2);
    af[0].modifier = 19 + (GET_AUGMENT_PSP(ch) / 2);
    af[0].location = APPLY_POWER_RES;
    accum_duration = FALSE;
    to_vict = "You are now resistant to psionic manifestations.";
    break;

  case PSIONIC_ASSIMILATE:
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;
    if (power_resistance(ch, victim, 0))
      return;
    af[0].duration = level;
    af[0].modifier = 1;
    af[0].location = APPLY_SPECIAL;
    accum_duration = FALSE;
    to_vict = "Your body has become vulnerable to assimilation!";
    to_room = "$n's body has become vulnerable to assimilation!";
    break;

  case PSIONIC_BRUTALIZE_WOUNDS:
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;
    if (power_resistance(ch, victim, get_psionic_piercing_will_bonus(ch)))
      return;
    af[0].duration = level;
    af[0].modifier = savingthrow(ch, victim, SAVING_WILL, dc_mod, casttype, level, NOSCHOOL)
                         ? BRUTALIZE_WOUNDS_SAVE_SUCCESS
                         : BRUTALIZE_WOUNDS_SAVE_FAIL;
    af[0].location = APPLY_SPECIAL;
    accum_duration = FALSE;
    to_vict = "Your body has become more vulnerable to physical attacks.";
    to_room = "$n's body has become more vulnerable to physical attacks.";
    break;

  case PSIONIC_SUSTAINED_FLIGHT:
    af[0].duration = level * 120;
    SET_BIT_AR(af[0].bitvector, AFF_FLYING);
    accum_duration = FALSE;
    to_vict = "You rise into the air, obtaining the ability to fly.";
    break;

  case PSIONIC_COSMIC_AWARENESS:
    af[0].duration = level * 12;
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = GET_PSIONIC_LEVEL(ch);
    accum_duration = FALSE;
    to_vict = "You gain the ability to alter probability in your favour. (cosmicawareness command)";
    break;

  case PSIONIC_ENERGY_CONVERSION:
    af[0].duration = level * 120;
    af[0].location = APPLY_RES_ACID;
    af[0].modifier = (level >= 11) ? 60 : (level >= 7) ? 40 : 20;
    af[1].duration = level * 120;
    af[1].location = APPLY_RES_FIRE;
    af[1].modifier = (level >= 11) ? 60 : (level >= 7) ? 40 : 20;
    af[2].duration = level * 120;
    af[2].location = APPLY_RES_COLD;
    af[2].modifier = (level >= 11) ? 60 : (level >= 7) ? 40 : 20;
    af[3].duration = level * 120;
    af[3].location = APPLY_RES_ELECTRIC;
    af[3].modifier = (level >= 11) ? 60 : (level >= 7) ? 40 : 20;
    af[4].duration = level * 120;
    af[4].location = APPLY_RES_SOUND;
    af[4].modifier = (level >= 11) ? 60 : (level >= 7) ? 40 : 20;
    accum_duration = FALSE;
    to_vict = "Your elemental resistances have improved, and you've gained the ability to release "
              "energy absorbed! (discharge command)";
    break;

  case PSIONIC_EVADE_BURST:

    af[0].duration = level;
    af[0].location = APPLY_FEAT;
    if (GET_AUGMENT_PSP(ch) == 4)
      af[0].modifier = FEAT_IMPROVED_EVASION;
    else
      af[0].modifier = FEAT_EVASION;
    accum_duration = FALSE;
    to_vict = "You gain the ability to evade many area bursts of magic and other energy.";
    break;

  case PSIONIC_OAK_BODY:
    if (has_psionic_body_form_active(ch))
    {
      send_to_char(ch, "You can only assume one psionic body form at a time.\r\n");
      return;
    }

    af[0].location = APPLY_DR;
    af[0].modifier = 0;
    af[0].duration = 12 * level + GET_AUGMENT_PSP(ch);

    af[1].location = APPLY_AC_NEW;
    af[1].modifier = 5;
    af[1].bonus_type = BONUS_TYPE_NATURALARMOR;
    af[1].duration = 12 * level + GET_AUGMENT_PSP(ch);

    af[2].location = APPLY_RES_COLD;
    af[2].modifier = 50;
    af[2].duration = 12 * level + GET_AUGMENT_PSP(ch);

    af[3].location = APPLY_RES_FIRE;
    af[3].modifier = -50;
    af[3].duration = 12 * level + GET_AUGMENT_PSP(ch);

    af[4].location = APPLY_STR;
    af[4].modifier = 4;
    af[4].duration = 12 * level + GET_AUGMENT_PSP(ch);

    af[5].location = APPLY_DEX;
    af[5].modifier = -2;
    af[5].duration = 12 * level + GET_AUGMENT_PSP(ch);

    to_vict = "Your body becomes like that of a great oak tree.";
    to_room = "$N's body becomes like that of a great oak tree.";

    CREATE(new_dr, struct damage_reduction_type, 1);

    new_dr->duration = 600; /* Initialize duration field - CRITICAL FIX */
    new_dr->bypass_cat[0] = DR_BYPASS_CAT_DAMTYPE;
    new_dr->bypass_val[0] = DR_DAMTYPE_SLASHING;

    new_dr->bypass_cat[1] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[1] = 0; /* Unused. */

    new_dr->bypass_cat[2] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[2] = 0; /* Unused. */

    new_dr->amount = 10;
    new_dr->max_damage = -1;
    new_dr->spell = PSIONIC_OAK_BODY;
    new_dr->feat = FEAT_UNDEFINED;
    new_dr->next = GET_DR(victim);
    GET_DR(victim) = new_dr;

    accum_duration = FALSE;
    break;

  case PSIONIC_BODY_OF_IRON:
    if (has_psionic_body_form_active(ch))
    {
      send_to_char(ch, "You can only assume one psionic body form at a time.\r\n");
      return;
    }
    af[0].location = APPLY_DR;
    af[0].modifier = 0;
    af[0].duration = 12 * level;
    SET_BIT_AR(af[0].bitvector, AFF_WATER_BREATH);

    af[1].location = APPLY_RES_ACID;
    af[1].modifier = 50;
    af[1].duration = 12 * level;

    af[2].location = APPLY_RES_ELECTRIC;
    af[2].modifier = 100;
    af[2].duration = 12 * level;

    af[3].location = APPLY_RES_FIRE;
    af[3].modifier = 50;
    af[3].duration = 12 * level;

    af[4].location = APPLY_STR;
    af[4].modifier = 6;
    af[4].duration = 12 * level;

    af[5].location = APPLY_DEX;
    af[5].modifier = -6;
    af[5].duration = 12 * level;

    to_vict = "Your body becomes like solid iron.";
    to_room = "$N's body becomes like solid iron.";

    CREATE(new_dr, struct damage_reduction_type, 1);

    new_dr->duration = 600; /* Initialize duration field - CRITICAL FIX */
    new_dr->bypass_cat[0] = DR_BYPASS_CAT_MATERIAL;
    new_dr->bypass_val[0] = MATERIAL_ADAMANTINE;

    new_dr->bypass_cat[1] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[1] = 0; /* Unused. */

    new_dr->bypass_cat[2] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[2] = 0; /* Unused. */

    new_dr->amount = 15;
    new_dr->max_damage = -1;
    new_dr->spell = PSIONIC_BODY_OF_IRON;
    new_dr->feat = FEAT_UNDEFINED;
    new_dr->next = GET_DR(victim);
    GET_DR(victim) = new_dr;

    accum_duration = FALSE;
    break;

  case PSIONIC_SHADOW_BODY:
    if (has_psionic_body_form_active(ch))
    {
      send_to_char(ch, "You can only assume one psionic body form at a time.\r\n");
      return;
    }
    af[0].location = APPLY_DR;
    af[0].modifier = 0;
    af[0].duration = 12 * level;
    SET_BIT_AR(af[0].bitvector, AFF_ULTRAVISION);

    af[1].location = APPLY_RES_ACID;
    af[1].modifier = 50;
    af[1].duration = 12 * level;
    SET_BIT_AR(af[1].bitvector, AFF_WATER_BREATH);

    af[2].location = APPLY_RES_ELECTRIC;
    af[2].modifier = 50;
    af[2].duration = 12 * level;
    SET_BIT_AR(af[2].bitvector, AFF_INVISIBLE);

    af[3].location = APPLY_RES_FIRE;
    af[3].modifier = 50;
    af[3].duration = 12 * level;

    af[4].location = APPLY_SKILL;
    af[4].modifier = 10;
    af[4].specific = ABILITY_STEALTH;
    af[4].duration = 12 * level;

    af[5].location = APPLY_SKILL;
    af[5].modifier = 15;
    af[5].specific = ABILITY_CLIMB;
    af[5].duration = 12 * level;

    to_vict = "Your body becomes like that of a living shadow.";
    to_room = "$N's body becomes like that of a living shadow.";

    CREATE(new_dr, struct damage_reduction_type, 1);

    new_dr->duration = 600; /* Initialize duration field - CRITICAL FIX */
    new_dr->bypass_cat[0] = DR_BYPASS_CAT_MAGIC;
    new_dr->bypass_val[0] = 0;

    new_dr->bypass_cat[1] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[1] = 0; /* Unused. */

    new_dr->bypass_cat[2] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[2] = 0; /* Unused. */

    new_dr->amount = 10;
    new_dr->max_damage = -1;
    new_dr->spell = PSIONIC_SHADOW_BODY;
    new_dr->feat = FEAT_UNDEFINED;
    new_dr->next = GET_DR(victim);
    GET_DR(victim) = new_dr;

    accum_duration = FALSE;
    break;

  case PSIONIC_EPIC_PSIONIC_WARD:

    // Remove the dr.
    for (dr = GET_DR(ch); dr != NULL; dr = next_dr)
    {
      next_dr = dr->next; /* Save next pointer before potential removal */
      if (dr->spell == spellnum)
      {
        REMOVE_FROM_LIST(dr, GET_DR(ch), next);
        free(dr); /* Free the damage reduction structure */
      }
    }

    af[0].location = APPLY_AC_NEW;
    af[0].modifier = MIN(6, (GET_INT_BONUS(ch) / 2)) + GET_AUGMENT_PSP(ch) / 10;
    af[0].duration = 600;
    af[0].bonus_type = BONUS_TYPE_INSIGHT;

    af[1].location = APPLY_DR;
    af[1].modifier = 0;
    af[1].duration = 600;

    to_vict = "Your body becomes like that of a living shadow.";
    to_room = "$N's body becomes like that of a living shadow.";

    CREATE(new_dr, struct damage_reduction_type, 1);

    new_dr->duration = 600; /* Initialize duration field - CRITICAL FIX */
    new_dr->bypass_cat[0] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[0] = 0;

    new_dr->bypass_cat[1] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[1] = 0; /* Unused. */

    new_dr->bypass_cat[2] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[2] = 0; /* Unused. */

    new_dr->amount = 5 + GET_AUGMENT_PSP(ch) / 10;
    new_dr->max_damage = -1;
    new_dr->spell = PSIONIC_EPIC_PSIONIC_WARD;
    new_dr->feat = FEAT_UNDEFINED;
    new_dr->next = GET_DR(victim);
    GET_DR(victim) = new_dr;
    break;

  case PSIONIC_TRUE_METABOLISM:
    af[0].duration = 12 * level;
    af[0].location = APPLY_SPECIAL;
    break;

  case PSIONIC_PSYCHOSIS: /* AoE */
    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    if (!can_confuse(victim))
    {
      send_to_char(ch, "Your opponent seems to be immune to confusion effects.\r\n");
      return;
    }
    if (power_resistance(ch, victim, get_psionic_piercing_will_bonus(ch)))
      return;
    if (savingthrow(ch, victim, SAVING_WILL, 0, casttype, level, NOSCHOOL))
    {
      return;
    }
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;
    af[0].duration = 50;
    SET_BIT_AR(af[0].bitvector, AFF_CONFUSED);
    accum_duration = FALSE;
    to_vict = "You feel confused and disoriented.";
    break;

  // critical feats list
  case ABILITY_BLEEDING_CRITICAL:
    af[0].duration = savingthrow(ch, victim, SAVING_FORT, 0, CAST_INNATE, GET_LEVEL(ch), NOSCHOOL)
                         ? 1
                         : dice(1, 4) + 1;
    af[0].modifier = dice(2, 6);
    SET_BIT_AR(af[0].bitvector, AFF_BLEED);
    to_vict = "You start to bleed.";
    to_room = "$n starts to bleed.";
    accum_affect = TRUE;
    break;

  case ABILITY_SICKENING_CRITICAL:
    af[0].duration = savingthrow(ch, victim, SAVING_FORT, 0, CAST_INNATE, GET_LEVEL(ch), NOSCHOOL)
                         ? 1
                         : dice(1, 4) + 1;
    SET_BIT_AR(af[0].bitvector, AFF_SICKENED);
    to_vict = "You start to feel incredibly sickened.";
    to_room = "$n looks incredibly sickened.";
    accum_duration = TRUE;
    break;

  case ABILITY_STAGGERING_CRITICAL:
    af[0].duration = savingthrow(ch, victim, SAVING_FORT, 0, CAST_INNATE, GET_LEVEL(ch), NOSCHOOL)
                         ? 1
                         : dice(1, 4) + 1;
    SET_BIT_AR(af[0].bitvector, AFF_STAGGERED);
    to_vict = "You feel staggered.";
    to_room = "$n looks staggered.";
    accum_duration = TRUE;
    break;

  case ABILITY_STUNNING_CRITICAL:
    if (!can_stun(victim))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      misc_bonus += get_evolution_appearance_save_bonus(victim);
    af[0].duration =
        savingthrow(ch, victim, SAVING_FORT, misc_bonus, CAST_INNATE, GET_LEVEL(ch), NOSCHOOL)
            ? 1
            : dice(1, 4);
    SET_BIT_AR(af[0].bitvector, AFF_STUN);
    to_vict = "You are stunned.";
    to_room = "$n looks stunned.";
    accum_duration = TRUE;
    break;

  // warlock insanity below
  case WARLOCK_ELDRITCH_CHAIN:
  case WARLOCK_ELDRITCH_CONE:
  case WARLOCK_ELDRITCH_DOOM:
  case WARLOCK_ELDRITCH_SPEAR:
  case WARLOCK_HIDEOUS_BLOW:
  case WARLOCK_CRITICAL_ELDRITCH_BLAST:
  case WARLOCK_ELDRITCH_BLAST:
    if (GET_ELDRITCH_ESSENCE(ch) == WARLOCK_DRAINING_BLAST)
    {
      if (victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_DRAINING_BLAST] >
          0)
      {
        act("You have recently been affected by warlock's draining blast, and are still immune to "
            "its effects.",
            FALSE, ch, 0, victim, TO_VICT);
        return;
      }
      if (savingthrow(ch, victim, SAVING_WILL, 0, casttype, level, NOSCHOOL))
      {
        send_to_char(ch, "Your enemy has resisted your eldricth blast effect.\r\n");
        return;
      }

      af[0].spell = WARLOCK_DRAINING_BLAST;
      af[0].duration = dice(1, 4) + 1;
      SET_BIT_AR(af[0].bitvector, AFF_SLOW);
      to_room = "$n begins to slow down!";
      to_vict = "You feel yourself slow down!";
      victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_DRAINING_BLAST] = 10;
      character_periodic_sync(victim);
    }
    else if (GET_ELDRITCH_ESSENCE(ch) == WARLOCK_VITRIOLIC_BLAST)
    {
      if (victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_VITRIOLIC_BLAST] >
          0)
      {
        act("You have recently been affected by warlock's vitriolic blast, and are still immune to "
            "its effects.",
            FALSE, ch, 0, victim, TO_VICT);
        return;
      }
      if (savingthrow(ch, victim, SAVING_REFL, 0, casttype, level, NOSCHOOL))
      {
        return;
      }
      af[0].spell = WARLOCK_VITRIOLIC_BLAST;
      af[0].location = APPLY_SPECIAL;
      af[0].duration = MAX(2, MIN(4, GET_WARLOCK_LEVEL(ch) / 5));
      SET_BIT_AR(af[0].bitvector, AFF_ACID_COAT);
      to_vict = "You are covered in burning acid.";
      to_room = "$n is seared by burning acid!";
      victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_VITRIOLIC_BLAST] = 10;
      character_periodic_sync(victim);
    }
    else if (GET_ELDRITCH_ESSENCE(ch) == WARLOCK_BRIMSTONE_BLAST)
    {
      if (victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_BRIMSTONE_BLAST] >
          0)
      {
        act("You have recently been affected by warlock's brimstone blast, and are still immune to "
            "its effects.",
            FALSE, ch, 0, victim, TO_VICT);
        return;
      }
      af[0].spell = WARLOCK_BRIMSTONE_BLAST;
      af[0].location = APPLY_NONE;
      af[0].duration = MAX(2, MIN(4, GET_WARLOCK_LEVEL(ch) / 5));
      SET_BIT_AR(af[0].bitvector, AFF_ON_FIRE);
      to_vict = "You are covered searing flames!";
      to_room = "$n is covered in searing flames!";
      victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_BRIMSTONE_BLAST] = 10;
      character_periodic_sync(victim);
    }
    else if (GET_ELDRITCH_ESSENCE(ch) == WARLOCK_FRIGHTFUL_BLAST)
    {
      if (victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_FRIGHTFUL_BLAST] >
          0)
      {
        act("You have recently been affected by warlock's frightful blast, and are still immune to "
            "its effects.",
            FALSE, ch, 0, victim, TO_VICT);
        return;
      }
      if (is_immune_fear(ch, victim, TRUE))
        return;
      if (is_immune_mind_affecting(ch, victim, TRUE))
        return;
      if (mag_resistance(ch, victim, 0))
        return;
      if (savingthrow(ch, victim, SAVING_WILL,
                      illusion_bonus + dc_mod + (affected_by_aura_of_cowardice(victim) ? -4 : 0),
                      casttype, level, ILLUSION))
      {
        return;
      }
      /* is_mind_affect = TRUE; */ /* Variable removed - was unused */

      af[0].spell = WARLOCK_FRIGHTFUL_BLAST;
      SET_BIT_AR(af[0].bitvector, AFF_SHAKEN);
      af[0].duration = dice(1, 4) + 1;
      to_room = "$n is shaken with fear!";
      to_vict = "You feel shaken and fearful!";
      victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_FRIGHTFUL_BLAST] = 10;
      character_periodic_sync(victim);
    }
    else if (GET_ELDRITCH_ESSENCE(ch) == WARLOCK_BESHADOWED_BLAST)
    {
      if (victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_BESHADOWED_BLAST] >
          0)
      {
        act("You have recently been affected by warlock's beshadowed blast, and are still immune "
            "to its effects.",
            FALSE, ch, 0, victim, TO_VICT);
        return;
      }
      if (!can_blind(victim))
        return;
      if (mag_resistance(ch, victim, 0))
        return;
      if (savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, NOSCHOOL))
        return;

      af[0].spell = WARLOCK_BESHADOWED_BLAST;
      af[0].location = APPLY_HITROLL;
      af[0].modifier = -4;
      af[0].duration = dice(1, 4) + 1;
      SET_BIT_AR(af[0].bitvector, AFF_BLIND);

      af[1].spell = WARLOCK_BESHADOWED_BLAST;
      af[1].location = APPLY_AC_NEW;
      af[1].modifier = -4;
      af[1].duration = dice(1, 4) + 1;
      SET_BIT_AR(af[1].bitvector, AFF_BLIND);

      to_room = "$n seems to be blinded!";
      to_vict = "You have been blinded!";
      victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_BESHADOWED_BLAST] = 10;
      character_periodic_sync(victim);
    }
    else if (GET_ELDRITCH_ESSENCE(ch) == WARLOCK_HELLRIME_BLAST)
    {
      if (victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_HELLRIME_BLAST] >
          0)
      {
        act("You have recently been affected by warlock's hellrime blast, and are still immune to "
            "its effects.",
            FALSE, ch, 0, victim, TO_VICT);
        return;
      }
      if (mag_resistance(ch, victim, 0))
        return;
      if (savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, NOSCHOOL))
        return;

      af[0].spell = WARLOCK_HELLRIME_BLAST;
      af[0].location = APPLY_DEX;
      af[0].modifier = -4;
      af[0].duration = dice(1, 4) + 1;

      to_room = "$n is chilled to the bone!";
      to_vict = "You're so cold it's hard to move!";
      victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_HELLRIME_BLAST] = 10;
      character_periodic_sync(victim);
    }
    else if (GET_ELDRITCH_ESSENCE(ch) == WARLOCK_BEWITCHING_BLAST)
    {
      if (victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_BEWITCHING_BLAST] >
          0)
      {
        act("You have recently been affected by warlock's bewitching blast, and are still immune "
            "to its effects.",
            FALSE, ch, 0, victim, TO_VICT);
        return;
      }
      if (!can_confuse(victim))
        return;
      if (mag_resistance(ch, victim, 0))
        return;
      if (savingthrow(ch, victim, SAVING_WILL, dc_mod + enchantment_bonus, casttype, level,
                      NOSCHOOL))
        return;
      if (is_immune_mind_affecting(ch, victim, TRUE))
        return;

      af[0].spell = WARLOCK_BEWITCHING_BLAST;
      SET_BIT_AR(af[0].bitvector, AFF_CONFUSED);
      af[0].duration = dice(1, 4) + 1;
      victim->confuser_idnum = GET_IDNUM(ch);
      to_room = "A look of utter confusion washes over $n's face.";
      to_vict = "You find yourself completely confused and disoriented.";
      victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_BEWITCHING_BLAST] = 10;
      character_periodic_sync(victim);
    }
    else if (GET_ELDRITCH_ESSENCE(ch) == WARLOCK_NOXIOUS_BLAST)
    {
      if (victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_NOXIOUS_BLAST] > 0)
      {
        act("You have recently been affected by warlock's noxious blast, and are still immune to "
            "its effects.",
            FALSE, ch, 0, victim, TO_VICT);
        return;
      }
      if (mag_resistance(ch, victim, 0))
        return;
      if (savingthrow(ch, victim, SAVING_FORT, dc_mod + enchantment_bonus, casttype, level,
                      NOSCHOOL))
        return;
      if (is_immune_mind_affecting(ch, victim, TRUE))
        return;
      if (!can_daze(victim))
        return;

      af[0].spell = WARLOCK_NOXIOUS_BLAST;
      af[0].duration = 2;
      SET_BIT_AR(af[0].bitvector, AFF_DAZED);
      GET_NODAZE_COOLDOWN(victim) = NODAZE_COOLDOWN_TIMER;
      character_periodic_sync(victim);
      to_vict = "An assault on your mind has left you dazed!";
      to_room = "$n suddenly looks shocked and dazed!";
      victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_NOXIOUS_BLAST] = 10;
      character_periodic_sync(victim);
    }
    else if (GET_ELDRITCH_ESSENCE(ch) == WARLOCK_BINDING_BLAST)
    {
      if (victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_BINDING_BLAST] > 0)
      {
        act("You have recently been affected by warlock's binding blast, and are still immune to "
            "its effects.",
            FALSE, ch, 0, victim, TO_VICT);
        return;
      }
      if (paralysis_immunity(victim))
        return;
      if (mag_resistance(ch, victim, 0))
        return;
      if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
        misc_bonus += get_evolution_appearance_save_bonus(victim);
      if (savingthrow(ch, victim, SAVING_WILL, dc_mod + enchantment_bonus + misc_bonus, casttype,
                      level, NOSCHOOL))
        return;
      if (is_immune_mind_affecting(ch, victim, TRUE))
        return;

      af[0].spell = WARLOCK_BINDING_BLAST;
      SET_BIT_AR(af[0].bitvector, AFF_PARALYZED);
      af[0].duration = 1;
      to_room = "$n is stunned by the blast!";
      to_vict = "You are stunned by the blast!";
      victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_BINDING_BLAST] = 10;
      character_periodic_sync(victim);
    }
    else if (GET_ELDRITCH_ESSENCE(ch) == WARLOCK_UTTERDARK_BLAST)
    {
      if (victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_UTTERDARK_BLAST] >
          0)
      {
        act("You have recently been affected by warlock's utterdark blast, and are still immune to "
            "its effects.",
            FALSE, ch, 0, victim, TO_VICT);
        return;
      }
      if (mag_resistance(ch, victim, 0))
        return;
      if (savingthrow(ch, victim, SAVING_FORT, enchantment_bonus, casttype, level, NOSCHOOL))
        return;

      af[0].spell = WARLOCK_UTTERDARK_BLAST;
      af[0].location = APPLY_HITROLL;
      af[0].modifier = -2;
      af[0].duration = dice(1, 4) + 1;

      af[1].spell = WARLOCK_UTTERDARK_BLAST;
      af[1].location = APPLY_AC_NEW;
      af[1].modifier = -2;
      af[1].duration = dice(1, 4) + 1;

      af[2].spell = WARLOCK_UTTERDARK_BLAST;
      af[2].location = APPLY_HIT;
      af[2].modifier = -10;
      af[2].duration = dice(1, 4) + 1;

      GET_HIT(victim) += af[2].modifier;

      to_room = "$n is weakened by the utterdark blast.";
      to_vict = "You are weakened by an utterdark blast.";
      victim->char_specials.eldritch_blast_cooldowns[ELDRITCH_BLAST_COOLDOWN_UTTERDARK_BLAST] = 10;
      character_periodic_sync(victim);

      accum_duration = accum_affect = TRUE;
    }
    else
    {
      /* no special effects have happened as a result */
      return;
    }
    break;

  case WARLOCK_TENACIOUS_PLAGUE:
    if (is_immune_fear(ch, victim, 1))
      break;
    if (is_immune_mind_affecting(ch, victim, 1))
      break;
    if (savingthrow(ch, victim, SAVING_WILL, dc_mod, casttype, level, NECROMANCY))
      break;

    af[0].location = APPLY_NONE;
    af[0].modifier = 0;
    af[0].duration = 10 * level;
    SET_BIT_AR(af[0].bitvector, AFF_SHAKEN);
    break;

  case WARLOCK_BEGUILING_INFLUENCE:
    af[0].location = APPLY_SKILL;
    af[0].modifier = 6;
    af[0].duration = 3600;
    af[0].specific = ABILITY_DIPLOMACY;
    af[0].bonus_type = BONUS_TYPE_INSIGHT;

    af[1].location = APPLY_SKILL;
    af[1].modifier = 6;
    af[1].duration = 3600;
    af[1].specific = ABILITY_BLUFF;
    af[1].bonus_type = BONUS_TYPE_INSIGHT;

    af[2].location = APPLY_SKILL;
    af[2].modifier = 6;
    af[2].duration = 3600;
    af[2].specific = ABILITY_INTIMIDATE;
    af[2].bonus_type = BONUS_TYPE_INSIGHT;

    to_room = "$n radiates all the charm and influence of the dark one himself.";
    to_vict = "You radiate all the charm and influence of the dark one himself.";
    break;

  case WARLOCK_DARK_ONES_OWN_LUCK:
    af[0].location = APPLY_SAVING_WILL;
    af[0].modifier = GET_CHA_BONUS(ch);
    af[0].duration = 3600;
    af[0].bonus_type = BONUS_TYPE_LUCK;

    af[1].location = APPLY_SAVING_REFL;
    af[1].modifier = GET_CHA_BONUS(ch);
    af[1].duration = 3600;
    af[1].bonus_type = BONUS_TYPE_LUCK;

    af[2].location = APPLY_SAVING_FORT;
    af[2].modifier = GET_CHA_BONUS(ch);
    af[2].duration = 3600;
    af[2].bonus_type = BONUS_TYPE_LUCK;

    to_room = "$n feels the dark one's luck.";
    to_vict = "You feel the dark one's luck";
    break;

  case WARLOCK_DEVILS_SIGHT:
    af[0].duration = 3600;
    SET_BIT_AR(af[0].bitvector, AFF_ULTRAVISION);
    accum_duration = FALSE;
    to_vict = "You can now see in the dark as well as in the light.";
    break;

  case WARLOCK_LEAPS_AND_BOUNDS:
    af[0].location = APPLY_DEX;
    af[0].modifier = 4;
    af[0].duration = 3600;
    af[0].bonus_type = BONUS_TYPE_INSIGHT;

    af[1].location = APPLY_SKILL;
    af[1].modifier = 4;
    af[1].duration = 3600;
    af[1].specific = ABILITY_ACROBATICS;
    af[1].bonus_type = BONUS_TYPE_INSIGHT;
    to_vict = "You feel more graceful and acrobatic.";
    break;

  case WARLOCK_OTHERWORLDLY_WHISPERS:
    af[0].location = APPLY_SKILL;
    af[0].modifier = 6;
    af[0].duration = 3600;
    af[0].specific = ABILITY_LORE;
    af[0].bonus_type = BONUS_TYPE_INSIGHT;

    af[1].location = APPLY_SKILL;
    af[1].modifier = 6;
    af[1].duration = 3600;
    af[1].specific = ABILITY_SPELLCRAFT;
    af[1].bonus_type = BONUS_TYPE_INSIGHT;
    to_vict = "You tap into ancient knowledges and insights.";
    break;

  case WARLOCK_SEE_THE_UNSEEN:

    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 1;
    af[0].duration = 3600;
    SET_BIT_AR(af[0].bitvector, AFF_DARKVISION);
    af[1].location = APPLY_SPECIAL;
    af[1].modifier = 1;
    af[1].duration = 3600;
    SET_BIT_AR(af[1].bitvector, AFF_DETECT_INVIS);
    to_vict = "You can now see into the shadows and things not meant to be seen.";
    break;

  case WARLOCK_WALK_UNSEEN:
    if (!victim)
      victim = ch;

    af[0].duration = 3600;
    af[0].modifier = 4;
    af[0].location = APPLY_AC_NEW;
    SET_BIT_AR(af[0].bitvector, AFF_INVISIBLE);
    to_vict = "You vanish.";
    to_room = "$n slowly fades out of existence.";
    break;

  case WARLOCK_ENTROPIC_WARDING:
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 20;
    af[0].duration = level * 12;

    af[1].location = APPLY_SKILL;
    af[1].modifier = 4;
    af[1].duration = level * 12;
    af[1].specific = ABILITY_STEALTH;
    af[1].bonus_type = BONUS_TYPE_INSIGHT;

    to_vict = "A magical field of glowing runes encases you.";
    to_room = "A magical field of glowing runes encases $n.";
    break;

  case WARLOCK_DARK_FORESIGHT:
    if (!victim)
      victim = ch;

    if (affected_by_spell(victim, SPELL_STONESKIN) || affected_by_spell(victim, SPELL_IRONSKIN) ||
        affected_by_spell(victim, SPELL_EPIC_WARDING))
    {
      send_to_char(ch, "They already have a better ward active.\r\n");
      return;
    }

    if (has_dr_affect(victim, WARLOCK_DARK_FORESIGHT) ||
        affected_by_spell(victim, WARLOCK_DARK_FORESIGHT))
    {
      send_to_char(ch, "The target already has this affect.\r\n");
      return;
    }

    af[0].location = APPLY_DR;
    af[0].duration = 100;
    af[0].modifier = 10;

    GET_STONESKIN(victim) = MIN(150, 10 * GET_WARLOCK_LEVEL(ch));

    CREATE(new_dr, struct damage_reduction_type, 1);

    new_dr->duration = 600; /* Initialize duration field - CRITICAL FIX */
    new_dr->bypass_cat[0] = DR_BYPASS_CAT_MATERIAL;
    new_dr->bypass_val[0] = MATERIAL_ALCHEMAL_SILVER;

    new_dr->bypass_cat[1] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[1] = 0; /* Unused. */

    new_dr->bypass_cat[2] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[2] = 0; /* Unused. */

    new_dr->amount = 10;
    new_dr->max_damage = MIN(150, 10 * GET_WARLOCK_LEVEL(ch));
    new_dr->spell = WARLOCK_DARK_FORESIGHT;
    new_dr->feat = FEAT_UNDEFINED;
    new_dr->next = GET_DR(victim);
    GET_DR(victim) = new_dr;
    to_vict = "Your senses become enhanced with visions of the future.";
    break;

  case WARLOCK_RETRIBUTIVE_INVISIBILITY:
    if (!victim)
      victim = ch;

    af[0].duration = 3;
    af[0].modifier = 4;
    af[0].location = APPLY_AC_NEW;
    SET_BIT_AR(af[0].bitvector, AFF_INVISIBLE);
    to_vict = "You vanish.";
    to_room = "$n slowly fades out of existence.";
    break;

  case WARLOCK_CURSE_OF_DESPAIR:
    if (mag_resistance(ch, victim, 0))
      return;
    if (affected_by_spell(victim, SPELL_CURSE))
    {
      send_to_char(ch, "%s", CONFIG_NOEFFECT);
      return;
    }
    if (savingthrow(ch, victim, SAVING_WILL, enchantment_bonus, casttype, level, NOSCHOOL))
    {
      af[0].location = APPLY_HITROLL;
      af[0].modifier = -1;
      af[0].duration = 10;
      to_vict = "A lesser despair grips you and you feel weakened.";
      break;
    }

    af[0].location = APPLY_DEX;
    af[0].modifier = -3;
    af[0].duration = 3600;
    af[1].location = APPLY_STR;
    af[1].modifier = -3;
    af[1].duration = 3600;
    af[2].location = APPLY_WIS;
    af[2].modifier = -3;
    af[2].duration = 3600;
    af[3].location = APPLY_CON;
    af[3].modifier = -3;
    af[3].duration = 3600;
    af[4].location = APPLY_INT;
    af[4].modifier = -3;
    af[4].duration = 3600;
    af[5].location = APPLY_CHA;
    af[5].modifier = -3;
    af[5].duration = 3600;

    to_vict = "Despair grips you and you feel weakened.";
    break;

  case SPELL_ROOT:
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 3;
    af[0].duration = 12;
    af[0].bonus_type = BONUS_TYPE_RESISTANCE;
    af[0].specific = 0; // can be used to specify type if needed
    to_vict = "You feel deeply rooted, resistant to trip, knockdown, and grapple attempts.";
    to_room = "$n looks deeply rooted and harder to knock down.";
    break;

  case WARLOCK_DREAD_SEIZURE:
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_FORT, enchantment_bonus, casttype, level, NOSCHOOL))
      return;

    af[0].location = APPLY_HITROLL;
    af[0].modifier = -3;
    af[0].duration = 3;

    af[1].duration = 3;
    SET_BIT_AR(af[0].bitvector, AFF_SLOW);

    to_vict = "Unspeakable pain sears your mind.";
    to_room = "$n screams in pain and seizes up.";
    break;

  case WARLOCK_FLEE_THE_SCENE:
    if (affected_by_spell(victim, SPELL_SLOW))
    {
      affect_from_char(victim, SPELL_SLOW);
      send_to_char(ch, "You dispel the slow spell!\r\n");
      send_to_char(victim, "Your slow spell is dispelled!\r\n");
      return;
    }

    af[0].duration = 5;
    SET_BIT_AR(af[0].bitvector, AFF_HASTE);
    to_room = "$n begins to speed up!";
    to_vict = "You begin to speed up!";
    break;

  case WARLOCK_CHILLING_TENTACLES:
    if (AFF_FLAGGED(victim, AFF_FREE_MOVEMENT))
    {
      act("You evade the tentacles.", FALSE, ch, 0, victim, TO_VICT);
      act("$n evades the tentacles.", FALSE, ch, 0, victim, TO_ROOM);
      return;
    }
    if (affected_by_spell(victim, PSIONIC_SLIP_THE_BONDS))
    {
      send_to_char(ch, "Your spell is resisted!\r\n");
      send_to_char(victim, "You avoid the effect due to your slip the bonds manifestation!\r\n");
      return;
    }
    if (affected_by_spell(victim, SPELL_BLACK_TENTACLES))
    {
      affect_from_char(victim, SPELL_BLACK_TENTACLES);
    }
    if (affected_by_spell(victim, SPELL_GREATER_BLACK_TENTACLES))
    {
      affect_from_char(victim, SPELL_GREATER_BLACK_TENTACLES);
    }
    af[0].duration = level; // 1 round per level
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 0;
    SET_BIT_AR(af[0].bitvector, AFF_ENTANGLED);
    to_vict = "You are encircled and entangled by huge frigid black tentacles that writhe from the "
              "ground.";
    to_room =
        "$n is encircled and entangled by huge frigid black tentacles that writhe from the ground.";
    break;

  case WARLOCK_DEVOUR_MAGIC:
    af[0].location = APPLY_HIT;
    af[0].modifier = level * 2;
    af[0].duration = level * 6;
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    GET_HIT(victim) += af[0].modifier;

    to_vict = "You devour energy and are filled with life.";
    to_room = "$n devours magical energy and is filled with false life.";

    break;

    // spells and other effects

  case SPELL_GRAND_DESTINY:
    af[0].duration = 12 * 10 * level;
    af[0].modifier = 0;
    af[0].location = APPLY_SPECIAL;

    to_vict = "A brief aura of brilliant blue surrounds you.";
    to_room = "A brief aura of brilliant blue surrounds $n.";
    break;

  case SPELL_HOLY_AURA:
    af[0].duration = 10 + level;
    af[0].modifier = 4;
    af[0].location = APPLY_AC_NEW;
    af[0].bonus_type = BONUS_TYPE_DEFLECTION;

    af[1].duration = 10 + level;
    af[1].modifier = 4;
    af[1].location = APPLY_SAVING_FORT;
    af[1].bonus_type = BONUS_TYPE_SACRED;

    af[2].duration = 10 + level;
    af[2].modifier = 4;
    af[2].location = APPLY_SAVING_REFL;
    af[2].bonus_type = BONUS_TYPE_SACRED;

    af[3].duration = 10 + level;
    af[3].modifier = 4;
    af[3].location = APPLY_SAVING_WILL;
    af[3].bonus_type = BONUS_TYPE_SACRED;

    break;

  case SPELL_DJINNI_KIND:
    af[0].duration = 16000;
    af[0].modifier = 20;
    af[0].location = APPLY_RES_AIR;
    af[0].bonus_type = BONUS_TYPE_INHERENT;
    SET_BIT_AR(af[0].bitvector, AFF_FLYING);

    af[1].duration = 16000;
    af[1].modifier = 20;
    af[1].bonus_type = BONUS_TYPE_INHERENT;
    af[1].location = APPLY_RES_ELECTRIC;

    af[2].duration = 16000;
    af[2].modifier = 2;
    af[2].bonus_type = BONUS_TYPE_INHERENT;
    af[2].location = APPLY_DEX;

    to_vict = "You take on the characteristics of a djinni.";
    to_room = "$n takes on the characteristics of a djinni.";
    break;

  case SPELL_EFREETI_KIND:
    af[0].duration = 16000;
    af[0].modifier = 20;
    af[0].location = APPLY_RES_FIRE;
    af[0].bonus_type = BONUS_TYPE_INHERENT;
    SET_BIT_AR(af[0].bitvector, AFF_FLAME_BLADE);

    af[1].duration = 16000;
    af[1].modifier = 2;
    af[1].bonus_type = BONUS_TYPE_INHERENT;
    af[1].location = APPLY_INT;

    to_vict = "You take on the characteristics of an efreeti.";
    to_room = "$n takes on the characteristics of an efreeti.";
    break;

  case SPELL_MARID_KIND:
    af[0].duration = 16000;
    af[0].modifier = 20;
    af[0].location = APPLY_RES_WATER;
    af[0].bonus_type = BONUS_TYPE_INHERENT;
    SET_BIT_AR(af[0].bitvector, AFF_WATER_BREATH);

    af[1].duration = 16000;
    af[1].modifier = 20;
    af[1].bonus_type = BONUS_TYPE_INHERENT;
    af[1].location = APPLY_RES_COLD;
    SET_BIT_AR(af[1].bitvector, AFF_WATERWALK);

    af[2].duration = 16000;
    af[2].modifier = 2;
    af[2].bonus_type = BONUS_TYPE_INHERENT;
    af[2].location = APPLY_CON;

    to_vict = "You take on the characteristics of a marid.";
    to_room = "$n takes on the characteristics of a marid.";
    break;

  case SPELL_SHAITAN_KIND:

    af[0].duration = 16000;
    af[0].modifier = 20;
    af[0].location = APPLY_RES_EARTH;
    af[0].bonus_type = BONUS_TYPE_INHERENT;

    af[1].duration = 16000;
    af[1].modifier = 20;
    af[1].bonus_type = BONUS_TYPE_INHERENT;
    af[1].location = APPLY_RES_ACID;

    af[2].duration = 16000;
    af[2].modifier = 2;
    af[2].bonus_type = BONUS_TYPE_INHERENT;
    af[2].location = APPLY_STR;

    to_vict = "You take on the characteristics of a shaitan.";
    to_room = "$n takes on the characteristics of a shaitan.";
    break;

  case SPELL_ACID_SHEATH: // divination
    if (affected_by_spell(victim, SPELL_FIRE_SHIELD) ||
        affected_by_spell(victim, SPELL_COLD_SHIELD))
    {
      send_to_char(ch, "You are already affected by an elemental shield!\r\n");
      return;
    }

    af[0].duration = 50;
    SET_BIT_AR(af[0].bitvector, AFF_ASHIELD);

    accum_duration = FALSE;
    to_vict = "A shield of acid surrounds you.";
    to_room = "$n is surrounded by shield of acid.";
    break;

  case SPELL_DIVINE_FAVOR:

    af[0].location = APPLY_HITROLL;
    af[0].modifier = MIN(3, MAX(1, level / 3));
    af[0].duration = 10;
    af[0].bonus_type = BONUS_TYPE_LUCK;

    af[1].location = APPLY_DAMROLL;
    af[1].modifier = MIN(3, MAX(1, level / 3));
    af[1].duration = 10;
    af[1].bonus_type = BONUS_TYPE_LUCK;
    to_vict = "A feeling of divine favor fills you.";
    to_room = "$n appears bolstered and strengthened.";
    break;

  case SPELL_AID:
    if (affected_by_spell(victim, SPELL_PRAYER))
    {
      send_to_char(ch, "The target is already blessed!\r\n");
      return;
    }
    if (affected_by_spell(victim, SPELL_BLESS))
    {
      affect_from_char(victim, SPELL_BLESS);
    }

    af[0].location = APPLY_HITROLL;
    af[0].modifier = 1;
    af[0].duration = 300;
    af[0].bonus_type = BONUS_TYPE_MORALE;

    af[1].location = APPLY_SAVING_WILL;
    af[1].modifier = 2;
    af[1].duration = 300;
    af[1].bonus_type = BONUS_TYPE_MORALE;

    af[2].location = APPLY_HIT;
    af[2].modifier = dice(2, 6) + MAX(level, 15);
    af[2].duration = 300;
    af[2].bonus_type = BONUS_TYPE_MORALE;

    GET_HIT(victim) += af[2].modifier;

    to_room = "$n is now divinely aided!";
    to_vict = "You feel divinely aided.";
    break;

  case SPELL_LULLABY:
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_WILL, 0, casttype, level, ENCHANTMENT))
      return;
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;

    af[0].location = APPLY_SKILL;
    af[0].specific = ABILITY_PERCEPTION;
    af[0].modifier = -5;
    af[0].duration = 12;
    to_vict = "You feel drowsy...";
    to_room = "$n looks drowsy.";
    break;

  case SPELL_GUIDANCE:
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 1;
    af[0].duration = 12;
    af[0].bonus_type = BONUS_TYPE_INSIGHT;
    to_vict = "You feel guided in your actions.";
    to_room = "$n looks more guided.";
    break;

  case SPELL_GRASP:
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 1;
    af[0].duration = 12;
    af[0].bonus_type = BONUS_TYPE_COMPETENCE;
    to_vict = "Your feel your ability to climb improve.";
    to_room = "$n looks more sure-footed.";
    break;

  case SPELL_FLARE:
    if (!can_blind(victim))
      return;
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, EVOCATION))
      return;
    if (AFF_FLAGGED(victim, AFF_BLIND))
      return;
    if (AFF_FLAGGED(victim, AFF_DAZZLED))
      return;
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 0;
    af[0].duration = 12;
    SET_BIT_AR(af[0].bitvector, AFF_DAZZLED);
    to_vict = "A bright light flashes before your eyes!";
    to_room = "$n is momentarily blinded by a flash of light!";
    break;

  case SPELL_ENHANCED_DIPLOMACY:

    af[0].location = APPLY_SKILL;
    af[0].specific = ABILITY_PERSUASION;
    af[0].modifier = 2;
    af[0].duration = 12;
    af[0].bonus_type = BONUS_TYPE_INSIGHT;

    af[1].location = APPLY_SKILL;
    af[1].specific = ABILITY_INTIMIDATE;
    af[1].modifier = 2;
    af[1].duration = 12;
    af[1].bonus_type = BONUS_TYPE_INSIGHT;

    to_vict = "You feel more persuasive.";
    to_room = "$n looks more persuasive.";
    break;

  case SPELL_SHIELD_OF_FAITH:

    af[0].location = APPLY_AC_NEW;
    af[0].modifier = MIN(5, 2 + (level / 6));
    af[0].duration = 400;
    af[0].bonus_type = BONUS_TYPE_DEFLECTION;
    to_vict = "You feel someone protecting you.";
    to_room = "$n is surrounded by a shield of faith!";
    break;

  case SPELL_VIRTUE:
    /* Virtue: grants temporary HP equal to 1d4 + (level / 5) */
    af[0].location = APPLY_HIT;
    af[0].modifier = dice(1, 4) + (level / 5);
    af[0].duration = 600; /* 10 minutes */
    af[0].bonus_type = BONUS_TYPE_MORALE;
    GET_HIT(victim) += af[0].modifier;
    to_vict = "You feel momentary vigor course through your body.";
    to_room = "$n appears invigorated momentarily.";
    break;

  case SPELL_RIGHTEOUS_VIGOR:
    af[0].location = APPLY_HITROLL;
    af[0].modifier = 1;
    af[0].duration = level;
    af[0].bonus_type = BONUS_TYPE_MORALE;
    to_vict = "Your accuracy improves.";
    to_room = "$n looks a little stronger.";
    break;

  case SPELL_LITANY_OF_DEFENSE:
    if (affected_by_spell(ch, SPELL_LITANY_OF_RIGHTEOUSNESS))
    {
      send_to_char(ch, "This spell cannot be cast when you are already under the effect of a "
                       "'litany' type spell.\r\n");
      return;
    }
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 0;
    af[0].duration = 10;
    af[0].bonus_type = BONUS_TYPE_MORALE;
    to_vict = "The defensive prowess of your armor is increased.";
    to_room = "The defensive prowess of $n's armor is increased.";
    break;

  case SPELL_LITANY_OF_RIGHTEOUSNESS:
    if (affected_by_spell(ch, SPELL_LITANY_OF_DEFENSE))
    {
      send_to_char(ch, "This spell cannot be cast when you are already under the effect of a "
                       "'litany' type spell.\r\n");
      return;
    }
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 0;
    af[0].duration = 3;
    af[0].bonus_type = BONUS_TYPE_MORALE;
    to_vict = "You create an aura of righteousness around you and your allies.";
    to_room = "$n creates an aura of righteousness around $m and $s allies.";
    break;

  case SPELL_VEIL_OF_POSITIVE_ENERGY:
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 2;
    af[0].duration = level * 100;
    af[0].bonus_type = BONUS_TYPE_SACRED;
    to_vict = "A translucent veil of yellow light envelops you.";
    to_room = "A translucent veil of yellow light envelops $n.";
    break;

  case SPELL_BESTOW_WEAPON_PROFICIENCY:
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 1;
    af[0].duration = level * 100;
    af[0].bonus_type = BONUS_TYPE_SACRED;
    to_vict = "A wave of knowledge and muscle memory surge inside you.";
    to_room = "A wave of energy flows over $n, and $e looks more confident.";
    break;

  case SPELL_TACTICAL_ACUMEN:
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = MAX(2, MIN(level / 4, 5));
    af[0].duration = 600 * level;
    af[0].bonus_type = BONUS_TYPE_INSIGHT;
    to_vict = "You feel your tactical abilities increase.";
    to_room = "$n seems more aware and attuned to the circumstances.";
    break;

  case SPELL_STUNNING_BARRIER:
    af[0].location = APPLY_AC_NEW;
    af[0].modifier = 1;
    af[0].duration = 10 * level;
    af[0].bonus_type = BONUS_TYPE_DEFLECTION;
    af[1].location = APPLY_SAVING_WILL;
    af[1].modifier = 1;
    af[1].duration = 10 * level;
    af[1].bonus_type = BONUS_TYPE_RESISTANCE;
    af[2].location = APPLY_SAVING_FORT;
    af[2].modifier = 1;
    af[2].duration = 10 * level;
    af[2].bonus_type = BONUS_TYPE_RESISTANCE;
    af[3].location = APPLY_SAVING_REFL;
    af[3].modifier = 1;
    af[3].duration = 10 * level;
    af[3].bonus_type = BONUS_TYPE_RESISTANCE;
    to_vict = "You feel protected by a shimmering, pulsing field.";
    to_room = "$n is surrounded by a shimmering, pulsing field!";
    break;

  case SPELL_SHIELD_OF_FORTIFICATION:
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 1;
    af[0].duration = 10 * level;
    af[0].bonus_type = BONUS_TYPE_ENHANCEMENT;
    to_vict = "You feel fortified against critical hits and sneak attacks!";
    to_room = "$n is fortified by a shifting, transparent field!";
    break;

  case SPELL_SUN_METAL:
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 2;
    af[0].duration = 50 + (1 * level);
    af[0].bonus_type = BONUS_TYPE_ENHANCEMENT;
    to_vict = "Flames surround your weapons!";
    to_room = "Flames surround $n's weapons!";
    break;

  case SPELL_RESISTANCE:

    af[0].location = APPLY_SAVING_REFL;
    af[0].modifier = 1;
    af[0].duration = 12;
    af[0].bonus_type = BONUS_TYPE_RESISTANCE;
    af[1].location = APPLY_SAVING_FORT;
    af[1].modifier = 1;
    af[1].duration = 12;
    af[1].bonus_type = BONUS_TYPE_RESISTANCE;
    af[2].location = APPLY_SAVING_WILL;
    af[2].modifier = 1;
    af[2].duration = 12;
    af[2].bonus_type = BONUS_TYPE_RESISTANCE;
    to_vict = "You feel more resistant!";
    to_room = "$n appears more durable!";
    break;

  case SPELL_HEDGING_WEAPONS:
    af[0].location = APPLY_AC_NEW;
    af[0].modifier = 2 + MIN(3, (level - 6) / 4);
    af[0].duration = 10 * level;
    af[0].bonus_type = BONUS_TYPE_DEFLECTION;
    to_vict = "You are surrounded by floating defending weapons!";
    to_room = "$n is surrounded by floating, defending weapons!";
    break;

  case SPELL_HONEYED_TONGUE:
    af[0].location = APPLY_SKILL;
    af[0].specific = ABILITY_DIPLOMACY;
    af[0].modifier = 5;
    af[0].duration = 100 * level;
    af[0].bonus_type = BONUS_TYPE_COMPETENCE;
    to_vict = "You are bolstered with a silver tongue!";
    to_room = "$n looks more confident and personable!";
    break;

  case SPELL_BARKSKIN: // transmutation

    af[0].location = APPLY_AC_NEW;
    if (level >= 12)
      af[0].modifier = 5;
    else if (level >= 9)
      af[0].modifier = 4;
    else if (level >= 6)
      af[0].modifier = 3;
    else
      af[0].modifier = 2;
    af[0].duration = (level * 200); // divine level * 12, * 20 for minutes
    af[0].bonus_type = BONUS_TYPE_NATURALARMOR;
    accum_affect = FALSE;
    accum_duration = FALSE;
    to_vict = "Your skin hardens to bark.";
    to_room = "$n skin hardens to bark!";
    break;

  case SPELL_BATTLETIDE: // divine
    af[0].duration = 50;
    SET_BIT_AR(af[0].bitvector, AFF_BATTLETIDE);

    af[1].duration = 50;
    SET_BIT_AR(af[1].bitvector, AFF_HASTE);

    af[0].location = APPLY_HITROLL;
    af[0].modifier = 3;
    af[0].duration = 50;

    af[1].location = APPLY_DAMROLL;
    af[1].modifier = 3;
    af[1].duration = 50;

    accum_duration = FALSE;
    to_vict = "You feel the tide of battle turn in your favor!";
    to_room = "The tide of battle turns in $n's favor!";
    break;

  case SPELL_RAGE:
    if (!IS_NPC(ch) && PRF_FLAGGED(victim, PRF_NO_RAGE))
    {
      act("$N has their NO_RAGE toggle turned off, so they will be skipped.", FALSE, ch, 0, victim,
          TO_CHAR);
      act("You hav your NO_RAGE toggle turned off, so you will be skipped. Use PREFEDIT or type "
          "NORAGE to toggle it on.",
          FALSE, ch, 0, victim, TO_VICT);
      return;
    }

    af[0].location = APPLY_STR;
    af[0].modifier = 2;
    af[0].duration = compute_ability(ch, ABILITY_CONCENTRATION) + level;
    af[0].bonus_type = BONUS_TYPE_MORALE;

    af[1].location = APPLY_CON;
    af[1].modifier = 2;
    af[1].duration = compute_ability(ch, ABILITY_CONCENTRATION) + level;
    af[1].bonus_type = BONUS_TYPE_MORALE;

    af[1].location = APPLY_SAVING_WILL;
    af[1].modifier = 1;
    af[1].duration = compute_ability(ch, ABILITY_CONCENTRATION) + level;
    af[1].bonus_type = BONUS_TYPE_MORALE;

    af[1].location = APPLY_AC_NEW;
    af[1].modifier = -2;
    af[1].duration = compute_ability(ch, ABILITY_CONCENTRATION) + level;
    af[1].bonus_type = BONUS_TYPE_MORALE;

    to_room = "$n enters a vicious rage!";
    to_vict = "You enter a vicious rage!";
    break;

  case SPELL_BLESS:
    if (affected_by_spell(victim, SPELL_AID) || affected_by_spell(victim, SPELL_PRAYER))
    {
      send_to_char(ch, "The target is already blessed!\r\n");
      return;
    }

    af[0].location = APPLY_HITROLL;
    af[0].modifier = 1;
    af[0].duration = 300;
    af[0].bonus_type = BONUS_TYPE_MORALE;

    af[1].location = APPLY_SAVING_WILL;
    af[1].modifier = 1;
    af[1].duration = 300;
    af[1].bonus_type = BONUS_TYPE_MORALE;

    to_room = "$n is now righteous!";
    to_vict = "You feel righteous.";
    break;

  case SPELL_CAUSTIC_BLOOD: // transmutation
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 0;
    af[0].duration = level;
    to_vict = "Your blood becomes acidic to others and will sear any who pierce your skin with "
              "piercing or slashing attacks.";
    break;

  case AFFECT_CAUSTIC_BLOOD_DAMAGE: // transmutation
    if (savingthrow(ch, victim, SAVING_REFL, 0, casttype, level, TRANSMUTATION))
    {
      send_to_char(victim,
                   "You manage to dodge well enough that the acidic blood doesn't stick!\r\n");
      act("$n manages to dodge well enough that the acidic blood doesn't stick!", FALSE, victim, 0,
          0, TO_ROOM);
      return;
    }

    accum_duration = TRUE;
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = MIN(7, level / 2);
    af[0].duration = 1;
    to_room = "$n is covered in acidic blood";
    to_vict = "You are covered in acidic blood.";
    break;

  case SPELL_BLINDNESS: // necromancy
    if (!can_blind(victim))
    {
      send_to_char(ch, "Your opponent doesn't seem blindable.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, NECROMANCY))
    {
      send_to_char(ch, "The blindness is resisted!\r\n");
      return;
    }

    af[0].location = APPLY_HITROLL;
    af[0].modifier = -4;
    af[0].duration = 25;
    SET_BIT_AR(af[0].bitvector, AFF_BLIND);

    af[1].location = APPLY_AC_NEW;
    af[1].modifier = -4;
    af[1].duration = 25;
    SET_BIT_AR(af[1].bitvector, AFF_BLIND);

    to_room = "$n seems to be blinded!";
    to_vict = "You have been blinded!";
    break;

  case SPELL_GLITTERDUST: // conjuration
    if (!can_blind(victim))
    {
      send_to_char(ch, "Your opponent doesn't seem blindable.\r\n");
      return;
    }
    if (savingthrow(ch, victim, SAVING_WILL, 0, casttype, level, CONJURATION))
    {
      send_to_char(ch, "The blindness is resisted!\r\n");
      return;
    }

    af[0].location = APPLY_HITROLL;
    af[0].modifier = -4;
    af[0].duration = level;
    SET_BIT_AR(af[0].bitvector, AFF_BLIND);

    af[1].location = APPLY_AC_NEW;
    af[1].modifier = -4;
    af[1].duration = level;
    SET_BIT_AR(af[1].bitvector, AFF_BLIND);

    to_room = "$n seems to be blinded!";
    to_vict = "You have been blinded!";
    break;

  case SPELL_BLINDING_RAY: // evocation
    if (!can_blind(victim))
    {
      send_to_char(ch, "Your opponent doesn't seem blindable.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, EVOCATION))
    {
      send_to_char(ch, "The blindness is resisted!\r\n");
      return;
    }

    af[0].location = APPLY_HITROLL;
    af[0].modifier = -4;
    af[0].duration = HAS_FEAT(victim, FEAT_LIGHT_BLINDNESS) ? dice(1, 4) : 1;
    SET_BIT_AR(af[0].bitvector, AFF_BLIND);

    af[1].location = APPLY_AC_NEW;
    af[1].modifier = -4;
    af[1].duration = HAS_FEAT(victim, FEAT_LIGHT_BLINDNESS) ? dice(1, 4) : 1;
    af[1].bonus_type = BONUS_TYPE_DODGE;
    SET_BIT_AR(af[1].bitvector, AFF_BLIND);

    accum_duration = TRUE;

    to_room = "An intensely bright ray of light has blinded $n!";
    to_vict = "An intensely bright ray of light has blinded you!";
    break;

  case AFFECT_PRESCIENCE:
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 2;
    af[0].bonus_type = BONUS_TYPE_LUCK;
    af[0].duration = 10;
    if (victim == ch)
      to_vict = "You are bolstered by your prescience";
    else
      to_vict = "You are bolstered by $N's prescience";
    break;

  case AFFECT_GLORYS_CALL:
    af[0].location = APPLY_HITROLL;
    af[0].modifier = 2;
    af[0].bonus_type = BONUS_TYPE_MORALE;
    af[0].duration = 10;
    af[1].location = APPLY_HIT;
    af[1].modifier = dice(5, 6);
    af[1].bonus_type = BONUS_TYPE_MORALE;
    af[1].duration = 10;

    GET_HIT(victim) += af[1].modifier;

    if (victim == ch)
      to_vict = "You are bolstered by your call to glory!";
    else
      to_vict = "You are bolstered by $N's call to glory!";
    break;

  case AFFECT_PRESCIENCE_DEBUFF:
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = -2;
    af[0].bonus_type = BONUS_TYPE_LUCK;
    af[0].duration = 10;
    to_vict = "You are hindered by $N's prescience";
    break;

  case SPELL_WEAPON_OF_AWE: // transmutation

    af[0].duration = level * 10;
    af[0].location = APPLY_DAMROLL;
    af[0].modifier = 2;
    af[0].bonus_type = BONUS_TYPE_SACRED;
    to_room = "$n's weapons glow bright yellow!";
    to_vict = "Your weapons begin to glow bright yellow!";
    break;

  case SPELL_POWER_WORD_SILENCE: // necromancy
    if (!can_silence(victim))
    {
      send_to_char(ch, "Your opponent doesn't seem to be able to be silenced.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (is_immune_mind_affecting(ch, victim, true))
      return;

    af[0].duration = dice(1, 4) + 1;
    SET_BIT_AR(af[0].bitvector, AFF_SILENCED);
    to_room = "$n seems unable to speak.";
    to_vict = "You become unable to speak!";
    break;

  case AFFECT_RALLYING_CRY:

    af[0].duration = 5; /* 5 rounds */
    af[0].location = APPLY_SAVING_WILL;
    af[0].modifier = 2; /* +2 morale to Will saves */
    af[0].bonus_type = BONUS_TYPE_MORALE;
    to_room = "$n looks more eager to fight!";
    to_vict = "You feel more confident and able in your abilities!";
    break;

  case AFFECT_FINAL_STAND:

    af[0].duration = level * 12;
    af[0].location = APPLY_HIT;
    af[0].modifier = 30;
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    af[1].duration = level * 12;
    af[1].location = APPLY_AC_NEW;
    af[1].modifier = 1;
    af[1].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    to_room = "$n has taken a defensive stance.";
    to_vict = "You take a defensive stance.";
    break;

  case AFFECT_KNIGHTHOODS_FLOWER:

    af[0].duration = 600;
    af[0].location = APPLY_AC_NEW;
    af[0].modifier = 2;
    af[0].bonus_type = BONUS_TYPE_INSIGHT;

    af[1].duration = 600;
    af[1].location = APPLY_SAVING_REFL;
    af[1].modifier = 2;
    af[1].bonus_type = BONUS_TYPE_INSIGHT;

    to_room = "$n recites the Oath, 'Est Solarus Oth Mithas' and is bolstered in ability.";
    to_vict = "You recite the Oath, 'Est Solarus Oth Mithas' and are bolstered in ability.";
    break;

  case AFFECT_INSPIRE_GREATNESS:

    af[0].duration = level + 10;
    af[0].location = APPLY_HITROLL;
    af[0].modifier =
        2 + HAS_FEAT(ch, FEAT_INSPIRE_COURAGE) + (2 * HAS_FEAT(ch, FEAT_INSPIRE_GREATNESS));
    af[0].bonus_type = BONUS_TYPE_MORALE;

    af[1].duration = level + 10;
    af[1].location = APPLY_DAMROLL;
    af[1].modifier =
        2 + HAS_FEAT(ch, FEAT_INSPIRE_COURAGE) + (2 * HAS_FEAT(ch, FEAT_INSPIRE_GREATNESS));
    af[1].bonus_type = BONUS_TYPE_MORALE;

    af[2].duration = level + 10;
    af[2].location = APPLY_SAVING_WILL;
    af[2].modifier =
        2 + HAS_FEAT(ch, FEAT_INSPIRE_COURAGE) + (2 * HAS_FEAT(ch, FEAT_INSPIRE_GREATNESS));
    af[2].bonus_type = BONUS_TYPE_MORALE;

    af[3].duration = level + 10;
    af[3].location = APPLY_HIT;
    af[3].modifier = 20;
    af[3].bonus_type = BONUS_TYPE_MORALE;

    af[4].duration = level + 10;
    af[4].location = APPLY_SAVING_FORT;
    af[4].modifier = 1;
    af[4].bonus_type = BONUS_TYPE_MORALE;

    to_room = "$n looks more confident!";
    to_vict = "Your courage surges and with it your fighting prowess!";
    break;

  case AFFECT_INSPIRE_COURAGE:

    af[0].duration = level + 10;
    af[0].location = APPLY_HITROLL;
    af[0].modifier = 2 + HAS_FEAT(ch, FEAT_INSPIRE_COURAGE);
    af[0].bonus_type = BONUS_TYPE_MORALE;

    af[1].duration = level + 10;
    af[1].location = APPLY_DAMROLL;
    af[1].modifier = 2 + HAS_FEAT(ch, FEAT_INSPIRE_COURAGE);
    af[1].bonus_type = BONUS_TYPE_MORALE;

    af[2].duration = level + 10;
    af[2].location = APPLY_SAVING_WILL;
    af[2].modifier = 2 + HAS_FEAT(ch, FEAT_INSPIRE_COURAGE);
    af[2].bonus_type = BONUS_TYPE_MORALE;

    to_room = "$n looks more confident!";
    to_vict = "Your courage surges and with it your fighting prowess!";
    break;

  case AFFECT_BARD_FLOURISH:

    af[0].duration = 2;
    af[0].location = APPLY_HITROLL;
    af[0].modifier = 2;
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    af[1].duration = 2;
    af[1].location = APPLY_AC_NEW;
    af[1].modifier = -2;
    af[1].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    to_room = "$n performs a dazzling flourish!";
    to_vict = "You perform a dazzling flourish, your movements become fluid and precise!";
    break;

  case AFFECT_BARD_AGILE_DISENGAGE:

    af[0].duration = 3;
    af[0].location = APPLY_AC_NEW;
    af[0].modifier = 4;
    af[0].bonus_type = BONUS_TYPE_DODGE;

    to_room = "$n assumes a defensive stance after the failed escape!";
    to_vict = "You gracefully recover from the failed escape, gaining a defensive boost!";
    break;

  case AFFECT_BARD_PERFECT_TEMPO:

    af[0].duration = 2;
    af[0].location = APPLY_HITROLL;
    af[0].modifier = 4;
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    to_room = "$n moves with perfect timing!";
    to_vict = "You move with perfect timing, your next strike will be devastating!";
    break;

  case AFFECT_BARD_SHOWSTOPPER:

    af[0].duration = 2;
    af[0].location = APPLY_AC_NEW;
    af[0].modifier = -2;
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    af[1].duration = 2;
    af[1].location = APPLY_HITROLL;
    af[1].modifier = -2;
    af[1].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    to_room = "$N has been dazzled by $n's showstopping move!";
    to_vict = "$n's showstopper move has left you stunned and vulnerable!";
    break;

  case AFFECT_BARD_FEINT_AND_FINISH:

    af[0].duration = 2;
    af[0].location = APPLY_HITROLL;
    af[0].modifier = 2;
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    to_room = "$n prepares a finishing move after feinting!";
    to_vict = "You've set up a finishing move with your feint!";
    break;

  case AFFECT_BARD_SUPREME_STYLE:
    /* Continuous passive buff while wielding finesse/single weapon */
    af[0].duration = -1; /* Permanent until removed */
    af[0].location = APPLY_HITROLL;
    af[0].modifier = 2;
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    af[1].duration = -1;
    af[1].location = APPLY_AC_NEW;
    af[1].modifier = 2; /* +2 AC (dodge) */
    af[1].bonus_type = BONUS_TYPE_DODGE;

    to_room = "$n flows with supreme duelist grace!";
    to_vict = "You flow with supreme duelist grace, your every movement perfect!";
    break;

  case AFFECT_BARD_CURTAIN_CALL:
    /* Active buff during Curtain Call execution */
    af[0].duration = 1;
    af[0].location = APPLY_HITROLL;
    af[0].modifier = 0; /* Placeholder for multi-target effect */
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    to_room = "$n takes center stage for a final curtain call!";
    to_vict = "You take center stage for your final curtain call!";
    break;

  case AFFECT_BARD_CURTAIN_CALL_DISORIENTED:
    /* Disoriented condition - disadvantage on attacks (penalty to to-hit) */
    af[0].duration = 2;
    af[0].location = APPLY_HITROLL;
    af[0].modifier = -2; /* Disadvantage represented as -2 to hit */
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    to_room = "$N is disoriented by the stunning performance!";
    to_vict = "You're disoriented by the stunning performance, struggling to act!";
    break;

  case SPELL_SILENCE: // illusion
    if (!can_silence(victim))
    {
      send_to_char(ch, "Your opponent doesn't seem prone to being silenced.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_WILL, 0, casttype, level, ILLUSION))
    {
      send_to_char(ch, "The silencing is resisted!\r\n");
      return;
    }

    af[0].duration = level;
    SET_BIT_AR(af[0].bitvector, AFF_SILENCED);
    to_room = "$n seems unable to speak.";
    to_vict = "You become unable to speak!";
    break;

    // These two are the same except for messages
  case SPELL_SPIRITUAL_WEAPON:
    to_room = "A spiritual weapon appears beside $n!";
    to_vict = "A spiritual weapons appears beside you!";
    af[0].duration = level;
    break;
  case SPELL_DANCING_WEAPON:
    to_room = "A dancing weapon appears beside $n!";
    to_vict = "A dancing weapons appears beside you!";
    af[0].duration = level;
    break;

  case SPELL_GREATER_MAGIC_WEAPON:
    af[0].duration = 60 * 10 * level; // 60 minutes per level
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = MIN(5, level / 4);
    to_vict = "Your weapons glow with magical energy.";
    to_room = "$n's weapons glow with magical energy.";
    break;

  case SPELL_MAGIC_VESTMENT:
    af[0].duration = 60 * 10 * level; // 60 minutes per level
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = MIN(5, level / 4);
    to_vict = "Your armor glows with magical energy.";
    to_room = "$n's armor glows with magical energy.";
    break;

  case SPELL_PROTECTION_FROM_ENERGY:
    af[0].duration = 10 * 10 * level; // 10 minutes per level
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = level;
    to_vict = "A shield of shimmering force envelops you.";
    to_room = "A shield of shimmering force envelops $n.";
    break;

  case SPELL_SPIDER_CLIMB:
    af[0].duration = 10 * 10 * level; // 10 minutes per level
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 0;
    SET_BIT_AR(af[0].bitvector, AFF_SPIDER_CLIMB);
    to_vict = "You gain the ability to scale surfaces like a spider.";
    to_room = "Tiny pinions grow forth from $n's hands and feet.";
    break;

  case SPELL_BLACK_TENTACLES:
    if (AFF_FLAGGED(victim, AFF_FREE_MOVEMENT))
    {
      act("You evade the tentacles.", FALSE, ch, 0, victim, TO_VICT);
      act("$n evades the tentacles.", FALSE, ch, 0, victim, TO_ROOM);
      return;
    }
    if (affected_by_spell(victim, PSIONIC_SLIP_THE_BONDS))
    {
      send_to_char(ch, "Your spell is resisted!\r\n");
      send_to_char(victim, "You avoid the effect due to your slip the bonds manifestation!\r\n");
      return;
    }
    if (affected_by_spell(victim, SPELL_GREATER_BLACK_TENTACLES))
    {
      act("$N is already affected by greater black tentacles.", FALSE, ch, 0, victim, TO_CHAR);
      return;
    }
    if (affected_by_spell(victim, WARLOCK_CHILLING_TENTACLES))
    {
      act("$N is already affected by chilling black tentacles.", FALSE, ch, 0, victim, TO_CHAR);
      return;
    }
    af[0].duration = level; // 1 round per level
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 0;
    SET_BIT_AR(af[0].bitvector, AFF_ENTANGLED);
    to_vict =
        "You are encircled and entangled by large black tentacles that writhe from the ground.";
    to_room = "$n is encircled and entangled by large black tentacles that writhe from the ground.";
    break;

  case SPELL_GREATER_BLACK_TENTACLES:
    if (AFF_FLAGGED(victim, AFF_FREE_MOVEMENT))
    {
      act("You evade the tentacles.", FALSE, ch, 0, victim, TO_VICT);
      act("$n evades the tentacles.", FALSE, ch, 0, victim, TO_ROOM);
      return;
    }
    if (affected_by_spell(victim, PSIONIC_SLIP_THE_BONDS))
    {
      send_to_char(ch, "Your spell is resisted!\r\n");
      send_to_char(victim, "You avoid the effect due to your slip the bonds manifestation!\r\n");
      return;
    }
    if (affected_by_spell(victim, SPELL_BLACK_TENTACLES))
    {
      affect_from_char(victim, SPELL_BLACK_TENTACLES);
    }
    if (affected_by_spell(victim, WARLOCK_CHILLING_TENTACLES))
    {
      act("$N is already affected by chilling black tentacles.", FALSE, ch, 0, victim, TO_CHAR);
      return;
    }
    af[0].duration = level; // 1 round per level
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 0;
    SET_BIT_AR(af[0].bitvector, AFF_ENTANGLED);
    to_vict =
        "You are encircled and entangled by huge black tentacles that writhe from the ground.";
    to_room = "$n is encircled and entangled by huge black tentacles that writhe from the ground.";
    break;

  case SPELL_WARDING_WEAPON:
    af[0].duration = 10 + level; // 10 rounds + 1 round per level
    af[0].location = APPLY_SKILL;
    af[0].modifier = 6;
    af[0].specific = ABILITY_CONCENTRATION;
    af[1].duration = 10 + level; // 10 rounds + 1 round per level
    af[1].location = APPLY_AC_NEW;
    af[1].modifier = 2;
    af[1].bonus_type = BONUS_TYPE_CIRCUMSTANCE;
    to_vict =
        "A shimmering blade of force appears before you to ward off attempts to distract you.";
    to_room = "A shimmering blade of force appears before $n.";
    break;

  case SPELL_PROTECTION_FROM_ARROWS:
    af[0].duration = 10 * level; // 1 minute per level
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 3;
    to_vict = "A shield of shimmering green force envelops you.";
    to_room = "A shield of shimmering green force envelops $n.";
    break;

  case SPELL_KEEN_EDGE:
    af[0].duration = 10 * 10 * level; // 10 minutes per level
    af[0].location = APPLY_SPECIAL;
    to_vict = "Your weapons obtain a fine, keen edge.";
    to_room = "$n's weapons become extremely keen and sharp.";
    break;

  case SPELL_WEAPON_OF_IMPACT:
    af[0].duration = 10 * 10 * level; // 10 minutes per level
    af[0].location = APPLY_SPECIAL;
    to_vict = "Your weapons begin to glow bright blue.";
    to_room = "$n's weapons begin to glow bright blue.";
    break;

  case SPELL_DOOM: // necromancy
    if (is_immune_fear(ch, victim, 1))
      return;
    if (is_immune_mind_affecting(ch, victim, 1))
      return;
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_WILL, dc_mod, casttype, level, NECROMANCY))
    {
      send_to_char(ch, "The sense of doom is resisted!\r\n");
      return;
    }

    af[0].location = APPLY_NONE;
    af[0].modifier = 0;
    af[0].duration = 10 * level;
    SET_BIT_AR(af[0].bitvector, AFF_SHAKEN);

    to_room = "$n has been filled with a sense of doom!";
    to_vict = "You feel overwhelming feelings of doom!";
    break;

  case SPELL_BLUR:               // illusion
    af[0].location = APPLY_NONE; /* this is just a tag */
    af[0].modifier = 0;
    af[0].duration = 300;
    to_room = "$n's image becomes blurry!.";
    to_vict = "You observe as your image becomes blurry.";
    SET_BIT_AR(af[0].bitvector, AFF_BLUR);
    accum_duration = FALSE;
    break;

  case SPELL_BRAVERY:
    af[0].duration = 25 + level;
    SET_BIT_AR(af[0].bitvector, AFF_BRAVERY);

    to_vict = "You suddenly feel very brave.";
    to_room = "$n suddenly feels very brave.";
    break;

  case SPELL_CHARISMA: // transmutation
    if (affected_by_spell(victim, SPELL_MASS_CHARISMA))
    {
      send_to_char(ch, "Your target already has a charisma spell in effect.\r\n");
      return;
    }
    af[0].location = APPLY_CHA;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 4;
    accum_duration = FALSE;
    to_vict = "You feel more charismatic!";
    to_room = "$n's charisma increases!";
    break;

  case SPELL_DIVINE_POWER: // evocation

    af[0].location = APPLY_STR;
    af[0].duration = level;
    af[0].modifier = level / 6;
    af[0].bonus_type = BONUS_TYPE_LUCK;

    af[1].location = APPLY_HITROLL;
    af[1].duration = level;
    af[1].modifier = level / 6;
    af[1].bonus_type = BONUS_TYPE_LUCK;

    af[2].location = APPLY_DAMROLL;
    af[2].duration = level;
    af[2].modifier = level / 6;
    af[2].bonus_type = BONUS_TYPE_LUCK;

    af[3].location = APPLY_HIT;
    af[3].duration = level;
    af[3].modifier = level;
    af[3].bonus_type = BONUS_TYPE_LUCK;

    GET_HIT(victim) += af[3].modifier;

    to_vict = "You feel divine power fill you!";
    to_room = "$n is filled with divine power!";
    break;

  case SPELL_CHILL_TOUCH: // necromancy
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, NECROMANCY))
      return;

    af[0].location = APPLY_STR;
    af[0].duration = 4 + level;
    af[0].modifier = -2;
    accum_duration = TRUE;
    to_room = "$n's strength is withered!";
    to_vict = "You feel your strength wither!";
    break;

  case AFFECT_FORETELL:
    af[0].location = APPLY_SPECIAL;
    af[0].duration = 20;
    af[0].modifier = 5;
    GET_FORETELL_USES(ch) = 5;
    break;


  case SPELL_COLD_SHIELD: // evocation
    if (affected_by_spell(victim, SPELL_ACID_SHEATH) ||
        affected_by_spell(victim, SPELL_FIRE_SHIELD))
    {
      send_to_char(ch, "You are already affected by an elemental shield!\r\n");
      return;
    }
    af[0].duration = 50;
    SET_BIT_AR(af[0].bitvector, AFF_CSHIELD);

    accum_duration = FALSE;
    to_vict = "A shield of ice surrounds you.";
    to_room = "$n is surrounded by shield of ice.";
    break;

  case SPELL_COLOR_SPRAY: // enchantment
    if (!can_stun(victim))
    {
      send_to_char(ch, "It seems your opponent cannot be stunned.\r\n");
      return;
    }
    if (GET_LEVEL(victim) > 5)
    {
      send_to_char(ch, "Your target is too powerful to be stunned by this illusion.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      misc_bonus += get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_WILL, illusion_bonus + misc_bonus, casttype, level,
                    ENCHANTMENT))
    {
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_STUN);
    af[0].duration = dice(1, 4);
    to_room = "$n is stunned by the colors!";
    to_vict = "You are stunned by the colors!";
    break;

  case SPELL_CONTAGION: // necromancy
    if (!can_disease(victim))
    {
      send_to_char(ch, "It seems your opponent is not susceptible to disease.\r\n");
      return;
    }
    if (HAS_FEAT(victim, FEAT_GRUBBY))
      GET_DC_BONUS(ch) -= 4;
    switch (rand_number(1, 7))
    {
    case 1: // blinding sickness
      af[0].location = APPLY_STR;
      af[0].modifier = -1 * dice(1, 4);
      to_vict = "You are overcome with a blinding sickness.";
      to_room = "$n is overcome with a blinding sickness.";
      break;
    case 2: // cackle fever
      af[0].location = APPLY_WIS;
      af[0].modifier = -1 * dice(1, 6);
      to_vict = "You suddenly come down with cackle fever.";
      to_room = "$n suddenly comes down with cackle fever.";
      break;
    case 3: // filth fever
      af[0].location = APPLY_DEX;
      af[0].modifier = -1 * dice(1, 3);
      SET_BIT_AR(af[1].bitvector, AFF_DISEASE);
      af[1].location = APPLY_CON;
      af[1].modifier = -1 * dice(1, 3);
      af[1].duration = 300;
      to_vict = "You suddenly come down with filth fever.";
      to_room = "$n suddenly comes down with filth fever.";
      break;
    case 4: // mindfire
      af[0].location = APPLY_INT;
      af[0].modifier = -1 * dice(1, 4);
      to_vict = "You feel your mind start to burn incessantly.";
      to_room = "$n's mind starts to burn incessantly.";
      break;
    case 5: // red ache
      af[0].location = APPLY_STR;
      af[0].modifier = -1 * dice(1, 6);
      to_vict = "You suddenly feel weakened by the red ache.";
      to_room = "$n suddenly feels weakened by the red ache.";
      break;
    case 6: // shakes
      af[0].location = APPLY_DEX;
      af[0].modifier = -1 * dice(1, 8);
      to_vict = "You feel yourself start to uncontrollably shake.";
      to_room = "$n starts to shake uncontrollably.";
      break;
    case 7: // slimy doom
      af[0].location = APPLY_CON;
      af[0].modifier = -1 * dice(1, 4);
      to_vict = "You feel yourself affected by the slimy doom.";
      to_room = "$n feels affected by the slimy doom.";
      break;
    default:
      break;
    }
    SET_BIT_AR(af[0].bitvector, AFF_DISEASE);
    af[0].duration = 300; // 15 real minutes (supposed to be permanent)
    accum_affect = FALSE;
    accum_duration = FALSE;
    break;

  case SPELL_CUNNING: // transmutation
    if (affected_by_spell(victim, SPELL_MASS_CUNNING))
    {
      send_to_char(ch, "Your target already has a cunning spell in effect.\r\n");
      return;
    }
    af[0].location = APPLY_INT;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 4;
    af[0].bonus_type = BONUS_TYPE_ENHANCEMENT;
    to_vict = "You feel more intelligent!";
    to_room = "$n's intelligence increases!";
    break;

  case SPELL_CURSE: // necromancy
    if (affected_by_spell(victim, WARLOCK_CURSE_OF_DESPAIR))
    {
      send_to_char(ch, "%s", CONFIG_NOEFFECT);
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_WILL, 0, casttype, level, NECROMANCY))
    {
      send_to_char(ch, "%s", CONFIG_NOEFFECT);
      return;
    }

    af[0].location = APPLY_HITROLL;
    af[0].duration = 25 + (level * 12);
    af[0].modifier = -2;
    SET_BIT_AR(af[0].bitvector, AFF_CURSE);

    af[1].location = APPLY_DAMROLL;
    af[1].duration = 25 + (level * 12);
    af[1].modifier = -2;
    SET_BIT_AR(af[1].bitvector, AFF_CURSE);

    af[2].location = APPLY_SAVING_WILL;
    af[2].duration = 25 + (level * 12);
    af[2].modifier = -2;
    SET_BIT_AR(af[2].bitvector, AFF_CURSE);

    accum_duration = TRUE;
    accum_affect = TRUE;
    to_room = "$n briefly glows red!";
    to_vict = "You feel very uncomfortable.";
    break;

  case SPELL_DAZE_MONSTER: // enchantment
    if (!can_stun(victim))
    {
      send_to_char(ch, "It seems your opponent cannot be stunned.\r\n");
      return;
    }
    if (GET_LEVEL(victim) > 8)
    {
      send_to_char(ch, "Your target is too powerful to be affected by this illusion.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      misc_bonus += get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_WILL, dc_mod + enchantment_bonus + misc_bonus, casttype,
                    level, ENCHANTMENT))
    {
      return;
    }

    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;

    /* is_mind_affect = TRUE; */ /* Variable removed - was unused */

    SET_BIT_AR(af[0].bitvector, AFF_STUN);
    af[0].duration = dice(1, 3);
    to_room = "$n is dazed by the spell!";
    to_vict = "You are dazed by the spell!";
    break;

  case SPELL_DEAFNESS: // necromancy
    if (!can_deafen(victim))
    {
      send_to_char(ch, "Your opponent doesn't seem deafable.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, NECROMANCY))
    {
      send_to_char(ch, "You fail.\r\n");
      return;
    }

    af[0].duration = 50;
    SET_BIT_AR(af[0].bitvector, AFF_DEAF);

    to_room = "$n seems to be deafened!";
    to_vict = "You have been deafened!";
    break;

  case SPELL_DEATH_WARD: // necromancy
    af[0].duration = 12 * level;
    SET_BIT_AR(af[0].bitvector, AFF_DEATH_WARD);

    accum_affect = FALSE;
    accum_duration = FALSE;
    to_room = "$n is warded against death magic!";
    to_vict = "You are warded against death magic!";
    break;

  case SPELL_DEEP_SLUMBER: // enchantment

    if ((!IS_PIXIE(ch) && GET_LEVEL(victim) >= 15) || is_immune_sleep)
    {
      send_to_char(ch, "The target is too powerful for this enchantment!\r\n");
      return;
    }
    if (sleep_immunity(victim))
    {
      send_to_char(ch, "Your target is unfazed.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (!CONFIG_PK_ALLOWED && !IS_NPC(ch) && !IS_NPC(victim))
      return;
    if (MOB_FLAGGED(victim, MOB_NOSLEEP))
    {
      send_to_char(ch, "Your victim doesn't seem vulnerable to your spell.");
      return;
    }
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      misc_bonus = get_evolution_appearance_save_bonus(victim);
    if (affected_by_spell(victim, SPELL_LULLABY))
      misc_bonus -= 2;
    if (savingthrow(ch, victim, SAVING_WILL, misc_bonus, casttype, level, ENCHANTMENT))
    {
      return;
    }

    af[0].duration = 100 + (level * 6);
    SET_BIT_AR(af[0].bitvector, AFF_SLEEP);

    if (GET_POS(victim) > POS_SLEEPING)
    {
      send_to_char(victim, "You feel very sleepy...  Zzzz......\r\n");
      act("$n goes to sleep.", TRUE, victim, 0, 0, TO_ROOM);
      if (FIGHTING(victim))
        stop_fighting(victim);
      change_position(victim, POS_SLEEPING);
      if (FIGHTING(ch) == victim)
        stop_fighting(ch);
    }
    break;

  case SPELL_UNDETECTABLE_ALIGNMENT:
    af[0].duration = 24 * 60 * 10; // 24 hours
    SET_BIT_AR(af[0].bitvector, AFF_HIDE_ALIGNMENT);
    to_vict = "Your alignment becomes magically hidden from divining attempts.";
    break;

  case SPELL_DETECT_ALIGN:
    af[0].duration = 300 + level * 25;
    SET_BIT_AR(af[0].bitvector, AFF_DETECT_ALIGN);
    to_room = "$n's eyes become sensitive to motives!";
    to_vict = "Your eyes become sensitive to motives.";
    break;

  case SPELL_DETECT_INVIS: // divination
    af[0].duration = 300 + level * 25;
    SET_BIT_AR(af[0].bitvector, AFF_DETECT_INVIS);
    to_vict = "Your eyes tingle, now sensitive to invisibility.";
    to_room = "$n's eyes become sensitive to invisibility!";
    break;

  case SPELL_DETECT_MAGIC: // divination
    af[0].duration = 300 + level * 25;
    SET_BIT_AR(af[0].bitvector, AFF_DETECT_MAGIC);
    to_room = "$n's eyes become sensitive to magic!";
    to_vict = "Magic becomes clear as your eyes tingle.";
    break;

  case SPELL_DIMENSIONAL_LOCK: // divination
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_WILL, 0, casttype, level, DIVINATION))
    {
      send_to_char(ch, "%s", CONFIG_NOEFFECT);
      return;
    }

    af[0].duration = (level + 12);
    SET_BIT_AR(af[0].bitvector, AFF_DIM_LOCK);
    to_room = "$n is bound to this dimension!";
    to_vict = "You feel yourself bound to this dimension!";
    break;

  case SPELL_DISPLACEMENT:       // illusion
    af[0].location = APPLY_NONE; /* this is just a tag */
    af[0].modifier = 0;
    af[0].duration = 100;
    to_room = "$n's images becomes displaced!";
    to_vict = "You observe as your image becomes displaced!";
    SET_BIT_AR(af[0].bitvector, AFF_DISPLACE);
    accum_duration = FALSE;
    break;

  case SPELL_ENDURANCE: // transmutation
    af[0].location = APPLY_CON;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 2 + (level / 5);
    af[0].bonus_type = BONUS_TYPE_ENHANCEMENT;
    to_vict = "You feel more hardy!";
    to_room = "$n begins to feel more hardy!";
    break;

  case SPELL_ENDURE_ELEMENTS: // abjuration
    af[0].duration = 600;
    SET_BIT_AR(af[0].bitvector, AFF_ELEMENT_PROT);
    to_vict = "You feel a slight protection from the elements!";
    to_room = "$n begins to feel slightly protected from the elements!";
    break;

  case SPELL_ENFEEBLEMENT: // enchantment
    if (mag_resistance(ch, victim, 0))
      return;

    if (savingthrow(ch, victim, SAVING_FORT, (enchantment_bonus - 4), casttype, level, ENCHANTMENT))
    {
      send_to_char(ch, "%s", CONFIG_NOEFFECT);
      return;
    }

    af[0].location = APPLY_STR;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = -(2 + (level / 5));

    af[1].location = APPLY_DEX;
    af[1].duration = (level * 12) + 100;
    af[1].modifier = -(2 + (level / 5));

    af[2].location = APPLY_CON;
    af[2].duration = (level * 12) + 100;
    af[2].modifier = -(2 + (level / 5));

    accum_duration = FALSE;
    accum_affect = FALSE;
    to_room = "$n is terribly enfeebled!";
    to_vict = "You feel terribly enfeebled!";
    break;

  case SPELL_ENLARGE_PERSON: // transmutation
    af[0].location = APPLY_SIZE;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 1;
    af[0].bonus_type = BONUS_TYPE_SIZE;
    af[1].location = APPLY_STR;
    af[1].duration = (level * 12) + 100;
    af[1].modifier = +2;
    af[1].bonus_type = BONUS_TYPE_SIZE;
    af[2].location = APPLY_DEX;
    af[2].duration = (level * 12) + 100;
    af[2].modifier = -2;
    af[2].bonus_type = BONUS_TYPE_SIZE;
    to_vict = "You feel yourself growing!";
    to_room = "$n begins to grow much larger!";
    break;

  case SPELL_ANT_HAUL: // transmutation
    af[0].location = APPLY_ENCUMBRANCE;
    af[0].duration = level * 2 * 100;
    af[0].modifier = 6;
    af[0].bonus_type = BONUS_TYPE_ENHANCEMENT;
    to_vict = "You feel your carrying capacity improve!";
    to_room = "$n looks much more able!";
    break;

  case SPELL_EPIC_MAGE_ARMOR: // epic
    if (affected_by_spell(victim, SPELL_MAGE_ARMOR))
    {
      affect_from_char(victim, SPELL_MAGE_ARMOR);
    }

    af[0].location = APPLY_AC_NEW;
    af[0].modifier = 12;
    af[0].duration = 2400;
    af[0].bonus_type = BONUS_TYPE_ARMOR;

    accum_duration = FALSE;
    to_vict = "You feel magic protecting you.";
    to_room = "$n is surrounded by magical bands of armor!";
    break;

  case SPELL_EPIC_WARDING: // no school
    if (affected_by_spell(victim, SPELL_STONESKIN))
    {
      affect_from_char(victim, SPELL_STONESKIN);
    }
    if (affected_by_spell(victim, SPELL_IRONSKIN))
    {
      affect_from_char(victim, SPELL_IRONSKIN);
    }

    SET_BIT_AR(af[0].bitvector, AFF_WARDED);
    af[0].duration = 600;
    to_room = "$n becomes surrounded by a powerful magical ward!";
    to_vict = "You become surrounded by a powerful magical ward!";
    GET_STONESKIN(victim) = level * 60;
    break;

  case SPELL_EXPEDITIOUS_RETREAT: // transmutation
    af[0].location = APPLY_MOVE;
    af[0].modifier = 500;
    af[0].duration = level * 2;
    af[0].bonus_type = BONUS_TYPE_ENHANCEMENT;
    to_vict = "You feel expeditious.";
    to_room = "$n is now expeditious!";
    break;

  case SPELL_EYEBITE: // necromancy
    if (!can_disease(victim))
    {
      send_to_char(ch, "It seems your opponent is not susceptible to disease.\r\n");
      return;
    }
    if (HAS_FEAT(victim, FEAT_GRUBBY))
      GET_DC_BONUS(ch) -= 4;
    if (mag_resistance(ch, victim, 0))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE) ||
        HAS_EVOLUTION(victim, EVOLUTION_CELESTIAL_APPEARANCE))
      misc_bonus = get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_FORT, misc_bonus, casttype, level, NECROMANCY))
    {
      send_to_char(ch, "%s", CONFIG_NOEFFECT);
      return;
    }

    af[0].duration = 75;
    SET_BIT_AR(af[0].bitvector, AFF_DISEASE);
    to_vict = "You feel a powerful necromantic disease overcome you.";
    to_room = "$n suffers visibly as a powerful necromantic disease strikes $m!";
    break;

  case SPELL_FAERIE_FIRE: // evocation
    if (mag_resistance(ch, victim, 0))
      return;

    // need to make this show an outline around concealed, blue, displaced, invisible people
    SET_BIT_AR(af[0].bitvector, AFF_FAERIE_FIRE);
    af[0].duration = level;
    af[0].location = APPLY_AC_NEW;
    af[0].modifier = -2;
    accum_duration = FALSE;
    accum_affect = FALSE;
    to_room = "A pale blue light begins to glow around $n.";
    to_vict = "You are suddenly surrounded by a pale blue light.";
    break;

  case SPELL_FALSE_LIFE: // necromancy
    af[0].location = APPLY_HIT;
    af[0].modifier = 30;
    af[0].duration = 300;
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    GET_HIT(victim) += af[0].modifier;

    to_room = "$n grows strong with \tDdark\tn life!";
    to_vict = "You grow strong with \tDdark\tn life!";
    break;

  case SPELL_FEEBLEMIND: // enchantment
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_WILL, dc_mod + enchantment_bonus, casttype, level,
                    ENCHANTMENT))
    {
      return;
    }

    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;

    /* is_mind_affect = TRUE; */ /* Variable removed - was unused */

    af[0].location = APPLY_INT;
    af[0].duration = level;
    af[0].modifier = -(GET_REAL_INT(victim) - 3);

    af[1].location = APPLY_WIS;
    af[1].duration = level;
    af[1].modifier = -(GET_REAL_WIS(victim) - 3);

    af[2].location = APPLY_CHA;
    af[2].duration = level;
    af[2].modifier = -(GET_REAL_CHA(victim) - 3);

    to_room = "$n grasps $s head in pain, $s eyes glazing over!";
    to_vict = "Your head starts to throb and a wave of confusion washes over you.";
    break;

  case SPELL_CONFUSION: // enchantment
    if (!can_confuse(victim))
    {
      send_to_char(ch, "Your opponent seems to be immune to confusion effects.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_WILL, dc_mod + enchantment_bonus, casttype, level,
                    ENCHANTMENT))
    {
      return;
    }
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;

    SET_BIT_AR(af[0].bitvector, AFF_CONFUSED);
    af[0].duration = level;
    victim->confuser_idnum = GET_IDNUM(ch);
    to_room = "A look of utter confusion washes over $n's face.";
    to_vict = "You find yourself completely confused and disoriented.";
    break;

  case SPELL_ENTANGLE: // transmutation
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_REFL, 0, casttype, level, TRANSMUTATION))
      return;
    if (AFF_FLAGGED(victim, AFF_FREE_MOVEMENT))
      return;
    if (affected_by_spell(victim, PSIONIC_SLIP_THE_BONDS))
    {
      send_to_char(ch, "Your spell is resisted!\r\n");
      send_to_char(victim, "You avoid the effect due to your slip the bonds manifestation!\r\n");
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_ENTANGLED);
    af[0].duration = 10 + level;
    af[0].location = APPLY_DEX;
    af[0].modifier = -2;
    accum_duration = FALSE;
    to_room = "$n is grasped by waving and entangling vines!";
    to_vict = "You are grasped by waving and entangling vines!";
    break;

  case SPELL_FIRE_SHIELD: // evocation
    if (affected_by_spell(victim, SPELL_ACID_SHEATH) ||
        affected_by_spell(victim, SPELL_COLD_SHIELD))
    {
      send_to_char(ch, "You are already affected by an elemental shield!\r\n");
      return;
    }
    af[0].duration = 50;
    SET_BIT_AR(af[0].bitvector, AFF_FSHIELD);

    accum_duration = FALSE;
    to_vict = "A shield of flames surrounds you.";
    to_room = "$n is surrounded by shield of flames.";
    break;

  case SPELL_GASEOUS_FORM:
    af[0].duration = 2 * 10 * level; // 2 minutes / level
    SET_BIT_AR(af[0].bitvector, AFF_IMMATERIAL);
    af[1].duration = 2 * 10 * level; // 2 minutes / level
    SET_BIT_AR(af[1].bitvector, AFF_LEVITATE);
    to_room = "$n fades into a gaseous form.";
    to_vict = "You fade into a gaseous form.";
    break;

  case SPELL_FLY:
    /* Check if grounded by gale spirits */
    if (affected_by_spell(victim, SKILL_RUSH_OF_GALE_SPIRITS))
    {
      send_to_char(ch, "The violent winds prevent %s from taking flight!\r\n", GET_NAME(victim));
      if (ch != victim)
        send_to_char(victim, "The violent winds still prevent you from taking flight!\r\n");
      return;
    }
    af[0].duration = 600;
    SET_BIT_AR(af[0].bitvector, AFF_FLYING);
    to_room = "$n begins to fly above the ground!";
    to_vict = "You fly above the ground.";
    break;

  case SPELL_AIR_WALK:
    af[0].duration = 10 * 10 * level; // 10 minutes / level
    SET_BIT_AR(af[0].bitvector, AFF_FLYING);
    to_room = "$n begins to walk on air!";
    to_vict = "You begin to walk in air.";
    break;

  case SPELL_FREE_MOVEMENT:
    af[0].duration = 50;
    SET_BIT_AR(af[0].bitvector, AFF_FREE_MOVEMENT);

    accum_duration = FALSE;
    to_vict = "Your limbs feel looser as the free movement spell takes effect.";
    to_room = "$n's limbs now move freer.";
    break;

  case SPELL_GLOBE_OF_INVULN: // abjuration
    if (affected_by_spell(victim, SPELL_MINOR_GLOBE))
    {
      affect_from_char(victim, SPELL_MINOR_GLOBE);
    }

    af[0].duration = 50;
    SET_BIT_AR(af[0].bitvector, AFF_GLOBE_OF_INVULN);

    accum_duration = FALSE;
    to_vict = "A globe of invulnerability surrounds you.";
    to_room = "$n is surrounded by a globe of invulnerability.";
    break;

  case SPELL_GRACE: // transmutation
    af[0].location = APPLY_DEX;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 2 + (level / 5);
    af[0].bonus_type = BONUS_TYPE_ENHANCEMENT;
    to_vict = "You feel more dexterous!";
    to_room = "$n's appears to be more dexterous!";
    break;

  case SPELL_GRASPING_HAND: // evocation (also does damage)
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_REFL, 0, casttype, level, EVOCATION))
      return;
    if (affected_by_spell(victim, PSIONIC_SLIP_THE_BONDS))
    {
      send_to_char(ch, "Your spell is resisted!\r\n");
      send_to_char(victim, "You avoid the effect due to your slip the bonds manifestation!\r\n");
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_ENTANGLED);
    af[0].duration = dice(2, 4) - 1;
    accum_duration = FALSE;
    to_room = "$n's is grasped by the spell!";
    to_vict = "You are grasped by the magical hand!";
    break;

  case SPELL_GREASE: // divination
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_REFL, 0, casttype, level, DIVINATION))
    {
      send_to_char(ch, "You fail.\r\n");
      return;
    }

    af[0].location = APPLY_MOVE;
    af[0].modifier = (-20 - level) * 10;
    af[0].duration = level * 2;
    to_vict = "Your feet are all greased up!";
    to_room = "$n now has greasy feet!";
    break;

  case SPELL_GREATER_HEROISM: // enchantment
    if (affected_by_spell(victim, SPELL_HEROISM))
    {
      affect_from_char(victim, SPELL_HEROISM);
    }

    af[0].location = APPLY_HITROLL;
    af[0].modifier = 4;
    af[0].duration = 12 * level;
    af[0].bonus_type = BONUS_TYPE_MORALE;

    af[1].location = APPLY_SAVING_WILL;
    af[1].modifier = 4;
    af[1].duration = 12 * level;
    af[1].bonus_type = BONUS_TYPE_MORALE;

    af[2].location = APPLY_SAVING_FORT;
    af[2].modifier = 4;
    af[2].duration = 12 * level;
    af[2].bonus_type = BONUS_TYPE_MORALE;

    af[3].location = APPLY_SAVING_REFL;
    af[3].modifier = 4;
    af[3].duration = 12 * level;
    af[3].bonus_type = BONUS_TYPE_MORALE;

    af[4].location = APPLY_HIT;
    af[4].modifier = MIN(20, level);
    af[4].duration = 12 * level;
    af[4].bonus_type = BONUS_TYPE_MORALE;

    GET_HIT(victim) += af[4].modifier;

    to_room = "$n is now very heroic!";
    to_vict = "You feel very heroic.";
    break;

  case SPELL_GREATER_INVIS: // illusion
    if (!victim)
      victim = ch;

    af[0].duration = 10 + (level * 6);
    af[0].modifier = 4;
    af[0].location = APPLY_AC_NEW;
    SET_BIT_AR(af[0].bitvector, AFF_INVISIBLE);
    to_vict = "You vanish.";
    to_room = "$n slowly fades out of existence.";
    break;

  case SPELL_GREATER_MAGIC_FANG:
    if (!IS_ANIMAL(victim))
    {
      send_to_char(ch, "Magic fang can only be cast upon animals.\r\n");
      return;
    }
    af[0].location = APPLY_HITROLL;
    if (CLASS_LEVEL(ch, CLASS_DRUID) >= 20)
      af[0].modifier = 5;
    else if (CLASS_LEVEL(ch, CLASS_DRUID) >= 16)
      af[0].modifier = 4;
    else if (CLASS_LEVEL(ch, CLASS_DRUID) >= 12)
      af[0].modifier = 3;
    else if (CLASS_LEVEL(ch, CLASS_DRUID) >= 8)
      af[0].modifier = 2;
    else
      af[0].modifier = 1;
    af[0].duration = 5 * level;

    to_room = "$n is now affected by magic fang!";
    to_vict = "You are suddenly empowered by magic fang.";
    break;

  case SPELL_MINOR_ILLUSION: // illusion
    if (affected_by_spell(victim, SPELL_MINOR_ILLUSION))
    {
      send_to_char(ch, "You already have an illusory double.\r\n");
      return;
    }
    af[0].duration = 300;
    SET_BIT_AR(af[0].bitvector, AFF_MIRROR_IMAGED);
    to_room = "$n grins as a duplicate image pops up and smiles!";
    to_vict = "You watch as a duplicate image pops up and smiles at you!";
    GET_IMAGES(victim) = 1;
    break;

  case SPELL_GREATER_MIRROR_IMAGE: // illusion
    if (affected_by_spell(victim, SPELL_MINOR_ILLUSION))
    {
      affect_from_char(victim, SPELL_MINOR_ILLUSION);
    }
    if (affected_by_spell(victim, SPELL_MIRROR_IMAGE))
    {
      affect_from_char(victim, SPELL_MIRROR_IMAGE);
    }
    if (affected_by_spell(victim, SPELL_GREATER_MIRROR_IMAGE))
    {
      affect_from_char(victim, SPELL_GREATER_MIRROR_IMAGE);
    }

    af[0].duration = 300;
    SET_BIT_AR(af[0].bitvector, AFF_MIRROR_IMAGED);
    to_room = "$n grins as multiple images pop up and smile!";
    to_vict = "You watch as multiple images pop up and smile at you!";
    GET_IMAGES(victim) = 6 + (level / 3);
    break;

  case SPELL_GREATER_SPELL_MANTLE: // abjuration
    if (affected_by_spell(victim, SPELL_MANTLE))
    {
      affect_from_char(victim, SPELL_MANTLE);
    }

    af[0].duration = level * 4;
    SET_BIT_AR(af[0].bitvector, AFF_SPELL_MANTLE);
    GET_SPELL_MANTLE(victim) = 4;
    accum_duration = FALSE;
    to_room = "$n begins to shimmer from a greater magical mantle!";
    to_vict = "You begin to shimmer from a greater magical mantle.";
    break;

  case SPELL_HALT_UNDEAD: // necromancy
    if (!IS_UNDEAD(victim))
    {
      send_to_char(ch, "Your target is not undead.\r\n");
      return;
    }
    if (GET_LEVEL(victim) > 11)
    {
      send_to_char(ch, "Your target is too powerful to be affected by this enchantment.\r\n");
      return;
    }
    if (paralysis_immunity(victim))
      return;
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_WILL, paralysis_bonus, casttype, level, NECROMANCY))
    {
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_PARALYZED);
    af[0].duration = dice(1, 3) + 1;
    to_room = "$n is overcome by a powerful hold spell!";
    to_vict = "You are overcome by a powerful hold spell!";
    break;

  case SPELL_HASTE: // abjuration
    if (affected_by_spell(victim, SPELL_SLOW))
    {
      affect_from_char(victim, SPELL_SLOW);
      send_to_char(ch, "You dispel the slow spell!\r\n");
      send_to_char(victim, "Your slow spell is dispelled!\r\n");
      return;
    }

    af[0].duration = (level * 12);
    SET_BIT_AR(af[0].bitvector, AFF_HASTE);
    to_room = "$n begins to speed up!";
    to_vict = "You begin to speed up!";
    break;

  case SPELL_SHADOW_WALK: // illusion

    af[0].location = APPLY_DEX;
    af[0].modifier = 2;
    af[0].duration = MIN(10, level);
    af[0].bonus_type = BONUS_TYPE_INHERENT;

    to_room = "$n melds with the shadow realm, giving $m blinding speed.";
    to_vict = "You meld with the shadow realm, giving you blinding speed.";
    break;

  case SPELL_HEROISM: // necromancy
    if (affected_by_spell(victim, SPELL_GREATER_HEROISM))
    {
      send_to_char(ch, "The target is already heroic!\r\n");
      return;
    }
    af[0].location = APPLY_HITROLL;
    af[0].modifier = 2;
    af[0].duration = 300;

    af[1].location = APPLY_SAVING_WILL;
    af[1].modifier = 2;
    af[1].duration = 300;

    af[2].location = APPLY_SAVING_FORT;
    af[2].modifier = 2;
    af[2].duration = 300;

    af[3].location = APPLY_SAVING_REFL;
    af[3].modifier = 2;
    af[3].duration = 300;

    to_room = "$n is now heroic!";
    to_vict = "You feel heroic.";
    break;

  case SPELL_HIDEOUS_LAUGHTER: // enchantment
    if (GET_LEVEL(victim) > 8)
    {
      send_to_char(ch, "Your target is too powerful to be affected by this illusion.\r\n");
      return;
    }
    if (paralysis_immunity(victim))
      return;
    if (mag_resistance(ch, victim, 0))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      paralysis_bonus += get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_WILL, dc_mod + enchantment_bonus + paralysis_bonus, casttype,
                    level, ENCHANTMENT))
    {
      return;
    }

    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;

    /* is_mind_affect = TRUE; */ /* Variable removed - was unused */

    SET_BIT_AR(af[0].bitvector, AFF_PARALYZED);
    af[0].duration = dice(1, 4);
    to_room = "$n is overcome by a fit of hideous laughter!";
    to_vict = "You are overcome by a fit of hideous luaghter!";
    break;

  case ABILITY_PARALYZING_TOUCH:
    if (paralysis_immunity(victim))
      return;
    if (mag_resistance(ch, victim, 0))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      paralysis_bonus += get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_FORT, enchantment_bonus + paralysis_bonus, casttype, level,
                    NECROMANCY))
    {
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_PARALYZED);
    af[0].duration = paralyzing_touch_duration();
    to_room = "$n freezes in place!";
    to_vict = "You freeze in place!";
    break;

  case ABILITY_WEAKENING_TOUCH:
    if (mag_resistance(ch, victim, 0))
      return;
    af[0].duration = level;
    af[0].location = APPLY_STR;
    af[0].modifier = -dice(1, 6);
    af[0].bonus_type = BONUS_TYPE_PROFANE;
    to_vict = "You feel your body and strength wither!";
    to_room = "$n begins to wither before your eyes!";
    break;

  case ABILITY_DEGENERATIVE_TOUCH:
    if (mag_resistance(ch, victim, 0))
      return;
    af[0].duration = level;
    af[0].location = APPLY_HITROLL;
    af[0].modifier = -2;
    af[0].bonus_type = BONUS_TYPE_PROFANE;
    af[1].duration = level;
    af[1].location = APPLY_DAMROLL;
    af[1].modifier = -2;
    af[1].bonus_type = BONUS_TYPE_PROFANE;
    to_vict = "You feel your abilities wither!";
    to_room = "$n begins to wither before your eyes!";
    break;

  case ABILITY_DESTRUCTIVE_TOUCH:
    if (mag_resistance(ch, victim, 0))
      return;
    af[0].duration = level;
    af[0].location = APPLY_CON;
    af[0].modifier = -dice(1, 6);
    af[0].bonus_type = BONUS_TYPE_PROFANE;
    to_vict = "You feel your body and hardiness wither!";
    to_room = "$n begins to wither before your eyes!";
    break;


  case SPELL_HOLD_ANIMAL: // enchantment

    if (!IS_ANIMAL(victim))
    {
      send_to_char(ch, "This spell is only effective on animals.\r\n");
      return;
    }

    if (paralysis_immunity(victim))
    {
      send_to_char(ch, "Your target is unfazed.\r\n");
      return;
    }
    if (GET_LEVEL(victim) > 11)
    {
      send_to_char(ch, "Your target is too powerful to be affected by this enchantment.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      paralysis_bonus += get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_WILL, enchantment_bonus + paralysis_bonus, casttype, level,
                    ENCHANTMENT))
    {
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_PARALYZED);
    af[0].duration = dice(1, 3) + 1;
    to_room = "$n is overcome by a powerful hold spell!";
    to_vict = "You are overcome by a powerful hold spell!";
    break;

  case SPELL_HOLD_PERSON: // enchantment
    if (GET_LEVEL(victim) > 11)
    {
      send_to_char(ch, "Your target is too powerful to be affected by this enchantment.\r\n");
      return;
    }
    if (!IS_LIVING(victim))
    {
      send_to_char(ch, "This spell only works on living targets.\r\n");
      return;
    }
    if (paralysis_immunity(victim))
    {
      send_to_char(ch, "Your target is unfazed.\r\n");
      return;
    }
    if (paralysis_immunity(victim))
    {
      send_to_char(ch, "Your target is unfazed.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      paralysis_bonus += get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_WILL, enchantment_bonus + paralysis_bonus, casttype, level,
                    ENCHANTMENT))
    {
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_PARALYZED);
    af[0].duration = dice(1, 3) + 1;
    to_room = "$n is overcome by a powerful hold spell!";
    to_vict = "You are overcome by a powerful hold spell!";
    break;

  case SPELL_HOLD_MONSTER: // enchantment
    if (!IS_LIVING(victim))
    {
      send_to_char(ch, "This spell only works on living targets.\r\n");
      return;
    }
    if (paralysis_immunity(victim))
    {
      send_to_char(ch, "Your target is unfazed.\r\n");
      return;
    }
    if (paralysis_immunity(victim))
    {
      send_to_char(ch, "Your target is unfazed.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      paralysis_bonus += get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_WILL, enchantment_bonus + paralysis_bonus, casttype, level,
                    ENCHANTMENT))
    {
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_PARALYZED);
    af[0].duration = dice(1, 3) + 2;
    to_room = "$n is overcome by a powerful hold spell!";
    to_vict = "You are overcome by a powerful hold spell!";
    break;

  case ABILITY_BAAZ_DRACONIAN_DEATH_THROES:
    if (paralysis_immunity(victim))
    {
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      paralysis_bonus += get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_WILL, enchantment_bonus + paralysis_bonus, casttype, level,
                    ENCHANTMENT))
    {
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_PARALYZED);
    af[0].duration = 2;
    to_room = "$n is held fast by the paralyzing gas!";
    to_vict = "You are held fast by the paralyzing gas!";
    break;

  case SPELL_HORIZIKAULS_BOOM: // evocation
    if (!can_deafen(victim))
    {
      send_to_char(ch, "Your opponent doesn't seem deafable.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, EVOCATION))
    {
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_DEAF);
    af[0].duration = dice(2, 4);
    to_room = "$n is deafened by the blast!";
    to_vict = "You feel deafened by the blast!";
    break;

  case SPELL_INFRAVISION: // divination, shared
    af[0].duration = 300 + level * 25;
    SET_BIT_AR(af[0].bitvector, AFF_INFRAVISION);
    to_vict = "Your eyes glow red.";
    to_room = "$n's eyes glow red.";
    break;

  case SPELL_INTERPOSING_HAND: // evocation
    if (mag_resistance(ch, victim, 0))
      return;
    // no save

    af[0].location = APPLY_HITROLL;
    af[0].duration = 4 + level;
    af[0].modifier = -4;

    to_room = "A disembodied hand moves in front of $n!";
    to_vict = "A disembodied hand moves in front of you!";
    break;

  case SPELL_INVISIBLE: // illusion
    if (!victim)
      victim = ch;

    af[0].duration = 300 + (level * 6);
    af[0].modifier = 4;
    af[0].location = APPLY_AC_NEW;
    SET_BIT_AR(af[0].bitvector, AFF_INVISIBLE);
    to_vict = "You vanish.";
    to_room = "$n slowly fades out of existence.";
    break;

  case SPELL_REPULSION: // abjuration
    if (!victim)
      victim = ch;

    // Add the affect
    af[0].duration = level;
    af[0].modifier = 0;
    af[0].location = APPLY_NONE;
    SET_BIT_AR(af[0].bitvector, AFF_REPULSION);
    to_vict = "A bubble of repulsion forms around you.";
    to_room = "$n now has a bubble of force around them.";
    break;

  case SPELL_IRON_GUTS: // transmutation
    af[0].location = APPLY_SAVING_FORT;
    af[0].modifier = 3;
    af[0].duration = 300;

    to_room = "$n now has guts tough as iron!";
    to_vict = "You feel like your guts are tough as iron!";
    break;

  case SPELL_IRONSKIN: // transmutation
    if (affected_by_spell(victim, SPELL_STONESKIN))
    {
      affect_from_char(victim, SPELL_STONESKIN);
    }
    if (affected_by_spell(victim, WARLOCK_DARK_FORESIGHT))
    {
      affect_from_char(victim, WARLOCK_DARK_FORESIGHT);
    }
    if (affected_by_spell(victim, SPELL_EPIC_WARDING))
    {
      send_to_char(ch, "They already have a better ward active.\r\n");
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_WARDED);
    af[0].duration = 600;
    to_room = "$n's skin takes on the texture of iron!";
    to_vict = "Your skin takes on the texture of iron!";
    level = MAX(10, level);
    GET_STONESKIN(victim) = level * 35;
    break;

  case SPELL_IRRESISTIBLE_DANCE: // enchantment
    if (mag_resistance(ch, victim, 0))
      return;

    // no save, unless have special feat
    if (HAS_FEAT(ch, FEAT_PARALYSIS_RESIST))
    {
      if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
        paralysis_bonus += get_evolution_appearance_save_bonus(victim);
      savingthrow(ch, victim, SAVING_WILL, paralysis_bonus, /* +4 bonus from feat */
                  casttype, level, ENCHANTMENT);
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_PARALYZED);
    af[0].duration = dice(1, 3) + 1;
    to_room = "$n begins to dance uncontrollably!";
    to_vict = "You begin to dance uncontrollably!";
    break;

  case SPELL_JUMP: // transmutation

    af[0].duration = (CLASS_LEVEL(ch, CLASS_DRUID) + CLASS_LEVEL(ch, CLASS_RANGER)) * 10;
    SET_BIT_AR(af[0].bitvector, AFF_ACROBATIC);

    accum_affect = FALSE;
    accum_duration = FALSE;
    to_room = "$n feels much lighter on $s feet.";
    to_vict = "You feel much lighter on your feet.";
    break;

  case SPELL_MAGE_ARMOR: // conjuration
    if (affected_by_spell(victim, SPELL_EPIC_MAGE_ARMOR))
    {
      send_to_char(victim, "You are affected already by a more powerful magical armoring!\r\n");
      return;
    }

    af[0].location = APPLY_AC_NEW;
    af[0].modifier = 4;
    af[0].duration = 600;
    af[0].bonus_type = BONUS_TYPE_ARMOR;
    accum_duration = FALSE;
    to_vict = "You feel someone protecting you.";
    to_room = "$n is surrounded by magical armor!";
    break;

  case SPELL_EFFORTLESS_ARMOR: // transmutation
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 1 + MIN(5, level / 5);
    af[0].duration = 12 * level;
    af[0].bonus_type = BONUS_TYPE_UNIVERSAL;
    accum_duration = FALSE;
    to_vict = "You feel the restrictiveness of your armor lessen";
    to_room = "$n appears to be moving more fluidly.";
    break;

  case SPELL_MAGIC_FANG:

    if (!IS_ANIMAL(victim))
    {
      send_to_char(ch, "Magic fang can only be cast upon animals.\r\n");
      return;
    }

    af[0].location = APPLY_HITROLL;
    af[0].modifier = 1;
    af[0].duration = level;

    to_room = "$n is now affected by magic fang!";
    to_vict = "You are suddenly empowered by magic fang.";
    break;

  case SPELL_MASS_CHARISMA: // transmutation
    if (affected_by_spell(victim, SPELL_CHARISMA))
    {
      affect_from_char(victim, SPELL_CHARISMA);
    }

    af[0].location = APPLY_CHA;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 2 + (level / 5);
    to_vict = "You feel more charismatic!";
    to_room = "$n's charisma increases!";
    break;

  case SPELL_MASS_CUNNING: // transmutation
    if (affected_by_spell(victim, SPELL_CUNNING))
    {
      affect_from_char(victim, SPELL_CUNNING);
    }

    af[0].location = APPLY_INT;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 2 + (level / 5);

    to_vict = "You feel more intelligent!";
    to_room = "$n's intelligence increases!";
    break;

  case SPELL_MASS_ENDURANCE: // transmutation
    if (affected_by_spell(victim, SPELL_MASS_ENHANCE))
    {
      send_to_char(ch, "Your target already has a physical enhancement spell in effect.\r\n");
      send_to_char(
          victim,
          "You already have a physical enhancement spell in effect! (mass endurance failed)\r\n");
      return;
    }
    if (affected_by_spell(victim, SPELL_ENDURANCE))
    {
      affect_from_char(victim, SPELL_ENDURANCE);
    }

    af[0].location = APPLY_CON;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 2 + (level / 5);
    to_vict = "You feel more hardy!";
    to_room = "$n begins to feel more hardy!";
    break;

  case SPELL_MASS_GRACE: // transmutation
    if (affected_by_spell(victim, SPELL_MASS_ENHANCE))
    {
      send_to_char(ch, "Your target already has a physical enhancement spell in effect.\r\n");
      send_to_char(
          victim,
          "You already have a physical enhancement spell in effect! (mass grace failed)\r\n");
      return;
    }
    if (affected_by_spell(victim, SPELL_GRACE))
    {
      affect_from_char(victim, SPELL_GRACE);
    }

    af[0].location = APPLY_DEX;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 2 + (level / 5);
    to_vict = "You feel more dexterous!";
    to_room = "$n's appears to be more dexterous!";
    break;

  case SPELL_MASS_STRENGTH: // transmutation
    if (affected_by_spell(victim, SPELL_MASS_ENHANCE))
    {
      send_to_char(ch, "Your target already has a physical enhancement spell in effect.\r\n");
      send_to_char(
          victim,
          "You already have a physical enhancement spell in effect! (mass strength failed)\r\n");
      return;
    }
    if (affected_by_spell(victim, SPELL_STRENGTH))
    {
      affect_from_char(victim, SPELL_STRENGTH);
    }

    af[0].location = APPLY_STR;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 2 + (level / 5);
    to_vict = "You feel stronger!";
    to_room = "$n's muscles begin to bulge!";
    break;

  case SPELL_MASS_WISDOM: // transmutation
    if (affected_by_spell(victim, SPELL_WISDOM))
    {
      affect_from_char(victim, SPELL_WISDOM);
    }

    af[0].location = APPLY_WIS;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 2 + (level / 5);
    to_vict = "You feel more wise!";
    to_room = "$n's wisdom increases!";
    break;

  case SPELL_MASS_ENHANCE: // transmutation
    if (affected_by_spell(victim, SPELL_GRACE))
    {
      affect_from_char(victim, SPELL_GRACE);
    }
    if (affected_by_spell(victim, SPELL_MASS_GRACE))
    {
      affect_from_char(victim, SPELL_MASS_GRACE);
    }
    if (affected_by_spell(victim, SPELL_ENDURANCE))
    {
      affect_from_char(victim, SPELL_ENDURANCE);
    }
    if (affected_by_spell(victim, SPELL_MASS_ENDURANCE))
    {
      affect_from_char(victim, SPELL_MASS_ENDURANCE);
    }
    if (affected_by_spell(victim, SPELL_MASS_STRENGTH))
    {
      affect_from_char(victim, SPELL_MASS_STRENGTH);
    }
    if (affected_by_spell(victim, SPELL_STRENGTH))
    {
      affect_from_char(victim, SPELL_STRENGTH);
    }

    af[0].location = APPLY_STR;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 2 + (level / 5);
    af[0].bonus_type = BONUS_TYPE_ENHANCEMENT;

    af[1].location = APPLY_DEX;
    af[1].duration = (level * 12) + 100;
    af[1].modifier = 2 + (level / 5);
    af[1].bonus_type = BONUS_TYPE_ENHANCEMENT;

    af[2].location = APPLY_CON;
    af[2].duration = (level * 12) + 100;
    af[2].modifier = 2 + (level / 5);
    af[2].bonus_type = BONUS_TYPE_ENHANCEMENT;

    to_vict = "You feel your physical attributes enhanced!";
    to_room = "$n's physical attributes are enhanced!";
    break;

  case SPELL_MASS_HOLD_PERSON: // enchantment
    if (paralysis_immunity(victim))
    {
      send_to_char(ch, "Your target is unfazed.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      paralysis_bonus += get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_WILL, enchantment_bonus + paralysis_bonus, casttype, level,
                    ENCHANTMENT))
    {
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_PARALYZED);
    af[0].duration = dice(1, 3) + 1;
    to_room = "$n is overcome by a powerful hold spell!";
    to_vict = "You are overcome by a powerful hold spell!";
    break;

  case SPELL_MINOR_GLOBE: // abjuration
    if (affected_by_spell(victim, SPELL_GLOBE_OF_INVULN))
    {
      send_to_char(ch, "You are already affected by a globe spell!\r\n");
      return;
    }
    af[0].duration = 50;
    SET_BIT_AR(af[0].bitvector, AFF_MINOR_GLOBE);

    accum_duration = FALSE;
    to_vict = "A minor globe of invulnerability surrounds you.";
    to_room = "$n is surrounded by a minor globe of invulnerability.";
    break;

  case SPELL_MIND_BLANK: // abjuration
    af[0].duration = 50;
    SET_BIT_AR(af[0].bitvector, AFF_MIND_BLANK);

    accum_duration = FALSE;
    to_vict = "Your mind becomes blank from harmful magicks.";
    to_room = "$n's mind becomes blanked from harmful magicks.";
    break;

  case SPELL_MIND_FOG: // illusion
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_WILL, dc_mod + illusion_bonus, casttype, level, ILLUSION))
    {
      send_to_char(ch, "%s", CONFIG_NOEFFECT);
      return;
    }

    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;

    /* is_mind_affect = TRUE; */ /* Variable removed - was unused */

    af[0].location = APPLY_SAVING_WILL;
    af[0].duration = 10 + level;
    af[0].modifier = -10;
    to_room = "$n reels in confusion as a mind fog strikes $e!";
    to_vict = "You reel in confusion as a mind fog spell strikes you!";
    break;

  case SPELL_MIRROR_IMAGE: // illusion
    if (affected_by_spell(victim, SPELL_GREATER_MIRROR_IMAGE))
    {
      send_to_char(victim, "You are already affected by greater mirror image!\r\n");
      return;
    }
    if (affected_by_spell(victim, SPELL_MINOR_ILLUSION))
    {
      affect_from_char(victim, SPELL_MINOR_ILLUSION);
    }

    if (affected_by_spell(victim, SPELL_MIRROR_IMAGE))
    {
      affect_from_char(victim, SPELL_MIRROR_IMAGE);
    }

    af[0].duration = 300;
    SET_BIT_AR(af[0].bitvector, AFF_MIRROR_IMAGED);
    to_room = "$n grins as multiple images pop up and smile!";
    to_vict = "You watch as multiple images pop up and smile at you!";
    GET_IMAGES(victim) = 4 + MIN(5, (int)(level / 3));
    break;

  case SPELL_BANISHING_BLADE:
    af[0].duration = level;
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 1;
    to_vict = "A blade of bright green energy appears beside you.";
    to_room = "A blade of bright green energy appears beside $n.";
    break;

  case SPELL_PLANAR_SOUL:
    if (affected_by_spell(ch, AFFECT_PLANAR_SOUL_SURGE))
    {
      send_to_char(ch, "You cannot cast planar soul when you're already under the effect of a "
                       "planar soul surge.\r\n");
      return;
    }
    af[0].duration = level * 600;
    af[0].location = APPLY_INITIATIVE;
    af[0].modifier = 2;
    af[0].bonus_type = BONUS_TYPE_MORALE;
    SET_BIT_AR(af[0].bitvector, AFF_DETECT_ALIGN);

    af[1].duration = level * 600;
    af[1].location = APPLY_SKILL;
    af[1].modifier = 2;
    af[1].specific = ABILITY_PERCEPTION;
    af[1].bonus_type = BONUS_TYPE_MORALE;

    to_vict = "You feel the power of the outer planes fuse with your soul.";
    to_room = "An unknown power surges through $n's body.";
    break;

  case SPELL_HOSTILE_JUXTAPOSITION:
    if (affected_by_spell(ch, SPELL_GREATER_HOSTILE_JUXTAPOSITION))
    {
      send_to_char(ch, "You are already under the effect of a greater hostile juxtaposition.\r\n");
      return;
    }
    af[0].duration = level;
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 1;
    to_vict = "You sense a supernatural ability to reflect the next attack against you.";
    to_room = "You seem a gleam in $n's eye.";
    break;

  case SPELL_GREATER_HOSTILE_JUXTAPOSITION:
    if (affected_by_spell(ch, SPELL_HOSTILE_JUXTAPOSITION))
    {
      affect_from_char(ch, SPELL_HOSTILE_JUXTAPOSITION);
    }
    af[0].duration = level;
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 3;
    to_vict = "You sense a supernatural ability to reflect the next few attacks against you.";
    to_room = "You seem a gleam in $n's eye.";
    break;

  case SPELL_NIGHTMARE: // illusion
    if (mag_resistance(ch, victim, 0))
      return;

    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      misc_bonus = get_evolution_appearance_save_bonus(victim);

    if (savingthrow(ch, victim, SAVING_FORT, dc_mod + illusion_bonus + misc_bonus, casttype, level,
                    ILLUSION))
      return;

    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;

    /* is_mind_affect = TRUE; */ /* Variable removed - was unused */

    SET_BIT_AR(af[0].bitvector, AFF_FATIGUED);
    GET_MOVE(victim) -= level;
    af[0].duration = level;
    to_room = "$n is overcome by overwhelming fatigue from the nightmare!";
    to_vict = "You are overcome by overwhelming fatigue from the nightmare!";
    break;

  case SPELL_NON_DETECTION:
    af[0].duration = 25 + (level * 12);
    SET_BIT_AR(af[0].bitvector, AFF_NON_DETECTION);
    to_room = "$n briefly glows green!";
    to_vict = "You feel protection from scrying.";
    break;

  case SPELL_POISON: // enchantment, shared
    // poison check made above in passed_poison_checks
    af[0].location = APPLY_STR;
    if (casttype == CAST_INNATE || casttype == CAST_WEAPON_POISON) /* trelux for example */
      af[0].duration = GET_LEVEL(ch) * 5;
    else
      af[0].duration = level * 12;
    if (KNOWS_DISCOVERY(ch, ALC_DISC_MALIGNANT_POISON))
      af[0].duration = (int)(af[0].duration * 1.5);
    af[0].modifier = -2;
    SET_BIT_AR(af[0].bitvector, AFF_POISON);
    to_vict = "You feel very sick.";
    to_room = "$n gets violently ill!";
    break;

  case SPELL_POISON_BREATH: // evocation
    // poison check made above in passed_poison_checks
    // Apply CON debuff: 1d4 + 1 per size category above small
    {
      int size_bonus = MAX(0, GET_SIZE(ch) - SIZE_SMALL);
      af[0].location = APPLY_CON;
      af[0].duration = level * 10;
      af[0].modifier = -(dice(1, 4) + size_bonus);
      SET_BIT_AR(af[0].bitvector, AFF_POISON);
      to_vict = "You inhale the toxic fumes and feel your vitality draining away!";
      to_room = "$n chokes on toxic fumes, looking weakened!";
    }
    break;

  case SPELL_WIND_WALL:
    af[0].duration = level;
    SET_BIT_AR(af[0].bitvector, AFF_WIND_WALL);
    to_vict = "You are surrounded by a swirling wall of wind.";
    to_room = "$n is surrounded by a swirling wall of wind.";
    break;

  case SPELL_POWER_WORD_BLIND: // necromancy
    if (!can_blind(victim))
    {
      send_to_char(ch, "Your opponent doesn't seem blindable.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (is_immune_mind_affecting(ch, victim, true))
      return;

    af[0].location = APPLY_HITROLL;
    af[0].modifier = -4;
    af[0].duration = dice(1, 4) + 1;
    SET_BIT_AR(af[0].bitvector, AFF_BLIND);

    af[1].location = APPLY_AC_NEW;
    af[1].modifier = -4;
    af[1].duration = dice(1, 4) + 1;
    SET_BIT_AR(af[1].bitvector, AFF_BLIND);

    to_room = "$n seems to be blinded!";
    to_vict = "You have been blinded!";
    break;

  case SPELL_POWER_WORD_STUN: // divination
    if (!can_stun(victim))
    {
      send_to_char(ch, "It seems your opponent cannot be stunned.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (is_immune_mind_affecting(ch, victim, true))
      return;
    // no save

    SET_BIT_AR(af[0].bitvector, AFF_STUN);
    af[0].duration = dice(1, 4);
    to_room = "$n is stunned by a powerful magical word!";
    to_vict = "You are stunned by a powerful magical word!";
    break;

  case SPELL_PRAYER:
    if (affected_by_spell(victim, SPELL_BLESS))
    {
      affect_from_char(victim, SPELL_BLESS);
    }
    if (affected_by_spell(victim, SPELL_AID))
    {
      affect_from_char(victim, SPELL_AID);
    }

    af[0].location = APPLY_HITROLL;
    af[0].modifier = 5;
    af[0].duration = 300;
    af[0].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    af[1].location = APPLY_DAMROLL;
    af[1].modifier = 5;
    af[1].duration = 300;
    af[1].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    af[2].location = APPLY_SAVING_WILL;
    af[2].modifier = 3;
    af[2].duration = 300;
    af[2].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    af[3].location = APPLY_SAVING_FORT;
    af[3].modifier = 3;
    af[3].duration = 300;
    af[3].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    af[4].location = APPLY_SAVING_REFL;
    af[4].modifier = 3;
    af[4].duration = 300;
    af[4].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    af[5].location = APPLY_HIT;
    af[5].modifier = dice(4, 12) + level;
    af[5].duration = 300;
    af[5].bonus_type = BONUS_TYPE_CIRCUMSTANCE;

    GET_HIT(victim) += af[5].modifier;

    to_room = "$n is now divinely blessed and aided!";
    to_vict = "You feel divinely blessed and aided.";
    break;

  case SPELL_PRISMATIC_SPRAY: // illusion, does damage too
    if (mag_resistance(ch, victim, 0))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      paralysis_bonus += get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_WILL, illusion_bonus + paralysis_bonus, casttype, level,
                    ILLUSION))
    {
      return;
    }

    switch (dice(1, 4))
    {
    case 1:
      if (!can_stun(victim))
      {
        send_to_char(ch, "It seems your opponent cannot be stunned.\r\n");
        return;
      }
      SET_BIT_AR(af[0].bitvector, AFF_STUN);
      af[0].duration = dice(1, 6);
      to_room = "$n is stunned by the colors!";
      to_vict = "You are stunned by the colors!";
      break;
    case 2:
      if (paralysis_immunity(victim))
      {
        send_to_char(ch, "Your target is unfazed.\r\n");
        return;
      }
      SET_BIT_AR(af[0].bitvector, AFF_PARALYZED);
      af[0].duration = dice(1, 4);
      to_room = "$n is paralyzed by the colors!";
      to_vict = "You are paralyzed by the colors!";
      break;
    case 3:
      if (!can_blind(victim))
      {
        send_to_char(ch, "Your opponent doesn't seem blindable.\r\n");
        return;
      }
      af[0].location = APPLY_HITROLL;
      af[0].modifier = -4;
      af[0].duration = 25;
      SET_BIT_AR(af[0].bitvector, AFF_BLIND);

      af[1].location = APPLY_AC_NEW;
      af[1].modifier = -4;
      af[1].duration = 25;
      SET_BIT_AR(af[1].bitvector, AFF_BLIND);

      to_room = "$n seems to be blinded by the colors!";
      to_vict = "You have been blinded by the colors!";

      break;
    case 4:
      af[0].duration = level;
      SET_BIT_AR(af[0].bitvector, AFF_SLOW);
      to_room = "$n begins to slow down from the prismatic spray!";
      to_vict = "You feel yourself slow down because of the prismatic spray!";

      break;
    default:
      break;
    }
    break;

  case SPELL_PROT_FROM_EVIL: // abjuration
    af[0].duration = 600;
    SET_BIT_AR(af[0].bitvector, AFF_PROTECT_EVIL);
    to_vict = "You feel invulnerable to evil!";
    break;

  case SPELL_PROT_FROM_GOOD: // abjuration
    af[0].duration = 600;
    SET_BIT_AR(af[0].bitvector, AFF_PROTECT_GOOD);
    to_vict = "You feel invulnerable to good!";
    break;

  case SPELL_PROTECT_FROM_SPELLS: // divination
    af[1].location = APPLY_SAVING_WILL;
    af[1].modifier = 1;
    af[1].duration = 100;

    to_room = "$n is now protected from spells!";
    to_vict = "You feel protected from spells!";
    break;

  case SPELL_RAINBOW_PATTERN: // illusion
    if (!can_stun(victim))
    {
      send_to_char(ch, "It seems your opponent cannot be stunned.\r\n");
      return;
    }
    if (GET_LEVEL(victim) > 13)
    {
      send_to_char(ch, "Your target is too powerful to be affected by this illusion.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      misc_bonus += get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_WILL, dc_mod + illusion_bonus + misc_bonus, casttype, level,
                    ILLUSION))
    {
      return;
    }

    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;

    /* is_mind_affect = TRUE; */ /* Variable removed - was unused */

    SET_BIT_AR(af[0].bitvector, AFF_STUN);
    af[0].duration = dice(1, 4) + 2;
    to_room = "$n is stunned by the pattern of bright colors!";
    to_vict = "You are dazed by the pattern of bright colors!";
    break;

  case SPELL_RAY_OF_ENFEEBLEMENT: // necromancy
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_REFL, 0, casttype, level, NECROMANCY))
    {
      send_to_char(ch, "%s", CONFIG_NOEFFECT);
      return;
    }

    af[0].location = APPLY_STR;
    af[0].duration = dice(2, 3) + level / 5;
    af[0].modifier = -dice(2, 4);
    accum_duration = TRUE;
    to_room = "$n is struck by enfeeblement!";
    to_vict = "You feel enfeebled!";
    break;

  case SPELL_REGENERATION:
    af[0].duration = 100;
    SET_BIT_AR(af[0].bitvector, AFF_REGEN);

    accum_duration = FALSE;
    to_vict = "You begin regenerating.";
    to_room = "$n begins regenerating.";
    break;

  case SPELL_RESIST_ENERGY: // abjuration
    af[0].duration = 600;
    SET_BIT_AR(af[0].bitvector, AFF_ELEMENT_PROT);
    to_vict = "You feel a slight protection from energy!";
    to_room = "$n begins to feel slightly protected from energy!";
    break;

  case SPELL_SANCTUARY:
    af[0].duration = 100;
    SET_BIT_AR(af[0].bitvector, AFF_SANCTUARY);

    accum_duration = FALSE;
    to_vict = "A white aura momentarily surrounds you.";
    to_room = "$n is surrounded by a white aura.";
    break;

  case SPELL_SCARE: // illusion
    if (is_immune_fear(ch, victim, TRUE))
      return;
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_WILL,
                    illusion_bonus + dc_mod + (affected_by_aura_of_cowardice(victim) ? -4 : 0),
                    casttype, level, ILLUSION))
    {
      return;
    }
    /* is_mind_affect = TRUE; */ /* Variable removed - was unused */

    if (GET_LEVEL(victim) >= 10)
    {
      send_to_char(ch, "The victim is too powerful for this illusion!\r\n");
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_FEAR);
    af[0].duration = dice(2, 6);
    to_room = "$n is imbued with fear!";
    to_vict = "You feel scared and fearful!";
    break;

  case SPELL_FEAR: // illusion
    if (is_immune_fear(ch, victim, TRUE))
      return;
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_WILL,
                    illusion_bonus + dc_mod + (affected_by_aura_of_cowardice(victim) ? -4 : 0),
                    casttype, level, ILLUSION))
    {
      return;
    }
    /* is_mind_affect = TRUE; */ /* Variable removed - was unused */

    SET_BIT_AR(af[0].bitvector, AFF_FEAR);
    af[0].duration = dice(2, 6);
    to_room = "$n is imbued with fear!";
    to_vict = "You feel scared and fearful!";
    break;

  case SPELL_SCINT_PATTERN: // illusion
    if (!can_confuse(victim))
    {
      send_to_char(ch, "Your opponent seems to be immune to confusion effects.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    // no save

    SET_BIT_AR(af[0].bitvector, AFF_CONFUSED);
    af[0].duration = dice(2, 4) + 2;
    victim->confuser_idnum = GET_IDNUM(ch);
    to_room = "$n is confused by the scintillating pattern!";
    to_vict = "You are confused by the scintillating pattern!";
    break;

  case SPELL_SENSE_LIFE:
    to_vict = "Your feel your awareness improve.";
    to_room = "$n's eyes become aware of life forms!";
    af[0].duration = level * 25;
    SET_BIT_AR(af[0].bitvector, AFF_SENSE_LIFE);
    break;

  case SPELL_SHADOW_SHIELD: // illusion

    if (affected_by_spell(victim, SPELL_SHIELD))
    {
      affect_from_char(victim, SPELL_SHIELD);
    }

    af[0].location = APPLY_AC_NEW;
    af[0].modifier = 5;
    af[0].duration = level * 5;
    af[0].bonus_type = BONUS_TYPE_SHIELD;

    af[1].location = APPLY_RES_NEGATIVE;
    af[1].modifier = 100;
    af[1].duration = level * 5;
    af[1].bonus_type = BONUS_TYPE_RESISTANCE;

    af[2].location = APPLY_DR;
    af[2].modifier = 12;
    af[2].duration = level * 5;

    CREATE(new_dr, struct damage_reduction_type, 1);

    new_dr->duration = level * 5; /* Initialize duration field - CRITICAL FIX */
    new_dr->bypass_cat[0] = DR_BYPASS_CAT_MATERIAL;
    new_dr->bypass_val[0] = MATERIAL_ADAMANTINE;

    new_dr->bypass_cat[1] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[1] = 0; /* Unused. */

    new_dr->bypass_cat[2] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[2] = 0; /* Unused. */

    new_dr->amount = 12;
    new_dr->max_damage = -1;
    new_dr->spell = SPELL_SHADOW_SHIELD;
    new_dr->feat = FEAT_UNDEFINED;
    new_dr->next = GET_DR(victim);
    GET_DR(victim) = new_dr;

    to_vict = "You feel someone protecting you with the shadows.";
    to_room = "$n is surrounded by a shadowy shield!";
    break;

  case SPELL_SHIELD: // transmutation
    if (affected_by_spell(victim, SPELL_SHADOW_SHIELD))
    {
      send_to_char(victim, "You are already affected by shadow shield protection!\r\n");
      return;
    }

    af[0].location = APPLY_AC_NEW;
    af[0].modifier = 4;
    af[0].duration = 300;
    af[0].bonus_type = BONUS_TYPE_SHIELD;
    to_vict = "A magical shield of force appears in front of you.";
    to_room = "A magical shield of force appears in front of $n.";
    break;

  case SPELL_SHRINK_PERSON: // transmutation
    af[0].location = APPLY_SIZE;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = -1;
    to_vict = "You feel yourself shrinking!";
    to_room = "$n begins to shrink to being much smaller!";
    break;

  case SPELL_PLANAR_HEALING: // conjuration
    if (affected_by_spell(victim, SPELL_GREATER_PLANAR_HEALING))
    {
      if (ch == victim)
      {
        act("You are already under the effect of a more powerful spell.", FALSE, ch, 0, victim,
            TO_CHAR);
      }
      else
      {
        act("$N is already under the effect of a more powerful spell.", FALSE, ch, 0, victim,
            TO_CHAR);
      }
      return;
    }
    af[0].location = APPLY_FAST_HEALING;
    af[0].duration = 10 + MAX(1, level / 2);
    af[0].modifier = 1;
    to_vict = "You feel an outside power offer you enhanced healing.";
    break;

  case SPELL_GREATER_PLANAR_HEALING: // conjuration
    if (affected_by_spell(victim, SPELL_PLANAR_HEALING))
    {
      affect_from_char(victim, SPELL_PLANAR_HEALING);
    }
    af[0].location = APPLY_FAST_HEALING;
    af[0].duration = 10 + MAX(1, level / 2);
    af[0].modifier = 4;
    to_vict = "You feel an outside power offer you highly enhanced healing.";
    break;

  case SPELL_SLEEP: // enchantment
    if (GET_LEVEL(victim) >= 7 || is_immune_sleep)
    {
      send_to_char(ch, "The target is too powerful for this enchantment!\r\n");
      return;
    }
    if (sleep_immunity(victim))
    {
      send_to_char(ch, "Your target is unfazed.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (!CONFIG_PK_ALLOWED && !IS_NPC(ch) && !IS_NPC(victim))
      return;
    if (MOB_FLAGGED(victim, MOB_NOSLEEP))
    {
      send_to_char(ch, "Your victim doesn't seem vulnerable to your spell.");
      return;
    }
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      misc_bonus = get_evolution_appearance_save_bonus(victim);
    if (affected_by_spell(victim, SPELL_LULLABY))
      misc_bonus -= 2;
    if (savingthrow(ch, victim, SAVING_WILL, misc_bonus, casttype, level, ENCHANTMENT))
    {
      return;
    }

    af[0].duration = 100 + (level * 6);
    SET_BIT_AR(af[0].bitvector, AFF_SLEEP);

    if (GET_POS(victim) > POS_SLEEPING)
    {
      send_to_char(victim, "You feel very sleepy...  Zzzz......\r\n");
      act("$n goes to sleep.", TRUE, victim, 0, 0, TO_ROOM);
      if (FIGHTING(victim))
        stop_fighting(victim);
      change_position(victim, POS_SLEEPING);
      if (FIGHTING(ch) == victim)
        stop_fighting(ch);
    }
    break;

  case SPELL_SLOW: // abjuration
    if (affected_by_spell(victim, SPELL_HASTE) || affected_by_spell(victim, AFFECT_RACIAL_FLURRY))
    {
      /* the racial flurry (onslaught) is a haste affect too and goes the same way */
      affect_from_char(victim, SPELL_HASTE);
      affect_from_char(victim, AFFECT_RACIAL_FLURRY);
      send_to_char(ch, "You dispel the haste spell!\r\n");
      send_to_char(victim, "Your haste spell is dispelled!\r\n");
      return;
    }
    if (affected_by_spell(victim, PSIONIC_SLIP_THE_BONDS))
    {
      send_to_char(ch, "Your spell is resisted!\r\n");
      send_to_char(victim, "You avoid the effect due to your slip the bonds manifestation!\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_REFL, 0, casttype, level, ABJURATION))
    {
      send_to_char(ch, "%s", CONFIG_NOEFFECT);
      return;
    }

    af[1].duration = (level * 12);
    SET_BIT_AR(af[0].bitvector, AFF_SLOW);
    to_room = "$n begins to slow down!";
    to_vict = "You feel yourself slow down!";
    break;

  case SPELL_SPELL_MANTLE: // abjuration
    if (affected_by_spell(victim, SPELL_GREATER_SPELL_MANTLE))
    {
      send_to_char(ch, "A magical mantle is already in effect on target.\r\n");
      return;
    }

    af[0].duration = level * 3;
    SET_BIT_AR(af[0].bitvector, AFF_SPELL_MANTLE);
    GET_SPELL_MANTLE(victim) = 2;
    accum_duration = FALSE;
    to_room = "$n begins to shimmer from a magical mantle!";
    to_vict = "You begin to shimmer from a magical mantle.";
    break;

  case SPELL_SPELL_RESISTANCE:
    af[0].duration = 50 + level;
    SET_BIT_AR(af[0].bitvector, AFF_SPELL_RESISTANT);

    accum_duration = FALSE;
    to_vict = "You feel your spell resistance increase.";
    to_room = "$n's spell resistance increases.";
    break;

  case SPELL_SPELL_TURNING: // abjuration
    af[0].duration = 100;
    SET_BIT_AR(af[0].bitvector, AFF_SPELL_TURNING);

    accum_duration = FALSE;
    to_vict = "A spell-turning shield surrounds you.";
    to_room = "$n is surrounded by a spell turning shield.";
    break;

  case SPELL_STENCH:
    if (AFF_FLAGGED(victim, AFF_WIND_WALL))
    {
      send_to_char(ch, "The wall of wind surrounding you blows away the stench.\r\n");
      act("A wall of wind surrounding $n dissipates the stench", FALSE, ch, 0, 0, TO_ROOM);
      return;
    }
    if (GET_LEVEL(victim) >= 9)
    {
      return;
    }
    if (savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, ABJURATION))
    {
      return;
    }

    SET_BIT_AR(af[0].bitvector, AFF_NAUSEATED);
    af[0].duration = 3;
    to_room = "$n becomes nauseated from the stinky fumes!";
    to_vict = "You become nauseated from the stinky fumes!";
    break;

  case SPELL_STONESKIN:
    if (affected_by_spell(victim, SPELL_EPIC_WARDING) ||
        affected_by_spell(victim, SPELL_IRONSKIN) ||
        affected_by_spell(victim, WARLOCK_DARK_FORESIGHT))
    {
      send_to_char(ch, "A magical ward is already in effect on target.\r\n");
      return;
    }
    af[0].location = APPLY_DR;
    af[0].modifier = 0;
    af[0].duration = 600;
    to_room = "$n's skin becomes hard as rock!";
    to_vict = "Your skin becomes hard as stone.";

    CREATE(new_dr, struct damage_reduction_type, 1);

    new_dr->duration = 600; /* Initialize duration field - CRITICAL FIX */
    new_dr->bypass_cat[0] = DR_BYPASS_CAT_MATERIAL;
    new_dr->bypass_val[0] = MATERIAL_ADAMANTINE;

    new_dr->bypass_cat[1] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[1] = 0; /* Unused. */

    new_dr->bypass_cat[2] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[2] = 0; /* Unused. */

    new_dr->amount = 10;
    new_dr->max_damage = MAX(MIN(150, level * 10), 60);
    new_dr->spell = SPELL_STONESKIN;
    new_dr->feat = FEAT_UNDEFINED;
    new_dr->next = GET_DR(victim);
    GET_DR(victim) = new_dr;

    break;

  case SPELL_CUSHIONING_BANDS:
    af[0].location = APPLY_DR;
    af[0].modifier = 0;
    af[0].duration = 600;
    to_room = "$n's outer form ripples as unseen bands form a guard around $m.";
    to_vict =
        "The space around your body ripples as unseen bands of force form a guard around you.";

    CREATE(new_dr, struct damage_reduction_type, 1);

    new_dr->duration = 600; /* Initialize duration field - CRITICAL FIX */
    new_dr->bypass_cat[0] = DR_BYPASS_CAT_DAMTYPE;
    new_dr->bypass_val[0] = DAM_SLICE;

    new_dr->bypass_cat[1] = DR_BYPASS_CAT_DAMTYPE;
    new_dr->bypass_val[1] = DAM_PUNCTURE;

    new_dr->bypass_cat[2] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[2] = 0; /* Unused. */

    new_dr->amount = 2;
    new_dr->max_damage = MAX(MIN(120, level * 10), 60);
    new_dr->spell = SPELL_CUSHIONING_BANDS;
    new_dr->feat = FEAT_UNDEFINED;
    new_dr->next = GET_DR(victim);
    GET_DR(victim) = new_dr;

    break;

  case RACIAL_ABILITY_CRYSTAL_BODY:

    /* Remove the dr. */
    for (dr = GET_DR(ch); dr != NULL; dr = next_dr)
    {
      next_dr = dr->next; /* Save next pointer before potential removal */
      if (dr->spell == spellnum)
      {
        REMOVE_FROM_LIST(dr, GET_DR(ch), next);
        free(dr); /* Free the damage reduction structure */
      }
    }

    af[0].location = APPLY_DR;
    af[0].modifier = 3;
    af[0].duration = 24 + GET_CON_BONUS(ch) + level / 2;
    to_room = "\tCYou watch as $n's crystalline body becomes harder!\tn";
    to_vict = "\tCYour crystalline body becomes harder!\tn";

    CREATE(new_dr, struct damage_reduction_type, 1);

    new_dr->duration = 600;                       /* Initialize duration field - CRITICAL FIX */
    new_dr->bypass_cat[0] = DR_BYPASS_CAT_UNUSED; /* Fix: was missing bypass_cat[0] */
    new_dr->bypass_val[0] = 0;                    // Unused.

    new_dr->bypass_cat[1] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[1] = 0; // Unused.

    new_dr->bypass_cat[2] = DR_BYPASS_CAT_UNUSED;
    new_dr->bypass_val[2] = 0; // Unused.

    new_dr->amount = 3;
    new_dr->max_damage = -1;
    new_dr->spell = RACIAL_ABILITY_CRYSTAL_BODY;
    new_dr->feat = FEAT_UNDEFINED;
    new_dr->next = GET_DR(victim);
    GET_DR(victim) = new_dr;
    break;

  case RACIAL_ABILITY_INSECTBEING:

    af[0].location = APPLY_AC_NEW;
    af[0].bonus_type = BONUS_TYPE_RACIAL;
    af[0].duration = 24 + GET_CON_BONUS(ch) + level / 2;
    af[0].modifier = level / 6;

    af[1].location = APPLY_HITROLL;
    af[1].bonus_type = BONUS_TYPE_RACIAL;
    af[1].duration = 24 + GET_CON_BONUS(ch) + level / 2;
    af[1].modifier = level / 6;

    af[2].location = APPLY_SAVING_FORT;
    af[2].bonus_type = BONUS_TYPE_RACIAL;
    af[2].duration = 24 + GET_CON_BONUS(ch) + level / 2;
    af[2].modifier = level / 6;

    af[3].location = APPLY_SAVING_WILL;
    af[3].bonus_type = BONUS_TYPE_RACIAL;
    af[3].duration = 24 + GET_CON_BONUS(ch) + level / 2;
    af[3].modifier = level / 6;

    af[4].location = APPLY_SAVING_REFL;
    af[4].bonus_type = BONUS_TYPE_RACIAL;
    af[4].duration = 24 + GET_CON_BONUS(ch) + level / 2;
    af[4].modifier = level / 6;

    af[5].location = APPLY_DEX;
    af[5].bonus_type = BONUS_TYPE_RACIAL;
    af[5].duration = 24 + GET_CON_BONUS(ch) + level / 2;
    af[5].modifier = level / 6;

    to_vict = "\tCYou attune to your insect being!\tn";
    to_room = "\tC$n attunes to $s insect being!\tn";

    break;

  case RACIAL_ABILITY_CRYSTAL_FIST:

    af[0].location = APPLY_DAMROLL;
    af[0].bonus_type = BONUS_TYPE_RACIAL;
    af[0].duration = 24 + GET_CON_BONUS(ch) + level / 2;
    af[0].modifier = 3;

    to_vict = "\tCLarge, razor sharp crystals sprout from your hands and arms!\tn";
    to_room = "\tCRazor sharp crystals sprout from $n's arms and hands!\tn";

    break;

  case SPELL_STRENGTH: // transmutation
    af[0].location = APPLY_STR;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 2 + (level / 5);
    af[0].bonus_type = BONUS_TYPE_ENHANCEMENT;
    accum_duration = FALSE;
    to_vict = "You feel stronger!";
    to_room = "$n's muscles begin to bulge!";
    break;

  case SPELL_LESSER_EVOLUTION_SURGE: // conjuration
    if (victim != get_eidolon_in_room(ch))
    {
      send_to_char(ch, "This spell can only be cast upon your eidolon.\r\n");
      return;
    }
    if (affected_by_spell(victim, SPELL_EVOLUTION_SURGE) ||
        affected_by_spell(victim, SPELL_GREATER_EVOLUTION_SURGE))
    {
      send_to_char(ch,
                   "You eidolon is already affected by a more powerful version of this spell.\r\n");
      return;
    }
    af[0].location = APPLY_STR;
    af[0].duration = (level * 12);
    af[0].modifier = 2;
    af[0].bonus_type = BONUS_TYPE_EIDOLON;

    af[1].location = APPLY_DEX;
    af[1].duration = (level * 12);
    af[1].modifier = 2;
    af[1].bonus_type = BONUS_TYPE_EIDOLON;

    af[2].location = APPLY_CON;
    af[2].duration = (level * 12);
    af[2].modifier = 2;
    af[2].bonus_type = BONUS_TYPE_EIDOLON;

    af[3].location = APPLY_AC_NEW;
    af[3].duration = (level * 12);
    af[3].modifier = 2;
    af[3].bonus_type = BONUS_TYPE_EIDOLON;

    accum_duration = FALSE;
    to_vict = "You feel more powrful!";
    to_room = "$n seems to grow in prowess!";
    break;

  case SPELL_EVOLUTION_SURGE: // conjuration
    if (victim != get_eidolon_in_room(ch))
    {
      send_to_char(ch, "This spell can only be cast upon your eidolon.\r\n");
      return;
    }
    if (affected_by_spell(victim, SPELL_GREATER_EVOLUTION_SURGE))
    {
      send_to_char(ch,
                   "You eidolon is already affected by a more powerful version of this spell.\r\n");
      return;
    }
    // remove a weaker version of this spell and apply this new one
    if (affected_by_spell(victim, SPELL_LESSER_EVOLUTION_SURGE))
    {
      affect_from_char(victim, SPELL_LESSER_EVOLUTION_SURGE);
    }
    af[0].location = APPLY_STR;
    af[0].duration = (level * 12);
    af[0].modifier = 4;
    af[0].bonus_type = BONUS_TYPE_EIDOLON;

    af[1].location = APPLY_DEX;
    af[1].duration = (level * 12);
    af[1].modifier = 4;
    af[1].bonus_type = BONUS_TYPE_EIDOLON;

    af[2].location = APPLY_CON;
    af[2].duration = (level * 12);
    af[2].modifier = 4;
    af[2].bonus_type = BONUS_TYPE_EIDOLON;

    af[3].location = APPLY_AC;
    af[3].duration = (level * 12);
    af[3].modifier = 4;
    af[3].bonus_type = BONUS_TYPE_EIDOLON;

    accum_duration = FALSE;
    to_vict = "You feel more powrful!";
    to_room = "$n seems to grow in prowess!";
    break;

  case SPELL_GREATER_EVOLUTION_SURGE: // conjuration
    if (victim != get_eidolon_in_room(ch))
    {
      send_to_char(ch, "This spell can only be cast upon your eidolon.\r\n");
      return;
    }
    // remove a weaker version of this spell and apply this new one
    if (affected_by_spell(victim, SPELL_LESSER_EVOLUTION_SURGE))
    {
      affect_from_char(victim, SPELL_LESSER_EVOLUTION_SURGE);
    }
    if (affected_by_spell(victim, SPELL_EVOLUTION_SURGE))
    {
      affect_from_char(victim, SPELL_EVOLUTION_SURGE);
    }
    af[0].location = APPLY_STR;
    af[0].duration = (level * 12);
    af[0].modifier = 6;
    af[0].bonus_type = BONUS_TYPE_EIDOLON;

    af[1].location = APPLY_DEX;
    af[1].duration = (level * 12);
    af[1].modifier = 6;
    af[1].bonus_type = BONUS_TYPE_EIDOLON;

    af[2].location = APPLY_CON;
    af[2].duration = (level * 12);
    af[2].modifier = 6;
    af[2].bonus_type = BONUS_TYPE_EIDOLON;

    af[3].location = APPLY_AC;
    af[3].duration = (level * 12);
    af[3].modifier = 6;
    af[3].bonus_type = BONUS_TYPE_EIDOLON;

    accum_duration = FALSE;
    to_vict = "You feel more powrful!";
    to_room = "$n seems to grow in prowess!";
    break;

  case SPELL_STRENGTHEN_BONE:
    if (!IS_UNDEAD(victim))
      return;

    af[0].location = APPLY_AC_NEW;
    af[0].modifier = 2;
    af[0].duration = 600;
    af[0].bonus_type = BONUS_TYPE_RACIAL;
    to_vict = "You feel your bones harden.";
    to_room = "$n's bones harden!";
    break;

  case SPELL_SUNBEAM:  // evocation[light]
  case SPELL_SUNBURST: // divination, does damage and room affect
    if (!can_blind(victim))
    {
      send_to_char(ch, "Your opponent doesn't seem blindable.\r\n");
      return;
    }
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_REFL, 0, casttype, level, DIVINATION))
    {
      return;
    }

    af[0].location = APPLY_HITROLL;
    af[0].modifier = -4;
    af[0].duration = 25;
    SET_BIT_AR(af[0].bitvector, AFF_BLIND);

    af[1].location = APPLY_AC_NEW;
    af[1].modifier = -4;
    af[1].duration = 25;
    SET_BIT_AR(af[1].bitvector, AFF_BLIND);

    to_room = "$n seems to be blinded!";
    to_vict = "You have been blinded!";
    break;

  case SPELL_THUNDERCLAP: // abjuration
    success = 0;

    if (!can_deafen(victim))
    {
      send_to_char(ch, "Your opponent seems immune to being deafened.\r\n");
      return;
    }
    if (!savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, ABJURATION) &&
        !mag_resistance(ch, victim, 0))
    {
      af[0].duration = 10;
      SET_BIT_AR(af[0].bitvector, AFF_DEAF);

      act("You have been deafened!", FALSE, victim, 0, ch, TO_CHAR);
      act("$n seems to be deafened!", TRUE, victim, 0, ch, TO_ROOM);
      success = 1;
    }
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      misc_bonus += get_evolution_appearance_save_bonus(victim);
    if (!savingthrow(ch, victim, SAVING_WILL, misc_bonus, casttype, level, ABJURATION) &&
        !mag_resistance(ch, victim, 0))
    {
      if (!can_stun(victim))
      {
        send_to_char(ch, "It seems your opponent cannot be stunned.\r\n");
        return;
      }
      af[1].duration = dice(1, 4) + 1;
      SET_BIT_AR(af[1].bitvector, AFF_STUN);

      act("You have been stunned!", FALSE, victim, 0, ch, TO_CHAR);
      act("$n seems to be stunned!", TRUE, victim, 0, ch, TO_ROOM);
      success = 1;
    }

    if (!savingthrow(ch, victim, SAVING_REFL, 0, casttype, level, ABJURATION) &&
        !mag_resistance(ch, victim, 0))
    {
      change_position(victim, POS_SITTING);

      act("You have been knocked down!", FALSE, victim, 0, ch, TO_CHAR);
      act("$n is knocked down!", TRUE, victim, 0, ch, TO_ROOM);
    }

    if (!success)
      return;
    break;

  case SPELL_TIMESTOP: // abjuration
    af[0].duration = 14;
    SET_BIT_AR(af[0].bitvector, AFF_TIME_STOPPED);

    accum_duration = FALSE;
    to_vict = "The world around starts moving very slowly.";
    to_room = "$n begins to move outside of time.";
    break;

  case SPELL_TOUCH_OF_FATIGUE:
    if (mag_resistance(ch, victim, 0))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      misc_bonus = get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_WILL, enchantment_bonus + misc_bonus, casttype, level,
                    ENCHANTMENT))
    {
      send_to_char(ch, "%s", CONFIG_NOEFFECT);
      return;
    }
    if (attack_roll(ch, victim, ATTACK_TYPE_UNARMED, TRUE, 1) < 0)
    {
      return;
    }
    af[0].duration = level;
    SET_BIT_AR(af[0].bitvector, AFF_FATIGUED);
    to_vict = "You feel faitgued.";
    to_room = "$n looks fatigued.";
    break;

  case SPELL_TOUCH_OF_IDIOCY: // enchantment
    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_WILL, dc_mod + enchantment_bonus, casttype, level,
                    ENCHANTMENT))
    {
      send_to_char(ch, "%s", CONFIG_NOEFFECT);
      return;
    }

    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;

    /* is_mind_affect = TRUE; */ /* Variable removed - was unused */

    af[0].location = APPLY_INT;
    af[0].duration = 25 + (level * 12);
    af[0].modifier = -(dice(1, 6));

    af[1].location = APPLY_WIS;
    af[1].duration = 25 + (level * 12);
    af[1].modifier = -(dice(1, 6));

    af[2].location = APPLY_CHA;
    af[2].duration = 25 + (level * 12);
    af[2].modifier = -(dice(1, 6));

    accum_duration = TRUE;
    accum_affect = FALSE;
    to_room = "A look of idiocy crosses $n's face!";
    to_vict = "You feel very idiotic.";
    break;

  case SPELL_TRANSFORMATION: // necromancy
    af[0].duration = 50;
    SET_BIT_AR(af[0].bitvector, AFF_TFORM);

    accum_duration = FALSE;
    to_vict = "You feel your combat skill increase!";
    to_room = "The combat skill of $n increases!";
    break;

  case SPELL_TRUE_SEEING: // divination
    af[0].duration = 20 + level;
    SET_BIT_AR(af[0].bitvector, AFF_TRUE_SIGHT);
    to_vict = "Your eyes tingle, now with true-sight.";
    to_room = "$n's eyes become enhanced with true-sight!";
    break;

  case SPELL_TRUE_STRIKE: // illusion
    af[0].location = APPLY_HITROLL;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 20;
    to_vict = "You feel able to strike true!";
    to_room = "$n is now able to strike true!";
    break;

  case SPELL_WAIL_OF_THE_BANSHEE:                 // necromancy (does damage too)
    if (is_immune_death_magic(ch, victim, FALSE)) // FALSE because we show the message in mag_damage
      return;
    if (is_immune_fear(ch, victim, TRUE))
      return;
    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;

    if (mag_resistance(ch, victim, 0))
      return;
    if (savingthrow(ch, victim, SAVING_FORT,
                    dc_mod + (affected_by_aura_of_cowardice(victim) ? -4 : 0), casttype, level,
                    NECROMANCY))
    {
      return;
    }

    if (is_immune_mind_affecting(ch, victim, TRUE))
      return;

    /* is_mind_affect = TRUE; */ /* Variable removed - was unused */

    SET_BIT_AR(af[0].bitvector, AFF_FEAR);
    af[0].duration = dice(2, 6);
    to_room = "$n is imbued with fear!";
    to_vict = "You feel scared and fearful!";
    break;

  case SPELL_WATER_BREATHE:
    af[0].duration = 600;
    SET_BIT_AR(af[0].bitvector, AFF_SCUBA);
    to_vict = "You feel gills grow behind your neck.";
    to_room = "$n's neck grows gills!";
    break;

  case SPELL_LEVITATE: // transmutation
    af[0].duration = 600;
    SET_BIT_AR(af[0].bitvector, AFF_LEVITATE);
    to_vict = "As you raise your arms, you begin to float in the air.";
    to_room = "$n begins to slowly levitate above the ground!";
    break;

  case SPELL_WATERWALK: // transmutation
    af[0].duration = 600;
    SET_BIT_AR(af[0].bitvector, AFF_WATERWALK);
    to_vict = "You feel webbing between your toes.";
    to_room = "$n's feet grow webbing!";
    break;

  case SPELL_WAVES_OF_EXHAUSTION: // necromancy
    if (mag_resistance(ch, victim, 0))
      return;
    // no save
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      if (get_evolution_appearance_save_bonus(victim) == 100)
        return;

    SET_BIT_AR(af[0].bitvector, AFF_FATIGUED);
    GET_MOVE(victim) -= 20 + level;
    af[0].duration = level + 10;
    to_room = "$n is overcome by overwhelming exhaustion!!";
    to_vict = "You are overcome by overwhelming exhaustion!!";
    break;

  case SPELL_WAVES_OF_FATIGUE: // necromancy
    if (mag_resistance(ch, victim, 0))
      return;
    if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
      misc_bonus = get_evolution_appearance_save_bonus(victim);
    if (savingthrow(ch, victim, SAVING_FORT, misc_bonus, casttype, level, NECROMANCY))
    {
      return;
    }
    SET_BIT_AR(af[0].bitvector, AFF_FATIGUED);
    GET_MOVE(victim) -= 10 + level;
    af[0].duration = level;
    to_room = "$n is overcome by overwhelming fatigue!!";
    to_vict = "You are overcome by overwhelming fatigue!!";
    break;

  case SPELL_WEB: // conjuration
    if (MOB_FLAGGED(victim, MOB_NOGRAPPLE))
    {
      send_to_char(ch, "Your opponent doesn't seem webbable.\r\n");
      return;
    }
    if (affected_by_spell(victim, PSIONIC_SLIP_THE_BONDS))
    {
      send_to_char(ch, "Your spell is resisted!\r\n");
      send_to_char(victim, "You avoid the effect due to your slip the bonds manifestation!\r\n");
      return;
    }
    if (savingthrow(ch, victim, SAVING_REFL, 0, casttype, level, CONJURATION))
    {
      send_to_char(ch, "You fail.\r\n");
      return;
    }

    af[0].duration = 7 * level;
    SET_BIT_AR(af[0].bitvector, AFF_ENTANGLED);

    to_room = "$n is covered in a sticky magical web!";
    to_vict = "You are covered in a sticky magical web!";
    break;

  case SPELL_WEIRD: // illusion (also does damage)
    if (mag_resistance(ch, victim, 0))
      return;

    // no save, unless have special feat
    if (HAS_FEAT(ch, FEAT_PHANTASM_RESIST))
    {
      if (HAS_EVOLUTION(victim, EVOLUTION_UNDEAD_APPEARANCE))
        misc_bonus += get_evolution_appearance_save_bonus(victim);
      savingthrow(ch, victim, SAVING_WILL, illusion_bonus + 4 + misc_bonus, /* +4 bonus from feat */
                  casttype, level, ILLUSION);
      return;
    }

    af[0].location = APPLY_STR;
    af[0].duration = level;
    af[0].modifier = -(dice(1, 4));
    to_room = "$n's strength is withered!";
    to_vict = "You feel your strength wither!";

    if (can_stun(victim))
    {
      SET_BIT_AR(af[1].bitvector, AFF_STUN);
      af[1].duration = 1;
      to_room = "$n is stunned by a terrible WEIRD!";
      to_vict = "You are stunned by a terrible WEIRD!";
    }
    break;

  case SPELL_UNSEEN_SERVANT:
    af[0].location = APPLY_SPECIAL;
    af[0].modifier = 50 + (level * 5);
    af[0].duration = MAX(4, level / 2);
    to_room = "An unseen presence begins attending $n.";
    to_vict = "An unseen servant answers your call and lightens your burden.";
    break;

  case SPELL_MISLEAD:
    af[0].duration = MAX(2, level / 5);
    SET_BIT_AR(af[0].bitvector, AFF_REFUGE);
    SET_BIT_AR(af[0].bitvector, AFF_NOTRACK);
    to_room = "Misleading shadows coil around $n and scatter in every direction.";
    to_vict = "Misleading shadows conceal your trail and confuse pursuit.";
    break;

  case SPELL_SEQUESTER:
    af[0].duration = MAX(4, level / 2);
    SET_BIT_AR(af[0].bitvector, AFF_NOTELEPORT);
    to_room = "$n briefly fades from the reach of distant magic.";
    to_vict = "You feel cut off from teleportation and summoning magic.";
    break;

  case SPELL_SOUL_BIND:
    spell_school = NECROMANCY;
    if (mag_resistance(ch, victim, 0) ||
        savingthrow(ch, victim, SAVING_WILL, 0, casttype, level, NECROMANCY))
      return;
    af[0].duration = MAX(5, level);
    SET_BIT_AR(af[0].bitvector, AFF_DIM_LOCK);
    SET_BIT_AR(af[0].bitvector, AFF_NOTELEPORT);
    to_room = "A pale binding closes around $n's soul.";
    to_vict = "A pale binding anchors your soul to the material world.";
    break;

  case SPELL_DEATH_PACT:
    af[0].location = APPLY_SPECIAL;
    af[0].duration = MAX(2, level / 10);
    to_room = "$n's blood flashes with the dark power of a death pact.";
    to_vict = "A death pact fills your blood and keeps you standing beyond mortal limits.";
    break;

  case SPELL_SANDBLAST:
    if (mag_resistance(ch, victim, 0))
      return;
    if (!AFF_FLAGGED(victim, AFF_BLIND))
    {
      if (!can_blind(victim) || rand_number(0, MAX(1, GET_LEVEL(victim) / 10)) != 0 ||
          savingthrow(ch, victim, SAVING_REFL, 0, casttype, level, EVOCATION))
        return;

      af[0].location = APPLY_HITROLL;
      af[0].modifier = -4;
      af[0].duration = 1;
      SET_BIT_AR(af[0].bitvector, AFF_BLIND);
      af[1].location = APPLY_AC_NEW;
      af[1].modifier = -4;
      af[1].duration = 1;
      to_room = "$n is blinded by the swirling sand!";
      to_vict = "The swirling sand blinds you!";
    }
    else
    {
      if (!can_silence(victim) || rand_number(0, 5) != 0 ||
          savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, EVOCATION))
        return;

      affect_from_char(victim, SPELL_SANDBLAST);
      af[0].duration = 1;
      SET_BIT_AR(af[0].bitvector, AFF_SILENCED);
      to_room = "$n chokes as swirling sand fills $s lungs!";
      to_vict = "Swirling sand fills your lungs and silences you!";
    }
    break;

  case SPELL_FELL_FROST:
    if (mag_resistance(ch, victim, 0) ||
        savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, EVOCATION))
      return;

    if (AFF_FLAGGED(victim, AFF_SLOW))
    {
      if (paralysis_immunity(victim) || AFF_FLAGGED(victim, AFF_PARALYZED) ||
          rand_number(0, 1) != 0)
        return;
      affect_from_char(victim, SPELL_FELL_FROST);
      af[0].duration = 1;
      SET_BIT_AR(af[0].bitvector, AFF_PARALYZED);
      to_room = "$n freezes solid inside a crushing vortex of frost!";
      to_vict = "The frost locks your already-slow limbs in place!";
    }
    else
    {
      af[0].duration = 2;
      SET_BIT_AR(af[0].bitvector, AFF_SLOW);
      to_room = "$n's movements slow beneath a vortex of killing frost!";
      to_vict = "Your limbs slow beneath the spell's killing frost!";
    }
    break;

  case SPELL_ICE_TOMB:
    if (GET_HIT(victim) > MAX(80, GET_MAX_HIT(victim) / 5) || paralysis_immunity(victim) ||
        mag_resistance(ch, victim, 0) ||
        savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, NECROMANCY))
      return;
    af[0].duration = 1;
    SET_BIT_AR(af[0].bitvector, AFF_PARALYZED);
    to_room = "Ice crystallizes around $n, sealing $m in a frozen tomb!";
    to_vict = "Ice crystallizes around you and locks your body in place!";
    break;

  case SPELL_CONSTRICTION:
    if (mag_resistance(ch, victim, 0) ||
        savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, EVOCATION))
      return;
    if (IS_CASTING(victim))
    {
      act("The constricting force shatters $n's concentration!", FALSE, victim, NULL, NULL,
          TO_ROOM);
      send_to_char(victim, "The constricting force shatters your concentration!\r\n");
      resetCastingData(victim);
    }
    af[0].duration = 2;
    SET_BIT_AR(af[0].bitvector, AFF_SILENCED);
    to_room = "$n claws at $s throat, struggling to draw breath!";
    to_vict = "An invisible force constricts your throat and steals your voice!";
    break;

  case SPELL_SANDSTORM:
    if (mag_resistance(ch, victim, 0) ||
        savingthrow(ch, victim, SAVING_REFL, 0, casttype, level, EVOCATION))
      return;
    af[0].duration = 1;
    SET_BIT_AR(af[0].bitvector, AFF_STAGGERED);
    if (can_blind(victim))
    {
      af[1].location = APPLY_HITROLL;
      af[1].modifier = -4;
      af[1].duration = 1;
      SET_BIT_AR(af[1].bitvector, AFF_BLIND);
      af[2].location = APPLY_AC_NEW;
      af[2].modifier = -4;
      af[2].duration = 1;
    }
    to_room = "$n staggers through the devastating sandstorm!";
    to_vict = "The devastating sandstorm knocks you off balance and obscures your sight!";
    break;

  case SPELL_BLACKLIGHT_BURST:
    if (mag_resistance(ch, victim, 0) ||
        savingthrow(ch, victim, SAVING_WILL, 0, casttype, level, NECROMANCY))
      return;
    af[0].duration = 2;
    SET_BIT_AR(af[0].bitvector, AFF_SLOW);
    to_room = "$n's movements slow beneath the black light!";
    to_vict = "Your movements slow beneath the black light!";
    break;

  case SPELL_LICH_TOUCH:
    if (IS_DRAGON(victim))
      return;

    misc_bonus = -1;
    if (AFF_FLAGGED(victim, AFF_CSHIELD))
      misc_bonus -= 2;
    if (is_fire_elemental_target(victim))
      misc_bonus++;
    if (mag_resistance(ch, victim, 0) ||
        savingthrow(ch, victim, SAVING_FORT, misc_bonus, casttype, level, NECROMANCY))
      return;

    af[0].location = APPLY_STR;
    af[0].modifier = -1;
    af[0].duration = 2;
    accum_duration = TRUE;
    if (!AFF_FLAGGED(victim, AFF_SLOW))
    {
      af[1].spell = SPELL_SLOW;
      af[1].duration = MAX(1, level >> 4);
      SET_BIT_AR(af[1].bitvector, AFF_SLOW);
    }
    to_room = "$n shivers as $s strength and movements ebb away!";
    to_vict = "A deathly touch saps your strength and slows your movements!";
    break;

  case SPELL_BELTYNS_BURNING_BLOOD:
    if (!can_bleed(victim) || GET_HIT(victim) >= GET_MAX_HIT(victim) ||
        mag_resistance(ch, victim, 0) ||
        savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, NECROMANCY))
      return;
    af[0].duration = 2;
    SET_BIT_AR(af[0].bitvector, AFF_ON_FIRE);
    to_room = "$n's blood ignites beneath $s skin!";
    to_vict = "Your blood ignites beneath your skin!";
    break;

  case SPELL_BLACKMANTLE:
    if (mag_resistance(ch, victim, 0) ||
        savingthrow(ch, victim, SAVING_WILL, 0, casttype, level, NECROMANCY))
      return;
    af[0].duration = 4;
    SET_BIT_AR(af[0].bitvector, AFF_BLACKMANTLE);
    to_room = "A black mantle settles around $n and smothers every healing light.";
    to_vict = "A black mantle settles around you and smothers your ability to heal.";
    break;

  case SPELL_EARTHBLOOD:
    if (!can_bleed(victim) || IS_INCORPOREAL(victim) || paralysis_immunity(victim) ||
        mag_resistance(ch, victim, 0) ||
        savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, EVOCATION))
      return;
    af[0].duration = 1;
    SET_BIT_AR(af[0].bitvector, AFF_PARALYZED);
    to_room = "$n stops moving as elemental earth solidifies through $s body!";
    to_vict = "You cannot move as your blood and joints solidify into elemental earth!";
    break;

  case SPELL_DUST_DEVIL:
  {
    struct obj_data *weapon;
    int wear_slot;

    wear_slot = WEAR_WIELD_2H;
    weapon = GET_EQ(victim, wear_slot);
    if (weapon == NULL)
    {
      wear_slot = WEAR_WIELD_1;
      weapon = GET_EQ(victim, wear_slot);
    }
    if (weapon == NULL)
    {
      wear_slot = WEAR_WIELD_OFFHAND;
      weapon = GET_EQ(victim, wear_slot);
    }
    if (weapon == NULL || GET_OBJ_TYPE(weapon) != ITEM_WEAPON || OBJ_FLAGGED(weapon, ITEM_NODROP) ||
        IN_ROOM(victim) == NOWHERE || mag_resistance(ch, victim, 0) ||
        savingthrow(ch, victim, SAVING_REFL, 0, casttype, level, CONJURATION))
      return;

    act("A dust devil tears $p from your grasp!", FALSE, victim, weapon, NULL, TO_CHAR);
    act("A dust devil tears $p from $n's grasp!", FALSE, victim, weapon, NULL, TO_ROOM);
    weapon = unequip_char(victim, wear_slot);
    if (weapon != NULL)
      obj_to_room(weapon, IN_ROOM(victim));
    return;
  }

  case SPELL_SUFFOCATE:
    if (!can_silence(victim) || mag_resistance(ch, victim, 0) ||
        savingthrow(ch, victim, SAVING_FORT, 0, casttype, level, TRANSMUTATION))
      return;
    af[0].duration = 2;
    SET_BIT_AR(af[0].bitvector, AFF_SILENCED);
    to_room = "$n gasps as the air is torn from $s lungs!";
    to_vict = "The air is torn from your lungs, leaving you unable to speak!";
    break;

  case SPELL_SHADOW_FLUX:
    if (mag_resistance(ch, victim, 0) ||
        savingthrow(ch, victim, SAVING_WILL, 0, casttype, level, ILLUSION))
      return;
    af[0].location = APPLY_SPELL_RES;
    af[0].modifier = -(10 + MIN(20, level / 2));
    af[0].duration = 2;
    to_room = "A massive flux of shadow coils around $n and strips away magical defenses!";
    to_vict = "A massive flux of shadow strips away your magical defenses!";
    break;

  case SPELL_WISDOM: // transmutation
    af[0].location = APPLY_WIS;
    af[0].duration = (level * 12) + 100;
    af[0].modifier = 4;
    to_vict = "You feel more wise!";
    to_room = "$n's wisdom increases!";
    break;
  default:
    break;
  }

  /* slippery mind */
  if (!IS_NPC(victim) && HAS_FEAT(victim, FEAT_SLIPPERY_MIND) && spell_info[spellnum].violent)
  {
    send_to_char(victim, "\tW*Slippery Mind*\tn  ");
    if (savingthrow(ch, victim, SAVING_WILL, 0, casttype, level, spell_school))
      return;
  }

  /* If this is a mob that has this affect set in its mob file, do not perform
   * the affect.  This prevents people from un-sancting mobs by sancting them
   * and waiting for it to fade, for example. */
  if (IS_NPC(victim) && !affected_by_spell(victim, spellnum))
  {
    for (i = 0; i < MAX_SPELL_AFFECTS; i++)
    {
      for (j = 1; j < NUM_AFF_FLAGS; j++)
      {
        if (IS_SET_AR(af[i].bitvector, j) && AFF_FLAGGED(victim, j))
        {
          send_to_char(ch, "Target is already under the effect of %s", affected_bits[j]);
          return;
        }
      }
      for (j = 0; j < NUM_AFF2_FLAGS; j++)
      {
        if (IS_SET_AR(af[i].bitvector2, j) && AFF2_FLAGGED(victim, j))
        {
          send_to_char(ch, "Target is already under the effect of %s", affected2_bits[j]);
          return;
        }
      }
    }
  }

  /* If the victim is already affected by this spell, and the spell does not
   * have an accumulative effect, then fail the spell. */
  if (affected_by_spell(victim, spellnum) && !(accum_duration || accum_affect))
  {
    if (casttype == CAST_WEAPON_POISON)
    {
      ; /* nicer with no message here */
      return;
    }
    else if (spell_info[spellnum].violent)
    {
      send_to_char(ch, "%s", CONFIG_NOEFFECT);
      return;
    }
    else
    {
      // if it's a buff, we want to replace it instead of failing
      affect_from_char(victim, spellnum);
    }
  }

  if (spellnum >= PSIONIC_POWER_START && spellnum <= PSIONIC_POWER_END)
  {
    // tidier this way
    accum_affect = FALSE;
  }

  if (can_spell_be_extended(spellnum))
  {
    if (IS_SET(metamagic, METAMAGIC_EXTEND))
    {
      for (i = 0; i < MAX_SPELL_AFFECTS; i++)
      {
        af[i].duration = (int)(af[i].duration * 1.5);
      }
    }

    /* Extend Spell perk - applies to non-violent buff spells */
    int extend_bonus = get_extend_spell_bonus(ch, spellnum);
    if (extend_bonus > 100)
    {
      for (i = 0; i < MAX_SPELL_AFFECTS; i++)
      {
        int old_duration = af[i].duration;
        af[i].duration = af[i].duration * extend_bonus / 100;

        /* Ensure minimum +1 round bonus */
        if (old_duration > 0 && af[i].duration < old_duration + 1)
          af[i].duration = old_duration + 1;
      }
    }

    /* Master Enchanter perk - doubles duration of enchantment spells */
    if (spell_info[spellnum].schoolOfMagic == ENCHANTMENT)
    {
      double enchant_mult = get_master_enchanter_duration_multiplier(ch);
      if (enchant_mult > 1.0)
      {
        for (i = 0; i < MAX_SPELL_AFFECTS; i++)
        {
          if (af[i].duration > 0)
            af[i].duration = (int)((double)af[i].duration * enchant_mult);
        }
      }
    }

    /* Master Transmuter perk - increases duration of transmutation spells by 50% */
    if (spell_info[spellnum].schoolOfMagic == TRANSMUTATION)
    {
      double transmute_mult = get_master_transmuter_duration_multiplier(ch);
      if (transmute_mult > 1.0)
      {
        for (i = 0; i < MAX_SPELL_AFFECTS; i++)
        {
          if (af[i].duration > 0)
            af[i].duration = (int)((double)af[i].duration * transmute_mult);
        }
      }
    }

    /* Archmage of Control perk - increases duration of control effects by 50% */
    /* Check if spell applies any control effects */
    bool has_control_effect = FALSE;
    for (i = 0; i < MAX_SPELL_AFFECTS; i++)
    {
      if (IS_SET_AR(af[i].bitvector, AFF_CHARM) || IS_SET_AR(af[i].bitvector, AFF_CONFUSED) ||
          IS_SET_AR(af[i].bitvector, AFF_DAZED) || IS_SET_AR(af[i].bitvector, AFF_SLEEP))
      {
        has_control_effect = TRUE;
        break;
      }
    }

    if (has_control_effect)
    {
      double control_mult = get_archmage_control_duration_multiplier(ch);
      if (control_mult > 1.0)
      {
        for (i = 0; i < MAX_SPELL_AFFECTS; i++)
        {
          if (af[i].duration > 0)
            af[i].duration = (int)((double)af[i].duration * control_mult);
        }
      }
    }

    for (i = 0; i < MAX_SPELL_AFFECTS; i++)
    {
      if (af[i].duration > 0)
        af[i].duration = af[i].duration * get_spell_duration_bonus(ch) / 100;
      if (af[i].modifier > 0)
        af[i].modifier = af[i].modifier * get_spell_potency_bonus(ch) / 100;
    }
    /* Ectoplasmic Artisan I: +10% duration on metacreative buffs */
    if (is_spellnum_psionic(spellnum) && psionic_powers[spellnum].power_type == METACREATIVITY &&
        !spell_info[spellnum].violent)
    {
      int dur_bonus = get_ectoplasmic_artisan_duration_bonus(ch);
      if (dur_bonus > 0)
      {
        for (i = 0; i < MAX_SPELL_AFFECTS; i++)
        {
          if (af[i].duration > 0)
          {
            int old_duration = af[i].duration;
            af[i].duration = af[i].duration * (100 + dur_bonus) / 100;
            if (af[i].duration < old_duration + 1)
              af[i].duration = old_duration + 1;
          }
        }
      }
    }
  }

  /* send messages */
  if (to_vict != NULL)
    act(to_vict, FALSE, victim, 0, ch, TO_CHAR);
  if (to_caster != NULL)
    act(to_caster, FALSE, victim, NULL, ch, TO_VICT);
  if (to_room != NULL)
    act(to_room, ACT_CONDENSE_VALUE, victim, 0, ch, to_caster ? TO_NOTVICT : TO_ROOM);

  if (is_immune_to_ability_drain)
  {
    for (i = 0; i < MAX_SPELL_AFFECTS; i++)
    {
      if (af[i].modifier < 0 && (af[i].location == APPLY_STR || af[i].location == APPLY_DEX ||
                                 af[i].location == APPLY_CON))
      {
        af[i].modifier = 0;
      }
    }
  }

  apply_psionic_dominion_extension(ch, victim, spellnum, af, MAX_SPELL_AFFECTS);

  for (i = 0; i < MAX_SPELL_AFFECTS; i++)
  {
    if (af[i].bitvector[0] || af[i].bitvector[1] || af[i].bitvector[2] || af[i].bitvector[3] ||
        (af[i].location != APPLY_NONE))
    {
      if (casttype == CAST_POTION)
        if (KNOWS_DISCOVERY(ch, ALC_DISC_EXTEND_POTION))
          af[i].duration *= 2;
      affect_join(victim, af + i, accum_duration, FALSE, accum_affect, FALSE);
    }
  }

  if (spellnum == SPELL_REPULSION)
  {
    /* Set up fresh pass/fail tracking after any prior copy of the buff was replaced. */
    clear_repulsion_lists(victim);
    ensure_repulsion_lists(victim);
  }

  /* Linked Menace perk - apply AC penalty after successful Telepathy debuff */
  if (ch && spellnum >= PSIONIC_POWER_START && spellnum <= PSIONIC_POWER_END &&
      psionic_powers[spellnum].power_type == TELEPATHY && has_linked_menace(ch))
  {
    struct affected_type menace_af;
    new_affect(&menace_af);
    menace_af.spell = spellnum;
    menace_af.location = APPLY_AC_NEW;
    menace_af.modifier = -2;
    menace_af.duration = level * 12;
    menace_af.bonus_type = BONUS_TYPE_UNIVERSAL;
    affect_join(victim, &menace_af, FALSE, FALSE, FALSE, FALSE);
    send_to_char(victim,
                 "\tRYour mind reels from the mental assault - your reflexes falter!\tn\r\n");
  }

  /* Hive Commander perk - mark target for +3 DC and grant allies +2 to hit */
  if (ch && spellnum >= PSIONIC_POWER_START && spellnum <= PSIONIC_POWER_END &&
      psionic_powers[spellnum].power_type == TELEPATHY && has_psionic_hive_commander(ch))
  {
    apply_hive_commander_mark(ch, victim);
  }

  /* Absolute Geas: violent telepathy powers have 10% chance to apply debuffs */
  if (ch && spell_info[spellnum].violent && spellnum >= PSIONIC_POWER_START &&
      spellnum <= PSIONIC_POWER_END && psionic_powers[spellnum].power_type == TELEPATHY &&
      has_psionic_absolute_geas(ch))
  {
    apply_absolute_geas_debuffs(ch, victim, GET_PSIONIC_LEVEL(ch));
  }

  if (HAS_FEAT(ch, FEAT_DRAGON_LINK) && is_riding_dragon_mount(ch) && !recursive_call)
  {
    mag_affects_full(level, (ch), RIDING(ch), wpn, spellnum, savetype, casttype, metamagic, true);
  }
}

#undef WARD_THRESHOLD

/* This function is used to provide services to mag_groups.  This function is
 * the one you should change to add new group spells. */
static void perform_mag_groups(int level, struct char_data *ch, struct char_data *tch,
                               struct obj_data *obj, int spellnum, int savetype, int casttype)
{
  switch (spellnum)
  {
  case SPELL_DEATH_PACT:
    mag_affects(level, ch, tch, obj, SPELL_DEATH_PACT, savetype, casttype, 0);
    break;
  case WARLOCK_FLEE_THE_SCENE:
    mag_affects(level, ch, tch, obj, WARLOCK_FLEE_THE_SCENE, savetype, casttype, 0);
    break;
  case AFFECT_PRESCIENCE:
    mag_affects(level, ch, tch, obj, AFFECT_PRESCIENCE, savetype, casttype, 0);
    break;
  case AFFECT_RALLYING_CRY:
    mag_affects(level, ch, tch, obj, AFFECT_RALLYING_CRY, savetype, casttype, 0);
    break;
  case AFFECT_GLORYS_CALL:
    mag_affects(level, ch, tch, obj, AFFECT_GLORYS_CALL, savetype, casttype, 0);
    break;
  case AFFECT_INSPIRE_COURAGE:
    mag_affects(level, ch, tch, obj, AFFECT_INSPIRE_COURAGE, savetype, casttype, 0);
    break;
  case AFFECT_INSPIRE_GREATNESS:
    mag_affects(level, ch, tch, obj, AFFECT_INSPIRE_GREATNESS, savetype, casttype, 0);
    break;
  case AFFECT_FINAL_STAND:
    mag_affects(level, ch, tch, obj, AFFECT_FINAL_STAND, savetype, casttype, 0);
    break;
  case SPELL_GROUP_HEAL:
    mag_points(level, ch, tch, obj, SPELL_HEAL, savetype, casttype);
    mag_unaffects(level, ch, tch, obj, SPELL_HEAL, savetype, casttype);
    break;
  case SPELL_COMMUNAL_MOUNT:
    mag_summons(level, tch, NULL, SPELL_MOUNT, savetype, casttype);
    break;
  case SPELL_COMMUNAL_PROTECTION_FROM_ARROWS:
    mag_affects(level, ch, tch, obj, SPELL_PROTECTION_FROM_ARROWS, savetype, casttype, 0);
    break;
  case SPELL_COMMUNAL_RESIST_ENERGY:
    mag_affects(level, ch, tch, obj, SPELL_RESIST_ENERGY, savetype, casttype, 0);
    break;
  case SPELL_COMMUNAL_SPIDER_CLIMB:
    mag_affects(level, ch, tch, obj, SPELL_SPIDER_CLIMB, savetype, casttype, 0);
    break;
  case SPELL_COMMUNAL_STONESKIN:
    mag_affects(level, ch, tch, obj, SPELL_STONESKIN, savetype, casttype, 0);
    break;
  case SPELL_RAGE:
    mag_affects(level, ch, tch, obj, SPELL_RAGE, savetype, casttype, 0);
    break;
  case SPELL_MASS_DAZE:
    mag_affects(level, ch, tch, obj, SPELL_DAZE_MONSTER, savetype, casttype, 0);
    break;
  case ABILITY_CHANNEL_POSITIVE_ENERGY:
    if (!IS_UNDEAD(tch))
      mag_points(compute_channel_energy_level(ch), ch, tch, obj, ABILITY_CHANNEL_POSITIVE_ENERGY,
                 savetype, casttype);
    break;
  case ABILITY_CHANNEL_NEGATIVE_ENERGY:
    if (IS_UNDEAD(tch))
      mag_points(compute_channel_energy_level(ch), ch, tch, obj, ABILITY_CHANNEL_NEGATIVE_ENERGY,
                 savetype, casttype);
    break;
  case SPELL_GROUP_SHIELD_OF_FAITH:
    mag_affects(level, ch, tch, obj, SPELL_SHIELD_OF_FAITH, savetype, casttype, 0);
    break;
  case SPELL_MASS_ENLARGE_PERSON:
    mag_affects(level, ch, tch, obj, SPELL_ENLARGE_PERSON, savetype, casttype, 0);
    break;
  case SPELL_MASS_REDUCE_PERSON:
    mag_affects(level, ch, tch, obj, SPELL_REDUCE_PERSON, savetype, casttype, 0);
    break;
  case SPELL_MASS_ANT_HAUL:
    mag_affects(level, ch, tch, obj, SPELL_ANT_HAUL, savetype, casttype, 0);
    break;
  case SPELL_COMMUNAL_PROTECTION_FROM_ENERGY:
    mag_affects(level, ch, tch, obj, SPELL_PROTECTION_FROM_ENERGY, savetype, casttype, 0);
    break;
  case SPELL_TACTICAL_ACUMEN:
    mag_affects(level, ch, tch, obj, SPELL_TACTICAL_ACUMEN, savetype, casttype, 0);
    break;
  case SPELL_MASS_FALSE_LIFE:
    mag_affects(level, ch, tch, obj, SPELL_FALSE_LIFE, savetype, casttype, 0);
    break;
  case SPELL_MASS_HASTE:
    mag_affects(level, ch, tch, obj, SPELL_HASTE, savetype, casttype, 0);
    break;
  case SPELL_MASS_CURE_CRIT:
    mag_points(level, ch, tch, obj, SPELL_CURE_CRITIC, savetype, casttype);
    break;
  case SPELL_MASS_CURE_SERIOUS:
    mag_points(level, ch, tch, obj, SPELL_CURE_SERIOUS, savetype, casttype);
    break;
  case SPELL_MASS_CURE_MODERATE:
    mag_points(level, ch, tch, obj, SPELL_CURE_MODERATE, savetype, casttype);
    break;
  case SPELL_MASS_CURE_LIGHT:
    mag_points(level, ch, tch, obj, SPELL_CURE_LIGHT, savetype, casttype);
    break;
  case SPELL_GROUP_VIGORIZE:
    mag_points(level, ch, tch, obj, SPELL_VIGORIZE_CRITICAL, savetype, casttype);
    break;
  case SPELL_CIRCLE_A_EVIL:
    mag_affects(level, ch, tch, obj, SPELL_PROT_FROM_EVIL, savetype, casttype, 0);
    break;
  case SPELL_CIRCLE_A_GOOD:
    mag_affects(level, ch, tch, obj, SPELL_PROT_FROM_GOOD, savetype, casttype, 0);
    break;
  case SPELL_INVISIBILITY_SPHERE:
    mag_affects(level, ch, tch, obj, SPELL_INVISIBLE, savetype, casttype, 0);
    break;
  case SPELL_GROUP_RECALL:
    spell_recall(level, ch, tch, NULL, casttype);
    break;
  case SPELL_MASS_FLY:
    mag_affects(level, ch, tch, obj, SPELL_FLY, savetype, casttype, 0);
    break;
  case SPELL_MASS_CHARM_MONSTER:
    effect_charm(ch, tch, SPELL_CHARM_MONSTER, casttype, level);
    break;
  case SPELL_MASS_CUNNING:
    mag_affects(level, ch, tch, obj, SPELL_MASS_CUNNING, savetype, casttype, 0);
    break;
  case SPELL_MASS_CHARISMA:
    mag_affects(level, ch, tch, obj, SPELL_MASS_CHARISMA, savetype, casttype, 0);
    break;
  case SPELL_MASS_WISDOM:
    mag_affects(level, ch, tch, obj, SPELL_MASS_WISDOM, savetype, casttype, 0);
    break;
  case SPELL_MASS_ENHANCE:
    mag_affects(level, ch, tch, obj, SPELL_MASS_ENHANCE, savetype, casttype, 0);
    break;
  case SPELL_AID:
    mag_affects(level, ch, tch, obj, SPELL_AID, savetype, casttype, 0);
    break;
  case SPELL_PRAYER:
    mag_affects(level, ch, tch, obj, SPELL_PRAYER, savetype, casttype, 0);
    break;
  case SPELL_MASS_ENDURANCE:
    mag_affects(level, ch, tch, obj, SPELL_MASS_ENDURANCE, savetype, casttype, 0);
    break;
  case SPELL_MASS_GRACE:
    mag_affects(level, ch, tch, obj, SPELL_MASS_GRACE, savetype, casttype, 0);
    break;
  case SPELL_MASS_STRENGTH:
    mag_affects(level, ch, tch, obj, SPELL_MASS_STRENGTH, savetype, casttype, 0);
    break;
  case SPELL_ANIMAL_SHAPES:
    /* found in act.other.c */
    perform_wildshape(tch, rand_number(1, (NUM_SHAPE_TYPES - 1)), spellnum);
    break;
  case SPELL_SHADOW_WALK:
    mag_affects(level, ch, tch, obj, SPELL_SHADOW_WALK, savetype, casttype, 0);
    break;
  case PSIONIC_INTELLECT_FORTRESS:
    mag_affects(level, ch, tch, obj, PSIONIC_INTELLECT_FORTRESS, savetype, casttype, 0);
    break;
  case PSIONIC_TOWER_OF_IRON_WILL:
    mag_affects(level, ch, tch, obj, PSIONIC_TOWER_OF_IRON_WILL, savetype, casttype, 0);
    break;
  case SPELL_HOLY_AURA:
    mag_affects(level, ch, tch, obj, SPELL_HOLY_AURA, savetype, casttype, 0);
    break;
  default:
    if (can_mastermind_power(ch, spellnum))
    {
      if (IS_SET(spell_info[spellnum].routines, MAG_AFFECTS))
        mag_affects(level, ch, tch, obj, spellnum, savetype, casttype, 0);
      else if (IS_SET(spell_info[spellnum].routines, MAG_POINTS))
        mag_points(level, ch, tch, obj, SPELL_CURE_MODERATE, savetype, casttype);
    }
    break;
  }
}

/* Every spell that affects the group should run through here perform_mag_groups
 * contains the switch statement to send us to the right magic. Group spells
 * affect everyone grouped with the caster who is in the room, caster last. To
 * add new group spells, you shouldn't have to change anything in mag_groups.
 * Just add a new case to perform_mag_groups.
 * UPDATE:  added some to_char and to_room messages here for fun  */
void mag_groups(int level, struct char_data *ch, struct obj_data *obj, int spellnum, int savetype,
                int casttype)
{
  const char *to_char = NULL, *to_room = NULL;
  struct char_data *tch = NULL;
  struct group_data *group;
  struct iterator_data iterator = {0};
  bool hit_self = FALSE, hit_leader = FALSE;

  if (ch == NULL)
    return;

  switch (spellnum)
  {
  case SPELL_HOLY_AURA:
    to_char = "You speak words of divine power and is surrounded by a holy aura!\tn";
    to_room = "$n speaks words of divine power and is surrounded by a holy aura!\tn";
    break;
  case SPELL_TACTICAL_ACUMEN:
    to_char = "You speak words of combat tactics and courage!\tn";
    to_room = "$n speaks words of combat tactics and courage!\tn";
    break;
  case SPELL_GROUP_HEAL:
    to_char = "You summon massive beams of healing light!\tn";
    to_room = "$n summons massive beams of healing light!\tn";
    break;
  case SPELL_GROUP_SHIELD_OF_FAITH:
    to_char = "You manifest magical armoring for your companions!\tn";
    to_room = "$n manifests magical armoring for $s companions!\tn";
    break;
  case SPELL_MASS_HASTE:
    to_char = "You spin quickly with an agile magical flourish!\tn";
    to_room = "$n spins quickly with an agile magical flourish!\tn";
    break;
  case SPELL_CIRCLE_A_EVIL:
    to_char = "You draw a 6-point magical star in the air!\tn";
    to_room = "$n draw a 6-point magical star in the air!\tn";
    break;
  case SPELL_CIRCLE_A_GOOD:
    to_char = "You draw a 5-point magical star in the air!\tn";
    to_room = "$n draw a 5-point magical star in the air!\tn";
    break;
  case SPELL_INVISIBILITY_SPHERE:
    to_char = "Your magicks brings forth an invisibility sphere!\tn";
    to_room = "$n brings forth an invisibility sphere!\tn";
    break;
  case SPELL_GROUP_RECALL:
    to_char = "You create a huge ball of light that consumes the area!\tn";
    to_room = "$n creates a huge ball of light that consumes the area!\tn";
    break;
  case SPELL_MASS_FLY:
    to_char = "Your magicks brings strong magical winds to aid in flight!\tn";
    to_room = "$n brings strong magical winds to aid in flight!\tn";
    break;
  case SPELL_ANIMAL_SHAPES:
    to_char = "You transform your group!\tn";
    to_room = "$n transforms $s group!\tn";
    break;
  case SPELL_COMMUNAL_MOUNT:
    to_char = "You summon forth mounts for each member of your party.";
    to_room = "$n summons forth riding horses.";
    break;
  case PSIONIC_INTELLECT_FORTRESS:
    to_char = "You manifest a psychic fortress against psionic attacks!";
    to_room = "$n manifests a psychic fortress against psionic attacks!";
    break;
  case PSIONIC_TOWER_OF_IRON_WILL:
    to_char = "You manifest a tower of iron will against psionic attacks!";
    to_room = "$n manifests a tower of iron will against psionic attacks!";
    break;
  default:
    break;
  }

  /* if you are not groupped, just hit self with this spell and exit */
  group = GROUP(ch);
  if (group == NULL || group->members == NULL)
  {
    perform_mag_groups(level, ch, ch, obj, spellnum, savetype, casttype);
    return;
  }

  tch = (struct char_data *)merge_iterator(&iterator, group->members);
  if (tch == NULL)
  {
    perform_mag_groups(level, ch, ch, obj, spellnum, savetype, casttype);
    return;
  }

  if (to_char != NULL)
    act(to_char, FALSE, ch, 0, 0, TO_CHAR);
  if (to_room != NULL)
    act(to_room, FALSE, ch, 0, 0, TO_ROOM);

  for (; tch != NULL; tch = (struct char_data *)next_in_list(&iterator))
  {
    if (IN_ROOM(tch) != IN_ROOM(ch))
      continue;

    if (tch == ch) /* this is a dummy check added due to an uknown bug with lists :(  -zusuk */
      hit_self = TRUE;

    /* this is a dummy check added due to an uknown bug with lists :(  -zusuk */
    if (group->leader && group->leader == tch)
      hit_leader = TRUE;

    perform_mag_groups(level, ch, tch, obj, spellnum, savetype, casttype);
  }
  remove_iterator(&iterator);

  /* this is a dummy check added due to an uknown bug with lists :(  -zusuk */
  if (!hit_self)
  {
    perform_mag_groups(level, ch, ch, obj, spellnum, savetype, casttype);

    if (ch == group->leader)
      hit_leader = TRUE;
  }

  /* this is a dummy check added due to an uknown bug with lists :(  -zusuk */
  if (!hit_leader && group->leader && IN_ROOM(group->leader) == IN_ROOM(ch))
    perform_mag_groups(level, ch, group->leader, obj, spellnum, savetype, casttype);

  if (affected_by_spell(ch, PSIONIC_ABILITY_MASTERMIND))
    affect_from_char(ch, PSIONIC_ABILITY_MASTERMIND);
}

/** Mass spells affect every creature in the room except the caster,
 * and his group members.
 */
bool mag_masses(int level, struct char_data *ch, struct obj_data *obj, int spellnum, int savetype,
                int casttype, int metamagic)
{
  struct char_data *tch = NULL, *tch_next;
  int isEffect = FALSE;
  bool isUnEffect = false;
  bool isDamage = false;
  bool skip_groups = false;
  bool blasted = false;

  switch (spellnum)
  {
  case SPELL_STENCH:
    isEffect = TRUE;
    break;
  case SPELL_ACID:
  case ABILITY_KAPAK_ACID:
  case SPELL_BLADES:
    isDamage = true;
    break;
  /** Psionics **/
  case PSIONIC_DEMORALIZE:
    isEffect = TRUE;
    skip_groups = true;
    break;
  case PSIONIC_ENERGY_STUN:
    isDamage = true;
    isEffect = TRUE;
    skip_groups = true;
    break;

  case PSIONIC_PSIONIC_BLAST:
    // because this only benefits from intervals of 2 psp.
    // we aren't deducting psp in mag_damage, we do it here.
    isEffect = TRUE;
    skip_groups = true;
    break;

  case PSIONIC_INFLICT_PAIN:
    // because this only benefits from intervals of 2 psp.
    // we aren't deducting psp in mag_damage, we do it here.
    if (GET_AUGMENT_PSP(ch) < 4)
    {
      // need to spend 4 augmented psp or more in order for it to be an AoE effect
      mag_affects(level, ch, tch, obj, spellnum, metamagic, 1, casttype);
      return true;
    }
    isEffect = TRUE;
    skip_groups = true;
    break;

  case PSIONIC_MENTAL_DISRUPTION:
    // because this only benefits from intervals of 2 psp.
    // we aren't deducting psp in mag_damage, we do it here.
    isEffect = TRUE;
    skip_groups = true;
    break;

  case PSIONIC_ERADICATE_INVISIBILITY:
    // because this only benefits from intervals of 2 psp.
    // we aren't deducting psp in mag_unaffects, we do it here.
    isUnEffect = TRUE;
    skip_groups = true;
    break;

  case PSIONIC_DEADLY_FEAR:
    // because this only benefits from intervals of 2 psp.
    // we aren't deducting psp in mag_damage, we do it here.
    if (GET_AUGMENT_PSP(ch) < 8)
    {
      // need to spend 4 augmented psp or more in order for it to be an AoE effect
      mag_affects(level, ch, tch, obj, spellnum, metamagic, 1, casttype);
      return true;
    }
    isEffect = TRUE;
    skip_groups = true;
    break;

  case PSIONIC_SHATTER_MIND_BLANK:
    isUnEffect = TRUE;
    skip_groups = true;
    break;
  default:
    break;
  }

  for (tch = world[IN_ROOM(ch)].people; tch; tch = tch_next)
  {
    tch_next = tch->next_in_room;
    if (tch == ch)
      continue;

    if (skip_groups && !aoeOK(ch, tch, spellnum))
      continue;

    if (spellnum == PSIONIC_PSIONIC_BLAST)
    {
      if (DEAD(tch) || GET_POS(tch) <= POS_STUNNED || MOB_FLAGGED(tch, MOB_NOKILL) ||
          !pvp_ok(ch, tch, FALSE))
        continue;

      /* The attack starts combat even when the target resists or saves. */
      if (!FIGHTING(ch) && GET_POS(ch) > POS_STUNNED)
        set_fighting(ch, tch);
      if (!FIGHTING(tch))
        set_fighting(tch, ch);
      blasted = true;
    }

    if (isEffect)
      mag_affects(level, ch, tch, obj, spellnum, savetype, casttype, metamagic);
    if (isUnEffect)
      mag_unaffects(level, ch, tch, obj, spellnum, savetype, casttype);
    if (isDamage)
      mag_damage(level, ch, tch, obj, spellnum, metamagic, 1, casttype);
  }

  if (spellnum == PSIONIC_PSIONIC_BLAST && !blasted)
  {
    send_to_char(ch, "There is nobody here you can hit with a psionic blast.\r\n");
    return false;
  }
  return true;
}

// CHARM PERSON CHARM_PERSON - enchantment (found in spells.c)
// ENCHANT WEAPON ENCHANT_ITEM - enchantment (spells.c)

//  pass values spellnum
// spellnum = spellnum
// -1 = no spellnum, no special handling
// -2 = tailsweep
//  return values
// 0 = not allowed to hit target
// 1 = allowed to hit target

int aoeOK(struct char_data *ch, struct char_data *tch, int spellnum)
{
  // immorts that are nohas
  if (!IS_NPC(tch) && GET_LEVEL(tch) >= LVL_IMMORT && PRF_FLAGGED(tch, PRF_NOHASSLE))
    return 0;

  if (!tch)
    return 0;

  // rare reverse where we want to always AOE.
  if ((spellnum == WARLOCK_ELDRITCH_BLAST || spellnum == WARLOCK_CRITICAL_ELDRITCH_BLAST) &&
      GET_ELDRITCH_ESSENCE(ch) == WARLOCK_UTTERDARK_BLAST && IS_UNDEAD(tch))
    return 1;

  // skip self - tested
  if (tch == ch)
    return 0;

  if ((!IS_NPC(ch) && PRF_FLAGGED(ch, PRF_CONTAIN_AOE)) ||
      (IS_NPC(ch) && ch->master && !IS_NPC(ch->master) && PRF_FLAGGED(ch->master, PRF_CONTAIN_AOE)))
  {
    if (!FIGHTING(ch) || !FIGHTING(tch))
    {
      return 0;
    }
    if (!is_player_grouped(FIGHTING(tch), ch))
    {
      return 0;
    }
  }

  // earthquake currently doesn't work on flying victims
  if ((spellnum == SPELL_EARTHQUAKE) && is_flying(tch))
    return 0;

  // tailsweep currently doesn't work on flying victims
  if ((spellnum == -2) && is_flying(tch))
    return 0;

  // same group, skip
  if (GROUP(tch) && GROUP(ch) && GROUP(ch) == GROUP(tch))
    return 0;

  if (IS_NPC(tch) && tch->mission_owner > 0 && !is_mission_mob(ch, tch))
    return 0;

  // don't hit the charmee of a group member
  if (tch->master)
    if (AFF_FLAGGED(tch, AFF_CHARM) && GROUP(tch->master) && GROUP(ch) &&
        GROUP(ch) == GROUP(tch->master))
      return 0;

  // charmee, don't hit a group member of master
  if (ch->master)
    if (AFF_FLAGGED(ch, AFF_CHARM) && GROUP(ch->master) && GROUP(tch) &&
        GROUP(tch) == GROUP(ch->master))
      return 0;

  // charmee, don't hit a charmee of group member of master
  if (ch->master && tch->master)
    if (AFF_FLAGGED(ch, AFF_CHARM) && AFF_FLAGGED(tch, AFF_CHARM) && GROUP(ch->master) &&
        GROUP(tch->master) && GROUP(ch->master) == GROUP(tch->master))
      return 0;

  // don't hit your master
  if (ch->master)
    if (AFF_FLAGGED(ch, AFF_CHARM) && ch->master == tch)
      return 0;

  // don't hit your master's ungrouped charmies

  // don't hit your charmee
  if (tch->master)
    if (AFF_FLAGGED(tch, AFF_CHARM) && tch->master == ch)
      return 0;

  // npc that isn't charmed shouldn't hurt other npc's
  if (IS_NPC(ch) && !AFF_FLAGGED(ch, AFF_CHARM) && IS_NPC(tch))
    return 0;

  // PK MUD settings
  if (CONFIG_PK_ALLOWED)
  {
    // PK settings
  }
  else
  {
    // if pc cast, !pk mud, skip pc
    if (!IS_NPC(ch) && !IS_NPC(tch))
      return 0;

    if (!IS_NPC(ch) && AFF_FLAGGED(tch, AFF_CHARM) && !tch->master)
      return 1;

    // do not hit pc charmee
    if (!IS_NPC(ch) && AFF_FLAGGED(tch, AFF_CHARM) && !IS_NPC(tch->master))
      return 0;

    // charmee shouldn't hit pc's
    if (IS_NPC(ch) && AFF_FLAGGED(ch, AFF_CHARM) && ch->master && !IS_NPC(ch->master) &&
        !IS_NPC(tch))
      return 0;
  }

  return 1;
}

/* Central AoE effect processing function
 * This function handles all area of effect abilities that affect everyone in the room.
 * It iterates through all people in the caster's room, checks aoeOK(), and applies
 * effects via a callback function.
 *
 * Parameters:
 *   ch         - The character casting/using the AoE effect
 *   spellnum   - The spell/skill number for aoeOK checking
 *   callback   - Function pointer that applies the effect to each valid target
 *                Returns: 1 if target was affected, 0 if not
 *   callback_data - Optional pointer to pass additional data to callback
 *
 * Returns: Number of targets successfully affected
 *
 * Example usage:
 *   int apply_my_damage(struct char_data *ch, struct char_data *tch, void *data) {
 *     int dam = *((int *)data);
 *     return damage(ch, tch, dam, MY_SPELL, DAM_FIRE, FALSE) > 0 ? 1 : 0;
 *   }
 *   int my_damage = dice(6, 8);
 *   int victims = aoe_effect(ch, MY_SPELL, apply_my_damage, &my_damage);
 */
int aoe_effect(struct char_data *ch, int spellnum,
               int (*callback)(struct char_data *ch, struct char_data *tch, void *data),
               void *callback_data)
{
  struct char_data *tch, *next_tch;
  int affected_count = 0;

  if (!ch || !callback)
    return 0;

  for (tch = world[IN_ROOM(ch)].people; tch; tch = next_tch)
  {
    next_tch = tch->next_in_room;

    if (aoeOK(ch, tch, spellnum))
    {
      if (callback(ch, tch, callback_data))
        affected_count++;
    }
  }

  return affected_count;
}

/* Every spell that affects an area (room) runs through here.  These are
 * generally offensive spells.  This calls mag_damage to do the actual damage.
 * All spells listed here must also have a case in mag_damage() in order for
 * them to work. Area spells have limited targets within the room. */
void mag_areas(int level, struct char_data *ch, struct obj_data *obj, int spellnum, int metamagic,
               int savetype, int casttype)
{
  struct char_data *tch = NULL, *next_tch = NULL;
  const char *to_char = NULL, *to_room = NULL;
  int isEffect = FALSE, is_eff_and_dam = FALSE, is_uneffect = FALSE;
  int temp_meta = 0, temp_class, damage_percent = 100, wind_speed = 5;
  bool meteor_impact_published = false;
  zone_rnum zone;

  if (ch == NULL)
    return;

  temp_class = GET_CASTING_CLASS(ch);

  /* to add spells just add the message here plus an entry in mag_damage for
   * the damaging part of the spell.   */
  switch (spellnum)
  {
  case WARLOCK_TENACIOUS_PLAGUE:
    break;
  case WARLOCK_ELDRITCH_BLAST:
    to_char = "You conjure an immense beam of eldritch energy that explodes through the area!";
    to_room = "$n conjures an immense beam of eldritch energy that explodes through the area!";
    break;
  case SPELL_CALL_LIGHTNING_STORM:
    to_char = "You call down a furious lightning storm upon the area!";
    to_room = "$n raises $s arms and calls down a furious lightning storm!";
    break;
  case SPELL_BLACK_TENTACLES:
    to_char = "You call forth many large, black tentacles from the ground!";
    to_room = "$n calls forth many large, black tentacles from the ground!";
    isEffect = TRUE;
    break;
  case SPELL_RAIN_OF_BLOOD:
    to_char = "You call down a horrible crimson rain of burning blood!";
    to_room = "$n calls down a horrible crimson rain of burning blood!";
    break;
  case SPELL_ROT:
    to_char = "You call forth a ravenous tide of living rot!";
    to_room = "$n calls forth a ravenous tide of living rot!";
    break;
  case SPELL_SANDSTORM:
    to_char = "You conjure a devastating storm of scouring sand!";
    to_room = "$n conjures a devastating storm of scouring sand!";
    is_eff_and_dam = TRUE;
    break;
  case SPELL_BLACKLIGHT_BURST:
    to_char = "You detonate a burst of black light and negative energy!";
    to_room = "$n detonates a burst of black light and negative energy!";
    is_eff_and_dam = TRUE;
    break;
  case SPELL_SHADOW_BURST:
    to_char = "You bathe the area in an explosion of shadow energy!";
    to_room = "$n bathes the area in an explosion of shadow energy!";
    break;
  case SPELL_PHANTASMAL_BLADES:
    to_char = "You send a swarm of phantasmal blades whirling through the area!";
    to_room = "$n sends a swarm of phantasmal blades whirling through the area!";
    break;
  case SPELL_SOUL_TEMPEST:
    to_char = "You call forth a tempest of howling spirits!";
    to_room = "$n calls forth a tempest of howling spirits!";
    break;
  case SPELL_CYCLONE:
    to_char = "You call down a fierce cyclone upon the area!";
    to_room = "$n calls down a fierce cyclone upon the area!";
    if (!IS_NPC(ch) && IN_ROOM(ch) != NOWHERE)
    {
      zone = GET_ROOM_ZONE(IN_ROOM(ch));
      if (zone != NOWHERE && zone <= top_of_zone_table)
        wind_speed = get_cached_zone_wind_speed(zone_table[zone].number, 5);
      damage_percent = cyclone_damage_percent(true, wind_speed);
      if (damage_percent < 100)
      {
        if (OUTSIDE(ch))
          send_to_char(ch, "The lack of wind reduces the cyclone's force.\r\n");
        else
          send_to_char(ch, "Being indoors reduces the cyclone's force.\r\n");
      }
    }
    break;
  case SPELL_LAVA_BURST:
    /* RoL invokes its merge hook here, but its merge table has no lava-burst pairing. */
    to_char = "The area explodes in a massive burst of red-hot lava!";
    to_room = "The area explodes in a massive burst of red-hot lava around $n!";
    break;
  case WARLOCK_CHILLING_TENTACLES:
    to_char = "You call forth many writhing, frost-covered tentacles from the ground!";
    to_room = "$n calls forth many writhing, frost-covered tentacles from the ground!";
    isEffect = TRUE;
    break;
  case AFFECT_PRESCIENCE:
    spellnum = AFFECT_PRESCIENCE_DEBUFF;
    isEffect = TRUE;
    break;
  case SPELL_GREATER_BLACK_TENTACLES:
    to_char = "You call forth many huge, black tentacles from the ground!";
    to_room = "$n calls forth many huge, black tentacles from the ground!";
    isEffect = TRUE;
    break;
  case SPELL_CHAIN_LIGHTNING:
    to_char = "Arcing bolts of lightning flare from your fingertips!";
    to_room = "Arcing bolts of lightning fly from the fingers of $n!";
    break;
  case SPELL_DEATHCLOUD: // cloudkill
    break;
  case SPELL_EARTHQUAKE:
    to_char = "You gesture and the earth begins to shake all around you!";
    to_room = "$n gracefully gestures and the earth begins to shake violently!";
    break;
  case SPELL_ENFEEBLEMENT:
    isEffect = TRUE;
    to_char = "You invoke a powerful enfeeblement enchantment!\tn";
    to_room = "$n invokes a powerful enfeeblement enchantment!\tn";
    break;
  case SPELL_FAERIE_FOG:
    is_uneffect = TRUE;
    to_char = "You summon faerie fog!\tn";
    to_room = "$n summons faerie fog!\tn";
    break;
  case SPELL_GLITTERDUST:
    is_uneffect = TRUE;
    isEffect = TRUE;
    to_char = "You summon a cloud of glittering golden dust!\tn";
    to_room = "$n summons a cloud of glittering golden dust!\tn";
    break;
  case SPELL_FIRE_STORM:
    to_char = "You call forth sheets of roaring flame!";
    to_room = "$n calls forth sheets of roaring flame!";
    break;
  case SPELL_FLAMING_SPHERE:
    to_char = "You summon a burning globe of fire that rolls through the area!";
    to_room = "$n summons a burning globe of fire that rolls through the area!";
    break;
  case SPELL_HALT_UNDEAD:
    isEffect = TRUE;
    to_char = "\tDYou invoke a powerful halt spell!\tn";
    to_room = "$n\tD invokes a powerful halt spell!\tn";
    break;
  case SPELL_HELLBALL:
    to_char = "\tMYou conjures a pure ball of Hellfire!\tn";
    to_room = "$n\tM conjures a pure ball of Hellfire!\tn";
    break;
  case SPELL_HORRID_WILTING:
    to_char = "Your wilting causes the moisture to leave the area!";
    to_room = "$n's horrid wilting causes all the moisture to leave the area!";
    break;
  case SPELL_ICE_STORM:
    to_char = "You conjure a storm of ice that blankets the area!";
    to_room = "$n conjures a storm of ice, blanketing the area!";
    break;
  case SPELL_SPLINTER_STORM:
    to_char = "You summon a whirling storm of razor-sharp wooden splinters!";
    to_room = "$n summons a whirling storm of razor-sharp wooden splinters!";
    break;
  case SPELL_SHOCKWAVE:
    to_char = "You slam the ground, sending a devastating shockwave through the area!";
    to_room = "$n slams the ground, sending a devastating shockwave through the area!";
    break;
  case SPELL_FIREBALL:
    to_char = "You hurl a bead of flame which explodes into a conflagration!";
    to_room = "$n hurls a bead of flame which explodes into a conflagration!";
    break;
  case SPELL_INCENDIARY: // incendiary cloud
    break;
  case SPELL_INSECT_PLAGUE:
    to_char = "You summon a swarm of locusts into the area!";
    to_room = "$n summons a swarm of locusts into the area!";
    break;
  case SPELL_MASS_HOLD_PERSON:
    isEffect = TRUE;
    to_char = "You invoke a powerful hold person enchantment!\tn";
    to_room = "$n invokes a powerful hold person enchantment!\tn";
    break;
  case SPELL_METEOR_SWARM:
    to_char = "You call down meteors from the sky to pummel your foes!";
    to_room = "$n invokes a swarm of meteors to rain from the sky!";

    /* Add spectacular spatial audio/visual effects for meteor swarm */
    if (ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(ch)), ZONE_WILDERNESS))
    {
      /* Debug coordinates */
      log("DEBUG: Meteor swarm cast by %s in room %u, zone %u (wilderness: %s)", GET_NAME(ch),
          GET_ROOM_VNUM(IN_ROOM(ch)), GET_ROOM_ZONE(IN_ROOM(ch)),
          ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(ch)), ZONE_WILDERNESS) ? "YES" : "NO");
      log("DEBUG: Character coordinates: X_LOC=%d, Y_LOC=%d", X_LOC(ch), Y_LOC(ch));

      /* Distant visual and audio are one synchronous world fact. */
      publish_coordinate_phenomenon(
          ch, DOMAIN_PHENOMENON_MAGIC_APPROACH, X_LOC(ch), Y_LOC(ch),
          get_modified_elevation(X_LOC(ch), Y_LOC(ch)) + 30, 5, 8, 1.5,
          "brilliant streaks of crimson and gold fire tear across the starlit heavens",
          "an ominous crescendo of ethereal whistling and deep atmospheric rumbling as the very "
          "air trembles before celestial wrath");

      /* Phase 3: Close visual - meteors descending toward target */
      log("DEBUG: Phase 3 - Meteor descent with range 3");
      publish_coordinate_phenomenon(
          ch, DOMAIN_PHENOMENON_MAGIC_APPROACH, X_LOC(ch), Y_LOC(ch),
          get_modified_elevation(X_LOC(ch), Y_LOC(ch)) + 10, 3, 0, 2.0,
          "colossal blazing meteorites plummet through the atmosphere, trailed by molten starfire "
          "crackling with primordial flame",
          NULL);

      /* Phase 4: Impact audio will be added after damage processing */
    }
    break;
  case WARLOCK_RETRIBUTIVE_INVISIBILITY:
    to_char = "An explosive shockwave blasts out from around you.";
    to_room = "An explosive shockwave blasts outwards from $n.";
    break;
  case SPELL_PRISMATIC_SPRAY:
    is_eff_and_dam = TRUE;
    to_char = "\tnYou fire from your hands a \tYr\tRa\tBi\tGn\tCb\tWo\tDw\tn of color!\tn";
    to_room = "$n \tnfires from $s hands a \tYr\tRa\tBi\tGn\tCb\tWo\tDw\tn of color!\tn";
    break;
  case SPELL_SUNBEAM:
    is_eff_and_dam = TRUE;
    to_char = "\tnYou bring forth a powerful sunbeam!\tn";
    to_room = "$n brings forth a powerful sunbeam!\tn";
    break;
  case SPELL_SUNBURST:
    is_eff_and_dam = TRUE;
    to_char = "\tnYou bring forth a powerful sunburst!\tn";
    to_room = "$n brings forth a powerful sunburst!\tn";
    break;
  case SPELL_THUNDERCLAP:
    is_eff_and_dam = TRUE;
    to_char = "\tcA loud \twCRACK\tc fills the air with deafening force!\tn";
    to_room = "\tcA loud \twCRACK\tc fills the air with deafening force!\tn";
    break;
  case SPELL_WAIL_OF_THE_BANSHEE:
    is_eff_and_dam = TRUE;
    to_char = "You emit a terrible banshee wail!\tn";
    to_room = "$n emits a terrible banshee wail!\tn";
    break;
  case SPELL_WAVES_OF_EXHAUSTION:
    isEffect = TRUE;
    to_char = "\tDYou muster the power of death creating waves of exhaustion!\tn";
    to_room = "$n\tD musters the power of death creating waves of exhaustion!\tn";
    break;
  case SPELL_WAVES_OF_FATIGUE:
    isEffect = TRUE;
    to_char = "\tDYou muster the power of death creating waves of fatigue!\tn";
    to_room = "$n\tD musters the power of death creating waves of fatigue!\tn";
    break;
  case SPELL_CIRCLE_OF_DEATH:
    to_char = "\tDA wave of negative energy bursts forth from your body!\tn";
    to_room = "\tDA wave of negative energy bursts forth from $n's body!\tn";
    break;
  case SPELL_UNDEATH_TO_DEATH:
    to_char = "\tDA wave of undead-disrupting energy bursts forth from your body!\tn";
    to_room = "\tDA wave of undead-disrupting energy bursts forth from $n's body!\tn";
    break;
  case SPELL_GRASP_OF_THE_DEAD:
    to_char = "\tDYou pull your arms up above your head, bringing with it a swarm of skeletal arms "
              "that burst from the ground!\tn";
    to_room = "\tD$n pulls $s arms up above $s head, bringing with it a swarm of skeletal arms "
              "that burst from the ground!\tn";
    break;
  case SPELL_WHIRLWIND:
    to_char = "You call down a rip-roaring cyclone on the area!";
    to_room = "$n calls down a rip-roaring cyclone on the area!";
    break;
  case ABILITY_BOZAK_DRACONIAN_DEATH_THROES:
    to_char = "In death your body explodes, raining shards of bone all around!";
    to_room = "In death $n's body explodes, raining shards of bone all around!";
    break;
  case SPELL_INVISIBILITY_PURGE:
    is_uneffect = TRUE;
    to_char = "You throw a field of invisibility purging magic across the area.";
    to_room = "$n throws a field of invisibility purging magic across the area.";
    break;
  case ABILITY_BAAZ_DRACONIAN_DEATH_THROES:
    to_char =
        "As you die, your body turns to stone and a cloud of paralyzing gas puffs out around you.";
    to_room =
        "As $n dies, $s body turns to stone and a cloud of paralyzing gas puffs out around $m.";
    isEffect = true;
    break;

  /** Psionics **/
  case PSIONIC_CONCUSSION_BLAST:
    // because this only benefits from intervals of 2 psp.
    // we aren't deducting psp in mag_damage, we do it here.
    if (GET_AUGMENT_PSP(ch) < 4)
    {
      // need to spend 4 augmented psp or more in order for it to be an AoE effect
      mag_damage(level, ch, tch, obj, spellnum, metamagic, 1, casttype);
      return;
    }
    to_char = "You manifest a massive blast of concussive force!";
    to_room = "A massive blast of concussive force explodes from around $n!";
    break;
  case PSIONIC_SWARM_OF_CRYSTALS:
    // we aren't deducting psp in mag_damage, we do it here.
    to_char = "You spread your arms, shooting out thousands of tiny crystal shards!";
    to_room = "$n spreads $s arms, shooting out thousands of tiny crystal shards!";
    break;
  case PSIONIC_ENERGY_BURST:
    to_char = "You spread your arms, a burst of energy shooting outward!";
    to_room = "$n spreads $s arms, shooting out a burst of energy!";
    break;
  case PSIONIC_UPHEAVAL:
    to_char = "You manifest a psychic upheaval that assails the minds of all nearby!";
    to_room = "A psychic upheaval from $n assails your mind with anguish!";
    break;
  case PSIONIC_SHRAPNEL_BURST:
    to_char = "You spread your arms, shooting out thousands of shrapnel!";
    to_room = "$n spreads $s arms, shooting out thousands of shrapnel!";
    break;
  case PSIONIC_BREATH_OF_THE_BLACK_DRAGON:
    to_char = "You manifest a blast of acid that assails all nearby!";
    to_room = "A blast of acid shoots from the mouth of $n assailing all nearby!";
    break;
  case PSIONIC_PSYCHOSIS:
    isEffect = TRUE;
    // because this only benefits from intervals of 2 psp.
    // we aren't deducting psp in mag_affects, we do it here.
    if (GET_AUGMENT_PSP(ch) < 6)
    {
      // need to spend 6 augmented psp or more in order for it to be an AoE effect
      mag_affects(level, ch, tch, obj, spellnum, metamagic, 1, casttype);
      return;
    }
    to_char = "You manifest a massive wave of confusion!";
    to_room = "A massive wave of confusion envelops $n!";
    break;
  case PSIONIC_ULTRABLAST:
    to_char = "You manifest a psychic shriek that assails the minds of all nearby!";
    to_room = "A psychic shriek from $n assails your mind with severe anguish!";
    break;

    /** abilities (channel, etc) **/

  case ABILITY_CHANNEL_POSITIVE_ENERGY:
    to_char = "You channel a massive wave of holy energy!";
    to_room = "A massive wave of holy energy envelops $n!";
    break;
  case ABILITY_CHANNEL_NEGATIVE_ENERGY:
    to_char = "You channel a massive wave of unholy energy!";
    to_room = "A massive wave of unholy energy envelops $n!";
    break;

  /** NPC **/
  case SPELL_FIRE_BREATHE:
    to_char = "You exhale a blast of fire!";
    to_room = "$n exhales a blast of fire!";
    break;
  case SPELL_GAS_BREATHE:
    to_char = "You exhale a blast of gas!";
    to_room = "$n exhales a blast of gas!";
    break;
  case SPELL_FROST_BREATHE:
    to_char = "You exhale a blast of frost!";
    to_room = "$n exhales a blast of frost!";
    break;
  case SPELL_LIGHTNING_BREATHE:
    to_char = "You exhale a blast of lightning!";
    to_room = "$n exhales a blast of lightning!";
    break;
  case SPELL_ACID_BREATHE:
    to_char = "You exhale a blast of acid!";
    to_room = "$n exhales a blast of acid!";
    break;
  case SPELL_POISON_BREATHE:
    is_eff_and_dam = TRUE;
    to_char = "You exhale a blast of poison!";
    to_room = "$n exhales a blast of poison!";
    break;
  case SPELL_DRACONIC_BLOODLINE_BREATHWEAPON:
    switch (draconic_heritage_energy_types[GET_BLOODLINE_SUBTYPE(ch)])
    {
    case DAM_FIRE:
      to_char = "You exhale a blast of fire!";
      to_room = "$n exhales a blast of fire!";
      break;
    case DAM_COLD:
      to_char = "You exhale a blast of frost!";
      to_room = "$n exhales a blast of frost!";
      break;
    case DAM_ELECTRIC:
      to_char = "You exhale a blast of lightning!";
      to_room = "$n exhales a blast of lightning!";
      break;
    case DAM_ACID:
      to_char = "You exhale a blast of acid!";
      to_room = "$n exhales a blast of acid!";
      break;
    case DAM_POISON:
      to_char = "You exhale a blast of poison!";
      to_room = "$n exhales a blast of poison!";
      break;
    default:
      to_char = "Error DRHRTBREATH_001a, please report to a member of staff.";
      to_room = "Error DRHRTBREATH_001b, please report to a member of staff.";
      break;
    }
    break;

  default:
    if (can_mastermind_power(ch, spellnum))
    {
      if (IS_SET(spell_info[spellnum].routines, MAG_DAMAGE) &&
          IS_SET(spell_info[spellnum].routines, MAG_AFFECTS))
        is_eff_and_dam = true;
      else if (IS_SET(spell_info[spellnum].routines, MAG_DAMAGE))
        ;
      else if (IS_SET(spell_info[spellnum].routines, MAG_AFFECTS))
        isEffect = true;
      else if (IS_SET(spell_info[spellnum].routines, MAG_UNAFFECTS))
        is_uneffect = true;
      else
        return; // can only handle damage, effects and unaffects.
      affect_from_char(ch, PSIONIC_ABILITY_MASTERMIND);
    }
    break;
  }

  if (to_char != NULL)
    act(to_char, FALSE, ch, 0, 0, TO_CHAR);
  if (to_room != NULL)
    act(to_room, FALSE, ch, 0, 0, TO_ROOM);

  temp_meta = metamagic;

  for (tch = world[IN_ROOM(ch)].people; tch; tch = next_tch)
  {
    next_tch = tch->next_in_room;

    if (aoeOK(ch, tch, spellnum))
    {
      if ((spellnum == ABILITY_CHANNEL_POSITIVE_ENERGY &&
           (!IS_UNDEAD(tch) || is_player_grouped(ch, tch))) ||
          (spellnum == ABILITY_CHANNEL_NEGATIVE_ENERGY && IS_UNDEAD(tch)))
        continue;
      if (is_eff_and_dam)
      {
        GET_CASTING_CLASS(ch) = temp_class;
        mag_damage(level, ch, tch, obj, spellnum, temp_meta, 1, casttype);
        metamagic = temp_meta;
        GET_CASTING_CLASS(ch) = temp_class;
        mag_affects(level, ch, tch, obj, spellnum, savetype, casttype, metamagic);
      }
      else if (isEffect)
      {
        metamagic = temp_meta;
        GET_CASTING_CLASS(ch) = temp_class;
        mag_affects(level, ch, tch, obj, spellnum, savetype, casttype, metamagic);
      }
      else if (is_uneffect)
      {
        GET_CASTING_CLASS(ch) = temp_class;
        mag_unaffects(level, ch, tch, obj, spellnum, savetype, casttype);
      }
      else
      {
        metamagic = temp_meta;
        GET_CASTING_CLASS(ch) = temp_class;
        if (spellnum == SPELL_CYCLONE)
          mag_damage_scaled(level, ch, tch, obj, spellnum, metamagic, 1, casttype, damage_percent);
        else
          mag_damage(level, ch, tch, obj, spellnum, metamagic, 1, casttype);

        /* Add meteor swarm impact effects after damage is dealt */
        if (spellnum == SPELL_METEOR_SWARM && !meteor_impact_published &&
            ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(ch)), ZONE_WILDERNESS))
        {
          publish_coordinate_phenomenon(
              ch, DOMAIN_PHENOMENON_MAGIC_IMPACT, X_LOC(ch), Y_LOC(ch),
              get_modified_elevation(X_LOC(ch), Y_LOC(ch)), 2, 20, 2.5,
              "cataclysmic eruptions of azure and crimson flame burst from the earth as celestial "
              "hammers shatter the ground, sending waves of molten rock skyward",
              "earth-shaking detonations rivaling mountain avalanches as cosmic forces unleash "
              "devastating fury upon the mortal realm");
          meteor_impact_published = true;
        }

        /* Add shockwave knockdown effect after damage is dealt */
        if (spellnum == SPELL_SHOCKWAVE && tch != ch)
        {
          perform_knockdown(ch, tch, SPELL_SHOCKWAVE, false, true);
        }
      }

      /* we gotta start combat here */
      if (isEffect && spell_info[spellnum].violent && tch && GET_POS(tch) == POS_STANDING &&
          !FIGHTING(tch) && spellnum != SPELL_CHARM && spellnum != SPELL_CHARM_ANIMAL &&
          spellnum != SPELL_CHARM_MONSTER && spellnum != SPELL_DOMINATE_PERSON &&
          spellnum != SPELL_MASS_DOMINATION)
      {
        if (tch != ch)
        { // funny results from potions/scrolls
          if (IN_ROOM(tch) == IN_ROOM(ch))
          {
            hit(tch, ch, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, FALSE);
          }
        }
      } /* end start combat */

    } /* end aoeOK */
  } /* for loop for cycling through room chars */
}

/*----------------------------------------------------------------------------*/
/* Begin Magic Summoning - Generic Routines and Local Globals */
/*----------------------------------------------------------------------------*/

/* Every spell which summons/gates/conjours a mob comes through here. */
/* These use act(), don't put the \r\n. */
static const char *mag_summon_msgs[] = {
    "\r\n",                                                                                     // 0
    "$n makes a strange magical gesture; you feel a strong breeze!",                            // 1
    "$n animates a corpse!",                                                                    // 2
    "$N appears from a cloud of thick blue smoke!",                                             // 3
    "$N appears from a cloud of thick green smoke!",                                            // 4
    "$N appears from a cloud of thick red smoke!",                                              // 5
    "$N disappears in a thick black cloud!",                                                    // 6
    "\tCAs \tn$n\tC makes a strange magical gesture, you feel a strong breeze.\tn",             // 7
    "\tRAs \tn$n\tR makes a strange magical gesture, you feel a searing heat.\tn",              // 8
    "\tYAs \tn$n\tY makes a strange magical gesture, you feel a sudden shift in the earth.\tn", // 9
    "\tBAs \tn$n\tB makes a strange magical gesture, you feel the dust swirl.\tn", // 10
    "$n magically divides!",                                                       // 11 clone
    "$n animates a corpse!",                                     // 12 animate dead
    "$N breaks through the ground and bows before $n.",          // 13 mummy lord
    "With a roar $N soars to the ground next to $n.",            // 14 young red dragon
    "$N pops into existence next to $n.",                        // 15 shelgarn's dragger
    "$N skimpers into the area, then quickly moves next to $n.", // 16 dire badger
    ("$N charges into the area, looks left, then right... "
     "then quickly moves next to $n."),                              // 17 dire boar
    "$N moves into the area, sniffing cautiously.",                  // 19 dire wolf
    "$N walks up to $n.",                                            // 20 phantom steed
    "$N skitters into the area and moves next to $n.",               // 21 dire spider
    "$N lumbers into the area and moves next to $n.",                // 22 dire bear
    "$N manifests with an ancient howl, then moves towards $n.",     // 23 hound
    "$N stalks into the area, roars loudly, then moves towards $n.", // 24 d tiger
    "$N pops into existence next to $n.",                            // 25 black blade of disaster
    "$N skulks into the area, seemingly from nowhere!",              // 26 shambler
    "\tCYou make a magical gesture, you feel a strong breeze.\tn",   // 27 air elemental
    "\tYYou make a magical gesture, you feel a sudden shift in the earth.\tn", // 28 earth elemental
    "\tRYou make a magical gesture, you feel a searing heat.\tn",              // 29 fire elemental
    "\tBYou make a magical gesture, you feel the dust swirl.\tn",              // 30 water elemental
    "$N skulks into the area, seemingly from nowhere!",                        // 31 shambling mound
    "$N strides into the area with threatening growls!",  // 32 children of the night wolves
    "$N creep into the area with horribly noisy squeeks", // 33 children of the night rats
    "$N flies into the area screeching loudly.",          // 34 children of the night bats
    "$n raises $N!",                                      // 35 create vampire spawn
    "\r\n",                                               // filler
    "$N lopes out of the wilds to answer $n's call.",     // 36 summon warg (real index)
    "$N stomps in to join $n's horde!",                   // 37 summon horde (real index)
    "\r\n",                                               // filler
    "\r\n",                                               // filler
    "\r\n",                                               // filler
};

static const char *mag_summon_to_msgs[] = {
    "\r\n",                                                                    // 0
    "You make the magical gesture; you feel a strong breeze!",                 // 1
    "You animate a corpse!",                                                   // 2
    "You conjure $N from a cloud of thick blue smoke!",                        // 3
    "You conjure $N from a cloud of thick green smoke!",                       // 4
    "You conjure $N from a cloud of thick red smoke!",                         // 5
    "You make $N appear in a thick black cloud!",                              // 6
    "\tCYou make a magical gesture, you feel a strong breeze.\tn",             // 7
    "\tRYou make a magical gesture, you feel a searing heat.\tn",              // 8
    "\tYYou make a magical gesture, you feel a sudden shift in the earth.\tn", // 9
    "\tBYou make a magical gesture, you feel the dust swirl.\tn",              // 10
    "You magically divide!",                                                   // 11 clone
    "You animate a corpse!",                                                   // 12 animate dead
    "$N breaks through the ground and bows before you.",                       // 13 mummy lord
    "With a roar $N soars to the ground next to you.",            // 14 young red dragon
    "$N pops into existence next to you.",                        // 15 shelgarn's dragger
    "$N skimpers into the area, then quickly moves next to you.", // 16 dire badger
    ("$N charges into the area, looks left, then right... "
     "then quickly moves next to you."),                              // 17 dire boar
    "$N moves into the area, sniffing cautiously.",                   // 19 dire wolf
    "$N walks up to you.",                                            // 20 phantom steed
    "$N skitters into the area and moves next to you.",               // 21 dire spider
    "$N lumbers into the area and moves next to you.",                // 22 dire bear
    "$N manifests with an ancient howl, then moves towards you.",     // 23 hound
    "$N stalks into the area, roars loudly, then moves towards you.", // 24 d tiger
    "$N pops into existence next to you.",                            // 25 black blade of disaster
    "$N skulks into the area, seemingly from nowhere!",               // 26 shambler
    "\tCYou make a magical gesture, you feel a strong breeze.\tn",    // 27 air elemental
    "\tYYou make a magical gesture, you feel a sudden shift in the earth.\tn", // 28 earth elemental
    "\tRYou make a magical gesture, you feel a searing heat.\tn",              // 29 fire elemental
    "\tBYou make a magical gesture, you feel the dust swirl.\tn",              // 30 water elemental
    "$N skulks into the area, seemingly from nowhere!",                        // 31 shambling mound
    "$N strides into the area with threatening growls!",  // 32 children of the night wolves
    "$N creep into the area with horribly noisy squeeks", // 33 children of the night rats
    "$N flies into the area screeching loudly.",          // 34 children of the night bats
    "You raise $N!",                                      // 35 create vampire spawn
    "\r\n",                                               // filler
    "You howl, and $N answers your call!",                // 36 summon warg (real index)
    "You bellow, and $N answers your call to the horde!", // 37 summon horde (real index)
    "\r\n",                                               // filler
    "\r\n",                                               // filler
    "\r\n",                                               // filler
};

/* Keep the \r\n because these use send_to_char. */
static const char *mag_summon_fail_msgs[] = {
    "\r\n",
    "There are no such creatures.\r\n",
    "Uh oh...\r\n",
    "Oh dear.\r\n",
    "Gosh durnit!\r\n",
    "The elements resist!\r\n",
    "You failed.\r\n",
    "There is no corpse!\r\n",
    "Your summons go unanswered.\r\n",
};

bool is_shambler_summon(int vnum)
{
  /* The existing shambler prototype also identifies legacy saved batches. */
  return vnum == PET_SHAMBLER;
}

bool isSummonMob(int vnum)
{
  switch (vnum)
  {
  case PET_MISLEAD_DECOY:
  case PET_CELESTIAL_GUARDIAN:
  case PET_CELESTIAL_HEALER:
  case MOB_ZOMBIE:
  case MOB_GHOUL:
  case MOB_GIANT_SKELETON:
  case MOB_MUMMY:
  case MOB_MUMMY_LORD:
  case MOB_RED_DRAGON:
  case MOB_SHELGARNS_BLADE:
  case MOB_DIRE_BADGER:
  case MOB_DIRE_BOAR:
  case MOB_DIRE_WOLF:
  case MOB_PHANTOM_STEED:
  case MOB_DIRE_SPIDER:
  case MOB_DIRE_BEAR:
  case MOB_HOUND:
  case MOB_DIRE_TIGER:
  case MOB_FIRE_ELEMENTAL:
  case MOB_EARTH_ELEMENTAL:
  case MOB_AIR_ELEMENTAL:
  case MOB_WATER_ELEMENTAL:
  case PET_SKELETAL_MAGE:
  case PET_LICH:
  case MOB_GHOST:
  case MOB_SPECTRE:
  case MOB_BANSHEE:
  case MOB_WIGHT:
  case MOB_BLADE_OF_DISASTER:
  case MOB_DIRE_RAT:
  case MOB_ECTOPLASMIC_SHAMBLER:
  case 9412: // air elemental
  case 9413: // earth elemental
  case 9414: // fire elemental
  case 9415: // water elemental
  case MOB_CHILDREN_OF_THE_NIGHT_WOLVES:
  case MOB_CHILDREN_OF_THE_NIGHT_RATS:
  case MOB_CHILDREN_OF_THE_NIGHT_BATS:
  case MOB_CREATE_VAMPIRE_SPAWN:
  case MOB_GHOST_WOLF:
  case MOB_MOUNT_SPELL:
  case MOB_DJINNI_KIND:
  case MOB_EFREETI_KIND:
  case MOB_MARID_KIND:
  case MOB_SHAITAN_KIND:
  case PET_RACIAL_WARG:
  case PET_RACIAL_ORC_WARRIOR:
    return true;
  default:
    break;
  }
  return is_shambler_summon(vnum);
}

int summon_spell_mob_level(int spellnum, int caster_level)
{
  int minimum_level;

  switch (spellnum)
  {
  case SPELL_GREATER_ANIMATION:
    caster_level = MAX(1, caster_level);
    if (caster_level >= 30)
      minimum_level = 27;
    else if (caster_level >= 25)
      minimum_level = 23;
    else if (caster_level >= 20)
      minimum_level = 19;
    else
      minimum_level = MAX(1, MIN(caster_level - 1, 15));
    return rand_number(minimum_level, caster_level);
  case SPELL_ELEMENTAL_SWARM:
  case SPELL_SHAMBLER:
    return MIN(20, MAX(1, caster_level));
  default:
    return 0;
  }
}

bool has_elemental_summon_choices(int spellnum)
{
  return spellnum == SPELL_ELEMENTAL_SWARM || spellnum == SPELL_SUMMON_CREATURE_7 ||
         spellnum == SPELL_SUMMON_CREATURE_8 || spellnum == SPELL_SUMMON_CREATURE_9 ||
         spellnum == SPELL_SUMMON_NATURES_ALLY_7 || spellnum == SPELL_SUMMON_NATURES_ALLY_8 ||
         spellnum == SPELL_SUMMON_NATURES_ALLY_9;
}

bool set_pet_summon_choice(struct char_data *ch, int spellnum, const char *argument)
{
  static const char *elements[] = {"air", "earth", "fire", "water"};
  static const char *genies[] = {"djinni", "shaitan", "efreeti", "marid"};
  static const char *allies[] = {"guardian", "healer"};
  const char **names;
  char choice[MAX_INPUT_LENGTH];
  int i, count;

  ch->char_specials.summon_choice_spell = 0;
  ch->char_specials.summon_choice = 0;
  if (!has_elemental_summon_choices(spellnum) && spellnum != SPELL_GENIEKIND &&
      spellnum != SPELL_PLANAR_ALLY)
    return true;
  names = spellnum == SPELL_PLANAR_ALLY ? allies : spellnum == SPELL_GENIEKIND ? genies : elements;
  count = spellnum == SPELL_PLANAR_ALLY ? 2 : 4;
  argument = one_argument(argument, choice, sizeof(choice));
  skip_spaces_c(&argument);
  if (!*choice)
    return true;
  for (i = 0; i < count; i++)
    if (!*argument && is_abbrev(choice, names[i]))
    {
      ch->char_specials.summon_choice_spell = spellnum;
      ch->char_specials.summon_choice = i + 1;
      return true;
    }
  if (spellnum == SPELL_PLANAR_ALLY)
  {
    send_to_char(ch, "Choose guardian or healer; omit the choice for a guardian.\r\n");
    return false;
  }
  send_to_char(ch, "Choose %s, %s, %s, or %s; omit the choice for a random summon.\r\n", names[0],
               names[1], names[2], names[3]);
  return false;
}

mob_vnum pet_summon_choice_mob(struct char_data *ch, int spellnum)
{
  static const mob_vnum elements[] = {MOB_AIR_ELEMENTAL, MOB_EARTH_ELEMENTAL, MOB_FIRE_ELEMENTAL,
                                      MOB_WATER_ELEMENTAL};
  static const mob_vnum swarm[] = {PET_SWARM_AIR, PET_SWARM_EARTH, PET_SWARM_FIRE, PET_SWARM_WATER};
  static const mob_vnum genies[] = {MOB_DJINNI_KIND, MOB_SHAITAN_KIND, MOB_EFREETI_KIND,
                                    MOB_MARID_KIND};
  int choice;

  if (ch == NULL || ch->char_specials.summon_choice_spell != spellnum)
    return NOBODY;
  choice = ch->char_specials.summon_choice - 1;
  if (choice < 0 || choice >= 4)
    return NOBODY;
  if (spellnum == SPELL_PLANAR_ALLY)
    return choice == 0 ? PET_CELESTIAL_GUARDIAN : choice == 1 ? PET_CELESTIAL_HEALER : NOBODY;
  if (spellnum == SPELL_GENIEKIND)
    return genies[choice];
  if (spellnum == SPELL_ELEMENTAL_SWARM)
    return swarm[choice];
  return has_elemental_summon_choices(spellnum) ? elements[choice] : NOBODY;
}

mob_vnum animated_dead_summon_mob(int spellnum, int caster_level)
{
  if (spellnum == SPELL_ANIMATE_DEAD || spellnum == WARLOCK_THE_DEAD_WALK)
  {
    if (caster_level >= 30)
      return MOB_MUMMY;
    if (caster_level >= 20)
      return MOB_GIANT_SKELETON;
    if (caster_level >= 10)
      return MOB_GHOUL;
    return MOB_ZOMBIE;
  }

  if (spellnum == SPELL_GREATER_ANIMATION)
  {
    if (caster_level >= 30)
      return MOB_WIGHT;
    if (caster_level >= 25)
      return MOB_BANSHEE;
    if (caster_level >= 20)
      return MOB_SPECTRE;
    return MOB_GHOST;
  }

  return NOBODY;
}

bool summon_spell_rejects_holy_room(int spellnum)
{
  return spellnum == WARLOCK_THE_DEAD_WALK || spellnum == SPELL_ANIMATE_DEAD ||
         spellnum == SPELL_GREATER_ANIMATION || spellnum == ABILITY_CREATE_VAMPIRE_SPAWN;
}

static bool deathless_touch_empowers_summon(struct char_data *ch, int spellnum)
{
  return ch != NULL && ch->char_specials.deathless_touch &&
         (spellnum == SPELL_ANIMATE_DEAD || spellnum == SPELL_GREATER_ANIMATION);
}

static void complete_deathless_touch_summon(struct char_data *ch, int spellnum, bool succeeded)
{
  if (succeeded && deathless_touch_empowers_summon(ch, spellnum))
    ch->char_specials.deathless_touch = false;
}

static void report_summon_persistence_result(struct char_data *ch, bool saved)
{
  if (ch == NULL || IS_NPC(ch) || saved)
    return;

  send_to_char(ch, "\tYWarning: your summoned follower is active, but could not be saved. "
                   "Use 'save' again before disconnecting; contact staff if this persists.\tn\r\n");
}

#ifdef LUMINARI_CUTEST
bool test_deathless_touch_empowers_summon(struct char_data *ch, int spellnum)
{
  return deathless_touch_empowers_summon(ch, spellnum);
}

void test_complete_deathless_touch_summon(struct char_data *ch, int spellnum, bool succeeded)
{
  complete_deathless_touch_summon(ch, spellnum, succeeded);
}

void test_report_summon_persistence_result(struct char_data *ch, bool saved)
{
  report_summon_persistence_result(ch, saved);
}
#endif

void apply_ghost_wolf_mobility(struct char_data *wolf, int caster_level)
{
  if (wolf == NULL)
    return;

  if (caster_level >= 12)
    SET_BIT_AR(AFF_FLAGS(wolf), AFF_WATERWALK);
  if (caster_level >= 15)
    SET_BIT_AR(AFF_FLAGS(wolf), AFF_FLYING);
}

static int summon_effective_level(struct char_data *ch, int level)
{
  if (ARCANE_LEVEL(ch) > 0)
  {
    if (IS_GOOD(ch))
      level += weather_info.moons.solinari_lv;
    else if (IS_NEUTRAL(ch))
      level += weather_info.moons.lunitari_lv;
    else
      level += weather_info.moons.nuitari_lv;
  }
  return level;
}

/* Called once for the exact corpse of a direct kill, after ordinary loot handling. */
bool try_auto_raise_corpse(struct char_data *ch, struct obj_data *corpse)
{
  int level;
  mob_vnum vnum;

  if (ch == NULL || IS_NPC(ch) || !PRF_FLAGGED(ch, PRF_AUTORAISE) ||
      !HAS_REAL_FEAT(ch, FEAT_SUMMON_UNDEAD) || !can_act(ch) || AFF_FLAGGED(ch, AFF_CHARM) ||
      IS_CASTING(ch) || ch->primary_activity != NULL || !VALID_ROOM_RNUM(IN_ROOM(ch)) ||
      !corpse_can_be_animated(corpse) || IN_ROOM(corpse) != IN_ROOM(ch) || IS_HOLY(IN_ROOM(ch)) ||
      ROOM_FLAGGED(IN_ROOM(ch), ROOM_NOMAGIC) || ROOM_AFFECTED(IN_ROOM(ch), RAFF_ANTI_MAGIC) ||
      !is_action_available(ch, atSWIFT, FALSE))
    return false;
  level = get_necromancer_progression_level(ch);
  vnum = animated_dead_summon_mob(SPELL_ANIMATE_DEAD, summon_effective_level(ch, level));
  if (!can_add_summoned_followers(ch, vnum, SPELL_ANIMATE_DEAD, 1))
    return false;

  /* At-will class magic spends no spell slot. An attempted raising spends one swift action. */
  USE_SWIFT_ACTION(ch);
  send_to_char(ch, "You reach for the departing life force and attempt to raise the corpse.\r\n");
  call_magic(ch, NULL, corpse, SPELL_ANIMATE_DEAD, 0, level, CAST_INNATE);
  return true;
}

void mag_summons(int level, struct char_data *ch, struct obj_data *obj, int spellnum,
                 int savetype __attribute__((unused)), int casttype __attribute__((unused)))
{
  struct char_data *mob = NULL;
  struct domain_entity_handle owner, corpse, batch[8] = {0};
  room_rnum origin;
  int source_flag;
  struct obj_data *tobj, *next_obj;
  int pfail = 0, msg = 0, fmsg = 0, num = 1, handle_corpse = FALSE, i;
  int mob_level = 0;
  //int temp_level = 0;
  mob_vnum mob_num = 0;
  bool pets_saved;
  bool juggernaut_used = false;
  char desc[200];

  if (ch == NULL || world == NULL || IN_ROOM(ch) == NOWHERE || IN_ROOM(ch) > top_of_world)
    return;

  origin = IN_ROOM(ch);
  owner = domain_event_character_handle(ch);
  corpse = domain_event_object_handle(obj);
  if (!domain_entity_handle_is_valid(owner))
    return;

  level = summon_effective_level(ch, level);

  switch (spellnum)
  {
  case SPELL_PLANAR_ALLY:
    msg = 3;
    fmsg = 8;
    mob_num = pet_summon_choice_mob(ch, spellnum);
    if (mob_num == NOBODY)
      mob_num = PET_CELESTIAL_GUARDIAN;
    break;
  case SPELL_MISLEAD:
    msg = 3;
    fmsg = 8;
    mob_num = PET_MISLEAD_DECOY;
    break;
  case SPELL_CLONE:
    msg = 11;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_CLONE;
    /*
     * We have designated the clone spell as the example for how to use the
     * mag_materials function.
     * It checks whether the character has the OBJ_CLONE material. If we have it,
     * the spell will succeed,  and if not, the spell will fail 102% of the time
     * (prevents random success... see below).
     * The object is extracted and the generic cast messages are displayed.
     */
    if (!mag_materials(ch, OBJ_CLONE, NOTHING, NOTHING, FALSE, FALSE))
      pfail = 102; /* No materials, spell fails. */
    else
      pfail = 0; /* We have the entrails, spell is successfully cast. */
    break;

  case VAMPIRE_ABILITY_CHILDREN_OF_THE_NIGHT: // necromancy
    fmsg = 8;
    mob_num = dice(1, 3) - 1 + MOB_CHILDREN_OF_THE_NIGHT_WOLVES;
    switch (mob_num)
    {
    case MOB_CHILDREN_OF_THE_NIGHT_WOLVES:
      msg = 32;
      break;
    case MOB_CHILDREN_OF_THE_NIGHT_RATS:
      msg = 33;
      break;
    case MOB_CHILDREN_OF_THE_NIGHT_BATS:
      msg = 34;
      break;
    default:
      break;
    }
    pfail = 10;
    break;

  /* Sep 2026 racial innates */
  case ABILITY_SUMMON_WARG:
    msg = 36;
    fmsg = 8;
    mob_num = PET_RACIAL_WARG;
    pfail = 0;
    break;
  case ABILITY_SUMMON_HORDE:
    msg = 37;
    fmsg = 8;
    mob_num = PET_RACIAL_ORC_WARRIOR;
    num = dice(1, 3) + 1;
    pfail = 0;
    break;

  case WARLOCK_THE_DEAD_WALK:
    // if (check_npc_followers(ch, NPC_MODE_FLAG, MOB_ANIMATED_DEAD))
    if (!can_add_follower_by_flag(ch, MOB_ANIMATED_DEAD))
    {
      send_to_char(ch, "You can't control more undead!\r\n");
      return;
    }

    if (AFF_FLAGGED(ch, AFF_CHARM))
    {
      send_to_char(ch, "You are too giddy to have any followers!\r\n");
      return;
    }
    __attribute__((fallthrough));
  case SPELL_ANIMATE_DEAD: // necromancy
    if (!corpse_can_be_animated(obj))
    {
      act(mag_summon_fail_msgs[7], FALSE, ch, 0, 0, TO_CHAR);
      return;
    }
    if (summon_spell_rejects_holy_room(spellnum) && IS_HOLY(IN_ROOM(ch)))
    {
      send_to_char(ch, "This place is too holy for such blasphemy!\r\n");
      return;
    }
    handle_corpse = TRUE;
    msg = 12;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = animated_dead_summon_mob(spellnum, level);
    pfail = 10; /* 10% failure, should vary in the future. */
    break;

  case ABILITY_CREATE_VAMPIRE_SPAWN: // necromancy
    if (!corpse_can_be_animated(obj))
    {
      act(mag_summon_fail_msgs[7], FALSE, ch, 0, 0, TO_CHAR);
      return;
    }
    if (summon_spell_rejects_holy_room(spellnum) && IS_HOLY(IN_ROOM(ch)))
    {
      send_to_char(ch, "This place is too holy for such blasphemy!\r\n");
      return;
    }
    handle_corpse = TRUE;
    msg = 35;
    fmsg = 6;
    mob_num = MOB_CREATE_VAMPIRE_SPAWN;
    pfail = 0;
    break;

  case SPELL_GREATER_ANIMATION: // necromancy
    if (!corpse_can_be_animated(obj))
    {
      act(mag_summon_fail_msgs[7], FALSE, ch, 0, 0, TO_CHAR);
      return;
    }
    if (summon_spell_rejects_holy_room(spellnum) && IS_HOLY(IN_ROOM(ch)))
    {
      send_to_char(ch, "This place is too holy for such blasphemy!\r\n");
      return;
    }
    handle_corpse = TRUE;
    msg = 12;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = animated_dead_summon_mob(spellnum, level);
    mob_level = summon_spell_mob_level(spellnum, level);
    pfail = 10; /* 10% failure, should vary in the future. */

    break;

  case SPELL_MUMMY_DUST: // epic
    handle_corpse = FALSE;
    msg = 13;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_MUMMY_LORD;
    pfail = 0;
    mob_level = 30;
    break;

  case SPELL_DRAGON_KNIGHT: // epic
    handle_corpse = FALSE;
    msg = 14;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_RED_DRAGON;
    pfail = 0;
    mob_level = 30;
    break;

  case SPELL_ELEMENTAL_SWARM: // conjuration
    handle_corpse = FALSE;
    fmsg = rand_number(2, 6);
    mob_num = pet_summon_choice_mob(ch, spellnum);
    if (mob_num == NOBODY)
      mob_num = PET_SWARM_AIR + rand_number(0, 3);
    switch (mob_num)
    {
    case PET_SWARM_AIR:
      msg = 7;
      break;
    case PET_SWARM_EARTH:
      msg = 9;
      break;
    case PET_SWARM_FIRE:
      msg = 8;
      break;
    case PET_SWARM_WATER:
      msg = 10;
      break;
    default:
      break;
    }
    num = dice(2, 4);
    mob_level = summon_spell_mob_level(spellnum, level);
    break;

  case SPELL_DJINNI_KIND:
    handle_corpse = FALSE;
    fmsg = 6;
    msg = 27;
    mob_num = MOB_DJINNI_KIND;
    break;

  case SPELL_EFREETI_KIND:
    handle_corpse = FALSE;
    fmsg = 6;
    msg = 29;
    mob_num = MOB_EFREETI_KIND;
    break;

  case SPELL_MARID_KIND:
    handle_corpse = FALSE;
    fmsg = 6;
    msg = 30;
    mob_num = MOB_MARID_KIND;
    break;

  case SPELL_SHAITAN_KIND:
    handle_corpse = FALSE;
    fmsg = 6;
    msg = 28;
    mob_num = MOB_SHAITAN_KIND;
    break;

  case SPELL_FAITHFUL_HOUND: // divination
    handle_corpse = FALSE;
    msg = 22;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_HOUND;
    pfail = 0;
    break;

  case SPELL_PHANTOM_STEED: // conjuration
    handle_corpse = FALSE;
    msg = 19;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_PHANTOM_STEED;
    pfail = 0;
    break;

  case SPELL_MOUNT: // conjuration
    handle_corpse = FALSE;
    msg = 19;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_MOUNT_SPELL;
    pfail = 0;
    break;

  case SPELL_GHOST_WOLF: // conjuration
    handle_corpse = FALSE;
    msg = 19;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_GHOST_WOLF;
    mob_level = MIN(15, MAX(5, level));
    pfail = 0;
    break;

  case SPELL_SHAMBLER: // conjuration
    handle_corpse = FALSE;
    msg = 25;
    fmsg = rand_number(2, 6);
    mob_num = PET_SHAMBLER;
    num = dice(1, 4) + 2;
    mob_level = summon_spell_mob_level(spellnum, level);
    break;

  case SPELL_SHELGARNS_BLADE: // divination
    handle_corpse = FALSE;
    msg = 15;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_SHELGARNS_BLADE;
    pfail = 0;
    break;

  case SPELL_SUMMON_NATURES_ALLY_1:
  case SPELL_SUMMON_CREATURE_1: // conjuration
    handle_corpse = FALSE;
    msg = 16;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_DIRE_BADGER;
    pfail = 0;
    break;

  case SPELL_SUMMON_NATURES_ALLY_2:
  case SPELL_SUMMON_CREATURE_2: // conjuration
    handle_corpse = FALSE;
    msg = 17;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_DIRE_BOAR;
    pfail = 0;
    break;

  case SPELL_SUMMON_NATURES_ALLY_3:
  case SPELL_SUMMON_CREATURE_3: // conjuration
    handle_corpse = FALSE;
    msg = 18;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_DIRE_WOLF;
    pfail = 0;
    break;

  case SPELL_SUMMON_NATURES_ALLY_4:
  case SPELL_SUMMON_CREATURE_4: // conjuration
    handle_corpse = FALSE;
    msg = 20;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_DIRE_SPIDER;
    pfail = 0;
    break;

  case SPELL_SUMMON_NATURES_ALLY_5:
  case SPELL_SUMMON_CREATURE_5: // conjuration
    handle_corpse = FALSE;
    msg = 21;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_DIRE_BEAR;
    pfail = 0;
    break;

  case SPELL_SUMMON_NATURES_ALLY_6:
  case SPELL_SUMMON_CREATURE_6: // conjuration
    handle_corpse = FALSE;
    msg = 23;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_DIRE_TIGER;
    pfail = 0;
    break;

  case SPELL_BLADE_OF_DISASTER: // evocation
    handle_corpse = FALSE;
    msg = 24;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_BLADE_OF_DISASTER;
    pfail = 0;

    mob_level = rand_number(MIN(CASTER_LEVEL(ch) - 1, 14), MIN(CASTER_LEVEL(ch), 20));
    break;

  case SPELL_SUMMON_NATURES_ALLY_9:
  case SPELL_SUMMON_CREATURE_9: // conjuration
    mob_level = 18;
    __attribute__((fallthrough));
  case SPELL_SUMMON_NATURES_ALLY_8:
  case SPELL_SUMMON_CREATURE_8: // conjuration
    if (!mob_level)
      mob_level = 16;
    __attribute__((fallthrough));
  case SPELL_SUMMON_NATURES_ALLY_7:
  case SPELL_SUMMON_CREATURE_7: // conjuration
    if (!mob_level)
      mob_level = 14;

    handle_corpse = FALSE;

    fmsg = rand_number(2, 6); /* Random fail message. */

    mob_num = pet_summon_choice_mob(ch, spellnum);
    if (mob_num == NOBODY)
      mob_num = MOB_FIRE_ELEMENTAL + dice(1, 4) - 1;
    switch (mob_num)
    {
    case MOB_FIRE_ELEMENTAL:
      mob_num = MOB_FIRE_ELEMENTAL;
      msg = 8;
      break;
    case MOB_EARTH_ELEMENTAL:
      mob_num = MOB_EARTH_ELEMENTAL;
      msg = 9;
      break;
    case MOB_AIR_ELEMENTAL:
      mob_num = MOB_AIR_ELEMENTAL;
      msg = 7;
      break;
    case MOB_WATER_ELEMENTAL:
      mob_num = MOB_WATER_ELEMENTAL;
      msg = 10;
      break;
    default:
      break;
    }

    pfail = 10;

    break;

    /*
    case SPELL_SUMMON_NATURES_ALLY_1: //conjuration
      handle_corpse = FALSE;
      msg = 20;
      fmsg = rand_number(2, 6); // Random fail message
      mob_num = 9400 + rand_number(0, 7); // 9400-9407
      pfail = 0;
      break;

    case SPELL_SUMMON_NATURES_ALLY_2: // conjuration
      handle_corpse = FALSE;
      msg = 20;
      fmsg = rand_number(2, 6);
      mob_num = 9408 + rand_number(0, 6); // 9408-9414 for now
      pfail = 0;
      break;
       */

    // psionics

  case PSIONIC_ECTOPLASMIC_SHAMBLER:
    handle_corpse = FALSE;
    msg = 23;
    fmsg = rand_number(2, 6); /* Random fail message. */
    mob_num = MOB_ECTOPLASMIC_SHAMBLER;
    mob_level = (GET_PSIONIC_LEVEL(ch) > 20) ? ((GET_PSIONIC_LEVEL(ch) - 20) / 2) + 20
                                             : GET_PSIONIC_LEVEL(ch);

    /* epic shambler */
    if (HAS_FEAT(ch, FEAT_EPIC_SHAMBLER))
      mob_level = GET_PSIONIC_LEVEL(ch) + 1;

    pfail = 0;
    break;

  default:
    return;
  }

  /* start off with some possible fail conditions */
  if (AFF_FLAGGED(ch, AFF_CHARM))
  {
    send_to_char(ch, "You are too giddy to have any followers!\r\n");
    return;
  }
  if (rand_number(0, 101) < pfail)
  {
    send_to_char(ch, "%s", mag_summon_fail_msgs[fmsg]);
    return;
  }

  if (!can_add_summoned_followers(ch, mob_num, spellnum, num))
  {
    send_to_char(ch, "You cannot control that summon group; use 'pets' to check your limits.\r\n");
    return;
  }

  /* Allocate the full authored batch before consuming anything or exposing a pet. */
  source_flag = summoned_follower_flag(spellnum);
  for (i = 0; i < num; i++)
  {
    mob = read_mobile_reason(mob_num, VIRTUAL, PERF_ENTITY_SPELL_SUMMON);
    if (mob == NULL)
      goto summon_failed;
    batch[i] = domain_event_character_handle(mob);
    if (!domain_entity_handle_is_valid(batch[i]))
    {
      extract_char(mob);
      goto summon_failed;
    }
    mob->pet_source_spell = spellnum;
    if (source_flag >= 0)
      SET_BIT_AR(MOB_FLAGS(mob), source_flag);
  }

  for (i = 0; i < num; i++)
  {
    ch = domain_event_world_resolve_character(owner);
    mob = domain_event_world_resolve_character(batch[i]);
    if (ch == NULL || mob == NULL || IN_ROOM(ch) != origin || MOB_FLAGGED(mob, MOB_NOTDEADYET))
      goto summon_failed;
    IS_CARRYING_W(mob) = 0;
    IS_CARRYING_N(mob) = 0;
    SET_BIT_AR(AFF_FLAGS(mob), AFF_CHARM);

    /* give the mobile some bonuses */
    /* ALSO special handling for clone spell */
    switch (spellnum)
    {
    case SPELL_SUMMON_NATURES_ALLY_9:
    case SPELL_SUMMON_CREATURE_9: // conjuration
    case SPELL_BLADE_OF_DISASTER:
      GET_LEVEL(mob) = 20;
      autoroll_mob(mob, TRUE, TRUE);
      break;

    case SPELL_SUMMON_NATURES_ALLY_8:
    case SPELL_SUMMON_CREATURE_8: // conjuration
      GET_LEVEL(mob) = 18;
      autoroll_mob(mob, TRUE, TRUE);
      break;

    case SPELL_GREATER_ANIMATION: // necromancy
      GET_LEVEL(mob) = mob_level;
      autoroll_mob(mob, TRUE, TRUE);
      if (mob_num == MOB_GHOST || mob_num == MOB_SPECTRE || mob_num == MOB_BANSHEE)
        SET_BIT_AR(AFF_FLAGS(mob), AFF_IMMATERIAL);
      break;

    case SPELL_SUMMON_NATURES_ALLY_7:
    case SPELL_SUMMON_CREATURE_7: // conjuration
      GET_LEVEL(mob) = 16;
      autoroll_mob(mob, TRUE, TRUE);
      break;

    case SPELL_ELEMENTAL_SWARM:
    case SPELL_SHAMBLER:
      GET_LEVEL(mob) = mob_level;
      autoroll_mob(mob, TRUE, TRUE);
      break;

    case VAMPIRE_ABILITY_CHILDREN_OF_THE_NIGHT:
      GET_LEVEL(mob) = MAX(1, GET_LEVEL(ch) / 2);
      autoroll_mob(mob, TRUE, TRUE);
      break;

    case ABILITY_SUMMON_WARG: /* Sep 2026 racial innate: a mount */
      GET_LEVEL(mob) = MAX(1, GET_LEVEL(ch) * 2 / 3);
      autoroll_mob(mob, TRUE, TRUE);
      SET_BIT_AR(MOB_FLAGS(mob), MOB_MOUNTABLE);
      break;

    case ABILITY_SUMMON_HORDE: /* Sep 2026 racial innate: orcs that drift off later */
      GET_LEVEL(mob) = MAX(1, GET_LEVEL(ch) / 2);
      autoroll_mob(mob, TRUE, TRUE);
      attach_mud_event(new_mud_event(ePURGEMOB, mob, NULL), (long)900 * PASSES_PER_SEC);
      break;

    case ABILITY_CREATE_VAMPIRE_SPAWN:
      GET_LEVEL(mob) = MIN(25, GET_LEVEL(ch));
      autoroll_mob(mob, TRUE, TRUE);
      set_vampire_spawn_feats(mob);
      if (obj->char_sdesc)
      {
        snprintf(desc, sizeof(desc), "vampire vamiric spawn %s", obj->char_sdesc);
        mob->player.name = strdup(desc);
        snprintf(desc, sizeof(desc), "the vampiric spawn of %s", obj->char_sdesc);
        mob->player.short_descr = strdup(desc);
        snprintf(desc, sizeof(desc), "The vampiric spawn of %s is here.\r\n", obj->char_sdesc);
        mob->player.long_descr = strdup(desc);
      }
      break;

    case SPELL_MISLEAD:
      SET_BIT_AR(AFF_FLAGS(mob), AFF_IMMATERIAL);
      mob->pet_behavior = PET_BEHAVIOR_ASSIST;
      attach_mud_event(new_mud_event(ePURGEMOB, mob, NULL), (long)120 * PASSES_PER_SEC);
      break;

    case SPELL_CLONE:
      /* Don't mess up the prototype; use new string copies. */
      mob->player.name = strdup(GET_NAME(ch));
      mob->player.short_descr = strdup(GET_NAME(ch));
      break;

    case PSIONIC_ECTOPLASMIC_SHAMBLER:
      GET_LEVEL(mob) = mob_level;
      autoroll_mob(mob, TRUE, TRUE);
      GET_HITROLL(mob) += 10; /* help them hit a bit */
      break;
    default:
      break;
    }

    /* Beast Master: Spell Focus Conjuration I perk bonuses for summon nature's ally */
    int conj_ranks =
        get_ranger_conjuration_dc_bonus(ch); /* returns ranks of Spell Focus: Conjuration I */
    if (conj_ranks > 0 &&
        (spellnum == SPELL_SUMMON_NATURES_ALLY_1 || spellnum == SPELL_SUMMON_NATURES_ALLY_2 ||
         spellnum == SPELL_SUMMON_NATURES_ALLY_3 || spellnum == SPELL_SUMMON_NATURES_ALLY_4 ||
         spellnum == SPELL_SUMMON_NATURES_ALLY_5 || spellnum == SPELL_SUMMON_NATURES_ALLY_6 ||
         spellnum == SPELL_SUMMON_NATURES_ALLY_7 || spellnum == SPELL_SUMMON_NATURES_ALLY_8 ||
         spellnum == SPELL_SUMMON_NATURES_ALLY_9))
    {
      int hp_bonus = GET_REAL_MAX_HIT(mob) * (10 * conj_ranks) / 100;
      GET_REAL_MAX_HIT(mob) += hp_bonus;
      GET_MAX_HIT(mob) += hp_bonus;
      GET_HIT(mob) += hp_bonus;
      GET_REAL_AC(mob) += conj_ranks;
      GET_REAL_HITROLL(mob) += conj_ranks;
      GET_HITROLL(mob) += conj_ranks;
      GET_REAL_DAMROLL(mob) += conj_ranks;
      GET_DAMROLL(mob) += conj_ranks;
      send_to_char(ch, "\tG[Spell Focus: Conjuration +%d ranks]\tn ", conj_ranks);
    }

    // cedit configuration changes
    // We'll do this before adding other bonuses in order to not nerf those bonuses
    if (GET_LEVEL(mob) <= 10)
    {
      GET_REAL_MAX_HIT(mob) = GET_MAX_HIT(mob) =
          GET_MAX_HIT(mob) * CONFIG_SUMMON_LEVEL_1_10_HP / 100;
      mob->points.armor = GET_REAL_AC(mob) = GET_REAL_AC(mob) * CONFIG_SUMMON_LEVEL_1_10_AC / 100;
      GET_REAL_HITROLL(mob) = GET_HITROLL(mob) =
          GET_HITROLL(mob) * CONFIG_SUMMON_LEVEL_1_10_HIT_DAM / 100;
      GET_REAL_DAMROLL(mob) = GET_DAMROLL(mob) =
          GET_DAMROLL(mob) * CONFIG_SUMMON_LEVEL_1_10_HIT_DAM / 100;
      mob->mob_specials.damnodice =
          (byte)(mob->mob_specials.damnodice * CONFIG_SUMMON_LEVEL_1_10_HIT_DAM / 100);
      mob->mob_specials.damsizedice =
          (byte)(mob->mob_specials.damsizedice * CONFIG_SUMMON_LEVEL_1_10_HIT_DAM / 100);
    }
    else if (GET_LEVEL(mob) <= 20)
    {
      GET_REAL_MAX_HIT(mob) = GET_MAX_HIT(mob) =
          GET_MAX_HIT(mob) * CONFIG_SUMMON_LEVEL_11_20_HP / 100;
      mob->points.armor = GET_REAL_AC(mob) = GET_REAL_AC(mob) * CONFIG_SUMMON_LEVEL_11_20_AC / 100;
      GET_REAL_HITROLL(mob) = GET_HITROLL(mob) =
          GET_HITROLL(mob) * CONFIG_SUMMON_LEVEL_11_20_HIT_DAM / 100;
      GET_REAL_DAMROLL(mob) = GET_DAMROLL(mob) =
          GET_DAMROLL(mob) * CONFIG_SUMMON_LEVEL_11_20_HIT_DAM / 100;
      mob->mob_specials.damnodice =
          (byte)(mob->mob_specials.damnodice * CONFIG_SUMMON_LEVEL_11_20_HIT_DAM / 100);
      mob->mob_specials.damsizedice =
          (byte)(mob->mob_specials.damsizedice * CONFIG_SUMMON_LEVEL_11_20_HIT_DAM / 100);
    }
    else
    {
      GET_REAL_MAX_HIT(mob) = GET_MAX_HIT(mob) =
          GET_MAX_HIT(mob) * CONFIG_SUMMON_LEVEL_21_30_HP / 100;
      mob->points.armor = GET_REAL_AC(mob) = GET_REAL_AC(mob) * CONFIG_SUMMON_LEVEL_21_30_AC / 100;
      GET_REAL_HITROLL(mob) = GET_HITROLL(mob) =
          GET_HITROLL(mob) * CONFIG_SUMMON_LEVEL_21_30_HIT_DAM / 100;
      GET_REAL_DAMROLL(mob) = GET_DAMROLL(mob) =
          GET_DAMROLL(mob) * CONFIG_SUMMON_LEVEL_21_30_HIT_DAM / 100;
      mob->mob_specials.damnodice =
          (byte)(mob->mob_specials.damnodice * CONFIG_SUMMON_LEVEL_21_30_HIT_DAM / 100);
      mob->mob_specials.damsizedice =
          (byte)(mob->mob_specials.damsizedice * CONFIG_SUMMON_LEVEL_21_30_HIT_DAM / 100);
    }

    /* summon augmentation feat */
    if (HAS_FEAT(ch, FEAT_AUGMENT_SUMMONING))
    {
      send_to_char(ch, "*augmented* ");
      GET_REAL_STR(mob) = (mob)->aff_abils.str += 4;
      GET_REAL_CON(mob) = (mob)->aff_abils.con += 4;
      GET_REAL_MAX_HIT(mob) = GET_MAX_HIT(mob) += 2 * GET_LEVEL(mob); /* con bonus */
    }

    if (HAS_FEAT(ch, FEAT_IMPROVED_AUGMENT_SUMMONING))
    {
      send_to_char(ch, "*improved augmentation* ");
      GET_REAL_STR(mob) = (mob)->aff_abils.str += 4;
      GET_REAL_CON(mob) = (mob)->aff_abils.con += 4;
      GET_REAL_MAX_HIT(mob) = GET_MAX_HIT(mob) += 2 * GET_LEVEL(mob); /* con bonus */
    }

    if (HAS_FEAT(ch, FEAT_EPIC_AUGMENT_SUMMONING))
    {
      send_to_char(ch, "*epic augmentation* ");
      GET_REAL_STR(mob) = (mob)->aff_abils.str += 4;
      GET_REAL_CON(mob) = (mob)->aff_abils.con += 4;
      GET_REAL_MAX_HIT(mob) = GET_MAX_HIT(mob) += 2 * GET_LEVEL(mob); /* con bonus */
    }

    int spell_focus_bonus = 0;

    switch (spellnum)
    {
    case SPELL_ANIMATE_DEAD:
    case SPELL_GREATER_ANIMATION:
    case SPELL_MUMMY_DUST:
    case VAMPIRE_ABILITY_CHILDREN_OF_THE_NIGHT:
    case ABILITY_CREATE_VAMPIRE_SPAWN:
      if (HAS_FEAT(ch, FEAT_SPELL_FOCUS) &&
          HAS_SCHOOL_FEAT(ch, feat_to_sfeat(FEAT_SPELL_FOCUS), NECROMANCY))
      {
        spell_focus_bonus++;
        send_to_char(ch, "*spell focus* ");
      }
      if (HAS_FEAT(ch, FEAT_GREATER_SPELL_FOCUS) &&
          HAS_SCHOOL_FEAT(ch, feat_to_sfeat(FEAT_GREATER_SPELL_FOCUS), NECROMANCY))
      {
        spell_focus_bonus++;
        send_to_char(ch, "*greater spell focus* ");
      }
      if (HAS_FEAT(ch, FEAT_EPIC_SPELL_FOCUS) &&
          HAS_SCHOOL_FEAT(ch, feat_to_sfeat(FEAT_EPIC_SPELL_FOCUS), NECROMANCY))
      {
        spell_focus_bonus++;
        send_to_char(ch, "*epic spell focus* ");
      }
      if (deathless_touch_empowers_summon(ch, spellnum))
      {
        spell_focus_bonus++;
        send_to_char(ch, "*deathless touch* ");
      }
      GET_REAL_STR(mob) = (mob)->aff_abils.str += spell_focus_bonus * 2;
      GET_REAL_CON(mob) = (mob)->aff_abils.con += spell_focus_bonus * 2;
      GET_REAL_DEX(mob) = (mob)->aff_abils.dex += spell_focus_bonus * 2;
      GET_REAL_AC(mob) = (mob)->points.armor += (spell_focus_bonus * 2) * 10;
      GET_REAL_MAX_HIT(mob) = GET_MAX_HIT(mob) +=
          (spell_focus_bonus)*GET_LEVEL(mob); /* con bonus */
      GET_HIT(mob) = GET_MAX_HIT(mob);
      break;
    case SPELL_DRAGON_KNIGHT:
    case SPELL_ELEMENTAL_SWARM:
    case SPELL_SHAMBLER:
    case SPELL_PHANTOM_STEED:
    case SPELL_GHOST_WOLF:
    case SPELL_SUMMON_CREATURE_1:
    case SPELL_SUMMON_CREATURE_2:
    case SPELL_SUMMON_CREATURE_3:
    case SPELL_SUMMON_CREATURE_4:
    case SPELL_SUMMON_CREATURE_5:
    case SPELL_SUMMON_CREATURE_6:
    case SPELL_SUMMON_CREATURE_7:
    case SPELL_SUMMON_CREATURE_8:
    case SPELL_SUMMON_CREATURE_9:
    case SPELL_SUMMON_NATURES_ALLY_1:
    case SPELL_SUMMON_NATURES_ALLY_2:
    case SPELL_SUMMON_NATURES_ALLY_3:
    case SPELL_SUMMON_NATURES_ALLY_4:
    case SPELL_SUMMON_NATURES_ALLY_5:
    case SPELL_SUMMON_NATURES_ALLY_6:
    case SPELL_SUMMON_NATURES_ALLY_7:
    case SPELL_SUMMON_NATURES_ALLY_8:
    case SPELL_SUMMON_NATURES_ALLY_9:
    case SPELL_PLANAR_ALLY:
    case SPELL_DJINNI_KIND:
    case SPELL_EFREETI_KIND:
    case SPELL_MARID_KIND:
    case SPELL_SHAITAN_KIND:
      if (HAS_FEAT(ch, FEAT_SPELL_FOCUS) &&
          HAS_SCHOOL_FEAT(ch, feat_to_sfeat(FEAT_SPELL_FOCUS), CONJURATION))
      {
        spell_focus_bonus++;
        send_to_char(ch, "*spell focus* ");
      }
      if (HAS_FEAT(ch, FEAT_GREATER_SPELL_FOCUS) &&
          HAS_SCHOOL_FEAT(ch, feat_to_sfeat(FEAT_GREATER_SPELL_FOCUS), CONJURATION))
      {
        spell_focus_bonus++;
        send_to_char(ch, "*greater spell focus* ");
      }
      if (HAS_FEAT(ch, FEAT_EPIC_SPELL_FOCUS) &&
          HAS_SCHOOL_FEAT(ch, feat_to_sfeat(FEAT_EPIC_SPELL_FOCUS), CONJURATION))
      {
        spell_focus_bonus++;
        send_to_char(ch, "*epic spell focus* ");
      }
      GET_REAL_STR(mob) = (mob)->aff_abils.str += (spell_focus_bonus * 2);
      GET_REAL_CON(mob) = (mob)->aff_abils.con += (spell_focus_bonus * 2);
      GET_REAL_DEX(mob) = (mob)->aff_abils.dex += (spell_focus_bonus * 2);
      GET_REAL_AC(mob) = (mob)->points.armor += (spell_focus_bonus * 2) * 10;
      GET_REAL_MAX_HIT(mob) = GET_MAX_HIT(mob) += ((spell_focus_bonus)*GET_LEVEL(mob));
      GET_HIT(mob) = GET_MAX_HIT(mob);
      break;
    default:
      break;
    }

    if (spellnum == SPELL_GHOST_WOLF)
      apply_ghost_wolf_mobility(mob, CASTER_LEVEL(ch));

    if (IS_SPECIALTY_SCHOOL(ch, spellnum))
    {
      send_to_char(ch, "*specialist* ");
      GET_REAL_STR(mob) = (mob)->aff_abils.str += CLASS_LEVEL(ch, CLASS_WIZARD) / 6 + 1;
      GET_REAL_CON(mob) = (mob)->aff_abils.con += CLASS_LEVEL(ch, CLASS_WIZARD) / 6 + 1;
      GET_REAL_DEX(mob) = (mob)->aff_abils.dex += CLASS_LEVEL(ch, CLASS_WIZARD) / 6 + 1;
      GET_REAL_AC(mob) = (mob)->points.armor += (CLASS_LEVEL(ch, CLASS_WIZARD) / 6 + 1) * 10;
      GET_REAL_MAX_HIT(mob) = GET_MAX_HIT(mob) +=
          (CLASS_LEVEL(ch, CLASS_WIZARD) / 10 + 1) * GET_LEVEL(mob); /* con bonus */
      GET_HIT(mob) = GET_MAX_HIT(mob);
    }

    /* Beast Master: Greater Summons perk bonuses */
    if (!IS_NPC(ch) && get_greater_summons_hp_bonus(ch) > 0)
    {
      int hp_bonus = GET_REAL_MAX_HIT(mob) * get_greater_summons_hp_bonus(ch) / 100;
      GET_REAL_MAX_HIT(mob) += hp_bonus;
      GET_MAX_HIT(mob) += hp_bonus;
      GET_HIT(mob) += hp_bonus;
      send_to_char(ch, "\tG[Greater Summons +%d%% HP]\tn ", get_greater_summons_hp_bonus(ch));
    }
    if (!IS_NPC(ch) && get_greater_summons_attack_bonus(ch) > 0)
    {
      GET_REAL_HITROLL(mob) += get_greater_summons_attack_bonus(ch);
      GET_HITROLL(mob) += get_greater_summons_attack_bonus(ch);
      send_to_char(ch, "\tG[Greater Summons +%d attack]\tn ", get_greater_summons_attack_bonus(ch));
    }
    if (!IS_NPC(ch) && get_greater_summons_damage(ch) > 0)
    {
      mob->mob_specials.damnodice =
          (byte)(mob->mob_specials.damnodice + get_greater_summons_damage(ch));
      mob->mob_specials.damsizedice += 6; /* +1d6 damage */
      GET_DAMROLL(mob) += get_greater_summons_damage(ch);
      send_to_char(ch, "\tG[Greater Summons +1d6 dmg]\tn ");
    }

    /* Hardened Constructs I: temp HP = manifester level and +1 AC for shambler */
    if (!IS_NPC(ch) && spellnum == PSIONIC_ECTOPLASMIC_SHAMBLER)
    {
      int temp_hp = get_hardened_constructs_temp_hp(ch);
      int ac_bonus = get_hardened_constructs_ac_bonus(ch);
      if (ac_bonus > 0)
      {
        GET_REAL_AC(mob) += ac_bonus * 10;
        mob->points.armor += ac_bonus * 10;
      }

      /* Hardened Constructs II: +2 AC, DR 2/—, and magic attacks on shambler */
      if (has_hardened_constructs_ii(ch))
      {
        int ac2 = get_hardened_constructs_ii_ac_bonus(ch);
        int dr_amt = get_hardened_constructs_dr_amount(ch);
        if (ac2 > 0)
        {
          GET_REAL_AC(mob) += ac2 * 10;
          mob->points.armor += ac2 * 10;
        }
        if (dr_amt > 0)
        {
          struct damage_reduction_type *new_dr = NULL;
          CREATE(new_dr, struct damage_reduction_type, 1);
          new_dr->duration = 600; /* defensive default */
          new_dr->bypass_cat[0] = DR_BYPASS_CAT_NONE;
          new_dr->bypass_val[0] = 0;
          new_dr->bypass_cat[1] = DR_BYPASS_CAT_UNUSED;
          new_dr->bypass_val[1] = 0;
          new_dr->bypass_cat[2] = DR_BYPASS_CAT_UNUSED;
          new_dr->bypass_val[2] = 0;
          new_dr->amount = dr_amt;
          new_dr->max_damage = -1;
          new_dr->spell = PSIONIC_ECTOPLASMIC_SHAMBLER;
          new_dr->feat = FEAT_UNDEFINED;
          new_dr->next = GET_DR(mob);
          GET_DR(mob) = new_dr;
          send_to_char(ch, "\tM[Hardened Constructs II] Summon gains DR %d/—!\tn \r\n", dr_amt);
        }
        /* This permanent summon property uses the NPC's native secondary flags. */
        SET_BIT_AR(AFF2_FLAGS(mob), AFF2_MAGIC_ATTACKS);
        send_to_char(ch, "\tM[Hardened Constructs II] Summon's attacks count as magic!\tn\r\n");
      }

      /* Astral Juggernaut: Enhance shambler to Large size with improved combat stats (1/day) */
      if (can_use_astral_juggernaut(ch))
      {
        /* Make it Large size (one size larger) */
        GET_REAL_SIZE(mob) = mob->points.size = SIZE_LARGE;

        /* Increase combat stats based on manifester level */
        int level_bonus = GET_PSIONIC_LEVEL(ch);
        GET_REAL_MAX_HIT(mob) = GET_MAX_HIT(mob) += (level_bonus * 2); /* +2 HP per level */
        GET_HIT(mob) = GET_MAX_HIT(mob);
        GET_REAL_DAMROLL(mob) += (level_bonus / 5); /* +1 damage per 5 levels */
        GET_DAMROLL(mob) += (level_bonus / 5);
        GET_REAL_HITROLL(mob) += (level_bonus / 5); /* +1 to hit per 5 levels */
        GET_HITROLL(mob) += (level_bonus / 5);
        GET_REAL_AC(mob) += (level_bonus / 5) * 10; /* AC is stored in tenths. */
        mob->points.armor += (level_bonus / 5) * 10;

        /* Spend the daily use only after the summon commits. */
        juggernaut_used = true;
        send_to_char(
            ch, "\tM[Astral Juggernaut] Your shambler transforms into a massive construct!\tn\r\n");
        act("$n's ectoplasmic shambler suddenly grows to an enormous size!", FALSE, ch, 0, 0,
            TO_ROOM);
      }
      if (temp_hp > 0)
      {
        GET_HIT(mob) += temp_hp;
        send_to_char(ch, "\tM[Hardened Constructs] Summon reinforced with %d temporary HP!\tn \r\n",
                     temp_hp);
      }
    }
  }

  /* Reserve the complete batch in the native follower list before callbacks. */
  ch = domain_event_world_resolve_character(owner);
  if (ch == NULL || IN_ROOM(ch) != origin ||
      (IS_NPC(ch) ? MOB_FLAGGED(ch, MOB_NOTDEADYET) : PLR_FLAGGED(ch, PLR_NOTDEADYET)))
    goto summon_failed;
  if (!can_add_summoned_followers(ch, mob_num, spellnum, num))
    goto summon_failed;
  for (i = 0; i < num; i++)
  {
    mob = domain_event_world_resolve_character(batch[i]);
    if (mob == NULL || MOB_FLAGGED(mob, MOB_NOTDEADYET) || !attach_follower(mob, ch))
      goto summon_failed;
  }
  for (i = 0; i < num; i++)
  {
    ch = domain_event_world_resolve_character(owner);
    mob = domain_event_world_resolve_character(batch[i]);
    if (ch == NULL || IN_ROOM(ch) != origin || mob == NULL || MOB_FLAGGED(mob, MOB_NOTDEADYET))
      goto summon_failed;
    if (ZONE_FLAGGED(GET_ROOM_ZONE(origin), ZONE_WILDERNESS))
    {
      X_LOC(mob) = world[origin].coords[0];
      Y_LOC(mob) = world[origin].coords[1];
    }
    char_to_room_cause(mob, origin, ch, DOMAIN_RELOCATION_SPAWN, -1);
  }
  ch = domain_event_world_resolve_character(owner);
  if (ch == NULL || IN_ROOM(ch) != origin)
    goto summon_failed;
  for (i = 0; i < num; i++)
  {
    mob = domain_event_world_resolve_character(batch[i]);
    if (mob == NULL || MOB_FLAGGED(mob, MOB_NOTDEADYET) || mob->master != ch ||
        !AFF_FLAGGED(mob, AFF_CHARM) || IN_ROOM(mob) != origin)
      goto summon_failed;
  }
  if (spellnum == SPELL_CLONE && !mag_materials(ch, OBJ_CLONE, NOTHING, NOTHING, TRUE, FALSE))
    goto summon_failed;

  /* Transfer corpse contents only after the entire group is ready. */
  if (handle_corpse)
  {
    obj = domain_event_world_resolve_object(corpse);
    if (!corpse_can_be_animated(obj))
      goto summon_failed;
    for (tobj = obj->contains; tobj; tobj = next_obj)
    {
      next_obj = tobj->next_content;
      obj_from_obj(tobj);
      if (IS_INCORPOREAL(mob))
        obj_to_room(tobj, IN_ROOM(mob));
      else
        obj_to_char(tobj, mob);
    }
    extract_obj(obj);
  }

  complete_deathless_touch_summon(ch, spellnum, true);
  if (juggernaut_used)
    use_astral_juggernaut(ch);

  /* Load triggers see complete, owned pets. Resolve handles after each callback. */
  for (i = 0; i < num; i++)
  {
    ch = domain_event_world_resolve_character(owner);
    mob = domain_event_world_resolve_character(batch[i]);
    if (ch == NULL)
      return;
    if (mob == NULL || MOB_FLAGGED(mob, MOB_NOTDEADYET) || mob->master != ch)
      continue;
    act(mag_summon_msgs[msg], FALSE, ch, 0, mob, TO_ROOM);
    ch = domain_event_world_resolve_character(owner);
    mob = domain_event_world_resolve_character(batch[i]);
    if (ch == NULL)
      return;
    if (mob == NULL || MOB_FLAGGED(mob, MOB_NOTDEADYET) || mob->master != ch)
      continue;
    act(mag_summon_to_msgs[msg], FALSE, ch, 0, mob, TO_CHAR);
    mob = domain_event_world_resolve_character(batch[i]);
    if (mob != NULL && !MOB_FLAGGED(mob, MOB_NOTDEADYET))
      load_mtrigger(mob);
    ch = domain_event_world_resolve_character(owner);
    mob = domain_event_world_resolve_character(batch[i]);
    if (ch == NULL)
      return;
    if (mob != NULL && !MOB_FLAGGED(mob, MOB_NOTDEADYET) && mob->master == ch && !GROUP(mob) &&
        GROUP(ch) && GROUP_LEADER(GROUP(ch)) == ch)
      join_group(mob, GROUP(ch));
  }
  ch = domain_event_world_resolve_character(owner);
  if (ch == NULL)
    return;
  pets_saved = IS_NPC(ch) || save_char_pets(ch);
  report_summon_persistence_result(ch, pets_saved);

  send_to_char(ch, "You can 'dismiss <creature-name>' if you are in the same room, or 'dismiss' "
                   "with no argument to dismiss all your non-present summoned creatures.\r\n");
  return;

summon_failed:
  for (i = 0; i < num && i < 8; i++)
  {
    mob = domain_event_world_resolve_character(batch[i]);
    if (mob != NULL && !MOB_FLAGGED(mob, MOB_NOTDEADYET))
      extract_char(mob);
  }
  ch = domain_event_world_resolve_character(owner);
  if (ch != NULL)
    send_to_char(ch, "Your summon group could not be completed; its materials were retained.\r\n");
}

/*----------------------------------------------------------------------------*/
/* End Magic Summoning - Generic Routines and Local Globals */

/*----------------------------------------------------------------------------*/

/* plans to further comparmentalize and standardize healing mechanic start here
   in - ch is causing the heal, victim is receiving the heal, healing is the amount of HP restored, move is the amount of movement points restored
   out - TRUE if successful, FALSE if failed
   */
bool process_healing(struct char_data *ch, struct char_data *victim, int spellnum, int healing,
                     int move, int psp)
{
  int start_hp = GET_HIT(victim);
  int start_mv = GET_MOVE(victim);
  int start_psp = GET_PSP(victim);
  int actual_healing;

  /* black mantle reduces effectiveness of healing by 20% */
  if (AFF_FLAGGED(victim, AFF_BLACKMANTLE) || AFF_FLAGGED(ch, AFF_BLACKMANTLE))
    healing = (int)((double)healing * 0.8);

  /* healing domain */
  if (HAS_FEAT(ch, FEAT_EMPOWERED_HEALING))
    healing = (int)((double)healing * 1.50);

  // vampire bonuses / penalties for feeding
  // vampire bonuses / penalties for feeding
  healing = healing * (10 + vampire_last_feeding_adjustment(ch)) / 10;
  move = move * (10 + vampire_last_feeding_adjustment(ch)) / 10;

  /* any special handling due to specific spellnum? */
  if (spellnum == -1)
  {
    /* restore HP now, some spells/effects can heal over your MAX hp */
    if (GET_HIT(victim) < (GET_MAX_HIT(victim) * 2))
      GET_HIT(victim) += healing;
  }
  else
  {
    /* any other special handling due to specific spellnum? */
    switch (spellnum)
    {
    /* restore HP now, some spells/effects can heal over your MAX hp */
    case RACIAL_LICH_TOUCH:
      if (GET_HIT(victim) < (GET_MAX_HIT(victim) * 2))
        GET_HIT(victim) += healing;
      break;

    default:
      /* generic healing */

      /* generic healing only takes you to the max */
      if (GET_HIT(victim) >= GET_MAX_HIT(victim))
        break; /* nothing to do here! */

      healing = MIN(healing, (GET_MAX_HIT(victim) - GET_HIT(victim)));

      GET_HIT(victim) += healing;

      /* all done! */
      break;
    }
  }

  /* this is for movement */
  GET_MOVE(victim) = MIN(GET_MAX_MOVE(victim), GET_MOVE(victim) + move);

  /* this is for PSP */
  GET_PSP(victim) = MIN(GET_MAX_PSP(victim), GET_PSP(victim) + psp);

  /* standard practice! */
  update_pos(victim);

  /* Report only hit points actually restored after all modifiers and caps. */
  actual_healing = MAX(0, GET_HIT(victim) - start_hp);
  if (actual_healing)
  {
    send_combat_roll_info(ch, "<%d> ", actual_healing);
    if (ch != victim)
      send_combat_roll_info(victim, "<%d> ", actual_healing);
  }

  /* we improved our starting hp or moves */
  if (GET_HIT(victim) > start_hp || GET_PSP(victim) > start_psp || GET_MOVE(victim) > start_mv)
    return TRUE;

  return FALSE;
}

void mag_points(int level, struct char_data *ch, struct char_data *victim,
                struct obj_data *obj __attribute__((unused)), int spellnum,
                int savetype __attribute__((unused)), int casttype)
{
  int healing = 0, move = 0, psp = 0, max_psp = 0;
  struct char_data *tch = NULL;
  bool aura_of_desecration_hostile = FALSE;
  const char *to_notvict = NULL, *to_char = NULL, *to_vict = NULL;

  if (victim == NULL)
    return;

  if (ARCANE_LEVEL(ch) > 0)
  {
    if (IS_GOOD(ch))
      level += weather_info.moons.solinari_lv;
    else if (IS_NEUTRAL(ch))
      level += weather_info.moons.lunitari_lv;
    else
      level += weather_info.moons.nuitari_lv;
  }

  /* Golems are immune to magical/psionic healing; they require repair */
  if (IS_GOLEM(victim))
  {
    if (ch && ch != victim)
      send_to_char(
          ch,
          "%s is a construct and cannot be healed by magic-use golemrepair command instead.\r\n",
          GET_NAME(victim));
    send_to_char(victim, "Your construct form rejects magical healing.\r\n");
    return;
  }

  if (casttype == CAST_WEAPON_POISON || casttype == CAST_WEAPON_SPELL)
    ;
  else
    /* bards, alchemists and summoners also get some healing spells */
    level = DIVINE_LEVEL(ch) + CLASS_LEVEL(ch, CLASS_SUMMONER) + CLASS_LEVEL(ch, CLASS_BARD) +
            ALCHEMIST_LEVEL(ch);

  /* Detect hostile Aura of Desecration in the room - reduces healing on enemies */
  if (IN_ROOM(victim) != NOWHERE)
  {
    for (tch = world[IN_ROOM(victim)].people; tch; tch = tch->next_in_room)
    {
      if (has_blackguard_aura_of_desecration(tch))
      {
        /* Aura is hostile if holder is not the victim and not grouped with victim */
        if (tch != victim && !is_player_grouped(victim, tch))
        {
          aura_of_desecration_hostile = TRUE;
        }
        break;
      }
    }
  }

  switch (spellnum)
  {
  case SPELL_VIGORIZE_LIGHT:
    move = dice(20, 4) + 50;

    to_notvict = "$N \twfeels a little more vigorized\tn.";
    if (ch == victim)
      to_char = "You \twfeel a little more vigorized\tn.";
    else
      to_char = "You \twvigorize light\tn on $N.";
    to_vict = "$n \twvigorizes you lightly.\tn";
    break;
  case SPELL_VIGORIZE_SERIOUS:
    move = dice(40, 4) + 150;

    to_notvict = "$N \twfeels seriously more vigorized\tn.";

    if (ch == victim)
      to_char = "You \twfeel seriously more vigorized\tn.";
    else
      to_char = "You \twvigorize serious\tn on $N.";

    to_vict = "$n \twvigorizes you seriously.\tn";

    break;

  case SPELL_VIGORIZE_CRITICAL:
    move = dice(60, 5) + 150 + (level * 10);

    to_notvict = "$N \twfeels critically more vigorized\tn.";
    if (ch == victim)
      to_char = "You \twfeel critically more vigorized\tn.";
    else
      to_char = "You \twvigorize critically\tn on $N.";
    to_vict = "$n \twvigorizes you critically.\tn";
    break;

  case SPELL_LESSER_REJUVENATE_EIDOLON:
    if (victim != get_eidolon_in_room(ch))
    {
      send_to_char(ch, "This spell can only be cast upon your eidolon.\r\n");
      return;
    }
    healing = dice(2, 5) + 5 + MIN(10, level);
    to_char = "You \twcure light wounds\tn on $N.";
    to_vict = "$n \twcures light wounds\tn on you.";
    to_notvict = "$N \twfeels a little better\tn.";
    break;

  case SPELL_REJUVENATE_EIDOLON:
    if (victim != get_eidolon_in_room(ch))
    {
      send_to_char(ch, "This spell can only be cast upon your eidolon.\r\n");
      return;
    }
    healing = dice(6, 5) + 15 + MIN(20, level);
    to_char = "You \twcure wounds\tn on $N.";
    to_vict = "$n \twcures wounds\tn on you.";
    to_notvict = "$N \twfeels better\tn.";
    break;

  case SPELL_GREATER_REJUVENATE_EIDOLON:
    if (victim != get_eidolon_in_room(ch))
    {
      send_to_char(ch, "This spell can only be cast upon your eidolon.\r\n");
      return;
    }
    healing = dice(10, 5) + 25 + MIN(30, level);
    to_char = "You \twcure great wounds\tn on $N.";
    to_vict = "$n \twcures great wounds\tn on you.";
    to_notvict = "$N \twfeels a lot better\tn.";
    break;

  case SPELL_PURIFIED_CALLING:
    if (victim != get_eidolon_in_room(ch))
    {
      send_to_char(ch, "This spell can only be cast upon your eidolon.\r\n");
      return;
    }
    healing = (level * 10) + 20;
    to_char = "You \twcure massive wounds\tn on $N.";
    to_vict = "$n \twcures massive wounds\tn on you.";
    to_notvict = "$N \twfeels far better\tn.";
    break;

  case SPELL_CURE_LIGHT:
    healing = dice(2, 4) + 5 + MIN(10, level);

    // to_notvict = "$n \twcures light wounds\tn on $N.";
    to_notvict = "$N \twfeels a little better\tn.";
    if (ch == victim)
    {
      // to_char = "You \twcure lights wounds\tn on yourself.";
      to_char = "You \twfeel a little better\tn.";
    }
    else
    {
      to_char = "You \twcure lights wounds\tn on $N.";
    }
    to_vict = "$n \twcures light wounds\tn on you.";
    break;
  case SPELL_CURE_MODERATE:
    healing = dice(3, 4) + 10 + MIN(15, level);

    to_notvict = "$n \twcures moderate wounds\tn on $N.";
    if (ch == victim)
      to_char = "You \twcure moderate wounds\tn on yourself.";
    else
      to_char = "You \twcure moderate wounds\tn on $N.";
    to_vict = "$n \twcures moderate wounds\tn on you.";
    break;
  case SPELL_CURE_SERIOUS:
    healing = dice(4, 4) + 15 + MIN(20, level);

    to_notvict = "$n \twcures serious wounds\tn on $N.";
    if (ch == victim)
      to_char = "You \twcure serious wounds\tn on yourself.";
    else
      to_char = "You \twcure serious wounds\tn on $N.";
    to_vict = "$n \twcures serious wounds\tn on you.";
    break;
  case SPELL_CURE_CRITIC:
    healing = dice(6, 4) + 20 + MIN(25, level);

    to_notvict = "$n \twcures critical wounds\tn on $N.";
    if (ch == victim)
      to_char = "You \twcure critical wounds\tn on yourself.";
    else
      to_char = "You \twcure critical wounds\tn on $N.";
    to_vict = "$n \twcures critical wounds\tn on you.";
    break;
  case SPELL_HEAL:
    healing = level * 10 + 20;

    to_notvict = "$n \tWheals\tn $N.";
    if (ch == victim)
      to_char = "You \tWheal\tn yourself.";
    else
      to_char = "You \tWheal\tn $N.";
    to_vict = "$n \tWheals\tn you.";
    break;
  case SPELL_HEAL_MOUNT:
    /* The casting path validates the target before spending the last Dragoon Point. */
    if (!is_paladin_mount(ch, victim))
    {
      if (!controls_dragon_mount(ch, victim))
        return;
      level = CLASS_LEVEL(ch, CLASS_DRAGONRIDER);
    }
    healing = level * 10 + 20;
    to_notvict = "$n \tWheals\tn $N.";
    to_char = "You \tWheal\tn $N.";
    to_vict = "$n \tWheals\tn you.";
    break;
  case SPELL_VAMPIRIC_TOUCH:
    victim = ch;
    healing = dice(MIN(15, CASTER_LEVEL(ch)), 4);

    to_notvict = "$N's wounds are \tWhealed\tn by \tRvampiric\tD magic\tn.";
    send_to_char(victim, "A \tWwarm feeling\tn floods your body as \tRvampiric "
                         "\tDmagic\tn takes over.\r\n");
    break;

  case SPELL_STABILIZE:
    /* Stabilize: heals 10 HP if target is below 10% max HP */
    if (GET_HIT(victim) < (GET_MAX_HIT(victim) / 10))
    {
      healing = 10;
      to_notvict = "$N is stabilized.";
      if (ch == victim)
        to_char = "You stabilize yourself.";
      else
        to_char = "You stabilize $N.";
      to_vict = "$n stabilizes you.";
    }
    else
    {
      send_to_char(ch, "The target is not in critical condition.\r\n");
      return;
    }
    break;

  case ABILITY_CHANNEL_POSITIVE_ENERGY:
    /* Use perk-based channel energy dice (handles Divine Healer perks) */
    healing = dice(get_channel_energy_dice(ch), 6);

    /* Holy Champion/Warrior feats still apply */
    if (HAS_FEAT(ch, FEAT_HOLY_CHAMPION))
    {
      healing = get_channel_energy_dice(ch) * 7;
    }
    else if (HAS_FEAT(ch, FEAT_HOLY_WARRIOR))
    {
      healing += get_channel_energy_dice(ch);
    }
    to_notvict = "$n \tWheals\tn $N.";
    if (ch == victim)
      to_char = "You \tWheal\tn yourself.";
    else
      to_char = "You \tWheal\tn $N.";
    to_vict = "$n \tWheals\tn you.";
    break;

  case ABILITY_CHANNEL_NEGATIVE_ENERGY:
    /* Use perk-based channel energy dice (handles Divine Healer perks) */
    healing = dice(get_channel_energy_dice(ch), 6);

    /* Unholy Champion/Warrior feats still apply */
    if (HAS_FEAT(ch, FEAT_UNHOLY_CHAMPION))
    {
      healing = get_channel_energy_dice(ch) * 7;
    }
    else if (HAS_FEAT(ch, FEAT_UNHOLY_WARRIOR))
    {
      healing += get_channel_energy_dice(ch);
    }
    to_notvict = "$n \tWheals\tn $N.";
    if (ch == victim)
      to_char = "You \tWheal\tn yourself.";
    else
      to_char = "You \tWheal\tn $N.";
    to_vict = "$n \tWheals\tn you.";
    break;
  case SPELL_REGENERATION:
    healing = dice(4, 4) + 15 + MIN(20, level);

    to_notvict = "$n \twcures some wounds\tn on $N.";
    if (ch == victim)
      to_char = "You \twcure some wounds\tn on yourself.";
    else
      to_char = "You \twcure some wounds\tn on $N.";
    to_vict = "$n \twcures some wounds\tn on you.";
    break;

  case PSIONIC_BODY_ADJUSTMENT:

    // we need to correct the psp cost below, because the power only benefits from 2 augment points at a time.

    healing = dice(1 + (GET_AUGMENT_PSP(ch) / 2), 12);
    if (ch == victim)
    {
      to_char = "You concentrate and some of your wounds close.";
      to_notvict = "$n concentrates and some of $s wounds close.";
    }
    else
    {
      to_char = "You concentrate and some of $N's wounds close.";
      to_vict = "$n concentrates and some of Your wounds close.";
      to_notvict = "$n concentrates and some of $N's wounds close.";
    }

    break;

  case PSIONIC_BESTOW_POWER:
    if (IS_NPC(victim) || !IS_PSIONIC(victim))
    {
      send_to_char(ch, "You cannot use this power on someone without psionic ability.\r\n");
      return;
    }

    // we need to correct the psp cost below, because the power only benefits from 3 augment points at a time.

    max_psp = GET_PSIONIC_LEVEL(victim);
    if ((max_psp * 3) < (GET_AUGMENT_PSP(ch) + 3))
      GET_AUGMENT_PSP(ch) = MAX(0, (max_psp * 3) - 3);
    GET_PSP(ch) -= 3 + GET_AUGMENT_PSP(ch);
    GET_PSP(victim) =
        MIN(GET_MAX_PSP(victim), GET_PSP(victim) + 2 + ((GET_AUGMENT_PSP(ch) / 3) * 2));
    to_char = "You \twbestow psionic power\tn to $N.";
    to_vict = "$n \twbestows psionic power\tn to you.";
    if (ch != victim)
      act(to_vict, TRUE, ch, 0, victim, TO_VICT | TO_SLEEP);
    act(to_char, TRUE, ch, 0, victim, TO_CHAR);
    return;
  default:
    break;
  }

  if (affected_by_spell(victim, BOMB_AFFECT_BONESHARD))
  {
    affect_from_char(victim, BOMB_AFFECT_BONESHARD);
    if (ch == victim)
    {
      act("The bone shards in your flesh dissolve and your bleeding stops.", FALSE, ch, 0, victim,
          TO_CHAR);
    }
    else
    {
      act("The bone shards in your flesh dissolve and your bleeding stops.", FALSE, ch, 0, victim,
          TO_VICT);
      act("The bone shards in $N's flesh dissolve and $S bleeding stops.", FALSE, ch, 0, victim,
          TO_ROOM);
    }
  }

  if (to_notvict != NULL)
    act(to_notvict, TRUE, ch, 0, victim, TO_NOTVICT);
  if (to_vict != NULL && ch != victim)
    act(to_vict, TRUE, ch, 0, victim, TO_VICT | TO_SLEEP);
  if (to_char != NULL)
    act(to_char, TRUE, ch, 0, victim, TO_CHAR);

  healing = healing * get_spell_potency_bonus(ch) / 100;
  move = move * get_spell_potency_bonus(ch) / 100;
  psp = psp * get_spell_potency_bonus(ch) / 100;

  /* Apply Divine Healer perk bonuses */
  if (healing > 0 && !IS_NPC(ch))
  {
    /* Beast Master: Nature's Remedy healing bonus */
    int remedy_bonus = get_natures_remedy_bonus(ch);
    if (remedy_bonus > 0)
    {
      healing = healing * (100 + remedy_bonus) / 100;
      send_to_char(ch, "\tG[Nature's Remedy +%d%%]\tn ", remedy_bonus);
      if (ch != victim)
        send_to_char(victim, "\tG[Nature's Remedy +%d%%]\tn ", remedy_bonus);
    }

    /* Healing Power I + II: flat bonus to all healing */
    healing += get_cleric_healing_power_bonus(ch);

    /* Radiant Servant I + II: bonus to positive energy (including channel energy) */
    if (spellnum == ABILITY_CHANNEL_POSITIVE_ENERGY || spellnum == ABILITY_CHANNEL_NEGATIVE_ENERGY)
    {
      healing += get_cleric_radiant_servant_bonus(ch);
    }

    /* Preserve Life: extra healing when target is below 50% HP */
    if (victim)
    {
      healing += get_preserve_life_bonus(ch, victim);
    }

    /* Empowered Healing I/II: chance for 150% or 200% healing */
    if (is_healing_empowered(ch))
    {
      int multiplier = get_empowered_healing_multiplier(ch);
      healing = (healing * multiplier) / 100;

      if (multiplier == 200)
        send_to_char(ch, "\tY[Critical Heal! x2]\tn ");
      else
        send_to_char(ch, "\tY[Empowered Healing!]\tn ");

      if (ch != victim)
      {
        if (multiplier == 200)
          send_to_char(victim, "\tY[Critical Heal! x2]\tn ");
        else
          send_to_char(victim, "\tY[Empowered Healing!]\tn ");
      }
    }

    /* Restorative Touch: remove negative conditions when healing */
    if (victim && has_restorative_touch(ch))
    {
      /* Try to remove conditions in priority order */
      if (AFF_FLAGGED(victim, AFF_POISON) && affected_by_spell(victim, SPELL_POISON))
      {
        affect_from_char(victim, SPELL_POISON);
        if (AFF_FLAGGED(victim, AFF_POISON))
          REMOVE_BIT_AR(AFF_FLAGS(victim), AFF_POISON);
        send_to_char(victim, "\tGThe poison is purged from your body!\tn\r\n");
        if (ch != victim)
          send_to_char(ch, "\tGYou purge the poison from $N!\tn\r\n");
      }
      else if (AFF_FLAGGED(victim, AFF_DISEASE))
      {
        if (affected_by_spell(victim, SPELL_EYEBITE))
          affect_from_char(victim, SPELL_EYEBITE);
        if (AFF_FLAGGED(victim, AFF_DISEASE))
          REMOVE_BIT_AR(AFF_FLAGS(victim), AFF_DISEASE);
        send_to_char(victim, "\tGThe disease is cured!\tn\r\n");
        if (ch != victim)
          send_to_char(ch, "\tGYou cure $N's disease!\tn\r\n");
      }
      else if (AFF_FLAGGED(victim, AFF_CURSE))
      {
        if (affected_by_spell(victim, SPELL_CURSE))
          affect_from_char(victim, SPELL_CURSE);
        if (AFF_FLAGGED(victim, AFF_CURSE))
          REMOVE_BIT_AR(AFF_FLAGS(victim), AFF_CURSE);
        send_to_char(victim, "\tGThe curse is lifted!\tn\r\n");
        if (ch != victim)
          send_to_char(ch, "\tGYou lift the curse from $N!\tn\r\n");
      }
      else if (AFF_FLAGGED(victim, AFF_BLIND))
      {
        if (affected_by_spell(victim, SPELL_BLINDNESS))
          affect_from_char(victim, SPELL_BLINDNESS);
        if (AFF_FLAGGED(victim, AFF_BLIND))
          REMOVE_BIT_AR(AFF_FLAGS(victim), AFF_BLIND);
        send_to_char(victim, "\tGYour vision is restored!\tn\r\n");
        if (ch != victim)
          send_to_char(ch, "\tGYou restore $N's vision!\tn\r\n");
      }
      else if (AFF_FLAGGED(victim, AFF_PARALYZED))
      {
        if (affected_by_spell(victim, SPELL_HOLD_PERSON))
          affect_from_char(victim, SPELL_HOLD_PERSON);
        if (AFF_FLAGGED(victim, AFF_PARALYZED))
          REMOVE_BIT_AR(AFF_FLAGS(victim), AFF_PARALYZED);
        send_to_char(victim, "\tGYou can move again!\tn\r\n");
        if (ch != victim)
          send_to_char(ch, "\tGYou free $N from paralysis!\tn\r\n");
      }
    }
  }

  /* Aura of Desecration: reduce healing received by enemies in the aura */
  if (aura_of_desecration_hostile && healing > 0)
  {
    int reduction = healing * 25 / 100; /* -25% healing */
    healing -= reduction;
    if (healing < 1)
      healing = 1;
    send_to_char(victim, "\tr[Aura of Desecration: -%d healing]\tn ", reduction);
  }

  /* newer centralized function for points (modifying healing, move and psp in one place) */
  process_healing(ch, victim, spellnum, healing, move, psp);
}

void mag_unaffects(int level, struct char_data *ch, struct char_data *victim,
                   struct obj_data *obj __attribute__((unused)), int spellnum,
                   int type __attribute__((unused)), int casttype __attribute__((unused)))
{
  int spell = 0, msg_not_affected = TRUE, affect = 0, affect2 = 0, found = FALSE;
  const char *to_vict = NULL, *to_char = NULL, *to_notvict = NULL;
  int i = 0;
  struct obj_data *eq = NULL;
  char message[200];
  int affected_spell = 0;

  struct affected_type *af = NULL;

  if (victim == NULL)
    return;

  if (ARCANE_LEVEL(ch) > 0)
  {
    if (IS_GOOD(ch))
      level += weather_info.moons.solinari_lv;
    else if (IS_NEUTRAL(ch))
      level += weather_info.moons.lunitari_lv;
    else
      level += weather_info.moons.nuitari_lv;
  }

  switch (spellnum)
  {
  case SPELL_HEAL:
    /* Heal also restores health, so don't give the "no effect" message if the
     * target isn't afflicted by the 'blindness' spell. */
    msg_not_affected = FALSE;
    [[fallthrough]];
  case SPELL_CURE_BLIND:
    /* this has fall-through from above */
    spell = SPELL_BLINDNESS;
    affect = AFF_BLIND;
    to_char = "You restore $N's vision.";
    to_vict = "$n restores your vision!";
    to_notvict = "There's a momentary gleam in $N's eyes.";
    break;

  case SPELL_REMOVE_PARALYSIS:
    spell = SPELL_HOLD_PERSON;
    affect = AFF_PARALYZED;
    to_char = "You restore $N's movement.";
    to_vict = "$n restores your movement!";
    to_notvict = "$N is able to move again.";
    break;

  case SPELL_REMOVE_POISON:
    spell = SPELL_POISON;
    affect = AFF_POISON;
    to_char = "You remove the poison from $N's body.";
    to_vict = "A warm feeling originating from $n runs through your body!";
    to_notvict = "$N looks better.";
    break;

  case SPELL_REMOVE_CURSE:
    spell = SPELL_CURSE;
    affect = AFF_CURSE;
    to_char = "You remove the curse from $N.";
    to_vict = "$n removes the curse upon you.";
    to_notvict = "$N briefly glows blue.";
    for (i = 0; i < NUM_WEARS; i++)
    {
      eq = GET_EQ(ch, i);
      if (eq && OBJ_FLAGGED(eq, ITEM_NODROP))
      {
        REMOVE_BIT_AR(GET_OBJ_EXTRA(eq), ITEM_NODROP);
        if (GET_OBJ_TYPE(eq) == ITEM_WEAPON)
          GET_OBJ_VAL(eq, 2)
        ++;
        to_char = "$p briefly glows blue.";
      }
    }
    for (eq = ch->carrying; eq; eq = eq->next_content)
    {
      if (eq && OBJ_FLAGGED(eq, ITEM_NODROP))
      {
        REMOVE_BIT_AR(GET_OBJ_EXTRA(eq), ITEM_NODROP);
        if (GET_OBJ_TYPE(eq) == ITEM_WEAPON)
          GET_OBJ_VAL(eq, 2)
        ++;
        to_char = "$p briefly glows blue.";
      }
    }
    break;

  case SPELL_DISPEL_INVIS:
  case SPELL_GLITTERDUST:
    spell = SPELL_INVISIBLE;
    affect = AFF_INVISIBLE;
    to_char = "You remove the invisibility from $N.";
    to_vict = "$n removes the invisibility upon you.";
    to_notvict = "$N slowly fades into appearance.";
    for (eq = ch->carrying; eq; eq = eq->next_content)
    {
      if (eq && OBJ_FLAGGED(eq, ITEM_INVISIBLE))
      {
        REMOVE_BIT_AR(GET_OBJ_EXTRA(eq), ITEM_INVISIBLE);
        to_char = "$p slowly fades into existence.";
      }
    }
    break;

  case SPELL_REPULSION:
    affect = AFF_REPULSION;
    to_char = "You remove the bubble of force from $N.";
    to_vict = "$n removes the bubble of force from around you.";
    to_notvict = "$N's bubble of repulsion fades away.";
    clear_repulsion_lists(victim);
    break;

  case SPELL_REMOVE_DISEASE:
    spell = SPELL_EYEBITE;
    affect = AFF_DISEASE;
    to_char = "You remove the disease from $N.";
    to_vict = "$n removes the disease inflicting you.";
    to_notvict = "$N briefly flushes red then no longer looks diseased.";
    break;

  case SPELL_INVISIBILITY_PURGE:
    spell = SPELL_INVISIBLE;
    affect = AFF_INVISIBLE;
    to_char = "$N is no longer invisible.";
    to_vict = "You are no longer invisible.";
    to_notvict = "$N is no longer invisible.";
    appear(victim, TRUE);
    break;

  case SPELL_REMOVE_FEAR:
  case SPELL_BRAVERY:
    spell = SPELL_SCARE;
    affect = AFF_FEAR;
    affect2 = AFF_SHAKEN;
    to_char = "You remove the fear from $N.";
    to_vict = "$n removes the fear upon you.";
    to_notvict = "$N looks brave again.";
    break;

  case SPELL_CURE_DEAFNESS:
    spell = SPELL_DEAFNESS;
    affect = AFF_DEAF;
    to_char = "You remove the deafness from $N.";
    to_vict = "$n removes the deafness from you.";
    to_notvict = "$N looks like $E can hear again.";
    break;

  case SPELL_FREE_MOVEMENT:
    spell = SPELL_WEB;
    affect = AFF_ENTANGLED;
    to_char = "You remove the web from $N.";
    to_vict = "$n removes the web from you.";
    to_notvict = "$N looks like $E can move again.";
    break;

  case PSIONIC_SLIP_THE_BONDS:
    spell = SPELL_WEB;
    affect = AFF_ENTANGLED;
    to_char = "You remove the entanglements from $N.";
    to_vict = "$n removes the entanglements from you.";
    to_notvict = "$N looks like $E can move again.";
    break;

  case SPELL_FAERIE_FOG:
    spell = SPELL_INVISIBLE;
    affect = AFF_INVISIBLE;
    /* a message isn't appropriate for failure here */
    msg_not_affected = FALSE;

    to_char = "Your fog reveals $N.";
    to_vict = "$n reveals you with faerie fog.";
    to_notvict = "$N is revealed by $n's faerie fog.";
    break;

  case PSIONIC_ERADICATE_INVISIBILITY:
    GET_DC_BONUS(ch) += GET_AUGMENT_PSP(ch) / 2;
    if (savingthrow(ch, victim, SAVING_REFL, 0, CAST_SPELL, level, NOSCHOOL))
      return;
    affect = AFF_INVISIBLE;
    to_char = "Your psychic manifestation reveals $N.";
    to_vict = "$n reveals you with $s psychic manifestation.";
    to_notvict = "$N is revealed by $n's psychic manifestation.";
    break;

  case PSIONIC_SHATTER_MIND_BLANK:
    if (savingthrow(ch, victim, SAVING_WILL, 0, CAST_SPELL, level, NOSCHOOL))
      return;
    affect = AFF_MIND_BLANK;
    to_char = "You shatter $N's mind blank!";
    to_vict = "$n shatters your mind blank!";
    break;

  case SPELL_LESSER_RESTORE_EIDOLON:
  case SPELL_RESTORE_EIDOLON:
    if (victim != get_eidolon_in_room(ch))
    {
      send_to_char(ch, "This spell can only be used on your eidolon.\r\n");
      return;
    }
    break;

  case SPELL_LESSER_RESTORATION:
  case SPELL_RESTORATION:
    // we handle this differently below.
    break;

  default:
    log("SYSERR: unknown spellnum %d passed to mag_unaffects.", spellnum);
    return;
  }

  /* Lesser restoration and restoration remove qualifying spell or ability
   * penalties to the six main ability scores. Lesser restoration stops after
   * removing one qualifying spell group, while restoration checks them all. */
  if (spellnum == SPELL_LESSER_RESTORATION || spellnum == SPELL_RESTORATION ||
      spellnum == SPELL_LESSER_RESTORE_EIDOLON || spellnum == SPELL_RESTORE_EIDOLON)
  {
    for (af = victim->affected; af;)
    {
      if (af->location == APPLY_STR || af->location == APPLY_CON || af->location == APPLY_DEX ||
          af->location == APPLY_INT || af->location == APPLY_WIS || af->location == APPLY_CHA)
      {
        if ((IS_SET_AR(af->bitvector, AFF_POISON) || IS_SET_AR(af->bitvector, AFF_CURSE) ||
             IS_SET_AR(af->bitvector, AFF_BLIND) || IS_SET_AR(af->bitvector, AFF_STUN) ||
             IS_SET_AR(af->bitvector, AFF_DISEASE)) &&
            spellnum == SPELL_LESSER_RESTORATION)
        {
          af = af->next;
          continue;
        }

        affected_spell = af->spell;
        if (!is_spell_restoreable(affected_spell))
        {
          af = af->next;
          continue;
        }

        if (affected_spell == AFFECT_LEVEL_DRAIN &&
            get_char_affect_modifier(victim, AFFECT_LEVEL_DRAIN, APPLY_SPECIAL) > 1)
        {
          change_spell_mod(victim, AFFECT_LEVEL_DRAIN, APPLY_SPECIAL, -1, TRUE);
          if (ch == victim)
          {
            snprintf(message, sizeof(message), "You reduce the degree that '%s' is affecting you.",
                     spell_info[affected_spell].name);
            act(message, FALSE, ch, 0, 0, TO_CHAR);
          }
          else
          {
            snprintf(message, sizeof(message), "You reduce the degree that '%s' is affecting $N.",
                     spell_info[affected_spell].name);
            act(message, FALSE, ch, 0, victim, TO_CHAR);
            snprintf(message, sizeof(message), "$n reduces the degree that '%s' is affecting you.",
                     spell_info[affected_spell].name);
            act(message, FALSE, ch, 0, victim, TO_VICT);
          }
        }
        else
        {
          if (ch == victim)
          {
            snprintf(message, sizeof(message), "You remove the '%s' affecting you.",
                     spell_info[affected_spell].name);
            act(message, FALSE, ch, 0, 0, TO_CHAR);
          }
          else
          {
            snprintf(message, sizeof(message), "You remove the '%s' affecting $N.",
                     spell_info[affected_spell].name);
            act(message, FALSE, ch, 0, victim, TO_CHAR);
            snprintf(message, sizeof(message), "$n removes the '%s' affecting you.",
                     spell_info[affected_spell].name);
            act(message, FALSE, ch, 0, victim, TO_VICT);
          }
          affect_from_char(victim, affected_spell);
        }

        /* Lesser restoration only cures one qualifying spell group. */
        if (spellnum == SPELL_LESSER_RESTORATION || spellnum == SPELL_LESSER_RESTORE_EIDOLON)
          break;

        /* affect_from_char() can free multiple nodes, including the cached
         * successor, so restart from the live list after a removal. */
        af = victim->affected;
        continue;
      }

      af = af->next;
    }
    return;
  }

  /* this is to try and clean up bits related to the spell */
  for (af = victim->affected; af;)
  {
    if ((affect && IS_SET_AR(af->bitvector, affect)) ||
        (affect2 && IS_SET_AR(af->bitvector, affect2)))
    {
      affected_spell = af->spell;
      if (affected_spell)
      {
        affect_from_char(victim, affected_spell);
        found = TRUE;
        /* One spell can own several affect nodes. Removing it may free both
         * the current node and its successor, so resume from the list head. */
        af = victim->affected;
        continue;
      }
    }

    af = af->next;
  }

  if (!found && !affected_by_spell(victim, spell) && !AFF_FLAGGED(victim, affect))
  {
    if (msg_not_affected)
      send_to_char(ch, "%s", CONFIG_NOEFFECT);
    return;
  }
  /* end bit clean up */

  /* first remove spell affect */
  affect_from_char(victim, spell);

  /* special scenario:  dg-script affliction */
  // affect_type_from_char(victim, affect);
  if (affected_by_spell(victim, SPELL_DG_AFFECT) && AFF_FLAGGED(victim, affect))
  {
    /* have to make sure this particular dg-affect is corresponding to the right AFF_ flag */
    affect_from_char(victim, SPELL_DG_AFFECT);
  }

  /* then remove affect flag if it somehow is still around */
  if (AFF_FLAGGED(victim, affect))
    REMOVE_BIT_AR(AFF_FLAGS(victim), affect);

  /* send messages */
  if (to_notvict != NULL)
    act(to_notvict, TRUE, ch, 0, victim, TO_NOTVICT);
  if (to_vict != NULL)
    act(to_vict, TRUE, ch, 0, victim, TO_VICT | TO_SLEEP);
  if (to_char != NULL)
    act(to_char, TRUE, ch, 0, victim, TO_CHAR);
}

void mag_alter_objs(int level, struct char_data *ch, struct obj_data *obj, int spellnum,
                    int savetype __attribute__((unused)), int casttype __attribute__((unused)))
{
  const char *to_char = NULL, *to_room = NULL;

  if (obj == NULL)
    return;

  if (ARCANE_LEVEL(ch) > 0)
  {
    if (IS_GOOD(ch))
      level += weather_info.moons.solinari_lv;
    else if (IS_NEUTRAL(ch))
      level += weather_info.moons.lunitari_lv;
    else
      level += weather_info.moons.nuitari_lv;
  }

  switch (spellnum)
  {
  case SPELL_PRESERVE:
    if (IS_CORPSE(obj))
    {
      GET_OBJ_TIMER(obj) += MAX(1, level * (GET_OBJ_VAL(obj, 4) ? 3 : 1));
      point_update_object_sync(obj);
      to_char = "A cool stillness settles over $p, slowing its decay.";
    }
    break;
  case SPELL_EMBALM:
    if (IS_CORPSE(obj))
    {
      GET_OBJ_TIMER(obj) += MAX(1, level * 20);
      point_update_object_sync(obj);
      to_char = "A dark preservative sheen settles over $p.";
    }
    break;
  case SPELL_CURSE_OBJ:
    if (!OBJ_FLAGGED(obj, ITEM_NODROP))
    {
      SET_BIT_AR(GET_OBJ_EXTRA(obj), ITEM_NODROP);
      if (GET_OBJ_TYPE(obj) == ITEM_WEAPON)
        GET_OBJ_VAL(obj, 2) = MAX(1, GET_OBJ_VAL(obj, 2) - 1);
      to_char = "$p shudders and takes on a baleful red glow.";
    }
    break;
  case SPELL_CORPSE_GLAMOR:
    if (IS_CORPSE(obj) && GET_OBJ_WEIGHT(obj) > 1)
    {
      GET_OBJ_WEIGHT(obj) = 1;
      to_char = "$p shimmers and becomes almost weightless.";
    }
    break;
  case SPELL_BLESS:
    if (!OBJ_FLAGGED(obj, ITEM_BLESS) && (GET_OBJ_WEIGHT(obj) <= 5 * DIVINE_LEVEL(ch)))
    {
      SET_BIT_AR(GET_OBJ_EXTRA(obj), ITEM_BLESS);
      to_char = "$p glows briefly.";
    }
    break;
  case SPELL_CURSE:
    if (!OBJ_FLAGGED(obj, ITEM_NODROP))
    {
      SET_BIT_AR(GET_OBJ_EXTRA(obj), ITEM_NODROP);
      if (GET_OBJ_TYPE(obj) == ITEM_WEAPON)
        GET_OBJ_VAL(obj, 2)
      --;
      to_char = "$p briefly glows red.";
    }
    break;
  case SPELL_INVISIBLE:
    if (!OBJ_FLAGGED(obj, ITEM_NOINVIS) && !OBJ_FLAGGED(obj, ITEM_INVISIBLE))
    {
      SET_BIT_AR(GET_OBJ_EXTRA(obj), ITEM_INVISIBLE);
      to_char = "$p vanishes.";
    }
    break;
  case SPELL_POISON:
    if (((GET_OBJ_TYPE(obj) == ITEM_DRINKCON) || (GET_OBJ_TYPE(obj) == ITEM_FOUNTAIN) ||
         (GET_OBJ_TYPE(obj) == ITEM_FOOD)) &&
        !GET_OBJ_VAL(obj, 3))
    {
      GET_OBJ_VAL(obj, 3) = 1;
      to_char = "$p steams briefly.";
    }
    break;
  case SPELL_REMOVE_CURSE:
    if (OBJ_FLAGGED(obj, ITEM_NODROP))
    {
      REMOVE_BIT_AR(GET_OBJ_EXTRA(obj), ITEM_NODROP);
      if (GET_OBJ_TYPE(obj) == ITEM_WEAPON)
        GET_OBJ_VAL(obj, 2)
      ++;
      to_char = "$p briefly glows blue.";
    }
    break;
  case SPELL_DISPEL_INVIS:
    if (OBJ_FLAGGED(obj, ITEM_INVISIBLE))
    {
      REMOVE_BIT_AR(GET_OBJ_EXTRA(obj), ITEM_INVISIBLE);
      to_char = "$p slowly fades into existence.";
    }
    break;
  case SPELL_REMOVE_POISON:
    if (((GET_OBJ_TYPE(obj) == ITEM_DRINKCON) || (GET_OBJ_TYPE(obj) == ITEM_FOUNTAIN) ||
         (GET_OBJ_TYPE(obj) == ITEM_FOOD)) &&
        GET_OBJ_VAL(obj, 3))
    {
      GET_OBJ_VAL(obj, 3) = 0;
      to_char = "$p steams briefly.";
    }
    break;
  default:
    break;
  }

  if (to_char == NULL)
    send_to_char(ch, "%s", CONFIG_NOEFFECT);
  else
    act(to_char, TRUE, ch, obj, 0, TO_CHAR);

  if (to_room != NULL)
    act(to_room, TRUE, ch, obj, 0, TO_ROOM);
  else if (to_char != NULL)
    act(to_char, TRUE, ch, obj, 0, TO_ROOM);
}

#define LOOP_LIMIT_MAGCREATE 1000
/* this function will hand spells that create objects */
void mag_creations(int level __attribute__((unused)), struct char_data *ch, struct char_data *vict,
                   struct obj_data *obj __attribute__((unused)), int spellnum,
                   int casttype __attribute__((unused)))
{
  struct obj_data *tobj = NULL, *portal = NULL;
  obj_vnum object_vnum = 0;
  const char *to_char = NULL, *to_room = NULL;
  bool obj_to_floor = FALSE;
  bool portal_process = FALSE;
  bool gate_process = FALSE;
  room_rnum gate_dest = NOWHERE;
  char buf[MEDIUM_STRING] = {'\0'};
  char arg[MAX_INPUT_LENGTH] = {'\0'};
  int loop_count = 0;

  if (ch == NULL)
    return;

  if (ARCANE_LEVEL(ch) > 0)
  {
    if (IS_GOOD(ch))
      level += weather_info.moons.solinari_lv;
    else if (IS_NEUTRAL(ch))
      level += weather_info.moons.lunitari_lv;
    else
      level += weather_info.moons.nuitari_lv;
  }

  switch (spellnum)
  {
  case SPELL_CONTINUAL_LIGHT:
    to_char = "You summon forth $p.";
    to_room = "$n summons forth $p.";
    object_vnum = 839;
    break;
  case SPELL_CREATE_FOOD:
    to_char = "You create $p.";
    to_room = "$n creates $p.";
    object_vnum = 10;
    break;
  case SPELL_CONTINUAL_FLAME:
    to_char = "You create $p.";
    to_room = "$n creates $p.";
    object_vnum = 839;
    break;
  case SPELL_FIRE_SEEDS:
    to_char = "You create $p.";
    to_room = "$n creates $p.";
    send_to_char(ch, "Drop <item name> to start grenade, it will explode in 3 seconds.\r\n");
    if (rand_number(0, 1))
      object_vnum = 9404;
    else
      object_vnum = 9405;
    break;
  case SPELL_GATE:
  case PSIONIC_PLANAR_TRAVEL:
    to_char = "\tnYou fold \tMtime\tn and \tDspace\tn, and create $p\tn.";
    to_room = "$n \tnfolds \tMtime\tn and \tDspace\tn, and creates $p\tn.";
    obj_to_floor = TRUE;
    object_vnum = 802;
    /* a little more work with gates */
    gate_process = TRUE;

    /* where is it going? */
    one_argument(cast_arg2, arg, sizeof(arg));

    if (!valid_mortal_tele_dest(ch, IN_ROOM(ch), TRUE))
    {
      send_to_char(ch, "A bright flash prevents your %s from working!",
                   spellnum == SPELL_GATE ? "spell" : "manifestation");
      return;
    }

    /* astral */
    if (is_abbrev(arg, "astral"))
    {
      if (ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(ch)), ZONE_ASTRAL_PLANE))
      {
        send_to_char(ch, "You are already on the astral plane!\r\n");
        return;
      }

      do
      {
        /* destination! */
        gate_dest = rand_number(0, top_of_world);
        loop_count++;

      } while (!ZONE_FLAGGED(GET_ROOM_ZONE(gate_dest), ZONE_ASTRAL_PLANE) ||
               !valid_mortal_tele_dest(ch, gate_dest, FALSE) || loop_count < LOOP_LIMIT_MAGCREATE);
    }

    /* ethereal */
    else if (is_abbrev(arg, "ethereal"))
    {
      if (ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(ch)), ZONE_ETH_PLANE))
      {
        send_to_char(ch, "You are already on the ethereal plane!\r\n");
        return;
      }

      do
      {
        /* destination! */
        gate_dest = rand_number(0, top_of_world);
        loop_count++;

      } while (!ZONE_FLAGGED(GET_ROOM_ZONE(gate_dest), ZONE_ETH_PLANE) ||
               !valid_mortal_tele_dest(ch, gate_dest, FALSE) || loop_count < LOOP_LIMIT_MAGCREATE);
    }

    /* elemental */
    else if (is_abbrev(arg, "elemental"))
    {
      if (ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(ch)), ZONE_ELEMENTAL))
      {
        send_to_char(ch, "You are already on the elemental plane!\r\n");
        return;
      }

      do
      {
        /* destination! */
        gate_dest = rand_number(0, top_of_world);
        loop_count++;

      } while (!ZONE_FLAGGED(GET_ROOM_ZONE(gate_dest), ZONE_ELEMENTAL) ||
               !valid_mortal_tele_dest(ch, gate_dest, FALSE) || loop_count < LOOP_LIMIT_MAGCREATE);
    }

    /* prime */
    else if (is_abbrev(arg, "prime"))
    {
      if (!ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(ch)), ZONE_ASTRAL_PLANE) &&
          !ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(ch)), ZONE_ETH_PLANE) &&
          !ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(ch)), ZONE_ELEMENTAL))
      {
        send_to_char(ch, "You need to be off the prime plane to gate to it!\r\n");
        return;
      }

      do
      {
        /* destination! */
        gate_dest = rand_number(0, top_of_world);
        loop_count++;

      } while ((ZONE_FLAGGED(GET_ROOM_ZONE(gate_dest), ZONE_ELEMENTAL) ||
                ZONE_FLAGGED(GET_ROOM_ZONE(gate_dest), ZONE_ETH_PLANE) ||
                ZONE_FLAGGED(GET_ROOM_ZONE(gate_dest), ZONE_ASTRAL_PLANE)) ||
               !valid_mortal_tele_dest(ch, gate_dest, FALSE) || loop_count < LOOP_LIMIT_MAGCREATE);
    }

    /* failed! */
    else
    {
      send_to_char(ch, "Not a valid target (astral, ethereal, elemental, prime)");
      return;
    }

    if (!valid_mortal_tele_dest(ch, gate_dest, FALSE))
    {
      send_to_char(ch, "Your %s is being blocked at the destination!\r\n",
                   spellnum == SPELL_GATE ? "magic" : "power");
      return;
    }

    break;
  case SPELL_GOODBERRY:
    to_char = "You create $p.";
    to_room = "$n creates $p.";
    object_vnum = 9400;
    break;
  case SPELL_HOLY_SWORD:
    to_char = "You summon $p.";
    to_room = "$n summons $p.";
    object_vnum = 810;
    break;
  case SPELL_UNHOLY_SWORD:
    to_char = "You summon $p.";
    to_room = "$n summons $p.";
    object_vnum = 897;
    break;
  case SPELL_MAGIC_STONE:
    to_char = "You create $p.";
    to_room = "$n creates $p.";
    object_vnum = 9401;
    break;
  case SPELL_PORTAL:

    if (vict == NULL)
    {
      send_to_char(ch, "Portal failed!  You have no target!\r\n");
      return;
    }

    if (IS_POWERFUL_BEING(vict))
    {
      send_to_char(ch, "Portal failed!  The target is a powerful being and easily dismises the "
                       "portal from the other side!\r\n");
      return;
    }

    if (IN_ROOM(ch) == NOWHERE)
    {
      send_to_char(ch, "Portal failed!  You are NOWHERE!  (report to imm bug magic8274)\r\n");
      return;
    }

    if (IN_ROOM(vict) == NOWHERE)
    {
      send_to_char(ch, "Portal failed!  The target seems to no longer be valid...\r\n");
      return;
    }

    if (AFF_FLAGGED(vict, AFF_NOTELEPORT))
    {
      send_to_char(ch, "The portal begins to open, then shuts suddenly!\r\n");
      return;
    }

    if (MOB_FLAGGED(vict, MOB_NOTELEPORT))
    {
      send_to_char(
          ch, "The portal while beginning to form, flashes brightly, then shuts suddenly!\r\n");
      return;
    }

    if (!valid_mortal_tele_dest(ch, IN_ROOM(ch), FALSE) ||
        !valid_mortal_tele_dest(ch, IN_ROOM(vict), FALSE))
    {
      send_to_char(ch, "Your portal is not working!  Must be this location or the target is "
                       "blocking the portal!\r\n");
      return;
    }

    /* no portaling on the outter planes */
    if (ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(ch)), ZONE_ELEMENTAL) ||
        ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(ch)), ZONE_ETH_PLANE) ||
        ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(ch)), ZONE_ASTRAL_PLANE))
    {
      send_to_char(ch, "This magic won't help you travel on this plane!\r\n");
      return;
    }

    /* no portaling off the prime plane to another */
    if (ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(vict)), ZONE_ELEMENTAL) ||
        ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(vict)), ZONE_ETH_PLANE) ||
        ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(vict)), ZONE_ASTRAL_PLANE))
    {
      send_to_char(ch, "Your target is beyond the reach of your magic!\r\n");
      return;
    }

    to_char = "\tnYou fold \tMtime\tn and \tDspace\tn, and create $p\tn.";
    to_room = "$n \tnfolds \tMtime\tn and \tDspace\tn, and creates $p\tn.";
    obj_to_floor = TRUE;
    object_vnum = 801;
    /* a little more work with portals */
    portal_process = TRUE;
    break;
  case SPELL_SPRING_OF_LIFE:
    to_char = "You create $p.";
    to_room = "$n creates $p.";
    obj_to_floor = TRUE;
    object_vnum = 805;
    break;
    /* these have been made manual spells */
    /*
      case SPELL_WALL_OF_FIRE:
        to_char = "You create $p.";
        to_room = "$n creates $p.";
        obj_to_floor = TRUE;
        object_vnum = 9402;
        break;
      case SPELL_WALL_OF_THORNS:
        to_char = "You create $p.";
        to_room = "$n creates $p.";
        obj_to_floor = TRUE;
        object_vnum = 9403;
        break;
       */
  default:
    send_to_char(ch, "Spell unimplemented, it would seem.\r\n");
    return;
  }

  if (!(tobj = read_object_reason(object_vnum, VIRTUAL, PERF_ENTITY_SPELL_SUMMON)))
  {
    send_to_char(
        ch,
        "I seem to have goofed.  Please let staff know these values:  spell %d, obj %" PRI_IDX
        "\r\n",
        spellnum, object_vnum);
    log("SYSERR: spell_creations, spell %d, obj %" PRI_IDX ": obj not found", spellnum,
        object_vnum);
    return;
  }

  /* a little more work for portal object */
  /* the obj (801) should already bet set right, but just in case */
  if (portal_process)
  {
    if (!(portal = read_object_reason(object_vnum, VIRTUAL, PERF_ENTITY_SPELL_SUMMON)))
    {
      send_to_char(
          ch,
          "I seem to have goofed.  Please let staff know these values:  spell %d, obj %" PRI_IDX
          "\r\n",
          spellnum, object_vnum);
      log("SYSERR: spell_creations, spell %d, obj %" PRI_IDX ": obj not found", spellnum,
          object_vnum);
      return;
    }

    /* make sure its a portal **/
    GET_OBJ_TYPE(tobj) = ITEM_PORTAL;
    GET_OBJ_TYPE(portal) = ITEM_PORTAL;
    /* set it to a tick duration */
    GET_OBJ_TIMER(tobj) = 2;
    GET_OBJ_TIMER(portal) = 2;
    point_update_object_sync(tobj);
    point_update_object_sync(portal);
    /* set it to a normal portal */
    tobj->obj_flags.value[0] = PORTAL_NORMAL;
    portal->obj_flags.value[0] = PORTAL_NORMAL;
    /* set destination to vict */
    tobj->obj_flags.value[1] = GET_ROOM_VNUM(IN_ROOM(vict));
    portal->obj_flags.value[1] = GET_ROOM_VNUM(IN_ROOM(ch));
    /* make sure it decays */
    if (!OBJ_FLAGGED(tobj, ITEM_DECAY))
      TOGGLE_BIT_AR(GET_OBJ_EXTRA(tobj), ITEM_DECAY);
    if (!OBJ_FLAGGED(portal, ITEM_DECAY))
      TOGGLE_BIT_AR(GET_OBJ_EXTRA(portal), ITEM_DECAY);

    /* make sure the portal is two-sided */
    obj_to_room(portal, IN_ROOM(vict));

    /* make sure the victim room sees the message */
    act("With a \tBflash\tn, $p appears in the room.", FALSE, vict, portal, 0, TO_CHAR);
    act("With a \tBflash\tn, $p appears in the room.", FALSE, vict, portal, 0, TO_ROOM);
  }
  else if (gate_process)
  {
    if (!(portal = read_object_reason(object_vnum, VIRTUAL, PERF_ENTITY_SPELL_SUMMON)))
    {
      send_to_char(ch, "I seem to have goofed.\r\n");
      log("SYSERR: spell_creations, spell %d, obj %" PRI_IDX ": obj not found", spellnum,
          object_vnum);
      return;
    }

    if (gate_dest == NOWHERE)
    {
      send_to_char(ch, "The spell failed!\r\n");
      return;
    }

    if (!valid_mortal_tele_dest(ch, gate_dest, TRUE))
    {
      send_to_char(ch, "The spell fails!\r\n");
      return;
    }

    /* make sure its a portal **/
    GET_OBJ_TYPE(tobj) = ITEM_PORTAL;
    GET_OBJ_TYPE(portal) = ITEM_PORTAL;
    /* set it to a tick duration */
    GET_OBJ_TIMER(tobj) = 2;
    GET_OBJ_TIMER(portal) = 2;
    point_update_object_sync(tobj);
    point_update_object_sync(portal);
    /* set it to a normal portal */
    tobj->obj_flags.value[0] = PORTAL_NORMAL;
    portal->obj_flags.value[0] = PORTAL_NORMAL;
    /* set destination to plane */
    tobj->obj_flags.value[1] = GET_ROOM_VNUM(gate_dest);
    portal->obj_flags.value[1] = GET_ROOM_VNUM(IN_ROOM(ch));
    /* make sure it decays */
    if (!OBJ_FLAGGED(tobj, ITEM_DECAY))
      TOGGLE_BIT_AR(GET_OBJ_EXTRA(tobj), ITEM_DECAY);
    if (!OBJ_FLAGGED(portal, ITEM_DECAY))
      TOGGLE_BIT_AR(GET_OBJ_EXTRA(portal), ITEM_DECAY);

    /* make sure the portal is two-sided */
    obj_to_room(portal, gate_dest);

    /* make sure the victim room sees the message */
    act("With a \tBflash\tn, $p appears in the room.", FALSE, vict, portal, 0, TO_CHAR);
    act("With a \tBflash\tn, $p appears in the room.", FALSE, vict, portal, 0, TO_ROOM);
  }
  else
  {
    /* a little convenient idea, item should match char size */
    GET_OBJ_SIZE(tobj) = GET_SIZE(ch);
    if (spellnum == SPELL_HOLY_SWORD)
    {
      send_to_char(ch, "You can change your holy weapon type with the 'holyweapon' command. The "
                       "default type is long sword.\r\n");
      snprintf(buf, sizeof(buf), "holy avenger gloriously shining %s",
               weapon_list[GET_HOLY_WEAPON_TYPE(ch)].name);
      tobj->name = strdup(buf);
      snprintf(buf, sizeof(buf),
               "A gloriously shining %s hovers above the ground, pointed skyward.",
               weapon_list[GET_HOLY_WEAPON_TYPE(ch)].name);
      tobj->description = strdup(buf);
      GET_OBJ_VAL(tobj, 0) = GET_HOLY_WEAPON_TYPE(ch);
      GET_OBJ_VAL(tobj, 1) = (int)weapon_list[GET_HOLY_WEAPON_TYPE(ch)].numDice;
      GET_OBJ_VAL(tobj, 2) = weapon_list[GET_HOLY_WEAPON_TYPE(ch)].diceSize;
      GET_OBJ_SIZE(tobj) = (int)weapon_list[GET_HOLY_WEAPON_TYPE(ch)].size;
    }
    if (spellnum == SPELL_UNHOLY_SWORD)
    {
      send_to_char(ch, "You can change your unholy weapon type with the 'unholyweapon' command. "
                       "The default type is long sword.\r\n");
      snprintf(buf, sizeof(buf), "unholy avenger red shadow %s",
               weapon_list[GET_HOLY_WEAPON_TYPE(ch)].name);
      tobj->name = strdup(buf);
      snprintf(buf, sizeof(buf), "A baleful-looking %s hovers above the ground, pointed skyward.",
               weapon_list[GET_HOLY_WEAPON_TYPE(ch)].name);
      tobj->description = strdup(buf);
      GET_OBJ_VAL(tobj, 0) = GET_HOLY_WEAPON_TYPE(ch);
      GET_OBJ_VAL(tobj, 1) = (int)weapon_list[GET_HOLY_WEAPON_TYPE(ch)].numDice;
      GET_OBJ_VAL(tobj, 2) = weapon_list[GET_HOLY_WEAPON_TYPE(ch)].diceSize;
      GET_OBJ_SIZE(tobj) = (int)weapon_list[GET_HOLY_WEAPON_TYPE(ch)].size;
    }
  }

  if (obj_to_floor)
    obj_to_room(tobj, IN_ROOM(ch));
  else
    obj_to_char(tobj, ch);
  act(to_char, FALSE, ch, tobj, 0, TO_CHAR);
  act(to_room, FALSE, ch, tobj, 0, TO_ROOM);
  load_otrigger(tobj);
}
#undef LOOP_LIMIT_MAGCREATE

/* so this function is becoming a beast, we have to support both
   room-affections AND room-events now */
void mag_room(int level, struct char_data *ch, struct obj_data *obj __attribute__((unused)),
              int spellnum, int casttype __attribute__((unused)))
{
  long aff = -1;  /* what affection, -1 means it must be an event */
  int rounds = 0; /* how many rounds this spell lasts (duration) */
  const char *to_char = NULL;
  const char *to_room = NULL;
  char buf[MAX_INPUT_LENGTH] = {'\0'};
  struct raff_node *raff = NULL;
  room_rnum rnum = NOWHERE;
  bool failure = FALSE;
  event_id IdNum = eNULL; /* eNULL means it must be an affection */

  if (ch == NULL)
    return;

  rnum = IN_ROOM(ch);

  if (ROOM_FLAGGED(rnum, ROOM_NOMAGIC))
    failure = TRUE;

  level = MAX(MIN(level, LVL_IMPL), 1);

  switch (spellnum)
  {
    /*******  ROOM EVENTS     ************/
  case SPELL_I_DARKNESS:
    IdNum = eDARKNESS;
    if (ROOM_FLAGGED(rnum, ROOM_DARK))
      failure = TRUE;

    rounds = 10;
    SET_BIT_AR(ROOM_FLAGS(rnum), ROOM_DARK);

    to_char = "You cast a shroud of darkness upon the area.";
    to_room = "$n casts a shroud of darkness upon this area.";
    break;
    /*******  END ROOM EVENTS ************/

    /*******  ROOM AFFECTIONS ************/
  case SPELL_ACID_FOG: // conjuration
    to_char = "You create a thick bank of acid fog!";
    to_room = "$n creates a thick bank of acid fog!";
    aff = RAFF_ACID_FOG;
    rounds = MAX(4, MAGIC_LEVEL(ch));
    break;

  case SPELL_AIRY_WATER:
    if (SECT(rnum) != SECT_UNDERWATER)
    {
      send_to_char(ch, "Airy water can only be formed underwater.\r\n");
      return;
    }
    if (ROOM_AFFECTED(rnum, RAFF_AIRY_WATER))
    {
      send_to_char(ch, "The water here is already filled with breathable air.\r\n");
      return;
    }
    to_char = "You fill the surrounding water with a sphere of breathable air.";
    to_room = "$n fills the surrounding water with a sphere of breathable air.";
    aff = RAFF_AIRY_WATER;
    rounds = MAX(4, level);
    break;

  case ABILITY_KAPAK_DRACONIAN_DEATH_THROES: // conjuration
    to_char = "You dissolve into a pool of acid!";
    to_room = "$n dissolves into a pool of acid!";
    aff = RAFF_KAPAK_ACID;
    rounds = dice(2, 4);
    break;

  case SPELL_ANTI_MAGIC_FIELD: // illusion
    to_char = "You create an anti-magic field!";
    to_room = "$n creates an anti-magic field!";
    aff = RAFF_ANTI_MAGIC;
    rounds = 15;
    break;

  case SPELL_BILLOWING_CLOUD: // conjuration
    to_char = "Clouds of billowing thickness fill the area.";
    to_room = "$n creates clouds of billowing thickness that fill the area.";
    aff = RAFF_BILLOWING;
    rounds = 15;
    break;

  case SPELL_BLADE_BARRIER: // divine spell
    to_char = "You create a barrier of spinning blades!";
    to_room = "$n creates a barrier of spinning blades!";
    aff = RAFF_BLADE_BARRIER;
    rounds = MAX(4, DIVINE_LEVEL(ch));
    break;

  case PSIONIC_UPHEAVAL:
    to_char = "Your psionic upheaval makes the ground jagged and uneven.";
    to_room = "$n causes the ground to become jagged and uneven!";
    aff = RAFF_DIFFICULT_TERRAIN;
    rounds = GET_PSIONIC_LEVEL(ch);
    break;

  case SPELL_ROCK_TO_MUD:
    if (ROOM_AFFECTED(rnum, RAFF_DIFFICULT_TERRAIN))
    {
      send_to_char(ch, "The ground here is already treacherously soft.\r\n");
      return;
    }
    to_char = "You soften the ground into clinging mud.";
    to_room = "$n softens the ground into clinging mud.";
    aff = RAFF_DIFFICULT_TERRAIN;
    rounds = MAX(4, level);
    break;

  case SPELL_OBSCURING_MIST: // conjuration
    /* so right now this spell is simply 20% concealment to everyone in room, needs
     * I also think it needs some other affects
     * also, gust of wind, fireball, flamestrike, etc. will disperse the mist when cast,
     * or even a strong wind in the weather...
     */
    if (SECT(ch->in_room) == SECT_UNDERWATER)
    {
      send_to_char(ch, "The obscuring mist quickly disappears under the water.\r\n");
      return;
    }
    aff = RAFF_OBSCURING_MIST;
    rounds = MAX(4, DIVINE_LEVEL(ch));
    to_char = "You create an obscuring mist that fills the room!";
    to_room = "An obscuring mist suddenly fills the room from $n!";
    break;

  case WARLOCK_DARKNESS:
  case SPELL_DARKNESS: // divination
    to_char = "You create a blanket of pitch black.";
    to_room = "$n creates a blanket of pitch black.";
    aff = RAFF_DARKNESS;
    rounds = 15;
    break;

  case SPELL_SUN_SHADOW:
    if (SECT(rnum) == SECT_UNDERWATER || ROOM_AFFECTED(rnum, RAFF_DARKNESS))
    {
      send_to_char(ch, "There is no unshadowed sun here to conceal.\r\n");
      return;
    }
    to_char = "You raise a dark veil that blots out the sun.";
    to_room = "$n raises a dark veil that blots out the sun.";
    aff = RAFF_DARKNESS;
    rounds = MAX(5, level);
    break;

  case SPELL_SACRED_SPACE: // divination
    to_char = "You create an aura of sacredness in this room.";
    to_room = "$n creates an aura of sacredness in this room.";
    aff = RAFF_SACRED_SPACE;
    rounds = 50;
    break;

  case SPELL_DAYLIGHT: // illusion
  case SPELL_SUNBEAM:  // evocation[light]
  case SPELL_SUNBURST: // divination
    to_char = "You create a blanket of artificial daylight.";
    to_room = "$n creates a blanket of artificial daylight.";
    aff = RAFF_LIGHT;
    rounds = 15;
    break;

  case SPELL_HALLOW: // evocation
    to_char = "A holy aura fills the area.";
    to_room = "A holy aura fills the area as $n finishes $s spell.";
    aff = RAFF_HOLY;
    rounds = 1000;
    break;

  case SPELL_SPIKE_GROWTH: // transmutation
    if (!IN_NATURE(ch))
    {
      send_to_char(ch, "Your spikes are not effective in this terrain.\r\n");
      return;
    }
    to_char = "Large spikes suddenly protrude from the ground.";
    to_room = "Large spikes suddenly protrude from the ground.";
    aff = RAFF_SPIKE_GROWTH;
    rounds = MAX(4, DIVINE_LEVEL(ch));
    break;

  case SPELL_SPIKE_STONES: // transmutation
    if (!IN_NATURE(ch))
    {
      send_to_char(ch, "Your spike stones are not effective in this terrain.\r\n");
      return;
    }
    to_char = "Large stone spikes suddenly protrude from the ground.";
    to_room = "Large stone spikes suddenly protrude from the ground.";
    aff = RAFF_SPIKE_STONES;
    rounds = MAX(4, DIVINE_LEVEL(ch));
    break;

  case SPELL_STINKING_CLOUD: // conjuration
    to_char = "Clouds of billowing stinking fumes fill the area.";
    to_room = "$n creates clouds of billowing stinking fumes that fill the area.";
    aff = RAFF_STINK;
    rounds = 12;
    break;

  case SPELL_EARTH_FOG:
    if (SECT(rnum) == SECT_UNDERWATER || ROOM_AFFECTED(rnum, RAFF_FOG))
    {
      send_to_char(ch, "No more earthen fog can gather here.\r\n");
      return;
    }
    to_char = "You call up a dense cloud of dust and earthen fog.";
    to_room = "$n calls up a dense cloud of dust and earthen fog.";
    aff = RAFF_FOG;
    rounds = MAX(4, level / 2);
    break;

  case SPELL_FIRE_FOG:
    if (SECT(rnum) == SECT_UNDERWATER || ROOM_AFFECTED(rnum, RAFF_LIGHT))
    {
      send_to_char(ch, "No more fiery radiance can gather here.\r\n");
      return;
    }
    to_char = "You surround the area with a luminous sphere of fiery fog.";
    to_room = "$n surrounds the area with a luminous sphere of fiery fog.";
    aff = RAFF_LIGHT;
    rounds = MAX(4, level / 2);
    break;

  case SPELL_UNHALLOW: // evocation
    to_char = "An unholy aura fills the area.";
    to_room = "An unholy aura fills the area as $n finishes $s spell.";
    aff = RAFF_UNHOLY;
    rounds = 1000;
    break;

  case SPELL_WALL_OF_FOG: // illusion
    to_char = "You create a fog out of nowhere.";
    to_room = "$n creates a fog out of nowhere.";
    aff = RAFF_FOG;
    rounds = 8 + CASTER_LEVEL(ch);
    break;

    /*******  END ROOM AFFECTIONS ***********/

  default:
    snprintf(buf, sizeof(buf), "SYSERR: unknown spellnum %d passed to mag_room", spellnum);
    log("%s", buf);
    break;
  }

  /* no event data or room-affection */
  if (IdNum == eNULL && aff == -1)
  {
    send_to_char(ch, "Your spell is inert!\r\n");
    return;
  }

  /* failed for whatever reason! */
  if (failure)
  {
    send_to_char(ch, "You failed!\r\n");
    return;
  }

  /* first check if this is a room event */
  if (IdNum != eNULL)
  {
    /* note, as of now we are setting the room flag in the switch() above */
    NEW_EVENT(IdNum, &world[rnum].number, NULL, (long)rounds * (long)PULSE_VIOLENCE);
  } /* ok, must be a room affection */
  else if (aff != -1)
  {
    /* create, initialize, and link a room-affection node */
    CREATE(raff, struct raff_node, 1);
    raff->room = rnum;
    raff->timer = rounds;
    raff->affection = aff;
    raff->ch = ch;
    raff->spell = spellnum;
    if (!tactical_room_hazard_prepare_source(raff, level))
    {
      free(raff);
      send_to_char(ch, "Your spell cannot establish a stable effect here.\r\n");
      return;
    }
    raff->next = raff_list;
    raff_list = raff;
    affected_room_owner_add(raff);

    /* set the affection */
    SET_BIT(ROOM_AFFECTIONS(raff->room), aff);
  }
  else
  {
    /* should not get here */
    send_to_char(ch, "Your spell is completely inert!\r\n");
    return;
  }

  /* OK send message now */
  if (to_char == NULL)
    send_to_char(ch, "%s", CONFIG_NOEFFECT);
  else
    act(to_char, TRUE, ch, 0, 0, TO_CHAR);

  if (to_room != NULL)
    act(to_room, TRUE, ch, 0, 0, TO_ROOM);
  else if (to_char != NULL)
    act(to_char, TRUE, ch, 0, 0, TO_ROOM);
  if (raff != NULL)
    tactical_room_hazard_source_created(raff);
}

bool is_spell_mind_affecting(int snum)
{
  switch (snum)
  {
  case PSIONIC_MIND_THRUST:
  case PSIONIC_IMPALE_MIND:
  case PSIONIC_DEADLY_FEAR:
  case PSIONIC_PSYCHIC_CRUSH:
  case PSIONIC_ULTRABLAST:
  case PSIONIC_PSYCHOSIS:
  case PSIONIC_RECALL_DEATH:
  case PSIONIC_DEMORALIZE:
  case PSIONIC_DEATH_URGE:
  case PSIONIC_INCITE_PASSION:
  case PSIONIC_MOMENT_OF_TERROR:
  case PSIONIC_ASSIMILATE:
  case PSIONIC_BRUTALIZE_WOUNDS:
  case WARLOCK_FRIGHTFUL_BLAST:
  case WARLOCK_BEWITCHING_BLAST:
  case WARLOCK_NOXIOUS_BLAST:
  case WARLOCK_BINDING_BLAST:
  case WARLOCK_TENACIOUS_PLAGUE:
  case SPELL_POWER_WORD_SILENCE:
  case SPELL_DOOM:
  case SPELL_DAZE_MONSTER:
  case SPELL_FEEBLEMIND:
  case SPELL_CONFUSION:
  case SPELL_HIDEOUS_LAUGHTER:
  case SPELL_MIND_FOG:
  case SPELL_NIGHTMARE:
  case SPELL_POWER_WORD_BLIND:
  case SPELL_POWER_WORD_STUN:
  case SPELL_RAINBOW_PATTERN:
  case SPELL_SCARE:
  case SPELL_FEAR:
  case SPELL_TOUCH_OF_IDIOCY:
  case SPELL_TRUE_STRIKE:
  case SPELL_WAIL_OF_THE_BANSHEE:
  case AFFECT_AURA_OF_TERROR:
    return true;
  default:
    break;
  }
  return false;
}

bool can_spell_be_empowered(int spellnum)
{
  switch (spellnum)
  {
  case SPELL_ARMOR:
  case SPELL_BLESS:
  case SPELL_BLINDNESS:
  case SPELL_BURNING_HANDS:
  case SPELL_CALL_LIGHTNING:
  case SPELL_CHILL_TOUCH:
  case SPELL_COLOR_SPRAY:
  case SPELL_CURE_CRITIC:
  case SPELL_CURE_LIGHT:
  case SPELL_CURSE:
  case SPELL_DISPEL_EVIL:
  case SPELL_EARTHQUAKE:
  case SPELL_ENERGY_DRAIN:
  case SPELL_FIREBALL:
  case SPELL_HARM:
  case SPELL_HEAL:
  case SPELL_LIGHTNING_BOLT:
  case SPELL_MAGIC_MISSILE:
  case SPELL_POISON:
  case SPELL_SHOCKING_GRASP:
  case SPELL_STRENGTH:
  case SPELL_DISPEL_GOOD:
  case SPELL_GROUP_HEAL:
  case SPELL_BLUR:
  case SPELL_ENDURANCE:
  case SPELL_GREATER_RUIN:
  case SPELL_HELLBALL:
  case SPELL_CAUSE_LIGHT_WOUNDS:
  case SPELL_CAUSE_MODERATE_WOUNDS:
  case SPELL_CAUSE_SERIOUS_WOUNDS:
  case SPELL_CAUSE_CRITICAL_WOUNDS:
  case SPELL_FLAME_STRIKE:
  case SPELL_DESTRUCTION:
  case SPELL_ICE_STORM:
  case SPELL_SPLINTER_STORM:
  case SPELL_SHOCKWAVE:
  case SPELL_BALL_OF_LIGHTNING:
  case SPELL_MISSILE_STORM:
  case SPELL_CHAIN_LIGHTNING:
  case SPELL_METEOR_SWARM:
  case SPELL_HORIZIKAULS_BOOM:
  case SPELL_ICE_DAGGER:
  case SPELL_IRON_GUTS:
  case SPELL_MAGE_ARMOR:
  case SPELL_NEGATIVE_ENERGY_RAY:
  case SPELL_RAY_OF_ENFEEBLEMENT:
  case SPELL_SHELGARNS_BLADE:
  case SPELL_SHIELD:
  case SPELL_TRUE_STRIKE:
  case SPELL_ACID_ARROW:
  case SPELL_HIDEOUS_LAUGHTER:
  case SPELL_TOUCH_OF_IDIOCY:
  case SPELL_CONTINUAL_FLAME:
  case SPELL_SCORCHING_RAY:
  case SPELL_FALSE_LIFE:
  case SPELL_GRACE:
  case SPELL_RESIST_ENERGY:
  case SPELL_ENERGY_SPHERE:
  case SPELL_HEROISM:
  case SPELL_VAMPIRIC_TOUCH:
  case SPELL_HASTE:
  case SPELL_SLOW:
  case SPELL_CUNNING:
  case SPELL_WISDOM:
  case SPELL_CHARISMA:
  case SPELL_ACID_SPLASH:
  case SPELL_RAY_OF_FROST:
  case SPELL_FIRE_BOLT:
  case SPELL_JOLT:
  case SPELL_DISRUPT_UNDEAD:
  case SPELL_RAINBOW_PATTERN:
  case SPELL_ENLARGE_PERSON:
  case SPELL_SHRINK_PERSON:
  case SPELL_INTERPOSING_HAND:
  case SPELL_CLOUDKILL:
  case SPELL_SYMBOL_OF_PAIN:
  case SPELL_NIGHTMARE:
  case SPELL_MIND_FOG:
  case SPELL_CONE_OF_COLD:
  case SPELL_DEATHCLOUD:
  case SPELL_FREEZING_SPHERE:
  case SPELL_ACID_FOG:
  case SPELL_TRANSFORMATION:
  case SPELL_EYEBITE:
  case SPELL_GREATER_HEROISM:
  case SPELL_GRASPING_HAND:
  case SPELL_WAVES_OF_EXHAUSTION:
  case SPELL_PRISMATIC_SPRAY:
  case SPELL_THUNDERCLAP:
  case SPELL_SPELL_MANTLE:
  case SPELL_MASS_WISDOM:
  case SPELL_MASS_CHARISMA:
  case SPELL_CLENCHED_FIST:
  case SPELL_INCENDIARY_CLOUD:
  case SPELL_HORRID_WILTING:
  case SPELL_IRRESISTIBLE_DANCE:
  case SPELL_SCINT_PATTERN:
  case SPELL_SUNBURST:
  case SPELL_MASS_CUNNING:
  case SPELL_BLADE_OF_DISASTER:
  case SPELL_WAIL_OF_THE_BANSHEE:
  case SPELL_POWER_WORD_KILL:
  case SPELL_ENFEEBLEMENT:
  case SPELL_WEIRD:
  case SPELL_SHADOW_SHIELD:
  case SPELL_PRISMATIC_SPHERE:
  case SPELL_IMPLODE:
  case SPELL_GREATER_SPELL_MANTLE:
  case SPELL_MASS_ENHANCE:
  case SPELL_ACID:
  case SPELL_INCENDIARY:
  case SPELL_CURE_MODERATE:
  case SPELL_CURE_SERIOUS:
  case SPELL_MASS_CURE_LIGHT:
  case SPELL_AID:
  case SPELL_BRAVERY:
  case SPELL_MASS_CURE_MODERATE:
  case SPELL_REGENERATION:
  case SPELL_STRENGTHEN_BONE:
  case SPELL_MASS_CURE_SERIOUS:
  case SPELL_PRAYER:
  case SPELL_WORD_OF_FAITH:
  case SPELL_STORM_OF_VENGEANCE:
  case SPELL_MASS_CURE_CRIT:
  case SPELL_FAERIE_FIRE:
  case SPELL_JUMP:
  case SPELL_MAGIC_FANG:
  case SPELL_PRODUCE_FLAME:
  case SPELL_BARKSKIN:
  case SPELL_FLAMING_SPHERE:
  case SPELL_CALL_LIGHTNING_STORM:
  case SPELL_SUMMON_SWARM:
  case SPELL_CONTAGION:
  case SPELL_GREATER_MAGIC_FANG:
  case SPELL_SPIKE_GROWTH:
  case SPELL_BLIGHT:
  case SPELL_SPIKE_STONES:
  case SPELL_INSECT_PLAGUE:
  case SPELL_UNHALLOW:
  case SPELL_CONFUSION:
  case SPELL_MASS_ENDURANCE:
  case SPELL_MASS_STRENGTH:
  case SPELL_MASS_GRACE:
  case SPELL_SPELL_RESISTANCE:
  case SPELL_CREEPING_DOOM:
  case SPELL_FIRE_STORM:
  case SPELL_SUNBEAM:
  case SPELL_FINGER_OF_DEATH:
  case SPELL_BLADE_BARRIER:
  case SPELL_BATTLETIDE:
  case SPELL_DOOM:
  case SPELL_VIGORIZE_LIGHT:
  case SPELL_VIGORIZE_SERIOUS:
  case SPELL_VIGORIZE_CRITICAL:
  case SPELL_ELEMENTAL_RESISTANCE:
  case SPELL_MASS_FALSE_LIFE:
  case SPELL_CIRCLE_OF_DEATH:
  case SPELL_UNDEATH_TO_DEATH:
  case SPELL_LESSER_MISSILE_STORM:
  case SPELL_DIVINE_FAVOR:
  case SPELL_HEAL_MOUNT:
  case SPELL_RESISTANCE:
  case SPELL_HEDGING_WEAPONS:
  case SPELL_HONEYED_TONGUE:
  case SPELL_TACTICAL_ACUMEN:
  case SPELL_EFFORTLESS_ARMOR:
  case SPELL_FIRE_OF_ENTANGLEMENT:
  case SPELL_LITANY_OF_DEFENSE:
  case SPELL_LITANY_OF_RIGHTEOUSNESS:
  case SPELL_RIGHTEOUS_VIGOR:
  case SPELL_BLINDING_RAY:
  case SPELL_HOLY_JAVELIN:
  case SPELL_GREATER_MAGIC_WEAPON:
  case SPELL_MAGIC_VESTMENT:
  case SPELL_PROTECTION_FROM_ENERGY:
  case SPELL_COMMUNAL_PROTECTION_FROM_ENERGY:
  case SPELL_SEARING_LIGHT:
  case SPELL_DIVINE_POWER:
  case SPELL_RESTORATION:
  case SPELL_MOONBEAM:
  case SPELL_HELLISH_REBUKE:
  case SPELL_ANT_HAUL:
  case SPELL_MASS_ANT_HAUL:
  case SPELL_CORROSIVE_TOUCH:
  case SPELL_PLANAR_HEALING:
  case SPELL_CUSHIONING_BANDS:
  case SPELL_GIRD_ALLIES:
  case SPELL_GLITTERDUST:
  case SPELL_SPIDER_CLIMB:
  case SPELL_AQUEOUS_ORB:
  case SPELL_HUMAN_POTENTIAL:
  case SPELL_MASS_HUMAN_POTENTIAL:
  case SPELL_BLACK_TENTACLES:
  case SPELL_GREATER_BLACK_TENTACLES:
  case SPELL_MASS_ENLARGE_PERSON:
  case SPELL_MASS_REDUCE_PERSON:
  case SPELL_RAGE:
  case SPELL_COMMUNAL_RESIST_ENERGY:
  case SPELL_SIPHON_MIGHT:
  case SPELL_COMMUNAL_SPIDER_CLIMB:
  case SPELL_CAUSTIC_BLOOD:
  case SPELL_GREATER_PLANAR_HEALING:
  case SPELL_HOSTILE_JUXTAPOSITION:
  case SPELL_GREATER_HOSTILE_JUXTAPOSITION:
  case SPELL_BANISHING_BLADE:
  case SPELL_GRAND_DESTINY:
  case SPELL_TOUCH_OF_FATIGUE:
  case SPELL_LESSER_REJUVENATE_EIDOLON:
  case SPELL_REJUVENATE_EIDOLON:
  case SPELL_GREATER_REJUVENATE_EIDOLON:
  case SPELL_LESSER_EVOLUTION_SURGE:
  case SPELL_EVOLUTION_SURGE:
  case SPELL_GREATER_EVOLUTION_SURGE:
  case SPELL_LESSER_RESTORE_EIDOLON:
  case SPELL_RESTORE_EIDOLON:
  case SPELL_PURIFIED_CALLING:
  case SPELL_HOLY_AURA:
  case SPELL_FLAME_ARROW:
    return true;
  default:
    break;
  }
  return false;
}

// returns true if spell can be affected by extend spell metamagic
bool can_spell_be_extended(int spellnum)
{
  if (spellnum < 0 || spellnum >= NUM_SPELLS)
    return false;

  if (IS_SET(spell_info[spellnum].routines, MAG_AFFECTS))
  {
    if (spell_info[spellnum].violent == FALSE)
      return true;

    switch (spellnum)
    {
    // stunning spells
    case SPELL_COLOR_SPRAY:
    case SPELL_DAZE_MONSTER:
    case SPELL_POWER_WORD_STUN:
    case SPELL_PRISMATIC_SPRAY:
    case SPELL_RAINBOW_PATTERN:
    case SPELL_THUNDERCLAP:
    case SPELL_WEIRD:
    // paralyzed
    case SPELL_HALT_UNDEAD:
    case SPELL_HIDEOUS_LAUGHTER:
    case SPELL_HOLD_ANIMAL:
    case SPELL_HOLD_PERSON:
    case SPELL_HOLD_MONSTER:
    case SPELL_IRRESISTIBLE_DANCE:
    case SPELL_MASS_HOLD_PERSON:
    case SPELL_TIMESTOP:
      return false;
    default:
      return true;
    }
  }
  return false;
}
