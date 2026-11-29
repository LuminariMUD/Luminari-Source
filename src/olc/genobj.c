/**************************************************************************
 *  File: genobj.c                                     Part of LuminariMUD *
 *  Usage: Generic OLC Library - Objects.                                  *
 *                                                                         *
 *  Copyright 1996 by Harvey Gilpin, 1997-2001 by George Greer.            *
 **************************************************************************/

#include "conf.h"
#include "core/sysdep.h"
#include "core/structs.h"
#include "core/utils.h"
#include "core/db.h"
#include "obj/shop.h"
#include "core/constants.h"
#include "genolc.h"
#include "genobj.h"
#include "genzon.h"
#include "dgscript/dg_olc.h"
#include "core/handler.h"
#include "core/interpreter.h"
#include "comms/boards.h" /* for board_info */
#include "craft/craft.h"
#include "magic/spells.h"
#include "spec/spec_binding.h"
#include "spec/spec_registry.h"
#include "spec/spec_effective_binding.h"
#include "events/character_periodic.h"
#include "events/point_update_periodic.h"
#include "events/domain_event_world.h"

/* local functions */
static int update_all_objects(const struct obj_data *proto, const struct obj_data *old);
static void copy_object_strings(struct obj_data *to, struct obj_data *from);
static void overwrite_object(struct obj_data *to, const struct obj_data *from);
static int contents_weight(const struct obj_data *obj);
static void change_holder_weight(struct obj_data *obj, int change);

obj_rnum add_object(struct obj_data *newobj, obj_vnum ovnum)
{
  int found = NOTHING;
  zone_rnum rznum = real_zone_by_thing(ovnum);
  struct obj_data old;

  /* Write object to internal tables. */
  if ((newobj->item_number = real_object(ovnum)) != NOTHING)
  {
    /* The live objects are compared with the old prototype, whose strings are
     * freed after them. Its trigger list is oedit_save_internally()'s to free. */
    old = obj_proto[newobj->item_number];
    copy_object_main(&obj_proto[newobj->item_number], newobj, TRUE);
    obj_proto[newobj->item_number].proto_script = old.proto_script;
    update_all_objects(&obj_proto[newobj->item_number], &old);
    free_object_strings(&old);
    add_to_save_list(zone_table[rznum].number, SL_OBJ);
    return newobj->item_number;
  }

  found = insert_object(newobj, ovnum);
  adjust_objects(found);
  add_to_save_list(zone_table[rznum].number, SL_OBJ);
  return found;
}

static bool same_text(const char *a, const char *b)
{
  return a == b || (a != NULL && b != NULL && !strcmp(a, b));
}

static bool same_pages(const struct obj_spellbook_spell *a, const struct obj_spellbook_spell *b)
{
  int i;

  if (a == NULL || b == NULL)
    return a == b;
  for (i = 0; i < SPELLBOOK_SIZE; i++)
    if (a[i].spellname != b[i].spellname || a[i].pages != b[i].pages)
      return false;
  return true;
}

/* The same abilities in any order: read_object() copies a list back to front. */
static bool same_abilities(const struct obj_special_ability *a, const struct obj_special_ability *b)
{
  const struct obj_special_ability *x, *y;
  int count = 0;

  for (x = a; x != NULL; x = x->next, count++)
  {
    for (y = b; y != NULL; y = y->next)
      if (x->ability == y->ability && x->level == y->level &&
          x->activation_method == y->activation_method &&
          !memcmp(x->value, y->value, sizeof(x->value)) &&
          same_text(x->command_word, y->command_word))
        break;
    if (y == NULL)
      return false;
  }
  for (y = b; y != NULL; y = y->next)
    count--;
  return count == 0;
}

/* A field of a live object that still holds what the old prototype held. */
#define FOLLOW(field)                                                                              \
  do                                                                                               \
  {                                                                                                \
    if (memcmp(&obj->field, &old->field, sizeof(obj->field)) == 0)                                 \
      memcpy(&obj->field, &proto->field, sizeof(obj->field));                                      \
  } while (0)
#define FOLLOW_POINTER(field)                                                                      \
  do                                                                                               \
  {                                                                                                \
    if (obj->field == old->field)                                                                  \
      obj->field = proto->field;                                                                   \
  } while (0)

/* A live object takes the new prototype's definition where it still held the
 * old prototype's, and keeps what it has of its own: a restring, the stats a
 * generator or a crafter gave it, an arcane mark, spellbook pages. Its place
 * in the world, its triggers and its runtime state are not definition. */
