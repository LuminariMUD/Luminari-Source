/* ***********************************************************************
 *    File:   quest.c                                Part of LuminariMUD  *
 * Version:   2.1 (December 2005) Written for CircleMud CWG / Suntzu      *
 * Purpose:   To provide special quest-related code.                      *
 * Copyright: Kenneth Ray                                                 *
 * Original Version Details:                                              *
 * Morgaelin - quest.c                                                    *
 * Copyright (C) 1997 MS                                                  *
 *********************************************************************** */
#define __QUEST_C__

#include "conf.h"
#include "core/sysdep.h"
#include "core/structs.h"
#include "core/utils.h"
#include "spec/spec_dispatch.h"
#include "core/interpreter.h"
#include "core/handler.h"
#include "core/db.h"
#include "core/comm.h"
#include "core/screen.h"
#include "quest.h"
#include "events/domain_event_types.h"
#include "events/domain_event_world.h"
#include "act/act.h" /* for do_tell */
#include "character/class.h"
#include "character/race.h"
#include "core/mudlim.h"
#include "character/rewards.h"
#include "events/mud_event.h"
#include "missions.h"
#include "obj/house.h"
#include "database/mysql.h"
#include "database/db_init.h"
#include "dgscript/dg_scripts.h" /* for load_mtrigger() */
#include "core/modify.h"
#include "spec/spec_effective_binding.h"
#include "spec/spec_registry.h"
#include "core/constants.h"
#include "magic/spells.h"

/*-------------------------------------------------------------------*/
/* External data */

extern struct house_control_rec house_control[MAX_HOUSES]; /* house.c */
/*-------------------------------------------------------------------*/

/*------------------------------------------------------------------------*/
/* external function protos */

house_rnum find_house(room_vnum vnum); /* house.c */
/*-------------------------------------------------------------------*/

/*--------------------------------------------------------------------------
 * Exported global variables
 *--------------------------------------------------------------------------*/

const char *quest_types[NUM_AQ_TYPES + 1] = {"Acquire Object", /* 0 */
                                             "Find Room",
                                             "Find Mob",
                                             "Kill Mob",
                                             "Save Mob",
                                             "Return Object", /* 5 */
                                             "Clear Room",
                                             "Complete a Supplyorder",
                                             "Craft Item",
                                             "ReSize Item",
                                             "Divide Item", /* 10 */
                                             "Mine Crafting Mat",
                                             "Hunt for Crafting Mat",
                                             "Knit Crafting Mat",
                                             "Forest for Crafting Mat",
                                             "Disenchant Item", /* 15 */
                                             "Augment Item",
                                             "Convert Item",
                                             "ReString Item",
                                             "Complete a Mission",
                                             "Find a Player House",           /* 20 */
                                             "Get to Wilderness Coordinates", /* 21 */
                                             "Give Gold",                     /* 22 */
                                             "Kill Multi Mob (comma-separated vnums)",
                                             "Dialogue Quest",
                                             "Resolve Mob Nonlethally",
                                             "Succeed at Ability",
                                             "Witness Phenomenon",
                                             "\n"};

const char *aq_flags[] = {"REPEATABLE", "REPLACE-OBJ-REWARD", "\n"};

/*--------------------------------------------------------------------------
 * Local (file scope) global variables
 *--------------------------------------------------------------------------*/

static int cmd_tell;

static const char *const quest_cmd[] = {
    [SCMD_QUEST_LIST] = "list",         [SCMD_QUEST_HISTORY] = "history",
    [SCMD_QUEST_JOIN] = "join",         [SCMD_QUEST_LEAVE] = "leave",
    [SCMD_QUEST_PROGRESS] = "progress", [SCMD_QUEST_STATUS] = "status",
    [SCMD_QUEST_ASSIGN] = "assign",     "\n"};

static const char *quest_mort_usage =
    "Usage: quest  list | history <optional nn> | progress <optional nn> | join <nn> | leave <nn>";

static const char *quest_imm_usage =
    "Usage: quest  list | history <optional nn> | progress <optional nn> | join <nn> | leave <nn> "
    "| status <vnum> | assign <target> <vnum>";

/*--------------------------------------------------------------------------*/
/* Utility Functions                                                        */
/*--------------------------------------------------------------------------*/

/* given a quest virtual number, return its real-number */
qst_rnum real_quest(qst_vnum vnum)
{
  qst_rnum rnum;

  for (rnum = 0; rnum < total_quests; rnum++)
    if (QST_NUM(rnum) == vnum)
      return (rnum);
  return (NOTHING);
}

/* check if given player with given quest virtual-number, has completed it */
int is_complete(struct char_data *ch, qst_vnum vnum)
{
  int i;

  for (i = 0; i < GET_NUM_QUESTS(ch); i++)
    if (ch->player_specials->saved.completed_quests[i] == vnum)
      return TRUE;
  return FALSE;
}

/* Check if a quest has been accepted but not completed */
static int is_accepted_not_complete(struct char_data *ch, qst_vnum vnum)
{
  int i;

  /* Check if quest is in active quests (accepted) */
  for (i = 0; i < MAX_CURRENT_QUESTS; i++)
    if (GET_QUEST(ch, i) >= 0 && (qst_vnum)GET_QUEST(ch, i) == vnum)
      return TRUE;
  return FALSE;
}

/* Check if a mob is a quest target for any of the character's active quests */
int is_quest_target_mob(struct char_data *ch, struct char_data *mob)
{
  int index;
  qst_rnum rnum;

  if (!ch || !mob || !IS_NPC(mob))
    return FALSE;

  for (index = 0; index < MAX_CURRENT_QUESTS; index++)
  {
    if (GET_QUEST(ch, index) == (int)NOTHING)
      continue;

    rnum = real_quest(GET_QUEST(ch, index));
    if (rnum == NOTHING)
      continue;

    /* Check if this quest involves this mob */
    if ((QST_TYPE(rnum) == AQ_MOB_FIND || QST_TYPE(rnum) == AQ_MOB_KILL ||
         QST_TYPE(rnum) == AQ_MOB_SAVE || QST_TYPE(rnum) == AQ_DIALOGUE ||
         QST_TYPE(rnum) == AQ_MOB_RESOLVE) &&
        QST_TARGET(rnum) >= 0 && (mob_vnum)QST_TARGET(rnum) == GET_MOB_VNUM(mob))
      return TRUE;

    /* Check for AQ_MOB_MULTI_KILL quests with comma-separated mob vnum list */
    if (QST_TYPE(rnum) == AQ_MOB_MULTI_KILL && QST_KLIST(rnum) && *QST_KLIST(rnum))
    {
      char kill_list_copy[MAX_STRING_LENGTH];
      char *mob_vnum_str;
      mob_vnum mob_vnum_id;

      strncpy(kill_list_copy, QST_KLIST(rnum), sizeof(kill_list_copy) - 1);
      kill_list_copy[sizeof(kill_list_copy) - 1] = '\0';

      mob_vnum_str = strtok(kill_list_copy, ",");
      while (mob_vnum_str)
      {
        mob_vnum_id = parse_int(mob_vnum_str);
        if (mob_vnum_id == GET_MOB_VNUM(mob))
          return TRUE;
        mob_vnum_str = strtok(NULL, ",");
      }
    }
  }

  return FALSE;
}

/* Check if an object is a quest target for any of the character's active quests */
int is_quest_target_obj(struct char_data *ch, struct obj_data *obj)
{
  int index;
  qst_rnum rnum;

  if (!ch || !obj)
    return FALSE;

  for (index = 0; index < MAX_CURRENT_QUESTS; index++)
  {
    if (GET_QUEST(ch, index) == (int)NOTHING)
      continue;

    rnum = real_quest(GET_QUEST(ch, index));
    if (rnum == NOTHING)
      continue;

    /* Check if this quest involves this object */
    if ((QST_TYPE(rnum) == AQ_OBJ_FIND || QST_TYPE(rnum) == AQ_OBJ_RETURN) &&
        QST_TARGET(rnum) >= 0 && (obj_vnum)QST_TARGET(rnum) == GET_OBJ_VNUM(obj))
      return TRUE;
  }

  return FALSE;
}

/* given ch, quest-master, quest-number, return quest virtual-number */
qst_vnum find_quest_by_qmnum(struct char_data *ch __attribute__((unused)), mob_vnum qm, int num)
{
  qst_rnum rnum;
  int found = 0;

  for (rnum = 0; rnum < total_quests; rnum++)
  {
    if (qm == QST_MASTER(rnum))
      if (++found == num)
        return (QST_NUM(rnum));
  }
  return NOTHING;
}

/*--------------------------------------------------------------------------*/
/* Quest Loading and Unloading Functions                                    */
/*--------------------------------------------------------------------------*/

/* completely wipe/free the aquest table */
void destroy_quests(void)
{
  qst_rnum rnum = 0;

  if (!aquest_table)
    return;

  for (rnum = 0; rnum < total_quests; rnum++)
  {
    free_quest_strings(&aquest_table[rnum]);
  }
  free(aquest_table);
  aquest_table = NULL;
  total_quests = 0;

  return;
}

/* count how many quests between two vnums */
int count_quests(qst_vnum low, qst_vnum high)
{
  int j;
  qst_rnum i;

  if (!aquest_table)
    return 0;

  for (i = j = 0; i < total_quests; i++)
    if (QST_NUM(i) >= low && QST_NUM(i) <= high)
      j++;

  return j;
}

/* Read a quest from a file and load it into memory. Called by discrete_load()
 * in db.c; the file is terminated by a '$'. */
void parse_quest(FILE *quest_f, int nr)
{
  static char line[READ_SIZE] = {'\0'};
  static int i = 0, j;
  int retval = 0, t[7];
  char f1[128], buf2[MAX_STRING_LENGTH] = {'\0'};

  /* init some vars */
  aquest_table[i].qm = NOBODY;
  aquest_table[i].name = NULL;
  aquest_table[i].desc = NULL;
  aquest_table[i].info = NULL;
  aquest_table[i].done = NULL;
  aquest_table[i].quit = NULL;
  aquest_table[i].kill_list = NULL;
  aquest_table[i].flags = 0;
  aquest_table[i].type = -1;
  aquest_table[i].target = -1;
  aquest_table[i].prereq = NOTHING;
  for (j = 0; j < 7; j++)
    aquest_table[i].value[j] = 0;
  aquest_table[i].prev_quest = NOTHING;
  aquest_table[i].next_quest = NOTHING;
  aquest_table[i].func = NULL;

  aquest_table[i].gold_reward = 0;
  aquest_table[i].exp_reward = 0;
  aquest_table[i].obj_reward = NOTHING;
  aquest_table[i].race_reward = RACE_UNDEFINED;
  aquest_table[i].follower_reward = NOBODY;

  aquest_table[i].coord_x = -1;
  aquest_table[i].coord_y = -1;

  aquest_table[i].diplomacy_dc = -1;
  aquest_table[i].intimidate_dc = -1;
  aquest_table[i].bluff_dc = -1;
  aquest_table[i].dialogue_alternative_quest = NOTHING;
  /* end init */

  /* START -- begin to parse the data
       fread_string() will accept a blurb of text until terminator of ~ */
  aquest_table[i].vnum = nr; /* quest vnum, not read from file here, rather brought into function */

  /* from discrete_load() the pointer should be at the beginning of the line after the quest vnum in the file*/
  aquest_table[i].name = fread_string(quest_f, buf2); /* quest short name */
  aquest_table[i].desc = fread_string(quest_f, buf2); /* quest description */
  aquest_table[i].info = fread_string(quest_f, buf2); /* quest accept message (info) */
  aquest_table[i].done = fread_string(quest_f, buf2); /* quest completed message (done) */
  aquest_table[i].quit = fread_string(quest_f, buf2); /* quest abandoned message (quit) */

  /**** */
  /* now reading in LINES not tilde-terminated strings*/
  /***** */

  /* Parse the value line. */
  if (!get_line(quest_f, line) ||
      (retval = strict_sscanf(line, " %d %d %127s %d %d %d %d", t, t + 1, f1, t + 2, t + 3, t + 4,
                              t + 5)) != 7)
  {
    log("Format error in numeric line 1 (expected 7, got %d), %s\n", retval, line);
    exit(1);
  }

  /* now assign the values to the quest table */
  aquest_table[i].type = t[0];
  aquest_table[i].qm = (real_mobile(t[1]) == NOBODY) ? NOBODY : (mob_vnum)t[1];
  aquest_table[i].flags = asciiflag_conv(f1);
  aquest_table[i].target = (t[2] == -1) ? (int)NOTHING : t[2];
  aquest_table[i].prev_quest = (t[3] == -1) ? NOTHING : (qst_vnum)t[3];
  aquest_table[i].next_quest = (t[4] == -1) ? NOTHING : (qst_vnum)t[4];
  aquest_table[i].prereq = (t[5] == -1) ? NOTHING : (obj_vnum)t[5];

  /* parse the next line of values */
  if (!get_line(quest_f, line) || (retval = strict_sscanf(line, " %d %d %d %d %d %d %d", t, t + 1,
                                                          t + 2, t + 3, t + 4, t + 5, t + 6)) != 7)
  {
    log("Format error in numeric line 2 (expected 7, got %d), %s\n", retval, line);
    exit(1); /* harsh but defensive -> game won't start */
  }

  /* assign the values to the quest table */
  for (j = 0; j < 7; j++)
    aquest_table[i].value[j] = t[j];

  /* parse the next line of values
       re-wrote this to handle the old 3 values or new 7 values -zusuk */
  if (!get_line(quest_f, line) ||
      ((retval = strict_sscanf(line, " %d %d %d %d %d %d %d", t, t + 1, t + 2, t + 3, t + 4, t + 5,
                               t + 6)) != 3 &&
       retval != 7))
  {
    log("Format error in numeric line 3 (expected 3 or 7, got %d), %s\n", retval, line);
    exit(1); /* harsh but defensive -> game won't start */
  }

  /* assign for 3 values */
  aquest_table[i].gold_reward = t[0];
  aquest_table[i].exp_reward = t[1];
  aquest_table[i].obj_reward = (t[2] == -1) ? NOTHING : (obj_vnum)t[2];

  /* if 7 values, finish the last 4 assigns */
  if (retval == 7)
  {
    aquest_table[i].race_reward = t[3];

    aquest_table[i].coord_x = t[4];
    aquest_table[i].coord_y = t[5];

    aquest_table[i].follower_reward = t[6];
  }

  /* IMPORTANT - */
  /* finish 'er up!  last 1 or 2 lines of this quest entry; new fields could be added here*/
  for (;;)
  {
    /* skip blank lines, comments (lines that start with *) -- fails on EoF or error */
    if (!get_line(quest_f, line))
    {
      log("Format error in %s\n", line);
      exit(1); /* harsh but defensive -> game won't start */
    }

    switch (*line)
    {
      /* Diplomacy and Dialogue Quest System */
    case 'D':
      if (!get_line(quest_f, line))
      {
        /* skip blank lines, comments (lines that start with *) -- fails on EoF or error */
        log("SYSERR: Format error in 'D' field, %s\n"
            "...expecting numeric constant but file ended!",
            buf2);
        exit(1); /* harsh but defensive -> game won't start */
      }

      if (strict_sscanf(line, "%d %d %d %d", t, t + 1, t + 2, t + 3) != 4)
      {
        log("SYSERR: Format error in 'D' field, %s\n"
            "...expecting 4 numeric arguments\n"
            "...offending line: '%s'",
            buf2, line);
        exit(1);
      }

      /* assign the values to the quest table */
      aquest_table[i].diplomacy_dc = t[0];
      aquest_table[i].intimidate_dc = t[1];
      aquest_table[i].bluff_dc = t[2];
      aquest_table[i].dialogue_alternative_quest = t[3];

      break;

    case 'S':
      total_quests = ++i;
      return;
    default:
      break;
    }
  }
}
/* end parse_quest */

