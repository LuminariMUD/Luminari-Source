/* Production-linked tests for the materials-and-motes crafting system (crafting_system 2): its boot
 * tables, the equipment project a player builds with the craft command, supply orders, golem
 * construction, material storage, and reforging with the reforge command or a crafting kit. */

#include "CuTest.h"

#include "conf.h"
#include "../../src/core/sysdep.h"
#include "../../src/core/structs.h"
#include "../../src/core/utils.h"
#include "../../src/act/act.h"
#include "../../src/character/feats.h"
#include "../../src/character/talents.h"
#include "../../src/combat/assign_wpn_armor.h"
#include "../../src/config/harvest_vnums.h"
#include "../../src/config/vnums.h"
#include "../../src/core/comm.h"
#include "../../src/core/constants.h"
#include "../../src/core/db.h"
#include "../../src/core/handler.h"
#include "../../src/core/interpreter.h"
#include "../../src/craft/craft.h"
#include "../../src/craft/crafting_new.h"
#include "../../src/craft/crafting_recipes.h"
#include "../../src/craft/crafts.h"
#include "../../src/dgscript/dg_event.h"
#include "../../src/events/activity_manager.h"
#include "../../src/events/domain_event_runtime.h"
#include "../../src/events/domain_event_world.h"
#include "../../src/events/mud_event.h"
#include "../../src/magic/spells.h"
#include "../../src/net/protocol.h"
#include "../../src/obj/shop.h"
#include "../../src/obj/treasure.h"
#include "../../src/quest/quest.h"
#include "../../src/wilderness/resource_system.h"
#include "../../src/wilderness/harvest.h"

#include <string.h>

/** A connected player in a smithy with a forge and a weaponsmith's hammer, plus the weapon
 * prototype that project objects are built from and the prototype for material bundles. */
struct craft_project_fixture
{
  struct room_data room;
  struct zone_data zone;
  struct index_data object_index[2];
  struct obj_data object_proto[2];
  struct obj_data forge;
  struct obj_data hammer;
  struct char_data quartermaster;
  struct char_data ch;
  struct player_special_data specials;
  struct descriptor_data descriptor;

  struct room_data *saved_world;
  room_rnum saved_top_of_world;
  struct zone_data *saved_zone_table;
  zone_rnum saved_top_of_zone_table;
  struct index_data *saved_obj_index;
  struct obj_data *saved_obj_proto;
  obj_rnum saved_top_of_objt;
  struct obj_data *saved_object_list;
};

static void craft_project_reset_output(struct craft_project_fixture *f)
{
  if (f->descriptor.large_outbuf != NULL)
  {
    free(f->descriptor.large_outbuf->text);
    free(f->descriptor.large_outbuf);
    f->descriptor.large_outbuf = NULL;
  }
  f->descriptor.small_outbuf[0] = '\0';
  f->descriptor.output = f->descriptor.small_outbuf;
  f->descriptor.bufptr = 0;
  f->descriptor.bufspace = SMALL_BUFSIZE - 1;
}

static bool craft_project_output_has(struct craft_project_fixture *f, const char *text)
{
  return strstr(f->descriptor.output, text) != NULL;
}

static void craft_project_begin(struct craft_project_fixture *f)
{
  struct char_data *ch = &f->ch;
  int weapon, bundle;

  if (crafting_recipes[CRAFT_RECIPE_WEAPON_LONG_SWORD].object_type != ITEM_WEAPON)
    populate_crafting_recipes();
  if (refining_recipes[REFINE_RECIPE_BRONZE].result[0] != CRAFT_MAT_BRONZE)
    populate_refining_recipes();
  if (!IS_SET(weapon_list[WEAPON_TYPE_LONG_BOW].weaponFlags, WEAPON_FLAG_RANGED))
    load_weapons();

  memset(f, 0, sizeof(*f));
  f->saved_world = world;
  f->saved_top_of_world = top_of_world;
  f->saved_zone_table = zone_table;
  f->saved_top_of_zone_table = top_of_zone_table;
  f->saved_obj_index = obj_index;
  f->saved_obj_proto = obj_proto;
  f->saved_top_of_objt = top_of_objt;
  f->saved_object_list = object_list;

  f->room.number = 1;
  f->room.name = CuMutableString("A smithy");
  f->room.description = CuMutableString("A forge glows here.\r\n");
  f->room.people = &f->ch;
  f->room.contents = &f->forge;
  world = &f->room;
  top_of_world = 0;

  f->zone.number = 0;
  f->zone.bot = 0;
  f->zone.top = MAX(WEAPON_PROTO, ITEM_PROTOTYPE);
  zone_table = &f->zone;
  top_of_zone_table = 0;

  clear_object(&f->forge);
  f->forge.name = CuMutableString("forge");
  SET_OBJ_FLAG(&f->forge, ITEM_CRAFTING_FORGE);
  IN_ROOM(&f->forge) = 0;
  clear_object(&f->hammer);
  GET_OBJ_TYPE(&f->hammer) = ITEM_CRAFTING_TOOL;
  GET_OBJ_VAL(&f->hammer, 0) = ABILITY_CRAFT_WEAPONSMITHING;

  /* Instances share the prototype strings, which free_obj() leaves alone. The index is sorted
   * by vnum for real_object(). */
  weapon = WEAPON_PROTO < ITEM_PROTOTYPE ? 0 : 1;
  bundle = 1 - weapon;
  clear_object(&f->object_proto[weapon]);
  f->object_proto[weapon].item_number = weapon;
  GET_OBJ_TYPE(&f->object_proto[weapon]) = ITEM_WEAPON;
  f->object_proto[weapon].name = CuMutableString("weapon prototype");
  f->object_proto[weapon].short_description = CuMutableString("a weapon prototype");
  f->object_proto[weapon].description = CuMutableString("A weapon prototype lies here.");
  f->object_index[weapon].vnum = WEAPON_PROTO;
  clear_object(&f->object_proto[bundle]);
  f->object_proto[bundle].item_number = bundle;
  f->object_proto[bundle].name = CuMutableString("item prototype");
  f->object_proto[bundle].short_description = CuMutableString("an item prototype");
  f->object_proto[bundle].description = CuMutableString("An item prototype lies here.");
  f->object_index[bundle].vnum = ITEM_PROTOTYPE;
  obj_proto = f->object_proto;
  obj_index = f->object_index;
  top_of_objt = 1;
  object_list = NULL;

  clear_char(ch);
  ch->player_specials = &f->specials;
  ch->player.name = CuMutableString("Crafter");
  GET_LEVEL(ch) = 30;
  IN_ROOM(ch) = 0;
  GET_CRAFT(ch).craft_variant = -1;
  GET_EQ(ch, WEAR_CRAFT_WEAPON_HAMMER) = &f->hammer;
  SET_ABILITY(ch, ABILITY_CRAFT_WEAPONSMITHING, 20);

  f->descriptor.output = f->descriptor.small_outbuf;
  f->descriptor.bufspace = SMALL_BUFSIZE - 1;
  f->descriptor.character = &f->ch;
  f->descriptor.connected = CON_PLAYING;
  f->descriptor.pProtocol = ProtocolCreate();
  f->ch.desc = &f->descriptor;
}

/** Put a quartermaster beside the player, for commands that need one. */
static void craft_project_add_quartermaster(struct craft_project_fixture *f)
{
  clear_char(&f->quartermaster);
  SET_BIT_AR(MOB_FLAGS(&f->quartermaster), MOB_ISNPC);
  SET_BIT_AR(MOB_FLAGS(&f->quartermaster), MOB_QUARTERMASTER);
  f->quartermaster.player.short_descr = CuMutableString("the quartermaster");
  IN_ROOM(&f->quartermaster) = 0;
  f->ch.next_in_room = &f->quartermaster;
}

static void craft_project_end(struct craft_project_fixture *f)
{
  struct char_data *ch = &f->ch;

  while (ch->carrying != NULL)
    extract_obj(ch->carrying);
  GET_EQ(ch, WEAR_CRAFT_WEAPON_HAMMER) = NULL;
  free(GET_CRAFT(ch).keywords);
  free(GET_CRAFT(ch).short_description);
  free(GET_CRAFT(ch).room_description);
  free(GET_CRAFT(ch).ex_description);
  craft_project_reset_output(f);
  ProtocolDestroy(f->descriptor.pProtocol);
  ch->desc = NULL;
  ch->next_in_room = NULL;
  domain_event_world_forget_character(ch);

  world = f->saved_world;
  top_of_world = f->saved_top_of_world;
  zone_table = f->saved_zone_table;
  top_of_zone_table = f->saved_top_of_zone_table;
  obj_index = f->saved_obj_index;
  obj_proto = f->saved_obj_proto;
  top_of_objt = f->saved_top_of_objt;
  object_list = f->saved_object_list;
}

/** Everything a steel long sword needs except motes: type, variant, descriptions and materials. */
static void craft_project_ready_long_sword(struct char_data *ch)
{
  GET_CRAFT(ch).crafting_item_type = CRAFT_TYPE_WEAPON;
  GET_CRAFT(ch).crafting_specific = WEAPON_TYPE_LONG_SWORD;
  GET_CRAFT(ch).crafting_recipe = CRAFT_RECIPE_WEAPON_LONG_SWORD;
  GET_CRAFT(ch).craft_variant = 0;
  GET_CRAFT(ch).keywords = strdup("steel long sword");
  GET_CRAFT(ch).short_description = strdup("a steel long sword");
  GET_CRAFT(ch).room_description = strdup("A steel long sword lies here.");
  GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][0] = CRAFT_MAT_STEEL;
  GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1] = 6;
  GET_CRAFT(ch).materials[CRAFT_GROUP_HIDES][0] = CRAFT_MAT_LOW_GRADE_HIDE;
  GET_CRAFT(ch).materials[CRAFT_GROUP_HIDES][1] = 1;
}

/** A paid +5 enhancement lifts the object about 18 levels, so with no weaponsmithing rank the DC
 * is past any roll. */
static void craft_project_raise_level_past_any_roll(struct char_data *ch)
{
  SET_ABILITY(ch, ABILITY_CRAFT_WEAPONSMITHING, 0);
  GET_CRAFT(ch).enhancement = 5;
  GET_CRAFT(ch).enhancement_motes_required = craft_motes_required(0, 0, 0, 5);
}

/** A held supply order for three long swords (the long sword recipe's first variant). */
static void craft_project_hold_supply_order(struct char_data *ch)
{
  GET_CRAFT(ch).crafting_method = SCMD_NEWCRAFT_SUPPLYORDER;
  GET_CRAFT(ch).crafting_recipe = CRAFT_RECIPE_WEAPON_LONG_SWORD;
  GET_CRAFT(ch).crafting_item_type = ITEM_WEAPON;
  GET_CRAFT(ch).crafting_specific = WEAPON_TYPE_LONG_SWORD;
  GET_CRAFT(ch).craft_variant = 0;
  GET_CRAFT(ch).supply_num_required = 3;
  GET_CRAFT(ch).skill_type = CRAFT_SKILL_WEAPONSMITH;
}

/** A reforgeable, free steel dagger built from the fixture's weapon prototype. */
static struct obj_data *craft_project_reforgeable_dagger(void)
{
  struct obj_data *obj = read_object(WEAPON_PROTO, VIRTUAL);

  if (obj == NULL)
    return NULL;
  GET_OBJ_TYPE(obj) = ITEM_WEAPON;
  set_weapon_object(obj, WEAPON_TYPE_DAGGER);
  GET_OBJ_MATERIAL(obj) = MATERIAL_STEEL;
  GET_OBJ_COST(obj) = 0;
  SET_OBJ_FLAG(obj, ITEM_REFORGEABLE);
  return obj;
}

static int craft_project_live_objects(void)
{
  struct obj_data *obj;
  int count = 0;

  for (obj = object_list; obj != NULL; obj = obj->next)
    count++;
  return count;
}

/** A fresh game-scheduler event backend at a known pulse, for activities that complete later. */
static void craft_project_start_events(void)
{
  event_free_all();
  event_test_select_backend(EVENT_BACKEND_GAME_SCHEDULER);
  pulse = 200U;
  event_init();
}

/** Advance the scheduler by whole seconds. */
static void craft_project_advance_seconds(int seconds)
{
  int i;

  for (i = 0; i < seconds; i++)
  {
    pulse += PASSES_PER_SEC;
    event_test_advance();
  }
}

void Test_craft_materials_sort_and_list_every_material_once(CuTest *tc)
{
  struct craft_project_fixture f;
  int seen[NUM_CRAFT_MATS] = {0};
  int i, material, previous = 0;
  bool ordered = true, complete = true, listed;
  char first[64];

  sort_materials();
  for (i = 1; i < NUM_CRAFT_MATS; i++)
  {
    material = materials_sort_info[i];
    if (material <= CRAFT_MAT_NONE || material >= NUM_CRAFT_MATS)
    {
      complete = false;
      continue;
    }
    seen[material]++;
    if (previous != 0 && strcmp(crafting_materials[previous], crafting_materials[material]) > 0)
      ordered = false;
    previous = material;
  }
  for (i = 1; i < NUM_CRAFT_MATS; i++)
    if (seen[i] != 1)
      complete = false;

  /* The alphabetically first material is listed too. */
  craft_project_begin(&f);
  material = materials_sort_info[1];
  snprintf(first, sizeof(first), "%s",
           material > 0 && material < NUM_CRAFT_MATS ? crafting_materials[material] : "(none)");
  do_list_craft_materials(&f.ch, "", 0, 0);
  listed = craft_project_output_has(&f, first);
  craft_project_end(&f);

  CuAssertTrue(tc, complete);
  CuAssertTrue(tc, ordered);
  CuAssertTrue(tc, listed);
}

void Test_craft_project_cannot_change_while_its_work_runs(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct primary_activity_snapshot snapshot;
  enum domain_event_status runtime;
  int motes, element;
  bool started, refused, kept, shown, stopped, refunded;

  craft_project_begin(&f);
  event_free_all();
  event_init();
  runtime = domain_event_runtime_init();
  craft_project_ready_long_sword(ch);
  GET_CRAFT(ch).enhancement = 1;
  motes = craft_motes_required(0, 0, 0, 1);
  element = get_enhancement_mote_type(ch, CRAFT_TYPE_WEAPON, WEAPON_TYPE_LONG_SWORD);
  GET_CRAFT(ch).enhancement_motes_required = motes;

  newcraft_create(ch, "start");
  started = primary_activity_snapshot(ch, &snapshot) && snapshot.type == PRIMARY_ACTIVITY_CRAFT;
  craft_project_reset_output(&f);
  newcraft_create(ch, "reset motes");
  refused = craft_project_output_has(&f, "cannot change your project");
  kept = GET_CRAFT(ch).enhancement_motes_required == motes && GET_CRAFT_MOTES(ch, element) == 0;
  craft_project_reset_output(&f);
  newcraft_create(ch, "show");
  shown = craft_project_output_has(&f, "Current Craft Project");

  /* Once the work stops, the same command refunds the motes. */
  primary_activity_cancel(ch, PRIMARY_ACTIVITY_END_COMMAND, false);
  stopped = !primary_activity_snapshot(ch, &snapshot);
  newcraft_create(ch, "reset motes");
  refunded = GET_CRAFT(ch).enhancement_motes_required == 0 && GET_CRAFT_MOTES(ch, element) == motes;

  domain_event_runtime_shutdown();
  event_free_all();
  craft_project_end(&f);

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, runtime);
  CuAssertTrue(tc, started);
  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, kept);
  CuAssertTrue(tc, shown);
  CuAssertTrue(tc, stopped);
  CuAssertTrue(tc, refunded);
}

void Test_craft_completion_makes_nothing_from_an_unpaid_project(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool made, reported, kept;
  int objects;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  /* The enhancement is set but its motes are gone. */
  GET_CRAFT(ch).enhancement = 1;

  craft_create_complete(ch);
  made = ch->carrying != NULL;
  reported = craft_project_output_has(&f, "no longer complete");
  kept = GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1] == 6;
  objects = craft_project_live_objects();
  craft_project_end(&f);

  CuAssertTrue(tc, !made);
  CuAssertTrue(tc, reported);
  CuAssertTrue(tc, kept);
  CuAssertIntEquals(tc, 0, objects);
}

void Test_craft_show_and_failed_completion_release_their_objects(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int after_show, live_after_show, after_failure, live_after_failure;
  bool shown, failed;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);

  show_current_craft(ch);
  shown = craft_project_output_has(&f, "Project DC");
  after_show = craft_project_live_objects();
  live_after_show = f.object_index[0].number + f.object_index[1].number;

  /* A DC no roll reaches fails the check at completion. */
  craft_project_raise_level_past_any_roll(ch);
  craft_project_reset_output(&f);
  craft_create_complete(ch);
  failed = craft_project_output_has(&f, "don't have the skill") && ch->carrying == NULL;
  after_failure = craft_project_live_objects();
  live_after_failure = f.object_index[0].number + f.object_index[1].number;
  craft_project_end(&f);

  CuAssertTrue(tc, shown);
  CuAssertIntEquals(tc, 0, after_show);
  CuAssertIntEquals(tc, 0, live_after_show);
  CuAssertTrue(tc, failed);
  CuAssertIntEquals(tc, 0, after_failure);
  CuAssertIntEquals(tc, 0, live_after_failure);
}

void Test_craft_colors_validate_visible_words_and_keep_previous_text(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool kept_keywords, kept_short, kept_room;

  craft_project_begin(&f);
  GET_CRAFT_MAT(ch, CRAFT_MAT_ASH_WOOD) = 4;
  do_craft(ch, "itemtype instrument", 0, 0);
  do_craft(ch, "specifictype lyre", 0, 0);
  do_craft(ch, "variant lyre", 0, 0);
  do_craft(ch, "materials add ash wood", 0, 0);
  do_craft(ch, "keywords ash lyre", 0, 0);
  do_craft(ch, "shortdesc an @Ra@nsh lyre @@ dawn", 0, 0);
  do_craft(ch, "roomdesc An ash lyre lies here.", 0, 0);

  do_craft(ch, "keywords @Rash lyre", 0, 0);
  do_craft(ch, "shortdesc an ash lyre@", 0, 0);
  do_craft(ch, "shortdesc an ash @!lyre", 0, 0);
  /* The 'a' in @ash is a color code and cannot count toward the material. */
  do_craft(ch, "shortdesc an @ash lyre", 0, 0);
  do_craft(ch, "roomdesc An @[F999]ash lyre.", 0, 0);
  do_craft(ch, "roomdesc An ash @lyre.", 0, 0);

  kept_keywords = !strcmp(GET_CRAFT(ch).keywords, "ash lyre");
  kept_short = !strcmp(GET_CRAFT(ch).short_description, "an \tRa\tnsh lyre @@ dawn");
  kept_room = !strcmp(GET_CRAFT(ch).room_description, "An ash lyre lies here.");
  craft_project_end(&f);

  CuAssertTrue(tc, kept_keywords);
  CuAssertTrue(tc, kept_short);
  CuAssertTrue(tc, kept_room);
}

void Test_craft_pauldron_without_a_mold_completes_and_round_trips(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct primary_activity_snapshot snapshot;
  struct obj_data *obj, *loaded = NULL;
  obj_save_data *record;
  FILE *file;
  const int level = 11;
  int seconds, roll, crit;
  unsigned int seed = 0;
  enum domain_event_status runtime;
  bool shown, checked, started, created, wrote = false, persisted = false;

  craft_project_begin(&f);
  craft_project_start_events();
  runtime = domain_event_runtime_init();
  SET_OBJ_FLAG(&f.forge, ITEM_CRAFTING_LOOM);
  GET_OBJ_VAL(&f.hammer, 0) = ABILITY_CRAFT_TAILORING;
  GET_EQ(ch, WEAR_CRAFT_WEAPON_HAMMER) = NULL;
  GET_EQ(ch, WEAR_CRAFT_NEEDLE) = &f.hammer;
  SET_ABILITY(ch, ABILITY_CRAFT_TAILORING, 40);
  GET_CRAFT_MAT(ch, CRAFT_MAT_ALCHEMAL_SILVER) = 4;
  GET_CRAFT_MOTES(ch, CRAFTING_MOTE_FIRE) = 16;

  do_craft(ch, "itemtype misc", 0, 0);
  do_craft(ch, "specifictype pauldrons", 0, 0);
  do_craft(ch, "variant pauldron", 0, 0);
  do_craft(ch, "materials add alchemical silver", 0, 0);
  do_craft(ch, "keywords alchemical silver pauldron wings", 0, 0);
  do_craft(ch, "shortdesc @Can alchemical @Wsilver paul@Ydron", 0, 0);
  do_craft(ch, "roomdesc An @[F123]alchemical silver@n pauldron lies here.", 0, 0);
  GET_CRAFT(ch).ex_description = strdup("A pair of silvery angel's wings.");
  do_craft(ch, "bonuses 1 hp-regen enhancement 3", 0, 0);
  do_craft(ch, "bonuses 2 max-hp enhancement 30", 0, 0);
  do_craft(ch, "motes add 1", 0, 0);
  do_craft(ch, "motes add 2", 0, 0);

  craft_project_reset_output(&f);
  do_craft(ch, "show", 0, 0);
  shown = craft_project_output_has(&f, "4 alchemical silver allocated (-5 level adjustment)") &&
          craft_project_output_has(&f, "Skill Required: tailoring") &&
          craft_project_output_has(&f, "This craft is ready to begin") &&
          craft_project_output_has(&f, "Project DC    : 21.") &&
          craft_project_output_has(&f, "Object Level  : 11.") && craft_project_live_objects() == 0;
  craft_project_reset_output(&f);
  do_craft(ch, "check", 0, 0);
  checked = craft_project_output_has(&f, "This craft is ready to begin");
  craft_project_reset_output(&f);
  do_craft(ch, "start", 0, 0);
  started = primary_activity_snapshot(ch, &snapshot) && snapshot.type == PRIMARY_ACTIVITY_CRAFT &&
            craft_project_output_has(&f, "You begin creating") && craft_project_live_objects() == 0;

  if (started)
  {
    seconds = GET_CRAFT(ch).craft_duration;
    /* Pick a successful noncritical roll so this test can also verify the exact bonus values. */
    do
    {
      circle_srandom(++seed);
      roll = d20(ch);
      crit = rand_number(1, 100);
    } while (roll < 2 || roll > 19 || crit <= 5);
    circle_srandom(seed);
    craft_project_advance_seconds(seconds);
  }

  obj = ch->carrying;
  created = obj != NULL && GET_OBJ_VNUM(obj) == ITEM_PROTOTYPE && GET_OBJ_TYPE(obj) == ITEM_WORN &&
            CAN_WEAR(obj, ITEM_WEAR_TAKE) && CAN_WEAR(obj, ITEM_WEAR_SHOULDERS) &&
            GET_OBJ_LEVEL(obj) == level && GET_OBJ_MATERIAL(obj) == MATERIAL_ALCHEMAL_SILVER &&
            obj->affected[0].location == APPLY_HP_REGEN && obj->affected[0].modifier == 3 &&
            obj->affected[1].location == APPLY_HIT && obj->affected[1].modifier == 30 &&
            !primary_activity_snapshot(ch, &snapshot) &&
            GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_NONE &&
            GET_CRAFT_MAT(ch, CRAFT_MAT_ALCHEMAL_SILVER) == 0 &&
            GET_CRAFT_MOTES(ch, CRAFTING_MOTE_FIRE) == 0;

  if (obj != NULL && (file = tmpfile()) != NULL)
  {
    wrote = test_objsave_save_obj_record(obj, ch, file, 0) == 1;
    record = fseek(file, 0, SEEK_SET) == 0 ? objsave_parse_objects(file) : NULL;
    fclose(file);
    if (record != NULL)
      loaded = record->obj;
    persisted =
        loaded != NULL && GET_OBJ_TYPE(loaded) == ITEM_WORN &&
        CAN_WEAR(loaded, ITEM_WEAR_SHOULDERS) && GET_OBJ_LEVEL(loaded) == level &&
        GET_OBJ_MATERIAL(loaded) == MATERIAL_ALCHEMAL_SILVER && loaded->affected[0].modifier == 3 &&
        loaded->affected[1].modifier == 30 &&
        strcmp(loaded->name, "alchemical silver pauldron wings") == 0 &&
        strcmp(loaded->short_description, "\tCan alchemical \tWsilver paul\tYdron\tn") == 0 &&
        strcmp(loaded->description, "An \t[F123]alchemical silver\tn pauldron lies here.") == 0 &&
        loaded->ex_description != NULL &&
        strstr(loaded->ex_description->description, "silvery angel's wings") != NULL;
    while (record != NULL)
    {
      obj_save_data *next = record->next;

      if (record->obj != NULL)
        extract_obj(record->obj);
      free(record);
      record = next;
    }
  }

  domain_event_runtime_shutdown();
  event_free_all();
  craft_project_end(&f);

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, runtime);
  CuAssertTrue(tc, shown);
  CuAssertTrue(tc, checked);
  CuAssertTrue(tc, started);
  CuAssertTrue(tc, created);
  CuAssertTrue(tc, wrote);
  CuAssertTrue(tc, persisted);
}

void Test_craft_mote_coverage_for_all_selectable_applies(CuTest *tc)
{
  int location, skill, mote;

  /* Held items permit every otherwise valid apply. Skills have their own selector. */
  for (location = 1; location < NUM_APPLIES; location++)
  {
    if (!is_valid_apply(location) || location == APPLY_FEAT || location == APPLY_SKILL ||
        get_gear_bonus_amount_by_level(location, 30) <= 0)
      continue;
    mote = crafting_mote_by_bonus_location(location, 0, BONUS_TYPE_ENHANCEMENT);
    CuAssert(tc, apply_types[location],
             mote > CRAFTING_MOTE_NONE && mote < NUM_CRAFT_MOTES && *crafting_motes[mote]);
  }
  for (skill = START_GENERAL_ABILITIES; skill <= NUM_ABILITIES; skill++)
  {
    if (!is_valid_craft_ability(skill))
      continue;
    mote = crafting_mote_by_bonus_location(APPLY_SKILL, skill, BONUS_TYPE_ENHANCEMENT);
    CuAssert(tc, ability_names[skill],
             mote > CRAFTING_MOTE_NONE && mote < NUM_CRAFT_MOTES && *crafting_motes[mote]);
  }
  CuAssertIntEquals(tc, CRAFTING_MOTE_FIRE,
                    crafting_mote_by_bonus_location(APPLY_AC_NEW, 0, BONUS_TYPE_DEFLECTION));
  CuAssertIntEquals(tc, CRAFTING_MOTE_EARTH,
                    crafting_mote_by_bonus_location(APPLY_AC_NEW, 0, BONUS_TYPE_NATURALARMOR));
}

