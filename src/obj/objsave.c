/**************************************************************************
 *  File: objsave.c                                    Part of LuminariMUD *
 *  Usage: loading/saving player objects for rent and crash-save           *
 *                                                                         *
 *  All rights reserved.  See license for complete information.            *
 *                                                                         *
 *  Copyright (C) 1993, 94 by the Trustees of the Johns Hopkins University *
 *  CircleMUD is based on DikuMUD, Copyright (C) 1990, 1991.               *
 **************************************************************************/

#include "conf.h"
#include "core/sysdep.h"
#include "core/structs.h"
#include "core/utils.h"
#include "core/comm.h"
#include "core/handler.h"
#include "character/rewards.h"
#include "events/domain_object_transfer.h"
#include "core/db.h"
#include "core/interpreter.h"
#include "magic/spells.h"
#include "act/act.h"
#include "character/class.h"
#include "config/config.h"
#include "core/modify.h"
#include "olc/genolc.h" /* for strip_cr and sprintascii */
#include "craft/craft.h"
#include "combat/spec_abilities.h"
#include "spec_artifacts.h"
#include "objsave.h"
#include "core/perfmon.h"
#include "events/point_update_periodic.h"
#include "character/race.h"

#define OBJSAVE_DB 1

#ifdef OBJSAVE_DB
#include "database/mysql.h"
#include "events/domain_event_world.h"
#include <openssl/rand.h>
#endif

/* these factors should be unique integers */
#define RENT_FACTOR 1
#define CRYO_FACTOR 4

#define LOC_INVENTORY 0
#define MAX_BAG_ROWS 5

/* A saved object's record in player_save_objs, house_data and
 * player_save_objs_sheathed. The writers reserve space for the spellbook,
 * all special abilities and the activation after extra descriptions. An
 * extra description that will not fit is omitted whole; an ability list
 * that exceeds the remaining record fails the save instead of truncating it.
 * Single-line fields are cut at 4,088 bytes of text. The live serialized_obj
 * columns are BLOBs: 65,535 bytes. */
#define OBJSAVE_RECORD_SIZE 36767
#define OBJSAVE_LINE_SIZE 4096
/* Tag, two header integers, five per slot, newline and terminator. */
#define GEAR_SPELL_RECORD_SIZE (8 + (2 + 5 * MAX_WEAPON_SPELLS) * 12)
#define IMBUE_RECEIPT_BYTES 16

struct objsave_gear_imbue
{
  struct domain_entity_handle target;
  struct domain_entity_handle essence;
  struct weapon_spells original;
  enum gear_spell_source original_source;
  char receipt[2 * IMBUE_RECEIPT_BYTES + 1];
  char mirror_path[MAX_INPUT_LENGTH];
};

/* A pet's objects use the same records in pet_save_objs. A pet save is all
 * or nothing: a string or list that overfills a record fails the save. */
#define PET_OBJECT_BUFFER_SIZE OBJSAVE_RECORD_SIZE

/* local functions */
static int Crash_save(struct obj_data *obj, struct char_data *ch, FILE *fp, int location);
static int Crash_save_bags(struct char_data *ch, FILE *fp);
static void Crash_extract_norent_eq(struct char_data *ch);
static void auto_equip(struct char_data *ch, struct obj_data *obj, int location);
static int Crash_offer_rent(struct char_data *ch, struct char_data *receptionist, int display,
                            int factor);
static int Crash_report_unrentables(struct char_data *ch, struct char_data *recep,
                                    struct obj_data *obj);
static void Crash_report_rent(struct char_data *ch, struct char_data *recep, struct obj_data *obj,
                              long *cost, long *nitems, int display, int factor);
static int gen_receptionist(struct char_data *ch, struct char_data *recep, int cmd, char *arg,
                            int mode);
static void Crash_rent_deadline(struct char_data *ch, struct char_data *recep, long cost);
static void Crash_restore_weight(struct obj_data *obj);
static void Crash_extract_objs(struct obj_data *obj);
static void Crash_extract_objs_recursive(struct obj_data *obj);
static int Crash_is_unrentable(struct obj_data *obj);
static void Crash_extract_norents(struct obj_data *obj);
static void Crash_extract_expensive(struct obj_data *obj);
static void Crash_calculate_rent(struct obj_data *obj, int *cost);
static int Crash_load_objs(struct char_data *ch);
static int handle_obj(struct obj_data *obj, struct char_data *ch, int locate,
                      struct obj_data **cont_rows);
static int crash_restore_records(struct char_data *ch, obj_save_data *loaded,
                                 struct obj_data **cont_row, bool load_sheaths);
static int objsave_save_obj_record_internal(struct obj_data *obj, struct char_data *ch,
                                            room_vnum house_vnum, FILE *fp, int locate,
                                            bool persist_database);
static int objsave_write_rentcode(FILE *fl, int rentcode, int cost_per_day, struct char_data *ch,
                                  const char *receipt);
static bool objsave_read_special_ability(struct obj_data *obj, const char *line, bool append);
static int Crash_save_pet(struct obj_data *obj, struct char_data *ch, struct char_data *owner,
                          long int pet_idnum, int location);
int objsave_save_obj_record_db_pet(struct obj_data *obj, struct char_data *ch,
                                   struct char_data *owner, long int pet_idnum, int locate);
static obj_save_data *objsave_parse_objects_db_pet(struct char_data *owner, long int pet_idnum,
                                                   enum pet_object_load_status *status);
static void log_pet_object_failure(const char *operation, struct char_data *owner,
                                   long int pet_idnum, int obj_vnum, unsigned int error_code,
                                   const char *detail);
obj_save_data *objsave_parse_objects_db_sheath(char *name, long int sheath_idnum, int sheath_slot,
                                               struct obj_data *sheath);

/* Old rows override one prototype ability; complete-list rows append each
 * saved ability in order after the marker has cleared the prototype list. */
static bool objsave_read_special_ability(struct obj_data *obj, const char *line, bool append)
{
  struct obj_special_ability *ability;
  struct obj_special_ability **tail;
  int values[7];
  const char *word;
  size_t word_length;
  int consumed = -1;
  int fields = 0;

  if (obj != NULL && line != NULL)
    fields = strict_sscanf(line, "%d %d %d %d %d %d %d%n", &values[0], &values[1], &values[2],
                           &values[3], &values[4], &values[5], &values[6], &consumed);
  if (fields != 7 || consumed < 0)
  {
    log("SYSERR: Invalid SpAb record in object save data: %s", line ? line : "(null)");
    return false;
  }
  word = line + consumed;
  if (append)
  {
    /* The writer inserts one separator; the rest is the complete command. */
    if (*word == ' ')
      word++;
    else if (*word != '\0' && *word != '\r')
      return false;
    word_length = strcspn(word, "\r\n");
  }
  else
  {
    /* Old records used %127s, so preserve their one-word interpretation. */
    word += strspn(word, " \t\r\n");
    word_length = strcspn(word, " \t\r\n");
    if (word_length > 127)
      word_length = 127;
  }

  ability = NULL;
  if (append)
  {
    tail = &obj->special_abilities;
    while (*tail != NULL)
      tail = &(*tail)->next;
    CREATE(ability, struct obj_special_ability, 1);
    *tail = ability;
  }
  else
  {
    for (ability = obj->special_abilities; ability != NULL; ability = ability->next)
      if (ability->ability == values[0])
        break;
    if (ability == NULL)
      ability = obj->special_abilities;
    if (ability == NULL)
    {
      CREATE(ability, struct obj_special_ability, 1);
      obj->special_abilities = ability;
    }
    else if (ability->command_word != NULL)
      free(ability->command_word);
  }

  ability->ability = values[0];
  ability->level = values[1];
  ability->activation_method = values[2];
  ability->value[0] = values[3];
  ability->value[1] = values[4];
  ability->value[2] = values[5];
  ability->value[3] = values[6];
  ability->command_word = word_length > 0 ? strndup(word, word_length) : NULL;

  return true;
}

static int objsave_ability_count(const struct obj_data *obj)
{
  const struct obj_special_ability *ability;
  int count = 0;

  for (ability = obj->special_abilities; ability != NULL; ability = ability->next)
    count++;
  return count;
}

/* A count, including zero, distinguishes complete lists from old overrides. */
static bool objsave_begin_ability_list(struct obj_data *obj, const char *line, int *remaining)
{
  int count;

  if (obj == NULL || strict_sscanf(line, "%d", &count) != 1 || count < 0 || *remaining != -1)
    return false;
  free_obj_special_abilities(obj->special_abilities);
  obj->special_abilities = NULL;
  *remaining = count;
  return true;
}

static bool objsave_load_ability(struct obj_data *obj, const char *line, int *remaining)
{
  if (*remaining == 0)
    return false;
  if (!objsave_read_special_ability(obj, line, *remaining > 0))
    return false;
  if (*remaining > 0)
    (*remaining)--;
  return true;
}

int objsave_save_obj_record(struct obj_data *obj, struct char_data *ch, FILE *fp, int locate)
{
  return objsave_save_obj_record_internal(obj, ch, NOWHERE, fp, locate, TRUE);
}

int objsave_save_obj_record_db(struct obj_data *obj, struct char_data *ch, room_vnum house_vnum,
                               FILE *fp, int locate)
{
  return objsave_save_obj_record_internal(obj, ch, house_vnum, fp, locate, TRUE);
}

#ifdef OBJSAVE_DB
/* The room a record's extra descriptions must leave for the lines the writers
 * put after them: a spellbook, every special ability, and the activation. */
static size_t objsave_record_tail(const struct obj_data *obj)
{
  const struct obj_special_ability *ability;
  size_t size = (obj->sbinfo != NULL ? SPELLBOOK_SIZE * 32 : 0) + 32 +
                (obj->activate_spell[ACT_SPELL_SPELLNUM] > 0 ? 80 : 0);
  int length;

  for (ability = obj->special_abilities; ability != NULL; ability = ability->next)
  {
    length = snprintf(NULL, 0, "SpAb: %d %d %d %d %d %d %d %s\n", ability->ability, ability->level,
                      ability->activation_method, ability->value[0], ability->value[1],
                      ability->value[2], ability->value[3],
                      ability->command_word ? ability->command_word : "");
    if (length > 0)
      size += (size_t)MIN(length, OBJSAVE_LINE_SIZE - 1);
  }
  return size;
}

/* Append one extra description to an object's record; a '~' ends the keyword
 * and the description, as it does when they load. One that does not fit ahead
 * of the record's tail is left out whole: a record cut short would not load. */
static void objsave_append_extra_description(char *record, const struct obj_data *obj,
                                             const char *keyword, const char *description)
{
  size_t keyword_length = strcspn(keyword, "~");
  size_t description_length = strcspn(description, "~");
  size_t length = strlen(record);

  /* "EDes:\n", the keyword, "~\n", the description, "~\n" and the terminator. */
  if (length + keyword_length + description_length + 11 + objsave_record_tail(obj) >=
      OBJSAVE_RECORD_SIZE)
  {
    log("SYSERR: An extra description of object %d does not fit its saved record and is left "
        "out.",
        (int)GET_OBJ_VNUM(obj));
    return;
  }
  snprintf(record + length, OBJSAVE_RECORD_SIZE - length, "EDes:\n%.*s~\n%.*s~\n",
           (int)keyword_length, keyword, (int)description_length, description);
}
#endif

/* Parse a bounded list of integers without accepting partial tokens. */
static bool objsave_read_integers(const char *text, int *values, size_t minimum, size_t maximum)
{
  size_t count = 0;
  char *end;
  long value;

  memset(values, 0, maximum * sizeof(*values));
  while (*text)
  {
    while (isspace((unsigned char)*text))
      text++;
    if (*text == '\0')
      break;
    if (count == maximum)
      return false;
    errno = 0;
    value = strtol(text, &end, 10);
    if (end == text || errno == ERANGE || value < INT_MIN || value > INT_MAX ||
        (*end != '\0' && !isspace((unsigned char)*end)))
      return false;
    values[count++] = (int)value;
    text = end;
  }
  return count >= minimum;
}

/* A single optional line after the vnum preserves the complete override.
 * Inherited objects load their prototype's current values. A count of zero
 * records a deliberate removal, even if the prototype is currently blank. */
static void objsave_format_gear_spells(const struct obj_data *obj,
                                       char record[GEAR_SPELL_RECORD_SIZE])
{
  int count = 0, offset, slot;

  record[0] = '\0';
  if (obj->gear_spell_source == GEAR_SPELL_INHERITED)
    return;

  for (slot = 0; slot < MAX_WEAPON_SPELLS; slot++)
    if (GET_WEAPON_SPELL(obj, slot))
      count++;

  offset = snprintf_append(record, GEAR_SPELL_RECORD_SIZE, 0, "GSpL: %d %d",
                           (int)obj->gear_spell_source, count);
  for (slot = 0; slot < MAX_WEAPON_SPELLS; slot++)
  {
    const struct weapon_spells *row = &obj->wpn_spells[slot];

    if (row->spellnum)
      offset = snprintf_append(record, GEAR_SPELL_RECORD_SIZE, offset, " %d %d %d %d %d", slot + 1,
                               row->spellnum, row->level, row->percent, row->inCombat);
  }
  snprintf_append(record, GEAR_SPELL_RECORD_SIZE, offset, "\n");
}

static bool objsave_read_gear_spells(struct obj_data *obj, const char *text)
{
  struct weapon_spells rows[MAX_WEAPON_SPELLS] = {0};
  int values[2 + 5 * MAX_WEAPON_SPELLS];
  int source, count, previous_slot = 0;
  size_t expected;

  if (obj->gear_spell_source != GEAR_SPELL_INHERITED ||
      strict_sscanf(text, "%d %d", &source, &count) != 2 ||
      (source != GEAR_SPELL_OVERRIDE && source != GEAR_SPELL_CRAFTED) || count < 0 ||
      count > MAX_WEAPON_SPELLS || (source == GEAR_SPELL_CRAFTED && count != 1))
    return false;

  expected = 2 + 5 * (size_t)count;
  if (!objsave_read_integers(text, values, expected, expected))
    return false;

  for (int i = 0; i < count; i++)
  {
    const int *row = &values[2 + i * 5];
    int slot = row[0], spell = row[1], level = row[2], percent = row[3], mode = row[4];

    if (slot <= previous_slot || slot > MAX_WEAPON_SPELLS || spell <= 0 ||
        spell > TOP_SPELL_DEFINE || level < 0 || percent < 0 || percent > 100 ||
        (mode != GEAR_SPELL_PERIODIC && mode != GEAR_SPELL_ON_HIT))
      return false;
    if (source == GEAR_SPELL_CRAFTED &&
        (slot != 1 || spell >= NUM_SPELLS || spell_info[spell].name == NULL ||
         strcmp(spell_info[spell].name, unused_spellname) == 0 || level < 1 || percent < 1))
      return false;

    rows[slot - 1] = (struct weapon_spells){spell, level, percent, mode, 0};
    previous_slot = slot;
  }

  memcpy(obj->wpn_spells, rows, sizeof(rows));
  obj->gear_spell_source = (enum gear_spell_source)source;
  return true;
}

/* Writes one object record to FILE.  Old name: Obj_to_store() */

/* this function will basically check if an individual object has been modified
 from its default state, if so we write those modifications to file, otherwise
 the vnum is adequate
 *note: this returns 0 when the object's database row could not be written
 *
 * If the char_data struct is NULL, this function uses the house_vnum instead.
 * This is mostly for inserting into the database and is a terribly hacky way
 * to make this work. - Ornir

 * NB: Database saving is partially implemented. *

 */