/* assign the quests to their questmasters */
void assign_the_quests(void)
{
  const struct spec_definition *definition;
  const char *secondary_name;
  struct spec_effective_contribution_input contribution;
  spec_legacy_handler secondary_handler;
  char effective_error[256];
  char source_location[64];
  qst_rnum rnum;
  mob_rnum mrnum;

  cmd_tell = find_command("tell");

  for (rnum = 0; rnum < total_quests; rnum++)
  {
    if (QST_MASTER(rnum) == NOBODY || QST_MASTER(rnum) <= 0)
    {
      log("QUEST ERROR: Quest #%" PRI_IDX " '%s' has no questmaster mob assigned.", QST_NUM(rnum),
          QST_NAME(rnum) ? QST_NAME(rnum) : "UNNAMED");
      log("QUEST FIX: Use 'qedit %" PRI_IDX
          "' and set a questmaster mob vnum (the NPC who gives this "
          "quest).",
          QST_NUM(rnum));
      log("QUEST FIX: Common questmaster vnums: Check 'vnum mob questmaster' or create a new NPC.");
      if (QST_MINLEVEL(rnum) > 0 || QST_MAXLEVEL(rnum) > 0)
      {
        log("QUEST NOTE: This quest is for levels %d-%d but won't work without a questmaster.",
            QST_MINLEVEL(rnum), QST_MAXLEVEL(rnum));
      }
      continue;
    }
    if ((mrnum = real_mobile(QST_MASTER(rnum))) == NOBODY)
    {
      log("QUEST ERROR: Quest #%" PRI_IDX " '%s' has questmaster mob vnum #%" PRI_IDX
          " which doesn't exist.",
          QST_NUM(rnum), QST_NAME(rnum) ? QST_NAME(rnum) : "UNNAMED", QST_MASTER(rnum));
      log("QUEST FIX: Either create mob #%" PRI_IDX " using 'medit %" PRI_IDX
          "', OR change the questmaster in 'qedit "
          "%" PRI_IDX "'.",
          QST_MASTER(rnum), QST_MASTER(rnum), QST_NUM(rnum));
      log("QUEST FIX: Use 'vnum mob questmaster' to find existing questmaster mobs.");
      continue;
    }
    if (mrnum <= 0)
    {
      log("QUEST ERROR: Quest #%" PRI_IDX " '%s' has an invalid questmaster mob (negative rnum).",
          QST_NUM(rnum), QST_NAME(rnum) ? QST_NAME(rnum) : "UNNAMED");
      log("QUEST FIX: This is a data corruption issue. Use 'qedit %" PRI_IDX
          "' to reassign the questmaster.",
          QST_NUM(rnum));
      continue;
    }
    if (mob_index[(mrnum)].func && mob_index[(mrnum)].func != questmaster)
      QST_FUNC(rnum) = mob_index[(mrnum)].func;
    mob_index[(mrnum)].func = questmaster;
    secondary_handler = QST_FUNC(rnum);
    secondary_name = spec_effective_binding_handler_name(mob_index[(mrnum)].effective_binding,
                                                         secondary_handler);
    if (secondary_handler != NULL && secondary_name == NULL)
    {
      definition = spec_registry_find_by_handler(secondary_handler);
      secondary_name = definition != NULL ? definition->canonical_name : "unregistered-callback";
    }
    snprintf(source_location, sizeof(source_location), "quest #%" PRI_IDX, QST_NUM(rnum));
    contribution.source = SPEC_BINDING_SOURCE_QUEST;
    contribution.requested_name = "questmaster";
    contribution.handler_name = "Questmaster";
    contribution.source_location = source_location;
    contribution.handler = questmaster;
    contribution.wrapper = true;
    contribution.secondary_handler = secondary_handler;
    contribution.secondary_name = secondary_name;
    if (!spec_effective_binding_contribute(&mob_index[(mrnum)].effective_binding, SPEC_OWNER_MOBILE,
                                           (unsigned int)mob_index[(mrnum)].vnum, &contribution,
                                           effective_error, sizeof(effective_error)))
      log("SYSERR: Unable to record questmaster effective binding: %s", effective_error);
  }
}

/*--------------------------------------------------------------------------*/
/* Quest Completion Functions                                               */
/*--------------------------------------------------------------------------*/

/* assign a quest to given ch */
void set_quest(struct char_data *ch, qst_rnum rnum, int index)
{
  GET_QUEST(ch, index) = QST_NUM(rnum);
  GET_QUEST_TIME(ch, index) = QST_TIME(rnum);
  GET_QUEST_COUNTER(ch, index) = QST_QUANTITY(rnum);
  // SET_BIT_AR(PRF_FLAGS(ch), PRF_QUEST);
  return;
}

/* clear a ch of his [index] quest */
void clear_quest(struct char_data *ch, int index)
{
  GET_QUEST(ch, index) = NOTHING;
  GET_QUEST_TIME(ch, index) = -1;
  GET_QUEST_COUNTER(ch, index) = 0;
  // REMOVE_BIT_AR(PRF_FLAGS(ch), PRF_QUEST);
  return;
}

/* add a completed quest to the saved quest list of the ch (history) */
void add_completed_quest(struct char_data *ch, qst_vnum vnum)
{
  qst_vnum *temp;
  int i, num_quests;

  num_quests = GET_NUM_QUESTS(ch);
  if (num_quests < 0)
    num_quests = 0;
  CREATE(temp, qst_vnum, num_quests + 1);
  for (i = 0; i < num_quests; i++)
    temp[i] = ch->player_specials->saved.completed_quests[i];

  temp[num_quests] = vnum;
  GET_NUM_QUESTS(ch) = num_quests + 1;

  if (ch->player_specials->saved.completed_quests)
    free(ch->player_specials->saved.completed_quests);
  ch->player_specials->saved.completed_quests = temp;
}

/* */
void remove_completed_quest(struct char_data *ch, qst_vnum vnum)
{
  qst_vnum *temp;
  int i, j = 0;

  CREATE(temp, qst_vnum, GET_NUM_QUESTS(ch));
  for (i = 0; i < GET_NUM_QUESTS(ch); i++)
    if (ch->player_specials->saved.completed_quests[i] != vnum)
      temp[j++] = ch->player_specials->saved.completed_quests[i];

  GET_NUM_QUESTS(ch)--;

  if (ch->player_specials->saved.completed_quests)
    free(ch->player_specials->saved.completed_quests);
  ch->player_specials->saved.completed_quests = temp;
}

/* called when a quest is completed! */
/* Race rewards reset the owner before the newly admitted follower's load trigger. */
static void respec_quest_owner(struct char_data *ch, int class_num,
                               struct domain_entity_handle pet_handle)
{
  struct char_data *pet = domain_event_world_resolve_character(pet_handle);
  struct follow_type *reserved = NULL;

  /* The race-reward preflight requires no existing followers. Keep only this reward. */
  if (pet != NULL && pet->master == ch && ch->followers != NULL && ch->followers->follower == pet &&
      ch->followers->next == NULL)
  {
    reserved = ch->followers;
    ch->followers = NULL;
    pet->master = NULL;
  }
  respec_engine(ch, class_num, NULL, TRUE);
  if (reserved == NULL)
    return;
  pet = domain_event_world_resolve_character(pet_handle);
  if (pet != NULL && !MOB_FLAGGED(pet, MOB_NOTDEADYET) && pet->master == NULL)
  {
    reserved->next = ch->followers;
    ch->followers = reserved;
    pet->master = ch;
  }
  else
    free(reserved);
}

/* Descend forms: a standard quest race reward turns a character with levels in one of the
 * form's classes into the form, respecced to the form's class.  Lich and Vampire keep their own
 * cases below. */
struct descend_form_conversion
{
  int race;
  int classes[3]; /* CLASS_UNDEFINED ends a shorter list */
  int respec_class;
  const char *name; /* announced in capitals */
};

static const struct descend_form_conversion descend_form_conversions[] = {
    {RACE_DEATH_KNIGHT,
     {CLASS_BLACKGUARD, CLASS_WARRIOR, CLASS_UNDEFINED},
     CLASS_BLACKGUARD,
     "DEATH KNIGHT"},
    {RACE_WIGHT, {CLASS_WARRIOR, CLASS_UNDEFINED, CLASS_UNDEFINED}, CLASS_WARRIOR, "WIGHT"},
    {RACE_REVENANT, {CLASS_WARRIOR, CLASS_ROGUE, CLASS_UNDEFINED}, CLASS_WARRIOR, "REVENANT"},
    {RACE_SHADOW_BEAST,
     {CLASS_ROGUE, CLASS_ASSASSIN, CLASS_UNDEFINED},
     CLASS_ROGUE,
     "SHADOW BEAST"},
    {RACE_PHANTOM, {CLASS_WIZARD, CLASS_SUMMONER, CLASS_PSIONICIST}, CLASS_WIZARD, "PHANTOM"},
};

static const struct descend_form_conversion *find_descend_form_conversion(int race)
{
  size_t i;

  for (i = 0; i < sizeof(descend_form_conversions) / sizeof(descend_form_conversions[0]); i++)
    if (descend_form_conversions[i].race == race)
      return &descend_form_conversions[i];
  return NULL;
}

/* Refuse a form conversion, with the reason, unless the character has one of its classes. */
static bool descend_form_preflight(struct char_data *ch, const struct descend_form_conversion *form)
{
  size_t i;

  for (i = 0; i < sizeof(form->classes) / sizeof(form->classes[0]); i++)
    if (form->classes[i] != CLASS_UNDEFINED && CLASS_LEVEL(ch, form->classes[i]) > 0)
      return TRUE;

  send_to_char(ch, "Only a character with levels in");
  for (i = 0; i < sizeof(form->classes) / sizeof(form->classes[0]); i++)
    if (form->classes[i] != CLASS_UNDEFINED)
      send_to_char(ch, "%s %s", i == 0 ? "" : " or", class_list[form->classes[i]].name);
  send_to_char(ch, " can become a %s.\r\n", race_list[form->race].type);
  return FALSE;
}

static void convert_to_descend_form(struct char_data *ch,
                                    const struct descend_form_conversion *form,
                                    struct domain_entity_handle pet_handle)
{
  struct descriptor_data *pt = NULL;

  GET_REAL_RACE(ch) = form->race;
  respec_quest_owner(ch, form->respec_class, pet_handle);
  award_set_points(ch, AWARD_EXPERIENCE, 0);
  GET_ALIGNMENT(ch) = -1000;

  for (pt = descriptor_list; pt; pt = pt->next)
    if (IS_PLAYING(pt) && pt->character && pt->character != ch)
      send_to_char(pt->character,
                   "\tL%s's \tWlifeforce\tL is torn away, and %s rises again as a "
                   "\tY%s\tn\r\n",
                   GET_NAME(ch), GET_NAME(ch), form->name);
  send_to_char(ch, "\tLYour \tWlifeforce\tL is torn away, and you rise again in undeath.\tn\r\n");
  send_to_char(ch, "You are now a \tL%s!\tn\r\n", form->name);
  log("Quest Log : %s has changed into a %s!", GET_NAME(ch), form->name);
}

static bool finish_quest(struct char_data *ch, qst_rnum rnum, int index,
                         struct char_data *assigned_by);

void complete_quest(struct char_data *ch, int index)
{
  qst_rnum rnum = -1;
  qst_vnum vnum = GET_QUEST(ch, index);

  /* dummy check */
  if (GET_QUEST(ch, index) == (int)NOTHING)
  {
    log("UH OH: complete_quest() called without a quest VNUM!");
    return;
  }

  rnum = real_quest(vnum);

  /* we should NOT be getting this */
  if (GET_QUEST_COUNTER(ch, index) > 0 && rnum != NOWHERE && rnum != NOTHING)
  {
    send_to_char(ch,
                 "You still have to achieve \tm%d\tn out of \tM%d\tn goals for the quest.\r\n\r\n",
                 --GET_QUEST_COUNTER(ch, index), QST_QUANTITY(rnum));
    save_char(ch, 0);
    log("UH OH: complete_quest() quest-counter is greater than zero!");
    return;
  }

  if (rnum == NOTHING)
  {
    send_to_char(ch, "Please 'bug submit': complete_quest() RNum is NOTHING\r\n");
    log("UH OH: complete_quest() rnum is NOTHING!");
    return;
  }

  finish_quest(ch, rnum, index, NULL);
}

/* Staff can waive the objective, but reward admission still runs before any slot changes. */
static bool finish_quest(struct char_data *ch, qst_rnum rnum, int index,
                         struct char_data *assigned_by)
{
  qst_vnum vnum = QST_NUM(rnum);
  struct obj_data *new_obj = NULL;
  int i, happy_qp = 0, happy_gold = 0, awarded = 0;
  struct descriptor_data *pt = NULL;
  struct char_data *mob = NULL;
  struct domain_entity_handle pet_handle = {0};
  const struct descend_form_conversion *form = NULL;
  bool race_converted = FALSE;

  /* does this race reward convert you into another race?  we have some important requirements! */
  if (QST_RACE(rnum) < NUM_EXTENDED_RACES && QST_RACE(rnum) > RACE_UNDEFINED)
  {
    if (GET_LEVEL(ch) < 30)
    {
      send_to_char(ch, "You must be level 30 to change races.\r\n");
      return false;
    }

    /* these parameters break the game */
    if (GROUP(ch) || ch->master || ch->followers)
    {
      send_to_char(ch, "You cannot be part of a group, be following someone, or have followers of "
                       "your own to change races.\r\n"
                       "You can dismiss npc followers with the 'dismiss' command.  You can leave "
                       "your group with 'group leave.'\r\n");
      return false;
    }

    /* Transformation is one-way: no Lich, Vampire, or descend form takes another race reward. */
    if (race_is_transformation_only(GET_REAL_RACE(ch)))
    {
      send_to_char(ch, "You have already been transformed, and cannot be transformed again.\r\n");
      return false;
    }

    form = find_descend_form_conversion(QST_RACE(rnum));
    if (form != NULL && !descend_form_preflight(ch, form))
      return false;
  }

  /* Admit and place the follower before committing any quest rewards. */
  if (QST_FOLLOWER(rnum) != (int)NOBODY)
  {
    if (!VALID_ROOM_RNUM(IN_ROOM(ch)) || AFF_FLAGGED(ch, AFF_CHARM) ||
        !can_add_follower(ch, QST_FOLLOWER(rnum)))
    {
      send_to_char(ch, "Your quest reward must wait until its follower can join you.\r\n");
      return false;
    }
    if (!(mob = read_mobile_reason(QST_FOLLOWER(rnum), VIRTUAL, PERF_ENTITY_QUEST)))
    {
      send_to_char(ch, "Report to staff:  quest follower invalid.\r\n");
      return false;
    }
    IS_CARRYING_W(mob) = 0;
    IS_CARRYING_N(mob) = 0;
    if (!place_pet_follower(ch, mob))
    {
      send_to_char(ch, "Your quest reward must wait until its follower can join you.\r\n");
      return false;
    }
    pet_handle = domain_event_character_handle(mob);
  }

  /* Quest complete! */

  /* any quest point reward for this quest?  Each message reports what was applied. */
  if (IS_HAPPYHOUR && IS_HAPPYQP)
  {
    happy_qp = (int)(QST_POINTS(rnum) * (((double)(100 + HAPPY_QP)) / (double)100));
    happy_qp = MAX(happy_qp, 0);
    awarded = award_quest_points(ch, happy_qp);
  }
  else
  { /* no happy hour bonus :( */
    awarded = award_quest_points(ch, QST_POINTS(rnum));
  }
  send_to_char(ch, "%s\r\nYou have been awarded %d \tCquest points\tn for your service.\r\n\r\n",
               QST_DONE(rnum), awarded);