void Test_craft_mote_harvest_funding_refunds_and_completion(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int mote, subtype;
  unsigned int seed = 0;

  craft_project_begin(&f);
  if (armor_list[SPEC_ARMOR_TYPE_CHAINMAIL_HEAD].name == NULL)
    load_armor();
  craft_project_ready_long_sword(ch);
  SET_ABILITY(ch, ABILITY_CRAFT_WEAPONSMITHING, 40);
  for (mote = 1; mote < NUM_CRAFT_MOTES; mote++)
  {
    craft_project_reset_output(&f);
    do_motes(ch, crafting_motes[mote], 0, 0);
    CuAssert(tc, crafting_motes[mote],
             craft_project_output_has(&f, "  harvest ") ||
                 craft_project_output_has(&f, "  mine crystal"));
    for (subtype = 0; subtype < NUM_CRYSTAL_SUBTYPES; subtype++)
      if (wilderness_harvest_mote(RESOURCE_CRYSTAL, subtype) == mote)
        CuAssertTrue(
            tc, craft_project_output_has(&f, get_material_subtype_name(RESOURCE_CRYSTAL, subtype)));
  }
  craft_project_reset_output(&f);
  do_motes(ch, "earth", 0, 0);
  CuAssertTrue(tc, craft_project_output_has(&f, "harvest clay"));
  CuAssertTrue(tc, craft_project_output_has(&f, "Armor-Class (Enhancement)"));
  CuAssertTrue(tc, craft_project_output_has(&f, "Skill-Bonus (mining)"));

  do_craft(ch, "bonuses 1 armor-class enhancement 6", 0, 0);
  craft_project_reset_output(&f);
  do_craft(ch, "show", 0, 0);
  CuAssertTrue(tc, craft_project_output_has(&f, "0/25 earth motes required"));
  do_craft(ch, "check", 0, 0);
  CuAssertTrue(tc, craft_project_output_has(&f, "slot 1 requires 25 earth motes"));
  do_craft(ch, "motes add 1", 0, 0);
  CuAssertIntEquals(tc, 0, GET_CRAFT(ch).motes_required[0]);
  CuAssertIntEquals(
      tc, 5,
      award_wilderness_harvest(ch, RESOURCE_CLAY, CLAY_COMMON, MATERIAL_QUALITY_LEGENDARY, 5));
  do_craft(ch, "motes add 1", 0, 0);
  CuAssertIntEquals(tc, 25, GET_CRAFT(ch).motes_required[0]);
  CuAssertIntEquals(tc, 0, GET_CRAFT_MOTES(ch, CRAFTING_MOTE_EARTH));
  do_craft(ch, "motes remove 1", 0, 0);
  CuAssertIntEquals(tc, 25, GET_CRAFT_MOTES(ch, CRAFTING_MOTE_EARTH));

  do_craft(ch, "bonuses 2 skill-bonus enhancement 1", 0, 0);
  CuAssertIntEquals(tc, APPLY_NONE, GET_CRAFT(ch).affected[1].location);
  GET_CRAFT(ch).affected[1] = (struct obj_affected_type){APPLY_SKILL, 1, BONUS_TYPE_ENHANCEMENT, 0};
  craft_project_reset_output(&f);
  do_craft(ch, "show", 0, 0);
  CuAssertTrue(tc, craft_project_output_has(&f, "craft bonuses 2 reset"));
  CuAssertTrue(tc, !craft_project_output_has(&f, " s required"));
  do_craft(ch, "bonuses 2 reset", 0, 0);
  do_craft(ch, "bonuses 2 skill-bonus enhancement 1 mining", 0, 0);
  do_craft(ch, "motes add 2", 0, 0);
  CuAssertIntEquals(tc, 22, GET_CRAFT_MOTES(ch, CRAFTING_MOTE_EARTH));
  do_craft(ch, "bonuses 2 reset", 0, 0);
  CuAssertIntEquals(tc, 25, GET_CRAFT_MOTES(ch, CRAFTING_MOTE_EARTH));

  do_craft(ch, "motes add 1", 0, 0);
  CuAssertTrue(tc, is_craft_ready(ch, FALSE));
  do
    circle_srandom(++seed);
  while (d20(ch) == 1 || rand_number(1, 100) <= 5);
  circle_srandom(seed);
  craft_create_complete(ch);
  CuAssertPtrNotNull(tc, ch->carrying);
  CuAssertIntEquals(tc, APPLY_AC_NEW, ch->carrying->affected[0].location);
  CuAssertIntEquals(tc, 6, ch->carrying->affected[0].modifier);
  CuAssertIntEquals(tc, 0, GET_CRAFT_MOTES(ch, CRAFTING_MOTE_EARTH));
  craft_project_end(&f);
}

void Test_craft_armor_class_apply_caps_selection_saved_projects_and_criticals(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_affected_type *slot, *base;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  SET_ABILITY(ch, ABILITY_CRAFT_WEAPONSMITHING, 40);
  slot = &GET_CRAFT(ch).affected[0];
  base = &f.object_proto[real_object(WEAPON_PROTO)].affected[0];

  do_craft(ch, "bonuses 1 armor-class enhancement 7", 0, 0);
  CuAssertIntEquals(tc, APPLY_NONE, slot->location);
  CuAssertTrue(tc, craft_project_output_has(&f, "(Enhancement) is 6"));
  do_craft(ch, "bonuses 1 armor-class enhancement 6", 0, 0);
  CuAssertIntEquals(tc, 6, slot->modifier);

  /* Previously funded +10 projects and inherited template bonuses cannot bypass the cap. */
  slot->modifier = 10;
  GET_CRAFT(ch).motes_required[0] =
      craft_motes_required(APPLY_AC_NEW, 10, BONUS_TYPE_ENHANCEMENT, 0);
  craft_create_complete(ch);
  CuAssertTrue(tc, ch->carrying == NULL);
  CuAssertTrue(tc, craft_project_output_has(&f, "Armor Class exceeds +6"));
  do_craft(ch, "bonuses 1 reset", 0, 0);
  *base = (struct obj_affected_type){APPLY_AC_NEW, 7, BONUS_TYPE_ENHANCEMENT, 0};
  CuAssertTrue(tc, !is_craft_ready(ch, FALSE));
  CuAssertIntEquals(tc, 7, base->modifier);
  base->modifier = 6;
  base[2] = (struct obj_affected_type){APPLY_STR, 1, BONUS_TYPE_ENHANCEMENT, 0};

  do_craft(ch, "bonuses 2 armor-class deflection 6", 0, 0);
  CuAssertIntEquals(tc, APPLY_NONE, GET_CRAFT(ch).affected[1].location);
  /* Restored player slots must obey the selection limit even when fully funded. */
  *slot = (struct obj_affected_type){APPLY_AC_NEW, 6, BONUS_TYPE_DEFLECTION, 0};
  GET_CRAFT_MOTES(ch, CRAFTING_MOTE_FIRE) = 100;
  do_craft(ch, "motes add 1", 0, 0);
  CuAssertIntEquals(tc, 0, GET_CRAFT(ch).motes_required[0]);
  GET_CRAFT(ch).motes_required[0] = craft_motes_required(APPLY_AC_NEW, 6, BONUS_TYPE_DEFLECTION, 0);
  GET_CRAFT_MOTES(ch, CRAFTING_MOTE_FIRE) -= GET_CRAFT(ch).motes_required[0];
  CuAssertTrue(tc, !is_craft_ready(ch, FALSE));
  craft_create_complete(ch);
  CuAssertTrue(tc, ch->carrying == NULL);
  do_craft(ch, "bonuses 1 reset", 0, 0);
  CuAssertIntEquals(tc, 100, GET_CRAFT_MOTES(ch, CRAFTING_MOTE_FIRE));

  do_craft(ch, "bonuses 2 armor-class deflection 5", 0, 0);
  CuAssertIntEquals(tc, 5, GET_CRAFT(ch).affected[1].modifier);
  GET_CRAFT_MOTES(ch, CRAFTING_MOTE_FIRE) = 100;
  do_craft(ch, "motes add 2", 0, 0);
  CuAssertTrue(tc, is_craft_ready(ch, FALSE));

  /* Roll 18, critical 4, then 16/24/27 improve only the two AC applies. The next
   * critical (3) must fall back to Strength since both AC applies are capped. */
  circle_srandom(93251);
  craft_create_complete(ch);
  CuAssertPtrNotNull(tc, ch->carrying);
  CuAssertIntEquals(tc, 7, ch->carrying->affected[0].modifier);
  CuAssertIntEquals(tc, 7, ch->carrying->affected[1].modifier);
  CuAssertIntEquals(tc, 3, ch->carrying->affected[2].modifier);
  CuAssertTrue(tc, craft_project_output_has(&f, "CRITICAL SUCCESS x2"));
  craft_project_end(&f);

  CuAssertIntEquals(tc, 6, adjust_bonus_value(APPLY_AC_NEW, 10));
  CuAssertIntEquals(tc, 10, adjust_bonus_value(APPLY_STR, 10));
}

void Test_craft_stacking_bonuses_are_blocked_and_refundable(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct primary_activity_snapshot snapshot;
  struct obj_affected_type *slot, *prototype;
  int type, motes, before;
  char command[128];

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  SET_ABILITY(ch, ABILITY_CRAFT_WEAPONSMITHING, 40);
  slot = &GET_CRAFT(ch).affected[2];
  prototype = &f.object_proto[real_object(WEAPON_PROTO)].affected[2];

  for (type = 0; type < NUM_BONUS_TYPES; type++)
  {
    if (!BONUS_TYPE_STACKS(type))
      continue;
    snprintf(command, sizeof(command), "bonuses 3 armor-class %s 1", bonus_types[type]);
    do_craft(ch, command, 0, 0);
    CuAssertIntEquals(tc, APPLY_NONE, slot->location);

    /* A previously funded project must pass the same checks at completion. */
    *slot = (struct obj_affected_type){APPLY_STR, 1, type, 0};
    motes = craft_motes_required(APPLY_STR, 1, type, 0);
    GET_CRAFT_MOTES(ch, CRAFTING_MOTE_FIRE) = motes;
    do_craft(ch, "motes add 3", 0, 0);
    CuAssertIntEquals(tc, 0, GET_CRAFT(ch).motes_required[2]);
    GET_CRAFT(ch).motes_required[2] = motes;
    craft_project_reset_output(&f);
    do_craft(ch, "show", 0, 0);
    CuAssertTrue(tc, craft_project_output_has(&f, "craft bonuses 3 reset"));
    CuAssertTrue(tc, !is_craft_ready(ch, false));
    do_craft(ch, "start", 0, 0);
    CuAssertTrue(tc, !primary_activity_snapshot(ch, &snapshot));
    craft_create_complete(ch);
    CuAssertTrue(tc, ch->carrying == NULL);
    before = GET_CRAFT_MOTES(ch, CRAFTING_MOTE_FIRE);
    do_craft(ch, "bonuses 3 reset", 0, 0);
    CuAssertIntEquals(tc, before + motes, GET_CRAFT_MOTES(ch, CRAFTING_MOTE_FIRE));
    CuAssertTrue(tc, is_craft_ready(ch, false));
  }

  do_craft(ch, "bonuses 3 strength univ 1", 0, 0);
  CuAssertIntEquals(tc, APPLY_NONE, slot->location);
  *prototype = (struct obj_affected_type){APPLY_STR, 1, BONUS_TYPE_UNIVERSAL, 0};
  CuAssertTrue(tc, !is_craft_ready(ch, false));
  CuAssertIntEquals(tc, BONUS_TYPE_UNIVERSAL, prototype->bonus_type);
  do_craft(ch, "bonuses 3 armor-class deflection 1", 0, 0);
  CuAssertIntEquals(tc, BONUS_TYPE_DEFLECTION, slot->bonus_type);
  do_craft(ch, "bonuses 3 reset", 0, 0);
  do_craft(ch, "bonuses 3 armor-class natural 1", 0, 0);
  CuAssertIntEquals(tc, BONUS_TYPE_NATURALARMOR, slot->bonus_type);
  craft_project_end(&f);
}

void Test_random_gear_uses_nonstacking_bonuses(CuTest *tc)
{
  struct obj_data obj = {0};
  int i, j, generated = 0;

  SET_BIT_AR(GET_OBJ_WEAR(&obj), ITEM_WEAR_FINGER);
  for (i = 0; i < 64; i++)
  {
    memset(obj.affected, 0, sizeof(obj.affected));
    assign_random_bonuses(&obj, 30, MAX_OBJ_AFFECT);
    for (j = 0; j < MAX_OBJ_AFFECT; j++)
    {
      if (obj.affected[j].location == APPLY_NONE)
        continue;
      generated++;
      CuAssertTrue(tc, !BONUS_TYPE_STACKS(obj.affected[j].bonus_type));
    }
  }
  CuAssertTrue(tc, generated > 0);
}

void Test_craft_feat_grants_are_disabled_for_new_and_saved_projects(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct primary_activity_snapshot snapshot;
  struct obj_affected_type feat = {APPLY_FEAT, 1, BONUS_TYPE_UNIVERSAL, FEAT_TOUGHNESS};
  bool zero_refused, abbrev_refused, funding_refused, hidden, shown, checked, blocked, no_item,
      reset, template_refused;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  SET_ABILITY(ch, ABILITY_CRAFT_WEAPONSMITHING, 40);

  do_craft(ch, "bonuses 3 grant-feat universal 0", 0, 0);
  zero_refused = craft_project_output_has(&f, "Feat grants are disabled") &&
                 GET_CRAFT(ch).affected[2].location == APPLY_NONE;
  craft_project_reset_output(&f);
  do_craft(ch, "bonuses 3 grant-f universal 1 toughness", 0, 0);
  abbrev_refused = craft_project_output_has(&f, "Feat grants are disabled") &&
                   GET_CRAFT(ch).affected[2].location == APPLY_NONE;
  craft_project_reset_output(&f);
  do_craftbonuses(ch, "", 0, 0);
  hidden = !craft_project_output_has(&f, "Grant-Feat") && craft_project_output_has(&f, "Strength");

  GET_CRAFT(ch).affected[2] = feat;
  craft_project_reset_output(&f);
  do_craft(ch, "motes add 3", 0, 0);
  funding_refused = craft_project_output_has(&f, "Feat grants are disabled") &&
                    GET_CRAFT(ch).motes_required[2] == 0;
  GET_CRAFT(ch).motes_required[2] = craft_motes_required(APPLY_FEAT, 1, BONUS_TYPE_UNIVERSAL, 0);
  craft_project_reset_output(&f);
  do_craft(ch, "show", 0, 0);
  shown = craft_project_output_has(&f, "Grant-Feat is disabled") &&
          craft_project_output_has(&f, "not yet ready");
  craft_project_reset_output(&f);
  do_craft(ch, "check", 0, 0);
  checked = craft_project_output_has(&f, "Clear slot 3 with 'craft bonuses 3 reset'") &&
            craft_project_output_has(&f, "not yet ready");
  craft_project_reset_output(&f);
  do_craft(ch, "start", 0, 0);
  blocked = craft_project_output_has(&f, "Feat grants are disabled") &&
            !primary_activity_snapshot(ch, &snapshot);
  craft_create_complete(ch);
  no_item = craft_project_live_objects() == 0 && ch->carrying == NULL &&
            GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1] == 6;

  do_craft(ch, "bonuses 3 reset", 0, 0);
  reset = GET_CRAFT(ch).affected[2].location == APPLY_NONE &&
          GET_CRAFT(ch).motes_required[2] == 0 && is_craft_ready(ch, false);

  f.object_proto[real_object(WEAPON_PROTO)].affected[2] = feat;
  craft_project_reset_output(&f);
  do_craft(ch, "check", 0, 0);
  template_refused = craft_project_output_has(&f, "crafting template grants a feat") &&
                     craft_project_output_has(&f, "not yet ready");
  craft_project_end(&f);

  CuAssertTrue(tc, zero_refused);
  CuAssertTrue(tc, abbrev_refused);
  CuAssertTrue(tc, funding_refused);
  CuAssertTrue(tc, hidden);
  CuAssertTrue(tc, shown);
  CuAssertTrue(tc, checked);
  CuAssertTrue(tc, blocked);
  CuAssertTrue(tc, no_item);
  CuAssertTrue(tc, reset);
  CuAssertTrue(tc, template_refused);
}

void Test_craft_readiness_reports_missing_carrier_and_preserves_the_project(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct primary_activity_snapshot snapshot;
  bool shown, checked, refused, kept;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  /* Only the generic item carrier is loaded. A weapon still needs its weapon carrier. */
  f.object_index[real_object(WEAPON_PROTO)].vnum = ITEM_PROTOTYPE;

  do_craft(ch, "show", 0, 0);
  shown =
      craft_project_output_has(&f, "not yet ready") && !craft_project_output_has(&f, "Project DC");
  craft_project_reset_output(&f);
  do_craft(ch, "check", 0, 0);
  checked = craft_project_output_has(&f, "crafting template is unavailable") &&
            craft_project_output_has(&f, "not yet ready");
  craft_project_reset_output(&f);
  do_craft(ch, "start", 0, 0);
  refused = craft_project_output_has(&f, "crafting template is unavailable") &&
            !primary_activity_snapshot(ch, &snapshot);
  kept = craft_project_live_objects() == 0 && GET_CRAFT(ch).craft_duration == 0 &&
         GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1] == 6 &&
         GET_CRAFT(ch).crafting_recipe == CRAFT_RECIPE_WEAPON_LONG_SWORD;
  craft_project_end(&f);

  CuAssertTrue(tc, shown);
  CuAssertTrue(tc, checked);
  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, kept);
}

void Test_craft_instrument_without_a_template_uses_the_generic_carrier(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *obj;
  bool ready, made;

  craft_project_begin(&f);
  SET_OBJ_FLAG(&f.forge, ITEM_CRAFTING_CARPENTRY_TABLE);
  SET_ABILITY(ch, ABILITY_CRAFT_WOODWORKING, 40);
  GET_CRAFT_MAT(ch, CRAFT_MAT_ASH_WOOD) = 4;
  GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL) = 1;

  do_craft(ch, "itemtype instrument", 0, 0);
  do_craft(ch, "specifictype lyre", 0, 0);
  do_craft(ch, "variant lyre", 0, 0);
  do_craft(ch, "materials add ash wood", 0, 0);
  do_craft(ch, "materials add steel", 0, 0);
  do_craft(ch, "keywords ash lyre", 0, 0);
  do_craft(ch, "shortdesc an ash lyre", 0, 0);
  do_craft(ch, "roomdesc An ash lyre lies here.", 0, 0);
  ready = is_craft_ready(ch, FALSE);

  circle_srandom(1);
  craft_create_complete(ch);
  obj = ch->carrying;
  made = obj != NULL && GET_OBJ_VNUM(obj) == ITEM_PROTOTYPE &&
         GET_OBJ_TYPE(obj) == ITEM_INSTRUMENT && CAN_WEAR(obj, ITEM_WEAR_TAKE) &&
         CAN_WEAR(obj, ITEM_WEAR_INSTRUMENT) &&
         GET_OBJ_VAL(obj, INSTRUMENT_VALUE_TYPE) == INSTRUMENT_LYRE &&
         GET_OBJ_VAL(obj, INSTRUMENT_VALUE_BREAKABILITY) == INSTRUMENT_BREAKABILITY_DEFAULT;
  craft_project_end(&f);

  CuAssertTrue(tc, ready);
  CuAssertTrue(tc, made);
}

void Test_craft_released_materials_forfeit_efficient_savings(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool metal_cleared, hide_kept, refunded, all_cleared;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  GET_CRAFT(ch).efficient_saved_materials[CRAFT_GROUP_HARD_METALS][0] = CRAFT_MAT_STEEL;
  GET_CRAFT(ch).efficient_saved_materials[CRAFT_GROUP_HARD_METALS][1] = 3;
  GET_CRAFT(ch).efficient_saved_materials[CRAFT_GROUP_HIDES][0] = CRAFT_MAT_LOW_GRADE_HIDE;
  GET_CRAFT(ch).efficient_saved_materials[CRAFT_GROUP_HIDES][1] = 1;

  newcraft_create(ch, "materials remove steel");
  metal_cleared = GET_CRAFT(ch).efficient_saved_materials[CRAFT_GROUP_HARD_METALS][1] == 0;
  hide_kept = GET_CRAFT(ch).efficient_saved_materials[CRAFT_GROUP_HIDES][1] == 1;
  refunded = GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL) == 6;
  newcraft_create(ch, "reset");
  all_cleared = GET_CRAFT(ch).efficient_saved_materials[CRAFT_GROUP_HIDES][1] == 0;
  craft_project_end(&f);

  CuAssertTrue(tc, metal_cleared);
  CuAssertTrue(tc, hide_kept);
  CuAssertTrue(tc, refunded);
  CuAssertTrue(tc, all_cleared);
}

void Test_craft_efficient_talent_uses_the_recipe_skill_from_the_start(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool saved;

  craft_project_begin(&f);
  GET_CRAFT(ch).crafting_item_type = CRAFT_TYPE_WEAPON;
  GET_CRAFT(ch).crafting_specific = WEAPON_TYPE_LONG_SWORD;
  GET_CRAFT(ch).crafting_recipe = CRAFT_RECIPE_WEAPON_LONG_SWORD;
  GET_CRAFT(ch).craft_variant = 0;
  GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL) = 6;
  /* 34 ranks is a 102% chance, and no show has recorded a skill yet. */
  f.specials.saved.talent_ranks[TALENT_EFFICIENT_WEAPONSMITHING] = 34;

  newcraft_create(ch, "materials add steel");
  saved = GET_CRAFT(ch).efficient_saved_materials[CRAFT_GROUP_HARD_METALS][0] == CRAFT_MAT_STEEL &&
          GET_CRAFT(ch).efficient_saved_materials[CRAFT_GROUP_HARD_METALS][1] == 3;
  craft_project_end(&f);

  CuAssertTrue(tc, saved);
}

void Test_craft_slot_mote_refund_leaves_the_enhancement_motes(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int enhancement_motes, slot_motes, enhancement_element, slot_element;
  bool slot_refunded, enhancement_kept;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  GET_CRAFT(ch).enhancement = 1;
  enhancement_motes = craft_motes_required(0, 0, 0, 1);
  enhancement_element = get_enhancement_mote_type(ch, CRAFT_TYPE_WEAPON, WEAPON_TYPE_LONG_SWORD);
  GET_CRAFT(ch).enhancement_motes_required = enhancement_motes;
  GET_CRAFT(ch).affected[0].location = APPLY_STR;
  GET_CRAFT(ch).affected[0].modifier = 1;
  GET_CRAFT(ch).affected[0].bonus_type = BONUS_TYPE_ENHANCEMENT;
  slot_motes = craft_motes_required(APPLY_STR, 1, BONUS_TYPE_ENHANCEMENT, 0);
  slot_element = crafting_mote_by_bonus_location(APPLY_STR, 0, BONUS_TYPE_ENHANCEMENT);
  GET_CRAFT(ch).motes_required[0] = slot_motes;

  newcraft_create(ch, "motes remove 1");
  slot_refunded =
      GET_CRAFT(ch).motes_required[0] == 0 && GET_CRAFT_MOTES(ch, slot_element) == slot_motes;
  enhancement_kept = GET_CRAFT(ch).enhancement_motes_required == enhancement_motes &&
                     GET_CRAFT_MOTES(ch, enhancement_element) == 0;
  craft_project_end(&f);

  CuAssertTrue(tc, slot_element != enhancement_element);
  CuAssertTrue(tc, slot_refunded);
  CuAssertTrue(tc, enhancement_kept);
}

void Test_craft_motes_refuse_a_bonus_slot_past_the_sixth(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int mote;
  bool remove_refused, add_refused, motes_kept = true, project_kept;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  /* Two funded bonus slots and an enhancement, the fields that follow the sixth slot. */
  GET_CRAFT(ch).motes_required[0] = 3;
  GET_CRAFT(ch).motes_required[1] = 3;
  GET_CRAFT(ch).enhancement = 8;
  for (mote = 0; mote < NUM_CRAFT_MOTES; mote++)
    GET_CRAFT_MOTES(ch, mote) = 100;

  newcraft_create(ch, "motes remove 7");
  remove_refused = craft_project_output_has(&f, "between 1 and 6");
  craft_project_reset_output(&f);
  newcraft_create(ch, "motes add 7");
  add_refused = craft_project_output_has(&f, "between 1 and 6");
  for (mote = 0; mote < NUM_CRAFT_MOTES; mote++)
    if (GET_CRAFT_MOTES(ch, mote) != 100)
      motes_kept = false;
  project_kept = GET_CRAFT(ch).enhancement == 8 && GET_CRAFT(ch).motes_required[0] == 3 &&
                 GET_CRAFT(ch).motes_required[1] == 3;
  craft_project_end(&f);

  CuAssertTrue(tc, remove_refused);
  CuAssertTrue(tc, add_refused);
  CuAssertTrue(tc, motes_kept);
  CuAssertTrue(tc, project_kept);
}

void Test_craft_start_and_check_report_skill_and_station_first(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct primary_activity_snapshot snapshot;
  bool shown, checked, refused, idle, station_reported;
  int objects;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  craft_project_raise_level_past_any_roll(ch);

  newcraft_create(ch, "show");
  shown =
      craft_project_output_has(&f, "Project DC") && craft_project_output_has(&f, "not yet ready");
  craft_project_reset_output(&f);
  newcraft_create(ch, "check");
  checked = craft_project_output_has(&f, "don't have the skill to craft") &&
            craft_project_output_has(&f, "not yet ready");
  craft_project_reset_output(&f);
  newcraft_create(ch, "start");
  refused = craft_project_output_has(&f, "don't have the skill to craft");
  idle = GET_CRAFT(ch).craft_duration == 0 && !primary_activity_snapshot(ch, &snapshot);
  objects = craft_project_live_objects();

  f.room.contents = NULL;
  craft_project_reset_output(&f);
  newcraft_create(ch, "check");
  station_reported = craft_project_output_has(&f, "in a room with a forge") &&
                     craft_project_output_has(&f, "not yet ready");
  craft_project_end(&f);

  CuAssertTrue(tc, shown);
  CuAssertTrue(tc, checked);
  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, idle);
  CuAssertIntEquals(tc, 0, objects);
  CuAssertTrue(tc, station_reported);
}

void Test_craft_bonuses_accept_the_first_variant(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool set;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);

  newcraft_create(ch, "bonuses 1 strength enhancement 1");
  set = GET_CRAFT(ch).affected[0].location == APPLY_STR && GET_CRAFT(ch).affected[0].modifier == 1;
  craft_project_end(&f);

  CuAssertTrue(tc, set);
}