static void follow_prototype(struct obj_data *obj, const struct obj_data *proto,
                             const struct obj_data *old)
{
  struct obj_data fresh = *proto;
  struct extra_descr_data *ed;
  int own_weight = GET_OBJ_WEIGHT(obj) - contents_weight(obj);
  int weight;

  FOLLOW(obj_flags.value);
  FOLLOW(obj_flags.type_flag);
  FOLLOW(obj_flags.prof_flag);
  FOLLOW(obj_flags.level);
  FOLLOW(obj_flags.wear_flags);
  FOLLOW(obj_flags.extra_flags);
  FOLLOW(obj_flags.cost);
  FOLLOW(obj_flags.cost_per_day);
  FOLLOW(obj_flags.timer);
  FOLLOW(obj_flags.bitvector);
  FOLLOW(obj_flags.bitvector2);
  FOLLOW(obj_flags.material);
  FOLLOW(obj_flags.size);
  FOLLOW(affected);
  FOLLOW_POINTER(name);
  FOLLOW_POINTER(description);
  FOLLOW_POINTER(short_description);
  FOLLOW_POINTER(action_description);
  FOLLOW_POINTER(ex_description);
  if (obj->gear_spell_source == GEAR_SPELL_INHERITED)
    memcpy(obj->wpn_spells, proto->wpn_spells, sizeof(obj->wpn_spells));
  FOLLOW(channel_spells);
  FOLLOW(mob_recepient);
  FOLLOW(activate_spell);

  /* A list of its own can end in the old prototype's, which is freed next. */
  for (ed = obj->ex_description; ed != NULL && old->ex_description != NULL; ed = ed->next)
    if (ed->next == old->ex_description)
    {
      ed->next = proto->ex_description;
      break;
    }

  /* What free_obj() frees with the object: one that still matched the old
   * prototype becomes a copy of the new one's. An open edit copy or a preview
   * copy of the object can point at the spellbook or abilities it replaces,
   * so those are given up, not freed. */
  give_obj_own_copies(&fresh, proto);
  free(fresh.arcane_mark);
  if (same_text(obj->restring_identifier, old->restring_identifier))
  {
    free(obj->restring_identifier);
    obj->restring_identifier = fresh.restring_identifier;
  }
  else
    free(fresh.restring_identifier);
  if (same_pages(obj->sbinfo, old->sbinfo))
    obj->sbinfo = fresh.sbinfo;
  else
    free(fresh.sbinfo);
  if (same_abilities(obj->special_abilities, old->special_abilities))
    obj->special_abilities = fresh.special_abilities;
  else
    free_obj_special_abilities(fresh.special_abilities);

  /* Its weight counts what it holds, by the capacity it has now. */
  if (own_weight == GET_OBJ_WEIGHT(old))
    own_weight = GET_OBJ_WEIGHT(proto);
  weight = own_weight + contents_weight(obj);
  change_holder_weight(obj, weight - GET_OBJ_WEIGHT(obj));
  GET_OBJ_WEIGHT(obj) = weight;
}

#undef FOLLOW
#undef FOLLOW_POINTER

/* Give every live object of a prototype the prototype's new definition. */
static int update_all_objects(const struct obj_data *proto, const struct obj_data *old)
{
  struct obj_data *obj;
  int count = 0;

  for (obj = object_list; obj; obj = obj->next)
  {
    if (obj->item_number != proto->item_number)
      continue;

    count++;

    autoproc_registry_remove(obj);
    follow_prototype(obj, proto, old);
    if (obj->worn_by != NULL)
      character_periodic_sync(obj->worn_by);
    autoproc_registry_sync(obj);
    point_update_object_sync(obj);
  }

  return count;
}

/* Adjust the internal values of other objects as if something was inserted at
 * the given array index. Might also be useful to make 'holes' in the array
 * for some reason. */
obj_rnum adjust_objects(obj_rnum refpt)
{
  zone_rnum zone;
  int shop, i, cmd_no;
  struct obj_data *obj;

#if CIRCLE_UNSIGNED_INDEX
  if (refpt == NOTHING || refpt > top_of_objt)
#else
  if (refpt < 0 || refpt > top_of_objt)
#endif
    return NOTHING;

  /* Renumber live objects, each onto the hash chain of its new rnum. */
  for (obj = object_list; obj; obj = obj->next)
    if (GET_OBJ_RNUM(obj) != NOTHING && GET_OBJ_RNUM(obj) >= refpt)
    {
      remove_obj_from_rnum_hash(obj);
      GET_OBJ_RNUM(obj)++;
      add_obj_to_rnum_hash(obj);
    }

  /* Renumber zone table. */
  for (zone = 0; zone <= top_of_zone_table; zone++)
  {
    for (cmd_no = 0; ZCMD(zone, cmd_no).command != 'S'; cmd_no++)
    {
      switch (ZCMD(zone, cmd_no).command)
      {
      case 'P':
        ZCMD(zone, cmd_no).arg3 += (ZCMD(zone, cmd_no).arg3 >= (int)refpt);
        __attribute__((fallthrough));
      case 'O':
      case 'G':
      case 'E':
        ZCMD(zone, cmd_no).arg1 += (ZCMD(zone, cmd_no).arg1 >= (int)refpt);
        break;
      case 'R':
        ZCMD(zone, cmd_no).arg2 += (ZCMD(zone, cmd_no).arg2 >= (int)refpt);
        break;
      default:
        break;
      }
    }
  }

  /* Renumber notice boards. */
  for (i = 0; i < NUM_OF_BOARDS; i++)
    BOARD_RNUM(i) += (BOARD_RNUM(i) != NOTHING && BOARD_RNUM(i) >= refpt);

  /* Renumber shop produce. */
  for (shop = 0; shop <= top_shop; shop++)
    for (i = 0; SHOP_PRODUCT(shop, i) != NOTHING; i++)
      SHOP_PRODUCT(shop, i) += (SHOP_PRODUCT(shop, i) >= refpt);

  return refpt;
}