  /* any gold reward in this quest? */
  if (QST_GOLD(rnum))
  {
    if ((IS_HAPPYHOUR) && (IS_HAPPYGOLD))
    {
      happy_gold = (int)(QST_GOLD(rnum) * (((double)(100 + HAPPY_GOLD)) / (double)100));
      happy_gold = MAX(happy_gold, 0);
      awarded = award_gold(ch, happy_gold);
    }
    else
    {
      awarded = award_gold(ch, QST_GOLD(rnum));
    }
    send_to_char(ch, "You have been awarded %d \tYgold coins\tn for your service.\r\n\r\n",
                 awarded);
  }

  /* any xp points reward in this quest?  award_experience() adds any happy-hour bonus. */
  if (QST_EXP(rnum))
  {
    awarded = award_experience(ch, QST_EXP(rnum), AWARD_EXP_MODE_QUEST);
    send_to_char(ch, "You have been awarded %d \tBexperience\tn points for your service.\r\n\r\n",
                 awarded);
  }

  /* any object reward from this quest? */
  if (QST_OBJ(rnum) && QST_OBJ(rnum) != NOTHING)
  {
    if (real_object(QST_OBJ(rnum)) != NOTHING)
    {
      if ((new_obj = read_object_reason((QST_OBJ(rnum)), VIRTUAL, PERF_ENTITY_QUEST)) != NULL)
      {
        obj_to_char(new_obj, ch);
        send_to_char(ch, "You have been presented with %s%s for your service.\r\n\r\n",
                     GET_OBJ_SHORT(new_obj), CCNRM(ch, C_NRM));
      }
    }
  }

  /* does this race reward convert you into another race? */
  if (QST_RACE(rnum) < NUM_EXTENDED_RACES && QST_RACE(rnum) > RACE_UNDEFINED)
  {
    switch (QST_RACE(rnum))
    {
    case RACE_VAMPIRE:

      GET_REAL_RACE(ch) = RACE_VAMPIRE;
      /* Zhentil Keep - hometwon system not implemented yet */
      // GET_HOMETOWN(ch) = 3;

      respec_quest_owner(ch, CLASS_WARRIOR, pet_handle);
      award_set_points(ch, AWARD_EXPERIENCE, 0);
      GET_ALIGNMENT(ch) = -1000;

      /* Messages */
      for (pt = descriptor_list; pt; pt = pt->next)
      {
        if (IS_PLAYING(pt) && pt->character && pt->character != ch)
        {
          send_to_char(pt->character,
                       "\tL%s's \tWlifeforce\tL is ripped apart, who realizes\tn\r\n"
                       "\tLthat death has arrived. %s's \tLbody is now merely a "
                       "vessel for power.  %s \tLhas become a \tYVAMPIRE\tn\r\n",
                       GET_NAME(ch), GET_NAME(ch), GET_NAME(ch));
        }
      }

      send_to_char(ch, "\tLYour \tWlifeforce\tL is ripped apart of you,"
                       " and you realize\tn\r\n"
                       "\tLthat you are dieing. Your body is now merely a "
                       "vessel for your power.\tn\r\n");

      send_to_char(ch, "You are now a \tLVAMPIRE!\tn\r\n");
      log("Quest Log : %s has changed into to a VAMPIRE!", GET_NAME(ch));
      race_converted = TRUE;

      break;

    case RACE_LICH:

      GET_REAL_RACE(ch) = RACE_LICH;
      /* Zhentil Keep - hometwon system not implemented yet */
      // GET_HOMETOWN(ch) = 3;

      respec_quest_owner(ch, CLASS_WIZARD, pet_handle);
      award_set_points(ch, AWARD_EXPERIENCE, 0);
      GET_ALIGNMENT(ch) = -1000;

      /* Messages */
      for (pt = descriptor_list; pt; pt = pt->next)
      {
        if (IS_PLAYING(pt) && pt->character && pt->character != ch)
        {
          send_to_char(pt->character,
                       "\tL%s's \tWlifeforce\tL is ripped apart, who realizes\tn\r\n"
                       "\tLthat death has arrived. %s's \tLbody is now merely a "
                       "vessel for power.  %s \tLhas become a \tYLICH\tn\r\n",
                       GET_NAME(ch), GET_NAME(ch), GET_NAME(ch));
        }
      }

      send_to_char(ch, "\tLYour \tWlifeforce\tL is ripped apart of you,"
                       " and you realize\tn\r\n"
                       "\tLthat you are dieing. Your body is now merely a "
                       "vessel for your power.\tn\r\n");

      send_to_char(ch, "You are now a \tLLICH!\tn\r\n");
      log("Quest Log : %s has changed into to a LICH!", GET_NAME(ch));
      race_converted = TRUE;

      break;

    default:
      if (form != NULL)
      {
        convert_to_descend_form(ch, form, pet_handle);
        race_converted = TRUE;
      }
      else
        log("Quest Log : %s reached default in race reward for quest!", GET_NAME(ch));
      break;
    }
  }

  /* end rewards */

  /* handle throwing quest in history and repeatable quests */
  if (!IS_SET(QST_FLAGS(rnum), AQ_REPEATABLE) || !is_complete(ch, vnum))
    add_completed_quest(ch, vnum);

  /* Older chains could leave duplicate slots. Retire every copy after reward checks pass. */
  for (i = 0; i < MAX_CURRENT_QUESTS; i++)
    if (GET_QUEST(ch, i) == (int)vnum)
      clear_quest(ch, i);

  /* does this quest have a next step built in? */
  if ((real_quest(QST_NEXT(rnum)) != NOTHING) && (QST_NEXT(rnum) != vnum) &&
      !is_complete(ch, QST_NEXT(rnum)) && !is_accepted_not_complete(ch, QST_NEXT(rnum)))
  {
    rnum = real_quest(QST_NEXT(rnum));
    /* we will just use the slot we completed to insert this quest */
    set_quest(ch, rnum, index);
    send_to_char(ch, "\tW***The next stage of your quest awaits:\tn\r\n\r\n%s\r\n", QST_INFO(rnum));
  }

  /* Save staff grants and irreversible race conversions with history and the next stage.
   * A follower's load trigger can extract either participant, so report the result first. */
  if (assigned_by != NULL)
  {
    /* The player file holds history, but item rewards are in the inventory snapshot. */
    bool saved = save_char_checked(ch, 0) && (new_obj == NULL || Crash_crashsave(ch));

    log("Quest Log : %s completed quest #%" PRI_IDX " for %s%s", GET_NAME(assigned_by), vnum,
        GET_NAME(ch), saved ? "" : " (save failed)");
    send_to_char(assigned_by, "Completed quest #%" PRI_IDX " for %s.%s\r\n", vnum, GET_NAME(ch),
                 saved ? "" : " The save failed. Save the player before logout.");
  }
  else if (race_converted)
    save_char(ch, 0);
  mob = domain_event_world_resolve_character(pet_handle);
  if (mob != NULL)
    finish_pet_summon(ch, mob, TRUE, TRUE);
  return true;
}

/* this function is called upon completion of a quest
 * or completion of a quest-step
 * NOTE: We added the actual completion to an event that
 * will call: void complete_quest() above */
static bool quest_completion_pending(struct char_data *ch, qst_vnum vnum)
{
  struct mud_event_data *event;
  struct iterator_data iterator;
  bool found = false;

  if (ch == NULL || ch->events == NULL || ch->events->iSize == 0)
    return false;
  for (event = merge_iterator(&iterator, ch->events); event != NULL;
       event = next_in_list(&iterator))
  {
    if (event->iId == eQUEST_COMPLETE && event->sVariables != NULL &&
        (qst_vnum)parse_int(event->sVariables) == vnum)
    {
      found = true;
      break;
    }
  }
  remove_iterator(&iterator);
  return found;
}

void generic_complete_quest(struct char_data *ch, int index)
{
  qst_vnum vnum;

  if (has_duplicate_quest(ch))
    remove_duplicate_quests(ch);
  if (GET_QUEST(ch, index) == (int)NOTHING)
    return;
  vnum = GET_QUEST(ch, index);
  if (quest_completion_pending(ch, vnum))
    return;

  /* more work to do on this quest! make sure to decrement counter  */
  if (--GET_QUEST_COUNTER(ch, index) > 0)
  {
    qst_rnum rnum = -1;

    rnum = real_quest(vnum);

    send_to_char(ch,
                 "You still have to achieve \tm%d\tn out of \tM%d\tn goals for the quest.\r\n\r\n",
                 GET_QUEST_COUNTER(ch, index), QST_QUANTITY(rnum));
    save_char(ch, 0);

    /* the quest is truly complete? */
  }
  else
  {
    char buf[128] = {'\0'};

    /* we should be in the clear to tag this player with a completed quest */
    snprintf(buf, sizeof(buf), "%" PRI_IDX, vnum); /* sending vnum to event of quest */
    attach_mud_event(new_mud_event(eQUEST_COMPLETE, ch, buf), 1);
  }
}

void autoquest_trigger_check(struct char_data *ch, struct char_data *vict, struct obj_data *object,
                             int variable, int type)
{
  struct char_data *i = NULL;
  qst_rnum rnum = NOTHING;
  int found = TRUE, index = -1;
  house_rnum house_num = NOWHERE;

  if (ch == NULL || IS_NPC(ch) || ch->player_specials == NULL || aquest_table == NULL ||
      total_quests == 0)
    return;

  for (index = 0; index < MAX_CURRENT_QUESTS; index++)
  {
    if (GET_QUEST(ch, index) == (int)NOTHING) /* No current quest, skip this */
      continue;

    if (GET_QUEST_TYPE(ch, index) != type)
      continue;

    /* grab the rnum */
    if ((rnum = real_quest(GET_QUEST(ch, index))) == NOTHING)
      continue;

    switch (type)
    {
    case AQ_CRAFT_RESIZE:
    case AQ_CRAFT_DIVIDE:
    case AQ_CRAFT_MINE:
    case AQ_CRAFT_HUNT:
    case AQ_CRAFT_KNIT:
    case AQ_CRAFT_FOREST:
    case AQ_CRAFT_DISENCHANT:
    case AQ_CRAFT_AUGMENT:
    case AQ_CRAFT_CONVERT:
    case AQ_CRAFT_RESTRING:
    case AQ_AUTOCRAFT:
    case AQ_CRAFT:
      /* nothing to process */
      generic_complete_quest(ch, index);
      break;

    case AQ_COMPLETE_MISSION:

      /* variable here is the mission difficulty completed */
      if (variable >= QST_TARGET(rnum))
        generic_complete_quest(ch, index);

      break;

    case AQ_OBJ_FIND:
      if (QST_TARGET(rnum) >= 0 && (obj_vnum)QST_TARGET(rnum) == GET_OBJ_VNUM(object))
        generic_complete_quest(ch, index);
      break;

    case AQ_HOUSE_FIND:
      house_num = find_house(GET_ROOM_VNUM(IN_ROOM(ch)));

      /* debug */ /*send_to_char(ch, "DEBUG - House number: %d\r\n", house_num);*/

      if (house_num == NOWHERE)
      {
        /* debug */ /*send_to_char(ch, "DEBUG - House number is NOWHERE!\r\n");*/
        break;
      }

      if (house_control[house_num].mode != HOUSE_PRIVATE)
      {
        /* debug */ /*send_to_char(ch, "DEBUG - House number is not private! (%d)\r\n", house_control[house_num].mode);*/
        break;
      }

      /* debug */ /*send_to_char(ch, "DEBUG - Your IDNUM (%ld), House (%ld)\r\n", GET_IDNUM(ch), house_control[house_num].owner);*/
      if (GET_IDNUM(ch) == house_control[house_num].owner)
        generic_complete_quest(ch, index);

      break;

    case AQ_WILD_FIND:

      /* are we in a wilderness room? */
      if (ZONE_FLAGGED(GET_ROOM_ZONE(IN_ROOM(ch)), ZONE_WILDERNESS))
      {
        if (X_LOC(ch) == QST_COORD_X(rnum) && Y_LOC(ch) == QST_COORD_Y(rnum))
        {
          /* made it! */
          generic_complete_quest(ch, index);
        }
      }

      break;

    case AQ_ROOM_FIND:
      if (QST_TARGET(rnum) >= 0 && (room_vnum)QST_TARGET(rnum) == world[IN_ROOM(ch)].number)
        generic_complete_quest(ch, index);
      break;

    case AQ_MOB_FIND:
      for (i = world[IN_ROOM(ch)].people; i; i = i->next_in_room)
        if (IS_NPC(i))
          if (QST_TARGET(rnum) >= 0 && (mob_vnum)QST_TARGET(rnum) == GET_MOB_VNUM(i))
            generic_complete_quest(ch, index);
      break;

    case AQ_MOB_KILL:
      if (!IS_NPC(ch) && IS_NPC(vict) && (ch != vict))
        if (QST_TARGET(rnum) >= 0 && (mob_vnum)QST_TARGET(rnum) == GET_MOB_VNUM(vict))
          generic_complete_quest(ch, index);
      break;

    case AQ_MOB_MULTI_KILL:
      if (!IS_NPC(ch) && IS_NPC(vict) && (ch != vict))
      {
        char kill_list[MAX_STRING_LENGTH] = {'\0'};
        snprintf(kill_list, sizeof(kill_list), "%s", QST_KLIST(rnum));
        char *pt = strtok(kill_list, ",");
        while (pt != NULL)
        {
          if (parse_int(pt) >= 0 && (mob_vnum)parse_int(pt) == GET_MOB_VNUM(vict))
          {
            generic_complete_quest(ch, index);
            break;
          }
          pt = strtok(NULL, ",");
        }
      }
      break;

    case AQ_MOB_SAVE:
      if (ch == vict)
        found = FALSE;
      for (i = world[IN_ROOM(ch)].people; i && found; i = i->next_in_room)
        if (i && IS_NPC(i) && !MOB_FLAGGED(i, MOB_NOTDEADYET))
          if ((QST_TARGET(rnum) < 0 || GET_MOB_VNUM(i) != (mob_vnum)QST_TARGET(rnum)) &&
              !AFF_FLAGGED(i, AFF_CHARM))
            found = FALSE;
      if (found)
        generic_complete_quest(ch, index);
      break;

    case AQ_DIALOGUE:
      if (vict != NULL && IS_NPC(vict) && QST_TARGET(rnum) >= 0 &&
          (mob_vnum)QST_TARGET(rnum) == GET_MOB_VNUM(vict))
        generic_complete_quest(ch, index);
      break;

    case AQ_MOB_RESOLVE:
      if (vict != NULL && IS_NPC(vict) &&
          (variable == DOMAIN_CHARACTER_RESOLUTION_RESCUED ||
           variable == DOMAIN_CHARACTER_RESOLUTION_NEGOTIATED) &&
          QST_TARGET(rnum) >= 0 && (mob_vnum)QST_TARGET(rnum) == GET_MOB_VNUM(vict))
        generic_complete_quest(ch, index);
      break;

    case AQ_SKILL_SUCCESS:
      if (variable > 0 && QST_TARGET(rnum) == variable)
        generic_complete_quest(ch, index);
      break;

    case AQ_WITNESS_PHENOMENON:
      if (variable > DOMAIN_PHENOMENON_UNSPECIFIED && QST_TARGET(rnum) == variable)
        generic_complete_quest(ch, index);
      break;

    case AQ_OBJ_RETURN:
      if (IS_NPC(vict) && QST_RETURNMOB(rnum) >= 0 &&
          GET_MOB_VNUM(vict) == (mob_vnum)QST_RETURNMOB(rnum))
        if (object && QST_TARGET(rnum) >= 0 && GET_OBJ_VNUM(object) == (obj_vnum)QST_TARGET(rnum))
        {
          generic_complete_quest(ch, index);
          extract_obj(object);
          return; /* One physical delivery cannot be consumed twice. */
        }
      break;

    case AQ_GIVE_GOLD:
      if (IS_NPC(vict) && QST_RETURNMOB(rnum) >= 0 &&
          GET_MOB_VNUM(vict) == (mob_vnum)QST_RETURNMOB(rnum))
        if (GET_GOLD(vict) >= QST_TARGET(rnum))
        {
          generic_complete_quest(ch, index);

          /* we are now removing the gold once returned so the mob isn't killed and robbed -zusuk */
          award_set_points(vict, AWARD_GOLD, 0);
        }
      break;

    case AQ_ROOM_CLEAR:
      if (QST_TARGET(rnum) >= 0 && (room_vnum)QST_TARGET(rnum) == world[IN_ROOM(ch)].number)
      {
        for (i = world[IN_ROOM(ch)].people; i && found; i = i->next_in_room)
          if (i && IS_NPC(i) && !MOB_FLAGGED(i, MOB_NOTDEADYET))
            found = FALSE;
        if (found)
          generic_complete_quest(ch, index);
      }
      break;

    default:
      log("SYSERR: Invalid quest type passed to autoquest_trigger_check");
      break;
    }
  }
}