void Test_craft_types_offer_only_what_recipes_can_build(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int golem_type, bow;
  bool woodworking, weaponsmithing_without_hammer;

  craft_project_begin(&f);
  newcraft_create(ch, "itemtype golem");
  golem_type = GET_CRAFT(ch).crafting_item_type;
  newcraft_create(ch, "itemtype weapon");
  newcraft_create(ch, "specifictype composite long bow");
  bow = GET_CRAFT(ch).crafting_specific;

  /* Carpentry has no tool slot, so it needs no worn tool. */
  GET_EQ(ch, WEAR_CRAFT_WEAPON_HAMMER) = NULL;
  woodworking = is_wearing_tool_for_crafting_ability(ch, ABILITY_CRAFT_WOODWORKING);
  weaponsmithing_without_hammer =
      is_wearing_tool_for_crafting_ability(ch, ABILITY_CRAFT_WEAPONSMITHING);
  craft_project_end(&f);

  CuAssertIntEquals(tc, CRAFT_TYPE_NONE, golem_type);
  CuAssertIntEquals(tc, WEAPON_TYPE_COMPOSITE_LONGBOW_5, bow);
  CuAssertTrue(tc, woodworking);
  CuAssertTrue(tc, !weaponsmithing_without_hammer);
}

void Test_craft_specific_types_offer_the_recipes_that_build_them(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  const char *text;
  int recipe, misfiled = 0, blowgun, hand_crossbow, hand_recipe, helms = 0;
  bool heavy_lists_hand;

  craft_project_begin(&f);
  if (armor_list[SPEC_ARMOR_TYPE_CHAINMAIL_HEAD].name == NULL)
    load_armor();
  /* A weapon or armor recipe is listed under the type it builds. */
  for (recipe = CRAFT_RECIPE_NONE + 1; recipe < NUM_CRAFTING_RECIPES; recipe++)
    if ((crafting_recipes[recipe].object_type == ITEM_WEAPON ||
         crafting_recipes[recipe].object_type == ITEM_ARMOR) &&
        crafting_recipes[recipe].practical_type != crafting_recipes[recipe].object_subtype)
      misfiled++;

  /* No recipe builds a blowgun. */
  newcraft_create(ch, "itemtype weapon");
  newcraft_create(ch, "specifictype blowgun");
  blowgun = GET_CRAFT(ch).crafting_specific;

  newcraft_create(ch, "reset");
  newcraft_create(ch, "itemtype weapon");
  newcraft_create(ch, "specifictype heavy crossbow");
  craft_project_reset_output(&f);
  newcraft_create(ch, "variant");
  heavy_lists_hand = craft_project_output_has(&f, "hand crossbow");

  newcraft_create(ch, "reset");
  newcraft_create(ch, "itemtype weapon");
  newcraft_create(ch, "specifictype hand crossbow");
  hand_crossbow = GET_CRAFT(ch).crafting_specific;
  newcraft_create(ch, "variant hand crossbow");
  hand_recipe = GET_CRAFT(ch).crafting_recipe;

  /* The second chainmail helm type has no recipe, so only the light chainmail helm and one
   * chainmail helm are listed. */
  newcraft_create(ch, "reset");
  newcraft_create(ch, "itemtype armor");
  craft_project_reset_output(&f);
  newcraft_create(ch, "specifictype");
  for (text = strstr(f.descriptor.output, "chainmail helm"); text != NULL;
       text = strstr(text + 1, "chainmail helm"))
    helms++;
  craft_project_end(&f);

  CuAssertIntEquals(tc, 0, misfiled);
  CuAssertIntEquals(tc, 0, blowgun);
  CuAssertTrue(tc, !heavy_lists_hand);
  CuAssertIntEquals(tc, WEAPON_TYPE_HAND_CROSSBOW, hand_crossbow);
  CuAssertIntEquals(tc, CRAFT_RECIPE_WEAPON_HAND_CROSSBOW, hand_recipe);
  CuAssertIntEquals(tc, 2, helms);
}

void Test_craft_busy_message_names_golem_work(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool named;

  craft_project_begin(&f);
  GET_CRAFT(ch).crafting_method = SCMD_NEWCRAFT_GOLEM;
  GET_CRAFT(ch).craft_duration = 5;
  do_newcraft(ch, "show", 0, SCMD_NEWCRAFT_CREATE);
  named = craft_project_output_has(&f, "project of type: golem.");
  GET_CRAFT(ch).crafting_method = 0;
  GET_CRAFT(ch).craft_duration = 0;
  craft_project_end(&f);

  CuAssertTrue(tc, named);
}

void Test_craft_resize_reset_clears_the_new_size(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool cleared;

  craft_project_begin(&f);
  GET_CRAFT(ch).new_size = SIZE_LARGE;
  GET_CRAFT(ch).resize_mat_type = CRAFT_MAT_STEEL;
  GET_CRAFT(ch).resize_mat_num = 2;
  reset_current_craft(ch, CuMutableString("resize"), FALSE, TRUE);
  cleared = GET_CRAFT(ch).new_size == 0 && GET_CRAFT(ch).resize_mat_type == 0 &&
            GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL) == 2;
  craft_project_end(&f);

  CuAssertTrue(tc, cleared);
}

void Test_supply_order_commands_leave_a_craft_project_alone(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool abandon_refused, remove_refused, select_refused, request_refused, intact;

  craft_project_begin(&f);
  craft_project_add_quartermaster(&f);
  craft_project_ready_long_sword(ch);

  newcraft_supplyorder(ch, "abandon");
  abandon_refused = craft_project_output_has(&f, "don't have a supply order to abandon");
  craft_project_reset_output(&f);
  newcraft_supplyorder(ch, "material remove");
  remove_refused = craft_project_output_has(&f, "don't have a supply order");
  craft_project_reset_output(&f);
  newcraft_supplyorder(ch, "select 1");
  select_refused = craft_project_output_has(&f, "craft reset");
  craft_project_reset_output(&f);
  newcraft_supplyorder(ch, "request");
  request_refused = craft_project_output_has(&f, "craft reset");
  intact = GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_WEAPON &&
           GET_CRAFT(ch).crafting_method == 0 &&
           GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1] == 6 &&
           GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL) == 0;
  craft_project_end(&f);

  CuAssertTrue(tc, abandon_refused);
  CuAssertTrue(tc, remove_refused);
  CuAssertTrue(tc, select_refused);
  CuAssertTrue(tc, request_refused);
  CuAssertTrue(tc, intact);
}

void Test_craft_commands_leave_a_supply_order_alone(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct primary_activity_snapshot snapshot;
  enum domain_event_status runtime;
  int mote;
  bool show_refused, check_refused, reset_refused, score_shown, golem_set, golem_refused, held;

  craft_project_begin(&f);
  event_free_all();
  event_init();
  runtime = domain_event_runtime_init();
  craft_project_hold_supply_order(ch);
  GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][0] = CRAFT_MAT_STEEL;
  GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1] = 6;

  newcraft_create(ch, "show");
  show_refused = craft_project_output_has(&f, "working on a supply order") &&
                 !craft_project_output_has(&f, "Current Craft Project");
  craft_project_reset_output(&f);
  newcraft_create(ch, "check");
  check_refused = craft_project_output_has(&f, "working on a supply order") &&
                  !craft_project_output_has(&f, "ready to begin");
  craft_project_reset_output(&f);
  newcraft_create(ch, "reset");
  reset_refused = craft_project_output_has(&f, "working on a supply order");

  /* Skill scores and the golem project do not use the project record. */
  craft_project_reset_output(&f);
  newcraft_create(ch, "score");
  score_shown = craft_project_output_has(&f, "SKILL") &&
                !craft_project_output_has(&f, "working on a supply order");
  newcraft_create(ch, "golem type wood");
  golem_set = GET_CRAFT(ch).golem_type == GOLEM_TYPE_WOOD;

  /* Starting golem work would record its method over the order's. */
  SET_FEAT(ch, FEAT_CONSTRUCT_WOOD_GOLEM, 1);
  GET_CRAFT_MAT(ch, CRAFT_MAT_MAPLE_WOOD) = 100;
  GET_CRAFT_MAT(ch, CRAFT_MAT_BRONZE) = 100;
  for (mote = 1; mote < NUM_CRAFT_MOTES; mote++)
    GET_CRAFT_MOTES(ch, mote) = 100;
  craft_project_reset_output(&f);
  newcraft_create(ch, "golem start");
  golem_refused = craft_project_output_has(&f, "working on a supply order") &&
                  !primary_activity_snapshot(ch, &snapshot);
  primary_activity_cancel(ch, PRIMARY_ACTIVITY_END_COMMAND, false);
  SET_FEAT(ch, FEAT_CONSTRUCT_WOOD_GOLEM, 0);
  held = player_has_supply_order(ch) && GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1] == 6;

  domain_event_runtime_shutdown();
  event_free_all();
  craft_project_end(&f);

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, runtime);
  CuAssertTrue(tc, show_refused);
  CuAssertTrue(tc, check_refused);
  CuAssertTrue(tc, reset_refused);
  CuAssertTrue(tc, score_shown);
  CuAssertTrue(tc, golem_set);
  CuAssertTrue(tc, golem_refused);
  CuAssertTrue(tc, held);
}

void Test_supply_order_abandon_refunds_materials_and_clears_progress(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool refunded, cleared;

  craft_project_begin(&f);
  craft_project_hold_supply_order(ch);
  GET_NSUPPLY_NUM_MADE(ch) = 2;
  GET_CRAFT(ch).supply_contract_type = SUPPLY_CONTRACT_QUALITY;
  GET_CRAFT(ch).supply_quality_tier_requirement = QUALITY_TIER_SUPERIOR;
  GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][0] = CRAFT_MAT_STEEL;
  GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1] = 6;

  newcraft_supplyorder(ch, "abandon");
  refunded = GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL) == 6 &&
             GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1] == 0;
  cleared = !player_has_supply_order(ch) && GET_NSUPPLY_NUM_MADE(ch) == 0 &&
            GET_CRAFT(ch).supply_contract_type == 0 &&
            GET_CRAFT(ch).supply_quality_tier_requirement == QUALITY_TIER_STANDARD &&
            craft_project_output_has(&f, "abandoned your supply order");
  craft_project_end(&f);

  CuAssertTrue(tc, refunded);
  CuAssertTrue(tc, cleared);
}

void Test_supply_order_requests_start_fresh_with_orderable_recipes(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int i, requested = 0, fresh = 0, orderable = 0;

  craft_project_begin(&f);
  craft_project_add_quartermaster(&f);
  for (i = 0; i < 40; i++)
  {
    GET_NSUPPLY_NUM_MADE(ch) = 5;
    newcraft_supplyorder(ch, "request");
    if (player_has_supply_order(ch))
      requested++;
    if (GET_NSUPPLY_NUM_MADE(ch) == 0)
      fresh++;
    if (GET_CRAFT(ch).craft_variant >= 0 &&
        crafting_recipes[GET_CRAFT(ch).crafting_recipe].object_type != ITEM_INSTRUMENT)
      orderable++;
    reset_supply_order(ch);
    craft_project_reset_output(&f);
  }
  craft_project_end(&f);

  CuAssertIntEquals(tc, 40, requested);
  CuAssertIntEquals(tc, 40, fresh);
  CuAssertIntEquals(tc, 40, orderable);
}

void Test_supply_order_completion_needs_the_exact_quantity(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool refused, unpaid;

  craft_project_begin(&f);
  craft_project_add_quartermaster(&f);
  craft_project_hold_supply_order(ch);
  GET_NSUPPLY_NUM_MADE(ch) = 5;

  newcraft_supplyorder(ch, "complete");
  refused = craft_project_output_has(&f, "does not match") && player_has_supply_order(ch);
  unpaid = GET_GOLD(ch) == 0 && GET_ARTISAN_EXP(ch) == 0;
  craft_project_end(&f);

  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, unpaid);
}

/* A quest counts whole orders handed in, even when each order contains several items. */
void Test_supply_order_quest_counts_each_paid_turn_in_once(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct aq_data quest = {0}, *saved_quests = aquest_table;
  qst_rnum saved_count = total_quests;
  unsigned long saved_pulse = pulse;
  enum domain_event_status runtime;
  int i;
  bool unchanged, ready, first, pending, completed;

  craft_project_begin(&f);
  craft_project_start_events();
  runtime = domain_event_runtime_init();
  GET_PFILEPOS(ch) = -1;
  for (i = 0; i < MAX_CURRENT_QUESTS; i++)
    clear_quest(ch, i);
  aquest_table = &quest;
  total_quests = 1;
  quest.vnum = 701;
  quest.type = AQ_AUTOCRAFT;
  quest.done = CuMutableString("Thanks for the supplies.");
  quest.follower_reward = NOBODY;
  quest.race_reward = RACE_UNDEFINED;
  quest.obj_reward = quest.next_quest = NOTHING;
  QST_QUANTITY(0) = 2;
  QST_TIME(0) = -1;
  QST_POINTS(0) = 17;
  set_quest(ch, 0, 1);

  craft_project_add_quartermaster(&f);
  craft_project_hold_supply_order(ch);
  newcraft_supplyorder(ch, "complete");
  newcraft_supplyorder(ch, "abandon");
  unchanged = GET_QUEST_COUNTER(ch, 1) == 2 && !player_has_supply_order(ch);

  /* Finish the third sword on the activity timer. The order still needs a turn-in. */
  craft_project_ready_long_sword(ch);
  craft_project_hold_supply_order(ch);
  GET_NSUPPLY_NUM_MADE(ch) = 2;
  newcraft_supplyorder(ch, "start");
  craft_project_advance_seconds(GET_CRAFT(ch).craft_duration);
  ready = num_supply_order_requisitions_to_go(ch) == 0 && GET_QUEST_COUNTER(ch, 1) == 2;
  do_newcraft(ch, "complete", 0, SCMD_NEWCRAFT_SUPPLYORDER);
  do_newcraft(ch, "complete", 0, SCMD_NEWCRAFT_SUPPLYORDER);
  first = GET_ARTISAN_EXP(ch) == 30 && GET_QUEST_COUNTER(ch, 1) == 1 &&
          !char_has_mud_event(ch, eQUEST_COMPLETE);

  craft_project_hold_supply_order(ch);
  GET_NSUPPLY_NUM_MADE(ch) = 3;
  do_newcraft(ch, "finish", 0, SCMD_NEWCRAFT_SUPPLYORDER);
  pending = char_has_mud_event(ch, eQUEST_COMPLETE) != NULL;
  craft_project_advance_seconds(1);
  completed = GET_ARTISAN_EXP(ch) == 60 && GET_QUESTPOINTS(ch) == 17 &&
              GET_QUEST(ch, 1) == (int)NOTHING && GET_NUM_QUESTS(ch) == 1 &&
              is_complete(ch, quest.vnum);

  clear_char_event_list(ch);
  domain_event_runtime_shutdown();
  event_free_all();
  pulse = saved_pulse;
  free(f.specials.saved.completed_quests);
  aquest_table = saved_quests;
  total_quests = saved_count;
  craft_project_end(&f);

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, runtime);
  CuAssertTrue(tc, unchanged);
  CuAssertTrue(tc, ready);
  CuAssertTrue(tc, first);
  CuAssertTrue(tc, pending);
  CuAssertTrue(tc, completed);
}

void Test_supply_order_consumes_every_group_or_none(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool consumed, untouched;

  craft_project_begin(&f);
  craft_project_hold_supply_order(ch);
  /* Enough hard metal, but no hide. */
  GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][0] = CRAFT_MAT_STEEL;
  GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1] = 6;

  consumed = consume_supply_order_materials(ch);
  untouched = GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][0] == CRAFT_MAT_STEEL &&
              GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1] == 6;
  craft_project_end(&f);

  CuAssertTrue(tc, !consumed);
  CuAssertTrue(tc, untouched);
}

void Test_supply_order_quality_contract_needs_higher_grade_materials(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool tin_refused, iron_added;

  craft_project_begin(&f);
  craft_project_hold_supply_order(ch);
  GET_CRAFT(ch).supply_contract_type = SUPPLY_CONTRACT_QUALITY;
  GET_CRAFT(ch).supply_quality_tier_requirement = QUALITY_TIER_SUPERIOR;
  GET_CRAFT_MAT(ch, CRAFT_MAT_TIN) = 6;
  GET_CRAFT_MAT(ch, CRAFT_MAT_IRON) = 6;

  newcraft_supplyorder(ch, "material add tin");
  tin_refused = craft_project_output_has(&f, "higher grade") &&
                GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1] == 0 &&
                GET_CRAFT_MAT(ch, CRAFT_MAT_TIN) == 6;
  newcraft_supplyorder(ch, "material add iron");
  iron_added = GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][0] == CRAFT_MAT_IRON &&
               GET_CRAFT_MAT(ch, CRAFT_MAT_IRON) == 0;
  craft_project_end(&f);

  CuAssertTrue(tc, tin_refused);
  CuAssertTrue(tc, iron_added);
}

void Test_supply_order_offers_always_have_a_variant(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int id, slot, offers = 0, orderable = 0;
  bool stale_refused, stale_replaced;

  craft_project_begin(&f);
  for (id = 1; id <= 40; id++)
  {
    GET_IDNUM(ch) = id;
    memset(GET_CRAFT(ch).supply_slot_active, 0, sizeof(GET_CRAFT(ch).supply_slot_active));
    memset(GET_CRAFT(ch).supply_slot_cooldowns, 0, sizeof(GET_CRAFT(ch).supply_slot_cooldowns));
    refresh_supply_slots(ch);
    for (slot = 0; slot < 5; slot++)
    {
      struct supply_contract *offer = &GET_CRAFT(ch).supply_slots[slot];

      if (!GET_CRAFT(ch).supply_slot_active[slot])
        continue;
      offers++;
      if (offer->variant >= 0 && crafting_recipes[offer->recipe].object_type != ITEM_INSTRUMENT)
        orderable++;
      free(offer->description);
      free(offer->requirements);
      offer->description = offer->requirements = NULL;
    }
  }

  /* An offer saved by an older version can still name an instrument without a variant. */
  memset(GET_CRAFT(ch).supply_slot_active, 0, sizeof(GET_CRAFT(ch).supply_slot_active));
  GET_CRAFT(ch).supply_slots_last_refresh = time(NULL);
  GET_CRAFT(ch).supply_slot_active[0] = TRUE;
  memset(&GET_CRAFT(ch).supply_slots[0], 0, sizeof(GET_CRAFT(ch).supply_slots[0]));
  GET_CRAFT(ch).supply_slots[0].recipe = CRAFT_RECIPE_INSTRUMENT_LYRE;
  GET_CRAFT(ch).supply_slots[0].variant = -1;
  GET_CRAFT(ch).supply_slots[0].quantity = 3;
  craft_project_add_quartermaster(&f);
  newcraft_supplyorder(ch, "select 1");
  stale_refused = craft_project_output_has(&f, "not available") && !player_has_supply_order(ch);

  /* The next refresh replaces that offer, so the same number selects a new one. */
  GET_CRAFT(ch).supply_slots_last_refresh = time(NULL) - 3600;
  newcraft_supplyorder(ch, "select 1");
  stale_replaced = player_has_supply_order(ch) && GET_CRAFT(ch).craft_variant >= 0 &&
                   GET_CRAFT(ch).crafting_recipe != CRAFT_RECIPE_INSTRUMENT_LYRE;
  reset_supply_order(ch);
  cleanup_supply_slots(ch);
  craft_project_end(&f);

  CuAssertIntEquals(tc, 200, offers);
  CuAssertIntEquals(tc, offers, orderable);
  CuAssertTrue(tc, stale_refused);
  CuAssertTrue(tc, stale_replaced);
}

/* supplyorder list printed only advice and the artisan points (issue 220), so select picked an
 * offer blind. It lists each offer with the number select takes and its terms, and selecting a
 * listed number takes that offer. */
void Test_supply_order_list_shows_the_offers_select_takes(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  char listed[MAX_STRING_LENGTH], description[MAX_INPUT_LENGTH] = {'\0'};
  const char *offer, *start, *end;
  bool numbered, termed, taken, same_offer;

  craft_project_begin(&f);
  craft_project_add_quartermaster(&f);
  GET_IDNUM(ch) = 7;
  newcraft_supplyorder(ch, "list");
  snprintf(listed, sizeof(listed), "%s", f.descriptor.output);
  numbered = strstr(listed, "\r\n1)") != NULL && (offer = strstr(listed, "\r\n2)")) != NULL;
  termed = strstr(listed, "Requires:") != NULL && strstr(listed, "Time limit: none") != NULL &&
           strstr(listed, "artisan points, plus gold") != NULL;
  if (numbered && (start = strstr(offer, ": ")) != NULL && (end = strstr(start, "\r\n")) != NULL)
    snprintf(description, sizeof(description), "%.*s", (int)(end - start - 2), start + 2);

  craft_project_reset_output(&f);
  newcraft_supplyorder(ch, "select 2");
  taken = player_has_supply_order(ch);
  same_offer = *description != '\0' && strstr(f.descriptor.output, description) != NULL;
  reset_supply_order(ch);
  cleanup_supply_slots(ch);
  craft_project_end(&f);

  CuAssertTrue(tc, numbered);
  CuAssertTrue(tc, termed);
  CuAssertTrue(tc, taken);
  CuAssertTrue(tc, same_offer);
}

/** Free what parse_object() allocated for one prototype. */
static void craft_project_free_parsed_prototype(struct obj_data *proto)
{
  struct extra_descr_data *extra;

  free(proto->name);
  free(proto->short_description);
  free(proto->description);
  free(proto->action_description);
  while ((extra = proto->ex_description) != NULL)
  {
    proto->ex_description = extra->next;
    free(extra->keyword);
    free(extra->description);
    free(extra);
  }
}

/** Parse one record of data/crafting-tools/3.obj the way the world loader does, into protos[0],
 * followed by the fixture's weapon and bundle prototypes. True when the record was found and
 * parsed; free its strings with craft_project_free_parsed_prototype(). */
static bool craft_project_load_shipped_tool(struct craft_project_fixture *f, obj_vnum vnum,
                                            struct obj_data protos[3], struct index_data indexes[3])
{
  char path[PATH_MAX], line[READ_SIZE], wanted[32];
  bool found = false;
  FILE *file;

  world_loader_reset_for_test();
  top_of_world = 0;
  top_of_zone_table = 0;
  memset(protos, 0, 3 * sizeof(*protos));
  memset(indexes, 0, 3 * sizeof(*indexes));
  obj_proto = protos;
  obj_index = indexes;
  snprintf(path, sizeof(path), "%s/data/crafting-tools/3.obj",
           getenv("LUMINARI_TEST_ROOT") != NULL ? getenv("LUMINARI_TEST_ROOT") : ".");
  snprintf(wanted, sizeof(wanted), "#%d", (int)vnum);
  file = fopen(path, "r");
  if (file != NULL)
  {
    while (!found && get_line(file, line))
      found = !strcmp(line, wanted);
    if (found)
      parse_object(file, vnum);
    fclose(file);
  }
  protos[1] = f->object_proto[0];
  indexes[1] = f->object_index[0];
  protos[2] = f->object_proto[1];
  indexes[2] = f->object_index[1];
  protos[1].item_number = 1;
  protos[2].item_number = 2;
  top_of_objt = 2;
  f->zone.top = MAX(f->zone.top, vnum);
  return found;
}

/* No object a player could get fit a crafting tool slot, so only woodworking projects could start
 * (issue 219). The sewing needle shipped in data/crafting-tools, loaded as the world loader does,
 * bought from its shop and worn, lets a tailoring project start and complete, and craft tools lists
 * the tool the project uses. */
void Test_bought_crafting_tool_lets_a_tailoring_project_start_and_complete(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch, keeper;
  struct obj_data protos[3], *stock, *needle, *made, *obj;
  struct index_data indexes[3];
  struct shop_data shop, *saved_shops = shop_index;
  struct primary_activity_snapshot snapshot;
  int saved_top_shop = top_shop, buy_cmd, seconds;
  obj_vnum products[2];
  room_vnum shop_rooms[2];
  char buy_argument[] = "needle";
  bool parsed, sorted, bought, wrong_tool_refused, worn, listed, started, completed;

  craft_project_begin(&f);
  craft_project_start_events();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  if (complete_cmd_info == NULL)
    create_command_list();

  /* The shipped record, then the fixture's weapon and bundle prototypes, in vnum order. */
  parsed = craft_project_load_shipped_tool(&f, 391, protos, indexes);
  sorted = indexes[0].vnum == 391 && indexes[0].vnum < indexes[1].vnum &&
           indexes[1].vnum < indexes[2].vnum;

  /* Jufus's shop sells the tools it produces. */
  clear_char(&keeper);
  SET_BIT_AR(MOB_FLAGS(&keeper), MOB_ISNPC);
  keeper.player_specials = &dummy_mob;
  keeper.player.short_descr = CuMutableString("Jufus the materials vendor");
  keeper.nr = 0;
  GET_POS(&keeper) = POS_STANDING;
  IN_ROOM(&keeper) = 0;
  f.ch.next_in_room = &keeper;
  stock = read_object(0, REAL);
  if (stock != NULL)
    obj_to_char(stock, &keeper);
  memset(&shop, 0, sizeof(shop));
  products[0] = 0;
  products[1] = NOTHING;
  shop_rooms[0] = f.room.number;
  shop_rooms[1] = NOWHERE;
  shop.keeper = 0;
  shop.in_room = shop_rooms;
  shop.producing = products;
  shop.profit_buy = 1.0;
  shop.close1 = 24;
  shop.lastsort = 1;
  shop_index = &shop;
  top_shop = 0;
  GET_GOLD(ch) = 1000;
  GET_REAL_SIZE(ch) = ch->points.size = SIZE_MEDIUM;
  buy_cmd = find_command("buy");
  shop_keeper(ch, &keeper, buy_cmd, buy_argument);
  needle = ch->carrying;
  bought = needle != NULL && GET_OBJ_VNUM(needle) == 391 && GET_GOLD(ch) < 1000;

  /* A net is a tailoring recipe; the fixture's forge serves as its loom too. */
  SET_OBJ_FLAG(&f.forge, ITEM_CRAFTING_LOOM);
  SET_ABILITY(ch, ABILITY_CRAFT_TAILORING, 40);
  GET_CRAFT(ch).crafting_item_type = CRAFT_TYPE_WEAPON;
  GET_CRAFT(ch).crafting_specific = WEAPON_TYPE_NET;
  GET_CRAFT(ch).crafting_recipe = CRAFT_RECIPE_WEAPON_NET;
  GET_CRAFT(ch).craft_variant = 0;
  GET_CRAFT(ch).keywords = strdup("hemp net");
  GET_CRAFT(ch).short_description = strdup("a hemp net");
  GET_CRAFT(ch).room_description = strdup("A hemp net lies here.");
  GET_CRAFT(ch).materials[CRAFT_GROUP_CLOTH][0] = CRAFT_MAT_HEMP;
  GET_CRAFT(ch).materials[CRAFT_GROUP_CLOTH][1] = 6;
  GET_CRAFT(ch).materials[CRAFT_GROUP_HIDES][0] = CRAFT_MAT_LOW_GRADE_HIDE;
  GET_CRAFT(ch).materials[CRAFT_GROUP_HIDES][1] = 1;

  /* Another object in the needle slot is not a sewing needle: craft tools and the project agree. */
  GET_EQ(ch, WEAR_CRAFT_NEEDLE) = &f.hammer;
  craft_project_reset_output(&f);
  newcraft_create(ch, "start");
  wrong_tool_refused = craft_project_output_has(&f, "not wearing the proper tool") &&
                       !primary_activity_snapshot(ch, &snapshot) &&
                       worn_crafting_tool(ch, ABILITY_CRAFT_TAILORING) == NULL;
  GET_EQ(ch, WEAR_CRAFT_NEEDLE) = NULL;

  do_wear(ch, "needle", 0, 0);
  worn = needle != NULL && GET_EQ(ch, WEAR_CRAFT_NEEDLE) == needle &&
         worn_crafting_tool(ch, ABILITY_CRAFT_TAILORING) == needle;
  craft_project_reset_output(&f);
  newcraft_show_tools(ch, "");
  listed = craft_project_output_has(&f, "a tailor's sewing needle");

  newcraft_create(ch, "start");
  started = primary_activity_snapshot(ch, &snapshot) && snapshot.type == PRIMARY_ACTIVITY_CRAFT;
  for (seconds = 0; seconds < 600 && primary_activity_snapshot(ch, &snapshot); seconds++)
    craft_project_advance_seconds(1);
  made = NULL;
  for (obj = ch->carrying; obj != NULL; obj = obj->next_content)
    if (GET_OBJ_TYPE(obj) == ITEM_WEAPON)
      made = obj;
  completed = made != NULL && !primary_activity_snapshot(ch, &snapshot);

  if (GET_EQ(ch, WEAR_CRAFT_NEEDLE) != NULL)
    extract_obj(unequip_char(ch, WEAR_CRAFT_NEEDLE));
  while (keeper.carrying != NULL)
    extract_obj(keeper.carrying);
  f.ch.next_in_room = NULL;
  shop_index = saved_shops;
  top_shop = saved_top_shop;
  while (ch->carrying != NULL)
    extract_obj(ch->carrying);
  domain_event_runtime_shutdown();
  event_free_all();
  if (parsed)
    craft_project_free_parsed_prototype(&protos[0]);
  obj_proto = f.object_proto;
  obj_index = f.object_index;
  top_of_objt = 1;
  craft_project_end(&f);

  CuAssertTrue(tc, parsed);
  CuAssertTrue(tc, sorted);
  CuAssertTrue(tc, bought);
  CuAssertTrue(tc, wrong_tool_refused);
  CuAssertTrue(tc, worn);
  CuAssertTrue(tc, listed);
  CuAssertTrue(tc, started);
  CuAssertTrue(tc, completed);
}