static int objsave_save_obj_record_internal(struct obj_data *obj, struct char_data *ch,
                                            room_vnum house_vnum, FILE *fp, int locate,
                                            bool persist_database)
{
#ifdef OBJSAVE_DB
  static char ins_buf[OBJSAVE_RECORD_SIZE]; /* Serialized payload; bound separately from SQL. */
  static char line_buf[OBJSAVE_LINE_SIZE];  /* One line of it. */
#endif

  char gear_spell_record[GEAR_SPELL_RECORD_SIZE];
  int counter2, i = 0;
  struct extra_descr_data *ex_desc;
  char buf1[4096]; /* Reduced from MAX_STRING_LENGTH */
  struct obj_data *temp = NULL;
  struct obj_special_ability *specab = NULL;
#ifdef OBJSAVE_DB
  bool ability_lines_ok = true;
#endif

  /* load up the object */
  if (GET_OBJ_VNUM(obj) != NOTHING)
    temp = read_object(GET_OBJ_VNUM(obj), VIRTUAL);
  else
  {
    temp = create_obj();
    temp->item_number = NOWHERE;
  }

  /* copy the action-description to buf1 */
  if (obj->action_description)
  {
    strlcpy(buf1, obj->action_description, sizeof(buf1));
    strip_cr(buf1);
  }
  else
    *buf1 = 0;

#ifdef OBJSAVE_DB
  ins_buf[0] = '\0';
#endif

  objsave_format_gear_spells(obj, gear_spell_record);
  fprintf(fp, "#%d\n%s", (int)GET_OBJ_VNUM(obj), gear_spell_record);

#ifdef OBJSAVE_DB
  snprintf(ins_buf, sizeof(ins_buf), "#%d\n%s", (int)GET_OBJ_VNUM(obj), gear_spell_record);
#endif

  /* autoequip location? */
  if (locate)
    fprintf(fp, "Loc : %d\n", locate);

#ifdef OBJSAVE_DB
  if (locate)
  {
    snprintf(line_buf, sizeof(line_buf), "Loc : %d\n", locate);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
#endif

  /**** start checks for modifications to default object! ***/
  /* is object modified from default values? */
  if (GET_OBJ_VAL(obj, 0) != GET_OBJ_VAL(temp, 0) || GET_OBJ_VAL(obj, 1) != GET_OBJ_VAL(temp, 1) ||
      GET_OBJ_VAL(obj, 2) != GET_OBJ_VAL(temp, 2) || GET_OBJ_VAL(obj, 3) != GET_OBJ_VAL(temp, 3) ||
      GET_OBJ_VAL(obj, 4) != GET_OBJ_VAL(temp, 4) || GET_OBJ_VAL(obj, 5) != GET_OBJ_VAL(temp, 5) ||
      GET_OBJ_VAL(obj, 6) != GET_OBJ_VAL(temp, 6) || GET_OBJ_VAL(obj, 7) != GET_OBJ_VAL(temp, 7) ||
      GET_OBJ_VAL(obj, 8) != GET_OBJ_VAL(temp, 8) || GET_OBJ_VAL(obj, 9) != GET_OBJ_VAL(temp, 9) ||
      GET_OBJ_VAL(obj, 10) != GET_OBJ_VAL(temp, 10) ||
      GET_OBJ_VAL(obj, 11) != GET_OBJ_VAL(temp, 11) ||
      GET_OBJ_VAL(obj, 12) != GET_OBJ_VAL(temp, 12) ||
      GET_OBJ_VAL(obj, 13) != GET_OBJ_VAL(temp, 13) ||
      GET_OBJ_VAL(obj, 14) != GET_OBJ_VAL(temp, 14) ||
      GET_OBJ_VAL(obj, 15) != GET_OBJ_VAL(temp, 15))
  {
    fprintf(fp, "Vals: %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n", GET_OBJ_VAL(obj, 0),
            GET_OBJ_VAL(obj, 1), GET_OBJ_VAL(obj, 2), GET_OBJ_VAL(obj, 3), GET_OBJ_VAL(obj, 4),
            GET_OBJ_VAL(obj, 5), GET_OBJ_VAL(obj, 6), GET_OBJ_VAL(obj, 7), GET_OBJ_VAL(obj, 8),
            GET_OBJ_VAL(obj, 9), GET_OBJ_VAL(obj, 10), GET_OBJ_VAL(obj, 11), GET_OBJ_VAL(obj, 12),
            GET_OBJ_VAL(obj, 13), GET_OBJ_VAL(obj, 14), GET_OBJ_VAL(obj, 15));

#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Vals: %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n",
             GET_OBJ_VAL(obj, 0), GET_OBJ_VAL(obj, 1), GET_OBJ_VAL(obj, 2), GET_OBJ_VAL(obj, 3),
             GET_OBJ_VAL(obj, 4), GET_OBJ_VAL(obj, 5), GET_OBJ_VAL(obj, 6), GET_OBJ_VAL(obj, 7),
             GET_OBJ_VAL(obj, 8), GET_OBJ_VAL(obj, 9), GET_OBJ_VAL(obj, 10), GET_OBJ_VAL(obj, 11),
             GET_OBJ_VAL(obj, 12), GET_OBJ_VAL(obj, 13), GET_OBJ_VAL(obj, 14),
             GET_OBJ_VAL(obj, 15));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (GET_OBJ_EXTRA(obj) != GET_OBJ_EXTRA(temp))
  {
    fprintf(fp, "Flag: %d %d %d %d\n", GET_OBJ_EXTRA(obj)[0], GET_OBJ_EXTRA(obj)[1],
            GET_OBJ_EXTRA(obj)[2], GET_OBJ_EXTRA(obj)[3]);
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Flag: %d %d %d %d\n", GET_OBJ_EXTRA(obj)[0],
             GET_OBJ_EXTRA(obj)[1], GET_OBJ_EXTRA(obj)[2], GET_OBJ_EXTRA(obj)[3]);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }

#define TEST_OBJS(obj1, obj2, field)                                                               \
  ((!obj1->field || !obj2->field || strcmp(obj1->field, obj2->field) != 0))
#define TEST_OBJN(field) (obj->obj_flags.field != temp->obj_flags.field)

  if (TEST_OBJS(obj, temp, name))
  {
    fprintf(fp, "Name: %s\n", obj->name ? obj->name : "Undefined");
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Name: %s\n", obj->name ? obj->name : "Undefined");
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (obj->arcane_mark)
  {
    fprintf(fp, "AMrk: %s\n", obj->arcane_mark);
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "AMrk: %s\n", obj->arcane_mark);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (obj->restring_identifier)
  {
    fprintf(fp, "RtID: %s\n", obj->restring_identifier);
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "RtID: %s\n", obj->restring_identifier);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (TEST_OBJS(obj, temp, short_description))
  {
    fprintf(fp, "Shrt: %s\n", obj->short_description ? obj->short_description : "Undefined");
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Shrt: %s\n",
             obj->short_description ? obj->short_description : "Undefined");
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }

  /* These two could be a pain on the read... we'll see... */
  if (TEST_OBJS(obj, temp, description))
  {
    fprintf(fp, "Desc: %s\n", obj->description ? obj->description : "Undefined");
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Desc: %s\n",
             obj->description ? obj->description : "Undefined");
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  /* Only even try to process this if an action desc exists */
  if (obj->action_description || temp->action_description)
    if (TEST_OBJS(obj, temp, action_description))
    {
      fprintf(fp, "ADes:\n%s~\n", buf1);
#ifdef OBJSAVE_DB
      strlcat(ins_buf, "ADes:\n", sizeof(ins_buf));
      strlcat(ins_buf, buf1, sizeof(ins_buf));
      strlcat(ins_buf, "~\n", sizeof(ins_buf));
#endif
    }
  if (TEST_OBJN(type_flag))
  {
    fprintf(fp, "Type: %d\n", GET_OBJ_TYPE(obj));
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Type: %d\n", GET_OBJ_TYPE(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (TEST_OBJN(prof_flag))
  {
    fprintf(fp, "Prof: %d\n", GET_OBJ_PROF(obj));
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Prof: %d\n", GET_OBJ_PROF(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (TEST_OBJN(material))
  {
    fprintf(fp, "Mats: %d\n", GET_OBJ_MATERIAL(obj));
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Mats: %d\n", GET_OBJ_MATERIAL(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (TEST_OBJN(size))
  {
    fprintf(fp, "Size: %d\n", GET_OBJ_SIZE(obj));
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Size: %d\n", GET_OBJ_SIZE(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (TEST_OBJN(weight))
  {
    fprintf(fp, "Wght: %d\n", GET_OBJ_WEIGHT(obj));
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Wght: %d\n", GET_OBJ_WEIGHT(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (TEST_OBJN(level))
  {
    fprintf(fp, "Levl: %d\n", GET_OBJ_LEVEL(obj));
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Levl: %d\n", GET_OBJ_LEVEL(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (TEST_OBJN(cost))
  {
    fprintf(fp, "Cost: %d\n", GET_OBJ_COST(obj));
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Cost: %d\n", GET_OBJ_COST(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (TEST_OBJN(cost_per_day))
  {
    fprintf(fp, "Rent: %d\n", GET_OBJ_RENT(obj));
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Rent: %d\n", GET_OBJ_RENT(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (TEST_OBJN(bound_id))
  {
    fprintf(fp, "Bind: %d\n", GET_OBJ_BOUND_ID(obj));
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Bind: %d\n", GET_OBJ_BOUND_ID(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (TEST_OBJN(bitvector))
  {
    fprintf(fp, "Perm: %d %d %d %d\n", GET_OBJ_AFFECT(obj)[0], GET_OBJ_AFFECT(obj)[1],
            GET_OBJ_AFFECT(obj)[2], GET_OBJ_AFFECT(obj)[3]);
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Perm: %d %d %d %d\n", GET_OBJ_AFFECT(obj)[0],
             GET_OBJ_AFFECT(obj)[1], GET_OBJ_AFFECT(obj)[2], GET_OBJ_AFFECT(obj)[3]);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (TEST_OBJN(bitvector2))
  {
    fprintf(fp, "Prm2: %d %d %d %d\n", GET_OBJ2_PERM(obj)[0], GET_OBJ2_PERM(obj)[1],
            GET_OBJ2_PERM(obj)[2], GET_OBJ2_PERM(obj)[3]);
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Prm2: %d %d %d %d\n", GET_OBJ2_PERM(obj)[0],
             GET_OBJ2_PERM(obj)[1], GET_OBJ2_PERM(obj)[2], GET_OBJ2_PERM(obj)[3]);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (TEST_OBJN(wear_flags))
  {
    fprintf(fp, "Wear: %d %d %d %d\n", GET_OBJ_WEAR(obj)[0], GET_OBJ_WEAR(obj)[1],
            GET_OBJ_WEAR(obj)[2], GET_OBJ_WEAR(obj)[3]);
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Wear: %d %d %d %d\n", GET_OBJ_WEAR(obj)[0],
             GET_OBJ_WEAR(obj)[1], GET_OBJ_WEAR(obj)[2], GET_OBJ_WEAR(obj)[3]);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }
  if (TEST_OBJN(i_sort))
  {
    fprintf(fp, "Sort: %d\n", GET_OBJ_SORT(obj));
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Sort: %d\n", GET_OBJ_SORT(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }

  /* Do we have modified affects? */
  for (counter2 = 0; counter2 < MAX_OBJ_AFFECT; counter2++)
  {
    bool diff = obj->affected[counter2].modifier != temp->affected[counter2].modifier ||
                obj->affected[counter2].location != temp->affected[counter2].location ||
                obj->affected[counter2].bonus_type != temp->affected[counter2].bonus_type ||
                obj->affected[counter2].specific != temp->affected[counter2].specific ||
                obj->affected[counter2].specific != 0; /* force-save specific if set */

    if (diff)
    {
      fprintf(fp, "Aff : %d %d %d %d %d\n", counter2, obj->affected[counter2].location,
              obj->affected[counter2].modifier, obj->affected[counter2].bonus_type,
              obj->affected[counter2].specific);
#ifdef OBJSAVE_DB
      snprintf(line_buf, sizeof(line_buf), "Aff : %d %d %d %d %d\n", counter2,
               obj->affected[counter2].location, obj->affected[counter2].modifier,
               obj->affected[counter2].bonus_type, obj->affected[counter2].specific);
      strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
    }
  }

  /* Do we have modified extra descriptions? */
  if (obj->ex_description || temp->ex_description)
  {
    /* To be reimplemented.  Need to handle this case in loading as
       well */
    if ((obj->ex_description && temp->ex_description &&
         obj->ex_description != temp->ex_description) ||
        !obj->ex_description || !temp->ex_description)
    {
      for (ex_desc = obj->ex_description; ex_desc; ex_desc = ex_desc->next)
      {
        /*. Sanity check to prevent nasty protection faults . */
        if (!*ex_desc->keyword || !*ex_desc->description)
        {
          continue;
        }
        strlcpy(buf1, ex_desc->description, sizeof(buf1));
        strip_cr(buf1);
        fprintf(fp,
                "EDes:\n"
                "%s~\n"
                "%s~\n",
                ex_desc->keyword, buf1);
#ifdef OBJSAVE_DB
        objsave_append_extra_description(ins_buf, obj, ex_desc->keyword, buf1);
#endif
      }
    }
  }

  /* got modified spells in spellbook? */
  if (obj->sbinfo)
  { /*. Yep, save them too . */
    for (i = 0; i < SPELLBOOK_SIZE; i++)
    {
      fprintf(fp, "Spbk: %d %d\n", obj->sbinfo[i].spellname, obj->sbinfo[i].pages);
#ifdef OBJSAVE_DB
      snprintf(line_buf, sizeof(line_buf), "Spbk: %d %d\n", obj->sbinfo[i].spellname,
               obj->sbinfo[i].pages);
      strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
    }
  }

  /* Save the entire list, including an empty list. */
  fprintf(fp, "SpCt: %d\n", objsave_ability_count(obj));
#ifdef OBJSAVE_DB
  snprintf(line_buf, sizeof(line_buf), "SpCt: %d\n", objsave_ability_count(obj));
  strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  for (specab = obj->special_abilities; specab != NULL; specab = specab->next)
  {
    fprintf(fp, "SpAb: %d %d %d %d %d %d %d %s\n", specab->ability, specab->level,
            specab->activation_method, specab->value[0], specab->value[1], specab->value[2],
            specab->value[3],
            (specab->command_word && *specab->command_word) ? specab->command_word : "");
#ifdef OBJSAVE_DB
    if (snprintf(line_buf, sizeof(line_buf), "SpAb: %d %d %d %d %d %d %d %s\n", specab->ability,
                 specab->level, specab->activation_method, specab->value[0], specab->value[1],
                 specab->value[2], specab->value[3],
                 (specab->command_word && *specab->command_word) ? specab->command_word : "") >=
        (int)sizeof(line_buf))
      ability_lines_ok = false;
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }

  if (obj->activate_spell[ACT_SPELL_SPELLNUM] > 0)
  {
    fprintf(fp, "Actv: %d %d %d %d %d\n", obj->activate_spell[ACT_SPELL_LEVEL],
            obj->activate_spell[ACT_SPELL_SPELLNUM], obj->activate_spell[ACT_SPELL_CURRENT_USES],
            obj->activate_spell[ACT_SPELL_MAX_USES], obj->activate_spell[ACT_SPELL_COOLDOWN]);
#ifdef OBJSAVE_DB
    snprintf(line_buf, sizeof(line_buf), "Actv: %d %d %d %d %d\n",
             obj->activate_spell[ACT_SPELL_LEVEL], obj->activate_spell[ACT_SPELL_SPELLNUM],
             obj->activate_spell[ACT_SPELL_CURRENT_USES], obj->activate_spell[ACT_SPELL_MAX_USES],
             obj->activate_spell[ACT_SPELL_COOLDOWN]);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
#endif
  }

  /*** end checks for object modifications ****/

  fprintf(fp, "\n");

#ifdef OBJSAVE_DB
  if (persist_database)
  {
    PREPARED_STMT *statement;
    const char *query;
    int insert_id;
    bool saved;

    query = ch != NULL ? "INSERT INTO player_save_objs (name, serialized_obj) VALUES (?, ?)"
                       : "INSERT INTO house_data (vnum, serialized_obj) VALUES (?, ?)";
    statement = mysql_stmt_create(conn);
    saved = ability_lines_ok && strlen(ins_buf) < sizeof(ins_buf) - 1 && statement != NULL &&
            mysql_stmt_prepare_query(statement, query) &&
            (ch != NULL ? mysql_stmt_bind_param_string(statement, 0, GET_NAME(ch))
                        : mysql_stmt_bind_param_int(statement, 0, house_vnum)) &&
            mysql_stmt_bind_param_string(statement, 1, ins_buf) &&
            mysql_stmt_execute_prepared(statement);
    if (!saved)
    {
      if (ch != NULL)
        log("SYSERR: Unable to save object %d (%s) of %s to player_save_objs.",
            (int)GET_OBJ_VNUM(obj), obj->short_description ? obj->short_description : "unnamed",
            GET_NAME(ch));
      else
        log("SYSERR: Unable to save object %d (%s) of house %d to house_data.",
            (int)GET_OBJ_VNUM(obj), obj->short_description ? obj->short_description : "unnamed",
            (int)house_vnum);
      mysql_stmt_cleanup(statement);
      extract_obj(temp);
      return 0;
    }
    insert_id = (int)mysql_stmt_insert_id(statement->stmt);
    mysql_stmt_cleanup(statement);

    /* Sheath rows are stored and loaded by their owner's name. A house has
     * none: House_save() stores a sheath's weapons as the house's own. */
    if (ch != NULL && CAN_WEAR(obj, ITEM_WEAR_SHEATH))
    {
      if (obj->sheath_primary &&
          !objsave_save_obj_record_db_sheath(obj->sheath_primary, ch, insert_id, 1))
      {
        saved = false;
      }
      if (obj->sheath_secondary &&
          !objsave_save_obj_record_db_sheath(obj->sheath_secondary, ch, insert_id, 2))
      {
        saved = false;
      }
    }
    if (!saved)
    {
      extract_obj(temp);
      return 0;
    }
  }
#endif

  extract_obj(temp);

  return 1;
}
#undef TEST_OBJS
#undef TEST_OBJN

/* AutoEQ by Burkhard Knopf.  This function will return items loaded from
 * file to the correct equipment position slot worn by the char */
static void auto_equip(struct char_data *ch, struct obj_data *obj, int location)
{
  int j;

  /* Lots of checks... */
  if (location > 0)
  { /* Was wearing it. */
    switch (j = (location - 1))
    {
    case WEAR_LIGHT:
      break;
    case WEAR_FINGER_R:
    case WEAR_FINGER_L:
      if (!CAN_WEAR(obj, ITEM_WEAR_FINGER)) /* not fitting :( */
        location = LOC_INVENTORY;
      break;
    case WEAR_NECK_1:
    case WEAR_NECK_2:
      if (!CAN_WEAR(obj, ITEM_WEAR_NECK))
        location = LOC_INVENTORY;
      break;
    case WEAR_BODY:
      if (!CAN_WEAR(obj, ITEM_WEAR_BODY))
        location = LOC_INVENTORY;
      break;
    case WEAR_HEAD:
      if (!CAN_WEAR(obj, ITEM_WEAR_HEAD))
        location = LOC_INVENTORY;
      break;
    case WEAR_LEGS:
      if (!CAN_WEAR(obj, ITEM_WEAR_LEGS))
        location = LOC_INVENTORY;
      break;
    case WEAR_FEET:
      if (!CAN_WEAR(obj, ITEM_WEAR_FEET))
        location = LOC_INVENTORY;
      break;
    case WEAR_HANDS:
      if (!CAN_WEAR(obj, ITEM_WEAR_HANDS))
        location = LOC_INVENTORY;
      break;
    case WEAR_ARMS:
      if (!CAN_WEAR(obj, ITEM_WEAR_ARMS))
        location = LOC_INVENTORY;
      break;
    case WEAR_SHIELD:
      if (!CAN_WEAR(obj, ITEM_WEAR_SHIELD))
        location = LOC_INVENTORY;
      break;
    case WEAR_ABOUT:
      if (!CAN_WEAR(obj, ITEM_WEAR_ABOUT))
        location = LOC_INVENTORY;
      break;
    case WEAR_WAIST:
      if (!CAN_WEAR(obj, ITEM_WEAR_WAIST))
        location = LOC_INVENTORY;
      break;
    case WEAR_WRIST_R:
    case WEAR_WRIST_L:
      if (!CAN_WEAR(obj, ITEM_WEAR_WRIST))
        location = LOC_INVENTORY;
      break;
    case WEAR_WIELD_1:
      if (!CAN_WEAR(obj, ITEM_WEAR_WIELD))
        location = LOC_INVENTORY;
      break;
    case WEAR_HOLD_1:
      if (CAN_WEAR(obj, ITEM_WEAR_HOLD))
        break;
      if (IS_WARRIOR(ch) && CAN_WEAR(obj, ITEM_WEAR_WIELD) && GET_OBJ_TYPE(obj) == ITEM_WEAPON)
        break;
      location = LOC_INVENTORY;
      break;
    case WEAR_WIELD_OFFHAND:
    case WEAR_WIELD_2H:
      if (!CAN_WEAR(obj, ITEM_WEAR_WIELD))
        location = LOC_INVENTORY;
      break;
    case WEAR_HOLD_2:
    case WEAR_HOLD_2H:
      if (CAN_WEAR(obj, ITEM_WEAR_HOLD))
        break;
      if (IS_WARRIOR(ch) && CAN_WEAR(obj, ITEM_WEAR_WIELD) && GET_OBJ_TYPE(obj) == ITEM_WEAPON)
        break;
      location = LOC_INVENTORY;
      break;
    case WEAR_FACE:
      if (!CAN_WEAR(obj, ITEM_WEAR_FACE))
        location = LOC_INVENTORY;
      break;
    case WEAR_AMMO_POUCH:
      if (!CAN_WEAR(obj, ITEM_WEAR_AMMO_POUCH))
        location = LOC_INVENTORY;
      break;
    case WEAR_EAR_R:
    case WEAR_EAR_L:
      if (!CAN_WEAR(obj, ITEM_WEAR_EAR))
        location = LOC_INVENTORY;
      break;
    case WEAR_ANKLE_R:
    case WEAR_ANKLE_L:
      if (!CAN_WEAR(obj, ITEM_WEAR_ANKLE))
        location = LOC_INVENTORY;
      break;
    case WEAR_EYES:
      if (!CAN_WEAR(obj, ITEM_WEAR_EYES))
        location = LOC_INVENTORY;
      break;
    case WEAR_BADGE:
      if (!CAN_WEAR(obj, ITEM_WEAR_BADGE))
        location = LOC_INVENTORY;
      break;
    case WEAR_INSTRUMENT:
      if (!CAN_WEAR(obj, ITEM_WEAR_INSTRUMENT))
        location = LOC_INVENTORY;
      break;
    case WEAR_ON_BACK:
      if (!CAN_WEAR(obj, ITEM_WEAR_ON_BACK))
        location = LOC_INVENTORY;
      break;
    case WEAR_SHOULDERS:
      if (!CAN_WEAR(obj, ITEM_WEAR_SHOULDERS))
        location = LOC_INVENTORY;
      break;
    case WEAR_SHEATH:
      if (!CAN_WEAR(obj, ITEM_WEAR_SHEATH))
        location = LOC_INVENTORY;
      break;
    case WEAR_CRAFT_SICKLE:
      if (!CAN_WEAR(obj, ITEM_WEAR_CRAFT_SICKLE))
        location = LOC_INVENTORY;
      break;
    case WEAR_CRAFT_AXE:
      if (!CAN_WEAR(obj, ITEM_WEAR_CRAFT_AXE))
        location = LOC_INVENTORY;
      break;
    case WEAR_CRAFT_KNIFE:
      if (!CAN_WEAR(obj, ITEM_WEAR_CRAFT_KNIFE))
        location = LOC_INVENTORY;
      break;
    case WEAR_CRAFT_PICKAXE:
      if (!CAN_WEAR(obj, ITEM_WEAR_CRAFT_PICKAXE))
        location = LOC_INVENTORY;
      break;
    case WEAR_CRAFT_ALCHEMY:
      if (!CAN_WEAR(obj, ITEM_WEAR_CRAFT_ALCHEMY))
        location = LOC_INVENTORY;
      break;
    case WEAR_CRAFT_ARMOR_HAMMER:
      if (!CAN_WEAR(obj, ITEM_WEAR_CRAFT_ARMOR_HAMMER))
        location = LOC_INVENTORY;
      break;
    case WEAR_CRAFT_JEWEL_PLIERS:
      if (!CAN_WEAR(obj, ITEM_WEAR_CRAFT_JEWEL_PLIERS))
        location = LOC_INVENTORY;
      break;
    case WEAR_CRAFT_NEEDLE:
      if (!CAN_WEAR(obj, ITEM_WEAR_CRAFT_NEEDLE))
        location = LOC_INVENTORY;
      break;
    case WEAR_CRAFT_WEAPON_HAMMER:
      if (!CAN_WEAR(obj, ITEM_WEAR_CRAFT_WEAPON_HAMMER))
        location = LOC_INVENTORY;
      break;
    case WEAR_TAIL:
      if (!object_can_wear_on_tail(obj))
        location = LOC_INVENTORY;
      break;
    /* four-arm positions: same wear flags as the slots they double; the
     * anatomy and second-pair checks happen in equip_char() */
    case WEAR_WIELD_3:
    case WEAR_WIELD_4:
    case WEAR_WIELD_2H_2:
      if (!CAN_WEAR(obj, ITEM_WEAR_WIELD))
        location = LOC_INVENTORY;
      break;
    case WEAR_ARMS_2:
      if (!CAN_WEAR(obj, ITEM_WEAR_ARMS))
        location = LOC_INVENTORY;
      break;
    case WEAR_HANDS_2:
      if (!CAN_WEAR(obj, ITEM_WEAR_HANDS))
        location = LOC_INVENTORY;
      break;
    case WEAR_WRIST_R2:
    case WEAR_WRIST_L2:
      if (!CAN_WEAR(obj, ITEM_WEAR_WRIST))
        location = LOC_INVENTORY;
      break;

    default:
      location = LOC_INVENTORY;
    }

    if (location > 0 && j != WEAR_TAIL && object_is_dedicated_tail_gear(obj))
      location = LOC_INVENTORY;

    /* a position the arm count closes, perhaps until a provider later in the
     * record set is restored: hold the item in inventory and let
     * limb_restore_deferred() retry once the whole set is in place */
    obj->limb_restore_slot = 0;
    if (location > 0 && wear_slot_arms_needed(j) > arm_count(ch))
    {
      obj->limb_restore_slot = j + 1;
      location = LOC_INVENTORY;
    }

    //    mudlog(BRF, LVL_IMMORT, TRUE, "DEBUG: autoeq for %s: %s worn in position %d.", GET_NAME(ch),obj->name, location);

    if (location > 0)
    { /* Wearable. */
      if (!GET_EQ(ch, j))
      {
        /* Check the characters's alignment to prevent them from being zapped
         * through the auto-equipping. */
        //        if (invalid_align(ch, obj) || invalid_class(ch, obj) || invalid_prof(ch, obj))

        //          location = LOC_INVENTORY;
        //        else
        equip_char(ch, obj, j);
      }
      else
      { /* Oops, saved a player with double equipment? */
        mudlog(BRF, LVL_IMMORT, TRUE, "SYSERR: autoeq: '%s' already equipped in position %d.",
               GET_NAME(ch), location);
        location = LOC_INVENTORY;
      }
    }
  }
  if (location <= 0) /* Inventory */
  {
    /* a deferred item must stay in ch->carrying for the retry; its bag sort
     * is applied by limb_restore_deferred() if it stays out */
    if (obj->limb_restore_slot <= 0 && GET_OBJ_SORT(obj) > 0 &&
        GET_OBJ_TYPE(obj) != ITEM_CONTAINER && GET_OBJ_TYPE(obj) != ITEM_AMMO_POUCH)
      obj_to_bag(ch, obj, GET_OBJ_SORT(obj));
    else
      obj_to_char(obj, ch);
  }
}

#ifdef LUMINARI_CUTEST
void test_auto_equip_loaded_object(struct char_data *ch, struct obj_data *obj, int location)
{
  auto_equip(ch, obj, location);
}
#endif

/* given a character's name, delete their crash-save-file */
int Crash_delete_file(char *name)
{
  char filename[MAX_INPUT_LENGTH] = {'\0'};
  FILE *fl;

  if (!get_filename(filename, sizeof(filename), CRASH_FILE, name))
    return FALSE;

  if (!(fl = fopen(filename, "r")))
  {
    if (errno != ENOENT) /* if it fails but NOT because of no file */
      log("SYSERR: deleting crash file %s (1): %s", filename, strerror(errno));
    return FALSE;
  }
  fclose(fl);

  /* if it fails, NOT because of no file */
  if (remove(filename) < 0 && errno != ENOENT)
    log("SYSERR: deleting crash file %s (2): %s", filename, strerror(errno));

  /* we have successfully deleted the crash-save-file */
  log("debug: deleting crash file %s", filename);
  return TRUE;
}

int Crash_delete_crashfile(struct char_data *ch)
{
  char filename[MAX_INPUT_LENGTH] = {'\0'};
  int numread;
  FILE *fl;
  int rentcode;
  char line[READ_SIZE];

#ifdef OBJSAVE_DB
  return FALSE;
#endif

  if (!get_filename(filename, sizeof(filename), CRASH_FILE, GET_NAME(ch)))
    return FALSE;

  if (!(fl = fopen(filename, "r")))
  {
    if (errno != ENOENT) /* if it fails, NOT because of no file */
      log("SYSERR: checking for crash file %s (3): %s", filename, strerror(errno));
    return FALSE;
  }
  numread = get_line(fl, line);
  fclose(fl);

  if (numread == FALSE)
    return FALSE;
  if (strict_sscanf(line, "%d ", &rentcode) != 1)
  {
    log("SYSERR: Invalid rent code in object file %s.", filename);
    return FALSE;
  }

  if (rentcode == RENT_CRASH)
    Crash_delete_file(GET_NAME(ch));

  return TRUE;
}

int Crash_clean_file(char *name)
{
  char filename[MAX_INPUT_LENGTH] = {'\0'}, filetype[20];
  int numread;
  FILE *fl;
  int rentcode = RENT_UNDEF, timed = 0, netcost = 0, gold = 0, account = 0, nitems = 0;
  char line[READ_SIZE];

  if (!get_filename(filename, sizeof(filename), CRASH_FILE, name))
    return FALSE;

  /* Open so that permission problems will be flagged now, at boot time. */
  if (!(fl = fopen(filename, "r")))
  {
    if (errno != ENOENT) /* if it fails, NOT because of no file */
      log("SYSERR: OPENING OBJECT FILE %s (4): %s", filename, strerror(errno));
    return FALSE;
  }

  numread = get_line(fl, line);
  fclose(fl);
  if (numread == FALSE)
    return FALSE;

  if (strict_sscanf(line, "%d %d %d %d %d %d", &rentcode, &timed, &netcost, &gold, &account,
                    &nitems) != 6)
  {
    log("SYSERR: Invalid rent header in object file %s.", filename);
    return FALSE;
  }

  if ((rentcode == RENT_CRASH) || (rentcode == RENT_FORCED) || (rentcode == RENT_TIMEDOUT))
  {
    if (timed < time(0) - ((time_t)CONFIG_CRASH_TIMEOUT * (time_t)SECS_PER_REAL_DAY))
    {
      Crash_delete_file(name);
      switch (rentcode)
      {
      case RENT_CRASH:
        strlcpy(filetype, "crash", sizeof(filetype));
        break;
      case RENT_FORCED:
        strlcpy(filetype, "forced rent", sizeof(filetype));
        break;
      case RENT_TIMEDOUT:
        strlcpy(filetype, "idlesave", sizeof(filetype));
        break;
      default:
        strlcpy(filetype, "UNKNOWN!", sizeof(filetype));
        break;
      }
      log("    Deleting %s's %s file.", name, filetype);
      return TRUE;
    }
    /* Must retrieve rented items w/in 30 days */
  }
  else if (rentcode == RENT_RENTED)
    if (timed < time(0) - ((time_t)CONFIG_RENT_TIMEOUT * (time_t)SECS_PER_REAL_DAY))
    {
      Crash_delete_file(name);
      log("    Deleting %s's rent file.", name);
      return TRUE;
    }
  return FALSE;
}

void update_obj_file(void)
{
  int i;

  for (i = 0; i <= top_of_p_table; i++)
    if (*player_table[i].name)
      Crash_clean_file(player_table[i].name);
}

void Crash_listrent(struct char_data *ch, char *name)
{
  FILE *fl;
  char filename[MAX_INPUT_LENGTH] = {'\0'}, buf[MAX_STRING_LENGTH] = {'\0'}, line[READ_SIZE];
  obj_save_data *loaded, *current;
  int rentcode, timed, netcost, gold, account, nitems, numread, len;
  // bool using_db = FALSE;

  if (!get_filename(filename, sizeof(filename), CRASH_FILE, name))
    return;

  if (!(fl = fopen(filename, "r")))
  {
    send_to_char(ch, "%s has no rent file.\r\n", name);
    return;
  }
  len = snprintf(buf, sizeof(buf), "%s\r\n", filename);

  numread = get_line(fl, line);

  /* Oops, can't get the data, punt. */
  if (numread == FALSE)
  {
    send_to_char(ch, "Error reading rent information.\r\n");
    fclose(fl);
    return;
  }

  if (strict_sscanf(line, "%d %d %d %d %d %d", &rentcode, &timed, &netcost, &gold, &account,
                    &nitems) != 6)
  {
    send_to_char(ch, "Invalid rent information.\r\n");
    fclose(fl);
    return;
  }

  switch (rentcode)
  {
  case RENT_RENTED:
    len = snprintf_append(buf, sizeof(buf), len, "Rent\r\n");
    break;
  case RENT_CRASH:
    len = snprintf_append(buf, sizeof(buf), len, "Crash\r\n");
    break;
  case RENT_CRYO:
    len = snprintf_append(buf, sizeof(buf), len, "Cryo\r\n");
    break;
  case RENT_TIMEDOUT:
  case RENT_FORCED:
    len = snprintf_append(buf, sizeof(buf), len, "TimedOut\r\n");
    break;
  default:
    len = snprintf_append(buf, sizeof(buf), len, "Undef\r\n");
    break;
  }

  loaded = objsave_parse_objects(fl);

  for (current = loaded; current != NULL; current = current->next)
    len = snprintf_append(buf, sizeof(buf), len, "[%5u] (%5dau) %-20s\r\n",
                          GET_OBJ_VNUM(current->obj), GET_OBJ_RENT(current->obj),
                          current->obj->short_description);

  /* Now it's safe to free the obj_save_data list and the objects on it. */
  while (loaded != NULL)
  {
    current = loaded;
    loaded = loaded->next;
    extract_obj(current->obj);
    free(current);
  }

  page_string(ch->desc, buf, 0);
  fclose(fl);
}

/* Return values:
 *  0 - successful load, keep char in rent room.
 *  1 - load failure or load of crash items -- put char in temple.
 *  2 - rented equipment lost (no $) */
static int Crash_load_transfer_impl(struct char_data *ch);

int Crash_load(struct char_data *ch)
{
  struct domain_transfer_context context;
  int result;

  domain_transfer_context_begin(&context, ch, DOMAIN_TRANSFER_RESTORE);
  result = Crash_load_transfer_impl(ch);
  domain_transfer_context_finish(&context);
  return result;
}

static int Crash_load_transfer_impl(struct char_data *ch)
{
  int result = 0;

  PERF_PROF_ENTER_SAMPLED(pr_crash_object_load_, "load.crash_objects");
  result = Crash_load_objs(ch);
  PERF_PROF_EXIT(pr_crash_object_load_);

  return result;
}

/* recursive function using linked lists to go through object lists to save
 all objects to file (like bag contents).  Returns how many of them could not
 be written: the save goes on without those. */
static int Crash_save(struct obj_data *obj, struct char_data *ch, FILE *fp, int location)
{
  struct obj_data *tmp;
  int unsaved;

  if (obj == NULL)
    return 0;

  unsaved = Crash_save(obj->next_content, ch, fp, location);
  unsaved += Crash_save(obj->contains, ch, fp, MIN(0, location) - 1);

  /* save a single object to file */
  if (!objsave_save_obj_record(obj, ch, fp, location))
    unsaved++;

  for (tmp = obj->in_obj; tmp; tmp = tmp->in_obj)
    GET_OBJ_WEIGHT(tmp) -= GET_OBJ_WEIGHT(obj);

  return unsaved;
}

static int Crash_save_bags(struct char_data *ch, FILE *fp)
{
  return Crash_save(ch->bags->bag1, ch, fp, 0) + Crash_save(ch->bags->bag2, ch, fp, 0) +
         Crash_save(ch->bags->bag3, ch, fp, 0) + Crash_save(ch->bags->bag4, ch, fp, 0) +
         Crash_save(ch->bags->bag5, ch, fp, 0) + Crash_save(ch->bags->bag6, ch, fp, 0) +
         Crash_save(ch->bags->bag7, ch, fp, 0) + Crash_save(ch->bags->bag8, ch, fp, 0) +
         Crash_save(ch->bags->bag9, ch, fp, 0) + Crash_save(ch->bags->bag10, ch, fp, 0);
}

// Like crash save but for pets
static int Crash_save_pet(struct obj_data *obj, struct char_data *ch, struct char_data *owner,
                          long int pet_idnum, int location)
{
  struct obj_data *tmp;
  int branch_result;
  int result;

  result = TRUE;
  if (obj)
  {
    branch_result = Crash_save_pet(obj->next_content, ch, owner, pet_idnum, location);
    if (!branch_result)
      result = FALSE;
    branch_result = Crash_save_pet(obj->contains, ch, owner, pet_idnum, MIN(0, location) - 1);
    if (!branch_result)
      result = FALSE;

    /* save a single object to file */
    if (result && !objsave_save_obj_record_db_pet(obj, ch, owner, pet_idnum, location))
      result = FALSE;

    /* A sheath's weapons are stored under their owner's name, and a pet has
     * no rows there: they are the pet's own objects, beside the sheath, as a
     * house's are. A worn sheath's go to the inventory, since the validator
     * refuses two records on one wear position. */
    if (result && obj->sheath_primary &&
        !objsave_save_obj_record_db_pet(obj->sheath_primary, ch, owner, pet_idnum,
                                        MIN(0, location)))
      result = FALSE;
    if (result && obj->sheath_secondary &&
        !objsave_save_obj_record_db_pet(obj->sheath_secondary, ch, owner, pet_idnum,
                                        MIN(0, location)))
      result = FALSE;

    for (tmp = obj->in_obj; tmp; tmp = tmp->in_obj)
      GET_OBJ_WEIGHT(tmp) -= GET_OBJ_WEIGHT(obj);
  }
  return result;
}

/* makes sure containers have proper weight for carrying objects with weight value */
static void Crash_restore_weight(struct obj_data *obj)
{
  if (obj)
  {
    Crash_restore_weight(obj->contains);
    Crash_restore_weight(obj->next_content);
    if (obj->in_obj)
      GET_OBJ_WEIGHT(obj->in_obj) += GET_OBJ_WEIGHT(obj);
  }
}

/* Get !RENT items from equipment to inventory and extract !RENT out of worn
 * containers. */
static void Crash_extract_norent_eq(struct char_data *ch)
{
  int j;

  for (j = 0; j < NUM_WEARS; j++)
  {
    if (GET_EQ(ch, j) == NULL)
      continue;

    if (Crash_is_unrentable(GET_EQ(ch, j)))
      obj_to_char(unequip_char(ch, j), ch);
    else
      Crash_extract_norents(GET_EQ(ch, j));
  }
}

/* Recursively remove objects after they have been serialized.  The explicit
 * artifact scope distinguishes persistence extraction from destruction. */
static void Crash_extract_objs_recursive(struct obj_data *obj)
{
  if (obj)
  {
    Crash_extract_objs_recursive(obj->contains);
    Crash_extract_objs_recursive(obj->next_content);
    extract_obj(obj);
  }
}

static void Crash_extract_objs(struct obj_data *obj)
{
  artifact_begin_persistence_extract();
  Crash_extract_objs_recursive(obj);
  artifact_end_persistence_extract();
}

static int Crash_is_unrentable(struct obj_data *obj)
{
  if (!obj)
    return FALSE;

  /* Delivered notes and brewed potions are created without prototypes. */
  if (OBJ_FLAGGED(obj, ITEM_NORENT) || GET_OBJ_RENT(obj) < 0 ||
      (GET_OBJ_RNUM(obj) == NOTHING && GET_OBJ_TYPE(obj) != ITEM_NOTE &&
       GET_OBJ_TYPE(obj) != ITEM_POTION) ||
      GET_OBJ_TYPE(obj) == ITEM_KEY)
  {
    log("Crash_is_unrentable: removing object %s", obj->short_description);
    return TRUE;
  }

  return FALSE;
}

static void Crash_extract_norents(struct obj_data *obj)
{
  if (obj)
  {
    Crash_extract_norents(obj->contains);
    Crash_extract_norents(obj->next_content);
    if (Crash_is_unrentable(obj))
      extract_obj(obj);
  }
}

static void Crash_extract_expensive(struct obj_data *obj)
{
  struct obj_data *tobj, *max;

  max = obj;
  for (tobj = obj; tobj; tobj = tobj->next_content)
    if (GET_OBJ_RENT(tobj) > GET_OBJ_RENT(max))
      max = tobj;
  extract_obj(max);
}

static void Crash_calculate_rent(struct obj_data *obj, int *cost)
{
  if (obj)
  {
    *cost += MAX(0, GET_OBJ_RENT(obj));
    Crash_calculate_rent(obj->contains, cost);
    Crash_calculate_rent(obj->next_content, cost);
  }
}

bool pet_save_objs(struct char_data *ch, struct char_data *owner, long int pet_idnum)
{
  int j = 0;
  int saved;

  for (j = 0; j < NUM_WEARS; j++)
    if (GET_EQ(ch, j))
    {
      /* recursive write-to-file function (like bags) */
      saved = Crash_save_pet(GET_EQ(ch, j), ch, owner, pet_idnum, j + 1);
      /* makes sure containers have proper weight for carrying objects with weight value */
      Crash_restore_weight(GET_EQ(ch, j));
      if (!saved)
        return false;
    }

  /* inventory: recursive write-to-file function (like bags) */
  saved = Crash_save_pet(ch->carrying, ch, owner, pet_idnum, 0);
  Crash_restore_weight(ch->carrying);
  if (!saved)
    return false;

  return true;
}

#ifdef OBJSAVE_DB
/* Start a player's object save transaction and delete the rows it replaces. */
static bool objsave_begin_player_save(struct char_data *ch)
{
  char query[256];
  char *escaped_name;
  bool deleted = false;

  if (mysql_query(conn, "start transaction;"))
  {
    log("SYSERR: Unable to start transaction for saving of player object data: %s",
        mysql_error(conn));
    return false;
  }
  /* Delete existing save data.  In the future may just flag these for deletion. */
  escaped_name = mysql_escape_string_alloc(conn, GET_NAME(ch));
  if (escaped_name != NULL)
  {
    snprintf(query, sizeof(query), "delete from player_save_objs where name = '%s';", escaped_name);
    deleted = !mysql_query(conn, query);
    free(escaped_name);
  }
  if (!deleted)
  {
    log("SYSERR: Unable to delete player object save data: %s", mysql_error(conn));
    mysql_query(conn, "rollback;");
  }
  return deleted;
}
#endif

/* Write a player's whole object save as one transaction, in place of the
 * last save's rows: the rent code, worn gear, bags and inventory. Objects
 * whose rows the database refused are not in it: the rest is committed, since
 * rolling back would lose more, and the staff are told whose they were.
 * Nothing leaves memory, so a save that did not reach the database can be
 * written again.
 *
 * @param unsaved set to the number of objects the database refused
 * @return TRUE when the save was committed */
static enum mysql_commit_result objsave_write_player_save(struct char_data *ch, int rentcode,
                                                          int cost, int *unsaved,
                                                          struct objsave_gear_imbue *imbue)
{
  char buf[MAX_INPUT_LENGTH] = {'\0'};
  int j, fd;
  FILE *fp;
  enum mysql_commit_result result = MYSQL_COMMIT_DONE;
  bool file_ok;

  *unsaved = 0;

  if ((!imbue && !objsave_finish_pending_imbue(ch)) ||
      !get_filename(buf, sizeof(buf), CRASH_FILE, GET_NAME(ch)))
    return MYSQL_COMMIT_REFUSED;

  if (imbue != NULL)
  {
    j = snprintf(imbue->mirror_path, sizeof(imbue->mirror_path), "%s.imbue.XXXXXX", buf);
    if (j < 0 || (size_t)j >= sizeof(imbue->mirror_path))
      return MYSQL_COMMIT_REFUSED;
    fd = mkstemp(imbue->mirror_path);
    if (fd < 0)
    {
      imbue->mirror_path[0] = '\0';
      return MYSQL_COMMIT_REFUSED;
    }
    fp = fdopen(fd, "w");
    if (fp == NULL)
    {
      close(fd);
      unlink(imbue->mirror_path);
      return MYSQL_COMMIT_REFUSED;
    }
  }
  else if (!(fp = fopen_restricted(buf, "w")))
    return MYSQL_COMMIT_REFUSED;

#ifdef OBJSAVE_DB
  if (!objsave_begin_player_save(ch))
  {
    fclose(fp);
    return MYSQL_COMMIT_REFUSED;
  }
#endif

  /* write to file rentcode: rentcode, time, cost for renting, gold, bank-gold */
  if (!objsave_write_rentcode(fp, rentcode, cost, ch, imbue ? imbue->receipt : NULL))
  {
#ifdef OBJSAVE_DB
    mysql_query(conn, "rollback;");
#endif
    fclose(fp);
    return MYSQL_COMMIT_REFUSED;
  }

  for (j = 0; j < NUM_WEARS; j++)
    if (GET_EQ(ch, j))
    {
      /* recursive write-to-file function (like bags) */
      *unsaved += Crash_save(GET_EQ(ch, j), ch, fp, j + 1);
      /* makes sure containers have proper weight for carrying objects with weight value */
      Crash_restore_weight(GET_EQ(ch, j));
    }

  *unsaved += Crash_save_bags(ch, fp);

  /* inventory: recursive write-to-file function (like bags) */
  *unsaved += Crash_save(ch->carrying, ch, fp, 0);

  /* makes sure containers have proper weight for carrying objects with weight value */
  Crash_restore_weight(ch->carrying);

  fprintf(fp, "$~\n");
  file_ok = !ferror(fp);
  if (fclose(fp) != 0)
    file_ok = false;

#ifdef OBJSAVE_DB
  if (imbue != NULL && (*unsaved > 0 || !file_ok))
  {
    mysql_query(conn, "rollback;");
    return MYSQL_COMMIT_REFUSED;
  }
  result = mysql_commit_transaction(conn);
  if (result != MYSQL_COMMIT_DONE)
  {
    log("SYSERR: Unable to confirm player object save for %s: %s", GET_NAME(ch), mysql_error(conn));
    return result;
  }
#endif
  if (*unsaved > 0)
    mudlog(BRF, LVL_STAFF, TRUE,
           "SYSERR: %d of %s's objects could not be saved; the rest were. The log names them.",
           *unsaved, GET_NAME(ch));
  return result;
}

#ifdef LUMINARI_CUTEST
static bool test_imbue_receipt_held;

void test_objsave_hold_imbue_receipt(bool hold)
{
  test_imbue_receipt_held = hold;
}
#endif

/* Read past the lost transaction's row lock before deciding whether to
 * refund the essence. An unreadable receipt leaves both objects in escrow. */
static enum mysql_commit_result objsave_read_imbue_receipt(struct char_data *ch,
                                                           const char *receipt)
{
  PREPARED_STMT *statement;
  enum mysql_commit_result result = MYSQL_COMMIT_UNANSWERED;

#ifdef LUMINARI_CUTEST
  if (test_imbue_receipt_held)
    return result;
#endif
  if (!ensure_mysql_connection(conn, __func__))
    return result;
  statement = mysql_stmt_create(conn);
  if (statement != NULL &&
      mysql_stmt_prepare_query(statement, "SELECT RIGHT(obj_save_header, 32) = ? FROM "
                                          "player_data WHERE name = ? LOCK IN SHARE MODE") &&
      mysql_stmt_bind_param_string(statement, 0, receipt) &&
      mysql_stmt_bind_param_string(statement, 1, GET_NAME(ch)) &&
      mysql_stmt_execute_prepared(statement) && mysql_stmt_fetch_row(statement))
    result = mysql_stmt_get_int(statement, 0) ? MYSQL_COMMIT_DONE : MYSQL_COMMIT_REFUSED;
  mysql_stmt_cleanup(statement);
  return result;
}

static void objsave_settle_imbue(struct char_data *ch, struct objsave_gear_imbue *imbue,
                                 enum mysql_commit_result result)
{
  struct obj_data *item = domain_event_world_resolve_object(imbue->target);
  struct obj_data *essence = domain_event_world_resolve_object(imbue->essence);
  char path[MAX_INPUT_LENGTH];

  ch->pending_gear_imbue = NULL;
  if (result == MYSQL_COMMIT_DONE)
  {
    if (!get_filename(path, sizeof(path), CRASH_FILE, GET_NAME(ch)) ||
        rename(imbue->mirror_path, path) != 0)
    {
      log("SYSERR: Could not publish committed imbue file mirror for %s.", GET_NAME(ch));
      unlink(imbue->mirror_path);
    }
    if (essence != NULL)
      extract_obj(essence);
    if (item != NULL)
    {
      if (item->carried_by == NULL)
        obj_to_char(item, ch);
      send_to_char(ch, "You finish imbuing %s.\r\n", item->short_description);
      if (IN_ROOM(ch) != NOWHERE)
        act("$n finishes imbuing $p.", false, ch, item, NULL, TO_ROOM);
    }
  }
  else
  {
    if (imbue->mirror_path[0])
      unlink(imbue->mirror_path);
    if (item != NULL)
    {
      item->wpn_spells[0] = imbue->original;
      item->gear_spell_source = imbue->original_source;
      if (item->carried_by == NULL)
        obj_to_char(item, ch);
    }
    if (essence != NULL)
      obj_to_char(essence, ch);
    send_to_char(ch,
                 "Your imbue could not be saved. The item and essence are in your inventory.\r\n");
  }
  free(imbue);
}

bool objsave_finish_pending_imbue(struct char_data *ch)
{
  struct objsave_gear_imbue *imbue = ch->pending_gear_imbue;
  enum mysql_commit_result result;

  if (imbue == NULL)
    return true;
  result = objsave_read_imbue_receipt(ch, imbue->receipt);
  if (result == MYSQL_COMMIT_UNANSWERED)
    return false;

  objsave_settle_imbue(ch, imbue, result);
  return true;
}

void objsave_forget_pending_imbue(struct char_data *ch)
{
  struct objsave_gear_imbue *imbue = ch->pending_gear_imbue;
  struct obj_data *item, *essence;

  if (imbue == NULL)
    return;
  ch->pending_gear_imbue = NULL;

  /* On extraction, the next login uses the database's authoritative save. */
  item = domain_event_world_resolve_object(imbue->target);
  essence = domain_event_world_resolve_object(imbue->essence);
  if (item != NULL)
    Crash_extract_objs(item);
  if (essence != NULL)
    Crash_extract_objs(essence);
  if (imbue->mirror_path[0])
    unlink(imbue->mirror_path);
  free(imbue);
}

void objsave_imbue_gear(struct char_data *ch, struct obj_data *item, struct obj_data *essence,
                        const struct weapon_spells *spell)
{
  static const char hex[] = "0123456789abcdef";
  unsigned char receipt[IMBUE_RECEIPT_BYTES];
  struct objsave_gear_imbue *imbue;
  enum mysql_commit_result result;
  int unsaved;

  if (conn == NULL || ch->pending_gear_imbue != NULL || item == NULL || essence == NULL ||
      item == essence || item->carried_by != ch || essence->carried_by != ch ||
      obj_has_gear_spells(item) || RAND_bytes(receipt, sizeof(receipt)) != 1)
  {
    send_to_char(ch, "You cannot save the imbue right now.\r\n");
    return;
  }
  CREATE(imbue, struct objsave_gear_imbue, 1);
  imbue->target = domain_event_object_handle(item);
  imbue->essence = domain_event_object_handle(essence);
  imbue->original = item->wpn_spells[0];
  imbue->original_source = item->gear_spell_source;
  for (size_t i = 0; i < sizeof(receipt); i++)
  {
    imbue->receipt[2 * i] = hex[receipt[i] >> 4];
    imbue->receipt[2 * i + 1] = hex[receipt[i] & 15];
  }

  obj_from_char(essence);
  item->wpn_spells[0] = *spell;
  item->gear_spell_source = GEAR_SPELL_CRAFTED;
  result = objsave_write_player_save(ch, RENT_CRASH, 0, &unsaved, imbue);
  if (result == MYSQL_COMMIT_UNANSWERED)
    result = objsave_read_imbue_receipt(ch, imbue->receipt);

  if (result == MYSQL_COMMIT_UNANSWERED)
  {
    obj_from_char(item);
    ch->pending_gear_imbue = imbue;
    send_to_char(
        ch, "The save has not replied. Your item and essence are held while it is checked.\r\n");
    log("SYSERR: Imbue for %s awaiting confirmation of an inventory save.", GET_NAME(ch));
    return;
  }

  objsave_settle_imbue(ch, imbue, result);
}

/* The save a character leaves the game with: rent, idle and cryo. Its objects
 * leave memory with it whether the save was written or not, because
 * extract_char() drops what a character still holds in the room, beside a
 * save that holds it too. So a save that did not reach the database is
 * written once more, on the session the connection has by then: the save
 * replaces the last one whole, whatever the first attempt left. If that
 * fails too, the database keeps the last save that reached it, and the staff
 * are told. */
static void objsave_save_and_extract(struct char_data *ch, int rentcode, int cost)
{
  int unsaved;
  int j;

  if (objsave_write_player_save(ch, rentcode, cost, &unsaved, NULL) != MYSQL_COMMIT_DONE &&
      objsave_write_player_save(ch, rentcode, cost, &unsaved, NULL) != MYSQL_COMMIT_DONE)
    mudlog(BRF, LVL_STAFF, TRUE,
           "SYSERR: %s's objects could not be saved as the character left the game; the "
           "database keeps the last save that reached it.",
           GET_NAME(ch));

  /* The player will reload from the database. Discard any remaining escrow
   * together with the ordinary inventory so extraction cannot restore only
   * the escrowed objects and replace the player's complete snapshot. */
  objsave_forget_pending_imbue(ch);

  /* recursively remove objects and their contents */
  for (j = 0; j < NUM_WEARS; j++)
    if (GET_EQ(ch, j))
      Crash_extract_objs(GET_EQ(ch, j));
  for (j = 1; j <= MAX_BAGS; j++)
    Crash_extract_objs(get_char_bag(ch, j));
  Crash_extract_objs(ch->carrying);
}

/* Save a player's objects while they play. FALSE when the save failed or was
 * incomplete: PLR_CRASH is then set, whether or not it was when the save
 * began, so the next crash-save pass saves the player again. */
bool Crash_crashsave(struct char_data *ch)
{
  int unsaved;

  if (IS_NPC(ch))
    return false;

  if (objsave_write_player_save(ch, RENT_CRASH, 0, &unsaved, NULL) != MYSQL_COMMIT_DONE ||
      unsaved > 0)
  {
    SET_BIT_AR(PLR_FLAGS(ch), PLR_CRASH);
    return false;
  }

  REMOVE_BIT_AR(PLR_FLAGS(ch), PLR_CRASH);
  return true;
}

void Crash_idlesave(struct char_data *ch)
{
  int j;
  int cost, cost_eq;

  if (IS_NPC(ch))
    return;

  Crash_extract_norent_eq(ch);
  Crash_extract_norents(ch->carrying);

  cost = 0;
  Crash_calculate_rent(ch->carrying, &cost);

  cost_eq = 0;
  for (j = 0; j < NUM_WEARS; j++)
    Crash_calculate_rent(GET_EQ(ch, j), &cost_eq);

  cost += cost_eq;
  cost *= 2; /* forcerent cost is 2x normal rent */

  if (cost > GET_GOLD(ch) + GET_BANK_GOLD(ch))
  {
    for (j = 0; j < NUM_WEARS; j++) /* Unequip players with low gold. */
      if (GET_EQ(ch, j))
        obj_to_char(unequip_char(ch, j), ch);

    while ((cost > GET_GOLD(ch) + GET_BANK_GOLD(ch)) && ch->carrying)
    {
      Crash_extract_expensive(ch->carrying);
      cost = 0;
      Crash_calculate_rent(ch->carrying, &cost);
      cost *= 2;
    }
  }

  objsave_save_and_extract(ch, RENT_TIMEDOUT, cost);
}

/* primary function for saving player object file, will extract objs once
 * the save is written */
void Crash_rentsave(struct char_data *ch, int cost)
{
  if (IS_NPC(ch))
    return;

  /* get rid of all !rent items */
  Crash_extract_norent_eq(ch);
  Crash_extract_norents(ch->carrying);

  objsave_save_and_extract(ch, RENT_RENTED, cost);
}

/* write to file rentcode: rentcode, time, cost for renting, gold, bank-gold */
static int objsave_write_rentcode(FILE *fl, int rentcode, int cost_per_day, struct char_data *ch,
                                  const char *receipt)
{
#ifdef OBJSAVE_DB
  char buf[2048]; /* For MySQL insert. */
  char *escaped_name = mysql_escape_string_alloc(conn, GET_NAME(ch));
  bool updated = false;

  if (escaped_name != NULL)
  {
    snprintf(buf, sizeof(buf),
             "UPDATE player_data SET obj_save_header = '%d %ld %d %d %d 0%s%s' WHERE name = '%s'",
             rentcode, (long)time(0), cost_per_day, GET_GOLD(ch), GET_BANK_GOLD(ch),
             receipt != NULL ? " " : "", receipt != NULL ? receipt : "", escaped_name);
    updated = !mysql_query(conn, buf) && (receipt == NULL || mysql_affected_rows(conn) == 1);
    free(escaped_name);
  }
  if (!updated)
  {
    log("SYSERR: Unable to INSERT obj_save_header into PLAYER_DATA: %s", mysql_error(conn));
    return FALSE;
  }
#endif

  if (fprintf(fl, "%d %ld %d %d %d %d\r\n", rentcode, (long)time(0), cost_per_day, GET_GOLD(ch),
              GET_BANK_GOLD(ch), 0) < 1)
  {
    perror("Syserr: Writing rent code");
    return FALSE;
  }
  return TRUE;
}

void Crash_cryosave(struct char_data *ch, int cost)
{
  if (IS_NPC(ch))
    return;

  Crash_extract_norent_eq(ch);
  Crash_extract_norents(ch->carrying);

  award_gold(ch, -cost);

  objsave_save_and_extract(ch, RENT_CRYO, 0);
  SET_BIT_AR(PLR_FLAGS(ch), PLR_CRYO);
}

/* Routines used for the receptionist. */
static void Crash_rent_deadline(struct char_data *ch, struct char_data *recep, long cost)
{
  long rent_deadline;
  char buf[MAX_STRING_LENGTH] = {'\0'};

  if (!cost)
    return;

  rent_deadline = ((GET_GOLD(ch) + GET_BANK_GOLD(ch)) / cost);
  snprintf(buf, sizeof(buf),
           "$n tells you, 'You can rent for %ld day%s with the gold you have\r\n"
           "on hand and in the bank.'\r\n",
           rent_deadline, rent_deadline != 1 ? "s" : "");
  act(buf, FALSE, recep, 0, ch, TO_VICT);
}

static int Crash_report_unrentables(struct char_data *ch, struct char_data *recep,
                                    struct obj_data *obj)
{
  char buf[128];
  int has_norents = 0;

  if (obj)
  {
    if (Crash_is_unrentable(obj))
    {
      has_norents = 1;
      snprintf(buf, sizeof(buf), "$n tells you, 'You cannot store %s.'", OBJS(obj, ch));
      act(buf, FALSE, recep, 0, ch, TO_VICT);
    }
    has_norents += Crash_report_unrentables(ch, recep, obj->contains);
    has_norents += Crash_report_unrentables(ch, recep, obj->next_content);
  }
  return (has_norents);
}

static void Crash_report_rent(struct char_data *ch, struct char_data *recep, struct obj_data *obj,
                              long *cost, long *nitems, int display, int factor)
{
  static char buf[MEDIUM_STRING] = {'\0'};

  if (obj)
  {
    if (!Crash_is_unrentable(obj))
    {
      (*nitems)++;
      *cost += MAX(0, (GET_OBJ_RENT(obj) * factor));
      if (display)
      {
        snprintf(buf, sizeof(buf), "$n tells you, '%5d coins for %s..'",
                 (GET_OBJ_RENT(obj) * factor), OBJS(obj, ch));
        act(buf, FALSE, recep, 0, ch, TO_VICT);
      }
    }
    Crash_report_rent(ch, recep, obj->contains, cost, nitems, display, factor);
    Crash_report_rent(ch, recep, obj->next_content, cost, nitems, display, factor);
  }
}

static int Crash_offer_rent(struct char_data *ch, struct char_data *recep, int display, int factor)
{
  char buf[MAX_INPUT_LENGTH] = {'\0'};
  int i;
  long totalcost = 0, numitems = 0, norent;

  norent = Crash_report_unrentables(ch, recep, ch->carrying);
  for (i = 0; i < NUM_WEARS; i++)
    norent += Crash_report_unrentables(ch, recep, GET_EQ(ch, i));

  if (norent)
    return FALSE;

  totalcost = (long)CONFIG_MIN_RENT_COST * factor;

  Crash_report_rent(ch, recep, ch->carrying, &totalcost, &numitems, display, factor);

  for (i = 0; i < NUM_WEARS; i++)
    Crash_report_rent(ch, recep, GET_EQ(ch, i), &totalcost, &numitems, display, factor);

  if (!numitems)
  {
    act("$n tells you, 'But you are not carrying anything!  Just quit!'", FALSE, recep, 0, ch,
        TO_VICT);
    return FALSE;
  }
  if (numitems > CONFIG_MAX_OBJ_SAVE)
  {
    snprintf(buf, sizeof(buf), "$n tells you, 'Sorry, but I cannot store more than %d items.'",
             CONFIG_MAX_OBJ_SAVE);
    act(buf, FALSE, recep, 0, ch, TO_VICT);
    return FALSE;
  }
  if (display)
  {
    snprintf(buf, sizeof(buf), "$n tells you, 'Plus, my %d coin fee..'",
             CONFIG_MIN_RENT_COST * factor);
    act(buf, FALSE, recep, 0, ch, TO_VICT);
    snprintf(buf, sizeof(buf), "$n tells you, 'For a total of %ld coins%s.'", totalcost,
             (factor == RENT_FACTOR ? " per day" : ""));
    act(buf, FALSE, recep, 0, ch, TO_VICT);
    if (totalcost > GET_GOLD(ch) + GET_BANK_GOLD(ch))
    {
      act("$n tells you, '...which I see you can't afford.'", FALSE, recep, 0, ch, TO_VICT);
      return FALSE;
    }
    else if (factor == RENT_FACTOR)
      Crash_rent_deadline(ch, recep, totalcost);
  }
  return ((int)totalcost);
}

static int gen_receptionist(struct char_data *ch, struct char_data *recep, int cmd,
                            char *arg __attribute__((unused)), int mode)
{
  int cost;
  char buf[128];
  const char *action_table[] = {"smile", "dance", "sigh",    "blush", "burp",
                                "cough", "fart",  "twiddle", "yawn"};

  if (!cmd && !rand_number(0, 5))
  {
    do_action(recep, NULL, find_command(action_table[rand_number(0, 8)]), 0);
    return (FALSE);
  }

  if (!ch->desc || IS_NPC(ch))
    return (FALSE);

  if (!CMD_IS("offer") && !CMD_IS("rent"))
    return (FALSE);

  if (!AWAKE(recep))
  {
    send_to_char(ch, "%s is unable to talk to you...\r\n", HSSH(recep));
    return (TRUE);
  }

  if (!CAN_SEE(recep, ch))
  {
    act("$n says, 'I don't deal with people I can't see!'", FALSE, recep, 0, 0, TO_ROOM);
    return (TRUE);
  }

  if (CONFIG_FREE_RENT)
  {
    act("$n tells you, 'Rent is free here.  Just quit, and your objects will be saved!'", FALSE,
        recep, 0, ch, TO_VICT);
    return TRUE;
  }

  if (CMD_IS("rent"))
  {
    if (!(cost = Crash_offer_rent(ch, recep, FALSE, mode)))
      return (TRUE);
    if (mode == RENT_FACTOR)
      snprintf(buf, sizeof(buf), "$n tells you, 'Rent will cost you %d gold coins per day.'", cost);
    else if (mode == CRYO_FACTOR)
      snprintf(buf, sizeof(buf), "$n tells you, 'It will cost you %d gold coins to be frozen.'",
               cost);
    act(buf, FALSE, recep, 0, ch, TO_VICT);

    if (cost > GET_GOLD(ch) + GET_BANK_GOLD(ch))
    {
      act("$n tells you, '...which I see you can't afford.'", FALSE, recep, 0, ch, TO_VICT);
      return (TRUE);
    }
    if (cost && (mode == RENT_FACTOR))
      Crash_rent_deadline(ch, recep, cost);

    if (mode == RENT_FACTOR)
    {
      act("$n stores your belongings and helps you into your private chamber.", FALSE, recep, 0, ch,
          TO_VICT);
      Crash_rentsave(ch, cost);
      mudlog(NRM, MAX(LVL_IMMORT, GET_INVIS_LEV(ch)), TRUE, "%s has rented (%d/day, %d tot.)",
             GET_NAME(ch), cost, GET_GOLD(ch) + GET_BANK_GOLD(ch));
    }
    else
    { /* cryo */
      act("$n stores your belongings and helps you into your private chamber.\r\n"
          "A white mist appears in the room, chilling you to the bone...\r\n"
          "You begin to lose consciousness...",
          FALSE, recep, 0, ch, TO_VICT);
      Crash_cryosave(ch, cost);
      mudlog(NRM, MAX(LVL_IMMORT, GET_INVIS_LEV(ch)), TRUE, "%s has cryo-rented.", GET_NAME(ch));
      SET_BIT_AR(PLR_FLAGS(ch), PLR_CRYO);
    }

    act("$n helps $N into $S private chamber.", FALSE, recep, 0, ch, TO_NOTVICT);

    GET_LOADROOM(ch) = GET_ROOM_VNUM(IN_ROOM(ch));
    extract_char(ch); /* It saves. */
  }
  else
  {
    Crash_offer_rent(ch, recep, TRUE, mode);
    act("$N gives $n an offer.", FALSE, ch, 0, recep, TO_ROOM);
  }
  return (TRUE);
}

SPECIAL(receptionist)
{
  return (gen_receptionist(ch, (struct char_data *)me, cmd, argument, RENT_FACTOR));
}

SPECIAL(cryogenicist)
{
  return (gen_receptionist(ch, (struct char_data *)me, cmd, argument, CRYO_FACTOR));
}

int Crash_save_single(struct char_data *ch, uint64_t *obj_usec, uint64_t *char_usec)
{
  struct timeval t_start, t_mid, t_end;
  uint64_t o_time = 0, c_time = 0;
  enum perf_sql_category previous_sql_category;
  bool objects_saved;
  bool character_saved;

  if (!ch || IS_NPC(ch))
    return 0;

  gettimeofday(&t_start, NULL);
  PERF_PROF_ENTER_SAMPLED(pr_crash_object_save_, "save.crash_object");
  previous_sql_category = PERF_sql_scope_set(PERF_SQL_CRASH_OBJECT);
  objects_saved = Crash_crashsave(ch);
  PERF_sql_scope_restore(previous_sql_category);
  PERF_PROF_EXIT(pr_crash_object_save_);
  gettimeofday(&t_mid, NULL);
  PERF_PROF_ENTER_SAMPLED(pr_crash_character_save_, "save.crash_character");
  character_saved = save_char_checked(ch, 0);
  PERF_PROF_EXIT(pr_crash_character_save_);
  gettimeofday(&t_end, NULL);

  o_time = (t_mid.tv_sec - t_start.tv_sec) * 1000000ULL + (t_mid.tv_usec - t_start.tv_usec);
  c_time = (t_end.tv_sec - t_mid.tv_sec) * 1000000ULL + (t_end.tv_usec - t_mid.tv_usec);

  if (obj_usec)
    *obj_usec = o_time;
  if (char_usec)
    *char_usec = c_time;

  /* A failed or incomplete object save leaves the flag for the next pass. */
  if (objects_saved && character_saved)
    REMOVE_BIT_AR(PLR_FLAGS(ch), PLR_CRASH);

  if (o_time + c_time > 100000ULL) /* > 100ms */
  {
    log("PERFMON [SAVE]: Slow save for player '%s': objsave=%llu usec, charsave=%llu usec (total "
        "%llu usec)",
        GET_NAME(ch), (unsigned long long)o_time, (unsigned long long)c_time,
        /* NOLINTNEXTLINE(bugprone-misplaced-widening-cast) -- both 64 bits; %llu needs the cast */
        (unsigned long long)(o_time + c_time));
  }

  return character_saved ? 1 : 0;
}

enum persistence_step_result Crash_save_incremental(int max_saves)
{
  static struct descriptor_data *next_d = NULL;
  static int remaining_to_check = 0;
  struct descriptor_data *d;
  int saved_count = 0;
  int total_descs = 0;
  bool found = false;

  for (d = descriptor_list; d; d = d->next)
    total_descs++;

  if (total_descs == 0)
  {
    next_d = NULL;
    remaining_to_check = 0;
    return PERSISTENCE_STEP_COMPLETE;
  }

  if (next_d != NULL && remaining_to_check > 0)
  {
    for (d = descriptor_list; d; d = d->next)
    {
      if (d == next_d)
      {
        found = true;
        break;
      }
    }
    if (!found)
    {
      next_d = descriptor_list;
      remaining_to_check = total_descs;
    }
  }
  else
  {
    next_d = descriptor_list;
    remaining_to_check = total_descs;
  }

  d = next_d;
  while (d != NULL && remaining_to_check > 0 && (max_saves <= 0 || saved_count < max_saves))
  {
    struct descriptor_data *curr_d = d;
    d = d->next ? d->next : descriptor_list;
    remaining_to_check--;

    if (STATE(curr_d) == CON_PLAYING && curr_d->character && !IS_NPC(curr_d->character) &&
        PLR_FLAGGED(curr_d->character, PLR_CRASH))
    {
      if (!Crash_save_single(curr_d->character, NULL, NULL))
      {
        /* Retry this same dirty character after the scheduler backoff.  Keep
         * only the pointer value; the next call resolves it against the live
         * descriptor list before dereferencing it. */
        next_d = curr_d;
        remaining_to_check++;
        return PERSISTENCE_STEP_FAILURE;
      }
      saved_count++;
    }
  }

  next_d = d;
  if (remaining_to_check == 0)
  {
    next_d = NULL;
    return PERSISTENCE_STEP_COMPLETE;
  }
  return saved_count > 0 ? PERSISTENCE_STEP_PROGRESS : PERSISTENCE_STEP_IDLE;
}

void Crash_save_all(void)
{
  struct descriptor_data *d;
  for (d = descriptor_list; d; d = d->next)
  {
    if ((STATE(d) == CON_PLAYING) && d->character && !IS_NPC(d->character))
    {
      if (PLR_FLAGGED(d->character, PLR_CRASH))
      {
        Crash_save_single(d->character, NULL, NULL);
      }
    }
  }
}

static void objsave_sync_loaded_objects(obj_save_data *loaded)
{
  obj_save_data *current;

  /* Saved properties can add or remove work that the prototype registered. */
  for (current = loaded; current != NULL; current = current->next)
  {
    autoproc_registry_sync(current->obj);
    point_update_object_sync(current->obj);
  }
}

/* Parses the object records stored in fl, and returns the first object in a
 * linked list, which also handles location if worn. This list can then be
 * handled by house code, listrent code, autoeq code, etc. */
obj_save_data *objsave_parse_objects(FILE *fl)
{
  obj_save_data *head, *current, *tempsave;
  char f1[128], f2[128], f3[128], f4[128], line[OBJSAVE_LINE_SIZE];
  int t[NUM_OBJ_VAL_POSITIONS], i, j = 0, nr, abilities_left = -1;
  struct obj_data *temp;

  CREATE(current, obj_save_data, 1);
  head = current;
  current->locate = 0;

  temp = NULL;

  while (TRUE)
  {
    char tag[8];
    int num;

    /* if the file is done, wrap it all up */
    if (get_line(fl, line) == FALSE || (*line == '$' && line[1] == '~'))
    {
      if (temp == NULL && current->obj == NULL)
      {
        /* Remove current from list. */
        tempsave = head;
        if (tempsave == current)
        {
          free(current);
          head = NULL;
        }
        else
        {
          while (tempsave && tempsave->next != current)
          {
            tempsave = tempsave->next;
          }
          if (tempsave)
            tempsave->next = NULL;
          free(current);
        }
      }
      else if (temp != NULL && current->obj == NULL)
        current->obj = temp;
      else if (temp == NULL && current->obj != NULL)
      {
        /* Do nothing. */
      }
      else if (temp != NULL && current->obj != NULL)
      {
        if (temp != current->obj)
          log("inconsistent object pointers in objsave_parse_objects: %p/%p", temp, current->obj);
      }

      break;
    }

    /* get_line() reads at most READ_SIZE-1 bytes. An ability's command can
     * fill a player input line, so read the remainder of this field too. */
    if (!strncmp(line, "SpAb:", 5) && strlen(line) == READ_SIZE - 1)
    {
      size_t length = strlen(line);

      if (fgets(line + length, (int)(sizeof(line) - length), fl) != NULL)
      {
        length = strlen(line);
        while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r'))
          line[--length] = '\0';
      }
    }

    /* if it's a new record, wrap up the old one, and make space for a new one */
    if (*line == '#')
    {
      abilities_left = -1;
      /* check for false alarm. */
      if (strict_sscanf(line, "#%d", &nr) == 1)
      {
        /* If we attempt to load an object with a legal VNUM 0-65534, that
         * does not exist, skip it. If the object has a VNUM of NOTHING or
         * NOWHERE, then we assume it doesn't exist on purpose. (Custom Item,
         * Coins, Corpse, etc...) */
        if (nr != (int)NOTHING && real_object(nr) == NOTHING)
        {
          log("SYSERR: Prevented loading of non-existant item #%d.", nr);
          /* MEMORY LEAK FIX: Free any existing temp object before continuing */
          if (temp)
          {
            extract_obj(temp);
            temp = NULL;
          }
          continue;
        }

        if (temp)
        {
          current->obj = temp;
          CREATE(current->next, obj_save_data, 1);
          current = current->next;

          current->locate = 0;
          temp = NULL;
        }
      }
      else
        continue;

      /* we have the number, check it, load obj. */
      if (nr == (int)NOTHING)
      { /* then it is unique */
        /* MEMORY LEAK FIX: Free any existing temp object before creating unique object */
        if (temp)
        {
          log("SYSERR: Orphaned object found before creating unique object - extracting");
          extract_obj(temp);
          temp = NULL;
        }
        temp = create_obj();
        temp->item_number = NOTHING;
      }
      else if (nr < 0)
      {
        /* MEMORY LEAK FIX: Free any existing temp object before skipping invalid vnums */
        if (temp)
        {
          log("SYSERR: Orphaned object found before invalid vnum %d - extracting", nr);
          extract_obj(temp);
          temp = NULL;
        }
        continue;
      }
      else
      {
        if (real_object(nr) != NOTHING)
        {
          /* MEMORY LEAK FIX: Before creating a new object, free any orphaned temp object
           * This can happen when parsing malformed save files where properties are missing */
          if (temp)
          {
            log("SYSERR: Orphaned object found before loading vnum %d - extracting", nr);
            extract_obj(temp);
            temp = NULL;
          }

          temp = read_object(nr, VIRTUAL);
          /* Object created - continue to parse its properties */
        }
        else
        {
          log("Nonexistent object %d found in rent file.", nr);
          /* MEMORY LEAK FIX: Free any existing temp object before continuing
           * When an object doesn't exist, we skip it but must clean up first */
          if (temp)
          {
            extract_obj(temp);
            temp = NULL;
          }
        }
      }

      /* Reset the counter for spellbooks. */
      j = 0;

      /* The record header is not an object property. */
      continue;
    }

    /* If "temp" is NULL, we are most likely progressing through
     * a non-existant object, so just keep continuing till we find
     * the next object */
    if (temp == NULL)
      continue;

    /* Should never get here, but since we did in the past, I'll put
     * a safety check in.
    if (temp == NULL) {
      log("SYSERR: Attempting to parse obj_save_data on NULL object.");
      abort();
    }
     */

    tag_argument(line, tag);
    num = parse_int(line);
    /* we need an incrementor here */

    switch (*tag)
    {
    case 'A':
      if (!strcmp(tag, "ADes"))
      {
        char error[40];
        snprintf(error, sizeof(error) - 1, "rent(Ades):%s", temp->name);
        temp->action_description = fread_string(fl, error);
      }
      else if (!strcmp(tag, "Aff "))
      {
        t[4] = 0;
        strict_sscanf(line, "%d %d %d %d %d", &t[0], &t[1], &t[2], &t[3], &t[4]);
        if (t[0] < MAX_OBJ_AFFECT)
        {
          temp->affected[t[0]].location = t[1];
          temp->affected[t[0]].modifier = t[2];
          temp->affected[t[0]].bonus_type = t[3];
          temp->affected[t[0]].specific = t[4];
        }
      }
      else if (!strcmp(tag, "Actv"))
      {
        strict_sscanf(line, "%d %d %d %d %d", &t[0], &t[1], &t[2], &t[3], &t[4]);
        temp->activate_spell[ACT_SPELL_LEVEL] = t[0];
        temp->activate_spell[ACT_SPELL_SPELLNUM] = t[1];
        temp->activate_spell[ACT_SPELL_CURRENT_USES] = t[2];
        temp->activate_spell[ACT_SPELL_MAX_USES] = t[3];
        temp->activate_spell[ACT_SPELL_COOLDOWN] = t[4];
      }
      else if (!strcmp(tag, "AMrk"))
      {
        if (temp->arcane_mark)
          free(temp->arcane_mark);
        temp->arcane_mark = strdup(line);
      }
      break;
    case 'C':
      if (!strcmp(tag, "Cost"))
        GET_OBJ_COST(temp) = num;
      break;
    case 'D':
      if (!strcmp(tag, "Desc"))
        temp->description = strdup(line);
      break;
    case 'E':
      if (!strcmp(tag, "EDes"))
      {
        struct extra_descr_data *new_desc;
        char error[40];
        snprintf(error, sizeof(error) - 1, "rent(Edes): %s", temp->name);
        // if (temp->item_number != NOTHING && // Regular object
        //     temp->ex_description &&         // with ex_desc == prototype
        //     (temp->ex_description ==
        //      obj_proto[real_object(temp->item_number)].ex_description))
        temp->ex_description = NULL;
        CREATE(new_desc, struct extra_descr_data, 1);
        new_desc->keyword = fread_string(fl, error);
        new_desc->description = fread_string(fl, error);
        new_desc->next = temp->ex_description;
        temp->ex_description = new_desc;
      }
      break;
    case 'F':
      if (!strcmp(tag, "Flag"))
      {
        if (sscanf(line, "%127s %127s %127s %127s", f1, f2, f3, f4) != 4)
        {
          log("SYSERR: Invalid Flag record in object save file: %s", line);
          break;
        }
        GET_OBJ_EXTRA(temp)
        [0] = (int)asciiflag_conv(f1);
        GET_OBJ_EXTRA(temp)
        [1] = (int)asciiflag_conv(f2);
        GET_OBJ_EXTRA(temp)
        [2] = (int)asciiflag_conv(f3);
        GET_OBJ_EXTRA(temp)
        [3] = (int)asciiflag_conv(f4);
      }
      break;
    case 'G':
      if (!strcmp(tag, "GSpL") && !objsave_read_gear_spells(temp, line))
      {
        log("SYSERR: Invalid gear-spell override in saved object %d.", nr);
        extract_obj(temp);
        temp = NULL;
        current->locate = 0;
        continue;
      }
      break;
    case 'L':
      if (!strcmp(tag, "Loc "))
        current->locate = num;
      else if (!strcmp(tag, "Levl"))
        GET_OBJ_LEVEL(temp) = num;
      break;
    case 'M':
      if (!strcmp(tag, "Mats"))
        GET_OBJ_MATERIAL(temp) = num;
      break;
    case 'N':
      if (!strcmp(tag, "Name"))
        temp->name = strdup(line);
      break;
    case 'P':
      if (!strcmp(tag, "Perm"))
      {
        if (sscanf(line, "%127s %127s %127s %127s", f1, f2, f3, f4) != 4)
        {
          log("SYSERR: Invalid Perm record in object save file: %s", line);
          break;
        }
        GET_OBJ_AFFECT(temp)
        [0] = (int)asciiflag_conv(f1);
        GET_OBJ_AFFECT(temp)
        [1] = (int)asciiflag_conv(f2);
        GET_OBJ_AFFECT(temp)
        [2] = (int)asciiflag_conv(f3);
        GET_OBJ_AFFECT(temp)
        [3] = (int)asciiflag_conv(f4);
      }
      else if (!strcmp(tag, "Prm2"))
      {
        if (sscanf(line, "%127s %127s %127s %127s", f1, f2, f3, f4) != 4)
        {
          log("SYSERR: Invalid Prm2 record in object save file: %s", line);
          break;
        }
        GET_OBJ2_PERM(temp)
        [0] = (int)asciiflag_conv(f1);
        GET_OBJ2_PERM(temp)
        [1] = (int)asciiflag_conv(f2);
        GET_OBJ2_PERM(temp)
        [2] = (int)asciiflag_conv(f3);
        GET_OBJ2_PERM(temp)
        [3] = (int)asciiflag_conv(f4);
      }
      break;
      if (!strcmp(tag, "Prof"))
        GET_OBJ_PROF(temp) = num;
      break;
    case 'R':
      if (!strcmp(tag, "Rent"))
        GET_OBJ_RENT(temp) = num;
      else if (!strcmp(tag, "RtID"))
      {
        if (temp->restring_identifier)
          free(temp->restring_identifier);
        temp->restring_identifier = strdup(line);
      }
      break;
    case 'S':
      if (!strcmp(tag, "Shrt"))
        temp->short_description = strdup(line);
      else if (!strcmp(tag, "Size"))
        GET_OBJ_SIZE(temp) = num;
      else if (!strcmp(tag, "Sort"))
        GET_OBJ_SORT(temp) = num;
      else if (!strcmp(tag, "Spbk"))
      {
        strict_sscanf(line, "%d %d", &t[0], &t[1]);
        if (j < SPELLBOOK_SIZE)
        {
          if (!temp->sbinfo)
          {
            CREATE(temp->sbinfo, struct obj_spellbook_spell, SPELLBOOK_SIZE);
            memset((char *)temp->sbinfo, 0, SPELLBOOK_SIZE * sizeof(struct obj_spellbook_spell));
          }

          temp->sbinfo[j].spellname = (ush_int)t[0];
          temp->sbinfo[j].pages = (ubyte)t[1];
          j++;
        }
      }
      else if (!strcmp(tag, "SpCt"))
      {
        if (!objsave_begin_ability_list(temp, line, &abilities_left))
          log("SYSERR: Invalid special ability list in object save data.");
      }
      else if (!strcmp(tag, "SpAb"))
      {
        if (!objsave_load_ability(temp, line, &abilities_left))
          log("SYSERR: Invalid special ability in object save data.");
      }
      break;
    case 'T':
      if (!strcmp(tag, "Type"))
        GET_OBJ_TYPE(temp) = num;
      break;
    case 'W':
      if (!strcmp(tag, "Wear"))
      {
        if (sscanf(line, "%127s %127s %127s %127s", f1, f2, f3, f4) != 4)
        {
          log("SYSERR: Invalid Wear record in object save file: %s", line);
          break;
        }
        GET_OBJ_WEAR(temp)
        [0] = (int)asciiflag_conv(f1);
        GET_OBJ_WEAR(temp)
        [1] = (int)asciiflag_conv(f2);
        GET_OBJ_WEAR(temp)
        [2] = (int)asciiflag_conv(f3);
        GET_OBJ_WEAR(temp)
        [3] = (int)asciiflag_conv(f4);
      }
      else if (!strcmp(tag, "Wght"))
        GET_OBJ_WEIGHT(temp) = num;
      break;
    case 'V':
      if (!strcmp(tag, "Vals"))
      {
        /* Initialize the values. */
        for (i = 0; i < NUM_OBJ_VAL_POSITIONS; i++)
          t[i] = 0;
        strict_sscanf(line, "%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d", &t[0], &t[1], &t[2],
                      &t[3], &t[4], &t[5], &t[6], &t[7], &t[8], &t[9], &t[10], &t[11], &t[12],
                      &t[13], &t[14], &t[15]);
        for (i = 0; i < NUM_OBJ_VAL_POSITIONS; i++)
          GET_OBJ_VAL(temp, i) = t[i];
      }
      break;
    default:
      log("Unknown tag in rentfile: %s", tag);
    }

    /* no longer allowing untyped gear affection -zusuk */
    for (i = 0; i < MAX_OBJ_AFFECT; i++)
    {
      if (temp->affected[i].modifier)
      {
        if (temp->affected[i].bonus_type == BONUS_TYPE_UNDEFINED)
        {
          temp->affected[i].bonus_type = BONUS_TYPE_ENHANCEMENT;
        }
      }
    }

  } // end big while loop

  objsave_sync_loaded_objects(head);
  return head;
}

/* Parses the object records stored in the db, and returns the first object in a
 * linked list, which also handles location if worn. This list can then be
 * handled by house code, listrent code, autoeq code, etc. */
obj_save_data *objsave_parse_objects_db(char *name, room_vnum house_vnum)
{
  obj_save_data *head, *current, *tempsave;
  char f1[128], f2[128], f3[128], f4[128];
  int t[NUM_OBJ_VAL_POSITIONS], i, nr;
  struct obj_data *temp;
  /* MySql Data Structures */
  MYSQL_RES *result;
  MYSQL_ROW row;
  char buf[1024];
  char *serialized_obj;
  int locate;
  int obj_db_idnum = 0;
  int loading_house_data =
      0; /* Track query type: 0=player with idnum, 1=house with idnum, 2=house no idnum, 3=player no idnum */

  char **lines; /* Storage for tokenized serialization */
  char **line;  /* Token iterator */

  if (house_vnum == NOWHERE)
  {
    snprintf(buf, sizeof(buf),
             "SELECT   serialized_obj, idnum "
             "FROM     player_save_objs "
             "WHERE    name = '%s' "
             "ORDER BY creation_date ASC;",
             name);

    if (mysql_query(conn, buf))
    {
      log("SYSERR: Unable to SELECT from player_save_objs: %s", mysql_error(conn));
      /* Try without idnum column for compatibility with dev server */
      snprintf(buf, sizeof(buf),
               "SELECT   serialized_obj "
               "FROM     player_save_objs "
               "WHERE    name = '%s' "
               "ORDER BY creation_date ASC;",
               name);

      if (mysql_query(conn, buf))
      {
        log("SYSERR: Unable to SELECT from player_save_objs (without idnum): %s",
            mysql_error(conn));
        exit(1); /* Still exit if both queries fail - this maintains original behavior */
      }
      loading_house_data = 3; /* Mark that we're using player data without idnum */
    }

    if (!(result = mysql_store_result(conn)))
    {
      log("SYSERR: Unable to SELECT from player_save_objs: %s", mysql_error(conn));
      exit(1);
    }
  }
  else
  {
    /* house_vnum was given, so load the house data instead. */
    loading_house_data = 1;
    /* Try to select both columns - if idnum doesn't exist, MySQL will error but we handle it */
    snprintf(buf, sizeof(buf),
             "SELECT   serialized_obj, idnum "
             "FROM     house_data "
             "WHERE    vnum = '%" PRI_IDX "' "
             "ORDER BY creation_date ASC;",
             house_vnum);

    if (mysql_query(conn, buf))
    {
      log("SYSERR: Unable to SELECT from house_data: %s", mysql_error(conn));
      /* Try without idnum column for compatibility with older schema */
      snprintf(buf, sizeof(buf),
               "SELECT   serialized_obj "
               "FROM     house_data "
               "WHERE    vnum = '%" PRI_IDX "' "
               "ORDER BY creation_date ASC;",
               house_vnum);

      if (mysql_query(conn, buf))
      {
        log("SYSERR: Unable to SELECT from house_data (without idnum): %s", mysql_error(conn));
        log("WARNING: Skipping house data loading for vnum %" PRI_IDX, house_vnum);
        return NULL;
      }
      loading_house_data = 2; /* Mark that we're using the fallback query */
    }

    if (!(result = mysql_store_result(conn)))
    {
      log("SYSERR: Unable to SELECT from house_data: %s", mysql_error(conn));
      log("WARNING: Skipping house data loading for vnum %" PRI_IDX, house_vnum);
      return NULL;
    }
  }

  head = NULL;
  current = NULL;

  /* Loop through the rows, each row is a serialized object.
   * For each row take the serialized object and loop through the lines
   * processing each one.
   */
  while ((row = mysql_fetch_row(result)))
  {
    char tag[8];
    int num, j = 0, abilities_left = -1;

    /* Get the data from the row structure. */
    if (row[0] == NULL)
    {
      log("SYSERR: Saved-object row contained no serialized object data; skipping it.");
      continue;
    }
    serialized_obj = strdup(row[0]);
    /* Handle different query types */
    if (loading_house_data == 2 || loading_house_data == 3)
    {
      /* House (2) or player (3) data fallback query without idnum */
      obj_db_idnum = 0;
    }
    else
    {
      /* House data (1) or player data (normal case) with idnum column */
      obj_db_idnum = row[1] != NULL ? parse_int(row[1]) : 0;
    }

    /* Tokenize the serialized object data */
    lines = tokenize(serialized_obj, "\n");
    if (!lines)
    {
      log("SYSERR: tokenize() failed in objsave_parse_objects_db for %s data",
          loading_house_data ? "house" : "player");
      free(serialized_obj);
      continue; /* Skip this object and try the next one */
    }

    locate = 0;
    temp = NULL;

    for (line = lines; line && *line; ++line)
    {
      /* Skip empty lines that might have been created */
      if (!**line)
      {
        continue;
      }

      if (**line == '#')
      {
        abilities_left = -1;
        /* check for false alarm. */
        if (strict_sscanf(*line, "#%d", &nr) == 1)
        {
          /* The aborted 20960 Jotunheim rebase reached saved-object rows even
           * though those prototypes were never installed. Preserve player and
           * house items by falling back to the extant canonical 1960xx VNUM. */
          if (nr >= 2096000 && nr <= 2096299 && real_object(nr) == NOTHING &&
              real_object(nr - 1900000) != NOTHING)
          {
            log("Info: Migrating saved object vnum %d to canonical vnum %d.", nr, nr - 1900000);
            nr -= 1900000;
          }

          /* If we attempt to load an object with a legal VNUM 0-65534, that
           * does not exist, skip it. If the object has a VNUM of NOTHING or
           * NOWHERE, then we assume it doesn't exist on purpose. (Custom Item,
           * Coins, Corpse, etc...) */
          if (real_object(nr) == NOTHING && nr != (int)NOTHING)
          {
            log("SYSERR: Prevented loading of non-existant item #%d.", nr);
            /* CRITICAL FIX: Free any existing temp object before continuing */
            if (temp)
            {
              extract_obj(temp);
              temp = NULL;
            }
            continue;
          }
        }
        else
          continue;

        /* If we already have a temp object, we need to handle it before creating a new one */
        if (temp)
        {
          /* Add the existing object to the list before creating a new one */
          CREATE(tempsave, obj_save_data, 1);
          tempsave->obj = temp;
          tempsave->locate = locate;
          tempsave->db_idnum = obj_db_idnum;

          if (current == NULL)
          {
            head = tempsave;
            current = head;
          }
          else
          {
            current->next = tempsave;
            current = current->next;
          }
          temp = NULL;
        }

        /* we have the number, check it, load obj. */
        if (nr == (int)NOTHING)
        { /* then it is unique */
          temp = create_obj();
          temp->item_number = NOTHING;
        }
        else if (nr < 0)
        {
          /* CRITICAL FIX: Free any existing temp object before continuing */
          if (temp)
          {
            extract_obj(temp);
            temp = NULL;
          }
          continue;
        }
        else
        {
          if (real_object(nr) != NOTHING)
          {
            /* MEMORY LEAK FIX: Before creating a new object, free any orphaned temp object
             * This can happen when parsing malformed save files where properties are missing */
            if (temp)
            {
              log("SYSERR: Orphaned object found before loading vnum %d - extracting", nr);
              extract_obj(temp);
              temp = NULL;
            }

            /* Now create the new object */
            temp = read_object(nr, VIRTUAL);
            if (!temp)
            {
              log("SYSERR: read_object failed for vnum %d in rent file", nr);
              /* No cleanup needed here as read_object returned NULL */
            }
            /* Object successfully created - properties will be parsed in subsequent lines */
          }
          else
          {
            log("Nonexistent object %d found in rent file.", nr);
            /* MEMORY LEAK FIX: Free any existing temp object before continuing
             * When an object doesn't exist, we skip it but must clean up first */
            if (temp)
            {
              extract_obj(temp);
              temp = NULL;
            }
          }
        }

        /* Reset the counter for spellbooks. */
        j = 0;

        /* Skip to next line after creating object - properties follow on subsequent lines */
        continue;
      }

      /* If "temp" is NULL, we are most likely progressing through
       * a non-existant object, so just keep continuing till we find
       * the next object */
      if (temp == NULL)
      {
        continue;
      }

      /* Validate line is not empty before parsing tag */
      if (!**line)
      {
        log("WARNING: Empty line encountered while parsing object data");
        continue;
      }

      tag_argument(*line, tag);
      num = parse_int(*line);
      /* we need an incrementor here */

      switch (*tag)
      {
      case 'A':
        if (!strcmp(tag, "ADes"))
        {
          char error[40];
          snprintf(error, sizeof(error) - 1, "rent(Ades):%s", temp->name);
          /* DO NOT free(*line) - will be freed by free_tokens() */
          ++line;
          temp->action_description = strdup(*line);
        }
        else if (!strcmp(tag, "Aff "))
        {
          t[4] = 0;
          strict_sscanf(*line, "%d %d %d %d %d", &t[0], &t[1], &t[2], &t[3], &t[4]);
          if (t[0] < MAX_OBJ_AFFECT)
          {
            temp->affected[t[0]].location = t[1];
            temp->affected[t[0]].modifier = t[2];
            temp->affected[t[0]].bonus_type = t[3];
            temp->affected[t[0]].specific = t[4];
          }
        }
        else if (!strcmp(tag, "Actv"))
        {
          strict_sscanf(*line, "%d %d %d %d %d", &t[0], &t[1], &t[2], &t[3], &t[4]);
          temp->activate_spell[ACT_SPELL_LEVEL] = t[0];
          temp->activate_spell[ACT_SPELL_SPELLNUM] = t[1];
          temp->activate_spell[ACT_SPELL_CURRENT_USES] = t[2];
          temp->activate_spell[ACT_SPELL_MAX_USES] = t[3];
          temp->activate_spell[ACT_SPELL_COOLDOWN] = t[4];
        }
        else if (!strcmp(tag, "AMrk"))
        {
          if (temp->arcane_mark)
            free(temp->arcane_mark);
          temp->arcane_mark = strdup(*line);
        }
        break;
      case 'C':
        if (!strcmp(tag, "Cost"))
          GET_OBJ_COST(temp) = num;
        break;
      case 'D':
        if (!strcmp(tag, "Desc"))
          temp->description = strdup(*line);
        break;
      case 'E':
        if (!strcmp(tag, "EDes"))
        {
          struct extra_descr_data *new_desc;
          char error[40];
          snprintf(error, sizeof(error) - 1, "rent(Edes): %s", temp->name);
          // if (temp->item_number != NOTHING && // Regular object //
          //     temp->ex_description &&         // with ex_desc == prototype //
          //     (temp->ex_description ==
          //      obj_proto[real_object(temp->item_number)].ex_description))
          temp->ex_description = NULL;
          CREATE(new_desc, struct extra_descr_data, 1);
          /* DO NOT free(*line) - will be freed by free_tokens() */
          ++line;
          new_desc->keyword = strdup(*line);
          /* DO NOT free(*line) - will be freed by free_tokens() */
          ++line;
          new_desc->description = strdup(*line);
          new_desc->next = temp->ex_description;
          temp->ex_description = new_desc;
        }
        break;
      case 'F':
        if (!strcmp(tag, "Flag"))
        {
          sscanf(*line, "%s %s %s %s", f1, f2, f3, f4);
          GET_OBJ_EXTRA(temp)
          [0] = (int)asciiflag_conv(f1);
          GET_OBJ_EXTRA(temp)
          [1] = (int)asciiflag_conv(f2);
          GET_OBJ_EXTRA(temp)
          [2] = (int)asciiflag_conv(f3);
          GET_OBJ_EXTRA(temp)
          [3] = (int)asciiflag_conv(f4);
        }
        break;
      case 'G':
        if (!strcmp(tag, "GSpL") && !objsave_read_gear_spells(temp, *line))
        {
          log("SYSERR: Invalid gear-spell override in saved object %d.", nr);
          extract_obj(temp);
          temp = NULL;
          locate = 0;
          continue;
        }
        break;
      case 'L':
        if (!strcmp(tag, "Loc "))
          locate = num;
        else if (!strcmp(tag, "Levl"))
          GET_OBJ_LEVEL(temp) = num;
        break;
      case 'M':
        if (!strcmp(tag, "Mats"))
          GET_OBJ_MATERIAL(temp) = num;
        break;
      case 'N':
        if (!strcmp(tag, "Name"))
          temp->name = strdup(*line);
        break;
      case 'P':
        if (!strcmp(tag, "Perm"))
        {
          sscanf(*line, "%s %s %s %s", f1, f2, f3, f4);
          GET_OBJ_AFFECT(temp)
          [0] = (int)asciiflag_conv(f1);
          GET_OBJ_AFFECT(temp)
          [1] = (int)asciiflag_conv(f2);
          GET_OBJ_AFFECT(temp)
          [2] = (int)asciiflag_conv(f3);
          GET_OBJ_AFFECT(temp)
          [3] = (int)asciiflag_conv(f4);
        }
        else if (!strcmp(tag, "Prm2"))
        {
          sscanf(*line, "%s %s %s %s", f1, f2, f3, f4);
          GET_OBJ2_PERM(temp)
          [0] = (int)asciiflag_conv(f1);
          GET_OBJ2_PERM(temp)
          [1] = (int)asciiflag_conv(f2);
          GET_OBJ2_PERM(temp)
          [2] = (int)asciiflag_conv(f3);
          GET_OBJ2_PERM(temp)
          [3] = (int)asciiflag_conv(f4);
        }
        if (!strcmp(tag, "Prof"))
          GET_OBJ_PROF(temp) = num;
        break;
      case 'R':
        if (!strcmp(tag, "Rent"))
          GET_OBJ_RENT(temp) = num;
        else if (!strcmp(tag, "RtID"))
          temp->restring_identifier = strdup(*line);
        break;
      case 'S':
        if (!strcmp(tag, "Shrt"))
          temp->short_description = strdup(*line);
        else if (!strcmp(tag, "Size"))
          GET_OBJ_SIZE(temp) = num;
        else if (!strcmp(tag, "Sort"))
          GET_OBJ_SORT(temp) = num;
        else if (!strcmp(tag, "Spbk"))
        {
          strict_sscanf(*line, "%d %d", &t[0], &t[1]);
          if (j < SPELLBOOK_SIZE)
          {
            if (!temp->sbinfo)
            {
              CREATE(temp->sbinfo, struct obj_spellbook_spell, SPELLBOOK_SIZE);
              memset((char *)temp->sbinfo, 0, SPELLBOOK_SIZE * sizeof(struct obj_spellbook_spell));
            }

            temp->sbinfo[j].spellname = (ush_int)t[0];
            temp->sbinfo[j].pages = (ubyte)t[1];
            j++;
          }
        }
        else if (!strcmp(tag, "SpCt"))
        {
          if (!objsave_begin_ability_list(temp, *line, &abilities_left))
            log("SYSERR: Invalid special ability list in object save data.");
        }
        else if (!strcmp(tag, "SpAb"))
        {
          if (!objsave_load_ability(temp, *line, &abilities_left))
            log("SYSERR: Invalid special ability in object save data.");
        }
        break;
      case 'T':
        if (!strcmp(tag, "Type"))
          GET_OBJ_TYPE(temp) = num;
        break;
      case 'W':
        if (!strcmp(tag, "Wear"))
        {
          sscanf(*line, "%s %s %s %s", f1, f2, f3, f4);
          GET_OBJ_WEAR(temp)
          [0] = (int)asciiflag_conv(f1);
          GET_OBJ_WEAR(temp)
          [1] = (int)asciiflag_conv(f2);
          GET_OBJ_WEAR(temp)
          [2] = (int)asciiflag_conv(f3);
          GET_OBJ_WEAR(temp)
          [3] = (int)asciiflag_conv(f4);
        }
        else if (!strcmp(tag, "Wght"))
          GET_OBJ_WEIGHT(temp) = num;
        break;
      case 'V':
        if (!strcmp(tag, "Vals"))
        {
          /* Initialize the values. */
          for (i = 0; i < NUM_OBJ_VAL_POSITIONS; i++)
            t[i] = 0;
          strict_sscanf(*line, "%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d", &t[0], &t[1],
                        &t[2], &t[3], &t[4], &t[5], &t[6], &t[7], &t[8], &t[9], &t[10], &t[11],
                        &t[12], &t[13], &t[14], &t[15]);
          for (i = 0; i < NUM_OBJ_VAL_POSITIONS; i++)
            GET_OBJ_VAL(temp, i) = t[i];
        }
        break;
      default:
        log("Unknown tag in saved obj: %s", tag);
      }

      /* DO NOT free(*line) here - the lines array will be freed by free_tokens() */
    }

    /* So now if temp is not null, we have an object.
     * Create space for it and add it to the list.  */
    if (temp)
    {
      /* no longer allowing untyped gear affection -zusuk */
      for (j = 0; j < MAX_OBJ_AFFECT; j++)
      {
        if (temp->affected[j].modifier)
        {
          if (temp->affected[j].bonus_type == BONUS_TYPE_UNDEFINED)
          {
            temp->affected[j].bonus_type = BONUS_TYPE_ENHANCEMENT;
          }
        }
      }

      CREATE(tempsave, obj_save_data, 1);
      tempsave->obj = temp;
      tempsave->locate = locate;
      tempsave->db_idnum = obj_db_idnum;

      if (current == NULL)
      {
        head = tempsave;
        current = head;
      }
      else
      {
        current->next = tempsave;
        current = current->next;
      }
      temp = NULL;
    }

    /* CRITICAL FIX: Ensure temp is handled before processing next row */
    if (temp)
    {
      log("SYSERR: objsave_parse_objects_db: Unhandled object at end of row parsing - extracting");
      extract_obj(temp);
      temp = NULL;
    }

    free_tokens(lines);   /* Free the tokenized lines */
    free(serialized_obj); /* Done with this! */
  }

  mysql_free_result(result);
  objsave_sync_loaded_objects(head);
  return head;
}

static int Crash_load_objs(struct char_data *ch)
{
  FILE *fl = NULL;
  char filename[MAX_STRING_LENGTH] = {'\0'};
  char line[READ_SIZE];
  char str[MEDIUM_STRING];
  int i, num_of_days, orig_rent_code, num_objs = 0;
  unsigned long cost;
  struct obj_data *cont_row[MAX_BAG_ROWS];
  int rentcode = RENT_UNDEF, timed = 0, netcost = 0, gold = 0, account = 0, nitems = 0;
  obj_save_data *loaded, *current;

  bool using_db = false; /* Needed outside the ifdefined */

#ifdef OBJSAVE_DB
  MYSQL_RES *result;
  MYSQL_ROW row;
  char sql_buf[MAX_STRING_LENGTH];
#endif

  if (!get_filename(filename, sizeof(filename), CRASH_FILE, GET_NAME(ch)))
    return 1;


  for (i = 0; i < MAX_BAG_ROWS; i++)
    cont_row[i] = NULL;

#ifdef OBJSAVE_DB

  COPYOVER_DEBUG("Loading saved object data from db for: %s", GET_NAME(ch));

  snprintf(sql_buf, sizeof(sql_buf), "SELECT obj_save_header from player_data where name = '%s';",
           GET_NAME(ch));

  if (mysql_query(conn, sql_buf))
  {
    log("SYSERR: Unable to get obj_save_header from player_data: %s", mysql_error(conn));
    exit(1);
  }

  if (!(result = mysql_store_result(conn)))
  {
    log("SYSERR: Unable to obj_save_header from player_data: %s", mysql_error(conn));
    exit(1);
  }

  if (mysql_num_rows(result) > 1)
  {
    log("SYSERR: Too many rows returned on SELECT from player_data for: %s", GET_NAME(ch));
  }

  row = mysql_fetch_row(result);

  if (row && row[0] && row[0][0] != '\0')
  {
    if (strict_sscanf(row[0], "%d %d %d %d %d %d", &rentcode, &timed, &netcost, &gold, &account,
                      &nitems) == 6)
    {
      /* This player has saved objects in the database */
      COPYOVER_DEBUG("Object save header found for: %s", GET_NAME(ch));
      using_db = TRUE;
    }
    else
    {
      log("SYSERR: Invalid object save header in database for: %s", GET_NAME(ch));
      rentcode = RENT_UNDEF;
      timed = netcost = gold = account = nitems = 0;
      using_db = FALSE;
    }
  }
  else
  {
    /* This player has NO saved objects in the database */
    log("Info: Object save header not found, using file for: %s", GET_NAME(ch));
    using_db = FALSE;
  }
  mysql_free_result(result);

#endif

  if (!using_db && !(fl = fopen(filename, "r")))
  {
    if (errno != ENOENT)
    { /* if it fails, NOT because of no file */
      log("SYSERR: READING OBJECT FILE %s (5): %s", filename, strerror(errno));
      send_to_char(ch, "\r\n********************* NOTICE *********************\r\n"
                       "There was a problem loading your objects from disk.\r\n"
                       "Contact a God for assistance.\r\n");
    }
    mudlog(NRM, MAX(LVL_IMMORT, GET_INVIS_LEV(ch)), TRUE, "%s entering game with no equipment.",
           GET_NAME(ch));
    return 1;
  }

  if (!using_db)
  {
    if (!get_line(fl, line))
    {
      mudlog(NRM, MAX(LVL_IMMORT, GET_INVIS_LEV(ch)), TRUE,
             "Failed to read player's rent code: %s.", GET_NAME(ch));
      fclose(fl);
      return 1;
    }
    else if (strict_sscanf(line, "%d %d %d %d %d %d", &rentcode, &timed, &netcost, &gold, &account,
                           &nitems) != 6)
    {
      mudlog(NRM, MAX(LVL_IMMORT, GET_INVIS_LEV(ch)), TRUE, "Invalid rent header for player: %s.",
             GET_NAME(ch));
      rentcode = RENT_UNDEF;
      timed = netcost = gold = account = nitems = 0;
    }
  }

  if (rentcode == RENT_RENTED || rentcode == RENT_TIMEDOUT)
  {
    snprintf(str, sizeof(str), "%d", SECS_PER_REAL_DAY);
    num_of_days = (int)((double)(time(0) - timed) / (double)parse_int(str));
    cost = (unsigned int)(netcost * num_of_days);
    if (cost > (unsigned int)GET_GOLD(ch) + (unsigned int)GET_BANK_GOLD(ch))
    {
      if (fl)
        fclose(fl);
      mudlog(BRF, MAX(LVL_IMMORT, GET_INVIS_LEV(ch)), TRUE,
             "%s entering game, rented equipment lost (no $).", GET_NAME(ch));
      Crash_crashsave(ch);
      return 2;
    }
    else
    {
      award_bank_gold(ch, -(int)long_max((long)cost - GET_GOLD(ch), 0L));
      award_gold(ch, -(int)cost);
      save_char(ch, 0);
    }
  }

  switch (orig_rent_code = rentcode)
  {
  case RENT_RENTED:
    mudlog(NRM, MAX(LVL_IMMORT, GET_INVIS_LEV(ch)), TRUE, "%s un-renting and entering game.",
           GET_NAME(ch));
    break;
  case RENT_CRASH:

    mudlog(NRM, MAX(LVL_IMMORT, GET_INVIS_LEV(ch)), TRUE,
           "%s retrieving crash-saved items and entering game.", GET_NAME(ch));
    break;
  case RENT_CRYO:
    mudlog(NRM, MAX(LVL_IMMORT, GET_INVIS_LEV(ch)), TRUE, "%s un-cryo'ing and entering game.",
           GET_NAME(ch));
    break;
  case RENT_FORCED:
  case RENT_TIMEDOUT:
    mudlog(NRM, MAX(LVL_IMMORT, GET_INVIS_LEV(ch)), TRUE,
           "%s retrieving force-saved items and entering game.", GET_NAME(ch));
    break;
  default:
    mudlog(NRM, MAX(LVL_IMMORT, GET_INVIS_LEV(ch)), TRUE,
           "WARNING: %s entering game with undefined rent code %d.", GET_NAME(ch), rentcode);
    break;
  }
  /* Load from the db if the header information is found in the player_data table. */
  if (using_db)
  {
    loaded = objsave_parse_objects_db(GET_NAME(ch), NOWHERE);

    if (loaded == NULL)
    {
      /* no equipment stored in the database. */
      mudlog(NRM, MAX(LVL_IMMORT, GET_INVIS_LEV(ch)), TRUE,
             "%s entering game with no equipment (db).", GET_NAME(ch));
      return 1;
    }
  }
  else
    loaded = objsave_parse_objects(fl);

  num_objs += crash_restore_records(ch, loaded, cont_row, true);

  /* now it's safe to free the obj_save_data list - all members of it
   * have been put in the correct lists by handle_obj() */
  while (loaded != NULL)
  {
    current = loaded;
    loaded = loaded->next;
    free(current);
  }

  /* Little hoarding check. -gg 3/1/98 */
  mudlog(NRM, MAX(LVL_STAFF, GET_INVIS_LEV(ch)), TRUE, "%s (level %d) has %d %s (max %d).",
         GET_NAME(ch), GET_LEVEL(ch), num_objs, num_objs > 1 ? "objects" : "object",
         CONFIG_MAX_OBJ_SAVE);

  if (!using_db)
    fclose(fl);

  if ((orig_rent_code == RENT_RENTED) || (orig_rent_code == RENT_CRYO))
    return 0;
  else
    return 1;
}

/* Retry gear that auto_equip() held back because the arm count closed its
 * position, perhaps until a provider later in the record set.  Contents travel
 * with the object.  Gear whose provider never arrived stays in inventory with
 * its saved slot cleared. */
static void limb_restore_deferred(struct char_data *ch)
{
  struct obj_data *obj, *next_obj;
  int slot, sort;

  for (obj = ch->carrying; obj != NULL; obj = next_obj)
  {
    next_obj = obj->next_content;
    if (obj->limb_restore_slot <= 0)
      continue;
    slot = obj->limb_restore_slot - 1;
    sort = GET_OBJ_SORT(obj); /* obj_from_char() clears the saved bag sort */
    obj->limb_restore_slot = 0;
    if (character_can_use_wear_slot(ch, slot) && GET_EQ(ch, slot) == NULL &&
        !second_pair_rejects_object(obj, slot))
    {
      obj_from_char(obj);
      equip_char(ch, obj, slot); /* refusal puts it back into inventory */
      if (GET_EQ(ch, slot) == obj)
        continue;
    }
    /* staying in inventory: the ordinary bag sort it was saved with
     * (obj_to_bag() drops the object silently without bag storage) */
    if (ch->bags != NULL && sort > 0 && GET_OBJ_TYPE(obj) != ITEM_CONTAINER &&
        GET_OBJ_TYPE(obj) != ITEM_AMMO_POUCH)
    {
      obj_from_char(obj);
      GET_OBJ_SORT(obj) = sort;
      obj_to_bag(ch, obj, sort);
    }
  }
}

/* Restore a parsed record set onto a character: providers and dependents in
 * any order, positions and the hand budget checked once at the end.  Returns
 * the object count. */
static int crash_restore_records(struct char_data *ch, obj_save_data *loaded,
                                 struct obj_data **cont_row, bool load_sheaths)
{
  obj_save_data *current;
  int num_objs = 0;

  limb_defer_begin(ch);
  for (current = loaded; current != NULL; current = current->next)
  {
    num_objs += handle_obj(current->obj, ch, current->locate, cont_row);
    if (load_sheaths && CAN_WEAR(current->obj, ITEM_WEAR_SHEATH))
    {
      load_sheath_contents(ch, current->obj, current->db_idnum);
    }
  }
  limb_restore_deferred(ch);
  /* missing providers can leave an over-budget loadout entirely in ordinary
   * positions: validate it now that every provider had its chance */
  limb_restore_validate(ch);
  limb_defer_end(ch);

  return num_objs;
}

static int handle_obj(struct obj_data *temp, struct char_data *ch, int locate,
                      struct obj_data **cont_row)
{
  int j;
  struct obj_data *obj1;

  if (!temp) /* this should never happen, but.... */
    return FALSE;

  auto_equip(ch, temp, locate);

  /* auto_equip may put an incompatible item in inventory instead. Its contents
   * must then follow the inventory path rather than unequipping an empty slot. */
  if (locate > 0 && (locate > NUM_WEARS || GET_EQ(ch, locate - 1) != temp))
    locate = LOC_INVENTORY;

  /* What to do with a new loaded item:
   * If there's a list with <locate> less than 1 below this: (equipped items
   * are assumed to have <locate>==0 here) then its container has disappeared
   * from the file   *gasp* -> put all the list back to ch's inventory if
   * there's a list of contents with <locate> 1 below this: check if it's a
   * container - if so: get it from ch, fill it, and give it back to ch (this
   * way the container has its correct weight before modifying ch) - if not:
   * the container is missing -> put all the list to ch's inventory. For items
   * with negative <locate>: If there's already a list of contents with the
   * same <locate> put obj to it if not, start a new list. Since <locate> for
   * contents is < 0 the list indices are switched to non-negative. */
  if (locate > 0)
  { /* item equipped */

    for (j = MAX_BAG_ROWS - 1; j > 0; j--)
      if (cont_row[j])
      { /* no container -> back to ch's inventory */
        for (; cont_row[j]; cont_row[j] = obj1)
        {
          obj1 = cont_row[j]->next_content;
          obj_to_char(cont_row[j], ch);
        }
        cont_row[j] = NULL;
      }
    if (cont_row[0])
    { /* content list existing */
      if (GET_OBJ_TYPE(temp) == ITEM_CONTAINER || GET_OBJ_TYPE(temp) == ITEM_AMMO_POUCH)
      {
        /* rem item ; fill ; equip again */
        temp = unequip_char(ch, locate - 1);
        temp->contains = NULL; /* should be empty - but who knows */
        for (; cont_row[0]; cont_row[0] = obj1)
        {
          obj1 = cont_row[0]->next_content;
          obj_to_obj(cont_row[0], temp);
        }
        equip_char(ch, temp, locate - 1);
      }
      else
      { /* object isn't container -> empty content list */
        for (; cont_row[0]; cont_row[0] = obj1)
        {
          obj1 = cont_row[0]->next_content;
          obj_to_char(cont_row[0], ch);
        }
        cont_row[0] = NULL;
      }
    }
  }
  else
  { /* locate <= 0 */
    for (j = MAX_BAG_ROWS - 1; j > -locate; j--)
      if (cont_row[j])
      { /* no container -> back to ch's inventory */
        for (; cont_row[j]; cont_row[j] = obj1)
        {
          obj1 = cont_row[j]->next_content;
          obj_to_char(cont_row[j], ch);
        }
        cont_row[j] = NULL;
      }

    if (j == -locate && cont_row[j])
    { /* content list existing */
      if (GET_OBJ_TYPE(temp) == ITEM_CONTAINER || GET_OBJ_TYPE(temp) == ITEM_AMMO_POUCH)
      {
        /* take item ; fill ; give to char again */
        obj_from_char(temp);
        temp->contains = NULL;
        for (; cont_row[j]; cont_row[j] = obj1)
        {
          obj1 = cont_row[j]->next_content;
          obj_to_obj(cont_row[j], temp);
        }
        obj_to_char(temp, ch); /* add to inv first ... */
      }
      else
      { /* object isn't container -> empty content list */
        for (; cont_row[j]; cont_row[j] = obj1)
        {
          obj1 = cont_row[j]->next_content;
          obj_to_char(cont_row[j], ch);
        }
        cont_row[j] = NULL;
      }
    }

    if (locate < 0 && locate >= -MAX_BAG_ROWS)
    {
      /* let obj be part of content list
         but put it at the list's end thus having the items
         in the same order as before renting */
      obj_from_char(temp);
      if ((obj1 = cont_row[-locate - 1]))
      {
        while (obj1->next_content)
          obj1 = obj1->next_content;
        obj1->next_content = temp;
      }
      else
        cont_row[-locate - 1] = temp;
    }
  } /* locate less than zero */

  return TRUE;
}

#ifdef LUMINARI_CUTEST
int test_objsave_save_obj_record(struct obj_data *obj, struct char_data *ch, FILE *fp, int locate)
{
  return objsave_save_obj_record_internal(obj, ch, NOWHERE, fp, locate, FALSE);
}

int test_restore_loaded_objects(struct char_data *ch, obj_save_data *loaded)
{
  struct obj_data *cont_row[MAX_BAG_ROWS] = {NULL};
  obj_save_data *current;
  int count;

  count = crash_restore_records(ch, loaded, cont_row, false);

  while (loaded)
  {
    current = loaded;
    loaded = loaded->next;
    free(current);
  }

  return count;
}
#endif


int objsave_save_obj_record_db_pet(struct obj_data *obj,
                                   struct char_data *ch __attribute__((unused)),
                                   struct char_data *owner, long int pet_idnum, int locate)
{
  static char ins_buf[PET_OBJECT_BUFFER_SIZE]; /* Static to avoid stack allocation. */
  static char line_buf[PET_OBJECT_BUFFER_SIZE];
  static char buf1[PET_OBJECT_BUFFER_SIZE];

  char gear_spell_record[GEAR_SPELL_RECORD_SIZE];
  int counter2, i = 0;
  struct extra_descr_data *ex_desc;
  char *escaped_owner = NULL;
  char *escaped_payload = NULL;
  char *insert_query = NULL;
  struct obj_data *temp = NULL;
  struct obj_special_ability *specab = NULL;
  size_t query_size;
  int result = 0;
  int written;
  const char *failure = NULL;

  /* load up the object */
  if (GET_OBJ_VNUM(obj) != NOTHING)
    temp = read_object(GET_OBJ_VNUM(obj), VIRTUAL);
  else
  {
    temp = create_obj();
    temp->item_number = NOWHERE;
  }
  if (!temp)
  {
    log_pet_object_failure("read object prototype", owner, pet_idnum, GET_OBJ_VNUM(obj), 0,
                           "object prototype unavailable");
    return 0;
  }

  /* copy the action-description to buf1 */
  if (obj->action_description)
  {
    strlcpy(buf1, obj->action_description, sizeof(buf1));
    strip_cr(buf1);
  }
  else
    *buf1 = 0;

  objsave_format_gear_spells(obj, gear_spell_record);
  snprintf(ins_buf, sizeof(ins_buf), "#%d\n%s", (int)GET_OBJ_VNUM(obj), gear_spell_record);


  if (locate)
  {
    snprintf(line_buf, sizeof(line_buf), "Loc : %d\n", locate);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }

  /**** start checks for modifications to default object! ***/
  /* is object modified from default values? */
  snprintf(line_buf, sizeof(line_buf), "Vals: %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n",
           GET_OBJ_VAL(obj, 0), GET_OBJ_VAL(obj, 1), GET_OBJ_VAL(obj, 2), GET_OBJ_VAL(obj, 3),
           GET_OBJ_VAL(obj, 4), GET_OBJ_VAL(obj, 5), GET_OBJ_VAL(obj, 6), GET_OBJ_VAL(obj, 7),
           GET_OBJ_VAL(obj, 8), GET_OBJ_VAL(obj, 9), GET_OBJ_VAL(obj, 10), GET_OBJ_VAL(obj, 11),
           GET_OBJ_VAL(obj, 12), GET_OBJ_VAL(obj, 13), GET_OBJ_VAL(obj, 14), GET_OBJ_VAL(obj, 15));
  strlcat(ins_buf, line_buf, sizeof(ins_buf));

  snprintf(line_buf, sizeof(line_buf), "Flag: %d %d %d %d\n", GET_OBJ_EXTRA(obj)[0],
           GET_OBJ_EXTRA(obj)[1], GET_OBJ_EXTRA(obj)[2], GET_OBJ_EXTRA(obj)[3]);
  strlcat(ins_buf, line_buf, sizeof(ins_buf));

#define TEST_OBJS(obj1, obj2, field)                                                               \
  ((!obj1->field || !obj2->field || strcmp(obj1->field, obj2->field) != 0))
#define TEST_OBJN(field) (obj->obj_flags.field != temp->obj_flags.field)

  if (TEST_OBJS(obj, temp, name))
  {
    snprintf(line_buf, sizeof(line_buf), "Name: %s\n", obj->name ? obj->name : "Undefined");
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJS(obj, temp, short_description))
  {
    snprintf(line_buf, sizeof(line_buf), "Shrt: %s\n",
             obj->short_description ? obj->short_description : "Undefined");
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }

  /* These two could be a pain on the read... we'll see... */
  if (TEST_OBJS(obj, temp, description))
  {
    snprintf(line_buf, sizeof(line_buf), "Desc: %s\n",
             obj->description ? obj->description : "Undefined");
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  /* Only even try to process this if an action desc exists */
  if (obj->action_description || temp->action_description)
    if (TEST_OBJS(obj, temp, action_description))
    {
      strlcat(ins_buf, "ADes:\n", sizeof(ins_buf));
      strlcat(ins_buf, buf1, sizeof(ins_buf));
      strlcat(ins_buf, "~\n", sizeof(ins_buf));
    }
  if (TEST_OBJN(type_flag))
  {
    snprintf(line_buf, sizeof(line_buf), "Type: %d\n", GET_OBJ_TYPE(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(prof_flag))
  {
    snprintf(line_buf, sizeof(line_buf), "Prof: %d\n", GET_OBJ_PROF(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(material))
  {
    snprintf(line_buf, sizeof(line_buf), "Mats: %d\n", GET_OBJ_MATERIAL(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(size))
  {
    snprintf(line_buf, sizeof(line_buf), "Size: %d\n", GET_OBJ_SIZE(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(weight))
  {
    snprintf(line_buf, sizeof(line_buf), "Wght: %d\n", GET_OBJ_WEIGHT(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(level))
  {
    snprintf(line_buf, sizeof(line_buf), "Levl: %d\n", GET_OBJ_LEVEL(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(cost))
  {
    snprintf(line_buf, sizeof(line_buf), "Cost: %d\n", GET_OBJ_COST(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(cost_per_day))
  {
    snprintf(line_buf, sizeof(line_buf), "Rent: %d\n", GET_OBJ_RENT(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(bound_id))
  {
    snprintf(line_buf, sizeof(line_buf), "Bind: %d\n", GET_OBJ_BOUND_ID(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(bitvector))
  {
    snprintf(line_buf, sizeof(line_buf), "Perm: %d %d %d %d\n", GET_OBJ_AFFECT(obj)[0],
             GET_OBJ_AFFECT(obj)[1], GET_OBJ_AFFECT(obj)[2], GET_OBJ_AFFECT(obj)[3]);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(bitvector2))
  {
    snprintf(line_buf, sizeof(line_buf), "Prm2: %d %d %d %d\n", GET_OBJ2_PERM(obj)[0],
             GET_OBJ2_PERM(obj)[1], GET_OBJ2_PERM(obj)[2], GET_OBJ2_PERM(obj)[3]);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(wear_flags))
  {
    snprintf(line_buf, sizeof(line_buf), "Wear: %d %d %d %d\n", GET_OBJ_WEAR(obj)[0],
             GET_OBJ_WEAR(obj)[1], GET_OBJ_WEAR(obj)[2], GET_OBJ_WEAR(obj)[3]);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(i_sort))
  {
    snprintf(line_buf, sizeof(line_buf), "Sort: %d\n", GET_OBJ_SORT(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }

  /* Do we have modified affects? */
  for (counter2 = 0; counter2 < MAX_OBJ_AFFECT; counter2++)
  {
    bool diff = obj->affected[counter2].modifier != temp->affected[counter2].modifier ||
                obj->affected[counter2].location != temp->affected[counter2].location ||
                obj->affected[counter2].bonus_type != temp->affected[counter2].bonus_type ||
                obj->affected[counter2].specific != temp->affected[counter2].specific ||
                obj->affected[counter2].specific != 0; /* force-save specific if set */

    if (diff)
    {
      snprintf(line_buf, sizeof(line_buf), "Aff : %d %d %d %d %d\n", counter2,
               obj->affected[counter2].location, obj->affected[counter2].modifier,
               obj->affected[counter2].bonus_type, obj->affected[counter2].specific);
      strlcat(ins_buf, line_buf, sizeof(ins_buf));
    }
  }

  /* Do we have modified extra descriptions? */
  if (obj->ex_description || temp->ex_description)
  {
    /* To be reimplemented.  Need to handle this case in loading as
       well */
    if ((obj->ex_description && temp->ex_description &&
         obj->ex_description != temp->ex_description) ||
        !obj->ex_description || !temp->ex_description)
    {
      for (ex_desc = obj->ex_description; ex_desc; ex_desc = ex_desc->next)
      {
        /*. Sanity check to prevent nasty protection faults . */
        if (!*ex_desc->keyword || !*ex_desc->description)
        {
          continue;
        }
        strlcpy(buf1, ex_desc->description, sizeof(buf1));
        strip_cr(buf1);
        objsave_append_extra_description(ins_buf, obj, ex_desc->keyword, buf1);
      }
    }
  }

  /* got modified spells in spellbook? */
  if (obj->sbinfo)
  { /*. Yep, save them too . */
    for (i = 0; i < SPELLBOOK_SIZE; i++)
    {
      snprintf(line_buf, sizeof(line_buf), "Spbk: %d %d\n", obj->sbinfo[i].spellname,
               obj->sbinfo[i].pages);
      strlcat(ins_buf, line_buf, sizeof(ins_buf));
    }
  }

  snprintf(line_buf, sizeof(line_buf), "SpCt: %d\n", objsave_ability_count(obj));
  strlcat(ins_buf, line_buf, sizeof(ins_buf));
  for (specab = obj->special_abilities; specab != NULL; specab = specab->next)
  {
    snprintf(line_buf, sizeof(line_buf), "SpAb: %d %d %d %d %d %d %d %s\n", specab->ability,
             specab->level, specab->activation_method, specab->value[0], specab->value[1],
             specab->value[2], specab->value[3],
             (specab->command_word && *specab->command_word) ? specab->command_word : "");
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }

  if (obj->activate_spell[ACT_SPELL_SPELLNUM] > 0)
  {
    snprintf(line_buf, sizeof(line_buf), "Actv: %d %d %d %d %d\n",
             obj->activate_spell[ACT_SPELL_LEVEL], obj->activate_spell[ACT_SPELL_SPELLNUM],
             obj->activate_spell[ACT_SPELL_CURRENT_USES], obj->activate_spell[ACT_SPELL_MAX_USES],
             obj->activate_spell[ACT_SPELL_COOLDOWN]);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }

  /*** end checks for object modifications ****/

  /* Any truncating append fills the payload buffer.  Treat it as a failed
   * serialization so the owner transaction rolls back instead of storing a
   * partial object record. */
  if (strlen(ins_buf) >= sizeof(ins_buf) - 1)
  {
    failure = "serialized object exceeded its payload buffer";
    goto cleanup;
  }

  escaped_owner = mysql_escape_string_alloc(conn, GET_NAME(owner));
  escaped_payload = mysql_escape_string_alloc(conn, ins_buf);
  if (!escaped_owner || !escaped_payload)
  {
    failure = "memory allocation while escaping the object payload";
    goto cleanup;
  }

  query_size = strlen(escaped_owner) + strlen(escaped_payload) + 160;
  insert_query = malloc(query_size);
  if (!insert_query)
  {
    failure = "object INSERT allocation failed";
    goto cleanup;
  }
  written = snprintf(insert_query, query_size,
                     "INSERT INTO pet_save_objs (pet_idnum, owner_name, serialized_obj) "
                     "VALUES (%ld, '%s', '%s')",
                     pet_idnum, escaped_owner, escaped_payload);
  if (written < 0 || (size_t)written >= query_size)
  {
    failure = "object INSERT exceeded its allocated buffer";
    goto cleanup;
  }
  if (mysql_query(conn, insert_query))
  {
    failure = mysql_error(conn);
    goto cleanup;
  }

  result = 1;

cleanup:
  if (!result)
    log_pet_object_failure("insert pet object", owner, pet_idnum, GET_OBJ_VNUM(obj),
                           conn ? mysql_errno(conn) : 0, failure);
  free(insert_query);
  free(escaped_payload);
  free(escaped_owner);
  extract_obj(temp);
  return result;
}
#undef TEST_OBJS
#undef TEST_OBJN

static void pet_object_discard_records(obj_save_data *records)
{
  obj_save_data *next;

  while (records != NULL)
  {
    next = records->next;
    extract_obj(records->obj);
    free(records);
    records = next;
  }
}

/* The native format writes contents before their parent, with negative depth. */
static bool pet_object_graph_valid(struct char_data *ch, const obj_save_data *records)
{
  bool pending[MAX_BAG_ROWS + 1] = {false};
  bool occupied[NUM_WEARS] = {false};
  int depth, level, slot;

  for (; records != NULL; records = records->next)
  {
    if (records->obj == NULL || records->locate < -MAX_BAG_ROWS || records->locate > NUM_WEARS)
      return false;
    depth = records->locate < 0 ? -records->locate : 0;
    for (level = depth + 1; level <= MAX_BAG_ROWS; level++)
      if (pending[level])
      {
        if (level != depth + 1 || (GET_OBJ_TYPE(records->obj) != ITEM_CONTAINER &&
                                   GET_OBJ_TYPE(records->obj) != ITEM_AMMO_POUCH))
          return false;
        pending[level] = false;
      }
    if (depth > 0)
      pending[depth] = true;
    if (records->locate > 0)
    {
      slot = records->locate - 1;
      if (occupied[slot] || GET_EQ(ch, slot) != NULL)
        return false;
      occupied[slot] = true;
    }
  }
  for (level = 1; level <= MAX_BAG_ROWS; level++)
    if (pending[level])
      return false;
  return true;
}

#ifdef LUMINARI_CUTEST
bool pet_object_graph_valid_for_test(struct char_data *ch, const obj_save_data *records)
{
  return pet_object_graph_valid(ch, records);
}
#endif

enum pet_object_load_status pet_load_objs(struct char_data *ch, struct char_data *owner,
                                          long int pet_idnum)
{
  obj_save_data *loaded, *current;
  int num_objs = 0, i = 0;
  struct obj_data *cont_row[MAX_BAG_ROWS];
  enum pet_object_load_status status;

  if (ch == NULL || owner == NULL || GET_NAME(owner) == NULL || pet_idnum <= 0)
    return PET_OBJECT_LOAD_FAILED;

  for (i = 0; i < MAX_BAG_ROWS; i++)
    cont_row[i] = NULL;

  loaded = objsave_parse_objects_db_pet(owner, pet_idnum, &status);

  if (loaded == NULL)
  {
    return status;
  }

  if (!pet_object_graph_valid(ch, loaded))
  {
    pet_object_discard_records(loaded);
    return PET_OBJECT_LOAD_FAILED;
  }

  num_objs += crash_restore_records(ch, loaded, cont_row, false);
  (void)num_objs;
  /* now it's safe to free the obj_save_data list - all members of it
   * have been put in the correct lists by handle_obj() */
  while (loaded != NULL)
  {
    current = loaded;
    loaded = loaded->next;
    free(current);
  }
  return status;
}


static bool pet_object_flags(const char *text, int *flags)
{
  char token[128], *end;
  size_t length, index;
  unsigned long long value;
  long long signed_value;
  int group, bit;

  for (group = 0; group < 4; group++)
  {
    while (isspace((unsigned char)*text))
      text++;
    length = strcspn(text, " \t\r\n");
    if (length == 0 || length >= sizeof(token))
      return false;
    memcpy(token, text, length);
    token[length] = '\0';
    text += length;
    errno = 0;
    if (token[0] == '-')
    {
      signed_value = strtoll(token, &end, 10);
      if (*end != '\0' || errno == ERANGE || signed_value < INT_MIN || signed_value > INT_MAX)
        return false;
      flags[group] = (int)signed_value;
    }
    else if (isdigit((unsigned char)token[0]) || token[0] == '+')
    {
      value = strtoull(token, &end, 10);
      if (end == token || *end != '\0' || errno == ERANGE || value > UINT_MAX)
        return false;
      flags[group] = (int)(unsigned int)value;
    }
    else
    {
      value = 0;
      for (index = 0; index < length; index++)
      {
        if (token[index] >= 'a' && token[index] <= 'z')
          bit = token[index] - 'a';
        else if (token[index] >= 'A' && token[index] <= 'F')
          bit = 26 + token[index] - 'A';
        else
          return false;
        value |= 1ULL << bit;
      }
      flags[group] = (int)(unsigned int)value;
    }
  }
  while (isspace((unsigned char)*text))
    text++;
  return *text == '\0';
}

/* Borrow slices of the row buffer, retaining empty lines inside descriptions. */
static char **pet_object_split_lines(char *text)
{
  char **lines, *cursor;
  size_t count = 2, index = 0;

  for (cursor = text; *cursor; cursor++)
    if (*cursor == '\n')
      count++;
  lines = (char **)calloc(count, sizeof(*lines));
  if (lines == NULL)
    return NULL;
  lines[index++] = text;
  for (cursor = text; *cursor; cursor++)
    if (*cursor == '\n')
    {
      *cursor = '\0';
      lines[index++] = cursor + 1;
    }
  return lines;
}

static char *pet_object_read_text(char ***position)
{
  char **line, **start;
  char *terminator, *text, *output;
  size_t length = 0, part;

  start = *position + 1;
  for (line = start; *line != NULL; line++)
  {
    terminator = strchr(*line, '~');
    if (terminator != NULL)
    {
      if (terminator[1] != '\0' && !(terminator[1] == '\r' && terminator[2] == '\0'))
        return NULL;
      length += (size_t)(terminator - *line);
      text = malloc(length + 1);
      if (text == NULL)
        return NULL;
      output = text;
      while (start != line)
      {
        part = strlen(*start);
        memcpy(output, *start++, part);
        output += part;
        *output++ = '\n';
      }
      part = (size_t)(terminator - *line);
      memcpy(output, *line, part);
      output[part] = '\0';
      *position = line;
      return text;
    }
    length += strlen(*line) + 1;
  }
  return NULL;
}

static bool pet_object_set_text(char **destination, const char *prototype, char *replacement)
{
  if (replacement == NULL)
    return false;
  if (*destination != prototype)
    free(*destination);
  *destination = replacement;
  return true;
}

/* Pet object failures are reported with the identity needed to find the row --
 * owner ID, pet row ID, object vnum -- and never with the serialized payload or
 * the SQL statement that carried it. */
static void log_pet_object_failure(const char *operation, struct char_data *owner,
                                   long int pet_idnum, int obj_vnum_id, unsigned int error_code,
                                   const char *detail)
{
  char safe_detail[161];
  size_t index;

  detail = detail && *detail ? detail : "no database error detail";
  snprintf(safe_detail, sizeof(safe_detail), "%s", detail);
  for (index = 0; safe_detail[index] != '\0'; index++)
    if (safe_detail[index] == '\r' || safe_detail[index] == '\n')
      safe_detail[index] = ' ';

  log("SYSERR: pet objects: operation=%.40s owner_id=%ld pet_data_id=%ld obj_vnum=%d "
      "mysql_errno=%u detail=\"%.160s\"",
      operation ? operation : "unknown", owner && !IS_NPC(owner) ? (long)GET_IDNUM(owner) : 0L,
      pet_idnum, obj_vnum_id, error_code, safe_detail);
}

static obj_save_data *objsave_parse_objects_db_pet(struct char_data *owner, long int pet_idnum,
                                                   enum pet_object_load_status *status)
{
  obj_save_data *head, *current, *tempsave;
  int t[NUM_OBJ_VAL_POSITIONS], i, nr;
  struct obj_data *temp = NULL, *prototype = NULL;
  /* MySql Data Structures */
  MYSQL_RES *result;
  MYSQL_ROW row;
  char buf[1024];
  char *serialized_obj = NULL;
  bool parse_failed = false;
  int written;
  int locate;
  int obj_db_idnum = 0;
  unsigned long *lengths;

  char **lines = NULL; /* Storage for tokenized serialization */
  char **line;         /* Token iterator */

  *status = PET_OBJECT_LOAD_FAILED;
  if (conn == NULL)
    return NULL;
  /* Saved objects are addressed by the pet row that owns them.  The owner name
   * on those rows is a mutable display value and is deliberately not part of
   * the lookup, so a renamed owner still recovers a pet's inventory. */
  written = snprintf(buf, sizeof(buf),
                     "SELECT   serialized_obj "
                     "FROM     pet_save_objs "
                     "WHERE    pet_idnum = %ld "
                     "ORDER BY idnum ASC;",
                     pet_idnum);
  if (written < 0 || (size_t)written >= sizeof(buf))
    return NULL;

  if (mysql_query(conn, buf))
  {
    log_pet_object_failure("select pet objects", owner, pet_idnum, NOTHING, mysql_errno(conn),
                           mysql_error(conn));
    return NULL;
  }

  if (!(result = mysql_store_result(conn)))
  {
    log_pet_object_failure("read pet objects", owner, pet_idnum, NOTHING, mysql_errno(conn),
                           mysql_error(conn));
    return NULL;
  }

  head = NULL;
  current = NULL;

  /* Loop through the rows, each row is a serialized object.
   * For each row take the serialized object and loop through the lines
   * processing each one.
   */
  while ((row = mysql_fetch_row(result)))
  {
    char tag[8];
    int num, j = 0, abilities_left = -1;

    obj_save_data *row_start = current;

    /* Match the native writer's maximum payload, rejecting embedded NULs. */
    lengths = mysql_fetch_lengths(result);
    if (lengths == NULL || lengths[0] >= PET_OBJECT_BUFFER_SIZE ||
        (row[0] != NULL && strlen(row[0]) != lengths[0]))
      goto malformed;

    /* Get the data from the row structure. */
    if (row[0] == NULL || *row[0] == '\0' || (serialized_obj = strdup(row[0])) == NULL)
    {
      parse_failed = true;
      break;
    }

    lines = pet_object_split_lines(serialized_obj);
    if (!lines)
    {
      log("SYSERR: Unable to split saved pet object fields");
      parse_failed = true;
      break;
    }

    locate = 0;
    temp = NULL;

    for (line = lines; line && *line; ++line)
    {
      if (**line == '\0')
        continue;
      if (**line == '#')
      {
        if (temp != NULL && abilities_left > 0)
          goto malformed;
        abilities_left = -1;
        /* check for false alarm. */
        if (objsave_read_integers(*line + 1, &nr, 1, 1))
        {
          /* If we attempt to load an object with a legal VNUM 0-65534, that
           * does not exist, skip it. If the object has a VNUM of NOTHING or
           * NOWHERE, then we assume it doesn't exist on purpose. (Custom Item,
           * Coins, Corpse, etc...) */
          if (nr != (int)NOTHING &&
              (nr < 0 || obj_index == NULL || top_of_objt == (obj_rnum)NOTHING ||
               real_object(nr) == NOTHING))
          {
            parse_failed = true;
            log("SYSERR: Prevented loading of non-existant item #%d.", nr);
            /* CRITICAL FIX: Free any existing temp object before continuing */
            if (temp)
            {
              extract_obj(temp);
              temp = NULL;
            }
            continue;
          }
        }
        else
        {
          parse_failed = true;
          continue;
        }

        /* If we already have a temp object, we need to handle it before creating a new one */
        if (temp)
        {
          /* Add the existing object to the list before creating a new one */
          CREATE(tempsave, obj_save_data, 1);
          tempsave->obj = temp;
          tempsave->locate = locate;
          tempsave->db_idnum = obj_db_idnum;

          if (current == NULL)
          {
            head = tempsave;
            current = head;
          }
          else
          {
            current->next = tempsave;
            current = current->next;
          }
          temp = NULL;
        }

        /* we have the number, check it, load obj. */
        if (nr == (int)NOTHING)
        { /* then it is unique */
          temp = create_obj();
          temp->item_number = NOTHING;
        }
        else if (nr < 0)
        {
          parse_failed = true;
          /* CRITICAL FIX: Free any existing temp object before continuing */
          if (temp)
          {
            extract_obj(temp);
            temp = NULL;
          }
          continue;
        }
        else
        {
          if (real_object(nr) != NOTHING)
          {
            /* MEMORY LEAK FIX: Before creating a new object, free any orphaned temp object
             * This can happen when parsing malformed save files where properties are missing */
            if (temp)
            {
              log("SYSERR: Orphaned object found before loading vnum %d - extracting", nr);
              extract_obj(temp);
              temp = NULL;
            }

            /* Now create the new object */
            temp = read_object(nr, VIRTUAL);
            if (!temp)
            {
              parse_failed = true;
              log("SYSERR: read_object failed for vnum %d in rent file", nr);
              /* No cleanup needed here as read_object returned NULL */
            }
            /* Object successfully created - properties will be parsed in subsequent lines */
          }
          else
          {
            parse_failed = true;
            log("Nonexistent object %d found in rent file.", nr);
            /* MEMORY LEAK FIX: Free any existing temp object before continuing
             * When an object doesn't exist, we skip it but must clean up first */
            if (temp)
            {
              extract_obj(temp);
              temp = NULL;
            }
          }
        }

        prototype =
            temp != NULL && GET_OBJ_RNUM(temp) != NOTHING ? &obj_proto[GET_OBJ_RNUM(temp)] : NULL;

        /* Each object starts in inventory unless its own fields specify otherwise. */
        locate = LOC_INVENTORY;
        j = 0;

        /* Skip to next line after creating object - properties follow on subsequent lines */
        continue;
      }

      /* If "temp" is NULL, we are most likely progressing through
       * a non-existant object, so just keep continuing till we find
       * the next object */
      if (temp == NULL)
      {
        parse_failed = true;
        continue;
      }

      /* Validate line is not empty before parsing tag */
      if (!**line)
      {
        log("WARNING: Empty line encountered while parsing object data");
        continue;
      }

      if (strlen(*line) < 5 || (*line)[4] != ':')
        goto malformed;
      tag_argument(*line, tag);
      num = 0;
      if (!strcmp(tag, "Bind") || !strcmp(tag, "Cost") || !strcmp(tag, "Loc ") ||
          !strcmp(tag, "Levl") || !strcmp(tag, "Mats") || !strcmp(tag, "Prof") ||
          !strcmp(tag, "Rent") || !strcmp(tag, "Size") || !strcmp(tag, "Sort") ||
          !strcmp(tag, "Type") || !strcmp(tag, "Wght"))
        if (!objsave_read_integers(*line, &num, 1, 1))
          goto malformed;
      /* we need an incrementor here */

      switch (*tag)
      {
      case 'B':
        if (!strcmp(tag, "Bind"))
          GET_OBJ_BOUND_ID(temp) = num;
        else
          goto malformed;
        break;
      case 'A':
        if (!strcmp(tag, "ADes"))
        {
          if (!pet_object_set_text(&temp->action_description,
                                   prototype ? prototype->action_description : NULL,
                                   pet_object_read_text(&line)))
            goto malformed;
        }
        else if (!strcmp(tag, "Aff "))
        {
          if (!objsave_read_integers(*line, t, 4, 5) || t[0] < 0 || t[0] >= MAX_OBJ_AFFECT)
            goto malformed;
          if (t[0] < MAX_OBJ_AFFECT)
          {
            temp->affected[t[0]].location = t[1];
            temp->affected[t[0]].modifier = t[2];
            temp->affected[t[0]].bonus_type = t[3];
            temp->affected[t[0]].specific = t[4];
          }
        }
        else if (!strcmp(tag, "Actv"))
        {
          if (!objsave_read_integers(*line, t, 5, 5))
            goto malformed;
          temp->activate_spell[ACT_SPELL_LEVEL] = t[0];
          temp->activate_spell[ACT_SPELL_SPELLNUM] = t[1];
          temp->activate_spell[ACT_SPELL_CURRENT_USES] = t[2];
          temp->activate_spell[ACT_SPELL_MAX_USES] = t[3];
          temp->activate_spell[ACT_SPELL_COOLDOWN] = t[4];
        }
        break;
      case 'C':
        if (!strcmp(tag, "Cost"))
          GET_OBJ_COST(temp) = num;
        break;
      case 'D':
        if (!strcmp(tag, "Desc"))
        {
          if (!pet_object_set_text(&temp->description, prototype ? prototype->description : NULL,
                                   strdup(*line)))
            goto malformed;
        }
        break;
      case 'E':
        if (!strcmp(tag, "EDes"))
        {
          struct extra_descr_data *new_desc, **tail;
          char *keyword, *description;

          keyword = pet_object_read_text(&line);
          description = keyword != NULL ? pet_object_read_text(&line) : NULL;
          if (keyword == NULL || description == NULL)
          {
            free(keyword);
            free(description);
            goto malformed;
          }
          new_desc = calloc(1, sizeof(*new_desc));
          if (new_desc == NULL)
          {
            free(keyword);
            free(description);
            goto malformed;
          }
          new_desc->keyword = keyword;
          new_desc->description = description;
          if (prototype != NULL && temp->ex_description == prototype->ex_description)
            temp->ex_description = NULL;
          for (tail = &temp->ex_description; *tail != NULL; tail = &(*tail)->next)
            ;
          *tail = new_desc;
        }
        break;
      case 'F':
        if (!strcmp(tag, "Flag"))
        {
          if (!pet_object_flags(*line, GET_OBJ_EXTRA(temp)))
            goto malformed;
        }
        break;
      case 'G':
        if (strcmp(tag, "GSpL") != 0 || !objsave_read_gear_spells(temp, *line))
          goto malformed;
        break;
      case 'L':
        if (!strcmp(tag, "Loc "))
        {
          if (num < -MAX_BAG_ROWS || num > NUM_WEARS)
            goto malformed;
          locate = num;
        }
        else if (!strcmp(tag, "Levl"))
          GET_OBJ_LEVEL(temp) = num;
        break;
      case 'M':
        if (!strcmp(tag, "Mats"))
          GET_OBJ_MATERIAL(temp) = num;
        break;
      case 'N':
        if (!strcmp(tag, "Name"))
        {
          if (!pet_object_set_text(&temp->name, prototype ? prototype->name : NULL, strdup(*line)))
            goto malformed;
        }
        break;
      case 'P':
        if (!strcmp(tag, "Perm"))
        {
          if (!pet_object_flags(*line, GET_OBJ_AFFECT(temp)))
            goto malformed;
        }
        if (!strcmp(tag, "Prm2"))
        {
          if (!pet_object_flags(*line, GET_OBJ2_PERM(temp)))
            goto malformed;
        }
        if (!strcmp(tag, "Prof"))
          GET_OBJ_PROF(temp) = num;
        break;
      case 'R':
        if (!strcmp(tag, "Rent"))
          GET_OBJ_RENT(temp) = num;
        break;
      case 'S':
        if (!strcmp(tag, "Shrt"))
        {
          if (!pet_object_set_text(&temp->short_description,
                                   prototype ? prototype->short_description : NULL, strdup(*line)))
            goto malformed;
        }
        else if (!strcmp(tag, "Size"))
          GET_OBJ_SIZE(temp) = num;
        else if (!strcmp(tag, "Sort"))
          GET_OBJ_SORT(temp) = num;
        else if (!strcmp(tag, "Spbk"))
        {
          if (!objsave_read_integers(*line, t, 2, 2) || j >= SPELLBOOK_SIZE)
            goto malformed;
          if (j < SPELLBOOK_SIZE)
          {
            if (!temp->sbinfo)
            {
              CREATE(temp->sbinfo, struct obj_spellbook_spell, SPELLBOOK_SIZE);
              memset((char *)temp->sbinfo, 0, SPELLBOOK_SIZE * sizeof(struct obj_spellbook_spell));
            }

            temp->sbinfo[j].spellname = (ush_int)t[0];
            temp->sbinfo[j].pages = (ubyte)t[1];
            j++;
          }
        }
        else if (!strcmp(tag, "SpCt"))
        {
          if (!objsave_read_integers(*line, &num, 1, 1) ||
              !objsave_begin_ability_list(temp, *line, &abilities_left))
            goto malformed;
        }
        else if (!strcmp(tag, "SpAb"))
        {
          if (!objsave_load_ability(temp, *line, &abilities_left))
            goto malformed;
        }
        break;
      case 'T':
        if (!strcmp(tag, "Type"))
        {
          if (num < 0 || num >= NUM_ITEM_TYPES)
            goto malformed;
          GET_OBJ_TYPE(temp) = num;
        }
        break;
      case 'W':
        if (!strcmp(tag, "Wear"))
        {
          if (!pet_object_flags(*line, GET_OBJ_WEAR(temp)))
            goto malformed;
        }
        else if (!strcmp(tag, "Wght"))
          GET_OBJ_WEIGHT(temp) = num;
        break;
      case 'V':
        if (!strcmp(tag, "Vals"))
        {
          if (!objsave_read_integers(*line, t, 1, NUM_OBJ_VAL_POSITIONS))
            goto malformed;
          for (i = 0; i < NUM_OBJ_VAL_POSITIONS; i++)
            GET_OBJ_VAL(temp, i) = t[i];
        }
        break;
      default:
        goto malformed;
      }

      /* Lines borrow storage from serialized_obj. */
    }

    if (abilities_left > 0)
      goto malformed;

    /* So now if temp is not null, we have an object.
     * Create space for it and add it to the list.  */
    if (temp)
    {
      /* no longer allowing untyped gear affection -zusuk */
      for (j = 0; j < MAX_OBJ_AFFECT; j++)
      {
        if (temp->affected[j].modifier)
        {
          if (temp->affected[j].bonus_type == BONUS_TYPE_UNDEFINED)
          {
            temp->affected[j].bonus_type = BONUS_TYPE_ENHANCEMENT;
          }
        }
      }

      CREATE(tempsave, obj_save_data, 1);
      tempsave->obj = temp;
      tempsave->locate = locate;

      if (current == NULL)
      {
        head = tempsave;
        current = head;
      }
      else
      {
        current->next = tempsave;
        current = current->next;
      }
      temp = NULL;
    }

    free((void *)lines);  /* Free the tokenized lines */
    free(serialized_obj); /* Done with this! */
    lines = NULL;
    serialized_obj = NULL;
    if (current == row_start)
      parse_failed = true;
  }

  goto decoded;

malformed:
  parse_failed = true;
decoded:
  mysql_free_result(result);
  if (parse_failed)
  {
    if (lines != NULL)
      free((void *)lines);
    free(serialized_obj);
    if (temp != NULL)
      extract_obj(temp);
    pet_object_discard_records(head);
    return NULL;
  }
  objsave_sync_loaded_objects(head);
  *status = head == NULL ? PET_OBJECT_LOAD_EMPTY : PET_OBJECT_LOAD_OK;
  return head;
}

int objsave_save_obj_record_db_sheath(struct obj_data *obj, struct char_data *ch,
                                      long int sheath_idnum, int sheath_slot)
{
  static char ins_buf[OBJSAVE_RECORD_SIZE]; /* The record; static to keep it off the stack. */
  static char line_buf[OBJSAVE_LINE_SIZE];  /* One line of it. */

  char gear_spell_record[GEAR_SPELL_RECORD_SIZE];
  int counter2, i = 0;
  struct extra_descr_data *ex_desc;
  char buf1[4096]; /* Reduced from MAX_STRING_LENGTH */
  struct obj_data *temp = NULL;
  struct obj_special_ability *specab = NULL;
  PREPARED_STMT *statement;
  bool saved, ability_lines_ok = true;

  /* load up the object */
  if (GET_OBJ_VNUM(obj) != NOTHING)
    temp = read_object(GET_OBJ_VNUM(obj), VIRTUAL);
  else
  {
    temp = create_obj();
    temp->item_number = NOWHERE;
  }

  /* copy the action-description to buf1 */
  if (obj->action_description)
  {
    strlcpy(buf1, obj->action_description, sizeof(buf1));
    strip_cr(buf1);
  }
  else
    *buf1 = 0;

  objsave_format_gear_spells(obj, gear_spell_record);
  snprintf(ins_buf, sizeof(ins_buf), "#%d\n%s", (int)GET_OBJ_VNUM(obj), gear_spell_record);

  /**** start checks for modifications to default object! ***/
  /* is object modified from default values? */
  snprintf(line_buf, sizeof(line_buf), "Vals: %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n",
           GET_OBJ_VAL(obj, 0), GET_OBJ_VAL(obj, 1), GET_OBJ_VAL(obj, 2), GET_OBJ_VAL(obj, 3),
           GET_OBJ_VAL(obj, 4), GET_OBJ_VAL(obj, 5), GET_OBJ_VAL(obj, 6), GET_OBJ_VAL(obj, 7),
           GET_OBJ_VAL(obj, 8), GET_OBJ_VAL(obj, 9), GET_OBJ_VAL(obj, 10), GET_OBJ_VAL(obj, 11),
           GET_OBJ_VAL(obj, 12), GET_OBJ_VAL(obj, 13), GET_OBJ_VAL(obj, 14), GET_OBJ_VAL(obj, 15));
  strlcat(ins_buf, line_buf, sizeof(ins_buf));

  snprintf(line_buf, sizeof(line_buf), "Flag: %d %d %d %d\n", GET_OBJ_EXTRA(obj)[0],
           GET_OBJ_EXTRA(obj)[1], GET_OBJ_EXTRA(obj)[2], GET_OBJ_EXTRA(obj)[3]);

#define TEST_OBJS(obj1, obj2, field)                                                               \
  ((!obj1->field || !obj2->field || strcmp(obj1->field, obj2->field) != 0))
#define TEST_OBJN(field) (obj->obj_flags.field != temp->obj_flags.field)

  if (TEST_OBJS(obj, temp, name))
  {
    snprintf(line_buf, sizeof(line_buf), "Name: %s\n", obj->name ? obj->name : "Undefined");
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJS(obj, temp, short_description))
  {
    snprintf(line_buf, sizeof(line_buf), "Shrt: %s\n",
             obj->short_description ? obj->short_description : "Undefined");
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }

  /* These two could be a pain on the read... we'll see... */
  if (TEST_OBJS(obj, temp, description))
  {
    snprintf(line_buf, sizeof(line_buf), "Desc: %s\n",
             obj->description ? obj->description : "Undefined");
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  /* Only even try to process this if an action desc exists */
  if (obj->action_description || temp->action_description)
    if (TEST_OBJS(obj, temp, action_description))
    {
      strlcat(ins_buf, "ADes:\n", sizeof(ins_buf));
      strlcat(ins_buf, buf1, sizeof(ins_buf));
      strlcat(ins_buf, "~\n", sizeof(ins_buf));
    }
  if (TEST_OBJN(type_flag))
  {
    snprintf(line_buf, sizeof(line_buf), "Type: %d\n", GET_OBJ_TYPE(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(prof_flag))
  {
    snprintf(line_buf, sizeof(line_buf), "Prof: %d\n", GET_OBJ_PROF(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(material))
  {
    snprintf(line_buf, sizeof(line_buf), "Mats: %d\n", GET_OBJ_MATERIAL(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(size))
  {
    snprintf(line_buf, sizeof(line_buf), "Size: %d\n", GET_OBJ_SIZE(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(weight))
  {
    snprintf(line_buf, sizeof(line_buf), "Wght: %d\n", GET_OBJ_WEIGHT(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(level))
  {
    snprintf(line_buf, sizeof(line_buf), "Levl: %d\n", GET_OBJ_LEVEL(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(cost))
  {
    snprintf(line_buf, sizeof(line_buf), "Cost: %d\n", GET_OBJ_COST(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(cost_per_day))
  {
    snprintf(line_buf, sizeof(line_buf), "Rent: %d\n", GET_OBJ_RENT(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(bound_id))
  {
    snprintf(line_buf, sizeof(line_buf), "Bind: %d\n", GET_OBJ_BOUND_ID(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(bitvector))
  {
    snprintf(line_buf, sizeof(line_buf), "Perm: %d %d %d %d\n", GET_OBJ_AFFECT(obj)[0],
             GET_OBJ_AFFECT(obj)[1], GET_OBJ_AFFECT(obj)[2], GET_OBJ_AFFECT(obj)[3]);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(bitvector2))
  {
    snprintf(line_buf, sizeof(line_buf), "Prm2: %d %d %d %d\n", GET_OBJ2_PERM(obj)[0],
             GET_OBJ2_PERM(obj)[1], GET_OBJ2_PERM(obj)[2], GET_OBJ2_PERM(obj)[3]);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(wear_flags))
  {
    snprintf(line_buf, sizeof(line_buf), "Wear: %d %d %d %d\n", GET_OBJ_WEAR(obj)[0],
             GET_OBJ_WEAR(obj)[1], GET_OBJ_WEAR(obj)[2], GET_OBJ_WEAR(obj)[3]);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }
  if (TEST_OBJN(i_sort))
  {
    snprintf(line_buf, sizeof(line_buf), "Sort: %d\n", GET_OBJ_SORT(obj));
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }

  /* Do we have modified affects? */
  for (counter2 = 0; counter2 < MAX_OBJ_AFFECT; counter2++)
  {
    bool diff = obj->affected[counter2].modifier != temp->affected[counter2].modifier ||
                obj->affected[counter2].location != temp->affected[counter2].location ||
                obj->affected[counter2].bonus_type != temp->affected[counter2].bonus_type ||
                obj->affected[counter2].specific != temp->affected[counter2].specific ||
                obj->affected[counter2].specific != 0; /* force-save specific if set */

    if (diff)
    {
      snprintf(line_buf, sizeof(line_buf), "Aff : %d %d %d %d %d\n", counter2,
               obj->affected[counter2].location, obj->affected[counter2].modifier,
               obj->affected[counter2].bonus_type, obj->affected[counter2].specific);
      strlcat(ins_buf, line_buf, sizeof(ins_buf));
    }
  }

  /* Do we have modified extra descriptions? */
  if (obj->ex_description || temp->ex_description)
  {
    /* To be reimplemented.  Need to handle this case in loading as
       well */
    if ((obj->ex_description && temp->ex_description &&
         obj->ex_description != temp->ex_description) ||
        !obj->ex_description || !temp->ex_description)
    {
      for (ex_desc = obj->ex_description; ex_desc; ex_desc = ex_desc->next)
      {
        /*. Sanity check to prevent nasty protection faults . */
        if (!*ex_desc->keyword || !*ex_desc->description)
        {
          continue;
        }
        strlcpy(buf1, ex_desc->description, sizeof(buf1));
        strip_cr(buf1);
        objsave_append_extra_description(ins_buf, obj, ex_desc->keyword, buf1);
      }
    }
  }

  /* got modified spells in spellbook? */
  if (obj->sbinfo)
  { /*. Yep, save them too . */
    for (i = 0; i < SPELLBOOK_SIZE; i++)
    {
      snprintf(line_buf, sizeof(line_buf), "Spbk: %d %d\n", obj->sbinfo[i].spellname,
               obj->sbinfo[i].pages);
      strlcat(ins_buf, line_buf, sizeof(ins_buf));
    }
  }

  snprintf(line_buf, sizeof(line_buf), "SpCt: %d\n", objsave_ability_count(obj));
  strlcat(ins_buf, line_buf, sizeof(ins_buf));
  for (specab = obj->special_abilities; specab != NULL; specab = specab->next)
  {
    if (snprintf(line_buf, sizeof(line_buf), "SpAb: %d %d %d %d %d %d %d %s\n", specab->ability,
                 specab->level, specab->activation_method, specab->value[0], specab->value[1],
                 specab->value[2], specab->value[3],
                 (specab->command_word && *specab->command_word) ? specab->command_word : "") >=
        (int)sizeof(line_buf))
      ability_lines_ok = false;
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }

  if (obj->activate_spell[ACT_SPELL_SPELLNUM] > 0)
  {
    snprintf(line_buf, sizeof(line_buf), "Actv: %d %d %d %d %d\n",
             obj->activate_spell[ACT_SPELL_LEVEL], obj->activate_spell[ACT_SPELL_SPELLNUM],
             obj->activate_spell[ACT_SPELL_CURRENT_USES], obj->activate_spell[ACT_SPELL_MAX_USES],
             obj->activate_spell[ACT_SPELL_COOLDOWN]);
    strlcat(ins_buf, line_buf, sizeof(ins_buf));
  }

  /*** end checks for object modifications ****/

  statement = mysql_stmt_create(conn);
  saved =
      ability_lines_ok && strlen(ins_buf) < sizeof(ins_buf) - 1 && statement != NULL &&
      mysql_stmt_prepare_query(statement, "INSERT INTO player_save_objs_sheathed (sheath_obj_id, "
                                          "sheathed_position, owner_name, serialized_obj) "
                                          "VALUES (?, ?, ?, ?)") &&
      mysql_stmt_bind_param_long(statement, 0, sheath_idnum) &&
      mysql_stmt_bind_param_int(statement, 1, sheath_slot) &&
      mysql_stmt_bind_param_string(statement, 2, GET_NAME(ch)) &&
      mysql_stmt_bind_param_string(statement, 3, ins_buf) && mysql_stmt_execute_prepared(statement);
  mysql_stmt_cleanup(statement);
  if (!saved)
    log("SYSERR: Unable to save sheathed object %d (%s) of %s to player_save_objs_sheathed.",
        (int)GET_OBJ_VNUM(obj), obj->short_description ? obj->short_description : "unnamed",
        GET_NAME(ch));

  extract_obj(temp);

  return saved ? 1 : 0;
}

void load_sheath_contents(struct char_data *ch, struct obj_data *sheath, long int idnum)
{
  obj_save_data *loaded, *current;

  loaded = objsave_parse_objects_db_sheath(GET_NAME(ch), idnum, 1, sheath);

  while (loaded != NULL)
  {
    current = loaded;
    loaded = loaded->next;
    free(current);
  }

  loaded = objsave_parse_objects_db_sheath(GET_NAME(ch), idnum, 2, sheath);

  while (loaded != NULL)
  {
    current = loaded;
    loaded = loaded->next;
    free(current);
  }
}

obj_save_data *objsave_parse_objects_db_sheath(char *name, long int sheath_idnum, int sheath_slot,
                                               struct obj_data *sheath)
{
  obj_save_data *head, *current, *tempsave;
  char f1[128], f2[128], f3[128], f4[128];
  int t[NUM_OBJ_VAL_POSITIONS], i, nr;
  struct obj_data *temp;
  /* MySql Data Structures */
  MYSQL_RES *result;
  MYSQL_ROW row;
  char buf[1024];
  char *serialized_obj;
  int locate;
  int obj_db_idnum = 0;

  char **lines; /* Storage for tokenized serialization */
  char **line;  /* Token iterator */

  snprintf(buf, sizeof(buf),
           "SELECT   serialized_obj "
           "FROM     player_save_objs_sheathed "
           "WHERE    owner_name = '%s' "
           "AND      sheath_obj_id = '%ld' "
           "AND      sheathed_position = %d ",
           name, sheath_idnum, sheath_slot);

  if (mysql_query(conn, buf))
  {
    log("SYSERR: Unable to SELECT from player_save_objs_sheathed: %s", mysql_error(conn));
    exit(1);
  }

  if (!(result = mysql_store_result(conn)))
  {
    log("SYSERR: Unable to SELECT from player_save_objs_sheathed: %s", mysql_error(conn));
    exit(1);
  }

  head = NULL;
  current = NULL;

  while ((row = mysql_fetch_row(result)))
  {
    char tag[8];
    int num, j = 0, abilities_left = -1;

    /* Get the data from the row structure. */
    serialized_obj = strdup(row[0]);

    lines = tokenize(serialized_obj, "\n");
    if (!lines)
    {
      log("SYSERR: tokenize() failed in objsave_parse_objects_db_sheath for sheath %s", name);
      free(serialized_obj);
      continue; /* Skip this object and try the next one */
    }

    locate = 0;
    temp = NULL;

    for (line = lines; line && *line; ++line)
    {
      if (**line == '#')
      {
        abilities_left = -1;
        /* check for false alarm. */
        if (strict_sscanf(*line, "#%d", &nr) == 1)
        {
          /* If we attempt to load an object with a legal VNUM 0-65534, that
           * does not exist, skip it. If the object has a VNUM of NOTHING or
           * NOWHERE, then we assume it doesn't exist on purpose. (Custom Item,
           * Coins, Corpse, etc...) */
          if (real_object(nr) == NOTHING && nr != (int)NOTHING)
          {
            log("SYSERR: Prevented loading of non-existant item #%d.", nr);
            /* CRITICAL FIX: Free any existing temp object before continuing */
            if (temp)
            {
              extract_obj(temp);
              temp = NULL;
            }
            continue;
          }
        }
        else
          continue;

        /* If we already have a temp object, we need to handle it before creating a new one */
        if (temp)
        {
          /* Add the existing object to the list before creating a new one */
          CREATE(tempsave, obj_save_data, 1);
          tempsave->obj = temp;
          tempsave->locate = locate;
          tempsave->db_idnum = obj_db_idnum;

          if (current == NULL)
          {
            head = tempsave;
            current = head;
          }
          else
          {
            current->next = tempsave;
            current = current->next;
          }
          temp = NULL;
        }

        /* we have the number, check it, load obj. */
        if (nr == (int)NOTHING)
        { /* then it is unique */
          temp = create_obj();
          temp->item_number = NOTHING;
        }
        else if (nr < 0)
        {
          /* CRITICAL FIX: Free any existing temp object before continuing */
          if (temp)
          {
            extract_obj(temp);
            temp = NULL;
          }
          continue;
        }
        else
        {
          if (real_object(nr) != NOTHING)
          {
            /* MEMORY LEAK FIX: Before creating a new object, free any orphaned temp object
             * This can happen when parsing malformed save files where properties are missing */
            if (temp)
            {
              log("SYSERR: Orphaned object found before loading vnum %d - extracting", nr);
              extract_obj(temp);
              temp = NULL;
            }

            /* Now create the new object */
            temp = read_object(nr, VIRTUAL);
            if (!temp)
            {
              log("SYSERR: read_object failed for vnum %d in rent file", nr);
              /* No cleanup needed here as read_object returned NULL */
            }
            /* Object successfully created - properties will be parsed in subsequent lines */
          }
          else
          {
            log("Nonexistent object %d found in rent file.", nr);
            /* MEMORY LEAK FIX: Free any existing temp object before continuing
             * When an object doesn't exist, we skip it but must clean up first */
            if (temp)
            {
              extract_obj(temp);
              temp = NULL;
            }
          }
        }

        /* Reset the counter for spellbooks. */
        j = 0;

        /* Skip to next line after creating object - properties follow on subsequent lines */
        continue;
      }

      /* If "temp" is NULL, we are most likely progressing through
       * a non-existant object, so just keep continuing till we find
       * the next object */
      if (temp == NULL)
      {
        continue;
      }

      /* Validate line is not empty before parsing tag */
      if (!**line)
      {
        log("WARNING: Empty line encountered while parsing object data");
        continue;
      }

      tag_argument(*line, tag);
      num = parse_int(*line);
      /* we need an incrementor here */

      switch (*tag)
      {
      case 'A':
        if (!strcmp(tag, "ADes"))
        {
          char error[40];
          snprintf(error, sizeof(error) - 1, "rent(Ades):%s", temp->name);
          /* DO NOT free(*line) - will be freed by free_tokens() */
          ++line;
          temp->action_description = strdup(*line);
        }
        else if (!strcmp(tag, "Aff "))
        {
          t[4] = 0;
          strict_sscanf(*line, "%d %d %d %d %d", &t[0], &t[1], &t[2], &t[3], &t[4]);
          if (t[0] < MAX_OBJ_AFFECT)
          {
            temp->affected[t[0]].location = t[1];
            temp->affected[t[0]].modifier = t[2];
            temp->affected[t[0]].bonus_type = t[3];
            temp->affected[t[0]].specific = t[4];
          }
        }
        else if (!strcmp(tag, "Actv"))
        {
          strict_sscanf(*line, "%d %d %d %d %d", &t[0], &t[1], &t[2], &t[3], &t[4]);
          temp->activate_spell[ACT_SPELL_LEVEL] = t[0];
          temp->activate_spell[ACT_SPELL_SPELLNUM] = t[1];
          temp->activate_spell[ACT_SPELL_CURRENT_USES] = t[2];
          temp->activate_spell[ACT_SPELL_MAX_USES] = t[3];
          temp->activate_spell[ACT_SPELL_COOLDOWN] = t[4];
        }
        break;
      case 'C':
        if (!strcmp(tag, "Cost"))
          GET_OBJ_COST(temp) = num;
        break;
      case 'D':
        if (!strcmp(tag, "Desc"))
          temp->description = strdup(*line);
        break;
      case 'E':
        if (!strcmp(tag, "EDes"))
        {
          struct extra_descr_data *new_desc;
          char error[40];
          snprintf(error, sizeof(error) - 1, "rent(Edes): %s", temp->name);
          // if (temp->item_number != NOTHING && // Regular object
          //     temp->ex_description &&         // with ex_desc == prototype
          //     (temp->ex_description ==
          //      obj_proto[real_object(temp->item_number)].ex_description))
          temp->ex_description = NULL;
          CREATE(new_desc, struct extra_descr_data, 1);
          /* DO NOT free(*line) - will be freed by free_tokens() */
          ++line;
          new_desc->keyword = strdup(*line);
          /* DO NOT free(*line) - will be freed by free_tokens() */
          ++line;
          new_desc->description = strdup(*line);
          new_desc->next = temp->ex_description;
          temp->ex_description = new_desc;
        }
        break;
      case 'F':
        if (!strcmp(tag, "Flag"))
        {
          sscanf(*line, "%s %s %s %s", f1, f2, f3, f4);
          GET_OBJ_EXTRA(temp)
          [0] = (int)asciiflag_conv(f1);
          GET_OBJ_EXTRA(temp)
          [1] = (int)asciiflag_conv(f2);
          GET_OBJ_EXTRA(temp)
          [2] = (int)asciiflag_conv(f3);
          GET_OBJ_EXTRA(temp)
          [3] = (int)asciiflag_conv(f4);
        }
        break;
      case 'G':
        if (!strcmp(tag, "GSpL") && !objsave_read_gear_spells(temp, *line))
        {
          log("SYSERR: Invalid gear-spell override in saved object %d.", nr);
          extract_obj(temp);
          temp = NULL;
          locate = 0;
          continue;
        }
        break;
      case 'L':
        if (!strcmp(tag, "Loc "))
          locate = num;
        else if (!strcmp(tag, "Levl"))
          GET_OBJ_LEVEL(temp) = num;
        break;
      case 'M':
        if (!strcmp(tag, "Mats"))
          GET_OBJ_MATERIAL(temp) = num;
        break;
      case 'N':
        if (!strcmp(tag, "Name"))
          temp->name = strdup(*line);
        break;
      case 'P':
        if (!strcmp(tag, "Perm"))
        {
          sscanf(*line, "%s %s %s %s", f1, f2, f3, f4);
          GET_OBJ_AFFECT(temp)
          [0] = (int)asciiflag_conv(f1);
          GET_OBJ_AFFECT(temp)
          [1] = (int)asciiflag_conv(f2);
          GET_OBJ_AFFECT(temp)
          [2] = (int)asciiflag_conv(f3);
          GET_OBJ_AFFECT(temp)
          [3] = (int)asciiflag_conv(f4);
        }
        if (!strcmp(tag, "Prm2"))
        {
          sscanf(*line, "%s %s %s %s", f1, f2, f3, f4);
          GET_OBJ2_PERM(temp)
          [0] = (int)asciiflag_conv(f1);
          GET_OBJ2_PERM(temp)
          [1] = (int)asciiflag_conv(f2);
          GET_OBJ2_PERM(temp)
          [2] = (int)asciiflag_conv(f3);
          GET_OBJ2_PERM(temp)
          [3] = (int)asciiflag_conv(f4);
        }
        if (!strcmp(tag, "Prof"))
          GET_OBJ_PROF(temp) = num;
        break;
      case 'R':
        if (!strcmp(tag, "Rent"))
          GET_OBJ_RENT(temp) = num;
        break;
      case 'S':
        if (!strcmp(tag, "Shrt"))
          temp->short_description = strdup(*line);
        else if (!strcmp(tag, "Size"))
          GET_OBJ_SIZE(temp) = num;
        else if (!strcmp(tag, "Sort"))
          GET_OBJ_SORT(temp) = num;
        else if (!strcmp(tag, "Spbk"))
        {
          strict_sscanf(*line, "%d %d", &t[0], &t[1]);
          if (j < SPELLBOOK_SIZE)
          {
            if (!temp->sbinfo)
            {
              CREATE(temp->sbinfo, struct obj_spellbook_spell, SPELLBOOK_SIZE);
              memset((char *)temp->sbinfo, 0, SPELLBOOK_SIZE * sizeof(struct obj_spellbook_spell));
            }

            temp->sbinfo[j].spellname = (ush_int)t[0];
            temp->sbinfo[j].pages = (ubyte)t[1];
            j++;
          }
        }
        else if (!strcmp(tag, "SpCt"))
        {
          if (!objsave_begin_ability_list(temp, *line, &abilities_left))
            log("SYSERR: Invalid special ability list in object save data.");
        }
        else if (!strcmp(tag, "SpAb"))
        {
          if (!objsave_load_ability(temp, *line, &abilities_left))
            log("SYSERR: Invalid special ability in object save data.");
        }
        break;
      case 'T':
        if (!strcmp(tag, "Type"))
          GET_OBJ_TYPE(temp) = num;
        break;
      case 'W':
        if (!strcmp(tag, "Wear"))
        {
          sscanf(*line, "%s %s %s %s", f1, f2, f3, f4);
          GET_OBJ_WEAR(temp)
          [0] = (int)asciiflag_conv(f1);
          GET_OBJ_WEAR(temp)
          [1] = (int)asciiflag_conv(f2);
          GET_OBJ_WEAR(temp)
          [2] = (int)asciiflag_conv(f3);
          GET_OBJ_WEAR(temp)
          [3] = (int)asciiflag_conv(f4);
        }
        else if (!strcmp(tag, "Wght"))
          GET_OBJ_WEIGHT(temp) = num;
        break;
      case 'V':
        if (!strcmp(tag, "Vals"))
        {
          /* Initialize the values. */
          for (i = 0; i < NUM_OBJ_VAL_POSITIONS; i++)
            t[i] = 0;
          strict_sscanf(*line, "%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d", &t[0], &t[1],
                        &t[2], &t[3], &t[4], &t[5], &t[6], &t[7], &t[8], &t[9], &t[10], &t[11],
                        &t[12], &t[13], &t[14], &t[15]);
          for (i = 0; i < NUM_OBJ_VAL_POSITIONS; i++)
            GET_OBJ_VAL(temp, i) = t[i];
        }
        break;
      default:
        log("Unknown tag in saved obj: %s", tag);
      }

      /* DO NOT free(*line) here - the lines array will be freed by free_tokens() */
    }

    /* So now if temp is not null, we have an object.
     * Create space for it and add it to the list.  */
    if (temp)
    {
      if (sheath)
      {
        if (sheath_slot == 1)
        {
          obj_to_sheath(temp, sheath, 1);
        }
        else if (sheath_slot == 2)
        {
          obj_to_sheath(temp, sheath, 2);
        }
      }

      /* no longer allowing untyped gear affection -zusuk */
      for (j = 0; j < MAX_OBJ_AFFECT; j++)
      {
        if (temp->affected[j].modifier)
        {
          if (temp->affected[j].bonus_type == BONUS_TYPE_UNDEFINED)
          {
            temp->affected[j].bonus_type = BONUS_TYPE_ENHANCEMENT;
          }
        }
      }

      CREATE(tempsave, obj_save_data, 1);
      tempsave->obj = temp;
      tempsave->locate = locate;

      if (current == NULL)
      {
        head = tempsave;
        current = head;
      }
      else
      {
        current->next = tempsave;
        current = current->next;
      }
      temp = NULL;
    }

    free_tokens(lines);   /* Free the tokenized lines */
    free(serialized_obj); /* Done with this! */
  }

  mysql_free_result(result);
  objsave_sync_loaded_objects(head);
  return head;
}