/* process (clear) a quest that has timed out */
void quest_timeout(struct char_data *ch, int index)
{
  if ((GET_QUEST(ch, index) != (int)NOTHING) && (GET_QUEST_TIME(ch, index) != -1))
  {
    clear_quest(ch, index);
    send_to_char(ch, "You have run out of time to complete the quest index: %d.\r\n", index);
  }
}

void check_timed_quests_one(struct char_data *ch)
{
  int index = 0;

  if (ch == NULL || IS_NPC(ch))
    return;

  for (index = 0; index < MAX_CURRENT_QUESTS; index++)
  {
    if ((GET_QUEST(ch, index) != (int)NOTHING) && (GET_QUEST_TIME(ch, index) != -1))
    {
      if (--GET_QUEST_TIME(ch, index) == 0)
      {
        quest_timeout(ch, index);
      }
    }
  }
}

/* Tick processing for the legacy global-discovery path. */
void check_timed_quests(void)
{
  struct char_data *ch;
  struct char_data *next;

  for (ch = character_list; ch != NULL; ch = next)
  {
    next = ch->next;
    check_timed_quests_one(ch);
  }
}

/*--------------------------------------------------------------------------*/
/* Quest Command Helper Functions                                           */
/*--------------------------------------------------------------------------*/
void list_quests(struct char_data *ch, zone_rnum zone, qst_vnum vmin, qst_vnum vmax)
{
  qst_rnum rnum;
  qst_vnum bottom, top;
  int counter = 0;

  if (zone != NOWHERE)
  {
    bottom = zone_table[zone].bot;
    top = zone_table[zone].top;
  }
  else
  {
    bottom = vmin;
    top = vmax;
  }
  /* Print the header for the quest listing. */
  send_to_char(ch, "Index VNum    Description                                  Questmaster\r\n"
                   "----- ------- -------------------------------------------- -----------\r\n");
  for (rnum = 0; rnum < total_quests; rnum++)
    if (QST_NUM(rnum) >= bottom && QST_NUM(rnum) <= top)
      send_to_char(ch, "\tg%4d\tn) [\tg%-5" PRI_IDX "\tn] \tc%-44.44s\tn \ty[%5" PRI_IDX "]\tn\r\n",
                   ++counter, QST_NUM(rnum), QST_DESC(rnum),
                   QST_MASTER(rnum) == NOBODY ? 0 : QST_MASTER(rnum));
  if (!counter)
    send_to_char(ch, "None found.\r\n");
}

static void quest_hist(struct char_data *ch, char argument[MAX_STRING_LENGTH])
{
  int i = 0, counter = 0, num_arg = -1;
  qst_rnum rnum = NOTHING;

  /* no argument, just do a general listing of history */
  if (!*argument)
  {
    send_to_char(ch, "Quests that you have completed:\r\n"
                     "Index Description                                          Questmaster\r\n"
                     "----- ---------------------------------------------------- -----------\r\n");
    for (i = 0; i < GET_NUM_QUESTS(ch); i++)
    {
      if ((rnum = real_quest(ch->player_specials->saved.completed_quests[i])) != NOTHING)
        send_to_char(ch, "\tg%4d\tn) \tc%-52.52s\tn \ty%s\tn\r\n", ++counter, QST_DESC(rnum),
                     (real_mobile(QST_MASTER(rnum)) == NOBODY)
                         ? "Unknown"
                         : GET_NAME(&mob_proto[(real_mobile(QST_MASTER(rnum)))]));
      else
        send_to_char(ch, "\tg%4d\tn) \tcUnknown Quest (it no longer exists)\tn\r\n", ++counter);
    }
    if (!counter)
      send_to_char(ch, "You haven't completed any quests yet.\r\n");

    return;
  }

  /* convert argument to a integer */
  num_arg = parse_int(argument);
  num_arg--;

  if (num_arg >= GET_NUM_QUESTS(ch))
  {
    send_to_char(ch, "You haven't completed that many quests yet.  Try quest progress?\r\n");
    return;
  }

  /* this is a safeguard check */
  if (num_arg >= MAX_COMPLETED_QUESTS)
  {
    send_to_char(ch, "You have exceeded the maximum amount of completed quests.\r\n");
    log("ERROR: num_arg [%d] in quest_hist() is over MAX_COMPLETED_QUESTS [%d]", num_arg,
        MAX_COMPLETED_QUESTS);
    return;
  }
  /* this is a safeguard check */
  if (num_arg < 0)
  {
    send_to_char(ch, "Invalid argument!\r\n");
    log("ERROR: num_arg [%d] in quest_hist() is less than zero", num_arg);
    return;
  }

  /* argument equal to number in history */
  if ((rnum = real_quest(ch->player_specials->saved.completed_quests[num_arg])) != NOTHING)
  {
    send_to_char(ch,
                 "\tmName  :\tn \ty%s\tn\r\n"
                 "\tmDesc  :\tn \ty%s\tn\r\n"
                 "\tmAccept Message:\tn\r\n%s"
                 "\tmCompletion Message:\tn\r\n%s",
                 QST_NAME(rnum), QST_DESC(rnum), QST_INFO(rnum), QST_DONE(rnum));
  }
  else
  {
    send_to_char(ch, "\r\nNot valid input, please either use no input to view "
                     "your complete history or type history <nn> to view the details of "
                     "a completed quest.\r\n");
  }
}

/* rewrote this so quest objects can be equipped -zusuk */
/* 2nd re-write to allow for taking multiple quests -z */
static void quest_join(struct char_data *ch, struct char_data *qm, char argument[MAX_INPUT_LENGTH])
{
  qst_vnum vnum = NOTHING;
  qst_rnum rnum = NOWHERE;
  obj_rnum objrnum = NOTHING;
  char buf[MAX_INPUT_LENGTH] = {'\0'};
  bool has_quest_object = FALSE, found = FALSE;
  int i = 0, index = 0, sr_index = 0;

  if (!*argument)
  {
    snprintf(buf, sizeof(buf), "\r\n%s, what quest did you wish to join?\r\n", GET_NAME(ch));
    send_to_char(ch, "%s", buf);
    return;
  }

  /* got a spare slot to join a quest? */
  for (index = 0; index < MAX_CURRENT_QUESTS; index++)
  {
    if (GET_QUEST(ch, index) == (int)NOTHING)
    {
      found = TRUE;
      break; /* we need index for later */
    }
  }

  if (!found)
  {
    snprintf(buf, sizeof(buf), "\r\n%s, but you don't have any spare slots to join a quest!\r\n",
             GET_NAME(ch));
    send_to_char(ch, "%s", buf);
    return;
  }

  /* assign vnum */
  if ((vnum = find_quest_by_qmnum(ch, GET_MOB_VNUM(qm), parse_int(argument))) == NOTHING)
  {
    snprintf(buf, sizeof(buf), "\r\n%s, I don't know of such a quest!\r\n", GET_NAME(ch));
    send_to_char(ch, "%s", buf);
    return;
  }

  /*debug*/ // send_to_char(ch, "Vnum of this quest: %d.\r\n", vnum);

  /* assign rnum */
  if ((rnum = real_quest(vnum)) == NOTHING)
  {
    snprintf(buf, sizeof(buf), "\r\n%s, I don't know of such a quest!\r\n", GET_NAME(ch));
    send_to_char(ch, "%s", buf);
    return;
  }

  /*debug*/ // send_to_char(ch, "Rnum of this quest: %d.\r\n", rnum);

  /* already on this particular quest? */
  found = FALSE; /* reset variable */
  for (sr_index = 0; sr_index < MAX_CURRENT_QUESTS; sr_index++)
    if (GET_QUEST(ch, sr_index) >= 0 && (qst_vnum)GET_QUEST(ch, sr_index) == vnum)
      found = TRUE;
  if (found)
  {
    snprintf(buf, sizeof(buf), "\r\n%s, you already have accepted that quest!\r\n", GET_NAME(ch));
    send_to_char(ch, "%s", buf);
    return;
  }

  /* quest requirements section */

  if ((GET_LEVEL(ch) < QST_MINLEVEL(rnum)) && GET_LEVEL(ch) < LVL_IMMORT)
  {
    snprintf(buf, sizeof(buf), "\r\n%s, you are not high enough level for that quest!\r\n",
             GET_NAME(ch));
    send_to_char(ch, "%s", buf);
    return;
  }
  else if (GET_LEVEL(ch) >= LVL_IMMORT)
  {
    send_to_char(ch, "\tRNOTE: you are over-riding Min-Level\tn\r\n");
  }

  if ((GET_LEVEL(ch) > QST_MAXLEVEL(rnum)) && GET_LEVEL(ch) < LVL_IMMORT)
  {
    snprintf(buf, sizeof(buf), "\r\n%s, you are too experienced for that quest!\r\n", GET_NAME(ch));
    send_to_char(ch, "%s", buf);
    return;
  }
  else if (GET_LEVEL(ch) >= LVL_IMMORT)
  {
    send_to_char(ch, "\tRNOTE: you are over-riding Max-Level\tn\r\n");
  }

  /* repeatable quests are handled here */
  if (is_complete(ch, vnum) && !(IS_SET(QST_FLAGS(rnum), AQ_REPEATABLE)) &&
      GET_LEVEL(ch) < LVL_IMMORT)
  {
    snprintf(buf, sizeof(buf), "\r\n%s, you have already completed that quest!\r\n", GET_NAME(ch));
    send_to_char(ch, "%s", buf);
    return;
  }
  else if (GET_LEVEL(ch) >= LVL_IMMORT)
  {
    send_to_char(ch, "\tRNOTE: you are over-riding 'quest completed'\tn\r\n");
  }

  /* requires previous quest completed (quest chain) */
  if ((QST_PREV(rnum) != NOTHING) && !is_complete(ch, QST_PREV(rnum)))
  {
    snprintf(buf, sizeof(buf), "\r\n%s, that quest is not available to you yet! (quest chain)\r\n",
             GET_NAME(ch));
    send_to_char(ch, "%s", buf);
    return;
  }

  // if this is a dialogue quest's alternative quest, we can join it only if:
  // 1. The parent dialogue quest is complete
  // 2. The parent dialogue quest failed
  if (is_dialogue_alternative_quest(QST_NUM(rnum)))
  {
    if (!is_complete(ch, QST_PREV(rnum)) || !is_dialogue_quest_failed(ch, QST_PREV(rnum)))
    {
      qst_rnum d_rnum = get_dialogue_alternative_quest_rnum(QST_PREV(rnum));
      if (d_rnum != NOTHING)
        send_to_char(ch, "You must complete %s in order to take this quest.\r\n", QST_NAME(d_rnum));
      else
        send_to_char(ch,
                     "Error getting dialogue alternative quest rnum. Please report to staff.\r\n");
      return;
    }
  }

  // for non-alternative quests with a dialogue quest parent, verify one of:
  // A: The dialogue quest was finished and was not failed
  // B: The dialogue quest was finished, it failed, and the alternative quest is complete
  if ((QST_PREV(rnum) != NOTHING) && is_complete(ch, QST_PREV(rnum)) &&
      !is_dialogue_alternative_quest(QST_NUM(rnum)))
  {
    if (is_dialogue_quest_failed(ch, QST_PREV(rnum)))
    {
      qst_rnum prev_quest = real_quest(QST_PREV(rnum));
      qst_vnum alt_quest = aquest_table[prev_quest].dialogue_alternative_quest;

      // Only block if there IS an alternative quest and it's NOT complete
      if (alt_quest != NOTHING && alt_quest > 0 && !is_complete(ch, alt_quest))
      {
        send_to_char(ch, "The previous quest was a dialogue quest which failed. You will need to "
                         "complete its alternative quest in order to take this quest.\r\n");
        return;
      }
    }
  }


  /* does this quest require an object? */
  if ((QST_PREREQ(rnum) != NOTHING) && ((objrnum = real_object(QST_PREREQ(rnum))) != NOTHING))
  {
    /* inventory will do it */
    if (get_obj_in_list_num(objrnum, ch->carrying) != NULL)
      has_quest_object = TRUE;

    /* and wearing will do it too */
    for (i = 0; i < NUM_WEARS; i++)
    {
      if (GET_EQ(ch, i) && GET_OBJ_RNUM(GET_EQ(ch, i)) == objrnum)
      {
        has_quest_object = TRUE;
        break;
      }
    }

    if (!has_quest_object)
    {
      snprintf(buf, sizeof(buf), "\r\n%s, you need to have %s first!\r\n", GET_NAME(ch),
               obj_proto[real_object(QST_PREREQ(rnum))].short_description);
      send_to_char(ch, "%s", buf);
      return;
    }
  }

  /* we made it! */
  act("You join the quest.", TRUE, ch, NULL, NULL, TO_CHAR);
  act("$n has joined a quest.", TRUE, ch, NULL, NULL, TO_ROOM);
  snprintf(buf, sizeof(buf), "\tW%s \tWlisten carefully to the instructions.\tn\r\n\r\n",
           GET_NAME(ch));
  send_to_char(ch, "%s", buf);
  set_quest(ch, rnum, index);
  send_to_char(ch, "%s", QST_INFO(rnum));
  if (QST_TYPE(rnum) == AQ_DIALOGUE)
  {
    send_to_char(ch, "\ty");
    draw_line(ch, 80, '-', '-');
    send_to_char(ch, "This is a dialogue quest. You must attempt to complete it using one of "
                     "the\r\nfollowing dialogue commands:\r\n");
    if (aquest_table[rnum].diplomacy_dc > 0)
      send_to_char(ch, "Persuasion Skill  - 'convince' command.\r\n");
    if (aquest_table[rnum].intimidate_dc > 0)
      send_to_char(ch, "Intimidate Skill  - 'threaten' command.\r\n");
    if (aquest_table[rnum].diplomacy_dc > 0)
      send_to_char(ch, "Deception Skill   - 'beguile' command.\r\n");
    draw_line(ch, 80, '-', '-');
    send_to_char(ch, "\tn");
  }
  if (QST_TIME(rnum) != -1)
  {
    snprintf(buf, sizeof(buf),
             "\r\n\tW%s, \tWyou have a time limit of %d turn%s to complete the quest.\tn\r\n\r\n",
             GET_NAME(ch), QST_TIME(rnum), QST_TIME(rnum) == 1 ? "" : "s");
  }
  else
  {
    snprintf(buf, sizeof(buf),
             "\r\n\tW%s, \tWyou can take however long you want to complete the quest.\tn\r\n",
             GET_NAME(ch));
  }
  send_to_char(ch, "%s", buf);
  save_char(ch, 0);
}

/* lists available quests, can also accept vnum or list-number to view
 details of a specific quest */