/* Jufus listed two harvest tools but carried none, so no tier could be bought (issue 222). The
 * five tools shipped in data/harvest-tools, read by the object loader, and the resets shipped
 * beside them, read by the zone loader after Jufus's own reset, give him one of each. With the
 * product lines the README installs, buy sells every tier at its listed cost and keeps it in
 * stock. */
void Test_jufus_sells_every_harvest_tool_tier_at_its_listed_cost(CuTest *tc)
{
  static const char *const tiers[] = {"poor", "common", "uncommon", "rare", "legendary"};
  static const int costs[] = {50, 500, 2500, 12500, 50000};
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch, keeper;
  struct obj_data protos[5], *tool;
  struct index_data indexes[5];
  struct zone_data zone;
  struct reset_com *give;
  struct shop_data shop, *saved_shops = shop_index;
  int saved_top_shop = top_shop, buy_cmd, tier, gold;
  obj_vnum products[6];
  room_vnum shop_rooms[2];
  const char *root = getenv("LUMINARI_TEST_ROOT");
  char path[PATH_MAX], line[READ_SIZE], wanted[32], buy_argument[32];
  FILE *file, *resets;
  bool loaded = false, stocked, neutral, sold = true, kept = true;

  craft_project_begin(&f);
  if (complete_cmd_info == NULL)
    create_command_list();
  if (root == NULL)
    root = ".";

  /* The object file holds exactly the five tools, in tier order. */
  world_loader_reset_for_test();
  memset(protos, 0, sizeof(protos));
  memset(indexes, 0, sizeof(indexes));
  obj_proto = protos;
  obj_index = indexes;
  snprintf(path, sizeof(path), "%s/data/harvest-tools/harvest-tools.obj", root);
  tier = 0;
  if ((file = fopen(path, "r")) != NULL)
  {
    if (get_line(file, line))
      for (; tier < 5; tier++)
      {
        snprintf(wanted, sizeof(wanted), "#%d", HARVEST_TOOL_FIRST + tier);
        if (strcmp(line, wanted) != 0)
          break;
        strlcpy(line, parse_object(file, HARVEST_TOOL_FIRST + tier), sizeof(line));
      }
    loaded = tier == 5 && *line == '$';
    fclose(file);
  }
  f.zone.top = MAX(f.zone.top, HARVEST_TOOL_LAST);

  /* The shipped resets follow Jufus's reset, as the README installs them. */
  memset(&zone, 0, sizeof(zone));
  snprintf(path, sizeof(path), "%s/data/harvest-tools/3.zon", root);
  resets = tmpfile();
  if (resets != NULL && (file = fopen(path, "r")) != NULL)
  {
    fputs("#3\nBuilder~\nSanctus III~\n300 399 30 2\nM 0 369 1 369 100\n", resets);
    while (fgets(line, sizeof(line), file) != NULL)
      fputs(line, resets);
    fputs("S\n$\n", resets);
    fclose(file);
    if (rewind_stream(resets))
    {
      zone_table = &zone;
      test_load_zones(resets, CuMutableString("3.zon"));
      zone_table = &f.zone;
      top_of_zone_table = 0;
    }
  }
  if (resets != NULL)
    fclose(resets);

  /* Each G reset depends on Jufus loading and always gives him its tool. */
  clear_char(&keeper);
  SET_BIT_AR(MOB_FLAGS(&keeper), MOB_ISNPC);
  keeper.player_specials = &dummy_mob;
  keeper.player.short_descr = CuMutableString("Jufus the materials vendor");
  keeper.nr = 0;
  GET_POS(&keeper) = POS_STANDING;
  IN_ROOM(&keeper) = 0;
  f.ch.next_in_room = &keeper;
  stocked = zone.cmd != NULL && zone.cmd[0].command == 'M';
  for (tier = 0; stocked && tier < 5; tier++)
  {
    give = &zone.cmd[tier + 1];
    stocked = give->command == 'G' && give->if_flag == 1 &&
              give->arg1 == HARVEST_TOOL_FIRST + tier && give->arg3 == 100 &&
              real_object(give->arg1) == (obj_rnum)tier && obj_index[tier].number < give->arg2;
    if (stocked && (tool = read_object(tier, REAL)) != NULL)
      obj_to_char(tool, &keeper);
  }
  stocked = stocked && zone.cmd[6].command == 'S';

  /* Shop 369 produces the five tools at list price. */
  memset(&shop, 0, sizeof(shop));
  for (tier = 0; tier < 5; tier++)
    products[tier] = tier;
  products[5] = NOTHING;
  shop_rooms[0] = f.room.number;
  shop_rooms[1] = NOWHERE;
  shop.keeper = 0;
  shop.in_room = shop_rooms;
  shop.producing = products;
  shop.profit_buy = 1.0;
  shop.close1 = 24;
  shop_index = &shop;
  top_shop = 0;
  GET_GOLD(ch) = 100000;
  GET_REAL_SIZE(ch) = ch->points.size = SIZE_MEDIUM;
  neutral = shop_haggle_score(&keeper) == shop_haggle_score(ch);
  buy_cmd = find_command("buy");
  for (tier = 0; loaded && stocked && tier < 5; tier++)
  {
    gold = GET_GOLD(ch);
    snprintf(buy_argument, sizeof(buy_argument), "%s", tiers[tier]);
    shop_keeper(ch, &keeper, buy_cmd, buy_argument);
    tool = ch->carrying;
    sold = sold && tool != NULL && GET_OBJ_VNUM(tool) == (obj_vnum)(HARVEST_TOOL_FIRST + tier) &&
           gold - GET_GOLD(ch) == costs[tier];
    for (tool = keeper.carrying; tool != NULL && GET_OBJ_RNUM(tool) != (obj_rnum)tier;
         tool = tool->next_content)
      ;
    kept = kept && tool != NULL;
  }

  while (keeper.carrying != NULL)
    extract_obj(keeper.carrying);
  f.ch.next_in_room = NULL;
  shop_index = saved_shops;
  top_shop = saved_top_shop;
  while (ch->carrying != NULL)
    extract_obj(ch->carrying);
  if (zone.cmd != NULL)
  {
    free(zone.cmd);
    free(zone.name);
    free(zone.builders);
  }
  for (tier = 0; tier < 5; tier++)
    craft_project_free_parsed_prototype(&protos[tier]);
  obj_proto = f.object_proto;
  obj_index = f.object_index;
  top_of_objt = 1;
  craft_project_end(&f);

  CuAssertTrue(tc, loaded);
  CuAssertTrue(tc, stocked);
  CuAssertTrue(tc, neutral);
  CuAssertTrue(tc, sold);
  CuAssertTrue(tc, kept);
}

/** A leather sling project with its materials allocated: the sling recipe's only variant takes
 * three hides and one cloth. */
static void craft_project_ready_sling(struct char_data *ch)
{
  free(GET_CRAFT(ch).keywords);
  free(GET_CRAFT(ch).short_description);
  free(GET_CRAFT(ch).room_description);
  GET_CRAFT(ch).crafting_item_type = CRAFT_TYPE_WEAPON;
  GET_CRAFT(ch).crafting_specific = WEAPON_TYPE_SLING;
  GET_CRAFT(ch).crafting_recipe = CRAFT_RECIPE_WEAPON_SLING;
  GET_CRAFT(ch).craft_variant = 0;
  GET_CRAFT(ch).keywords = strdup("leather sling");
  GET_CRAFT(ch).short_description = strdup("a leather sling");
  GET_CRAFT(ch).room_description = strdup("A leather sling lies here.");
  GET_CRAFT(ch).materials[CRAFT_GROUP_HIDES][0] = CRAFT_MAT_LOW_GRADE_HIDE;
  GET_CRAFT(ch).materials[CRAFT_GROUP_HIDES][1] = 3;
  GET_CRAFT(ch).materials[CRAFT_GROUP_CLOTH][0] = CRAFT_MAT_HEMP;
  GET_CRAFT(ch).materials[CRAFT_GROUP_CLOTH][1] = 1;
}

/** Run the character's crafting work to its end, at most ten minutes. */
static void craft_project_finish_work(struct char_data *ch)
{
  struct primary_activity_snapshot snapshot;
  int seconds;

  for (seconds = 0; seconds < 600 && primary_activity_snapshot(ch, &snapshot); seconds++)
    craft_project_advance_seconds(1);
}

static int craft_project_carried_weapons(struct char_data *ch)
{
  struct obj_data *obj;
  int count = 0;

  for (obj = ch->carrying; obj != NULL; obj = obj->next_content)
    if (GET_OBJ_TYPE(obj) == ITEM_WEAPON)
      count++;
  return count;
}

/* Every hide recipe used tailoring, so leatherworking ranks, talents, and the tannery served no
 * project (issue 221). Recipes whose main material is hides now use leatherworking: a sling needs
 * the leatherworker's knife shipped in data/crafting-tools, worn in the knife slot, and a tannery,
 * and it pays leatherworking experience. A project or supply order saved while hides used
 * tailoring resumes, starts, and rewards by the recipe's skill, not the skill it recorded. */
void Test_hide_recipes_use_leatherworking_its_knife_and_the_tannery(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data protos[3], *knife = NULL;
  struct index_data indexes[3];
  struct primary_activity_snapshot snapshot;
  int recipe, variant, hide_variants = 0, unskilled_reward, tailoring_reward, leatherworking_reward;
  bool parsed, mapped = true, refused, worn, listed, started, completed, resumed, ordered;

  craft_project_begin(&f);
  craft_project_start_events();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  if (complete_cmd_info == NULL)
    create_command_list();
  parsed = craft_project_load_shipped_tool(&f, 389, protos, indexes);

  /* The main material decides: hides are leatherworking, everything else is not. */
  for (recipe = CRAFT_RECIPE_NONE + 1; recipe < NUM_CRAFTING_RECIPES; recipe++)
    for (variant = 0; variant < NUM_CRAFT_VARIANTS; variant++)
    {
      int skill = crafting_recipes[recipe].variant_skill[variant];
      bool leather;

      if (skill == 0)
        continue;
      leather = recipe_skill_to_actual_crafting_skill(skill) == ABILITY_CRAFT_LEATHERWORKING;
      if (crafting_recipes[recipe].materials[0][variant][0] == CRAFT_GROUP_HIDES)
      {
        hide_variants++;
        mapped = mapped && leather;
      }
      else
        mapped = mapped && !leather;
    }

  /* A loom and no knife: the sling asks for the leatherworking tool and a tannery. */
  SET_OBJ_FLAG(&f.forge, ITEM_CRAFTING_LOOM);
  SET_ABILITY(ch, ABILITY_CRAFT_LEATHERWORKING, 40);
  GET_REAL_SIZE(ch) = ch->points.size = SIZE_MEDIUM;
  craft_project_ready_sling(ch);
  craft_project_reset_output(&f);
  newcraft_create(ch, "start");
  refused = craft_project_output_has(&f, "not wearing the proper tool") &&
            craft_project_output_has(&f, "a tannery") && !primary_activity_snapshot(ch, &snapshot);

  if (parsed && (knife = read_object(389, VIRTUAL)) != NULL)
    obj_to_char(knife, ch);
  do_wear(ch, "knife", 0, 0);
  worn = knife != NULL && GET_EQ(ch, WEAR_CRAFT_KNIFE) == knife &&
         worn_crafting_tool(ch, ABILITY_CRAFT_LEATHERWORKING) == knife &&
         worn_crafting_tool(ch, ABILITY_HARVEST_HUNTING) == NULL;
  craft_project_reset_output(&f);
  newcraft_show_tools(ch, "");
  listed = craft_project_output_has(&f, "a leatherworker's knife");

  SET_OBJ_FLAG(&f.forge, ITEM_CRAFTING_TANNERY);
  newcraft_create(ch, "start");
  started = primary_activity_snapshot(ch, &snapshot) && snapshot.type == PRIMARY_ACTIVITY_CRAFT;
  craft_project_finish_work(ch);
  completed = craft_project_carried_weapons(ch) == 1 &&
              GET_CRAFT_SKILL_EXP(ch, ABILITY_CRAFT_LEATHERWORKING) > 0 &&
              GET_CRAFT_SKILL_EXP(ch, ABILITY_CRAFT_TAILORING) == 0;

  /* Saved mid-work before the change: the record says tailoring, the room has only a tannery. */
  REMOVE_OBJ_FLAG(&f.forge, ITEM_CRAFTING_LOOM);
  craft_project_ready_sling(ch);
  GET_CRAFT(ch).skill_type = ABILITY_CRAFT_TAILORING;
  GET_CRAFT(ch).crafting_method = SCMD_NEWCRAFT_CREATE;
  GET_CRAFT(ch).craft_duration = 5;
  resume_craft_activity(ch);
  craft_project_finish_work(ch);
  resumed = craft_project_carried_weapons(ch) == 2;

  /* A sling supply order that recorded the tailor recipe skill starts at the tannery. */
  craft_project_ready_sling(ch);
  GET_CRAFT(ch).crafting_method = SCMD_NEWCRAFT_SUPPLYORDER;
  GET_CRAFT(ch).crafting_item_type = ITEM_WEAPON;
  GET_CRAFT(ch).supply_num_required = 2;
  GET_CRAFT(ch).skill_type = CRAFT_SKILL_TAILOR;
  craft_project_reset_output(&f);
  start_supply_order(ch);
  ordered = primary_activity_snapshot(ch, &snapshot) && snapshot.type == PRIMARY_ACTIVITY_CRAFT;

  /* Its reward counts leatherworking ranks, not the tailoring ranks the record names. */
  SET_ABILITY(ch, ABILITY_CRAFT_LEATHERWORKING, 0);
  unskilled_reward = calculate_supply_order_reward(ch);
  SET_ABILITY(ch, ABILITY_CRAFT_TAILORING, 40);
  tailoring_reward = calculate_supply_order_reward(ch);
  SET_ABILITY(ch, ABILITY_CRAFT_TAILORING, 0);
  SET_ABILITY(ch, ABILITY_CRAFT_LEATHERWORKING, 40);
  leatherworking_reward = calculate_supply_order_reward(ch);
  primary_activity_cancel(ch, PRIMARY_ACTIVITY_END_PLAYER_CANCELLED, false);
  reset_supply_order(ch);

  if (GET_EQ(ch, WEAR_CRAFT_KNIFE) != NULL)
    extract_obj(unequip_char(ch, WEAR_CRAFT_KNIFE));
  while (ch->carrying != NULL)
    extract_obj(ch->carrying);
  domain_event_runtime_shutdown();
  event_free_all();
  if (parsed)
    craft_project_free_parsed_prototype(&protos[0]);
  obj_proto = f.object_proto;
  obj_index = f.object_index;
  top_of_objt = 1;
  craft_project_end(&f);

  CuAssertTrue(tc, parsed);
  CuAssertIntEquals(tc, 74, hide_variants);
  CuAssertTrue(tc, mapped);
  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, worn);
  CuAssertTrue(tc, listed);
  CuAssertTrue(tc, started);
  CuAssertTrue(tc, completed);
  CuAssertTrue(tc, resumed);
  CuAssertTrue(tc, ordered);
  CuAssertIntEquals(tc, unskilled_reward, tailoring_reward);
  CuAssertTrue(tc, leatherworking_reward > unskilled_reward);
}

/* Room harvesting kept a second tool rule, any object in the harvest slot (issue 219): it takes the
 * one rule, a crafting tool for the skill that harvests the room's material, worn in that skill's
 * slot. Coal, which mining harvests, had no tool under the old rule, and its refusal said nothing. */
void Test_room_harvest_takes_only_a_tool_for_its_skill(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data pick;
  bool bare, other_object, other_skill, mining_tool, coal, told;

  craft_project_begin(&f);
  world[0].harvest_material = CRAFT_MAT_IRON;
  clear_object(&pick);
  GET_OBJ_TYPE(&pick) = ITEM_OTHER;
  bare = has_proper_harvesting_tool_equipped(ch);
  GET_EQ(ch, WEAR_CRAFT_PICKAXE) = &pick;
  other_object = has_proper_harvesting_tool_equipped(ch);
  GET_OBJ_TYPE(&pick) = ITEM_CRAFTING_TOOL;
  GET_OBJ_VAL(&pick, 0) = ABILITY_HARVEST_FORESTRY;
  other_skill = has_proper_harvesting_tool_equipped(ch);
  GET_OBJ_VAL(&pick, 0) = ABILITY_HARVEST_MINING;
  mining_tool = has_proper_harvesting_tool_equipped(ch);
  world[0].harvest_material = CRAFT_MAT_COAL;
  coal = has_proper_harvesting_tool_equipped(ch);
  GET_EQ(ch, WEAR_CRAFT_PICKAXE) = NULL;
  craft_project_reset_output(&f);
  show_harvesting_tool_needed(ch);
  told = strstr(f.descriptor.output, "You need a pickaxe equipped to harvest") != NULL &&
         strstr(f.descriptor.output, "a crafting tool made for mining") != NULL;
  world[0].harvest_material = CRAFT_MAT_NONE;
  craft_project_end(&f);

  CuAssertTrue(tc, !bare);
  CuAssertTrue(tc, !other_object);
  CuAssertTrue(tc, !other_skill);
  CuAssertTrue(tc, mining_tool);
  CuAssertTrue(tc, coal);
  CuAssertTrue(tc, told);
}

void Test_supply_order_mobile_runs_every_supplyorder_subcommand(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool created_commands = false, handled = false, materials_reached = false, cancel_reached = false,
       info_reached = false;
  int supplyorder_cmd;

  craft_project_begin(&f);
  craft_project_add_quartermaster(&f);
  if (complete_cmd_info == NULL)
  {
    create_command_list();
    created_commands = true;
  }
  supplyorder_cmd = find_command("supplyorder");
  if (supplyorder_cmd >= 0)
  {
    handled = new_supply_orders(ch, &f.quartermaster, supplyorder_cmd, "materials") != 0;
    materials_reached = craft_project_output_has(&f, "don't have a supply order.");
    craft_project_reset_output(&f);
    (void)new_supply_orders(ch, &f.quartermaster, supplyorder_cmd, "cancel");
    cancel_reached = craft_project_output_has(&f, "don't have a supply order to abandon");
    craft_project_reset_output(&f);
    (void)new_supply_orders(ch, &f.quartermaster, supplyorder_cmd, "info");
    info_reached = craft_project_output_has(&f, "don't have a supply order in progress");
  }
  if (created_commands)
    free_command_list();
  craft_project_end(&f);

  CuAssertTrue(tc, supplyorder_cmd >= 0);
  CuAssertTrue(tc, handled);
  CuAssertTrue(tc, materials_reached);
  CuAssertTrue(tc, cancel_reached);
  CuAssertTrue(tc, info_reached);
}

void Test_golem_construction_keeps_the_chosen_wood(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  enum domain_event_status runtime;
  int mote;
  bool started, kept;

  craft_project_begin(&f);
  event_free_all();
  event_init();
  runtime = domain_event_runtime_init();
  SET_FEAT(ch, FEAT_CONSTRUCT_WOOD_GOLEM, 1);
  /* Maple is the only wood on hand; ash is the requirement table's placeholder. */
  GET_CRAFT_MAT(ch, CRAFT_MAT_MAPLE_WOOD) = 100;
  GET_CRAFT_MAT(ch, CRAFT_MAT_BRONZE) = 100;
  for (mote = 1; mote < NUM_CRAFT_MOTES; mote++)
    GET_CRAFT_MOTES(ch, mote) = 100;
  GET_CRAFT(ch).golem_type = GOLEM_TYPE_WOOD;
  GET_CRAFT(ch).golem_size = GOLEM_SIZE_SMALL;

  started = begin_golem_craft(ch);
  kept = GET_CRAFT(ch).golem_materials[0][0] == CRAFT_MAT_MAPLE_WOOD;
  primary_activity_cancel(ch, PRIMARY_ACTIVITY_END_COMMAND, false);
  SET_FEAT(ch, FEAT_CONSTRUCT_WOOD_GOLEM, 0);

  domain_event_runtime_shutdown();
  event_free_all();
  craft_project_end(&f);

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, runtime);
  CuAssertTrue(tc, started);
  CuAssertTrue(tc, kept);
}

void Test_golem_work_that_ends_leaves_supply_orders_available(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct index_data mob_index_entry;
  struct index_data *saved_mob_index = mob_index;
  mob_rnum saved_top_of_mobt = top_of_mobt;
  enum domain_event_status runtime;
  int mote;
  bool started, cancel_cleared, requested_after_cancel, finish_cleared, requested_after_finish;

  craft_project_begin(&f);
  craft_project_add_quartermaster(&f);
  event_free_all();
  event_init();
  runtime = domain_event_runtime_init();
  SET_FEAT(ch, FEAT_CONSTRUCT_WOOD_GOLEM, 1);
  GET_CRAFT_MAT(ch, CRAFT_MAT_MAPLE_WOOD) = 100;
  GET_CRAFT_MAT(ch, CRAFT_MAT_BRONZE) = 100;
  for (mote = 1; mote < NUM_CRAFT_MOTES; mote++)
    GET_CRAFT_MOTES(ch, mote) = 100;
  GET_CRAFT(ch).golem_type = GOLEM_TYPE_WOOD;
  GET_CRAFT(ch).golem_size = GOLEM_SIZE_SMALL;

  /* Cancelled work keeps the golem project for another start. */
  started = begin_golem_craft(ch);
  primary_activity_cancel(ch, PRIMARY_ACTIVITY_END_COMMAND, false);
  cancel_cleared =
      GET_CRAFT(ch).crafting_method == 0 && GET_CRAFT(ch).golem_type == GOLEM_TYPE_WOOD;
  newcraft_supplyorder(ch, "request");
  requested_after_cancel = player_has_supply_order(ch);
  reset_supply_order(ch);

  /* Finished work: with no golem prototype loaded, completion ends the project unbuilt. */
  memset(&mob_index_entry, 0, sizeof(mob_index_entry));
  mob_index_entry.vnum = 1;
  mob_index = &mob_index_entry;
  top_of_mobt = 0;
  GET_CRAFT(ch).crafting_method = SCMD_NEWCRAFT_GOLEM;
  craft_golem_complete(ch);
  finish_cleared = GET_CRAFT(ch).crafting_method == 0;
  craft_project_reset_output(&f);
  newcraft_supplyorder(ch, "request");
  requested_after_finish = player_has_supply_order(ch);
  reset_supply_order(ch);
  mob_index = saved_mob_index;
  top_of_mobt = saved_top_of_mobt;

  SET_FEAT(ch, FEAT_CONSTRUCT_WOOD_GOLEM, 0);
  domain_event_runtime_shutdown();
  event_free_all();
  craft_project_end(&f);

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, runtime);
  CuAssertTrue(tc, started);
  CuAssertTrue(tc, cancel_cleared);
  CuAssertTrue(tc, requested_after_cancel);
  CuAssertTrue(tc, finish_cleared);
  CuAssertTrue(tc, requested_after_finish);
}

void Test_craft_material_bundles_keep_their_hide_grade(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int bundle_value, high_after_unstore, high_after_store, low_after_store;

  craft_project_begin(&f);
  SET_BIT_AR(PRF_FLAGS(ch), PRF_HOLYLIGHT);
  GET_CRAFT_MAT(ch, CRAFT_MAT_HIGH_GRADE_HIDE) = 8;

  do_list_craft_materials(ch, "unstore 5 high grade hide", 0, 0);
  bundle_value = ch->carrying != NULL ? GET_OBJ_VAL(ch->carrying, 1) : -1;
  high_after_unstore = GET_CRAFT_MAT(ch, CRAFT_MAT_HIGH_GRADE_HIDE);
  do_list_craft_materials(ch, "store bundle", 0, 0);
  high_after_store = GET_CRAFT_MAT(ch, CRAFT_MAT_HIGH_GRADE_HIDE);
  low_after_store = GET_CRAFT_MAT(ch, CRAFT_MAT_LOW_GRADE_HIDE);
  craft_project_end(&f);

  CuAssertIntEquals(tc, CRAFT_MAT_HIGH_GRADE_HIDE, bundle_value);
  CuAssertIntEquals(tc, 3, high_after_unstore);
  CuAssertIntEquals(tc, 8, high_after_store);
  CuAssertIntEquals(tc, 0, low_after_store);
}