/* Function handle the insertion of an object within the prototype framework.
 * Note that this does not adjust internal values of other objects, use
 * add_object() for that. */
obj_rnum insert_object(struct obj_data *obj, obj_vnum ovnum)
{
  obj_rnum i;

  top_of_objt++;
  RECREATE(obj_index, struct index_data, top_of_objt + 1);
  RECREATE(obj_proto, struct obj_data, top_of_objt + 1);

  /* Find the correct insertion position by searching for where this vnum belongs.
   * We need to find the position where all vnums before it are < ovnum
   * and all vnums after it are >= ovnum. */
  obj_rnum insert_pos = 0;

  /* Binary search would be more efficient, but linear search is simpler and this
   * isn't called frequently enough to matter. Search from the beginning. */
  for (i = 0; i < top_of_objt; i++)
  {
    if (obj_index[i].vnum >= ovnum)
    {
      /* Found the first position with vnum >= new vnum. Insert here. */
      insert_pos = i;
      break;
    }
  }

  /* If we didn't find any vnum >= ovnum, insert at the end (which is already set as top_of_objt). */
  if (i == top_of_objt)
    insert_pos = top_of_objt;

  /* Now shift everything from insert_pos onwards up by one position. */
  for (i = top_of_objt; i > insert_pos; i--)
  {
    obj_index[i] = obj_index[i - 1];
    obj_proto[i] = obj_proto[i - 1];
    obj_proto[i].item_number = i;
  }

  return index_object(obj, ovnum, insert_pos);
}

obj_rnum index_object(struct obj_data *obj, obj_vnum ovnum, obj_rnum ornum)
{
#if CIRCLE_UNSIGNED_INDEX
  if (obj == NULL || ornum == NOTHING || ornum > top_of_objt)
#else
  if (obj == NULL || ovnum < 0 || ornum < 0 || ornum > top_of_objt)
#endif
    return NOWHERE;

  obj->item_number = ornum;
  obj_index[ornum].vnum = ovnum;
  obj_index[ornum].number = 0;
  obj_index[ornum].func = NULL;
  obj_index[ornum].spec_binding = NULL;
  obj_index[ornum].effective_binding = NULL;

  /* The slot holds what insert_object() left there: a prototype that moved
   * up, or nothing yet. The copy keeps the target's runtime fields. */
  clear_object(&obj_proto[ornum]);
  copy_object_preserve(&obj_proto[ornum], obj);
  obj_proto[ornum].in_room = NOWHERE;

  return ornum;
}