static void quest_list(struct char_data *ch, struct char_data *qm, char argument[MAX_INPUT_LENGTH])
{
  qst_vnum vnum;
  qst_rnum rnum;

  if ((vnum = find_quest_by_qmnum(ch, GET_MOB_VNUM(qm), parse_int(argument))) == NOTHING ||
      (rnum = real_quest(vnum)) == NOTHING)
    send_to_char(ch, "That is not a valid quest!\r\n");
  else if (QST_INFO(rnum))
  {
    send_to_char(ch, "Complete Details on Quest %" PRI_IDX " \tc%s\tn:\r\n%s", vnum, QST_DESC(rnum),
                 QST_INFO(rnum));
    if (QST_PREV(rnum) != NOTHING)
    {
      qst_rnum previous = real_quest(QST_PREV(rnum));

      if (previous == NOTHING)
        send_to_char(ch, "The prerequisite quest is missing. Please notify staff.\r\n");
      else
        send_to_char(ch, "You have to have completed quest %s first.\r\n", QST_NAME(previous));
    }
    if (QST_TIME(rnum) != -1)
      send_to_char(ch, "There is a time limit of %d turn%s to complete the quest.\r\n",
                   QST_TIME(rnum), QST_TIME(rnum) == 1 ? "" : "s");
  }
  else
    send_to_char(ch, "There is no further information on that quest.\r\n");
}

/* will drop the current quest index the player is pursuing */
void quest_quit(struct char_data *ch, char argument[MAX_STRING_LENGTH])
{
  qst_rnum rnum, previous;
  int index = -1;

  if (!*argument)
  {
    send_to_char(ch, "You need to provide the quest index from your queue to leave.\r\n");
    return;
  }

  /* convert argument to a integer */
  index = parse_int(argument);

  if (index >= MAX_CURRENT_QUESTS || index < 0)
  {
    send_to_char(ch, "Invalid index (%d)!\r\n", index);
    return;
  }

  if (GET_QUEST(ch, index) == (int)NOTHING)
  {
    send_to_char(ch, "But you currently aren't on a quest in that index!\r\n");
  }
  else if ((rnum = real_quest(GET_QUEST(ch, index))) == NOTHING)
  {
    clear_quest(ch, index);
    send_to_char(ch, "You are now no longer part of the quest.\r\n");
    save_char(ch, 0);
  }
  else if (QST_PREV(rnum) != NOTHING && (previous = real_quest(QST_PREV(rnum))) != NOTHING &&
           QST_TYPE(previous) == AQ_DIALOGUE)
  {
    send_to_char(ch, "You cannot leave this quest. It must be completed.\r\n");
  }
  else
  {
    clear_quest(ch, index);
    if (QST_QUIT(rnum) && (str_cmp(QST_QUIT(rnum), "undefined") != 0))
      send_to_char(ch, "%s", QST_QUIT(rnum));
    else
      send_to_char(ch, "You are now no longer part of the quest.\r\n");
    if (QST_PENALTY(rnum))
    {
      send_to_char(ch, "You have lost %d quest points for your cowardice.\r\n",
                   -award_quest_points(ch, -QST_PENALTY(rnum)));
    }
    save_char(ch, 0);
  }
}

/* will give player current status on their quest they are working on */
static void quest_progress(struct char_data *ch, char argument[MAX_STRING_LENGTH])
{
  qst_rnum rnum;
  int index = -1;

  if (!*argument)
  {
    send_to_char(ch, "You are on the following quests:\r\n");
    for (index = 0; index < MAX_CURRENT_QUESTS; index++)
    {
      if ((rnum = real_quest(GET_QUEST(ch, index))) == NOTHING)
      {
        clear_quest(ch, index); /* safety clearing */
        send_to_char(ch, " (Index: %d) This quest slot is available.\r\n", index);
      }
      else
        send_to_char(ch, "(Index: %d) - %s [vnum %" PRI_IDX "]\r\n", index, QST_NAME(rnum),
                     QST_NUM(rnum));
    }
    send_to_char(ch, "You can provide the quest index from your queue to check specific progress "
                     "details (ex. quest progress <index # above>).\r\n");
    return;
  }

  /* convert argument to a integer */
  index = parse_int(argument);

  if (index >= MAX_CURRENT_QUESTS || index < 0)
  {
    send_to_char(ch, "Invalid index (%d)!  This command can be used without an argument.\r\n",
                 index);
    return;
  }

  if (GET_QUEST(ch, index) == (int)NOTHING)
  {
    send_to_char(ch, "But you currently aren't on a quest in that slot!\r\n");
  }
  else if ((rnum = real_quest(GET_QUEST(ch, index))) == NOTHING)
  {
    clear_quest(ch, index);
    send_to_char(ch, "That quest seems to no longer exist.\r\n");
  }
  else
  {
    send_to_char(ch, "You are on the following quest:\r\n%s\r\n%s", QST_NAME(rnum), QST_INFO(rnum));
    if (QST_QUANTITY(rnum) > 1)
      send_to_char(ch, "You still have to achieve %d out of %d goals for the quest.\r\n",
                   GET_QUEST_COUNTER(ch, index), QST_QUANTITY(rnum));
    if (QST_TYPE(rnum) == AQ_DIALOGUE)
    {
      send_to_char(ch, "\ty");
      draw_line(ch, 80, '-', '-');
      send_to_char(ch, "This is a dialogue quest. You must find the mob attempt to persuade it "
                       "using\r\none of the following dialogue commands:\r\n");
      if (aquest_table[rnum].diplomacy_dc > 0)
        send_to_char(ch, "Persuasion Skill  - 'convince' command.\r\n");
      if (aquest_table[rnum].intimidate_dc > 0)
        send_to_char(ch, "Intimidate Skill  - 'threaten' command.\r\n");
      if (aquest_table[rnum].diplomacy_dc > 0)
        send_to_char(ch, "Deception Skill   - 'beguile' command.\r\n");
      draw_line(ch, 80, '-', '-');
      send_to_char(ch, "\tn");
    }
    if (GET_QUEST_TIME(ch, index) > 0)
      send_to_char(ch, "You have %d turn%s remaining to complete the quest.\r\n",
                   GET_QUEST_TIME(ch, index), GET_QUEST_TIME(ch, index) == 1 ? "" : "s");

    /* Display quest target information */
    switch (QST_TYPE(rnum))
    {
    case AQ_OBJ_FIND: /* Acquire Object */
    {
      obj_rnum obj_rnum_id = real_object(QST_TARGET(rnum));
      if (obj_rnum_id != NOTHING)
        send_to_char(ch, "\tcQuest Target:\tn %s\r\n", obj_proto[obj_rnum_id].short_description);
      break;
    }
    case AQ_ROOM_FIND: /* Find Room */
    {
      room_rnum room_rnum_id = real_room(QST_TARGET(rnum));
      if (room_rnum_id != NOWHERE)
        send_to_char(ch, "\tcQuest Target:\tn %s\r\n", world[room_rnum_id].name);
      break;
    }
    case AQ_MOB_FIND:    /* Find Mob */
    case AQ_MOB_KILL:    /* Kill Mob */
    case AQ_MOB_SAVE:    /* Save Mob */
    case AQ_DIALOGUE:    /* Dialogue Quest */
    case AQ_MOB_RESOLVE: /* Resolve Mob Nonlethally */
    {
      mob_rnum mob_rnum_id = real_mobile(QST_TARGET(rnum));
      if (mob_rnum_id != NOBODY)
        send_to_char(ch, "\tcQuest Target:\tn %s\r\n", mob_proto[mob_rnum_id].player.short_descr);
      break;
    }
    case AQ_OBJ_RETURN: /* Return Object */
    {
      obj_rnum obj_rnum_id = real_object(QST_TARGET(rnum));
      if (obj_rnum_id != NOTHING)
        send_to_char(ch, "\tcQuest Target:\tn %s\r\n", obj_proto[obj_rnum_id].short_description);
      break;
    }
    case AQ_ROOM_CLEAR: /* Clear Room */
    {
      room_rnum room_rnum_id = real_room(QST_TARGET(rnum));
      if (room_rnum_id != NOWHERE)
        send_to_char(ch, "\tcQuest Target:\tn %s\r\n", world[room_rnum_id].name);
      break;
    }
    case AQ_MOB_MULTI_KILL: /* Kill Multiple Mobs */
    {
      if (QST_KLIST(rnum) && *QST_KLIST(rnum))
      {
        char kill_list_copy[MAX_STRING_LENGTH];
        char *mob_vnum_str;
        bool first = TRUE;

        strncpy(kill_list_copy, QST_KLIST(rnum), sizeof(kill_list_copy) - 1);
        kill_list_copy[sizeof(kill_list_copy) - 1] = '\0';

        send_to_char(ch, "\tcQuest Targets:\tn ");

        mob_vnum_str = strtok(kill_list_copy, ",");
        while (mob_vnum_str != NULL)
        {
          mob_vnum mvnum = parse_int(mob_vnum_str);
          mob_rnum mob_rnum_id = real_mobile(mvnum);

          if (mob_rnum_id != NOBODY)
          {
            if (!first)
              send_to_char(ch, ", ");
            send_to_char(ch, "%s", mob_proto[mob_rnum_id].player.short_descr);
            first = FALSE;
          }

          mob_vnum_str = strtok(NULL, ",");
        }
        send_to_char(ch, "\r\n");
      }
      break;
    }
    case AQ_SKILL_SUCCESS:
      if (QST_TARGET(rnum) > ABILITY_UNDEFINED && QST_TARGET(rnum) <= NUM_ABILITIES)
        send_to_char(ch, "\tcQuest Target:\tn succeed at %s\r\n", ability_names[QST_TARGET(rnum)]);
      break;
    case AQ_WITNESS_PHENOMENON:
      send_to_char(ch, "\tcQuest Target:\tn witness %s\r\n",
                   domain_world_phenomenon_kind_name(QST_TARGET(rnum)));
      break;
    /* Skip these quest types as requested */
    case AQ_AUTOCRAFT:
    case AQ_CRAFT:
    case AQ_CRAFT_RESIZE:
    case AQ_CRAFT_DIVIDE:
    case AQ_CRAFT_MINE:
    case AQ_CRAFT_HUNT:
    case AQ_CRAFT_KNIT:
    case AQ_CRAFT_FOREST:
    case AQ_CRAFT_DISENCHANT:
    case AQ_CRAFT_AUGMENT:
    case AQ_CRAFT_CONVERT:
    case AQ_CRAFT_RESTRING:
    case AQ_COMPLETE_MISSION:
    case AQ_HOUSE_FIND:
    case AQ_WILD_FIND:
    case AQ_GIVE_GOLD:
    default:
      break;
    }
  }
}

/* displays a list of quests available at given quest master */
static void quest_show(struct char_data *ch, mob_vnum qm)
{
  qst_rnum rnum;
  int counter = 0;

  if (GET_LEVEL(ch) >= LVL_IMMORT)
  {
    send_to_char(
        ch,
        "The following quests are available:\r\n"
        "Index Quest Name                                           (VNum)   Done? Repeatable?\r\n"
        "----- ---------------------------------------------------- -------- ----- "
        "-----------\r\n");
    for (rnum = 0; rnum < total_quests; rnum++)
      if (qm == QST_MASTER(rnum))
        send_to_char(ch,
                     "\tg%4d\tn) \tc%-52.52s\tn \ty(%6" PRI_IDX ")\tn \ty(%3s)\tn \ty(%3s)\tn\r\n",
                     ++counter, QST_NAME(rnum), QST_NUM(rnum),
                     (is_complete(ch, QST_NUM(rnum)) ? "Yes" : "No "),
                     ((IS_SET(QST_FLAGS(rnum), AQ_REPEATABLE)) ? "Yes" : "No "));
  }
  else
  {
    send_to_char(
        ch,
        "The following quests are available:                              Min Max\r\n"
        "Index Quest Name                                           Done? Lvl Lvl Repeatable?\r\n"
        "----- ---------------------------------------------------- ----- --- --- -----------\r\n");
    for (rnum = 0; rnum < total_quests; rnum++)
      if (qm == QST_MASTER(rnum))
        send_to_char(ch, "\tg%4d\tn) \tc%-52.52s\tn \ty(%3s)\tn %3d %3d \ty(%3s)\r\n", ++counter,
                     QST_NAME(rnum), (is_complete(ch, QST_NUM(rnum)) ? "Yes" : "No "),
                     QST_MINLEVEL(rnum), QST_MAXLEVEL(rnum),
                     ((IS_SET(QST_FLAGS(rnum), AQ_REPEATABLE)) ? "Yes" : "No "));
  }

  if (!counter)
    send_to_char(ch, "There are no quests available here at the moment.\r\n");
  send_to_char(
      ch, "\r\nYou can use the 'questline' command to view your quests for a given story arc.\r\n");
}

/* Complete a quest for a visible player, preferring their existing slot even in a full log. */
static void quest_assign(struct char_data *ch, char *target, const char *argument)
{
  struct char_data *victim;
  qst_rnum rnum;
  int vnum, i, index = -1;
  char trailing;

  if (IS_NPC(ch) || GET_LEVEL(ch) < LVL_IMMORT)
  {
    send_to_char(ch, "Huh!?!\r\n");
    return;
  }
  if (!*target || strict_sscanf(argument, "%d %c", &vnum, &trailing) != 1 || vnum < 0)
  {
    send_to_char(ch, "Usage: quest assign <target> <quest vnum>\r\n");
    return;
  }
  victim = get_player_vis(ch, target, NULL, FIND_CHAR_WORLD);
  if (victim == NULL)
  {
    send_to_char(ch, "You cannot find that player.\r\n");
    return;
  }
  rnum = real_quest(vnum);
  if (rnum == NOTHING)
  {
    send_to_char(ch, "That quest does not exist.\r\n");
    return;
  }
  if (is_complete(victim, vnum))
  {
    send_to_char(ch, "That character already completed that quest.\r\n");
    return;
  }
  if (quest_completion_pending(victim, vnum))
  {
    send_to_char(ch, "That quest is already being completed.\r\n");
    return;
  }

  for (i = 0; i < MAX_CURRENT_QUESTS; i++)
  {
    if (GET_QUEST(victim, i) == vnum)
    {
      index = i;
      break;
    }
    if (index < 0 && GET_QUEST(victim, i) == (int)NOTHING)
      index = i;
  }
  if (index < 0)
  {
    send_to_char(ch, "That player doesn't have any spare quest slots!\r\n");
    return;
  }

  if (!finish_quest(victim, rnum, index, ch))
    send_to_char(ch, "That quest could not be completed. Check the reward requirements.\r\n");
}

static void show_quest_link(struct char_data *ch, const char *label, qst_vnum vnum)
{
  qst_rnum linked;

  if (vnum == NOTHING)
  {
    send_to_char(ch, "%s \tyNone.\tn\r\n", label);
    return;
  }

  linked = real_quest(vnum);
  send_to_char(ch, "%s [\ty%5" PRI_IDX "\tn] \tc%s\tn\r\n", label, vnum,
               linked == NOTHING ? "(Missing quest)" : QST_DESC(linked));
}