void Test_reforge_matches_abbreviations_and_numbered_bows(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *weapon;
  enum domain_event_status runtime;
  int abbreviated = -1, numbered = -1;

  craft_project_begin(&f);
  craft_project_start_events();
  runtime = domain_event_runtime_init();
  weapon = craft_project_reforgeable_dagger();
  if (weapon != NULL)
  {
    obj_to_char(weapon, ch);
    /* The reforge resolves when its activity completes, not at the command. */
    do_reforge_new(ch, "weapon khop", 0, 0);
    abbreviated = GET_OBJ_VAL(weapon, 0) == WEAPON_TYPE_DAGGER ? -2 : -3;
    craft_project_advance_seconds(8);
    abbreviated = abbreviated == -2 ? GET_OBJ_VAL(weapon, 0) : abbreviated;
    do_reforge_new(ch, "khopesh composite long bow (2)", 0, 0);
    craft_project_advance_seconds(8);
    numbered = GET_OBJ_VAL(weapon, 0);
  }
  domain_event_runtime_shutdown();
  event_free_all();
  craft_project_end(&f);

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, runtime);
  CuAssertIntEquals(tc, WEAPON_TYPE_KHOPESH, abbreviated);
  CuAssertIntEquals(tc, WEAPON_TYPE_COMPOSITE_LONGBOW_2, numbered);
}

void Test_crafting_kit_reforge_needs_exactly_one_item(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *kit, *first, *second;
  enum domain_event_status runtime;
  char argument[MAX_INPUT_LENGTH];
  bool created_commands = false, refused = false;
  int reforge_cmd, reforged = -1;

  craft_project_begin(&f);
  craft_project_start_events();
  runtime = domain_event_runtime_init();
  if (complete_cmd_info == NULL)
  {
    create_command_list();
    created_commands = true;
  }
  reforge_cmd = find_command("reforge");
  kit = read_object(WEAPON_PROTO, VIRTUAL);
  first = craft_project_reforgeable_dagger();
  second = craft_project_reforgeable_dagger();
  if (kit != NULL && first != NULL && second != NULL)
  {
    GET_OBJ_TYPE(kit) = ITEM_CONTAINER;
    obj_to_char(kit, ch);
    obj_to_obj(first, kit);
    obj_to_obj(second, kit);
    snprintf(argument, sizeof(argument), "khop");
    crafting_kit(ch, kit, reforge_cmd, argument);
    refused = craft_project_output_has(&f, "Only one item should be inside the kit") &&
              GET_OBJ_VAL(first, 0) == WEAPON_TYPE_DAGGER &&
              GET_OBJ_VAL(second, 0) == WEAPON_TYPE_DAGGER;

    /* With one item left, the abbreviation selects the khopesh. */
    obj_from_obj(second);
    extract_obj(second);
    snprintf(argument, sizeof(argument), "khop");
    crafting_kit(ch, kit, reforge_cmd, argument);
    reforged = GET_OBJ_VAL(first, 0) == WEAPON_TYPE_DAGGER ? -2 : -3;
    craft_project_advance_seconds(8);
    reforged = reforged == -2 ? GET_OBJ_VAL(first, 0) : reforged;
  }
  if (created_commands)
    free_command_list();
  domain_event_runtime_shutdown();
  event_free_all();
  craft_project_end(&f);

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, runtime);
  CuAssertTrue(tc, reforge_cmd >= 0);
  CuAssertTrue(tc, refused);
  CuAssertIntEquals(tc, WEAPON_TYPE_KHOPESH, reforged);
}

/* ---- Material identity and checked balance credits (crafting consolidation, Phase 1) ---- */

#include "../../src/craft/brew.h"
#include "../../src/obj/objsave.h"

#include <limits.h>

/** A test prototype: its vnum, object material, the balance it stores as (CRAFT_MAT_NONE:
 * refused or object-only), and a keyword. */
struct craft_test_prototype
{
  obj_vnum vnum;
  int object_material;
  int balance;
  const char *keyword;
};

/** Legacy node and shop prototypes and the balance each stores as (CRAFT_MAT_NONE: refused). */
static const struct craft_test_prototype craft_legacy_prototypes[] = {
    {WOOD_MATERIAL, MATERIAL_WOOD, CRAFT_MAT_ASH_WOOD, "planks"},
    {ALDERWOOD_MATERIAL, MATERIAL_WOOD, CRAFT_MAT_ASH_WOOD, "alderwood"},
    {YEW_MATERIAL, MATERIAL_WOOD, CRAFT_MAT_MAPLE_WOOD, "yew"},
    {OAK_MATERIAL, MATERIAL_WOOD, CRAFT_MAT_MAHAGONY_WOOD, "oak"},
    {DARKWOOD_MATERIAL, MATERIAL_DARKWOOD, CRAFT_MAT_IRONWOOD, "darkwood"},
    {LEATHER_MQ_MATERIAL, MATERIAL_LEATHER, CRAFT_MAT_MEDIUM_GRADE_HIDE, "studded"},
    {LEATHER_HQ_MATERIAL, MATERIAL_LEATHER, CRAFT_MAT_HIGH_GRADE_HIDE, "cured"},
    {VELVET_MATERIAL, MATERIAL_VELVET, CRAFT_MAT_COTTON, "velvet"},
    {BURLAP_MATERIAL, MATERIAL_BURLAP, CRAFT_MAT_HEMP, "burlap"},
    {FOS_BIRD_MATERIAL, MATERIAL_STONE, CRAFT_MAT_NONE, "birdegg"},
    {FOS_WYVERN_MATERIAL, MATERIAL_STONE, CRAFT_MAT_NONE, "wyvernegg"},
    {FOS_DRAGON_MATERIAL, MATERIAL_STONE, CRAFT_MAT_NONE, "dragonegg"},
    {FOS_LIZARD_MATERIAL, MATERIAL_STONE, CRAFT_MAT_NONE, "lizardegg"},
};
#define NUM_CRAFT_LEGACY_PROTOTYPES                                                                \
  ((int)(sizeof(craft_legacy_prototypes) / sizeof(craft_legacy_prototypes[0])))
#define MAX_CRAFT_TEST_PROTOTYPES 24

/** A larger, sorted object index holding the fixture's two prototypes plus the given material
 * prototypes, so read_object(), real_object(), and GET_OBJ_VNUM() see the real vnums. */
static struct index_data craft_legacy_index[MAX_CRAFT_TEST_PROTOTYPES + 2];
static struct obj_data craft_legacy_proto[MAX_CRAFT_TEST_PROTOTYPES + 2];

static void craft_project_use_prototypes(struct craft_project_fixture *f,
                                         const struct craft_test_prototype *rows, int rows_count)
{
  int i, j, count = 0;
  struct index_data index_swap;
  struct obj_data proto_swap;

  memset(craft_legacy_index, 0, sizeof(craft_legacy_index));
  memset(craft_legacy_proto, 0, sizeof(craft_legacy_proto));
  for (i = 0; i < 2; i++)
  {
    craft_legacy_index[count] = f->object_index[i];
    craft_legacy_proto[count] = f->object_proto[i];
    count++;
  }
  for (i = 0; i < rows_count && i < MAX_CRAFT_TEST_PROTOTYPES; i++)
  {
    clear_object(&craft_legacy_proto[count]);
    GET_OBJ_TYPE(&craft_legacy_proto[count]) = ITEM_MATERIAL;
    GET_OBJ_MATERIAL(&craft_legacy_proto[count]) = rows[i].object_material;
    GET_OBJ_VAL(&craft_legacy_proto[count], 0) = 2;
    SET_BIT_AR(GET_OBJ_WEAR(&craft_legacy_proto[count]), ITEM_WEAR_TAKE);
    craft_legacy_proto[count].name = CuMutableString(rows[i].keyword);
    craft_legacy_proto[count].short_description = CuMutableString("a legacy material");
    craft_legacy_proto[count].description = CuMutableString("A legacy material lies here.");
    craft_legacy_index[count].vnum = rows[i].vnum;
    count++;
  }
  /* Insertion sort by vnum, keeping index and prototype rows together. */
  for (i = 1; i < count; i++)
  {
    for (j = i; j > 0 && craft_legacy_index[j - 1].vnum > craft_legacy_index[j].vnum; j--)
    {
      index_swap = craft_legacy_index[j];
      craft_legacy_index[j] = craft_legacy_index[j - 1];
      craft_legacy_index[j - 1] = index_swap;
      proto_swap = craft_legacy_proto[j];
      craft_legacy_proto[j] = craft_legacy_proto[j - 1];
      craft_legacy_proto[j - 1] = proto_swap;
    }
  }
  for (i = 0; i < count; i++)
    craft_legacy_proto[i].item_number = i;
  obj_index = craft_legacy_index;
  obj_proto = craft_legacy_proto;
  top_of_objt = count - 1;
}

static void craft_project_use_legacy_prototypes(struct craft_project_fixture *f)
{
  craft_project_use_prototypes(f, craft_legacy_prototypes, NUM_CRAFT_LEGACY_PROTOTYPES);
}

void Test_craft_imbue_lists_the_curated_catalog(CuTest *tc)
{
  struct craft_project_fixture f;
  const char *root = getenv("LUMINARI_TEST_ROOT");
  char path[PATH_MAX], line[512], name[128], expected[192];
  FILE *catalog;
  int circle, count, listed;
  bool hit, match = true;

  snprintf(path, sizeof(path), "%s/docs/ongoing-projects/spells-through-third-circle.md",
           root != NULL ? root : ".");
  catalog = fopen(path, "r");
  CuAssertPtrNotNull(tc, catalog);

  craft_project_begin(&f);
  if (!spell_info[SPELL_RESISTANCE].name)
    mag_assign_spells();
  for (int artificer = 0; artificer <= 1; artificer++)
  {
    craft_project_reset_output(&f);
    CLASS_LEVEL((&f.ch), CLASS_ARTIFICER) = artificer;
    do_craft(&f.ch, CuMutableString("imbue list"), 0, 0);
    circle = count = listed = 0;
    hit = false;
    CuAssertIntEquals(tc, 0, fseek(catalog, 0, SEEK_SET));
    while (fgets(line, sizeof(line), catalog) != NULL)
    {
      if (strncmp(line, "## 1st circle", 13) == 0)
        circle = 1;
      else if (strncmp(line, "## 2nd circle", 13) == 0)
        circle = 2;
      else if (strncmp(line, "### Defensive", 13) == 0)
        hit = false;
      else if (strncmp(line, "### Offensive", 13) == 0)
        hit = true;
      else if (sscanf(line, "- \"%127[^\"]\"", name) == 1)
      {
        snprintf(expected, sizeof(expected), "%s circle, %s: %s\r\n", circle == 1 ? "1st" : "2nd",
                 hit ? "on weapon hit" : "periodic self-cast", name);
        match = match && craft_project_output_has(&f, expected) == (circle == 1 || artificer);
        count++;
      }
    }
    for (const char *row = f.descriptor.output; (row = strstr(row, " circle, ")) != NULL; row++)
      listed++;
    match = match && count == 86 && listed == (artificer ? 86 : 45);
  }
  fclose(catalog);
  craft_project_end(&f);
  CuAssertTrue(tc, match);
}

void Test_craft_imbue_rechecks_the_exact_target_recipe_and_essence(CuTest *tc)
{
  const struct craft_test_prototype essence_row = {MAGICAL_ESSENCE, 0, 0, "essence"};
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *first, *second, *weapon, *essence, *replacement;
  unsigned long saved_pulse = pulse;
  bool two_circles, denied, wrong_mode, numbered_target, cancelled, swapped;

  craft_project_begin(&f);
  craft_project_use_prototypes(&f, &essence_row, 1);
  craft_project_start_events();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  if (!spell_info[SPELL_RESISTANCE].name)
    mag_assign_spells();
  GET_POS(ch) = POS_STANDING;
  SET_ABILITY(ch, ABILITY_CRAFT_ALCHEMY, 1);
  GET_OBJ_TYPE(&obj_proto[real_object(MAGICAL_ESSENCE)]) = ITEM_ESSENCE;
  first = read_object(ITEM_PROTOTYPE, VIRTUAL);
  second = read_object(ITEM_PROTOTYPE, VIRTUAL);
  essence = read_object(MAGICAL_ESSENCE, VIRTUAL);
  weapon = craft_project_reforgeable_dagger();
  SET_BIT_AR(GET_OBJ_WEAR(first), ITEM_WEAR_HEAD);
  SET_BIT_AR(GET_OBJ_WEAR(second), ITEM_WEAR_HEAD);
  SET_BIT_AR(GET_OBJ_WEAR(weapon), ITEM_WEAR_WIELD);
  obj_to_char(second, ch);
  obj_to_char(first, ch);
  obj_to_char(weapon, ch);
  obj_to_char(essence, ch);

  do_craft(ch, CuMutableString("imbue item barkskin"), 0, 0);
  do_craft(ch, CuMutableString("imbue weapon shocking grasp"), 0, 0);
  denied = ch->primary_activity == NULL && craft_project_output_has(&f, "Only an Artificer");
  craft_project_reset_output(&f);
  do_craft(ch, CuMutableString("imbue item magic missile"), 0, 0);
  wrong_mode = ch->primary_activity == NULL && craft_project_output_has(&f, "wieldable weapon");
  craft_project_reset_output(&f);

  CLASS_LEVEL(ch, CLASS_ARTIFICER) = 1;
  do_newcraft(ch, CuMutableString("imbue weapon shocking grasp"), 0, SCMD_NEWCRAFT_CREATE);
  two_circles = ch->gear_imbue_in_progress;
  craft_cancel_imbue_on_disconnect(ch);
  do_craft(ch, CuMutableString("imbue item barkskin"), 0, 0);
  two_circles = two_circles && ch->gear_imbue_in_progress;
  craft_cancel_imbue_on_disconnect(ch);
  cancelled = ch->primary_activity == NULL && !obj_has_gear_spells(weapon) &&
              !obj_has_gear_spells(first) && essence->carried_by == ch;

  CLASS_LEVEL(ch, CLASS_ARTIFICER) = 0;
  first->wpn_spells[2].spellnum = SPELL_DEATH_WARD;
  do_craft(ch, CuMutableString("imbue 2.item resistance"), 0, 0);
  numbered_target = ch->gear_imbue_in_progress;
  obj_from_char(essence);
  replacement = read_object(MAGICAL_ESSENCE, VIRTUAL);
  obj_to_char(replacement, ch);
  craft_project_advance_seconds(1);
  swapped = ch->primary_activity == NULL && !obj_has_gear_spells(second) &&
            replacement->carried_by == ch && essence->carried_by == NULL;
  extract_obj(essence);
  craft_project_end(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  pulse = saved_pulse;

  CuAssertTrue(tc, denied);
  CuAssertTrue(tc, wrong_mode);
  CuAssertTrue(tc, two_circles);
  CuAssertTrue(tc, cancelled);
  CuAssertTrue(tc, numbered_target);
  CuAssertTrue(tc, swapped);
}

void Test_craft_prototype_table_names_every_legacy_material(CuTest *tc)
{
  int i, material;

  for (i = 0; i < NUM_CRAFT_LEGACY_PROTOTYPES; i++)
  {
    material = -1;
    CuAssertTrue(tc, craft_material_for_prototype(craft_legacy_prototypes[i].vnum, &material));
    CuAssertIntEquals(tc, craft_legacy_prototypes[i].balance, material);
  }
  CuAssertTrue(tc, !craft_material_for_prototype(ONYX_MATERIAL, &material));
  CuAssertTrue(tc, !craft_material_for_prototype(NOTHING, &material));
  CuAssertIntEquals(tc, 4, material_grade(CRAFT_MAT_COTTON));
  CuAssertIntEquals(tc, 4, material_grade(CRAFT_MAT_SILK));
  CuAssertIntEquals(tc, 5, material_grade(CRAFT_MAT_SATIN));
  CuAssertIntEquals(tc, CRAFT_MAT_ASH_WOOD, obj_material_to_craft_material(MATERIAL_WOOD));
  CuAssertIntEquals(tc, CRAFT_MAT_HEMP, obj_material_to_craft_material(MATERIAL_BURLAP));
}

/** Every Decision 2 row stores into its named balance, and a fossil egg is refused without
 * extraction (it must not store as stone). */
void Test_craft_store_credits_legacy_prototypes_and_refuses_eggs(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *obj;
  char command[64];
  int i, before, stored[NUM_CRAFT_LEGACY_PROTOTYPES], kept[NUM_CRAFT_LEGACY_PROTOTYPES];
  int stone_after;

  craft_project_begin(&f);
  craft_project_use_legacy_prototypes(&f);
  SET_BIT_AR(PRF_FLAGS(ch), PRF_HOLYLIGHT);
  for (i = 0; i < NUM_CRAFT_LEGACY_PROTOTYPES; i++)
  {
    obj = read_object(craft_legacy_prototypes[i].vnum, VIRTUAL);
    CuAssertPtrNotNull(tc, obj);
    obj_to_char(obj, ch);
    before = craft_legacy_prototypes[i].balance != CRAFT_MAT_NONE
                 ? GET_CRAFT_MAT(ch, craft_legacy_prototypes[i].balance)
                 : 0;
    snprintf(command, sizeof(command), "store %s", craft_legacy_prototypes[i].keyword);
    do_list_craft_materials(ch, command, 0, 0);
    stored[i] = craft_legacy_prototypes[i].balance != CRAFT_MAT_NONE
                    ? GET_CRAFT_MAT(ch, craft_legacy_prototypes[i].balance) - before
                    : 0;
    kept[i] = ch->carrying == obj;
    if (kept[i])
      extract_obj(obj);
  }
  stone_after = GET_CRAFT_MAT(ch, CRAFT_MAT_STONE);
  craft_project_end(&f);

  for (i = 0; i < NUM_CRAFT_LEGACY_PROTOTYPES; i++)
  {
    if (craft_legacy_prototypes[i].balance != CRAFT_MAT_NONE)
    {
      CuAssertIntEquals(tc, 2, stored[i]);
      CuAssertIntEquals(tc, 0, kept[i]);
    }
    else
    {
      CuAssertIntEquals(tc, 1, kept[i]);
    }
  }
  CuAssertIntEquals(tc, 0, stone_after);
}

static struct obj_data *reload_craft_bundle(CuTest *tc, struct char_data *ch,
                                            struct obj_data *bundle)
{
  struct obj_data *loaded = NULL;
  obj_save_data *records, *record;
  FILE *file;

  file = tmpfile();
  CuAssertPtrNotNull(tc, file);
  if (file == NULL)
    return NULL;
  CuAssertIntEquals(tc, 1, test_objsave_save_obj_record(bundle, ch, file, 0));
  extract_obj(bundle);
  CuAssertIntEquals(tc, 0, fseek(file, 0, SEEK_SET));
  records = objsave_parse_objects(file);
  fclose(file);
  for (record = records; record != NULL; record = record->next)
  {
    if (record->obj != NULL && loaded == NULL)
      loaded = record->obj;
    else if (record->obj != NULL)
      extract_obj(record->obj);
  }
  while (records != NULL)
  {
    record = records->next;
    free(records);
    records = record;
  }
  return loaded;
}

/** A generic high-hide bundle keeps its grade, and an unstored bundle written to and read
 * back from an object file still stores as the same material and quantity. */
void Test_craft_unstored_bundle_keeps_its_identity_through_an_object_file(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *bundle, *loaded;
  int loaded_value = -1, loaded_quantity = -1, high_after_store = -1, low_after_store = -1;

  craft_project_begin(&f);
  SET_BIT_AR(PRF_FLAGS(ch), PRF_HOLYLIGHT);
  GET_CRAFT_MAT(ch, CRAFT_MAT_HIGH_GRADE_HIDE) = 8;
  do_list_craft_materials(ch, "unstore 5 high grade hide", 0, 0);
  bundle = ch->carrying;
  CuAssertPtrNotNull(tc, bundle);

  loaded = reload_craft_bundle(tc, ch, bundle);
  if (loaded != NULL)
  {
    loaded_value = GET_OBJ_VAL(loaded, 1);
    loaded_quantity = GET_OBJ_VAL(loaded, 0);
    obj_to_char(loaded, ch);
    do_list_craft_materials(ch, "store bundle", 0, 0);
    high_after_store = GET_CRAFT_MAT(ch, CRAFT_MAT_HIGH_GRADE_HIDE);
    low_after_store = GET_CRAFT_MAT(ch, CRAFT_MAT_LOW_GRADE_HIDE);
  }
  craft_project_end(&f);

  CuAssertPtrNotNull(tc, loaded);
  CuAssertIntEquals(tc, CRAFT_MAT_HIGH_GRADE_HIDE, loaded_value);
  CuAssertIntEquals(tc, 5, loaded_quantity);
  CuAssertIntEquals(tc, 8, high_after_store);
  CuAssertIntEquals(tc, 0, low_after_store);
}

void Test_craft_mote_bundle_transfers_between_players_after_reload(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data other, *recipient = &other, *ch = &f.ch;
  struct player_special_data specials = {0};
  struct obj_data *bundle;

  craft_project_begin(&f);
  clear_char(recipient);
  recipient->player_specials = &specials;
  recipient->player.name = CuMutableString("Recipient");
  GET_LEVEL(recipient) = 30;
  IN_ROOM(recipient) = IN_ROOM(ch);
  ch->next_in_room = recipient;
  SET_BIT_AR(PRF_FLAGS(recipient), PRF_HOLYLIGHT);
  GET_CRAFT_MOTES(ch, CRAFTING_MOTE_LIGHTNING) = 9;
  GET_CRAFT_MOTES(recipient, CRAFTING_MOTE_LIGHTNING) = 2;
  do_list_craft_materials(ch, "unstore 5 lightning motes", 0, 0);
  CuAssertPtrNotNull(tc, ch->carrying);
  CuAssertIntEquals(tc, 4, GET_CRAFT_MOTES(ch, CRAFTING_MOTE_LIGHTNING));
  bundle = reload_craft_bundle(tc, ch, ch->carrying);
  CuAssertPtrNotNull(tc, bundle);
  obj_to_char(bundle, ch);
  CuAssertTrue(tc, perform_give(ch, recipient, bundle));
  do_list_craft_materials(recipient, "store bundle", 0, 0);
  CuAssertTrue(tc, !recipient->carrying && !ch->carrying);
  CuAssertIntEquals(tc, 7, GET_CRAFT_MOTES(recipient, CRAFTING_MOTE_LIGHTNING));
  CuAssertIntEquals(tc, 0, GET_CRAFT_MOTES(recipient, CRAFTING_MOTE_LIGHT));
  craft_project_end(&f);
}

void Test_craft_mote_bundles_round_trip_all_elements(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int i;

  craft_project_begin(&f);
  SET_BIT_AR(PRF_FLAGS(ch), PRF_HOLYLIGHT);
  for (i = 1; i < NUM_CRAFT_MOTES; i++)
  {
    char command[MAX_INPUT_LENGTH];

    GET_CRAFT_MOTES(ch, i) = 3;
    snprintf(command, sizeof(command), "unstore 3 %s", crafting_motes[i]);
    do_list_craft_materials(ch, command, 0, 0);
    CuAssertIntEquals(tc, 0, GET_CRAFT_MOTES(ch, i));
    do_list_craft_materials(ch, "store mote", 0, 0);
    CuAssertIntEquals(tc, 3, GET_CRAFT_MOTES(ch, i));
    CuAssertIntEquals(tc, 0, GET_CRAFT_MAT(ch, i));
    CuAssertTrue(tc, !ch->carrying);
  }
  craft_project_end(&f);
}

void Test_craft_mote_bundle_refusals_preserve_units(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *bundle;

  craft_project_begin(&f);
  SET_BIT_AR(PRF_FLAGS(ch), PRF_HOLYLIGHT);
  GET_CRAFT_MOTES(ch, CRAFTING_MOTE_LIGHT) = 3;
  do_list_craft_materials(ch, "unstore 4 light", 0, 0);
  do_list_craft_materials(ch, "unstore 1 li", 0, 0);
  do_list_craft_materials(ch, "unstore 0 light", 0, 0);
  do_list_craft_materials(ch, "unstore 2x light", 0, 0);
  CuAssertTrue(tc, !ch->carrying);
  CuAssertIntEquals(tc, 3, GET_CRAFT_MOTES(ch, CRAFTING_MOTE_LIGHT));
  do_list_craft_materials(ch, "unstore 2 light", 0, 0);
  bundle = ch->carrying;
  CuAssertPtrNotNull(tc, bundle);
  GET_CRAFT_MOTES(ch, CRAFTING_MOTE_LIGHT) = INT_MAX;
  do_list_craft_materials(ch, "store bundle", 0, 0);
  CuAssertTrue(tc, ch->carrying == bundle);
  CuAssertIntEquals(tc, INT_MAX, GET_CRAFT_MOTES(ch, CRAFTING_MOTE_LIGHT));
  GET_OBJ_VAL(bundle, 2) = NUM_CRAFT_MOTES;
  do_list_craft_materials(ch, "store bundle", 0, 0);
  CuAssertTrue(tc, ch->carrying == bundle);
  craft_project_end(&f);
}

void Test_craft_store_refuses_overflow_and_keeps_the_bundle(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *bundle;
  int balance_after, kept, refused;

  craft_project_begin(&f);
  SET_BIT_AR(PRF_FLAGS(ch), PRF_HOLYLIGHT);
  GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL) = 5;
  do_list_craft_materials(ch, "unstore 5 steel", 0, 0);
  bundle = ch->carrying;
  CuAssertPtrNotNull(tc, bundle);
  GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL) = INT_MAX - 1;
  craft_project_reset_output(&f);
  do_list_craft_materials(ch, "store bundle", 0, 0);
  balance_after = GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL);
  kept = ch->carrying == bundle;
  refused = craft_project_output_has(&f, "storage space");
  craft_project_end(&f);

  CuAssertIntEquals(tc, INT_MAX - 1, balance_after);
  CuAssertIntEquals(tc, 1, kept);
  CuAssertIntEquals(tc, 1, refused);
  CuAssertTrue(tc, !craft_balance_can_add(NULL, CRAFT_MAT_STEEL, 1));
  CuAssertTrue(tc, !craft_mote_can_add(NULL, CRAFTING_MOTE_AIR, 1));
}

