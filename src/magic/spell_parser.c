/**************************************************************************
 *  File: spell_parser.c                               Part of LuminariMUD *
 *  Usage: Top-level magic routines; outside points of entry to magic sys. *
 *                                                                         *
 *  All rights reserved.  See license for complete information.            *
 **************************************************************************/

#define __SPELL_PARSER_C__

#include "conf.h"
#include "events/active_world.h"
#include "core/sysdep.h"
#include "core/structs.h"
#include "core/utils.h"
#include "core/interpreter.h"
#include "spells.h"
#include "config/pet_vnums.h"
#include "core/handler.h"
#include "core/comm.h"
#include "core/db.h"
#include "dgscript/dg_scripts.h"
#include "combat/fight.h" /* for hit() */
#include "combat/combat_state.h"
#include "core/constants.h"
#include "events/mud_event.h"
#include "character/class.h"
#include "character/abilities.h"
#include "character/feats.h"
#include "events/actions.h"
#include "combat/assign_wpn_armor.h"
#include "domains_schools.h"
#include "casting_visuals.h"
#include "combat/grapple.h"
#include "spell_prep.h"
#include "craft/alchemy.h"
#include "quest/missions.h"
#include "psionics.h"
#include "act/act.h"
#include "character/evolutions.h"
#include "core/mudlim.h"
#include "character/rewards.h"
#include "metamagic_science.h"
#include "mob/mob_spellslots.h"
#include "mob/mob_known_spells.h"
#include "character/perks.h"
#include "character/bardic_performance.h"

#include "events/activity_manager.h"
#include "events/domain_event_types.h"
#include "events/domain_event_world.h"
#include "events/domain_object_transfer.h"

#define SINFO spell_info[spellnum]

/* Global Variables definitions, used elsewhere */
struct spell_info_type spell_info[TOP_SKILL_DEFINE + 1];
struct spell_info_type skill_info[TOP_SKILL_DEFINE + 1];
char cast_arg2[MAX_INPUT_LENGTH] = {'\0'};
char cast_arg3[MAX_INPUT_LENGTH] = {'\0'};
const char *unused_spellname = "!UNUSED!";  /* So we can get &unused_spellname */
char unused_wearoff[] = "!UNUSED WEAROFF!"; /* Compared by address, never freed. */

/* Local (File Scope) Function Prototypes */
static void say_spell(struct char_data *ch, int spellnum, struct char_data *tch,
                      struct obj_data *tobj, bool start);
static int at_will_casting_class(struct char_data *ch, int spellnum);
static int necromancer_summon_caster_level(struct char_data *ch, int spellnum);
static bool should_extract_prepared_spell(struct char_data *ch, int spellnum);
void spello(int spl, const char *name, int max_psp, int min_psp, int psp_change, int minpos,
            int targets, int violent, int routines, const char *wearoff, int time, int memtime,
            int school, bool quest);

void spellabilo(int spl, const char *name, int max_psp, int min_psp, int psp_change, int minpos,
                int targets, int violent, int routines, const char *wearoff, int time, int memtime,
                int school, int effective_level, bool quest);
// static void skillo_full(int spl, const char *name, int max_psp, int min_psp,
//                         int psp_change, int minpos, int targets, int violent, int routines,
//                         const char *wearoff, int time, int memtime, int school, bool quest);
// static int mag_pspcost(struct char_data *ch, int spellnum);

/* Local (File Scope) Variables */
struct syllable
{
  const char *org;
  const char *news;
};

/* Tracks a single-cast Perfect Fabricator activation across do_gen_cast -> cast_spell */
static bool perfect_fabricator_flag = FALSE;
static struct syllable syls[] = {
    {" ", " "},      {"ar", "abra"},   {"ate", "i"},         {"cau", "kada"},   {"blind", "nose"},
    {"bur", "mosa"}, {"cu", "judi"},   {"de", "oculo"},      {"dis", "mar"},    {"ect", "kamina"},
    {"en", "uns"},   {"gro", "cra"},   {"light", "dies"},    {"lo", "hi"},      {"magi", "kari"},
    {"mon", "bar"},  {"mor", "zak"},   {"move", "sido"},     {"ness", "lacri"}, {"ning", "illa"},
    {"per", "duda"}, {"ra", "gru"},    {"re", "candus"},     {"son", "sabru"},  {"tect", "infra"},
    {"tri", "cula"}, {"ven", "nofo"},  {"word of", "inset"}, {"a", "i"},        {"b", "v"},
    {"c", "q"},      {"d", "m"},       {"e", "o"},           {"f", "y"},        {"g", "t"},
    {"h", "p"},      {"i", "u"},       {"j", "y"},           {"k", "t"},        {"l", "r"},
    {"m", "w"},      {"n", "b"},       {"o", "a"},           {"p", "s"},        {"q", "d"},
    {"r", "f"},      {"s", "g"},       {"t", "h"},           {"u", "e"},        {"v", "z"},
    {"w", "x"},      {"x", "n"},       {"y", "l"},           {"z", "k"},        {"", ""},
    {"1", "echad"},  {"2", "shtayim"}, {"3", "shelosh"},     {"4", "arba"},     {"5", "chamesh"},
    {"6", "sheish"}, {"7", "shevah"},  {"8", "shmoneh"},     {"9", "teisha"},   {"0", "efes"}};

static int at_will_casting_class(struct char_data *ch, int spellnum)
{
  int casting_class;

  if (isPaleMasterMagic(ch, spellnum))
  {
    /* Some eligible progression classes do not list these at-will spells. Use
     * canonical spell metadata while scaling from the selected class below. */
    return NECROMANCER_CAST_TYPE(ch) == CASTING_TYPE_DIVINE ? CLASS_CLERIC : CLASS_WIZARD;
  }

  if (isWarlockMagic(ch, spellnum))
    return CLASS_WARLOCK;

  casting_class = find_cantrip_class(ch, spellnum);
  return casting_class == CLASS_UNDEFINED ? CLASS_WIZARD : casting_class;
}

static int necromancer_summon_caster_level(struct char_data *ch, int spellnum)
{
  if (ch == NULL || !isPaleMasterMagic(ch, spellnum))
    return 0;

  return get_necromancer_progression_level(ch);
}

static bool should_extract_prepared_spell(struct char_data *ch, int spellnum)
{
  return !canCastAtWill(ch, spellnum);
}

#ifdef LUMINARI_CUTEST
int test_at_will_casting_class(struct char_data *ch, int spellnum)
{
  return at_will_casting_class(ch, spellnum);
}

int test_necromancer_summon_caster_level(struct char_data *ch, int spellnum)
{
  return necromancer_summon_caster_level(ch, spellnum);
}

bool test_should_extract_prepared_spell(struct char_data *ch, int spellnum)
{
  return should_extract_prepared_spell(ch, spellnum);
}
#endif

/* may use this for mobs to control their casting
static int mag_pspcost(struct char_data *ch, int spellnum)
{

  return (MAX(SINFO.psp_max - (SINFO.psp_change *
              (GET_LEVEL(ch) - SINFO.min_level[(int) GET_CLASS(ch)])),
          SINFO.psp_min) / 2);
}
 */

/* makes a concentration check for casting, returns TRUE if passed, otherwise
   FALSE = failure and spell should be aborted */
static bool concentration_check(struct char_data *ch, int spellnum, int damage)
{
  /* concentration check */
  int spell_level = spell_info[spellnum].min_level[CASTING_CLASS(ch)];
  int concentration_dc = 0;

  if (IS_NPC(ch))
  {
    spell_level = MIN(GET_LEVEL(ch), 17);
    spell_level = MAX(1, spell_level);
  }
  else if (CASTING_CLASS(ch) == CLASS_CLERIC)
  {
    spell_level = MIN_SPELL_LVL(spellnum, CLASS_CLERIC, GET_1ST_DOMAIN(ch));
    int spell_level2 = MIN_SPELL_LVL(spellnum, CLASS_CLERIC, GET_2ND_DOMAIN(ch));
    spell_level = MIN(spell_level, spell_level2);
  }
  else if (CASTING_CLASS(ch) == CLASS_INQUISITOR)
  {
    spell_level = MIN_SPELL_LVL(spellnum, CLASS_INQUISITOR, GET_1ST_DOMAIN(ch));
  }
  concentration_dc += spell_level;

  if (spellnum > 0 && spellnum < NUM_SPELLS && HAS_FEAT(ch, FEAT_COMBAT_CASTING))
    concentration_dc -= 4;
  if (spellnum >= PSIONIC_POWER_START && spellnum <= PSIONIC_POWER_END &&
      HAS_FEAT(ch, FEAT_COMBAT_MANIFESTATION))
    concentration_dc -= 4;
  if (FIGHTING(ch) && !is_tanking(ch))
    concentration_dc -= 10;
  if (char_has_mud_event(ch, eTAUNTED))
    concentration_dc += 6;
  if (char_has_mud_event(ch, eINTIMIDATED))
    concentration_dc += 6;
  if (AFF_FLAGGED(ch, AFF_GRAPPLED) || AFF_FLAGGED(ch, AFF_ENTANGLED))
  {
    if (GRAPPLE_ATTACKER(ch))
      concentration_dc += compute_cmb(GRAPPLE_ATTACKER(ch), COMBAT_MANEUVER_TYPE_GRAPPLE);
    else if (GRAPPLE_TARGET(ch))
      concentration_dc += compute_cmb(GRAPPLE_TARGET(ch), COMBAT_MANEUVER_TYPE_GRAPPLE);
  }

  /* Inquisitor Swift Spellcaster perk: +2 to concentration checks */
  if (has_inquisitor_swift_spellcaster(ch))
    concentration_dc -= 2;

  if (damage == 0 && CASTING_CLASS(ch) != CLASS_ALCHEMIST)
  {
    if (spellnum != SPELL_CURE_DEAFNESS && AFF_FLAGGED(ch, AFF_DEAF) && dice(1, 5) == 1)
    {
      send_to_char(ch, "Your deafness has made you fumble your spell!\r\n");
      act("$n seems to have fumbled his spell for some reason.", TRUE, ch, 0, 0, TO_ROOM);
      resetCastingData(ch);
      return FALSE;
    }
  }

  if (damage > 0)
  {
    int64_t damage_dc = (int64_t)concentration_dc + 10 + damage;

    concentration_dc = damage_dc > INT_MAX ? INT_MAX : (int)damage_dc;
  }
  if ((damage > 0 || FIGHTING(ch)) && CASTING_CLASS(ch) != CLASS_ALCHEMIST &&
      CASTING_CLASS(ch) != CLASS_SHADOW_DANCER &&
      !skill_check(ch, ABILITY_CONCENTRATION, concentration_dc))
  {
    send_to_char(ch, damage > 0 ? "The damage breaks your concentration!\r\n"
                                : "You lost your concentration!\r\n");
    act("$n's concentration is lost, and spell is aborted!", TRUE, ch, 0, 0, TO_ROOM);
    if (damage == 0)
      resetCastingData(ch);
    return FALSE;
  }
  else
    return TRUE;
}

/* calculates lowest possible level of a spell (spells can be different
 levels for different classes) */
int lowest_spell_level(int spellnum)
{
  int i, lvl = SINFO.min_level[0];

  for (i = 1; i < NUM_CLASSES; i++)
    if (lvl >= SINFO.min_level[i])
      lvl = SINFO.min_level[i];

  return lvl;
}

bool spell_is_cantrip(int spellnum)
{
  if (spellnum <= SPELL_RESERVED_DBC || spellnum >= NUM_SPELLS)
    return FALSE;

  return spell_info[spellnum].is_cantrip;
}

/* displays substitute text for spells to represent 'magical phrases' */
static void say_spell(struct char_data *ch, int spellnum, struct char_data *tch,
                      struct obj_data *tobj, bool start)
{
  char lbuf[MEDIUM_STRING] = {'\0'}, buf[MEDIUM_STRING] = {'\0'}, buf1[LONG_STRING] = {'\0'},
       buf2[LONG_STRING] = {'\0'}; /* FIXME */
  const char *format;
  const char *school_format = NULL;
  const char *meta_prefix = "";
  size_t prefix_len;
  struct char_data *i;
  int j, ofs = 0, dc_of_id = 0, attempt = 0;
  int school = NOSCHOOL;
  int target_type = CAST_TARGET_NONE;
  int metamagic = METAMAGIC_NONE;

  dc_of_id = 20; /* DC of identifying the spell */

  /* Get spell school for themed visuals */
  school = get_spell_school_index(spellnum);

  /* Determine target type for message selection */
  target_type = determine_cast_target_type(ch, tch, tobj);

  /* Phase 4: Get metamagic flags for visual modifiers */
  if (ch != NULL)
  {
    metamagic = CASTING_METAMAGIC(ch);
  }

  *buf = '\0';
  strlcpy(lbuf, spell_name(spellnum), sizeof(lbuf));

  while (lbuf[ofs])
  {
    for (j = 0; *(syls[j].org); j++)
    {
      if (!strncmp(syls[j].org, lbuf + ofs, strlen(syls[j].org)))
      {
        strlcat(buf, syls[j].news, sizeof(buf)); /* strcat: BAD */
        ofs += (int)(strlen(syls[j].org));
        break;
      }
    }
    /* i.e., we didn't find a match in syls[] */
    if (!*syls[j].org)
    {
      log("No entry in syllable table for substring of '%s'", lbuf);
      ofs++;
    }
  }

  /* Try to get themed casting message based on phase (start vs complete) */
  if (start)
  {
    /*
     * Phase 3: For start messages, try class+school combined message first.
     * This provides class-specific flavor layered with school effects.
     * For PCs with a valid casting class, use build_class_start_msg().
     * For NPCs or classes without defined styles, falls back to school-only.
     */
    if (!IS_NPC(ch) && has_class_casting_style(CASTING_CLASS(ch)))
    {
      school_format = build_class_start_msg(ch, spellnum, target_type, CASTING_CLASS(ch));
    }
    else
    {
      /* NPCs or undefined class styles use school-only messages */
      school_format = get_school_start_msg(school, target_type);
    }
  }
  else
  {
    /* Completion messages use school-based visuals only */
    school_format = get_school_complete_msg(school, target_type);
  }

  /* If we have a themed format, use it */
  if (school_format != NULL)
  {
    format = school_format;
  }
  /* Fall back to generic messages if no school-specific message */
  else if (tch != NULL && IN_ROOM(tch) == IN_ROOM(ch))
  {
    if (tch == ch)
    {
      if (!start)
        format = "\tn$n \tccloses $s eyes and utters the words, '\tC%s\tc'.\tn";
      else
        format = "\tn$n \tcweaves $s hands in an \tmintricate\tc pattern and begins to chant the "
                 "words, '\tC%s\tc'.\tn";
    }
    else
    {
      if (!start)
        format = "\tn$n \tcstares at \tn$N\tc and utters the words, '\tC%s\tc'.\tn";
      else
        format = "\tn$n \tcweaves $s hands in an \tmintricate\tc pattern and begins to chant the "
                 "words, '\tC%s\tc' at \tn$N\tc.\tn";
    }
  }
  else if (tobj != NULL && ((IN_ROOM(tobj) == IN_ROOM(ch)) || (tobj->carried_by == ch)))
  {
    if (!start)
      format = "\tn$n \tcstares at $p and utters the words, '\tC%s\tc'.\tn";
    else
      format = "\tn$n \tcstares at $p and begins chanting the words, '\tC%s\tc'.\tn";
  }
  else
  {
    if (!start)
      format = "\tn$n \tcutters the words, '\tC%s\tc'.\tn";
    else
      format = "\tn$n \tcbegins chanting the words, '\tC%s\tc'.\tn";
  }

  /*
   * Phase 4: Prepend metamagic visual prefix to the message.
   * This adds dramatic descriptions for metamagic modifiers that are
   * visible to observers in the room.  The prefix is copied as text
   * ahead of the formatted message and is never part of the format.
   */
  if (start && has_visual_metamagic(metamagic))
    meta_prefix = build_metamagic_prefix(metamagic);

  prefix_len = strlcpy(buf1, meta_prefix, sizeof(buf1));
  if (prefix_len >= sizeof(buf1))
    prefix_len = sizeof(buf1) - 1;
  strlcpy(buf2, buf1, sizeof(buf2));
  snprintf(buf1 + prefix_len, sizeof(buf1) - prefix_len, format, spell_name(spellnum));
  snprintf(buf2 + prefix_len, sizeof(buf2) - prefix_len, format, buf);

  for (i = world[IN_ROOM(ch)].people; i; i = i->next_in_room)
  {
    /* need to check why we do not just use act() instead of perform_act() -zusuk */
    if (i == ch || i == tch || !i->desc || !AWAKE(i) || PLR_FLAGGED(i, PLR_WRITING) ||
        ROOM_FLAGGED(IN_ROOM(i), ROOM_SOUNDPROOF))
      continue;

    if (!IS_NPC(i))
      attempt = compute_ability(i, ABILITY_SPELLCRAFT) + d20(i);
    else
      attempt = 10 + d20(i);

    if (attempt > dc_of_id)
      perform_act(buf1, ch, tobj, tch, i, TRUE);
    else
      perform_act(buf2, ch, tobj, tch, i, TRUE);
  }

  if (tch != NULL && !IS_NPC(tch))
    attempt = compute_ability(tch, ABILITY_SPELLCRAFT) + d20(tch);
  else
    attempt = 10 + d20(tch);

  if (tch != NULL && tch != ch && IN_ROOM(tch) == IN_ROOM(ch))
  {
    if (!start)
      snprintf(buf1, sizeof(buf1), "\tn$n \tcstares at you and utters the words, '\tC%s\tc'.\tn",
               attempt > dc_of_id ? spell_name(spellnum) : buf);
    else
      snprintf(buf1, sizeof(buf1),
               "\tn$n \tcweaves $s hands in an intricate pattern and begins to chant the words, "
               "'\tC%s\tc' at you.\tn",
               attempt > dc_of_id ? spell_name(spellnum) : buf);
    act(buf1, FALSE, ch, NULL, tch, TO_VICT);
  }
}

const char *spell_name(int num)
{
  if (num > 0 && num <= TOP_SPELL_DEFINE)
    return (spell_info[num].name);
  else if (num == -1)
    return ("Not-Used");
  else
    return ("Non-Spell-Effect");
}

/* checks if a spellnum corresponds to an epic spell */
bool isEpicSpell(int spellnum)
{
  switch (spellnum)
  {
  case SPELL_MUMMY_DUST:
  case SPELL_DRAGON_KNIGHT:
  case SPELL_GREATER_RUIN:
  case SPELL_HELLBALL:
  case SPELL_EPIC_MAGE_ARMOR:
  case SPELL_EPIC_WARDING:

  case PSIONIC_IMPALE_MIND:
  case PSIONIC_RAZOR_STORM:
  case PSIONIC_PSYCHOKINETIC_THRASHING:
  case PSIONIC_EPIC_PSIONIC_WARD:
    return TRUE;
  default:
    break;
  }
  return FALSE;
}

/* This function should be used anytime you are not 100% sure that you have
 * a valid spell/skill number.  A typical for() loop would not need to use
 * this because you can guarantee > 0 and <= TOP_SPELL_DEFINE. */
const char *skill_name(int num)
{
  if (skill_info[num].schoolOfMagic > 0)
    return (skill_info[num].name);
  if (num > 0 && num <= TOP_SPELL_DEFINE)
    return (spell_info[num].name);
  else if (num == -1)
    return ("Not-Used");
  else
    return ("Non-Spell-Effect");
}

/* send a string that is theortically the name of a spell/skill, return
   the spell/skill number
 */
int find_skill_num(char *name)
{
  int skindex, ok;
  char *temp;
  const char *temp2;
  char first[MEDIUM_STRING] = {'\0'}, first2[MEDIUM_STRING] = {'\0'},
       tempbuf[MEDIUM_STRING] = {'\0'};

  /* PHASE 1: Check for exact match first (case-insensitive) */
  for (skindex = 1; skindex <= TOP_SPELL_DEFINE; skindex++)
  {
    if (!spell_info[skindex].name || spell_info[skindex].name == unused_spellname)
      continue;
    if (!strcasecmp(name, spell_info[skindex].name))
      return (skindex);
  }

  /* PHASE 2: Try word-by-word matching for multi-word names */
  for (skindex = 1; skindex <= TOP_SPELL_DEFINE; skindex++)
  {
    if (!spell_info[skindex].name || spell_info[skindex].name == unused_spellname)
      continue;
    ok = TRUE;
    strlcpy(tempbuf, spell_info[skindex].name, sizeof(tempbuf)); /* strlcpy: OK */
    temp = any_one_arg(tempbuf, first);
    temp2 = any_one_arg_c(name, first2, sizeof(first2));
    while (*first && *first2 && ok)
    {
      if (!is_abbrev(first2, first))
        ok = FALSE;
      temp = any_one_arg(temp, first);
      temp2 = any_one_arg_c(temp2, first2, sizeof(first2));
    }

    if (ok && !*first2 && !*first)
      return (skindex);
  }

  /* PHASE 3: Finally try abbreviation matching as fallback */
  for (skindex = 1; skindex <= TOP_SPELL_DEFINE; skindex++)
  {
    if (!spell_info[skindex].name || spell_info[skindex].name == unused_spellname)
      continue;
    if (is_abbrev(name, spell_info[skindex].name))
      return (skindex);
  }

  return (-1);
}

/* send a string that is theortically the name of an ability, return
   the ability number
 */
int find_ability_num(char *name)
{
  int skindex, ok;
  char *temp;
  const char *temp2;
  char first[MEDIUM_STRING] = {'\0'}, first2[MEDIUM_STRING] = {'\0'},
       tempbuf[MEDIUM_STRING] = {'\0'};

  if (name == NULL || *name == '\0')
    return -1;
  /* Nature retains persisted ability slot 29. Survival is its legacy name,
   * accepted by command parsers without creating a second investment. */
  if (!strcasecmp(name, "survival"))
    return ABILITY_NATURE;

  /* PHASE 1: Check for exact match first (case-insensitive) */
  for (skindex = 1; skindex < NUM_ABILITIES; skindex++)
  {
    if (!strcasecmp(name, ability_names[skindex]))
      return (skindex);
  }

  /* PHASE 2: Try word-by-word matching for multi-word names */
  for (skindex = 1; skindex < NUM_ABILITIES; skindex++)
  {
    ok = TRUE;
    strlcpy(tempbuf, ability_names[skindex], sizeof(tempbuf));
    temp = any_one_arg(tempbuf, first);
    temp2 = any_one_arg_c(name, first2, sizeof(first2));
    while (*first && *first2 && ok)
    {
      if (!is_abbrev(first2, first))
        ok = FALSE;
      temp = any_one_arg(temp, first);
      temp2 = any_one_arg_c(temp2, first2, sizeof(first2));
    }

    if (ok && !*first2 && !*first)
      return (skindex);
  }

  /* PHASE 3: Finally try abbreviation matching as fallback */
  for (skindex = 1; skindex < NUM_ABILITIES; skindex++)
  {
    if (is_abbrev(name, ability_names[skindex]))
      return (skindex);
  }

  if (is_abbrev(name, "survival"))
    return ABILITY_NATURE;
  return (-1);
}

/* Check before preparation and again at resolution. Control and points can change mid-cast. */
static bool valid_heal_mount_target(struct char_data *ch, struct char_data *target, int casttype)
{
  if (is_paladin_mount(ch, target))
    return true;
  if (casttype == CAST_SPELL && controls_dragon_mount(ch, target) &&
      isDragonRiderMagic(ch, SPELL_HEAL_MOUNT))
    return true;

  send_to_char(ch, "Target your own paladin mount or bonded dragon. Healing your dragon\r\n"
                   "requires Skilled Rider, control of the dragon and 1 Dragoon Point.\r\n");
  return false;
}

/* This function is the very heart of the entire magic system.  All invocations
 * of all types of magic -- objects, spoken and unspoken PC and NPC spells, the
 * works -- all come through this function eventually. This is also the entry
 * point for non-spoken or unrestricted spells. Spellnum 0 is legal but silently
 * ignored here, to make callers simpler. */
static int call_magic_impl(struct char_data *caster, struct char_data *cvict,
                           struct obj_data *ovict, int spellnum, int metamagic, int level,
                           int casttype);

int call_magic(struct char_data *caster, struct char_data *cvict, struct obj_data *ovict,
               int spellnum, int metamagic, int level, int casttype)
{
  struct domain_transfer_context context;
  int result;

  domain_transfer_context_begin(&context, caster, DOMAIN_TRANSFER_MAGIC);
  result = call_magic_impl(caster, cvict, ovict, spellnum, metamagic, level, casttype);
  domain_transfer_context_finish(&context);
  return result;
}

static int call_magic_impl(struct char_data *caster, struct char_data *cvict,
                           struct obj_data *ovict, int spellnum, int metamagic, int level,
                           int casttype)
{
  int savetype = 0, spell_level = 0;
  struct char_data *tmp = NULL;

  if (caster == NULL || spellnum < 1 || spellnum > TOP_SPELL_DEFINE)
    return (0);

  /* Item and mob callers can supply a primary victim even for a room attack. */
  if (spellnum == PSIONIC_PSIONIC_BLAST)
    cvict = NULL;

  if (!cast_wtrigger(caster, cvict, ovict, spellnum))
    return 0;
  if (!cast_otrigger(caster, ovict, spellnum))
    return 0;
  if (!cast_mtrigger(caster, cvict, spellnum))
    return 0;

  if (cvict && IS_UNDEAD(cvict))
  {
    if (!is_player_grouped(caster, cvict))
    {
      switch (spellnum)
      {
      case SPELL_CURE_LIGHT:
        spellnum = SPELL_CAUSE_LIGHT_WOUNDS;
        break;
      case SPELL_CURE_MODERATE:
        spellnum = SPELL_CAUSE_MODERATE_WOUNDS;
        break;
      case SPELL_CURE_SERIOUS:
        spellnum = SPELL_CAUSE_SERIOUS_WOUNDS;
        break;
      case SPELL_CURE_CRITIC:
        spellnum = SPELL_CAUSE_CRITICAL_WOUNDS;
        break;
      case SPELL_HEAL:
        spellnum = SPELL_HARM;
        break;
      default:
        break;
      }
    }
    switch (spellnum)
    {
    case SPELL_CAUSE_LIGHT_WOUNDS:
      spellnum = SPELL_CURE_LIGHT;
      break;
    case SPELL_CAUSE_MODERATE_WOUNDS:
      spellnum = SPELL_CURE_MODERATE;
      break;
    case SPELL_CAUSE_SERIOUS_WOUNDS:
      spellnum = SPELL_CURE_SERIOUS;
      break;
    case SPELL_CAUSE_CRITICAL_WOUNDS:
      spellnum = SPELL_CURE_CRITIC;
      break;
    case SPELL_HARM:
      spellnum = SPELL_HEAL;
      break;
    default:
      break;
    }
  }

  if ((casttype != CAST_WEAPON_POISON) && caster && caster->in_room && caster->in_room != NOWHERE &&
      caster->in_room < top_of_world && ROOM_AFFECTED(caster->in_room, RAFF_ANTI_MAGIC))
  {
    send_to_char(caster, "Your magic fizzles out and dies!\r\n");
    act("$n's magic fizzles out and dies...", FALSE, caster, 0, 0, TO_ROOM);
    return (0);
  }

  if ((casttype != CAST_WEAPON_POISON) && cvict && cvict->in_room && cvict->in_room != NOWHERE &&
      cvict->in_room < top_of_world && ROOM_AFFECTED(cvict->in_room, RAFF_ANTI_MAGIC))
  {
    send_to_char(caster, "Your magic fizzles out and dies!\r\n");
    act("$n's magic fizzles out and dies...", FALSE, caster, 0, 0, TO_ROOM);
    return (0);
  }

  if ((casttype != CAST_WEAPON_POISON) && caster && caster->in_room && caster->in_room != NOWHERE &&
      caster->in_room < top_of_world && ROOM_FLAGGED(IN_ROOM(caster), ROOM_NOMAGIC))
  {
    send_to_char(caster, "Your magic fizzles out and dies.\r\n");
    act("$n's magic fizzles out and dies.", FALSE, caster, 0, 0, TO_ROOM);
    return (0);
  }

  if ((casttype != CAST_WEAPON_POISON) && cvict && cvict->in_room && cvict->in_room != NOWHERE &&
      cvict->in_room < top_of_world && ROOM_FLAGGED(IN_ROOM(cvict), ROOM_NOMAGIC))
  {
    send_to_char(caster, "Your magic fizzles out and dies.\r\n");
    act("$n's magic fizzles out and dies.", FALSE, caster, 0, 0, TO_ROOM);
    return (0);
  }

  if ((casttype != CAST_WEAPON_POISON) && caster && caster->in_room && caster->in_room != NOWHERE &&
      caster->in_room < top_of_world && ROOM_FLAGGED(IN_ROOM(caster), ROOM_PEACEFUL) &&
      (SINFO.violent || IS_SET(SINFO.routines, MAG_DAMAGE)))
  {
    send_to_char(caster,
                 "A flash of white light fills the room, dispelling your violent magic!\r\n");
    act("White light from no particular source suddenly fills the room, then vanishes.", FALSE,
        caster, 0, 0, TO_ROOM);
    return (0);
  }

  /* PVP CHECK - prevent casting harmful spells on players without mutual PVP consent */
  if (cvict && (SINFO.violent || IS_SET(SINFO.routines, MAG_DAMAGE)))
  {
    if (!IS_NPC(cvict) || (IS_NPC(cvict) && cvict->master && !IS_NPC(cvict->master)))
    {
      if (!pvp_ok(caster, cvict, true))
        return (0);
    }
  }

  if (cvict && MOB_FLAGGED(cvict, MOB_NOKILL) && spellnum != SPELL_TELEPORT &&
      spellnum != SPELL_PORTAL)
  {
    send_to_char(caster, "This mob is protected.\r\n");
    return (0);
  }

  if (cvict && !is_mission_mob(caster, cvict))
  {
    send_to_char(caster, "This mob is a mission mob for another player, and can only be summoned "
                         "by that player or a member if his/her group.\r\n");
    return (0);
  }

  /* armor arcane failure check, these functions can be found in class.c */
  if (!IS_EPIC_SPELL(spellnum) && (casttype != CAST_INNATE) && (casttype != CAST_POTION) &&
      (casttype != CAST_WEAPON_POISON) && (casttype != CAST_WEAPON_SPELL) &&
      (casttype != CAST_FOOD_DRINK) && (casttype != CAST_BOMB) && (casttype != CAST_SCROLL) &&
      (casttype != CAST_STAFF) && (casttype != CAST_WAND) && !IS_NPC(caster))
    switch (CASTING_CLASS(caster))
    {
    case CLASS_WARLOCK:
    case CLASS_BARD:
    case CLASS_SUMMONER:
      if (!canCastAtWill(caster, spellnum) && casttype != CAST_DEVICE)
      {
        /* bards, summoners & warlocks can wear light armor and cast unpenalized (bard spells) */
        if (compute_gear_armor_type(caster) >
                (HAS_FEAT(caster, FEAT_BATTLE_CASTER) ? ARMOR_TYPE_MEDIUM : ARMOR_TYPE_LIGHT) ||
            compute_gear_shield_type(caster) > ARMOR_TYPE_SHIELD)
          if (rand_number(1, 100) <= compute_gear_spell_failure(caster))
          {
            send_to_char(caster,
                         "Your armor ends up hampering your spell! (arcane spell failure)\r\n");
            act("$n's spell is hampered by $s armor!", FALSE, caster, 0, 0, TO_ROOM);
            return 0;
          }
      }
      break;
    case CLASS_SORCERER:
    case CLASS_WIZARD:
      if (!canCastAtWill(caster, spellnum) && casttype != CAST_DEVICE)
      {
        if (rand_number(1, 100) <= compute_gear_spell_failure(caster))
        {
          send_to_char(caster,
                       "Your armor ends up hampering your spell! (arcane spell failure)\r\n");
          act("$n's spell is hampered by $s armor!", FALSE, caster, 0, 0, TO_ROOM);
          return 0;
        }
      }
      break;
    default:
      break;
    }

  // attach event for epic spells, increase skill
  switch (spellnum)
  {
  case SPELL_MUMMY_DUST:
    attach_mud_event(new_mud_event(eMUMMYDUST, caster, NULL), (long)9 * (long)SECS_PER_MUD_DAY);
    if (!IS_NPC(caster))
      increase_skill(caster, SKILL_MUMMY_DUST);
    break;
  case SPELL_DRAGON_KNIGHT:
    attach_mud_event(new_mud_event(eDRAGONKNIGHT, caster, NULL), (long)9 * (long)SECS_PER_MUD_DAY);
    if (!IS_NPC(caster))
      increase_skill(caster, SKILL_DRAGON_KNIGHT);
    break;
  case SPELL_GREATER_RUIN:
    attach_mud_event(new_mud_event(eGREATERRUIN, caster, NULL), (long)9 * (long)SECS_PER_MUD_DAY);
    if (!IS_NPC(caster))
      increase_skill(caster, SKILL_GREATER_RUIN);
    break;
  case SPELL_HELLBALL:
    attach_mud_event(new_mud_event(eHELLBALL, caster, NULL), (long)9 * (long)SECS_PER_MUD_DAY);
    if (!IS_NPC(caster))
      increase_skill(caster, SKILL_HELLBALL);
    break;
  case SPELL_EPIC_MAGE_ARMOR:
    attach_mud_event(new_mud_event(eEPICMAGEARMOR, caster, NULL), (long)9 * (long)SECS_PER_MUD_DAY);
    if (!IS_NPC(caster))
      increase_skill(caster, SKILL_EPIC_MAGE_ARMOR);
    break;
  case SPELL_EPIC_WARDING:
    attach_mud_event(new_mud_event(eEPICWARDING, caster, NULL), (long)9 * (long)SECS_PER_MUD_DAY);
    if (!IS_NPC(caster))
      increase_skill(caster, SKILL_EPIC_WARDING);
    break;
  default:
    break;
  }

  /* globe of invulernability spell(s)
   * and spell mantles */
  if (!isWarlockMagic(caster, spellnum) && cvict && casttype != CAST_DEVICE)
  {
    int lvl = lowest_spell_level(spellnum);

    /* minor globe */
    /* we're translating level to circle, so 4 = 2nd circle */
    if (AFF_FLAGGED(cvict, AFF_MINOR_GLOBE) && lvl <= 4 &&
        (SINFO.violent || IS_SET(SINFO.routines, MAG_DAMAGE)))
    {
      send_to_char(caster, "A minor globe from your victim repels your spell!\r\n");
      act("$n's magic is repelled by $N's minor globe spell!", FALSE, caster, 0, cvict, TO_ROOM);
      if (!FIGHTING(caster))
        set_fighting(caster, cvict);
      if (!FIGHTING(cvict))
        set_fighting(cvict, caster);
      return (0);

      /* major globe */
      /* we're translating level to circle so 8 = 4th circle */
    }
    else if (AFF_FLAGGED(cvict, AFF_GLOBE_OF_INVULN) && lvl <= 8 &&
             (SINFO.violent || IS_SET(SINFO.routines, MAG_DAMAGE)))
    {
      send_to_char(caster, "A globe from your victim repels your spell!\r\n");
      act("$n's magic is repelled by $N's globe spell!", FALSE, caster, 0, cvict, TO_ROOM);
      if (!FIGHTING(caster))
        set_fighting(caster, cvict);
      if (!FIGHTING(cvict))
        set_fighting(cvict, caster);
      return (0);

      /* here is spell mantles */
    }
    else if (AFF_FLAGGED(cvict, AFF_SPELL_MANTLE) && GET_SPELL_MANTLE(cvict) > 0 &&
             (SINFO.violent || IS_SET(SINFO.routines, MAG_DAMAGE)))
    {
      send_to_char(caster, "A spell mantle from your victim absorbs your spell!\r\n");
      act("$n's magic is absorbed by $N's spell mantle!", FALSE, caster, 0, cvict, TO_ROOM);
      GET_SPELL_MANTLE(cvict)
      --;
      if (GET_SPELL_MANTLE(cvict) <= 0)
      {
        affect_from_char(cvict, SPELL_SPELL_MANTLE);
        affect_from_char(cvict, SPELL_GREATER_SPELL_MANTLE);
        send_to_char(cvict, "\tDYour spell mantle has fallen!\tn\r\n");
      }
      if (!FIGHTING(caster))
        set_fighting(caster, cvict);
      if (!FIGHTING(cvict))
        set_fighting(cvict, caster);
      return (0);
    }
  }

  /* we are going to determine the level of this call here based on casttype
the saving throw will be determined later, so we are just defaulting to
SAVING_WILL here...  */
  switch (casttype)
  {
  case CAST_INNATE:
    savetype = SAVING_WILL;
    spell_level = level;
    break;
  case CAST_WEAPON_POISON:
    savetype = SAVING_FORT;
    spell_level = level;
    break;
  case CAST_WEAPON_SPELL:
  case CAST_STAFF:
  case CAST_SCROLL:
  case CAST_POTION:
  case CAST_WAND:
    savetype = SAVING_WILL;
    spell_level = level;
    break;
  case CAST_DEVICE:
    spell_level = level;
    break;

    /* default and casting a spell */
  case CAST_SPELL:
  default:
    savetype = SAVING_WILL;
    spell_level = level;
    break;
  }

  /* spell turning */
  if (cvict && casttype != CAST_DEVICE)
  {
    if (AFF_FLAGGED(cvict, AFF_SPELL_TURNING) &&
        (SINFO.violent || IS_SET(SINFO.routines, MAG_DAMAGE)))
    {
      send_to_char(caster, "Your spell has been turned!\r\n");
      act("$n's magic is turned by $N!", FALSE, caster, 0, cvict, TO_ROOM);
      REMOVE_BIT_AR(AFF_FLAGS(cvict), AFF_SPELL_TURNING);
      tmp = cvict;
      cvict = caster;
      caster = tmp;
    }
  }

  /* Consume spell slot for NPCs (unless they have unlimited slots) */
  if (IS_NPC(caster) && !MOB_FLAGGED(caster, MOB_UNLIMITED_SPELL_SLOTS) && casttype == CAST_SPELL)
  {
    consume_spell_slot(caster, spellnum);
  }

  /* now we actually process the spell based on the appropate routine */

  /* special routine handling! */
  switch (spellnum)
  {
  case SPELL_POISON:
    if (caster && cvict && affected_by_spell(cvict, SPELL_POISON))
    {
      damage(caster, cvict, dice(2, 4), SPELL_POISON,
             KNOWS_DISCOVERY(caster, ALC_DISC_CELESTIAL_POISONS) ? DAM_CELESTIAL_POISON
                                                                 : DAM_POISON,
             FALSE);
      /* we have custom damage message here for this */
      act("$N suffers further from more poison!", FALSE, caster, NULL, cvict, TO_CHAR);
      act("You suffer further from more poison!", FALSE, caster, NULL, cvict, TO_VICT | TO_SLEEP);
      act("$N suffers further from more poison!", FALSE, caster, NULL, cvict, TO_NOTVICT);
      return 1;
    }
    break;
  default:
    break;
  }

  if (GET_WEAPON_TOUCH_SPELL(caster) != 0)
  {
    // This spell will be triggered on the next melee attack
    send_to_char(caster, "You prepare to cast '%s' on your next weapon attack.\r\n",
                 spell_info[spellnum].name);
    return (1);
  }
  if (spell_info[spellnum].touch_spell && casttype != CAST_WEAPON_SPELL && cvict)
  {
    GET_TOUCH_SPELL_QUEUED(caster) = spellnum;
    if (!attack_roll(caster, cvict, ATTACK_TYPE_PRIMARY, true, 1))
    {
      GET_TOUCH_SPELL_QUEUED(caster) = 0;
      act("You fail to touch $N with your spell.", FALSE, caster, 0, cvict, TO_CHAR);
      act("$n fails to touch You with $s spell.", FALSE, caster, 0, cvict, TO_VICT);
      act("$n fails to touch $N with $s spell.", FALSE, caster, 0, cvict, TO_NOTVICT);
      return (0);
    }
    GET_TOUCH_SPELL_QUEUED(caster) = 0;
  }

  if (HAS_FEAT(caster, FEAT_DIVINER) && SINFO.schoolOfMagic == DIVINATION)
    spell_level += 5;

  if (spellnum == SPELL_HEAL_MOUNT && !valid_heal_mount_target(caster, cvict, casttype))
    return 0;

  if (isDragonRiderMagic(caster, spellnum))
  {
    if (!IS_NPC(caster))
      start_daily_use_cooldown(caster, FEAT_DRAGOON_POINTS);
  }

  /* the rest of the routine handling follows: */

  if (IS_SET(SINFO.routines, MAG_DAMAGE))
  {
    struct domain_entity_handle caster_handle = domain_event_character_handle(caster);
    struct domain_entity_handle victim_handle = domain_event_character_handle(cvict);
    room_rnum caster_room = IN_ROOM(caster);
    room_rnum victim_room = cvict != NULL ? IN_ROOM(cvict) : NOWHERE;

    if (mag_damage(spell_level, caster, cvict, ovict, spellnum, metamagic, savetype, casttype) ==
        -1)
      return (-1); /* Successful and target died, don't cast again. */
    if (!combat_state_character_context_valid(caster_handle, caster_room) ||
        (cvict != NULL && !combat_state_character_context_valid(victim_handle, victim_room)))
    {
      /* Damage completed, but the remaining routines cannot use stale participants. */
      if (domain_event_world_resolve_character(caster_handle) == caster)
        GET_DC_BONUS(caster) = 0;
      return 1;
    }
  }

  if (IS_SET(SINFO.routines, MAG_LOOPS))
    mag_loops(spell_level, caster, cvict, ovict, spellnum, metamagic, savetype, casttype);

  if (IS_SET(SINFO.routines, MAG_AFFECTS))
    mag_affects(spell_level, caster, cvict, ovict, spellnum, savetype, casttype, metamagic);

  if (IS_SET(SINFO.routines, MAG_UNAFFECTS))
    mag_unaffects(spell_level, caster, cvict, ovict, spellnum, savetype, casttype);

  if (IS_SET(SINFO.routines, MAG_POINTS))
    mag_points(spell_level, caster, cvict, ovict, spellnum, savetype, casttype);

  if (IS_SET(SINFO.routines, MAG_ALTER_OBJS))
    mag_alter_objs(spell_level, caster, ovict, spellnum, savetype, casttype);

  if (IS_SET(SINFO.routines, MAG_GROUPS))
    mag_groups(spell_level, caster, ovict, spellnum, savetype, casttype);

  if (IS_SET(SINFO.routines, MAG_MASSES) &&
      !mag_masses(spell_level, caster, ovict, spellnum, savetype, casttype, metamagic))
  {
    GET_DC_BONUS(caster) = 0;
    return 0;
  }

  if (IS_SET(SINFO.routines, MAG_AREAS))
    mag_areas(spell_level, caster, ovict, spellnum, metamagic, savetype, casttype);

  if (IS_SET(SINFO.routines, MAG_SUMMONS))
    mag_summons(spell_level, caster, ovict, spellnum, savetype, casttype);

  if (IS_SET(SINFO.routines, MAG_CREATIONS))
    mag_creations(spell_level, caster, cvict, ovict, spellnum, casttype);

  if (IS_SET(SINFO.routines, MAG_ROOM))
    mag_room(spell_level, caster, ovict, spellnum, casttype);

  /* this switch statement sends us to spells.c for the manual spells */
  if (IS_SET(SINFO.routines, MAG_MANUAL))
    switch (spellnum)
    {
    case SPELL_FARSEE:
      MANUAL_SPELL(spell_farsee);
      break;
    case SPELL_REJUVENATE_MAJOR:
      MANUAL_SPELL(spell_rejuvenate_major);
      break;
    case SPELL_REJUVENATE_MINOR:
      MANUAL_SPELL(spell_rejuvenate_minor);
      break;
    case SPELL_AGE:
      MANUAL_SPELL(spell_age);
      break;
    case SPELL_COMMAND_UNDEAD:
      MANUAL_SPELL(spell_command_undead);
      break;
    case SPELL_COMMAND_HORDE:
      MANUAL_SPELL(spell_command_horde);
      break;
    case SPELL_SLOW_POISON:
      MANUAL_SPELL(spell_slow_poison);
      break;
    case SPELL_COMPREHEND_LANGUAGES:
      MANUAL_SPELL(spell_comprehend_languages);
      break;
    case SPELL_FUMBLE:
      MANUAL_SPELL(spell_fumble);
      break;
    case SPELL_STUMBLE:
      MANUAL_SPELL(spell_stumble);
      break;
    case SPELL_ENERVATE:
      MANUAL_SPELL(spell_enervate);
      break;
    case SPELL_PROT_UNDEAD:
      MANUAL_SPELL(spell_protect_undead);
      break;
    case SPELL_PROT_FROM_UNDEAD:
      MANUAL_SPELL(spell_protection_from_undead);
      break;
    case SPELL_ANCESTRAL_SHIELD:
      MANUAL_SPELL(spell_ancestral_shield);
      break;
    case SPELL_PROTECTION_FROM_ANIMALS:
      MANUAL_SPELL(spell_protection_from_animals);
      break;
    case SPELL_PASS_WITHOUT_TRACE:
      MANUAL_SPELL(spell_pass_without_trace);
      break;
    case SPELL_GREATER_REALM_OF_PROTECTION:
      MANUAL_SPELL(spell_greater_realm_of_protection);
      break;
    case SPELL_FEIGN_DEATH:
      MANUAL_SPELL(spell_feign_death);
      break;
    case SPELL_TRANQUILITY:
      MANUAL_SPELL(spell_tranquility);
      break;
    case SPELL_AGILITY:
      MANUAL_SPELL(spell_agility);
      break;
    case SPELL_NATURES_BLESSING:
      MANUAL_SPELL(spell_natures_blessing);
      break;
    case SPELL_SONG_OF_TRAVEL:
      MANUAL_SPELL(spell_song_of_travel);
      break;
    case SPELL_POLTERGEIST:
      MANUAL_SPELL(spell_poltergeist);
      break;
    case SPELL_MINOR_CREATE:
      MANUAL_SPELL(spell_minor_creation);
      break;
    case SPELL_VENTRILOQUATE:
      MANUAL_SPELL(spell_ventriloquate);
      break;
    case SPELL_WRAITHFORM:
      MANUAL_SPELL(spell_wraithform);
      break;
    case SPELL_CREATE_SPRING:
      MANUAL_SPELL(spell_create_spring);
      break;
    case SPELL_MOONWELL:
      MANUAL_SPELL(spell_moonwell);
      break;
    case SPELL_BLINK:
      MANUAL_SPELL(spell_blink);
      break;
    case SPELL_DIMENSION_SHIFT:
      MANUAL_SPELL(spell_dimension_shift);
      break;
    case SPELL_SPIRIT_WALK:
      MANUAL_SPELL(spell_spirit_walk);
      break;
    case SPELL_ROCK_TO_MUD:
      MANUAL_SPELL(spell_rock_to_mud);
      break;
    case SPELL_MUD_TO_ROCK:
      MANUAL_SPELL(spell_mud_to_rock);
      break;
    case SPELL_PHANTOM_HEAL:
      MANUAL_SPELL(spell_phantom_heal);
      break;
    case SPELL_HEAL_UNDEAD:
      MANUAL_SPELL(spell_heal_undead);
      break;
    case SPELL_DARK_WRATH:
      MANUAL_SPELL(spell_dark_wrath);
      break;
    case SPELL_UNHOLY_AURA:
      MANUAL_SPELL(spell_unholy_aura);
      break;
    case SPELL_CAMOUFLAGE:
      MANUAL_SPELL(spell_camouflage);
      break;
    case SPELL_ICE_LAYER:
      MANUAL_SPELL(spell_ice_layer);
      break;
    case SPELL_CALL_LYCANTHROPE:
      MANUAL_SPELL(spell_call_lycanthrope);
      break;
    case SPELL_TAZRIKS_FRENZIED_HOUND:
      MANUAL_SPELL(spell_tazriks_frenzied_hound);
      break;
    case SPELL_ELEMENTAL_WATER_EMBODIMENT:
      MANUAL_SPELL(spell_elemental_water_embodiment);
      break;
    case SPELL_ELEMENTAL_FIRE_EMBODIMENT:
      MANUAL_SPELL(spell_elemental_fire_embodiment);
      break;
    case SPELL_ELEMENTAL_EARTH_EMBODIMENT:
      MANUAL_SPELL(spell_elemental_earth_embodiment);
      break;
    case SPELL_ELEMENTAL_AIR_EMBODIMENT:
      MANUAL_SPELL(spell_elemental_air_embodiment);
      break;
    case SPELL_GIRD_ALLIES:
      MANUAL_SPELL(spell_gird_allies);
      break;
    case SPELL_ACID_ARROW:
      MANUAL_SPELL(spell_acid_arrow);
      break;
    case SPELL_ARCANE_MARK:
      MANUAL_SPELL(spell_arcane_mark);
      break;
    case SPELL_AQUEOUS_ORB:
      MANUAL_SPELL(spell_aqueous_orb);
      break;
    case SPELL_CONTROL_SUMMONED_CREATURE:
      MANUAL_SPELL(spell_control_summoned_creature);
      break;
    case SPELL_SIPHON_MIGHT:
      MANUAL_SPELL(spell_siphon_might);
      break;
    case SPELL_OVERLAND_FLIGHT:
      MANUAL_SPELL(spell_overland_flight);
      break;
    case SPELL_HUMAN_POTENTIAL:
      MANUAL_SPELL(spell_human_potential);
      break;
    case SPELL_MASS_HUMAN_POTENTIAL:
      MANUAL_SPELL(spell_mass_human_potential);
      break;
    case SPELL_BANISH:
      MANUAL_SPELL(spell_banish);
      break;
    case SPELL_CHARM:
      MANUAL_SPELL(spell_charm);
      break;
    case SPELL_CHARM_MONSTER:
      MANUAL_SPELL(spell_charm_monster);
      break;
    case SPELL_CHARM_ANIMAL:
      MANUAL_SPELL(spell_charm_animal);
      break;
    case SPELL_CLAIRVOYANCE:
      MANUAL_SPELL(spell_clairvoyance);
      break;
    case SPELL_CLOUDKILL:
      MANUAL_SPELL(spell_cloudkill);
      break;
    case SPELL_CONTROL_PLANTS:
      MANUAL_SPELL(spell_control_plants);
      break;
    case SPELL_CONTROL_WEATHER:
      MANUAL_SPELL(spell_control_weather);
      break;
    case SPELL_CREATE_WATER:
      MANUAL_SPELL(spell_create_water);
      break;
    case SPELL_CREEPING_DOOM:
      MANUAL_SPELL(spell_creeping_doom);
      break;
    case SPELL_DETECT_POISON:
      MANUAL_SPELL(spell_detect_poison);
      break;
    case SPELL_DISMISSAL:
      MANUAL_SPELL(spell_dismissal);
      break;
    case SPELL_DISPEL_MAGIC:
      MANUAL_SPELL(spell_dispel_magic);
      break;
    case SPELL_DOMINATE_PERSON:
      MANUAL_SPELL(spell_dominate_person);
      break;
    case SPELL_ENCHANT_ITEM:
      MANUAL_SPELL(spell_enchant_item);
      break;
    case SPELL_GREATER_DISPELLING:
      MANUAL_SPELL(spell_greater_dispelling);
      break;
    case SPELL_GROUP_SUMMON:
      MANUAL_SPELL(spell_group_summon);
      break;
    case SPELL_IDENTIFY:
      MANUAL_SPELL(spell_identify);
      break;
    case SPELL_MASS_IDENTIFY:
      MANUAL_SPELL(spell_mass_identify);
      break;
    case SPELL_HOLY_JAVELIN:
      MANUAL_SPELL(spell_holy_javelin);
      break;
    case SPELL_SPIRITUAL_WEAPON:
      MANUAL_SPELL(spell_spiritual_weapon);
      break;
    case SPELL_DANCING_WEAPON:
      MANUAL_SPELL(spell_dancing_weapon);
      break;
    case SPELL_IMPLODE:
      MANUAL_SPELL(spell_implode);
      break;
    case SPELL_INCENDIARY_CLOUD:
      MANUAL_SPELL(spell_incendiary_cloud);
      break;
    case SPELL_LOCATE_CREATURE:
      MANUAL_SPELL(spell_locate_creature);
      break;
    case SPELL_LOCATE_OBJECT:
      MANUAL_SPELL(spell_locate_object);
      break;
    case SPELL_RESURRECT:
      MANUAL_SPELL(spell_resurrect);
      break;
    case SPELL_AUGURY:
      MANUAL_SPELL(spell_augury);
      break;
    case SPELL_MOONBEAM:
      MANUAL_SPELL(spell_moonbeam);
      break;
    case SPELL_MASS_DOMINATION:
      MANUAL_SPELL(spell_mass_domination);
      break;
    case SPELL_PLANE_SHIFT:
      MANUAL_SPELL(spell_plane_shift);
      break;
    case SPELL_POLYMORPH:
      MANUAL_SPELL(spell_polymorph);
      break;
    case SPELL_GENIEKIND:
      MANUAL_SPELL(spell_geniekind);
      break;
    case SPELL_PRISMATIC_SPHERE:
      MANUAL_SPELL(spell_prismatic_sphere);
      break;
    case SPELL_REFUGE:
      MANUAL_SPELL(spell_refuge);
      break;
    case SPELL_SALVATION:
      MANUAL_SPELL(spell_salvation);
      break;
    case SPELL_SPELLSTAFF:
      MANUAL_SPELL(spell_spellstaff);
      break;
    case SPELL_SUMMON_INSTRUMENT:
      MANUAL_SPELL(spell_summon_instrument);
      break;
    case SPELL_STORM_OF_VENGEANCE:
      MANUAL_SPELL(spell_storm_of_vengeance);
      break;
    case SPELL_SUMMON:
      MANUAL_SPELL(spell_summon);
      break;
    case SPELL_TELEPORT:
      MANUAL_SPELL(spell_teleport);
      break;
    case SPELL_SHADOW_JUMP:
      MANUAL_SPELL(spell_shadow_jump);
      break;
    case SPELL_TRANSPORT_VIA_PLANTS:
      MANUAL_SPELL(spell_transport_via_plants);
      break;
    case SPELL_WALL_OF_FORCE:
      MANUAL_SPELL(spell_wall_of_force);
      break;
    case SPELL_WALL_OF_FIRE:
      MANUAL_SPELL(spell_wall_of_fire);
      break;
    case SPELL_WALL_OF_THORNS:
      MANUAL_SPELL(spell_wall_of_thorns);
      break;
    case SPELL_WIZARD_EYE:
      MANUAL_SPELL(spell_wizard_eye);
      break;
    case SPELL_WORD_OF_RECALL:
      MANUAL_SPELL(spell_recall);
      break;
    case SPELL_PALANTHAS_RECALL:
      MANUAL_SPELL(spell_palanthas_recall);
      break;
    case SPELL_SANCTION_RECALL:
      MANUAL_SPELL(spell_sanction_recall);
      break;
    case SPELL_SOLACE_RECALL:
      MANUAL_SPELL(spell_solace_recall);
      break;
    case SPELL_LUSKAN_RECALL:
      MANUAL_SPELL(spell_luskan_recall);
      break;
    case SPELL_TRIBOAR_RECALL:
      MANUAL_SPELL(spell_triboar_recall);
      break;
    case SPELL_SILVERYMOON_RECALL:
      MANUAL_SPELL(spell_silverymoon_recall);
      break;
    case SPELL_MIRABAR_RECALL:
      MANUAL_SPELL(spell_mirabar_recall);
      break;
    // psionics
    case PSIONIC_CONCUSSIVE_ONSLAUGHT:
      MANUAL_SPELL(psionic_concussive_onslaught);
      break;
    case PSIONIC_WALL_OF_ECTOPLASM:
      MANUAL_SPELL(psionic_wall_of_ectoplasm);
      break;
    case PSIONIC_PSYCHOPORTATION:
      MANUAL_SPELL(psionic_psychoportation);
      break;
    // warlocks
    case WARLOCK_ELDRITCH_BLAST:
    case WARLOCK_CRITICAL_ELDRITCH_BLAST:
      MANUAL_SPELL(eldritch_blast);
      break;
    case WARLOCK_CHARM:
      MANUAL_SPELL(warlock_charm);
      break;
    case WARLOCK_VORACIOUS_DISPELLING:
      MANUAL_SPELL(voracious_dispelling);
      break;
    case WARLOCK_TENACIOUS_PLAGUE:
      MANUAL_SPELL(tenacious_plague);
      break;
    case WARLOCK_WALL_OF_PERILOUS_FLAME:
      MANUAL_SPELL(wall_of_perilous_flame);
      break;
    case WARLOCK_ELDRITCH_SPEAR:
    case WARLOCK_ELDRITCH_CHAIN:
    case WARLOCK_ELDRITCH_CONE:
    case WARLOCK_ELDRITCH_DOOM:
    case WARLOCK_HIDEOUS_BLOW:
      if (GET_ELDRITCH_SHAPE(caster) == spellnum)
      {
        act("You stop using any eldritch shape at all", FALSE, caster, NULL, caster, TO_CHAR);
        GET_ELDRITCH_SHAPE(caster) = -1;
        break;
      }
      act("Your eldritch blasts will be in that form going forward.", FALSE, caster, NULL, caster,
          TO_CHAR);
      GET_ELDRITCH_SHAPE(caster) = spellnum;
      break;
    case WARLOCK_DRAINING_BLAST:
    case WARLOCK_FRIGHTFUL_BLAST:
    case WARLOCK_BESHADOWED_BLAST:
    case WARLOCK_BRIMSTONE_BLAST:
    case WARLOCK_HELLRIME_BLAST:
    case WARLOCK_BEWITCHING_BLAST:
    case WARLOCK_NOXIOUS_BLAST:
    case WARLOCK_VITRIOLIC_BLAST:
    case WARLOCK_BINDING_BLAST:
    case WARLOCK_UTTERDARK_BLAST:
      if (GET_ELDRITCH_ESSENCE(caster) == spellnum)
      {
        act("You stop using any eldritch essence at all", FALSE, caster, NULL, caster, TO_CHAR);
        GET_ELDRITCH_ESSENCE(caster) = -1;
        break;
      }
      act("Your eldritch blasts will be in that essence going forward.", FALSE, caster, NULL,
          caster, TO_CHAR);
      GET_ELDRITCH_ESSENCE(caster) = spellnum;
      break;
    default:
      break;
    } /* end manual spells */

  /* finished routine handling, now we have some code to engage */

  /* NOTE:  this requires a victim, so AoE effects have another
similar method added -zusuk */
  if (SINFO.violent && cvict && GET_POS(cvict) == POS_STANDING && !FIGHTING(cvict) &&
      spellnum != SPELL_CHARM && spellnum != SPELL_CHARM_ANIMAL &&
      spellnum != SPELL_CHARM_MONSTER && spellnum != SPELL_DOMINATE_PERSON)
  {
    if (cvict != caster && IN_ROOM(cvict) == IN_ROOM(caster))
    { // funny results from potions/scrolls
      if (GET_POS(caster) > POS_STUNNED && (FIGHTING(caster) == NULL))
        set_fighting(caster, cvict);
      if (GET_POS(cvict) > POS_STUNNED && (FIGHTING(cvict) == NULL))
      {
        set_fighting(cvict, caster);
      }
    }
  }

  // Always set to zero after applying dc_bonus. We do this here so that AoE spells
  // will give the dc bonus to all targets, not just the first, which occurred when it
  // was removed in savingthrow
  GET_DC_BONUS(caster) = 0;

  /* Wizard Controller Perk: Defensive Casting - +4 AC for 1 round after casting */
  if (!IS_NPC(caster) && has_perk(caster, PERK_WIZARD_DEFENSIVE_CASTING))
  {
    activate_defensive_casting(caster);
  }

  if (!IS_NPC(caster) && casttype == CAST_SPELL)
  {
    if (spellnum == SPELL_REGENERATION && HAS_FEAT(caster, FEAT_AASIMAR_HEALING_HANDS) &&
        daily_uses_remaining(caster, FEAT_AASIMAR_HEALING_HANDS) > 0)
      start_daily_use_cooldown(caster, FEAT_AASIMAR_HEALING_HANDS);
    else if (spellnum == SPELL_DAYLIGHT && HAS_FEAT(caster, FEAT_AASIMAR_LIGHT_BEARER) &&
             daily_uses_remaining(caster, FEAT_AASIMAR_LIGHT_BEARER) > 0)
      start_daily_use_cooldown(caster, FEAT_AASIMAR_LIGHT_BEARER);
  }

  return (1);
}

/* mag_objectmagic: This is the entry-point for all magic items.  This should
 * only be called by the 'quaff', 'use', 'recite', etc. routines.
 * For reference, object values 0-3:
 * staff  - [0]	level	[1] max charges	[2] num charges	[3] spell num
 * wand   - [0]	level	[1] max charges	[2] num charges	[3] spell num
 * scroll - [0]	level	[1] spell num   [2] spell num	[3] spell num
 * potion - [0] level	[1] spell num   [2] spell num   [3] spell num
 * Staves and wands will default to level 14 if the level is not specified; the
 * DikuMUD format did not specify staff and wand levels in the world files */
void mag_objectmagic(struct char_data *ch, struct obj_data *obj, char *argument)
{
  char arg[MAX_INPUT_LENGTH] = {'\0'};
  char metamagic_desc[MAX_INPUT_LENGTH] = {'\0'};
  int i, k, metamagic = 0, charges_needed;
  struct char_data *tch = NULL, *next_tch;
  struct obj_data *tobj = NULL;
  int potion_level = GET_OBJ_VAL(obj, 0);
  char *temp_argument = argument;

  /* Source-only summoning wands retain their charge on denied admission. */
  if (GET_OBJ_TYPE(obj) == ITEM_WAND && GET_OBJ_VAL(obj, 3) == SPELL_CALL_LYCANTHROPE &&
      !can_call_lycanthrope(ch))
  {
    send_to_char(ch, "No lycanthrope is available or you cannot control another one.\r\n");
    return;
  }

  /* Parse metamagic first if the character has the appropriate feat */
  if (GET_OBJ_TYPE(obj) == ITEM_WAND || GET_OBJ_TYPE(obj) == ITEM_STAFF)
  {
    if (HAS_FEAT(ch, FEAT_METAMAGIC_SCIENCE))
    {
      metamagic = parse_metamagic_for_consumables(ch, &temp_argument, GET_OBJ_VAL(obj, 3),
                                                  GET_OBJ_TYPE(obj));
      if (metamagic < 0)
      {
        return; /* Error message already sent */
      }
      if (metamagic > 0)
      {
        get_metamagic_description(metamagic, metamagic_desc, sizeof(metamagic_desc));
      }
    }
  }
  else if (GET_OBJ_TYPE(obj) == ITEM_SCROLL || GET_OBJ_TYPE(obj) == ITEM_POTION)
  {
    if (HAS_FEAT(ch, FEAT_IMPROVED_METAMAGIC_SCIENCE))
    {
      metamagic = parse_metamagic_for_consumables(ch, &temp_argument, GET_OBJ_VAL(obj, 1),
                                                  GET_OBJ_TYPE(obj));
      if (metamagic < 0)
      {
        return; /* Error message already sent */
      }
      if (metamagic > 0)
      {
        get_metamagic_description(metamagic, metamagic_desc, sizeof(metamagic_desc));

        /* For scrolls and potions, require Use Magic Device check */
        int umd_dc = calculate_metamagic_scroll_dc(consumable_spell_circle(ch, GET_OBJ_VAL(obj, 1)),
                                                   metamagic);

        if (!skill_check(ch, ABILITY_USE_MAGIC_DEVICE, umd_dc))
        {
          send_to_char(ch,
                       "You fail to properly activate the metamagic effects (DC %d Use Magic "
                       "Device check failed).\r\n",
                       umd_dc);
          return;
        }
        else
        {
          send_to_char(ch, "You successfully channel metamagic into the item!\r\n");
        }
      }
    }
  }

  /* Metamagic on a wand or staff spends one extra charge per level it adds */
  charges_needed = 1 + calculate_metamagic_charge_cost(metamagic, 0);

  one_argument(temp_argument, arg, sizeof(arg));

  k = generic_find(arg, FIND_CHAR_ROOM | FIND_OBJ_INV | FIND_OBJ_ROOM | FIND_OBJ_EQUIP, ch, &tch,
                   &tobj);

  switch (GET_OBJ_TYPE(obj))
  {
  case ITEM_STAFF:
    act("You tap $p three times on the ground.", FALSE, ch, obj, 0, TO_CHAR);
    if (obj->action_description)
      act(obj->action_description, FALSE, ch, obj, 0, TO_ROOM);
    else
      act("$n taps $p three times on the ground.", FALSE, ch, obj, 0, TO_ROOM);

    if (GET_OBJ_VAL(obj, 2) <= 0 && APOTHEOSIS_SLOTS(ch) < 3)
    {
      send_to_char(ch, "It seems powerless.\r\n");
      act("Nothing seems to happen.", FALSE, ch, obj, 0, TO_ROOM);
    }
    else if (GET_OBJ_VAL(obj, 2) < charges_needed && APOTHEOSIS_SLOTS(ch) < 3)
      send_to_char(ch, "It does not hold enough charges for that (needs %d, has %d).\r\n",
                   charges_needed, GET_OBJ_VAL(obj, 2));
    else
    {
      if (APOTHEOSIS_SLOTS(ch) >= 3)
      {
        APOTHEOSIS_SLOTS(ch) -= 3;
        send_to_char(ch, "You power the staff with your focused arcane energy!\r\n");
      }
      else
      {
        GET_OBJ_VAL(obj, 2) -= charges_needed;
      }
      USE_STANDARD_ACTION(ch);

      /* Level to cast spell at. */
      k = GET_OBJ_VAL(obj, 0) ? GET_OBJ_VAL(obj, 0) : DEFAULT_STAFF_LVL;

      /* Area/mass spells on staves can cause crashes. So we use special cases
       * for those spells spells here. */
      if (HAS_SPELL_ROUTINE(GET_OBJ_VAL(obj, 3), MAG_MASSES | MAG_AREAS))
      {
        for (i = 0, tch = world[IN_ROOM(ch)].people; tch; tch = tch->next_in_room)
          i++;
        while (i-- > 0)
          call_magic(ch, NULL, NULL, GET_OBJ_VAL(obj, 3), metamagic, k, CAST_STAFF);
      }
      else
      {
        for (tch = world[IN_ROOM(ch)].people; tch; tch = next_tch)
        {
          next_tch = tch->next_in_room;
          if (spell_info[GET_OBJ_VAL(obj, 3)].violent)
          {
            if (!is_player_grouped(ch, tch))
              call_magic(ch, tch, NULL, GET_OBJ_VAL(obj, 3), metamagic, k, CAST_STAFF);
          }
          else
          {
            if (is_player_grouped(ch, tch))
              call_magic(ch, tch, NULL, GET_OBJ_VAL(obj, 3), metamagic, k, CAST_STAFF);
          }
        }
      }
    }
    break;
  case ITEM_WAND:
    if (k == FIND_CHAR_ROOM)
    {
      if (tch == ch)
      {
        act("You point $p at yourself.", FALSE, ch, obj, 0, TO_CHAR);
        act("$n points $p at $mself.", FALSE, ch, obj, 0, TO_ROOM);
      }
      else
      {
        act("You point $p at $N.", FALSE, ch, obj, tch, TO_CHAR);
        if (obj->action_description)
          act(obj->action_description, FALSE, ch, obj, tch, TO_ROOM);
        else
          act("$n points $p at $N.", TRUE, ch, obj, tch, TO_ROOM);
      }
    }
    else if (tobj != NULL)
    {
      act("You point $p at $P.", FALSE, ch, obj, tobj, TO_CHAR);
      if (obj->action_description)
        act(obj->action_description, FALSE, ch, obj, tobj, TO_ROOM);
      else
        act("$n points $p at $P.", TRUE, ch, obj, tobj, TO_ROOM);
    }
    else if (IS_SET(spell_info[GET_OBJ_VAL(obj, 3)].routines, MAG_AREAS | MAG_MASSES))
    {
      /* Wands with area spells don't need to be pointed. */
      act("You point $p outward.", FALSE, ch, obj, NULL, TO_CHAR);
      act("$n points $p outward.", TRUE, ch, obj, NULL, TO_ROOM);
    }
    else
    {
      act("At what should $p be pointed?", FALSE, ch, obj, NULL, TO_CHAR);
      return;
    }

    if (GET_OBJ_VAL(obj, 2) <= 0 && APOTHEOSIS_SLOTS(ch) < 3)
    {
      send_to_char(ch, "It seems powerless.\r\n");
      act("Nothing seems to happen.", FALSE, ch, obj, 0, TO_ROOM);
      return;
    }
    if (GET_OBJ_VAL(obj, 2) < charges_needed && APOTHEOSIS_SLOTS(ch) < 3)
    {
      send_to_char(ch, "It does not hold enough charges for that (needs %d, has %d).\r\n",
                   charges_needed, GET_OBJ_VAL(obj, 2));
      return;
    }
    if (APOTHEOSIS_SLOTS(ch) >= 3)
    {
      APOTHEOSIS_SLOTS(ch) -= 3;
      send_to_char(ch, "You power the wand with your focused arcane energy!\r\n");
    }
    else
    {
      GET_OBJ_VAL(obj, 2) -= charges_needed;
    }
    USE_STANDARD_ACTION(ch);

    if (GET_OBJ_VAL(obj, 0))
      call_magic(ch, tch, tobj, GET_OBJ_VAL(obj, 3), metamagic, GET_OBJ_VAL(obj, 0), CAST_WAND);
    else
      call_magic(ch, tch, tobj, GET_OBJ_VAL(obj, 3), metamagic, DEFAULT_WAND_LVL, CAST_WAND);
    break;
  case ITEM_SCROLL:
    if (*arg)
    {
      if (!k)
      {
        act("There is nothing to here to affect with $p.", FALSE, ch, obj, NULL, TO_CHAR);
        return;
      }
    }
    else
      tch = ch;

    /* AOO */
    if (FIGHTING(ch))
      attack_of_opportunity(FIGHTING(ch), ch, 0);

    act("You recite $p which dissolves.", TRUE, ch, obj, 0, TO_CHAR);
    if (obj->action_description)
      act(obj->action_description, FALSE, ch, obj, tch, TO_ROOM);
    else
      act("$n recites $p.", FALSE, ch, obj, NULL, TO_ROOM);

    USE_STANDARD_ACTION(ch);

    for (i = 1; i <= 3; i++)
      if (call_magic(ch, tch, tobj, GET_OBJ_VAL(obj, i), metamagic, GET_OBJ_VAL(obj, 0),
                     CAST_SCROLL) <= 0)
        break;

    if (obj != NULL)
      extract_obj(obj);
    break;
  case ITEM_POTION:

    tch = ch;

    /*  AOO */
    if (FIGHTING(ch))
      attack_of_opportunity(FIGHTING(ch), ch, 0);

    if (!consume_otrigger(obj, ch, OCMD_QUAFF)) /* check trigger */
      return;

    act("You quaff $p.", FALSE, ch, obj, NULL, TO_CHAR);
    if (obj->action_description)
      act(obj->action_description, FALSE, ch, obj, NULL, TO_ROOM);
    else
      act("$n quaffs $p.", TRUE, ch, obj, NULL, TO_ROOM);

    USE_MOVE_ACTION(ch);

    if (KNOWS_DISCOVERY(ch, ALC_DISC_ENHANCE_POTION) &&
        potion_level < CLASS_LEVEL(ch, CLASS_ALCHEMIST))
      potion_level = CLASS_LEVEL(ch, CLASS_ALCHEMIST);

    for (i = 1; i <= 3; i++)
      if (call_magic(ch, ch, NULL, GET_OBJ_VAL(obj, i), metamagic, potion_level, CAST_POTION) <= 0)
        break;

    if (obj != NULL)
      extract_obj(obj);
    break;
  default:
    log("SYSERR: Unknown object_type %d in mag_objectmagic.", GET_OBJ_TYPE(obj));
    break;
  }
}

void resetCastingData(struct char_data *ch)
{
  bool was_casting;
  struct primary_activity_snapshot activity;

  if (ch == NULL)
    return;
  if (primary_activity_snapshot(ch, &activity) && activity.type == PRIMARY_ACTIVITY_CASTING)
  {
    (void)primary_activity_cancel(ch, PRIMARY_ACTIVITY_END_COMMAND, false);
    return;
  }
  was_casting = IS_CASTING(ch);
  IS_CASTING(ch) = FALSE;
  CASTING_TIME(ch) = 0;
  CASTING_TIME_MAX(ch) = 0;
  CASTING_SPELLNUM(ch) = 0;
  ch->char_specials.summon_choice_spell = 0;
  ch->char_specials.summon_choice = 0;
  CASTING_TCH(ch) = NULL;
  CASTING_TOBJ(ch) = NULL;
  GET_AUGMENT_PSP(ch) = 0;
  GET_DC_BONUS(ch) = 0; // another redundancy, but doesn't hurt.  Also removed in mag_saving_throws
  if (was_casting)
    active_world_reconsider_character(ch);
}

static void interrupt_casting(struct char_data *ch, enum primary_activity_end_reason reason)
{
  struct primary_activity_snapshot snapshot;

  if (primary_activity_snapshot(ch, &snapshot) && snapshot.type == PRIMARY_ACTIVITY_CASTING)
    (void)primary_activity_cancel(ch, reason, false);
  else
    resetCastingData(ch);
}

static int castingCheckOk(struct char_data *ch)
{
  int spellnum = CASTING_SPELLNUM(ch);
  int metamagic = CASTING_METAMAGIC(ch);
  bool still_spell = false;

  if (IS_SET(metamagic, METAMAGIC_STILL) ||
      (HAS_FEAT(ch, FEAT_AUTOMATIC_SILENT_SPELL) &&
       compute_spells_circle(ch, GET_CASTING_CLASS(ch), spellnum, metamagic, 0) <= 3))
    still_spell = true;

  if (DEAD(ch))
  {
    interrupt_casting(ch, PRIMARY_ACTIVITY_END_DIED);
    return 0;
  }

  /* position check */
  if (GET_POS(ch) <= POS_SITTING && !still_spell)
  {
    act("$n is unable to continue $s spell in $s current position!", FALSE, ch, 0, 0, TO_ROOM);
    send_to_char(
        ch, "You are unable to continue your spell in your current position! (spell aborted)\r\n");
    interrupt_casting(ch, PRIMARY_ACTIVITY_END_RECHECK_FAILED);
    return 0;
  }

  /* target object available (room target) ? */
  if (CASTING_TOBJ(ch) && CASTING_TOBJ(ch)->in_room != ch->in_room &&
      !IS_SET(SINFO.targets, TAR_OBJ_WORLD | TAR_OBJ_INV))
  {
    act("$n is unable to continue $s spell!", FALSE, ch, 0, 0, TO_ROOM);
    send_to_char(ch, "You are unable to find the object for your spell! (spell aborted)\r\n");
    interrupt_casting(ch, PRIMARY_ACTIVITY_END_TARGET_LOST);
    return 0;
  }

  /* target character available? can add long ranged spells here like lightning bolt */
  if (CASTING_TCH(ch))
  {
    /* Character extraction is deferred until the heartbeat cleanup pass. The
     * extraction prepass clears every CASTING_TCH reference before freeing a
     * target, so the pointer is safe to inspect here without scanning the
     * entire world for every casting tick. */
    if (DEAD(CASTING_TCH(ch)))
    {
      act("$n is unable to continue $s spell!", FALSE, ch, 0, 0, TO_ROOM);
      send_to_char(ch, "Your target has vanished! (spell aborted)\r\n");
      interrupt_casting(ch, PRIMARY_ACTIVITY_END_TARGET_LOST);
      return 0;
    }

    /* Now safe to check the room */
    if (CASTING_TCH(ch)->in_room != ch->in_room && !IS_SET(SINFO.targets, TAR_CHAR_WORLD))
    {
      act("$n is unable to continue $s spell!", FALSE, ch, 0, 0, TO_ROOM);
      send_to_char(ch, "You are unable to find the target for your spell! (spell aborted)\r\n");
      interrupt_casting(ch, PRIMARY_ACTIVITY_END_TARGET_LOST);
      return 0;
    }
  }

  if (AFF_FLAGGED(ch, AFF_NAUSEATED) && !still_spell)
  {
    send_to_char(ch, "You are too nauseated to continue casting!\r\n");
    act("$n seems to be too nauseated to continue casting!", TRUE, ch, 0, 0, TO_ROOM);
    interrupt_casting(ch, PRIMARY_ACTIVITY_END_RECHECK_FAILED);
    return (0);
  }

  if ((AFF_FLAGGED(ch, AFF_DAZED) || AFF_FLAGGED(ch, AFF_STUN) || AFF_FLAGGED(ch, AFF_PARALYZED) ||
       char_has_mud_event(ch, eSTUNNED)) &&
      !still_spell)
  {
    send_to_char(ch, "You are unable to continue casting!\r\n");
    act("$n seems to be unable to continue casting!", TRUE, ch, 0, 0, TO_ROOM);
    interrupt_casting(ch, PRIMARY_ACTIVITY_END_RECHECK_FAILED);
    return (0);
  }

  /* made it! */
  return 1;
}

static void apply_bard_heightened_harmony(struct char_data *ch)
{
  struct affected_type af;

  if (ch == NULL || IS_NPC(ch) || GET_CASTING_CLASS(ch) != CLASS_BARD ||
      CASTING_METAMAGIC(ch) == METAMAGIC_NONE || !has_bard_heightened_harmony(ch))
    return;

  new_affect(&af);
  af.spell = AFFECT_BARD_HEIGHTENED_HARMONY;
  af.duration = 10; /* One real minute at six seconds per affect round. */
  af.location = APPLY_SKILL;
  af.specific = ABILITY_PERFORM;
  af.modifier = get_bard_heightened_harmony_perform_bonus(ch);
  af.bonus_type = BONUS_TYPE_COMPETENCE;
  affect_join(ch, &af, FALSE, FALSE, FALSE, FALSE);
  send_to_char(ch, "\tCYour metamagic resonates, heightening your performance! (+%d)\tn\r\n",
               af.modifier);
}

static void apply_bard_symphonic_resonance(struct char_data *ch, int spellnum, bool was_performing)
{
  struct char_data *tch;
  struct char_data *next_tch;
  struct affected_type af;
  int duration;
  int save_level;
  int affected_count;

  if (ch == NULL || IS_NPC(ch) || GET_CASTING_CLASS(ch) != CLASS_BARD || !was_performing ||
      !has_bard_symphonic_resonance(ch) || spellnum <= 0 || spellnum >= NUM_SPELLS ||
      (spell_info[spellnum].schoolOfMagic != ENCHANTMENT &&
       spell_info[spellnum].schoolOfMagic != ILLUSION))
    return;

  duration = get_bard_symphonic_resonance_daze_duration(ch);
  if (duration <= 0 || IN_ROOM(ch) == NOWHERE)
    return;

  save_level = MAX(1, CLASS_LEVEL(ch, CLASS_BARD) / 2 + GET_CHA_BONUS(ch));
  affected_count = 0;
  for (tch = world[IN_ROOM(ch)].people; tch; tch = next_tch)
  {
    next_tch = tch->next_in_room;
    if (!aoeOK(ch, tch, spellnum) || is_immune_mind_affecting(ch, tch, FALSE) ||
        savingthrow_full(ch, tch, SAVING_WILL, 0, CAST_INNATE, save_level, ENCHANTMENT,
                         AFFECT_BARD_SYMPHONIC_RESONANCE))
      continue;

    new_affect(&af);
    af.spell = AFFECT_BARD_SYMPHONIC_RESONANCE;
    af.duration = duration;
    SET_BIT_AR(af.bitvector, AFF_DAZED);
    affect_join(tch, &af, FALSE, FALSE, FALSE, FALSE);
    send_to_char(tch, "\tMThe symphonic resonance dazes you!\tn\r\n");
    affected_count++;
  }

  if (affected_count > 0)
    send_to_char(ch, "\tCYour spell resonates through the room, dazing nearby enemies!\tn\r\n");
}

static void prepare_bard_spell_perks(struct char_data *ch, bool *trigger_symphonic)
{
  static unsigned long next_crescendo_cast_serial = 1;
  bool trigger_crescendo;

  if (trigger_symphonic != NULL)
    *trigger_symphonic = FALSE;
  if (ch == NULL)
    return;

  GET_CRESCENDO_CAST_SERIAL(ch) = 0;

  trigger_crescendo = !IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_BARD && IS_PERFORMING(ch) &&
                      has_bard_crescendo(ch) && GET_CRESCENDO_USED(ch) == 0;
  if (trigger_symphonic != NULL)
    *trigger_symphonic = !IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_BARD && IS_PERFORMING(ch) &&
                         has_bard_symphonic_resonance(ch);
  GET_MAESTRA_CAST(ch) = !IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_BARD && IS_PERFORMING(ch) &&
                         has_bard_spellsong_maestra(ch);

  /* Ordinary bard spellcasting stops every song; Harmonic Casting preserves them. */
  handle_bardic_spell_performance(ch);

  if (trigger_crescendo)
  {
    GET_CRESCENDO_USED(ch) = 1;
    GET_CRESCENDO_DICE(ch) = get_bard_crescendo_sonic_damage(ch);
    GET_CRESCENDO_DC(ch) = get_bard_crescendo_dc_bonus(ch);
    GET_CRESCENDO_CAST_SERIAL(ch) = next_crescendo_cast_serial++;
    if (next_crescendo_cast_serial == 0)
      next_crescendo_cast_serial = 1;
    send_to_char(ch, "\tYYour spell reaches a crescendo of power!\tn\r\n");
  }
}

static void apply_bard_successful_spell_perks(struct char_data *ch, int spellnum,
                                              bool trigger_symphonic)
{
  apply_bard_heightened_harmony(ch);
  apply_bard_symphonic_resonance(ch, spellnum, trigger_symphonic);
}

static void complete_bard_spell_perks(struct char_data *ch, int spellnum, bool trigger_symphonic,
                                      int magic_result)
{
  if (magic_result != 0)
    apply_bard_successful_spell_perks(ch, spellnum, trigger_symphonic);
}

static void clear_bard_spell_perks(struct char_data *ch)
{
  if (ch == NULL)
    return;

  GET_CRESCENDO_DICE(ch) = 0;
  GET_CRESCENDO_DC(ch) = 0;
  GET_CRESCENDO_CAST_SERIAL(ch) = 0;
  GET_MAESTRA_CAST(ch) = 0;
}

#ifdef LUMINARI_CUTEST
void test_prepare_bard_spell_perks(struct char_data *ch, bool *trigger_symphonic)
{
  prepare_bard_spell_perks(ch, trigger_symphonic);
}

void test_complete_bard_spell_perks(struct char_data *ch, int spellnum, bool trigger_symphonic,
                                    int magic_result)
{
  complete_bard_spell_perks(ch, spellnum, trigger_symphonic, magic_result);
}

void test_clear_bard_spell_perks(struct char_data *ch)
{
  clear_bard_spell_perks(ch);
}
#endif

/* moment of completion of spell casting */
static void finishCasting(struct char_data *ch)
{
  bool trigger_symphonic;

  if (CASTING_SPELLNUM(ch) > 0 && CASTING_SPELLNUM(ch) < NUM_SPELLS)
  {
    if (!IS_NPC(ch) && HAS_FEAT(ch, FEAT_EMPOWERED_MAGIC))
      GET_DC_BONUS(ch) += 2 * HAS_FEAT(ch, FEAT_EMPOWERED_MAGIC);
    if (!IS_NPC(ch) && get_inquisitor_supremacy_bonus(ch) > 0)
      GET_DC_BONUS(ch) += get_inquisitor_supremacy_bonus(ch);
  }
  else if (CASTING_SPELLNUM(ch) >= PSIONIC_POWER_START && CASTING_SPELLNUM(ch) <= PSIONIC_POWER_END)
  {
    if (!IS_NPC(ch) && HAS_FEAT(ch, FEAT_EMPOWERED_PSIONICS))
      GET_DC_BONUS(ch) += HAS_FEAT(ch, FEAT_EMPOWERED_PSIONICS);
    if (affected_by_spell(ch, PSIONIC_ABILITY_PSIONIC_FOCUS))
    {
      GET_DC_BONUS(ch) += 1;
      if (HAS_FEAT(ch, FEAT_PSIONIC_ENDOWMENT))
        GET_DC_BONUS(ch) += 3;
    }
  }

  if (GET_CASTING_CLASS(ch) == CLASS_SHADOWDANCER)
  {
    if (CASTING_SPELLNUM(ch) == SPELL_MIRROR_IMAGE)
    {
      start_daily_use_cooldown(ch, FEAT_SHADOW_ILLUSION);
    }
    else if (CASTING_SPELLNUM(ch) == SPELL_SHADOW_JUMP)
    {
      start_daily_use_cooldown(ch, FEAT_SHADOW_JUMP);
    }
    else if (spell_info[CASTING_SPELLNUM(ch)].schoolOfMagic == CONJURATION)
    {
      start_daily_use_cooldown(ch, FEAT_SHADOW_CALL);
    }
    else if (spell_info[CASTING_SPELLNUM(ch)].schoolOfMagic == EVOCATION)
    {
      start_daily_use_cooldown(ch, FEAT_SHADOW_POWER);
    }
  }

  say_spell(ch, CASTING_SPELLNUM(ch), CASTING_TCH(ch), CASTING_TOBJ(ch), FALSE);

  prepare_bard_spell_perks(ch, &trigger_symphonic);

  /* Consume metamagic reduction use if applicable */
  if (!IS_NPC(ch) && CASTING_METAMAGIC(ch) != 0)
  {
    use_metamagic_reduction(ch);
  }

  send_to_char(ch, "You %s...",
               CASTING_CLASS(ch) == CLASS_ALCHEMIST
                   ? "complete the extract"
                   : (CASTING_CLASS(ch) == CLASS_PSIONICIST ? "complete your manifestation"
                                                            : "complete your spell"));

  // exp gained for casting spells
  int spell_circle = spell_info[CASTING_SPELLNUM(ch)].min_level[CASTING_CLASS(ch)];
  int exp_to_give = GET_LEVEL(ch) * spell_circle * 50;
  if (CONFIG_SPELL_CAST_EXP_OPTION == 1) // reduced exp
    exp_to_give /= 2;
  else if (CONFIG_SPELL_CAST_EXP_OPTION == 2) // no exp
    exp_to_give = 0;

  if (FIGHTING(ch) && !IS_NPC(ch) && exp_to_give > 0)
  {
    award_experience(ch, exp_to_give, AWARD_EXP_MODE_DAMAGE);
  }

  int final_metamagic = CASTING_METAMAGIC(ch);

  if (can_mastermind_power(ch, CASTING_SPELLNUM(ch)))
  {
    manifest_mastermind_power(ch);
  }
  else
  {
    int casting_level;
    int magic_result;
    const int spellnum = CASTING_SPELLNUM(ch);

    /* Master Alchemist: 10% chance to maximize extracts */
    if (!IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_ALCHEMIST &&
        has_alchemist_master_alchemist(ch) && !IS_SET(final_metamagic, METAMAGIC_MAXIMIZE) &&
        rand_number(1, 100) <= 10)
    {
      SET_BIT(final_metamagic, METAMAGIC_MAXIMIZE);
      send_to_char(ch, "\tM[Your mastery produces a perfectly maximized extract!]\tn\r\n");
    }

    /* Concentrated Essence: 20% chance to empower extracts */
    if (!IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_ALCHEMIST &&
        has_alchemist_concentrated_essence(ch) && !IS_SET(final_metamagic, METAMAGIC_EMPOWER) &&
        can_spell_be_empowered(spellnum) && rand_number(1, 100) <= 20)
    {
      SET_BIT(final_metamagic, METAMAGIC_EMPOWER);
      send_to_char(ch, "\tY[Your extract is concentrated and empowered!]\tn\r\n");
    }

    /* Persistent Extraction: 20% chance to extend extracts */
    if (!IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_ALCHEMIST &&
        has_alchemist_persistent_extraction(ch) && !IS_SET(final_metamagic, METAMAGIC_EXTEND) &&
        can_spell_be_extended(spellnum) && rand_number(1, 100) <= 20)
    {
      SET_BIT(final_metamagic, METAMAGIC_EXTEND);
      send_to_char(ch, "\tY[Your extract persists longer than expected!]\tn\r\n");
    }

    if (isPaleMasterMagic(ch, spellnum))
      casting_level = necromancer_summon_caster_level(ch, spellnum);
    else
      casting_level =
          (CASTING_CLASS(ch) == CLASS_PSIONICIST) ? GET_PSIONIC_LEVEL(ch) : CASTER_LEVEL(ch);
    if (CASTING_CLASS(ch) == CLASS_BARD)
      casting_level += get_bard_spellsong_maestra_caster_bonus(ch);

    magic_result = call_magic(ch, CASTING_TCH(ch), CASTING_TOBJ(ch), spellnum, final_metamagic,
                              casting_level, CAST_SPELL);

    complete_bard_spell_perks(ch, spellnum, trigger_symphonic, magic_result);

    /* Psionicist Telepathic Control Tier I mechanics */
    if (!IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_PSIONICIST && is_spellnum_psionic(spellnum))
    {
      /* Telepathy-only perks */
      if (psionic_powers[spellnum].power_type == TELEPATHY)
      {
        /* Suggestion Primer: extend Telepathy MAG_AFFECTS duration on target by +1 round */
        if (CASTING_TCH(ch))
        {
          apply_psionic_suggestion_primer(ch, CASTING_TCH(ch), spellnum, SINFO.routines);
        }
        /* Focus Channeling: regain 1 PSP once per round when Telepathy hits */
        apply_psionic_focus_channeling(ch);
      }
    }

    /* Healing Extraction: heal user when extract is used */
    if (!IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_ALCHEMIST &&
        has_alchemist_healing_extraction(ch))
    {
      int heal_amount = get_alchemist_healing_extraction_amount(ch);
      if (heal_amount > 0)
      {
        GET_HIT(ch) = MIN(GET_MAX_HIT(ch), GET_HIT(ch) + heal_amount);
        send_to_char(ch, "\tG[Your extract's energy heals you for %d HP!]\tn\r\n", heal_amount);
      }
    }

    /* Discovery Extraction: 10% chance for stacking INT buff */
    if (!IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_ALCHEMIST &&
        has_alchemist_discovery_extraction(ch) && rand_number(1, 100) <= 10)
    {
      struct affected_type af;
      struct affected_type *current_discovery = NULL;
      struct affected_type *hjp = NULL;
      int current_bonus = 0;

      /* Search for existing Discovery Extraction affect */
      for (hjp = ch->affected; hjp; hjp = hjp->next)
      {
        if (hjp->spell == AFFECT_ALCHEMIST_DISCOVERY_EXTRACTION)
        {
          current_discovery = hjp;
          current_bonus = hjp->modifier;
          break;
        }
      }

      if (current_bonus < 10)
      {
        /* Remove old affect if exists */
        if (current_discovery)
          affect_from_char(ch, AFFECT_ALCHEMIST_DISCOVERY_EXTRACTION);

        /* Apply new stacking buff */
        new_affect(&af);
        af.spell = AFFECT_ALCHEMIST_DISCOVERY_EXTRACTION;
        af.duration = 120; /* 2 minutes */
        af.location = APPLY_INT;
        af.modifier = current_bonus + 1;
        af.bonus_type = BONUS_TYPE_INSIGHT;
        affect_to_char(ch, &af);

        send_to_char(ch, "\tC[Your extract sparks a discovery! INT +%d]\tn\r\n", af.modifier);
      }
    }

    /* Alchemical Compatibility: auto-apply to alchemist party members */
    if (!IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_ALCHEMIST &&
        has_alchemist_alchemical_compatibility(ch) && CASTING_TCH(ch) && GROUP(ch) &&
        !SINFO.violent)
    {
      struct char_data *ally = NULL, *ally_next = NULL;
      bool found_alchemist = FALSE;

      for (ally = world[IN_ROOM(ch)].people; ally; ally = ally_next)
      {
        ally_next = ally->next_in_room;

        /* Skip original target, non-party, and non-alchemists */
        if (ally == CASTING_TCH(ch) || GROUP(ally) != GROUP(ch) || IS_NPC(ally))
          continue;
        if (CLASS_LEVEL(ally, CLASS_ALCHEMIST) <= 0)
          continue;

        found_alchemist = TRUE;
        call_magic(ch, ally, CASTING_TOBJ(ch), spellnum, final_metamagic,
                   (CASTING_CLASS(ch) == CLASS_PSIONICIST) ? GET_PSIONIC_LEVEL(ch)
                                                           : CASTER_LEVEL(ch),
                   CAST_SPELL);
      }

      if (found_alchemist)
        send_to_char(ch, "\tC[Your extract's alchemical compatibility shares it with fellow "
                         "alchemists!]\tn\r\n");
    }

    /* Resonant Extract: small chance to echo the extract onto grouped allies in the room */
    if (!IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_ALCHEMIST &&
        has_alchemist_resonant_extract(ch))
    {
      struct char_data *ally = NULL, *ally_next = NULL;

      if (CASTING_TCH(ch) && GROUP(ch) && !SINFO.violent && rand_number(1, 100) <= 5)
      {
        send_to_char(ch, "\tC[Your extract resonates through your party!]\tn\r\n");
        for (ally = world[IN_ROOM(ch)].people; ally; ally = ally_next)
        {
          ally_next = ally->next_in_room;

          /* Share only with grouped allies in the same room, skip the original target */
          if (ally == CASTING_TCH(ch))
            continue;
          if (GROUP(ally) != GROUP(ch))
            continue;

          call_magic(ch, ally, CASTING_TOBJ(ch), spellnum, final_metamagic,
                     (CASTING_CLASS(ch) == CLASS_PSIONICIST) ? GET_PSIONIC_LEVEL(ch)
                                                             : CASTER_LEVEL(ch),
                     CAST_SPELL);
        }
      }
    }

    /* Eternal Extract: 5% chance to make extract last exactly 1 hour */
    if (!IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_ALCHEMIST &&
        has_alchemist_eternal_extract(ch))
    {
      if (rand_number(1, 100) <= 5 && CASTING_TCH(ch))
      {
        struct affected_type *hjp = NULL;

        /* Search for the extract spell just cast on the target */
        for (hjp = CASTING_TCH(ch)->affected; hjp; hjp = hjp->next)
        {
          /* Look for the spell that was just cast */
          if (hjp->spell == spellnum)
          {
            hjp->duration = 600; /* 1 hour = 600 ticks (10 ticks per minute in the system) */
            send_to_char(ch, "\tM[Your extract becomes eternal, lasting a full hour!]\tn\r\n");
            break;
          }
        }
      }
    }

    /* Quintessential Extraction: extract heals 10 HP and grants +10 max HP for 5 min (stacks to +100) */
    if (!IS_NPC(ch) && GET_CASTING_CLASS(ch) == CLASS_ALCHEMIST &&
        has_alchemist_quintessential_extraction(ch))
    {
      struct affected_type af;
      struct affected_type *current_quint = NULL;
      struct affected_type *hjp = NULL;
      int current_bonus = 0;

      if (CASTING_TCH(ch))
      {
        /* Heal 10 HP to target */
        GET_HIT(CASTING_TCH(ch)) = MIN(GET_MAX_HIT(CASTING_TCH(ch)), GET_HIT(CASTING_TCH(ch)) + 10);

        /* Search for existing Quintessential Extraction affect */
        for (hjp = CASTING_TCH(ch)->affected; hjp; hjp = hjp->next)
        {
          if (hjp->spell == AFFECT_ALCHEMIST_QUINTESSENTIAL_EXTRACTION)
          {
            current_quint = hjp;
            current_bonus = hjp->modifier;
            break;
          }
        }

        /* Cap at +100 max HP */
        if (current_bonus < 100)
        {
          int new_bonus = current_bonus + 10;
          if (new_bonus > 100)
            new_bonus = 100;

          /* Remove old affect if exists */
          if (current_quint)
            affect_from_char(CASTING_TCH(ch), AFFECT_ALCHEMIST_QUINTESSENTIAL_EXTRACTION);

          /* Apply new stacking buff */
          new_affect(&af);
          af.spell = AFFECT_ALCHEMIST_QUINTESSENTIAL_EXTRACTION;
          af.duration = 5; /* 5 minutes */
          af.location = APPLY_HIT;
          af.modifier = new_bonus;
          af.bonus_type = BONUS_TYPE_ALCHEMIST_QUINTESSENTIAL;
          affect_to_char(CASTING_TCH(ch), &af);

          send_to_char(CASTING_TCH(ch),
                       "\tG[You feel an alchemical essence enhancing your vitality, your max HP "
                       "increases by 10 (total: +%d)!]\tn\r\n",
                       new_bonus);
        }
      }
    }
  }

  if (affected_by_spell(ch, PSIONIC_ABILITY_DOUBLE_MANIFESTATION) &&
      CASTING_SPELLNUM(ch) >= PSIONIC_POWER_START && CASTING_SPELLNUM(ch) <= PSIONIC_POWER_END)
  {
    send_to_char(ch, "\tW[DOUBLE MANIFEST!]\tn");
    if (can_mastermind_power(ch, CASTING_SPELLNUM(ch)))
    {
      manifest_mastermind_power(ch);
    }
    else
    {
      call_magic(ch, CASTING_TCH(ch), CASTING_TOBJ(ch), CASTING_SPELLNUM(ch), final_metamagic,
                 (CASTING_CLASS(ch) == CLASS_PSIONICIST) ? GET_PSIONIC_LEVEL(ch) : CASTER_LEVEL(ch),
                 CAST_SPELL);
    }
    affect_from_char(ch, PSIONIC_ABILITY_DOUBLE_MANIFESTATION);
  }


  if (can_mastermind_power(ch, CASTING_SPELLNUM(ch)))
    affect_from_char(ch, PSIONIC_ABILITY_MASTERMIND);

  clear_bard_spell_perks(ch);
  resetCastingData(ch);
}

static long casting_activity_step(struct char_data *ch, void *target, void *context)
{
  int x, time_stopped = FALSE;
  char buf[MAX_INPUT_LENGTH] = {'\0'};
  int spellnum = CASTING_SPELLNUM(ch);

  (void)target;
  (void)context;

  // is he casting?
  if (!IS_CASTING(ch))
    return 0;

  // this spell time-stoppable?
  if (IS_AFFECTED(ch, AFF_TIME_STOPPED) && !SINFO.violent && !IS_SET(SINFO.routines, MAG_DAMAGE))
  {
    time_stopped = TRUE;
  }

  // still some time left to cast
  if ((CASTING_TIME(ch) > 0) && !time_stopped && (GET_LEVEL(ch) < LVL_STAFF || IS_NPC(ch)))
  {
    // checking positions, targets
    if (!castingCheckOk(ch))
      return 0;
    else
    {
      /* Display time left to finish spell with narrative progress (Phase 5) */
      {
        const char *action_word = NULL;
        const char *meta_desc = NULL;
        const char *progress_msg = NULL;
        const char *observer_msg = NULL;
        int school = NOSCHOOL;
        int progress_stage = 0;

        /* Determine appropriate action word based on casting class */
        if (CASTING_CLASS(ch) == CLASS_ALCHEMIST)
          action_word = "Preparing";
        else if (CASTING_CLASS(ch) == CLASS_PSIONICIST)
          action_word = "Manifesting";
        else
          action_word = "Casting";

        /* Get metamagic visual description */
        meta_desc = build_metamagic_progress_desc(ch, spellnum, CASTING_METAMAGIC(ch));

        /* Build the header line with action word, metamagic, and spell name */
        if (meta_desc != NULL && meta_desc[0] != '\0')
        {
          snprintf(buf, sizeof(buf), "%s: %s%s", action_word, meta_desc, SINFO.name);
        }
        else
        {
          snprintf(buf, sizeof(buf), "%s: %s", action_word, SINFO.name);
        }

        /* Add remaining time indicator (simple dots instead of asterisks) */
        strlcat(buf, " ", sizeof(buf));
        for (x = CASTING_TIME(ch); x > 0; x--)
          strlcat(buf, "\tW.\tn", sizeof(buf));
        strlcat(buf, "\r\n", sizeof(buf));
        send_to_char(ch, "%s", buf);

        /* Get school and calculate progress stage for narrative message */
        school = get_spell_school_index(spellnum);
        progress_stage = calculate_casting_progress_stage(CASTING_TIME_MAX(ch), CASTING_TIME(ch));

        /* Send school-specific narrative progress message to caster */
        progress_msg = get_school_progress_msg(school, progress_stage);
        if (progress_msg != NULL)
        {
          send_to_char(ch, "%s\r\n", progress_msg);
        }

        /* Send observer message to room (third-person narrative) */
        observer_msg = get_school_progress_observer_msg(school, progress_stage);
        if (observer_msg != NULL)
        {
          act(observer_msg, FALSE, ch, 0, 0, TO_ROOM);
        }

#ifdef CASTING_ENV_EFFECTS_ENABLED
        /* Phase 6: Environmental reactions for powerful spells */
        {
          int spell_circle = compute_spells_circle(ch, CASTING_CLASS(ch), spellnum, 0, 0);
          send_env_reaction(ch, spell_circle, school);
        }
#endif
      }

      if (spellnum > 0 && spellnum < NUM_SPELLS)
      {
        if (!IS_NPC(ch) && HAS_FEAT(ch, FEAT_QUICK_CHANT))
        {
          if (rand_number(0, 1))
          {
            CASTING_TIME(ch)--;
          }
        }
      }
      else if (spellnum >= PSIONIC_POWER_START && spellnum <= PSIONIC_POWER_END)
      {
        // add augment casting time adjustment

        // add above
        if (!IS_NPC(ch) && HAS_FEAT(ch, FEAT_QUICK_MIND))
        {
          if (rand_number(0, 1))
          {
            CASTING_TIME(ch)--;
          }
        }
        if (affected_by_spell(ch, PSIONIC_ABILITY_PSIONIC_FOCUS))
          CASTING_TIME(ch)--;
      }

      CASTING_TIME(ch)--;

      // chance quick chant bumped us to finish early
      if (CASTING_TIME(ch) <= 0)
      {
        // do all our checks
        if (!castingCheckOk(ch))
          return 0;

        return 0;
      }
      else
        return (10);
    }

    // spell needs to be completed now (casting time <= 0)
  }
  else
  {
    // do all our checks
    if (!castingCheckOk(ch))
      return 0;

    return 0;
  }
}

static bool casting_activity_recheck(struct char_data *ch, void *target, void *context)
{
  (void)target;
  (void)context;
  return IS_CASTING(ch) && castingCheckOk(ch);
}

static bool casting_activity_damage(struct char_data *ch,
                                    const struct domain_character_damaged *damage, void *context)
{
  (void)context;
  return casting_activity_recheck(ch, NULL, NULL) &&
         concentration_check(ch, CASTING_SPELLNUM(ch), damage->amount);
}

static void casting_activity_complete(struct char_data *ch, void *target, void *context)
{
  (void)target;
  (void)context;
  if (IS_CASTING(ch) && castingCheckOk(ch))
    finishCasting(ch);
}

static void casting_activity_ended(struct char_data *ch, enum primary_activity_end_reason reason,
                                   void *context)
{
  (void)context;
  if (reason == PRIMARY_ACTIVITY_END_TARGET_LOST)
    send_to_char(ch, "Your spell's target has vanished.\r\n");
  resetCastingData(ch);
}

/* All timed player and NPC casts use this single native activity owner. */
static bool start_casting_activity(struct char_data *ch)
{
  struct primary_activity_definition definition = {0};
  struct domain_entity_handle target = domain_event_character_handle(ch);

  if (CASTING_TCH(ch) != NULL)
    target = domain_event_character_handle(CASTING_TCH(ch));
  else if (CASTING_TOBJ(ch) != NULL)
    target = domain_event_object_handle(CASTING_TOBJ(ch));
  definition.type = PRIMARY_ACTIVITY_CASTING;
  definition.display_name = "casting";
  definition.total_steps = MAX(1, CASTING_TIME(ch));
  definition.step_interval = (long)(IS_NPC(ch) ? 2 : 1) * PASSES_PER_SEC;
  definition.wall_clock = true;
  definition.cannot_pause = true;
  definition.watch_target = true;
  definition.movement_response = PRIMARY_ACTIVITY_RESPONSE_CANCEL;
  definition.target_loss_response = PRIMARY_ACTIVITY_RESPONSE_CANCEL;
  /* Existing command admission remains authoritative for casting exceptions. */
  definition.command_response = PRIMARY_ACTIVITY_RESPONSE_IGNORE;
  definition.timed_step = casting_activity_step;
  definition.damage_check = casting_activity_damage;
  definition.recheck = casting_activity_recheck;
  definition.complete = casting_activity_complete;
  definition.ended = casting_activity_ended;
  return primary_activity_start(ch, target, &definition);
}

/* Scales a casting time to percent of itself, a percent below zero counting as zero.  Whole
 * ticks are kept and the fractional remainder becomes one more tick with that percent chance; no
 * roll is made when the remainder is zero. */
int scale_casting_time(int casting_time, int percent)
{
  int scaled = 0;

  if (percent < 0)
    percent = 0;
  scaled = casting_time * percent;
  casting_time = scaled / 100;
  if (scaled % 100 > 0 && rand_number(1, 100) <= scaled % 100)
    casting_time++;
  return casting_time;
}

/* cast_spell is used generically to cast any spoken spell, assuming we already
 * have the target char/obj and spell number.  It checks all restrictions,
 * prints the words, etc. Entry point for NPC casts.  Recommended entry point
 * for spells cast by NPCs via specprocs. */
int cast_spell(struct char_data *ch, struct char_data *tch, struct obj_data *tobj, int spellnum,
               int metamagic)
{
  if (ch == NULL)
    return 0;
  if (IS_CASTING(ch) || ch->primary_activity != NULL)
  {
    send_to_char(ch, "Finish or cancel your current activity before casting.\r\n");
    return 0;
  }
  if (has_elemental_summon_choices(spellnum) || spellnum == SPELL_SHAMBLER)
  {
    static const char *choices[] = {"air", "earth", "fire", "water"};
    mob_vnum summon =
        spellnum == SPELL_SHAMBLER ? PET_SHAMBLER : pet_summon_choice_mob(ch, spellnum);

    if (summon == NOBODY)
    {
      set_pet_summon_choice(ch, spellnum, choices[rand_number(0, 3)]);
      summon = pet_summon_choice_mob(ch, spellnum);
    }
    if (!can_add_summoned_followers(ch, summon, spellnum, 1))
    {
      send_to_char(ch, "Your chosen summon is unavailable or its control allowance is full.\r\n");
      return 0;
    }
  }
  if (spellnum == SPELL_MISLEAD &&
      (AFF_FLAGGED(ch, AFF_CHARM) ||
       !can_add_summoned_followers(ch, PET_MISLEAD_DECOY, spellnum, 1)))
  {
    send_to_char(ch, "Your illusory decoy is unavailable or already present.\r\n");
    return 0;
  }
  if (spellnum == SPELL_CALL_LYCANTHROPE && !can_call_lycanthrope(ch))
  {
    send_to_char(ch, "No lycanthrope is available or you cannot control another one.\r\n");
    return 0;
  }
  if (spellnum == SPELL_GENIEKIND)
  {
    static const char *choices[] = {"djinni", "shaitan", "efreeti", "marid"};
    mob_vnum genie = pet_summon_choice_mob(ch, spellnum);

    if (genie == NOBODY)
    {
      set_pet_summon_choice(ch, spellnum, choices[rand_number(0, 3)]);
      genie = pet_summon_choice_mob(ch, spellnum);
    }
    if (AFF_FLAGGED(ch, AFF_CHARM) || !can_add_summoned_followers(ch, genie, SPELL_DJINNI_KIND, 1))
    {
      send_to_char(ch, "Your chosen genie is unavailable or your genie allowance is full.\r\n");
      return 0;
    }
  }
  if (spellnum == SPELL_PLANAR_ALLY)
  {
    mob_vnum ally = pet_summon_choice_mob(ch, spellnum);

    if (ally == NOBODY)
      ally = PET_CELESTIAL_GUARDIAN;
    if (AFF_FLAGGED(ch, AFF_CHARM) || !can_add_summoned_followers(ch, ally, spellnum, 1))
    {
      send_to_char(ch,
                   "Your chosen planar ally is unavailable or your ally allowance is full.\r\n");
      return 0;
    }
  }
  if (GET_LEVEL(ch) >= LVL_IMMORT && !IS_NPC(ch))
  {
    // imms can cast any spell
    return (call_magic(ch, tch, tobj, spellnum, metamagic, GET_LEVEL(ch), CAST_SPELL));
  }

  /* Players cannot directly cast spells flagged as no_player (consumables are handled elsewhere) */
  if (!IS_NPC(ch) && spellnum > 0 && spellnum <= TOP_SPELL_DEFINE && spell_info[spellnum].no_player)
  {
    send_to_char(ch, "That magic cannot be invoked directly by mortals.\r\n");
    return 0;
  }

  int position = (int)GET_POS(ch);
  int ch_class = CLASS_WIZARD;
  int casting_time = 0;
  bool quickened = FALSE;
  int clevel = 0;
  bool perfect_fabricator_active = FALSE; /* Track Perfect Fabricator usage across this cast */

  /* Pull through Perfect Fabricator state from do_gen_cast (if any) */
  if (perfect_fabricator_flag)
  {
    perfect_fabricator_active = TRUE;
    perfect_fabricator_flag = FALSE; /* consume the flag */
  }

  if (spellnum < 0 || spellnum > TOP_SPELL_DEFINE)
  {
    log("SYSERR: cast_spell trying to call spellnum %d/%d.", spellnum, TOP_SPELL_DEFINE);
    return (0);
  }

  /* these are all (most likely) deprecated dummy checks added by zusuk */
  if (ch && IN_ROOM(ch) > top_of_world)
    return 0;
  if (tch && IN_ROOM(tch) > top_of_world)
    return 0;

  if (ROOM_FLAGGED(IN_ROOM(ch), ROOM_SOUNDPROOF) && !is_spellnum_psionic(spellnum))
  {
    send_to_char(ch, "A mysterious force prevents you form even speaking a single word!\r\n");
    return 0;
  }

  if (AFF_FLAGGED(ch, AFF_SILENCED) && !is_spellnum_psionic(spellnum))
  {
    if (HAS_FEAT(ch, FEAT_AUTOMATIC_SILENT_SPELL) &&
        compute_spells_circle(ch, GET_CASTING_CLASS(ch), spellnum, metamagic, 0) <= 3)
    {
      // allow automatic silent spell to bypass silence
    }
    else
    {
      send_to_char(ch, "You are unable to make a sound.\r\n");
      act("$n tries to speak, but cannot seem to make a sound.", TRUE, ch, 0, 0, TO_ROOM);
      return 0;
    }
  }
  // epic spell cooldown
  if (char_has_mud_event(ch, eMUMMYDUST) && spellnum == SPELL_MUMMY_DUST)
  {
    send_to_char(ch, "You must wait longer before you can use this spell again.\r\n");
    return 0;
  }
  if (char_has_mud_event(ch, eDRAGONKNIGHT) && spellnum == SPELL_DRAGON_KNIGHT)
  {
    send_to_char(ch, "You must wait longer before you can use this spell again.\r\n");
    return 0;
  }
  if (char_has_mud_event(ch, eGREATERRUIN) && spellnum == SPELL_GREATER_RUIN)
  {
    send_to_char(ch, "You must wait longer before you can use this spell again.\r\n");
    return 0;
  }
  if (char_has_mud_event(ch, eHELLBALL) && spellnum == SPELL_HELLBALL)
  {
    send_to_char(ch, "You must wait longer before you can use this spell again.\r\n");
    return 0;
  }
  if (char_has_mud_event(ch, eEPICMAGEARMOR) && spellnum == SPELL_EPIC_MAGE_ARMOR)
  {
    send_to_char(ch, "You must wait longer before you can use this spell again.\r\n");
    return 0;
  }
  if (char_has_mud_event(ch, eEPICWARDING) && spellnum == SPELL_EPIC_WARDING)
  {
    send_to_char(ch, "You must wait longer before you can use this spell again.\r\n");
    return 0;
  }

  /* position check */
  if (FIGHTING(ch) && GET_POS(ch) > POS_STUNNED)
    position = POS_FIGHTING;
  if (position < SINFO.min_position)
  {
    switch (position)
    {
    case POS_SLEEPING:
      send_to_char(ch, "You dream about great magical powers.\r\n");
      break;
    case POS_RECLINING:
      send_to_char(ch, "You can't do this reclining!\r\n");
      break;
    case POS_RESTING:
      send_to_char(ch, "You cannot concentrate while resting.\r\n");
      break;
    case POS_SITTING:
      send_to_char(ch, "You can't do this sitting!\r\n");
      break;
    case POS_FIGHTING:
      send_to_char(ch, "Impossible!  You can't concentrate enough!\r\n");
      break;
    default:
      send_to_char(ch, "You can't do much of anything like this!\r\n");
      break;
    }
    return (0);
  }

  if (AFF_FLAGGED(ch, AFF_CHARM) && (ch->master == tch) &&
      (SINFO.violent || IS_SET(SINFO.routines, MAG_DAMAGE)))
  {
    send_to_char(ch, "You are afraid you might hurt your master!\r\n");
    return (0);
  }

  if ((tch != ch) && IS_SET(SINFO.targets, TAR_SELF_ONLY) && !can_mastermind_power(ch, spellnum))
  {
    send_to_char(ch, "You can only cast this spell upon yourself!\r\n");
    return (0);
  }

  if ((tch == ch) && IS_SET(SINFO.targets, TAR_NOT_SELF))
  {
    send_to_char(ch, "You cannot cast this spell upon yourself!\r\n");
    return (0);
  }

  if (spellnum == SPELL_HEAL_MOUNT && !valid_heal_mount_target(ch, tch, CAST_SPELL))
    return 0;

  if (IS_SET(SINFO.routines, MAG_GROUPS) && !GROUP(ch))
  {
    send_to_char(ch, "You can't cast this spell if you're not in a group!\r\n");
    return (0);
  }

  if (AFF_FLAGGED(ch, AFF_NAUSEATED))
  {
    send_to_char(ch, "You are too nauseated to cast!\r\n");
    act("$n seems to be too nauseated to cast!", TRUE, ch, 0, 0, TO_ROOM);
    return (0);
  }

  /* bloodlust (racial drawback) */
  if (affected_by_spell(ch, SKILL_BLOODLUST))
  {
    send_to_char(ch, "Your bloodlust leaves no room for the focus to cast!\r\n");
    act("$n snarls, too lost in bloodlust to cast!", TRUE, ch, 0, 0, TO_ROOM);
    return (0);
  }

  if (IS_SET(SINFO.targets, TAR_IGNORE) && SINFO.violent)
  {
    if (ROOM_FLAGGED(IN_ROOM(ch), ROOM_SINGLEFILE))
    {
      send_to_char(ch, "This room is much too narrow to focus that magic in.\r\n");
      return 0;
    }
  }

  /* system to prevent casting an affection if it doesn't benefit the player -zusuk */
  switch (spellnum)
  {
  case SPELL_IRONSKIN:
    if (affected_by_spell(tch, SPELL_EPIC_WARDING))
    {
      send_to_char(ch, "A more powerful magical ward is already in effect on the target.\r\n");
      return 0;
    }

    /* i made this so you can spam iron skin theoretically -zusuk */
    if (tch && affected_by_spell(tch, SPELL_IRONSKIN) && GET_STONESKIN(tch) >= WARD_THRESHOLD)
    {
      send_to_char(ch,
                   "The ironskin on %s is still holding strong (%d damage left, %d is the "
                   "configured threshold)!\r\n",
                   GET_NAME(tch), GET_STONESKIN(tch), WARD_THRESHOLD);
      return 0;
    }
    break;
  default:
    break;
  }

  if (CONFIG_SPELLCASTING_TIME_MODE == 0)
  {
    // We don't use casting times unless it's a ritual spell
    if (SINFO.ritual_spell)
      casting_time = SINFO.time;
    else
      casting_time = 1;
  }
  else
  {
    /* establish base casting time for spell */
    casting_time = SINFO.time;
  }

  /* racial casting speed: each slow rank adds 10 percent of the casting time and each fast rank
   * removes 10 percent.  Applied before the instant-cast overrides so a quickened spell is never
   * delayed. */
  casting_time = scale_casting_time(
      casting_time, 100 + 10 * (HAS_FEAT(ch, FEAT_SLOW_CASTING) - HAS_FEAT(ch, FEAT_FAST_CASTING)));

  /* meta magic! */
  if (!IS_NPC(ch))
  {
    if (IS_SET(metamagic, METAMAGIC_QUICKEN))
    {
      casting_time = 0;
      if (CONFIG_SPELLCASTING_TIME_MODE == 0)
        quickened = TRUE;
    }
    else if (HAS_FEAT(ch, FEAT_AUTOMATIC_QUICKEN_SPELL))
    {
      if (compute_spells_circle(ch, GET_CASTING_CLASS(ch), spellnum, metamagic, 0) <= 3)
      {
        casting_time = 0;
        if (CONFIG_SPELLCASTING_TIME_MODE == 0)
          quickened = true;
      }
    }
    if ((ch_class == CLASS_SORCERER || ch_class == CLASS_BARD) &&
        (IS_SET(metamagic, METAMAGIC_MAXIMIZE) || IS_SET(metamagic, METAMAGIC_EMPOWER) ||
         IS_SET(metamagic, METAMAGIC_EXTEND) || IS_SET(metamagic, METAMAGIC_SILENT) ||
         IS_SET(metamagic, METAMAGIC_STILL)) &&
        !IS_SET(metamagic, METAMAGIC_QUICKEN))
    {
      // Sorcerers with Arcane Bloodline
      if (IS_SET(metamagic, METAMAGIC_ARCANE_ADEPT) || HAS_FEAT(ch, FEAT_ARCANE_APOTHEOSIS))
        ;
      else
        casting_time = casting_time * 3 / 2;
    }
  }

  if (GET_WEAPON_TOUCH_SPELL(ch) != 0)
  {
    casting_time = 0;
    if (CONFIG_SPELLCASTING_TIME_MODE == 0)
      quickened = TRUE;
  }

  if (!IS_NPC(ch) && HAS_ELDRITCH_SPELL_CRIT(ch))
  {
    HAS_ELDRITCH_SPELL_CRIT(ch) = false;
    casting_time = 0;
    if (CONFIG_SPELLCASTING_TIME_MODE == 0)
      quickened = TRUE;
  }

  if (spellnum == PSIONIC_MIND_TRAP)
  {
    casting_time = 0;
    if (CONFIG_SPELLCASTING_TIME_MODE == 0)
      quickened = TRUE;
  }

  if (has_paladin_quickened_blessing(ch) && is_quickened_blessing_spell(spellnum))
  {
    casting_time = 0;
    if (CONFIG_SPELLCASTING_TIME_MODE == 0)
      quickened = TRUE;
  }

  /* Inquisitor Swift Spellcaster perk: reduce casting time by one step once per encounter */
  if (!IS_NPC(ch) && CLASS_LEVEL(ch, CLASS_INQUISITOR) > 0 &&
      has_inquisitor_swift_spellcaster(ch) && !char_has_mud_event(ch, eSWIFT_SPELLCASTER_USED) &&
      spellnum > 0 && spellnum < NUM_SPELLS)
  {
    if (casting_time > 0)
    {
      casting_time -= 1;
      attach_mud_event(new_mud_event(eSWIFT_SPELLCASTER_USED, ch, NULL), 0);
      send_to_char(ch, "Your spell casts faster due to practiced efficiency.\r\n");
    }
  }

  if (CONFIG_SPELLCASTING_TIME_MODE == 0)
  {
    if (!quickened && ch->char_specials.quick_chant && spellnum < NUM_SPELLS)
    {
      casting_time = 0;
      quickened = true;
      ch->char_specials.quick_chant = false;
      send_to_char(ch, "Your casting of '%s' has been quickened by quick chant.\r\n",
                   spell_info[spellnum].name);
    }
    else if (!quickened && ch->char_specials.quick_mind && spellnum >= PSIONIC_POWER_START &&
             spellnum <= PSIONIC_POWER_END)
    {
      casting_time = 0;
      quickened = true;
      ch->char_specials.quick_mind = false;
      send_to_char(ch, "Your manifesting of '%s' has been quickened by quick chant.\r\n",
                   spell_info[spellnum].name);
    }
    /* Accelerated Manifestation: make one Psychokinesis power faster per combat */
    else if (!quickened && !IS_NPC(ch) &&
             (spellnum >= PSIONIC_POWER_START && spellnum <= PSIONIC_POWER_END))
    {
      if (has_accelerated_manifestation(ch) &&
          !char_has_mud_event(ch, eACCELERATED_MANIFESTATION_USED))
      {
        /* Only for Psychokinesis powers */
        if (psionic_powers[spellnum].power_type == PSYCHOKINESIS)
        {
          casting_time = 0;
          quickened = true;
          attach_mud_event(new_mud_event(eACCELERATED_MANIFESTATION_USED, ch, NULL),
                           (long)10 * PASSES_PER_SEC);
          send_to_char(ch, "Your manifesting of '%s' accelerates to a faster action.\r\n",
                       spell_info[spellnum].name);
        }
      }
    }
  }

  if (CONFIG_SPELLCASTING_TIME_MODE == 1)
  {
    if (spellnum >= PSIONIC_POWER_START && spellnum <= PSIONIC_POWER_END)
    {
      casting_time += get_augment_casting_time_adjustment(ch);
    }

    /* Fabricate Focus: metacreativity manual/creation powers manifest 10% faster */
    if (spellnum >= PSIONIC_POWER_START && spellnum <= PSIONIC_POWER_END &&
        psionic_powers[spellnum].power_type == METACREATIVITY)
    {
      int routines = spell_info[spellnum].routines;
      bool is_creation = IS_SET(routines, MAG_MANUAL) || IS_SET(routines, MAG_SUMMONS) ||
                         IS_SET(routines, MAG_CREATIONS);
      if (is_creation)
      {
        int reduction = get_fabricate_focus_casting_time_reduction(ch);
        if (reduction > 0)
        {
          casting_time = MAX(0, casting_time * (100 - reduction) / 100);
        }
      }
    }
  }

  if (spellnum == PSIONIC_ENERGY_ADAPTATION_SPECIFIED || spellnum == PSIONIC_ENERGY_ADAPTATION)
  {
    if (GET_AUGMENT_PSP(ch) >= 4)
    {
      casting_time = 1;
      if (CONFIG_SPELLCASTING_TIME_MODE == 0)
        quickened = TRUE;
    }
  }

  if (CONFIG_SPELLCASTING_TIME_MODE == 0)
  {
    bool rapid_manifest = false;
    /* Rapid Manifester: once per encounter, reduce action time by one step for a metacreativity power */
    if (!quickened && spellnum >= PSIONIC_POWER_START && spellnum <= PSIONIC_POWER_END &&
        psionic_powers[spellnum].power_type == METACREATIVITY && can_use_rapid_manifester(ch))
    {
      rapid_manifest = true;
      use_rapid_manifester(ch);
      send_to_char(ch, "Your manifesting of '%s' speeds up a step.\r\n", spell_info[spellnum].name);
    }

    /* Perfect Fabricator: manifests as swift action (already marked as used in PSP cost section) */
    if (!quickened && perfect_fabricator_active)
    {
      quickened = TRUE;
      send_to_char(ch, "\tM[Perfect Fabricator] Power manifests as a swift action!\tn\r\n");
    }

    if (quickened)
    {
      if (!is_action_available(ch, atSWIFT, FALSE))
      {
        if (!is_action_available(ch, atMOVE, FALSE))
        {
          if (!is_action_available(ch, atSTANDARD, FALSE))
          {
            send_to_char(ch, "You don't have available actions to perform this (need swift, move "
                             "or standard).\r\n");
            return 0;
          }
          else
          {
            USE_STANDARD_ACTION(ch);
          }
        }
        else
        {
          USE_MOVE_ACTION(ch);
        }
      }
      else
      {
        USE_SWIFT_ACTION(ch);
      }
    }
    else if (AFF_FLAGGED(ch, AFF_TIME_STOPPED) ||
             (AFF_FLAGGED(ch, AFF_RAPID_BUFF) && IS_BUFFING(ch)))
    {
      /* buffing doesn't use actions when time stopped or affected by rapid buff */
    }
    else
    {
      if (rapid_manifest)
      {
        /* Consume only a move action instead of standard+move */
        if (!is_action_available(ch, atMOVE, FALSE))
        {
          /* Fallback to standard if move is unavailable */
          if (is_action_available(ch, atSTANDARD, FALSE))
            USE_STANDARD_ACTION(ch);
        }
        else
        {
          USE_MOVE_ACTION(ch);
        }
      }
      else
      {
        USE_STANDARD_ACTION(ch);
        USE_MOVE_ACTION(ch);
      }
    }
  }

  /* Going to adjust spell queue and establish what class the character
will be using for casting this spell */
  if (!isEpicSpell(spellnum) && !IS_NPC(ch))
  {
    /* staff get to cast for free */
    if (GET_LEVEL(ch) >= LVL_IMMORT)
    {
      ch_class = CLASS_WIZARD;
      clevel = 30;
      CASTING_CLASS(ch) = ch_class;
    }

    else
    {
      if (psionic_powers[spellnum].psp_cost > 0)
      {
        clevel = GET_PSIONIC_LEVEL(ch);
        CASTING_CLASS(ch) = CLASS_PSIONICIST;
      }
      else if (isWarlockMagic(ch, spellnum))
      {
        clevel = GET_WARLOCK_LEVEL(ch);
        CASTING_CLASS(ch) = CLASS_WARLOCK;
      }
      /*
      // zusuk is commenting this out trying to figure out bugs!
      else if (is_domain_spell_of_ch(ch, spellnum))
      {
              clevel = DIVINE_LEVEL(ch);
              CASTING_CLASS(ch) = CLASS_CLERIC;
      }
      */
      else
      {
        /* SPELL PREPARATION HOOK */
        /* NEW SPELL PREP SYSTEM */
        if (GET_CASTING_CLASS(ch) != CLASS_SHADOWDANCER)
        {
          /* TODO: Spell Metamastery implementation
           * If has_inquisitor_spell_metamastery(ch) && !char_has_mud_event(ch, eSPELL_METAMASTERY_USED) && metamagic > 0:
           * - Allow extracting spell at base level instead of metamagic-adjusted level
           * - Create event: attach_mud_event(new_mud_event(eSPELL_METAMASTERY_USED, ch, NULL), encounter_duration)
           * - This requires modification to spell_prep_gen_extract to accept a "free metamagic" flag
           * - Notify player: "You channel your Spell Metamastery to enhance this spell without cost!"
           */
          if (!should_extract_prepared_spell(ch, spellnum))
          {
            ch_class = at_will_casting_class(ch, spellnum);
            clevel = isPaleMasterMagic(ch, spellnum) ? necromancer_summon_caster_level(ch, spellnum)
                                                     : GET_LEVEL(ch);
            CASTING_CLASS(ch) = ch_class;
          }
          else
          {
            ch_class = spell_prep_gen_extract(ch, spellnum, metamagic);
            if (ch_class == CLASS_UNDEFINED)
            {
              /* Additional safeguard: Log if metamagic spell extraction failed */
              if (metamagic > 0)
              {
                log("METAMAGIC_SAFEGUARD: %s failed to extract spell %d (%s) with metamagic %d in "
                    "cast_spell()",
                    GET_NAME(ch), spellnum, spell_name(spellnum), metamagic);
              }
              send_to_char(ch, "You don't have that spell prepared.\r\n");
              return 0;
            }
            /* level to cast this particular spell as */
            clevel = CLASS_LEVEL(ch, ch_class);
            CASTING_CLASS(ch) = ch_class;
          }
        }
        else
        {
          clevel = ARCANE_LEVEL(ch) + CLASS_LEVEL(ch, CLASS_SHADOWDANCER);
        }
        /* npc class */
      }
    }
  }
  else if (IS_NPC(ch))
  {
    ch_class = GET_CLASS(ch);

    /* level to cast this particular spell as */
    clevel = GET_LEVEL(ch);
    CASTING_CLASS(ch) = ch_class;
  }

  /* concentration check */
  if (!concentration_check(ch, spellnum, 0))
  {
    return 0;
  }

  /* handle spells with no casting time */
  if (casting_time <= 0 && !IS_NPC(ch))
  { /* we disabled this for npc's */
    send_to_char(ch, "%s", CONFIG_OK);
    say_spell(ch, spellnum, tch, tobj, FALSE);

    if (CONFIG_SPELLCASTING_TIME_MODE == 0)
    {
      CASTING_TIME(ch) = casting_time;
      CASTING_TIME_MAX(ch) = casting_time;
      CASTING_TCH(ch) = tch;
      CASTING_TOBJ(ch) = tobj;
      CASTING_SPELLNUM(ch) = spellnum;
      CASTING_METAMAGIC(ch) = metamagic;
    }
    else
    {
      /* mandatory action cost for any spell */
      USE_MOVE_ACTION(ch);
    }

    {
      int result = call_magic(ch, tch, tobj, spellnum, metamagic, clevel, CAST_SPELL);

      /* Inquisitor Righteous Strike: Set flag when inquisitor spell is cast */
      if (result && !IS_NPC(ch) && has_inquisitor_righteous_strike(ch) &&
          GET_CASTING_CLASS(ch) == CLASS_INQUISITOR)
      {
        ch->player_specials->inq_righteous_strike_rounds = 1;
      }

      /* Divine Spellstrike: once/day swift-cast inquisitor spell and follow with full attack */
      if (result && !IS_NPC(ch) && has_inquisitor_divine_spellstrike(ch) &&
          GET_CASTING_CLASS(ch) == CLASS_INQUISITOR && FIGHTING(ch) &&
          !char_has_mud_event(ch, eDIVINE_SPELLSTRIKE_USED))
      {
        attach_mud_event(new_mud_event(eDIVINE_SPELLSTRIKE_USED, ch, NULL), (long)SECS_PER_MUD_DAY);
        USE_SWIFT_ACTION(ch);
        send_to_char(ch, "\tYYou channel Divine Spellstrike, unleashing a flurry of blows!\tn\r\n");
#define NORMAL_ATTACK_ROUTINE 0 /* perform full attack routine */
        perform_attacks(ch, NORMAL_ATTACK_ROUTINE, 0);
#undef NORMAL_ATTACK_ROUTINE
      }

      return result;
    }
  }
  else
  {
    /* npc's minimum */
    if (IS_NPC(ch))
    {
      casting_time++;
      if (casting_time < 2)
        casting_time = 2;
    }

    /* the start message shows this cast's metamagic flourish */
    CASTING_METAMAGIC(ch) = metamagic;

    /* casting time entry point */
    if (CASTING_CLASS(ch) == CLASS_ALCHEMIST)
    {
      send_to_char(ch, "You begin preparing your extract...\r\n");
      act("$n begins preparing an extract.\r\n", FALSE, ch, 0, 0, TO_ROOM);
    }
    else if (CASTING_CLASS(ch) == CLASS_PSIONICIST)
    {
      send_to_char(ch, "You begin to manifest your power...\r\n");
      act("$n begins manifesting a power.\r\n", FALSE, ch, 0, 0, TO_ROOM);
    }
    else
    {
      send_to_char(ch, "You begin casting your spell...\r\n");
      say_spell(ch, spellnum, tch, tobj, TRUE);
    }
    IS_CASTING(ch) = TRUE;
    CASTING_TIME(ch) = casting_time;
    CASTING_TIME_MAX(ch) = casting_time;
    CASTING_TCH(ch) = tch;
    CASTING_TOBJ(ch) = tobj;
    CASTING_SPELLNUM(ch) = spellnum;

    if (!start_casting_activity(ch))
    {
      resetCastingData(ch);
      send_to_char(ch, "Your casting could not begin.\r\n");
      return 0;
    }

    if (CONFIG_SPELLCASTING_TIME_MODE == 1)
    {
      /* mandatory wait-state for any spell (seconds-based mode only) */
      USE_MOVE_ACTION(ch);
    }
  }
  // this return value has to be checked -zusuk
  return (1);
}

/* manifest_power is the entry point for NPC psionic power manifestation.
 * It's a simplified version of cast_spell that bypasses do_gen_cast overhead. */
int manifest_power(struct char_data *ch, struct char_data *tch, int powernum, int augment_psp)
{
  if (!ch || !IS_NPC(ch) || IS_CASTING(ch) || ch->primary_activity != NULL)
    return 0;

  if (powernum < PSIONIC_POWER_START || powernum > PSIONIC_POWER_END)
  {
    log("SYSERR: manifest_power trying to manifest invalid power %d", powernum);
    return 0;
  }

  /* Set augmentation for this manifestation */
  GET_AUGMENT_PSP(ch) = augment_psp;

  /* NPCs manifest powers immediately without casting time */
  return (call_magic(ch, tch, NULL, powernum, 0, GET_LEVEL(ch), CAST_SPELL));
}

ACMD(do_abort)
{
  if (IS_NPC(ch))
    return;

  if (!IS_CASTING(ch))
  {
    send_to_char(ch, "You aren't casting!\r\n");
    return;
  }

  send_to_char(ch, "You abort your spell.\r\n");
  interrupt_casting(ch, PRIMARY_ACTIVITY_END_PLAYER_CANCELLED);
}

/* do_gen_cast is the entry point for PC-casted spells.  It parses the arguments,
 * determines the spell number and finds a target, throws the die to see if
 * the spell can be cast, checks for sufficient psp (hah) and subtracts it, and
 * passes control to cast_spell(). */
ACMDU(do_gen_cast)
{
  struct char_data *tch = NULL;
  struct obj_data *tobj = NULL;
  char *spell_arg = NULL, *target_arg = NULL, *metamagic_arg = NULL;
  int number = 0, spellnum = 0, i = 0, target = 0, metamagic = 0;
  struct affected_type af;
  int class_num = CLASS_UNDEFINED;
  int circle = 99, school = 0;
  bool perfect_fabricator_active = FALSE; /* Track Perfect Fabricator usage for psionic powers */

  if (IS_CASTING(ch) || ch->primary_activity != NULL)
  {
    send_to_char(ch, "Finish or cancel your current activity before casting.\r\n");
    return;
  }

  if (IS_NPC(ch))
  {
    handle_npc_cast(ch, argument, subcmd);
    return;
  }

  /* different cast types are divided here */
  switch (subcmd)
  {
  case SCMD_CAST_SPELL:
  case SCMD_WEAPON_TOUCH:
  case SCMD_CAST_PSIONIC:
  case SCMD_CAST_EXTRACT:
    break;
  case SCMD_CAST_SHADOW:
    if (!*argument)
    {
      display_shadowcast_spells(ch);
      return;
    }
    break;
  default:
    break;
  }

  /* Here I needed to change a bit to grab the metamagic keywords.
   * Valid keywords are:
   *
   *   quickened - Speed up casting
   *   maximized - All variable aspects of spell (dam dice, etc) are maximum. */

  /* get: blank, spell name, target name */
  spell_arg = strtok(argument, "'");

  if (spell_arg == NULL)
  {
    send_to_char(ch, "%s what where?\r\n", do_cast_types[subcmd][0]);
    return;
  }
  spell_arg = strtok(NULL, "'");

  if (spell_arg == NULL)
  {
    send_to_char(ch, "%s names must be enclosed in the Powerful %s Symbols: '\r\n",
                 do_cast_types[subcmd][2], do_cast_types[subcmd][3]);
    return;
  }

  target_arg = strtok(NULL, "\0");

  strlcpy(cast_arg3, target_arg ? target_arg : "", sizeof(cast_arg3));

  // log("DEBUG: target t = %s", target_arg);
  // log("DEBUG: Argument = %s", argument);

  /* meta magic should be settled if applicable by now */

  spellnum = find_skill_num(spell_arg);

  if ((spellnum < 1) || (spellnum > MAX_SPELLS) || !*spell_arg)
  {
    send_to_char(ch, "%s what?!?\r\n", do_cast_types[subcmd][0]);
    return;
  }

  if (spell_info[spellnum].cant_cast)
  {
    send_to_char(ch, "You cannot %s this through normal means.\r\n", do_cast_types[subcmd][0]);
    return;
  }

  if (subcmd == SCMD_WEAPON_TOUCH)
  {
    if (!spell_info[spellnum].touch_spell)
    {
      send_to_char(ch, "This spell is not a touch spell. Type 'touchspells' to get a list of "
                       "currently implemented touch spells.\r\n");
      return;
    }
  }

  if (spellnum == PSIONIC_PSIONIC_BLAST && target_arg)
  {
    skip_spaces(&target_arg);
    if (*target_arg)
    {
      send_to_char(ch, "Psionic blast attacks the whole room. Omit the target.\r\n");
      GET_AUGMENT_PSP(ch) = 0;
      return;
    }
  }

  /* Check for metamagic. */
  if (subcmd != SCMD_CAST_PSIONIC && subcmd != SCMD_CAST_SHADOW)
  {
    for (metamagic_arg = strtok(argument, " "); metamagic_arg && metamagic_arg[0] != '\'';
         metamagic_arg = strtok(NULL, " "))
    {
      if (is_abbrev(metamagic_arg, "quickened"))
      {
        if (HAS_FEAT(ch, FEAT_QUICKEN_SPELL))
        {
          if (HAS_FEAT(ch, FEAT_AUTOMATIC_QUICKEN_SPELL) &&
              compute_spells_circle(ch, GET_CASTING_CLASS(ch), spellnum, metamagic, 0) <= 3)
          {
            send_to_char(ch, "You don't need to quicken level 3 or lower spells as they are "
                             "quickened automatically by your 'automatic quicken spell' feat.\r\n");
          }
          else
          {
            SET_BIT(metamagic, METAMAGIC_QUICKEN);
          }
        }
        else
        {
          send_to_char(ch, "You don't know how to quicken your %s!\r\n", do_cast_types[subcmd][4]);
          return;
        }
        // log("DEBUG: Quickened metamagic used.");
      }
      else if (is_abbrev(metamagic_arg, "maximized"))
      {
        if (HAS_FEAT(ch, FEAT_MAXIMIZE_SPELL))
        {
          SET_BIT(metamagic, METAMAGIC_MAXIMIZE);
        }
        else
        {
          send_to_char(ch, "You don't know how to maximize your %s!\r\n", do_cast_types[subcmd][4]);
          return;
        }
      }
      else if (is_abbrev(metamagic_arg, "empowered"))
      {
        if (!can_spell_be_empowered(spellnum))
        {
          send_to_char(ch, "This spell cannot be empowered.\r\n");
        }
        if (HAS_FEAT(ch, FEAT_EMPOWER_SPELL))
        {
          SET_BIT(metamagic, METAMAGIC_EMPOWER);
        }
        else
        {
          send_to_char(ch, "You don't know how to empower your %s!\r\n", do_cast_types[subcmd][4]);
          return;
        }
      }
      else if (is_abbrev(metamagic_arg, "extended"))
      {
        if (!can_spell_be_extended(spellnum))
        {
          send_to_char(ch, "This spell cannot be extended.\r\n");
        }
        if (HAS_FEAT(ch, FEAT_EXTEND_SPELL))
        {
          SET_BIT(metamagic, METAMAGIC_EXTEND);
        }
        else
        {
          send_to_char(ch, "You don't know how to extend your %s!\r\n", do_cast_types[subcmd][4]);
          return;
        }
      }
      else if (is_abbrev(metamagic_arg, "silent"))
      {
        if (HAS_FEAT(ch, FEAT_SILENT_SPELL))
        {
          if (HAS_FEAT(ch, FEAT_AUTOMATIC_SILENT_SPELL) &&
              compute_spells_circle(ch, GET_CASTING_CLASS(ch), spellnum, metamagic, 0) <= 3)
          {
            send_to_char(
                ch, "You don't need to use silent spell on level 3 or lower spells as they are "
                    "made silent automatically by your 'automatic silent spell' feat.\r\n");
          }
          else
          {
            SET_BIT(metamagic, METAMAGIC_SILENT);
          }
        }
        else
        {
          send_to_char(ch, "You don't know how to make your %s silent!\r\n",
                       do_cast_types[subcmd][4]);
          return;
        }
      }
      else if (is_abbrev(metamagic_arg, "still"))
      {
        if (HAS_FEAT(ch, FEAT_STILL_SPELL))
        {
          if (HAS_FEAT(ch, FEAT_AUTOMATIC_STILL_SPELL) &&
              compute_spells_circle(ch, GET_CASTING_CLASS(ch), spellnum, metamagic, 0) <= 3)
          {
            send_to_char(ch,
                         "You don't need to use still spell on level 3 or lower spells as they are "
                         "made still automatically by your 'automatic still spell' feat.\r\n");
          }
          else
          {
            SET_BIT(metamagic, METAMAGIC_STILL);
          }
        }
        else
        {
          send_to_char(ch, "You don't know how to make your %s affected by still spell!\r\n",
                       do_cast_types[subcmd][4]);
          return;
        }
      }
      else if (is_abbrev(metamagic_arg, "metamagicadept"))
      {
        if (HAS_FEAT(ch, FEAT_METAMAGIC_ADEPT))
        {
          if (!IS_NPC(ch) && (daily_uses_remaining(ch, FEAT_METAMAGIC_ADEPT)) == 0)
          {
            send_to_char(
                ch, "You must recover before you can use your metamagic adept ability again.\r\n");
            return;
          }
          if (!IS_NPC(ch))
            start_daily_use_cooldown(ch, FEAT_METAMAGIC_ADEPT);
          SET_BIT(metamagic, METAMAGIC_ARCANE_ADEPT);
        }
        else
        {
          send_to_char(ch, "You do not know the secrets of metamagic adepts!\r\n");
          return;
        }
      }
    }
  }

  if (HAS_FEAT(ch, FEAT_AUTOMATIC_SILENT_SPELL) &&
      compute_spells_circle(ch, GET_CASTING_CLASS(ch), spellnum, metamagic, 0) <= 3)
    SET_BIT(metamagic, METAMAGIC_SILENT);
  if (HAS_FEAT(ch, FEAT_AUTOMATIC_STILL_SPELL) &&
      compute_spells_circle(ch, GET_CASTING_CLASS(ch), spellnum, metamagic, 0) <= 3)
    SET_BIT(metamagic, METAMAGIC_STILL);

  /* looking for 'easy outs' */

  if (IS_AFFECTED(ch, AFF_TFORM) || IS_AFFECTED(ch, AFF_BATTLETIDE) ||
      affected_by_spell(ch, SPELL_BATTLETIDE))
  {
    send_to_char(ch, "%s?  Why do that when you can SMASH!!\r\n", do_cast_types[subcmd][0]);
    return;
  }

  if (AFF_FLAGGED(ch, AFF_SILENCED) && !is_spellnum_psionic(spellnum))
  {
    if (HAS_FEAT(ch, FEAT_AUTOMATIC_SILENT_SPELL) &&
        compute_spells_circle(ch, GET_CASTING_CLASS(ch), spellnum, metamagic, 0) <= 3)
    {
      // allow automatic silent spell to bypass silence
    }
    else if (!IS_SET(metamagic, METAMAGIC_SILENT))
    {
      send_to_char(ch, "You are unable to make a sound.\r\n");
      act("$n tries to speak, but cannot seem to make a sound.", TRUE, ch, 0, 0, TO_ROOM);
      return;
    }
  }

  if (IS_AFFECTED(ch, AFF_WILD_SHAPE) && !HAS_FEAT(ch, FEAT_NATURAL_SPELL))
  {
    send_to_char(ch, "%s?  You have no idea how!\r\n", do_cast_types[subcmd][0]);
    return;
  }

  if (subcmd == SCMD_CAST_PSIONIC)
  {
    if (!IS_PSIONIC(ch) && !IS_EPIC_SPELL(spellnum))
    {
      send_to_char(ch, "You are not even a %s!\r\n", do_cast_types[subcmd][5]);
      return;
    }
  }

  /* this is the shadowcast system for shadow dancers */

  else if (subcmd == SCMD_CAST_SHADOW)
  {
    PREREQ_NOT_NPC();

    if (spellnum == SPELL_MIRROR_IMAGE)
    {
      if (!HAS_REAL_FEAT(ch, FEAT_SHADOW_ILLUSION))
      {
        send_to_char(ch,
                     "You do not have the shadow illusion feat necessary to shadowcast this.\r\n");
        return;
      }

      PREREQ_HAS_USES(FEAT_SHADOW_ILLUSION,
                      "You are not yet able to perform a shadow illusion.\r\n");
    }
    else if (spellnum == SPELL_SHADOW_JUMP)
    {
      if (!HAS_REAL_FEAT(ch, FEAT_SHADOW_JUMP))
      {
        send_to_char(ch, "You do not have the shadow jump feat necessary to shadowcast this.\r\n");
        return;
      }

      PREREQ_HAS_USES(FEAT_SHADOW_JUMP, "You are not yet able to perform a shadow jump.\r\n");
    }
    else
    {
      school = spell_info[spellnum].schoolOfMagic;
      if (school == CONJURATION && HAS_REAL_FEAT(ch, FEAT_SHADOW_CALL))
      {
        PREREQ_HAS_USES(FEAT_SHADOW_CALL, "You are not yet able to shadowcast this spell until you "
                                          "recover a shadow call use.\r\n");
        circle = MIN(circle, compute_spells_circle(ch, CLASS_WIZARD, spellnum, 0, 0));
        if (CLASS_LEVEL(ch, CLASS_SHADOWDANCER) == 10)
        {
          if (circle > 6)
          {
            send_to_char(ch, "That spell is too powerful for you to shadowcast.\r\n");
            return;
          }
        }
        else if (circle > 3)
        {
          send_to_char(ch, "That spell is too powerful for you to shadowcast.\r\n");
          return;
        }
      }
      else if (school == EVOCATION && HAS_REAL_FEAT(ch, FEAT_SHADOW_POWER))
      {
        PREREQ_HAS_USES(FEAT_SHADOW_POWER, "You are not yet able to shadowcast this spell until "
                                           "you recover a shadow power use.\r\n");
        circle = MIN(circle, compute_spells_circle(ch, CLASS_WIZARD, spellnum, 0, 0));
        if (CLASS_LEVEL(ch, CLASS_SHADOWDANCER) == 10)
        {
          if (circle > 7)
          {
            send_to_char(ch, "That spell is too powerful for you to shadowcast.\r\n");
            return;
          }
        }
        else if (circle > 4)
        {
          send_to_char(ch, "That spell is too powerful for you to shadowcast.\r\n");
          return;
        }
      }
      else
      {
        send_to_char(ch, "You are not able to shadowcast that spell.\r\n");
        return;
      }
    }
  }

  /* this is our 'at will' system for casting */

  else if (!canCastAtWill(ch, spellnum))
  {
    ch->player_specials->canCastInnate = canCastAtWill(ch, spellnum);

    if (!IS_CASTER(ch) && !ch->player_specials->canCastInnate)
    {
      send_to_char(ch, "You are not even a %s!\r\n", do_cast_types[subcmd][5]);
      return;
    }

    if (!IS_CASTER(ch))
    {
      send_to_char(ch, "You are not even a %s!\r\n", do_cast_types[subcmd][5]);
      return;
    }
  }

  if (GET_SKILL(ch, spellnum) == 0 && GET_LEVEL(ch) < LVL_IMMORT && subcmd != SCMD_CAST_PSIONIC &&
      subcmd != SCMD_CAST_SHADOW && !canCastAtWill(ch, spellnum) &&
      !is_domain_spell_of_ch(ch, spellnum))
  {
    send_to_char(ch, "You are unfamiliar with that %s.\r\n", do_cast_types[subcmd][2]);
    return;
  }

  if (!meets_spell_access_prerequisites(ch, spellnum))
  {
    send_to_char(ch, "You must master at least two focused elements before using elemental "
                     "embodiment magic.\r\n");
    return;
  }

  if (isEpicSpell(spellnum) && metamagic)
  {
    send_to_char(ch, "Are you trying to implode the universe?!  Sorry, no metamagic "
                     "on epic spells currently!\r\n");
    return;
  }

  /* 3.23.18 Ornir : Add better message when you try to cast a spell from a restricted school. */
  /*if (spell_info[spellnum].schoolOfMagic ==
      restricted_school_reference[GET_SPECIALTY_SCHOOL(ch)]) {
send_to_char(ch, "You are unable to cast spells from this school of magic.\r\n");
return;
}*/

  /* this is the block to make sure they meet the min-level reqs for epic spells */
  if (isEpicSpell(spellnum))
  {
    switch (spellnum)
    {
    case SPELL_MUMMY_DUST:
      if (!HAS_FEAT(ch, FEAT_MUMMY_DUST))
      {
        send_to_char(ch, "You do not have the 'mummy dust' feat!!\r\n");
        return;
      }
      break;
    case SPELL_DRAGON_KNIGHT:
      if (!HAS_FEAT(ch, FEAT_DRAGON_KNIGHT))
      {
        send_to_char(ch, "You do not have the 'dragon knight' feat!!\r\n");
        return;
      }
      break;
    case SPELL_GREATER_RUIN:
      if (!HAS_FEAT(ch, FEAT_GREATER_RUIN))
      {
        send_to_char(ch, "You do not have the 'greater ruin' feat!!\r\n");
        return;
      }
      break;
    case SPELL_HELLBALL:
      if (!HAS_FEAT(ch, FEAT_HELLBALL))
      {
        send_to_char(ch, "You do not have the 'hellball' feat!!\r\n");
        return;
      }
      break;
    case SPELL_EPIC_MAGE_ARMOR:
      if (!HAS_FEAT(ch, FEAT_EPIC_MAGE_ARMOR))
      {
        send_to_char(ch, "You do not have the 'epic mage armor' feat!!\r\n");
        return;
      }
      break;
    case SPELL_EPIC_WARDING:
      if (!HAS_FEAT(ch, FEAT_EPIC_WARDING))
      {
        send_to_char(ch, "You do not have the 'epic warding' feat!!\r\n");
        return;
      }
      break;
    case PSIONIC_IMPALE_MIND:
      if (!HAS_FEAT(ch, FEAT_PSI_POWER_IMPALE_MIND))
      {
        send_to_char(ch, "You do not have the 'impale mind' feat!!\r\n");
        return;
      }
      break;
    case PSIONIC_RAZOR_STORM:
      if (!HAS_FEAT(ch, FEAT_PSI_POWER_RAZOR_STORM))
      {
        send_to_char(ch, "You do not have the 'razor storm' feat!!\r\n");
        return;
      }
      break;
    case PSIONIC_PSYCHOKINETIC_THRASHING:
      if (!HAS_FEAT(ch, FEAT_PSI_POWER_PSYCHOKINETIC_THRASHING))
      {
        send_to_char(ch, "You do not have the 'psychokinetic thrashing' feat!!\r\n");
        return;
      }
      break;
    case PSIONIC_EPIC_PSIONIC_WARD:
      if (!HAS_FEAT(ch, FEAT_PSI_POWER_EPIC_PSIONIC_WARD))
      {
        send_to_char(ch, "You do not have the 'epic psionic ward' feat!!\r\n");
        return;
      }
      break;

    default:
      send_to_char(ch, "You do not have the appropriate feat!!\r\n");
      return;
    }
  }
  else if (
      !canCastAtWill(ch, spellnum) && GET_LEVEL(ch) < LVL_IMMORT && subcmd != SCMD_CAST_SHADOW &&
      (BONUS_CASTER_LEVEL(ch, CLASS_WIZARD) + CLASS_LEVEL(ch, CLASS_WIZARD) <
           SINFO.min_level[CLASS_WIZARD] &&
       //          BONUS_CASTER_LEVEL(ch, CLASS_PSY_WARR) + CLASS_LEVEL(ch, CLASS_PSY_WARR) < SINFO.min_level[CLASS_PSY_WARR] &&
       //          BONUS_CASTER_LEVEL(ch, CLASS_SOULKNIFE) + CLASS_LEVEL(ch, CLASS_SOULKNIFE) < SINFO.min_level[CLASS_SOULKNIFE] &&
       //          BONUS_CASTER_LEVEL(ch, CLASS_WILDER) + CLASS_LEVEL(ch, CLASS_WILDER) < SINFO.min_level[CLASS_WILDER] &&
       BONUS_CASTER_LEVEL(ch, CLASS_CLERIC) + CLASS_LEVEL(ch, CLASS_CLERIC) <
           MIN_SPELL_LVL(spellnum, CLASS_CLERIC, GET_1ST_DOMAIN(ch)) &&
       BONUS_CASTER_LEVEL(ch, CLASS_CLERIC) + CLASS_LEVEL(ch, CLASS_CLERIC) <
           MIN_SPELL_LVL(spellnum, CLASS_CLERIC, GET_2ND_DOMAIN(ch)) &&
       !is_min_level_for_spell(ch, CLASS_INQUISITOR, spellnum) &&
       BONUS_CASTER_LEVEL(ch, CLASS_DRUID) + CLASS_LEVEL(ch, CLASS_DRUID) <
           SINFO.min_level[CLASS_DRUID] &&
       BONUS_CASTER_LEVEL(ch, CLASS_RANGER) + CLASS_LEVEL(ch, CLASS_RANGER) <
           SINFO.min_level[CLASS_RANGER] &&
       BONUS_CASTER_LEVEL(ch, CLASS_PALADIN) + CLASS_LEVEL(ch, CLASS_PALADIN) <
           SINFO.min_level[CLASS_PALADIN] &&
       BONUS_CASTER_LEVEL(ch, CLASS_BLACKGUARD) + CLASS_LEVEL(ch, CLASS_BLACKGUARD) <
           SINFO.min_level[CLASS_BLACKGUARD] &&
       BONUS_CASTER_LEVEL(ch, CLASS_SUMMONER) + CLASS_LEVEL(ch, CLASS_SUMMONER) <
           SINFO.min_level[CLASS_SUMMONER] &&
       BONUS_CASTER_LEVEL(ch, CLASS_BARD) + CLASS_LEVEL(ch, CLASS_BARD) <
           SINFO.min_level[CLASS_BARD] &&
       BONUS_CASTER_LEVEL(ch, CLASS_PSIONICIST) + CLASS_LEVEL(ch, CLASS_PSIONICIST) <
           SINFO.min_level[CLASS_PSIONICIST] &&
       BONUS_CASTER_LEVEL(ch, CLASS_SORCERER) + CLASS_LEVEL(ch, CLASS_SORCERER) <
           SINFO.min_level[CLASS_SORCERER] &&
       BONUS_CASTER_LEVEL(ch, CLASS_ALCHEMIST) + CLASS_LEVEL(ch, CLASS_ALCHEMIST) <
           SINFO.min_level[CLASS_ALCHEMIST]))
  {
    send_to_char(ch, "You do not know that %s!\r\n", do_cast_types[subcmd][2]);
    return;
  }

  /* psionic manifest system */
  if (subcmd == SCMD_CAST_PSIONIC)
  {
    // has the character added the power via study menu?
    if (!is_a_known_spell(ch, CLASS_PSIONICIST, spellnum) && GET_LEVEL(ch) < LVL_IMMORT)
    {
      send_to_char(ch, "You are not proficient in the use of that power.\r\n");
      return;
    }

    // First, see what is the maximum augment usage allowed
    if (GET_AUGMENT_PSP(ch) > max_augment_psp_allowed(ch, spellnum))
      send_to_char(ch, "Your augment PSP has been capped at %d.\r\n",
                   max_augment_psp_allowed(ch, spellnum));
    GET_AUGMENT_PSP(ch) = MIN(GET_AUGMENT_PSP(ch), max_augment_psp_allowed(ch, spellnum));

    // then adjust it to the specifications of the level and power used
    GET_AUGMENT_PSP(ch) = adjust_augment_psp_for_spell(ch, spellnum);

    /* Perfect Fabricator: Free (0 PSP) Metacreative power once per day */
    if (!IS_NPC(ch) && can_use_perfect_fabricator(ch) &&
        psionic_powers[spellnum].power_type == METACREATIVITY)
    {
      perfect_fabricator_active = TRUE;
      perfect_fabricator_flag = TRUE; /* carry into cast_spell */
      send_to_char(ch, "\tM[Perfect Fabricator] Power manifested for free (0 PSP)!\tn\r\n");
    }

    if (!IS_NPC(ch))
    {
      int effective_psp_cost = psionic_powers[spellnum].psp_cost;

      /* If Perfect Fabricator is active, set cost to 0 */
      if (perfect_fabricator_active)
      {
        effective_psp_cost = 0;
      }
      /* Accelerated Manifestation: effective PSP cost reduction by 2 (min 1), once per combat */
      else if (has_accelerated_manifestation(ch) &&
               !char_has_mud_event(ch, eACCELERATED_MANIFESTATION_USED))
      {
        if (psionic_powers[spellnum].power_type == PSYCHOKINESIS)
        {
          effective_psp_cost = MAX(1, effective_psp_cost - 2);
        }
      }
      /* Ectoplasmic Artisan I/II/III: Metacreativity PSP cost reduction (once per encounter) */
      if (!perfect_fabricator_active && can_use_ectoplasmic_artisan_psp_reduction(ch))
      {
        if (psionic_powers[spellnum].power_type == METACREATIVITY)
        {
          int reduction = get_ectoplasmic_artisan_psp_reduction(ch);
          effective_psp_cost = MAX(1, effective_psp_cost - reduction);
          send_to_char(ch, "\tM[Ectoplasmic Artisan: PSP cost reduced!]\tn\r\n");
        }
      }

      if (GET_PSP(ch) < effective_psp_cost)
      {
        send_to_char(ch, "You don't have enough psp to manifest that power.\r\n");
        return;
      }
      if (GET_PSP(ch) < (effective_psp_cost + GET_AUGMENT_PSP(ch)))
      {
        send_to_char(
            ch, "You don't have enough psp to manifest that power at that augmented amount.\r\n");
        return;
      }

      // All is well, deduct the psp and augment psp
      GET_PSP(ch) -= (effective_psp_cost + GET_AUGMENT_PSP(ch));

      /* Mark Perfect Fabricator as used (daily) */
      if (perfect_fabricator_active)
      {
        use_perfect_fabricator(ch);
      }
      /* Mark Accelerated Manifestation as used (per combat) */
      else if (effective_psp_cost < psionic_powers[spellnum].psp_cost &&
               !char_has_mud_event(ch, eACCELERATED_MANIFESTATION_USED))
      {
        attach_mud_event(new_mud_event(eACCELERATED_MANIFESTATION_USED, ch, NULL),
                         (long)10 * PASSES_PER_SEC);
      }
      /* Mark Ectoplasmic Artisan as used (per encounter) if it was used for this power */
      if (!perfect_fabricator_active && psionic_powers[spellnum].power_type == METACREATIVITY &&
          effective_psp_cost < psionic_powers[spellnum].psp_cost &&
          can_use_ectoplasmic_artisan_psp_reduction(ch))
      {
        use_ectoplasmic_artisan_psp_reduction(ch);
      }

      // many powers only benefit from certain intervals of augment psp such
      // as damage bonus = augment psp / 2.  So if their augment psp has a remainder
      // after that calculation, we'll just refund the remainder psp
      if (psionic_powers[spellnum].augment_amount > 1)
        GET_PSP(ch) += (GET_AUGMENT_PSP(ch) % psionic_powers[spellnum].augment_amount);
    }
  }

  /* we have reached the spell prep system hook */

  else
  {
    /* SPELL PREPARATION HOOK */
    if (GET_LEVEL(ch) < LVL_IMMORT && !canCastAtWill(ch, spellnum) &&
        (class_num = spell_prep_gen_check(ch, spellnum, metamagic)) == CLASS_UNDEFINED &&
        !isEpicSpell(spellnum) && subcmd != SCMD_CAST_SHADOW)
    {
      send_to_char(ch,
                   "You are not ready to %s that %s... (help preparation, or the meta-magic "
                   "modification might be too high)\r\n",
                   do_cast_types[subcmd][1], do_cast_types[subcmd][2]);
      return;
    }
  }

  if (!IS_NPC(ch))
  {
    if (subcmd != SCMD_CAST_SHADOW)
    {
      if (canCastAtWill(ch, spellnum))
      {
        GET_CASTING_CLASS(ch) = at_will_casting_class(ch, spellnum);
      }
      else
        GET_CASTING_CLASS(ch) = class_num;
    }
    else
    {
      GET_CASTING_CLASS(ch) = CLASS_SHADOWDANCER;
    }
  }

  circle = compute_spells_circle(ch, GET_CASTING_CLASS(ch), spellnum, 0, 0);

  if (!canCastAtWill(ch, spellnum) && !is_domain_spell_of_ch(ch, spellnum))
  {
    switch (GET_CASTING_CLASS(ch))
    {
    case CLASS_WIZARD:
    case CLASS_ALCHEMIST:
    case CLASS_PSIONICIST:
      if ((10 + circle) > GET_INT(ch))
      {
        send_to_char(ch, "You need to have a minimum intelligence of %d to %s a circle %d %s.\r\n",
                     10 + circle,
                     GET_CASTING_CLASS(ch) == CLASS_WIZARD
                         ? "cast"
                         : ((GET_CASTING_CLASS(ch) == CLASS_ALCHEMIST) ? "imbibe" : "manifest"),
                     circle,
                     GET_CASTING_CLASS(ch) == CLASS_WIZARD
                         ? "spell"
                         : ((GET_CASTING_CLASS(ch) == CLASS_ALCHEMIST) ? "extract" : "power"));
        return;
      }
      break;
    case CLASS_CLERIC:
    case CLASS_DRUID:
    case CLASS_RANGER:
    case CLASS_INQUISITOR:
      if ((10 + circle) > GET_WIS(ch))
      {
        send_to_char(ch, "You need to have a minimum wisdom of %d to cast a circle %d spell.\r\n",
                     10 + circle, circle);
        return;
      }
      break;
    case CLASS_BARD:
    case CLASS_SORCERER:
    case CLASS_PALADIN:
    case CLASS_BLACKGUARD:
    case CLASS_SUMMONER:
      if ((10 + circle) > GET_CHA(ch))
      {
        send_to_char(ch, "You need to have a minimum charisma of %d to cast a circle %d spell.\r\n",
                     10 + circle, circle);
        return;
      }
      break;
    default:
      break;
    }

    /* further restrictions, this needs updating!
     * what we need to do is loop through the class-array to find the min. stat
     * then compare to the classes - spell-level vs stat
     * -zusuk */
    if (CLASS_LEVEL(ch, CLASS_WIZARD) && GET_INT(ch) < 10)
    {
      send_to_char(ch, "You are not smart enough to cast spells...\r\n");
      return;
    }
    if (CLASS_LEVEL(ch, CLASS_SORCERER) && GET_CHA(ch) < 10)
    {
      send_to_char(ch, "You are not charismatic enough to cast spells...\r\n");
      return;
    }
    if (CLASS_LEVEL(ch, CLASS_SUMMONER) && GET_CHA(ch) < 10)
    {
      send_to_char(ch, "You are not charismatic enough to cast spells...\r\n");
      return;
    }
    if (CLASS_LEVEL(ch, CLASS_BARD) && GET_CHA(ch) < 10)
    {
      send_to_char(ch, "You are not charismatic enough to cast spells...\r\n");
      return;
    }
    if (CLASS_LEVEL(ch, CLASS_CLERIC) && GET_WIS(ch) < 10)
    {
      send_to_char(ch, "You are not wise enough to cast spells...\r\n");
      return;
    }
    if (CLASS_LEVEL(ch, CLASS_RANGER) && GET_WIS(ch) < 10)
    {
      send_to_char(ch, "You are not wise enough to cast spells...\r\n");
      return;
    }
    if (CLASS_LEVEL(ch, CLASS_INQUISITOR) && GET_WIS(ch) < 10)
    {
      send_to_char(ch, "You are not wise enough to cast spells...\r\n");
      return;
    }
    if (CLASS_LEVEL(ch, CLASS_PALADIN) && GET_CHA(ch) < 10)
    {
      send_to_char(ch, "You are not charismatic enough to cast spells...\r\n");
      return;
    }
    if (CLASS_LEVEL(ch, CLASS_BLACKGUARD) && GET_CHA(ch) < 10)
    {
      send_to_char(ch, "You are not charismatic enough to cast spells...\r\n");
      return;
    }
    if (CLASS_LEVEL(ch, CLASS_DRUID) && GET_WIS(ch) < 10)
    {
      send_to_char(ch, "You are not wise enough to cast spells...\r\n");
      return;
    }
    if (CLASS_LEVEL(ch, CLASS_PSIONICIST) && GET_INT(ch) < 10)
    {
      send_to_char(ch, "You are not smart enough to manifest psionic powers...\r\n");
      return;
    }
  }

  /* Find the target */
  if (target_arg != NULL)
  {
    char arg[MAX_INPUT_LENGTH] = {'\0'};

    strlcpy(arg, target_arg, sizeof(arg));
    one_argument_u(arg, target_arg);
    skip_spaces(&target_arg);

    /* Copy target to global cast_arg2, for use in spells like locate object */
    strlcpy(cast_arg2, target_arg, sizeof(cast_arg2));
  }

  if (IS_SET(SINFO.targets, TAR_IGNORE))
  {
    target = TRUE;
  }
  else if (target_arg != NULL && *target_arg)
  {
    number = get_number(&target_arg);
    if (!target && (IS_SET(SINFO.targets, TAR_CHAR_ROOM)))
    {
      if ((tch = get_char_vis(ch, target_arg, &number, FIND_CHAR_ROOM)) != NULL)
        target = TRUE;
    }
    if (!target && IS_SET(SINFO.targets, TAR_CHAR_WORLD))
      if ((tch = get_char_vis(ch, target_arg, &number, FIND_CHAR_WORLD)) != NULL)
        target = TRUE;

    if (!target && IS_SET(SINFO.targets, TAR_OBJ_INV))
      if ((tobj = get_obj_in_list_vis(ch, target_arg, &number, ch->carrying)) != NULL)
        target = TRUE;

    if (!target && IS_SET(SINFO.targets, TAR_OBJ_EQUIP))
    {
      for (i = 0; !target && i < NUM_WEARS; i++)
        if (GET_EQ(ch, i) && isname(target_arg, GET_EQ(ch, i)->name))
        {
          tobj = GET_EQ(ch, i);
          target = TRUE;
        }
    }
    if (!target && IS_SET(SINFO.targets, TAR_OBJ_ROOM))
      if ((tobj = get_obj_in_list_vis(ch, target_arg, &number, world[IN_ROOM(ch)].contents)) !=
          NULL)
        target = TRUE;

    if (!target && IS_SET(SINFO.targets, TAR_OBJ_WORLD))
      if ((tobj = get_obj_vis(ch, target_arg, &number)) != NULL)
        target = TRUE;
  }
  else if (!target && FIGHTING(ch) && SINFO.violent)
  {
    target = TRUE;
    tch = FIGHTING(ch);
  }
  else
  { /* if target string is empty */

    if (!target && IS_SET(SINFO.targets, TAR_FIGHT_SELF))
      if (FIGHTING(ch) != NULL)
      {
        tch = ch;
        target = TRUE;
      }
    if (!target && IS_SET(SINFO.targets, TAR_FIGHT_VICT))
      if (FIGHTING(ch) != NULL)
      {
        tch = FIGHTING(ch);
        target = TRUE;
      }
    /* if no target specified, and the spell isn't violent, default to self */
    if (!target && IS_SET(SINFO.targets, TAR_CHAR_ROOM) && !SINFO.violent)
    {
      tch = ch;
      target = TRUE;
    }
    if (subcmd == SCMD_WEAPON_TOUCH)
    {
      tch = ch;
      target = TRUE;
    }

    if (!target)
    {
      send_to_char(ch, "Upon %s should the %s be %s?\r\n",
                   IS_SET(SINFO.targets, TAR_OBJ_ROOM | TAR_OBJ_INV | TAR_OBJ_WORLD | TAR_OBJ_EQUIP)
                       ? "what"
                       : "who",
                   do_cast_types[subcmd][2], do_cast_types[subcmd][1]);
      return;
    }
  }

  if (target && (tch == ch) && SINFO.violent && (spellnum != SPELL_DISPEL_MAGIC) &&
      subcmd != SCMD_WEAPON_TOUCH)
  {
    send_to_char(ch, "You shouldn't %s that on yourself -- could be bad for your health!\r\n",
                 do_cast_types[subcmd][1]);
    return;
  }

  if (!target)
  {
    send_to_char(ch, "Cannot find the target of your %s!\r\n", do_cast_types[subcmd][2]);
    if (subcmd == SCMD_CAST_PSIONIC)
    {
      GET_PSP(ch) += psionic_powers[spellnum].psp_cost + GET_AUGMENT_PSP(ch);
      GET_AUGMENT_PSP(ch) = 0;
    }
    return;
  }

  if (ROOM_AFFECTED(ch->in_room, RAFF_ANTI_MAGIC))
  {
    send_to_char(ch, "Your magic fizzles out and dies!\r\n");
    act("$n's magic fizzles out and dies...", FALSE, ch, 0, 0, TO_ROOM);
    return;
  }

  if (ROOM_FLAGGED(IN_ROOM(ch), ROOM_NOMAGIC))
  {
    if (subcmd == SCMD_CAST_PSIONIC)
    {
      send_to_char(ch, "Your power fizzles out and dies.\r\n");
      act("$n's power fizzles out and dies.", FALSE, ch, 0, 0, TO_ROOM);
      return;
    }
    else
    {
      send_to_char(ch, "Your magic fizzles out and dies.\r\n");
      act("$n's magic fizzles out and dies.", FALSE, ch, 0, 0, TO_ROOM);
      return;
    }
  }

  if (ROOM_FLAGGED(IN_ROOM(ch), ROOM_PEACEFUL) &&
      (SINFO.violent || IS_SET(SINFO.routines, MAG_DAMAGE)))
  {
    send_to_char(ch, "A flash of white light fills the room, dispelling your violent %s!\r\n",
                 do_cast_types[subcmd][4]);
    act("White light from no particular source suddenly fills the room, then vanishes.", FALSE, ch,
        0, 0, TO_ROOM);
    return;
  }

  if ((tch != ch) && subcmd == SCMD_CAST_EXTRACT && !KNOWS_DISCOVERY(ch, ALC_DISC_INFUSION) &&
      SINFO.violent == FALSE)
  {
    send_to_char(ch, "You can only use extracts upon yourself!\r\n");
    return;
  }

  if (tch && affected_by_spell(tch, PSIONIC_MIND_TRAP) && !is_player_grouped(ch, tch))
  {
    if (psionic_powers[spellnum].power_type == TELEPATHY || is_spell_mind_affecting(spellnum))
    {
      if (IS_PSIONIC(ch))
      {
        GET_PSP(ch) -= dice(1, 6);
        GET_PSP(ch) = MAX(0, GET_PSP(ch));
        act("Your mental attack on $N triggered $S mind trap, and you feel some power lost!", false,
            ch, 0, tch, TO_CHAR);
        act("$n's mental attack on YOU has drained $m of some power, due to your mind trap affect!",
            false, ch, 0, tch, TO_VICT);
      }
      else
      {
        if (!savingthrow(tch, ch, SAVING_FORT, 0, CAST_SPELL, GET_PSIONIC_LEVEL(tch), NOSCHOOL))
        {
          new_affect(&af);
          af.spell = SPELL_AFFECT_MIND_TRAP_NAUSEA;
          af.duration = 1;
          SET_BIT_AR(af.bitvector, AFF_NAUSEATED);
          act("Your mental attack on $N has made YOU nauseated!", false, ch, 0, tch, TO_CHAR);
          act("$n's mental attack on YOU has made $m nauseated, due to your mind trap affect!",
              false, ch, 0, tch, TO_VICT);
          act("$n's mental attack on $N has made $m nauseated!", false, ch, 0, tch, TO_NOTVICT);
        }
      }
    }
  }

  if (subcmd == SCMD_WEAPON_TOUCH && GET_WEAPON_TOUCH_SPELL(ch) == 0)
  {
    GET_WEAPON_TOUCH_SPELL(ch) = spellnum;
  }

  /* METAMAGIC BUG FIX: Check spell availability with exact metamagic BEFORE casting */
  if (!IS_NPC(ch) && GET_LEVEL(ch) < LVL_IMMORT && subcmd != SCMD_CAST_SHADOW &&
      !canCastAtWill(ch, spellnum) && !isEpicSpell(spellnum) &&
      is_spellnum_psionic(spellnum) == FALSE)
  {
    /* For prepared casters, verify they have the exact spell+metamagic combination */
    int available_class = spell_prep_gen_check(ch, spellnum, metamagic);
    if (available_class == CLASS_UNDEFINED)
    {
      /* Log attempted exploit */
      if (metamagic > 0)
      {
        log("METAMAGIC_EXPLOIT: %s attempted to cast %s (spell %d) with metamagic %d but doesn't "
            "have it prepared",
            GET_NAME(ch), spell_name(spellnum), spellnum, metamagic);
      }

      send_to_char(ch, "You don't have that %s prepared with those metamagic options.\r\n",
                   do_cast_types[subcmd][2]);
      return;
    }
  }

  if (!set_pet_summon_choice(ch, spellnum, cast_arg3))
    return;
  {
    struct domain_entity_handle owner = domain_event_character_handle(ch);

    cast_spell(ch, tch, tobj, spellnum, metamagic);
    ch = domain_event_world_resolve_character(owner);
    if (ch != NULL && !IS_CASTING(ch))
    {
      ch->char_specials.summon_choice_spell = 0;
      ch->char_specials.summon_choice = 0;
    }
  }
}

/* assignment */
void spell_level(int spell, int chclass, int level)
{
  int bad = 0;

  if (spell < 0 || spell > MAX_SKILLS)
  {
    log("SYSERR: attempting assign to illegal spellnum %d/%d", spell, MAX_SKILLS);
    return;
  }

  if (chclass < 0 || chclass >= NUM_CLASSES)
  {
    log("SYSERR: assigning '%s' to illegal class %d/%d.", spell_name(spell), chclass,
        NUM_CLASSES - 1);
    bad = 1;
  }

  if (level < 0 || level > LVL_IMPL)
  {
    log("SYSERR: assigning '%s' to illegal level %d/%d.", spell_name(spell), level, LVL_IMPL);
    bad = 1;
  }

  if (!bad)
    spell_info[spell].min_level[chclass] = level;
}

void spellabilo(int spl, const char *name, int max_psp, int min_psp, int psp_change, int minpos,
                int targets, int violent, int routines, const char *wearoff, int time, int memtime,
                int school, int effective_level, bool quest)
{
  spello(spl, name, max_psp, min_psp, psp_change, minpos, targets, violent, routines, wearoff, time,
         memtime, school, quest);
  spell_info[spl].effective_level = effective_level;
}

/* Assign the spells on boot up */
void spello(int spl, const char *name, int max_psp, int min_psp, int psp_change, int minpos,
            int targets, int violent, int routines, const char *wearoff, int time, int memtime,
            int school, bool quest)
{
  int i;

  for (i = 0; i < NUM_CLASSES; i++)
    spell_info[spl].min_level[i] = LVL_IMMORT;
  for (i = 0; i < NUM_DOMAINS; i++)
    spell_info[spl].domain[i] = LVL_IMMORT;
  spell_info[spl].psp_max = max_psp;
  spell_info[spl].psp_min = min_psp;
  spell_info[spl].psp_change = psp_change;
  spell_info[spl].min_position = (byte)minpos;
  spell_info[spl].targets = targets;
  spell_info[spl].violent = (byte)violent;
  spell_info[spl].routines = routines;
  spell_info[spl].name = name;
  if (wearoff == 0)
  {
    char buf[MEDIUM_STRING] = {'\0'};
    snprintf(buf, sizeof(buf), "Your '%s' effect has expired", name);
    /* Free previous allocation if it exists and is not a constant */
    if (spell_info[spl].wear_off_msg && spell_info[spl].wear_off_msg != unused_wearoff)
      free(spell_info[spl].wear_off_msg);
    spell_info[spl].wear_off_msg = strdup(buf);
  }
  else
  {
    /* Free previous allocation if it exists and is not a constant */
    if (spell_info[spl].wear_off_msg && spell_info[spl].wear_off_msg != unused_wearoff)
      free(spell_info[spl].wear_off_msg);
    /* Always strdup to ensure we own the memory and can safely free it later */
    spell_info[spl].wear_off_msg = strdup(wearoff);
  }
  spell_info[spl].time = time;
  spell_info[spl].memtime = memtime;
  spell_info[spl].schoolOfMagic = school;
  spell_info[spl].quest = quest;
  spell_info[spl].cant_cast = false;
  spell_info[spl].no_player = false;

  spell_info[spl].actual_ability = true;
}

static void CantCast(int spl)
{
  spell_info[spl].cant_cast = true;
  spell_info[spl].no_player = true;
}

// static void skillo_full(int spl, const char *name, int max_psp, int min_psp,
//                         int psp_change, int minpos, int targets, int violent,
//                         int routines, const char *wearoff, int time, int memtime, int school,
//                         bool quest)
// {
//   int i;

//   for (i = 0; i < NUM_CLASSES; i++)
//     skill_info[spl].min_level[i] = LVL_IMMORT;
//   for (i = 0; i < NUM_DOMAINS; i++)
//     skill_info[spl].domain[i] = LVL_IMMORT;
//   skill_info[spl].psp_max = max_psp;
//   skill_info[spl].psp_min = min_psp;
//   skill_info[spl].psp_change = psp_change;
//   skill_info[spl].min_position = minpos;
//   skill_info[spl].targets = targets;
//   skill_info[spl].violent = violent;
//   skill_info[spl].routines = routines;
//   skill_info[spl].name = name;
//   if (wearoff == 0)
//   {
//     char buf[MEDIUM_STRING] = {'\0'};
//     snprintf(buf, sizeof(buf), "Your '%s' effect has expired", name);
//     skill_info[spl].wear_off_msg = strdup(buf);
//   }
//   else
//   {
//     skill_info[spl].wear_off_msg = wearoff;
//   }
//   skill_info[spl].time = time;
//   skill_info[spl].memtime = memtime;
//   skill_info[spl].schoolOfMagic = school;
//   skill_info[spl].quest = quest;
// }

/* initializing the spells as unknown for missing info */
void unused_spell(int spl)
{
  int i;

  /* Release the owned wear-off text before resetting an initialized slot. */
  if (spell_info[spl].wear_off_msg && spell_info[spl].wear_off_msg != unused_wearoff)
    free(spell_info[spl].wear_off_msg);

  for (i = 0; i < NUM_CLASSES; i++)
    spell_info[spl].min_level[i] = LVL_IMPL + 1;
  for (i = 0; i < NUM_DOMAINS; i++)
    spell_info[spl].domain[i] = LVL_IMPL + 1;
  spell_info[spl].psp_max = 0;
  spell_info[spl].psp_min = 0;
  spell_info[spl].psp_change = 0;
  spell_info[spl].min_position = POS_DEAD;
  spell_info[spl].targets = 0;
  spell_info[spl].violent = 0;
  spell_info[spl].routines = 0;
  spell_info[spl].name = unused_spellname;
  spell_info[spl].wear_off_msg = unused_wearoff;
  spell_info[spl].time = 0;
  spell_info[spl].memtime = 0;
  spell_info[spl].schoolOfMagic = NOSCHOOL; // noschool
  spell_info[spl].quest = FALSE;
  spell_info[spl].ritual_spell = FALSE;
  spell_info[spl].is_cantrip = FALSE;
  spell_info[spl].actual_ability = FALSE;
}

static void unused_skill(int spl)
{
  int i;

  for (i = 0; i < NUM_CLASSES; i++)
    skill_info[spl].min_level[i] = LVL_IMPL + 1;
  for (i = 0; i < NUM_DOMAINS; i++)
    skill_info[spl].domain[i] = LVL_IMPL + 1;
  skill_info[spl].psp_max = 0;
  skill_info[spl].psp_min = 0;
  skill_info[spl].psp_change = 0;
  skill_info[spl].min_position = POS_DEAD;
  skill_info[spl].targets = 0;
  skill_info[spl].violent = 0;
  skill_info[spl].routines = 0;
  skill_info[spl].name = unused_spellname;
  skill_info[spl].wear_off_msg = unused_wearoff;
  skill_info[spl].time = 0;
  skill_info[spl].memtime = 0;
  skill_info[spl].schoolOfMagic = NOSCHOOL; // noschool
  skill_info[spl].quest = FALSE;
}

static void affecto(int effect, const char *name, const char *wearoff)
{
  spello(effect, name, 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_AFFECTS, wearoff, 0, 0,
         NOSCHOOL, FALSE);
  spell_info[effect].actual_ability = false;
  spell_info[effect].no_player = true;
}

#define skillo(skill, name, category)                                                              \
  spello(skill, name, 0, 0, 0, 0, 0, 0, 0, NULL, 0, 0, category, FALSE);

/* Arguments for spello calls:
 * spellnum, maxpsp, minpsp, pspchng, minpos, targets, violent?, routines.
 * spellnum:  Number of the spell.  Usually the symbolic name as defined in
 *  spells.h (such as SPELL_HEAL).
 * spellname: The name of the spell.
 * maxpsp :  The maximum psp this spell will take (i.e., the psp it
 *  will take when the player first gets the spell).
 * minpsp :  The minimum psp this spell will take, no matter how high
 *  level the caster is.
 * pspchng:  The change in psp for the spell from level to level.  This
 *  number should be positive, but represents the reduction in psp cost as
 *  the caster's level increases.
 * minpos  :  Minimum position the caster must be in for the spell to work
 *  (usually fighting or standing).
 * targets :  A "list" of the valid targets for the spell, joined with bitwise
 *  OR ('|').
 * violent :  TRUE or FALSE, depending on if this is considered a violent
 *  spell and should not be cast in PEACEFUL rooms or on yourself.  Should be
 *  set on any spell that inflicts damage, is considered aggressive (i.e.
 *  charm, curse), or is otherwise nasty.
 * routines:  A list of magic routines which are associated with this spell
 *  if the spell uses spell templates.  Also joined with bitwise OR ('|').
 * time:  casting time of the spell
 * memtime:  memtime of the spell
 * schoolOfMagic:  if magical spell, which school does it belong?
 *  Note about - schoolOfMagic:  for skills this is used to categorize it
 * quest:  quest spell or not?  TRUE or FALSE
 */
void mag_assign_spells(void)
{
  int i;

  /* Do not change the loop below. */
  for (i = 0; i <= TOP_SKILL_DEFINE; i++)
    unused_spell(i);
  for (i = 0; i <= TOP_SKILL_DEFINE; i++)
    unused_skill(i);
  /* Do not change the loop above. */

  /** let's start by assigning the psionic powers from psionics.c */
  assign_psionic_powers();

  // sorted the spells by shared / magical / divine, and by circle
  // in each category (school) -zusuk
  /* please leave these here for my usage -zusuk */
  /* evocation */
  /* conjuration */
  /* necromancy */
  /* enchantment */
  /* illusion */
  /* divination */
  /* abjuration */
  /* transmutation */

  // shared
  spello(SPELL_INFRAVISION, "infravision", 0, 0, 0, POS_FIGHTING, // enchant
         TAR_CHAR_ROOM, FALSE, MAG_AFFECTS, "Your night vision seems to fade.", 13, 13,
         TRANSMUTATION,
         FALSE);                                        // wizard 4, cleric 4
  spello(SPELL_POISON, "poison", 0, 0, 0, POS_FIGHTING, // enchantment
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_OBJ_INV, TRUE, MAG_AFFECTS | MAG_ALTER_OBJS,
         "You feel less sick.", 5, 13, NECROMANCY, FALSE); // wizard 4, cleric 5
  spello(SPELL_ENERGY_DRAIN, "energy drain", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE | MAG_MANUAL, NULL, 9, 23, NECROMANCY, FALSE); // wizard 9, cleric 9
  spello(SPELL_REMOVE_CURSE, "remove curse", 0, 0, 0, POS_FIGHTING,      // abjur
         TAR_CHAR_ROOM | TAR_OBJ_INV | TAR_OBJ_EQUIP, FALSE, MAG_UNAFFECTS | MAG_ALTER_OBJS, NULL,
         4, 13, CONJURATION, FALSE); // wizard 4, cleric 4
  spello(SPELL_DISPEL_INVIS, "dispel invis", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_OBJ_INV | TAR_OBJ_EQUIP, FALSE, MAG_UNAFFECTS | MAG_ALTER_OBJS, NULL,
         4, 13, ABJURATION, FALSE);
  spello(SPELL_ENDURANCE, "endurance", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your magical endurance has faded away.", 2, 11, TRANSMUTATION,
         FALSE); // wizard 1, cleric 1
  spello(SPELL_RESIST_ENERGY, "resist energy", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your energy resistance dissipates.", 2, 11, ABJURATION,
         FALSE); // wizard 1, cleric 1
  spello(SPELL_CUNNING, "cunning", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your magical cunning has faded away.", 3, 11, TRANSMUTATION, FALSE); // wizard 2, cleric 3
  spello(SPELL_WISDOM, "wisdom", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your magical wisdom has faded away.", 3, 11, TRANSMUTATION, FALSE); // wizard 2, cleric 2
  spello(SPELL_CHARISMA, "charisma", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your magical charisma has faded away.", 3, 11, TRANSMUTATION,
         FALSE); // wizard 2, cleric 2
  spello(SPELL_CONTROL_WEATHER, "control weather", 72, 57, 1, POS_STANDING, TAR_IGNORE, FALSE,
         MAG_MANUAL, NULL, 14, 19, TRANSMUTATION, FALSE); // wiz 7, cleric x
  spello(SPELL_NEGATIVE_ENERGY_RAY, "negative energy ray", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 1, 7, NECROMANCY,
         FALSE); // wiz 1, cleric 1
  spello(SPELL_ENDURE_ELEMENTS, "endure elements", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You feel your element protection wear off.", 2, 7, ABJURATION,
         FALSE); // wiz1 cle1
  spello(SPELL_PROT_FROM_EVIL, "protection from evil", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You feel less protected from evil.", 5, 7, ABJURATION, FALSE); // wiz1 cle1
  spello(SPELL_PROT_FROM_GOOD, "protection from good", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You feel less protected from good.", 5, 7, ABJURATION, FALSE); // wiz1 cle1
  spello(SPELL_SUMMON_CREATURE_1, "summon creature i", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 5, 10, CONJURATION, FALSE); // wiz1, cle1
  spello(SPELL_STRENGTH, "strength", 65, 50, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You feel weaker.", 2, 7, TRANSMUTATION, FALSE); // wiz2, cle1
  spello(SPELL_GRACE, "grace", 65, 50, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You feel less dexterous.", 2, 7, TRANSMUTATION, FALSE); // wiz2, cle1
  spello(SPELL_SCARE, "scare", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_AFFECTS, "You no longer feel scared.", 1, 7, NECROMANCY, FALSE); // wiz1, cle2
  spello(SPELL_FEAR, "cause fear", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_AFFECTS, "You no longer feel afraid.", 1, 7, NECROMANCY, FALSE); // wiz4, cle5
  spello(SPELL_SUMMON_CREATURE_2, "summon creature ii", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 6, 9, CONJURATION, FALSE); // wiz2, cle2
  spello(SPELL_DETECT_MAGIC, "detect magic", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "The detect magic wears off.", 1, 9, DIVINATION, FALSE); // wiz2, cle2
  spello(SPELL_DARKNESS, "darkness", 0, 0, 0, POS_STANDING, TAR_IGNORE, FALSE, MAG_ROOM,
         "The cloak of darkness in the area dissolves.", 5, 9, EVOCATION, FALSE); // wiz2, cle2
  spello(SPELL_SUMMON_CREATURE_3, "summon creature iii", 95, 80, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 7, 11, CONJURATION, FALSE); // wiz3, cle3
  spello(SPELL_DEAFNESS, "deafness", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You feel like you can hear again.", 3, 11, NECROMANCY, FALSE); // wiz2, cle3
  spello(SPELL_DISPEL_MAGIC, "dispel magic", 65, 50, 1, POS_FIGHTING,
         TAR_OBJ_ROOM | TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_MANUAL, NULL, 4, 11, ABJURATION,
         FALSE); // wiz3, cle3
  spello(SPELL_ANIMATE_DEAD, "animate dead", 72, 57, 1, POS_FIGHTING, TAR_OBJ_ROOM, FALSE,
         MAG_SUMMONS, NULL, 10, 13, NECROMANCY, FALSE); // wiz4, cle3
  spello(SPELL_SUMMON_CREATURE_4, "summon creature iv", 95, 80, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 8, 13, CONJURATION, FALSE); // wiz4, cle4
  spello(SPELL_BLINDNESS, "blindness", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You feel a cloak of blindness dissolve.", 3, 11, NECROMANCY, FALSE); // wiz2, cle3
  spello(SPELL_CIRCLE_A_EVIL, "circle against evil", 58, 43, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, NULL, 7, 13, ABJURATION, FALSE); // wiz3 cle4
  spello(SPELL_CIRCLE_A_GOOD, "circle against good", 58, 43, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, NULL, 7, 13, ABJURATION, FALSE); // wiz3 cle4
  spello(SPELL_CURSE, "bestow curse", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_OBJ_INV, TRUE, MAG_AFFECTS | MAG_ALTER_OBJS,
         "You feel more optimistic.", 7, 13, NECROMANCY, FALSE); // wiz4 cle4
  spell_info[SPELL_CURSE].touch_spell = TRUE;

  spello(SPELL_DAYLIGHT, "daylight", 50, 25, 5, POS_STANDING, TAR_IGNORE, FALSE, MAG_ROOM,
         "The artificial daylight fades away.", 6, 13, EVOCATION, FALSE); // wiz3, cle4
  spello(SPELL_SUMMON_CREATURE_6, "summon creature vi", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 9, 17, CONJURATION, FALSE); // wiz6 cle6
  spello(SPELL_EYEBITE, "eyebite", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_AFFECTS | MAG_ALTER_OBJS, "You feel the disease fade away.", 6, 17, NECROMANCY,
         FALSE);                                                              // wiz6 cle6
  spello(SPELL_MASS_WISDOM, "mass wisdom", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, // wiz7, cle6
         FALSE, MAG_GROUPS, "The wisdom spell fades away.", 5, 19, TRANSMUTATION,
         FALSE);                                                                  // wiz7, cle6
  spello(SPELL_MASS_CHARISMA, "mass charisma", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, // wiz7, cle6
         FALSE, MAG_GROUPS, "The charisma spell fades away.", 5, 19, TRANSMUTATION, FALSE);
  spello(SPELL_MASS_CUNNING, "mass cunning", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS,
         "The cunning spell fades away.", 5, 19, TRANSMUTATION, FALSE);
  spello(SPELL_MASS_STRENGTH, "mass strength", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS,
         "You feel weaker.", 5, 19, TRANSMUTATION, FALSE);
  spello(SPELL_MASS_GRACE, "mass grace", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS,
         "You feel less dexterous.", 5, 19, TRANSMUTATION, FALSE);
  spello(SPELL_MASS_ENDURANCE, "mass endurance", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, "Your magical endurance has faded away.", 5, 19, TRANSMUTATION, FALSE);
  /**  end shared list **/

  // shared epic
  spello(SPELL_DRAGON_KNIGHT, "dragon knight", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 12, 1, CONJURATION, FALSE);
  spello(SPELL_GREATER_RUIN, "greater ruin", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE, NULL, 6, 1, NECROMANCY, FALSE);
  spello(SPELL_HELLBALL, "hellball", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS, NULL, 6, 1,
         EVOCATION, FALSE);
  spello(SPELL_MUMMY_DUST, "mummy dust", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_SUMMONS,
         NULL, 14, 1, NECROMANCY, FALSE);

  // paladin
  /* = =  4th circle  = = */
  spello(SPELL_HOLY_SWORD, "holy weapon", 37, 22, 1, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_CREATIONS,
         NULL, 2, 23, EVOCATION, FALSE);

  // blackguard
  spello(SPELL_UNHOLY_SWORD, "unholy weapon", 37, 22, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_CREATIONS, NULL, 2, 23, EVOCATION, FALSE);

  // magical

  /* = =  cantrips  = = */
  /* evocation */
  spello(SPELL_ACID_SPLASH, "acid splash", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE, NULL, 0, 1, EVOCATION, FALSE);
  spello(SPELL_ARCANE_MARK, "arcane mark", 0, 0, 0, POS_STANDING, TAR_OBJ_INV, FALSE, MAG_MANUAL,
         NULL, 0, 1, TRANSMUTATION, FALSE);
  spello(SPELL_RAY_OF_FROST, "ray of frost", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE, NULL, 0, 1, EVOCATION, FALSE);
  spello(SPELL_FIRE_BOLT, "fire bolt", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_DAMAGE, NULL, 0, 1, EVOCATION, FALSE);
  spello(SPELL_JOLT, "jolt", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_DAMAGE, NULL, 0, 1, EVOCATION, FALSE);
  spello(SPELL_DISRUPT_UNDEAD, "disrupt undead", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 0, 1, EVOCATION, FALSE);
  spello(SPELL_ENHANCED_DIPLOMACY, "enhanced diplomacy", 0, 0, 0, POS_STANDING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS, "Your diplomatic focus fades.", 0, 1,
         ENCHANTMENT, FALSE);
  spello(SPELL_FLARE, "flare", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_AFFECTS, "The dazzling light fades.", 0, 1, EVOCATION, FALSE);
  spello(SPELL_GRASP, "grasp", 0, 0, 0, POS_STANDING, TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE,
         MAG_AFFECTS, "Your enhanced grip relaxes.", 0, 1, TRANSMUTATION, FALSE);
  spello(SPELL_GUIDANCE, "guidance", 0, 0, 0, POS_STANDING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You feel less guided.", 0, 1, DIVINATION, FALSE);
  spello(SPELL_LULLABY, "lullaby", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_AFFECTS, "The soothing melody leaves your mind.", 0, 1, ENCHANTMENT, FALSE);
  spello(SPELL_ROOT, "root", 0, 0, 0, POS_STANDING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You feel less rooted in place.", 0, 1, ABJURATION, FALSE);
  spello(SPELL_STABILIZE, "stabilize", 0, 0, 0, POS_STANDING, TAR_CHAR_ROOM, FALSE, MAG_POINTS,
         NULL, 0, 1, CONJURATION, FALSE);
  spello(SPELL_SUMMON_INSTRUMENT, "summon instrument", 0, 0, 0, POS_STANDING, TAR_IGNORE, FALSE,
         MAG_MANUAL, NULL, 0, 1, CONJURATION, FALSE);
  spello(SPELL_VIRTUE, "virtue", 0, 0, 0, POS_STANDING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your momentary vigor fades.", 0, 1, ABJURATION, FALSE);
  spello(SPELL_CONTINUAL_LIGHT, "continual light", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_CREATIONS, NULL, 0, 1, EVOCATION, FALSE);
  spello(SPELL_TOUCH_OF_FATIGUE, "touch of fatigue", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_AFFECTS, "You fatigue passes.", 0, 1, NECROMANCY,
         FALSE);
  spello(SPELL_DETECT_POISON, "detect poison", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_OBJ_INV | TAR_OBJ_ROOM, FALSE, MAG_MANUAL,
         "The detect poison wears off.", 0, 1, DIVINATION, FALSE);

  spell_info[SPELL_ACID_SPLASH].is_cantrip = TRUE;
  spell_info[SPELL_RAY_OF_FROST].is_cantrip = TRUE;
  spell_info[SPELL_FIRE_BOLT].is_cantrip = TRUE;
  spell_info[SPELL_JOLT].is_cantrip = TRUE;
  spell_info[SPELL_DISRUPT_UNDEAD].is_cantrip = TRUE;
  spell_info[SPELL_ARCANE_MARK].is_cantrip = TRUE;
  spell_info[SPELL_ENHANCED_DIPLOMACY].is_cantrip = TRUE;
  spell_info[SPELL_FLARE].is_cantrip = TRUE;
  spell_info[SPELL_GRASP].is_cantrip = TRUE;
  spell_info[SPELL_GUIDANCE].is_cantrip = TRUE;
  spell_info[SPELL_LULLABY].is_cantrip = TRUE;
  spell_info[SPELL_ROOT].is_cantrip = TRUE;
  spell_info[SPELL_STABILIZE].is_cantrip = TRUE;
  spell_info[SPELL_SUMMON_INSTRUMENT].is_cantrip = TRUE;
  spell_info[SPELL_VIRTUE].is_cantrip = TRUE;
  spell_info[SPELL_CONTINUAL_LIGHT].is_cantrip = TRUE;
  spell_info[SPELL_TOUCH_OF_FATIGUE].is_cantrip = TRUE;
  spell_info[SPELL_DETECT_POISON].is_cantrip = TRUE;

  spello(SPELL_DAZE_MONSTER, "daze monster", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_AFFECTS, "You are no longer dazed.", 0, 7, ENCHANTMENT, FALSE);
  // 4th level
  spello(SPELL_MASS_DAZE, "mass daze monster", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_GROUPS, "You are no longer dazed.", 7, 13,
         ENCHANTMENT, FALSE);

  /* = =  1st circle  = = */
  /* evocation */
  spello(SPELL_MAGIC_MISSILE, "magic missile", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_LOOPS, NULL, 0, 7, EVOCATION, FALSE);
  spello(SPELL_HORIZIKAULS_BOOM, "horizikauls boom", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE | MAG_AFFECTS, NULL, 1, 7, EVOCATION,
         FALSE);
  spello(SPELL_BURNING_HANDS, "burning hands", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 1, 7, EVOCATION, FALSE);
  spello(SPELL_CORROSIVE_TOUCH, "corrosive touch", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 1, 7, CONJURATION, FALSE);
  spello(SPELL_HELLISH_REBUKE, "hellish rebuke", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 0, 7, EVOCATION, FALSE);
  spello(SPELL_FAERIE_FIRE, "faerie fire", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_AFFECTS, NULL, 1, 7, EVOCATION, FALSE);
  spello(SPELL_PRODUCE_FLAME, "produce flame", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 3, 7, EVOCATION, FALSE);
  /* conjuration */
  spello(SPELL_ICE_DAGGER, "ice dagger", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE, NULL, 1, 7, CONJURATION, FALSE);
  spello(SPELL_PLANAR_HEALING, "planar healing", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your planar healing has expired.", 1, 7, CONJURATION, FALSE);
  // 4th level
  spello(SPELL_GREATER_PLANAR_HEALING, "greater planar healing", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_AFFECTS, "Your greater planar healing has expired.", 7, 13,
         CONJURATION, FALSE);

  spello(SPELL_MAGE_ARMOR, "mage armor", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You feel less protected.", 4, 7, CONJURATION, FALSE);
  spello(SPELL_OBSCURING_MIST, "obscuring mist", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_ROOM,
         "The obscuring mist begins to dissipate.", 3, 7, CONJURATION, FALSE);
  spello(SPELL_SUMMON_NATURES_ALLY_1, "natures ally i", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 4, 7, CONJURATION, FALSE);
  spello(SPELL_MOUNT, "summon mount", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_SUMMONS, NULL,
         4, 7, CONJURATION, FALSE);
  // summon creature 1 - shared
  /* necromancy */
  spello(SPELL_CHILL_TOUCH, "chill touch", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE | MAG_AFFECTS, "You feel your strength return.", 1, 7, NECROMANCY, FALSE);
  spell_info[SPELL_CHILL_TOUCH].touch_spell = TRUE;

  spello(SPELL_RAY_OF_ENFEEBLEMENT, "ray of enfeeblement", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS, "You feel your strength return.", 1, 7,
         NECROMANCY, FALSE);
  // negative energy ray - shared
  /* enchantment */

  spello(SPELL_GIRD_ALLIES, "gird allies", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_MANUAL,
         "You feel less protected.", 4, 7, ABJURATION, FALSE);

  spello(SPELL_CHARM_ANIMAL, "charm animal", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_NOT_SELF,
         FALSE, MAG_MANUAL, "You feel more self-confident.", 4, 7, ENCHANTMENT, FALSE);
  spello(SPELL_CHARM, "charm person", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_NOT_SELF, FALSE,
         MAG_MANUAL, "You feel more self-confident.", 4, 7, ENCHANTMENT, FALSE);
  spello(SPELL_CHARM_MONSTER, "charm monster", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_NOT_SELF,
         FALSE, MAG_MANUAL, "You feel more self-confident.", 10, 13, ENCHANTMENT, FALSE);
  spello(SPELL_MASS_CHARM_MONSTER, "mass charm monster", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AREAS, "You feel more self-confident.", 10, 13, ENCHANTMENT, FALSE);
  spello(SPELL_ENCHANT_ITEM, "enchant item", 0, 0, 0, POS_FIGHTING, TAR_OBJ_INV, FALSE, MAG_MANUAL,
         NULL, 5, 7, ENCHANTMENT, FALSE);
  spello(SPELL_SLEEP, "sleep", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_AFFECTS, "You feel less tired.", 4, 7, ENCHANTMENT, FALSE);
  /* illusion */
  spello(SPELL_COLOR_SPRAY, "color spray", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE | MAG_AFFECTS, NULL, 1, 7, ILLUSION, FALSE);
  // scare - shared
  spello(SPELL_TRUE_STRIKE, "true strike", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You feel you are no longer able to strike true!", 0, 7, DIVINATION, FALSE);
  /* divination */
  spello(SPELL_IDENTIFY, "identify", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_OBJ_INV | TAR_OBJ_ROOM, FALSE, MAG_MANUAL, NULL, 5, 7, DIVINATION,
         FALSE);
  spello(SPELL_MASS_IDENTIFY, "mass identify", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_MANUAL, NULL, 5, 7, DIVINATION, FALSE);
  spello(SPELL_SHELGARNS_BLADE, "shelgarns blade", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 6, 7, CONJURATION, FALSE);
  spello(SPELL_GREASE, "grease", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_AFFECTS, "You feel the grease spell wear off.", 1, 7, CONJURATION, FALSE);
  /* abjuration */
  // endure elements - shared
  // protect from evil - shared
  // protect from good - shared
  /* transmutation */
  spello(SPELL_EXPEDITIOUS_RETREAT, "expeditious retreat", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_AFFECTS, "You feel less expeditious.", 0, 7, TRANSMUTATION, FALSE);
  spello(SPELL_GOODBERRY, "goodberry", 0, 0, 0, POS_STANDING, TAR_IGNORE, FALSE, MAG_CREATIONS,
         NULL, 3, 7, TRANSMUTATION, FALSE);
  spello(SPELL_IRON_GUTS, "iron guts", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your guts feel less resilient.", 3, 7, TRANSMUTATION, FALSE);
  spello(SPELL_JUMP, "jump", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You feel your jumping ability return to normal.", 3, 7, TRANSMUTATION, FALSE);
  spello(SPELL_MAGIC_FANG, "magic fang", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your magic fang wears off.", 3, 7, TRANSMUTATION, FALSE);
  spello(SPELL_ENTANGLE, "entangle", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "The vines around your feet turn to dust.", 3, 7, TRANSMUTATION, FALSE);
  spello(SPELL_MAGIC_STONE, "magic stone", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_CREATIONS,
         NULL, 3, 7, TRANSMUTATION, FALSE);
  spello(SPELL_SHIELD, "mage shield", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your magical shield fades away.", 3, 7, ABJURATION, FALSE);
  spello(SPELL_ANT_HAUL, "ant haul", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your enhanced carrying capacity has faded.", 3, 7, TRANSMUTATION, FALSE);
  /* = =  2nd circle  = = */
  // transmutation
  spello(SPELL_MASS_ANT_HAUL, "mass ant haul", 58, 43, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, NULL, 5, 16, TRANSMUTATION, FALSE);
  /* evocation */
  spello(SPELL_ACID_ARROW, "acid arrow", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_MANUAL, NULL, 2, 9, CONJURATION, FALSE);
  spello(SPELL_SHOCKING_GRASP, "shocking grasp", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 2, 9, EVOCATION, FALSE);
  spell_info[SPELL_SHOCKING_GRASP].touch_spell = TRUE;

  spello(SPELL_SCORCHING_RAY, "scorching ray", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_LOOPS, NULL, 2, 9, EVOCATION, FALSE);
  spello(SPELL_CONTINUAL_FLAME, "continual flame", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_CREATIONS, NULL, 5, 9, EVOCATION, FALSE);
  spello(SPELL_FLAME_BLADE, "flame blade", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE, NULL, 2, 9, EVOCATION, FALSE);
  spello(SPELL_FLAMING_SPHERE, "flaming sphere", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS,
         NULL, 5, 9, EVOCATION, FALSE);
  /* conjuration */
  // summon creature 2 - shared
  spello(SPELL_GLITTERDUST, "glitterdust", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS, NULL,
         5, 9, CONJURATION, FALSE);
  spello(SPELL_SUMMON_NATURES_ALLY_2, "natures ally ii", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 4, 9, CONJURATION, FALSE);
  spello(SPELL_SUMMON_SWARM, "summon swarm", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS,
         NULL, 5, 9, CONJURATION, FALSE);
  spello(SPELL_WEB, "web", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_AFFECTS,
         "You feel the sticky strands of the magical web dissolve.", 2, 9, CONJURATION, FALSE);
  spello(SPELL_CUSHIONING_BANDS, "cushioning bands", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You feel unseen bands of force strengthen your durability.", 2, 9,
         ABJURATION, FALSE);
  spello(SPELL_COMMUNAL_MOUNT, "communal summon mount", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, NULL, 4, 7, CONJURATION, FALSE);
  /* necromancy */
  // blindness - shared
  spello(SPELL_FALSE_LIFE, "false life", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You feel your necromantic-life drain away.", 4, 9, NECROMANCY, FALSE);

  spello(SPELL_MASS_FALSE_LIFE, "mass false life", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_GROUPS, "You feel your necromantic-life drain away.", 4, 9, NECROMANCY, FALSE);

  /* enchantment */
  spello(SPELL_HIDEOUS_LAUGHTER, "hideous laughter", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You feel able to control your laughter again.", 2, 9, ENCHANTMENT, FALSE);
  spello(SPELL_HOLD_ANIMAL, "hold animal", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You feel able to control yourself again.", 3, 9, ENCHANTMENT, FALSE);
  spello(SPELL_TOUCH_OF_IDIOCY, "touch of idiocy", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You begin to feel less incompetent.", 2, 9, ENCHANTMENT, FALSE);
  spell_info[SPELL_TOUCH_OF_IDIOCY].touch_spell = TRUE;

  spello(SPELL_CONFUSION, "confusion", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "The confusion fogging your mind has passed.", 2, 9, ENCHANTMENT, FALSE);
  /* illusion */
  spello(SPELL_BLUR, "blur", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You feel your blur spell wear off.", 2, 9, ILLUSION, FALSE);
  spello(SPELL_INVISIBLE, "invisibility", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_OBJ_INV | TAR_OBJ_ROOM, FALSE, MAG_AFFECTS | MAG_ALTER_OBJS,
         "You feel yourself exposed.", 4, 9, ILLUSION, FALSE);
  spello(SPELL_MIRROR_IMAGE, "mirror image", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You watch as your images vanish.", 3, 9, ILLUSION, FALSE);
  spello(SPELL_MINOR_ILLUSION, "minor illusion", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You watch as your duplicateimage vanishes.", 3, 9, ILLUSION, FALSE);
  /* divination */
  spello(SPELL_DETECT_INVIS, "detect invisibility", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your eyes stop tingling.", 1, 9, DIVINATION, FALSE);
  // detect magic - shared
  // darkness - shared
  /* abjuration */
  // resist energy
  spello(SPELL_ENERGY_SPHERE, "energy sphere", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 2, 9, ABJURATION, FALSE);
  /* transmutation */
  spello(SPELL_BARKSKIN, "barkskin", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You feel your barkskin wear off.", 3, 9, TRANSMUTATION, FALSE);
  // endurance - shared
  // strengrth - shared
  // grace - shared

  // 3rd cricle
  /* evocation */
  spello(SPELL_LIGHTNING_BOLT, "lightning bolt", 44, 29, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 3, 11, EVOCATION, FALSE);
  spello(SPELL_FIREBALL, "fireball", 44, 29, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_AREAS, NULL, 3, 11, EVOCATION, FALSE);
  spello(SPELL_SPLINTER_STORM, "splinter storm", 44, 29, 1, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AREAS, NULL, 3, 11, EVOCATION, FALSE);
  spello(SPELL_FLAME_ARROW, "flame arrow", 44, 29, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_LOOPS, NULL, 3, 11, TRANSMUTATION, FALSE);
  spello(SPELL_WATER_BREATHE, "water breathe", 79, 64, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your water breathe enchantment fades away.", 7, 11, TRANSMUTATION, FALSE);
  /* conjuration */
  spello(SPELL_SUMMON_NATURES_ALLY_3, "natures ally iii", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 5, 11, CONJURATION, FALSE);
  // summon creature 3 - shared
  spello(SPELL_PHANTOM_STEED, "phantom steed", 95, 80, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 7, 11, CONJURATION, FALSE);
  spello(SPELL_GHOST_WOLF, "ghost wolf", 95, 80, 1, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_SUMMONS,
         NULL, 9, 11, CONJURATION, FALSE);
  spello(SPELL_STINKING_CLOUD, "stinking cloud", 65, 50, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_ROOM, "You watch as the noxious gasses fade away.", 4, 11, CONJURATION, FALSE);
  /* necromancy */
  spello(SPELL_BLIGHT, "blight", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_DAMAGE, NULL, 4, 11, NECROMANCY, FALSE);
  spello(SPELL_CONTAGION, "contagion", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_AFFECTS, "You feel much better as your disease wears off.", 5, 11, NECROMANCY, FALSE);
  spello(SPELL_HALT_UNDEAD, "halt undead", 65, 50, 1, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS,
         "You feel the necromantic halt spell fade away.", 5, 11, NECROMANCY, FALSE);
  spello(SPELL_VAMPIRIC_TOUCH, "vampiric touch", 44, 29, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE | MAG_POINTS, NULL, 3, 11, NECROMANCY,
         FALSE);
  spell_info[SPELL_VAMPIRIC_TOUCH].touch_spell = TRUE;

  spello(SPELL_HEROISM, "deathly heroism", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your deathly heroism fades away.", 4, 11, ENCHANTMENT, FALSE);
  /* enchantment */
  spello(SPELL_FLY, "fly", 37, 22, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You drift slowly to the ground.", 3, 11, TRANSMUTATION, FALSE);
  spello(SPELL_HOLD_PERSON, "hold person", 65, 50, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You feel able to move again.", 3, 7, ENCHANTMENT, FALSE);
  // 4th level
  spello(SPELL_HOLD_MONSTER, "hold monster", 65, 50, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You feel able to move again.", 7, 13, ENCHANTMENT, FALSE);
  spello(SPELL_DEEP_SLUMBER, "deep slumber", 58, 43, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS, "You feel less tired.", 4, 11,
         ENCHANTMENT, FALSE);
  /* illusion */
  spello(SPELL_WALL_OF_FOG, "wall of fog", 50, 25, 5, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_ROOM,
         "The wall of fog blows away.", 6, 11, ILLUSION, FALSE);
  spello(SPELL_INVISIBILITY_SPHERE, "invisibility sphere", 58, 43, 1, POS_FIGHTING, TAR_IGNORE,
         FALSE, MAG_GROUPS, NULL, 7, 11, ILLUSION, FALSE);
  // daylight - shared
  /* divination */
  spello(SPELL_CLAIRVOYANCE, "clairvoyance", 65, 50, 1, POS_FIGHTING, TAR_CHAR_WORLD | TAR_NOT_SELF,
         FALSE, MAG_MANUAL, NULL, 5, 11, DIVINATION, FALSE);
  spello(SPELL_NON_DETECTION, "nondetection", 37, 22, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your non-detection spell wore off.", 6, 11, ABJURATION, FALSE);
  // dispel magic - shared
  /* abjuration */
  spello(SPELL_HASTE, "haste", 37, 22, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You feel your haste spell wear off.", 4, 11, TRANSMUTATION, FALSE);
  spello(SPELL_SLOW, "slow", 65, 50, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT,
         TRUE, MAG_AFFECTS, "You feel the slow spell wear off.", 4, 11, TRANSMUTATION, FALSE);
  // circle against evil - shared
  // circle against good - shared
  /* transmutation */
  spello(SPELL_GREATER_MAGIC_FANG, "greater magic fang", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_AFFECTS, "Your greater magic fang wears off.", 4, 11, TRANSMUTATION, FALSE);
  spello(SPELL_SPIKE_GROWTH, "spike growth", 0, 0, 0, POS_STANDING, TAR_IGNORE, FALSE, MAG_ROOM,
         "The large spikes retract back into the earth.", 5, 11, TRANSMUTATION, FALSE);
  // cunning - shared
  // wisdom - shared
  // charisma - shared

  // 4th circle
  /* evocation */
  spello(SPELL_LESSER_MISSILE_STORM, "lesser missile storm", 72, 57, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_LOOPS, NULL, 4, 13, EVOCATION, FALSE);
  spello(SPELL_ICE_STORM, "ice storm", 58, 43, 1, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS, NULL,
         5, 13, EVOCATION, FALSE);
  spello(SPELL_SHOCKWAVE, "shockwave", 58, 43, 1, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS, NULL,
         5, 13, EVOCATION, FALSE);
  spello(SPELL_FIRE_SHIELD, "fire shield", 37, 22, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY,
         FALSE, MAG_AFFECTS, "You watch your fire shield fade away.", 5, 13, EVOCATION, FALSE);
  spello(SPELL_COLD_SHIELD, "cold shield", 37, 22, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY,
         FALSE, MAG_AFFECTS, "You watch your cold shield fade away.", 5, 13, EVOCATION, FALSE);
  /* conjuration */
  spello(SPELL_BILLOWING_CLOUD, "billowing cloud", 65, 50, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_ROOM, "You watch as the thick billowing cloud dissipates.", 7, 13, CONJURATION, FALSE);
  spello(SPELL_SUMMON_NATURES_ALLY_4, "natures ally iv", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 6, 13, CONJURATION, FALSE);
  // summon creature 4 - shared
  /* necromancy */
  // curse - shared
  /* enchantment */
  // infra - shared
  // poison - shared
  /* illusion */
  spello(SPELL_GREATER_INVIS, "greater invisibility", 58, 43, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS | MAG_ALTER_OBJS,
         "You feel yourself exposed.", 8, 13, ILLUSION, FALSE);
  spello(SPELL_RAINBOW_PATTERN, "rainbow pattern", 65, 50, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You no longer feel dazed.", 5, 13, ILLUSION, FALSE);
  /* divination */
  spello(SPELL_WIZARD_EYE, "wizard eye", 65, 50, 1, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_MANUAL,
         NULL, 6, 13, DIVINATION, FALSE);
  spello(SPELL_LOCATE_CREATURE, "locate creature", 58, 43, 1, POS_FIGHTING, TAR_CHAR_WORLD, FALSE,
         MAG_MANUAL, NULL, 12, 13, DIVINATION, FALSE);
  /* abjuration */
  spello(SPELL_STONESKIN, "stone skin", 51, 36, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your skin returns to its normal texture.", 3, 13, ABJURATION, FALSE);
  // 5th level
  spello(SPELL_COMMUNAL_STONESKIN, "communal stone skin", 51, 36, 1, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_GROUPS, "Your skin returns to its normal texture.", 9, 17, ABJURATION, FALSE);
  spello(SPELL_MINOR_GLOBE, "minor globe", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your minor globe has faded away.", 8, 13, ABJURATION, FALSE);
  // remove curse
  /* transmutation */
  spello(SPELL_ENLARGE_PERSON, "enlarge person", 37, 22, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You feel your enlargement spell wear off.", 8, 13, TRANSMUTATION, FALSE);
  spello(SPELL_SHRINK_PERSON, "reduce person", 37, 22, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You feel your reduce person spell wear off.", 8, 13, TRANSMUTATION, FALSE);
  spello(SPELL_SPIKE_STONES, "spike stone", 0, 0, 0, POS_STANDING, TAR_IGNORE, FALSE, MAG_ROOM,
         "The large spike stones morph back into their natural form.", 8, 13, TRANSMUTATION, FALSE);

  // 5th circle
  /* evocation */
  spello(SPELL_BALL_OF_LIGHTNING, "ball of lightning", 65, 50, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 5, 15, EVOCATION, FALSE);
  spello(SPELL_CALL_LIGHTNING_STORM, "call lightning storm", 0, 0, 0, POS_FIGHTING, TAR_IGNORE,
         TRUE, MAG_AREAS, NULL, 8, 15, EVOCATION, FALSE);
  spello(SPELL_HALLOW, "hallow", 0, 0, 0, POS_STANDING, TAR_IGNORE, FALSE, MAG_ROOM, NULL, 8, 15,
         EVOCATION, FALSE);
  spello(SPELL_INTERPOSING_HAND, "interposing hand", 80, 50, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS, "You feel more optimistic.", 7, 15,
         EVOCATION, FALSE);
  spello(SPELL_UNHALLOW, "unhallow", 0, 0, 0, POS_STANDING, TAR_IGNORE, FALSE, MAG_ROOM, NULL, 8,
         15, EVOCATION, FALSE);
  spello(SPELL_WALL_OF_FIRE, "wall of fire", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_MANUAL,
         NULL, 7, 15, EVOCATION, FALSE);
  spello(SPELL_WALL_OF_FORCE, "wall of force", 65, 50, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_MANUAL, NULL, 6, 15, EVOCATION, FALSE);
  /* conjuration */
  spello(SPELL_SUMMON_NATURES_ALLY_5, "natures ally v", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 7, 15, CONJURATION, FALSE);
  spello(SPELL_CLOUDKILL, "cloudkill", 65, 50, 1, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_MANUAL, NULL,
         8, 15, CONJURATION, FALSE);
  spello(SPELL_INSECT_PLAGUE, "insect plague", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS,
         NULL, 9, 15, CONJURATION, FALSE);
  spello(SPELL_SUMMON_CREATURE_5, "summon creature v", 95, 80, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 9, 15, CONJURATION, FALSE);
  spello(SPELL_WALL_OF_THORNS, "wall of thorns", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_MANUAL, NULL, 7, 15, CONJURATION, FALSE);
  /* necromancy */
  spello(SPELL_DEATH_WARD, "death ward", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY,
         FALSE, MAG_AFFECTS, "You are no longer warded against the effects of death magic.", 7, 15,
         NECROMANCY, FALSE);
  spello(SPELL_SYMBOL_OF_PAIN, "symbol of pain", 58, 43, 1, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AREAS, NULL, 8, 15, NECROMANCY, FALSE);
  spello(SPELL_WAVES_OF_FATIGUE, "waves of fatigue", 65, 50, 1, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AREAS, "You feel the magical fatigue fade away.", 7, 9, NECROMANCY, FALSE);
  /* enchantment */
  spello(SPELL_DOMINATE_PERSON, "dominate person", 51, 36, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_MANUAL,
         "You feel the domination effects wear off.", 10, 15, ENCHANTMENT, FALSE);
  spello(SPELL_FEEBLEMIND, "feeblemind", 80, 50, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_AFFECTS, "Your enfeebled mind returns to normal.", 7, 15, ENCHANTMENT, FALSE);
  /* illusion */
  spello(SPELL_NIGHTMARE, "nightmare", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE | MAG_AFFECTS, "You are able to shake the horrid nightmare.", 7, 15,
         ILLUSION, FALSE);
  spello(SPELL_MIND_FOG, "mind fog", 80, 50, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_AFFECTS, "Your fogged mind returns to normal.", 7, 15, ENCHANTMENT, FALSE);
  /* divination */
  spello(SPELL_FAITHFUL_HOUND, "faithful hound", 95, 80, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 9, 15, CONJURATION, FALSE);
  spello(SPELL_ACID_SHEATH, "acid sheath", 37, 22, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY,
         FALSE, MAG_AFFECTS, "You watch your acid sheath fade away.", 6, 15, CONJURATION, FALSE);
  /* abjuration */
  spello(SPELL_DISMISSAL, "dismissal", 51, 36, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_MANUAL, NULL, 7, 15, ABJURATION, FALSE);
  spello(SPELL_CONE_OF_COLD, "cone of cold", 65, 50, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 9, 15, EVOCATION, FALSE);
  /* transmutation */
  spello(SPELL_TELEKINESIS, "telekinesis", 65, 50, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE, NULL, 9, 15, TRANSMUTATION, FALSE);
  spello(SPELL_FIREBRAND, "firebrand", 65, 50, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE, NULL, 9, 15, TRANSMUTATION, FALSE);

  // 6th circle
  /* evocation */
  spello(SPELL_FREEZING_SPHERE, "freezing sphere", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 5, 17, EVOCATION, FALSE);
  /* conjuration */
  spello(SPELL_SUMMON_NATURES_ALLY_6, "natures ally vi", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 8, 17, CONJURATION, FALSE);
  spello(SPELL_ACID_FOG, "acid fog", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_ROOM,
         "You watch as the acid fog dissipates.", 7, 17, CONJURATION, FALSE);
  spello(SPELL_FIRE_SEEDS, "fire seeds", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_CREATIONS,
         NULL, 7, 17, CONJURATION, FALSE);
  spello(SPELL_TRANSPORT_VIA_PLANTS, "transport via plants", 0, 0, 0, POS_STANDING, TAR_OBJ_ROOM,
         FALSE, MAG_MANUAL, NULL, 8, 17, CONJURATION, FALSE);
  // summon creature 6 - shared
  /* necromancy */
  spello(SPELL_TRANSFORMATION, "transformation", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS, "You feel your transformation fade.", 5,
         17, TRANSMUTATION, FALSE);
  spello(SPELL_CIRCLE_OF_DEATH, "circle of death", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, FALSE, MAG_AREAS, NULL, 5, 17, NECROMANCY, FALSE);
  spello(SPELL_UNDEATH_TO_DEATH, "undeath to death", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, FALSE, MAG_AREAS, NULL, 5, 17, NECROMANCY, FALSE);
  // sorcerer bloodline undead abilities
  spello(SPELL_GRASP_OF_THE_DEAD, "grasp of the dead", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, FALSE, MAG_AREAS, NULL, 5, 17, NECROMANCY, FALSE);
  spello(SPELL_GRAVE_TOUCH, "grave touch", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_NOT_SELF,
         FALSE, MAG_AFFECTS, NULL, 5, 17, NECROMANCY, FALSE);

  spello(SPELL_INCORPOREAL_FORM, "incorporeal form (undead bloodline)", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AREAS, NULL, 5, 17, NECROMANCY, FALSE);
  // eyebite - shared
  /* enchantment */
  spello(SPELL_MASS_HASTE, "mass haste", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS,
         "The haste spell fades away.", 8, 17, TRANSMUTATION, FALSE);
  spello(SPELL_GREATER_HEROISM, "greater heroism", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your greater heroism fades away.", 6, 17, ENCHANTMENT, FALSE);
  /* illusion */
  spello(SPELL_ANTI_MAGIC_FIELD, "anti magic field", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_ROOM, "You watch as the shimmering anti-magic field dissipates.", 7, 17, ABJURATION,
         FALSE);
  spello(SPELL_GREATER_MIRROR_IMAGE, "greater mirror image", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS, "You watch as your images vanish.", 5,
         17, ILLUSION, FALSE);
  /* divination */
  spello(SPELL_LOCATE_OBJECT, "locate object", 0, 0, 0, POS_FIGHTING, TAR_OBJ_WORLD, FALSE,
         MAG_MANUAL, NULL, 10, 17, DIVINATION, FALSE);
  spello(SPELL_TRUE_SEEING, "true seeing", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY,
         FALSE, MAG_AFFECTS, "Your eyes stop seeing true.", 5, 17, DIVINATION, FALSE);
  /* abjuration */
  spello(SPELL_GLOBE_OF_INVULN, "globe of invuln", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your globe of invulnerability has faded away.", 6, 17, ABJURATION, FALSE);
  spello(SPELL_GREATER_DISPELLING, "greater dispelling", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_MANUAL, NULL, 4, 17, ABJURATION, FALSE);
  /* transmutation */
  spello(SPELL_CLONE, "clone", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_SUMMONS, NULL, 9, 17,
         NECROMANCY, FALSE);
  spello(SPELL_SPELLSTAFF, "spellstaff", 0, 0, 0, POS_STANDING, TAR_IGNORE, FALSE, MAG_MANUAL, NULL,
         9, 17, TRANSMUTATION, FALSE);
  spello(SPELL_WATERWALK, "waterwalk", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your feet seem less buoyant.", 7, 17, TRANSMUTATION, FALSE);
  spello(SPELL_LEVITATE, "levitate", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "As the levitation expires, you begin to float downward.", 7, 17, TRANSMUTATION, FALSE);

  // 7th circle
  /* evocation */
  spello(SPELL_FIRE_STORM, "fire storm", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS, NULL,
         7, 19, EVOCATION, FALSE);
  spello(SPELL_GRASPING_HAND, "grasping hand", 72, 57, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE | MAG_AFFECTS, NULL, 6, 19, EVOCATION,
         FALSE); // grapples opponent
  spello(SPELL_MISSILE_STORM, "missile storm", 72, 57, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_LOOPS, NULL, 6, 19, EVOCATION, FALSE);
  spello(SPELL_SUNBEAM, "sunbeam", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS | MAG_ROOM,
         "You feel a cloak of blindness dissolve.", 6, 19, EVOCATION, FALSE);
  /* conjuration */
  spello(SPELL_SUMMON_NATURES_ALLY_7, "natures ally vii", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 9, 19, CONJURATION, FALSE);
  spello(SPELL_CREEPING_DOOM, "creeping doom", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_MANUAL,
         NULL, 10, 19, CONJURATION, FALSE);
  spello(SPELL_SUMMON_CREATURE_7, "summon creature vii", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 10, 19, CONJURATION, FALSE);
  // control weather, enhances some spells (shared)
  /* necromancy */
  spello(SPELL_POWER_WORD_BLIND, "power word blind", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You feel a cloak of blindness dissolve.", 0, 19, ENCHANTMENT, FALSE);
  spello(SPELL_POWER_WORD_SILENCE, "power word silence", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You feel able to speak again.", 0, 19, ENCHANTMENT, FALSE);
  spello(SPELL_WAVES_OF_EXHAUSTION, "waves of exhaustion", 65, 50, 1, POS_FIGHTING, TAR_IGNORE,
         TRUE, MAG_AREAS, "You feel the magical exhaustion fade away.", 8, 19, NECROMANCY,
         FALSE); // like waves of fatigue, but no save?
  /* enchantment */
  spello(SPELL_MASS_HOLD_PERSON, "mass hold person", 65, 50, 1, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AREAS, "You feel the magical hold fade away.", 8, 19, ENCHANTMENT, FALSE);
  spello(SPELL_MASS_FLY, "mass fly", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS,
         "The fly spell fades away.", 7, 19, TRANSMUTATION, FALSE);
  spello(SPELL_MASS_INVISIBILITY, "mass invisibility", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, "The invisibility spell fades away.", 7, 19, ILLUSION, FALSE);
  /* illusion */
  spello(SPELL_DISPLACEMENT, "displacement", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY,
         FALSE, MAG_AFFECTS, "You feel your displacement spell wear off.", 6, 19, ILLUSION, FALSE);
  spello(SPELL_PRISMATIC_SPRAY, "prismatic spray", 79, 64, 1, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AREAS, NULL, 7, 19, ILLUSION, FALSE);
  /* divination */
  spello(SPELL_POWER_WORD_STUN, "power word stun", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You no longer feel stunned.", 0, 19, ENCHANTMENT, FALSE);
  spello(SPELL_PROTECT_FROM_SPELLS, "protection from spells", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_AFFECTS, "You feel your spell protection wear off.", 6, 19, DIVINATION, FALSE);
  // detect poison - shared
  /* abjuration */
  spello(SPELL_THUNDERCLAP, "thunderclap", 79, 64, 1, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS,
         NULL, 7, 19, EVOCATION, FALSE); // aoe damage and affect
  spello(SPELL_SPELL_MANTLE, "spell mantle", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You feel your spell mantle wear off.", 6, 19, ABJURATION, FALSE);
  /* transmutation */
  spello(SPELL_TELEPORT, "teleport", 72, 57, 1, POS_FIGHTING, TAR_CHAR_WORLD | TAR_NOT_SELF, FALSE,
         MAG_MANUAL, NULL, 2, 19, CONJURATION, FALSE);
  spello(SPELL_SHADOW_JUMP, "shadow jump", 72, 57, 1, POS_FIGHTING, TAR_CHAR_WORLD | TAR_NOT_SELF,
         FALSE, MAG_MANUAL, NULL, 2, 19, CONJURATION, FALSE);
  // mass wisdom - shared
  // mass charisma - shared
  // mass cunning - shared

  // 8th circle
  /* evocation */
  spello(SPELL_CLENCHED_FIST, "clenched fist", 72, 57, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 7, 21, EVOCATION, FALSE);
  spello(SPELL_CHAIN_LIGHTNING, "chain lightning", 79, 64, 1, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AREAS, NULL, 8, 21, EVOCATION, FALSE);
  spello(SPELL_WHIRLWIND, "whirlwind", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS, NULL, 8,
         21, EVOCATION, FALSE);
  /* conjuration */
  spello(SPELL_SUMMON_NATURES_ALLY_8, "natures ally viii", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 10, 21, CONJURATION, FALSE);
  spello(SPELL_INCENDIARY_CLOUD, "incendiary cloud", 65, 50, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_MANUAL, NULL, 9, 21, CONJURATION, FALSE);
  spello(SPELL_SUMMON_CREATURE_8, "summon creature viii", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 11, 21, CONJURATION, FALSE);
  /* necromancy */
  spello(SPELL_FINGER_OF_DEATH, "finger of death", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 8, 21, NECROMANCY,
         FALSE);
  spello(SPELL_GREATER_ANIMATION, "greater animation", 72, 57, 1, POS_FIGHTING, TAR_OBJ_ROOM, FALSE,
         MAG_SUMMONS, NULL, 11, 21, NECROMANCY, FALSE);
  spello(SPELL_HORRID_WILTING, "horrid wilting", 79, 64, 1, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AREAS, NULL, 9, 21, NECROMANCY, FALSE);
  /* enchantment */
  spello(SPELL_IRRESISTIBLE_DANCE, "irresistible dance", 65, 50, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You no longer feel the urge to moonwalk.", 5, 21, ENCHANTMENT, FALSE);
  spello(SPELL_MASS_DOMINATION, "mass domination", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_MANUAL, "You no longer feel dominated.", 6, 21, ENCHANTMENT, FALSE);
  /* illusion */
  spello(SPELL_SCINT_PATTERN, "scint pattern", 65, 50, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "The pattern no longer traps you.", 5, 21, ILLUSION, FALSE);
  spello(SPELL_REFUGE, "refuge", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_MANUAL, NULL, 6, 21,
         ILLUSION, FALSE);
  /* divination */
  spello(SPELL_BANISH, "banish", 51, 36, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_MANUAL, NULL, 8, 21, DIVINATION, FALSE);
  spello(SPELL_SUNBURST, "sunburst", 72, 57, 1, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AREAS | MAG_ROOM, NULL, 7, 21, EVOCATION, FALSE);
  /* abjuration */
  spello(SPELL_SPELL_TURNING, "spell turning", 79, 64, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your spell-turning field fades away.", 8, 21, ABJURATION, FALSE);
  spello(SPELL_MIND_BLANK, "mind blank", 79, 64, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your mind-blank fades.", 8, 21, ABJURATION, FALSE);
  // spello(SPELL_REPULSION, "repulsion", 79, 64, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
  //        "Your bubble of repulsion fades away.", 8, 21, ABJURATION, FALSE);
  /* transmutation */
  spello(SPELL_CONTROL_PLANTS, "control plants", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, FALSE, MAG_MANUAL, "You are able to control yourself again.",
         7, 21, TRANSMUTATION, FALSE);
  spello(SPELL_IRONSKIN, "iron skin", 51, 36, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your skin loses its iron-like texture.", 4, 21, TRANSMUTATION, FALSE);
  spello(SPELL_PORTAL, "portal", 37, 22, 1, POS_FIGHTING, TAR_CHAR_WORLD | TAR_NOT_SELF, FALSE,
         MAG_CREATIONS, NULL, 12, 21, CONJURATION, FALSE);

  // 9th circle
  /* evocation */
  spello(SPELL_METEOR_SWARM, "meteor swarm", 85, 70, 1, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS,
         NULL, 9, 23, EVOCATION, FALSE);
  spello(SPELL_BLADE_OF_DISASTER, "blade of disaster", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 14, 23, EVOCATION, FALSE);
  /* conjuration */
  spello(SPELL_SUMMON_NATURES_ALLY_9, "natures ally ix", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 11, 23, CONJURATION, FALSE);
  spello(SPELL_ELEMENTAL_SWARM, "elemental swarm", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 12, 23, CONJURATION, FALSE);
  spello(SPELL_PLANAR_ALLY, "planar ally", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_SUMMONS,
         NULL, 12, 23, CONJURATION, FALSE);
  spello(SPELL_GATE, "gate", 51, 36, 1, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_CREATIONS, NULL, 9, 23,
         CONJURATION, FALSE);
  spello(SPELL_SHAMBLER, "shambler", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_SUMMONS, NULL, 9,
         23, CONJURATION, FALSE);
  spello(SPELL_SUMMON_CREATURE_9, "summon creature ix", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 12, 23, CONJURATION, FALSE);
  /* necromancy */
  //*energy drain, shared
  spello(SPELL_WAIL_OF_THE_BANSHEE, "wail of the banshee", 85, 70, 1, POS_FIGHTING, TAR_IGNORE,
         TRUE, MAG_AREAS, NULL, 10, 23, NECROMANCY, FALSE);
  /* enchantment */
  spello(SPELL_POWER_WORD_KILL, "power word kill", 72, 57, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 0, 23, ENCHANTMENT, FALSE);
  spello(SPELL_ENFEEBLEMENT, "enfeeblement", 65, 50, 1, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS,
         "You no longer feel enfeebled.", 4, 23, ENCHANTMENT, FALSE);
  /* illusion */
  spello(SPELL_WEIRD, "weird", 65, 50, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The phantasmal killer stop chasing you.", 4, 23, ILLUSION, FALSE);
  spello(SPELL_SHADOW_SHIELD, "shadow shield", 95, 80, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You feel the shadow shield dissipate.", 5, 23, ILLUSION, FALSE);

  spello(SPELL_SHADOW_WALK, "shadow walk", 95, 80, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY,
         FALSE, MAG_GROUPS, "You feel your synergy with the shadow realm fade.", 5, 23, ILLUSION,
         FALSE);

  /* divination */
  spello(SPELL_PRISMATIC_SPHERE, "prismatic sphere", 65, 50, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_MANUAL, NULL, 8, 23, DIVINATION, FALSE);
  spello(SPELL_IMPLODE, "implode", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_MANUAL, NULL, 3, 23, EVOCATION, FALSE);
  /* abjuration */
  spello(SPELL_TIMESTOP, "timestop", 95, 80, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE,
         MAG_AFFECTS, "Time begins to move again.", 0, 23, TRANSMUTATION, FALSE);
  spello(SPELL_GREATER_SPELL_MANTLE, "greater spell mantle", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "You feel your greater spell mantle wear off.", 8, 23, ABJURATION, FALSE);
  /* transmutation */
  spello(SPELL_POLYMORPH, "polymorph self", 58, 43, 1, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_MANUAL,
         NULL, 9, 23, TRANSMUTATION, FALSE);
  spello(SPELL_MASS_ENHANCE, "mass enhance", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS,
         "The physical enhancement spell wears off.", 2, 23, TRANSMUTATION, FALSE);

  // level 5 spell
  spello(SPELL_GENIEKIND, "geniekind", 58, 43, 1, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_MANUAL, NULL,
         9, 23, CONJURATION, FALSE);
  spello(SPELL_DJINNI_KIND, "djinni-kind", 58, 43, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS | MAG_SUMMONS, NULL, 9, 23, CONJURATION, FALSE);
  spello(SPELL_EFREETI_KIND, "efreeti-kind", 58, 43, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS | MAG_SUMMONS, NULL, 9, 23, CONJURATION, FALSE);
  spello(SPELL_MARID_KIND, "marid-kind", 58, 43, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS | MAG_SUMMONS, NULL, 9, 23, CONJURATION, FALSE);
  spello(SPELL_SHAITAN_KIND, "shaitan-kind", 58, 43, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS | MAG_SUMMONS, NULL, 9, 23, CONJURATION, FALSE);

  // level 5 spell
  spello(SPELL_GRAND_DESTINY, "grand destiny", 58, 43, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your destiny is no longer amplified.", 9, 23, ENCHANTMENT, FALSE);
  spello(SPELL_EFFECT_GRAND_DESTINY, "grand destiny actualized", 58, 43, 1, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_AFFECTS, "Your destiny is no longer amplified.", 9, 23,
         ENCHANTMENT, FALSE);

  // summoner / eidolon spells
  spello(SPELL_LESSER_REJUVENATE_EIDOLON, "lesser rejuvenate eidolon", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_POINTS, NULL, 1, 8, CONJURATION, FALSE);
  spello(SPELL_REJUVENATE_EIDOLON, "rejuvenate eidolon", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_POINTS, NULL, 3, 14, CONJURATION, FALSE);
  spello(SPELL_GREATER_REJUVENATE_EIDOLON, "greater rejuvenate eidolon", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_POINTS, NULL, 6, 20, CONJURATION, FALSE);
  spello(SPELL_PURIFIED_CALLING, "purified calling", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_POINTS, NULL, 8, 22, CONJURATION, FALSE);

  spello(SPELL_LESSER_EVOLUTION_SURGE, "lesser evolution surge", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, FALSE, MAG_AFFECTS, "Your evolution surge has expired.", 3,
         10, TRANSMUTATION, FALSE);
  spello(SPELL_EVOLUTION_SURGE, "evolution surge", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, FALSE, MAG_AFFECTS, "Your evolution surge has expired.", 4,
         12, TRANSMUTATION, FALSE);
  spello(SPELL_GREATER_EVOLUTION_SURGE, "greater evolution surge", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, FALSE, MAG_AFFECTS, "Your evolution surge has expired.", 5,
         14, TRANSMUTATION, FALSE);

  spello(SPELL_LESSER_RESTORE_EIDOLON, "lesser restore eidolon", 44, 29, 1, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_UNAFFECTS, NULL, 3, 8, CONJURATION, FALSE);
  spello(SPELL_RESTORE_EIDOLON, "restore eidolon", 44, 29, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_UNAFFECTS, NULL, 5, 15, CONJURATION, FALSE);

  // epic magical
  spello(SPELL_EPIC_MAGE_ARMOR, "epic mage armor", 95, 80, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS, "You feel less protected.", 4, 1,
         ABJURATION, FALSE);
  spello(SPELL_EPIC_WARDING, "epic warding", 95, 80, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your massive magical ward dissipates.", 4, 1, ABJURATION, FALSE);
  // end magical

  // divine spells
  // 1st circle
  spello(SPELL_CURE_LIGHT, "cure light", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_POINTS,
         NULL, 1, 8, CONJURATION, FALSE);
  spello(SPELL_CAUSE_LIGHT_WOUNDS, "cause light wound", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 2, 8, NECROMANCY, FALSE);
  spello(SPELL_RIGHTEOUS_VIGOR, "righteous vigor", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You feel less accurate.", 4, 8, ENCHANTMENT, FALSE);
  spello(SPELL_LIFE_SHIELD, "life shield", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "The dome of positive energy flashes and disappears.", 4, 8, CONJURATION,
         FALSE);
  spello(SPELL_EFFORTLESS_ARMOR, "effortless armor", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS, "You feel less agile in your armor.", 4,
         8, TRANSMUTATION, FALSE);
  spello(SPELL_FIRE_OF_ENTANGLEMENT, "fire of entanglement", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "The entangling flame around your weapons disappears.", 4, 8, EVOCATION, FALSE);
  spello(SPELL_SHIELD_OF_FAITH, "shield of faith", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You feel less protected.", 4, 8, CONJURATION, FALSE);
  spello(SPELL_BESTOW_WEAPON_PROFICIENCY, "bestow weapon proficiency", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_AFFECTS, "You feel less proficient.", 4, 8, ENCHANTMENT, FALSE);
  spello(SPELL_TACTICAL_ACUMEN, "tactical acumen", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_GROUPS,
         "You feel your enhances tactical abilities fade.", 4, 8, ENCHANTMENT, FALSE);
  spello(SPELL_VEIL_OF_POSITIVE_ENERGY, "veil of positive energy", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "You feel the veil of positive energy fade.", 4, 8, ABJURATION, FALSE);
  spello(SPELL_SUN_METAL, "sun metal", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "The flames around your weapon dissipate.", 4, 8, TRANSMUTATION, FALSE);
  spello(SPELL_STUNNING_BARRIER, "stunning barrier", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "You feel the stunning barrier dissipate.", 4, 8, CONJURATION, FALSE);
  spello(SPELL_SHIELD_OF_FORTIFICATION, "shield of fortification", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_AFFECTS, "You feel less fortified.", 4, 8, ABJURATION, FALSE);
  spello(SPELL_RESISTANCE, "resistance", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You feel less resistant.", 4, 8, ABJURATION, FALSE);
  spello(SPELL_HONEYED_TONGUE, "honeyed tongue", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "You feel your silver tongue become less influential.", 4, 8, TRANSMUTATION, FALSE);
  spello(SPELL_HEDGING_WEAPONS, "hedging weapons", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "The last of your hedging weapons dissipates.", 4, 8, ABJURATION, FALSE);
  spello(SPELL_REMOVE_FEAR, "remove fear", 44, 29, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_UNAFFECTS, NULL, 3, 8, CONJURATION, FALSE);
  spello(SPELL_LESSER_RESTORATION, "lesser restoration", 44, 29, 1, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_UNAFFECTS, NULL, 3, 8, CONJURATION, FALSE);
  spello(SPELL_RESTORATION, "restoration", 44, 29, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_UNAFFECTS, NULL, 5, 15, CONJURATION, FALSE);
  spello(SPELL_DIVINE_FAVOR, "divine favor", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You feel the divine favor subside.", 4, 8, EVOCATION, FALSE);
  spello(SPELL_SILENCE, "silence", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You feel the power that is muting you fade.", 3, 11, ILLUSION, FALSE); // wiz2, cle3
  spello(SPELL_DOOM, "doom", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_AFFECTS,
         "You are no longer filled with feelings of doom.", 2, 8, NECROMANCY, FALSE);

  // endurance - shared
  // negative energy ray - shared
  // endure elements - shared
  // protect from evil - shared
  // protect from good - shared
  // summon creature i - shared
  // strength - shared
  // grace - shared

  // 2nd circle
  spello(SPELL_CREATE_FOOD, "create food", 37, 22, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_CREATIONS, NULL, 2, 10, CONJURATION, FALSE);
  spello(SPELL_CREATE_WATER, "create water", 37, 22, 1, POS_FIGHTING, TAR_OBJ_INV | TAR_OBJ_EQUIP,
         FALSE, MAG_MANUAL, NULL, 2, 10, CONJURATION, FALSE);
  spello(SPELL_CURE_MODERATE, "cure moderate", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_POINTS, NULL, 2, 10, CONJURATION, FALSE);
  spello(SPELL_CAUSE_MODERATE_WOUNDS, "cause moderate wound", 37, 22, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 3, 10, NECROMANCY, FALSE);
  spello(SPELL_AUGURY, "augury", 30, 15, 1, POS_STANDING, TAR_IGNORE, FALSE, MAG_MANUAL, NULL, 2,
         10, DIVINATION, FALSE);
  spello(SPELL_VIGORIZE_LIGHT, "vigorize light", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_POINTS, NULL, 2, 10, CONJURATION, FALSE);

  // detect poison - shared
  // scare - shared
  // summon creature ii - shared
  // detect magic - shared
  // darkness - shared
  // resist energy - shared
  // wisdom - shared
  // charisma - shared

  // 3rd circle
  spello(SPELL_DETECT_ALIGN, "detect alignment", 44, 29, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You feel less aware.", 3, 12, DIVINATION, FALSE);
  spello(SPELL_CURE_BLIND, "cure blind", 44, 29, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_UNAFFECTS, NULL, 3, 12, CONJURATION, FALSE);
  spello(SPELL_BLESS, "bless", 44, 29, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_OBJ_INV, FALSE,
         MAG_AFFECTS | MAG_ALTER_OBJS, "You feel less righteous.", 3, 12, ENCHANTMENT, FALSE);
  spello(SPELL_CURE_SERIOUS, "cure serious", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_POINTS, NULL, 3, 12, CONJURATION, FALSE);
  spello(SPELL_CAUSE_SERIOUS_WOUNDS, "cause serious wound", 44, 29, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 4, 12, NECROMANCY, FALSE);
  spello(SPELL_CURE_DEAFNESS, "cure deafness", 44, 29, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_UNAFFECTS, NULL, 5, 12, CONJURATION, FALSE);
  spello(SPELL_FAERIE_FOG, "faerie fog", 65, 50, 1, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS, NULL,
         4, 12, CONJURATION, FALSE);
  // summon creature 3 - shared
  // deafness - shared
  // cunning - shared
  // dispel magic - shared
  // animate dead - shared

  // 4th circle
  spello(SPELL_CURE_CRITIC, "cure critical", 51, 36, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_POINTS, NULL, 3, 14, CONJURATION, FALSE);
  spello(SPELL_VIGORIZE_SERIOUS, "vigorize serious", 51, 36, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_POINTS, NULL, 3, 14, CONJURATION, FALSE);
  spello(SPELL_CAUSE_CRITICAL_WOUNDS, "cause critical wound", 51, 36, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 5, 14, NECROMANCY, FALSE);
  spello(SPELL_MASS_CURE_LIGHT, "mass cure light", 85, 70, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, NULL, 5, 14, CONJURATION, FALSE);
  spello(SPELL_AID, "aid", 44, 29, 1, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS,
         "You feel the aid spell fade away.", 5, 10, ENCHANTMENT, FALSE);
  spello(SPELL_BRAVERY, "bravery", 44, 29, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_UNAFFECTS | MAG_AFFECTS, "You feel your bravery spell wear off.", 8, 14, ENCHANTMENT,
         FALSE);
  // summon creature iv - shared
  // remove curse - shared
  // infravision - shared
  // circle against evil - shared
  // circle against good - shared
  // curse - shared
  // daylight - shared

  // 5th circle
  spello(SPELL_REMOVE_POISON, "remove poison", 65, 50, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_OBJ_INV | TAR_OBJ_ROOM, FALSE, MAG_UNAFFECTS | MAG_ALTER_OBJS, NULL, 7,
         16, CONJURATION, FALSE);
  /* protection from evil (declared above) */
  spello(SPELL_GROUP_SHIELD_OF_FAITH, "group shield of faith", 58, 43, 1, POS_FIGHTING, TAR_IGNORE,
         FALSE, MAG_GROUPS, NULL, 5, 16, ABJURATION, FALSE);
  spello(SPELL_FLAME_STRIKE, "flame strike", 58, 43, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 6, 16, EVOCATION, FALSE);
  /* protection from good (delcared above) */
  spello(SPELL_MASS_CURE_MODERATE, "mass cure moderate", 85, 70, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, NULL, 6, 16, CONJURATION, FALSE);
  spello(SPELL_REGENERATION, "regeneration", 58, 43, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS | MAG_POINTS, "You feel the regeneration spell wear off.", 5, 16, CONJURATION,
         FALSE);
  spello(SPELL_VIGORIZE_CRITICAL, "vigorize critical", 58, 43, 1, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_POINTS, NULL, 4, 16, CONJURATION, FALSE);
  spello(SPELL_FREE_MOVEMENT, "free movement", 58, 43, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS | MAG_UNAFFECTS, "You feel the free movement spell wear off.", 5, 16,
         ABJURATION, FALSE);
  spello(SPELL_STRENGTHEN_BONE, "strengthen bones", 58, 43, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You feel your undead bones weaken again.", 5, 16, NECROMANCY, FALSE);
  // poison - shared
  // summon creature 5 - shared
  // waterbreath - shared
  // waterwalk - shared
  // levitate - shared

  // 6th circle
  spello(SPELL_DISPEL_EVIL, "dispel evil", 65, 50, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE, NULL, 5, 18, ABJURATION, FALSE);
  spello(SPELL_HARM, "harm", 65, 50, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_DAMAGE, NULL, 7, 18, NECROMANCY, FALSE);
  spello(SPELL_HEAL, "heal", 65, 50, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_POINTS | MAG_UNAFFECTS, NULL, 5, 18, CONJURATION, FALSE);
  spello(SPELL_HEAL_MOUNT, "heal mount", 65, 50, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_NOT_SELF,
         FALSE, MAG_POINTS, NULL, 5, 18, CONJURATION, FALSE);
  spello(SPELL_DISPEL_GOOD, "dispel good", 65, 50, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE, NULL, 5, 18, ABJURATION, FALSE);
  spello(SPELL_MASS_CURE_SERIOUS, "mass cure serious", 85, 70, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, NULL, 6, 18, CONJURATION, FALSE);
  spello(SPELL_PRAYER, "prayer", 44, 29, 1, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS,
         "You feel the aid spell fade away.", 8, 18, ENCHANTMENT, FALSE);
  spello(SPELL_REMOVE_DISEASE, "remove disease", 44, 29, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_UNAFFECTS, NULL, 7, 18, CONJURATION, FALSE);
  // summon creature 6 - shared
  // eyebite - shared
  // mass wisdom - shared
  // mass charisma - shared
  // mass cunning - shared

  // 7th circle
  spello(SPELL_CALL_LIGHTNING, "call lightning", 72, 57, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 8, 20, CONJURATION, FALSE);
  spello(SPELL_SUMMON, "summon", 72, 57, 1, POS_FIGHTING, TAR_CHAR_WORLD | TAR_NOT_SELF, FALSE,
         MAG_MANUAL, NULL, 10, 20, CONJURATION, FALSE);
  spello(SPELL_WORD_OF_RECALL, "word of recall", 72, 57, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_MANUAL, NULL, 0, 20, CONJURATION, FALSE);

  spello(SPELL_MINOR_RAPID_BUFF, "minor rapid buff", 72, 57, 1, POS_STANDING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, NULL, 0, 20, ABJURATION, FALSE);
  CantCast(SPELL_MINOR_RAPID_BUFF);
  spello(SPELL_RAPID_BUFF, "rapid buff", 72, 57, 1, POS_STANDING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         NULL, 0, 20, ABJURATION, FALSE);
  CantCast(SPELL_RAPID_BUFF);
  spello(SPELL_GREATER_RAPID_BUFF, "greater rapid buff", 72, 57, 1, POS_STANDING, TAR_CHAR_ROOM,
         FALSE, MAG_AFFECTS, NULL, 0, 20, ABJURATION, FALSE);
  CantCast(SPELL_GREATER_RAPID_BUFF);

  spello(SPELL_MASS_CURE_CRIT, "mass cure critical", 85, 70, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, NULL, 7, 20, CONJURATION, FALSE);
  spello(SPELL_GROUP_VIGORIZE, "group vigorize", 85, 70, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, NULL, 7, 20, CONJURATION, FALSE);
  spello(SPELL_SENSE_LIFE, "sense life", 79, 64, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You feel less aware of your surroundings.", 8, 20, DIVINATION, FALSE);
  spello(SPELL_BLADE_BARRIER, "blade barrier", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_ROOM,
         "You watch as the barrier of blades dissipates.", 7, 20, CONJURATION, FALSE);
  spello(SPELL_BATTLETIDE, "battletide", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY,
         FALSE, MAG_AFFECTS, "You feel the battletide fade.", 10, 20, TRANSMUTATION, FALSE);
  spello(SPELL_SPELL_RESISTANCE, "magic resistance", 79, 64, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You feel your spell resistance fade.", 8, 20, ABJURATION, FALSE);
  // control weather - shared
  // summon creature 7 - shared
  // greater dispelling - shared
  // mass enhance - shared

  // 8th circle
  spello(SPELL_RESURRECT, "resurrection", 0, 0, 0, POS_FIGHTING, TAR_OBJ_ROOM, FALSE, MAG_MANUAL,
         NULL, 10, 15, CONJURATION, FALSE);
  spello(SPELL_SANCTUARY, "sanctuary", 79, 64, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "The white aura around your body fades.", 8, 22, ABJURATION, FALSE);
  spello(SPELL_DESTRUCTION, "destruction", 79, 64, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE, NULL, 5, 22, NECROMANCY, FALSE);
  spello(SPELL_WORD_OF_FAITH, "word of faith", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You no longer feel divinely inflicted.", 0, 22, ENCHANTMENT, FALSE);
  spello(SPELL_DIMENSIONAL_LOCK, "dimensional lock", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_FIGHT_VICT, TRUE, MAG_AFFECTS,
         "You feel locked to this dimension.", 0, 22, ABJURATION, FALSE);
  spello(SPELL_SALVATION, "salvation", 79, 64, 1, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_MANUAL, NULL,
         8, 22, CONJURATION, FALSE);
  spello(SPELL_SPRING_OF_LIFE, "spring of life", 37, 22, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_CREATIONS, NULL, 14, 22, CONJURATION, FALSE);
  // druid spell
  spello(SPELL_ANIMAL_SHAPES, "animal shapes", 85, 70, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, "The primal spell wears off!", 5, 22, TRANSMUTATION, FALSE);

  // 9th circle
  spello(SPELL_EARTHQUAKE, "earthquake", 85, 70, 1, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS, NULL,
         10, 25, EVOCATION, FALSE);
  spello(SPELL_PLANE_SHIFT, "plane shift", 85, 70, 1, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_MANUAL,
         NULL, 2, 25, CONJURATION, FALSE);
  spello(SPELL_GROUP_HEAL, "group heal", 85, 70, 1, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS,
         NULL, 5, 25, CONJURATION, FALSE);
  spello(SPELL_GROUP_SUMMON, "group summon", 85, 70, 1, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_MANUAL,
         NULL, 5, 25, CONJURATION, FALSE);
  spello(SPELL_STORM_OF_VENGEANCE, "storm of vengeance", 85, 70, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_MANUAL, NULL, 12, 25, CONJURATION, FALSE);
  // energy drain - shared

  // epic divine
  // end divine

  /* NON-castable spells should appear below here. */

  // start warlock invocation definitions
  spellabilo(WARLOCK_ELDRITCH_BLAST, "eldritch blast", 0, 0, 0, POS_FIGHTING,
             TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_MANUAL, "", 0, 0, EVOCATION, 1, FALSE);
  spellabilo(WARLOCK_ELDRITCH_SPEAR, "eldritch spear", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, EVOCATION, 2, FALSE);
  spellabilo(WARLOCK_HIDEOUS_BLOW, "hideous blow", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, NECROMANCY, 1, FALSE);
  spellabilo(WARLOCK_DRAINING_BLAST, "draining blast", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, NECROMANCY, 2, FALSE);
  spellabilo(WARLOCK_FRIGHTFUL_BLAST, "frightful blast", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, NECROMANCY, 2, FALSE);
  spellabilo(WARLOCK_BEGUILING_INFLUENCE, "beguiling influence", 0, 0, 0, POS_FIGHTING,
             TAR_CHAR_ROOM, FALSE, MAG_AFFECTS, NULL, 1, 1, ENCHANTMENT, 2, FALSE);
  spellabilo(WARLOCK_DARK_ONES_OWN_LUCK, "dark ones own luck", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM,
             FALSE, MAG_AFFECTS, NULL, 1, 1, ENCHANTMENT, 2, FALSE);
  spellabilo(WARLOCK_DARKNESS, "warlocks darkness", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_ROOM, NULL, 1, 1, EVOCATION, 1, FALSE);
  spellabilo(WARLOCK_DEVILS_SIGHT, "devils sight", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
             MAG_AFFECTS, NULL, 1, 1, TRANSMUTATION, 2, FALSE);
  spellabilo(WARLOCK_ENTROPIC_WARDING, "entropic warding", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM,
             FALSE, MAG_AFFECTS, NULL, 1, 1, ABJURATION, 2, FALSE);
  spellabilo(WARLOCK_LEAPS_AND_BOUNDS, "leaps and bounds", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM,
             FALSE, MAG_AFFECTS, NULL, 1, 1, TRANSMUTATION, 2, FALSE);
  spellabilo(WARLOCK_OTHERWORLDLY_WHISPERS, "otherworldly whispers", 0, 0, 0, POS_FIGHTING,
             TAR_CHAR_ROOM, FALSE, MAG_AFFECTS, NULL, 1, 1, DIVINATION, 2, FALSE);
  spellabilo(WARLOCK_SEE_THE_UNSEEN, "see the unseen", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
             MAG_AFFECTS, NULL, 1, 1, DIVINATION, 2, FALSE);
  spellabilo(WARLOCK_ELDRITCH_CHAIN, "eldritch chain", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, EVOCATION, 4, FALSE);
  spellabilo(WARLOCK_BESHADOWED_BLAST, "beshadowed blast", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, NECROMANCY, 4, FALSE);
  spellabilo(WARLOCK_BRIMSTONE_BLAST, "brimstone blast", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, EVOCATION, 3, FALSE);
  spellabilo(WARLOCK_HELLRIME_BLAST, "hellrime blast", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, EVOCATION, 4, FALSE);
  spellabilo(WARLOCK_CHARM, "warlock charm", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_NOT_SELF,
             FALSE, MAG_MANUAL, "You feel more self-confident.", 1, 1, ENCHANTMENT, 4, FALSE);
  spellabilo(WARLOCK_CURSE_OF_DESPAIR, "curse of despair", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, NECROMANCY, 4, FALSE);
  spellabilo(WARLOCK_DREAD_SEIZURE, "dread seizure", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, NECROMANCY, 4, FALSE);
  spellabilo(WARLOCK_FLEE_THE_SCENE, "flee the scene", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_GROUPS, NULL, 1, 1, TRANSMUTATION, 4, FALSE);
  spellabilo(WARLOCK_THE_DEAD_WALK, "the dead walk", 0, 0, 0, POS_FIGHTING, TAR_OBJ_ROOM, FALSE,
             MAG_SUMMONS, NULL, 1, 1, NECROMANCY, 4, FALSE);
  spellabilo(WARLOCK_VORACIOUS_DISPELLING, "voracious dispelling", 0, 0, 0, POS_FIGHTING,
             TAR_CHAR_ROOM | TAR_NOT_SELF, ENCHANTMENT, MAG_MANUAL, NULL, 1, 1, NOSCHOOL, 4, FALSE);
  spellabilo(WARLOCK_WALK_UNSEEN, "walk unseen", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_AFFECTS, NULL, 1, 1, ILLUSION, 2, FALSE);
  spellabilo(WARLOCK_ELDRITCH_CONE, "eldritch cone", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, EVOCATION, 5, FALSE);
  spellabilo(WARLOCK_BEWITCHING_BLAST, "bewitching blast", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, ENCHANTMENT, 4, FALSE);
  spellabilo(WARLOCK_NOXIOUS_BLAST, "noxious blast", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, CONJURATION, 6, FALSE);
  spellabilo(WARLOCK_VITRIOLIC_BLAST, "vitriolic blast", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, EVOCATION, 6, FALSE);
  spellabilo(WARLOCK_CHILLING_TENTACLES, "chilling tentacles", 0, 0, 0, POS_FIGHTING, TAR_IGNORE,
             TRUE, MAG_AREAS, NULL, 1, 1, CONJURATION, 5, FALSE);
  spellabilo(WARLOCK_DEVOUR_MAGIC, "devour magic", 0, 0, 0, POS_FIGHTING,
             TAR_CHAR_ROOM | TAR_NOT_SELF, FALSE, MAG_MANUAL, NULL, 1, 1, ABJURATION, 6, FALSE);
  spellabilo(WARLOCK_TENACIOUS_PLAGUE, "tenacious plague", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, NECROMANCY, 6, FALSE);
  spellabilo(WARLOCK_WALL_OF_PERILOUS_FLAME, "wall of perilous flame", 0, 0, 0, POS_FIGHTING,
             TAR_IGNORE, FALSE, MAG_MANUAL, NULL, 1, 1, CONJURATION, 5, FALSE);
  spellabilo(WARLOCK_ELDRITCH_DOOM, "eldritch doom", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, NECROMANCY, 8, FALSE);
  spellabilo(WARLOCK_BINDING_BLAST, "binding blast", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, ENCHANTMENT, 7, FALSE);
  spellabilo(WARLOCK_DARK_FORESIGHT, "dark foresight", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
             MAG_AFFECTS, "You no longer possess dark foresight.", 1, 1, DIVINATION, 9, FALSE);
  spellabilo(WARLOCK_RETRIBUTIVE_INVISIBILITY, "retributive invisibility", 0, 0, 0, POS_FIGHTING,
             TAR_CHAR_ROOM, FALSE, MAG_AFFECTS, NULL, 1, 1, ILLUSION, 6, FALSE);
  spellabilo(WARLOCK_WORD_OF_CHANGING, "word of changing", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, TRANSMUTATION, 5, FALSE);
  spellabilo(WARLOCK_UTTERDARK_BLAST, "utterdark blast", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
             MAG_MANUAL, NULL, 1, 1, NECROMANCY, 8, FALSE);

  // end warlock invocation definitions

  spello(SPELL_ACID, "!UNUSED!", 79, 64, 1, POS_DEAD, TAR_IGNORE, TRUE, MAG_MASSES, NULL, 8, 12,
         EVOCATION, FALSE);
  spello(SPELL_ASHIELD_DAM, "!UNUSED!", 0, 0, 0, POS_DEAD, TAR_IGNORE, TRUE, MAG_AFFECTS, NULL, 0,
         0, NOSCHOOL, FALSE);
  spello(SPELL_BLADES, "!UNUSED!", 79, 64, 1, POS_DEAD, TAR_IGNORE, TRUE, MAG_MASSES, NULL, 8, 12,
         NOSCHOOL, FALSE);
  spello(SPELL_CSHIELD_DAM, "!UNUSED!", 0, 0, 0, POS_DEAD, TAR_IGNORE, TRUE, MAG_AFFECTS, NULL, 0,
         0, NOSCHOOL, FALSE);
  spello(SPELL_DEATHCLOUD, "!UNUSED!", 0, 0, 0, POS_DEAD, TAR_IGNORE, TRUE, MAG_AREAS, NULL, 0, 0,
         NOSCHOOL, FALSE);
  spello(SPELL_GENERIC_AOE, "aoe attack", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS, NULL,
         0, 0, NOSCHOOL, FALSE);
  spello(SPELL_FIRE_BREATHE, "!UNUSED!", 0, 0, 0, POS_DEAD, TAR_IGNORE, TRUE, MAG_AREAS, NULL, 0, 0,
         NOSCHOOL, FALSE);
  spello(SPELL_FROST_BREATHE, "!UNUSED!", 0, 0, 0, POS_DEAD, TAR_IGNORE, TRUE, MAG_AREAS, NULL, 0,
         0, NOSCHOOL, FALSE);
  spello(SPELL_LIGHTNING_BREATHE, "!UNUSED!", 0, 0, 0, POS_DEAD, TAR_IGNORE, TRUE, MAG_AREAS, NULL,
         0, 0, NOSCHOOL, FALSE);
  spello(SPELL_ACID_BREATHE, "!UNUSED!", 0, 0, 0, POS_DEAD, TAR_IGNORE, TRUE, MAG_AREAS, NULL, 0, 0,
         NOSCHOOL, FALSE);
  spello(SPELL_POISON_BREATHE, "!UNUSED!", 0, 0, 0, POS_DEAD, TAR_IGNORE, TRUE, MAG_AREAS, NULL, 0,
         0, NOSCHOOL, FALSE);
  spello(SPELL_POISON_BREATH, "poison breath", 58, 43, 1, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS,
         "You're no longer poisoned.", 5, 13, EVOCATION, FALSE);
  spello(SPELL_DRAGONFEAR, "dragon fear", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS, NULL,
         0, 0, NECROMANCY, FALSE);
  spello(SPELL_DRACONIC_BLOODLINE_BREATHWEAPON, "draconic bloodline breath weapon", 0, 0, 0,
         POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS, NULL, 0, 0, EVOCATION, FALSE);
  spello(SPELL_DRAGONBORN_ANCESTRY_BREATH, "dragonborn breath weapon", 0, 0, 0, POS_FIGHTING,
         TAR_IGNORE, TRUE, MAG_AREAS, NULL, 0, 0, EVOCATION, FALSE);

  spello(AFFECT_PERSISTENT_JUDGMENT, "persistent judgment", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AREAS, NULL, 0, 0, ENCHANTMENT, FALSE);

  // 2nd level spell
  spello(SPELL_PROTECTION_FROM_ARROWS, "protection from arrows", 79, 64, 1, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_AFFECTS, "Your protection from ranged attacks expires.", 5, 9,
         ABJURATION, FALSE);
  // 3rd level spell
  spello(SPELL_COMMUNAL_PROTECTION_FROM_ARROWS, "communal protection from arrows", 79, 64, 1,
         POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS, NULL, 7, 11, ABJURATION, FALSE);
  // 3rd level spell
  spello(SPELL_COMMUNAL_SPIDER_CLIMB, "communal spider climb", 79, 64, 1, POS_FIGHTING, TAR_IGNORE,
         FALSE, MAG_GROUPS, NULL, 7, 11, TRANSMUTATION, FALSE);
  // 3rd level spell
  spello(SPELL_COMMUNAL_RESIST_ENERGY, "communal resist energy", 79, 64, 1, POS_FIGHTING,
         TAR_IGNORE, FALSE, MAG_GROUPS, NULL, 7, 11, ABJURATION, FALSE);
  // 3rd level spell
  spello(SPELL_RAGE, "rage", 79, 64, 1, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS, NULL, 7, 11,
         ENCHANTMENT, FALSE);
  // 3rd level spell
  spello(SPELL_SIPHON_MIGHT, "siphon might", 79, 64, 1, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_MANUAL,
         NULL, 5, 11, NECROMANCY, FALSE);
  // 4th level spell
  spello(SPELL_CAUSTIC_BLOOD, "caustic blood", 79, 64, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "Your blood ceases to be acidic to others.", 7, 13, TRANSMUTATION, FALSE);
  spello(AFFECT_CAUSTIC_BLOOD_DAMAGE, "caustic blood damage", 79, 64, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The acidic blood stops searing your body.", 7, 13, TRANSMUTATION, FALSE);
  // 2nd level spell
  spello(SPELL_SPIDER_CLIMB, "spider climb", 79, 64, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your ability to scale surfaces like a spider expires.", 5, 9, TRANSMUTATION,
         FALSE);
  // 2nd level spell
  spello(SPELL_WARDING_WEAPON, "warding weapon", 79, 64, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "Your warding weapon blinks out of existence.", 5, 9, ABJURATION, FALSE);
  // 2nd level spell
  spello(SPELL_HUMAN_POTENTIAL, "human potential", 79, 64, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_MANUAL, NULL, 4, 9, TRANSMUTATION, FALSE);
  // 6th level spell
  spello(SPELL_MASS_HUMAN_POTENTIAL, "mass human potential", 79, 64, 1, POS_FIGHTING, TAR_IGNORE,
         FALSE, MAG_MANUAL, NULL, 12, 17, TRANSMUTATION, FALSE);
  // 5th level spell
  spello(SPELL_OVERLAND_FLIGHT, "overland flight", 79, 64, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_MANUAL, NULL, 10, 15, TRANSMUTATION, FALSE);
  // 3rd level spell
  spello(SPELL_AQUEOUS_ORB, "aqueous orb", 79, 64, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF | TAR_OBJ_ROOM, FALSE, MAG_MANUAL, NULL, 6, 11, CONJURATION,
         FALSE);
  // 4th level spell
  spello(SPELL_BLACK_TENTACLES, "black tentacles", 79, 64, 1, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AREAS, NULL, 8, 13, CONJURATION, FALSE);
  // 4th level spell
  spello(SPELL_CONTROL_SUMMONED_CREATURE, "control summoned creature", 79, 64, 1, POS_FIGHTING,
         TAR_IGNORE, FALSE, MAG_MANUAL, NULL, 8, 13, ENCHANTMENT, FALSE);
  // 6th level spell
  spello(SPELL_GREATER_BLACK_TENTACLES, "greater black tentacles", 79, 64, 1, POS_FIGHTING,
         TAR_IGNORE, FALSE, MAG_AREAS, NULL, 12, 17, CONJURATION, FALSE);
  // 4th level spell
  spello(SPELL_MASS_ENLARGE_PERSON, "mass enlarge person", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, "You shrink back down to your normal size.", 8, 13, TRANSMUTATION, FALSE);
  // 4th level spell
  spello(SPELL_MASS_REDUCE_PERSON, "mass reduce person", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, "You grow back to your normal size.", 8, 13, TRANSMUTATION, FALSE);
  // 5th level spell
  spello(SPELL_HOSTILE_JUXTAPOSITION, "hostile juxtaposition", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "Your hostile juxtaposition defense expires.", 15, 16, CONJURATION, FALSE);
  // 7th level spell
  spello(SPELL_GREATER_HOSTILE_JUXTAPOSITION, "greater hostile juxtaposition", 0, 0, 0,
         POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "Your greater hostile juxtaposition defense expires.", 18, 20, CONJURATION, FALSE);
  // 5th level spell
  spello(SPELL_BANISHING_BLADE, "banishing blade", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "Your banishing blade winks out of existance.", 16, 18, ABJURATION, FALSE);
  // Associated affect for banishing blade
  spello(AFFECT_IMMUNITY_BANISHING_BLADE, "banishing blade immunity", 0, 0, 0, POS_FIGHTING,
         TAR_IGNORE, FALSE, MAG_AFFECTS,
         "You are now again potentially vulnerable to the effects of a banishing blade spell.", 16,
         18, NOSCHOOL, FALSE);
  // 5th level spell
  spello(SPELL_PLANAR_SOUL, "planar soul", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY,
         FALSE, MAG_AFFECTS, "You no longer benefit from the effects of your planar soul.", 16, 18,
         CONJURATION, FALSE);
  // Associated affect for PLANAR_SOUL
  spello(AFFECT_PLANAR_SOUL_SURGE, "planar soul surge", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "The surging affects of your planar soul enhancement have expired.", 16, 18, CONJURATION,
         FALSE);

  spello(SPELL_PROTECTION_FROM_ENERGY, "protection from energy", 79, 64, 1, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_AFFECTS, "Your protection from energy expires.", 7, 11,
         ABJURATION, FALSE);
  spello(SPELL_COMMUNAL_PROTECTION_FROM_ENERGY, "communal protection from energy", 79, 64, 1,
         POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_GROUPS, NULL, 9, 13, ABJURATION, FALSE);

  spello(SPELL_SEARING_LIGHT, "searing light", 44, 29, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE, MAG_DAMAGE, NULL, 3, 11, EVOCATION, FALSE);

  spello(SPELL_DIVINE_POWER, "divine power", 37, 22, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY,
         FALSE, MAG_AFFECTS, "You feel your divine power ebb away.", 5, 13, EVOCATION, FALSE);

  spello(SPELL_AIR_WALK, "air walk", 37, 22, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You drift slowly to the ground.", 3, 11, TRANSMUTATION, FALSE);

  spello(SPELL_GASEOUS_FORM, "gaseous form", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You return to your normal solid form.", 4, 11, TRANSMUTATION, FALSE);

  spello(SPELL_WIND_WALL, "wind wall", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "The wall of swirling wind dissipates.", 3, 7, EVOCATION, FALSE);

  spello(SPELL_KEEN_EDGE, "keen edge", 79, 64, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "Your weapons lose their keen edge.", 7, 11, TRANSMUTATION, FALSE);
  spello(SPELL_WEAPON_OF_IMPACT, "weapon of impact", 79, 64, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your weapons stop glowing blue.", 7, 11, TRANSMUTATION, FALSE);

  spello(SPELL_SPIRITUAL_WEAPON, "spiritual weapon", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_MANUAL,
         "Your spiritual weapon blinks out of existence.", 5, 9, EVOCATION, FALSE);
  spello(SPELL_DANCING_WEAPON, "dancing weapon", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_MANUAL,
         "Your dancing weapon blinks out of existence.", 5, 9, EVOCATION, FALSE);

  spello(SPELL_HOLY_JAVELIN, "holy javelin", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_MANUAL, NULL, 3, 11, CONJURATION,
         FALSE);

  spello(SPELL_MOONBEAM, "moonbeam", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_MANUAL, NULL, 3, 11, EVOCATION, FALSE);

  spello(SPELL_INVISIBILITY_PURGE, "invisibility purge", 79, 64, 1, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_AREAS, NULL, 7, 11, EVOCATION, FALSE);

  spello(SPELL_UNDETECTABLE_ALIGNMENT, "undetectable alignment", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_AFFECTS, "Your alignment is no longer magically hidden.", 2, 11,
         ABJURATION, FALSE); // wizard 1, cleric 1

  spello(SPELL_WEAPON_OF_AWE, "weapon of awe", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your weapon stops glowing bright yellow.", 3, 9, TRANSMUTATION, FALSE);
  spello(SPELL_AFFECT_WEAPON_OF_AWE, "shaken by weapon of awe", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_MANUAL, "You no longer feel shaken in awe.", 3, 9, TRANSMUTATION,
         FALSE);

  spello(SPELL_BLINDING_RAY, "blinding ray", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_LOOPS, "You are no longer blinded.", 2, 9, EVOCATION, FALSE);

  spello(SPELL_GREATER_MAGIC_WEAPON, "greater magic weapon", 79, 64, 1, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_AFFECTS, "Your weapons stop glowing with magical energy.", 7, 11, TRANSMUTATION,
         FALSE);
  spello(SPELL_MAGIC_VESTMENT, "magic vestment", 79, 64, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "Your armor stops glowing with magical energy.", 7, 11, TRANSMUTATION, FALSE);

  spello(SPELL_LITANY_OF_DEFENSE, "litany of defense", 30, 15, 1, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_AFFECTS, "The litany of defense expires.", 4, 8, TRANSMUTATION, FALSE);
  spello(SPELL_LITANY_OF_RIGHTEOUSNESS, "litany of righteousness", 30, 15, 1, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_AFFECTS, "The litany of righteousness expires.", 4, 8, EVOCATION,
         FALSE);

  spello(ABILITY_AFFECT_BANE_WEAPON, "bane weapon", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "You weapons are no longer enchanted with the bane effect.", 1, 1, NOSCHOOL,
         FALSE);

  spello(ABILITY_AFFECT_TRUE_JUDGEMENT, "true judgement", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "You are no longer preparing a true judgement.", 1, 1, NOSCHOOL, FALSE);

  spello(ABILITY_ENTERTAIN_INSPIRATION, "entertainer inspiration", 0, 0, 0, POS_FIGHTING,
         TAR_IGNORE, FALSE, MAG_AFFECTS, "Your inspiration from recent performances fades.", 1, 1,
         NOSCHOOL, FALSE);

  spello(SPELL_REMOVE_PARALYSIS, "remove paralysis", 44, 29, 1, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_UNAFFECTS, NULL, 3, 8, CONJURATION, FALSE);

  spello(RACIAL_LICH_FEAR, "lich fear", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS,
         "A lich fear effect has expired.", 0, 0, NOSCHOOL, FALSE);
  spello(FEAT_LICH_TOUCH, "lich touch", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT, TRUE,
         MAG_DAMAGE, "A lich touch effect has expired.", 0, 0, NOSCHOOL, FALSE);
  spello(RACIAL_LICH_REJUV, "lich rejuvenation", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AFFECTS, "A lich rejuvenation effect has expired.", 0, 0, NOSCHOOL, FALSE);

  spello(BLACKGUARD_CRUELTY_AFFECTS, "blackguard cruelty", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AFFECTS, "A blackguard cruelty effect has expired.", 0, 0, NOSCHOOL, FALSE);

  spello(PALADIN_MERCY_INJURED_FAST_HEALING, "paladin mercy fast healing", 0, 0, 0, POS_FIGHTING,
         TAR_IGNORE, FALSE, MAG_AREAS, NULL, 0, 0, NOSCHOOL, FALSE);

  spello(ABILITY_CHANNEL_POSITIVE_ENERGY, "channel positive energy", 85, 70, 1, POS_FIGHTING,
         TAR_IGNORE, TRUE, MAG_AREAS | MAG_GROUPS, NULL, 9, 23, NOSCHOOL, FALSE);
  spello(ABILITY_CHANNEL_NEGATIVE_ENERGY, "channel negative energy", 85, 70, 1, POS_FIGHTING,
         TAR_IGNORE, TRUE, MAG_AREAS | MAG_GROUPS, NULL, 9, 23, NOSCHOOL, FALSE);

  spello(SPELL_FSHIELD_DAM, "!UNUSED!", 0, 0, 0, POS_DEAD, TAR_IGNORE, TRUE, MAG_AFFECTS, NULL, 0,
         0, NOSCHOOL, FALSE);
  spello(SPELL_ESHIELD_DAM, "!UNUSED!", 0, 0, 0, POS_DEAD, TAR_IGNORE, TRUE, MAG_AFFECTS, NULL, 0,
         0, NOSCHOOL, FALSE);
  /* innate darkness spell, room events testing spell as well */
  spello(SPELL_I_DARKNESS, "!UNUSED!", 0, 0, 0, POS_DEAD, TAR_IGNORE, FALSE, MAG_ROOM,
         "The cloak of darkness in the area dissolves.", 5, 6, NOSCHOOL, FALSE);

  spello(SPELL_AFFECT_MIND_TRAP_NAUSEA, "mind trap", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "The mind trap's nausea fades.", 1, 1, NOSCHOOL, FALSE);
  spello(SPELL_AFFECT_STUNNING_BARRIER, "stunning barrier effect", 0, 0, 0, POS_FIGHTING,
         TAR_IGNORE, FALSE, MAG_AFFECTS, "You are no longer stunned by a stunning barrier.", 1, 1,
         ABJURATION, FALSE);
  spello(AFFECT_ENTANGLING_FLAMES, "entangling flames effect", 0, 0, 0, POS_FIGHTING, TAR_IGNORE,
         FALSE, MAG_AFFECTS, "You are no longer entangled.", 1, 1, EVOCATION, FALSE);
  spello(SPELL_EFFECT_DAZZLED, "dazzled effect", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "You are no longer dazzled.", 1, 1, EVOCATION, FALSE);

  spello(AFFECT_LEVEL_DRAIN, "level drain", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_NOT_SELF,
         TRUE, MAG_AFFECTS, "The effects of your level drain expire.", 1, 1, NOSCHOOL, FALSE);

  spello(ABILITY_SCORE_DAMAGE, "ability score damage", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, TRUE,
         MAG_AFFECTS, "The effects of your ability score damage expires.", 1, 1, NOSCHOOL, FALSE);

  spello(STATUS_AFFECT_STAGGERED, "staggered", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AFFECTS,
         "You are no longer staggered.", 1, 1, NOSCHOOL, FALSE);

  spello(AFFECT_RECENTLY_DIED, "recent death", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AFFECTS,
         "The effects of your recent death subside.", 1, 1, NOSCHOOL, FALSE);
  spello(AFFECT_RECENTLY_RESPECED, "recent respec", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AFFECTS, "Your protection for being recently respecced has expired.", 1, 1, NOSCHOOL,
         FALSE);
  spello(AFFECT_FOOD, "food", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AFFECTS,
         "You are no longer affected by your last meal.", 1, 1, NOSCHOOL, FALSE);
  spello(AFFECT_DRINK, "drink", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AFFECTS,
         "You are no longer affected by your last drink.", 1, 1, NOSCHOOL, FALSE);

  spello(ABILITY_BLOOD_DRAIN, "vampiric blood drain", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AFFECTS, NULL, 1, 1, NOSCHOOL, FALSE);

  spello(ABILITY_STRENGTH_OF_HONOR, "strength of honor", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AFFECTS, "Your strength of honor fades.", 1, 1, NOSCHOOL, FALSE);

  spello(ABILITY_CROWN_OF_KNIGHTHOOD, "crown of knighthood", 0, 0, 0, POS_FIGHTING, TAR_IGNORE,
         TRUE, MAG_AFFECTS, "Your crown of knighthood fades.", 1, 1, NOSCHOOL, FALSE);

  spello(AFFECT_RALLYING_CRY, "rallying cry", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS,
         "The rallying cry fades.", 1, 1, NOSCHOOL, FALSE);

  spello(AFFECT_INSPIRE_COURAGE, "inspire courage", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, "Your inspired courage fades.", 1, 1, NOSCHOOL, FALSE);

  spello(AFFECT_INSPIRE_GREATNESS, "inspire greatness", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS, "Your inspired greatness fades.", 1, 1, NOSCHOOL, FALSE);

  spello(AFFECT_FINAL_STAND, "final stand", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS,
         "Your final stand ends.", 1, 1, NOSCHOOL, FALSE);

  spello(AFFECT_KNIGHTHOODS_FLOWER, "knighthood's flower", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "Your knighthood's flower fades.", 1, 1, NOSCHOOL, FALSE);

  spello(RACIAL_ABILITY_CRYSTAL_BODY, "crystal body", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "Your enhanced crystal body returns to normal.", 1, 1, NOSCHOOL, FALSE);

  spello(RACIAL_ABILITY_CRYSTAL_FIST, "crystal fist", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "Your enhanced crystal fists return to normal.", 1, 1, NOSCHOOL, FALSE);

  spello(RACIAL_ABILITY_INSECTBEING, "insect being", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS,
         "Your hyper activation of your insect being fades.", 1, 1, NOSCHOOL, FALSE);

  spello(PSIONIC_ABILITY_MASTERMIND, "mastermind", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS, "Your mastermind bonus expires.", 1, 1,
         NOSCHOOL, FALSE);

  spello(VAMPIRE_ABILITY_CHILDREN_OF_THE_NIGHT, "vampiric children of the night", 0, 0, 0,
         POS_FIGHTING, TAR_IGNORE, FALSE, MAG_SUMMONS, NULL, 1, 1, NECROMANCY, FALSE);
  spello(ABILITY_CREATE_VAMPIRE_SPAWN, "create vampiric spawn", 0, 0, 0, POS_FIGHTING, TAR_IGNORE,
         FALSE, MAG_SUMMONS, NULL, 1, 1, NECROMANCY, FALSE);
  /* Sep 2026 racial innates, cast through do_racial_sla */
  spello(ABILITY_SUMMON_WARG, "summon warg", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_SUMMONS,
         NULL, 1, 1, CONJURATION, FALSE);
  spello(ABILITY_SUMMON_HORDE, "summon horde", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_SUMMONS, NULL, 1, 1, CONJURATION, FALSE);

  spello(ABILITY_VAMPIRIC_DOMINATION, "vampiric domination", 51, 36, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, FALSE, MAG_MANUAL,
         "You feel the domination effects wear off.", 10, 15, ENCHANTMENT, FALSE);

  spello(PSIONIC_ABILITY_PSIONIC_FOCUS, "psionic focus", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "Your psionic focus expires.", 1, 1, NOSCHOOL, FALSE);
  spello(PSIONIC_ABILITY_DOUBLE_MANIFESTATION, "double manifestation", 0, 0, 0, POS_FIGHTING,
         TAR_IGNORE, FALSE, MAG_AFFECTS, "Your double manifest expires.", 1, 1, NOSCHOOL, FALSE);

  spello(SPELL_AFFECT_DEATH_ATTACK, "death attack paralyzation", 0, 0, 0, POS_FIGHTING, TAR_IGNORE,
         FALSE, MAG_AFFECTS, "You are no longer paralyzed from a death attack.", 1, 1, EVOCATION,
         FALSE);

  spello(ABILITY_AFFECT_STONES_ENDURANCE, "stone's endurance", 0, 0, 0, POS_FIGHTING, TAR_IGNORE,
         FALSE, MAG_AFFECTS, "You have lost the durability of the mountains.", 1, 1, NOSCHOOL,
         FALSE);

  spello(SKILL_FAITHFUL_STRIKE, "faithful strike", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "Your divine power fades from your weapon.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_HOLY_BLADE, "holy blade", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_AFFECTS,
         "The holy enchantment fades from your weapon.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_DIVINE_MIGHT, "divine might", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_AFFECTS,
         "Your divine might fades.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_SACRED_VENGEANCE, "sacred vengeance", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "Your righteous fury subsides.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_DEFENSIVE_STRIKE, "defensive strike", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "Your defensive posture fades.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_MERCIFUL_TOUCH, "merciful touch", 0, 0, 0, POS_STANDING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "The divine blessing fades from your body.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_BASTION, "bastion", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_AFFECTS,
         "Your bastion of defense fades.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_RADIANT_AURA, "radiant aura", 0, 0, 0, POS_STANDING, TAR_IGNORE, FALSE, MAG_AFFECTS,
         "Your radiant aura fades.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_PALADIN_CHANNEL_ENERGY, "paladin channel energy", 0, 0, 0, POS_STANDING, TAR_IGNORE,
         FALSE, MAG_MANUAL, NULL, 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_MASS_CURE_WOUNDS, "mass cure wounds", 0, 0, 0, POS_STANDING, TAR_IGNORE, FALSE,
         MAG_MANUAL, NULL, 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_HOLY_AVENGER, "holy avenger", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_AFFECTS,
         "Your holy avenger bonus fades.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_BEACON_OF_HOPE, "beacon of hope", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "Your beacon of hope fades.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_RECKLESS_ABANDON, "reckless abandon", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "Your reckless fury subsides.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_WAR_CRY_ALLY, "war cry", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_AFFECTS,
         "The inspiration from the war cry fades.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_WAR_CRY_ENEMY, "war cry intimidation", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "You recover from the intimidating war cry.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_DEFENSIVE_STANCE, "defensive stance", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "Your defensive stance ends.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_SPRINT, "sprint", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_AFFECTS,
         "Your sprint ends and you slow to normal speed.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_TIGER_CLAW, "tiger claw bleed", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_AFFECTS, "You stop bleeding from the tiger claw strikes.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_CRUSHING_BLOW, "crushing blow", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "Your Ki focus for crushing blow dissipates.", 1, 1, NOSCHOOL, FALSE);

  spello(SKILL_SHATTERING_STRIKE, "shattering strike", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "Your Ki focus for shattering strike dissipates.", 1, 1, NOSCHOOL, FALSE);

  spello(ABILITY_DAZZLING_DISPLAY, "dazzling display", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "You are no longer dazzled.", 1, 1, NOSCHOOL, 0);

  spello(ABILITY_BLEEDING_CRITICAL, "bleeding critical", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_AFFECTS, "You are no longer bleeding.", 1, 1, NOSCHOOL, 0);

  spello(ABILITY_SICKENING_CRITICAL, "sickening critical", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_AFFECTS, "You are no longer sickened.", 1, 1, NOSCHOOL, 0);

  spello(ABILITY_STAGGERING_CRITICAL, "staggering critical", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_AFFECTS, "You are no longer staggered.", 1, 1, NOSCHOOL, 0);

  spello(ABILITY_CENSORING_CRITICAL, "censoring critical", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_AFFECTS, "You are no longer censored.", 1, 1, NOSCHOOL, 0);

  spello(ABILITY_STUNNING_CRITICAL, "stunning critical", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_AFFECTS, "You are no longer stunned.", 1, 1, NOSCHOOL, 0);

  spello(EVOLUTION_BLEED_EFFECT, "bleeding attack", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, NULL, 1, 1, NOSCHOOL, 0);

  spello(EVOLUTION_WING_BUFFET_EFFECT, "wing buffet", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, NULL, 1, 1, NOSCHOOL, 0);

  spello(EVOLUTION_SICKENING_EFFECT, "sickening aura", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "You no longer feel sickened.", 1, 1, NOSCHOOL, 0);
  spello(EVOLUTION_FRIGHTFUL_EFFECT, "frightful presence", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "You no longer feel shaken.", 1, 1, NOSCHOOL, 0);
  spello(EIDOLON_MERGE_FORMS_EFFECT, "merge forms", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, NULL, 1, 1, NOSCHOOL, 0);

  spello(AFFECT_AURA_OF_TERROR, "aura of terror", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AFFECTS, "You no longer feel afraid.", 1, 1, ENCHANTMENT, 0);

  spello(AFFECT_FORETELL, "foretell", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_AFFECTS,
         "You no longer sense the future.", 1, 1, DIVINATION, 0);
  spello(AFFECT_PRESCIENCE, "prescience", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_GROUPS | MAG_AREAS, "You no longer sense the future.", 1, 1, DIVINATION, 0);
  spello(AFFECT_PRESCIENCE_DEBUFF, "prescience debuff", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_AREAS, "You are no longer affected by your enemy's prescience.", 1, 1, DIVINATION, 0);
  spello(AFFECT_GLORYS_CALL, "glory's call", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS,
         "You no longer feel the call of glory.", 1, 1, ENCHANTMENT, 0);

  /* Internal timed affects must have their own IDs and player-facing wear-off messages. */
  affecto(RACIAL_LICH_TOUCH, "lich touch paralysis", "The numbing cold of the lich's touch fades.");

  affecto(AFFECT_BARD_FLOURISH, "bard flourish",
          "Your flourish ends and your movements return to normal.");
  affecto(AFFECT_BARD_AGILE_DISENGAGE, "bard agile disengage",
          "Your defensive boost from agile disengage fades.");
  affecto(AFFECT_BARD_PERFECT_TEMPO, "bard perfect tempo", "Your perfect tempo slips away.");
  affecto(AFFECT_BARD_SHOWSTOPPER, "bard showstopper",
          "You recover from the showstopping performance.");
  affecto(AFFECT_BARD_FEINT_AND_FINISH, "bard feint and finish",
          "Your opening from feint and finish closes.");
  affecto(AFFECT_BARD_SUPREME_STYLE, "bard supreme style", "You leave your supreme duelist style.");
  affecto(AFFECT_BARD_CURTAIN_CALL, "bard curtain call", "Your curtain call reaches its finale.");
  affecto(AFFECT_BARD_CURTAIN_CALL_DISORIENTED, "bard curtain call disorientation",
          "You regain your bearings after the curtain call.");

  affecto(AFFECT_BLACKGUARD_SHAKEN, "blackguard shaken",
          "You steady yourself against the blackguard's menace.");
  affecto(AFFECT_BLACKGUARD_FEAR, "blackguard fear",
          "The blackguard's supernatural fear releases you.");
  affecto(AFFECT_BLACKGUARD_COWER, "blackguard cowering",
          "You find the courage to stand against the blackguard.");
  affecto(AFFECT_BLACKGUARD_CRUEL_MOMENTUM, "blackguard cruel momentum",
          "Your cruel momentum fades.");
  affecto(AFFECT_BLACKGUARD_PROFANE_WEAPON_BOND, "blackguard profane weapon bond",
          "The profane energy around your weapon fades.");
  affecto(AFFECT_BLACKGUARD_BLEEDING, "blackguard profane bleeding",
          "The bleeding from the profane smite stops.");
  affecto(AFFECT_BLACKGUARD_UNHOLY_BLITZ, "blackguard unholy blitz",
          "The surge of profane speed leaves you.");
  affecto(AFFECT_BLACKGUARD_AVATAR_OF_PROFANITY, "blackguard avatar of profanity",
          "The profane power of your avatar form recedes.");
  affecto(AFFECT_BLACKGUARD_CATACLYSMIC_SMITE, "blackguard cataclysmic smite",
          "You recover from the cataclysmic smite.");
  affecto(AFFECT_BLACKGUARD_SHADE_STEP, "blackguard shade step",
          "You emerge fully from the shadows.");
  affecto(AFFECT_BLACKGUARD_REPRISAL, "blackguard reprisal",
          "Your stored profane reprisal dissipates.");

  affecto(AFFECT_DIVINE_RESILIENCE, "inquisitor divine resilience",
          "The divine resilience bolstering you fades.");
  affecto(AFFECT_INQUISITOR_AMBUSH_USED, "inquisitor ambush recovery",
          "You are ready to spring another ambush.");
  affecto(AFFECT_INQUISITOR_DEADLY_AIM, "inquisitor deadly aim", "Your deadly aim focus passes.");

  affecto(AFFECT_BERSERKER_INDOMITABLE_WILL, "berserker indomitable will",
          "Your indomitable will is ready to protect you again.");
  affecto(AFFECT_BARD_HEIGHTENED_HARMONY, "bard heightened harmony",
          "The heightened harmony from your metamagic fades.");
  affecto(AFFECT_BARD_SYMPHONIC_RESONANCE, "bard symphonic resonance",
          "The symphonic resonance releases you.");
  affecto(AFFECT_ALCHEMIST_DISCOVERY_EXTRACTION, "alchemist discovery extraction",
          "Your flash of alchemical insight fades.");
  affecto(AFFECT_ALCHEMIST_QUINTESSENTIAL_EXTRACTION, "alchemist quintessential extraction",
          "The vitality granted by the quintessential extraction fades.");
  affecto(AFFECT_BERSERKER_CRIPPLING_BLOW, "berserker crippling blow",
          "You recover from the crippling blow.");
  affecto(AFFECT_BERSERKER_STUNNING_BLOW, "berserker stunning blow",
          "You recover from the stunning blow.");
  affecto(AFFECT_BARD_FROSTBITE_REFRAIN_I, "bard frostbite refrain",
          "The frostbite refrain no longer slows your attacks.");
  affecto(AFFECT_BARD_FROSTBITE_REFRAIN_II, "bard greater frostbite refrain",
          "The greater frostbite refrain releases its grip on you.");
  affecto(AFFECT_BARD_COMMANDING_CADENCE, "bard commanding cadence",
          "You are no longer dazed by the commanding cadence.");
  affecto(AFFECT_BARD_COMMANDING_CADENCE_IMMUNITY, "bard commanding cadence recovery",
          "You are vulnerable to commanding cadence again.");
  affecto(AFFECT_BARD_WINTERS_WAR_MARCH, "bard winter's war march",
          "The numbing force of winter's war march fades.");
  affecto(AFFECT_BARD_WINTERS_WAR_MARCH_IMMUNITY, "bard winter's war march recovery",
          "You are vulnerable to winter's war march again.");
  affecto(AFFECT_INQUISITOR_PERFECT_ADAPTATION, "inquisitor perfect adaptation",
          "Your perfect adaptation fades.");
  affecto(AFFECT_INQUISITOR_SUPREMACY, "inquisitor supremacy", "Your focused supremacy fades.");
  affecto(AFFECT_CLERIC_BEACON_OF_HOPE, "cleric beacon of hope",
          "The beacon of hope no longer bolsters your resolve.");
  affecto(AFFECT_WIZARD_IRRESISTIBLE_MAGIC, "wizard irresistible magic",
          "Your prepared irresistible magic dissipates.");
  affecto(AFFECT_CLERIC_AVATAR_OF_WAR, "cleric avatar of war",
          "The power of the avatar of war leaves you.");
  affecto(AFFECT_RACIAL_FLURRY, "racial flurry", "Your flurry of blows subsides.");
  affecto(AFFECT_MENZO_CHOKERS, "menzoberranzan chokers", "The touch of your goddess fades.");
  affecto(AFFECT_MONK_AVATAR_OF_ELEMENTS, "monk avatar of the elements",
          "Your unity with the elements fades.");
  affecto(AFFECT_RANGER_NATURES_WRATH, "ranger nature's wrath",
          "Nature's wrath within you subsides.");
  affecto(AFFECT_PSIONICIST_FOCUS_CHANNELING, "psionic focus channeling recovery",
          "You can channel your psionic focus again.");
  affecto(AFFECT_PSIONICIST_OVERWHELM, "psionic overwhelm recovery",
          "You are ready to overwhelm another mind.");
  affecto(AFFECT_PSIONICIST_LINKED_MENACE, "psionic linked menace",
          "The linked menace no longer hinders your defenses.");
  affecto(AFFECT_PSIONICIST_PSYCHIC_SUNDERING, "psionic psychic sundering",
          "Your mind closes against the psychic sundering.");
  affecto(AFFECT_INTIMIDATING_PRESENCE, "berserker intimidating presence",
          "You shake off the intimidating presence.");
  affecto(AFFECT_BARD_WARBEAT, "bard warbeat", "The driving warbeat fades from you.");
  affecto(AFFECT_ROL_UNDEAD_MELEE_DRAIN, "RoL undead melee drain",
          "The undead creature's sickening touch releases you.");
  affecto(AFFECT_ROL_UNDEAD_SPELL_DRAIN, "RoL undead spell drain",
          "The undead creature's weakening touch releases you.");
  affecto(AFFECT_ROL_MANSCORPION_VENOM, "RoL manscorpion venom",
          "The manscorpion venom leaves your bloodstream.");
  affecto(AFFECT_ROL_BARBAZU_BERSERK, "RoL Barbazu berserk",
          "Your bloodlust-filled rage subsides.");
  affecto(AFFECT_ROL_ELEMENTAL_EMBODIMENT_MAINTAIN, "RoL elemental embodiment link",
          "Your elemental embodiment link dissolves.");

  affecto(SKILL_BLEEDING_ATTACK, "bleeding attack", "The bleeding from the attack stops.");
  affecto(SKILL_CRIPPLING_STRIKE, "crippling strike", "Your movement is no longer crippled.");
  affecto(SKILL_PRESSURE_POINT_STRIKE, "pressure point strike recovery",
          "Your pressure points recover.");
  affecto(SKILL_FLAMES_OF_PHOENIX, "flames of the phoenix burning",
          "The flames engulfing you go out.");
  affecto(SKILL_ETERNAL_MOUNTAIN_DEFENSE, "eternal mountain defense",
          "Your eternal mountain defense crumbles.");
  affecto(SKILL_BREATH_OF_WINTER, "breath of winter slowing",
          "The freezing cold no longer slows you.");
  affecto(SKILL_HARDY, "hardy", "You no longer feel as hardy and resilient.");
  affecto(SKILL_WATER_WHIP, "water whip preparation",
          "The water gathered for your water whip disperses.");
  affecto(SKILL_GONG_OF_SUMMIT, "gong of the summit preparation",
          "The force gathered for your gong of the summit fades.");
  affecto(SKILL_FIST_OF_UNBROKEN_AIR, "fist of unbroken air preparation",
          "The air gathered around your fist disperses.");
  affecto(SKILL_SWEEPING_CINDER_STRIKE, "sweeping cinder strike burning",
          "The cinders burning you go out.");
  affecto(SKILL_RUSH_OF_GALE_SPIRITS, "rush of gale spirits grounding",
          "The gale releases you, allowing you to fly again.");
  affecto(SKILL_CLENCH_OF_NORTH_WIND, "clench of the north wind encasement",
          "The ice encasing you cracks and falls away.");
  affecto(SKILL_APPLY_NATURES_WRATH_DAMAGE, "nature's wrath damage",
          "Nature's extra force leaves your attacks.");

  affecto(SPELL_ABSOLUTE_GEAS, "absolute geas", "The absolute geas releases its hold on you.");
  affecto(SPELL_HIVE_COMMANDER_MARK, "hive commander mark",
          "The Hive Commander's psychic link fades.");
  affecto(SPELL_ARTIFACT_BONUS, "artifact enhancement", "The artifact's enhancement fades.");
  affecto(SPELL_ARTIFACT_PASSIVE, "artifact passive power", "The artifact's passive power fades.");
  affecto(SPELL_ARTIFACT_SURGE, "artifact surge", "The artifact's temporary power fades.");

  spello(SPELL_HOLY_AURA, "holy aura", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE,
         MAG_GROUPS, "You are no longer bolstered by a holy aura.", 9, 21, ABJURATION, 0);
  spello(AFFECT_HOLY_AURA_RETRIBUTION, "holy aura retribution", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_GROUPS, "Your vision returns.", 9, 21,
         ABJURATION, 0);

  spello(ABILITY_BAAZ_DRACONIAN_DEATH_THROES, "baaz draconian death throes", 0, 0, 0, POS_FIGHTING,
         TAR_IGNORE, TRUE, MAG_AREAS, NULL, 5, 9, TRANSMUTATION, FALSE);

  spello(ABILITY_KAPAK_DRACONIAN_DEATH_THROES, "kapak draconian death throes", 0, 0, 0,
         POS_FIGHTING, TAR_IGNORE, FALSE, MAG_ROOM,
         "The pool of acid in the room dissolves to nothingness.", 5, 9, TRANSMUTATION, FALSE);
  spello(ABILITY_KAPAK_ACID, "!UNUSED!", 79, 64, 1, POS_DEAD, TAR_IGNORE, TRUE, MAG_MASSES, NULL, 8,
         12, EVOCATION, FALSE);
  spello(ABILITY_BOZAK_DRACONIAN_DEATH_THROES, "bozak draconian death throes", 0, 0, 0,
         POS_FIGHTING, TAR_IGNORE, FALSE, MAG_AREAS, NULL, 5, 9, TRANSMUTATION, FALSE);

  /*
spello(SPELL_IDENTIFY, "!UNUSED!", 0, 0, 0, 0,
    TAR_CHAR_ROOM | TAR_OBJ_INV | TAR_OBJ_ROOM, FALSE, MAG_MANUAL,
    NULL, 0, 0, NOSCHOOL, FALSE);
*/

  spello(SPELL_INCENDIARY, "!UNUSED!", 0, 0, 0, POS_DEAD, TAR_IGNORE, TRUE, MAG_AREAS, NULL, 0, 0,
         NOSCHOOL, FALSE);
  spello(SPELL_STENCH, "!UNUSED!", 65, 50, 1, POS_DEAD, TAR_IGNORE, FALSE, MAG_MASSES,
         "Your nausea from the noxious gas passes.", 4, 7, CONJURATION, FALSE);
  spello(BOMB_AFFECT_ACID, "acid bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL, 0, 0,
         NOSCHOOL, FALSE);
  spello(BOMB_AFFECT_BLINDING, "blinding bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL, 0,
         0, NOSCHOOL, FALSE);
  spello(BOMB_AFFECT_BONESHARD, "boneshard bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL,
         0, 0, NOSCHOOL, FALSE);
  spello(BOMB_AFFECT_CONCUSSIVE, "concussive bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL,
         0, 0, NOSCHOOL, FALSE);
  spello(BOMB_AFFECT_CONFUSION, "confusion bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL,
         0, 0, NOSCHOOL, FALSE);
  spello(BOMB_AFFECT_FIRE_BRAND, "fire brand bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL,
         0, 0, NOSCHOOL, FALSE);
  spello(BOMB_AFFECT_FORCE, "force bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL, 0, 0,
         NOSCHOOL, FALSE);
  spello(BOMB_AFFECT_FROST, "frost bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL, 0, 0,
         NOSCHOOL, FALSE);
  spello(BOMB_AFFECT_HOLY, "holy bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL, 0, 0,
         NOSCHOOL, FALSE);
  spello(BOMB_AFFECT_IMMOLATION, "immolation bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL,
         0, 0, NOSCHOOL, FALSE);
  spello(BOMB_AFFECT_PROFANE, "profane bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL, 0, 0,
         NOSCHOOL, FALSE);
  spello(BOMB_AFFECT_SHOCK, "shock bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL, 0, 0,
         NOSCHOOL, FALSE);
  spello(BOMB_AFFECT_STICKY, "sticky bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL, 0, 0,
         NOSCHOOL, FALSE);
  spello(BOMB_AFFECT_SUNLIGHT, "sunlight bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL, 0,
         0, NOSCHOOL, FALSE);
  spello(BOMB_AFFECT_TANGLEFOOT, "tanglefoot bomb", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL,
         0, 0, NOSCHOOL, FALSE);
  spello(ALC_DISC_AFFECT_PSYCHOKINETIC, "psychokinetic tincture", 0, 0, 0, POS_SITTING, TAR_IGNORE,
         TRUE, 0, NULL, 0, 0, NOSCHOOL, FALSE);

  spello(PSYCHOKINETIC_FEAR, "psychokinetic fear", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL,
         0, 0, NOSCHOOL, FALSE);

  spello(WEAPON_POISON_BLACK_ADDER_VENOM, "black adder venom", 85, 70, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE,
         "The black adder poison fully passes through your system.", 9, 23, NOSCHOOL, FALSE);

  spello(SPELL_DG_AFFECT, "Afflicted", 0, 0, 0, POS_SITTING, TAR_IGNORE, TRUE, 0, NULL, 0, 0,
         NOSCHOOL, FALSE);

  spello(SPELL_AFFECT_CREEPING_DOOM_BITE, "creeping doom bite", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE, NULL, 1, 1, CONJURATION, FALSE);

  // poisons
  spello(POISON_TYPE_SCORPION_WEAK, "weak scorpion poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The weak scorpion poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_SCORPION_NORMAL, "typical scorpion poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The typical scorpion poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_SCORPION_STRONG, "strong scorpion poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The strong scorpion poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);

  spello(POISON_TYPE_SNAKE_WEAK, "weak snake poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The weak snake poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_SNAKE_NORMAL, "typical snake poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The typical snake poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_SNAKE_STRONG, "strong snake poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The strong snake poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);

  spello(POISON_TYPE_SPIDER_WEAK, "weak spider poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The weak spider poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_SPIDER_NORMAL, "typical spider poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The typical spider poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_SPIDER_STRONG, "strong spider poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The strong spider poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);

  spello(POISON_TYPE_CENTIPEDE_WEAK, "weak centipede poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The weak centipede poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_CENTIPEDE_NORMAL, "typical centipede poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The typical centipede poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_CENTIPEDE_STRONG, "strong centipede poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The strong centipede poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);

  spello(POISON_TYPE_WASP_WEAK, "weak wasp poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The weak wasp poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_WASP_NORMAL, "typical wasp poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The typical wasp poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_WASP_STRONG, "strong wasp poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The strong wasp poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);

  spello(POISON_TYPE_FUNGAL_WEAK, "weak fungal poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The weak fungal poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_FUNGAL_NORMAL, "typical fungal poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The typical fungal poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_FUNGAL_STRONG, "strong fungal poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The strong fungal poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);

  spello(POISON_TYPE_DROW_WEAK, "weak drow poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_AFFECTS,
         "The weak drow poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_DROW_NORMAL, "typical drow poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_AFFECTS,
         "The typical drow poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_DROW_STRONG, "strong drow poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_AFFECTS,
         "The strong drow poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);

  spello(MOB_ABILITY_CORRUPTION, "corrupting attack", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The corrupting affect fully passes through your system.", 1, 1, NOSCHOOL, FALSE);

  spello(POISON_TYPE_WYVERN, "wyvern poison", 1, 1, 1, POS_FIGHTING, TAR_CHAR_ROOM | TAR_NOT_SELF,
         TRUE, MAG_DAMAGE | MAG_AFFECTS, "The wyvern poison fully passes through your system.", 1,
         1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_PURPLE_WORM, "purple worm poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The purple worm poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_COCKATRICE, "cockatrice poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The cockatrice poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);
  spello(POISON_TYPE_KAPAK, "kapak draconian poison", 1, 1, 1, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The kapak draconian poison fully passes through your system.", 1, 1, NOSCHOOL, FALSE);

  spello(ABILITY_PARALYZING_TOUCH, "paralyzing touch", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_AFFECTS, "Your paralysis subsides.", 0, 1,
         NECROMANCY, FALSE);
  spello(ABILITY_WEAKENING_TOUCH, "weakening touch", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_AFFECTS,
         "You feel the drain on your strength subside.", 0, 1, NECROMANCY, FALSE);
  spello(ABILITY_DEGENERATIVE_TOUCH, "degenerative touch", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_AFFECTS,
         "You feel the drain on your abilities subside.", 0, 1, NECROMANCY, FALSE);
  spello(ABILITY_DESTRUCTIVE_TOUCH, "destructive touch", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_AFFECTS,
         "You feel the drain on your hardiness subside.", 0, 1, NECROMANCY, FALSE);
  spello(ABILITY_DEATHLESS_TOUCH, "deathless touch", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_DAMAGE, "Your withering pain subsides.", 0, 1,
         NECROMANCY, FALSE);

  /* Registered for scripts, items, and staff use; intentionally unassigned. */
  spello(SPELL_FARSEE, "farsee", 0, 0, 0, POS_STANDING, TAR_IGNORE, FALSE, MAG_MANUAL,
         "Your far-reaching vision returns to normal.", 5, 5, DIVINATION, FALSE);
  spello(SPELL_REJUVENATE_MAJOR, "rejuvenate major", 0, 0, 0, POS_STANDING, TAR_CHAR_ROOM, FALSE,
         MAG_MANUAL, NULL, 6, 6, TRANSMUTATION, FALSE);
  spello(SPELL_REJUVENATE_MINOR, "rejuvenate minor", 0, 0, 0, POS_STANDING, TAR_CHAR_ROOM, FALSE,
         MAG_MANUAL, "Your apparent youth fades.", 4, 4, TRANSMUTATION, FALSE);
  spello(SPELL_AGE, "age", 0, 0, 0, POS_STANDING, TAR_CHAR_ROOM, FALSE, MAG_MANUAL, NULL, 4, 4,
         TRANSMUTATION, FALSE);
  spello(SPELL_COMMAND_UNDEAD, "command undead", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_NOT_SELF, TRUE, MAG_MANUAL, "You regain your own will.", 4, 4,
         NECROMANCY, FALSE);
  spello(SPELL_SLOW_POISON, "slow poison", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_MANUAL,
         "Poisons resume their normal course through your body.", 2, 2, TRANSMUTATION, FALSE);
  spello(SPELL_COMPREHEND_LANGUAGES, "comprehend languages", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_MANUAL, "Unfamiliar languages lose their meaning again.", 4, 4, DIVINATION,
         FALSE);
  spello(SPELL_FUMBLE, "fumble", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_MANUAL,
         "Your manual dexterity returns.", 2, 2, ENCHANTMENT, FALSE);
  spello(SPELL_STUMBLE, "stumble", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_MANUAL, "Your balance returns.",
         2, 2, ENCHANTMENT, FALSE);
  spello(SPELL_ENERVATE, "enervate", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_MANUAL, "Your vitality returns.",
         2, 2, NECROMANCY, FALSE);
  spello(SPELL_PROT_UNDEAD, "protect undead", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_MANUAL, "The ward around your undead form fades.", 4, 4, ABJURATION, FALSE);
  spello(SPELL_PROT_FROM_UNDEAD, "protection from undead", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM,
         FALSE, MAG_MANUAL, "Your protection from undead fades.", 4, 4, ABJURATION, FALSE);
  spello(SPELL_COMMAND_HORDE, "command horde", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_MANUAL,
         NULL, 6, 6, NECROMANCY, FALSE);
  spello(SPELL_ANCESTRAL_SHIELD, "ancestral shield", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_MANUAL, "Your ancestral shield dissipates.", 3, 3, ABJURATION, FALSE);
  spello(SPELL_PROTECTION_FROM_ANIMALS, "protection from animals", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_MANUAL, "Your protection from animals fades.", 4, 4, ABJURATION,
         FALSE);
  spello(SPELL_PASS_WITHOUT_TRACE, "pass without trace", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_MANUAL, "You begin leaving tracks again.", 2, 2, TRANSMUTATION, FALSE);
  spello(SPELL_GREATER_REALM_OF_PROTECTION, "greater realm of protection", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_MANUAL, "Your layered elemental wards fade.", 4, 4, ABJURATION,
         FALSE);
  spello(SPELL_FEIGN_DEATH, "feign death", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_MANUAL,
         "Your deathlike stillness passes.", 3, 3, ILLUSION, FALSE);
  spello(SPELL_TRANQUILITY, "tranquility", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_MANUAL,
         "The imposed tranquility leaves you.", 2, 2, ENCHANTMENT, FALSE);
  spello(SPELL_AGILITY, "agility", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_MANUAL,
         "Your supernatural agility fades.", 4, 4, TRANSMUTATION, FALSE);
  spello(SPELL_NATURES_BLESSING, "natures blessing", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_MANUAL, "Nature's blessing leaves you.", 3, 3,
         ABJURATION, FALSE);
  spello(SPELL_SONG_OF_TRAVEL, "song of travel", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_MANUAL, "The traveling melody fades from your thoughts.", 3, 3, TRANSMUTATION, FALSE);
  spello(SPELL_SANDBLAST, "sandblast", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The last grains of blinding sand fall away.", 6, 6, EVOCATION, FALSE);
  spello(SPELL_FELL_FROST, "fell frost", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The fell frost releases your limbs.", 6, 6, EVOCATION, FALSE);
  spello(SPELL_NERVE_DANCE, "nerve dance", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE, NULL, 4, 4, NECROMANCY,
         FALSE);
  spello(SPELL_SPECTRAL_HAND, "spectral hand", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE, NULL, 3, 3, NECROMANCY,
         FALSE);
  spello(SPELL_RAIN_OF_BLOOD, "rain of blood", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS,
         NULL, 6, 6, NECROMANCY, FALSE);
  spello(SPELL_ROT, "rot", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS, NULL, 5, 5,
         NECROMANCY, FALSE);
  spello(SPELL_ICE_TOMB, "ice tomb", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The ice tomb around you shatters.", 6, 6, NECROMANCY, FALSE);
  spello(SPELL_CONSTRICTION, "constriction", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "The constriction around your throat releases.", 4, 4, EVOCATION, FALSE);
  spello(SPELL_SANDSTORM, "sandstorm", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AREAS | MAG_AFFECTS, "The scouring sand clears from your eyes.", 6, 6, EVOCATION,
         FALSE);
  spello(SPELL_BLACKLIGHT_BURST, "blacklight burst", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AREAS | MAG_AFFECTS, "The black light no longer slows you.", 5, 5, NECROMANCY, FALSE);
  spello(SPELL_MINUTE_METEORS, "minute meteors", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_LOOPS, NULL, 3, 3, EVOCATION,
         FALSE);
  spello(SPELL_THUNDER_LANCE, "thunder lance", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE, NULL, 4, 4, EVOCATION,
         FALSE);
  spello(SPELL_SHADOW_BOLT, "shadow bolt", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_LOOPS, NULL, 2, 2, ILLUSION,
         FALSE);
  spello(SPELL_SHADOW_BURST, "shadow burst", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS,
         NULL, 4, 4, ILLUSION, FALSE);
  spello(SPELL_SHADOW_MAGIC, "shadow magic", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE, NULL, 3, 3, ILLUSION,
         FALSE);
  spello(SPELL_PHANTASMAL_BLADES, "phantasmal blades", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE,
         MAG_AREAS, NULL, 6, 6, ILLUSION, FALSE);
  spello(SPELL_NEEDLE_SWARM, "needle swarm", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE, NULL, 4, 4, CONJURATION,
         FALSE);
  spello(SPELL_SNAPPING_TEETH, "snapping teeth", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE, NULL, 4, 4, CONJURATION,
         FALSE);
  spello(SPELL_BELTYNS_BURNING_BLOOD, "beltyns burning blood", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "Your blood stops burning.", 6, 6, NECROMANCY, FALSE);
  spello(SPELL_BLACKMANTLE, "blackmantle", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_AFFECTS,
         "The black mantle around you dissipates.", 4, 4, NECROMANCY, FALSE);
  spello(SPELL_EARTHBLOOD, "earthblood", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "Your body is no longer rigid with elemental earth.", 6, 6, EVOCATION, FALSE);
  spello(SPELL_SOUL_TEMPEST, "soul tempest", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS,
         NULL, 6, 6, NECROMANCY, FALSE);
  spello(SPELL_DUST_DEVIL, "dust devil", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS, NULL, 3, 3,
         CONJURATION, FALSE);
  spello(SPELL_SUFFOCATE, "suffocate", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE | MAG_AFFECTS,
         "Air rushes back into your lungs.", 5, 5, TRANSMUTATION, FALSE);
  spello(SPELL_BLACKTHORNS, "blackthorns", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE, NULL, 3, 3, ILLUSION,
         FALSE);
  spello(SPELL_SHADECHILL, "shadechill", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE, NULL, 6, 6, ILLUSION,
         FALSE);
  spello(SPELL_AIR_BLAST, "air blast", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_DAMAGE, NULL, 2, 2, EVOCATION,
         FALSE);
  spello(SPELL_SHADOW_FLUX, "shadow flux", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_AFFECTS,
         "The shadow flux around you dissipates.", 4, 4, ILLUSION, FALSE);
  spello(SPELL_POLTERGEIST, "poltergeist", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_MANUAL,
         NULL, 4, 4, NECROMANCY, FALSE);
  spello(SPELL_MINOR_CREATE, "minor creation", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_MANUAL,
         NULL, 1, 1, CONJURATION, FALSE);
  spello(SPELL_VENTRILOQUATE, "ventriloquate", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_MANUAL,
         NULL, 1, 1, ILLUSION, FALSE);
  spello(SPELL_PRESERVE, "preserve", 0, 0, 0, POS_FIGHTING, TAR_OBJ_ROOM, FALSE, MAG_ALTER_OBJS,
         NULL, 3, 3, NECROMANCY, FALSE);
  spello(SPELL_WRAITHFORM, "wraithform", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY,
         FALSE, MAG_MANUAL, "Your body becomes solid again.", 5, 5, ILLUSION, FALSE);
  spello(SPELL_CREATE_SPRING, "create spring", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_MANUAL,
         NULL, 5, 5, CONJURATION, FALSE);
  spello(SPELL_MOONWELL, "moonwell", 0, 0, 0, POS_FIGHTING, TAR_CHAR_WORLD | TAR_NOT_SELF, FALSE,
         MAG_MANUAL, NULL, 10, 10, CONJURATION, FALSE);
  spello(SPELL_EMBALM, "embalm", 0, 0, 0, POS_FIGHTING, TAR_OBJ_ROOM, FALSE, MAG_ALTER_OBJS, NULL,
         2, 2, NECROMANCY, FALSE);
  spello(SPELL_AIRY_WATER, "airy water", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_ROOM,
         "The breathable air disperses into the surrounding water.", 2, 2, TRANSMUTATION, FALSE);
  spello(SPELL_BLINK, "blink", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_MANUAL, NULL, 1, 1,
         CONJURATION, FALSE);
  spello(SPELL_UNSEEN_SERVANT, "unseen servant", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE, MAG_AFFECTS, "Your unseen servant fades away.", 2, 2,
         CONJURATION, FALSE);
  spello(SPELL_MISLEAD, "mislead", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY, FALSE,
         MAG_AFFECTS | MAG_SUMMONS, "The misleading shadows around you disperse.", 2, 2, ILLUSION,
         FALSE);
  spello(SPELL_SEQUESTER, "sequester", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_AFFECTS,
         "You no longer feel cut off from distant magic.", 4, 4, ILLUSION, FALSE);
  spello(SPELL_DIMENSION_SHIFT, "dimension shift", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_MANUAL, "You settle fully back into the material world.", 2, 2, CONJURATION, FALSE);
  spello(SPELL_SOUL_BIND, "soul bind", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_AFFECTS,
         "The binding around your soul breaks.", 4, 4, NECROMANCY, FALSE);
  spello(SPELL_DEATH_PACT, "death pact", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_GROUPS,
         "The death pact leaves your blood.", 2, 2, NECROMANCY, FALSE);
  spello(SPELL_SPIRIT_WALK, "spirit walk", 0, 0, 0, POS_FIGHTING, TAR_CHAR_WORLD, FALSE, MAG_MANUAL,
         NULL, 5, 5, CONJURATION, FALSE);
  spello(SPELL_ROCK_TO_MUD, "rock to mud", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_MANUAL,
         "The magically softened ground hardens again.", 2, 2, TRANSMUTATION, FALSE);
  spello(SPELL_MUD_TO_ROCK, "mud to rock", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_MANUAL,
         NULL, 2, 2, TRANSMUTATION, FALSE);
  spello(SPELL_PHANTOM_HEAL, "phantom heal", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE,
         MAG_MANUAL, "Your phantom vitality fades.", 2, 2, ILLUSION, FALSE);
  spello(SPELL_CURSE_OBJ, "curse item", 0, 0, 0, POS_FIGHTING, TAR_OBJ_INV, FALSE, MAG_ALTER_OBJS,
         NULL, 2, 2, ENCHANTMENT, FALSE);
  spello(SPELL_CORPSE_GLAMOR, "corpse glamor", 0, 0, 0, POS_FIGHTING, TAR_OBJ_ROOM, FALSE,
         MAG_ALTER_OBJS, NULL, 1, 1, ILLUSION, FALSE);
  spello(SPELL_SUN_SHADOW, "sun shadow", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_ROOM,
         "Sunlight returns as the shadow veil dissolves.", 3, 3, ILLUSION, FALSE);
  spello(SPELL_EARTH_FOG, "earth fog", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_ROOM,
         "The earthen fog settles out of the air.", 2, 2, CONJURATION, FALSE);
  spello(SPELL_FIRE_FOG, "fire fog", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE, MAG_ROOM,
         "The fiery fog dims and dissipates.", 2, 2, EVOCATION, FALSE);
  spello(SPELL_HEAL_UNDEAD, "heal undead", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM, FALSE, MAG_MANUAL,
         NULL, 5, 5, NECROMANCY, FALSE);
  spello(SPELL_DARK_WRATH, "dark wrath", 0, 0, 0, POS_STANDING, TAR_CHAR_ROOM | TAR_SELF_ONLY,
         FALSE, MAG_MANUAL, "Your god's dark favor leaves you.", 9, 9, ENCHANTMENT, FALSE);
  spello(SPELL_UNHOLY_AURA, "unholy aura", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY,
         FALSE, MAG_MANUAL, "The unholy flames around you gutter out.", 10, 10, ENCHANTMENT, FALSE);
  spello(SPELL_CAMOUFLAGE, "camouflage", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_SELF_ONLY,
         FALSE, MAG_MANUAL, "Your camouflage falls away.", 7, 7, ILLUSION, FALSE);
  spello(SPELL_CYCLONE, "cyclone", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS, NULL, 2, 13,
         EVOCATION, FALSE);
  spello(SPELL_LICH_TOUCH, "lich touch", 0, 0, 0, POS_FIGHTING, TAR_CHAR_ROOM | TAR_FIGHT_VICT,
         TRUE, MAG_DAMAGE | MAG_AFFECTS, "The weakness left by the lich touch fades.", 2, 16,
         NECROMANCY, FALSE);
  spello(SPELL_LAVA_BURST, "lava burst", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, TRUE, MAG_AREAS,
         "The clinging lava finally cools.", 2, 14, EVOCATION, FALSE);
  spello(SPELL_ICE_LAYER, "ice layer", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM | TAR_FIGHT_VICT | TAR_NOT_SELF, TRUE, MAG_MANUAL, NULL, 1, 1, EVOCATION,
         FALSE);
  spello(SPELL_CALL_LYCANTHROPE, "call lycanthrope", 0, 0, 0, POS_FIGHTING, TAR_IGNORE, FALSE,
         MAG_MANUAL, NULL, 2, 0, CONJURATION, FALSE);
  spello(SPELL_TAZRIKS_FRENZIED_HOUND, "tazriks frenzied hound", 0, 0, 0, POS_FIGHTING, TAR_IGNORE,
         TRUE, MAG_MANUAL, NULL, 3, 13, CONJURATION, FALSE);
  spello(SPELL_ELEMENTAL_WATER_EMBODIMENT, "elemental water embodiment", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_MANUAL, "Your flowing water embodiment recedes.", 4, 0,
         TRANSMUTATION, FALSE);
  spello(SPELL_ELEMENTAL_FIRE_EMBODIMENT, "elemental fire embodiment", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_MANUAL, "Your burning fire embodiment gutters out.", 4, 0,
         TRANSMUTATION, FALSE);
  spello(SPELL_ELEMENTAL_EARTH_EMBODIMENT, "elemental earth embodiment", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_MANUAL, "Your hardened earth embodiment crumbles away.", 4, 0,
         TRANSMUTATION, FALSE);
  spello(SPELL_ELEMENTAL_AIR_EMBODIMENT, "elemental air embodiment", 0, 0, 0, POS_FIGHTING,
         TAR_CHAR_ROOM, FALSE, MAG_MANUAL, "Your swirling air embodiment settles.", 4, 0,
         TRANSMUTATION, FALSE);

  /* Declaration of skills - this assigns categories and also will set it up
   * so that immortals can use these skills by default.  The min level to use
   * the skill for other classes is set up in class.c
   * to-date all skills are assigned to all classes, and a separate function
   * in spec_procs.c checks if the player has the pre-reqs for the skill
   * to be obtained fully. */
  skillo(SKILL_BACKSTAB, "backstab", ACTIVE_SKILL); // 401
  skillo(SKILL_BASH, "bash", ACTIVE_SKILL);
  skillo(SKILL_MUMMY_DUST, "es mummy dust", CASTER_SKILL);
  skillo(SKILL_KICK, "kick", ACTIVE_SKILL);
  skillo(SKILL_SLAM, "slam", ACTIVE_SKILL);
  skillo(SKILL_WEAPON_SPECIALIST, "weapon specialist", PASSIVE_SKILL); // 405
  skillo(SKILL_WHIRLWIND, "weapon whirlwind", ACTIVE_SKILL);
  skillo(SKILL_RESCUE, "rescue", ACTIVE_SKILL);
  skillo(SKILL_DRAGON_KNIGHT, "es dragon knight", CASTER_SKILL);
  skillo(SKILL_LUCK_OF_HEROES, "luck of heroes", PASSIVE_SKILL);
  skillo(SKILL_TRACK, "track", ACTIVE_SKILL); // 410
  skillo(SKILL_QUICK_CHANT, "quick chant", CASTER_SKILL);
  skillo(SKILL_AMBIDEXTERITY, "ambidexterity", PASSIVE_SKILL);
  skillo(SKILL_DIRTY_FIGHTING, "dirty fighting", PASSIVE_SKILL);
  skillo(SKILL_DODGE, "dodge", PASSIVE_SKILL);
  skillo(SKILL_IMPROVED_CRITICAL, "improved critical", PASSIVE_SKILL); // 415
  skillo(SKILL_MOBILITY, "mobility", PASSIVE_SKILL);
  skillo(SKILL_SPRING_ATTACK, "spring attack", PASSIVE_SKILL);
  skillo(SKILL_TOUGHNESS, "toughness", PASSIVE_SKILL);
  skillo(SKILL_TWO_WEAPON_FIGHT, "two weapon fighting", PASSIVE_SKILL);
  skillo(SKILL_FINESSE, "finesse", PASSIVE_SKILL); // 420
  skillo(SKILL_ARMOR_SKIN, "armor skin", PASSIVE_SKILL);
  skillo(SKILL_BLINDING_SPEED, "blinding speed", PASSIVE_SKILL);
  skillo(SKILL_DAMAGE_REDUC_1, "damage reduction", PASSIVE_SKILL);
  skillo(SKILL_DAMAGE_REDUC_2, "greater damage reduction", PASSIVE_SKILL);
  skillo(SKILL_DAMAGE_REDUC_3, "epic damage reduction", PASSIVE_SKILL); // 425
  skillo(SKILL_EPIC_TOUGHNESS, "epic toughness", PASSIVE_SKILL);
  skillo(SKILL_OVERWHELMING_CRIT, "overwhelming critical", PASSIVE_SKILL);
  skillo(SKILL_SELF_CONCEAL_1, "self concealment", PASSIVE_SKILL);
  skillo(SKILL_SELF_CONCEAL_2, "greater concealment", PASSIVE_SKILL);
  skillo(SKILL_SELF_CONCEAL_3, "epic concealment", PASSIVE_SKILL); // 430
  skillo(SKILL_TRIP, "trip", ACTIVE_SKILL);
  skillo(SKILL_IMPROVED_WHIRL, "improved whirlwind", ACTIVE_SKILL);
  skillo(SKILL_CLEAVE, "cleave (inc)", PASSIVE_SKILL);
  skillo(SKILL_GREAT_CLEAVE, "great_cleave (inc)", PASSIVE_SKILL);
  skillo(SKILL_SPELLPENETRATE, "spell penetration", CASTER_SKILL); // 435
  skillo(SKILL_SPELLPENETRATE_2, "greater spell penetrate", CASTER_SKILL);
  skillo(SKILL_PROWESS, "prowess", PASSIVE_SKILL);
  skillo(SKILL_EPIC_PROWESS, "epic prowess", PASSIVE_SKILL);
  skillo(SKILL_EPIC_2_WEAPON, "epic two weapon fighting", PASSIVE_SKILL);
  skillo(SKILL_SPELLPENETRATE_3, "epic spell penetrate", CASTER_SKILL); // 440
  skillo(SKILL_SPELL_RESIST_1, "spell resistance", CASTER_SKILL);
  skillo(SKILL_SPELL_RESIST_2, "improved spell resist", CASTER_SKILL);
  skillo(SKILL_SPELL_RESIST_3, "greater spell resist", CASTER_SKILL);
  skillo(SKILL_SPELL_RESIST_4, "epic spell resist", CASTER_SKILL);
  skillo(SKILL_SPELL_RESIST_5, "supreme spell resist", CASTER_SKILL); // 445
  skillo(SKILL_INITIATIVE, "initiative", PASSIVE_SKILL);
  skillo(SKILL_EPIC_CRIT, "epic critical", PASSIVE_SKILL);
  skillo(SKILL_IMPROVED_BASH, "improved bash", ACTIVE_SKILL);
  skillo(SKILL_IMPROVED_TRIP, "improved trip", ACTIVE_SKILL);
  skillo(SKILL_POWER_ATTACK, "power attack", ACTIVE_SKILL); // 450
  skillo(SKILL_EXPERTISE, "combat expertise", ACTIVE_SKILL);
  skillo(SKILL_GREATER_RUIN, "es greater ruin", CASTER_SKILL);
  skillo(SKILL_HELLBALL, "es hellball", CASTER_SKILL);
  skillo(SKILL_EPIC_MAGE_ARMOR, "es epic mage armor", CASTER_SKILL);
  skillo(SKILL_EPIC_WARDING, "es epic warding", CASTER_SKILL);              // 455
  skillo(SKILL_RAGE, "rage", ACTIVE_SKILL);                                 // 456
  skillo(SKILL_PROF_MINIMAL, "minimal weapon prof", PASSIVE_SKILL);         // 457
  skillo(SKILL_PROF_BASIC, "basic weapon prof", PASSIVE_SKILL);             // 458
  skillo(SKILL_PROF_ADVANCED, "advanced weapon prof", PASSIVE_SKILL);       // 459
  skillo(SKILL_PROF_MASTER, "master weapon prof", PASSIVE_SKILL);           // 460
  skillo(SKILL_PROF_EXOTIC, "exotic weapon prof", PASSIVE_SKILL);           // 461
  skillo(SKILL_PROF_LIGHT_A, "light armor prof", PASSIVE_SKILL);            // 462
  skillo(SKILL_PROF_MEDIUM_A, "medium armor prof", PASSIVE_SKILL);          // 463
  skillo(SKILL_PROF_HEAVY_A, "heavy armor prof", PASSIVE_SKILL);            // 464
  skillo(SKILL_PROF_SHIELDS, "shield prof", PASSIVE_SKILL);                 // 465
  skillo(SKILL_PROF_T_SHIELDS, "tower shield prof", PASSIVE_SKILL);         // 466
  skillo(SKILL_MURMUR, "murmur(inc)", UNCATEGORIZED);                       // 467
  skillo(SKILL_PROPAGANDA, "propaganda(inc)", UNCATEGORIZED);               // 468
  skillo(SKILL_LOBBY, "lobby(inc)", UNCATEGORIZED);                         // 469
  skillo(SKILL_STUNNING_FIST, "stunning fist", ACTIVE_SKILL);               // 470
  skillo(SKILL_LIGHTNING_REFLEXES, "lightning reflexes", PASSIVE_SKILL);    // 486
  skillo(SKILL_GREAT_FORTITUDE, "great fortitude", PASSIVE_SKILL);          // 487
  skillo(SKILL_IRON_WILL, "iron will", PASSIVE_SKILL);                      // 488
  skillo(SKILL_EPIC_REFLEXES, "epic reflexes", PASSIVE_SKILL);              // 489
  skillo(SKILL_EPIC_FORTITUDE, "epic fortitude", PASSIVE_SKILL);            // 490
  skillo(SKILL_EPIC_WILL, "epic will", PASSIVE_SKILL);                      // 491
  skillo(SKILL_SHIELD_SPECIALIST, "shield specialist", PASSIVE_SKILL);      // 492
  skillo(SKILL_USE_MAGIC, "use magic", ACTIVE_SKILL);                       // 493
  skillo(SKILL_EVASION, "evasion", PASSIVE_SKILL);                          // 494
  skillo(SKILL_IMP_EVASION, "improved evasion", PASSIVE_SKILL);             // 495
  skillo(SKILL_CRIP_STRIKE, "crippling strike", PASSIVE_SKILL);             // 496
  skillo(SKILL_SLIPPERY_MIND, "slippery mind", PASSIVE_SKILL);              // 497
  skillo(SKILL_DEFENSE_ROLL, "defensive roll", PASSIVE_SKILL);              // 498
  skillo(SKILL_GRACE, "divine grace", PASSIVE_SKILL);                       // 499
  skillo(SKILL_DIVINE_HEALTH, "divine health", PASSIVE_SKILL);              // 500
  skillo(SKILL_LAY_ON_HANDS, "lay on hands", ACTIVE_SKILL);                 // 501
  skillo(SKILL_COURAGE, "courage", PASSIVE_SKILL);                          // 502
  skillo(SKILL_SMITE_EVIL, "smite evil", ACTIVE_SKILL);                     // 503
  skillo(SKILL_REMOVE_DISEASE, "purify", ACTIVE_SKILL);                     // 504
  skillo(SKILL_RECHARGE, "recharge", CASTER_SKILL);                         // 505
  skillo(SKILL_STEALTHY, "stealthy", PASSIVE_SKILL);                        // 506
  skillo(SKILL_NATURE_STEP, "nature step", PASSIVE_SKILL);                  // 507
  skillo(SKILL_FAVORED_ENEMY, "favored enemy", PASSIVE_SKILL);              // 508
  skillo(SKILL_DUAL_WEAPONS, "dual weapons", PASSIVE_SKILL);                // 509
  skillo(SKILL_ANIMAL_COMPANION, "animal companion", ACTIVE_SKILL);         // 510
  skillo(SKILL_PALADIN_MOUNT, "paladin mount", ACTIVE_SKILL);               // 511
  skillo(SKILL_CALL_FAMILIAR, "call familiar", ACTIVE_SKILL);               // 512
  skillo(SKILL_PERFORM, "perform", ACTIVE_SKILL);                           // 513
  skillo(SKILL_SCRIBE, "scribe", ACTIVE_SKILL);                             // 514
  skillo(SKILL_TURN_UNDEAD, "turn undead", ACTIVE_SKILL);                   // 515
  skillo(SKILL_WILDSHAPE, "wildshape", ACTIVE_SKILL);                       // 516
  skillo(SKILL_SPELLBATTLE, "spellbattle", ACTIVE_SKILL);                   // 517
  skillo(SKILL_HITALL, "hitall", ACTIVE_SKILL);                             // 518
  skillo(SKILL_CHARGE, "charge", ACTIVE_SKILL);                             // 519
  skillo(SKILL_BODYSLAM, "bodyslam", ACTIVE_SKILL);                         // 520
  skillo(SKILL_SPRINGLEAP, "spring leap", ACTIVE_SKILL);                    // 521
  skillo(SKILL_HEADBUTT, "headbutt", ACTIVE_SKILL);                         // 522
  skillo(SKILL_SHIELD_PUNCH, "shield punch", ACTIVE_SKILL);                 // 523
  skillo(SKILL_DIRT_KICK, "dirt kick", ACTIVE_SKILL);                       // 524
  skillo(SKILL_SAP, "sap", ACTIVE_SKILL);                                   // 525
  skillo(SKILL_SHIELD_SLAM, "shield slam", ACTIVE_SKILL);                   // 526
  skillo(SKILL_SHIELD_CHARGE, "shield charge", ACTIVE_SKILL);               // 527
  skillo(SKILL_QUIVERING_PALM, "quivering palm", ACTIVE_SKILL);             // 528
  skillo(SKILL_SURPRISE_ACCURACY, "surprise accuracy", ACTIVE_SKILL);       // 529
  skillo(SKILL_POWERFUL_BLOW, "powerful blow", ACTIVE_SKILL);               // 530
  skillo(SKILL_RAGE_FATIGUE, "rage fatigue", ACTIVE_SKILL);                 // 531
  skillo(SKILL_COME_AND_GET_ME, "come and get me", ACTIVE_SKILL);           // 532
  skillo(SKILL_FEINT, "feint", ACTIVE_SKILL);                               // 533
  skillo(SKILL_SMITE_GOOD, "smite good", ACTIVE_SKILL);                     // 534
  skillo(SKILL_SMITE_DESTRUCTION, "destructive smite", ACTIVE_SKILL);       // 535
  skillo(SKILL_DESTRUCTIVE_AURA, "destructive aura", ACTIVE_SKILL);         // 536
  skillo(SKILL_AURA_OF_PROTECTION, "protection aura", ACTIVE_SKILL);        // 537
  skillo(SKILL_DEATH_ARROW, "arrow of death", ACTIVE_SKILL);                // 538
  skillo(SKILL_DEFENSIVE_STANCE, "defensive stance", ACTIVE_SKILL);         // 539
  skillo(SKILL_CRIPPLING_CRITICAL, "crippling critical", PASSIVE_SKILL);    // 540
  skillo(SKILL_DRHRT_CLAWS, "draconic heritage claws", ACTIVE_SKILL);       // 541
  skillo(SKILL_DRHRT_WINGS, "draconic heritage wings", ACTIVE_SKILL);       // 542
  skillo(SKILL_BOMB_TOSS, "bomb toss", ACTIVE_SKILL);                       /* 543 */
  skillo(SKILL_MUTAGEN, "mutagen", ACTIVE_SKILL);                           /* 544 */
  skillo(SKILL_COGNATOGEN, "cognatogen", ACTIVE_SKILL);                     /* 545 */
  skillo(SKILL_INSPIRING_COGNATOGEN, "inspiring cognatogen", ACTIVE_SKILL); /* 546 */
  skillo(SKILL_PSYCHOKINETIC, "psychokinetic", ACTIVE_SKILL);               /* 547 */
  skillo(SKILL_INNER_FIRE, "inner fire", ACTIVE_SKILL);                     /* 548 */
  skillo(SKILL_SACRED_FLAMES, "sacred flames", ACTIVE_SKILL);               /* 549 */
  skillo(SKILL_EPIC_WILDSHAPE, "epic wildshape", PASSIVE_SKILL);
  skillo(SKILL_SUNDER, "sunder", ACTIVE_SKILL); /* 550 */
  /* converted Realms of Luminari skills, driven by feats */
  skillo(SKILL_SHADOW, "shadow", ACTIVE_SKILL);
  skillo(SKILL_CALM, "calm", ACTIVE_SKILL);
  spello(SKILL_CAMP, "establish camp", 0, 0, 0, 0, 0, 0, 0, "The camp has weathered away.", 0, 0,
         ACTIVE_SKILL, FALSE);
  spello(SKILL_CAMP_REST, "camp rest", 0, 0, 0, 0, 0, 0, 0,
         "The good of your rest at camp wears off.", 0, 0, ACTIVE_SKILL, FALSE);
  skillo(SKILL_GARROTE, "garrote", ACTIVE_SKILL);
  skillo(SKILL_ACCOMPANY, "accompany", ACTIVE_SKILL);
  skillo(SKILL_BLOODLUST, "bloodlust", ACTIVE_SKILL);

  /* songs */
  skillo(SKILL_DEAFENING_SONG, "deafening song", ACTIVE_SKILL);                   // 587
  skillo(SKILL_SONG_OF_FOCUSED_MIND, "song of focused mind", ACTIVE_SKILL);       // 588
  skillo(SKILL_SONG_OF_FEAR, "song of fear", ACTIVE_SKILL);                       // 589
  skillo(SKILL_SONG_OF_ROOTING, "song of rooting", ACTIVE_SKILL);                 // 590
  skillo(SKILL_SONG_OF_THE_MAGI, "song of the magi", ACTIVE_SKILL);               // 591
  skillo(SKILL_SONG_OF_HEALING, "song of healing", ACTIVE_SKILL);                 // 592
  skillo(SKILL_DANCE_OF_PROTECTION, "dance of protection", ACTIVE_SKILL);         // 593
  skillo(SKILL_SONG_OF_FLIGHT, "song of flight", ACTIVE_SKILL);                   // 594
  skillo(SKILL_SONG_OF_HEROISM, "song of heroism", ACTIVE_SKILL);                 // 595
  skillo(SKILL_ORATORY_OF_REJUVENATION, "oratory of rejuvenation", ACTIVE_SKILL); // 596
  skillo(SKILL_ACT_OF_FORGETFULNESS, "skit of forgetfulness", ACTIVE_SKILL);      // 597
  skillo(SKILL_SONG_OF_REVELATION, "song of revelation", ACTIVE_SKILL);           // 598
  skillo(SKILL_SONG_OF_DRAGONS, "song of dragons", ACTIVE_SKILL);                 // 599
                                                                                  /* end songs */

  /****note weapon specialist and luck of heroes inserted in free slots ***/
}

void display_shadowcast_spells(struct char_data *ch)
{
  int i = 0, circle = 0, max_circle = 4;
  bool found = false;

  if (!ch)
    return;

  // shadowdancers can't cast anything until level 3
  if (CLASS_LEVEL(ch, CLASS_SHADOW_DANCER) < 3)
  {
    send_to_char(ch, "You can't shadowcast anything.\r\n");
    return;
  }

  if (CLASS_LEVEL(ch, CLASS_SHADOW_DANCER) >= 10)
  {
    max_circle = 7;
  }
  else if (HAS_REAL_FEAT(ch, FEAT_SHADOW_POWER) || HAS_REAL_FEAT(ch, FEAT_SHADOW_JUMP))
  {
    max_circle = 4;
  }
  else if (HAS_REAL_FEAT(ch, FEAT_SHADOW_CALL))
  {
    max_circle = 3;
  }
  else if (HAS_REAL_FEAT(ch, FEAT_SHADOW_ILLUSION))
  {
    max_circle = 2;
  }

  send_to_char(ch, "\tMShadowcast Spells Available\tn\r\n");

  for (circle = 1; circle <= max_circle; circle++)
  {
    found = false;
    for (i = 0; i < NUM_SPELLS; i++)
    {
      if (circle == compute_spells_circle(ch, CLASS_WIZARD, i, 0, 0))
      {
        if (i == SPELL_MIRROR_IMAGE && HAS_REAL_FEAT(ch, FEAT_SHADOW_ILLUSION))
        {
          if (!found)
            send_to_char(ch, "\r\nSpell Circle %d\r\n", circle);
          found = true;
          send_to_char(ch, "%-22s (shadow illusion)\r\n", spell_info[i].name);
        }
        else if (i == SPELL_SHADOW_JUMP && HAS_REAL_FEAT(ch, FEAT_SHADOW_JUMP))
        {
          if (!found)
            send_to_char(ch, "\r\nSpell Circle %d\r\n", circle);
          found = true;
          send_to_char(ch, "%-22s (shadow jump)\r\n", spell_info[i].name);
        }
        else if (spell_info[i].schoolOfMagic == CONJURATION && HAS_REAL_FEAT(ch, FEAT_SHADOW_CALL))
        {
          if (CLASS_LEVEL(ch, CLASS_SHADOW_DANCER) < 10 && circle > 3)
            continue;
          if (circle > 6)
            continue;
          if (!found)
            send_to_char(ch, "\r\nSpell Circle %d\r\n", circle);
          found = true;
          send_to_char(ch, "%-22s (shadow call)\r\n", spell_info[i].name);
        }
        else if (spell_info[i].schoolOfMagic == EVOCATION && HAS_REAL_FEAT(ch, FEAT_SHADOW_POWER))
        {
          if (CLASS_LEVEL(ch, CLASS_SHADOW_DANCER) < 10 && circle > 4)
            continue;
          if (circle > 7)
            continue;
          if (!found)
            send_to_char(ch, "\r\nSpell Circle %d\r\n", circle);
          found = true;
          send_to_char(ch, "%-22s (shadow power)\r\n", spell_info[i].name);
        }
      }
    }
  }
}

/* Return the first character class that grants this cantrip. */
int find_cantrip_class(struct char_data *ch, int spellnum)
{
  int class = CLASS_UNDEFINED;

  if (!spell_is_cantrip(spellnum))
    return CLASS_UNDEFINED;

  for (class = 0; class < NUM_CLASSES; class ++)
  {
    int required_level = LVL_IMMORT + 1;

    if (!CLASS_LEVEL(ch, class))
      continue;

    if (class == CLASS_CLERIC || class == CLASS_INQUISITOR)
    {
      required_level = MIN_SPELL_LVL(spellnum, class, GET_1ST_DOMAIN(ch));
      required_level = MIN(required_level, MIN_SPELL_LVL(spellnum, class, GET_2ND_DOMAIN(ch)));
    }
    else
    {
      required_level = spell_info[spellnum].min_level[class];
    }

    if (required_level <= CLASS_LEVEL(ch, class) + BONUS_CASTER_LEVEL(ch, class))
      return class;
  }

  return CLASS_UNDEFINED;
}
sbyte canCastAtWill(struct char_data *ch, int spellnum)
{
  if (GET_LEVEL(ch) >= LVL_IMMORT)
    return true;
  if (find_cantrip_class(ch, spellnum) != CLASS_UNDEFINED)
    return true;
  if (isWarlockMagic(ch, spellnum) && is_a_known_spell(ch, CLASS_WARLOCK, spellnum))
    return true;
  if (isHighElfCantrip(ch, spellnum))
    return true;
  if (isLunarMagic(ch, spellnum))
    return true;
  if (isDrowMagic(ch, spellnum))
    return true;
  if (isTieflingMagic(ch, spellnum))
    return true;
  if (isDuergarMagic(ch, spellnum))
    return true;
  if (isForestGnomeMagic(ch, spellnum))
    return true;
  if (isAasimarMagic(ch, spellnum))
    return true;
  if (isPrimordialMagic(ch, spellnum))
    return true;
  if (isNaturalIllusion(ch, spellnum))
    return true;
  if (isFaeMagic(ch, spellnum))
    return true;
  if (isEidolonMagic(ch, spellnum))
    return true;
  if (isSummonerMagic(ch, spellnum))
    return true;
  if (isPaleMasterMagic(ch, spellnum))
    return true;
  if (isThornMagic(ch, spellnum))
    return true;
  if (isSkullMagic(ch, spellnum))
    return true;
  if (isDragonRiderMagic(ch, spellnum))
    return true;
  if (isBozakMagic(ch, spellnum))
    return true;
  if (has_inquisitor_detect_magic_natural(ch) && (spellnum == SPELL_DETECT_MAGIC))
    return true;
  if (get_inquisitor_discern_lies_rank(ch) >= 3 && (spellnum == SPELL_DETECT_ALIGN))
    return true;

  return false;
}

bool isBozakMagic(struct char_data *ch, int spellnum)
{
  if (!ch)
    return false;

  if (!HAS_REAL_FEAT(ch, FEAT_BOZAK_SPELLCASTING))
    return false;

  switch (spellnum)
  {
  case SPELL_ENLARGE_PERSON:
  case SPELL_REDUCE_PERSON:
  case SPELL_INVISIBLE:
  case SPELL_STINKING_CLOUD:
  case SPELL_WEB:
    return true;
  default:
    break;
  }

  return false;
}

bool isThornMagic(struct char_data *ch, int spellnum)
{
  if (!ch)
    return false;

  switch (spellnum)
  {
  case SPELL_AUGURY:
    if (HAS_REAL_FEAT(ch, FEAT_READ_OMENS))
      return true;
    break;
  case SPELL_LOCATE_OBJECT:
  case SPELL_LOCATE_CREATURE:
    if (HAS_REAL_FEAT(ch, FEAT_READ_PORTENTS))
      return true;
    break;
  default:
    break;
  }
  return false;
}

/* Keep the public spell list and the at-will casting check in sync. */
static const struct
{
  int feat;
  int spell;
  const char *target;
} dragonrider_spells[] = {
    {FEAT_ADEPT_RIDER, SPELL_DARKNESS, ""},
    {FEAT_ADEPT_RIDER, SPELL_DAYLIGHT, ""},
    {FEAT_ADEPT_RIDER, SPELL_OBSCURING_MIST, ""},
    {FEAT_SKILLED_RIDER, SPELL_HEAL_MOUNT, " dragon"},
    {FEAT_SKILLED_RIDER, SPELL_ACID_ARROW, " <target>"},
    {FEAT_MASTER_RIDER, SPELL_LIGHTNING_BOLT, " <target>"},
    {FEAT_MASTER_RIDER, SPELL_SLOW, " <target>"},
};

void list_dragonrider_spells(struct char_data *ch)
{
  const struct class_feat_assign *assignment;
  int points = get_daily_uses(ch, FEAT_DRAGOON_POINTS);
  size_t i;

  send_to_char(ch, "Dragonrider spells unlock by class level. Spell circles do not apply.\r\n"
                   "Use cast 'spell name' for 1 Dragoon Point. No preparation needed.\r\n"
                   "Check your remaining points with 'abilities'.\r\n");
  if (points > 0)
    send_to_char(ch, "You recover 1 point every %d seconds. Check 'cooldowns' for the next.\r\n",
                 SECS_PER_MUD_DAY / points);
  else
    send_to_char(ch, "Recover 1 point every %d seconds divided by your maximum points.\r\n",
                 SECS_PER_MUD_DAY);
  for (i = 0; i < sizeof(dragonrider_spells) / sizeof(dragonrider_spells[0]); i++)
  {
    int feat = dragonrider_spells[i].feat;
    int spell = dragonrider_spells[i].spell;

    if (i == 0 || feat != dragonrider_spells[i - 1].feat)
    {
      for (assignment = class_list[CLASS_DRAGONRIDER].featassign_list; assignment;
           assignment = assignment->next)
        if (assignment->feat_num == feat)
        {
          send_to_char(ch, "\r\nLevel %d - %s\r\n", assignment->level_received,
                       feat_list[feat].name);
          break;
        }
    }
    send_to_char(ch, "  cast '%s'%s\r\n", spell_name(spell), dragonrider_spells[i].target);
  }
}

bool isDragonRiderMagic(struct char_data *ch, int spellnum)
{
  size_t i;

  if (!ch)
    return false;

  for (i = 0; i < sizeof(dragonrider_spells) / sizeof(dragonrider_spells[0]); i++)
    if (dragonrider_spells[i].spell == spellnum)
      return HAS_REAL_FEAT(ch, dragonrider_spells[i].feat) &&
             HAS_REAL_FEAT(ch, FEAT_DRAGOON_POINTS) &&
             daily_uses_remaining(ch, FEAT_DRAGOON_POINTS) > 0;

  return false;
}

bool isSkullMagic(struct char_data *ch, int spellnum)
{
  if (!ch)
    return false;

  switch (spellnum)
  {
  case SPELL_DETECT_INVIS:
  case SPELL_DETECT_ALIGN:
  case SPELL_DETECT_MAGIC:
  case SPELL_DETECT_POISON:
    if (HAS_REAL_FEAT(ch, FEAT_HEART_OF_TRUTH) >= 1)
      return true;
    break;
  case SPELL_SENSE_LIFE:
  case SPELL_IDENTIFY:
  case SPELL_DISPEL_INVIS:
    if (HAS_REAL_FEAT(ch, FEAT_HEART_OF_TRUTH) >= 2)
      return true;
    break;
  case SPELL_TRUE_SEEING:
  case SPELL_CLAIRVOYANCE:
    if (HAS_REAL_FEAT(ch, FEAT_HEART_OF_TRUTH) >= 3)
      return true;
    break;
  case SPELL_CIRCLE_A_GOOD:
    if (HAS_REAL_FEAT(ch, FEAT_AURA_OF_THE_VISION))
      return true;
    break;
  default:
    break;
  }
  return false;
}

bool isPaleMasterMagic(struct char_data *ch, int spellnum)
{
  if (!ch)
    return false;

  switch (spellnum)
  {
  case SPELL_ANIMATE_DEAD:
    if (HAS_REAL_FEAT(ch, FEAT_SUMMON_UNDEAD))
      return true;
    break;
  case SPELL_GREATER_ANIMATION:
    if (HAS_REAL_FEAT(ch, FEAT_SUMMON_GREATER_UNDEAD))
      return true;
    break;
  default:
    break;
  }

  return false;
}

bool isSummonerMagic(struct char_data *ch, int spellnum)
{
  if (!ch)
    return false;
  if (!HAS_FEAT(ch, FEAT_SUMMON_MONSTER))
    return false;

  switch (spellnum)
  {
  case SPELL_SUMMON_CREATURE_1:
    if (CLASS_LEVEL(ch, CLASS_SUMMONER) >= 1)
      return true;
    break;
  case SPELL_SUMMON_CREATURE_2:
    if (CLASS_LEVEL(ch, CLASS_SUMMONER) >= 3)
      return true;
    break;
  case SPELL_SUMMON_CREATURE_3:
    if (CLASS_LEVEL(ch, CLASS_SUMMONER) >= 5)
      return true;
    break;
  case SPELL_SUMMON_CREATURE_4:
    if (CLASS_LEVEL(ch, CLASS_SUMMONER) >= 7)
      return true;
    break;
  case SPELL_SUMMON_CREATURE_5:
    if (CLASS_LEVEL(ch, CLASS_SUMMONER) >= 9)
      return true;
    break;
  case SPELL_SUMMON_CREATURE_6:
    if (CLASS_LEVEL(ch, CLASS_SUMMONER) >= 11)
      return true;
    break;
  case SPELL_SUMMON_CREATURE_7:
    if (CLASS_LEVEL(ch, CLASS_SUMMONER) >= 13)
      return true;
    break;
  case SPELL_SUMMON_CREATURE_8:
    if (CLASS_LEVEL(ch, CLASS_SUMMONER) >= 15)
      return true;
    break;
  case SPELL_SUMMON_CREATURE_9:
    if (CLASS_LEVEL(ch, CLASS_SUMMONER) >= 17)
      return true;
    break;
    // No gate spell in FR because there aren't multiple planes of existence yet
  case SPELL_GATE:
    if (CLASS_LEVEL(ch, CLASS_SUMMONER) >= 19)
      return true;
    break;
  default:
    break;
  }

  return false;
}

sbyte isEidolonMagic(struct char_data *ch, int spellnum)
{
  switch (spellnum)
  {
  case SPELL_DAZE_MONSTER:
  case SPELL_DETECT_MAGIC:
  case SPELL_ACID_SPLASH:
  case SPELL_RAY_OF_FROST:
  case SPELL_CONTINUAL_LIGHT:
  case SPELL_TOUCH_OF_FATIGUE:
    if (HAS_EVOLUTION(ch, EVOLUTION_BASIC_MAGIC))
      return true;
    break;

  case SPELL_BURNING_HANDS:
  case SPELL_DETECT_ALIGN:
  case SPELL_MAGIC_MISSILE:
  case SPELL_OBSCURING_MIST:
  case SPELL_MINOR_ILLUSION:
    if (HAS_EVOLUTION(ch, EVOLUTION_MINOR_MAGIC))
      return true;
    break;

  case SPELL_ACID_ARROW:
  case SPELL_DARKNESS:
  case SPELL_INVISIBLE:
  case SPELL_LESSER_RESTORATION:
  case SPELL_LEVITATE:
  case SPELL_SCORCHING_RAY:
  case SPELL_DETECT_INVIS:
  case SPELL_SPIDER_CLIMB:
    if (HAS_EVOLUTION(ch, EVOLUTION_MAJOR_MAGIC))
      return true;
    break;

  case SPELL_DAYLIGHT:
  case SPELL_FIREBALL:
  case SPELL_GASEOUS_FORM:
  case SPELL_LIGHTNING_BOLT:
  case SPELL_FLY:
  case SPELL_STINKING_CLOUD:
  case SPELL_WATER_BREATHE:
    //case SPELL_TONGUES:
    if (HAS_EVOLUTION(ch, EVOLUTION_ULTIMATE_MAGIC))
      return true;
    break;
  default:
    break;
  }
  return false;
}

sbyte isWarlockMagic(struct char_data *ch, int spellnum)
{
  if (!HAS_FEAT(ch, FEAT_ELDRITCH_BLAST))
    return false;
  if (spellnum > WARLOCK_POWER_START && spellnum < WARLOCK_POWER_END)
    return true;
  return false;
}

sbyte isDrowMagic(struct char_data *ch, int spellnum)
{
  if (!HAS_FEAT(ch, FEAT_DROW_INNATE_MAGIC))
    return false;
  switch (spellnum)
  {
  case SPELL_FAERIE_FIRE:
    if (GET_LEVEL(ch) < 1)
      return false;
    if (GET_RACIAL_COOLDOWN(ch, 0) <= 0 && GET_RACIAL_MAGIC(ch, 0) == 0)
      GET_RACIAL_MAGIC(ch, 0) = 3;
    if (GET_RACIAL_MAGIC(ch, 0) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;

  case SPELL_LEVITATE:
    if (GET_LEVEL(ch) < 3)
      return false;
    if (GET_RACIAL_COOLDOWN(ch, 1) <= 0 && GET_RACIAL_MAGIC(ch, 1) == 0)
      GET_RACIAL_MAGIC(ch, 1) = 3;
    if (GET_RACIAL_MAGIC(ch, 1) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;

  case SPELL_DARKNESS:
    if (GET_LEVEL(ch) < 5)
      return false;
    if (GET_RACIAL_COOLDOWN(ch, 2) <= 0 && GET_RACIAL_MAGIC(ch, 2) == 0)
      GET_RACIAL_MAGIC(ch, 2) = 3;
    if (GET_RACIAL_MAGIC(ch, 2) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;
  default:
    break;
  }
  return false;
}

sbyte isDuergarMagic(struct char_data *ch, int spellnum)
{
  if (!HAS_FEAT(ch, FEAT_DUERGAR_MAGIC))
    return false;
  switch (spellnum)
  {
  case SPELL_ENLARGE_PERSON:
    if (GET_LEVEL(ch) < 3)
      return false;
    if (GET_RACIAL_COOLDOWN(ch, 1) <= 0 && GET_RACIAL_MAGIC(ch, 1) == 0)
      GET_RACIAL_MAGIC(ch, 1) = 3;
    if (GET_RACIAL_MAGIC(ch, 1) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;

  case SPELL_INVISIBLE:
    if (GET_LEVEL(ch) < 5)
      return false;
    if (GET_RACIAL_COOLDOWN(ch, 2) <= 0 && GET_RACIAL_MAGIC(ch, 2) == 0)
      GET_RACIAL_MAGIC(ch, 2) = 3;
    if (GET_RACIAL_MAGIC(ch, 2) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;
  default:
    break;
  }
  return false;
}

sbyte isNaturalIllusion(struct char_data *ch, int spellnum)
{
  if (!HAS_FEAT(ch, FEAT_NATURAL_ILLUSIONIST))
    return false;
  if (SPELL_MINOR_ILLUSION == spellnum)
    return true;
  if (GET_LEVEL(ch) >= 20 && SPELL_MIRROR_IMAGE == spellnum)
    return true;
  return false;
}

sbyte isHighElfCantrip(struct char_data *ch, int spellnum)
{
  if (!HAS_FEAT(ch, FEAT_HIGH_ELF_CANTRIP))
    return false;
  if (HIGH_ELF_CANTRIP(ch) != spellnum)
    return false;
  if (spellnum == SPELL_ENCHANT_ITEM)
    return false;
  return true;
}

sbyte isLunarMagic(struct char_data *ch, int spellnum)
{
  if (!HAS_FEAT(ch, FEAT_MOON_ELF_LUNAR_MAGIC))
    return false;
  switch (spellnum)
  {
  case SPELL_MINOR_ILLUSION:
    if (GET_LEVEL(ch) < 1)
      return false;
    if (GET_RACIAL_COOLDOWN(ch, 0) <= 0 && GET_RACIAL_MAGIC(ch, 0) == 0)
      GET_RACIAL_MAGIC(ch, 0) = 3;
    if (GET_RACIAL_MAGIC(ch, 0) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;

  case SPELL_SLEEP:
    if (GET_LEVEL(ch) < 3)
      return false;
    if (GET_RACIAL_COOLDOWN(ch, 1) <= 0 && GET_RACIAL_MAGIC(ch, 1) == 0)
      GET_RACIAL_MAGIC(ch, 1) = 3;
    if (GET_RACIAL_MAGIC(ch, 1) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;

  case SPELL_MOONBEAM:
    if (GET_LEVEL(ch) < 5)
      return false;
    if (GET_RACIAL_COOLDOWN(ch, 2) <= 0 && GET_RACIAL_MAGIC(ch, 2) == 0)
      GET_RACIAL_MAGIC(ch, 2) = 3;
    if (GET_RACIAL_MAGIC(ch, 2) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;
  default:
    break;
  }
  return false;
}
sbyte isTieflingMagic(struct char_data *ch, int spellnum)
{
  if (!HAS_FEAT(ch, FEAT_TIEFLING_MAGIC))
    return false;
  switch (spellnum)
  {
  case SPELL_BURNING_HANDS:
    if (GET_LEVEL(ch) < 1)
      return false;
    if (GET_RACIAL_COOLDOWN(ch, 0) <= 0 && GET_RACIAL_MAGIC(ch, 0) == 0)
      GET_RACIAL_MAGIC(ch, 0) = 3;
    if (GET_RACIAL_MAGIC(ch, 0) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;

  case SPELL_HELLISH_REBUKE:
    if (GET_LEVEL(ch) < 3)
      return false;
    if (GET_RACIAL_COOLDOWN(ch, 1) <= 0 && GET_RACIAL_MAGIC(ch, 1) == 0)
      GET_RACIAL_MAGIC(ch, 1) = 3;
    if (GET_RACIAL_MAGIC(ch, 1) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;

  case SPELL_DARKNESS:
    if (GET_LEVEL(ch) < 5)
      return false;
    if (GET_RACIAL_COOLDOWN(ch, 2) <= 0 && GET_RACIAL_MAGIC(ch, 2) == 0)
      GET_RACIAL_MAGIC(ch, 2) = 3;
    if (GET_RACIAL_MAGIC(ch, 2) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;
  default:
    break;
  }
  return false;
}
sbyte isForestGnomeMagic(struct char_data *ch, int spellnum)
{
  switch (spellnum)
  {
  case SPELL_MINOR_ILLUSION:
    if (!HAS_FEAT(ch, FEAT_NATURAL_ILLUSIONIST))
      return false;
    if (GET_LEVEL(ch) < 1)
      return false;
    if (GET_RACIAL_COOLDOWN(ch, 0) <= 0 && GET_RACIAL_MAGIC(ch, 0) == 0)
      GET_RACIAL_MAGIC(ch, 0) = 3;
    if (GET_RACIAL_MAGIC(ch, 0) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;
  case SPELL_CHARM_ANIMAL:
    if (!HAS_FEAT(ch, FEAT_SPEAK_WITH_BEASTS))
      return false;
    if (GET_LEVEL(ch) < 3)
      return false;
    if (GET_RACIAL_COOLDOWN(ch, 1) <= 0 && GET_RACIAL_MAGIC(ch, 1) == 0)
      GET_RACIAL_MAGIC(ch, 1) = 3;
    if (GET_RACIAL_MAGIC(ch, 1) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;
  default:
    break;
  }
  return false;
}

sbyte isAasimarMagic(struct char_data *ch, int spellnum)
{
  switch (spellnum)
  {
  case SPELL_REGENERATION:
    if (!HAS_FEAT(ch, FEAT_AASIMAR_HEALING_HANDS))
      return false;
    if (GET_LEVEL(ch) < 1)
      return false;
    if (daily_uses_remaining(ch, FEAT_AASIMAR_HEALING_HANDS) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;
  case SPELL_DAYLIGHT:
    if (!HAS_FEAT(ch, FEAT_AASIMAR_LIGHT_BEARER))
      return false;
    if (GET_LEVEL(ch) < 3)
      return false;
    if (daily_uses_remaining(ch, FEAT_AASIMAR_LIGHT_BEARER) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;
  default:
    break;
  }
  return false;
}

sbyte isFaeMagic(struct char_data *ch, int spellnum)
{
  switch (spellnum)
  {
  // dancing lights, dispel magic, ghost sound, hideous laughter, lesser confusion, major image, telekinesis detect magic
  case SPELL_DISPEL_MAGIC:
  case SPELL_HIDEOUS_LAUGHTER:
  case SPELL_CONFUSION:
  case SPELL_MIRROR_IMAGE:
  case SPELL_TELEKINESIS:
  case SPELL_DETECT_MAGIC:
  case SPELL_GREATER_INVIS:
    if (!HAS_FEAT(ch, FEAT_FAE_MAGIC))
      return false;
    if (GET_LEVEL(ch) < 1)
      return false;
    if (GET_RACIAL_COOLDOWN(ch, 0) <= 0 && GET_RACIAL_MAGIC(ch, 0) == 0)
      GET_RACIAL_MAGIC(ch, 0) = 3;
    if (GET_RACIAL_MAGIC(ch, 0) <= 0)
    {
      send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n");
      return false;
    }
    return true;
  default:
    break;
  }
  return false;
}

sbyte isPrimordialMagic(struct char_data *ch __attribute__((unused)), int spellnum)
{
  switch (spellnum)
  {
    // case SPELL_CONTINUAL_FLAME:
    //   if (!HAS_FEAT(ch, FEAT_PRIMORDIAL_SPELLCASTING)) return false;
    //   if (GET_LEVEL(ch) < 1) return false;
    //               if (IS_NPC(ch)) return true;
    //               if (GET_PRIMORDIAL_COOLDOWN(ch, 0) <= 0 && GET_PRIMORDIAL_MAGIC(ch, 0) == 0) GET_PRIMORDIAL_MAGIC(ch, 0) = 3;
    //   if (GET_PRIMORDIAL_MAGIC(ch, 0) <= 0) { send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n"); return false; }
    //   return true;
    // case SPELL_FAERIE_FIRE:
    //   if (!HAS_FEAT(ch, FEAT_PRIMORDIAL_SPELLCASTING)) return false;
    //   if (GET_LEVEL(ch) < 3) return false;
    //               if (IS_NPC(ch)) return true;
    //               if (GET_PRIMORDIAL_COOLDOWN(ch, 1) <= 0 && GET_PRIMORDIAL_MAGIC(ch, 1) == 0) GET_PRIMORDIAL_MAGIC(ch, 1) = 3;
    //   if (GET_PRIMORDIAL_MAGIC(ch, 1) <= 0) { send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n"); return false; }
    //   return true;
    //             case SPELL_CONFUSION:
    //   if (!HAS_FEAT(ch, FEAT_PRIMORDIAL_SPELLCASTING)) return false;
    //   if (GET_LEVEL(ch) < 5) return false;
    //               if (IS_NPC(ch)) return true;
    //               if (GET_PRIMORDIAL_COOLDOWN(ch, 2) <= 0 && GET_PRIMORDIAL_MAGIC(ch, 2) == 0) GET_PRIMORDIAL_MAGIC(ch, 2) = 3;
    //   if (GET_PRIMORDIAL_MAGIC(ch, 2) <= 0) { send_to_char(ch, "That ability is on a cooldown now (type cooldowns)\r\n"); return false; }
    //   return true;
  default:
    break;
  }
  return false;
}

static bool eidolon_spell_is_at_will(struct char_data *ch, int spellnum)
{
  if (!ch || !IS_NPC(ch) || !MOB_FLAGGED(ch, MOB_EIDOLON))
    return false;

  if (HAS_EVOLUTION(ch, EVOLUTION_WEB) && spellnum == SPELL_WEB)
    return true;

  return isEidolonMagic(ch, spellnum);
}

void handle_npc_cast(struct char_data *ch, char *argument, int subcmd __attribute__((unused)))
{
  struct char_data *out_to = ch;
  struct char_data *victim = NULL;
  char *spell_arg = NULL;
  char *target_arg = NULL;
  int spellnum = 0;
  int casttype = CAST_SPELL;

  if (!IS_NPC(ch))
    return;

  if (IS_PET(ch) && IN_ROOM(ch) == IN_ROOM(ch->master))
    out_to = ch->master;

  if (MOB_FLAGGED(ch, MOB_EIDOLON))
  {
    if (HAS_EVOLUTION(ch, EVOLUTION_WEB) && spellnum == SPELL_WEB)
    {
      if (!is_action_available(ch, atSWIFT, true))
        return;
    }
  }

  if (!is_action_available(ch, atSTANDARD, true))
    return;

  spell_arg = strtok(argument, "'");

  if (spell_arg == NULL)
  {
    send_to_char(out_to, "Cast what where?\r\n");
    return;
  }

  spell_arg = strtok(NULL, "'");

  if (spell_arg == NULL)
  {
    send_to_char(out_to, "Spell names must be enclosed in the Powerful ' Symbols: '\r\n");
    return;
  }

  target_arg = strtok(NULL, "\0");

  spellnum = find_skill_num(spell_arg);

  if ((spellnum < 1) || (spellnum > MAX_SPELLS) || !*spell_arg)
  {
    send_to_char(out_to, "No spell exists by that name.\r\n");
    return;
  }

  if (!npc_can_cast(ch, spellnum))
  {
    send_to_char(out_to, "Your pet cannot cast that spell.\r\n");
    return;
  }

  if (eidolon_spell_is_at_will(ch, spellnum) || has_known_spell_slot(ch, spellnum))
    casttype = CAST_INNATE;

  /* Keep targetless spells on their native area/mass targeting path. */
  if (target_arg != NULL)
  {
    skip_spaces(&target_arg);
  }
  if (IS_SET(SINFO.targets, TAR_IGNORE | TAR_SELF_ONLY) || target_arg == NULL)
  {
    victim = ch;
  }
  else if (IS_SET(SINFO.targets, TAR_CHAR_ROOM))
  {
    victim = get_char_vis(ch, target_arg, NULL, FIND_CHAR_ROOM);
  }
  else if (IS_SET(SINFO.targets, TAR_CHAR_WORLD))
  {
    victim = get_char_vis(ch, target_arg, NULL, FIND_CHAR_WORLD);
  }
  else
  {
    send_to_char(out_to, "That is not an eligible NPC-castable spell.\r\n");
    return;
  }

  if (victim == NULL)
  {
    send_to_char(out_to, "You can't seem to find the target of your spell.\r\n");
    return;
  }

  if (!IS_SET(SINFO.targets, TAR_IGNORE | TAR_SELF_ONLY) && SINFO.violent == TRUE &&
      !aoeOK(ch, victim, spellnum))
  {
    send_to_char(out_to, "That spell cannot be cast on a friendly target.\r\n");
    return;
  }

  if (!IS_SET(SINFO.targets, TAR_IGNORE | TAR_SELF_ONLY) && IS_SET(SINFO.targets, TAR_NOT_SELF))
  {
    if (ch == victim)
    {
      send_to_char(out_to, "Your pet cannot cast that spell on themselves.\r\n");
      return;
    }
  }

  /* Commit costs before spell callbacks can issue another order or extract us. */
  if (MOB_FLAGGED(ch, MOB_EIDOLON) && HAS_EVOLUTION(ch, EVOLUTION_WEB) && spellnum == SPELL_WEB)
    USE_SWIFT_ACTION(ch);
  else
    USE_STANDARD_ACTION(ch);
  if (!eidolon_spell_is_at_will(ch, spellnum))
    consume_known_spell_slot(ch, spellnum);
  call_magic(ch, victim, 0, spellnum, 0, GET_LEVEL(ch), casttype);
}

bool npc_can_cast(struct char_data *ch, int spellnum)
{
  if (!ch || !IS_NPC(ch))
    return false;

  if (spellnum > PSIONIC_POWER_START && spellnum < PSIONIC_POWER_END)
  {
    if (IS_PSIONIC(ch) && ch->char_specials.not_commanded_to_cast)
      return true;
  }

  if (eidolon_spell_is_at_will(ch, spellnum))
    return true;

  return has_known_spell_slot(ch, spellnum);
}

/* must be at end of file */
#undef SINFO
/**************************/