/* allows staff to view detailed info about any quest in game */
static void quest_stat(struct char_data *ch, char argument[MAX_STRING_LENGTH])
{
  qst_rnum rnum = NOTHING;
  mob_rnum qmrnum = NOBODY;
  char buf[MAX_STRING_LENGTH] = {'\0'};
  char targetname[MAX_STRING_LENGTH] = {'\0'};
  char rewardname[MAX_STRING_LENGTH] = {'\0'};
  char racename[MAX_STRING_LENGTH] = {'\0'};
  char followername[MAX_STRING_LENGTH] = {'\0'};
  bool valid_race = FALSE, valid_follower = FALSE;

  if (GET_LEVEL(ch) < LVL_IMMORT)
    send_to_char(ch, "Huh!?!\r\n");
  else if (!*argument)
    send_to_char(ch, "%s\r\n", quest_imm_usage);
  else if ((rnum = real_quest(parse_int(argument))) == NOTHING)
    send_to_char(ch, "That quest does not exist.\r\n");

  else
  {
    sprintbit(QST_FLAGS(rnum), aq_flags, buf, sizeof(buf));
    switch (QST_TYPE(rnum))
    {
    case AQ_COMPLETE_MISSION:
      switch (QST_TARGET(rnum))
      {
      case MISSION_DIFF_NORMAL:
        snprintf(targetname, sizeof(targetname), "Normal Mission Difficulty ");
        break;
      case MISSION_DIFF_TOUGH:
        snprintf(targetname, sizeof(targetname), "Tough Mission Difficulty ");
        break;
      case MISSION_DIFF_CHALLENGING:
        snprintf(targetname, sizeof(targetname), "Challenging Mission Difficulty ");
        break;
      case MISSION_DIFF_ARDUOUS:
        snprintf(targetname, sizeof(targetname), "Arduous Mission Difficulty ");
        break;
      case MISSION_DIFF_SEVERE:
        snprintf(targetname, sizeof(targetname), "Severe Mission Difficulty ");
        break;
      default:
        //#define MISSION_DIFF_EASY 0
        /* EASY or weird value */
        snprintf(targetname, sizeof(targetname), "Easy Mission Difficulty ");
        break;
      }

      break;

    case AQ_OBJ_FIND:
    case AQ_OBJ_RETURN:
      snprintf(targetname, sizeof(targetname), "%s",
               real_object(QST_TARGET(rnum)) == NOTHING
                   ? "An unknown object"
                   : obj_proto[real_object(QST_TARGET(rnum))].short_description);
      break;

    case AQ_GIVE_GOLD:
      snprintf(targetname, sizeof(targetname), "Minimum gold need to be given: %d ",
               QST_TARGET(rnum));
      break;

    case AQ_WILD_FIND:
      snprintf(targetname, sizeof(targetname), "Co-ords: %d, %d ", QST_COORD_X(rnum),
               QST_COORD_Y(rnum));
      break;

    case AQ_ROOM_FIND:
    case AQ_ROOM_CLEAR:
      snprintf(targetname, sizeof(targetname), "%s",
               real_room(QST_TARGET(rnum)) == NOWHERE ? "An unknown room"
                                                      : world[real_room(QST_TARGET(rnum))].name);
      break;

    case AQ_MOB_FIND:
    case AQ_MOB_KILL:
    case AQ_MOB_SAVE:
    case AQ_DIALOGUE:
    case AQ_MOB_RESOLVE:
      snprintf(targetname, sizeof(targetname), "%s",
               real_mobile(QST_TARGET(rnum)) == NOBODY
                   ? "An unknown mobile"
                   : GET_NAME(&mob_proto[real_mobile(QST_TARGET(rnum))]));
      break;

    case AQ_SKILL_SUCCESS:
      snprintf(targetname, sizeof(targetname), "%s",
               QST_TARGET(rnum) > ABILITY_UNDEFINED && QST_TARGET(rnum) <= NUM_ABILITIES
                   ? ability_names[QST_TARGET(rnum)]
                   : "An unknown ability");
      break;

    case AQ_WITNESS_PHENOMENON:
      snprintf(targetname, sizeof(targetname), "%s",
               domain_world_phenomenon_kind_name(QST_TARGET(rnum)));
      break;

    default:
      snprintf(targetname, sizeof(targetname), "Unknown");
      break;
    }

    /* determine quest object reward name */
    snprintf(rewardname, sizeof(rewardname), "%s",
             real_object(QST_OBJ(rnum)) == NOTHING
                 ? "An unknown object"
                 : obj_proto[real_object(QST_OBJ(rnum))].short_description);

    qmrnum = real_mobile(QST_MASTER(rnum));

    /* race reward info */
    if (QST_RACE(rnum) < NUM_EXTENDED_RACES && QST_RACE(rnum) > RACE_UNDEFINED)
    {
      snprintf(racename, sizeof(racename), "%s", race_list[QST_RACE(rnum)].type_color);
      valid_race = TRUE;
    }

    /* follower reward info */
    if (QST_FOLLOWER(rnum) != (int)NOBODY)
    {
      snprintf(followername, sizeof(followername), "%s",
               real_mobile(QST_FOLLOWER(rnum)) == NOBODY
                   ? "An unknown mobile"
                   : GET_NAME(&mob_proto[real_mobile(QST_FOLLOWER(rnum))]));
      valid_follower = TRUE;
    }

    /* display time! */
    send_to_char(
        ch,
        "VNum  : [\ty%5" PRI_IDX "\tn], RNum: [\ty%5" PRI_IDX
        "\tn] -- Questmaster: [\ty%5d\tn] \ty%s\tn\r\n"
        "Name  : \ty%s\tn\r\n"
        "Desc  : \ty%s\tn\r\n"
        "Accept Message:\r\n\tc%s\tn"
        "Completion Message:\r\n\tc%s\tn"
        "Quit Message:\r\n\tc%s\tn"
        "Type  : \ty%s\tn\r\n"
        "Target: \ty%d\tn \ty%s\tn, Quantity: \ty%d\tn\r\n"
        "Value : \ty%d\tn, Penalty: \ty%d\tn, Min Level: \ty%2d\tn, Max Level: \ty%2d\tn\r\n"
        "Gold Reward: \ty%d\tn, Exp Reward: \ty%d\tn, Obj Reward: \ty(%" PRI_IDX ")\tn %s\r\n"
        "Quest Race Reward: %s (%d)\r\n"
        "Quest Follower Reward: %s (%d)\r\n"
        "Flags : \tc%s\tn\r\n",

        QST_NUM(rnum), rnum, QST_MASTER(rnum) == NOBODY ? -1 : (int)QST_MASTER(rnum),
        (qmrnum == NOBODY) ? "(Invalid vnum)" : GET_NAME(&mob_proto[(qmrnum)]), QST_NAME(rnum),
        QST_DESC(rnum), QST_INFO(rnum), QST_DONE(rnum),
        (QST_QUIT(rnum) && (str_cmp(QST_QUIT(rnum), "undefined") != 0) ? QST_QUIT(rnum)
                                                                       : "Nothing\r\n"),
        quest_types[QST_TYPE(rnum)], QST_TARGET(rnum) == (int)NOBODY ? -1 : QST_TARGET(rnum),
        targetname, QST_QUANTITY(rnum), QST_POINTS(rnum) /*val0*/, QST_PENALTY(rnum) /*val1*/,
        QST_MINLEVEL(rnum) /*val2*/, QST_MAXLEVEL(rnum) /*val3*/, QST_GOLD(rnum), QST_EXP(rnum),
        QST_OBJ(rnum), rewardname, valid_race ? racename : "N/A", QST_RACE(rnum),
        valid_follower ? followername : "N/A", QST_FOLLOWER(rnum), buf);

    if (QST_PREREQ(rnum) != NOTHING)
      send_to_char(ch, "Preq  : [\ty%5d\tn] \ty%s\tn\r\n",
                   QST_PREREQ(rnum) == NOTHING ? -1 : (int)QST_PREREQ(rnum),
                   QST_PREREQ(rnum) == NOTHING ? ""
                   : real_object(QST_PREREQ(rnum)) == NOTHING
                       ? "an unknown object"
                       : obj_proto[real_object(QST_PREREQ(rnum))].short_description);
    if (QST_TYPE(rnum) == AQ_OBJ_RETURN || QST_TYPE(rnum) == AQ_GIVE_GOLD)
      send_to_char(ch, "Mob   : [\ty%5d\tn] \ty%s\tn\r\n", QST_RETURNMOB(rnum),
                   real_mobile(QST_RETURNMOB(rnum)) == NOBODY
                       ? "an unknown mob"
                       : mob_proto[real_mobile(QST_RETURNMOB(rnum))].player.short_descr);
    if (QST_TIME(rnum) != -1)
      send_to_char(ch, "Limit : There is a time limit of %d turn%s to complete.\r\n",
                   QST_TIME(rnum), QST_TIME(rnum) == 1 ? "" : "s");
    else
      send_to_char(ch, "Limit : There is no time limit on this quest.\r\n");
    show_quest_link(ch, "Prior :", QST_PREV(rnum));
    show_quest_link(ch, "Next  :", QST_NEXT(rnum));
  }
}

/*--------------------------------------------------------------------------*/
/* Quest Command Processing Function and Questmaster Special                */

/*--------------------------------------------------------------------------*/
ACMD(do_quest)
{
  char arg1[MAX_INPUT_LENGTH] = {'\0'}, arg2[MAX_STRING_LENGTH] = {'\0'};
  const char *remainder;
  int tp;

  remainder = two_arguments(argument, arg1, sizeof(arg1), arg2, sizeof(arg2));
  if (!*arg1 || ((tp = search_block(arg1, quest_cmd, FALSE)) == -1))
    send_to_char(ch, "%s\r\n", GET_LEVEL(ch) < LVL_IMMORT ? quest_mort_usage : quest_imm_usage);
  else
  {
    switch (tp)
    {
    case SCMD_QUEST_LIST:
    case SCMD_QUEST_JOIN:
      /* list, join should have been handled by
       * (SPECIAL(questmaster)) questmaster spec proc */
      send_to_char(ch, "Sorry, but you cannot do that here!\r\n");
      break;
    case SCMD_QUEST_HISTORY:
      quest_hist(ch, arg2);
      break;
    case SCMD_QUEST_LEAVE:
      quest_quit(ch, arg2);
      break;
    case SCMD_QUEST_PROGRESS:
      quest_progress(ch, arg2);
      break;
    case SCMD_QUEST_STATUS:
      if (GET_LEVEL(ch) < LVL_IMMORT)
        send_to_char(ch, "%s\r\n", quest_mort_usage);
      else
        quest_stat(ch, arg2);
      break;
    case SCMD_QUEST_ASSIGN:
      quest_assign(ch, arg2, remainder);
      break;
    default: /* Whe should never get here, but... */
      send_to_char(ch, "%s\r\n", GET_LEVEL(ch) < LVL_IMMORT ? quest_mort_usage : quest_imm_usage);
      break;
    } /* switch on subcmd number */
  }
}

/* -------------------------------------------------------------------------- */
/* Questline MySQL-backed tooling                                              */

static bool questline_mysql_ready(struct char_data *ch)
{
  if (!mysql_available || !conn)
  {
    send_to_char(ch, "MySQL is not available right now. Quest lines are unavailable.\r\n");
    return FALSE;
  }

  ensure_questline_tables();
  return TRUE;
}

static int questline_max_position(int quest_line_id)
{
  char query[256];
  MYSQL_RES *result = NULL;
  MYSQL_ROW row;
  int max_pos = 0;

  snprintf(query, sizeof(query),
           "SELECT COALESCE(MAX(position), 0) FROM quest_line_steps WHERE quest_line_id = %d",
           quest_line_id);

  if (mysql_query_safe(conn, query))
    return 0;

  result = mysql_store_result_safe(conn);
  if (!result)
    return 0;

  row = mysql_fetch_row(result);
  if (row && row[0])
    max_pos = parse_int(row[0]);

  mysql_free_result(result);
  return max_pos;
}

static void questline_list(struct char_data *ch)
{
  MYSQL_RES *result = NULL;
  MYSQL_ROW row;
  const char *query = "SELECT ql.id, ql.name, COUNT(qs.id) AS steps "
                      "FROM quest_lines ql "
                      "LEFT JOIN quest_line_steps qs ON qs.quest_line_id = ql.id "
                      "GROUP BY ql.id, ql.name ORDER BY ql.id";

  if (mysql_query_safe(conn, query))
  {
    send_to_char(ch, "Could not list quest lines (database error).\r\n");
    return;
  }

  result = mysql_store_result_safe(conn);
  if (!result)
  {
    send_to_char(ch, "Could not read quest line list.\r\n");
    return;
  }

  send_to_char(ch, "Quest Lines:\r\n");

  while ((row = mysql_fetch_row(result)))
  {
    int id = parse_int(row[0]);
    const char *name = row[1] ? row[1] : "(unnamed)";
    int steps = row[2] ? parse_int(row[2]) : 0;
    send_to_char(ch, " [%d] %s (steps: %d)\r\n", id, name, steps);
  }

  mysql_free_result(result);
}