/** A project refund the balance cannot accept leaves the allocation on the project. */
void Test_craft_capped_refund_keeps_its_allocation(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int steel_after, hide_after, steel_allocated, hide_allocated, enhancement_after, motes_after;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL) = INT_MAX - 2;
  GET_CRAFT_MAT(ch, CRAFT_MAT_LOW_GRADE_HIDE) = 0;
  GET_CRAFT(ch).enhancement = 1;
  GET_CRAFT(ch).enhancement_motes_required = 4;
  GET_CRAFT_MOTES(ch, get_enhancement_mote_type(ch, CRAFT_TYPE_WEAPON, WEAPON_TYPE_LONG_SWORD)) =
      INT_MAX;
  reset_craft_materials(ch, FALSE, TRUE);
  reset_current_craft(ch, NULL, FALSE, TRUE);
  steel_after = GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL);
  hide_after = GET_CRAFT_MAT(ch, CRAFT_MAT_LOW_GRADE_HIDE);
  steel_allocated = GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1];
  hide_allocated = GET_CRAFT(ch).materials[CRAFT_GROUP_HIDES][1];
  enhancement_after = GET_CRAFT(ch).enhancement_motes_required;
  motes_after =
      GET_CRAFT_MOTES(ch, get_enhancement_mote_type(ch, CRAFT_TYPE_WEAPON, WEAPON_TYPE_LONG_SWORD));
  craft_project_end(&f);

  CuAssertIntEquals(tc, INT_MAX - 2, steel_after);
  CuAssertIntEquals(tc, 6, steel_allocated);
  CuAssertIntEquals(tc, 1, hide_after);
  CuAssertIntEquals(tc, 0, hide_allocated);
  CuAssertIntEquals(tc, 4, enhancement_after);
  CuAssertIntEquals(tc, INT_MAX, motes_after);
}

/** A reset whose refunds a balance cannot take changes nothing, even when each slot alone would
 * fit: the kept bonuses still name their motes, and a later reset refunds them. */
void Test_craft_refused_reset_keeps_the_bonuses_that_name_their_motes(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int element, motes, i;
  bool kept = TRUE, unchanged_message, refunded = TRUE;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  motes = craft_motes_required(APPLY_STR, 1, BONUS_TYPE_ENHANCEMENT, 0);
  element = crafting_mote_by_bonus_location(APPLY_STR, 0, BONUS_TYPE_ENHANCEMENT);
  for (i = 0; i < 2; i++)
  {
    GET_CRAFT(ch).affected[i].location = APPLY_STR;
    GET_CRAFT(ch).affected[i].modifier = 1;
    GET_CRAFT(ch).affected[i].bonus_type = BONUS_TYPE_ENHANCEMENT;
    GET_CRAFT(ch).motes_required[i] = motes;
  }
  /* Room for one slot's motes, not both. */
  GET_CRAFT_MOTES(ch, element) = INT_MAX - motes;
  reset_current_craft(ch, CuMutableString("bonuses"), TRUE, TRUE);
  reset_current_craft(ch, NULL, TRUE, TRUE);
  for (i = 0; i < 2; i++)
    kept = kept && GET_CRAFT(ch).motes_required[i] == motes &&
           GET_CRAFT(ch).affected[i].location == APPLY_STR;
  kept = kept && GET_CRAFT_MOTES(ch, element) == INT_MAX - motes &&
         GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_WEAPON &&
         GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1] == 6 &&
         GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL) == 0;
  unchanged_message = craft_project_output_has(&f, "project is unchanged") &&
                      !craft_project_output_has(&f, "been refunded");

  GET_CRAFT_MOTES(ch, element) = 0;
  reset_current_craft(ch, NULL, FALSE, TRUE);
  for (i = 0; i < 2; i++)
    refunded =
        refunded && GET_CRAFT(ch).motes_required[i] == 0 && GET_CRAFT(ch).affected[i].location == 0;
  refunded = refunded && GET_CRAFT_MOTES(ch, element) == 2 * motes &&
             GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL) == 6 &&
             GET_CRAFT_MAT(ch, CRAFT_MAT_LOW_GRADE_HIDE) == 1;
  craft_project_end(&f);

  CuAssertTrue(tc, motes > 0 && element != CRAFTING_MOTE_NONE);
  CuAssertTrue(tc, kept);
  CuAssertTrue(tc, unchanged_message);
  CuAssertTrue(tc, refunded);
}

/** A prepared bronze refining project: four copper allocated for two bronze. Refining reads its
 * DC and skill from the bronze recipe. */
static void craft_project_prepare_refining(struct char_data *ch)
{
  GET_CRAFT(ch).refining_materials[0][0] = CRAFT_MAT_COPPER;
  GET_CRAFT(ch).refining_materials[0][1] = 4;
  GET_CRAFT(ch).refining_result[0] = CRAFT_MAT_BRONZE;
  GET_CRAFT(ch).refining_result[1] = 2;
}

/** The staged long sword from craft_project_ready_long_sword(), with the recipe, DC, and skill it
 * held before other work ran. */
static bool craft_project_long_sword_intact(struct char_data *ch, int recipe, int dc, int skill)
{
  return GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_WEAPON &&
         GET_CRAFT(ch).crafting_specific == WEAPON_TYPE_LONG_SWORD &&
         GET_CRAFT(ch).crafting_recipe == recipe && GET_CRAFT(ch).dc == dc &&
         GET_CRAFT(ch).skill_type == skill &&
         GET_CRAFT(ch).materials[CRAFT_GROUP_HARD_METALS][1] == 6 &&
         GET_CRAFT(ch).materials[CRAFT_GROUP_HIDES][1] == 1 && GET_CRAFT(ch).keywords != NULL &&
         strcmp(GET_CRAFT(ch).keywords, "steel long sword") == 0;
}

/** Refining shares the project record with the item project but is separate work: preparing,
 * showing, cancelling, and finishing a refine leave a staged item project with its recipe, DC,
 * skill, and allocations. The die is random, so the completion repeats. */
void Test_refine_work_leaves_a_staged_item_project(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int attempt, recipe, disturbed = 0;
  bool prepared, shown, cancelled;

  craft_project_begin(&f);
  SET_OBJ_FLAG(&f.forge, ITEM_CRAFTING_SMELTER);
  craft_project_ready_long_sword(ch);
  recipe = GET_CRAFT(ch).crafting_recipe;
  GET_CRAFT(ch).dc = 33;
  GET_CRAFT(ch).skill_type = ABILITY_CRAFT_WEAPONSMITHING;
  SET_ABILITY(ch, ABILITY_HARVEST_MINING, 30);
  GET_CRAFT_MAT(ch, CRAFT_MAT_COPPER) = 1;
  GET_CRAFT_MAT(ch, CRAFT_MAT_TIN) = 1;

  do_newcraft(ch, "add bronze", 0, SCMD_NEWCRAFT_REFINE);
  prepared = GET_CRAFT(ch).refining_result[0] == CRAFT_MAT_BRONZE &&
             GET_CRAFT_MAT(ch, CRAFT_MAT_COPPER) == 0 &&
             craft_project_long_sword_intact(ch, recipe, 33, ABILITY_CRAFT_WEAPONSMITHING);
  do_newcraft(ch, "show", 0, SCMD_NEWCRAFT_REFINE);
  shown = craft_project_output_has(&f, "vs. dc of 15");
  do_newcraft(ch, "remove", 0, SCMD_NEWCRAFT_REFINE);
  cancelled = GET_CRAFT(ch).refining_result[0] == 0 && GET_CRAFT_MAT(ch, CRAFT_MAT_COPPER) == 1 &&
              GET_CRAFT_MAT(ch, CRAFT_MAT_TIN) == 1 &&
              craft_project_long_sword_intact(ch, recipe, 33, ABILITY_CRAFT_WEAPONSMITHING);

  for (attempt = 0; attempt < 40; attempt++)
  {
    GET_CRAFT_MAT(ch, CRAFT_MAT_COPPER) = GET_CRAFT_MAT(ch, CRAFT_MAT_TIN) = 1;
    craft_project_reset_output(&f);
    do_newcraft(ch, "add bronze", 0, SCMD_NEWCRAFT_REFINE);
    craft_refine_complete(ch);
    if (GET_CRAFT(ch).refining_result[0] != 0 ||
        !craft_project_long_sword_intact(ch, recipe, 33, ABILITY_CRAFT_WEAPONSMITHING))
      disturbed++;
  }
  craft_project_end(&f);

  CuAssertTrue(tc, prepared);
  CuAssertTrue(tc, shown);
  CuAssertTrue(tc, cancelled);
  CuAssertIntEquals(tc, 0, disturbed);
}

/** The skill total a craft check prints, from attempts whose die shows neither a 1 nor a 20. */
static int craft_project_rolled_skill(struct craft_project_fixture *f)
{
  static const char *const marker = "your skill in weaponsmithing of ";
  const char *found = NULL;
  int attempt;

  for (attempt = 0; attempt < 200 && found == NULL; attempt++)
  {
    craft_project_reset_output(f);
    (void)create_craft_skill_check(&f->ch, &f->hammer, ABILITY_CRAFT_WEAPONSMITHING, "craft", 0, 1,
                                   0);
    found = strstr(f->descriptor.output, marker);
  }
  return found != NULL ? parse_int(found + strlen(marker)) : -1;
}

/** A station gives its bonus to the checks of the skills that use it, and only while it is in the
 * room (issue 216). */
void Test_craft_station_adds_its_bonus_to_matching_checks(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int forge, loom, none, with_station, without_station;
  bool told, silent;

  craft_project_begin(&f);
  f.hammer.short_description = CuMutableString("a hammer");
  forge = crafting_station_bonus(ch, ABILITY_CRAFT_WEAPONSMITHING);
  loom = crafting_station_bonus(ch, ABILITY_CRAFT_TAILORING);
  none = crafting_station_bonus(ch, ABILITY_HARVEST_MINING);
  with_station = craft_project_rolled_skill(&f);
  told = craft_project_output_has(&f, "crafting station here adds +2");

  f.room.contents = NULL;
  without_station = craft_project_rolled_skill(&f);
  silent = !craft_project_output_has(&f, "crafting station here");
  craft_project_end(&f);

  CuAssertIntEquals(tc, CRAFT_STATION_BONUS, forge);
  CuAssertIntEquals(tc, 0, loom);
  CuAssertIntEquals(tc, 0, none);
  CuAssertIntEquals(tc, 20 + CRAFT_STATION_BONUS, with_station);
  CuAssertIntEquals(tc, 20, without_station);
  CuAssertTrue(tc, told);
  CuAssertTrue(tc, silent);
}

/** An improved camp stands in for each station whose tool its camper carries or wears, at a lesser
 * bonus than a real one, and a project can be made there from start to finish (issue 216). */
void Test_field_workshop_serves_the_stations_its_tools_set_up(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  enum domain_event_status runtime;
  int plain_camp, no_feat, worn, carpentry, loom, carried, no_tool, both;
  bool listed, unlisted, refused, ready, finished;

  craft_project_begin(&f);
  craft_project_start_events();
  runtime = domain_event_runtime_init();
  f.hammer.short_description = CuMutableString("a weaponsmith's hammer");
  f.room.contents = NULL;
  SET_FEAT(ch, FEAT_IMPROVED_CAMP, 1);
  SET_BIT(ROOM_AFFECTIONS(0), RAFF_CAMP);
  plain_camp = crafting_station_bonus(ch, ABILITY_CRAFT_WEAPONSMITHING);
  SET_BIT(ROOM_AFFECTIONS(0), RAFF_IMPROVED_CAMP);
  SET_FEAT(ch, FEAT_IMPROVED_CAMP, 0);
  no_feat = crafting_station_bonus(ch, ABILITY_CRAFT_WEAPONSMITHING);
  SET_FEAT(ch, FEAT_IMPROVED_CAMP, 1);

  worn = crafting_station_bonus(ch, ABILITY_CRAFT_WEAPONSMITHING);
  carpentry = crafting_station_bonus(ch, ABILITY_CRAFT_WOODWORKING);
  loom = crafting_station_bonus(ch, ABILITY_CRAFT_TAILORING);
  show_field_workshop(ch);
  listed = craft_project_output_has(&f, "a forge, using a weaponsmith's hammer") &&
           craft_project_output_has(&f, "a carpentry table");
  unlisted = !craft_project_output_has(&f, "a loom");

  GET_EQ(ch, WEAR_CRAFT_WEAPON_HAMMER) = NULL;
  no_tool = crafting_station_bonus(ch, ABILITY_CRAFT_WEAPONSMITHING);
  refused = !has_crafting_station_in_room(ch, ABILITY_CRAFT_WEAPONSMITHING);
  ch->carrying = &f.hammer;
  carried = crafting_station_bonus(ch, ABILITY_CRAFT_WEAPONSMITHING);
  ch->carrying = NULL;
  GET_EQ(ch, WEAR_CRAFT_WEAPON_HAMMER) = &f.hammer;

  f.room.contents = &f.forge;
  both = crafting_station_bonus(ch, ABILITY_CRAFT_WEAPONSMITHING);
  f.room.contents = NULL;

  craft_project_ready_long_sword(ch);
  SET_ABILITY(ch, ABILITY_CRAFT_WEAPONSMITHING, 60);
  ready = is_craft_ready(ch, TRUE);
  craft_project_reset_output(&f);
  newcraft_create(ch, "start");
  craft_project_finish_work(ch);
  finished = craft_project_output_has(&f, "field workshop here adds +1");
  domain_event_runtime_shutdown();
  event_free_all();
  craft_project_end(&f);

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, runtime);
  CuAssertIntEquals(tc, 0, plain_camp);
  CuAssertIntEquals(tc, 0, no_feat);
  CuAssertIntEquals(tc, CRAFT_FIELD_WORKSHOP_BONUS, worn);
  CuAssertIntEquals(tc, CRAFT_FIELD_WORKSHOP_BONUS, carpentry);
  CuAssertIntEquals(tc, 0, loom);
  CuAssertTrue(tc, listed);
  CuAssertTrue(tc, unlisted);
  CuAssertIntEquals(tc, 0, no_tool);
  CuAssertTrue(tc, refused);
  CuAssertIntEquals(tc, CRAFT_FIELD_WORKSHOP_BONUS, carried);
  CuAssertIntEquals(tc, CRAFT_STATION_BONUS, both);
  CuAssertTrue(tc, ready);
  CuAssertTrue(tc, finished);
}

/** Harvesting beside an improved camp gains only with the feat and a harvest tool, and a rested
 * camper gains no more than that (issue 216). */
void Test_field_workshop_aids_harvesting_with_a_harvest_tool(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct affected_type af;
  struct obj_data tool;
  int plain, untooled, tooled, unskilled, rested;
  bool listed;

  craft_project_begin(&f);
  plain = wilderness_harvest_rank(ch, RESOURCE_WOOD);
  SET_FEAT(ch, FEAT_IMPROVED_CAMP, 1);
  SET_BIT(ROOM_AFFECTIONS(0), RAFF_CAMP | RAFF_IMPROVED_CAMP);
  untooled = wilderness_harvest_rank(ch, RESOURCE_WOOD);
  clear_object(&tool);
  tool.item_number = 0;
  f.object_index[0].vnum = HARVEST_TOOL_FIRST;
  ch->carrying = &tool;
  tooled = wilderness_harvest_rank(ch, RESOURCE_WOOD);
  show_field_workshop(ch);
  listed = craft_project_output_has(&f, "your harvest tools");
  new_affect(&af);
  af.spell = SKILL_CAMP_REST;
  af.duration = 10;
  affect_to_char(ch, &af);
  rested = wilderness_harvest_rank(ch, RESOURCE_WOOD);
  affect_from_char(ch, SKILL_CAMP_REST);
  SET_FEAT(ch, FEAT_IMPROVED_CAMP, 0);
  unskilled = wilderness_harvest_rank(ch, RESOURCE_WOOD);
  ch->carrying = NULL;
  craft_project_end(&f);

  CuAssertIntEquals(tc, plain, untooled);
  CuAssertIntEquals(tc, plain + 5, tooled);
  CuAssertIntEquals(tc, plain + 5, rested);
  CuAssertIntEquals(tc, plain, unskilled);
  CuAssertTrue(tc, listed);
}

/** Resizing is separate work too: its completion, and a natural 1 on it, lose only the resize
 * allocation and never a staged item project. */
void Test_resize_work_leaves_a_staged_item_project(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *obj;
  int attempt, recipe, resized = 0, disturbed = 0;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  recipe = GET_CRAFT(ch).crafting_recipe;
  GET_CRAFT(ch).dc = 33;
  GET_CRAFT(ch).skill_type = ABILITY_CRAFT_WEAPONSMITHING;
  SET_ABILITY(ch, ABILITY_HARVEST_MINING, 30);
  obj = craft_project_reforgeable_dagger();
  CuAssertPtrNotNull(tc, obj);
  obj_to_char(obj, ch);
  for (attempt = 0; attempt < 40; attempt++)
  {
    GET_OBJ_SIZE(obj) = SIZE_MEDIUM;
    GET_CRAFT(ch).new_size = SIZE_LARGE;
    GET_CRAFT(ch).resize_mat_type = CRAFT_MAT_STEEL;
    GET_CRAFT(ch).resize_mat_num = 2;
    GET_CRAFT(ch).craft_obj_rnum = GET_OBJ_RNUM(obj);
    craft_project_reset_output(&f);
    craft_resize_complete(ch, obj);
    if (GET_OBJ_SIZE(obj) == SIZE_LARGE)
      resized++;
    if (GET_CRAFT(ch).new_size != 0 ||
        !craft_project_long_sword_intact(ch, recipe, 33, ABILITY_CRAFT_WEAPONSMITHING))
      disturbed++;
  }
  craft_project_end(&f);

  CuAssertTrue(tc, resized > 0);
  CuAssertIntEquals(tc, 0, disturbed);
}

/** The item project's completion, whether it makes the item or loses the project to a natural 1,
 * leaves a refining allocation in place. */
void Test_craft_completion_leaves_refining_allocations(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool finished, kept;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  craft_project_prepare_refining(ch);
  craft_create_complete(ch);
  finished = GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_NONE;
  kept = GET_CRAFT(ch).refining_result[0] == CRAFT_MAT_BRONZE &&
         GET_CRAFT(ch).refining_materials[0][0] == CRAFT_MAT_COPPER &&
         GET_CRAFT(ch).refining_materials[0][1] == 4;
  craft_project_end(&f);

  CuAssertTrue(tc, finished);
  CuAssertTrue(tc, kept);
}

/** craft leveladjust takes a whole number within five levels either way, and the adjusted object
 * level must stay from 1 to 30 before the project is ready; a saved value outside the range is
 * refused there too. */
void Test_craft_level_adjust_is_bounded(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool large_refused, garbled_refused, accepted, low_refused, saved_refused, cap_refused, cap_fits;
  int base;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  newcraft_create(ch, "leveladjust 500");
  large_refused = GET_CRAFT(ch).level_adjust == 0 && craft_project_output_has(&f, "from -5 to +5");
  newcraft_create(ch, "leveladjust 2x");
  garbled_refused = GET_CRAFT(ch).level_adjust == 0;
  newcraft_create(ch, "leveladjust 3");
  accepted = GET_CRAFT(ch).level_adjust == 3 && is_craft_ready(ch, FALSE);

  base = 1;
  GET_CRAFT(ch).level_adjust = -base;
  low_refused = base <= 5 && !is_craft_ready(ch, FALSE);
  GET_CRAFT(ch).level_adjust = 9;
  saved_refused = !is_craft_ready(ch, FALSE);

  /* A paid +8 enhancement, less the steel's level reduction, puts the project within five levels
   * of the cap. */
  GET_CRAFT(ch).enhancement = 8;
  GET_CRAFT(ch).enhancement_motes_required = craft_motes_required(0, 0, 0, 8);
  base =
      get_level_adjustment_by_enhancement_bonus(8) + get_craft_material_final_level_adjustment(ch);
  SET_ABILITY(ch, ABILITY_CRAFT_WEAPONSMITHING, 40);
  GET_CRAFT(ch).level_adjust = 31 - base;
  cap_refused = !is_craft_ready(ch, FALSE);
  GET_CRAFT(ch).level_adjust = 30 - base;
  cap_fits = is_craft_ready(ch, FALSE);
  craft_project_end(&f);

  CuAssertTrue(tc, large_refused);
  CuAssertTrue(tc, garbled_refused);
  CuAssertTrue(tc, accepted);
  CuAssertTrue(tc, low_refused);
  CuAssertTrue(tc, saved_refused);
  CuAssertTrue(tc, base > 25 && base <= 30);
  CuAssertTrue(tc, cap_refused);
  CuAssertTrue(tc, cap_fits);
}

/** The specific type is fixed once set, so enhancement motes refund as the element they were
 * allocated in. */
void Test_craft_specific_type_stays_once_set(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int element, hammer_element, motes;
  bool refused, refunded;

  craft_project_begin(&f);
  craft_project_ready_long_sword(ch);
  element = get_enhancement_mote_type(ch, CRAFT_TYPE_WEAPON, WEAPON_TYPE_LONG_SWORD);
  hammer_element = get_enhancement_mote_type(ch, CRAFT_TYPE_WEAPON, WEAPON_TYPE_WARHAMMER);
  motes = craft_motes_required(0, 0, 0, 1);
  GET_CRAFT(ch).enhancement = 1;
  GET_CRAFT(ch).enhancement_motes_required = motes;
  newcraft_create(ch, "specifictype warhammer");
  refused = craft_project_output_has(&f, "already set the crafting specific type") &&
            GET_CRAFT(ch).crafting_specific == WEAPON_TYPE_LONG_SWORD;
  reset_current_craft(ch, "enhancement", FALSE, TRUE);
  refunded = GET_CRAFT_MOTES(ch, element) == motes && GET_CRAFT_MOTES(ch, hammer_element) == 0;
  craft_project_end(&f);

  CuAssertTrue(tc, element != hammer_element && hammer_element != CRAFTING_MOTE_NONE);
  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, refunded);
}


/** A refining refund the balance refuses keeps the whole project, and refine add will not start
 * over materials a project still holds. */
void Test_refine_refused_refund_keeps_the_refining_project(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  bool kept, unchanged_message, stranded_refused, recovered;

  craft_project_begin(&f);
  craft_project_prepare_refining(ch);
  GET_CRAFT_MAT(ch, CRAFT_MAT_COPPER) = INT_MAX - 3;
  do_newcraft(ch, "remove", 0, SCMD_NEWCRAFT_REFINE);
  kept = GET_CRAFT(ch).refining_result[0] == CRAFT_MAT_BRONZE &&
         GET_CRAFT(ch).refining_materials[0][1] == 4 &&
         GET_CRAFT_MAT(ch, CRAFT_MAT_COPPER) == INT_MAX - 3;
  unchanged_message = craft_project_output_has(&f, "project is unchanged") &&
                      !craft_project_output_has(&f, "You cancel");

  /* Materials without a result, as an older reset could leave them. */
  craft_project_reset_output(&f);
  GET_CRAFT(ch).refining_result[0] = GET_CRAFT(ch).refining_result[1] = 0;
  GET_CRAFT_MAT(ch, CRAFT_MAT_COPPER) = 10;
  GET_CRAFT_MAT(ch, CRAFT_MAT_TIN) = 10;
  do_newcraft(ch, "add bronze", 0, SCMD_NEWCRAFT_REFINE);
  stranded_refused = craft_project_output_has(&f, "still allocated") &&
                     GET_CRAFT_MAT(ch, CRAFT_MAT_COPPER) == 10 &&
                     GET_CRAFT_MAT(ch, CRAFT_MAT_TIN) == 10 &&
                     GET_CRAFT(ch).refining_materials[0][1] == 4;

  do_newcraft(ch, "reset refine", 0, SCMD_NEWCRAFT_CREATE);
  recovered =
      GET_CRAFT_MAT(ch, CRAFT_MAT_COPPER) == 14 && GET_CRAFT(ch).refining_materials[0][1] == 0;
  craft_project_end(&f);

  CuAssertTrue(tc, kept);
  CuAssertTrue(tc, unchanged_message);
  CuAssertTrue(tc, stranded_refused);
  CuAssertTrue(tc, recovered);
}

/** Refining credits its whole output, a critical's extra unit included, before it pays
 * experience; a credit the balance refuses pays nothing and keeps the project. The die is
 * random, so repeat until each outcome is seen. */
void Test_refine_completion_credits_the_output_before_experience(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int attempt, crits = 0, bad_crits = 0, refusals = 0, bad_refusals = 0, exp_before;

  craft_project_begin(&f);
  SET_ABILITY(ch, ABILITY_HARVEST_MINING, 30);
  for (attempt = 0; attempt < 400 && crits == 0; attempt++)
  {
    craft_project_prepare_refining(ch);
    GET_CRAFT_MAT(ch, CRAFT_MAT_BRONZE) = 0;
    craft_project_reset_output(&f);
    craft_refine_complete(ch);
    if (craft_project_output_has(&f, "CRITICAL SUCCESS"))
    {
      crits++;
      if (GET_CRAFT_MAT(ch, CRAFT_MAT_BRONZE) != 3 || GET_CRAFT(ch).refining_result[0] != 0)
        bad_crits++;
    }
  }
  for (attempt = 0; attempt < 400 && refusals == 0; attempt++)
  {
    craft_project_prepare_refining(ch);
    GET_CRAFT_MAT(ch, CRAFT_MAT_BRONZE) = INT_MAX - 1;
    exp_before = GET_CRAFT_SKILL_EXP(ch, ABILITY_HARVEST_MINING);
    craft_project_reset_output(&f);
    craft_refine_complete(ch);
    if (craft_project_output_has(&f, "cannot hold the refined material"))
    {
      refusals++;
      if (GET_CRAFT_MAT(ch, CRAFT_MAT_BRONZE) != INT_MAX - 1 ||
          GET_CRAFT_SKILL_EXP(ch, ABILITY_HARVEST_MINING) != exp_before ||
          GET_CRAFT(ch).refining_result[0] != CRAFT_MAT_BRONZE ||
          GET_CRAFT(ch).refining_materials[0][1] != 4 ||
          craft_project_output_has(&f, "CRITICAL SUCCESS") ||
          craft_project_output_has(&f, "You succeed"))
        bad_refusals++;
    }
  }
  craft_project_end(&f);

  CuAssertIntEquals(tc, 1, crits);
  CuAssertIntEquals(tc, 0, bad_crits);
  CuAssertIntEquals(tc, 1, refusals);
  CuAssertIntEquals(tc, 0, bad_refusals);
}

/** A room-node harvest credits the balance before it pays experience: a refused credit pays
 * nothing and leaves the node's charge, while one with room spends it. A natural 1 ruins units
 * instead, so repeat past it. */