int save_objects(zone_rnum zone_num)
{
  char filename[128], buf[MAX_STRING_LENGTH] = {'\0'};
  char ebuf1[MAX_STRING_LENGTH] = {'\0'}, ebuf2[MAX_STRING_LENGTH] = {'\0'},
       ebuf3[MAX_STRING_LENGTH] = {'\0'}, ebuf4[MAX_STRING_LENGTH] = {'\0'};
  char wbuf1[MAX_STRING_LENGTH] = {'\0'}, wbuf2[MAX_STRING_LENGTH] = {'\0'},
       wbuf3[MAX_STRING_LENGTH] = {'\0'}, wbuf4[MAX_STRING_LENGTH] = {'\0'};
  char pbuf1[MAX_STRING_LENGTH] = {'\0'}, pbuf2[MAX_STRING_LENGTH] = {'\0'},
       pbuf3[MAX_STRING_LENGTH] = {'\0'}, pbuf4[MAX_STRING_LENGTH] = {'\0'};
  char p2buf1[MAX_STRING_LENGTH] = {'\0'}, p2buf2[MAX_STRING_LENGTH] = {'\0'},
       p2buf3[MAX_STRING_LENGTH] = {'\0'}, p2buf4[MAX_STRING_LENGTH] = {'\0'};
  obj_vnum counter;
  obj_rnum realcounter;
  int counter2, spell_count;
  FILE *fp;
  struct obj_data *obj;
  struct extra_descr_data *ex_desc;
  struct obj_special_ability *specab;

#if CIRCLE_UNSIGNED_INDEX
  if (zone_num == NOWHERE || zone_num > top_of_zone_table)
  {
#else
  if (zone_num < 0 || zone_num > top_of_zone_table)
  {
#endif
    log("SYSERR: GenOLC: save_objects: Invalid real zone number %" PRI_IDX ". (0-%" PRI_IDX ")",
        zone_num, top_of_zone_table);
    return FALSE;
  }

  snprintf(filename, sizeof(filename), "%s/%" PRI_IDX ".new", OBJ_PREFIX,
           zone_table[zone_num].number);
  if (!(fp = fopen_restricted(filename, "w+")))
  {
    mudlog(BRF, LVL_IMMORT, TRUE, "SYSERR: OLC: Cannot open objects file %s!", filename);
    return FALSE;
  }
  /* Start running through all objects in this zone. */
  for (counter = genolc_zone_bottom(zone_num); counter <= zone_table[zone_num].top; counter++)
  {
    if ((realcounter = real_object(counter)) != NOTHING)
    {
      if ((obj = &obj_proto[realcounter])->action_description)
      {
        strncpy(buf, obj->action_description, sizeof(buf) - 1);
        strip_cr(buf);
      }
      else
        *buf = '\0';

      fprintf(fp, "#%u\n", GET_OBJ_VNUM(obj));
      fprintf(fp, "%s~\n", convert_from_tabs((obj->name && *obj->name) ? obj->name : "undefined"));
      fprintf(fp, "%s~\n",
              convert_from_tabs((obj->short_description && *obj->short_description)
                                    ? obj->short_description
                                    : "undefined"));
      fprintf(fp, "%s~\n",
              convert_from_tabs((obj->description && *obj->description) ? obj->description
                                                                        : "undefined"));
      fprintf(fp, "%s~\n", convert_from_tabs(buf));

      sprintascii(ebuf1, GET_OBJ_EXTRA(obj)[0]);
      sprintascii(ebuf2, GET_OBJ_EXTRA(obj)[1]);
      sprintascii(ebuf3, GET_OBJ_EXTRA(obj)[2]);
      sprintascii(ebuf4, GET_OBJ_EXTRA(obj)[3]);
      sprintascii(wbuf1, GET_OBJ_WEAR(obj)[0]);
      sprintascii(wbuf2, GET_OBJ_WEAR(obj)[1]);
      sprintascii(wbuf3, GET_OBJ_WEAR(obj)[2]);
      sprintascii(wbuf4, GET_OBJ_WEAR(obj)[3]);
      sprintascii(pbuf1, GET_OBJ_AFFECT(obj)[0]);
      sprintascii(pbuf2, GET_OBJ_AFFECT(obj)[1]);
      sprintascii(pbuf3, GET_OBJ_AFFECT(obj)[2]);
      sprintascii(pbuf4, GET_OBJ_AFFECT(obj)[3]);
      sprintascii(p2buf1, GET_OBJ2_PERM(obj)[0]);
      sprintascii(p2buf2, GET_OBJ2_PERM(obj)[1]);
      sprintascii(p2buf3, GET_OBJ2_PERM(obj)[2]);
      sprintascii(p2buf4, GET_OBJ2_PERM(obj)[3]);

      fprintf(fp,
              "%d %s %s %s %s %s %s %s %s %s %s %s %s %s %s %s %s\n"
              "%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n"
              "%d %d %d %d %d\n",

              GET_OBJ_TYPE(obj), ebuf1, ebuf2, ebuf3, ebuf4, wbuf1, wbuf2, wbuf3, wbuf4, pbuf1,
              pbuf2, pbuf3, pbuf4, p2buf1, p2buf2, p2buf3, p2buf4, GET_OBJ_VAL(obj, 0),
              GET_OBJ_VAL(obj, 1), GET_OBJ_VAL(obj, 2), GET_OBJ_VAL(obj, 3), GET_OBJ_VAL(obj, 4),
              GET_OBJ_VAL(obj, 5), GET_OBJ_VAL(obj, 6), GET_OBJ_VAL(obj, 7), GET_OBJ_VAL(obj, 8),
              GET_OBJ_VAL(obj, 9), GET_OBJ_VAL(obj, 10), GET_OBJ_VAL(obj, 11), GET_OBJ_VAL(obj, 12),
              GET_OBJ_VAL(obj, 13), GET_OBJ_VAL(obj, 14), GET_OBJ_VAL(obj, 15), GET_OBJ_WEIGHT(obj),
              GET_OBJ_COST(obj), GET_OBJ_RENT(obj), GET_OBJ_LEVEL(obj), GET_OBJ_TIMER(obj));

      /* A:  Do we have affects? */
      for (counter2 = 0; counter2 < MAX_OBJ_AFFECT; counter2++)
        if (obj->affected[counter2].modifier)
          fprintf(fp,
                  "A\n"
                  "%d %d %d %d\n",
                  obj->affected[counter2].location, obj->affected[counter2].modifier,
                  obj->affected[counter2].bonus_type, obj->affected[counter2].specific);

      /* B:  Do we have spells? */
      if (obj->sbinfo)
      { /*. Yep, save them too . */
        for (counter2 = 0; counter2 < SPELLBOOK_SIZE; counter2++)
        {
          if (obj->sbinfo[counter2].spellname == 0)
          {
            break;
          }
          fprintf(fp,
                  "B\n"
                  "%d %d\n",
                  obj->sbinfo[counter2].spellname, obj->sbinfo[counter2].pages);
          continue;
        }
      }
      /* C:  Do we have Special Abilities? */
      if (obj->special_abilities)
      { /* Yes, save them too. */
        for (specab = obj->special_abilities; specab != NULL; specab = specab->next)
        {
          fprintf(fp,
                  "C\n"
                  "%d %d %d %d %d %d %d %s\n",
                  specab->ability, specab->level, specab->activation_method, specab->value[0],
                  specab->value[1], specab->value[2], specab->value[3],
                  (specab->command_word && *specab->command_word) ? specab->command_word : "");
        }
      }
      /* E:  Do we have extra descriptions? */
      if (obj->ex_description)
      { /* Yes, save them too. */
        for (ex_desc = obj->ex_description; ex_desc; ex_desc = ex_desc->next)
        {
          /* Sanity check to prevent nasty protection faults. */
          if (!ex_desc->keyword || !ex_desc->description || !*ex_desc->keyword ||
              !*ex_desc->description)
          {
            mudlog(BRF, LVL_IMMORT, TRUE,
                   "SYSERR: OLC: oedit_save_to_disk: "
                   "Corrupt ex_desc!");
            continue;
          }
          strncpy(buf, ex_desc->description, sizeof(buf) - 1);
          strip_cr(buf);
          fprintf(fp,
                  "E\n"
                  "%s~\n"
                  "%s~\n",
                  ex_desc->keyword, buf);
        }
      }

      // G:  object proficiency
      fprintf(fp,
              "G\n"
              "%d\n",
              GET_OBJ_PROF(obj));

      // H:  object material
      fprintf(fp,
              "H\n"
              "%d\n",
              GET_OBJ_MATERIAL(obj));

      // I:  object size
      fprintf(fp,
              "I\n"
              "%d\n",
              GET_OBJ_SIZE(obj));

      // J:  vnum of mob that can receive item
      fprintf(fp,
              "J\n"
              "%d\n",
              (int)obj->mob_recepient); /* NOTHING stays -1 in the file */

      // R: restring identifier
      if (obj->restring_identifier && *obj->restring_identifier)
      {
        fprintf(fp,
                "R\n"
                "%s\n",
                obj->restring_identifier);
      }

      // k: spells that can be activated
      if (obj->activate_spell[ACT_SPELL_LEVEL] > 0 && obj->activate_spell[ACT_SPELL_SPELLNUM] > 0)
      {
        fprintf(fp,
                "K\n"
                "%d %d %d %d %d\n",
                obj->activate_spell[ACT_SPELL_LEVEL], obj->activate_spell[ACT_SPELL_SPELLNUM],
                obj->activate_spell[ACT_SPELL_CURRENT_USES],
                obj->activate_spell[ACT_SPELL_MAX_USES], obj->activate_spell[ACT_SPELL_COOLDOWN]);
      }

      /* S blocks are positional. Preserve gaps before the last occupied slot. */
      spell_count = MAX_WEAPON_SPELLS;
      while (spell_count > 0 && obj->wpn_spells[spell_count - 1].spellnum == 0)
        spell_count--;
      for (counter2 = 0; counter2 < spell_count; counter2++)
      {
        const struct weapon_spells *spell = &obj->wpn_spells[counter2];

        if (spell->spellnum == 0)
          fputs("S\n0 0 0 0\n", fp);
        else
          fprintf(fp, "S\n%d %d %d %d\n", spell->spellnum, spell->level, spell->percent,
                  spell->inCombat);
      }

      /* Z: SpecProc name (persist object spec proc) */
      {
        const char *spname = NULL;

        if (obj_index[realcounter].spec_binding != NULL)
          spname = spec_binding_persisted_name(obj_index[realcounter].spec_binding);
        else if (obj_index[realcounter].func != NULL)
          spname = get_spec_func_name(obj_index[realcounter].func);
        if (spname && *spname)
        {
          fprintf(fp, "Z\n");
          fprintf(fp, "%s\n", spname);
        }
      }

      /* T:  Do we have script(s) attached? */
      script_save_to_disk(fp, obj, OBJ_TRIGGER);
    }
  }

  /* Write the final line, close the file. */
  fprintf(fp, "$~\n");
  snprintf(buf, sizeof(buf), "%s/%" PRI_IDX ".obj", OBJ_PREFIX, zone_table[zone_num].number);
  if (!finish_file_save(fp, filename, buf))
    return FALSE;

  if (in_save_list(zone_table[zone_num].number, SL_OBJ))
    remove_from_save_list(zone_table[zone_num].number, SL_OBJ);
  return TRUE;
}

/* Free all, unconditionally. */
void free_object_strings(struct obj_data *obj)
{
  if (obj->name)
    free(obj->name);
  if (obj->description)
    free(obj->description);
  if (obj->short_description)
    free(obj->short_description);
  if (obj->action_description)
    free(obj->action_description);
  if (obj->ex_description)
    free_ex_descriptions(obj->ex_description);
  /* Free corpse-specific fields */
  if (obj->char_sdesc)
    free(obj->char_sdesc);
  if (obj->arcane_mark)
    free(obj->arcane_mark);
  if (obj->restring_identifier)
    free(obj->restring_identifier);
}

/* For object instances that are not the prototype. */
void free_object_strings_proto(struct obj_data *obj)
{
  int robj_num = GET_OBJ_RNUM(obj);

  if (obj->name && obj->name != obj_proto[robj_num].name)
    free(obj->name);
  if (obj->description && obj->description != obj_proto[robj_num].description)
    free(obj->description);
  if (obj->short_description && obj->short_description != obj_proto[robj_num].short_description)
    free(obj->short_description);
  if (obj->action_description && obj->action_description != obj_proto[robj_num].action_description)
    free(obj->action_description);
  if (obj->ex_description)
  {
    struct extra_descr_data *thised, *plist, *next_one; /* O(horrible) */
    int ok_key, ok_desc, ok_item;
    for (thised = obj->ex_description; thised; thised = next_one)
    {
      next_one = thised->next;
      for (ok_item = ok_key = ok_desc = 1, plist = obj_proto[robj_num].ex_description; plist;
           plist = plist->next)
      {
        if (plist->keyword == thised->keyword)
          ok_key = 0;
        if (plist->description == thised->description)
          ok_desc = 0;
        if (plist == thised)
          ok_item = 0;
      }
      if (thised->keyword && ok_key)
        free(thised->keyword);
      if (thised->description && ok_desc)
        free(thised->description);
      if (ok_item)
        free(thised);
    }
  }
  /* Free corpse-specific fields - corpses should never have prototypes */
  if (obj->char_sdesc)
    free(obj->char_sdesc);
  if (obj->arcane_mark)
    free(obj->arcane_mark);
  if (obj->restring_identifier &&
      obj->restring_identifier != obj_proto[robj_num].restring_identifier)
    free(obj->restring_identifier);
}

/* Free one of an object's strings unless the object still shares it with its
 * prototype. A prototype always owns its own strings. */
void free_object_string(const struct obj_data *obj, char *str)
{
  const struct obj_data *proto;

  if (str == NULL)
    return;
  if (obj_proto != NULL && VALID_OBJ_RNUM(obj))
  {
    proto = &obj_proto[GET_OBJ_RNUM(obj)];
    if (proto != obj && (str == proto->name || str == proto->description ||
                         str == proto->short_description || str == proto->action_description))
      return;
  }
  free(str);
}

static void copy_object_strings(struct obj_data *to, struct obj_data *from)
{
  to->name = from->name ? strdup(from->name) : NULL;
  to->description = from->description ? strdup(from->description) : NULL;
  to->short_description = from->short_description ? strdup(from->short_description) : NULL;
  to->action_description = from->action_description ? strdup(from->action_description) : NULL;
  to->char_sdesc = from->char_sdesc ? strdup(from->char_sdesc) : NULL;
  to->arcane_mark = from->arcane_mark ? strdup(from->arcane_mark) : NULL;
  /* Ensure restring_identifier is deep-copied so prototypes don't share OLC buffers */
  to->restring_identifier = from->restring_identifier ? strdup(from->restring_identifier) : NULL;

  if (from->ex_description)
    copy_ex_descriptions(&to->ex_description, from->ex_description);
  else
    to->ex_description = NULL;
}

int copy_object(struct obj_data *to, struct obj_data *from)
{
  /* An instance may share strings with its prototype. An object with no
   * prototype owns every string it has, and has no entry to compare them with. */
  if (GET_OBJ_RNUM(to) == NOTHING)
    free_object_strings(to);
  else
    free_object_strings_proto(to);
  return copy_object_main(to, from, TRUE);
}

int copy_object_preserve(struct obj_data *to, struct obj_data *from)
{
  return copy_object_main(to, from, FALSE);
}

/* The weight obj_to_obj() adds to a container for what it holds. */
static int contents_weight(const struct obj_data *obj)
{
  const struct obj_data *content;
  int weight = 0;

  if (GET_OBJ_VAL(obj, 0) > 0)
    for (content = obj->contains; content != NULL; content = content->next_content)
      weight += GET_OBJ_WEIGHT(content);
  return weight;
}

/* Carry a change in an object's weight to what holds it, as obj_to_obj(),
 * obj_to_char() and obj_to_bag() count it. Equipment counts for nothing. */
static void change_holder_weight(struct obj_data *obj, int change)
{
  struct obj_data *container;
  struct char_data *ch = NULL;

  if (change == 0)
    return;
  if (obj->in_obj != NULL)
  {
    if (GET_OBJ_VAL(obj->in_obj, 0) <= 0)
      return;
    for (container = obj->in_obj; container != NULL; container = container->in_obj)
    {
      GET_OBJ_WEIGHT(container) += change;
      ch = container->carried_by;
    }
  }
  else if (obj->carried_by != NULL)
    ch = obj->carried_by;
  else if (obj->transfer_bag.kind == DOMAIN_HOLDER_BAG)
    ch = domain_event_world_resolve_character(obj->transfer_bag.entity);
  if (ch != NULL)
    IS_CARRYING_W(ch) += change;
}

/* Write one object over another. The target stays where it is in the world
 * and keeps what only the running game gave it: what holds it and what it
 * holds, its list, hash and registry links, its script, events and transfer
 * state. A live target keeps its rnum, the key of its hash chain. Its weight
 * is the source's own and what the target holds. Strings and lists the
 * objects own are the caller's to settle. */
static void overwrite_object(struct obj_data *to, const struct obj_data *from)
{
  struct obj_data kept = *to;
  int weight = GET_OBJ_WEIGHT(from) - contents_weight(from);

  *to = *from;
  if (kept.object_list_member)
    to->item_number = kept.item_number;
  GET_ID(to) = kept.id;
  IN_ROOM(to) = kept.in_room;
  to->carried_by = kept.carried_by;
  to->worn_by = kept.worn_by;
  to->worn_on = kept.worn_on;
  to->in_obj = kept.in_obj;
  to->contains = kept.contains;
  to->next_content = kept.next_content;
  to->next_gitem = kept.next_gitem;
  to->next = kept.next;
  to->object_list_member = kept.object_list_member;
  to->next_in_hash = kept.next_in_hash;
  to->prev_in_hash = kept.prev_in_hash;
  to->sitting_here = kept.sitting_here;
  SCRIPT(to) = kept.script;
  to->sheath_primary = kept.sheath_primary;
  to->sheath_secondary = kept.sheath_secondary;
  to->sheathed_in = kept.sheathed_in;
  to->trap = kept.trap;
  to->events = kept.events;
  to->event_owner_generation = kept.event_owner_generation;
  to->periodic_event_generation = kept.periodic_event_generation;
  to->transfer_source = kept.transfer_source;
  to->transfer_bag = kept.transfer_bag;
  to->transfer_pending = kept.transfer_pending;
  to->transfer_extracting = kept.transfer_extracting;
  to->transfer_disposed = kept.transfer_disposed;
  to->limb_restore_slot = kept.limb_restore_slot;
  MISSILE_ID(to) = kept.missile_id;
  to->autoproc_next = kept.autoproc_next;
  to->autoproc_prev = kept.autoproc_prev;
  to->autoproc_registered = kept.autoproc_registered;
  to->autoproc_event_handle = kept.autoproc_event_handle;
  to->point_update_next = kept.point_update_next;
  to->point_update_prev = kept.point_update_prev;
  to->point_update_registered = kept.point_update_registered;
  to->rol_loot_sweep_at = kept.rol_loot_sweep_at;
  to->rol_drow_decay_initialized = kept.rol_drow_decay_initialized;
  to->rol_deaths_head_seed_initialized = kept.rol_deaths_head_seed_initialized;
  to->perf_origin_zone_vnum = kept.perf_origin_zone_vnum;
  to->perf_create_reason = kept.perf_create_reason;
  GET_OBJ_WEIGHT(to) = weight + contents_weight(to);
  change_holder_weight(to, GET_OBJ_WEIGHT(to) - GET_OBJ_WEIGHT(&kept));
}

int copy_object_main(struct obj_data *to, struct obj_data *from,
                     int free_object __attribute__((unused)))
{
  overwrite_object(to, from);
  copy_object_strings(to, from);
  point_update_object_sync(to);
  return TRUE;
}

/* Give what a deleted instance holds to its room, its wearer or carrier, or
 * the object around it: the places its holder looks. */
static void delete_object_hand_over(struct obj_data *held, struct obj_data *from,
                                    struct char_data *holder)
{
  if (IN_ROOM(from) != NOWHERE)
    obj_to_room(held, IN_ROOM(from));
  else if (holder != NULL)
    obj_to_char(held, holder);
  else
    obj_to_obj(held, from->in_obj);
}

int delete_object(obj_rnum rnum)
{
  obj_rnum i;
  zone_rnum zone, zrnum;
  struct obj_data *obj, *tmp, *next_obj, *held;
  struct char_data *holder;
  int shop, j, cmd_no;

  if (rnum == NOTHING || rnum > top_of_objt)
    return NOTHING;

  obj = &obj_proto[rnum];

  zrnum = real_zone_by_thing(GET_OBJ_VNUM(obj));

  /* This is something you might want to read about in the logs. */
  log("GenOLC: delete_object: Deleting object #%u (%s).", GET_OBJ_VNUM(obj),
      obj->short_description);

  for (tmp = object_list; tmp; tmp = next_obj)
  {
    next_obj = tmp->next;
    if (tmp->item_number != obj->item_number)
      continue;

    /* What the instance holds, its contents and its sheathed weapons, goes
     * where the instance is: extract_obj() takes it along, as it does from
     * an instance that is nowhere. */
    holder = tmp->worn_by != NULL ? tmp->worn_by : tmp->carried_by;
    if (IN_ROOM(tmp) != NOWHERE || holder != NULL || tmp->in_obj != NULL)
    {
      while (tmp->contains != NULL)
      {
        held = tmp->contains;
        obj_from_obj(held);
        delete_object_hand_over(held, tmp, holder);
      }
      if ((held = tmp->sheath_primary) != NULL)
      {
        obj_from_sheath(held);
        delete_object_hand_over(held, tmp, holder);
      }
      if ((held = tmp->sheath_secondary) != NULL)
      {
        obj_from_sheath(held);
        delete_object_hand_over(held, tmp, holder);
      }
    }
    /* Remove from object_list, etc. - handles weightchanges, and similar. */
    extract_obj(tmp);
  }

  /* Make sure all are removed. */
  assert(obj_index[rnum].number == 0);
  spec_binding_free(&obj_index[rnum].spec_binding);
  spec_effective_binding_free(&obj_index[rnum].effective_binding);

  /* The prototype's strings and triggers go with it. An edit copy can point
   * at its spellbook and abilities, so those are given up, not freed. */
  free_object_strings(obj);
  free_proto_script(&obj->proto_script);

  /* Adjust rnums of all other objects, each onto the hash chain of its new rnum. */
  for (tmp = object_list; tmp; tmp = tmp->next)
    if (GET_OBJ_RNUM(tmp) != NOTHING && GET_OBJ_RNUM(tmp) > rnum)
    {
      remove_obj_from_rnum_hash(tmp);
      GET_OBJ_RNUM(tmp)--;
      add_obj_to_rnum_hash(tmp);
    }

  for (i = rnum; i < top_of_objt; i++)
  {
    obj_index[i] = obj_index[i + 1];
    obj_proto[i] = obj_proto[i + 1];
    obj_proto[i].item_number = i;
  }

  top_of_objt--;
  RECREATE(obj_index, struct index_data, top_of_objt + 1);
  RECREATE(obj_proto, struct obj_data, top_of_objt + 1);

  /* Renumber notice boards. */
  for (j = 0; j < NUM_OF_BOARDS; j++)
    BOARD_RNUM(j) -= (BOARD_RNUM(j) != NOTHING && BOARD_RNUM(j) > rnum);

  /* Renumber shop produce. */
  for (shop = 0; shop <= top_shop; shop++)
    for (j = 0; SHOP_PRODUCT(shop, j) != NOTHING; j++)
      SHOP_PRODUCT(shop, j) -= (SHOP_PRODUCT(shop, j) > rnum);

  /* Renumber zone table. */
  for (zone = 0; zone <= top_of_zone_table; zone++)
  {
    bool zone_touched = false;

    for (cmd_no = 0; ZCMD(zone, cmd_no).command != 'S'; cmd_no++)
    {
      switch (ZCMD(zone, cmd_no).command)
      {
      case 'P':
        if (ZCMD(zone, cmd_no).arg3 == (int)rnum)
        {
          delete_zone_command(&zone_table[zone], cmd_no);
          zone_touched = true;
          cmd_no--;
          break;
        }
        else if (ZCMD(zone, cmd_no).arg3 > (int)rnum)
        {
          ZCMD(zone, cmd_no).arg3--;
          zone_touched = true;
        }
        __attribute__((fallthrough));
      case 'O':
      case 'G':
      case 'E':
        if (ZCMD(zone, cmd_no).arg1 == (int)rnum)
        {
          delete_zone_command(&zone_table[zone], cmd_no);
          zone_touched = true;
          cmd_no--;
        }
        else if (ZCMD(zone, cmd_no).arg1 > (int)rnum)
        {
          ZCMD(zone, cmd_no).arg1--;
          zone_touched = true;
        }
        break;
      case 'R':
        if (ZCMD(zone, cmd_no).arg2 == (int)rnum)
        {
          delete_zone_command(&zone_table[zone], cmd_no);
          zone_touched = true;
          cmd_no--;
        }
        else if (ZCMD(zone, cmd_no).arg2 > (int)rnum)
        {
          ZCMD(zone, cmd_no).arg2--;
          zone_touched = true;
        }
        break;
      default:
        break;
      }
    }

    if (zone_touched)
      add_to_save_list(zone_table[zone].number, SL_ZON);
  }

  if (zrnum != NOWHERE)
    add_to_save_list(zone_table[zrnum].number, SL_OBJ);

  return rnum;
}

/* oset handling, this location should be temporary */
bool oset_alias(struct obj_data *obj, const char *argument)
{
  static const size_t max_len = 64;
  obj_rnum i = GET_OBJ_RNUM(obj);

  skip_spaces_c(&argument);

  if (strlen(argument) > max_len)
    return FALSE;

  if (i != NOWHERE && obj->name && obj->name != obj_proto[i].name)
    free(obj->name);

  obj->name = strdup(argument);

  return TRUE;
}

bool oset_apply(struct obj_data *obj, const char *argument)
{
  int i = 0, apply = -1, location = -1, mod = 0, empty = -1, value;
  char arg[MAX_INPUT_LENGTH] = {'\0'};

  argument = one_argument(argument, arg, sizeof(arg));

  skip_spaces_c(&argument);

  if ((value = parse_int(argument)) == 0)
    return FALSE;

  while (*apply_types[i] != '\n')
  {
    if (is_abbrev(apply_types[i], arg))
    {
      apply = i;
      break;
    }
    i++;
  }

  if (apply == -1)
    return FALSE;

  for (i = 0; i < MAX_OBJ_AFFECT; i++)
  {
    if (obj->affected[i].location == apply)
    {
      location = i;
      mod = obj->affected[i].modifier;
      break;
    }
    else if (obj->affected[i].location == APPLY_NONE && empty == -1)
    {
      empty = i;
    }
  }

  /* No slot already using APPLY_XXX, so use an empty one... if available */
  if (location == -1)
    location = empty;

  /* There is no slot already using our APPLY_XXX type, and no empty slots either */
  if (location == -1)
    return FALSE;

  obj->affected[location].modifier = mod + value;
  obj->affected[location].bonus_type = BONUS_TYPE_UNDEFINED;

  /* Our modifier is set at 0, so lets just clear the apply location so that it may
   * be reused at a later point */
  if (obj->affected[location].modifier != 0)
    obj->affected[location].location = apply;
  else
    obj->affected[location].location = APPLY_NONE;

  return TRUE;
}

bool oset_short_description(struct obj_data *obj, const char *argument)
{
  static const size_t max_len = 64;
  obj_rnum i = GET_OBJ_RNUM(obj);

  skip_spaces_c(&argument);

  if (strlen(argument) > max_len)
    return FALSE;

  if (i != NOWHERE && obj->short_description &&
      obj->short_description != obj_proto[i].short_description)
    free(obj->short_description);

  obj->short_description = strdup(argument);

  return TRUE;
}

bool oset_long_description(struct obj_data *obj, const char *argument)
{
  static const size_t max_len = 128;
  obj_rnum i = GET_OBJ_RNUM(obj);

  skip_spaces_c(&argument);

  if (strlen(argument) > max_len)
    return FALSE;

  if (i != NOWHERE && obj->description && obj->description != obj_proto[i].description)
    free(obj->description);

  obj->description = strdup(argument);

  return TRUE;
}