static void questline_show(struct char_data *ch, int quest_line_id, int limit)
{
  char query[256];
  MYSQL_RES *result = NULL;
  MYSQL_ROW row;
  char name_buf[128] = "(unknown)";
  char quest_name[128];
  char quest_master[128];
  char quest_location[128];

  snprintf(query, sizeof(query), "SELECT name FROM quest_lines WHERE id = %d", quest_line_id);
  if (!mysql_query_safe(conn, query))
  {
    result = mysql_store_result_safe(conn);
    if (result && (row = mysql_fetch_row(result)) && row[0])
      strlcpy(name_buf, row[0], sizeof(name_buf));
    if (result)
      mysql_free_result(result);
  }

  send_to_char(ch, "Quest Line [%d]: %s\r\n", quest_line_id, name_buf);

  bool is_staff = (GET_LEVEL(ch) >= 31);

  /* For non-staff players: find the first accepted but not complete, and next available */
  int current_quest_vnum = -1;
  int current_quest_pos = -1;
  int next_quest_vnum = -1;
  int next_quest_pos = -1;

  if (!is_staff)
  {
    snprintf(query, sizeof(query),
             "SELECT position, quest_vnum FROM quest_line_steps "
             "WHERE quest_line_id = %d ORDER BY position ASC",
             quest_line_id);

    if (!mysql_query_safe(conn, query))
    {
      result = mysql_store_result_safe(conn);
      if (result)
      {
        while ((row = mysql_fetch_row(result)))
        {
          int qvnum = row[1] ? parse_int(row[1]) : 0;
          int qpos = row[0] ? parse_int(row[0]) : 0;

          /* Find first accepted but not complete */
          if (current_quest_vnum == -1 && is_accepted_not_complete(ch, qvnum) &&
              !is_complete(ch, qvnum))
          {
            current_quest_vnum = qvnum;
            current_quest_pos = qpos;
          }

          /* Find first not yet accepted or completed */
          if (next_quest_vnum == -1 && !is_accepted_not_complete(ch, qvnum) &&
              !is_complete(ch, qvnum))
          {
            next_quest_vnum = qvnum;
            next_quest_pos = qpos;
          }
        }
        mysql_free_result(result);
      }
    }
  }

  /* Fetch quests in reverse order for display */
  snprintf(query, sizeof(query),
           "SELECT position, quest_vnum FROM quest_line_steps "
           "WHERE quest_line_id = %d ORDER BY position DESC",
           quest_line_id);

  if (mysql_query_safe(conn, query))
  {
    send_to_char(ch, "Could not load quest line %d.\r\n", quest_line_id);
    return;
  }

  result = mysql_store_result_safe(conn);
  if (!result)
  {
    send_to_char(ch, "Quest line %d is empty.\r\n", quest_line_id);
    return;
  }

  int total_quests_value = (int)mysql_num_rows(result);

  send_to_char(ch, "%-13s %-42.42s | %-25s | %-30s | %-7s | %s\r\n", "Quest Num", "Quest Name",
               "Quest Master", "Location", "Min Lvl", "Status");
  draw_line(ch, 145, '-', '-');

  /* For non-staff: show next quest (not yet accepted or completed) if it exists */
  if (!is_staff && next_quest_vnum != -1)
  {
    qst_rnum qrnum = real_quest(next_quest_vnum);
    const char *qname =
        (qrnum == NOTHING || !QST_NAME(qrnum)) ? "(missing quest)" : QST_NAME(qrnum);
    mob_vnum qm_vnum = (qrnum == NOTHING) ? NOBODY : QST_MASTER(qrnum);
    const char *qm_name = (qm_vnum == NOBODY || real_mobile(qm_vnum) == NOBODY)
                              ? "(no master)"
                              : GET_NAME(&mob_proto[real_mobile(qm_vnum)]);

    /* Find the quest master's room */
    const char *qm_room = "(not found)";
    if (qm_vnum != NOBODY && real_mobile(qm_vnum) != NOBODY)
    {
      struct char_data *mob_instance;
      for (mob_instance = character_list; mob_instance; mob_instance = mob_instance->next)
      {
        if (IS_NPC(mob_instance) && GET_MOB_VNUM(mob_instance) == qm_vnum)
        {
          room_rnum mob_room = IN_ROOM(mob_instance);
          if (mob_room != NOWHERE)
            qm_room = world[mob_room].name;
          break;
        }
      }
    }

    int min_level = (qrnum == NOTHING) ? 0 : QST_MINLEVEL(qrnum);

    snprintf(quest_name, sizeof(quest_name), "%s", qname);
    snprintf(quest_master, sizeof(quest_master), "%s", qm_name);
    snprintf(quest_location, sizeof(quest_location), "%s", qm_room);
    strip_colors(quest_name);
    strip_colors(quest_master);
    strip_colors(quest_location);
    send_to_char(ch, "%2d) [#%6d] %-42.42s | %-25.25s | %-30.30s | %7d | %s %s\r\n", next_quest_pos,
                 next_quest_vnum, quest_name, quest_master, quest_location, min_level, "Next",
                 "===>");
  }

  /* For non-staff: show current quest (accepted but not complete) if it exists */
  if (!is_staff && current_quest_vnum != -1)
  {
    qst_rnum qrnum = real_quest(current_quest_vnum);
    const char *qname =
        (qrnum == NOTHING || !QST_NAME(qrnum)) ? "(missing quest)" : QST_NAME(qrnum);
    mob_vnum qm_vnum = (qrnum == NOTHING) ? NOBODY : QST_MASTER(qrnum);
    const char *qm_name = (qm_vnum == NOBODY || real_mobile(qm_vnum) == NOBODY)
                              ? "(no master)"
                              : GET_NAME(&mob_proto[real_mobile(qm_vnum)]);

    /* Find the quest master's room */
    const char *qm_room = "(not found)";
    if (qm_vnum != NOBODY && real_mobile(qm_vnum) != NOBODY)
    {
      struct char_data *mob_instance;
      for (mob_instance = character_list; mob_instance; mob_instance = mob_instance->next)
      {
        if (IS_NPC(mob_instance) && GET_MOB_VNUM(mob_instance) == qm_vnum)
        {
          room_rnum mob_room = IN_ROOM(mob_instance);
          if (mob_room != NOWHERE)
            qm_room = world[mob_room].name;
          break;
        }
      }
    }

    int min_level = (qrnum == NOTHING) ? 0 : QST_MINLEVEL(qrnum);

    snprintf(quest_name, sizeof(quest_name), "%s", qname);
    snprintf(quest_master, sizeof(quest_master), "%s", qm_name);
    snprintf(quest_location, sizeof(quest_location), "%s", qm_room);
    strip_colors(quest_name);
    strip_colors(quest_master);
    strip_colors(quest_location);
    send_to_char(ch, "%2d) [#%6d] %-42.42s | %-25.25s | %-30.30s | %7d | %s\r\n", current_quest_pos,
                 current_quest_vnum, quest_name, quest_master, quest_location, min_level,
                 "Current");
  }

  if ((current_quest_vnum != -1 || next_quest_vnum != -1) && (!is_staff))
    send_to_char(ch, "\r\n");

  bool any = FALSE;
  int quest_count = 0;

  while ((row = mysql_fetch_row(result)))
  {
    int pos = row[0] ? parse_int(row[0]) : 0;
    int qvnum = row[1] ? parse_int(row[1]) : 0;

    /* Skip the current and next quests in the reverse display since we showed them at top */
    if (!is_staff && (qvnum == current_quest_vnum || qvnum == next_quest_vnum))
      continue;

    qst_rnum qrnum = real_quest(qvnum);
    bool completed = is_complete(ch, qvnum);

    /* For non-staff, only show completed quests */
    if (!is_staff && !completed)
      continue;

    any = TRUE;

    /* Apply limit if specified (0 means no limit) */
    if (limit > 0 && quest_count >= limit)
      continue;

    quest_count++;

    const char *qname =
        (qrnum == NOTHING || !QST_NAME(qrnum)) ? "(missing quest)" : QST_NAME(qrnum);
    mob_vnum qm_vnum = (qrnum == NOTHING) ? NOBODY : QST_MASTER(qrnum);
    const char *qm_name = (qm_vnum == NOBODY || real_mobile(qm_vnum) == NOBODY)
                              ? "(no master)"
                              : GET_NAME(&mob_proto[real_mobile(qm_vnum)]);

    /* Find the quest master's room */
    const char *qm_room = "(not found)";
    if (qm_vnum != NOBODY && real_mobile(qm_vnum) != NOBODY)
    {
      struct char_data *mob_instance;
      for (mob_instance = character_list; mob_instance; mob_instance = mob_instance->next)
      {
        if (IS_NPC(mob_instance) && GET_MOB_VNUM(mob_instance) == qm_vnum)
        {
          room_rnum mob_room = IN_ROOM(mob_instance);
          if (mob_room != NOWHERE)
            qm_room = world[mob_room].name;
          break;
        }
      }
    }

    int min_level = (qrnum == NOTHING) ? 0 : QST_MINLEVEL(qrnum);

    snprintf(quest_name, sizeof(quest_name), "%s", qname);
    snprintf(quest_master, sizeof(quest_master), "%s", qm_name);
    snprintf(quest_location, sizeof(quest_location), "%s", qm_room);

    strip_colors(quest_name);
    strip_colors(quest_master);
    strip_colors(quest_location);

    send_to_char(ch, "%2d) [#%6d] %-42.42s | %-25.25s | %-30.30s | %7d | %s\r\n", pos, qvnum,
                 quest_name, quest_master, quest_location, min_level,
                 completed ? "Completed" : "Not completed");
  }
  draw_line(ch, 145, '-', '-');

  if (!any && (!is_staff || (current_quest_vnum == -1 && next_quest_vnum == -1)))
    send_to_char(ch, "(No quests have been added yet.)\r\n");
  else if (limit > 0 &&
           quest_count <
               total_quests_value -
                   ((!is_staff && (current_quest_vnum != -1 || next_quest_vnum != -1)) ? 1 : 0))
    send_to_char(ch,
                 "\r\nShowing latest %d quest%s. Use 'questline show %d <number>' or 'questline "
                 "show %d all' to see more.\r\n",
                 quest_count, quest_count == 1 ? "" : "s", quest_line_id, quest_line_id);

  mysql_free_result(result);
}

static void questline_create(struct char_data *ch, const char *name, const char *description)
{
  char query[MAX_STRING_LENGTH];
  char *esc_name = mysql_escape_string_alloc(conn, name);
  char *esc_desc = mysql_escape_string_alloc(conn, description ? description : "");
  char *esc_creator = mysql_escape_string_alloc(conn, GET_NAME(ch));

  snprintf(query, sizeof(query),
           "INSERT INTO quest_lines (name, description, created_by) VALUES ('%s', '%s', '%s')",
           esc_name, esc_desc, esc_creator);

  if (mysql_query_safe(conn, query))
  {
    send_to_char(ch, "Could not create quest line (database error).\r\n");
  }
  else
  {
    send_to_char(ch, "Quest line created.\r\n");
  }

  if (esc_name)
    free(esc_name);
  if (esc_desc)
    free(esc_desc);
  if (esc_creator)
    free(esc_creator);
}

static void questline_insert_step(struct char_data *ch, int quest_line_id, int quest_vnum,
                                  int position)
{
  char query[MAX_STRING_LENGTH];
  int max_pos = questline_max_position(quest_line_id);

  if (position <= 0 || position > max_pos + 1)
    position = max_pos + 1;

  /* shift existing steps down if inserting into the middle */
  snprintf(query, sizeof(query),
           "UPDATE quest_line_steps SET position = position + 1 "
           "WHERE quest_line_id = %d AND position >= %d",
           quest_line_id, position);
  mysql_query_safe(conn, query);

  snprintf(query, sizeof(query),
           "INSERT INTO quest_line_steps (quest_line_id, position, quest_vnum) "
           "VALUES (%d, %d, %d)",
           quest_line_id, position, quest_vnum);

  if (mysql_query_safe(conn, query))
    send_to_char(ch, "Could not add quest %d to quest line %d.\r\n", quest_vnum, quest_line_id);
  else
    send_to_char(ch, "Added quest %d at position %d.\r\n", quest_vnum, position);
}

static void questline_remove_step(struct char_data *ch, int quest_line_id, int position)
{
  char query[MAX_STRING_LENGTH];

  snprintf(query, sizeof(query),
           "DELETE FROM quest_line_steps WHERE quest_line_id = %d AND position = %d", quest_line_id,
           position);

  if (mysql_query_safe(conn, query))
  {
    send_to_char(ch, "Could not remove position %d from quest line %d.\r\n", position,
                 quest_line_id);
    return;
  }

  /* compress positions after removal */
  snprintf(query, sizeof(query),
           "UPDATE quest_line_steps SET position = position - 1 "
           "WHERE quest_line_id = %d AND position > %d",
           quest_line_id, position);
  mysql_query_safe(conn, query);

  send_to_char(ch, "Removed position %d from quest line %d.\r\n", position, quest_line_id);
}

static void questline_move_step(struct char_data *ch, int quest_line_id, int from_pos, int to_pos)
{
  char query[MAX_STRING_LENGTH];

  if (from_pos == to_pos)
  {
    send_to_char(ch, "Positions are the same; nothing to move.\r\n");
    return;
  }

  /* temporarily park the moving row */
  snprintf(query, sizeof(query),
           "UPDATE quest_line_steps SET position = -1 WHERE quest_line_id = %d AND position = %d",
           quest_line_id, from_pos);

  if (mysql_query_safe(conn, query) || mysql_affected_rows(conn) == 0)
  {
    send_to_char(ch, "No step found at position %d.\r\n", from_pos);
    return;
  }

  if (from_pos < to_pos)
  {
    snprintf(query, sizeof(query),
             "UPDATE quest_line_steps SET position = position - 1 "
             "WHERE quest_line_id = %d AND position > %d AND position <= %d",
             quest_line_id, from_pos, to_pos);
    mysql_query_safe(conn, query);
  }
  else
  {
    snprintf(query, sizeof(query),
             "UPDATE quest_line_steps SET position = position + 1 "
             "WHERE quest_line_id = %d AND position >= %d AND position < %d",
             quest_line_id, to_pos, from_pos);
    mysql_query_safe(conn, query);
  }

  snprintf(query, sizeof(query),
           "UPDATE quest_line_steps SET position = %d WHERE quest_line_id = %d AND position = -1",
           to_pos, quest_line_id);
  mysql_query_safe(conn, query);

  send_to_char(ch, "Moved step from %d to %d.\r\n", from_pos, to_pos);
}

static void questline_delete(struct char_data *ch, int quest_line_id)
{
  char query[256];
  snprintf(query, sizeof(query), "DELETE FROM quest_lines WHERE id = %d", quest_line_id);

  if (mysql_query_safe(conn, query))
    send_to_char(ch, "Could not delete quest line %d.\r\n", quest_line_id);
  else
    send_to_char(ch, "Deleted quest line %d.\r\n", quest_line_id);
}

static void questline_rename(struct char_data *ch, int quest_line_id, const char *new_name)
{
  char query[MAX_STRING_LENGTH];
  char *esc = mysql_escape_string_alloc(conn, new_name);
  snprintf(query, sizeof(query), "UPDATE quest_lines SET name = '%s' WHERE id = %d", esc,
           quest_line_id);

  if (mysql_query_safe(conn, query))
    send_to_char(ch, "Could not rename quest line %d.\r\n", quest_line_id);
  else
    send_to_char(ch, "Renamed quest line %d.\r\n", quest_line_id);

  if (esc)
    free(esc);
}

ACMDU(do_questline)
{
  char subcmd_s[MAX_INPUT_LENGTH] = {'\0'};
  char arg1[MAX_INPUT_LENGTH] = {'\0'};
  char arg2[MAX_INPUT_LENGTH] = {'\0'};
  char arg3[MAX_STRING_LENGTH] = {'\0'};
  char remainder[MAX_INPUT_LENGTH] = {'\0'};

  /* parse arguments */
  half_chop(argument, subcmd_s, remainder);

  if (!*subcmd_s)
  {
    send_to_char(
        ch,
        "Usage:\r\n"
        "questline list\r\n"
        "questline show <id> [<number>|all]  (defaults to 10 quests, shows in reverse order)\r\n"
        "questline create <name> [desc]\r\n"
        "questline add <id> <quest_vnum> [position]\r\n"
        "questline remove <id> <position>\r\n"
        "questline move <id> <from> <to>\r\n"
        "questline rename <id> <new name>\r\n"
        "questline delete <id>\r\n");

    return;
  }

  if (!questline_mysql_ready(ch))
    return;

  /* Player-visible commands */
  if (!str_cmp(subcmd_s, "list"))
  {
    questline_list(ch);
    return;
  }
  else if (!str_cmp(subcmd_s, "show") || !str_cmp(subcmd_s, "view"))
  {
    two_arguments(remainder, arg1, sizeof(arg1), arg2, sizeof(arg2));
    if (!*arg1)
    {
      send_to_char(ch, "Usage: questline show <id> [<number>|all]\r\n");
      send_to_char(ch, "  <id>       - The questline ID to display\r\n");
      send_to_char(ch, "  <number>   - Number of quests to show (default: 10)\r\n");
      send_to_char(ch, "  all        - Show all quests in the questline\r\n");
      return;
    }

    int limit = 10; /* default limit */
    if (*arg2)
    {
      if (!str_cmp(arg2, "all"))
        limit = 0; /* 0 means no limit */
      else
        limit = parse_int(arg2);
    }

    questline_show(ch, parse_int(arg1), limit);
    return;
  }

  /* Builder/admin commands (level 32+) */
  if (GET_LEVEL(ch) < 32)
  {
    send_to_char(ch, "You do not have access to quest line editing.\r\n");
    return;
  }

  if (!str_cmp(subcmd_s, "create"))
  {
    half_chop(remainder, arg1, arg3);
    if (!*arg1)
    {
      send_to_char(ch, "Usage: questline create <name> [description]\r\n");
      return;
    }
    questline_create(ch, arg1, arg3);
  }
  else if (!str_cmp(subcmd_s, "add"))
  {
    three_arguments(remainder, arg1, sizeof(arg1), arg2, sizeof(arg2), arg3, sizeof(arg3));
    if (!*arg1 || !*arg2)
    {
      send_to_char(ch, "Usage: questline add <line_id> <quest_vnum> [position]\r\n");
      return;
    }

    int line_id = parse_int(arg1);
    int quest_vnum = parse_int(arg2);
    int position = *arg3 ? parse_int(arg3) : 0;
    qst_rnum qrnum = real_quest(quest_vnum);
    if (qrnum == NOTHING)
    {
      send_to_char(ch, "Quest vnum %d does not exist.\r\n", quest_vnum);
      return;
    }
    questline_insert_step(ch, line_id, quest_vnum, position);
  }
  else if (!str_cmp(subcmd_s, "remove"))
  {
    two_arguments(remainder, arg1, sizeof(arg1), arg2, sizeof(arg2));
    if (!*arg1 || !*arg2)
    {
      send_to_char(ch, "Usage: questline remove <line_id> <position>\r\n");
      return;
    }
    questline_remove_step(ch, parse_int(arg1), parse_int(arg2));
  }
  else if (!str_cmp(subcmd_s, "move"))
  {
    three_arguments(remainder, arg1, sizeof(arg1), arg2, sizeof(arg2), arg3, sizeof(arg3));
    if (!*arg1 || !*arg2 || !*arg3)
    {
      send_to_char(ch, "Usage: questline move <line_id> <from> <to>\r\n");
      return;
    }
    questline_move_step(ch, parse_int(arg1), parse_int(arg2), parse_int(arg3));
  }
  else if (!str_cmp(subcmd_s, "rename"))
  {
    half_chop(remainder, arg1, arg2);
    if (!*arg1 || !*arg2)
    {
      send_to_char(ch, "Usage: questline rename <line_id> <new name>\r\n");
      return;
    }
    questline_rename(ch, parse_int(arg1), arg2);
  }
  else if (!str_cmp(subcmd_s, "delete"))
  {
    one_argument(remainder, arg1, sizeof(arg1));
    if (!*arg1)
    {
      send_to_char(ch, "Usage: questline delete <line_id>\r\n");
      return;
    }
    questline_delete(ch, parse_int(arg1));
  }
  else
  {
    send_to_char(ch, "Unknown questline subcommand.\r\n");
  }
}