void Test_harvest_refused_credit_pays_nothing_and_keeps_the_node(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int attempt, exp_before = 0;
  bool refused = FALSE, refusal_clean, credited = FALSE, credit_clean;

  craft_project_begin(&f);
  SET_ABILITY(ch, ABILITY_HARVEST_MINING, 40);
  for (attempt = 0; attempt < 400 && !refused; attempt++)
  {
    f.room.harvest_material = CRAFT_MAT_COPPER;
    f.room.harvest_material_amount = 10;
    GET_CRAFT_MAT(ch, CRAFT_MAT_COPPER) = INT_MAX - 1;
    exp_before = GET_CRAFT_SKILL_EXP(ch, ABILITY_HARVEST_MINING);
    craft_project_reset_output(&f);
    harvest_complete_for_test(ch);
    refused = craft_project_output_has(&f, "cannot hold this harvest");
  }
  refusal_clean = GET_CRAFT_MAT(ch, CRAFT_MAT_COPPER) == INT_MAX - 1 &&
                  GET_CRAFT_SKILL_EXP(ch, ABILITY_HARVEST_MINING) == exp_before &&
                  f.room.harvest_material == CRAFT_MAT_COPPER &&
                  f.room.harvest_material_amount == 10 &&
                  !craft_project_output_has(&f, "Success!") &&
                  !craft_project_output_has(&f, "CRITICAL SUCCESS");

  for (attempt = 0; attempt < 400 && !credited; attempt++)
  {
    f.room.harvest_material = CRAFT_MAT_COPPER;
    f.room.harvest_material_amount = 10;
    GET_CRAFT_MAT(ch, CRAFT_MAT_COPPER) = 0;
    exp_before = GET_CRAFT_SKILL_EXP(ch, ABILITY_HARVEST_MINING);
    craft_project_reset_output(&f);
    harvest_complete_for_test(ch);
    credited = GET_CRAFT_MAT(ch, CRAFT_MAT_COPPER) > 0;
  }
  credit_clean = f.room.harvest_material_amount < 10 &&
                 GET_CRAFT_SKILL_EXP(ch, ABILITY_HARVEST_MINING) > exp_before;
  f.room.harvest_material = CRAFT_MAT_NONE;
  f.room.harvest_material_amount = 0;
  craft_project_end(&f);

  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, refusal_clean);
  CuAssertTrue(tc, credited);
  CuAssertTrue(tc, credit_clean);
}

/** Salvage preflights its material result: a full balance refuses the whole salvage, leaving
 * the item, the gold, and the balance untouched. The material roll is random, so repeat until a
 * material result is rolled; a miss must still salvage normally. */
void Test_salvage_refuses_a_full_balance_before_extracting(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *obj;
  int attempt, refusals = 0, successes = 0, bad_refusal = 0, bad_success = 0, gold_before;

  craft_project_begin(&f);
  SET_BIT_AR(PRF_FLAGS(ch), PRF_HOLYLIGHT);
  SET_FEAT(ch, FEAT_SALVAGE, 1);
  GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL) = INT_MAX;
  for (attempt = 0; attempt < 400 && refusals == 0; attempt++)
  {
    obj = craft_project_reforgeable_dagger();
    CuAssertPtrNotNull(tc, obj);
    GET_OBJ_COST(obj) = 100;
    GET_OBJ_LEVEL(obj) = 30;
    SET_BIT_AR(GET_OBJ_WEAR(obj), ITEM_WEAR_TAKE);
    obj_to_char(obj, ch);
    gold_before = GET_GOLD(ch);
    craft_project_reset_output(&f);
    do_salvage(ch, "weapon", 0, 0);
    if (ch->carrying == obj)
    {
      refusals++;
      if (GET_GOLD(ch) != gold_before || !craft_project_output_has(&f, "cannot hold"))
        bad_refusal++;
      extract_obj(obj);
    }
    else
    {
      successes++;
      if (GET_GOLD(ch) != gold_before + 15)
        bad_success++;
    }
    if (GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL) != INT_MAX)
      bad_success++;
  }
  craft_project_end(&f);

  CuAssertIntEquals(tc, 1, refusals);
  CuAssertIntEquals(tc, 0, bad_refusal);
  CuAssertIntEquals(tc, 0, bad_success);
  CuAssertTrue(tc, successes >= 0);
}

/* ---- Catalog on abilities and balances (crafting consolidation, Phase 2) ---- */

/** Old and new catalog records load onto abilities, round-trip through the writer in the new
 * form without converting twice, and an unmapped legacy skill keeps its raw record but can never
 * execute. */
void Test_catalog_records_convert_once_and_round_trip(CuTest *tc)
{
  static const char *legacy_file = "NEW\nName: Sword of Aegon\nId  : 11371\nFlag: 0\n"
                                   "Vnum: 3299\nTime: 60\nSkil: 477 90\nMslf: You craft $p.\n"
                                   "Mroo: $n crafts $p.\nReq : 3193 10 0\nEnd :\n"
                                   "NEW\nName: Iron Cap\nId  : 11372\nFlag: 0\nVnum: 3299\n"
                                   "Time: 10\nSkil: 2076 70\nMslf: You craft $p.\n"
                                   "Mroo: $n crafts $p.\nEnd :\n"
                                   "NEW\nName: Quick Stitch\nId  : 11373\nFlag: 0\nVnum: 3299\n"
                                   "Time: 10\nSkil: 480 50\nMslf: You craft $p.\n"
                                   "Mroo: $n crafts $p.\nEnd :\n"
                                   "NEW\nName: Plain Hat\nId  : 11374\nFlag: 0\nVnum: 3299\n"
                                   "Time: 10\nSkil: -1 0\nMslf: You craft $p.\n"
                                   "Mroo: $n crafts $p.\nEnd :\n"
                                   "NEW\nName: Silver Ring\nId  : 11375\nFlag: 0\nVnum: 3299\n"
                                   "Time: 10\nAbil: 40 5\nMslf: You craft $p.\n"
                                   "Mroo: $n crafts $p.\nEnd :\n$\n";
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct craft_data *sword, *cap, *stitch, *hat, *ring;
  FILE *file;
  char saved[4096];
  size_t saved_length;
  int sword_skill = -9, sword_rank = -9, cap_skill = -9, cap_rank = -9, stitch_skill = -9;
  int stitch_legacy = -9, stitch_rank = -9, hat_skill = -9, ring_skill = -9, ring_rank = -9;
  int reloaded_sword_rank = -9, reloaded_stitch_skill = -9, reloaded_stitch_legacy = -9;
  int meets_at_17 = -1, meets_at_18 = -1, stitch_meets = -1;

  craft_project_begin(&f);
  test_clear_crafts();
  file = tmpfile();
  CuAssertPtrNotNull(tc, file);
  if (file == NULL)
    return;
  fputs(legacy_file, file);
  CuAssertIntEquals(tc, 0, fseek(file, 0, SEEK_SET));
  test_load_crafts_from(file);
  fclose(file);

  sword = get_craft_from_id(11371);
  cap = get_craft_from_id(11372);
  stitch = get_craft_from_id(11373);
  hat = get_craft_from_id(11374);
  ring = get_craft_from_id(11375);
  if (sword && cap && stitch && hat && ring)
  {
    sword_skill = CRAFT_SKILL(sword);
    sword_rank = CRAFT_SKILL_LEVEL(sword);
    cap_skill = CRAFT_SKILL(cap);
    cap_rank = CRAFT_SKILL_LEVEL(cap);
    stitch_skill = CRAFT_SKILL(stitch);
    stitch_legacy = CRAFT_SKILL_LEGACY(stitch);
    stitch_rank = CRAFT_SKILL_LEVEL(stitch);
    hat_skill = CRAFT_SKILL(hat);
    ring_skill = CRAFT_SKILL(ring);
    ring_rank = CRAFT_SKILL_LEVEL(ring);
    SET_ABILITY(ch, ABILITY_CRAFT_WEAPONSMITHING, 17);
    meets_at_17 = test_character_meets_craft_skill(ch, sword);
    SET_ABILITY(ch, ABILITY_CRAFT_WEAPONSMITHING, 18);
    meets_at_18 = test_character_meets_craft_skill(ch, sword);
    SET_ABILITY(ch, ABILITY_CRAFT_TAILORING, 40);
    stitch_meets = test_character_meets_craft_skill(ch, stitch);
  }

  /* Write the catalog back and load that text again: no second conversion. */
  file = tmpfile();
  CuAssertPtrNotNull(tc, file);
  if (file == NULL)
    return;
  test_save_crafts_to(file);
  CuAssertIntEquals(tc, 0, fseek(file, 0, SEEK_SET));
  saved_length = fread(saved, 1, sizeof(saved) - 1, file);
  saved[saved_length] = '\0';
  CuAssertIntEquals(tc, 0, fseek(file, 0, SEEK_SET));
  test_clear_crafts();
  test_load_crafts_from(file);
  fclose(file);
  sword = get_craft_from_id(11371);
  stitch = get_craft_from_id(11373);
  if (sword && stitch)
  {
    reloaded_sword_rank = CRAFT_SKILL_LEVEL(sword);
    reloaded_stitch_skill = CRAFT_SKILL(stitch);
    reloaded_stitch_legacy = CRAFT_SKILL_LEGACY(stitch);
  }
  test_clear_crafts();
  craft_project_end(&f);

  CuAssertIntEquals(tc, ABILITY_CRAFT_WEAPONSMITHING, sword_skill);
  CuAssertIntEquals(tc, 18, sword_rank);
  CuAssertIntEquals(tc, ABILITY_CRAFT_ARMORSMITHING, cap_skill);
  CuAssertIntEquals(tc, 14, cap_rank);
  CuAssertIntEquals(tc, CRAFT_SKILL_UNSUPPORTED, stitch_skill);
  CuAssertIntEquals(tc, 480, stitch_legacy);
  CuAssertIntEquals(tc, 50, stitch_rank);
  CuAssertIntEquals(tc, -1, hat_skill);
  CuAssertIntEquals(tc, ABILITY_CRAFT_JEWELCRAFTING, ring_skill);
  CuAssertIntEquals(tc, 5, ring_rank);
  CuAssertIntEquals(tc, 0, meets_at_17);
  CuAssertIntEquals(tc, 1, meets_at_18);
  CuAssertIntEquals(tc, 0, stitch_meets);
  CuAssertTrue(tc, strstr(saved, "Abil: 38 18\n") != NULL);
  CuAssertTrue(tc, strstr(saved, "Abil: 37 14\n") != NULL);
  CuAssertTrue(tc, strstr(saved, "Skil: 480 50\n") != NULL);
  CuAssertTrue(tc, strstr(saved, "Abil: -1 0\n") != NULL);
  CuAssertTrue(tc, strstr(saved, "Abil: 40 5\n") != NULL);
  CuAssertIntEquals(tc, 18, reloaded_sword_rank);
  CuAssertIntEquals(tc, CRAFT_SKILL_UNSUPPORTED, reloaded_stitch_skill);
  CuAssertIntEquals(tc, 480, reloaded_stitch_legacy);
}

/** A catalog recipe's storable material requirements are met from and spent against the shared
 * balances (aggregated over duplicate rows), exact gems stay objects, save-on-fail protects the
 * debit, and a missing ingredient consumes nothing. */
void Test_catalog_material_requirements_spend_shared_balances(CuTest *tc)
{
  static const struct craft_test_prototype rows[] = {
      {ADAMANTINE_MATERIAL, MATERIAL_ADAMANTINE, CRAFT_MAT_ADAMANTINE, "adamantine"},
      {ONYX_MATERIAL, MATERIAL_ONYX, CRAFT_MAT_NONE, "onyx"},
  };
  static const char *catalog = "NEW\nName: Adamantine Blade\nId  : 11380\nFlag: 0\nVnum: 3299\n"
                               "Time: 10\nAbil: 38 1\nMslf: You craft $p.\nMroo: $n crafts $p.\n"
                               "Req : 3193 6 0\nReq : 3193 4 4\nReq : 3187 2 0\nEnd :\n$\n";
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct craft_data *blade;
  struct obj_data *onyx_one, *onyx_two;
  FILE *file;
  int missing_short = -9, missing_with_balance = -9, missing_no_gems = -9, missing_ready = -9;
  int balance_after_refusal = -9, balance_after_fail = -9, balance_after_success = -9;
  int gems_after_success = -9, refused = 0;

  craft_project_begin(&f);
  craft_project_use_prototypes(&f, rows, 2);
  SET_BIT_AR(PRF_FLAGS(ch), PRF_HOLYLIGHT);
  SET_ABILITY(ch, ABILITY_CRAFT_WEAPONSMITHING, 20);
  test_clear_crafts();
  file = tmpfile();
  CuAssertPtrNotNull(tc, file);
  if (file == NULL)
    return;
  fputs(catalog, file);
  CuAssertIntEquals(tc, 0, fseek(file, 0, SEEK_SET));
  test_load_crafts_from(file);
  fclose(file);
  blade = get_craft_from_id(11380);
  CuAssertPtrNotNull(tc, blade);

  /* Nine adamantine in the balance and no gems: the balance row is short and the gems missing. */
  GET_CRAFT_MAT(ch, CRAFT_MAT_ADAMANTINE) = 9;
  missing_short = test_missing_craft_requirements(ch, blade);
  GET_CRAFT_MAT(ch, CRAFT_MAT_ADAMANTINE) = 10;
  missing_no_gems = test_missing_craft_requirements(ch, blade);
  onyx_one = read_object(ONYX_MATERIAL, VIRTUAL);
  onyx_two = read_object(ONYX_MATERIAL, VIRTUAL);
  CuAssertPtrNotNull(tc, onyx_one);
  CuAssertPtrNotNull(tc, onyx_two);
  obj_to_char(onyx_one, ch);
  obj_to_char(onyx_two, ch);
  missing_ready = test_missing_craft_requirements(ch, blade);
  GET_CRAFT_MAT(ch, CRAFT_MAT_ADAMANTINE) = 9;
  missing_with_balance = test_missing_craft_requirements(ch, blade);

  /* The command refuses a short recipe before anything is spent. */
  craft_project_reset_output(&f);
  do_craft_with_kits(ch, "Adamantine Blade", 0, 0);
  refused = craft_project_output_has(&f, "still missing");
  balance_after_refusal = GET_CRAFT_MAT(ch, CRAFT_MAT_ADAMANTINE);

  /* A failure keeps the save-on-fail four units and spends the other six. */
  GET_CRAFT_MAT(ch, CRAFT_MAT_ADAMANTINE) = 10;
  test_remove_components(ch, blade, FALSE);
  balance_after_fail = GET_CRAFT_MAT(ch, CRAFT_MAT_ADAMANTINE);

  /* Success spends all ten and both gems. */
  GET_CRAFT_MAT(ch, CRAFT_MAT_ADAMANTINE) = 10;
  if (ch->carrying != onyx_one && ch->carrying != onyx_two)
  {
    onyx_one = read_object(ONYX_MATERIAL, VIRTUAL);
    onyx_two = read_object(ONYX_MATERIAL, VIRTUAL);
    obj_to_char(onyx_one, ch);
    obj_to_char(onyx_two, ch);
  }
  test_remove_components(ch, blade, TRUE);
  balance_after_success = GET_CRAFT_MAT(ch, CRAFT_MAT_ADAMANTINE);
  gems_after_success = ch->carrying == NULL ? 0 : 1;
  test_clear_crafts();
  craft_project_end(&f);

  CuAssertIntEquals(tc, 2, missing_short);
  CuAssertIntEquals(tc, 1, missing_no_gems);
  CuAssertIntEquals(tc, 0, missing_ready);
  CuAssertIntEquals(tc, 1, missing_with_balance);
  CuAssertIntEquals(tc, 1, refused);
  CuAssertIntEquals(tc, 9, balance_after_refusal);
  CuAssertIntEquals(tc, 4, balance_after_fail);
  CuAssertIntEquals(tc, 0, balance_after_success);
  CuAssertIntEquals(tc, 0, gems_after_success);
}

/** craft, craftscore, and the editor's own score reach the same ranks; skill-less kit work
 * keeps its base timer. */
void Test_craft_commands_show_one_rank_space(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  int score_shows = 0, craft_score_shows = 0, menu_lists_catalog = 0;

  craft_project_begin(&f);
  SET_ABILITY(ch, ABILITY_CRAFT_WEAPONSMITHING, 20);
  craft_project_reset_output(&f);
  do_craft_score(ch, "", 0, 0);
  score_shows =
      craft_project_output_has(&f, "weaponsmithing") && craft_project_output_has(&f, " 20 ");
  craft_project_reset_output(&f);
  do_craft(ch, "score", 0, 0);
  craft_score_shows =
      craft_project_output_has(&f, "weaponsmithing") && craft_project_output_has(&f, " 20 ");
  craft_project_reset_output(&f);
  do_craft(ch, "", 0, 0);
  menu_lists_catalog = craft_project_output_has(&f, "craft catalog");
  craft_project_end(&f);

  CuAssertIntEquals(tc, 1, score_shows);
  CuAssertIntEquals(tc, 1, craft_score_shows);
  CuAssertIntEquals(tc, 1, menu_lists_catalog);
  CuAssertIntEquals(tc, 30, craft_legacy_kit_seconds(ch, -1, 5));
  CuAssertIntEquals(tc, 6, craft_legacy_kit_seconds(ch, ABILITY_CRAFT_ALCHEMY, 1));
}

/* ---- Kit operations on the shared lifecycle (crafting consolidation, Phase 4) ---- */

/** An empty container carried by the crafter, used as the crafting kit. */
static struct obj_data *craft_project_kit(struct char_data *ch)
{
  struct obj_data *kit = read_object(WEAPON_PROTO, VIRTUAL);

  if (kit == NULL)
    return NULL;
  GET_OBJ_TYPE(kit) = ITEM_CONTAINER;
  obj_to_char(kit, ch);
  return kit;
}

/** Run the player's put/resize flow through the kit special and the real activity timer. */
static void check_kit_resize(CuTest *tc, const char *size, int expected_size, int cost,
                             int expected_weight, bool interrupt)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *kit, *item;
  struct primary_activity_snapshot snapshot;
  enum domain_event_status runtime;
  bool created_commands = false, admitted, unchanged, running, completed, cancelled;
  bool held, idle, no_repeat;
  int resize_cmd, size_after, gold_after, kit_weight, carried_weight, item_weight;

  craft_project_begin(&f);
  craft_project_start_events();
  runtime = domain_event_runtime_init();
  if (complete_cmd_info == NULL)
  {
    created_commands = true;
    create_command_list();
  }
  resize_cmd = find_command("resize");
  SET_BIT_AR(PRF_FLAGS(ch), PRF_HOLYLIGHT);
  GET_POS(ch) = POS_STANDING;
  GET_REAL_SIZE(ch) = ch->points.size = SIZE_MEDIUM;
  GET_GOLD(ch) = 10000;
  kit = read_object(WEAPON_PROTO, VIRTUAL);
  item = read_object(ITEM_PROTOTYPE, VIRTUAL);
  CuAssertPtrNotNull(tc, kit);
  CuAssertPtrNotNull(tc, item);
  kit->name = strdup("kit crafting");
  kit->short_description = strdup("a crafting kit");
  GET_OBJ_TYPE(kit) = ITEM_CONTAINER;
  GET_OBJ_BOUND_ID(kit) = (int)NOBODY;
  GET_OBJ_VAL(kit, 0) = 500;
  GET_OBJ_WEIGHT(kit) = 1;
  obj_to_char(kit, ch);
  item->name = strdup("runic gauntlets");
  item->short_description = strdup("a pair of runic gauntlets");
  GET_OBJ_TYPE(item) = ITEM_WORN;
  GET_OBJ_SIZE(item) = SIZE_LARGE;
  GET_OBJ_WEIGHT(item) = 9;
  GET_OBJ_COST(item) = 15001;
  SET_BIT_AR(GET_OBJ_WEAR(item), ITEM_WEAR_TAKE);
  SET_BIT_AR(GET_OBJ_WEAR(item), ITEM_WEAR_HANDS);
  obj_to_char(item, ch);
  do_put(ch, "runic kit", 0, 0);

  craft_project_reset_output(&f);
  crafting_kit(ch, kit, resize_cmd, size);
  admitted = primary_activity_snapshot(ch, &snapshot) &&
             craft_project_output_has(&f, cost == 0 ? "This will take 6 seconds."
                                                    : "This will take 30 seconds.");
  unchanged = item->in_obj == kit && GET_OBJ_SIZE(item) == SIZE_LARGE &&
              GET_OBJ_WEIGHT(item) == 9 && GET_GOLD(ch) == 10000;
  craft_project_advance_seconds(1);
  running = primary_activity_snapshot(ch, &snapshot);
  if (interrupt)
    GET_POS(ch) = POS_SITTING;
  craft_project_advance_seconds(40);
  completed = craft_project_output_has(&f, "You resize a pair of runic gauntlets.");
  cancelled = craft_project_output_has(&f, "conditions changed");
  idle = !primary_activity_snapshot(ch, &snapshot);
  size_after = GET_OBJ_SIZE(item);
  gold_after = GET_GOLD(ch);
  kit_weight = GET_OBJ_WEIGHT(kit);
  carried_weight = IS_CARRYING_W(ch);
  item_weight = GET_OBJ_WEIGHT(item);
  held = interrupt ? item->in_obj == kit && kit->contains == item
                   : item->carried_by == ch && item->in_obj == NULL && kit->contains == NULL;
  craft_project_reset_output(&f);
  craft_project_advance_seconds(40);
  no_repeat = GET_GOLD(ch) == gold_after && GET_OBJ_SIZE(item) == size_after &&
              !craft_project_output_has(&f, "You resize");

  if (created_commands)
    free_command_list();
  domain_event_runtime_shutdown();
  event_free_all();
  craft_project_end(&f);

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, runtime);
  CuAssertTrue(tc, resize_cmd >= 0);
  CuAssertTrue(tc, admitted);
  CuAssertTrue(tc, unchanged);
  CuAssertTrue(tc, running);
  CuAssertIntEquals(tc, !interrupt, completed);
  CuAssertIntEquals(tc, interrupt, cancelled);
  CuAssertTrue(tc, idle);
  CuAssertTrue(tc, held);
  CuAssertTrue(tc, no_repeat);
  CuAssertIntEquals(tc, interrupt ? SIZE_LARGE : expected_size, size_after);
  CuAssertIntEquals(tc, interrupt ? 10000 : 10000 - cost, gold_after);
  CuAssertIntEquals(tc, interrupt ? 9 : expected_weight, item_weight);
  CuAssertIntEquals(tc, interrupt ? 10 : 1, kit_weight);
  CuAssertIntEquals(tc, interrupt ? 10 : 1 + expected_weight, carried_weight);
}

void Test_kit_resize_to_own_size_finishes_without_charging(CuTest *tc)
{
  check_kit_resize(tc, "medium", SIZE_MEDIUM, 0, 1, false);
}

void Test_kit_resize_to_another_size_charges_once(CuTest *tc)
{
  check_kit_resize(tc, "hu", SIZE_HUGE, 7500, 18, false);
}

void Test_kit_resize_changed_conditions_preserve_item_and_gold(CuTest *tc)
{
  check_kit_resize(tc, "huge", SIZE_HUGE, 7500, 18, true);
}

/** A body-armor mold of the given material and level, weighing enough for five units. */
static struct obj_data *craft_project_mold(int material, int level)
{
  struct obj_data *mold = read_object(WEAPON_PROTO, VIRTUAL);

  if (mold == NULL)
    return NULL;
  GET_OBJ_TYPE(mold) = ITEM_ARMOR;
  SET_BIT_AR(GET_OBJ_EXTRA(mold), ITEM_MOLD);
  SET_BIT_AR(GET_OBJ_WEAR(mold), ITEM_WEAR_TAKE);
  SET_BIT_AR(GET_OBJ_WEAR(mold), ITEM_WEAR_BODY);
  GET_OBJ_MATERIAL(mold) = material;
  GET_OBJ_LEVEL(mold) = level;
  GET_OBJ_WEIGHT(mold) = 100;
  GET_OBJ_COST(mold) = 10;
  return mold;
}

/** A mold becomes equipment at completion, through the kit or 'craft mold': crystal affects
 * and enhancement, the essence's masterwork, the feat bonus, the level, the strings, the
 * balance debit, and the gold all land once; nothing moves at admission. */