/* with a given object vnum, finds references to quests in game */
ACMD(do_aqref)
{
  bool found = FALSE;
  obj_vnum vnum = 0;
  obj_rnum real_num = 0;
  qst_rnum i = 0;
  char buf[MAX_INPUT_LENGTH] = {'\0'};

  one_argument(argument, buf, sizeof(buf));

  if (!*buf)
  {
    send_to_char(ch, "aqref what object?\r\n");
    return;
  }

  vnum = parse_int(buf);
  real_num = real_object(vnum);

  if (real_num == NOTHING)
  {
    send_to_char(ch, "\tRNo such object!\tn\r\n");
    return;
  }

  if (GET_LEVEL(ch) < LVL_IMMORT)
  {
    snprintf(buf, sizeof(buf), "(GC) %s did a reference check for (%" PRI_IDX ").", GET_NAME(ch),
             vnum);
    log("%s", buf);
    return;
  }

  if (!aquest_table)
  {
    send_to_char(ch, "\tRNo aquest_table!\tn\r\n");
    return;
  }

  for (i = 0; i < total_quests; i++)
  {
    if (QST_OBJ(i) && QST_OBJ(i) == vnum)
    {
      found = TRUE;
      send_to_char(ch,
                   "(%" PRI_IDX ") \tCREWARD\tn %s (\tW%" PRI_IDX "\tn) from %s (\tW%" PRI_IDX
                   "\tn)\r\n",
                   QST_NUM(i), obj_proto[real_num].short_description, vnum,
                   mob_proto[real_mobile(QST_MASTER(i))].player.short_descr, QST_MASTER(i));
    }

    if ((QST_TYPE(i) == AQ_OBJ_FIND) && QST_TARGET(i) > 0 && (obj_vnum)QST_TARGET(i) == vnum)
    {
      found = TRUE;
      send_to_char(
          ch, "(%" PRI_IDX ") \tCFIND\tn %s (\tW%" PRI_IDX "\tn) for %s (\tW%" PRI_IDX "\tn)\r\n",
          QST_NUM(i), obj_proto[real_num].short_description, vnum,
          mob_proto[real_mobile(QST_MASTER(i))].player.short_descr, QST_MASTER(i));
    }

    if ((QST_TYPE(i) == AQ_OBJ_RETURN) && QST_TARGET(i) > 0 && (obj_vnum)QST_TARGET(i) == vnum)
    {
      found = TRUE;
      send_to_char(
          ch, "(%" PRI_IDX ") \tCRETURN\tn %s (\tW%" PRI_IDX "\tn) to %s (\tW%" PRI_IDX "\tn)\r\n",
          QST_NUM(i), obj_proto[real_num].short_description, vnum,
          mob_proto[real_mobile(QST_MASTER(i))].player.short_descr, QST_MASTER(i));
    }
  }

  if (!found)
  {
    send_to_char(ch, "\tRThat object is not used in any quests!\tn\r\n");
  }

  return;
}

/* here is the mobile-spec proc for the quest master */
SPECIAL(questmaster)
{
  qst_rnum rnum;
  char arg1[MAX_INPUT_LENGTH] = {'\0'}, arg2[MAX_INPUT_LENGTH] = {'\0'};
  int tp;
  struct char_data *qm = (struct char_data *)me;

  /* check that qm mob has quests assigned */
  for (rnum = 0; (rnum < total_quests && QST_MASTER(rnum) != GET_MOB_VNUM(qm)); rnum++)
    ;
  if (rnum >= total_quests)
    /* NOLINTNEXTLINE(bugprone-branch-clone) -- the secondary proc needs a valid rnum first */
    return FALSE; /* No quests for this mob */
  else if (spec_gateway_quest_secondary(QST_FUNC(rnum), ch, me, cmd, argument))
    return TRUE; /* The secondary spec proc handled this command */
  else if (CMD_IS("quest"))
  {
    two_arguments(argument, arg1, sizeof(arg1), arg2, sizeof(arg2));
    if (!*arg1 || ((tp = search_block(arg1, quest_cmd, FALSE)) == -1))
      return FALSE;
    else
    {
      switch (tp)
      {
      case SCMD_QUEST_LIST:
        if (!*arg2)
          quest_show(ch, GET_MOB_VNUM(qm));
        else
          quest_list(ch, qm, arg2);
        break;
      case SCMD_QUEST_JOIN:
        quest_join(ch, qm, arg2);
        break;
      default:
        return FALSE; /* fall through to the do_quest command processor */
      } /* switch on subcmd number */
      return TRUE;
    }
  }
  else
  {
    return FALSE; /* not a questmaster command */
  }
}

bool is_dialogue_quest_failed(struct char_data *ch, qst_vnum q_vnum)
{
  if (!ch)
  {
    return false;
  }

  if (q_vnum <= 0)
  {
    return false;
  }

  qst_rnum q_rnum;
  int i = 0;
  bool failed = false;

  if ((q_rnum = real_quest(q_vnum)) == NOTHING)
  {
    return false;
  }

  if (QST_TYPE(q_rnum) != AQ_DIALOGUE)
  {
    return false;
  }

  /* If the alternative quest is already completed, treat the dialogue quest
   * as resolved and clear any lingering failure flag. */
  qst_vnum alt_vnum = aquest_table[q_rnum].dialogue_alternative_quest;
  if (alt_vnum > 0 && is_complete(ch, alt_vnum))
  {
    set_dialogue_quest_succeeded(ch, q_vnum);
    return false;
  }

  for (i = 0; i < 100; i++)
  {
    if (ch->player_specials->saved.failed_dialogue_quests[i] >= 0 &&
        (qst_vnum)ch->player_specials->saved.failed_dialogue_quests[i] == q_vnum)
    {
      failed = true;
      break;
    }
  }

  return failed;
}

void set_dialogue_quest_failed(struct char_data *ch, qst_vnum q_vnum)
{
  if (!ch)
  {
    return;
  }
  if (q_vnum <= 0)
  {
    return;
  }

  qst_rnum q_rnum;
  int i = 0;

  if ((q_rnum = real_quest(q_vnum)) == NOTHING)
  {
    return;
  }

  if (QST_TYPE(q_rnum) != AQ_DIALOGUE)
  {
    return;
  }

  for (i = 0; i < 100; i++)
  {
    if (ch->player_specials->saved.failed_dialogue_quests[i] == 0)
    {
      ch->player_specials->saved.failed_dialogue_quests[i] = q_vnum;
      break;
    }
  }
}

void set_dialogue_quest_succeeded(struct char_data *ch, qst_vnum q_vnum)
{
  if (!ch)
    return;
  if (q_vnum <= 0)
    return;

  qst_rnum q_rnum;
  int i = 0;

  if ((q_rnum = real_quest(q_vnum)) == NOTHING)
    return;

  if (QST_TYPE(q_rnum) != AQ_DIALOGUE)
    return;

  for (i = 0; i < 100; i++)
  {
    if (ch->player_specials->saved.failed_dialogue_quests[i] >= 0 &&
        (qst_vnum)ch->player_specials->saved.failed_dialogue_quests[i] == q_vnum)
    {
      ch->player_specials->saved.failed_dialogue_quests[i] = 0;
      break;
    }
  }
}

bool is_dialogue_alternative_quest(qst_vnum vnum)
{
  qst_rnum rnum = 0;

  if (!aquest_table)
    return false;

  for (rnum = 0; rnum < total_quests; rnum++)
  {
    if (aquest_table[rnum].dialogue_alternative_quest == vnum)
      return true;
  }
  return false;
}

qst_rnum get_dialogue_alternative_quest_rnum(qst_vnum dialogue_quest)
{
  qst_rnum rnum = 0;

  if (!aquest_table)
    return NOTHING;

  for (rnum = 0; rnum < total_quests; rnum++)
  {
    if (aquest_table[rnum].dialogue_alternative_quest == dialogue_quest)
    {
      return rnum;
    }
  }
  return NOTHING;
}

bool has_duplicate_quest(struct char_data *ch)
{
  int i = 0, j = 0;
  bool duplicate = false;

  for (i = 0; i < MAX_CURRENT_QUESTS; i++)
  {
    if (GET_QUEST(ch, i) == (int)NOTHING)
      continue;
    for (j = i + 1; j < MAX_CURRENT_QUESTS; j++)
    {
      if (real_quest(GET_QUEST(ch, i)) == NOTHING)
        continue;
      if (real_quest(GET_QUEST(ch, j)) == NOTHING)
        continue;
      if (real_quest(GET_QUEST(ch, i)) == real_quest(GET_QUEST(ch, j)))
      {
        duplicate = true;
      }
    }
  }
  return duplicate;
}

void remove_duplicate_quests(struct char_data *ch)
{
  int i = 0, j = 0;

  for (i = 0; i < MAX_CURRENT_QUESTS; i++)
  {
    if (GET_QUEST(ch, i) == (int)NOTHING)
      continue;
    for (j = i + 1; j < MAX_CURRENT_QUESTS; j++)
    {
      if (j >= MAX_CURRENT_QUESTS)
        break;
      if (real_quest(GET_QUEST(ch, i)) == NOTHING)
        continue;
      if (real_quest(GET_QUEST(ch, j)) == NOTHING)
        continue;
      if (real_quest(GET_QUEST(ch, i)) == real_quest(GET_QUEST(ch, j)))
      {
        clear_quest(ch, i);
      }
    }
  }
}

/* EOF */

/* Reward checks run only on the final committed state. Consumers must resolve
 * again after another handler or a reward has had an opportunity to extract. */
static void quest_committed_movement(const struct domain_event_context *context, void *data)
{
  const struct domain_character_moved *event = context->payload;
  const int types[] = {AQ_ROOM_FIND, AQ_WILD_FIND, AQ_MOB_FIND, AQ_HOUSE_FIND};
  struct char_data *ch;
  size_t i;

  (void)data;
  for (i = 0; i < sizeof(types) / sizeof(types[0]); i++)
  {
    ch = domain_event_world_resolve_character(event->character);
    if (ch == NULL || IS_NPC(ch) || IN_ROOM(ch) == NOWHERE ||
        !domain_entity_handle_equal(domain_event_room_handle(IN_ROOM(ch)), event->to_room))
      return;
    autoquest_trigger_check(ch, NULL, NULL, 0, types[i]);
  }
}

static void quest_committed_transfer(const struct domain_event_context *context, void *data)
{
  const struct domain_object_moved *event = context->payload;
  struct char_data *receiver, *actor;
  struct obj_data *object;

  (void)data;
  if (event->destination.kind != DOMAIN_HOLDER_INVENTORY &&
      event->destination.kind != DOMAIN_HOLDER_BAG)
    return;
  receiver = domain_event_world_resolve_character(event->destination.entity);
  object = domain_event_world_resolve_object(event->object);
  if (receiver == NULL || object == NULL)
    return;
  if (event->destination.kind == DOMAIN_HOLDER_INVENTORY && object->carried_by != receiver)
    return;
  if (event->destination.kind == DOMAIN_HOLDER_BAG &&
      (!domain_entity_handle_equal(object->transfer_bag.entity, event->destination.entity) ||
       object->transfer_bag.slot != event->destination.slot))
    return;
  if (!IS_NPC(receiver))
  {
    autoquest_trigger_check(receiver, NULL, object, 0, AQ_OBJ_FIND);
    return;
  }
  actor = domain_event_world_resolve_character(event->actor);
  if (event->destination.kind == DOMAIN_HOLDER_INVENTORY &&
      event->source.kind == DOMAIN_HOLDER_INVENTORY && actor != NULL && !IS_NPC(actor) &&
      domain_entity_handle_equal(event->source.entity, event->actor))
    autoquest_trigger_check(actor, receiver, object, 0, AQ_OBJ_RETURN);
}

static void quest_committed_resolution(const struct domain_event_context *context, void *data)
{
  const struct domain_character_resolved *event = context->payload;
  struct char_data *actor, *target;

  (void)data;
  actor = domain_event_world_resolve_character(event->actor);
  target = domain_event_world_resolve_character(event->target);
  if (actor == NULL || target == NULL || IS_NPC(actor) || !IS_NPC(target) ||
      IN_ROOM(actor) == NOWHERE || IN_ROOM(actor) != IN_ROOM(target) ||
      !domain_entity_handle_equal(domain_event_room_handle(IN_ROOM(actor)), event->room))
    return;
  autoquest_trigger_check(actor, target, NULL, event->kind, AQ_MOB_RESOLVE);
  if (event->kind == DOMAIN_CHARACTER_RESOLUTION_NEGOTIATED)
    autoquest_trigger_check(actor, target, NULL, event->kind, AQ_DIALOGUE);
}

static void quest_committed_skill(const struct domain_event_context *context, void *data)
{
  const struct domain_skill_resolved *event = context->payload;
  struct char_data *actor;

  (void)data;
  if (!event->succeeded)
    return;
  actor = domain_event_world_resolve_character(event->actor);
  if (actor == NULL || IS_NPC(actor) || IN_ROOM(actor) == NOWHERE ||
      !domain_entity_handle_equal(domain_event_room_handle(IN_ROOM(actor)), event->room))
    return;
  autoquest_trigger_check(actor, NULL, NULL, event->ability, AQ_SKILL_SUCCESS);
}

static void quest_perceived_phenomenon(const struct domain_event_context *context, void *data)
{
  const struct domain_phenomenon_perceived *event = context->payload;
  struct char_data *observer;

  (void)data;
  observer = domain_event_world_resolve_character(event->observer);
  if (observer == NULL || IS_NPC(observer) || event->senses == 0U)
    return;
  autoquest_trigger_check(observer, NULL, NULL, event->kind, AQ_WITNESS_PHENOMENON);
}

bool quest_has_active_witness_objective(struct char_data *ch,
                                        enum domain_world_phenomenon_kind kind)
{
  qst_rnum rnum;
  int index;

  if (ch == NULL || IS_NPC(ch) || ch->player_specials == NULL || aquest_table == NULL ||
      kind <= DOMAIN_PHENOMENON_UNSPECIFIED)
    return false;
  for (index = 0; index < MAX_CURRENT_QUESTS; index++)
  {
    if (GET_QUEST(ch, index) == (int)NOTHING)
      continue;
    rnum = real_quest(GET_QUEST(ch, index));
    if (rnum != NOTHING && QST_TYPE(rnum) == AQ_WITNESS_PHENOMENON && QST_TARGET(rnum) == (int)kind)
      return true;
  }
  return false;
}

enum domain_event_status quest_register_commit_handlers(struct domain_event_bus *bus)
{
  const struct domain_event_handler_config handlers[] = {
      {DOMAIN_EVENT_CHARACTER_MOVED, "quest.committed-location", 80, quest_committed_movement,
       NULL},
      {DOMAIN_EVENT_OBJECT_MOVED, "quest.committed-transfer", 80, quest_committed_transfer, NULL},
      {DOMAIN_EVENT_CHARACTER_RESOLVED, "quest.committed-resolution", 80,
       quest_committed_resolution, NULL},
      {DOMAIN_EVENT_SKILL_RESOLVED, "quest.committed-skill", 80, quest_committed_skill, NULL},
      {DOMAIN_EVENT_PHENOMENON_PERCEIVED, "quest.perceived-phenomenon", 80,
       quest_perceived_phenomenon, NULL}};
  enum domain_event_status status;
  size_t i;

  for (i = 0; i < sizeof(handlers) / sizeof(handlers[0]); i++)
  {
    status = domain_event_register_handler(bus, &handlers[i]);
    if (status != DOMAIN_EVENT_OK)
      return status;
  }
  return DOMAIN_EVENT_OK;
}