void Test_kit_create_makes_equipment_from_a_mold_and_balances(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *kit, *mold, *crystal, *essence, *wood_mold;
  enum domain_event_status runtime;
  int create_cmd, objects_before, objects_after;
  struct primary_activity_snapshot snapshot;
  bool created_commands = false, feat_crystal_refused, feat_mold_refused;
  int mold_at_admission = -1, steel_at_admission = -1, gold_at_admission = -1;
  int mold_after = -1, level_after = -1, material_after = -1, str_after = -1, bonus_after = -1;
  int enhancement_after = -1, masterwork_after = -1, steel_after = -1, gold_after = -1;
  int exp_after = -1, in_inventory = 0, named = 0, wood_material = -1, ash_after = -1;
  int wood_in_inventory = 0;

  craft_project_begin(&f);
  craft_project_start_events();
  runtime = domain_event_runtime_init();
  if (complete_cmd_info == NULL)
  {
    created_commands = true;
    create_command_list();
  }
  create_cmd = find_command("create");
  SET_BIT_AR(PRF_FLAGS(ch), PRF_HOLYLIGHT);
  GET_LEVEL(ch) = LVL_IMMORT; /* the staff override makes the masterwork roll certain */
  SET_ABILITY(ch, ABILITY_CRAFT_ARMORSMITHING, 20);
  SET_FEAT(ch, FEAT_MASTERWORK_CRAFTING, 1);
  GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL) = 10;
  GET_GOLD(ch) = 1000;

  kit = craft_project_kit(ch);
  mold = craft_project_mold(MATERIAL_STEEL, 3);
  crystal = read_object(WEAPON_PROTO, VIRTUAL);
  essence = read_object(WEAPON_PROTO, VIRTUAL);
  CuAssertPtrNotNull(tc, kit);
  CuAssertPtrNotNull(tc, mold);
  CuAssertPtrNotNull(tc, crystal);
  CuAssertPtrNotNull(tc, essence);
  GET_OBJ_TYPE(crystal) = ITEM_CRYSTAL;
  GET_OBJ_LEVEL(crystal) = 4;
  crystal->affected[0].location = APPLY_FEAT;
  crystal->affected[0].modifier = FEAT_TOUGHNESS;
  GET_OBJ_TYPE(essence) = ITEM_ESSENCE;
  GET_OBJ_LEVEL(essence) = 5;
  obj_to_obj(mold, kit);
  obj_to_obj(crystal, kit);
  obj_to_obj(essence, kit);
  objects_before = craft_project_live_objects();

  crafting_kit(ch, kit, create_cmd, "a steel breastplate");
  feat_crystal_refused = craft_project_output_has(&f, "Remove the affected crystal") &&
                         !primary_activity_snapshot(ch, &snapshot);
  craft_project_reset_output(&f);
  crystal->affected[0].location = APPLY_STR;
  crystal->affected[0].modifier = 1;
  crystal->affected[0].bonus_type = BONUS_TYPE_DODGE;
  crafting_kit(ch, kit, create_cmd, "a steel breastplate");
  CuAssertTrue(tc, craft_project_output_has(&f, "Remove the affected crystal"));
  CuAssertTrue(tc, !primary_activity_snapshot(ch, &snapshot));
  crystal->affected[0].bonus_type = BONUS_TYPE_UNDEFINED;
  craft_project_reset_output(&f);
  mold->affected[1].location = APPLY_FEAT;
  mold->affected[1].modifier = FEAT_TOUGHNESS;
  crafting_kit(ch, kit, create_cmd, "a steel breastplate");
  feat_mold_refused = craft_project_output_has(&f, "Remove the affected mold") &&
                      !primary_activity_snapshot(ch, &snapshot);
  mold->affected[1] = (struct obj_affected_type){0};

  crafting_kit(ch, kit, create_cmd, "a steel breastplate");
  mold_at_admission = OBJ_FLAGGED(mold, ITEM_MOLD) && mold->in_obj == kit;
  steel_at_admission = GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL);
  gold_at_admission = GET_GOLD(ch);
  craft_project_advance_seconds(70);
  mold_after = OBJ_FLAGGED(mold, ITEM_MOLD);
  in_inventory = mold->carried_by == ch;
  level_after = GET_OBJ_LEVEL(mold);
  material_after = GET_OBJ_MATERIAL(mold);
  str_after = mold->affected[0].location == APPLY_STR ? mold->affected[0].modifier : -1;
  bonus_after = mold->affected[0].bonus_type;
  enhancement_after = GET_OBJ_VAL(mold, 4);
  masterwork_after =
      mold->affected[3].location != 0 && mold->affected[3].bonus_type == BONUS_TYPE_INHERENT;
  steel_after = GET_CRAFT_MAT(ch, CRAFT_MAT_STEEL);
  gold_after = GET_GOLD(ch);
  exp_after = GET_CRAFT_SKILL_EXP(ch, ABILITY_CRAFT_ARMORSMITHING);
  named = mold->short_description && !strcmp(mold->short_description, "a steel breastplate");
  objects_after = craft_project_live_objects();

  /* The editor's entry point runs the same operation on a wood mold from wilderness balances;
   * it finds the kit by its special-procedure binding. */
  obj_index[GET_OBJ_RNUM(kit)].func = crafting_kit;
  wood_mold = craft_project_mold(MATERIAL_WOOD, 1);
  CuAssertPtrNotNull(tc, wood_mold);
  obj_to_obj(wood_mold, kit);
  GET_CRAFT_MAT(ch, CRAFT_MAT_ASH_WOOD) = 5;
  do_craft(ch, "mold an ash wood cuirass", 0, 0);
  craft_project_advance_seconds(70);
  wood_material = GET_OBJ_MATERIAL(wood_mold);
  ash_after = GET_CRAFT_MAT(ch, CRAFT_MAT_ASH_WOOD);
  wood_in_inventory = wood_mold->carried_by == ch && !OBJ_FLAGGED(wood_mold, ITEM_MOLD);

  obj_index[GET_OBJ_RNUM(kit)].func = NULL;
  if (created_commands)
    free_command_list();
  domain_event_runtime_shutdown();
  event_free_all();
  craft_project_end(&f);

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, runtime);
  CuAssertTrue(tc, create_cmd >= 0);
  CuAssertTrue(tc, feat_crystal_refused);
  CuAssertTrue(tc, feat_mold_refused);
  CuAssertIntEquals(tc, 1, mold_at_admission);
  CuAssertIntEquals(tc, 10, steel_at_admission);
  CuAssertIntEquals(tc, 1000, gold_at_admission);
  CuAssertIntEquals(tc, 0, mold_after);
  CuAssertIntEquals(tc, 1, in_inventory);
  CuAssertIntEquals(tc, 4, level_after);
  CuAssertIntEquals(tc, MATERIAL_STEEL, material_after);
  CuAssertIntEquals(tc, 1, str_after);
  CuAssertIntEquals(tc, BONUS_TYPE_ENHANCEMENT, bonus_after);
  CuAssertIntEquals(tc, 1, enhancement_after);
  CuAssertIntEquals(tc, 1, masterwork_after);
  CuAssertIntEquals(tc, 5, steel_after);
  CuAssertIntEquals(tc, 1000 - 4 * 4 * 100 / 3, gold_after);
  CuAssertTrue(tc, exp_after > 0);
  CuAssertIntEquals(tc, 1, named);
  /* The crystal and the essence were consumed. */
  CuAssertIntEquals(tc, objects_before - 2, objects_after);
  CuAssertIntEquals(tc, MATERIAL_ASH, wood_material);
  CuAssertIntEquals(tc, 0, ash_after);
  CuAssertIntEquals(tc, 1, wood_in_inventory);
}

void Test_kit_restring_command(CuTest *tc)
{
  bool created_commands = complete_cmd_info == NULL;
  int cmd;

  if (created_commands)
    create_command_list();
  cmd = find_command("restring");
#ifdef DISABLE_PLAYER_RESTRING
  CuAssertIntEquals(tc, -1, cmd);
#else
  if (cmd >= 0)
  {
    struct craft_project_fixture f;
    struct char_data *ch = &f.ch;
    struct obj_data *kit, *item, *replacement;
    char name[] = "a polished steel dagger";
    char hidden[] = "a polished @steel dagger";
    char colored[] = "a polished st@[F030]eel dagger";
    struct primary_activity_snapshot snapshot;
    bool pending, renamed;

    craft_project_begin(&f);
    craft_project_start_events();
    CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
    GET_GOLD(ch) = 100;
    kit = craft_project_kit(ch);
    item = craft_project_reforgeable_dagger();
    CuAssertPtrNotNull(tc, kit);
    CuAssertPtrNotNull(tc, item);
    obj_index[GET_OBJ_RNUM(kit)].func = crafting_kit;
    GET_OBJ_LEVEL(item) = 1;
    obj_to_obj(item, kit);

    special(ch, cmd, hidden);
    CuAssertTrue(tc, !primary_activity_snapshot(ch, &snapshot));
    special(ch, cmd, name);
    CuAssertTrue(tc, primary_activity_snapshot(ch, &snapshot));
    obj_from_obj(item);
    replacement = craft_project_reforgeable_dagger();
    CuAssertPtrNotNull(tc, replacement);
    GET_OBJ_LEVEL(replacement) = 1;
    obj_to_obj(replacement, kit);
    craft_project_advance_seconds(40);
    CuAssertPtrEquals(tc, replacement, kit->contains);
    CuAssertIntEquals(tc, 100, GET_GOLD(ch));
    obj_from_obj(replacement);
    extract_obj(replacement);
    obj_to_obj(item, kit);

    special(ch, cmd, colored);
    pending = item->in_obj == kit && GET_GOLD(ch) == 100 &&
              strcmp(item->short_description, "a polished steel dagger") != 0;
    craft_project_advance_seconds(40);
    renamed = item->carried_by == ch && GET_GOLD(ch) == 90 &&
              !strcmp(item->name, "a polished steel dagger") &&
              !strcmp(item->short_description, "a polished st\t[F030]eel dagger\tn") &&
              !strcmp(item->description, "A polished st\t[F030]eel dagger\tn lies here.");

    domain_event_runtime_shutdown();
    event_free_all();
    craft_project_end(&f);
    CuAssertTrue(tc, pending);
    CuAssertTrue(tc, renamed);
  }
  CuAssertTrue(tc, cmd >= 0);
#endif
  if (created_commands)
    free_command_list();
}

/** Redesc changes nothing at admission or on cancellation, and applies its description, its
 * gold, and its delivery exactly once at completion. */
void Test_kit_utility_changes_nothing_until_completion(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *kit, *item;
  enum domain_event_status runtime;
  struct primary_activity_snapshot snapshot;
  int redesc_cmd;
  bool created_commands = false;
  int started = 0, unchanged_at_admission = 0, unchanged_after_cancel = 0, still_in_kit = 0;
  int described = 0, gold_after = -1, delivered = 0, exp_after = -1;

  craft_project_begin(&f);
  craft_project_start_events();
  runtime = domain_event_runtime_init();
  if (complete_cmd_info == NULL)
  {
    created_commands = true;
    create_command_list();
  }
  redesc_cmd = find_command("redesc");
  GET_GOLD(ch) = 100;
  kit = craft_project_kit(ch);
  item = craft_project_reforgeable_dagger();
  CuAssertPtrNotNull(tc, kit);
  CuAssertPtrNotNull(tc, item);
  GET_OBJ_LEVEL(item) = 1;
  obj_to_obj(item, kit);

  crafting_kit(ch, kit, redesc_cmd, "A plain steel blade, well kept.");
  started = primary_activity_snapshot(ch, &snapshot);
  unchanged_at_admission =
      item->ex_description == NULL && GET_GOLD(ch) == 100 && item->in_obj == kit;
  primary_activity_cancel(ch, PRIMARY_ACTIVITY_END_PLAYER_CANCELLED, false);
  craft_project_advance_seconds(40);
  unchanged_after_cancel = item->ex_description == NULL && GET_GOLD(ch) == 100;
  still_in_kit = item->in_obj == kit;

  crafting_kit(ch, kit, redesc_cmd, "A plain steel blade, well kept.");
  craft_project_advance_seconds(40);
  described = item->ex_description != NULL && item->ex_description->description != NULL &&
              strstr(item->ex_description->description, "well kept") != NULL;
  gold_after = GET_GOLD(ch);
  delivered = item->carried_by == ch;
  exp_after = GET_CRAFT_SKILL_EXP(ch, ABILITY_CRAFT_WEAPONSMITHING);

  if (created_commands)
    free_command_list();
  domain_event_runtime_shutdown();
  event_free_all();
  craft_project_end(&f);

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, runtime);
  CuAssertTrue(tc, redesc_cmd >= 0);
  CuAssertIntEquals(tc, 1, started);
  CuAssertIntEquals(tc, 1, unchanged_at_admission);
  CuAssertIntEquals(tc, 1, unchanged_after_cancel);
  CuAssertIntEquals(tc, 1, still_in_kit);
  CuAssertIntEquals(tc, 1, described);
  CuAssertIntEquals(tc, 90, gold_after);
  CuAssertIntEquals(tc, 1, delivered);
  /* Renaming is skill-less: no craft experience. */
  CuAssertIntEquals(tc, 0, exp_after);
}

/** Both reforge front ends run one validation: without the forge neither admits, and while
 * one crafting activity runs no other crafting, catalog, or brew work is admitted. */
void Test_reforge_contexts_share_validation_and_refuse_overlap(CuTest *tc)
{
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *kit, *first, *second;
  enum domain_event_status runtime;
  struct primary_activity_snapshot snapshot;
  int reforge_cmd;
  bool created_commands = false;
  int standalone_refused = 0, kit_refused = 0, standalone_started = 0, kit_overlap_refused = 0;
  int catalog_overlap_refused = 0, brew_overlap_refused = 0;

  craft_project_begin(&f);
  craft_project_start_events();
  runtime = domain_event_runtime_init();
  if (complete_cmd_info == NULL)
  {
    created_commands = true;
    create_command_list();
  }
  reforge_cmd = find_command("reforge");
  SET_BIT_AR(PRF_FLAGS(ch), PRF_HOLYLIGHT);
  kit = craft_project_kit(ch);
  first = craft_project_reforgeable_dagger();
  second = craft_project_reforgeable_dagger();
  CuAssertPtrNotNull(tc, kit);
  CuAssertPtrNotNull(tc, first);
  CuAssertPtrNotNull(tc, second);
  obj_to_char(first, ch);
  obj_to_obj(second, kit);

  /* No forge in the room: the same station rule refuses both. */
  f.room.contents = NULL;
  craft_project_reset_output(&f);
  do_reforge_new(ch, "weapon khop", 0, 0);
  standalone_refused =
      craft_project_output_has(&f, "You need") && !primary_activity_snapshot(ch, &snapshot);
  craft_project_reset_output(&f);
  crafting_kit(ch, kit, reforge_cmd, "khop");
  kit_refused =
      craft_project_output_has(&f, "You need") && !primary_activity_snapshot(ch, &snapshot);
  f.room.contents = &f.forge;

  do_reforge_new(ch, "weapon khop", 0, 0);
  standalone_started = primary_activity_snapshot(ch, &snapshot);
  craft_project_reset_output(&f);
  crafting_kit(ch, kit, reforge_cmd, "khop");
  kit_overlap_refused = craft_project_output_has(&f, "already doing something");
  craft_project_reset_output(&f);
  do_craft_with_kits(ch, "nothing", 0, 0);
  catalog_overlap_refused = craft_project_output_has(&f, "already busy") ||
                            craft_project_output_has(&f, "What are you trying to craft");
  craft_project_reset_output(&f);
  do_brew(ch, "bless", 0, 0);
  brew_overlap_refused = craft_project_output_has(&f, "already busy");
  primary_activity_cancel(ch, PRIMARY_ACTIVITY_END_PLAYER_CANCELLED, false);

  if (created_commands)
    free_command_list();
  domain_event_runtime_shutdown();
  event_free_all();
  craft_project_end(&f);

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, runtime);
  CuAssertIntEquals(tc, 1, standalone_refused);
  CuAssertIntEquals(tc, 1, kit_refused);
  CuAssertIntEquals(tc, 1, standalone_started);
  CuAssertIntEquals(tc, 1, kit_overlap_refused);
  CuAssertIntEquals(tc, 1, catalog_overlap_refused);
  CuAssertIntEquals(tc, 1, brew_overlap_refused);
}

/** A catalog recipe runs on the activity manager: success creates the item and pays craft
 * experience once; a struggle retries in the same activity; a failure ends it with nothing. */
void Test_catalog_craft_resolves_success_retry_and_failure(CuTest *tc)
{
  static const char *catalog = "NEW\nName: Plain Dagger\nId  : 11390\nFlag: 0\nVnum: 3299\n"
                               "Time: 10\nAbil: 38 4\nMslf: You craft $p.\nMroo: $n crafts $p.\n"
                               "End :\n$\n";
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct primary_activity_snapshot snapshot;
  enum domain_event_status runtime;
  FILE *file;
  struct obj_affected_type *proto_bonus;
  struct obj_affected_type feat = {APPLY_FEAT, FEAT_TOUGHNESS, BONUS_TYPE_UNIVERSAL, 0};
  bool feat_refused, feat_blocked_at_completion;
  unsigned long seed, retry_seed = 0, failure_seed = 0;
  int r, objects_before, success_objects = -1, success_exp = -1, retry_active = -1;
  int retry_objects = -1, failure_active = -1, failure_objects = -1;

  craft_project_begin(&f);
  craft_project_start_events();
  runtime = domain_event_runtime_init();
  SET_BIT_AR(PRF_FLAGS(ch), PRF_HOLYLIGHT);
  test_clear_crafts();
  file = tmpfile();
  CuAssertPtrNotNull(tc, file);
  if (file == NULL)
    return;
  fputs(catalog, file);
  CuAssertIntEquals(tc, 0, fseek(file, 0, SEEK_SET));
  test_load_crafts_from(file);
  fclose(file);
  objects_before = craft_project_live_objects();

  /* Rank 40 reads as 200 on the legacy scale: it beats any roll up to 40. */
  SET_ABILITY(ch, ABILITY_CRAFT_WEAPONSMITHING, 40);
  proto_bonus = &obj_proto[real_object(WEAPON_PROTO)].affected[0];
  *proto_bonus = (struct obj_affected_type){APPLY_STR, 1, BONUS_TYPE_CIRCUMSTANCE, 0};
  do_craft_with_kits(ch, "Plain Dagger", 0, 0);
  CuAssertTrue(tc, craft_project_output_has(&f, "stacking bonus"));
  CuAssertTrue(tc, !primary_activity_snapshot(ch, &snapshot));
  craft_project_reset_output(&f);
  *proto_bonus = feat;
  do_craft_with_kits(ch, "Plain Dagger", 0, 0);
  feat_refused = craft_project_output_has(&f, "This recipe grants a feat") &&
                 !primary_activity_snapshot(ch, &snapshot);
  craft_project_reset_output(&f);
  *proto_bonus = (struct obj_affected_type){0};
  do_craft_with_kits(ch, "Plain Dagger", 0, 0);
  *proto_bonus = feat;
  craft_project_advance_seconds(12);
  feat_blocked_at_completion = craft_project_output_has(&f, "This recipe grants a feat") &&
                               !primary_activity_snapshot(ch, &snapshot) &&
                               craft_project_live_objects() == objects_before;
  *proto_bonus = (struct obj_affected_type){0};

  do_craft_with_kits(ch, "Plain Dagger", 0, 0);
  CuAssertTrue(tc, primary_activity_snapshot(ch, &snapshot));
  craft_project_advance_seconds(12);
  success_objects = craft_project_live_objects() - objects_before;
  success_exp = GET_CRAFT_SKILL_EXP(ch, ABILITY_CRAFT_WEAPONSMITHING);

  /* Rank 4 (the threshold) reads as 20 against a roll of 0 to 40: 20 to 39 struggles and
   * retries, 40 fails outright. */
  SET_ABILITY(ch, ABILITY_CRAFT_WEAPONSMITHING, 4);
  for (seed = 1; seed < 200000 && (!retry_seed || !failure_seed); seed++)
  {
    circle_srandom(seed);
    r = rand_number(0, 40);
    if (r >= 20 && r <= 39 && !retry_seed)
      retry_seed = seed;
    if (r == 40 && !failure_seed)
      failure_seed = seed;
  }
  objects_before = craft_project_live_objects();
  do_craft_with_kits(ch, "Plain Dagger", 0, 0);
  circle_srandom(retry_seed);
  craft_project_advance_seconds(11);
  retry_active = primary_activity_snapshot(ch, &snapshot);
  retry_objects = craft_project_live_objects() - objects_before;
  primary_activity_cancel(ch, PRIMARY_ACTIVITY_END_PLAYER_CANCELLED, false);
  do_craft_with_kits(ch, "Plain Dagger", 0, 0);
  circle_srandom(failure_seed);
  craft_project_advance_seconds(11);
  failure_active = primary_activity_snapshot(ch, &snapshot);
  failure_objects = craft_project_live_objects() - objects_before;

  test_clear_crafts();
  domain_event_runtime_shutdown();
  event_free_all();
  craft_project_end(&f);

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, runtime);
  CuAssertTrue(tc, feat_refused);
  CuAssertTrue(tc, feat_blocked_at_completion);
  CuAssertTrue(tc, retry_seed && failure_seed);
  CuAssertIntEquals(tc, 1, success_objects);
  CuAssertTrue(tc, success_exp > 0);
  CuAssertIntEquals(tc, 1, retry_active);
  CuAssertIntEquals(tc, 0, retry_objects);
  CuAssertIntEquals(tc, 0, failure_active);
  CuAssertIntEquals(tc, 0, failure_objects);
}

/* Select exact percentile boundaries without depending on a platform-specific seed. */
static unsigned long disenchant_seed(int extraction, int destruction)
{
  unsigned long seed;

  for (seed = 1; seed < 500000; seed++)
  {
    circle_srandom(seed);
    if (rand_number(1, 100) == extraction &&
        (destruction == 0 || rand_number(1, 100) == destruction))
      return seed;
  }
  return 0;
}

void Test_craft_disenchant_preview_and_outcomes(CuTest *tc)
{
  const struct craft_test_prototype row = {MAGICAL_ESSENCE, 0, 0, "essence"};
  struct craft_project_fixture f;
  struct char_data *ch = &f.ch;
  struct obj_data *kit, *item, *replacement;
  unsigned long seed, saved_pulse = pulse;
  bool created_commands = complete_cmd_info == NULL;
  int cmd;
  char argument[] = "";

  craft_project_begin(&f);
  craft_project_use_prototypes(&f, &row, 1);
  GET_OBJ_TYPE(&obj_proto[real_object(MAGICAL_ESSENCE)]) = ITEM_ESSENCE;
  craft_project_start_events();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  if (created_commands)
    create_command_list();
  cmd = find_command("disenchant");
  CuAssertTrue(tc, cmd >= 0);
  GET_POS(ch) = POS_STANDING;
  kit = read_object(ITEM_PROTOTYPE, VIRTUAL);
  GET_OBJ_TYPE(kit) = ITEM_CONTAINER;
  obj_to_char(kit, ch);
  item = read_object(ITEM_PROTOTYPE, VIRTUAL);
  SET_OBJ_FLAG(item, ITEM_MAGIC);
  GET_OBJ_LEVEL(item) = 5;
  obj_to_obj(item, kit);

  crafting_kit(ch, kit, cmd, argument);
  CuAssertTrue(tc, craft_project_output_has(&f, "Extraction: 25%"));
  CuAssertTrue(tc, craft_project_output_has(&f, "Essence level: 1-2"));
  CuAssertTrue(tc, craft_project_output_has(&f, "Base Alchemy XP: 250"));
  CuAssertTrue(tc, craft_project_output_has(&f, "50% chance of destruction"));
  CuAssertIntEquals(tc, 0, GET_CRAFT_SKILL_EXP(ch, ABILITY_CRAFT_ALCHEMY));
  craft_project_advance_seconds(65);
  CuAssertPtrEquals(tc, item, kit->contains);
  seed = disenchant_seed(26, 51);
  CuAssertTrue(tc, seed != 0);
  circle_srandom(seed);
  craft_project_advance_seconds(1);
  CuAssertTrue(tc, craft_project_output_has(&f, "item survived"));
  CuAssertPtrEquals(tc, item, kit->contains);
  CuAssertIntEquals(tc, 250, GET_CRAFT_SKILL_EXP(ch, ABILITY_CRAFT_ALCHEMY));

  /* Retry the surviving item. The other side of the coin consumes it. */
  craft_project_reset_output(&f);
  crafting_kit(ch, kit, cmd, argument);
  seed = disenchant_seed(26, 50);
  CuAssertTrue(tc, seed != 0);
  circle_srandom(seed);
  craft_project_advance_seconds(66);
  CuAssertTrue(tc, craft_project_output_has(&f, "item was destroyed"));
  CuAssertPtrEquals(tc, NULL, kit->contains);
  CuAssertIntEquals(tc, 1, craft_project_live_objects());
  CuAssertIntEquals(tc, 500, GET_CRAFT_SKILL_EXP(ch, ABILITY_CRAFT_ALCHEMY));

  item = read_object(ITEM_PROTOTYPE, VIRTUAL);
  SET_OBJ_FLAG(item, ITEM_MAGIC);
  GET_OBJ_LEVEL(item) = 20;
  obj_to_obj(item, kit);
  craft_project_reset_output(&f);
  crafting_kit(ch, kit, cmd, argument);
  CuAssertTrue(tc, craft_project_output_has(&f, "Extraction: 5%"));
  obj_from_obj(item);
  replacement = read_object(ITEM_PROTOTYPE, VIRTUAL);
  SET_OBJ_FLAG(replacement, ITEM_MAGIC);
  GET_OBJ_LEVEL(replacement) = 20;
  obj_to_obj(replacement, kit);
  craft_project_advance_seconds(70);
  CuAssertPtrEquals(tc, replacement, kit->contains);
  CuAssertIntEquals(tc, 500, GET_CRAFT_SKILL_EXP(ch, ABILITY_CRAFT_ALCHEMY));
  extract_obj(item);

  GET_OBJ_LEVEL(replacement) = 5;
  SET_ABILITY(ch, ABILITY_CRAFT_ALCHEMY, 5);
  craft_project_reset_output(&f);
  crafting_kit(ch, kit, cmd, argument);
  CuAssertTrue(tc, craft_project_output_has(&f, "Extraction: 100%"));
  primary_activity_cancel(ch, PRIMARY_ACTIVITY_END_PLAYER_CANCELLED, false);
  CuAssertPtrEquals(tc, replacement, kit->contains);

  SET_ABILITY(ch, ABILITY_CRAFT_ALCHEMY, 1);
  GET_OBJ_LEVEL(replacement) = 7;
  f.specials.saved.talent_ranks[TALENT_PROFICIENT_ALCHEMY] = 5;
  craft_project_reset_output(&f);
  crafting_kit(ch, kit, cmd, argument);
  CuAssertTrue(tc, craft_project_output_has(&f, "Base: 30%"));
  CuAssertTrue(tc, craft_project_output_has(&f, "Extraction: 40%"));
  craft_project_reset_output(&f);
  f.specials.saved.talent_ranks[TALENT_PROFICIENT_ALCHEMY] = 0;
  seed = disenchant_seed(40, 0);
  CuAssertTrue(tc, seed != 0);
  circle_srandom(seed);
  craft_project_advance_seconds(70);
  CuAssertTrue(tc, !craft_project_output_has(&f, "Extraction:"));
  CuAssertPtrEquals(tc, NULL, kit->contains);
  CuAssertIntEquals(tc, 2, craft_project_live_objects());
  CuAssertIntEquals(tc, MAGICAL_ESSENCE, GET_OBJ_VNUM(ch->carrying));
  CuAssertTrue(tc, GET_OBJ_LEVEL(ch->carrying) >= 1 && GET_OBJ_LEVEL(ch->carrying) <= 3);
  CuAssertIntEquals(tc, 850, GET_CRAFT_SKILL_EXP(ch, ABILITY_CRAFT_ALCHEMY));

  /* A new crafter succeeds at the inclusive 25% boundary and earns rank one. */
  SET_ABILITY(ch, ABILITY_CRAFT_ALCHEMY, 0);
  f.specials.saved.talent_ranks[TALENT_PROFICIENT_ALCHEMY] = 0;
  item = read_object(ITEM_PROTOTYPE, VIRTUAL);
  SET_OBJ_FLAG(item, ITEM_MAGIC);
  GET_OBJ_LEVEL(item) = 5;
  obj_to_obj(item, kit);
  crafting_kit(ch, kit, cmd, argument);
  seed = disenchant_seed(25, 0);
  CuAssertTrue(tc, seed != 0);
  circle_srandom(seed);
  craft_project_advance_seconds(70);
  CuAssertIntEquals(tc, 3, craft_project_live_objects());
  CuAssertPtrEquals(tc, NULL, kit->contains);
  CuAssertIntEquals(tc, MAGICAL_ESSENCE, GET_OBJ_VNUM(ch->carrying));
  CuAssertIntEquals(tc, 1100, GET_CRAFT_SKILL_EXP(ch, ABILITY_CRAFT_ALCHEMY));
  CuAssertIntEquals(tc, 1, GET_ABILITY(ch, ABILITY_CRAFT_ALCHEMY));

  if (created_commands)
    free_command_list();
  craft_project_end(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  pulse = saved_pulse;
}
