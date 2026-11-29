// New LuminariMUD Crafting System by Steve Squires aka Gicker


#include "conf.h"
#include "core/sysdep.h"
#include "core/structs.h"
#include "core/bool.h"
#include "database/mysql.h"
#include "core/utils.h"
#include "core/comm.h"
#include "magic/spells.h"
#include "core/interpreter.h"
#include "core/constants.h"
#include "core/handler.h"
#include "core/db.h"
#include "craft.h"
#include "magic/spells.h"
#include "events/mud_event.h"
#include "core/modify.h" // for parse_at()
#include "obj/treasure.h"
#include "core/mudlim.h"
#include "character/rewards.h"
#include "obj/item.h"
#include "quest/quest.h"
#include "combat/assign_wpn_armor.h"
#include "olc/genolc.h"
#include "olc/genobj.h"
#include "crafting_new.h"
#include "events/activity_manager.h"
#include "events/actions.h"
#include "events/domain_event_world.h"
#include "olc/oasis.h"
#include "character/abilities.h"
#include "character/feats.h"
#include "character/class.h"
#include "olc/improved-edit.h"
#include "character/talents.h" /* crafting talent system */
#include "dgscript/dg_scripts.h"
#include "wilderness/resource_system.h"
#include "wilderness/harvest.h"

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#include "config/vnums.h"
#include "crafting_recipes.h"
#include "crafts.h"

#include <limits.h>


void process_craft_critical_success(struct char_data *ch, struct obj_data *obj);
int get_rapid_talent_bonus(struct char_data *ch, int skill);
int get_insightful_talent_bonus(struct char_data *ch, int skill);
void return_efficient_saved_materials(struct char_data *ch);

int materials_sort_info[NUM_CRAFT_MATS];

#define NEWCRAFT_RESIZE_SYNTAX                                                                     \
  "Syntax is as follows: resize (object-name|add|remove|show|bagin) (new-size)\r\n"

#define CRAFT_MOTE_NOARG                                                                           \
  "Please specity add or remove, and the bonus slot.\r\n"                                          \
  "Eg. craft motes add 1\r\n"                                                                      \
  "-- This will add the required type and number of motes to bonus slot 1.\r\n"

#define NEWCRAFT_CREATE_NOARG1                                                                     \
  "See HELP CRAFTING for more information on how to craft new items.\r\n"                          \
  "Options are:\r\n"                                                                               \
  "craft itemtype (weapon|armor|instrument|misc)\r\n"                                              \
  "craft specifictype (type)\r\n"                                                                  \
  "craft variant (variant name)\r\n"                                                               \
  "craft keywords (keyword string)\r\n"                                                            \
  "craft shortdesc (short desc string)\r\n"                                                        \
  "craft roomdesc (room desc string)\r\n"                                                          \
  "craft extradesc (extra desc string)\r\n"                                                        \
  "craft bonuses (slot) (bonus location) (bonus type) (modifier) (specific)\r\n"                   \
  "craft enhancement (enhancement modifier)\r\n"                                                   \
  "craft instrument (quality|effectiveness|breakability) (amount)\r\n"                             \
  "craft materials (add|remove) (material type)\r\n"                                               \
  "craft motes (add|remove) (enhancement|quality|effectiveness|breakability|bonus slot #)\r\n"     \
  "craft leveladjust (level adjustment)\r\n"                                                       \
  "craft score\r\n"                                                                                \
  "craft show\r\n"                                                                                 \
  "craft check\r\n"                                                                                \
  "craft reset (no "                                                                               \
  "argument|motes|materials|enhancement|instrument|bonuses|descriptions|refine|resize)\r\n"        \
  "craft start\r\n"                                                                                \
  "craft golem - Construct a golem (see 'craft golem' for its options)\r\n"                        \
  "craft catalog [recipe] - Builder catalog recipes (also the \'crafting\' command)\r\n"           \
  "craft imbue list - Gear spell recipes and requirements\r\n"                                     \
  "craft mold - Authored molds are made with a crafting kit: see HELP CRAFTING-KIT\r\n"            \
  "\r\n"                                                                                           \
  "Other commands:\r\n"                                                                            \
  "craft equipment - Show your equipped crafting gear\r\n"                                         \
  "craft tools - Show your equipped crafting/harvesting tools\r\n"

#define NEWCRAFT_CREATE_TYPES                                                                      \
  ("What item type do you wish to make?\r\n"                                                       \
   "-- armor       includes shields\r\n"                                                           \
   "-- weapons     all types\r\n"                                                                  \
   "-- instruments lyres, drums, etc. for bards\r\n"                                               \
   "-- misc        rings, necklaces, earrings, cloaks, belts, etc.\r\n")
#define NEWCRAFT_CREATE_BONUSES_NOARG                                                              \
  "You need to specify all of the bonus information:\r\n"                                          \
  "Eg. craft bonuses (slot) (bonus location) (bonus type) (modifier) (specific)\r\n"               \
  "-- slot needs to be 1-6 as an item can only have 6 bonuses total\r\n"                           \
  "-- bonus location is what the bonus affects. Eg. strength, hit-points, reflex-save, etc. Type " \
  "'applies' for a list.\r\n"                                                                      \
  "-- bonus type is either enhancement or universal. See HELP CRAFTING for more info\r\n"          \
  "-- modifier is how much the bonus will affect that associated stat\r\n"                         \
  "-- specific is only required for feat, skill, and spell slot bonus types\r\n"                   \
  "\r\n"                                                                                           \
  "To reset a bonus slot type: craft bonus [slot] reset\r\n"

#define SUPPLY_ORDER_NOARG1                                                                        \
  "Please specify what supply order action you'd like to take.\r\n"                                \
  "supplyorder list       : Show the open offers, numbered, and your artisan points.\r\n"          \
  "supplyorder select <id>: Take a listed offer by its number.\r\n"                                \
  "supplyorder request    : Request a random supply order project.\r\n"                            \
  "supplyorder show       : Show information on current supply order project.\r\n"                 \
  "supplyorder start      : Begin working on your supply order.\r\n"                               \
  "supplyorder material   : Add/remove materials (add [material] or remove).\r\n"                  \
  "supplyorder complete   : Turn in a completed supply order for reward.\r\n"                      \
  "supplyorder reset      : Reset current supply order project.\r\n"                               \
  "supplyorder abandon    : Cancel existing supply order project entirely.\r\n"                    \
  "supplyorder cooldown   : Display timing information and cooldowns.\r\n"                         \
  "\r\n"

#define HARVEST_NODE_PERCENT_CHANCE 33
#define HARVEST_BASE_TIME 20
#define CREATE_BASE_TIME 60
#define SURVEY_BASE_TIME 3
#define HARVEST_BASE_DC 5
#define CREATE_BASE_DC 10
/* craft leveladjust moves the object level by at most this much, at 5 DC per level. */
#define CRAFT_LEVEL_ADJUST_MAX 5
#define RESIZE_BASE_DC 10
#define HARVEST_MOTE_DICE_SIZE 4
#define HARVEST_MOTE_CHANCE 20
#define HARVEST_BASE_AMOUNT dice(2, 2)
#define HARVEST_BASE_EXP 20
#define CREATE_BASE_EXP 50
#define RESIZE_BASE_EXP 10
#define REFINE_BASE_EXP 10
#define NSUPPLY_ORDER_DURATION 60
#define NSUPPLY_ORDER_NUM_REQUIRED 5
#define NSUPPLY_ORDER_BASE_EXP 50
#define HARVEST_MOTE_MULTIPLIER 150 // Motes gathered are multiplied by this value / 100

// Supply order enhancement constants
#define SUPPLY_BASE_REWARD 100
#define SUPPLY_MATERIAL_BONUS_MULTIPLIER 25
#define SUPPLY_SKILL_BONUS_MULTIPLIER 2
#define SUPPLY_QUANTITY_BONUS 10
#define SUPPLY_RUSH_BONUS_MULTIPLIER 150    // 50% bonus for rush orders
#define SUPPLY_BULK_BONUS_MULTIPLIER 75     // -25% per item but more total
#define SUPPLY_QUALITY_BONUS_MULTIPLIER 200 // 100% bonus for quality orders

#define CRAFT_MOTES_REQ_30 80
#define CRAFT_MOTES_REQ_25 60
#define CRAFT_MOTES_REQ_20 40
#define CRAFT_MOTES_REQ_15 25
#define CRAFT_MOTES_REQ_10 15
#define CRAFT_MOTES_REQ_5 8
#define CRAFT_MOTES_REQ_1 3

// Contract generation functions - structure defined in crafting_new.h
int select_contract_by_id(struct char_data *ch, int contract_id);
static bool supply_contract_is_orderable(const struct supply_contract *contract);


static bool start_craft_activity(struct char_data *ch, int method, int seconds);

void assign_harvest_materials_to_word(void)
{
  ssize_t cnt = 0;

  for (cnt = 0; cnt <= top_of_world; cnt++)
  {
    // erase all harvest materials
    wipe_room_harvest_materials((room_rnum)cnt);
    // check valid sector type
    if (!is_valid_harvesting_sector(world[cnt].sector_type))
      continue;
    // check random chance
    if (!will_room_have_harvest_materials((room_rnum)cnt))
      continue;
    // assign materials
    assign_harvest_materials_to_room((room_rnum)cnt);
  }
}

void assign_harvest_materials_to_room(room_rnum room)
{
  if (room == NOWHERE)
    return;

  int material_type = determine_harvest_material_for_room(room);

  if (material_type != CRAFT_MAT_NONE)
  {
    world[room].harvest_material = material_type;
    world[room].harvest_material_amount = determine_number_of_harvest_units_for_room();
  }
}

int determine_harvest_material_for_room(room_rnum room)
{
  if (room == NOWHERE)
    return 0;

  int zone_low = zone_table[world[room].zone].min_level;
  int zone_high = zone_table[world[room].zone].min_level;
  int zone_level = MIN(30, MAX(1, ((zone_high - zone_low) / 2) + zone_low));
  int grade = determine_grade_by_zone_level(zone_level);
  int group = determine_random_material_group_by_sector_type(world[room].sector_type);

  grade = determine_random_grade(grade);

  // small chance for the grade level to be bumped up by one
  if (dice(1, 20) == 1)
  {
    grade++;
  }

  grade = MAX(1, grade);

  int material = determine_material_type_by_group_and_grade(group, grade);

  return material;
}

int determine_material_type_by_group_and_grade(int group, int grade)
{
  switch (group)
  {
  case CRAFT_GROUP_HARD_METALS:
    if (dice(1, 4) == 1)
      return CRAFT_MAT_STONE;
    switch (grade)
    {
    case 1:
    case 2:
      return dice(1, 3) == 1 ? CRAFT_MAT_ZINC : CRAFT_MAT_TIN;
    case 3:
    case 4:
      return dice(1, 3) == 1 ? CRAFT_MAT_COAL : CRAFT_MAT_IRON;
    case 5:
      return dice(1, 2) == 1 ? CRAFT_MAT_MITHRIL : CRAFT_MAT_ADAMANTINE;
    default:
      break;
    }
    break;
  case CRAFT_GROUP_SOFT_METALS:
    if (dice(1, 4) == 1)
      return CRAFT_MAT_STONE;
    switch (grade)
    {
    case 1:
    case 2:
      return CRAFT_MAT_COPPER;
    case 3:
      return CRAFT_MAT_SILVER;
    case 4:
      return CRAFT_MAT_GOLD;
    case 5:
      return CRAFT_MAT_PLATINUM;
    default:
      break;
    }
    break;
  case CRAFT_GROUP_WOOD:
    switch (grade)
    {
    case 1:
      return CRAFT_MAT_ASH_WOOD;
    case 2:
      return CRAFT_MAT_MAPLE_WOOD;
    case 3:
      return CRAFT_MAT_MAHAGONY_WOOD;
    case 4:
      return CRAFT_MAT_VALENWOOD;
    case 5:
      return CRAFT_MAT_IRONWOOD;
    default:
      break;
    }
    break;
  case CRAFT_GROUP_HIDES:
    switch (grade)
    {
    case 1:
      return CRAFT_MAT_LOW_GRADE_HIDE;
    case 2:
      return CRAFT_MAT_MEDIUM_GRADE_HIDE;
    case 3:
      return CRAFT_MAT_HIGH_GRADE_HIDE;
    case 4:
    case 5:
      return CRAFT_MAT_PRISTINE_GRADE_HIDE;
    default:
      break;
    }
    break;
  case CRAFT_GROUP_CLOTH:
    switch (grade)
    {
    case 1:
      return CRAFT_MAT_HEMP;
    case 2:
      return CRAFT_MAT_FLAX;
    case 3:
      return CRAFT_MAT_WOOL;
    case 4:
      return CRAFT_MAT_COTTON;
    case 5:
      return CRAFT_MAT_SILK;
    default:
      break;
    }
    break;
  default:
    break;
  }
  return CRAFT_MAT_NONE;
}

/* Materials with a live source (the group-and-grade ladder or a storable node drop), and so
 * harvestable by name in the wilderness. Brass, linen, dragonmetal, dragonbone, dragonblood, and
 * bone have no source anywhere and are excluded. */
bool wilderness_pool_material(int material)
{
  switch (material)
  {
  case CRAFT_MAT_TIN:
  case CRAFT_MAT_ZINC:
  case CRAFT_MAT_COPPER:
  case CRAFT_MAT_STONE:
  case CRAFT_MAT_BRONZE:
  case CRAFT_MAT_IRON:
  case CRAFT_MAT_COAL:
  case CRAFT_MAT_SILVER:
  case CRAFT_MAT_STEEL:
  case CRAFT_MAT_COLD_IRON:
  case CRAFT_MAT_ALCHEMAL_SILVER:
  case CRAFT_MAT_GOLD:
  case CRAFT_MAT_MITHRIL:
  case CRAFT_MAT_ADAMANTINE:
  case CRAFT_MAT_PLATINUM:
  case CRAFT_MAT_ASH_WOOD:
  case CRAFT_MAT_MAPLE_WOOD:
  case CRAFT_MAT_MAHAGONY_WOOD:
  case CRAFT_MAT_VALENWOOD:
  case CRAFT_MAT_IRONWOOD:
  case CRAFT_MAT_LOW_GRADE_HIDE:
  case CRAFT_MAT_MEDIUM_GRADE_HIDE:
  case CRAFT_MAT_HIGH_GRADE_HIDE:
  case CRAFT_MAT_PRISTINE_GRADE_HIDE:
  case CRAFT_MAT_DRAGONSCALE:
  case CRAFT_MAT_HEMP:
  case CRAFT_MAT_FLAX:
  case CRAFT_MAT_WOOL:
  case CRAFT_MAT_COTTON:
  case CRAFT_MAT_SILK:
  case CRAFT_MAT_SATIN:
    return true;
  default:
    break;
  }
  return false;
}

static int craft_material_level_adjustment(int material)
{
  switch (material)
  {
  case CRAFT_MAT_TIN:
    return -2;

  case CRAFT_MAT_BRONZE:
  case CRAFT_MAT_COPPER:
  case CRAFT_MAT_LOW_GRADE_HIDE:
  case CRAFT_MAT_ASH_WOOD:
  case CRAFT_MAT_HEMP:
  case CRAFT_MAT_STONE:
  case CRAFT_MAT_COAL:
    return 0;

  case CRAFT_MAT_IRON:
  case CRAFT_MAT_BRASS:
  case CRAFT_MAT_MEDIUM_GRADE_HIDE:
  case CRAFT_MAT_MAPLE_WOOD:
  case CRAFT_MAT_WOOL:
    return 2;

  case CRAFT_MAT_STEEL:
  case CRAFT_MAT_SILVER:
  case CRAFT_MAT_MAHAGONY_WOOD:
  case CRAFT_MAT_LINEN:
    return 4;

  case CRAFT_MAT_COLD_IRON:
  case CRAFT_MAT_ALCHEMAL_SILVER:
  case CRAFT_MAT_GOLD:
  case CRAFT_MAT_HIGH_GRADE_HIDE:
  case CRAFT_MAT_VALENWOOD:
  case CRAFT_MAT_COTTON:
    return 5;

  case CRAFT_MAT_MITHRIL:
  case CRAFT_MAT_SILK:
    return 7;

  case CRAFT_MAT_ADAMANTINE:
  case CRAFT_MAT_PLATINUM:
  case CRAFT_MAT_PRISTINE_GRADE_HIDE:
  case CRAFT_MAT_IRONWOOD:
  case CRAFT_MAT_SATIN:
    return 8;

  case CRAFT_MAT_DRAGONMETAL:
  case CRAFT_MAT_DRAGONSCALE:
  case CRAFT_MAT_DRAGONBONE:
    return 10;
  default:
    break;
  }
  return 0;
}

int harvesting_skill_by_material(int material)
{
  switch (material)
  {
  case CRAFT_MAT_TIN:
  case CRAFT_MAT_BRONZE:
  case CRAFT_MAT_IRON:
  case CRAFT_MAT_STEEL:
  case CRAFT_MAT_COLD_IRON:
  case CRAFT_MAT_ALCHEMAL_SILVER:
  case CRAFT_MAT_MITHRIL:
  case CRAFT_MAT_ADAMANTINE:
  case CRAFT_MAT_DRAGONMETAL:
  case CRAFT_MAT_COPPER:
  case CRAFT_MAT_SILVER:
  case CRAFT_MAT_GOLD:
  case CRAFT_MAT_PLATINUM:
  case CRAFT_MAT_COAL:
  case CRAFT_MAT_ZINC:
  case CRAFT_MAT_STONE:
    return ABILITY_HARVEST_MINING;

  case CRAFT_MAT_LOW_GRADE_HIDE:
  case CRAFT_MAT_MEDIUM_GRADE_HIDE:
  case CRAFT_MAT_HIGH_GRADE_HIDE:
  case CRAFT_MAT_PRISTINE_GRADE_HIDE:
  case CRAFT_MAT_DRAGONSCALE:
    return ABILITY_HARVEST_HUNTING;

  case CRAFT_MAT_ASH_WOOD:
  case CRAFT_MAT_MAPLE_WOOD:
  case CRAFT_MAT_MAHAGONY_WOOD:
  case CRAFT_MAT_VALENWOOD:
  case CRAFT_MAT_IRONWOOD:
  case CRAFT_MAT_DRAGONBONE:
    return ABILITY_HARVEST_FORESTRY;

  case CRAFT_MAT_HEMP:
  case CRAFT_MAT_WOOL:
  case CRAFT_MAT_LINEN:
  case CRAFT_MAT_FLAX:
  case CRAFT_MAT_SATIN:
  case CRAFT_MAT_COTTON:
  case CRAFT_MAT_SILK:
    return ABILITY_HARVEST_GATHERING;
  default:
    break;
  }
  return 0;
}

int determine_random_material_group_by_sector_type(room_rnum sector)
{
  int chance = dice(1, 100);

  switch (sector)
  {
  case SECT_FIELD:
    if (chance <= 75)
      return CRAFT_GROUP_CLOTH;
    else
      return CRAFT_GROUP_HIDES;

  case SECT_FOREST:
  case SECT_TAIGA:
    if (chance <= 75)
      return CRAFT_GROUP_WOOD;
    else
      return CRAFT_GROUP_HIDES;

  case SECT_HILLS:
  case SECT_UD_WILD:
    if (chance <= 25)
      return CRAFT_GROUP_CLOTH;
    else if (chance <= 50)
      return CRAFT_GROUP_HIDES;
    else if (chance <= 75)
      return CRAFT_GROUP_HARD_METALS;
    else
      return CRAFT_GROUP_SOFT_METALS;

  case SECT_MOUNTAIN:
    if (chance <= 20)
      return CRAFT_GROUP_HIDES;
    else if (chance <= 60)
      return CRAFT_GROUP_HARD_METALS;
    else
      return CRAFT_GROUP_SOFT_METALS;

  case SECT_HIGH_MOUNTAIN:
    if (chance <= 50)
      return CRAFT_GROUP_HARD_METALS;
    else
      return CRAFT_GROUP_SOFT_METALS;

  case SECT_DESERT:
    if (chance <= 25)
      return CRAFT_GROUP_CLOTH;
    else
      return CRAFT_GROUP_HIDES;

  case SECT_MARSHLAND:
    if (chance <= 25)
      return CRAFT_GROUP_CLOTH;
    else if (chance <= 50)
      return CRAFT_GROUP_WOOD;
    else
      return CRAFT_GROUP_HIDES;

  case SECT_CAVE:
    if (chance <= 50)
      return CRAFT_GROUP_HARD_METALS;
    else
      return CRAFT_GROUP_SOFT_METALS;

  case SECT_JUNGLE:
    if (chance <= 25)
      return CRAFT_GROUP_CLOTH;
    else if (chance <= 50)
      return CRAFT_GROUP_HIDES;
    else
      return CRAFT_GROUP_WOOD;

  case SECT_TUNDRA:
    if (chance <= 60)
      return CRAFT_GROUP_HIDES;
    else if (chance <= 80)
      return CRAFT_GROUP_HARD_METALS;
    else
      return CRAFT_GROUP_SOFT_METALS;

    // case SECT_BEACH:
    // case SECT_RIVER:
    // case SECT_UD_WATER:
    // case SECT_OCEAN:
    // case SECT_WATER_SWIM:
    // case SECT_WATER_NOSWIM:
    // case SECT_UNDERWATER:
    break;
  default:
    break;
  }

  return CRAFT_GROUP_NONE;
}

int determine_random_grade(int grade)
{
  int chance = dice(1, 100);

  switch (grade)
  {
  case 1:
    return 1;
  case 2:
    if (chance <= 66)
      return 1;
    else
      return 2;
  case 3:
    if (chance <= 50)
      return 1;
    else if (chance <= 85)
      return 2;
    else
      return 3;
  case 4:
    if (chance <= 30)
      return 1;
    else if (chance <= 60)
      return 2;
    else if (chance <= 85)
      return 3;
    else
      return 4;
  case 5:
    if (chance <= 25)
      return 1;
    else if (chance <= 50)
      return 2;
    else if (chance <= 70)
      return 3;
    else if (chance <= 85)
      return 4;
    else
      return 5;
    break;
  default:
    break;
  }
  return 1;
}

int determine_grade_by_zone_level(int zone_level)
{
  if (zone_level <= 6)
    return 1;
  else if (zone_level <= 12)
    return 2;
  else if (zone_level <= 18)
    return 3;
  else if (zone_level <= 24)
    return 4;
  else
    return 5;
}

int determine_number_of_harvest_units_for_room(void)
{
  return dice(2, 6);
}

bool will_room_have_harvest_materials(room_rnum room)
{
  if (room == NOWHERE)
    return FALSE;

  if (ROOM_FLAGGED(room, ROOM_HARVEST_NODE))
    return TRUE;

  int chance = HARVEST_NODE_PERCENT_CHANCE;

  if (dice(1, 100) <= chance)
    return TRUE;

  return FALSE;
}

bool is_valid_harvesting_sector(int sector)
{
  switch (sector)
  {
  case SECT_FIELD:
  case SECT_FOREST:
  case SECT_HILLS:
  case SECT_MOUNTAIN:
  case SECT_DESERT:
  case SECT_MARSHLAND:
  case SECT_HIGH_MOUNTAIN:
  case SECT_UD_WILD:
  case SECT_CAVE:
  case SECT_JUNGLE:
  case SECT_TUNDRA:
  case SECT_TAIGA:

    // case SECT_UD_WATER:
    // case SECT_BEACH:
    // case SECT_RIVER:
    // case SECT_OCEAN:
    // case SECT_WATER_SWIM:
    // case SECT_WATER_NOSWIM:
    // case SECT_UNDERWATER:
    return TRUE;
  default:
    break;
  }
  return FALSE;
}

bool room_has_harvest_materials(room_rnum room)
{
  if (room == NOWHERE)
    return FALSE;

  int i = 0;

  for (i = 1; i < NUM_CRAFT_MATS; i++)
    if (world[room].harvest_material > 0)
      return TRUE;

  return FALSE;
}

void wipe_room_harvest_materials(room_rnum room)
{
  if (room == NOWHERE)
    return;

  int i = 0;

  for (i = 1; i < NUM_CRAFT_MATS; i++)
    world[room].harvest_material = 0;
}

int material_grade(int material)
{
  switch (material)
  {
  case CRAFT_MAT_COPPER:
  case CRAFT_MAT_TIN:
  case CRAFT_MAT_LOW_GRADE_HIDE:
  case CRAFT_MAT_ASH_WOOD:
  case CRAFT_MAT_HEMP:
  case CRAFT_MAT_ZINC:
  case CRAFT_MAT_STONE:
    return 1;

  case CRAFT_MAT_BRONZE:
  case CRAFT_MAT_MEDIUM_GRADE_HIDE:
  case CRAFT_MAT_MAPLE_WOOD:
  case CRAFT_MAT_LINEN:
  case CRAFT_MAT_FLAX:
    return 2;

  case CRAFT_MAT_IRON:
  case CRAFT_MAT_COAL:
  case CRAFT_MAT_SILVER:
  case CRAFT_MAT_HIGH_GRADE_HIDE:
  case CRAFT_MAT_MAHAGONY_WOOD:
  case CRAFT_MAT_WOOL:
    return 3;

  case CRAFT_MAT_STEEL:
  case CRAFT_MAT_COLD_IRON:
  case CRAFT_MAT_ALCHEMAL_SILVER:
  case CRAFT_MAT_GOLD:
  case CRAFT_MAT_PRISTINE_GRADE_HIDE:
  case CRAFT_MAT_VALENWOOD:
  case CRAFT_MAT_SILK:
  case CRAFT_MAT_COTTON:
    return 4;

  case CRAFT_MAT_MITHRIL:
  case CRAFT_MAT_PLATINUM:
  case CRAFT_MAT_ADAMANTINE:
  case CRAFT_MAT_DRAGONSCALE:
  case CRAFT_MAT_DRAGONBONE:
  case CRAFT_MAT_IRONWOOD:
  case CRAFT_MAT_SATIN:
    return 5;

  case CRAFT_MAT_DRAGONMETAL:
    return 6;
  default:
    break;
  }
  return 0;
}

int craft_group_by_material(int material)
{
  switch (material)
  {
  case CRAFT_MAT_TIN:
  case CRAFT_MAT_BRONZE:
  case CRAFT_MAT_IRON:
  case CRAFT_MAT_STEEL:
  case CRAFT_MAT_COLD_IRON:
  case CRAFT_MAT_ALCHEMAL_SILVER:
  case CRAFT_MAT_MITHRIL:
  case CRAFT_MAT_ADAMANTINE:
  case CRAFT_MAT_DRAGONMETAL:
  case CRAFT_MAT_ZINC:
    return CRAFT_GROUP_HARD_METALS;

  case CRAFT_MAT_COPPER:
  case CRAFT_MAT_BRASS:
  case CRAFT_MAT_SILVER:
  case CRAFT_MAT_GOLD:
  case CRAFT_MAT_PLATINUM:
    return CRAFT_GROUP_SOFT_METALS;

  case CRAFT_MAT_LOW_GRADE_HIDE:
  case CRAFT_MAT_MEDIUM_GRADE_HIDE:
  case CRAFT_MAT_HIGH_GRADE_HIDE:
  case CRAFT_MAT_PRISTINE_GRADE_HIDE:
  case CRAFT_MAT_DRAGONSCALE:
    return CRAFT_GROUP_HIDES;

  case CRAFT_MAT_ASH_WOOD:
  case CRAFT_MAT_MAPLE_WOOD:
  case CRAFT_MAT_MAHAGONY_WOOD:
  case CRAFT_MAT_VALENWOOD:
  case CRAFT_MAT_IRONWOOD:
  case CRAFT_MAT_DRAGONBONE:
    return CRAFT_GROUP_WOOD;

  case CRAFT_MAT_HEMP:
  case CRAFT_MAT_WOOL:
  case CRAFT_MAT_LINEN:
  case CRAFT_MAT_FLAX:
  case CRAFT_MAT_COTTON:
  case CRAFT_MAT_SATIN:
  case CRAFT_MAT_SILK:
    return CRAFT_GROUP_CLOTH;

  case CRAFT_MAT_STONE:
    return CRAFT_GROUP_STONE;

  case CRAFT_MAT_COAL:
  case CRAFT_MAT_DRAGONBLOOD:
    return CRAFT_GROUP_REFINING;
  default:
    break;
  }
  return CRAFT_GROUP_NONE;
}

void survey_complete(struct char_data *ch)
{
  ch->player_specials->surveyed_room = TRUE;
  if (world[IN_ROOM(ch)].harvest_material != CRAFT_MAT_NONE &&
      world[IN_ROOM(ch)].harvest_material_amount > 0)
  {
    if (GET_LEVEL(ch) >= LVL_IMMORT)
    {
      send_to_char(ch, "There are %d units of %s to be harvested here.\r\n",
                   world[IN_ROOM(ch)].harvest_material_amount,
                   crafting_materials[world[IN_ROOM(ch)].harvest_material]);
      send_to_char(ch, "Players will see:\r\n");
    }
    send_to_char(ch, "You find %s here.\r\n",
                 crafting_material_nodes[world[IN_ROOM(ch)].harvest_material]);
  }
  else
  {
    send_to_char(ch, "There is nothing here to harvest.\r\n");
  }
  GET_CRAFT(ch).crafting_method = 0;
  GET_CRAFT(ch).craft_duration = 0;
  GET_CRAFT(ch).survey_rooms = d20(ch) + 5;
  send_to_char(ch, "You have surveyed %d rooms of the surrounding area.\r\n",
               GET_CRAFT(ch).survey_rooms);
  act("$n finishes surveying.", FALSE, ch, 0, 0, TO_ROOM);
}

static void set_crafting_itemtype(struct char_data *ch, char *arg2)
{
  int i = 0;

  if (GET_CRAFT(ch).crafting_item_type != CRAFT_TYPE_NONE)
  {
    send_to_char(ch, "You have already set the item type. You need to reset the crafting project "
                     "to change this, by typing 'craft reset'.\r\n");
    return;
  }

  if (!*arg2)
  {
    send_to_char(ch, "%s", NEWCRAFT_CREATE_TYPES);
    return;
  }
  /* Golems are built with 'craft golem', not as an item project. */
  for (i = 1; i < CRAFT_TYPE_GOLEM; i++)
  {
    if (is_abbrev(arg2, crafting_types[i]))
      break;
  }
  if (i >= CRAFT_TYPE_GOLEM)
  {
    send_to_char(ch, "That is not a valid crafting type.\r\n");
    send_to_char(ch, "%s", NEWCRAFT_CREATE_TYPES);
    return;
  }

  if (i == CRAFT_TYPE_INSTRUMENT)
  {
    GET_CRAFT(ch).instrument_breakability = INSTRUMENT_BREAKABILITY_DEFAULT;
  }

  send_to_char(ch, "Crafting item type set to: %s\r\n", crafting_types[i]);

  if (GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_WEAPON ||
      GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_ARMOR)
  {
    if (GET_CRAFT(ch).crafting_item_type != i)
    {
      send_to_char(ch, "The enhancement bonus has been reset to zero.\r\n");
      GET_CRAFT(ch).enhancement = 0;
    }
  }

  GET_CRAFT(ch).crafting_item_type = i;
  GET_CRAFT(ch).craft_variant = -1; // Initialize variant to "not set"
}

/* craft specifictype offers a type only when a recipe variant builds it. */
static bool craft_specific_type_has_recipe(int item_type, int specific)
{
  int recipe, variant;

  for (recipe = CRAFT_RECIPE_NONE + 1; recipe < NUM_CRAFTING_RECIPES; recipe++)
  {
    if (crafting_recipes[recipe].object_type != craft_recipe_by_type(item_type) ||
        crafting_recipes[recipe].practical_type != specific)
      continue;
    for (variant = 0; variant < NUM_CRAFT_VARIANTS; variant++)
      if (crafting_recipes[recipe].materials[0][variant][0] != 0)
        return TRUE;
  }
  return FALSE;
}

static void craft_show_weapon_types(struct char_data *ch)
{
  int i = 0, count = 0;

  for (i = 1; i < NUM_WEAPON_TYPES; i++)
  {
    if (!craft_specific_type_has_recipe(CRAFT_TYPE_WEAPON, i))
      continue;
    send_to_char(ch, "%-25s ", weapon_list[i].name);
    if ((count % 3) == 0)
      send_to_char(ch, "\r\n");
    count++;
  }
  if ((count % 3) != 0)
    send_to_char(ch, "\r\n");
}

static void set_craft_weapon_type(struct char_data *ch, char *arg2)
{
  int i = 0;

  if (!*arg2)
  {
    send_to_char(ch, "\tCYou need to specify a weapon type:\tn\r\n");
    craft_show_weapon_types(ch);
    return;
  }

  for (i = 1; i < NUM_WEAPON_TYPES; i++)
  {
    if (is_abbrev(arg2, weapon_list[i].name) &&
        craft_specific_type_has_recipe(CRAFT_TYPE_WEAPON, i))
      break;
  }

  if (i >= NUM_WEAPON_TYPES)
  {
    send_to_char(ch, "That is not a valid weapon type.\r\n");
    craft_show_weapon_types(ch);
    return;
  }

  GET_CRAFT(ch).crafting_specific = i;
  send_to_char(ch, "Crafting weapon type set to: %s\r\n", weapon_list[i].name);
}

static void craft_show_armor_types(struct char_data *ch)
{
  int i = 0, count = 0;

  for (i = 1; i < NUM_SPEC_ARMOR_TYPES; i++)
  {
    if (!craft_specific_type_has_recipe(CRAFT_TYPE_ARMOR, i))
      continue;
    send_to_char(ch, "%-25s ", armor_list[i].name);
    if ((++count % 3) == 0)
      send_to_char(ch, "\r\n");
  }
  if ((count % 3) != 0)
    send_to_char(ch, "\r\n");
}

static void set_craft_armor_type(struct char_data *ch, char *arg2)
{
  int i = 0;

  if (!*arg2)
  {
    send_to_char(ch, "\tCYou need to specify an armor type:\tn\r\n");
    craft_show_armor_types(ch);
    return;
  }

  for (i = 1; i < NUM_SPEC_ARMOR_TYPES; i++)
  {
    if (is_abbrev(arg2, armor_list[i].name) && craft_specific_type_has_recipe(CRAFT_TYPE_ARMOR, i))
      break;
  }

  if (i >= NUM_SPEC_ARMOR_TYPES)
  {
    send_to_char(ch, "That is not a valid armor type.\r\n");
    craft_show_armor_types(ch);
    return;
  }

  GET_CRAFT(ch).crafting_specific = i;
  send_to_char(ch, "Crafting armor type set to: %s\r\n", armor_list[i].name);
}

static void craft_show_instrument_types(struct char_data *ch)
{
  int i = 0;

  for (i = 1; i < NUM_CRAFT_INSTRUMENT_TYPES; i++)
  {
    send_to_char(ch, "%-25s ", crafting_instrument_types[i]);
    if ((i % 3) == 0)
      send_to_char(ch, "\r\n");
  }
  if ((i % 3) != 0)
    send_to_char(ch, "\r\n");
}

static void set_craft_instrument_type(struct char_data *ch, char *arg2)
{
  int i = 0;

  if (!*arg2)
  {
    send_to_char(ch, "\tCYou need to specify an instrument type:\tn\r\n");
    craft_show_instrument_types(ch);
    return;
  }

  for (i = 1; i < NUM_CRAFT_INSTRUMENT_TYPES; i++)
  {
    if (is_abbrev(arg2, crafting_instrument_types[i]))
      break;
  }

  if (i >= NUM_CRAFT_INSTRUMENT_TYPES)
  {
    send_to_char(ch, "That is not a valid instrument type.\r\n");
    craft_show_instrument_types(ch);
    return;
  }

  GET_CRAFT(ch).crafting_specific = i;
  send_to_char(ch, "Crafting instrument type set to: %s\r\n", crafting_instrument_types[i]);
}

static void craft_show_misc_types(struct char_data *ch)
{
  int i = 0;

  for (i = 1; i < NUM_CRAFT_MISC_TYPES; i++)
  {
    send_to_char(ch, "%-25s ", crafting_misc_types[i]);
    if ((i % 3) == 0)
      send_to_char(ch, "\r\n");
  }
  if ((i % 3) != 0)
    send_to_char(ch, "\r\n");
}

static void set_craft_misc_type(struct char_data *ch, char *arg2)
{
  int i = 0;

  if (!*arg2)
  {
    send_to_char(ch, "\tCYou need to specify a misc type:\tn\r\n");
    craft_show_misc_types(ch);
    return;
  }

  for (i = 1; i < NUM_CRAFT_MISC_TYPES; i++)
  {
    if (is_abbrev(arg2, crafting_misc_types[i]))
      break;
  }

  if (i >= NUM_CRAFT_MISC_TYPES)
  {
    send_to_char(ch, "That is not a valid misc type.\r\n");
    craft_show_misc_types(ch);
    return;
  }

  GET_CRAFT(ch).crafting_specific = i;
  send_to_char(ch, "Crafting misc type set to: %s\r\n", crafting_misc_types[i]);
}

static void set_crafting_keywords(struct char_data *ch, const char *arg2)
{
  if (!*arg2)
  {
    send_to_char(ch,
                 "You need to specify the keyword list. Do not add dashes to the keywords.\r\n");
    return;
  }
  if (strstr(arg2, "-"))
  {
    send_to_char(ch, "Please do not use dashes in the keyword list, as it can affect the ability "
                     "to target the object.\r\n");
    return;
  }
  if (strlen(arg2) > 100)
  {
    send_to_char(ch, "The keyword list must be less than 100 characters.\r\n");
    return;
  }
  if (GET_CRAFT(ch).crafting_item_type == 0 || GET_CRAFT(ch).crafting_specific == 0 ||
      GET_CRAFT(ch).craft_variant == -1 || GET_CRAFT(ch).crafting_recipe == 0)
  {
    send_to_char(ch, "You must set item type, specific type and variant first.\r\n");
    return;
  }
  if (GET_CRAFT(ch).materials[crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                                  .materials[0][GET_CRAFT(ch).craft_variant][0]][1] == 0)
  {
    send_to_char(ch, "You must add the primary material before you can set keywords.\r\n");
    return;
  }
  if (!strstr(arg2, crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                        .variant_descriptions[GET_CRAFT(ch).craft_variant]) ||
      !strstr(arg2,
              crafting_material_descriptions
                  [GET_CRAFT(ch).materials[crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                                               .materials[0][GET_CRAFT(ch).craft_variant][0]][0]]))
  {
    send_to_char(
        ch,
        "You need to have the variant type '%s' and material type '%s' in your keyword list.\r\n",
        crafting_recipes[GET_CRAFT(ch).crafting_recipe]
            .variant_descriptions[GET_CRAFT(ch).craft_variant],
        crafting_material_descriptions
            [GET_CRAFT(ch).materials[crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                                         .materials[0][GET_CRAFT(ch).craft_variant][0]][0]]);
    return;
  }
  if (GET_CRAFT(ch).keywords)
    free(GET_CRAFT(ch).keywords);
  GET_CRAFT(ch).keywords = strdup(arg2);
  send_to_char(ch, "You have set the keywords for your crafting item to:\r\n-- %s\r\n", arg2);
  return;
}

static void set_crafting_short_desc(struct char_data *ch, const char *arg2)
{
  if (!*arg2)
  {
    send_to_char(ch, "You need to specify the object's short description.\r\n");
    return;
  }

  if (strlen(arg2) > 100)
  {
    send_to_char(ch, "The short description must be less than 100 characters.\r\n");
    return;
  }
  if (GET_CRAFT(ch).crafting_item_type == 0 || GET_CRAFT(ch).crafting_specific == 0 ||
      GET_CRAFT(ch).craft_variant == -1 || GET_CRAFT(ch).crafting_recipe == 0)
  {
    send_to_char(ch, "You must set item type, specific type and variant first.\r\n");
    return;
  }
  if (GET_CRAFT(ch).materials[crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                                  .materials[0][GET_CRAFT(ch).craft_variant][0]][1] == 0)
  {
    send_to_char(ch, "You must add the primary material before you can set short description.\r\n");
    return;
  }
  if (!strstr(arg2, crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                        .variant_descriptions[GET_CRAFT(ch).craft_variant]) ||
      !strstr(arg2,
              crafting_material_descriptions
                  [GET_CRAFT(ch).materials[crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                                               .materials[0][GET_CRAFT(ch).craft_variant][0]][0]]))
  {
    send_to_char(
        ch,
        "You need to have the variant type '%s' and material type '%s' in your short "
        "description.\r\n",
        crafting_recipes[GET_CRAFT(ch).crafting_recipe]
            .variant_descriptions[GET_CRAFT(ch).craft_variant],
        crafting_material_descriptions
            [GET_CRAFT(ch).materials[crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                                         .materials[0][GET_CRAFT(ch).craft_variant][0]][0]]);
    return;
  }
  if (GET_CRAFT(ch).short_description)
    free(GET_CRAFT(ch).short_description);
  GET_CRAFT(ch).short_description = strdup(arg2);
  send_to_char(ch, "You have set the short description for your crafting item to:\r\n-- %s\r\n",
               arg2);
  return;
}

static void set_crafting_room_desc(struct char_data *ch, const char *arg2)
{
  if (!*arg2)
  {
    send_to_char(ch, "You need to specify the object's short description. This displays as the "
                     "name of the item.\r\n");
    return;
  }

  if (strlen(arg2) > 120)
  {
    send_to_char(ch, "The room description must be less than 120 characters. This is what shows "
                     "when you type 'look' in a room.\r\n");
    return;
  }
  if (GET_CRAFT(ch).crafting_item_type == 0 || GET_CRAFT(ch).crafting_specific == 0 ||
      GET_CRAFT(ch).craft_variant == -1 || GET_CRAFT(ch).crafting_recipe == 0)
  {
    send_to_char(ch, "You must set item type, specific type and variant first.\r\n");
    return;
  }
  if (GET_CRAFT(ch).materials[crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                                  .materials[0][GET_CRAFT(ch).craft_variant][0]][1] == 0)
  {
    send_to_char(
        ch, "You must add the primary material before you can set the long/room description\r\n");
    return;
  }
  if (!strstr(arg2, crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                        .variant_descriptions[GET_CRAFT(ch).craft_variant]) ||
      !strstr(arg2,
              crafting_material_descriptions
                  [GET_CRAFT(ch).materials[crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                                               .materials[0][GET_CRAFT(ch).craft_variant][0]][0]]))
  {
    send_to_char(
        ch,
        "You need to have the variant type '%s' and material type '%s' in your long/room "
        "description.\r\n",
        crafting_recipes[GET_CRAFT(ch).crafting_recipe]
            .variant_descriptions[GET_CRAFT(ch).craft_variant],
        crafting_material_descriptions
            [GET_CRAFT(ch).materials[crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                                         .materials[0][GET_CRAFT(ch).craft_variant][0]][0]]);
    return;
  }
  if (GET_CRAFT(ch).room_description)
    free(GET_CRAFT(ch).room_description);
  GET_CRAFT(ch).room_description = strdup(arg2);
  send_to_char(ch, "You have set the room description for your crafting item to:\r\n-- %s\r\n",
               arg2);
  return;
}

static void set_crafting_extra_desc(struct char_data *ch, const char *arg2)
{
  if (GET_CRAFT(ch).keywords == NULL)
  {
    send_to_char(
        ch, "You must set the object's keywords before you can add the extra description.\r\n");
    return;
  }

  if (!*arg2)
  {
    send_to_char(ch, "You need to specify the object's extra description. This displays when you "
                     "type 'look (item)'.\r\n");
    return;
  }

  if (strlen(arg2) > MAX_EXTRA_DESC)
  {
    send_to_char(ch,
                 "The extra description must be less than %d characters. This is what shows when "
                 "you type 'look (item)'.\r\n",
                 MAX_EXTRA_DESC);
    return;
  }

  if (GET_CRAFT(ch).ex_description)
    free(GET_CRAFT(ch).ex_description);
  GET_CRAFT(ch).ex_description = strdup(arg2);
  send_to_char(ch, "You have set the extra description for your crafting item to:\r\n-- %s\r\n",
               arg2);
  return;
}

int get_enhancement_mote_type(struct char_data *ch __attribute__((unused)), int type, int spec)
{
  switch (type)
  {
  case CRAFT_TYPE_WEAPON:
    switch (weapon_list[spec].weaponFamily)
    {
    case WEAPON_FAMILY_MONK:
      return CRAFTING_MOTE_AIR;
    case WEAPON_FAMILY_LIGHT_BLADE:
      return CRAFTING_MOTE_DARK;
    case WEAPON_FAMILY_HAMMER:
      return CRAFTING_MOTE_EARTH;
    case WEAPON_FAMILY_RANGED:
      return CRAFTING_MOTE_FIRE;
    case WEAPON_FAMILY_HEAVY_BLADE:
      return CRAFTING_MOTE_ICE;
    case WEAPON_FAMILY_POLEARM:
      return CRAFTING_MOTE_LIGHT;
    case WEAPON_FAMILY_DOUBLE:
      return CRAFTING_MOTE_LIGHTNING;
    case WEAPON_FAMILY_AXE:
      return CRAFTING_MOTE_WATER;
    default:
      return CRAFTING_MOTE_NONE;
    }
    break;
  case CRAFT_TYPE_ARMOR:
    switch (armor_list[spec].armorType)
    {
    case ARMOR_TYPE_HEAVY:
      return CRAFTING_MOTE_LIGHTNING;
    case ARMOR_TYPE_LIGHT:
      return CRAFTING_MOTE_FIRE;
    case ARMOR_TYPE_MEDIUM:
      return CRAFTING_MOTE_EARTH;
    case ARMOR_TYPE_SHIELD:
      return CRAFTING_MOTE_WATER;
    case ARMOR_TYPE_TOWER_SHIELD:
      return CRAFTING_MOTE_AIR;
    case ARMOR_TYPE_NONE:
      return CRAFTING_MOTE_ICE;
    default:
      return CRAFTING_MOTE_NONE;
    }
    break;
  default:
    return CRAFTING_MOTE_NONE;
  }
  return CRAFTING_MOTE_NONE;
}

void set_crafting_motes(struct char_data *ch, const char *argument)
{
  int slot = 0, enhancement = 0, method = 0;
  int have = 0, required = 0, mote_type = 0, allocated = 0;
  int location = 0, modifier = 0, bonus_type = 0, specific = 0;
  char arg1[100], arg2[100];

  two_arguments(argument, arg1, sizeof(arg1), arg2, sizeof(arg2));

  if (!*arg1 || !*arg2)
  {
    send_to_char(ch, "%s", CRAFT_MOTE_NOARG);
    return;
  }

  // weapon / armor / shield enhancement bonus
  if (is_abbrev(arg2, "enhancement"))
  {
    enhancement = GET_CRAFT(ch).enhancement;

    if (enhancement <= 0)
    {
      send_to_char(ch, "The enhancement bonus on this project is zero. If it is an armor, shield "
                       "or weapon, you can set it using 'craft enhancement'\r\n");
      return;
    }

    if (GET_CRAFT(ch).crafting_item_type == 0 || GET_CRAFT(ch).crafting_specific == 0)
    {
      send_to_char(ch, "You must set the item type and specific type before continuing.\r\n");
      return;
    }

    if (GET_CRAFT(ch).crafting_item_type != CRAFT_TYPE_ARMOR &&
        GET_CRAFT(ch).crafting_item_type != CRAFT_TYPE_WEAPON)
    {
      send_to_char(ch, "You can only set motes for armor, shields and weapons.\r\n");
      return;
    }

    mote_type = get_enhancement_mote_type(ch, GET_CRAFT(ch).crafting_item_type,
                                          GET_CRAFT(ch).crafting_specific);
    have = GET_CRAFT_MOTES(ch, mote_type);
    required = craft_motes_required(0, 0, 0, enhancement);
    method = 1;
  }
  else if (is_abbrev(arg2, "quality"))
  {
    if (GET_CRAFT(ch).crafting_item_type != CRAFT_TYPE_INSTRUMENT)
    {
      send_to_char(ch, "You can only set motes for the quality of an instrument.\r\n");
      return;
    }

    mote_type = get_crafting_instrument_motes(ch, 1, FALSE);
    have = GET_CRAFT_MOTES(ch, mote_type);
    required = get_crafting_instrument_motes(ch, 1, TRUE);
    method = 3;
  }
  else if (is_abbrev(arg2, "effectiveness"))
  {
    if (GET_CRAFT(ch).crafting_item_type != CRAFT_TYPE_INSTRUMENT)
    {
      send_to_char(ch, "You can only set motes for the effectiveness of an instrument.\r\n");
      return;
    }

    mote_type = get_crafting_instrument_motes(ch, 2, FALSE);
    have = GET_CRAFT_MOTES(ch, mote_type);
    required = get_crafting_instrument_motes(ch, 2, TRUE);
    method = 4;
  }
  else if (is_abbrev(arg2, "breakability"))
  {
    if (GET_CRAFT(ch).crafting_item_type != CRAFT_TYPE_INSTRUMENT)
    {
      send_to_char(ch, "You can only set motes for the breakability of an instrument.\r\n");
      return;
    }

    mote_type = get_crafting_instrument_motes(ch, 3, FALSE);
    have = GET_CRAFT_MOTES(ch, mote_type);
    required = get_crafting_instrument_motes(ch, 3, TRUE);
    method = 5;
  }
  else
  {
    slot = parse_int(arg2);

    if (slot < 1 || slot > MAX_OBJ_AFFECT)
    {
      send_to_char(ch, "Please select a bonus slot between 1 and 6.\r\n");
      return;
    }

    // bonus array is 0-5, but for user simplicity we have them enter in 1-6
    slot--;

    if (!is_valid_apply(GET_CRAFT(ch).affected[slot].location) ||
        GET_CRAFT(ch).affected[slot].modifier == 0)
    {
      send_to_char(ch, "There is no bonus set in that slot. Type craft show or help craft-bonuses "
                       "for more info.\r\n");
      return;
    }

    location = GET_CRAFT(ch).affected[slot].location;
    modifier = GET_CRAFT(ch).affected[slot].modifier;
    bonus_type = GET_CRAFT(ch).affected[slot].bonus_type;
    specific = GET_CRAFT(ch).affected[slot].specific;

    mote_type = crafting_mote_by_bonus_location(location, specific, bonus_type);

    have = GET_CRAFT_MOTES(ch, mote_type);
    required = craft_motes_required(location, modifier, bonus_type, 0);

    method = 2;
  }

  if (is_abbrev(arg1, "add"))
  {
    if (GET_CRAFT(ch).enhancement_motes_required > 0 && method == 1)
    {
      send_to_char(ch, "You have already assigned motes for the enhancement bonus.\r\n");
      return;
    }
    else if (GET_CRAFT(ch).instrument_motes[1] > 0 && method == 3)
    {
      send_to_char(ch, "You have already assigned motes for the instrument quality.\r\n");
      return;
    }
    else if (GET_CRAFT(ch).instrument_motes[2] > 0 && method == 4)
    {
      send_to_char(ch, "You have already assigned motes for the instrument effectiveness.\r\n");
      return;
    }
    else if (GET_CRAFT(ch).instrument_motes[3] > 0 && method == 5)
    {
      send_to_char(ch, "You have already assigned motes for the instrument breakability.\r\n");
      return;
    }
    else if (GET_CRAFT(ch).motes_required[slot] > 0 && method == 2)
    {
      send_to_char(ch, "You have already assigned motes for bonus slot %d.\r\n", slot + 1);
      return;
    }
    if (have < required)
    {
      send_to_char(ch, "You require %d %ss, but only have %d.\r\n", required,
                   crafting_motes[mote_type], have);
      return;
    }
    if (method == 2)
      GET_CRAFT(ch).motes_required[slot] = required;
    else if (method == 3)
      GET_CRAFT(ch).instrument_motes[1] = required;
    else if (method == 4)
      GET_CRAFT(ch).instrument_motes[2] = required;
    else if (method == 5)
      GET_CRAFT(ch).instrument_motes[3] = required;
    else
      GET_CRAFT(ch).enhancement_motes_required = required;
    GET_CRAFT_MOTES(ch, mote_type) -= required;
    send_to_char(ch,
                 "You assign %d %ss to your project. Type craft show to review your projects.\r\n",
                 required, crafting_motes[mote_type]);
  }
  else if (is_abbrev(arg1, "remove"))
  {
    if (method == 2)
    {
      allocated = GET_CRAFT(ch).motes_required[slot];
      if (allocated <= 0)
      {
        send_to_char(ch, "There are no motes assigned to that bonus slot yet.\r\n");
        return;
      }
      if (!craft_mote_add(ch, mote_type, allocated))
      {
        send_to_char(ch, CRAFT_MOTE_REFUND_REFUSED);
        return;
      }
      GET_CRAFT(ch).motes_required[slot] = 0;
    }
    else if (method == 3)
    {
      allocated = GET_CRAFT(ch).instrument_motes[1];
      if (allocated <= 0)
      {
        send_to_char(ch, "There are no motes assigned for your instrument quality yet.\r\n");
        return;
      }
      if (!craft_mote_add(ch, mote_type, allocated))
      {
        send_to_char(ch, CRAFT_MOTE_REFUND_REFUSED);
        return;
      }
      GET_CRAFT(ch).instrument_motes[1] = 0;
    }
    else if (method == 4)
    {
      allocated = GET_CRAFT(ch).instrument_motes[2];
      if (allocated <= 0)
      {
        send_to_char(ch, "There are no motes assigned for your instrument effectiveness yet.\r\n");
        return;
      }
      if (!craft_mote_add(ch, mote_type, allocated))
      {
        send_to_char(ch, CRAFT_MOTE_REFUND_REFUSED);
        return;
      }
      GET_CRAFT(ch).instrument_motes[2] = 0;
    }
    else if (method == 5)
    {
      allocated = GET_CRAFT(ch).instrument_motes[3];
      if (allocated <= 0)
      {
        send_to_char(ch, "There are no motes assigned for your instrument breakability yet.\r\n");
        return;
      }
      if (!craft_mote_add(ch, mote_type, allocated))
      {
        send_to_char(ch, CRAFT_MOTE_REFUND_REFUSED);
        return;
      }
      GET_CRAFT(ch).instrument_motes[3] = 0;
    }
    else
    {
      allocated = GET_CRAFT(ch).enhancement_motes_required;
      if (allocated <= 0)
      {
        send_to_char(ch, "There are no motes assigned for your item enhancement yet.\r\n");
        return;
      }
      if (!craft_mote_add(ch, mote_type, allocated))
      {
        send_to_char(ch, CRAFT_MOTE_REFUND_REFUSED);
        return;
      }
      GET_CRAFT(ch).enhancement_motes_required = 0;
    }
    send_to_char(
        ch, "You recover %d %ss from your project. Type craft show to review your projects.\r\n",
        allocated, crafting_motes[mote_type]);
  }
  else
  {
    send_to_char(ch, "%s", CRAFT_MOTE_NOARG);
  }
}

int get_crafting_instrument_dc_modifier(struct char_data *ch)
{
  int dc_mod = 0;
  int quality = GET_CRAFT(ch).instrument_quality;
  int effectiveness = GET_CRAFT(ch).instrument_effectiveness;
  int breakability = GET_CRAFT(ch).instrument_breakability;

  dc_mod += quality / 3;
  dc_mod += effectiveness;
  if (breakability == 0)
    dc_mod += 10;
  else
    dc_mod += (INSTRUMENT_BREAKABILITY_DEFAULT - breakability) / 5;

  return dc_mod;
}

/* type is the instrument value index: difficulty reduction, effectiveness, or breakability.
 * Crafting retains "quality" as the player-facing name for difficulty reduction. */
int get_crafting_instrument_motes(struct char_data *ch, int type, bool get_amount)
{
  switch (type)
  {
  case INSTRUMENT_VALUE_DIFFICULTY_REDUCTION:
    if (!get_amount)
    {
      return CRAFTING_MOTE_AIR;
    }
    else
    {
      return GET_CRAFT(ch).instrument_quality / 3; /* 1-30 quality, so 0-10 motes. */
    }
    break;
  case INSTRUMENT_VALUE_EFFECTIVENESS:
    if (!get_amount)
    {
      return CRAFTING_MOTE_WATER;
    }
    else
    {
      return GET_CRAFT(ch).instrument_effectiveness; /* 1-10 effectiveness, so 1-10 motes. */
    }
    break;
  case INSTRUMENT_VALUE_BREAKABILITY:
    if (!get_amount)
    {
      return CRAFTING_MOTE_EARTH;
    }
    else
    {
      if (GET_CRAFT(ch).instrument_breakability == 0)
        return 15; // 0 breakability means unbreakable, so 15 motes
      else
        return (INSTRUMENT_BREAKABILITY_DEFAULT - GET_CRAFT(ch).instrument_breakability) /
               5; // 0-30 breakability, so 0-6 motes
    }
    break;
  default:
    break;
  }
  return 0;
}

void set_crafting_instrument(struct char_data *ch, char *arg2)
{
  int value = 0;
  char arg3[200], arg4[200];

  if (GET_CRAFT(ch).craft_variant == -1)
  {
    send_to_char(ch, "You must set the crafting variant first.\r\n");
    return;
  }

  two_arguments(arg2, arg3, sizeof(arg3), arg4, sizeof(arg4));

  if (!*arg3 || !*arg4)
  {
    send_to_char(ch,
                 "Please enter one of the following:\r\n"
                 "-- craft instrument quality [1-30]\r\n"
                 "-- craft instrument effectiveness [1-10]\r\n"
                 "-- craft instrument breakability [0-%d]\r\n",
                 INSTRUMENT_BREAKABILITY_DEFAULT);
    return;
  }

  // intrument type val0 - this will be set upon craft instrument complete

  if (is_abbrev(arg3, "quality"))
  {
    value = parse_int(arg4);
    if (value < 1 || value > 30)
    {
      send_to_char(ch, "The quality must be between 1 and 30.\r\n"
                       "This will reduce the DC of the instrument performance by that amount.\r\n");
      return;
    }
    GET_CRAFT(ch).instrument_quality = value;
    send_to_char(ch, "You set the instrument quality to %d.\r\n", value);
  }
  else if (is_abbrev(arg3, "effectiveness"))
  {
    value = parse_int(arg4);
    if (value < 1 || value > 10)
    {
      send_to_char(
          ch, "The effectiveness must be between 1 and 10.\r\n"
              "This will increase the effect of the instrument performance by that amount.\r\n");
      return;
    }
    GET_CRAFT(ch).instrument_effectiveness = value;
    send_to_char(ch, "You set the instrument effectiveness to %d.\r\n", value);
    return;
  }
  else if (is_abbrev(arg3, "breakability"))
  {
    value = parse_int(arg4);
    if (value < 0 || value > INSTRUMENT_BREAKABILITY_DEFAULT)
    {
      send_to_char(
          ch,
          "The breakability must be between 0 and %d.\r\n"
          "This is the chance that the instrument breaks on each performance verse: the value "
          "in %d.\r\n"
          "For example, 0 is unbreakable, 1 is 1 in %d, and 30 is 30 in %d.\r\n",
          INSTRUMENT_BREAKABILITY_DEFAULT, INSTRUMENT_BREAKABILITY_SCALE,
          INSTRUMENT_BREAKABILITY_SCALE, INSTRUMENT_BREAKABILITY_SCALE);
      return;
    }
    GET_CRAFT(ch).instrument_breakability = value;
    send_to_char(ch, "You set the instrument breakability to %d.\r\n", value);
    return;
  }
  else
  {
    send_to_char(ch,
                 "You need to specify one of the following:\r\n"
                 "-- craft instrument quality [1-30]\r\n"
                 "-- craft instrument effectiveness [1-10]\r\n"
                 "-- craft instrument breakability [0-%d]\r\n",
                 INSTRUMENT_BREAKABILITY_DEFAULT);
    return;
  }
}

int get_craft_level_adjust_dc_change(int adjust)
{
  return -(adjust * 5);
}

void set_craft_level_adjust(struct char_data *ch, char *arg2)
{
  long parsed;
  int adjust = 0;
  char *end = NULL;

  if (!*arg2)
  {
    send_to_char(ch,
                 "You need to specify the level adjustment for the crafting item, from %d to +%d. "
                 "Each -1 to the final object level adds +5 to the craft dc, and vice versa for "
                 "increasing object level.\r\n",
                 -CRAFT_LEVEL_ADJUST_MAX, CRAFT_LEVEL_ADJUST_MAX);
    return;
  }

  parsed = strtol(arg2, &end, 10);
  if (end == arg2 || *end != '\0' || parsed < -CRAFT_LEVEL_ADJUST_MAX ||
      parsed > CRAFT_LEVEL_ADJUST_MAX)
  {
    send_to_char(ch, "The level adjustment must be a whole number from %d to +%d.\r\n",
                 -CRAFT_LEVEL_ADJUST_MAX, CRAFT_LEVEL_ADJUST_MAX);
    return;
  }
  adjust = (int)parsed;

  send_to_char(ch, "You've set the crafting level adjustment to %d.\r\n", adjust);
  send_to_char(
      ch, "This will adjust the final object level by %s%d and the dc will change by %s%d.\r\n",
      adjust > 0 ? "+" : "", adjust, get_craft_level_adjust_dc_change(adjust) > 0 ? "+" : "",
      get_craft_level_adjust_dc_change(adjust));
  GET_CRAFT(ch).level_adjust = adjust;
}

static void set_crafting_bonuses(struct char_data *ch, const char *argument)
{
  char arg1[100], // bonus slot (0-5)
      arg2[100],  // bonus location
      arg3[100],  // bonus type (enhancement or universal)
      arg4[100],  // bonus modifier
      arg5[100],  // bonus specific
      temp[100], spectext[100];
  int i = 0, j = 0, slot = 0, location = 0, modifier = 0, max_modifier = 0, bonus_type = 0,
      specific = 0, cr_type = 0, cr_spec_type = 0, cr_variant = 0, cr_recipe = -1, wear_loc = 0;

  if (!ch)
    return;

  cr_type = GET_CRAFT(ch).crafting_item_type;
  cr_spec_type = GET_CRAFT(ch).crafting_specific;
  cr_variant = GET_CRAFT(ch).craft_variant;
  cr_recipe = GET_CRAFT(ch).crafting_recipe;

  /* Variants count from 0; -1 means none is chosen yet. */
  if (!cr_type || !cr_spec_type || cr_variant < 0 || cr_recipe <= CRAFT_RECIPE_NONE)
  {
    send_to_char(ch, "You must set the following before you can apply bonuses.\r\n"
                     "-- craft type [weapon, armor, shield, instrument, misc]\r\n"
                     "-- craft specific [weapon type, armor type, instrument type, misc type]\r\n"
                     "-- craft variant [variant name]\r\n");
    return;
  }

  if (!*argument)
  {
    send_to_char(ch, "%s", NEWCRAFT_CREATE_BONUSES_NOARG);
    return;
  }

  five_arguments(argument, arg1, sizeof(arg1), arg2, sizeof(arg2), arg3, sizeof(arg3), arg4,
                 sizeof(arg4), arg5, sizeof(arg5));

  if (!*arg1)
  {
    send_to_char(ch, "%s", NEWCRAFT_CREATE_BONUSES_NOARG);
    return;
  }

  // determine bonus slot
  slot = parse_int(arg1);

  if (slot < 1 || slot > 6)
  {
    send_to_char(ch, "The slot must be between 1 and 6.\r\n");
    return;
  }

  slot--; // array is 0-5

  if (*arg2 && is_abbrev(arg2, "reset"))
  {
    location = GET_CRAFT(ch).affected[slot].location;
    bonus_type = GET_CRAFT(ch).affected[slot].bonus_type;
    specific = GET_CRAFT(ch).affected[slot].specific;
    int mote_type = crafting_mote_by_bonus_location(location, specific, bonus_type);
    int num_motes = GET_CRAFT(ch).motes_required[slot];
    send_to_char(ch, "You've reset the bonus in slot %d.\r\n", slot + 1);
    if (num_motes > 0 && mote_type != CRAFTING_MOTE_NONE)
    {
      if (!craft_mote_add(ch, mote_type, num_motes))
      {
        send_to_char(ch, CRAFT_MOTE_REFUND_REFUSED);
        return;
      }
      send_to_char(ch, "You've recovered %d %s.\r\n", num_motes, crafting_motes[mote_type]);
    }
    GET_CRAFT(ch).affected[slot].location = 0;
    GET_CRAFT(ch).affected[slot].bonus_type = 0;
    GET_CRAFT(ch).affected[slot].modifier = 0;
    GET_CRAFT(ch).affected[slot].specific = 0;
    GET_CRAFT(ch).motes_required[slot] = 0;
    return;
  }

  if (!*arg1 || !*arg2 || !*arg3 || !*arg4)
  {
    send_to_char(ch, "%s", NEWCRAFT_CREATE_BONUSES_NOARG);
    return;
  }

  // determine bonus location

  if (GET_CRAFT(ch).affected[slot].location != APPLY_NONE)
  {
    send_to_char(ch,
                 "You have already set the apply type for this bonus slot. You'll have to do "
                 "'craft bonus %d reset' to change it.\r\n",
                 slot + 1);
    return;
  }

  for (i = 1; i < NUM_APPLIES; i++)
  {
    if (!is_valid_apply(i))
      continue;
    snprintf(temp, sizeof(temp), "%s", apply_types[i]);
    for (j = 0; (size_t)j < strlen(temp); j++)
    {
      temp[j] = (char)tolower(temp[j]);
    }
    if (is_abbrev(arg2, temp))
      break;
  }

  if (i >= NUM_APPLIES)
  {
    send_to_char(ch, "You need to specify a valid bonus location. Type 'applies' for a list.\r\n");
    return;
  }

  location = i;

  wear_loc = get_craft_wear_loc(ch);

  if (!is_bonus_valid_for_where_slot(location, wear_loc))
  {
    send_to_char(ch, "You cannot set a bonus of type %s on a %s.\r\n", apply_types[location],
                 wear_bits[wear_loc]);
    send_to_char(ch, "You can see valid bonus types for wear slots by typing: wearapplies.\r\n");
    return;
  }

  if (GET_CRAFT(ch).affected[slot].bonus_type != BONUS_TYPE_UNDEFINED)
  {
    send_to_char(ch,
                 "You have already set the bonus type for this bonus slot. You'll have to do "
                 "'craft bonus %d reset' to change it.\r\n",
                 slot + 1);
    return;
  }

  // determine bonus type
  for (i = 0; i < NUM_BONUS_TYPES; i++)
  {
    snprintf(temp, sizeof(temp), "%s", bonus_types[i]);
    for (j = 0; (size_t)j < strlen(temp); j++)
    {
      temp[j] = (char)tolower(temp[j]);
    }
    if (is_abbrev(arg3, temp))
      break;
  }

  if (i >= NUM_BONUS_TYPES)
  {
    send_to_char(ch, "You need to specify a valid bonus type. Valid bonus types are:\r\n"
                     "Armor Class: Enhancement, Deflection, Natural, Universal\r\n"
                     "Other Bonuses: Enhancement, Universal\r\n"
                     "Universal bonuses are divided by 3, since it stacks.\r\n");
    return;
  }

  bonus_type = i;

  switch (location)
  {
  case APPLY_AC_NEW:
    switch (bonus_type)
    {
    case BONUS_TYPE_ENHANCEMENT:
    case BONUS_TYPE_DEFLECTION:
    case BONUS_TYPE_NATURALARMOR:
    case BONUS_TYPE_UNIVERSAL:
      break;
    default:
      send_to_char(ch, "Armor class bonus types are restricted to: enhancement, natural, "
                       "deflection and universal.\r\n");
      return;
    }
    break;
  default:
    switch (bonus_type)
    {
    case BONUS_TYPE_ENHANCEMENT:
    case BONUS_TYPE_UNIVERSAL:
      break;
    default:
      send_to_char(ch, "Bonus types are restricted to: enhancement and universal.\r\n");
      return;
    }
    break;
  }

  if (GET_CRAFT(ch).affected[slot].modifier != 0)
  {
    send_to_char(ch,
                 "You have already set the stat modifier for this bonus slot. You'll have to do "
                 "'craft bonus %d reset' to change it.\r\n",
                 slot + 1);
    return;
  }

  // determine bonus modifier
  modifier = parse_int(arg4);

  if (modifier < 1)
  {
    send_to_char(ch, "Bonus modifier must be greater than zero.\r\n");
    return;
  }

  max_modifier = get_gear_bonus_amount_by_level(location, 30);

  if (bonus_type == BONUS_TYPE_ENHANCEMENT)
    max_modifier *= 2;

  if (modifier > max_modifier)
  {
    send_to_char(ch, "The max bonus modifier for %s of type (%s) is %d.\r\n", apply_types[location],
                 bonus_types[bonus_type], max_modifier);
    return;
  }

  if (does_craft_apply_type_have_specific_value(location) &&
      GET_CRAFT(ch).affected[slot].specific != 0)
  {
    send_to_char(ch,
                 "You have already set the specific modifier for this bonus slot. You'll have to "
                 "do 'craft bonus %d reset' to change it.\r\n",
                 slot + 1);
    return;
  }

  // determine specifier for certain bonus locations
  snprintf(spectext, sizeof(spectext), "N/A");

  if (*arg5)
  {
    switch (location)
    {
    case APPLY_SKILL:
      for (i = START_GENERAL_ABILITIES; i <= NUM_ABILITIES; i++)
      {
        if (!is_valid_craft_ability(i))
          continue;
        snprintf(temp, sizeof(temp), "%s", ability_names[i]);
        for (j = 0; (size_t)j < strlen(temp); j++)
        {
          temp[j] = (char)tolower(temp[j]);
        }
        if (is_abbrev(arg5, temp))
          break;
      }
      if (i > NUM_ABILITIES)
      {
        send_to_char(
            ch, "That is not a valid skill. For a list of skills type: skills and craftskills\r\n");
        return;
      }
      specific = i;
      snprintf(spectext, sizeof(spectext), "%s", ability_names[specific]);
      break;
    case APPLY_FEAT:
      for (i = 1; i < FEAT_LAST_FEAT; i++)
      {
        if (!is_valid_craft_feat(i))
          continue;
        snprintf(temp, sizeof(temp), "%s", feat_list[i].name);
        for (j = 0; (size_t)j < strlen(temp); j++)
        {
          temp[j] = (char)tolower(temp[j]);
        }
        if (is_abbrev(arg5, temp))
          break;
      }
      if (i >= FEAT_LAST_FEAT)
      {
        send_to_char(
            ch,
            "That is not a valid feat. For a list of feats type: feats all\r\n"
            "Note that not all feats are allowed on gear. A general rule is:\r\n"
            "-- not epic, not a class or race feat, doesn't require a specific subtype\r\n"
            "-- such as weapon focus or skill focus, is of type general, combat, spellcasting,\r\n"
            "psionic, metamagic and teamwork.\r\n");
        return;
      }
      specific = i;
      snprintf(spectext, sizeof(spectext), "%s", feat_list[specific].name);
      break;
    case APPLY_SPELL_CIRCLE_1:
    case APPLY_SPELL_CIRCLE_2:
    case APPLY_SPELL_CIRCLE_3:
    case APPLY_SPELL_CIRCLE_4:
    case APPLY_SPELL_CIRCLE_5:
    case APPLY_SPELL_CIRCLE_6:
    case APPLY_SPELL_CIRCLE_7:
    case APPLY_SPELL_CIRCLE_8:
    case APPLY_SPELL_CIRCLE_9:
      for (i = CLASS_WIZARD; i < NUM_CLASSES; i++)
      {
        if (!is_valid_craft_class(i, location))
          continue;
        snprintf(temp, sizeof(temp), "%s", class_list[i].name);
        for (j = 0; (size_t)j < strlen(temp); j++)
        {
          temp[j] = (char)tolower(temp[j]);
        }
        if (is_abbrev(arg5, temp))
          break;
      }
      if (i >= NUM_CLASSES)
      {
        send_to_char(ch, "That is either not a valid spellcasting class, or the spell slot is too "
                         "high for that class.\r\n");
        return;
      }
      specific = i;
      snprintf(spectext, sizeof(spectext), "%s", class_list[specific].name);
      break;
    default:
      break;
    }
  }
  else
  {
    specific = 0;
  }

  // ok we have our info, let's start assigning it
  send_to_char(ch,
               "You have set your crafting object's affect in slot %d to the following:\r\n"
               "-- Bonus Location: %s\r\n"
               "-- Bonus Type    : %s\r\n"
               "-- Bonus Modifier: +%d\r\n"
               "-- Bonus Specific: %s\r\n",
               slot, apply_types[location], bonus_types[bonus_type], modifier, spectext);

  GET_CRAFT(ch).affected[slot].location = location;
  GET_CRAFT(ch).affected[slot].bonus_type = bonus_type;
  GET_CRAFT(ch).affected[slot].modifier = modifier;
  GET_CRAFT(ch).affected[slot].specific = specific;
}

int craft_motes_required(int location, int modifier, int bonus_type, int enhancement)
{
  int level;

  if (enhancement)
    level = get_level_adjustment_by_enhancement_bonus(enhancement);
  else
    level = get_level_adjustment_by_apply_and_modifier(location, modifier, bonus_type);

  if (level >= 30)
    return CRAFT_MOTES_REQ_30;
  else if (level >= 25)
    return CRAFT_MOTES_REQ_25;
  if (level >= 20)
    return CRAFT_MOTES_REQ_20;
  if (level >= 15)
    return CRAFT_MOTES_REQ_15;
  if (level >= 10)
    return CRAFT_MOTES_REQ_10;
  if (level >= 5)
    return CRAFT_MOTES_REQ_5;
  else
    return CRAFT_MOTES_REQ_1;
}

int crafting_mote_by_bonus_location(int location, int specific, int bonus_type)
{
  switch (location)
  {
  case APPLY_STR:
  case APPLY_HIT:
  case APPLY_RES_FIRE:
  case APPLY_RES_SLICE:
  case APPLY_HP_REGEN:
  case APPLY_SPELL_PENETRATION:
    return CRAFTING_MOTE_FIRE;
  case APPLY_DEX:
  case APPLY_SAVING_REFL:
  case APPLY_RES_ELECTRIC:
  case APPLY_RES_SOUND:
  case APPLY_INITIATIVE:
  case APPLY_SPELL_DURATION:
    return CRAFTING_MOTE_LIGHTNING;
  case APPLY_INT:
  case APPLY_PSP:
  case APPLY_RES_COLD:
  case APPLY_POWER_RES:
  case APPLY_PSP_REGEN:
  case APPLY_SPELL_CIRCLE_1:
  case APPLY_SPELL_CIRCLE_2:
  case APPLY_SPELL_CIRCLE_3:
  case APPLY_SPELL_CIRCLE_4:
  case APPLY_SPELL_CIRCLE_5:
  case APPLY_SPELL_CIRCLE_6:
  case APPLY_SPELL_CIRCLE_7:
  case APPLY_SPELL_CIRCLE_8:
  case APPLY_SPELL_CIRCLE_9:
    return CRAFTING_MOTE_ICE;
  case APPLY_WIS:
  case APPLY_SAVING_WILL:
  case APPLY_RES_PUNCTURE:
  case APPLY_RES_POISON:
  case APPLY_RES_WATER:
  case APPLY_ENCUMBRANCE:
    return CRAFTING_MOTE_WATER;
  case APPLY_CON:
  case APPLY_MOVE:
  case APPLY_SAVING_FORT:
  case APPLY_RES_EARTH:
  case APPLY_RES_ACID:
  case APPLY_MV_REGEN:
    return CRAFTING_MOTE_EARTH;
  case APPLY_CHA:
  case APPLY_RES_AIR:
  case APPLY_RES_FORCE:
  case APPLY_RES_ILLUSION:
  case APPLY_RES_ENERGY:
  case APPLY_FAST_HEALING:
    return CRAFTING_MOTE_AIR;
  case APPLY_HITROLL:
  case APPLY_SPELL_RES:
  case APPLY_RES_HOLY:
  case APPLY_RES_MENTAL:
  case APPLY_RES_LIGHT:
  case APPLY_SPELL_DC:
    return CRAFTING_MOTE_LIGHT;
  case APPLY_DAMROLL:
  case APPLY_RES_UNHOLY:
  case APPLY_RES_DISEASE:
  case APPLY_RES_NEGATIVE:
  case APPLY_SPELL_POTENCY:
    return CRAFTING_MOTE_DARK;

  case APPLY_AC_NEW:
    switch (bonus_type)
    {
    case BONUS_TYPE_DEFLECTION:
      return CRAFTING_MOTE_FIRE;
    case BONUS_TYPE_NATURALARMOR:
      return CRAFTING_MOTE_EARTH;
    case BONUS_TYPE_DODGE:
      return CRAFTING_MOTE_LIGHTNING;
    default:
      break;
    }
    break;

  case APPLY_SKILL:
    switch (specific)
    {
    case ABILITY_ACROBATICS:
    case ABILITY_STEALTH:
    case ABILITY_RIDE:
    case ABILITY_SLEIGHT_OF_HAND:
    case ABILITY_DISABLE_DEVICE:
      return CRAFTING_MOTE_LIGHTNING;
    case ABILITY_RELIGION:
    case ABILITY_MEDICINE:
    case ABILITY_SPELLCRAFT:
    case ABILITY_APPRAISE:
    case ABILITY_ARCANA:
    case ABILITY_HISTORY:
    case ABILITY_NATURE:
      return CRAFTING_MOTE_ICE;
    case ABILITY_PERCEPTION:
    case ABILITY_DISCIPLINE:
    case ABILITY_HANDLE_ANIMAL:
    case ABILITY_INSIGHT:
      return CRAFTING_MOTE_WATER;
    case ABILITY_ATHLETICS:
      return CRAFTING_MOTE_FIRE;
    case ABILITY_CONCENTRATION:
    case ABILITY_TOTAL_DEFENSE:
      return CRAFTING_MOTE_EARTH;
    case ABILITY_INTIMIDATE:
    case ABILITY_DECEPTION:
    case ABILITY_PERSUASION:
    case ABILITY_DISGUISE:
    case ABILITY_USE_MAGIC_DEVICE:
    case ABILITY_PERFORM:
      return CRAFTING_MOTE_AIR;
    default:
      break;
    }
    break;
  default:
    break;
  }
  return CRAFTING_MOTE_NONE;
};

/* The crafting ability the project's recipe variant uses, or 0 before a variant is chosen.
 * Supply orders derive their skill the same way. Checks read it here, not from the saved
 * skill_type, so a project saved before a recipe changed skills follows the recipe table. */
static int get_craft_project_skill(struct char_data *ch)
{
  int recipe = GET_CRAFT(ch).crafting_recipe, variant = GET_CRAFT(ch).craft_variant;

  if (recipe <= CRAFT_RECIPE_NONE || recipe >= NUM_CRAFTING_RECIPES || variant < 0 ||
      variant >= NUM_CRAFT_VARIANTS || crafting_recipes[recipe].variant_skill[variant] == 0)
    return 0;
  return recipe_skill_to_actual_crafting_skill(crafting_recipes[recipe].variant_skill[variant]);
}

/* Build the object the project would create. Setup also records its level, DC and skill; a
 * caller that does not hand the object out must extract it. */
static struct obj_data *setup_craft_project_object(struct char_data *ch)
{
  int spec_type = GET_CRAFT(ch).crafting_specific;

  switch (GET_CRAFT(ch).crafting_item_type)
  {
  case CRAFT_TYPE_WEAPON:
    return setup_craft_weapon(ch, spec_type);
  case CRAFT_TYPE_ARMOR:
    return setup_craft_armor(ch, spec_type);
  case CRAFT_TYPE_MISC:
    return setup_craft_misc(ch, craft_misc_spec_to_vnum(spec_type));
  case CRAFT_TYPE_INSTRUMENT:
    return setup_craft_instrument(ch, spec_type);
  default:
    break;
  }
  return NULL;
}

void show_current_craft(struct char_data *ch)
{
  char spec_item_type[100];
  char temp[MAX_EXTRA_DESC];
  char extra_desc[MAX_EXTRA_DESC + 5];
  char spectext[100];
  int i = 0;
  bool found = FALSE;
  int base_group = 0;
  int base_amount = 0;
  int project_material = 0;
  int project_amount = 0;
  int skill = 0, dc = 0;
  int difficulty_motes = 0, effectiveness_motes = 0, breakability_motes = 0;
  struct obj_data *preview = NULL;

  snprintf(extra_desc, sizeof(extra_desc), " ");

  if (GET_CRAFT(ch).ex_description != NULL)
  {
    snprintf(temp, sizeof(temp), "%s", GET_CRAFT(ch).ex_description);
    snprintf(extra_desc, sizeof(extra_desc), "\r\n%s", strfrmt(temp, 80, 1, FALSE, FALSE, FALSE));
  }

  snprintf(spec_item_type, sizeof(spec_item_type), " ");

  switch (GET_CRAFT(ch).crafting_item_type)
  {
  case CRAFT_TYPE_WEAPON:
    snprintf(spec_item_type, sizeof(spec_item_type), "%s",
             weapon_list[GET_CRAFT(ch).crafting_specific].name);
    break;
  case CRAFT_TYPE_ARMOR:
    snprintf(spec_item_type, sizeof(spec_item_type), "%s",
             armor_list[GET_CRAFT(ch).crafting_specific].name);
    break;
  case CRAFT_TYPE_INSTRUMENT:
    snprintf(spec_item_type, sizeof(spec_item_type), "%s",
             crafting_instrument_types[GET_CRAFT(ch).crafting_specific]);
    break;
  case CRAFT_TYPE_MISC:
    snprintf(spec_item_type, sizeof(spec_item_type), "%s",
             crafting_misc_types[GET_CRAFT(ch).crafting_specific]);
    break;
  default:
    break;
  }

  send_to_char(ch, "\tCCurrent Craft Project:\tn\r\n");
  send_to_char(ch, "\tc   GENERAL INFO\tn\r\n");
  send_to_char(ch, "-- craft type: %s\r\n", crafting_types[GET_CRAFT(ch).crafting_item_type]);
  send_to_char(ch, "-- item type : %s\r\n", spec_item_type);
  if (GET_CRAFT(ch).crafting_item_type && GET_CRAFT(ch).crafting_specific &&
      GET_CRAFT(ch).crafting_recipe)
    send_to_char(ch, "-- variant   : %s\r\n",
                 GET_CRAFT(ch).craft_variant == -1
                     ? "not-selected"
                     : crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                           .variant_descriptions[GET_CRAFT(ch).craft_variant]);
  send_to_char(ch, "\r\n");
  send_to_char(ch, "\tc   DESCRIPTIONS: \tn\r\n");
  // send_to_char(ch, "-- keywords  : %s\r\n", GET_CRAFT(ch).keywords != NULL ? (strlen(GET_CRAFT(ch).keywords) < 5 ? " " : GET_CRAFT(ch).keywords) : " ");
  send_to_char(ch, "-- keywords  : %s\r\n",
               (!GET_CRAFT(ch).keywords || is_abbrev(GET_CRAFT(ch).keywords, "(null)"))
                   ? "not set"
                   : GET_CRAFT(ch).keywords);
  send_to_char(
      ch, "-- short desc: %s\r\n",
      (!GET_CRAFT(ch).short_description || is_abbrev(GET_CRAFT(ch).short_description, "(null)"))
          ? "not set"
          : GET_CRAFT(ch).short_description);
  send_to_char(
      ch, "-- room desc : %s\r\n",
      (!GET_CRAFT(ch).room_description || is_abbrev(GET_CRAFT(ch).room_description, "(null)"))
          ? "not set"
          : GET_CRAFT(ch).room_description);
  send_to_char(ch, "-- extra desc: %s\r\n",
               (strstr(extra_desc, "(null)")) ? "not set" : extra_desc);
  send_to_char(ch, "\r\n");
  send_to_char(ch, "\tc   MATERIALS: \tn\r\n");
  if (GET_CRAFT(ch).crafting_item_type && GET_CRAFT(ch).crafting_specific &&
      GET_CRAFT(ch).craft_variant != -1 && GET_CRAFT(ch).crafting_recipe)
  {
    base_group = crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                     .materials[0][GET_CRAFT(ch).craft_variant][0];
    base_amount = crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                      .materials[0][GET_CRAFT(ch).craft_variant][1];
    project_amount = GET_CRAFT(ch).materials[base_group][1];
    if (base_group != CRAFT_GROUP_NONE)
    {
      send_to_char(ch, "-- %d %-12s: %d %s allocated (%s%d level adjustment)\r\n", base_amount,
                   crafting_material_groups[base_group], project_amount,
                   project_material ? crafting_materials[project_material] : "units",
                   -craft_material_level_adjustment(project_material) > 0 ? "+" : "",
                   -craft_material_level_adjustment(project_material));
    }
    base_group = crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                     .materials[1][GET_CRAFT(ch).craft_variant][0];
    base_amount = crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                      .materials[1][GET_CRAFT(ch).craft_variant][1];
    project_amount = GET_CRAFT(ch).materials[base_group][1];
    if (base_group != CRAFT_GROUP_NONE)
    {
      send_to_char(ch, "-- %d %-12s: %d %s allocated (%s%d level adjustment)\r\n", base_amount,
                   crafting_material_groups[base_group], project_amount,
                   project_material ? crafting_materials[project_material] : "units",
                   - -craft_material_level_adjustment(project_material) > 0 ? "+" : "",
                   -craft_material_level_adjustment(project_material));
    }
    base_group = crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                     .materials[2][GET_CRAFT(ch).craft_variant][0];
    base_amount = crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                      .materials[2][GET_CRAFT(ch).craft_variant][1];
    project_amount = GET_CRAFT(ch).materials[base_group][1];
    if (base_group != CRAFT_GROUP_NONE)
    {
      send_to_char(ch, "-- %d %-12s: %d %s allocated (%s%d level adjustment)\r\n", base_amount,
                   crafting_material_groups[base_group], project_amount,
                   project_material ? crafting_materials[project_material] : "units",
                   -craft_material_level_adjustment(project_material) > 0 ? "+" : "",
                   -craft_material_level_adjustment(project_material));
    }
    send_to_char(
        ch, "-- Final level adjustment for material quality: %s%d. (average of all materials)\r\n",
        get_craft_material_final_level_adjustment(ch) > 0 ? "+" : "",
        get_craft_material_final_level_adjustment(ch));
  }
  else
  {
    send_to_char(ch,
                 "-- You must set craft type, item type and variant type to view materials.\r\n");
  }

  if (GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_INSTRUMENT)
  {
    difficulty_motes =
        get_crafting_instrument_motes(ch, INSTRUMENT_VALUE_DIFFICULTY_REDUCTION, TRUE);
    effectiveness_motes = get_crafting_instrument_motes(ch, INSTRUMENT_VALUE_EFFECTIVENESS, TRUE);
    breakability_motes = get_crafting_instrument_motes(ch, INSTRUMENT_VALUE_BREAKABILITY, TRUE);
    send_to_char(ch, "\r\n");
    send_to_char(ch, "\tc   INSTRUMENT INFO:\tn\r\n");
    send_to_char(ch, "-- difficulty reduction: %d (motes: %2d/%2d %s%s)\r\n",
                 GET_CRAFT(ch).instrument_quality,
                 GET_CRAFT(ch).instrument_motes[INSTRUMENT_VALUE_DIFFICULTY_REDUCTION],
                 difficulty_motes,
                 crafting_motes[get_crafting_instrument_motes(
                     ch, INSTRUMENT_VALUE_DIFFICULTY_REDUCTION, FALSE)],
                 difficulty_motes == 1 ? "" : "s");
    send_to_char(
        ch, "-- effectiveness bonus : %d (motes: %2d/%2d %s%s)\r\n",
        GET_CRAFT(ch).instrument_effectiveness,
        GET_CRAFT(ch).instrument_motes[INSTRUMENT_VALUE_EFFECTIVENESS], effectiveness_motes,
        crafting_motes[get_crafting_instrument_motes(ch, INSTRUMENT_VALUE_EFFECTIVENESS, FALSE)],
        effectiveness_motes == 1 ? "" : "s");
    send_to_char(
        ch, "-- breakability        : %d (motes: %2d/%2d %s%s)\r\n",
        GET_CRAFT(ch).instrument_breakability,
        GET_CRAFT(ch).instrument_motes[INSTRUMENT_VALUE_BREAKABILITY], breakability_motes,
        crafting_motes[get_crafting_instrument_motes(ch, INSTRUMENT_VALUE_BREAKABILITY, FALSE)],
        breakability_motes == 1 ? "" : "s");
  }

  if (GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_WEAPON ||
      GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_ARMOR)
  {
    send_to_char(ch, "\r\n");
    send_to_char(ch, "\tc   ENHANCEMENT BONUS:\tn %s%d", GET_CRAFT(ch).enhancement > 0 ? "+" : "",
                 GET_CRAFT(ch).enhancement);
    if (GET_CRAFT(ch).enhancement > 0)
      send_to_char(ch, " %d/%d %ss required", GET_CRAFT(ch).enhancement_motes_required,
                   craft_motes_required(0, 0, 0, GET_CRAFT(ch).enhancement),
                   crafting_motes[get_enhancement_mote_type(ch, GET_CRAFT(ch).crafting_item_type,
                                                            GET_CRAFT(ch).crafting_specific)]);
    send_to_char(ch, "\r\n");
    send_to_char(ch, "\r\n");
  }
  send_to_char(ch, "\r\n");
  send_to_char(ch, "\tc   BONUSES:\tn\r\n");

  for (i = 0; i < 6; i++)
  {
    if (GET_CRAFT(ch).affected[i].location != APPLY_NONE)
    {
      found = TRUE;
      snprintf(spectext, sizeof(spectext), " ");
      switch (GET_CRAFT(ch).affected[i].location)
      {
      case APPLY_FEAT:
        snprintf(spectext, sizeof(spectext), " [%s]",
                 feat_list[GET_CRAFT(ch).affected[i].specific].name);
        break;
      case APPLY_SKILL:
        snprintf(spectext, sizeof(spectext), " [%s]",
                 ability_names[GET_CRAFT(ch).affected[i].specific]);
        break;
      case APPLY_SPELL_CIRCLE_1:
      case APPLY_SPELL_CIRCLE_2:
      case APPLY_SPELL_CIRCLE_3:
      case APPLY_SPELL_CIRCLE_4:
      case APPLY_SPELL_CIRCLE_5:
      case APPLY_SPELL_CIRCLE_6:
      case APPLY_SPELL_CIRCLE_7:
      case APPLY_SPELL_CIRCLE_8:
      case APPLY_SPELL_CIRCLE_9:
        snprintf(spectext, sizeof(spectext), " [%s]",
                 class_list[GET_CRAFT(ch).affected[i].specific].name);
        break;
      default:
        break;
      }
      send_to_char(ch, "-- slot %d: +%d to %s%s (%s) %d/%d %ss required.\r\n", i + 1,
                   GET_CRAFT(ch).affected[i].modifier,
                   apply_types[GET_CRAFT(ch).affected[i].location], spectext,
                   bonus_types[GET_CRAFT(ch).affected[i].bonus_type],
                   GET_CRAFT(ch).motes_required[i],
                   craft_motes_required(GET_CRAFT(ch).affected[i].location,
                                        GET_CRAFT(ch).affected[i].modifier,
                                        GET_CRAFT(ch).affected[i].bonus_type, 0),
                   crafting_motes[crafting_mote_by_bonus_location(
                       GET_CRAFT(ch).affected[i].location, GET_CRAFT(ch).affected[i].specific,
                       GET_CRAFT(ch).affected[i].bonus_type)]);
    }
  }
  if (!found)
  {
    send_to_char(ch, "-- none\r\n");
  }

  /* Setup reads the variant's materials, so it needs a variant. */
  if (GET_CRAFT(ch).crafting_item_type && GET_CRAFT(ch).crafting_specific &&
      GET_CRAFT(ch).craft_variant >= 0)
  {
    /* Only the recorded level, DC and skill are wanted, not the object. */
    if ((preview = setup_craft_project_object(ch)) != NULL)
      extract_obj(preview);
    skill = GET_CRAFT(ch).skill_type;
    dc = GET_CRAFT(ch).dc + get_craft_level_adjust_dc_change(GET_CRAFT(ch).level_adjust);
    send_to_char(ch, "\r\n");
    send_to_char(ch, "Skill Required: %s [rank %d].\r\n", ability_names[skill],
                 get_craft_skill_value(ch, skill));
    if (GET_CRAFT(ch).level_adjust)
      send_to_char(ch, "Level Adjust  : %s%d (%s%d to dc).\r\n",
                   GET_CRAFT(ch).level_adjust > 0 ? "+" : "", GET_CRAFT(ch).level_adjust,
                   get_craft_level_adjust_dc_change(GET_CRAFT(ch).level_adjust) > 0 ? "+" : "",
                   get_craft_level_adjust_dc_change(GET_CRAFT(ch).level_adjust));
    send_to_char(ch, "Project DC    : %d.\r\n", dc);
    send_to_char(ch, "Object Level  : %d.\r\n", GET_CRAFT(ch).obj_level);
    send_to_char(ch, "\r\n");
  }

  send_to_char(ch, "\r\n");

  if (!is_craft_ready(ch, FALSE))
  {
    send_to_char(ch, "\tRThis craft is not yet ready to begin. Type 'craft check' to see what's "
                     "missing.\tn\r\n");
  }
  else
  {
    send_to_char(ch, "\tGThis craft is ready to begin, though you still may want to add more to "
                     "it. Type 'craft start' to begin crafting.\tn\r\n");
  }

  send_to_char(ch, "\r\n");
}

void reset_craft_materials(struct char_data *ch, bool verbose, bool reimburse)
{
  int i = 0;

  // reimburse materials
  for (i = 1; i < NUM_CRAFT_GROUPS; i++)
  {
    if (GET_CRAFT(ch).materials[i][0] == 0 || GET_CRAFT(ch).materials[i][1] == 0)
      continue;
    if (reimburse)
    {
      if (!craft_balance_add(ch, GET_CRAFT(ch).materials[i][0], GET_CRAFT(ch).materials[i][1]))
      {
        /* The destination cannot accept the refund: keep the allocation. */
        send_to_char(ch, CRAFT_MATERIAL_REFUND_REFUSED);
        continue;
      }
      if (verbose)
      {
        send_to_char(ch, "You have recovered %d unit%s of %s.\r\n", GET_CRAFT(ch).materials[i][1],
                     GET_CRAFT(ch).materials[i][1] > 0 ? "s" : "",
                     crafting_materials[GET_CRAFT(ch).materials[i][0]]);
      }
    }
    GET_CRAFT(ch).materials[i][0] = 0;
    GET_CRAFT(ch).materials[i][1] = 0;
  }
  /* Efficient-talent savings belong to the allocations just released. */
  memset(GET_CRAFT(ch).efficient_saved_materials, 0,
         sizeof(GET_CRAFT(ch).efficient_saved_materials));
}

#define CR_RESET_ALL 0
#define CR_RESET_MOTES 1
#define CR_RESET_MATERIALS 2
#define CR_RESET_ENHANCEMENT 3
#define CR_RESET_INSTRUMENT 4
#define CR_RESET_BONUSES 5
#define CR_RESET_DESCRIPTIONS 6
#define CR_RESET_REFINE 7
#define CR_RESET_RESIZE 8
/* The item project alone. Refining and resizing share the record but are separate work, so the
 * item project's completion or loss leaves them, as theirs leaves it. */
#define CR_RESET_ITEM 9

/* The project sections each reset mode releases. */
#define CR_RESETS_PROJECT(mode) ((mode) == CR_RESET_ALL || (mode) == CR_RESET_ITEM)
#define CR_RESETS_ENHANCEMENT_MOTES(mode)                                                          \
  (CR_RESETS_PROJECT(mode) || (mode) == CR_RESET_MOTES || (mode) == CR_RESET_ENHANCEMENT)
#define CR_RESETS_BONUSES(mode)                                                                    \
  (CR_RESETS_PROJECT(mode) || (mode) == CR_RESET_MOTES || (mode) == CR_RESET_BONUSES)
#define CR_RESETS_MATERIALS(mode)                                                                  \
  (CR_RESETS_PROJECT(mode) || (mode) == CR_RESET_MATERIALS || (mode) == CR_RESET_DESCRIPTIONS)
#define CR_RESETS_REFINE(mode)                                                                     \
  ((mode) == CR_RESET_ALL || (mode) == CR_RESET_MATERIALS || (mode) == CR_RESET_REFINE)
#define CR_RESETS_RESIZE(mode)                                                                     \
  ((mode) == CR_RESET_ALL || (mode) == CR_RESET_MATERIALS || (mode) == CR_RESET_RESIZE)
#define CR_RESETS_INSTRUMENT_MOTES(mode)                                                           \
  (CR_RESETS_PROJECT(mode) || (mode) == CR_RESET_INSTRUMENT || (mode) == CR_RESET_MOTES)

/* Adds one refund to the per-balance total; an id or quantity a credit would refuse fails. */
static bool craft_reset_owe(long long *due, int count, int id, int quantity)
{
  if (id <= 0 || id >= count || quantity <= 0)
    return false;
  due[id] += quantity;
  return true;
}

/* Whether a reimbursing reset in this mode can refund every allocation it releases. Refunds are
 * totalled per balance first, so two slots of one mote cannot overflow it between them. A reset
 * that cannot refund everything changes nothing, because a partial reset would clear the fields
 * that name a kept allocation (a bonus location, the item type, the refining result). */
static bool craft_reset_refunds_fit(struct char_data *ch, int mode)
{
  long long material_due[NUM_CRAFT_MATS] = {0}, mote_due[NUM_CRAFT_MOTES] = {0};
  int i, mote;

  if (CR_RESETS_ENHANCEMENT_MOTES(mode) && GET_CRAFT(ch).enhancement_motes_required > 0)
  {
    mote = get_enhancement_mote_type(ch, GET_CRAFT(ch).crafting_item_type,
                                     GET_CRAFT(ch).crafting_specific);
    if (mote != CRAFTING_MOTE_NONE &&
        !craft_reset_owe(mote_due, NUM_CRAFT_MOTES, mote, GET_CRAFT(ch).enhancement_motes_required))
      return false;
  }
  if (CR_RESETS_BONUSES(mode))
  {
    for (i = 0; i < MAX_OBJ_AFFECT; i++)
    {
      if (GET_CRAFT(ch).motes_required[i] == 0)
        continue;
      mote = crafting_mote_by_bonus_location(GET_CRAFT(ch).affected[i].location,
                                             GET_CRAFT(ch).affected[i].specific,
                                             GET_CRAFT(ch).affected[i].bonus_type);
      if (mote != CRAFTING_MOTE_NONE &&
          !craft_reset_owe(mote_due, NUM_CRAFT_MOTES, mote, GET_CRAFT(ch).motes_required[i]))
        return false;
    }
  }
  if (CR_RESETS_MATERIALS(mode))
  {
    for (i = 1; i < NUM_CRAFT_GROUPS; i++)
      if (GET_CRAFT(ch).materials[i][0] != 0 && GET_CRAFT(ch).materials[i][1] != 0 &&
          !craft_reset_owe(material_due, NUM_CRAFT_MATS, GET_CRAFT(ch).materials[i][0],
                           GET_CRAFT(ch).materials[i][1]))
        return false;
  }
  if (CR_RESETS_REFINE(mode))
  {
    for (i = 0; i < 3; i++)
      if (GET_CRAFT(ch).refining_materials[i][1] > 0 &&
          !craft_reset_owe(material_due, NUM_CRAFT_MATS, GET_CRAFT(ch).refining_materials[i][0],
                           GET_CRAFT(ch).refining_materials[i][1]))
        return false;
  }
  if (CR_RESETS_RESIZE(mode) && GET_CRAFT(ch).new_size && GET_CRAFT(ch).resize_mat_num > 0 &&
      !craft_reset_owe(material_due, NUM_CRAFT_MATS, GET_CRAFT(ch).resize_mat_type,
                       GET_CRAFT(ch).resize_mat_num))
    return false;
  if (CR_RESETS_INSTRUMENT_MOTES(mode))
  {
    for (i = 0; i < 4; i++)
      if (GET_CRAFT(ch).instrument_motes[i] > 0 &&
          !craft_reset_owe(mote_due, NUM_CRAFT_MOTES, get_crafting_instrument_motes(ch, i, FALSE),
                           GET_CRAFT(ch).instrument_motes[i]))
        return false;
  }

  for (i = 1; i < NUM_CRAFT_MATS; i++)
    if (material_due[i] > 0 &&
        (material_due[i] > INT_MAX || !craft_balance_can_add(ch, i, (int)material_due[i])))
      return false;
  for (i = 1; i < NUM_CRAFT_MOTES; i++)
    if (mote_due[i] > 0 && (mote_due[i] > INT_MAX || !craft_mote_can_add(ch, i, (int)mote_due[i])))
      return false;
  return true;
}

/* Resets the sections of the project record a mode names, refunding their allocations when
 * reimburse is set. A reimbursing reset that cannot refund everything changes nothing. */
static bool craft_reset_sections(struct char_data *ch, int mode, bool verbose, bool reimburse)
{
  int i = 0, mote;

  if (reimburse && !craft_reset_refunds_fit(ch, mode))
  {
    send_to_char(ch, "Your crafting storage cannot hold everything this reset would refund; your "
                     "project is unchanged.\r\n");
    return false;
  }

  // reimburse motes

  if (CR_RESETS_ENHANCEMENT_MOTES(mode))
  {
    if (GET_CRAFT(ch).enhancement_motes_required > 0)
    {
      mote = get_enhancement_mote_type(ch, GET_CRAFT(ch).crafting_item_type,
                                       GET_CRAFT(ch).crafting_specific);
      if (mote != CRAFTING_MOTE_NONE && reimburse)
      {
        if (!craft_mote_add(ch, mote, GET_CRAFT(ch).enhancement_motes_required))
        {
          send_to_char(ch, CRAFT_MOTE_REFUND_REFUSED);
          goto enhancement_kept;
        }
        if (verbose)
        {
          send_to_char(ch, "You have recovered %d %ss.\r\n",
                       GET_CRAFT(ch).enhancement_motes_required, crafting_motes[mote]);
        }
      }
      GET_CRAFT(ch).enhancement_motes_required = 0;
    enhancement_kept:;
    }
  }

  if (CR_RESETS_PROJECT(mode) || mode == CR_RESET_ENHANCEMENT)
    GET_CRAFT(ch).enhancement = 0;

  if (CR_RESETS_BONUSES(mode))
  {
    for (i = 0; i < MAX_OBJ_AFFECT; i++)
    {
      if (GET_CRAFT(ch).motes_required[i] == 0)
        continue;
      mote = crafting_mote_by_bonus_location(GET_CRAFT(ch).affected[i].location,
                                             GET_CRAFT(ch).affected[i].specific,
                                             GET_CRAFT(ch).affected[i].bonus_type);
      if (mote != CRAFTING_MOTE_NONE && reimburse)
      {
        if (!craft_mote_add(ch, mote, GET_CRAFT(ch).motes_required[i]))
        {
          send_to_char(ch, CRAFT_MOTE_REFUND_REFUSED);
          continue;
        }
        if (verbose)
        {
          send_to_char(ch, "You have recovered %d %ss.\r\n", GET_CRAFT(ch).motes_required[i],
                       crafting_motes[mote]);
        }
      }
      GET_CRAFT(ch).motes_required[i] = 0;
    }

    // bonuses / applies
    for (i = 0; i < MAX_OBJ_AFFECT; i++)
    {
      GET_CRAFT(ch).affected[i].location = 0;
      GET_CRAFT(ch).affected[i].modifier = 0;
      GET_CRAFT(ch).affected[i].bonus_type = 0;
      GET_CRAFT(ch).affected[i].specific = 0;
    }
  }

  if (CR_RESETS_MATERIALS(mode))
  {
    // reimburse materials
    reset_craft_materials(ch, verbose, reimburse);
  }

  if (CR_RESETS_REFINE(mode))
  {
    for (i = 0; i < 3; i++)
    {
      if (GET_CRAFT(ch).refining_materials[i][1] > 0)
      {
        if (reimburse)
        {
          if (!craft_balance_add(ch, GET_CRAFT(ch).refining_materials[i][0],
                                 GET_CRAFT(ch).refining_materials[i][1]))
          {
            send_to_char(ch, CRAFT_MATERIAL_REFUND_REFUSED);
            continue;
          }
          if (verbose)
          {
            send_to_char(ch, "You have recovered %d %s.\r\n",
                         GET_CRAFT(ch).refining_materials[i][1],
                         crafting_materials[GET_CRAFT(ch).refining_materials[i][0]]);
          }
        }
        GET_CRAFT(ch).refining_materials[i][0] = GET_CRAFT(ch).refining_materials[i][1] = 0;
      }
    }

    GET_CRAFT(ch).refining_result[0] = GET_CRAFT(ch).refining_result[1] = 0;
    if (verbose && mode != CR_RESET_ALL)
      send_to_char(ch, "You have reset refining values to the default.\r\n");
  }

  if (CR_RESETS_RESIZE(mode))
  {
    if (GET_CRAFT(ch).new_size)
    {
      if (reimburse && GET_CRAFT(ch).resize_mat_num > 0 &&
          !craft_balance_add(ch, GET_CRAFT(ch).resize_mat_type, GET_CRAFT(ch).resize_mat_num))
      {
        send_to_char(ch, CRAFT_MATERIAL_REFUND_REFUSED);
      }
      else
      {
        if (reimburse && verbose && GET_CRAFT(ch).resize_mat_num > 0)
        {
          send_to_char(ch, "You have recovered %d %s.\r\n", GET_CRAFT(ch).resize_mat_num,
                       crafting_materials[GET_CRAFT(ch).resize_mat_type]);
        }
        GET_CRAFT(ch).new_size = GET_CRAFT(ch).resize_mat_type = GET_CRAFT(ch).resize_mat_num = 0;
        reset_crafting_obj(ch);
      }

      if (verbose && mode != CR_RESET_ALL)
        send_to_char(ch, "You have reset resizing values to the default.\r\n");
    }
  }

  if (CR_RESETS_INSTRUMENT_MOTES(mode))
  {
    for (i = 0; i < 4; i++)
    {
      if (GET_CRAFT(ch).instrument_motes[i] > 0 && reimburse)
      {
        if (!craft_mote_add(ch, get_crafting_instrument_motes(ch, i, FALSE),
                            GET_CRAFT(ch).instrument_motes[i]))
        {
          send_to_char(ch, CRAFT_MOTE_REFUND_REFUSED);
          continue;
        }
        if (verbose)
        {
          send_to_char(ch, "You have recovered %d %s.\r\n", GET_CRAFT(ch).instrument_motes[i],
                       crafting_motes[get_crafting_instrument_motes(ch, i, FALSE)]);
        }
      }
      GET_CRAFT(ch).instrument_motes[i] = 0;
    }
  }

  if (CR_RESETS_PROJECT(mode) || mode == CR_RESET_INSTRUMENT)
  {
    GET_CRAFT(ch).instrument_quality = 0;
    GET_CRAFT(ch).instrument_effectiveness = 0;
    GET_CRAFT(ch).instrument_breakability = INSTRUMENT_BREAKABILITY_DEFAULT;
    if (verbose && mode != CR_RESET_ALL)
      send_to_char(ch, "You have reset instrument values to the default.\r\n");
  }

  if (CR_RESETS_PROJECT(mode) || mode == CR_RESET_DESCRIPTIONS || mode == CR_RESET_MATERIALS)
  {
    /* Free old strings before allocating new ones to prevent memory leaks */
    if (GET_CRAFT(ch).keywords)
      free(GET_CRAFT(ch).keywords);
    if (GET_CRAFT(ch).short_description)
      free(GET_CRAFT(ch).short_description);
    if (GET_CRAFT(ch).room_description)
      free(GET_CRAFT(ch).room_description);
    if (GET_CRAFT(ch).ex_description)
      free(GET_CRAFT(ch).ex_description);

    GET_CRAFT(ch).keywords = strdup("not set");
    GET_CRAFT(ch).short_description = strdup("not set");
    GET_CRAFT(ch).room_description = strdup("not set");
    GET_CRAFT(ch).ex_description = NULL;
    if (verbose && mode != CR_RESET_ALL)
      send_to_char(ch, "You have reset the descriptions to default values.\r\n");
  }

  if (CR_RESETS_PROJECT(mode))
  {
    GET_CRAFT(ch).crafting_method = 0;
    GET_CRAFT(ch).crafting_item_type = 0;
    GET_CRAFT(ch).crafting_specific = 0;
    GET_CRAFT(ch).skill_type = 0;
    GET_CRAFT(ch).skill_roll = 0;
    GET_CRAFT(ch).dc = 0;
    GET_CRAFT(ch).craft_variant = -1;
    GET_CRAFT(ch).level_adjust = 0;
  }

  if (verbose)
  {
    send_to_char(ch, "Your project has been reset to default values. All materials and motes have "
                     "been refunded.\r\n");
  }
  return true;
}

bool reset_current_craft(struct char_data *ch, const char *arg2, bool verbose, bool reimburse)
{
  int mode = CR_RESET_ALL;

  if (arg2 != NULL)
  {
    if (is_abbrev(arg2, "motes"))
      mode = CR_RESET_MOTES;
    else if (is_abbrev(arg2, "materials"))
      mode = CR_RESET_MATERIALS;
    else if (is_abbrev(arg2, "enhancement"))
      mode = CR_RESET_ENHANCEMENT;
    else if (is_abbrev(arg2, "instrument"))
      mode = CR_RESET_INSTRUMENT;
    else if (is_abbrev(arg2, "bonuses"))
      mode = CR_RESET_BONUSES;
    else if (is_abbrev(arg2, "descriptions"))
      mode = CR_RESET_DESCRIPTIONS;
    else if (is_abbrev(arg2, "refine"))
      mode = CR_RESET_REFINE;
    else if (is_abbrev(arg2, "resize"))
      mode = CR_RESET_RESIZE;
  }

  return craft_reset_sections(ch, mode, verbose, reimburse);
}

void reset_crafting_obj(struct char_data *ch)
{
  GET_CRAFT(ch).craft_obj_rnum = NOTHING;
}

bool is_craft_ready(struct char_data *ch, bool verbose)
{
  bool ready = TRUE;
  int i = 0;
  int required = 0;
  ;
  int location = 0, modifier = 0, bonus_type = 0, specific = 0;
  int base_group, base_amount, project_amount;
  int skill = 0, level;

  if (verbose)
    send_to_char(ch, "\r\n");

  if (!GET_CRAFT(ch).keywords || is_abbrev(GET_CRAFT(ch).keywords, "(null)") ||
      !strcmp(GET_CRAFT(ch).keywords, "not set"))
  {
    ready = FALSE;
    if (verbose)
      send_to_char(ch, "There are no keywords set.\r\n");
  }
  if (!GET_CRAFT(ch).short_description || is_abbrev(GET_CRAFT(ch).short_description, "(null)") ||
      !strcmp(GET_CRAFT(ch).short_description, "not set"))
  {
    ready = FALSE;
    if (verbose)
      send_to_char(ch, "The short description is not set.\r\n");
  }
  if (!GET_CRAFT(ch).room_description || is_abbrev(GET_CRAFT(ch).room_description, "(null)") ||
      !strcmp(GET_CRAFT(ch).room_description, "not set"))
  {
    ready = FALSE;
    if (verbose)
      send_to_char(ch, "The item's room description is not set.\r\n");
  }
  if (GET_CRAFT(ch).crafting_item_type == 0)
  {
    ready = FALSE;
    if (verbose)
      send_to_char(ch, "The crafting item type is not set.\r\n");
  }
  if (GET_CRAFT(ch).crafting_specific == 0)
  {
    ready = FALSE;
    if (verbose)
      send_to_char(ch, "The crafting item specific type is not set.\r\n");
  }
  if (GET_CRAFT(ch).craft_variant == -1)
  {
    ready = FALSE;
    if (verbose)
      send_to_char(ch, "The crafting variant type is not set.\r\n");
  }

  if (GET_CRAFT(ch).crafting_item_type && GET_CRAFT(ch).crafting_specific &&
      GET_CRAFT(ch).craft_variant != -1 && GET_CRAFT(ch).crafting_recipe)
  {
    base_group = crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                     .materials[0][GET_CRAFT(ch).craft_variant][0];
    base_amount = crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                      .materials[0][GET_CRAFT(ch).craft_variant][1];
    project_amount = GET_CRAFT(ch).materials[base_group][1];
    if (base_group != CRAFT_GROUP_NONE)
    {
      if (project_amount < base_amount)
      {
        ready = FALSE;
        if (verbose)
          send_to_char(ch, "The project requires %d unit%s of %s allocated\r\n", base_amount,
                       base_amount == 1 ? "s" : "", crafting_material_groups[base_group]);
      }
    }
    base_group = crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                     .materials[1][GET_CRAFT(ch).craft_variant][0];
    base_amount = crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                      .materials[1][GET_CRAFT(ch).craft_variant][1];
    project_amount = GET_CRAFT(ch).materials[base_group][1];
    if (base_group != CRAFT_GROUP_NONE)
    {
      if (project_amount < base_amount)
      {
        ready = FALSE;
        if (verbose)
          send_to_char(ch, "The project requires %d unit%s of %s allocated\r\n", base_amount,
                       base_amount == 1 ? "s" : "", crafting_material_groups[base_group]);
      }
    }
    base_group = crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                     .materials[2][GET_CRAFT(ch).craft_variant][0];
    base_amount = crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                      .materials[2][GET_CRAFT(ch).craft_variant][1];
    project_amount = GET_CRAFT(ch).materials[base_group][1];
    if (base_group != CRAFT_GROUP_NONE)
    {
      if (project_amount < base_amount)
      {
        ready = FALSE;
        if (verbose)
          send_to_char(ch, "The project requires %d unit%s of %s allocated\r\n", base_amount,
                       base_amount == 1 ? "s" : "", crafting_material_groups[base_group]);
      }
    }
  }

  if (GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_INSTRUMENT)
  {
    if (GET_CRAFT(ch).instrument_quality > 0)
    {
      if (GET_CRAFT(ch).instrument_motes[1] != get_crafting_instrument_motes(ch, 1, TRUE))
      {
        ready = FALSE;
        if (verbose)
          send_to_char(ch, "The instrument quality requires %d %ss.\r\n",
                       get_crafting_instrument_motes(ch, 1, TRUE),
                       crafting_motes[get_crafting_instrument_motes(ch, 1, FALSE)]);
      }
    }
    if (GET_CRAFT(ch).instrument_effectiveness > 0)
    {
      if (GET_CRAFT(ch).instrument_motes[2] != get_crafting_instrument_motes(ch, 2, TRUE))
      {
        ready = FALSE;
        if (verbose)
          send_to_char(ch, "The instrument effectiveness requires %d %ss.\r\n",
                       get_crafting_instrument_motes(ch, 2, TRUE),
                       crafting_motes[get_crafting_instrument_motes(ch, 2, FALSE)]);
      }
    }
    if (GET_CRAFT(ch).instrument_breakability != INSTRUMENT_BREAKABILITY_DEFAULT)
    {
      if (GET_CRAFT(ch).instrument_motes[3] != get_crafting_instrument_motes(ch, 3, TRUE))
      {
        ready = FALSE;
        if (verbose)
          send_to_char(ch, "The instrument breakability requires %d %ss.\r\n",
                       get_crafting_instrument_motes(ch, 3, TRUE),
                       crafting_motes[get_crafting_instrument_motes(ch, 3, FALSE)]);
      }
    }
  }

  for (i = 0; i < MAX_OBJ_AFFECT; i++)
  {
    if (GET_CRAFT(ch).affected[i].location != APPLY_NONE || GET_CRAFT(ch).affected[i].modifier != 0)
    {
      if (GET_CRAFT(ch).motes_required[i] !=
          craft_motes_required(GET_CRAFT(ch).affected[i].location,
                               GET_CRAFT(ch).affected[i].modifier,
                               GET_CRAFT(ch).affected[i].bonus_type, 0))
      {
        ready = FALSE;
        if (verbose)
        {
          location = GET_CRAFT(ch).affected[i].location;
          modifier = GET_CRAFT(ch).affected[i].modifier;
          bonus_type = GET_CRAFT(ch).affected[i].bonus_type;
          specific = GET_CRAFT(ch).affected[i].specific;
          required = craft_motes_required(location, modifier, bonus_type, 0);
          send_to_char(
              ch, "The bonus in slot %d requires %d %ss.\r\n", i + 1, required,
              crafting_motes[crafting_mote_by_bonus_location(location, specific, bonus_type)]);
        }
      }
    }
  }

  if (GET_CRAFT(ch).enhancement > 0)
  {
    if (GET_CRAFT(ch).enhancement_motes_required <
        craft_motes_required(0, 0, 0, GET_CRAFT(ch).enhancement))
    {
      ready = FALSE;
      if (verbose)
        send_to_char(ch, "You require %d %ss for the object's enhancement bonus.\r\n",
                     craft_motes_required(0, 0, 0, GET_CRAFT(ch).enhancement),
                     crafting_motes[get_enhancement_mote_type(ch, GET_CRAFT(ch).crafting_item_type,
                                                              GET_CRAFT(ch).crafting_specific)]);
    }
  }

  /* The level adjustment moves the object level, so the adjusted level is what must fit. A saved
   * adjustment outside the range the command accepts is refused here. */
  level = get_craft_project_level(ch) + GET_CRAFT(ch).level_adjust;
  if (GET_CRAFT(ch).level_adjust < -CRAFT_LEVEL_ADJUST_MAX ||
      GET_CRAFT(ch).level_adjust > CRAFT_LEVEL_ADJUST_MAX)
  {
    if (verbose)
      send_to_char(ch,
                   "The level adjustment must be from %d to +%d. Set it again with 'craft "
                   "leveladjust'.\r\n",
                   -CRAFT_LEVEL_ADJUST_MAX, CRAFT_LEVEL_ADJUST_MAX);
    ready = FALSE;
  }
  else if (level > 30)
  {
    if (verbose)
      send_to_char(ch, "The object level based on the existing bonuses and enhancement bonus "
                       "(weapons, armor, shields only) is too high.\r\n"
                       "You must downgrade the enhancement bonus, some of the other bonuses, lower "
                       "the level adjustment, or try adding higher quality materials.\r\n");
    ready = FALSE;
  }
  else if (level < 1)
  {
    if (verbose)
      send_to_char(ch, "The level adjustment would take the object below level 1. Raise it with "
                       "'craft leveladjust'.\r\n");
    ready = FALSE;
  }

  /* The recipe variant decides the skill, and with it the tool and the station. */
  skill = get_craft_project_skill(ch);
  if (skill == 0)
  {
    ready = FALSE;
    if (verbose && GET_CRAFT(ch).craft_variant != -1)
      send_to_char(ch, "The crafting recipe is not set.\r\n");
  }
  else
  {
    if (!is_wearing_tool_for_crafting_ability(ch, skill))
    {
      ready = FALSE;
      if (verbose)
        send_to_char(ch, "You are not wearing the proper tool to craft this item.\r\n");
    }
    if (!has_crafting_station_in_room(ch, skill))
    {
      ready = FALSE;
      if (verbose)
        send_to_char(ch, "You need to be in a room with %s to craft this item.\r\n",
                     get_crafting_station_name(skill));
    }
  }

  return ready;
}

/* The equipment slot that holds the tool for a crafting or harvesting skill, or -1. Hunting and
 * leatherworking share the knife slot; each still needs a tool made for its own skill. */
static int crafting_tool_slot(int skill)
{
  switch (skill)
  {
  case ABILITY_CRAFT_TAILORING:
    return WEAR_CRAFT_NEEDLE;
  case ABILITY_CRAFT_ALCHEMY:
    return WEAR_CRAFT_ALCHEMY;
  case ABILITY_CRAFT_ARMORSMITHING:
    return WEAR_CRAFT_ARMOR_HAMMER;
  case ABILITY_CRAFT_WEAPONSMITHING:
    return WEAR_CRAFT_WEAPON_HAMMER;
  case ABILITY_CRAFT_JEWELCRAFTING:
    return WEAR_CRAFT_JEWEL_PLIERS;
  case ABILITY_HARVEST_GATHERING:
    return WEAR_CRAFT_SICKLE;
  case ABILITY_HARVEST_FORESTRY:
    return WEAR_CRAFT_AXE;
  case ABILITY_HARVEST_HUNTING:
  case ABILITY_CRAFT_LEATHERWORKING:
    return WEAR_CRAFT_KNIFE;
  case ABILITY_HARVEST_MINING:
    return WEAR_CRAFT_PICKAXE;
  default:
    return -1;
  }
}

/* The one tool rule, for project readiness and completion, room harvesting, craft tools, and the
 * tool's skill bonus: the tool for a skill is a crafting tool object for that skill (value 0) worn
 * in the skill's tool slot. NULL when there is none, or the skill has no slot. */
struct obj_data *worn_crafting_tool(struct char_data *ch, int skill)
{
  struct obj_data *tool;
  int slot = crafting_tool_slot(skill);

  if (!ch || slot < 0 || (tool = GET_EQ(ch, slot)) == NULL)
    return NULL;
  if (GET_OBJ_TYPE(tool) != ITEM_CRAFTING_TOOL || GET_OBJ_VAL(tool, 0) != skill)
    return NULL;
  return tool;
}

bool is_wearing_tool_for_crafting_ability(struct char_data *ch, int ability)
{
  /* There is no woodworking tool slot; carpentry needs only its station. */
  if (ability == ABILITY_CRAFT_WOODWORKING)
    return TRUE;
  return worn_crafting_tool(ch, ability) != NULL;
}

/* Everything a craft check adds to the d20: skill rank, proficient talent, and the crafting feat
 * that matches the project type. */
static int get_craft_check_modifier(struct char_data *ch, int skill)
{
  int modifier = get_craft_roll_value(ch, skill) + get_proficient_talent_bonus(ch, skill);

  if (HAS_FEAT(ch, FEAT_CRAFT_WONDEROUS_ITEM) &&
      GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_MISC)
    modifier += 5;

  if (HAS_FEAT(ch, FEAT_CRAFT_MAGICAL_ARMS_AND_ARMOR) &&
      (GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_WEAPON ||
       GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_ARMOR))
    modifier += 5;

  return modifier;
}

void begin_current_craft(struct char_data *ch)
{
  struct obj_data *preview;
  int skill, dc, seconds;

  if (!is_craft_ready(ch, TRUE))
  {
    send_to_char(ch, "\tCPlease fix the above errors before continuing.\tn\r\n");
    return;
  }

  /* Setup records the skill and DC; refuse a DC no roll can reach before the timer starts. */
  if ((preview = setup_craft_project_object(ch)) == NULL)
  {
    log("SYSERR: begin_current_craft could not build the project object");
    send_to_char(ch, "Your project could not be prepared. Please inform a staff member.\r\n");
    return;
  }
  extract_obj(preview);
  skill = GET_CRAFT(ch).skill_type;
  dc = GET_CRAFT(ch).dc + get_craft_level_adjust_dc_change(GET_CRAFT(ch).level_adjust);
  if ((20 + get_craft_check_modifier(ch, skill)) < dc)
  {
    send_to_char(ch, "You don't have the skill to craft %s.\r\n", GET_CRAFT(ch).short_description);
    return;
  }

  /* Apply rapid talent reduction, but don't go below 1 second */
  seconds = CREATE_BASE_TIME - get_rapid_talent_bonus(ch, skill);
  if (seconds < 1)
    seconds = 1;

  if (!start_craft_activity(ch, SCMD_NEWCRAFT_CREATE, seconds))
    return;

  send_to_char(ch,
               "You begin creating %s. This will take a total of %d minutes and %d seconds.\r\n",
               GET_CRAFT(ch).short_description, seconds / 60, seconds % 60);
  act("$n starts crafting.", FALSE, ch, 0, 0, TO_ROOM);
}

void set_craft_item_descs(struct char_data *ch, struct obj_data *obj)
{
  obj->name = strdup(GET_CRAFT(ch).keywords);
  obj->short_description = strdup(GET_CRAFT(ch).short_description);
  obj->description = strdup(GET_CRAFT(ch).room_description);
  if (GET_CRAFT(ch).ex_description != NULL)
  {
    struct extra_descr_data *new_descr;
    char extra[MAX_EXTRA_DESC + 10];
    CREATE(new_descr, struct extra_descr_data, 1);
    new_descr->keyword = strdup(obj->name);
    snprintf(extra, sizeof(extra), "%s\n", GET_CRAFT(ch).ex_description);
    new_descr->description = strdup(extra);
    new_descr->next = obj->ex_description;
    obj->ex_description = new_descr;
  }
}

void set_craft_item_affects(struct char_data *ch, struct obj_data *obj)
{
  int i = 0;

  for (i = 0; i < MAX_OBJ_AFFECT; i++)
  {
    if (GET_CRAFT(ch).affected[i].location != APPLY_NONE)
    {
      obj->affected[i].location = GET_CRAFT(ch).affected[i].location;
      obj->affected[i].modifier = GET_CRAFT(ch).affected[i].modifier;
      obj->affected[i].bonus_type = GET_CRAFT(ch).affected[i].bonus_type;
      obj->affected[i].specific = GET_CRAFT(ch).affected[i].specific;
    }
  }
}

void set_craft_item_flags(struct char_data *ch __attribute__((unused)), struct obj_data *obj)
{
  SET_OBJ_FLAG(obj, ITEM_CRAFTED);
  SET_OBJ_FLAG(obj, ITEM_IDENTIFIED);
  REMOVE_OBJ_FLAG(obj, ITEM_MOLD);
}

/* Get the proficient talent bonus for a given crafting/harvesting skill */
int get_proficient_talent_bonus(struct char_data *ch, int skill)
{
  int talent = TALENT_NONE;

  /* Map skill to corresponding proficient talent */
  switch (skill)
  {
  case ABILITY_CRAFT_WOODWORKING:
    talent = TALENT_PROFICIENT_WOODWORKING;
    break;
  case ABILITY_CRAFT_TAILORING:
    talent = TALENT_PROFICIENT_TAILORING;
    break;
  case ABILITY_CRAFT_ALCHEMY:
    talent = TALENT_PROFICIENT_ALCHEMY;
    break;
  case ABILITY_CRAFT_ARMORSMITHING:
    talent = TALENT_PROFICIENT_ARMORSMITHING;
    break;
  case ABILITY_CRAFT_WEAPONSMITHING:
    talent = TALENT_PROFICIENT_WEAPONSMITHING;
    break;
  case ABILITY_CRAFT_BOWMAKING:
    talent = TALENT_PROFICIENT_BOWMAKING;
    break;
  case ABILITY_CRAFT_JEWELCRAFTING:
    talent = TALENT_PROFICIENT_JEWELCRAFTING;
    break;
  case ABILITY_CRAFT_LEATHERWORKING:
    talent = TALENT_PROFICIENT_LEATHERWORKING;
    break;
  case ABILITY_CRAFT_TRAPMAKING:
    talent = TALENT_PROFICIENT_TRAPMAKING;
    break;
  case ABILITY_CRAFT_POISONMAKING:
    talent = TALENT_PROFICIENT_POISONMAKING;
    break;
  case ABILITY_CRAFT_METALWORKING:
    talent = TALENT_PROFICIENT_METALWORKING;
    break;
  case ABILITY_CRAFT_FISHING:
    talent = TALENT_PROFICIENT_FISHING;
    break;
  case ABILITY_CRAFT_COOKING:
    talent = TALENT_PROFICIENT_COOKING;
    break;
  case ABILITY_HARVEST_MINING:
    talent = TALENT_PROFICIENT_MINING;
    break;
  case ABILITY_HARVEST_HUNTING:
    talent = TALENT_PROFICIENT_HUNTING;
    break;
  case ABILITY_HARVEST_FORESTRY:
    talent = TALENT_PROFICIENT_FORESTRY;
    break;
  case ABILITY_HARVEST_GATHERING:
    talent = TALENT_PROFICIENT_GATHERING;
    break;
  default:
    return 0;
  }

  if (talent == TALENT_NONE)
    return 0;

  /* Each rank gives +1 bonus */
  return get_talent_rank(ch, talent);
}

/* Get the rapid talent time reduction for a given crafting/harvesting skill */
int get_rapid_talent_bonus(struct char_data *ch, int skill)
{
  int talent = TALENT_NONE;
  int seconds_per_rank = 0;

  /* Map skill to corresponding rapid talent */
  switch (skill)
  {
  case ABILITY_CRAFT_WOODWORKING:
    talent = TALENT_RAPID_WOODWORKING;
    seconds_per_rank = 2;
    break;
  case ABILITY_CRAFT_TAILORING:
    talent = TALENT_RAPID_TAILORING;
    seconds_per_rank = 2;
    break;
  case ABILITY_CRAFT_ALCHEMY:
    talent = TALENT_RAPID_ALCHEMY;
    seconds_per_rank = 2;
    break;
  case ABILITY_CRAFT_ARMORSMITHING:
    talent = TALENT_RAPID_ARMORSMITHING;
    seconds_per_rank = 2;
    break;
  case ABILITY_CRAFT_WEAPONSMITHING:
    talent = TALENT_RAPID_WEAPONSMITHING;
    seconds_per_rank = 2;
    break;
  case ABILITY_CRAFT_BOWMAKING:
    talent = TALENT_RAPID_BOWMAKING;
    seconds_per_rank = 2;
    break;
  case ABILITY_CRAFT_JEWELCRAFTING:
    talent = TALENT_RAPID_JEWELCRAFTING;
    seconds_per_rank = 2;
    break;
  case ABILITY_CRAFT_LEATHERWORKING:
    talent = TALENT_RAPID_LEATHERWORKING;
    seconds_per_rank = 2;
    break;
  case ABILITY_CRAFT_TRAPMAKING:
    talent = TALENT_RAPID_TRAPMAKING;
    seconds_per_rank = 2;
    break;
  case ABILITY_CRAFT_POISONMAKING:
    talent = TALENT_RAPID_POISONMAKING;
    seconds_per_rank = 2;
    break;
  case ABILITY_CRAFT_METALWORKING:
    talent = TALENT_RAPID_METALWORKING;
    seconds_per_rank = 2;
    break;
  case ABILITY_CRAFT_FISHING:
    talent = TALENT_RAPID_FISHING;
    seconds_per_rank = 2;
    break;
  case ABILITY_CRAFT_COOKING:
    talent = TALENT_RAPID_COOKING;
    seconds_per_rank = 2;
    break;
  case ABILITY_HARVEST_MINING:
    talent = TALENT_RAPID_MINING;
    seconds_per_rank = 1;
    break;
  case ABILITY_HARVEST_HUNTING:
    talent = TALENT_RAPID_HUNTING;
    seconds_per_rank = 1;
    break;
  case ABILITY_HARVEST_FORESTRY:
    talent = TALENT_RAPID_FORESTRY;
    seconds_per_rank = 1;
    break;
  case ABILITY_HARVEST_GATHERING:
    talent = TALENT_RAPID_GATHERING;
    seconds_per_rank = 1;
    break;
  default:
    return 0;
  }

  if (talent == TALENT_NONE)
    return 0;

  /* Each rank reduces time by seconds_per_rank (2 for crafting, 1 for harvesting) */
  return get_talent_rank(ch, talent) * seconds_per_rank;
}

/* Get the insightful talent experience bonus percentage for a given crafting/harvesting skill */
int get_insightful_talent_bonus(struct char_data *ch, int skill)
{
  int talent = TALENT_NONE;

  /* Map skill to corresponding insightful talent */
  switch (skill)
  {
  case ABILITY_CRAFT_WOODWORKING:
    talent = TALENT_INSIGHTFUL_WOODWORKING;
    break;
  case ABILITY_CRAFT_TAILORING:
    talent = TALENT_INSIGHTFUL_TAILORING;
    break;
  case ABILITY_CRAFT_ALCHEMY:
    talent = TALENT_INSIGHTFUL_ALCHEMY;
    break;
  case ABILITY_CRAFT_ARMORSMITHING:
    talent = TALENT_INSIGHTFUL_ARMORSMITHING;
    break;
  case ABILITY_CRAFT_WEAPONSMITHING:
    talent = TALENT_INSIGHTFUL_WEAPONSMITHING;
    break;
  case ABILITY_CRAFT_BOWMAKING:
    talent = TALENT_INSIGHTFUL_BOWMAKING;
    break;
  case ABILITY_CRAFT_JEWELCRAFTING:
    talent = TALENT_INSIGHTFUL_JEWELCRAFTING;
    break;
  case ABILITY_CRAFT_LEATHERWORKING:
    talent = TALENT_INSIGHTFUL_LEATHERWORKING;
    break;
  case ABILITY_CRAFT_TRAPMAKING:
    talent = TALENT_INSIGHTFUL_TRAPMAKING;
    break;
  case ABILITY_CRAFT_POISONMAKING:
    talent = TALENT_INSIGHTFUL_POISONMAKING;
    break;
  case ABILITY_CRAFT_METALWORKING:
    talent = TALENT_INSIGHTFUL_METALWORKING;
    break;
  case ABILITY_CRAFT_FISHING:
    talent = TALENT_INSIGHTFUL_FISHING;
    break;
  case ABILITY_CRAFT_COOKING:
    talent = TALENT_INSIGHTFUL_COOKING;
    break;
  case ABILITY_HARVEST_MINING:
    talent = TALENT_INSIGHTFUL_MINING;
    break;
  case ABILITY_HARVEST_HUNTING:
    talent = TALENT_INSIGHTFUL_HUNTING;
    break;
  case ABILITY_HARVEST_FORESTRY:
    talent = TALENT_INSIGHTFUL_FORESTRY;
    break;
  case ABILITY_HARVEST_GATHERING:
    talent = TALENT_INSIGHTFUL_GATHERING;
    break;
  default:
    return 0;
  }

  if (talent == TALENT_NONE)
    return 0;

  /* Each rank gives 5% bonus experience */
  return get_talent_rank(ch, talent) * 5;
}

/* Get the efficient talent bonus percentage for a given crafting/harvesting skill */
int get_efficient_talent_bonus(struct char_data *ch, int skill)
{
  int talent = TALENT_NONE;

  /* Map skill to corresponding efficient talent */
  switch (skill)
  {
  case ABILITY_CRAFT_WOODWORKING:
    talent = TALENT_EFFICIENT_WOODWORKING;
    break;
  case ABILITY_CRAFT_TAILORING:
    talent = TALENT_EFFICIENT_TAILORING;
    break;
  case ABILITY_CRAFT_ALCHEMY:
    talent = TALENT_EFFICIENT_ALCHEMY;
    break;
  case ABILITY_CRAFT_ARMORSMITHING:
    talent = TALENT_EFFICIENT_ARMORSMITHING;
    break;
  case ABILITY_CRAFT_WEAPONSMITHING:
    talent = TALENT_EFFICIENT_WEAPONSMITHING;
    break;
  case ABILITY_CRAFT_BOWMAKING:
    talent = TALENT_EFFICIENT_BOWMAKING;
    break;
  case ABILITY_CRAFT_JEWELCRAFTING:
    talent = TALENT_EFFICIENT_JEWELCRAFTING;
    break;
  case ABILITY_CRAFT_LEATHERWORKING:
    talent = TALENT_EFFICIENT_LEATHERWORKING;
    break;
  case ABILITY_CRAFT_TRAPMAKING:
    talent = TALENT_EFFICIENT_TRAPMAKING;
    break;
  case ABILITY_CRAFT_POISONMAKING:
    talent = TALENT_EFFICIENT_POISONMAKING;
    break;
  case ABILITY_CRAFT_METALWORKING:
    talent = TALENT_EFFICIENT_METALWORKING;
    break;
  case ABILITY_CRAFT_FISHING:
    talent = TALENT_EFFICIENT_FISHING;
    break;
  case ABILITY_CRAFT_COOKING:
    talent = TALENT_EFFICIENT_COOKING;
    break;
  case ABILITY_HARVEST_MINING:
    talent = TALENT_EFFICIENT_MINING;
    break;
  case ABILITY_HARVEST_HUNTING:
    talent = TALENT_EFFICIENT_HUNTING;
    break;
  case ABILITY_HARVEST_FORESTRY:
    talent = TALENT_EFFICIENT_FORESTRY;
    break;
  case ABILITY_HARVEST_GATHERING:
    talent = TALENT_EFFICIENT_GATHERING;
    break;
  default:
    return 0;
  }

  if (talent == TALENT_NONE)
    return 0;

  /* Each rank gives 3% chance */
  return get_talent_rank(ch, talent) * 3;
}

/* Return saved materials from efficient talent upon successful crafting completion */
void return_efficient_saved_materials(struct char_data *ch)
{
  int i;
  int total_saved = 0;

  for (i = 0; i < NUM_CRAFT_GROUPS; i++)
  {
    if (GET_CRAFT(ch).efficient_saved_materials[i][1] > 0)
    {
      if (!craft_balance_add(ch, GET_CRAFT(ch).efficient_saved_materials[i][0],
                             GET_CRAFT(ch).efficient_saved_materials[i][1]))
      {
        send_to_char(ch, CRAFT_MATERIAL_REFUND_REFUSED);
        continue;
      }
      total_saved += GET_CRAFT(ch).efficient_saved_materials[i][1];
      /* Clear the saved materials */
      GET_CRAFT(ch).efficient_saved_materials[i][0] = 0;
      GET_CRAFT(ch).efficient_saved_materials[i][1] = 0;
    }
  }

  if (total_saved > 0)
  {
    send_to_char(ch,
                 "\tC*EFFICIENT*\tn Your efficient crafting has saved %d unit%s of materials!\r\n",
                 total_saved, total_saved == 1 ? "" : "s");
  }
}

/* lost_mode names the project sections a natural 1 loses: the item project for crafting, the
 * resize allocation for resizing. */
bool create_craft_skill_check(struct char_data *ch, struct obj_data *obj, int skill,
                              const char *method, int exp, int dc, int lost_mode)
{
  if (!ch || !obj)
    return FALSE;
  int roll, skill_mod;

  roll = d20(ch);
  skill_mod = get_craft_check_modifier(ch, skill);

  if ((20 + skill_mod) < dc)
  {
    send_to_char(ch, "You don't have the skill to craft %s.\r\n", obj->short_description);
    return FALSE;
  }

  /* critical failure. The whole project is lost, as a success would consume it. */
  if (roll == 1)
  {
    send_to_char(ch,
                 "\tM[CRITICAL FAILURE]\tn You rolled a natural 1! The %s failed, and the project "
                 "is lost with everything allocated to it.\r\n",
                 method);
    craft_reset_sections(ch, lost_mode, FALSE, FALSE);
    return FALSE;
  }
  // critical success. Item is masterwork quality.
  else if (roll == 20)
  {
    send_to_char(ch,
                 "\tM[CRITICAL SUCCESS]\tn You rolled a natural 20! The %s succeeded and is of "
                 "masterwork quality.\r\n",
                 method);
    SET_BIT_AR(GET_OBJ_EXTRA(obj), ITEM_MASTERWORK);
    return TRUE;
  }
  else if ((roll + skill_mod) < dc)
  {
    if (HAS_FEAT(ch, FEAT_CRAFT_WONDEROUS_ITEM) &&
        GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_MISC)
    {
      send_to_char(ch,
                   "You rolled %d + your skill in %s of %d (+5 Craft Wondrous Item bonus) = total "
                   "of %d vs. dc %d. The %s attempt failed, but you may try again.\r\n",
                   roll, ability_names[skill], skill_mod, roll + skill_mod, dc, method);
    }
    else if (HAS_FEAT(ch, FEAT_CRAFT_MAGICAL_ARMS_AND_ARMOR) &&
             (GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_WEAPON ||
              GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_ARMOR))
    {
      send_to_char(ch,
                   "You rolled %d + your skill in %s of %d (+5 Craft Magical Arms and Armor bonus) "
                   "= total of %d vs. dc %d. The %s attempt failed, but you may try again.\r\n",
                   roll, ability_names[skill], skill_mod, roll + skill_mod, dc, method);
    }
    else
    {
      send_to_char(ch,
                   "You rolled %d + your skill in %s of %d = total of %d vs. dc %d. The %s attempt "
                   "failed, but you may try again.\r\n",
                   roll, ability_names[skill], skill_mod, roll + skill_mod, dc, method);
    }
    gain_craft_exp(ch, exp, skill, TRUE);
    return FALSE;
  }
  else
  {
    if (HAS_FEAT(ch, FEAT_CRAFT_WONDEROUS_ITEM) &&
        GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_MISC)
    {
      send_to_char(ch,
                   "You rolled %d + your skill in %s of %d (+5 Craft Wondrous Item bonus) = total "
                   "of %d vs. dc %d. The %s attempt succeeded!\r\n",
                   roll, ability_names[skill], skill_mod, roll + skill_mod, dc, method);
    }
    else if (HAS_FEAT(ch, FEAT_CRAFT_MAGICAL_ARMS_AND_ARMOR) &&
             (GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_WEAPON ||
              GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_ARMOR))
    {
      send_to_char(ch,
                   "You rolled %d + your skill in %s of %d (+5 Craft Magical Arms and Armor bonus) "
                   "= total of %d vs. dc %d. The %s attempt succeeded!\r\n",
                   roll, ability_names[skill], skill_mod, roll + skill_mod, dc, method);
    }
    else
    {
      send_to_char(ch,
                   "You rolled %d + your skill in %s of %d = total of %d vs. dc %d. The %s attempt "
                   "succeeded!\r\n",
                   roll, ability_names[skill], skill_mod, roll + skill_mod, dc, method);
    }
    return TRUE;
  }
  return FALSE;
}

int obj_material_to_craft_material(int material)
{
  switch (material)
  {
  case MATERIAL_COPPER:
    return CRAFT_MAT_COPPER;
  case MATERIAL_TIN:
    return CRAFT_MAT_TIN;
  case MATERIAL_BRONZE:
    return CRAFT_MAT_BRONZE;
  case MATERIAL_IRON:
    return CRAFT_MAT_IRON;
  case MATERIAL_COAL:
    return CRAFT_MAT_COAL;
  case MATERIAL_STEEL:
    return CRAFT_MAT_STEEL;
  case MATERIAL_COLD_IRON:
    return CRAFT_MAT_COLD_IRON;
  case MATERIAL_ALCHEMAL_SILVER:
    return CRAFT_MAT_ALCHEMAL_SILVER;
  case MATERIAL_MITHRIL:
    return CRAFT_MAT_MITHRIL;
  case MATERIAL_ADAMANTINE:
    return CRAFT_MAT_ADAMANTINE;
  case MATERIAL_SILVER:
    return CRAFT_MAT_SILVER;
  case MATERIAL_GOLD:
    return CRAFT_MAT_GOLD;
  case MATERIAL_PLATINUM:
    return CRAFT_MAT_PLATINUM;
  case MATERIAL_DRAGONMETAL:
    return CRAFT_MAT_DRAGONMETAL;
  case MATERIAL_DRAGONSCALE:
  case MATERIAL_DRAGONHIDE:
    return CRAFT_MAT_DRAGONSCALE;
  case MATERIAL_DRAGONBONE:
    return CRAFT_MAT_DRAGONBONE;
  case MATERIAL_LEATHER:
    return CRAFT_MAT_LOW_GRADE_HIDE;
  case MATERIAL_WOOD:
  case MATERIAL_ASH:
    return CRAFT_MAT_ASH_WOOD;
  case MATERIAL_MAPLE:
    return CRAFT_MAT_MAPLE_WOOD;
  case MATERIAL_MAHAGONY:
    return CRAFT_MAT_MAHAGONY_WOOD;
  case MATERIAL_VALENWOOD:
    return CRAFT_MAT_VALENWOOD;
  case MATERIAL_IRONWOOD:
    return CRAFT_MAT_IRONWOOD;
  case MATERIAL_BURLAP:
  case MATERIAL_HEMP:
    return CRAFT_MAT_HEMP;
  case MATERIAL_WOOL:
    return CRAFT_MAT_WOOL;
  case MATERIAL_LINEN:
    return CRAFT_MAT_LINEN;
  case MATERIAL_SATIN:
    return CRAFT_MAT_SATIN;
  case MATERIAL_SILK:
    return CRAFT_MAT_SILK;
  case MATERIAL_ZINC:
    return CRAFT_MAT_ZINC;
  case MATERIAL_COTTON:
    return CRAFT_MAT_COTTON;
  case MATERIAL_BRASS:
    return CRAFT_MAT_BRASS;
  case MATERIAL_FLAX:
    return CRAFT_MAT_FLAX;
  case MATERIAL_BONE:
    return CRAFT_MAT_BONE;
  case MATERIAL_STONE:
    return CRAFT_MAT_STONE;
  case MATERIAL_DRAGONBLOOD:
    return CRAFT_MAT_DRAGONBLOOD;
  default:
    break;
  }
  return CRAFT_MAT_NONE;
}
int craft_material_to_obj_material(int craftmat)
{
  switch (craftmat)
  {
  case CRAFT_MAT_COPPER:
    return MATERIAL_COPPER;
  case CRAFT_MAT_TIN:
    return MATERIAL_TIN;
  case CRAFT_MAT_BRONZE:
    return MATERIAL_BRONZE;
  case CRAFT_MAT_IRON:
    return MATERIAL_IRON;
  case CRAFT_MAT_COAL:
    return MATERIAL_COAL;
  case CRAFT_MAT_STEEL:
    return MATERIAL_STEEL;
  case CRAFT_MAT_COLD_IRON:
    return MATERIAL_COLD_IRON;
  case CRAFT_MAT_ALCHEMAL_SILVER:
    return MATERIAL_ALCHEMAL_SILVER;
  case CRAFT_MAT_MITHRIL:
    return MATERIAL_MITHRIL;
  case CRAFT_MAT_ADAMANTINE:
    return MATERIAL_ADAMANTINE;
  case CRAFT_MAT_SILVER:
    return MATERIAL_SILVER;
  case CRAFT_MAT_GOLD:
    return MATERIAL_GOLD;
  case CRAFT_MAT_PLATINUM:
    return MATERIAL_PLATINUM;
  case CRAFT_MAT_DRAGONMETAL:
    return MATERIAL_DRAGONMETAL;
  case CRAFT_MAT_DRAGONSCALE:
    return MATERIAL_DRAGONSCALE;
  case CRAFT_MAT_DRAGONBONE:
    return MATERIAL_DRAGONBONE;
  case CRAFT_MAT_LOW_GRADE_HIDE:
  case CRAFT_MAT_MEDIUM_GRADE_HIDE:
  case CRAFT_MAT_HIGH_GRADE_HIDE:
  case CRAFT_MAT_PRISTINE_GRADE_HIDE:
    return MATERIAL_LEATHER;
  case CRAFT_MAT_DRAGONBLOOD:
    return MATERIAL_DRAGONBLOOD;
  case CRAFT_MAT_ASH_WOOD:
    return MATERIAL_ASH;
  case CRAFT_MAT_MAPLE_WOOD:
    return MATERIAL_MAPLE;
  case CRAFT_MAT_MAHAGONY_WOOD:
    return MATERIAL_MAHAGONY;
  case CRAFT_MAT_VALENWOOD:
    return MATERIAL_VALENWOOD;
  case CRAFT_MAT_IRONWOOD:
    return MATERIAL_IRONWOOD;
  case CRAFT_MAT_HEMP:
    return MATERIAL_HEMP;
  case CRAFT_MAT_WOOL:
    return MATERIAL_WOOL;
  case CRAFT_MAT_LINEN:
    return MATERIAL_LINEN;
  case CRAFT_MAT_SATIN:
    return MATERIAL_SATIN;
  case CRAFT_MAT_SILK:
    return MATERIAL_SILK;
  case CRAFT_MAT_ZINC:
    return MATERIAL_ZINC;
  case CRAFT_MAT_COTTON:
    return MATERIAL_COTTON;
  case CRAFT_MAT_BRASS:
    return MATERIAL_BRASS;
  case CRAFT_MAT_FLAX:
    return MATERIAL_FLAX;
  case CRAFT_MAT_BONE:
    return MATERIAL_BONE;
  case CRAFT_MAT_STONE:
    return MATERIAL_STONE;
  default:
    break;
  }
  return MATERIAL_UNDEFINED;
}

/* ---- Legacy skill conversion (Decision 1 of the consolidation plan) ---- */

/* A legacy 1 to 99 skill value converts to a rank: the starter seed and anything below it is
 * rank 0; above it, ceil(value / CRAFT_LEGACY_SKILL_PER_RANK) so an existing gate is never lost
 * (48 becomes 10, 87 becomes 18, 99 becomes 20). */
int craft_legacy_rank_for_skill(int legacy_value)
{
  if (legacy_value <= CRAFT_LEGACY_SKILL_SEED)
    return 0;
  legacy_value = MIN(legacy_value, CRAFT_LEGACY_SKILL_MAX);
  return (legacy_value + CRAFT_LEGACY_SKILL_PER_RANK - 1) / CRAFT_LEGACY_SKILL_PER_RANK;
}

/* The ability a legacy skill id (old 471 to 485 or current 2071 to 2085) converts to, or -1
 * for a legacy skill with no gameplay successor (fast crafter, the five unimplemented
 * crafts). Knitting fills tailoring and, through *second_ability, gathering. */
int craft_legacy_ability_for_skill(int legacy_skill, int *second_ability)
{
  static const struct
  {
    int legacy;
    int ability;
    int second;
  } conversions[] = {
      {CRAFT_LEGACY_ID_MINING, ABILITY_HARVEST_MINING, -1},
      {CRAFT_LEGACY_ID_HUNTING, ABILITY_HARVEST_HUNTING, -1},
      {CRAFT_LEGACY_ID_FORESTING, ABILITY_HARVEST_FORESTRY, -1},
      {CRAFT_LEGACY_ID_KNITTING, ABILITY_CRAFT_TAILORING, ABILITY_HARVEST_GATHERING},
      {CRAFT_LEGACY_ID_CHEMISTRY, ABILITY_CRAFT_ALCHEMY, -1},
      {CRAFT_LEGACY_ID_ARMOR_SMITHING, ABILITY_CRAFT_ARMORSMITHING, -1},
      {CRAFT_LEGACY_ID_WEAPON_SMITHING, ABILITY_CRAFT_WEAPONSMITHING, -1},
      {CRAFT_LEGACY_ID_JEWELRY_MAKING, ABILITY_CRAFT_JEWELCRAFTING, -1},
      {CRAFT_LEGACY_ID_LEATHER_WORKING, ABILITY_CRAFT_LEATHERWORKING, -1},
  };
  size_t i;

  if (second_ability)
    *second_ability = -1;
  if (legacy_skill >= CRAFT_LEGACY_ID_FIRST - CRAFT_LEGACY_ID_OLD_OFFSET &&
      legacy_skill <= CRAFT_LEGACY_ID_LAST - CRAFT_LEGACY_ID_OLD_OFFSET)
    legacy_skill += CRAFT_LEGACY_ID_OLD_OFFSET;
  for (i = 0; i < sizeof(conversions) / sizeof(conversions[0]); i++)
  {
    if (conversions[i].legacy == legacy_skill)
    {
      if (second_ability)
        *second_ability = conversions[i].second;
      return conversions[i].ability;
    }
  }
  return -1;
}

/* Gates written in legacy 1 to 99 units read this: rank times the divisor, floored at the old
 * seed so a fresh character keeps the level-1 creation and minimum-skill-1 node access it had. */
int craft_legacy_skill_equivalent(struct char_data *ch, int ability)
{
  if (!ch || ability < START_CRAFT_ABILITIES || ability > END_HARVEST_ABILITIES)
    return CRAFT_LEGACY_SKILL_SEED;
  return MAX(CRAFT_LEGACY_SKILL_SEED,
             get_craft_skill_value(ch, ability) * CRAFT_LEGACY_SKILL_PER_RANK);
}

/* The value a character's legacy slots started at. A character without a birth time is judged by
 * the current seed. */
static int craft_legacy_seed_for(struct char_data *ch)
{
  int legacy;

  if (ch->player.time.birth <= 0 || ch->player.time.birth >= CRAFT_LEGACY_SEED_2015_FROM)
    return CRAFT_LEGACY_SKILL_SEED;
  if (ch->player.time.birth < CRAFT_LEGACY_SEED_2013_FROM)
    return CRAFT_LEGACY_SKILL_SEED_2012;
  for (legacy = CRAFT_LEGACY_ID_FIRST; legacy <= CRAFT_LEGACY_ID_FAST_CRAFTER; legacy++)
    if (GET_SKILL(ch, legacy) < CRAFT_LEGACY_SKILL_SEED_2013)
      return CRAFT_LEGACY_SKILL_SEED_2012;
  return CRAFT_LEGACY_SKILL_SEED_2013;
}

/* Raise one ability to at least the converted rank and return the ranks newly granted above
 * paid_from, the rank the character had without earning it. */
static int craft_migrate_ability(struct char_data *ch, int ability, int converted_rank,
                                 int paid_from)
{
  int old_rank, new_rank, old_exp, new_exp;

  old_exp = GET_CRAFT_SKILL_EXP(ch, ability);
  old_rank = MAX(get_craft_skill_value(ch, ability), craft_skill_rank_for_exp(ch, old_exp));
  new_rank = MAX(old_rank, converted_rank);
  new_exp = MAX(old_exp, craft_skill_level_exp(ch, new_rank));
  if (new_rank != get_craft_skill_value(ch, ability))
    SET_ABILITY(ch, ability, new_rank);
  GET_CRAFT_SKILL_EXP(ch, ability) = new_exp;
  if (new_rank != old_rank || new_exp != old_exp)
    log("CRAFT: %s: %s rank %d (exp %d) -> rank %d (exp %d)", GET_NAME(ch), ability_names[ability],
        old_rank, old_exp, new_rank, new_exp);
  return MAX(0, new_rank - MAX(old_rank, paid_from));
}

/* CrMg stage 1: convert the nine mapped legacy skills to abilities. Every converted rank keeps
 * its gate, but talent points are paid only for ranks earned above the character's seed
 * (knitting pays the larger of its two grants once) plus fast crafter above the seed divided by
 * the divisor as compensation. A value over the use cap of 99 came from the immortal grant and
 * pays nothing. Returns true when the stage ran, whether or not any value changed; the caller
 * persists the marker with the results. */
bool craft_migrate_legacy_skills(struct char_data *ch)
{
  int legacy, value, rank, ability, second, granted, points = 0, fast, seed, paid_from;

  if (!ch || IS_NPC(ch) || !ch->player_specials ||
      GET_CRAFT_MIGRATION(ch) >= CRAFT_MIGRATION_SKILLS)
    return false;
  seed = craft_legacy_seed_for(ch);
  for (legacy = CRAFT_LEGACY_ID_FIRST; legacy <= CRAFT_LEGACY_ID_LAST; legacy++)
  {
    ability = craft_legacy_ability_for_skill(legacy, &second);
    if (ability < 0)
      continue;
    value = GET_SKILL(ch, legacy);
    rank = craft_legacy_rank_for_skill(value);
    paid_from = value > CRAFT_LEGACY_SKILL_MAX ? rank : craft_legacy_rank_for_skill(seed);
    granted = craft_migrate_ability(ch, ability, rank, paid_from);
    if (second >= 0)
      granted = MAX(granted, craft_migrate_ability(ch, second, rank, paid_from));
    points += granted;
  }
  fast = GET_SKILL(ch, CRAFT_LEGACY_ID_FAST_CRAFTER);
  if (fast > seed && fast <= CRAFT_LEGACY_SKILL_MAX)
    points += fast / CRAFT_LEGACY_SKILL_PER_RANK - seed / CRAFT_LEGACY_SKILL_PER_RANK;
  if (points > 0)
  {
    GET_TALENT_POINTS(ch) += points;
    log("CRAFT: %s: %d talent point%s granted by legacy skill conversion", GET_NAME(ch), points,
        points == 1 ? "" : "s");
  }
  GET_CRAFT_MIGRATION(ch) = CRAFT_MIGRATION_SKILLS;
  return true;
}

/* CrMg stage 2: settle a room-370 supply order (consolidation Decision 8). A completed,
 * unclaimed order pays its saved gold, quest points, and experience once through the award
 * helpers; an unfinished order refunds the material units its completed installments consumed
 * ((AUTOCQUEST_MAKENUM - remaining) * SUPPLYORDER_MATS) into the balance of its material. A
 * settlement the destination cannot accept keeps its record and does not advance the stage.
 * Returns true when the stage advanced. */
bool craft_settle_legacy_supply_order(struct char_data *ch)
{
  char note[MAX_INPUT_LENGTH];
  int remaining, units, material;

  if (!ch || IS_NPC(ch) || !ch->player_specials ||
      GET_CRAFT_MIGRATION(ch) >= CRAFT_MIGRATION_ORDERS)
    return false;
  if (GET_CRAFT_MIGRATION(ch) < CRAFT_MIGRATION_SKILLS)
    return false; /* stages run in order */
  if (GET_AUTOCQUEST_VNUM(ch) == 0)
  {
    GET_CRAFT_MIGRATION(ch) = CRAFT_MIGRATION_ORDERS;
    return true;
  }
  remaining = GET_AUTOCQUEST_MAKENUM(ch);
  if (remaining <= 0)
  {
    /* Completed and unclaimed: the saved rewards, once, if they fit. */
    if ((long)GET_AUTOCQUEST_GOLD(ch) > award_capacity(ch, AWARD_GOLD))
    {
      log("CRAFT: %s: legacy supply order reward of %u gold exceeds capacity; kept for review",
          GET_NAME(ch), GET_AUTOCQUEST_GOLD(ch));
      return false;
    }
    award_quest_points(ch, GET_AUTOCQUEST_QP(ch));
    award_gold(ch, (int)GET_AUTOCQUEST_GOLD(ch));
    award_points(ch, AWARD_EXPERIENCE, (long)GET_AUTOCQUEST_EXP(ch));
    snprintf(note, sizeof(note),
             "Your completed supply order for %s has been settled: %d reputation points, %u "
             "gold, and %u experience points.\r\n",
             GET_AUTOCQUEST_DESC(ch) ? GET_AUTOCQUEST_DESC(ch) : "the guild", GET_AUTOCQUEST_QP(ch),
             GET_AUTOCQUEST_GOLD(ch), GET_AUTOCQUEST_EXP(ch));
    log("CRAFT: %s: settled completed legacy supply order (%u gold, %d qp, %u exp)", GET_NAME(ch),
        GET_AUTOCQUEST_GOLD(ch), GET_AUTOCQUEST_QP(ch), GET_AUTOCQUEST_EXP(ch));
  }
  else
  {
    units = (AUTOCQUEST_MAKENUM - MIN(AUTOCQUEST_MAKENUM, remaining)) * SUPPLYORDER_MATS;
    material = obj_material_to_craft_material(GET_AUTOCQUEST_MATERIAL(ch));
    if (units > 0 && (material <= CRAFT_MAT_NONE || material >= NUM_CRAFT_MATS))
    {
      log("CRAFT: %s: legacy supply order material %d has no balance; kept for review",
          GET_NAME(ch), GET_AUTOCQUEST_MATERIAL(ch));
      return false;
    }
    if (units > 0 && !craft_balance_add(ch, material, units))
    {
      log("CRAFT: %s: legacy supply order refund of %d %s does not fit; kept for review",
          GET_NAME(ch), units, crafting_materials[material]);
      return false;
    }
    if (units > 0 && material > CRAFT_MAT_NONE && material < NUM_CRAFT_MATS)
      snprintf(note, sizeof(note),
               "The old supply-order office has closed. Your unfinished order for %s is "
               "cancelled and the %d units of %s you had worked into it are back in your "
               "crafting materials. New orders come from 'supplyorder'.\r\n",
               GET_AUTOCQUEST_DESC(ch) ? GET_AUTOCQUEST_DESC(ch) : "the guild", units,
               crafting_materials[material]);
    else
      snprintf(note, sizeof(note),
               "The old supply-order office has closed. Your order for %s is cancelled; "
               "new orders come from 'supplyorder'.\r\n",
               GET_AUTOCQUEST_DESC(ch) ? GET_AUTOCQUEST_DESC(ch) : "the guild");
    log("CRAFT: %s: cancelled unfinished legacy supply order, refunded %d units", GET_NAME(ch),
        units);
  }
  reset_acraft(ch);
  if (ch->player_specials->craft_settlement_note)
    free(ch->player_specials->craft_settlement_note);
  ch->player_specials->craft_settlement_note = strdup(note);
  GET_CRAFT_MIGRATION(ch) = CRAFT_MIGRATION_ORDERS;
  return true;
}

/* CrMg stage 3: convert old wilderness holdings (consolidation Decision 10) through the frozen
 * pre-merge mapping: material records by wilderness_harvest_material(), mote records by
 * wilderness_harvest_mote() at quantity times quality. Additions are aggregated per
 * destination and checked for capacity before anything is credited; invalid or overflowing
 * data keeps every record and leaves the stage unadvanced. No experience is earned. */
/* A crafting migration that ran at load is published with its marker before play, and the
 * settlement note is delivered once. A failed save leaves the old file intact and the flag set,
 * so the next save retries; reloading from the old file simply converts again from the same
 * inputs. Returns whether an unsaved migration is now on disk (or none was pending). */
bool craft_publish_migration_on_entry(struct char_data *ch)
{
  bool published = true;

  if (!ch || IS_NPC(ch) || !ch->player_specials)
    return true;
  if (ch->player_specials->craft_migration_unsaved && !save_char_checked(ch, 0))
  {
    log("SYSERR: Crafting migration for %s could not be published at entry; will retry on save.",
        GET_NAME(ch));
    published = false;
  }
  if (ch->player_specials->craft_settlement_note)
  {
    send_to_char(ch, "%s", ch->player_specials->craft_settlement_note);
    free(ch->player_specials->craft_settlement_note);
    ch->player_specials->craft_settlement_note = NULL;
  }
  return published;
}

bool craft_migrate_wilderness_holdings(struct char_data *ch)
{
  int material_needs[NUM_CRAFT_MATS] = {0};
  int mote_needs[NUM_CRAFT_MOTES] = {0};
  struct material_storage *record;
  int i, material, mote, amount, moved = 0;

  if (!ch || IS_NPC(ch) || !ch->player_specials ||
      GET_CRAFT_MIGRATION(ch) >= CRAFT_MIGRATION_HOLDINGS)
    return false;
  if (GET_CRAFT_MIGRATION(ch) < CRAFT_MIGRATION_ORDERS)
    return false; /* stages run in order */
  for (i = 0; i < MAX_STORED_MATERIALS; i++)
  {
    record = &ch->player_specials->saved.stored_materials[i];
    if (record->quantity <= 0)
      continue;
    if (!validate_material_data(record->category, record->subtype, record->quality))
    {
      log("CRAFT: %s: old wilderness record %d (%d/%d/%d x%d) is invalid; holdings kept",
          GET_NAME(ch), i, record->category, record->subtype, record->quality, record->quantity);
      return false;
    }
    material = wilderness_harvest_material(record->category, record->subtype, record->quality);
    if (material != CRAFT_MAT_NONE)
    {
      if (material_needs[material] > INT_MAX - record->quantity)
      {
        log("CRAFT: %s: old wilderness holdings overflow %s; holdings kept", GET_NAME(ch),
            crafting_materials[material]);
        return false;
      }
      material_needs[material] += record->quantity;
      continue;
    }
    mote = wilderness_harvest_mote(record->category, record->subtype);
    if (mote <= CRAFTING_MOTE_NONE || record->quantity > INT_MAX / record->quality)
    {
      log("CRAFT: %s: old wilderness record %d (%d/%d/%d x%d) has no destination; holdings "
          "kept",
          GET_NAME(ch), i, record->category, record->subtype, record->quality, record->quantity);
      return false;
    }
    amount = record->quantity * record->quality;
    if (mote_needs[mote] > INT_MAX - amount)
    {
      log("CRAFT: %s: old wilderness holdings overflow %s motes; holdings kept", GET_NAME(ch),
          crafting_motes[mote]);
      return false;
    }
    mote_needs[mote] += amount;
  }
  for (material = 1; material < NUM_CRAFT_MATS; material++)
    if (material_needs[material] > 0 &&
        !craft_balance_can_add(ch, material, material_needs[material]))
    {
      log("CRAFT: %s: %d %s from old wilderness holdings does not fit; holdings kept", GET_NAME(ch),
          material_needs[material], crafting_materials[material]);
      return false;
    }
  for (mote = 1; mote < NUM_CRAFT_MOTES; mote++)
    if (mote_needs[mote] > 0 && !craft_mote_can_add(ch, mote, mote_needs[mote]))
    {
      log("CRAFT: %s: %d %s motes from old wilderness holdings do not fit; holdings kept",
          GET_NAME(ch), mote_needs[mote], crafting_motes[mote]);
      return false;
    }
  for (material = 1; material < NUM_CRAFT_MATS; material++)
    if (material_needs[material] > 0 && craft_balance_add(ch, material, material_needs[material]))
      moved += material_needs[material];
  for (mote = 1; mote < NUM_CRAFT_MOTES; mote++)
    if (mote_needs[mote] > 0 && craft_mote_add(ch, mote, mote_needs[mote]))
      moved += mote_needs[mote];
  memset(ch->player_specials->saved.stored_materials, 0,
         sizeof(ch->player_specials->saved.stored_materials));
  ch->player_specials->saved.stored_material_count = 0;
  if (moved > 0)
    log("CRAFT: %s: moved %d units from old wilderness holdings into the crafting balances",
        GET_NAME(ch), moved);
  GET_CRAFT_MIGRATION(ch) = CRAFT_MIGRATION_HOLDINGS;
  return true;
}

/* The legacy kit timers ran base_ticks six-second ticks minus a fast-crafter bonus. Fast
 * crafter is now the rapid talents, which are measured in seconds; convert and clamp to at
 * least one tick before the caller divides back into ticks. */
int craft_legacy_kit_seconds(struct char_data *ch, int ability, int base_ticks)
{
  int seconds = base_ticks * 6 - get_rapid_talent_bonus(ch, ability);

  return MAX(6, seconds);
}

/* The one craft experience award for a completed operation on an object of this level. */
int craft_operation_exp(int object_level)
{
  return MAX(CREATE_BASE_EXP, MAX(0, object_level) * CREATE_BASE_EXP);
}

/* Legacy node and shop prototypes whose object material does not name their balance. An entry
 * with CRAFT_MAT_NONE is explicitly not storable: the lookup stops there instead of falling
 * through to the generic material (fossil eggs would otherwise store as stone). */
static const struct
{
  obj_vnum vnum;
  int material;
} craft_prototype_materials[] = {
    {WOOD_MATERIAL, CRAFT_MAT_ASH_WOOD},
    {ALDERWOOD_MATERIAL, CRAFT_MAT_ASH_WOOD},
    {YEW_MATERIAL, CRAFT_MAT_MAPLE_WOOD},
    {OAK_MATERIAL, CRAFT_MAT_MAHAGONY_WOOD},
    {DARKWOOD_MATERIAL, CRAFT_MAT_IRONWOOD},
    {LEATHER_MQ_MATERIAL, CRAFT_MAT_MEDIUM_GRADE_HIDE},
    {LEATHER_HQ_MATERIAL, CRAFT_MAT_HIGH_GRADE_HIDE},
    {VELVET_MATERIAL, CRAFT_MAT_COTTON},
    {BURLAP_MATERIAL, CRAFT_MAT_HEMP},
    {FOS_BIRD_MATERIAL, CRAFT_MAT_NONE},
    {FOS_WYVERN_MATERIAL, CRAFT_MAT_NONE},
    {FOS_DRAGON_MATERIAL, CRAFT_MAT_NONE},
    {FOS_LIZARD_MATERIAL, CRAFT_MAT_NONE},
};

/* The balance a legacy prototype stores as. Returns true when the prototype has an explicit
 * entry, with *material set to its balance or CRAFT_MAT_NONE for a non-storable object. */
bool craft_material_for_prototype(obj_vnum vnum, int *material)
{
  size_t i;

  for (i = 0; i < sizeof(craft_prototype_materials) / sizeof(craft_prototype_materials[0]); i++)
  {
    if (craft_prototype_materials[i].vnum == vnum)
    {
      if (material)
        *material = craft_prototype_materials[i].material;
      return true;
    }
  }
  return false;
}

/* The crafting material a material object is stored as. The prototype table above is consulted
 * first. Unstored bundles record their material in value 1, since several hide grades share one
 * object material; other material objects convert their object material. */
int craft_material_from_object(struct obj_data *obj)
{
  int craft_material;

  if (!obj)
    return CRAFT_MAT_NONE;
  if (craft_material_for_prototype(GET_OBJ_VNUM(obj), &craft_material))
    return craft_material;
  craft_material = GET_OBJ_VAL(obj, 1);
  if (craft_material <= CRAFT_MAT_NONE || craft_material >= NUM_CRAFT_MATS ||
      craft_material_to_obj_material(craft_material) != GET_OBJ_MATERIAL(obj))
    craft_material = obj_material_to_craft_material(GET_OBJ_MATERIAL(obj));
  return craft_material;
}

/* Checked balance credits. Every writer that adds to a material or mote balance goes through
 * these so an invalid id, a non-positive quantity, a corrupt balance, or overflow is refused
 * before any source state (an object, a node charge, a project allocation) is spent. */
bool craft_balance_can_add(struct char_data *ch, int material, int quantity)
{
  if (!ch || IS_NPC(ch) || !ch->player_specials || quantity <= 0)
    return false;
  if (material <= CRAFT_MAT_NONE || material >= NUM_CRAFT_MATS)
    return false;
  return GET_CRAFT_MAT(ch, material) >= 0 && GET_CRAFT_MAT(ch, material) <= INT_MAX - quantity;
}

bool craft_balance_add(struct char_data *ch, int material, int quantity)
{
  if (!craft_balance_can_add(ch, material, quantity))
    return false;
  GET_CRAFT_MAT(ch, material) += quantity;
  return true;
}

bool craft_mote_can_add(struct char_data *ch, int mote, int quantity)
{
  if (!ch || IS_NPC(ch) || !ch->player_specials || quantity <= 0)
    return false;
  if (mote <= CRAFTING_MOTE_NONE || mote >= NUM_CRAFT_MOTES)
    return false;
  return GET_CRAFT_MOTES(ch, mote) >= 0 && GET_CRAFT_MOTES(ch, mote) <= INT_MAX - quantity;
}

bool craft_mote_add(struct char_data *ch, int mote, int quantity)
{
  if (!craft_mote_can_add(ch, mote, quantity))
    return false;
  GET_CRAFT_MOTES(ch, mote) += quantity;
  return true;
}

struct obj_data *setup_craft_weapon(struct char_data *ch, int w_type)
{
  struct obj_data *obj;
  int dc = 0;

  if ((obj = read_object(WEAPON_PROTO, VIRTUAL)) == NULL)
  {
    return NULL;
  }

  // set up default values for the weapon type
  set_weapon_object(obj, w_type);

  // set descriptions
  set_craft_item_descs(ch, obj);

  // set obj affects
  set_craft_item_affects(ch, obj);

  // set enhancement bonus
  GET_OBJ_VAL(obj, 4) = GET_CRAFT(ch).enhancement;

  // set obj flags
  set_craft_item_flags(ch, obj);

  // set the obj material to the main craft material used
  GET_OBJ_MATERIAL(obj) = craft_material_to_obj_material(
      GET_CRAFT(ch).materials[crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                                  .materials[0][GET_CRAFT(ch).craft_variant][0]][0]);

  GET_CRAFT(ch).obj_level = MAX(1, GET_OBJ_LEVEL(obj) = get_craft_obj_level(obj, ch));

  dc = (CREATE_BASE_DC + GET_OBJ_LEVEL(obj) - GET_CRAFT(ch).level_adjust);

  GET_CRAFT(ch).skill_type = get_craft_project_skill(ch);
  GET_CRAFT(ch).dc = dc;

  return obj;
}

struct obj_data *setup_craft_armor(struct char_data *ch, int a_type)
{
  struct obj_data *obj;
  int dc = 0;

  if ((obj = read_object(ARMOR_PROTO, VIRTUAL)) == NULL)
  {
    return NULL;
  }

  // set up default values for the weapon type
  set_armor_object(obj, a_type);

  // set descriptions
  set_craft_item_descs(ch, obj);

  // set obj affects
  set_craft_item_affects(ch, obj);

  // set enhancement bonus
  GET_OBJ_VAL(obj, 4) = GET_CRAFT(ch).enhancement;

  // set obj flags
  set_craft_item_flags(ch, obj);

  // set the obj material to the main craft material used
  // GET_OBJ_MATERIAL(obj) = craft_material_to_obj_material(GET_CRAFT(ch).materials[0][0]);
  GET_OBJ_MATERIAL(obj) = craft_material_to_obj_material(
      GET_CRAFT(ch).materials[crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                                  .materials[0][GET_CRAFT(ch).craft_variant][0]][0]);

  GET_CRAFT(ch).obj_level = MAX(1, GET_OBJ_LEVEL(obj) = get_craft_obj_level(obj, ch));

  dc = (CREATE_BASE_DC + GET_OBJ_LEVEL(obj) - GET_CRAFT(ch).level_adjust);

  GET_CRAFT(ch).skill_type = get_craft_project_skill(ch);
  GET_CRAFT(ch).dc = dc;

  return obj;
}

void set_craft_instrument_object(struct obj_data *obj, struct char_data *ch)
{
  int wear_inc;

  GET_OBJ_TYPE(obj) = ITEM_INSTRUMENT;

  GET_OBJ_VAL(obj, INSTRUMENT_VALUE_TYPE) =
      craft_instrument_type_to_actual(GET_CRAFT(ch).crafting_specific);
  GET_OBJ_VAL(obj, INSTRUMENT_VALUE_DIFFICULTY_REDUCTION) = GET_CRAFT(ch).instrument_quality;
  GET_OBJ_VAL(obj, INSTRUMENT_VALUE_EFFECTIVENESS) = GET_CRAFT(ch).instrument_effectiveness;
  GET_OBJ_VAL(obj, INSTRUMENT_VALUE_BREAKABILITY) = GET_CRAFT(ch).instrument_breakability;

  /* for convenience we are going to go ahead and set some other values */
  GET_OBJ_COST(obj) = 100;
  GET_OBJ_WEIGHT(obj) = 1;

  /* going to go ahead and reset all the bits off */
  for (wear_inc = 0; wear_inc < NUM_ITEM_WEARS; wear_inc++)
  {
    REMOVE_BIT_AR(GET_OBJ_WEAR(obj), wear_inc);
  }

  /* now set take bit */
  TOGGLE_BIT_AR(GET_OBJ_WEAR(obj), ITEM_WEAR_TAKE);
  TOGGLE_BIT_AR(GET_OBJ_WEAR(obj), ITEM_WEAR_INSTRUMENT);
}

/**
 * @brief Converts a given instrument type to its actual representation.
 *
 * This function takes an integer representing an instrument type and
 * returns the corresponding actual instrument value. The mapping of
 * types to actual values is defined within the function.
 *
 * @param type An integer representing the instrument type to be converted.
 * @return An integer representing the actual instrument value.
 */
int craft_instrument_type_to_actual(int type)
{
  switch (type)
  {
  case CRAFT_INSTRUMENT_LYRE:
    return INSTRUMENT_LYRE;
  case CRAFT_INSTRUMENT_FLUTE:
    return INSTRUMENT_FLUTE;
  case CRAFT_INSTRUMENT_HARP:
    return INSTRUMENT_HARP;
  case CRAFT_INSTRUMENT_DRUM:
    return INSTRUMENT_DRUM;
  case CRAFT_INSTRUMENT_HORN:
    return INSTRUMENT_HORN;
  case CRAFT_INSTRUMENT_MANDOLIN:
    return INSTRUMENT_MANDOLIN;
  default:
    break;
  }
  return INSTRUMENT_LYRE; // default to lyre if not found
}

struct obj_data *setup_craft_instrument(struct char_data *ch, int a_type __attribute__((unused)))
{
  struct obj_data *obj;
  int dc = 0;

  if ((obj = read_object(INSTRUMENT_PROTO, VIRTUAL)) == NULL)
  {
    return NULL;
  }

  // set up default values for the weapon type
  set_craft_instrument_object(obj, ch);

  // set descriptions
  set_craft_item_descs(ch, obj);

  // set obj affects
  set_craft_item_affects(ch, obj);

  // set obj flags
  set_craft_item_flags(ch, obj);

  // set the obj material to the main craft material used
  // GET_OBJ_MATERIAL(obj) = craft_material_to_obj_material(GET_CRAFT(ch).materials[0][0]);
  GET_OBJ_MATERIAL(obj) = craft_material_to_obj_material(
      GET_CRAFT(ch).materials[crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                                  .materials[0][GET_CRAFT(ch).craft_variant][0]][0]);

  GET_CRAFT(ch).obj_level = MAX(1, GET_OBJ_LEVEL(obj) = (get_craft_obj_level(obj, ch) +
                                                         get_crafting_instrument_dc_modifier(ch)));

  dc = (CREATE_BASE_DC + GET_OBJ_LEVEL(obj) - GET_CRAFT(ch).level_adjust);

  GET_CRAFT(ch).skill_type = get_craft_project_skill(ch);
  GET_CRAFT(ch).dc = dc;

  return obj;
}

struct obj_data *setup_craft_misc(struct char_data *ch, int vnum)
{
  struct obj_data *obj;
  int dc = 0;

  if ((obj = read_object(vnum, VIRTUAL)) == NULL)
  {
    return NULL;
  }

  // set descriptions
  set_craft_item_descs(ch, obj);

  // set obj affects
  set_craft_item_affects(ch, obj);

  // set obj flags
  set_craft_item_flags(ch, obj);

  // set the obj material to the main craft material used
  // GET_OBJ_MATERIAL(obj) = craft_material_to_obj_material(GET_CRAFT(ch).materials[0][0]);
  GET_OBJ_MATERIAL(obj) = craft_material_to_obj_material(
      GET_CRAFT(ch).materials[crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                                  .materials[0][GET_CRAFT(ch).craft_variant][0]][0]);

  GET_CRAFT(ch).obj_level = MAX(1, GET_OBJ_LEVEL(obj) = get_craft_obj_level(obj, ch));

  dc = (CREATE_BASE_DC + GET_OBJ_LEVEL(obj) - GET_CRAFT(ch).level_adjust);

  GET_CRAFT(ch).skill_type = get_craft_project_skill(ch);
  GET_CRAFT(ch).dc = dc;

  return obj;
}

int craft_misc_spec_to_vnum(int s_type)
{
  int vnum = 0;

  switch (s_type)
  {
  case CRAFT_JEWELRY_BRACELET:
    vnum = WRIST_MOLD;
    break;
  case CRAFT_JEWELRY_EARRING:
    vnum = EARS_MOLD;
    break;
  case CRAFT_JEWELRY_GLASSES:
    vnum = EYES_MOLD;
    break;
  case CRAFT_JEWELRY_NECKLACE:
    vnum = NECKLACE_MOLD;
    break;
  case CRAFT_JEWELRY_RING:
    vnum = RING_MOLD;
    break;
  case CRAFT_MISC_BELT:
    vnum = BELT_MOLD;
    break;
  case CRAFT_MISC_BOOTS:
    vnum = BOOTS_MOLD;
    break;
  case CRAFT_MISC_CLOAK:
    vnum = CLOAK_MOLD;
    break;
  case CRAFT_MISC_GLOVES:
    vnum = GLOVES_MOLD;
    break;
  case CRAFT_MISC_MASK:
    vnum = FACE_MOLD;
    break;
  case CRAFT_MISC_SHOULDERS:
    vnum = SHOULDERS_MOLD;
    break;
  case CRAFT_MISC_ANKLET:
    vnum = ANKLET_MOLD;
    break;
    break;
  default:
    break;
  }
  return vnum;
}

/* Process critical success on crafting - 5% base chance, can chain */
void process_craft_critical_success(struct char_data *ch, struct obj_data *obj)
{
  int crit_count = 0;
  int i, bonus_increases = 0;
  bool had_increase = FALSE;
  int total_bonuses = 0;
  int bonus_indices[MAX_OBJ_AFFECT];
  bool has_enhancement = FALSE;

  /* Check for weapon or armor with enhancement bonus */
  if (GET_OBJ_TYPE(obj) == ITEM_WEAPON || GET_OBJ_TYPE(obj) == ITEM_ARMOR)
  {
    if (GET_OBJ_VAL(obj, 4) > 0)
      has_enhancement = TRUE;
  }

  /* Count total bonuses and store their indices */
  for (i = 0; i < MAX_OBJ_AFFECT; i++)
  {
    if (obj->affected[i].location != APPLY_NONE)
    {
      bonus_indices[total_bonuses] = i;
      total_bonuses++;
    }
  }

  /* If there are no bonuses and no enhancement, nothing to improve */
  if (total_bonuses == 0 && !has_enhancement)
    return;

  /* Keep rolling for crits until we fail - 5% chance each time */
  while (rand_number(1, 100) <= 5)
  {
    crit_count++;
    bonus_increases = 0;
    had_increase = FALSE;

    /* Process enhancement bonus for weapons/armor (25% chance) */
    if (has_enhancement && rand_number(1, 100) <= 25)
    {
      GET_OBJ_VAL(obj, 4)++;
      bonus_increases++;
      had_increase = TRUE;
    }

    /* Process each bonus with 25% chance to increase */
    for (i = 0; i < total_bonuses; i++)
    {
      int idx = bonus_indices[i];
      if (rand_number(1, 100) <= 25)
      {
        int increase = 1;

        /* Universal bonuses increase by 1, others by 2 */
        if (obj->affected[idx].bonus_type != BONUS_TYPE_UNIVERSAL)
          increase = 2;

        obj->affected[idx].modifier += increase;
        bonus_increases++;
        had_increase = TRUE;
      }
    }

    /* Guarantee at least one bonus increases if we didn't get any */
    if (!had_increase)
    {
      /* Prefer enhancement bonus if available, otherwise pick random bonus */
      if (has_enhancement)
      {
        GET_OBJ_VAL(obj, 4)++;
      }
      else if (total_bonuses > 0)
      {
        int random_idx = bonus_indices[rand_number(0, total_bonuses - 1)];
        int increase = 1;

        if (obj->affected[random_idx].bonus_type != BONUS_TYPE_UNIVERSAL)
          increase = 2;

        obj->affected[random_idx].modifier += increase;
      }
    }

    /* Announce the critical success */
    if (crit_count == 1)
      send_to_char(ch, "\tY**CRITICAL SUCCESS!**\tn The item's properties have been enhanced!\r\n");
    else
      send_to_char(ch, "\tY**CRITICAL SUCCESS x%d!**\tn Another enhancement applied!\r\n",
                   crit_count);
  }
  (void)bonus_increases;
}

static void create_craft_project_item(struct char_data *ch)
{
  struct obj_data *obj;
  int skill, dc;

  /* The project may have changed since it started; only a fully paid project yields an item. */
  if (!is_craft_ready(ch, FALSE))
  {
    send_to_char(ch, "Your project is no longer complete, so nothing was made. Type 'craft check' "
                     "to see what is missing.\r\n");
    return;
  }

  if ((obj = setup_craft_project_object(ch)) == NULL)
  {
    log("SYSERR: craft_create_complete could not build the project object");
    return;
  }

  skill = GET_CRAFT(ch).skill_type;
  dc = GET_CRAFT(ch).dc + get_craft_level_adjust_dc_change(GET_CRAFT(ch).level_adjust);

  /* skill check to determine success or failure */
  if (!create_craft_skill_check(ch, obj, skill, "craft", CREATE_BASE_EXP / 2, dc, CR_RESET_ITEM))
  {
    extract_obj(obj);
    return;
  }

  gain_craft_exp(ch, MAX(CREATE_BASE_EXP, GET_OBJ_LEVEL(obj) * CREATE_BASE_EXP), skill, TRUE);

  /* Check for critical success before giving to player */
  process_craft_critical_success(ch, obj);

  /* Return any materials saved by efficient crafting talent */
  return_efficient_saved_materials(ch);

  send_to_char(ch, "You've created %s!\r\n", obj->short_description);
  obj_to_char(obj, ch);
  craft_reset_sections(ch, CR_RESET_ITEM, FALSE, FALSE);
}

void craft_create_complete(struct char_data *ch)
{
  create_craft_project_item(ch);
  act("$n finishes crafting.", FALSE, ch, 0, 0, TO_ROOM);
}

static void check_current_craft(struct char_data *ch, bool verbose)
{
  if (!is_craft_ready(ch, verbose))
  {
    send_to_char(ch,
                 "\tRThis craft is not yet ready to begin. Please fix the above errors.\tn\r\n");
  }
  else
  {
    send_to_char(ch, "\tGThis craft is ready to begin, though you still may want to add more to "
                     "it. Type 'craft start' to begin crafting.\tn\r\n");
  }
}

void set_crafting_variant(struct char_data *ch, char *arg2)
{
  int i = 0, j = 0, variant = 0, recipe = 0;
  bool found = FALSE;
  char materials[200];
  char mat_one[60], mat_two[60], mat_three[60];

  if (GET_CRAFT(ch).craft_variant != -1)
  {
    send_to_char(ch, "You've already set a variant type. To change it you must reset the crafting "
                     "project with: craft reset.\r\n");
    return;
  }

  if (GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_NONE)
  {
    send_to_char(ch, "You need to set the item type first with 'craft itemtype'.\r\n");
    return;
  }

  if (GET_CRAFT(ch).crafting_specific == 0)
  {
    send_to_char(ch, "You need to set the item specific type first with 'craft specifictype'.\r\n");
    return;
  }

  if (!*arg2)
  {
    send_to_char(ch, "You can select from the following variants:\r\n");
    for (i = 0; i < NUM_CRAFTING_RECIPES; i++)
    {
      if (crafting_recipes[i].object_type ==
              craft_recipe_by_type(GET_CRAFT(ch).crafting_item_type) &&
          (crafting_recipes[i].practical_type == GET_CRAFT(ch).crafting_specific))
      {
        for (j = 0; j < NUM_CRAFT_VARIANTS; j++)
        {
          if (crafting_recipes[i].materials[0][j][0] == 0)
            continue;
          snprintf(mat_one, sizeof(mat_one), "\tn");
          snprintf(mat_two, sizeof(mat_two), "\tn");
          snprintf(mat_three, sizeof(mat_three), "\tn");
          if (crafting_recipes[i].materials[0][j][0] > 0)
            snprintf(mat_one, sizeof(mat_one), "%d unit%s of %s",
                     crafting_recipes[i].materials[0][j][1],
                     crafting_recipes[i].materials[0][j][1] > 1 ? "s" : "",
                     crafting_material_groups[crafting_recipes[i].materials[0][j][0]]);
          if (crafting_recipes[i].materials[1][j][0] > 0)
            snprintf(mat_two, sizeof(mat_two), ", %d unit%s of %s",
                     crafting_recipes[i].materials[1][j][1],
                     crafting_recipes[i].materials[1][j][1] > 1 ? "s" : "",
                     crafting_material_groups[crafting_recipes[i].materials[1][j][0]]);
          if (crafting_recipes[i].materials[2][j][0] > 0)
            snprintf(mat_three, sizeof(mat_three), ", %d unit%s of %s",
                     crafting_recipes[i].materials[2][j][1],
                     crafting_recipes[i].materials[2][j][1] > 1 ? "s" : "",
                     crafting_material_groups[crafting_recipes[i].materials[2][j][0]]);
          snprintf(materials, sizeof(materials), "%s%s%s", mat_one, mat_two, mat_three);
          send_to_char(ch, "%-30s : %s\r\n", crafting_recipes[i].variant_descriptions[j],
                       materials);
        }
      }
    }
  }
  else
  {
    for (i = 0; i < NUM_CRAFTING_RECIPES; i++)
    {
      if (crafting_recipes[i].object_type ==
              craft_recipe_by_type(GET_CRAFT(ch).crafting_item_type) &&
          (crafting_recipes[i].practical_type == GET_CRAFT(ch).crafting_specific))
      {
        for (j = 0; j < NUM_CRAFT_VARIANTS; j++)
        {
          if (crafting_recipes[i].materials[0][j][0] == 0)
            continue;
          if (is_abbrev(arg2, crafting_recipes[i].variant_descriptions[j]))
          {
            variant = j;
            recipe = i;
            found = TRUE;
            break;
          }
        }
        if (found)
          break;
      }
    }
    if (!found)
    {
      send_to_char(
          ch,
          "That is not a valid variant type. Enter 'craft variant' by itself to see options.\r\n");
      return;
    }
    GET_CRAFT(ch).craft_variant = variant;
    GET_CRAFT(ch).crafting_recipe = recipe;
    send_to_char(ch, "You have chosen '%s' as the variant type for your craft.\r\n",
                 crafting_recipes[recipe].variant_descriptions[variant]);
    /* Free old strings before allocating new ones to prevent memory leaks */
    if (GET_CRAFT(ch).keywords)
      free(GET_CRAFT(ch).keywords);
    if (GET_CRAFT(ch).short_description)
      free(GET_CRAFT(ch).short_description);
    if (GET_CRAFT(ch).room_description)
      free(GET_CRAFT(ch).room_description);
    if (GET_CRAFT(ch).ex_description)
      free(GET_CRAFT(ch).ex_description);
    GET_CRAFT(ch).keywords = strdup("not set");
    GET_CRAFT(ch).short_description = strdup("not set");
    GET_CRAFT(ch).room_description = strdup("not set");
    GET_CRAFT(ch).ex_description = NULL;
    return;
  }
}

void set_crafting_materials(struct char_data *ch, const char *arg2)
{
  if (!*arg2)
  {
    send_to_char(ch, "You need to specify the material transaction and type. Eg. craft materials "
                     "add steel or craft materials remove steel.\r\n");
    return;
  }
  char mat[100], amount[100];
  int num_mats = 0, mat_type = 0, group = 0, i = 0;

  half_chop_c(arg2, amount, sizeof(amount), mat, sizeof(mat));

  if (!*amount || !*mat)
  {
    send_to_char(ch, "You need to specify the material transaction and type. Eg. craft materials "
                     "add steel or craft materials remove steel.\r\n");
    return;
  }

  for (i = 0; i < NUM_CRAFT_MATS; i++)
  {
    if (is_abbrev(mat, crafting_materials[i]))
    {
      mat_type = i;
      break;
    }
  }

  if (mat_type == 0)
  {
    send_to_char(ch, "That is not a valid material type. Type 'craftmaterials' for a list of which "
                     "materials you possess.\r\n");
    return;
  }

  if (is_abbrev(amount, "add"))
    num_mats = 1;
  else if (is_abbrev(amount, "remove"))
    num_mats = -1;
  else
  {
    send_to_char(ch, "You need to specify the material transaction and type. Eg. craft materials "
                     "add steel or craft materials remove steel.\r\n");
    return;
  }

  group = craft_group_by_material(mat_type);

  if (group == CRAFT_GROUP_NONE)
  {
    send_to_char(ch, "That material type cannot be used in crafting recipes.\r\n");
    return;
  }

  if (GET_CRAFT(ch).crafting_item_type == 0 || GET_CRAFT(ch).crafting_specific == 0 ||
      GET_CRAFT(ch).craft_variant == -1)
  {
    send_to_char(ch, "You must select the item type, specific type and variant type before adding "
                     "materials.\r\n");
    return;
  }

  for (i = 0; i < 3; i++)
  {
    if (crafting_recipes[GET_CRAFT(ch).crafting_recipe]
            .materials[i][GET_CRAFT(ch).craft_variant][0] == group)
    {
      process_crafting_materials(ch, group, mat_type, num_mats, i);
      return;
    }
  }

  // crafting material type is not used in this recipe
  send_to_char(ch, "The crafting project does not use that type of material.\r\n");
  return;
}

void process_crafting_materials(struct char_data *ch, int group, int mat_type, int num_mats,
                                int mat_slot)
{
  int base_amount = 0, owned_amount = 0;

  // removing mats
  if (num_mats < 0)
  {
    if (GET_CRAFT(ch).materials[group][0] != mat_type &&
        GET_CRAFT(ch).materials[group][0] != CRAFT_GROUP_NONE)
    {
      send_to_char(ch, "You are currently using '%s' for this project.\r\n",
                   crafting_materials[GET_CRAFT(ch).materials[group][0]]);
      return;
    }
    base_amount = GET_CRAFT(ch).materials[group][1];
    if (!craft_balance_add(ch, mat_type, base_amount))
    {
      send_to_char(ch, CRAFT_MATERIAL_REFUND_REFUSED);
      return;
    }
    send_to_char(ch, "You recover %d unit%s of %s (%s) from the crafting project.\r\n", base_amount,
                 base_amount == 1 ? "" : "s", crafting_materials[mat_type],
                 crafting_material_groups[craft_group_by_material(mat_type)]);
    GET_CRAFT(ch).materials[group][0] = 0;
    GET_CRAFT(ch).materials[group][1] = 0;
    GET_CRAFT(ch).efficient_saved_materials[group][0] = 0;
    GET_CRAFT(ch).efficient_saved_materials[group][1] = 0;
    return;
  }
  else
  {
    if (GET_CRAFT(ch).materials[group][1] > 0)
    {
      send_to_char(ch,
                   "There are already %d units of %s allocated. To remove them, type: craft "
                   "materials remove %s.\r\n",
                   GET_CRAFT(ch).materials[group][1],
                   crafting_material_groups[GET_CRAFT(ch).materials[group][0]],
                   crafting_material_groups[GET_CRAFT(ch).materials[group][0]]);
      return;
    }
    base_amount = crafting_recipes[GET_CRAFT(ch).crafting_recipe]
                      .materials[mat_slot][GET_CRAFT(ch).craft_variant][1];
    owned_amount = GET_CRAFT_MAT(ch, mat_type);
    if (GET_CRAFT_MAT(ch, mat_type) < base_amount)
    {
      send_to_char(ch,
                   "This project requires %d unit%s of %s (%s), but you only have %d unit%s.\r\n",
                   base_amount, base_amount == 1 ? "" : "s", crafting_materials[mat_type],
                   crafting_material_groups[craft_group_by_material(mat_type)], owned_amount,
                   owned_amount == 1 ? "" : "s");
      return;
    }
    GET_CRAFT_MAT(ch, mat_type) -= GET_CRAFT(ch).materials[group][1];

    /* Silently check for efficient talent - chance to save half materials */
    int efficient_chance = get_efficient_talent_bonus(ch, get_craft_project_skill(ch));
    int saved_amount = 0;
    if (efficient_chance > 0 && rand_number(1, 100) <= efficient_chance)
    {
      saved_amount = base_amount / 2;
      if (saved_amount < 1)
        saved_amount = 0;
      /* Store the saved materials to return upon completion */
      GET_CRAFT(ch).efficient_saved_materials[group][0] = mat_type;
      GET_CRAFT(ch).efficient_saved_materials[group][1] = saved_amount;
    }
    else
    {
      /* Clear any previous saved materials for this slot */
      GET_CRAFT(ch).efficient_saved_materials[group][0] = 0;
      GET_CRAFT(ch).efficient_saved_materials[group][1] = 0;
    }

    send_to_char(ch, "You add %d unit%s of %s (%s) to the crafting project.\r\n", base_amount,
                 base_amount == 1 ? "" : "s", crafting_materials[mat_type],
                 crafting_material_groups[craft_group_by_material(mat_type)]);
    GET_CRAFT(ch).materials[group][0] = mat_type;
    GET_CRAFT(ch).materials[group][1] = base_amount;
    /* Take all materials initially */
    GET_CRAFT_MAT(ch, mat_type) -= base_amount;
  }
}

const int craft_skills_alphabetic[END_HARVEST_ABILITIES - START_CRAFT_ABILITIES + 1] = {
    ABILITY_CRAFT_ALCHEMY,        ABILITY_CRAFT_ARMORSMITHING, ABILITY_CRAFT_BOWMAKING,
    ABILITY_CRAFT_COOKING,        ABILITY_CRAFT_FISHING,       ABILITY_HARVEST_FORESTRY,
    ABILITY_HARVEST_GATHERING,    ABILITY_HARVEST_HUNTING,     ABILITY_CRAFT_JEWELCRAFTING,
    ABILITY_CRAFT_LEATHERWORKING, ABILITY_CRAFT_METALWORKING,  ABILITY_HARVEST_MINING,
    ABILITY_CRAFT_POISONMAKING,   ABILITY_CRAFT_TAILORING,     ABILITY_CRAFT_TRAPMAKING,
    ABILITY_CRAFT_WEAPONSMITHING, ABILITY_CRAFT_WOODWORKING};

static void show_craft_score(struct char_data *ch, const char *arg2 __attribute__((unused)))
{
  int i = 0, abil = 0, base_rank = 0, modifier = 0, total = 0;

  send_to_char(ch, "\r\n");


  send_to_char(ch, "\tC%-25s %-10s %-4s %-4s %-5s %-6s %-6s\tn\r\n", "SKILL", "TYPE", "BASE",
               "MODS", "TOTAL", "EXP", "TNL");
  send_to_char(ch, "\tc");
  draw_line(ch, 90, '-', '-');
  send_to_char(ch, "\tn");

  for (i = START_CRAFT_ABILITIES; i < END_HARVEST_ABILITIES; i++)
  {
    abil = craft_skills_alphabetic[i - START_CRAFT_ABILITIES];
    if (crafting_skill_type(abil) != CRAFT_SKILL_TYPE_CRAFT)
      continue;
    base_rank = GET_ABILITY(ch, abil);
    modifier = get_proficient_talent_bonus(ch, abil);
    total = base_rank + modifier;
    send_to_char(ch, "%-25s %-10s %-4d %-4d %-5d %-6d %-6d\r\n", ability_names[abil], "Craft",
                 base_rank, modifier, total, GET_CRAFT_SKILL_EXP(ch, abil),
                 craft_skill_level_exp(ch, base_rank + 1));
  }

  send_to_char(ch, "\tc");
  draw_line(ch, 90, '-', '-');
  send_to_char(ch, "\tn");

  for (i = START_CRAFT_ABILITIES; i < END_HARVEST_ABILITIES; i++)
  {
    abil = craft_skills_alphabetic[i - START_CRAFT_ABILITIES];
    if (crafting_skill_type(abil) != CRAFT_SKILL_TYPE_HARVEST)
      continue;
    base_rank = GET_ABILITY(ch, abil);
    modifier = get_proficient_talent_bonus(ch, abil);
    total = base_rank + modifier;
    send_to_char(ch, "%-25s %-10s %-4d %-4d %-5d %-6d %-6d\r\n", ability_names[abil], "Harvest",
                 base_rank, modifier, total, GET_CRAFT_SKILL_EXP(ch, abil),
                 craft_skill_level_exp(ch, base_rank + 1));
  }
  send_to_char(ch, "\tc");
  draw_line(ch, 90, '-', '-');
  send_to_char(ch, "\tn");

  /* Display talent points and artisan points */
  send_to_char(ch, "\r\n");
  send_to_char(ch, "\tCTalent Points (TP):\tn %d unspent\r\n", GET_TALENT_POINTS(ch));
  send_to_char(ch, "\tCArtisan Points (AP):\tn %d total\r\n", GET_ARTISAN_EXP(ch));
  send_to_char(ch, "\r\n");
}

void set_crafting_enhancement(struct char_data *ch, const char *arg2)
{
  int amount = 0, max = 8;

  if (GET_CRAFT(ch).short_description == NULL ||
      GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_NONE)
  {
    send_to_char(ch,
                 "You must provide the crafting object short description and item type first.\r\n");
    return;
  }

  if (!*arg2)
  {
    send_to_char(ch, "Please specify the enhancement amount (weapons and armor only).\r\n");
    return;
  }

  if (GET_CRAFT(ch).crafting_item_type != CRAFT_TYPE_ARMOR &&
      GET_CRAFT(ch).crafting_item_type != CRAFT_TYPE_WEAPON)
  {
    send_to_char(ch, "You can only set an enhancement bonus on weapons, armor and shields.\r\n");
    return;
  }

  if (is_abbrev(arg2, "reset"))
  {
    send_to_char(ch, "You reset your project's enhancement bonus to 0.\r\n");
    int mote_type = get_enhancement_mote_type(ch, GET_CRAFT(ch).crafting_item_type,
                                              GET_CRAFT(ch).crafting_specific);
    if (GET_CRAFT(ch).enhancement_motes_required > 0)
    {
      if (!craft_mote_add(ch, mote_type, GET_CRAFT(ch).enhancement_motes_required))
      {
        send_to_char(ch, CRAFT_MOTE_REFUND_REFUSED);
        return;
      }
      send_to_char(ch, "You've recovered %d %s.\r\n", GET_CRAFT(ch).enhancement_motes_required,
                   crafting_motes[mote_type]);
      GET_CRAFT(ch).enhancement_motes_required = 0;
    }
    GET_CRAFT(ch).enhancement = 0;
    return;
  }

  if (GET_CRAFT(ch).enhancement > 0)
  {
    send_to_char(ch, "You have already set the  item's enhancement bonus. To change it you'll need "
                     "to reset it first with: craft enhancement reset.\r\n");
    return;
  }

  amount = parse_int(arg2);

  if (amount <= 0 || amount > max)
  {
    send_to_char(ch, "Please specify an amount between 1 and %d.\r\n", max);
    return;
  }

  GET_CRAFT(ch).enhancement = amount;
  send_to_char(ch, "You set your project's enhancement bonus to %d.\r\n", amount);
}

/* A held supply order occupies the project record, where its item type is an object type, so the
 * project commands can neither read nor change it, and starting other work would drop the order. */
static bool craft_project_holds_supply_order(struct char_data *ch)
{
  if (!player_has_supply_order(ch))
    return FALSE;
  send_to_char(ch, "You are working on a supply order. Use the supplyorder command, or type "
                   "'supplyorder abandon' to give it up.\r\n");
  return TRUE;
}

/* Running craft work owns its project: until the work ends or is cancelled, the project can be
 * read but not changed, or the finished item would keep what was refunded. */
static bool craft_project_is_busy(struct char_data *ch)
{
  struct primary_activity_snapshot snapshot;

  if (craft_project_holds_supply_order(ch))
    return TRUE;
  if (!primary_activity_snapshot(ch, &snapshot) || snapshot.type != PRIMARY_ACTIVITY_CRAFT)
    return FALSE;
  send_to_char(ch, "You cannot change your project while you are working on it. Type 'activity "
                   "cancel' to stop first.\r\n");
  return TRUE;
}

enum
{
  IMBUE_CASTER_LEVEL = 5,
  IMBUE_PROC_CHANCE = 1,
  IMBUE_ALCHEMY_RANK = 1
};

struct gear_imbue_recipe
{
  int spell;
  int circle;
  enum gear_spell_trigger trigger;
};

/* The complete allowlist in docs/ongoing-projects/spells-through-third-circle.md. */
static const struct gear_imbue_recipe gear_imbue_recipes[] = {
    {SPELL_BLESS, 1, GEAR_SPELL_PERIODIC},
    {SPELL_CIRCLE_A_GOOD, 1, GEAR_SPELL_PERIODIC},
    {SPELL_CURE_LIGHT, 1, GEAR_SPELL_PERIODIC},
    {SPELL_DETECT_INVIS, 1, GEAR_SPELL_PERIODIC},
    {SPELL_EFFORTLESS_ARMOR, 1, GEAR_SPELL_PERIODIC},
    {SPELL_ENDURANCE, 1, GEAR_SPELL_PERIODIC},
    {SPELL_ENDURE_ELEMENTS, 1, GEAR_SPELL_PERIODIC},
    {SPELL_EXPEDITIOUS_RETREAT, 1, GEAR_SPELL_PERIODIC},
    {SPELL_GRACE, 1, GEAR_SPELL_PERIODIC},
    {SPELL_HEDGING_WEAPONS, 1, GEAR_SPELL_PERIODIC},
    {SPELL_IRON_GUTS, 1, GEAR_SPELL_PERIODIC},
    {SPELL_MAGE_ARMOR, 1, GEAR_SPELL_PERIODIC},
    {SPELL_SHIELD, 1, GEAR_SPELL_PERIODIC},
    {SPELL_PLANAR_HEALING, 1, GEAR_SPELL_PERIODIC},
    {SPELL_PROTECTION_FROM_ANIMALS, 1, GEAR_SPELL_PERIODIC},
    {SPELL_PROT_FROM_EVIL, 1, GEAR_SPELL_PERIODIC},
    {SPELL_PROT_FROM_GOOD, 1, GEAR_SPELL_PERIODIC},
    {SPELL_RESISTANCE, 1, GEAR_SPELL_PERIODIC},
    {SPELL_SHIELD_OF_FAITH, 1, GEAR_SPELL_PERIODIC},
    {SPELL_STUNNING_BARRIER, 1, GEAR_SPELL_PERIODIC},
    {SPELL_UNDETECTABLE_ALIGNMENT, 1, GEAR_SPELL_PERIODIC},
    {SPELL_VEIL_OF_POSITIVE_ENERGY, 1, GEAR_SPELL_PERIODIC},
    {SPELL_VIGORIZE_LIGHT, 1, GEAR_SPELL_PERIODIC},
    {SPELL_WIND_WALL, 1, GEAR_SPELL_PERIODIC},
    {SPELL_STRENGTH, 1, GEAR_SPELL_PERIODIC},
    {SPELL_ACID_ARROW, 1, GEAR_SPELL_ON_HIT},
    {SPELL_BURNING_HANDS, 1, GEAR_SPELL_ON_HIT},
    {SPELL_CAUSE_LIGHT_WOUNDS, 1, GEAR_SPELL_ON_HIT},
    {SPELL_CHILL_TOUCH, 1, GEAR_SPELL_ON_HIT},
    {SPELL_COLOR_SPRAY, 1, GEAR_SPELL_ON_HIT},
    {SPELL_CORROSIVE_TOUCH, 1, GEAR_SPELL_ON_HIT},
    {SPELL_DAZE_MONSTER, 1, GEAR_SPELL_ON_HIT},
    {SPELL_DOOM, 1, GEAR_SPELL_ON_HIT},
    {SPELL_ENTANGLE, 1, GEAR_SPELL_ON_HIT},
    {SPELL_FAERIE_FIRE, 1, GEAR_SPELL_ON_HIT},
    {SPELL_HIDEOUS_LAUGHTER, 1, GEAR_SPELL_ON_HIT},
    {SPELL_HORIZIKAULS_BOOM, 1, GEAR_SPELL_ON_HIT},
    {SPELL_ICE_DAGGER, 1, GEAR_SPELL_ON_HIT},
    {SPELL_MAGIC_MISSILE, 1, GEAR_SPELL_ON_HIT},
    {SPELL_NEGATIVE_ENERGY_RAY, 1, GEAR_SPELL_ON_HIT},
    {SPELL_PRODUCE_FLAME, 1, GEAR_SPELL_ON_HIT},
    {SPELL_RAY_OF_ENFEEBLEMENT, 1, GEAR_SPELL_ON_HIT},
    {SPELL_SCARE, 1, GEAR_SPELL_ON_HIT},
    {SPELL_SHADOW_BOLT, 1, GEAR_SPELL_ON_HIT},
    {SPELL_TRUE_STRIKE, 1, GEAR_SPELL_ON_HIT},
    {SPELL_AID, 2, GEAR_SPELL_PERIODIC},
    {SPELL_BARKSKIN, 2, GEAR_SPELL_PERIODIC},
    {SPELL_BLUR, 2, GEAR_SPELL_PERIODIC},
    {SPELL_CIRCLE_A_EVIL, 2, GEAR_SPELL_PERIODIC},
    {SPELL_CURE_MODERATE, 2, GEAR_SPELL_PERIODIC},
    {SPELL_CUSHIONING_BANDS, 2, GEAR_SPELL_PERIODIC},
    {SPELL_HEROISM, 2, GEAR_SPELL_PERIODIC},
    {SPELL_FALSE_LIFE, 2, GEAR_SPELL_PERIODIC},
    {SPELL_GASEOUS_FORM, 2, GEAR_SPELL_PERIODIC},
    {SPELL_HASTE, 2, GEAR_SPELL_PERIODIC},
    {SPELL_INFRAVISION, 2, GEAR_SPELL_PERIODIC},
    {SPELL_INVISIBLE, 2, GEAR_SPELL_PERIODIC},
    {SPELL_LEVITATE, 2, GEAR_SPELL_PERIODIC},
    {SPELL_LIFE_SHIELD, 2, GEAR_SPELL_PERIODIC},
    {SPELL_LITANY_OF_DEFENSE, 2, GEAR_SPELL_PERIODIC},
    {SPELL_MAGIC_VESTMENT, 2, GEAR_SPELL_PERIODIC},
    {SPELL_MIRROR_IMAGE, 2, GEAR_SPELL_PERIODIC},
    {SPELL_PROTECTION_FROM_ARROWS, 2, GEAR_SPELL_PERIODIC},
    {SPELL_PROTECTION_FROM_ENERGY, 2, GEAR_SPELL_PERIODIC},
    {SPELL_PROT_FROM_UNDEAD, 2, GEAR_SPELL_PERIODIC},
    {SPELL_RESIST_ENERGY, 2, GEAR_SPELL_PERIODIC},
    {SPELL_SLOW_POISON, 2, GEAR_SPELL_PERIODIC},
    {SPELL_SPIDER_CLIMB, 2, GEAR_SPELL_PERIODIC},
    {SPELL_VIGORIZE_SERIOUS, 2, GEAR_SPELL_PERIODIC},
    {SPELL_WISDOM, 2, GEAR_SPELL_PERIODIC},
    {SPELL_AQUEOUS_ORB, 2, GEAR_SPELL_ON_HIT},
    {SPELL_BLACKTHORNS, 2, GEAR_SPELL_ON_HIT},
    {SPELL_BLINDING_RAY, 2, GEAR_SPELL_ON_HIT},
    {SPELL_BLINDNESS, 2, GEAR_SPELL_ON_HIT},
    {SPELL_CAUSE_MODERATE_WOUNDS, 2, GEAR_SPELL_ON_HIT},
    {SPELL_DEAFNESS, 2, GEAR_SPELL_ON_HIT},
    {SPELL_DUST_DEVIL, 2, GEAR_SPELL_ON_HIT},
    {SPELL_ENERGY_SPHERE, 2, GEAR_SPELL_ON_HIT},
    {SPELL_FLAME_BLADE, 2, GEAR_SPELL_ON_HIT},
    {SPELL_FLAMING_SPHERE, 2, GEAR_SPELL_ON_HIT},
    {SPELL_GLITTERDUST, 2, GEAR_SPELL_ON_HIT},
    {SPELL_HOLY_JAVELIN, 2, GEAR_SPELL_ON_HIT},
    {SPELL_SCORCHING_RAY, 2, GEAR_SPELL_ON_HIT},
    {SPELL_SHOCKING_GRASP, 2, GEAR_SPELL_ON_HIT},
    {SPELL_SILENCE, 2, GEAR_SPELL_ON_HIT},
    {SPELL_WEB, 2, GEAR_SPELL_ON_HIT},
};

struct gear_imbue_activity
{
  const struct gear_imbue_recipe *recipe;
  struct domain_entity_handle essence;
};

static bool can_imbue_recipe(const struct char_data *ch, const struct gear_imbue_recipe *recipe)
{
  return recipe->circle == 1 || CLASS_LEVEL(ch, CLASS_ARTIFICER) > 0;
}

static enum gear_spell_trigger imbue_item_trigger(const struct obj_data *item)
{
  if (obj_is_gear_spell_weapon(item))
    return GEAR_SPELL_ON_HIT;
  if (CAN_WEAR(item, ITEM_WEAR_BODY) || CAN_WEAR(item, ITEM_WEAR_ARMS) ||
      CAN_WEAR(item, ITEM_WEAR_LEGS) || CAN_WEAR(item, ITEM_WEAR_HEAD))
    return GEAR_SPELL_PERIODIC;
  return GEAR_SPELL_INELIGIBLE;
}

static bool is_imbue_essence(const struct obj_data *obj)
{
  return GET_OBJ_VNUM(obj) == MAGICAL_ESSENCE && GET_OBJ_TYPE(obj) == ITEM_ESSENCE;
}

static bool gear_imbue_eligible(struct char_data *ch, const struct obj_data *item,
                                const struct obj_data *essence,
                                const struct gear_imbue_recipe *recipe, bool verbose)
{
  const char *reason = NULL;

  if (ch->desc == NULL || STATE(ch->desc) != CON_PLAYING || IN_ROOM(ch) == NOWHERE ||
      GET_POS(ch) != POS_STANDING || FIGHTING(ch) != NULL || hands_available(ch) < 1 ||
      AFF_FLAGGED(ch, AFF_STUN) || AFF_FLAGGED(ch, AFF_DAZED) || AFF_FLAGGED(ch, AFF_PARALYZED))
    reason = "You must be standing, out of combat, and able to concentrate and use a free hand.";
  else if (item == NULL || item->carried_by != ch)
    reason = "The item must be in your inventory.";
  else if (obj_has_gear_spells(item))
    reason = "That item already has a gear spell.";
  else if (!can_imbue_recipe(ch, recipe))
    reason = "Only an Artificer can imbue that spell.";
  else if (imbue_item_trigger(item) != recipe->trigger)
    reason = recipe->trigger == GEAR_SPELL_ON_HIT
                 ? "That spell requires a wieldable weapon."
                 : "That spell requires gear wearable on the body, arms, legs or head.";
  else if (get_craft_skill_value(ch, ABILITY_CRAFT_ALCHEMY) < IMBUE_ALCHEMY_RANK)
    reason = "You need Alchemy rank 1 to imbue gear.";
  else if (essence == NULL || essence == item || essence->carried_by != ch ||
           !is_imbue_essence(essence))
    reason = "You need one magical essence in your inventory.";

  if (reason == NULL)
    return true;
  if (verbose)
    send_to_char(ch, "%s\r\n", reason);
  return false;
}

static bool gear_imbue_recheck(struct char_data *ch, void *target, void *context)
{
  const struct gear_imbue_activity *imbue = context;

  return gear_imbue_eligible(ch, target, domain_event_world_resolve_object(imbue->essence),
                             imbue->recipe, false);
}

static void gear_imbue_complete(struct char_data *ch, void *target, void *context)
{
  const struct gear_imbue_activity *imbue = context;
  struct obj_data *essence = domain_event_world_resolve_object(imbue->essence);
  const struct weapon_spells spell = {imbue->recipe->spell, IMBUE_CASTER_LEVEL, IMBUE_PROC_CHANCE,
                                      imbue->recipe->trigger, 0};

  ch->gear_imbue_in_progress = false;
  if (gear_imbue_eligible(ch, target, essence, imbue->recipe, true))
    objsave_imbue_gear(ch, target, essence, &spell);
}

static void gear_imbue_ended(struct char_data *ch,
                             enum primary_activity_end_reason reason __attribute__((unused)),
                             void *context __attribute__((unused)))
{
  ch->gear_imbue_in_progress = false;
}

void craft_cancel_imbue_on_disconnect(struct char_data *ch)
{
  if (ch != NULL && ch->gear_imbue_in_progress)
    primary_activity_cancel(ch, PRIMARY_ACTIVITY_END_PLAYER_CANCELLED, false);
}

static void craft_imbue(struct char_data *ch, const char *argument)
{
  struct gear_imbue_activity *imbue;
  struct primary_activity_definition definition = {
      .type = PRIMARY_ACTIVITY_CRAFT,
      .display_name = "imbuing gear",
      .capabilities = PRIMARY_ACTIVITY_CAP_HANDS | PRIMARY_ACTIVITY_CAP_ATTENTION,
      .traits = PRIMARY_ACTIVITY_TRAIT_STATIONARY | PRIMARY_ACTIVITY_TRAIT_HANDS_OCCUPIED,
      .progress_model = PRIMARY_ACTIVITY_PROGRESS_PROGRESSIVE,
      .progress_owner = PRIMARY_ACTIVITY_PROGRESS_CHARACTER,
      .step_interval = PASSES_PER_SEC,
      .wall_clock = true,
      .movement_response = PRIMARY_ACTIVITY_RESPONSE_CANCEL,
      .combat_response = PRIMARY_ACTIVITY_RESPONSE_CANCEL,
      .damage_response = PRIMARY_ACTIVITY_RESPONSE_CANCEL,
      .target_loss_response = PRIMARY_ACTIVITY_RESPONSE_CANCEL,
      .command_response = PRIMARY_ACTIVITY_RESPONSE_REJECT,
      .recheck = gear_imbue_recheck,
      .complete = gear_imbue_complete,
      .ended = gear_imbue_ended,
      .cleanup_context = free,
  };
  const struct gear_imbue_recipe *recipe = NULL;
  struct obj_data *item, *essence;
  char item_name[MAX_INPUT_LENGTH], spell_name[MAX_INPUT_LENGTH];
  size_t length;
  int seconds;

  if (IS_NPC(ch))
    return;

  half_chop_c(argument, item_name, sizeof(item_name), spell_name, sizeof(spell_name));
  length = strlen(spell_name);
  while (length > 0 && isspace((unsigned char)spell_name[length - 1]))
    spell_name[--length] = '\0';

  if (!str_cmp(item_name, "list") && spell_name[0] == '\0')
  {
    send_to_char(ch,
                 "Imbuing requires Alchemy rank %d and one magical essence.\r\n"
                 "Each spell casts at level %d with a %d%% chance per eligible roll.\r\n",
                 IMBUE_ALCHEMY_RANK, IMBUE_CASTER_LEVEL, IMBUE_PROC_CHANCE);
    for (size_t i = 0; i < sizeof(gear_imbue_recipes) / sizeof(gear_imbue_recipes[0]); i++)
    {
      const struct gear_imbue_recipe *entry = &gear_imbue_recipes[i];

      if (can_imbue_recipe(ch, entry))
        send_to_char(ch, "%s circle, %s: %s\r\n", entry->circle == 1 ? "1st" : "2nd",
                     entry->trigger == GEAR_SPELL_PERIODIC ? "periodic self-cast" : "on weapon hit",
                     spell_info[entry->spell].name);
    }
    return;
  }

  if (!item_name[0] || !spell_name[0])
  {
    send_to_char(ch, "Usage: craft imbue list, or craft imbue <item> <spell name>\r\n");
    return;
  }

  if (!objsave_finish_pending_imbue(ch))
  {
    send_to_char(ch,
                 "Your previous imbue is still waiting for the inventory save to be checked.\r\n");
    return;
  }
  if (ch->primary_activity != NULL)
  {
    send_to_char(ch, "You are already busy with another task.\r\n");
    return;
  }

  for (size_t i = 0; i < sizeof(gear_imbue_recipes) / sizeof(gear_imbue_recipes[0]); i++)
    if (!str_cmp(spell_name, spell_info[gear_imbue_recipes[i].spell].name))
    {
      recipe = &gear_imbue_recipes[i];
      break;
    }
  if (recipe == NULL)
  {
    send_to_char(ch, "There is no imbue recipe by that name. See 'craft imbue list'.\r\n");
    return;
  }

  item = get_obj_in_list_vis(ch, item_name, NULL, ch->carrying);
  for (essence = ch->carrying; essence != NULL; essence = essence->next_content)
    if (is_imbue_essence(essence))
      break;
  if (!gear_imbue_eligible(ch, item, essence, recipe, true))
    return;

  seconds = MAX(12, craft_legacy_kit_seconds(ch, ABILITY_CRAFT_ALCHEMY, 11));
  CREATE(imbue, struct gear_imbue_activity, 1);
  imbue->recipe = recipe;
  imbue->essence = domain_event_object_handle(essence);
  definition.total_steps = (uint32_t)seconds;
  definition.context = imbue;
  ch->gear_imbue_in_progress = true;
  if (!primary_activity_start(ch, domain_event_object_handle(item), &definition))
  {
    ch->gear_imbue_in_progress = false;
    free(imbue);
    send_to_char(ch, "Your imbue could not be scheduled. Please try again.\r\n");
    return;
  }
  if (ch->gear_imbue_in_progress)
  {
    send_to_char(ch, "You begin imbuing %s with %s. This will take %d seconds.\r\n",
                 item->short_description, spell_info[recipe->spell].name, seconds);
    act("$n begins imbuing $p.", false, ch, item, NULL, TO_ROOM);
  }
}

void newcraft_create(struct char_data *ch, const char *argument)
{
  char arg1[200], arg2[MAX_EXTRA_DESC];

  half_chop_c(argument, arg1, sizeof(arg1), arg2, sizeof(arg2));

  /* An empty argument matches no subcommand below and shows the usage. */
  if (is_abbrev(arg1, "golem"))
  {
    newcraft_golem(ch, arg2);
    return;
  }
  else if (is_abbrev(arg1, "check"))
  {
    if (!craft_project_holds_supply_order(ch))
      check_current_craft(ch, TRUE);
    return;
  }
  else if (is_abbrev(arg1, "create"))
  {
    newcraft_create(ch, arg2);
    return;
  }
  else if (!str_cmp(arg1, "imbue"))
  {
    craft_imbue(ch, arg2);
    return;
  }
  else if (!str_cmp(arg1, "mold"))
  {
    /* Authored molds are made through a carried crafting kit; the kit's create command and
     * this entry point plan and run the same operation. */
    craft_mold_command(ch, arg2);
    return;
  }
  else if (is_abbrev(arg1, "catalog"))
  {
    /* The builder catalog (blueprint recipes) shares this progression; its own command
     * spelling, crafting, remains. Listed after check and create so 'c' keeps its meaning. */
    do_craft_with_kits(ch, arg2, 0, 0);
    return;
  }
  else if (!str_cmp(arg1, "score"))
  {
    show_craft_score(ch, arg2);
    return;
  }
  else if (is_abbrev(arg1, "itemtype") || is_abbrev(arg1, "type"))
  {
    if (!craft_project_is_busy(ch))
      set_crafting_itemtype(ch, arg2);
    return;
  }
  else if (is_abbrev(arg1, "specifictype"))
  {
    if (craft_project_is_busy(ch))
      return;
    if (GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_NONE)
    {
      send_to_char(ch, "You need to set the crafting type first, using: craft itemtype (type)\r\n");
      return;
    }
    if (GET_CRAFT(ch).crafting_specific != 0)
    {
      send_to_char(ch, "You have already set the crafting specific type. To change it, you'll need "
                       "to reset it first with: craft reset.\r\n");
      return;
    }
    switch (GET_CRAFT(ch).crafting_item_type)
    {
    case CRAFT_TYPE_WEAPON:
      set_craft_weapon_type(ch, arg2);
      break;
    case CRAFT_TYPE_ARMOR:
      set_craft_armor_type(ch, arg2);
      break;
    case CRAFT_TYPE_INSTRUMENT:
      set_craft_instrument_type(ch, arg2);
      break;
    case CRAFT_TYPE_MISC:
      set_craft_misc_type(ch, arg2);
      break;
    default:
      send_to_char(ch, "You need to set the crafting type first, using: craft itemtype (type)\r\n");
      return;
    }
    return;
  }
  else if (is_abbrev(arg1, "variant"))
  {
    if (!craft_project_is_busy(ch))
      set_crafting_variant(ch, arg2);
    return;
  }
  else if (is_abbrev(arg1, "keywords"))
  {
    if (!craft_project_is_busy(ch))
      set_crafting_keywords(ch, arg2);
  }
  else if (is_abbrev(arg1, "shortdesc"))
  {
    if (!craft_project_is_busy(ch))
      set_crafting_short_desc(ch, arg2);
  }
  else if (is_abbrev(arg1, "roomdesc"))
  {
    if (!craft_project_is_busy(ch))
      set_crafting_room_desc(ch, arg2);
  }
  else if (is_abbrev(arg1, "extradesc"))
  {
    if (!craft_project_is_busy(ch))
      set_crafting_extra_desc(ch, arg2);
  }
  else if (is_abbrev(arg1, "bonuses"))
  {
    if (!craft_project_is_busy(ch))
      set_crafting_bonuses(ch, arg2);
  }
  else if (is_abbrev(arg1, "enhancement"))
  {
    if (!craft_project_is_busy(ch))
      set_crafting_enhancement(ch, arg2);
  }
  else if (is_abbrev(arg1, "materials"))
  {
    if (!craft_project_is_busy(ch))
      set_crafting_materials(ch, arg2);
  }
  else if (is_abbrev(arg1, "motes"))
  {
    if (!craft_project_is_busy(ch))
      set_crafting_motes(ch, arg2);
  }
  else if (is_abbrev(arg1, "instrument"))
  {
    if (!craft_project_is_busy(ch))
      set_crafting_instrument(ch, arg2);
  }
  else if (is_abbrev(arg1, "leveladjust"))
  {
    if (!craft_project_is_busy(ch))
      set_craft_level_adjust(ch, arg2);
  }
  else if (is_abbrev(arg1, "score"))
  {
    show_craft_score(ch, arg2);
  }
  else if (is_abbrev(arg1, "display") || is_abbrev(arg1, "show") || is_abbrev(arg1, "review") ||
           is_abbrev(arg1, "information"))
  {
    if (!craft_project_holds_supply_order(ch))
      show_current_craft(ch);
  }
  else if (is_abbrev(arg1, "reset"))
  {
    if (!craft_project_is_busy(ch))
      reset_current_craft(ch, arg2, TRUE, TRUE);
  }
  else if (is_abbrev(arg1, "start") || is_abbrev(arg1, "begin"))
  {
    if (!craft_project_is_busy(ch))
      begin_current_craft(ch);
  }
  else
  {
    send_to_char(ch, "%s", NEWCRAFT_CREATE_NOARG1);
    return;
  }
}

static void newcraft_survey(struct char_data *ch, const char *argument __attribute__((unused)))
{
  int seconds = 0;

  if (GET_CRAFT(ch).craft_duration > 0)
  {
    send_to_char(ch, "You cannot survey until you complete your current task. To cancel, type "
                     "'activity cancel'.\r\n");
    return;
  }

  if (!is_valid_harvesting_sector(world[IN_ROOM(ch)].sector_type))
  {
    send_to_char(ch, "This locale does not provide harvested resources.\r\n");
    return;
  }

  if (GET_LEVEL(ch) >= LVL_IMMORT)
    seconds = 1;
  else
    seconds = SURVEY_BASE_TIME;

  if (!start_craft_activity(ch, SCMD_NEWCRAFT_SURVEY, seconds))
    return;

  send_to_char(ch, "You begin surveying the immediate area for harvestable materials.\r\n");
  act("$n starts surveying.", FALSE, ch, 0, 0, TO_ROOM);
}

/* The refining recipe that makes a material, or 0 (an empty recipe) when none does. Refining reads
 * its recipe, DC, and skill from here rather than from the item project's fields it shares the
 * record with. */
static int refining_recipe_for_result(int material)
{
  int i;

  if (material <= CRAFT_MAT_NONE)
    return 0;
  for (i = 1; i < NUM_REFINING_RECIPES; i++)
    if (refining_recipes[i].result[0] == material)
      return i;
  return 0;
}

void craft_refine_complete(struct char_data *ch)
{
  int roll, dc, skill, skill_type, num = 0, recipe;

  recipe = refining_recipe_for_result(GET_CRAFT(ch).refining_result[0]);
  if (recipe == 0 || GET_CRAFT(ch).refining_result[1] == 0)
  {
    send_to_char(ch, "Refining result error. Please inform staff.\r\n ");
    return;
  }

  roll = d20(ch);
  dc = refining_recipes[recipe].dc;
  skill_type = refining_recipes[recipe].skill;
  skill = get_craft_roll_value(ch, skill_type);

  /* Add proficient talent bonus */
  skill += get_proficient_talent_bonus(ch, skill_type);

  num = GET_CRAFT(ch).refining_result[1];

  if ((20 + skill) < dc)
  {
    send_to_char(ch, "That refining type is too complex for you.\r\n");
    craft_reset_sections(ch, CR_RESET_REFINE, TRUE, TRUE);
    return;
  }
  else if (roll == 1)
  {
    send_to_char(ch, "\tM[CRITICAL FAILURE]\tn You rolled a natural 1! Your refining attempt "
                     "failed and you lost your materials.\r\n");
    craft_reset_sections(ch, CR_RESET_REFINE, FALSE, FALSE);
    return;
  }
  else if ((roll + skill) < dc)
  {
    send_to_char(ch,
                 "You rolled %d + skill %d for a total of %d < dc of %d. You failed your refining "
                 "attempt but may try again.\r\n",
                 roll, skill, roll + skill, dc);
    return;
  }

  /* Credit the output, the critical's extra unit included, before any experience: a refused
   * credit pays nothing and leaves the project to retry. */
  if (roll == 20)
    num++;
  if (!craft_balance_add(ch, GET_CRAFT(ch).refining_result[0], num))
  {
    send_to_char(ch, "Your crafting storage cannot hold the refined material.\r\n");
    return;
  }
  if (roll == 20)
  {
    send_to_char(ch,
                 "\tM[CRITICAL SUCCESS]\tn You rolled a natural 20! Your refining attempt "
                 "succeeded and you gained an extra unit of %s.\r\n",
                 crafting_materials[GET_CRAFT(ch).refining_result[0]]);
    gain_craft_exp(ch, (REFINE_BASE_EXP + dc) * num, skill_type, TRUE);
  }
  else
  {
    send_to_char(ch, "You rolled %d + skill %d for a total of %d >= dc of %d. You succeed!\r\n",
                 roll, skill, roll + skill, dc);
    gain_craft_exp(ch, (REFINE_BASE_EXP)*num, skill_type, TRUE);
  }
  send_to_char(ch, "You refine %d unit%s of %s.\r\n", num, num > 1 ? "s" : "",
               crafting_materials[GET_CRAFT(ch).refining_result[0]]);
  craft_reset_sections(ch, CR_RESET_REFINE, FALSE, FALSE);
  act("$n finishes refining.", FALSE, ch, 0, 0, TO_ROOM);
}

static void harvest_complete(struct char_data *ch)
{
  int skill = 0, skill_roll = 0, roll = 0, dc = 0, amount = 0, bonus = 0, harvest_level = 0;
  bool motes_found = FALSE;
  int num_motes, mote_type, bonus_motes, synergy_talent, synergy_rank;

  if (world[IN_ROOM(ch)].harvest_material == CRAFT_MAT_NONE ||
      world[IN_ROOM(ch)].harvest_material_amount <= 0)
  {
    send_to_char(ch, "The resource is depleted.\r\n");
    return;
  }

  skill = harvesting_skill_by_material(world[IN_ROOM(ch)].harvest_material);

  if (skill == 0)
  {
    send_to_char(ch, "There was an error harvesting %s. Please inform staff.\r\n",
                 crafting_materials[world[IN_ROOM(ch)].harvest_material]);
    return;
  }

  roll = d20(ch);
  skill_roll = get_craft_roll_value(ch, skill);

  /* Add proficient talent bonus */
  skill_roll += get_proficient_talent_bonus(ch, skill);

  harvest_level = MAX(1, material_grade(world[IN_ROOM(ch)].harvest_material) * 5);
  dc = HARVEST_BASE_DC + (harvest_level);

  if ((20 + skill_roll) < dc)
  {
    send_to_char(ch, "You don't have the skill to harvest %s.\r\n",
                 crafting_material_nodes[world[IN_ROOM(ch)].harvest_material]);
    return;
  }

  if (roll == 1)
  {
    amount = dice(1, 6);
    amount = MIN(amount, world[IN_ROOM(ch)].harvest_material_amount);
    send_to_char(ch,
                 "\tM[CRITICAL FAILURE]\tn You rolled a natural 1! %d of the %s units in this room "
                 "have been ruined!\r\n",
                 amount, crafting_materials[world[IN_ROOM(ch)].harvest_material]);

    world[IN_ROOM(ch)].harvest_material_amount -= amount;

    if (world[IN_ROOM(ch)].harvest_material_amount <= 0)
    {
      send_to_char(ch, "%s has been depleted.\r\n",
                   crafting_material_nodes[world[IN_ROOM(ch)].harvest_material]);
      world[IN_ROOM(ch)].harvest_material = CRAFT_MAT_NONE;
      world[IN_ROOM(ch)].harvest_material_amount = 0;
    }
    GET_CRAFT(ch).craft_duration = 0;
    GET_CRAFT(ch).crafting_method = 0;
    return;
  }
  else if ((roll + skill_roll) < dc)
  {
    send_to_char(ch,
                 "Roll [%d] + Skill [%d] = Total [%d] vs. DC [%d]. Failure. You have failed to "
                 "harvest %s.\r\n",
                 roll, skill_roll, roll + skill_roll, dc,
                 crafting_materials[world[IN_ROOM(ch)].harvest_material]);
    GET_CRAFT(ch).craft_duration = 0;
    GET_CRAFT(ch).crafting_method = 0;
    gain_craft_exp(ch, HARVEST_BASE_EXP / 2, skill, TRUE);
    return;
  }
  else
  {
    amount = HARVEST_BASE_AMOUNT;
    amount = MIN(amount, world[IN_ROOM(ch)].harvest_material_amount);
    if (roll == 20)
      bonus = HARVEST_BASE_AMOUNT;

    /* Check for efficient talent - chance to gain 2 extra units */
    int efficient_chance = get_efficient_talent_bonus(ch, skill);
    int efficient_bonus = 0;
    if (efficient_chance > 0 && rand_number(1, 100) <= efficient_chance)
      efficient_bonus = 2;

    /* Credit the harvest before any experience or message: a refused credit pays nothing and
     * leaves the node as it was. */
    if (!craft_balance_add(ch, world[IN_ROOM(ch)].harvest_material,
                           amount + bonus + efficient_bonus))
    {
      send_to_char(ch, "Your crafting storage cannot hold this harvest.\r\n");
      GET_CRAFT(ch).craft_duration = 0;
      GET_CRAFT(ch).crafting_method = 0;
      return;
    }

    if (roll == 20)
    {
      send_to_char(ch,
                   "\tM[CRITICAL SUCCESS!]\tn You rolled a natural 20! You've harvested %d units "
                   "of %s, plus an extra %d units!\r\n",
                   amount, crafting_materials[world[IN_ROOM(ch)].harvest_material], bonus);
      gain_craft_exp(ch, HARVEST_BASE_EXP + (HARVEST_BASE_EXP * harvest_level), skill, TRUE);
      motes_found = TRUE;
    }
    else
    {
      send_to_char(ch,
                   "Roll [%d] + Skill [%d] = Total [%d] vs. DC [%d]. Success! You have harvested "
                   "%d %s from %s.\r\n",
                   roll, skill_roll, roll + skill_roll, dc, amount,
                   crafting_materials[world[IN_ROOM(ch)].harvest_material],
                   crafting_material_nodes[world[IN_ROOM(ch)].harvest_material]);
      gain_craft_exp(ch, HARVEST_BASE_EXP + ((HARVEST_BASE_EXP / 2) * harvest_level), skill, TRUE);
    }
    if (efficient_bonus)
      send_to_char(ch,
                   "\tC*EFFICIENT*\tn You gain 2 extra units from your efficient harvesting!\r\n");
    world[IN_ROOM(ch)].harvest_material_amount -= amount;

    if (world[IN_ROOM(ch)].harvest_material_amount <= 0)
    {
      send_to_char(ch, "%s has been depleted.\r\n",
                   crafting_material_nodes[world[IN_ROOM(ch)].harvest_material]);
      world[IN_ROOM(ch)].harvest_material = CRAFT_MAT_NONE;
      world[IN_ROOM(ch)].harvest_material_amount = 0;
    }

    // random motes
    if ((dice(1, 100) <= HARVEST_MOTE_CHANCE) || motes_found)
    {
      num_motes =
          dice(MAX(1, material_grade(world[IN_ROOM(ch)].harvest_material)), HARVEST_MOTE_DICE_SIZE);
      num_motes = num_motes * HARVEST_MOTE_MULTIPLIER / 100;
      mote_type = dice(1, NUM_CRAFT_MOTES - 1);
      bonus_motes = 0;
      synergy_talent = TALENT_NONE;

      /* Determine which synergy talent applies to this mote type */
      switch (mote_type)
      {
      case CRAFTING_MOTE_AIR:
        synergy_talent = TALENT_AIR_MOTE_SYNERGY;
        break;
      case CRAFTING_MOTE_DARK:
        synergy_talent = TALENT_DARK_MOTE_SYNERGY;
        break;
      case CRAFTING_MOTE_EARTH:
        synergy_talent = TALENT_EARTH_MOTE_SYNERGY;
        break;
      case CRAFTING_MOTE_FIRE:
        synergy_talent = TALENT_FIRE_MOTE_SYNERGY;
        break;
      case CRAFTING_MOTE_ICE:
        synergy_talent = TALENT_ICE_MOTE_SYNERGY;
        break;
      case CRAFTING_MOTE_LIGHT:
        synergy_talent = TALENT_LIGHT_MOTE_SYNERGY;
        break;
      case CRAFTING_MOTE_LIGHTNING:
        synergy_talent = TALENT_LIGHTNING_MOTE_SYNERGY;
        break;
      case CRAFTING_MOTE_WATER:
        synergy_talent = TALENT_WATER_MOTE_SYNERGY;
        break;
      default:
        break;
      }

      /* Check for mote synergy talent and apply bonus */
      if (synergy_talent != TALENT_NONE)
      {
        synergy_rank = get_talent_rank(ch, synergy_talent);
        if (synergy_rank > 0)
        {
          int synergy_chance = synergy_rank * 10; /* 10% per rank */
          if (rand_number(1, 100) <= synergy_chance)
          {
            bonus_motes = 1;
            send_to_char(ch, "\tC*MOTE SYNERGY*\tn ");
          }
        }
      }

      if (craft_mote_add(ch, mote_type, num_motes + bonus_motes))
        send_to_char(ch, "\tYYou have extracted a small cache of %d %ss!.\r\n",
                     num_motes + bonus_motes, crafting_motes[mote_type]);
    }

    GET_CRAFT(ch).craft_duration = 0;
    GET_CRAFT(ch).crafting_method = 0;
    act("$n finishes harvesting.", FALSE, ch, 0, 0, TO_ROOM);
  }
}

static void newcraft_harvest(struct char_data *ch, const char *argument __attribute__((unused)))
{
  int seconds = 0;
  int harvest_skill = 0;
  int rapid_reduction = 0;

  if (GET_CRAFT(ch).craft_duration > 0)
  {
    send_to_char(ch, "You cannot harvest until you complete your current task. To cancel, type "
                     "'activity cancel'.\r\n");
    return;
  }

  if (!ch->player_specials->surveyed_room)
  {
    send_to_char(ch, "You must first survey to locate any resources here.\r\n");
    return;
  }

  if (world[IN_ROOM(ch)].harvest_material == CRAFT_MAT_NONE ||
      world[IN_ROOM(ch)].harvest_material_amount <= 0)
  {
    send_to_char(ch, "There's nothing here to harvest.\r\n");
    return;
  }

  if (!has_proper_harvesting_tool_equipped(ch))
  {
    show_harvesting_tool_needed(ch);
    return;
  }

  /* Get the harvesting skill for this material type */
  harvest_skill = harvesting_skill_by_material(world[IN_ROOM(ch)].harvest_material);

  if (GET_LEVEL(ch) >= LVL_IMMORT)
    seconds = 1;
  else
  {
    seconds = HARVEST_BASE_TIME;

    /* Apply rapid talent reduction if we have a valid skill */
    if (harvest_skill > 0)
    {
      rapid_reduction = get_rapid_talent_bonus(ch, harvest_skill);
      seconds -= rapid_reduction;
      if (seconds < 1)
        seconds = 1;
    }
  }

  if (!start_craft_activity(ch, SCMD_NEWCRAFT_HARVEST, seconds))
    return;

  send_to_char(ch, "You begin %s.\r\n", harvesting_messages[world[IN_ROOM(ch)].harvest_material]);
  act("$n starts harvesting.", FALSE, ch, 0, 0, TO_ROOM);
}

void show_harvesting_tool_needed(struct char_data *ch)
{
  const char *tool;
  int mat_type, skill;

  if (!ch || IN_ROOM(ch) == NOWHERE)
  {
    send_to_char(ch, "You must be in a valid room to check harvesting tools.\r\n");
    return;
  }

  if ((mat_type = world[IN_ROOM(ch)].harvest_material) == CRAFT_MAT_NONE)
  {
    send_to_char(ch, "There are no harvestable materials in this room.\r\n");
    return;
  }

  /* The tool has_proper_harvesting_tool_equipped() takes: the one for the harvesting skill. */
  switch ((skill = harvesting_skill_by_material(mat_type)))
  {
  case ABILITY_HARVEST_GATHERING:
    tool = "a harvesting sickle";
    break;
  case ABILITY_HARVEST_MINING:
    tool = "a pickaxe";
    break;
  case ABILITY_HARVEST_HUNTING:
    tool = "a skinning knife";
    break;
  case ABILITY_HARVEST_FORESTRY:
    tool = "a wood axe";
    break;
  default:
    send_to_char(ch,
                 "There was an error determining the harvesting skill. Please inform staff.\r\n");
    return;
  }
  send_to_char(ch, "You need %s equipped to harvest %s: a crafting tool made for %s.\r\n", tool,
               crafting_material_nodes[mat_type], ability_names[skill]);
}

/* The one tool rule for the room's harvest: a crafting tool for the skill that harvests the
 * material, worn in that skill's tool slot. */
bool has_proper_harvesting_tool_equipped(struct char_data *ch)
{
  int mat_type;

  if (!ch || IN_ROOM(ch) == NOWHERE)
    return false;

  if ((mat_type = world[IN_ROOM(ch)].harvest_material) == CRAFT_MAT_NONE)
    return false;

  return worn_crafting_tool(ch, harvesting_skill_by_material(mat_type)) != NULL;
}

void gain_craft_exp(struct char_data *ch, int exp, int abil, bool verbose)
{
  int bonus_percentage = 0;
  int bonus_exp = 0;
  int total_exp = exp;
  int old_rank = 0, new_rank = 0;

  // Validate ability/skill type to prevent array out-of-bounds crashes
  if (abil < 0 || abil > NUM_ABILITIES)
  {
    if (verbose)
    {
      send_to_char(ch, "Invalid skill type %d - experience gain cancelled.\r\n", abil);
    }
    return;
  }

  /* Check for insightful talent bonus */
  bonus_percentage = get_insightful_talent_bonus(ch, abil);
  if (bonus_percentage > 0)
  {
    bonus_exp = (exp * bonus_percentage) / 100;
    total_exp = exp + bonus_exp;
  }

  GET_CRAFT_SKILL_EXP(ch, abil) += total_exp;
  if (verbose)
  {
    if (bonus_exp > 0)
    {
      send_to_char(ch,
                   "You've gained %d experience points in the '%s' skill (+%d bonus from "
                   "insightful talent).\r\n",
                   total_exp, ability_names[abil], bonus_exp);
    }
    else
    {
      send_to_char(ch, "You've gained %d experience points in the '%s' skill.\r\n", total_exp,
                   ability_names[abil]);
    }
  }
  /* A large gain can cross several thresholds; every rank it reaches counts. */
  old_rank = get_craft_skill_value(ch, abil);
  new_rank = craft_skill_rank_for_exp(ch, GET_CRAFT_SKILL_EXP(ch, abil));
  if (new_rank > old_rank)
  {
    send_to_char(ch, "\tYYour skill in '%s' has increased from %d to %d!\r\n\tn",
                 ability_names[abil], old_rank, new_rank);
    SET_ABILITY(ch, abil, new_rank);
    /* Award 1 crafting talent point per crafting/harvesting skill level up */
    gain_talent_point(ch, new_rank - old_rank);
  }
}

void show_refine_noargs(struct char_data *ch)
{
  int i, j;

  send_to_char(ch, "To refine you need to add materials and have the appropriate refining "
                   "equipment in the same room as you.\r\n"
                   "You need to specify one of the following command parameters: refine add "
                   "(refine type), refine remove or refine begin.\r\n"
                   "Here are the available refining recipes:\r\n");
  for (i = 1; i < NUM_REFINING_RECIPES; i++)
  {
    send_to_char(ch, "-- %20s (x%d): ", crafting_materials[refining_recipes[i].result[0]],
                 refining_recipes[i].result[1]);
    for (j = 0; j < 3; j++)
    {
      if (refining_recipes[i].materials[j][0] == CRAFT_MAT_NONE)
        continue;
      if (j > 0)
        send_to_char(ch, " & ");
      send_to_char(ch, "%s (x%d)", crafting_materials[refining_recipes[i].materials[j][0]],
                   refining_recipes[i].materials[j][1]);
    }
    send_to_char(ch, " - requires %.*s.\r\n", 9,
                 extra_bits[refining_recipes[i].crafting_station_flag] + 9);
  }
}

static void newcraft_refine(struct char_data *ch, const char *argument)
{
  char arg1[50], arg2[50], output[200];
  int i = 0, recipe = 0, material = 0;
  struct obj_data *obj;
  bool fail = FALSE, station = FALSE;

  two_arguments(argument, arg1, sizeof(arg1), arg2, sizeof(arg2));

  if (!*arg1)
  {
    show_refine_noargs(ch);
    return;
  }

  if (is_abbrev(arg1, "add"))
  {
    if (!*arg2)
    {
      show_refine_noargs(ch);
      return;
    }

    if (GET_CRAFT(ch).refining_result[0] != 0)
    {
      send_to_char(ch,
                   "You've already prepared a refining project for %s. Type 'refine remove' to "
                   "start over.\r\n",
                   crafting_materials[GET_CRAFT(ch).refining_result[0]]);
      return;
    }
    for (i = 0; i < 3; i++)
    {
      if (GET_CRAFT(ch).refining_materials[i][1] != 0)
      {
        send_to_char(ch, "Materials from an earlier refining project are still allocated. Type "
                         "'craft reset refine' to recover them first.\r\n");
        return;
      }
    }

    for (i = 1; i < NUM_REFINING_RECIPES; i++)
    {
      if (is_abbrev(arg2, crafting_materials[refining_recipes[i].result[0]]))
      {
        break;
      }
    }

    if (i >= NUM_REFINING_RECIPES)
    {
      send_to_char(ch, "That is not a valid refining recipe.\r\n");
      return;
    }

    recipe = i;

    for (i = 0; i < 3; i++)
    {
      if ((material = refining_recipes[recipe].materials[i][0]) != 0)
      {
        /* Special handling for dragonmetal: second material can be any hard metal grade 2+ */
        if (recipe == REFINE_RECIPE_DRAGONMETAL && i == 1)
        {
          /* Check for any grade 2+ hard metal */
          int has_hard_metal_grade2 = 0;
          int j = 0;

          for (j = CRAFT_MAT_COPPER; j < NUM_CRAFT_MATS; j++)
          {
            if (craft_group_by_material(j) == CRAFT_GROUP_HARD_METALS && material_grade(j) >= 3 &&
                GET_CRAFT_MAT(ch, j) >= refining_recipes[recipe].materials[i][1])
            {
              has_hard_metal_grade2 = 1;
              break;
            }
          }

          if (!has_hard_metal_grade2)
          {
            send_to_char(
                ch,
                "You need %d units of a grade 3 or higher hard metal to make %d units of %s.\r\n",
                refining_recipes[recipe].materials[i][1], refining_recipes[recipe].result[1],
                crafting_materials[refining_recipes[recipe].result[0]]);
            fail = TRUE;
          }
        }
        else
        {
          if (GET_CRAFT_MAT(ch, material) < refining_recipes[recipe].materials[i][1])
          {
            send_to_char(ch, "You need %d units of %s to make %d units of %s.\r\n",
                         refining_recipes[recipe].materials[i][1],
                         crafting_materials[refining_recipes[recipe].materials[i][0]],
                         refining_recipes[recipe].result[1],
                         crafting_materials[refining_recipes[recipe].result[0]]);
            fail = TRUE;
          }
        }
      }
    }

    for (obj = world[IN_ROOM(ch)].contents; obj; obj = obj->next_content)
    {
      if (OBJ_FLAGGED(obj, refining_recipes[recipe].crafting_station_flag))
      {
        station = TRUE;
        break;
      }
    }

    if (!station)
    {
      send_to_char(ch, "You need a %.*s in the room with you.\r\n", 9,
                   extra_bits[refining_recipes[recipe].crafting_station_flag] + 9);
      fail = TRUE;
    }


    if (fail)
    {
      send_to_char(ch, "You do not meet all of the requirements to refine %s.\r\n",
                   crafting_materials[refining_recipes[recipe].result[0]]);
      return;
    }

    for (i = 0; i < 3; i++)
    {
      if ((material = refining_recipes[recipe].materials[i][0]) != 0)
      {
        /* Special handling for dragonmetal: second material can be any hard metal grade 2+ */
        if (recipe == REFINE_RECIPE_DRAGONMETAL && i == 1)
        {
          /* Find and use the first available grade 2+ hard metal */
          int j = 0;
          for (j = CRAFT_MAT_COPPER; j < NUM_CRAFT_MATS; j++)
          {
            if (craft_group_by_material(j) == CRAFT_GROUP_HARD_METALS && material_grade(j) >= 3 &&
                GET_CRAFT_MAT(ch, j) >= refining_recipes[recipe].materials[i][1])
            {
              material = j;
              GET_CRAFT_MAT(ch, material) -= refining_recipes[recipe].materials[i][1];
              GET_CRAFT(ch).refining_materials[i][0] = material;
              GET_CRAFT(ch).refining_materials[i][1] = refining_recipes[recipe].materials[i][1];
              send_to_char(ch,
                           "You allocate %d units of %s to your refining of %d units of %s.\r\n",
                           refining_recipes[recipe].materials[i][1], crafting_materials[material],
                           refining_recipes[recipe].result[1],
                           crafting_materials[refining_recipes[recipe].result[0]]);
              break;
            }
          }
        }
        else
        {
          GET_CRAFT_MAT(ch, material) -= refining_recipes[recipe].materials[i][1];
          GET_CRAFT(ch).refining_materials[i][0] = material;
          GET_CRAFT(ch).refining_materials[i][1] = refining_recipes[recipe].materials[i][1];
          send_to_char(ch, "You allocate %d units of %s to your refining of %d units of %s.\r\n",
                       refining_recipes[recipe].materials[i][1],
                       crafting_materials[refining_recipes[recipe].materials[i][0]],
                       refining_recipes[recipe].result[1],
                       crafting_materials[refining_recipes[recipe].result[0]]);
        }
      }
    }

    GET_CRAFT(ch).refining_result[0] = refining_recipes[recipe].result[0];
    GET_CRAFT(ch).refining_result[1] = refining_recipes[recipe].result[1];

    send_to_char(ch, "You are ready to begin refining your %s. Type 'refine begin' to execute.\r\n",
                 crafting_materials[refining_recipes[recipe].result[0]]);
    return;
  }
  else if (is_abbrev(arg1, "remove"))
  {
    if (GET_CRAFT(ch).refining_result[0] == 0)
    {
      send_to_char(ch, "You don't have a refining project going.\r\n");
      return;
    }

    if (craft_reset_sections(ch, CR_RESET_REFINE, TRUE, TRUE))
      send_to_char(ch, "You cancel your refining project.\r\n");
    return;
  }
  else if (is_abbrev(arg1, "show") || is_abbrev(arg1, "display") || is_abbrev(arg1, "info"))
  {
    if (GET_CRAFT(ch).refining_result[0] == 0)
    {
      send_to_char(ch, "You have not started a refining project.\r\n");
      return;
    }

    send_to_char(ch, "\tc");
    snprintf(output, sizeof(output), "REFINING %s",
             crafting_materials[GET_CRAFT(ch).refining_result[0]]);
    for (i = 0; (size_t)i < strlen(output); i++)
      output[i] = (char)toupper(output[i]);
    text_line(ch, output, 80, '-', '-');
    send_to_char(ch, "\tc");

    send_to_char(ch, "MATERIALS:\r\n");

    recipe = refining_recipe_for_result(GET_CRAFT(ch).refining_result[0]);
    // materials
    for (i = 0; i < 3; i++)
    {
      if (GET_CRAFT(ch).refining_materials[i][0] != 0)
      {
        send_to_char(ch, "-- %d/%d %s unit%s allocated.\r\n",
                     GET_CRAFT(ch).refining_materials[i][1],
                     refining_recipes[recipe].materials[i][1],
                     crafting_materials[GET_CRAFT(ch).refining_materials[i][0]],
                     GET_CRAFT(ch).refining_materials[i][1] > 1 ? "" : "s");
      }
    }

    send_to_char(ch, "\r\n");

    // result
    send_to_char(ch, "RESULT:\r\n");
    send_to_char(ch, "-- %d unit%s of %s.\r\n", GET_CRAFT(ch).refining_result[1],
                 GET_CRAFT(ch).refining_result[1] > 1 ? "" : "s",
                 crafting_materials[GET_CRAFT(ch).refining_result[0]]);
    send_to_char(ch, "\r\n");

    // dc and skill
    send_to_char(ch, "SKILL CHECK:\r\n");
    send_to_char(ch, "-- 1d20 + %s skill of %d vs. dc of %d.\r\n",
                 ability_names[refining_recipes[recipe].skill],
                 get_craft_skill_value(ch, refining_recipes[recipe].skill),
                 refining_recipes[recipe].dc);

    send_to_char(ch, "\tc");
    draw_line(ch, 80, '-', '-');
    send_to_char(ch, "\tn");

    return;
  }
  else if (is_abbrev(arg1, "begin") || is_abbrev(arg1, "start"))
  {
    if (GET_CRAFT(ch).refining_result[0] == 0)
    {
      send_to_char(ch, "You don't have a refining project going.\r\n");
      return;
    }

    if (is_refine_ready(ch, TRUE))
    {
      send_to_char(
          ch, "Your refining project is not ready yet. Please type: refine add (refine type).\r\n");
      return;
    }

    recipe = refining_recipe_for_result(GET_CRAFT(ch).refining_result[0]);
    if (recipe == 0)
    {
      send_to_char(
          ch,
          "There was an error beginning you refining project. Please inform a staff member.\r\n");
      return;
    }

    /* A held supply order's marker is the method field this work would take over. */
    if (craft_project_holds_supply_order(ch))
      return;

    // Check if the player is in a room with the required crafting station
    int skill = refining_recipes[recipe].skill;
    if (!has_crafting_station_in_room(ch, skill))
    {
      send_to_char(ch, "You need to be in a room with %s to refine this material.\r\n",
                   get_crafting_station_name(skill));
      return;
    }

    if (!start_craft_activity(ch, SCMD_NEWCRAFT_REFINE, 10 * GET_CRAFT(ch).refining_result[1]))
      return;
    send_to_char(ch, "You begin refining %s.\r\n",
                 crafting_materials[GET_CRAFT(ch).refining_result[0]]);
    act("$n starts refining.", FALSE, ch, 0, 0, TO_ROOM);
    return;
  }
  else
  {
    show_refine_noargs(ch);
    return;
  }
}

int get_craft_skill_value(struct char_data *ch, int skill_num)
{
  return GET_ABILITY(ch, skill_num);
}

/* The skill a craft, harvest or golem check adds to its d20: ranks plus the artificer bonuses that
 * compute_ability() adds to other skills. Rank bookkeeping reads get_craft_skill_value(). */
int get_craft_roll_value(struct char_data *ch, int skill_num)
{
  return get_craft_skill_value(ch, skill_num) + artificer_skill_bonus(ch, skill_num);
}

bool is_refine_ready(struct char_data *ch, bool verbose)
{
  bool fail = FALSE;
  int recipe = refining_recipe_for_result(GET_CRAFT(ch).refining_result[0]);

  if (GET_CRAFT(ch).refining_result[0] == 0)
  {
    if (verbose)
      send_to_char(ch, "You haven't set a refining result/type\r\n");
    fail = TRUE;
  }

  if (GET_CRAFT(ch).refining_result[1] == 0)
  {
    if (verbose)
      send_to_char(ch, "You haven't set a refining result/type\r\n");
    fail = TRUE;
  }

  if ((refining_recipes[recipe].materials[0][1] != 0 &&
       (GET_CRAFT(ch).refining_materials[0][1] < refining_recipes[recipe].materials[0][1])))
  {
    if (verbose)
      send_to_char(ch, "You haven't added the primary refining ingredient.\r\n");
    fail = TRUE;
  }

  if ((refining_recipes[recipe].materials[1][1] != 0 &&
       (GET_CRAFT(ch).refining_materials[1][1] < refining_recipes[recipe].materials[1][1])))
  {
    if (verbose)
      send_to_char(ch, "You haven't added the secondary refining ingredient.\r\n");
    fail = TRUE;
  }

  if ((refining_recipes[recipe].materials[2][1] != 0 &&
       (GET_CRAFT(ch).refining_materials[2][1] < refining_recipes[recipe].materials[2][1])))
  {
    if (verbose)
      send_to_char(ch, "You haven't added the tertiary refining ingredient.\r\n");
    fail = TRUE;
  }

  return fail;
}

bool is_valid_craft_ability(int ability)
{
  switch (ability)
  {
  case ABILITY_ACROBATICS:
  case ABILITY_STEALTH:
  case ABILITY_RELIGION:
  case ABILITY_PERCEPTION:
  case ABILITY_ATHLETICS:
  case ABILITY_MEDICINE:
  case ABILITY_INTIMIDATE:
  case ABILITY_CONCENTRATION:
  case ABILITY_SPELLCRAFT:
  case ABILITY_APPRAISE:
  case ABILITY_DISCIPLINE:
  case ABILITY_TOTAL_DEFENSE:
  case ABILITY_ARCANA:
  case ABILITY_RIDE:
  case ABILITY_HISTORY:
  case ABILITY_SLEIGHT_OF_HAND:
  case ABILITY_DECEPTION:
  case ABILITY_PERSUASION:
  case ABILITY_DISABLE_DEVICE:
  case ABILITY_DISGUISE:
  case ABILITY_HANDLE_ANIMAL:
  case ABILITY_INSIGHT:
  case ABILITY_NATURE:
  case ABILITY_USE_MAGIC_DEVICE:
  case ABILITY_PERFORM:
  case ABILITY_CRAFT_WOODWORKING:
  case ABILITY_CRAFT_TAILORING:
  case ABILITY_CRAFT_ALCHEMY:
  case ABILITY_CRAFT_ARMORSMITHING:
  case ABILITY_CRAFT_WEAPONSMITHING:
  case ABILITY_CRAFT_BOWMAKING:
  case ABILITY_CRAFT_JEWELCRAFTING:
  case ABILITY_CRAFT_LEATHERWORKING:
  case ABILITY_CRAFT_TRAPMAKING:
  case ABILITY_CRAFT_POISONMAKING:
  case ABILITY_CRAFT_METALWORKING:
  case ABILITY_CRAFT_FISHING:
  case ABILITY_CRAFT_COOKING:
  case ABILITY_HARVEST_MINING:
  case ABILITY_HARVEST_HUNTING:
  case ABILITY_HARVEST_FORESTRY:
  case ABILITY_HARVEST_GATHERING:
    return TRUE;
  default:
    break;
  }
  return FALSE;
}

int crafting_skill_type(int skill)
{
  switch (skill)
  {
  case ABILITY_CRAFT_WOODWORKING:
  case ABILITY_CRAFT_TAILORING:
  case ABILITY_CRAFT_ARMORSMITHING:
  case ABILITY_CRAFT_WEAPONSMITHING:
  case ABILITY_CRAFT_LEATHERWORKING:
  case ABILITY_CRAFT_JEWELCRAFTING:
  case ABILITY_CRAFT_METALWORKING:
  case ABILITY_CRAFT_ALCHEMY:
    return CRAFT_SKILL_TYPE_CRAFT;

  case ABILITY_HARVEST_MINING:
  case ABILITY_HARVEST_HUNTING:
  case ABILITY_HARVEST_FORESTRY:
  case ABILITY_HARVEST_GATHERING:
    return CRAFT_SKILL_TYPE_HARVEST;

  case ABILITY_CRAFT_BOWMAKING:
  case ABILITY_CRAFT_TRAPMAKING:
  case ABILITY_CRAFT_POISONMAKING:
  case ABILITY_CRAFT_FISHING:
  case ABILITY_CRAFT_COOKING:
    return CRAFT_SKILL_TYPE_NONE;
  default:
    break;
  }
  return CRAFT_SKILL_TYPE_NONE;
}

bool is_valid_craft_feat(int feat)
{
  if (feat <= FEAT_UNDEFINED || feat >= FEAT_LAST_FEAT)
    return FALSE;

  // must bne learnable
  if (!feat_list[feat].can_learn)
    return FALSE;

  // cannot be epic
  if (feat_list[feat].epic)
    return FALSE;

  // no combat feats for now. Requires extra code to pick which weapon that we aren't spending time on yet
  if (!feat_list[feat].combat_feat)
    return FALSE;

  // no skill or spell focus for similar reason
  switch (feat)
  {
  case FEAT_SPELL_FOCUS:
  case FEAT_GREATER_SPELL_FOCUS:
  case FEAT_SKILL_FOCUS:
    return FALSE;
  default:
    break;
  }

  // we only allow general, combat, spellcasting, metamagic, psionic and teamwork feats
  if (feat_list[feat].feat_type == FEAT_TYPE_GENERAL ||
      feat_list[feat].feat_type == FEAT_TYPE_COMBAT ||
      feat_list[feat].feat_type == FEAT_TYPE_SPELLCASTING ||
      feat_list[feat].feat_type == FEAT_TYPE_PSIONIC ||
      feat_list[feat].feat_type == FEAT_TYPE_METAMAGIC ||
      feat_list[feat].feat_type == FEAT_TYPE_TEAMWORK)
    return TRUE;

  return FALSE;
}

bool is_valid_craft_class(int ch_class, int location)
{
  if (!IS_SPELLCASTER_CLASS(ch_class))
    return FALSE;

  if (ch_class == CLASS_WARLOCK)
    return FALSE;

  switch (location)
  {
  case APPLY_SPELL_CIRCLE_1:
  case APPLY_SPELL_CIRCLE_2:
  case APPLY_SPELL_CIRCLE_3:
  case APPLY_SPELL_CIRCLE_4:
    switch (ch_class)
    {
    case CLASS_WIZARD:
    case CLASS_SORCERER:
    case CLASS_BARD:
    case CLASS_INQUISITOR:
    case CLASS_SUMMONER:
    case CLASS_RANGER:
    case CLASS_PALADIN:
    case CLASS_CLERIC:
    case CLASS_DRUID:
    case CLASS_ALCHEMIST:
      return TRUE;
    default:
      break;
    }
    break;
  case APPLY_SPELL_CIRCLE_5:
  case APPLY_SPELL_CIRCLE_6:
    switch (ch_class)
    {
    case CLASS_WIZARD:
    case CLASS_SORCERER:
    case CLASS_BARD:
    case CLASS_INQUISITOR:
    case CLASS_SUMMONER:
    case CLASS_CLERIC:
    case CLASS_DRUID:
    case CLASS_ALCHEMIST:
      return TRUE;
    default:
      break;
    }
    break;
  case APPLY_SPELL_CIRCLE_7:
  case APPLY_SPELL_CIRCLE_8:
  case APPLY_SPELL_CIRCLE_9:
    switch (ch_class)
    {
    case CLASS_WIZARD:
    case CLASS_SORCERER:
    case CLASS_CLERIC:
    case CLASS_DRUID:
      return TRUE;
    default:
      break;
    }
    break;
  default:
    break;
  }
  return FALSE;
}

int craft_recipe_by_type(int type)
{
  switch (type)
  {
  case CRAFT_TYPE_WEAPON:
    return ITEM_WEAPON;
  case CRAFT_TYPE_ARMOR:
    return ITEM_ARMOR;
  case CRAFT_TYPE_MISC:
    return ITEM_WORN;
  case CRAFT_TYPE_INSTRUMENT:
    return ITEM_INSTRUMENT;
  default:
    break;
  }
  return 0;
}

int craft_misc_type_by_wear_loc(int wear_loc)
{
  switch (wear_loc)
  {
  case ITEM_WEAR_FINGER:
  case ITEM_WEAR_NECK:
  case ITEM_WEAR_WRIST:
  case ITEM_WEAR_EAR:
  case ITEM_WEAR_EYES:
  case ITEM_WEAR_FEET:
  case ITEM_WEAR_HANDS:
  case ITEM_WEAR_ABOUT:
  case ITEM_WEAR_WAIST:
  case ITEM_WEAR_FACE:
  case ITEM_WEAR_ANKLE:
  case ITEM_WEAR_SHOULDERS:
    return CRAFT_TYPE_MISC;
  default:
    break;
  }
  return CRAFT_TYPE_NONE;
}

static void craft_activity_progress(struct char_data *ch, void *target, uint32_t completed,
                                    uint32_t total, void *context)
{
  int i;
  char buf[200];

  (void)target;
  (void)context;
  GET_CRAFT(ch).craft_duration = (int)(total - completed);
  if (PRF_FLAGGED(ch, PRF_NO_CRAFT_PROGRESS))
    return;
  switch (GET_CRAFT(ch).crafting_method)
  {
  case SCMD_NEWCRAFT_CREATE:
    if (GET_CRAFT(ch).craft_duration % 5 == 0)
    {
      send_to_char(ch, "Crafting %s. ", GET_CRAFT(ch).short_description);
      for (i = 0; i < GET_CRAFT(ch).craft_duration; i++)
        send_to_char(ch, "*");
      send_to_char(ch, "\r\n");
    }
    break;
  case SCMD_NEWCRAFT_REFINE:
    send_to_char(ch, "Refining %s. ", crafting_materials[GET_CRAFT(ch).refining_result[0]]);
    for (i = 0; i < GET_CRAFT(ch).craft_duration; i++)
      send_to_char(ch, "*");
    send_to_char(ch, "\r\n");
    break;
  case SCMD_NEWCRAFT_SURVEY:
    send_to_char(ch, "Surveying. ");
    for (i = 0; i < GET_CRAFT(ch).craft_duration; i++)
      send_to_char(ch, "*");
    send_to_char(ch, "\r\n");
    break;
  case SCMD_NEWCRAFT_RESIZE:
    send_to_char(ch, "Resizing. ");
    for (i = 0; i < GET_CRAFT(ch).craft_duration; i++)
      send_to_char(ch, "*");
    send_to_char(ch, "\r\n");
    break;
  case SCMD_NEWCRAFT_GOLEM:
  {
    const char *golem_type_names[] = {"", "wood", "stone", "iron"};
    const char *golem_size_names[] = {"small", "medium", "large", "huge"};
    if (GET_CRAFT(ch).craft_duration % 5 == 0)
    {
      send_to_char(ch,
                   "Constructing a %s %s golem. (Turn on 'no craft progress' in prefedit "
                   "to hide this)",
                   golem_size_names[GET_CRAFT(ch).golem_size],
                   golem_type_names[GET_CRAFT(ch).golem_type]);
      for (i = 0; i < GET_CRAFT(ch).craft_duration; i++)
        send_to_char(ch, "*");
      send_to_char(ch, "\r\n");
    }
  }
  break;
  case SCMD_NEWCRAFT_HARVEST:
    if (world[IN_ROOM(ch)].harvest_material_amount <= 0)
    {
      send_to_char(ch, "The resource is depleted.\r\n");
      GET_CRAFT(ch).crafting_method = 0;
      GET_CRAFT(ch).craft_duration = 0;
    }
    else if (GET_CRAFT(ch).craft_duration % 2 == 0)
    {
      snprintf(buf, sizeof(buf), "%s", harvesting_messages[world[IN_ROOM(ch)].harvest_material]);
      CAP(buf);
      send_to_char(ch, "%s. ", buf);
      for (i = 0; i < GET_CRAFT(ch).craft_duration; i++)
        send_to_char(ch, "*");
      send_to_char(ch, "\r\n");
    }
    break;
  case SCMD_NEWCRAFT_SUPPLYORDER:
    if (GET_CRAFT(ch).craft_duration % 5 == 0)
    {
      send_to_char(ch, "Supply Order Requistion #%d. ",
                   GET_CRAFT(ch).supply_num_required - num_supply_order_requisitions_to_go(ch) + 1);
      for (i = 0; i < GET_CRAFT(ch).craft_duration; i++)
        send_to_char(ch, "*");
      send_to_char(ch, "\r\n");
    }
    break;
  default:
    break;
  }
  if (GET_CRAFT(ch).craft_duration == 0)
    primary_activity_cancel(ch, PRIMARY_ACTIVITY_END_RECHECK_FAILED, false);
}

#ifdef LUMINARI_CUTEST
void harvest_complete_for_test(struct char_data *ch)
{
  harvest_complete(ch);
}
#endif

static void craft_activity_complete(struct char_data *ch, void *target, void *context)
{
  int method = (int)(intptr_t)context;

  (void)target;
  GET_CRAFT(ch).craft_duration = 0;
  switch (method)
  {
  case SCMD_NEWCRAFT_CREATE:
    craft_create_complete(ch);
    break;
  case SCMD_NEWCRAFT_REFINE:
    craft_refine_complete(ch);
    break;
  case SCMD_NEWCRAFT_RESIZE:
    craft_resize_complete(ch, target);
    break;
  case SCMD_NEWCRAFT_GOLEM:
    craft_golem_complete(ch);
    break;
  case SCMD_NEWCRAFT_SURVEY:
    survey_complete(ch);
    break;
  case SCMD_NEWCRAFT_HARVEST:
    harvest_complete(ch);
    break;
  case SCMD_NEWCRAFT_SUPPLYORDER:
    craft_supplyorder_complete(ch);
    break;
  default:
    break;
  }
}

static bool craft_activity_recheck(struct char_data *ch, void *target, void *context)
{
  int method = (int)(intptr_t)context;

  if (ch->desc == NULL || STATE(ch->desc) != CON_PLAYING || FIGHTING(ch) != NULL ||
      IN_ROOM(ch) == NOWHERE || GET_CRAFT(ch).craft_duration <= 0 ||
      GET_CRAFT(ch).crafting_method != method)
    return false;
  if (method == SCMD_NEWCRAFT_RESIZE)
    return ((struct obj_data *)target)->carried_by == ch;
  if (target != &world[IN_ROOM(ch)])
    return false;
  if (method == SCMD_NEWCRAFT_HARVEST)
    return world[IN_ROOM(ch)].harvest_material_amount > 0 &&
           has_proper_harvesting_tool_equipped(ch);
  if (method == SCMD_NEWCRAFT_CREATE || method == SCMD_NEWCRAFT_SUPPLYORDER)
    return has_crafting_station_in_room(ch, get_craft_project_skill(ch));
  if (method == SCMD_NEWCRAFT_REFINE)
    return has_crafting_station_in_room(
        ch, refining_recipes[refining_recipe_for_result(GET_CRAFT(ch).refining_result[0])].skill);
  return true;
}

static void craft_activity_ended(struct char_data *ch, enum primary_activity_end_reason reason,
                                 void *context)
{
  (void)context;
  /* Offline work pauses: CrDu remains the authoritative saved remainder.
   * Ordinary cancellations keep project materials available for reset/refund. */
  if (reason == PRIMARY_ACTIVITY_END_SHUTDOWN || reason == PRIMARY_ACTIVITY_END_EXTRACTED ||
      ch->desc == NULL)
    return;
  GET_CRAFT(ch).craft_duration = 0;
  if (GET_CRAFT(ch).crafting_method == SCMD_NEWCRAFT_SURVEY)
    ch->player_specials->surveyed_room = false;
  /* The golem fields keep a cancelled golem project; its method only marked the running work. */
  else if (GET_CRAFT(ch).crafting_method == SCMD_NEWCRAFT_GOLEM)
    GET_CRAFT(ch).crafting_method = 0;
}

static bool start_craft_activity(struct char_data *ch, int method, int seconds)
{
  struct primary_activity_definition definition = {0};
  struct primary_activity_snapshot snapshot;
  struct domain_entity_handle target, actor;
  struct obj_data *object;
  int old_method, old_duration;

  if (ch == NULL || IS_NPC(ch) || seconds <= 0 || ch->desc == NULL ||
      STATE(ch->desc) != CON_PLAYING || IN_ROOM(ch) == NOWHERE || FIGHTING(ch) != NULL ||
      primary_activity_snapshot(ch, &snapshot))
    return false;
  target = domain_event_room_handle(IN_ROOM(ch));
  if (method == SCMD_NEWCRAFT_RESIZE)
  {
    object = find_obj_rnum_in_inventory(ch, GET_CRAFT(ch).craft_obj_rnum);
    if (object == NULL)
      return false;
    target = domain_event_object_handle(object);
  }
  switch (method)
  {
  case SCMD_NEWCRAFT_CREATE:
    definition.display_name = "crafting an item";
    break;
  case SCMD_NEWCRAFT_REFINE:
    definition.display_name = "refining materials";
    break;
  case SCMD_NEWCRAFT_RESIZE:
    definition.display_name = "resizing equipment";
    break;
  case SCMD_NEWCRAFT_GOLEM:
    definition.display_name = "constructing a golem";
    break;
  case SCMD_NEWCRAFT_SURVEY:
    definition.display_name = "surveying";
    break;
  case SCMD_NEWCRAFT_HARVEST:
    definition.display_name = "harvesting";
    break;
  case SCMD_NEWCRAFT_SUPPLYORDER:
    definition.display_name = "working on a supply order";
    break;
  default:
    return false;
  }
  definition.type = PRIMARY_ACTIVITY_CRAFT;
  definition.capabilities = PRIMARY_ACTIVITY_CAP_HANDS | PRIMARY_ACTIVITY_CAP_ATTENTION;
  definition.traits = PRIMARY_ACTIVITY_TRAIT_STATIONARY | PRIMARY_ACTIVITY_TRAIT_HANDS_OCCUPIED;
  definition.progress_model = PRIMARY_ACTIVITY_PROGRESS_PROGRESSIVE;
  definition.total_steps = (uint32_t)seconds;
  definition.step_interval = PASSES_PER_SEC;
  definition.wall_clock = true;
  definition.movement_response = PRIMARY_ACTIVITY_RESPONSE_CANCEL;
  definition.combat_response = PRIMARY_ACTIVITY_RESPONSE_CANCEL;
  definition.damage_response = PRIMARY_ACTIVITY_RESPONSE_CANCEL;
  definition.target_loss_response = PRIMARY_ACTIVITY_RESPONSE_CANCEL;
  definition.command_response = PRIMARY_ACTIVITY_RESPONSE_REJECT;
  definition.recheck = craft_activity_recheck;
  definition.progress = craft_activity_progress;
  definition.complete = craft_activity_complete;
  definition.ended = craft_activity_ended;
  /* NOLINTNEXTLINE(performance-no-int-to-ptr) -- the method number, never dereferenced */
  definition.context = (void *)(intptr_t)method;
  old_method = GET_CRAFT(ch).crafting_method;
  old_duration = GET_CRAFT(ch).craft_duration;
  GET_CRAFT(ch).crafting_method = method;
  GET_CRAFT(ch).craft_duration = seconds;
  actor = domain_event_character_handle(ch);
  if (!primary_activity_start(ch, target, &definition))
  {
    GET_CRAFT(ch).crafting_method = old_method;
    GET_CRAFT(ch).craft_duration = old_duration;
    send_to_char(ch, "Your crafting task could not be scheduled. Please try again.\r\n");
    return false;
  }
  ch = domain_event_world_resolve_character(actor);
  return ch != NULL && primary_activity_snapshot(ch, &snapshot) &&
         snapshot.type == PRIMARY_ACTIVITY_CRAFT;
}

void resume_craft_activity(struct char_data *ch)
{
  struct primary_activity_snapshot snapshot;

  if (ch == NULL || IS_NPC(ch) || GET_CRAFT(ch).craft_duration <= 0 ||
      primary_activity_snapshot(ch, &snapshot))
    return;
  (void)start_craft_activity(ch, GET_CRAFT(ch).crafting_method, GET_CRAFT(ch).craft_duration);
}

ACMD(do_setmaterial)
{
  int i = 0, j = 0, type = 0, amount = 0;
  char target[100], mat_type[100], mat_amount[100], buf[200];
  struct char_data *tch = NULL;

  three_arguments(argument, target, sizeof(target), mat_type, sizeof(mat_type), mat_amount,
                  sizeof(mat_amount));

  if (!*target || !*mat_type || !*mat_amount)
  {
    send_to_char(ch, "You need to specify whose materials to change, the material type, and how "
                     "many to give/reduce.\r\n"
                     "Eg. setmaterial gicker alchemical-silver 10.\r\n"
                     "This will set gicker's alchemical silver material count to 10.\r\n");
    return;
  }

  if (!(tch = get_char_vis(ch, target, NULL, FIND_CHAR_WORLD)))
  {
    send_to_char(ch, "There is no one by that name online.\r\n");
    return;
  }

  if (IS_NPC(tch))
  {
    send_to_char(ch, "You cannot set materials on NPCs.\r\n");
    return;
  }

  for (i = 1; i < NUM_CRAFT_MATS; i++)
  {
    for (j = 0; (size_t)j < strlen(mat_type); j++)
      if (mat_type[j] == '-')
        mat_type[j] = ' ';
    if (is_abbrev(mat_type, crafting_materials[i]))
    {
      type = i;
      break;
    }
  }

  if (type == 0)
  {
    for (i = 1; i < NUM_CRAFT_MOTES; i++)
    {
      for (j = 0; (size_t)j < strlen(mat_type); j++)
        if (mat_type[j] == '-')
          mat_type[j] = ' ';
      if (is_abbrev(mat_type, crafting_motes[i]))
      {
        type = i;
        break;
      }
    }
    if (type == 0)
    {
      send_to_char(ch, "That is not a valid crafting material. If the material name has multiple "
                       "words, connect them with a dash - instead of a space.\r\n");
      return;
    }
    if ((amount = parse_int(mat_amount)) == 0)
    {
      send_to_char(ch, "You must specify a positive or negative number. Positive will give mote "
                       "units, negative will take them away.\r\n");
      return;
    }
    else
    {
      GET_CRAFT_MOTES(tch, type) = amount;
      if (GET_CRAFT_MOTES(tch, type) < 0)
      {
        snprintf(buf, sizeof(buf), "$n has set your %s units to 0.", crafting_motes[type]);
        act(buf, FALSE, ch, 0, tch, TO_VICT);
        snprintf(buf, sizeof(buf), "You have set $N's %s units to 0.", crafting_motes[type]);
        act(buf, FALSE, ch, 0, tch, TO_CHAR);
        GET_CRAFT_MOTES(tch, type) = 0;
      }
      else
      {
        snprintf(buf, sizeof(buf), "$n has set your %s units to %d.", crafting_motes[type],
                 GET_CRAFT_MOTES(tch, type));
        act(buf, FALSE, ch, 0, tch, TO_VICT);
        snprintf(buf, sizeof(buf), "You have set $N's %s units to %d.", crafting_motes[type],
                 GET_CRAFT_MOTES(tch, type));
        act(buf, FALSE, ch, 0, tch, TO_CHAR);
      }
      return;
    }
  }

  if ((amount = parse_int(mat_amount)) == 0)
  {
    send_to_char(ch, "You must specify a positive or negative number. Positive will give material "
                     "units, negative will take them away.\r\n");
    return;
  }
  else
  {
    GET_CRAFT_MAT(tch, type) = amount;
    if (GET_CRAFT_MAT(tch, type) < 0)
    {
      snprintf(buf, sizeof(buf), "$n has set your %s material units to 0.",
               crafting_materials[type]);
      act(buf, FALSE, ch, 0, tch, TO_VICT);
      snprintf(buf, sizeof(buf), "You have set $N's %s material units to 0.",
               crafting_materials[type]);
      act(buf, FALSE, ch, 0, tch, TO_CHAR);
      GET_CRAFT_MAT(tch, type) = 0;
    }
    else
    {
      snprintf(buf, sizeof(buf), "$n has set your %s material units to %d.",
               crafting_materials[type], GET_CRAFT_MAT(tch, type));
      act(buf, FALSE, ch, 0, tch, TO_VICT);
      snprintf(buf, sizeof(buf), "You have set $N's %s material units to %d.",
               crafting_materials[type], GET_CRAFT_MAT(tch, type));
      act(buf, FALSE, ch, 0, tch, TO_CHAR);
    }
  }
}

ACMD(do_list_craft_materials)
{
  char arg[MAX_INPUT_LENGTH];
  char arg2[MAX_INPUT_LENGTH];
  char buf[MAX_INPUT_LENGTH];
  struct obj_data *obj = NULL;
  int craft_material = CRAFT_MAT_NONE;
  int quantity = 1;
  int i = 0, mat = 0, count = 0;

  half_chop_c(argument, arg, sizeof(arg), arg2, sizeof(arg2));

  /* Handle 'list_craft_materials store <item>' */
  if (*arg && !str_cmp(arg, "store"))
  {
    if (!*arg2)
    {
      send_to_char(ch, "Store which item?\r\n");
      return;
    }

    /* Find the item in inventory */
    if (!(obj = get_obj_in_list_vis(ch, arg2, NULL, ch->carrying)))
    {
      send_to_char(ch, "You don't have %s %s.\r\n", AN(arg2), arg2);
      return;
    }

    /* Check if it's a material item */
    if (GET_OBJ_TYPE(obj) != ITEM_MATERIAL)
    {
      send_to_char(ch, "%s is not a crafting material.\r\n", CAP(GET_OBJ_SHORT(obj)));
      return;
    }

    /* Get quantity from object (VAL 0) */
    quantity = MAX(1, GET_OBJ_VAL(obj, 0));
    craft_material = craft_material_from_object(obj);

    if (craft_material == CRAFT_MAT_NONE)
    {
      send_to_char(ch, "%s cannot be stored as crafting material.\r\n", CAP(GET_OBJ_SHORT(obj)));
      return;
    }

    /* A refused credit leaves the object in the inventory. */
    if (craft_balance_add(ch, craft_material, quantity))
    {
      send_to_char(ch, "You store %d unit%s of %s.\r\n", quantity, quantity == 1 ? "" : "s",
                   crafting_materials[craft_material]);
      extract_obj(obj);
    }
    else
    {
      send_to_char(ch, "You don't have enough storage space for that material.\r\n");
    }

    return;
  }

  /* Handle 'list_craft_materials unstore <# to unstore> <name of material>' */
  if (*arg && !str_cmp(arg, "unstore")) // disabled for now
  {
    char quantity_str[MAX_INPUT_LENGTH];
    char material_name_buf[MAX_INPUT_LENGTH];
    int unstore_quantity = 0;
    int material_type = CRAFT_MAT_NONE;
    int j = 0;
    struct obj_data *new_mat_obj = NULL;
    int obj_material = MATERIAL_UNDEFINED;

    /* Parse arguments using half_chop: unstore <qty> <material> */
    half_chop(arg2, quantity_str, material_name_buf);

    if (!*quantity_str || !*material_name_buf)
    {
      send_to_char(ch, "Usage: craftmaterials unstore <quantity> <material name>\r\n");
      send_to_char(ch, "Example: craftmaterials unstore 5 copper\r\n");
      return;
    }

    unstore_quantity = parse_int(quantity_str);

    if (unstore_quantity <= 0)
    {
      send_to_char(ch, "You must unstore at least 1 unit.\r\n");
      return;
    }

    /* Find the material type by name */
    for (j = 0; j < NUM_CRAFT_MATS; j++)
    {
      if (is_abbrev(material_name_buf, crafting_materials[j]))
      {
        material_type = j;
        break;
      }
    }

    if (material_type == CRAFT_MAT_NONE)
    {
      send_to_char(ch, "Unknown material '%s'.\r\n", material_name_buf);
      return;
    }

    if (GET_CRAFT_MAT(ch, material_type) < unstore_quantity)
    {
      send_to_char(
          ch, "You only have %d unit%s of %s stored.\r\n", GET_CRAFT_MAT(ch, material_type),
          GET_CRAFT_MAT(ch, material_type) == 1 ? "" : "s", crafting_materials[material_type]);
      return;
    }

    /* Create ITEM_MATERIAL object */
    if ((new_mat_obj = read_object(ITEM_PROTOTYPE, VIRTUAL)) == NULL)
    {
      send_to_char(ch, "Error: Could not create material object.\r\n");
      return;
    }

    /* Convert craft material type to object material */
    obj_material = craft_material_to_obj_material(material_type);

    /* Set up the material object */
    GET_OBJ_TYPE(new_mat_obj) = ITEM_MATERIAL;
    GET_OBJ_MATERIAL(new_mat_obj) = obj_material;
    GET_OBJ_VAL(new_mat_obj, 0) = unstore_quantity;
    GET_OBJ_VAL(new_mat_obj, 1) = material_type; /* read back by 'store' */
    GET_OBJ_VAL(new_mat_obj, 2) = 0;
    GET_OBJ_VAL(new_mat_obj, 3) = 0;

    /* Set keywords for interaction */
    snprintf(buf, sizeof(buf), "material %s bundle", crafting_materials[material_type]);
    new_mat_obj->name = strdup(buf);

    /* Set short description */
    snprintf(buf, sizeof(buf), "bundle of %d %s", unstore_quantity,
             crafting_materials[material_type]);
    new_mat_obj->short_description = strdup(buf);

    /* Set long description */
    snprintf(buf, sizeof(buf), "A bundle of %d %s material (%d unit%s) lies here.",
             unstore_quantity, crafting_materials[material_type], unstore_quantity,
             unstore_quantity == 1 ? "" : "s");
    new_mat_obj->description = strdup(buf);

    /* Give to player */
    obj_to_char(new_mat_obj, ch);

    /* Deduct from storage */
    GET_CRAFT_MAT(ch, material_type) -= unstore_quantity;

    send_to_char(ch, "You unstore %d unit%s of %s.\r\n", unstore_quantity,
                 unstore_quantity == 1 ? "" : "s", crafting_materials[material_type]);

    return;
  }

  /* Handle invalid arguments */
  if (*arg)
  {
    send_to_char(ch, "Usage: craftmaterials [store <item>] [unstore <quantity> <material>]\r\n");
    send_to_char(ch, "  craftmaterials        - Show your stored materials\r\n");
    send_to_char(ch, "  craftmaterials store <item> - Store a material item\r\n");
    send_to_char(ch, "  craftmaterials unstore <qty> <material> - Unstore materials\r\n");
    return;
  }

  /* Show crafting materials by default */

  send_to_char(ch, "\tc");
  text_line(ch, "HARD METALS", 80, '-', '-');
  send_to_char(ch, "\tn");

  for (i = 1; i < NUM_CRAFT_MATS; i++)
  {
    mat = materials_sort_info[i];
    if (craft_group_by_material(mat) != CRAFT_GROUP_HARD_METALS)
      continue;
    send_to_char(ch, "%5d %-20s ", GET_CRAFT_MAT(ch, mat), crafting_materials[mat]);
    if ((count % 3) == 2)
      send_to_char(ch, "\r\n");
    count++;
  }

  if ((count % 3) == 1)
    send_to_char(ch, "\r\n");

  count = 0;
  send_to_char(ch, "\tc");
  text_line(ch, "SOFT METALS", 80, '-', '-');
  send_to_char(ch, "\tn");

  for (i = 1; i < NUM_CRAFT_MATS; i++)
  {
    mat = materials_sort_info[i];
    if (craft_group_by_material(mat) != CRAFT_GROUP_SOFT_METALS)
      continue;
    send_to_char(ch, "%5d %-20s ", GET_CRAFT_MAT(ch, mat), crafting_materials[mat]);
    if ((count % 3) == 2)
      send_to_char(ch, "\r\n");
    count++;
  }

  if ((count % 3) == 0)
    send_to_char(ch, "\r\n");
  send_to_char(ch, "\r\n");

  count = 0;
  send_to_char(ch, "\tc");
  text_line(ch, "HIDES", 80, '-', '-');
  send_to_char(ch, "\tn");

  for (i = 1; i < NUM_CRAFT_MATS; i++)
  {
    mat = materials_sort_info[i];
    if (craft_group_by_material(mat) != CRAFT_GROUP_HIDES)
      continue;
    send_to_char(ch, "%5d %-20s ", GET_CRAFT_MAT(ch, mat), crafting_materials[mat]);
    if ((count % 3) == 2)
      send_to_char(ch, "\r\n");
    count++;
  }

  if ((count % 3) == 0)
    send_to_char(ch, "\r\n");
  send_to_char(ch, "\r\n");

  count = 0;
  send_to_char(ch, "\tc");
  text_line(ch, "WOOD", 80, '-', '-');
  send_to_char(ch, "\tn");

  for (i = 1; i < NUM_CRAFT_MATS; i++)
  {
    mat = materials_sort_info[i];
    if (craft_group_by_material(mat) != CRAFT_GROUP_WOOD)
      continue;
    send_to_char(ch, "%5d %-20s ", GET_CRAFT_MAT(ch, mat), crafting_materials[mat]);
    if ((count % 3) == 2)
      send_to_char(ch, "\r\n");
    count++;
  }

  if ((count % 3) == 1)
    send_to_char(ch, "\r\n");

  count = 0;
  send_to_char(ch, "\tc");
  text_line(ch, "CLOTH", 80, '-', '-');
  send_to_char(ch, "\tn");

  for (i = 1; i < NUM_CRAFT_MATS; i++)
  {
    mat = materials_sort_info[i];
    if (craft_group_by_material(mat) != CRAFT_GROUP_CLOTH)
      continue;
    send_to_char(ch, "%5d %-20s ", GET_CRAFT_MAT(ch, mat), crafting_materials[mat]);
    if ((count % 3) == 2)
      send_to_char(ch, "\r\n");
    count++;
  }

  if ((count % 3) == 0)
    send_to_char(ch, "\r\n");
  send_to_char(ch, "\r\n");

  count = 0;
  send_to_char(ch, "\tc");
  text_line(ch, "STONE", 80, '-', '-');
  send_to_char(ch, "\tn");

  for (i = 1; i < NUM_CRAFT_MATS; i++)
  {
    mat = materials_sort_info[i];
    if (craft_group_by_material(mat) != CRAFT_GROUP_STONE)
      continue;
    send_to_char(ch, "%5d %-20s ", GET_CRAFT_MAT(ch, mat), crafting_materials[mat]);
    if ((count % 3) == 2)
      send_to_char(ch, "\r\n");
    count++;
  }

  if ((count % 3) == 0)
    send_to_char(ch, "\r\n");
  send_to_char(ch, "\r\n");

  count = 0;
  send_to_char(ch, "\tc");
  text_line(ch, "REFINING MATERIALS", 80, '-', '-');
  send_to_char(ch, "\tn");

  for (i = 1; i < NUM_CRAFT_MATS; i++)
  {
    mat = materials_sort_info[i];
    if (craft_group_by_material(mat) != CRAFT_GROUP_REFINING)
      continue;
    send_to_char(ch, "%5d %-20s ", GET_CRAFT_MAT(ch, mat), crafting_materials[mat]);
    if ((count % 3) == 2)
      send_to_char(ch, "\r\n");
    count++;
  }

  if ((count % 3) == 0)
    send_to_char(ch, "\r\n");
  send_to_char(ch, "\r\n");

  count = 0;
  send_to_char(ch, "\tc");
  text_line(ch, "ELEMENTAL MOTES", 80, '-', '-');
  send_to_char(ch, "\tn");

  for (i = 1; i < NUM_CRAFT_MOTES; i++)
  {
    send_to_char(ch, "%5d %-20s ", GET_CRAFT_MOTES(ch, i), crafting_motes[i]);
    if ((count % 3) == 2)
      send_to_char(ch, "\r\n");
    count++;
  }

  if ((count % 3) == 0)
    send_to_char(ch, "\r\n");
  send_to_char(ch, "\r\n");

  send_to_char(ch, "\tc");
  draw_line(ch, 80, '-', '-');
  send_to_char(ch, "\tn");
}

static int compare_materials(const void *x, const void *y)
{
  int a = *(const int *)x, b = *(const int *)y;

  return strcmp(crafting_materials[a], crafting_materials[b]);
}

/* sort materials called at boot up */
void sort_materials(void)
{
  int a;

  /* initialize array, avoiding reserved. */
  for (a = 1; a < NUM_CRAFT_MATS; a++)
    materials_sort_info[a] = a;

  qsort(&materials_sort_info[1], NUM_CRAFT_MATS - 1, sizeof(int), compare_materials);
}

int craft_skill_level_exp(struct char_data *ch, int level)
{
  if (level == 0)
    return 0;
  else
    return (level * 1000) + craft_skill_level_exp(ch, level - 1);
}

/* The highest rank whose cumulative requirement exp meets. Ranks are stored in a ubyte, so the
 * result stops at UCHAR_MAX. */
int craft_skill_rank_for_exp(struct char_data *ch, int exp)
{
  int rank = 0;

  while (rank < UCHAR_MAX && exp >= craft_skill_level_exp(ch, rank + 1))
    rank++;
  return rank;
}

int get_level_adjustment_by_apply_and_modifier(int apply, int mod, int btype)
{
  if (!is_valid_apply(apply) || mod == 0 || btype == BONUS_TYPE_UNDEFINED)
    return 0;

  int level_adj = 0; // this is the level adjustment returned, added to the object min level to use
  double div = 1.0;  // this is how much to divide the modifier by.

  switch (apply)
  {
  case APPLY_STR:
  case APPLY_DEX:
  case APPLY_INT:
  case APPLY_WIS:
  case APPLY_CON:
  case APPLY_CHA:
  case APPLY_SPELL_PENETRATION:
  case APPLY_PSP_REGEN:
  case APPLY_HP_REGEN:
  case APPLY_FAST_HEALING:
  case APPLY_DAMROLL:
  case APPLY_SKILL:
    div = 6.0;
    break;

  case APPLY_HIT:
    div = 0.5;
    break;

  case APPLY_RES_FIRE:
  case APPLY_RES_SLICE:
  case APPLY_RES_ELECTRIC:
  case APPLY_RES_SOUND:
  case APPLY_RES_COLD:
  case APPLY_RES_PUNCTURE:
  case APPLY_RES_POISON:
  case APPLY_RES_WATER:
  case APPLY_RES_EARTH:
  case APPLY_RES_ACID:
  case APPLY_RES_AIR:
  case APPLY_RES_FORCE:
  case APPLY_RES_ILLUSION:
  case APPLY_RES_ENERGY:
  case APPLY_RES_HOLY:
  case APPLY_RES_MENTAL:
  case APPLY_RES_LIGHT:
  case APPLY_RES_UNHOLY:
  case APPLY_RES_DISEASE:
  case APPLY_RES_NEGATIVE:
  case APPLY_POWER_RES:
  case APPLY_SPELL_DURATION:
  case APPLY_SPELL_POTENCY:
  case APPLY_ENCUMBRANCE:
    div = 3.0;
    break;

  case APPLY_SAVING_REFL:
  case APPLY_SAVING_WILL:
  case APPLY_SAVING_FORT:
  case APPLY_INITIATIVE:
  case APPLY_AC_NEW:
    div = 5.0;
    break;

  case APPLY_PSP:
    div = 1.0;
    break;

  case APPLY_SPELL_CIRCLE_1:
  case APPLY_SPELL_CIRCLE_2:
  case APPLY_SPELL_CIRCLE_3:
  case APPLY_SPELL_RES:
  case APPLY_SPELL_DC:
    div = 10.0;
    break;
  case APPLY_SPELL_CIRCLE_4:
  case APPLY_SPELL_CIRCLE_5:
  case APPLY_SPELL_CIRCLE_6:
    div = 20.0;
    break;
  case APPLY_SPELL_CIRCLE_7:
  case APPLY_SPELL_CIRCLE_8:
  case APPLY_SPELL_CIRCLE_9:
  case APPLY_FEAT:
    div = 30.0;
    break;

  case APPLY_MOVE:
    div = 0.3;
    break;

  case APPLY_MV_REGEN:
    div = 0.6;
    break;

  case APPLY_HITROLL:
    div = 7.5;
    break;
  default:
    break;
  }

  if (btype == BONUS_TYPE_ENHANCEMENT)
    div /= 2;

  level_adj = MAX(1, (int)(mod * div));

  return level_adj;
}

int get_level_adjustment_by_enhancement_bonus(int bonus_amt)
{
  return (int)(bonus_amt * 3.75);
}

int get_craft_obj_level(struct obj_data *obj, struct char_data *ch)
{
  if (!obj)
    return 1;

  int i = 0, level = 0;

  for (i = 0; i < MAX_OBJ_AFFECT; i++)
  {
    if (!is_valid_apply(obj->affected[i].location))
      continue;
    if (obj->affected[i].modifier == 0)
      continue;
    if (obj->affected[i].bonus_type != BONUS_TYPE_UNIVERSAL &&
        obj->affected[i].bonus_type != BONUS_TYPE_ENHANCEMENT)
      continue;
    level += get_level_adjustment_by_apply_and_modifier(
        obj->affected[i].location, obj->affected[i].modifier, obj->affected[i].bonus_type);
    // send_to_char(ch, "%s (%s) +%d = %d\r\n",
    //     apply_types[obj->affected[i].location], bonus_types[obj->affected[i].bonus_type], obj->affected[i].modifier,
    //     get_level_adjustment_by_apply_and_modifier(obj->affected[i].location, obj->affected[i].modifier, obj->affected[i].bonus_type));
  }

  if (GET_OBJ_TYPE(obj) == ITEM_WEAPON || GET_OBJ_TYPE(obj) == ITEM_ARMOR)
  {
    level += get_level_adjustment_by_enhancement_bonus(GET_OBJ_VAL(obj, 4));
    // send_to_char(ch, "Enh +%d = %d\r\n", GET_OBJ_VAL(obj, 4), get_level_adjustment_by_enhancement_bonus(GET_OBJ_VAL(obj, 4)));
  }

  // material adjustment
  level += get_craft_material_final_level_adjustment(ch);
  // send_to_char(ch, "Material Adjustment = %d\r\n", get_craft_material_final_level_adjustment(ch));

  // crafdter's attempted level adjustment
  level += GET_CRAFT(ch).level_adjust;

  return level;
}

int get_craft_project_level(struct char_data *ch)
{
  int i = 0, level = 0;

  // bonuses
  for (i = 0; i < MAX_OBJ_AFFECT; i++)
  {
    if (!is_valid_apply(GET_CRAFT(ch).affected[i].location))
      continue;
    if (GET_CRAFT(ch).affected[i].modifier == 0)
      continue;
    if (GET_CRAFT(ch).affected[i].bonus_type != BONUS_TYPE_UNIVERSAL &&
        GET_CRAFT(ch).affected[i].bonus_type != BONUS_TYPE_ENHANCEMENT)
      continue;
    level += get_level_adjustment_by_apply_and_modifier(GET_CRAFT(ch).affected[i].location,
                                                        GET_CRAFT(ch).affected[i].modifier,
                                                        GET_CRAFT(ch).affected[i].bonus_type);
  }

  // enhancement bonus
  if (GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_WEAPON ||
      GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_ARMOR)
    level += get_level_adjustment_by_enhancement_bonus(GET_CRAFT(ch).enhancement);

  // material adjustment
  level += get_craft_material_final_level_adjustment(ch);

  if (GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_INSTRUMENT)
    level += get_crafting_instrument_dc_modifier(ch);

  return MAX(1, level);
}

int get_craft_material_final_level_adjustment(struct char_data *ch)
{
  int i = 0, level = 0, mat = 0, num_mats = 0, total_mats = 0, mat_level = 0;

  for (i = 0; i < NUM_CRAFT_GROUPS; i++)
  {
    mat = GET_CRAFT(ch).materials[i][0];
    num_mats = GET_CRAFT(ch).materials[i][1];
    if (mat != CRAFT_MAT_NONE && num_mats > 0)
    {
      mat_level += craft_material_level_adjustment(mat) * num_mats;
      total_mats += num_mats;
    }
  }
  // the material level adjustment is the average adjustment for all materials
  if (total_mats > 0)
    level -= (mat_level / total_mats);

  return level;
}

ACMD(do_craftbonuses)
{
  int i = 0, count = 0;

  send_to_char(ch, "\tCPOSSIBLE CRAFTING BONUSES\tn\r\n");
  send_to_char(ch, "\tc");
  draw_line(ch, 80, '-', '-');
  send_to_char(ch, "\tn");

  for (i = 0; i < NUM_APPLIES; i++)
  {
    if (!is_valid_apply(i))
      continue;
    send_to_char(ch, "%-25s ", apply_types[i]);
    if ((count % 3) == 2)
      send_to_char(ch, "\r\n");
    count++;
  }
  if ((count % 3) == 0)
    send_to_char(ch, "\r\n");
}

/* One score in every configuration: the craft and harvest ability ranks. */
ACMD(do_craft_score)
{
  show_craft_score(ch, argument);
}

ACMD(do_craft_score_new)
{
  show_craft_score(ch, argument);
}

struct obj_data *find_obj_rnum_in_inventory(struct char_data *ch, obj_rnum obj_rnum_id)
{
  struct obj_data *obj;

  for (obj = ch->carrying; obj; obj = obj->next_content)
  {
    if (GET_OBJ_RNUM(obj) == obj_rnum_id)
      return obj;
  }
  return NULL;
}

void craft_resize_complete(struct char_data *ch, struct obj_data *obj)
{
  int skill, cmat, size, dc;

  if (obj == NULL || obj->carried_by != ch)
  {
    send_to_char(ch,
                 "There's an issue with your resize project. Please inform a staff member.\r\n");
    return;
  }

  cmat = GET_CRAFT(ch).resize_mat_type;
  size = GET_CRAFT(ch).new_size;
  skill = harvesting_skill_by_material(cmat);

  dc = MAX(RESIZE_BASE_DC, GET_OBJ_LEVEL(obj));

  // skill check to determine success or failure
  if (!create_craft_skill_check(ch, obj, skill, "resize", RESIZE_BASE_EXP / 2, dc, CR_RESET_RESIZE))
  {
    // failure means we end things here.
    return;
  }

  gain_craft_exp(ch, MAX(RESIZE_BASE_EXP, GET_OBJ_LEVEL(obj) * RESIZE_BASE_EXP / 5), skill, TRUE);

  send_to_char(ch, "You've resized %s to %s!\r\n", obj->short_description, sizes[size]);
  GET_OBJ_SIZE(obj) = size;
  reset_crafting_obj(ch);
  GET_CRAFT(ch).new_size = GET_CRAFT(ch).resize_mat_type = GET_CRAFT(ch).resize_mat_num = 0;
}

/**
 * Retrieves the description of a supply order item for a given character.
 *
 * @param ch The character for which to retrieve the supply order item description.
 * @return A pointer to the description of the supply order item.
 */
const char *get_supply_order_item_desc(struct char_data *ch)
{
  int recipe = get_current_craft_project_recipe(ch);
  int variant = GET_CRAFT(ch).craft_variant;

  if (recipe <= CRAFT_RECIPE_NONE || variant == -1)
  {
    return "unknown item";
  }

  // Validate array bounds to prevent crashes
  if (recipe < 0 || recipe >= NUM_CRAFTING_RECIPES || variant < 0 || variant >= NUM_CRAFT_VARIANTS)
  {
    return "invalid item";
  }

  // Don't use strdup to avoid memory management issues
  // Return pointer to static string instead
  return crafting_recipes[recipe].variant_descriptions[variant];
}

int determine_supply_order_exp(struct char_data *ch)
{
  int base = NSUPPLY_ORDER_BASE_EXP, exp = 0;
  int mat_level_adj[NUM_CRAFT_GROUPS] = {0, 0, 0, 0, 0, 0, 0, 0};
  int recipe = 0, variant = 0, i = 0, j = 0;
  int material = 0, num_mats = 0, level_adj = 0, group = 0, total_mats = 0;

  recipe = get_current_craft_project_recipe(ch);
  variant = GET_CRAFT(ch).craft_variant;

  if (recipe <= CRAFT_RECIPE_NONE || variant == -1)
  {
    return 0;
  }

  for (i = 0; i < NUM_CRAFT_VARIANTS; i++)
  {
    for (j = 0; j < 3; j++)
    {
      material = crafting_recipes[recipe].materials[j][i][0];
      num_mats = crafting_recipes[recipe].materials[j][i][1];
      if (material == CRAFT_MAT_NONE || num_mats == 0)
        continue;
      total_mats += num_mats;
      group = craft_group_by_material(material);
      level_adj = MAX(1, 1 + craft_material_level_adjustment(material));
      mat_level_adj[group] = level_adj * num_mats;
    }
  }

  for (i = 0; i < NUM_CRAFT_GROUPS; i++)
  {
    if (mat_level_adj[i] > 0)
      exp += mat_level_adj[i] * 3;
  }

  // Prevent division by zero crash
  if (total_mats > 0)
  {
    exp /= total_mats;
  }

  exp += base;

  // // Cap the experience at 300 to prevent excessive rewards
  // exp = MIN(300, exp);

  return MAX(NSUPPLY_ORDER_BASE_EXP, exp);
}

void craft_supplyorder_complete(struct char_data *ch)
{
  int exp = 0;
  int recipe, skill;

  // Consume materials for this item
  if (!consume_supply_order_materials(ch))
  {
    send_to_char(
        ch, "You don't have enough materials to complete this item. Supply order cancelled.\r\n");
    reset_supply_order(ch);
    return;
  }

  GET_NSUPPLY_NUM_MADE(ch)++;

  send_to_char(ch, "You've completed part of your supply order for %ss.",
               get_supply_order_item_desc(ch));

  if ((GET_CRAFT(ch).supply_num_required - GET_NSUPPLY_NUM_MADE(ch)) > 0)
  {
    send_to_char(ch, " %d to go.", num_supply_order_requisitions_to_go(ch));
  }
  else
  {
    send_to_char(ch, " Supply order complete! Visit a supply order NPC to collect your reward.");
  }
  send_to_char(ch, "\r\n");

  exp = determine_supply_order_exp(ch);

  recipe = get_current_craft_project_recipe(ch);
  skill = recipe_skill_to_actual_crafting_skill(
      crafting_recipes[recipe].variant_skill[GET_CRAFT(ch).craft_variant]);

  gain_craft_exp(ch, exp, skill, TRUE);
}

int recipe_skill_to_actual_crafting_skill(int recipe_skill)
{
  switch (recipe_skill)
  {
  case CRAFT_SKILL_WEAPONSMITH:
    return ABILITY_CRAFT_WEAPONSMITHING;
  case CRAFT_SKILL_ARMORSMITH:
    return ABILITY_CRAFT_ARMORSMITHING;
  case CRAFT_SKILL_JEWELER:
    return ABILITY_CRAFT_JEWELCRAFTING;
  case CRAFT_SKILL_TINKER:
    return ABILITY_CRAFT_METALWORKING;
  case CRAFT_SKILL_CARPENTER:
    return ABILITY_CRAFT_WOODWORKING;
  case CRAFT_SKILL_TAILOR:
    return ABILITY_CRAFT_TAILORING;
  case CRAFT_SKILL_BREWING:
    return ABILITY_CRAFT_ALCHEMY;
  case CRAFT_SKILL_LEATHERWORKER:
    return ABILITY_CRAFT_LEATHERWORKING;
  default:
    break;
  }
  return ABILITY_CRAFT_METALWORKING; // default fallback
}

/* Check if there's a quartermaster mob in the room */
bool has_quartermaster_in_room(struct char_data *ch)
{
  struct char_data *mob;

  if (!ch || IN_ROOM(ch) == NOWHERE)
    return FALSE;

  for (mob = world[IN_ROOM(ch)].people; mob; mob = mob->next_in_room)
  {
    if (IS_NPC(mob) && MOB_FLAGGED(mob, MOB_QUARTERMASTER))
      return TRUE;
  }

  return FALSE;
}

/* Get the required crafting station flag for a given crafting skill */
int get_required_crafting_station(int skill)
{
  switch (skill)
  {
  case ABILITY_CRAFT_ALCHEMY:
    return ITEM_CRAFTING_ALCHEMY_LAB;
  case ABILITY_CRAFT_ARMORSMITHING:
    return ITEM_CRAFTING_FORGE;
  case ABILITY_CRAFT_JEWELCRAFTING:
    return ITEM_CRAFTING_JEWELCRAFTING_STATION;
  case ABILITY_CRAFT_LEATHERWORKING:
    return ITEM_CRAFTING_TANNERY;
  case ABILITY_CRAFT_METALWORKING:
    return ITEM_CRAFTING_FORGE;
  case ABILITY_CRAFT_TAILORING:
    return ITEM_CRAFTING_LOOM;
  case ABILITY_CRAFT_WEAPONSMITHING:
    return ITEM_CRAFTING_FORGE;
  case ABILITY_CRAFT_WOODWORKING:
    return ITEM_CRAFTING_CARPENTRY_TABLE;
  default:
    return -1; // No station required
  }
}

/* Get the name of the required crafting station for a given skill */
const char *get_crafting_station_name(int skill)
{
  switch (skill)
  {
  case ABILITY_CRAFT_ALCHEMY:
    return "an alchemy lab";
  case ABILITY_CRAFT_ARMORSMITHING:
    return "a forge";
  case ABILITY_CRAFT_JEWELCRAFTING:
    return "a jewelcrafting station";
  case ABILITY_CRAFT_LEATHERWORKING:
    return "a tannery";
  case ABILITY_CRAFT_METALWORKING:
    return "a forge";
  case ABILITY_CRAFT_TAILORING:
    return "a loom";
  case ABILITY_CRAFT_WEAPONSMITHING:
    return "a forge";
  case ABILITY_CRAFT_WOODWORKING:
    return "a carpentry table";
  default:
    return "a crafting station";
  }
}

/* Check if there's a required crafting station in the room */
bool has_crafting_station_in_room(struct char_data *ch, int skill)
{
  struct obj_data *obj;
  int required_flag;

  if (!ch || IN_ROOM(ch) == NOWHERE)
    return FALSE;

  required_flag = get_required_crafting_station(skill);

  // If no station required, return TRUE
  if (required_flag == -1)
    return TRUE;

  // Check objects in the room
  for (obj = world[IN_ROOM(ch)].contents; obj; obj = obj->next_content)
  {
    if (OBJ_FLAGGED(obj, required_flag))
      return TRUE;
  }

  return FALSE;
}

void complete_supply_order(struct char_data *ch)
{
  int gold_reward = 0;
  int bonus_exp = 0;
  int artisan_points = 0;
  int skill = 0;
  int recipe = 0;

  if (!has_quartermaster_in_room(ch))
  {
    send_to_char(ch,
                 "You need to be in a room with a quartermaster to complete a supply order.\r\n");
    return;
  }

  if (!player_has_supply_order(ch))
  {
    send_to_char(ch, "You don't have an active supply order.\r\n");
    return;
  }

  if (num_supply_order_requisitions_to_go(ch) > 0)
  {
    send_to_char(
        ch,
        "You haven't completed your supply order yet. You still need to make %d more items.\r\n",
        num_supply_order_requisitions_to_go(ch));
    return;
  }

  /* Progress past the order's quantity cannot come from this order. */
  if (num_supply_order_requisitions_to_go(ch) < 0)
  {
    send_to_char(ch, "Your supply order's progress does not match it. Type 'supplyorder abandon' "
                     "and request a new one.\r\n");
    return;
  }

  // Calculate rewards
  gold_reward = calculate_supply_order_reward(ch);
  bonus_exp = gold_reward / 2; // Bonus exp is half the gold reward

  // Cap the bonus experience to prevent excessive rewards
  bonus_exp = MIN(250, bonus_exp);

  // Award artisan points based on quantity completed
  artisan_points = GET_CRAFT(ch).supply_num_required * 10;

  // Award rewards, reporting the gold actually applied
  gold_reward = award_gold(ch, gold_reward);
  recipe = get_current_craft_project_recipe(ch);
  skill = recipe_skill_to_actual_crafting_skill(
      crafting_recipes[recipe].variant_skill[GET_CRAFT(ch).craft_variant]);
  gain_craft_exp(ch, bonus_exp, skill, TRUE);
  GET_ARTISAN_EXP(ch) += artisan_points;

  send_to_char(ch, "Congratulations! You have completed your supply order.\r\n");
  send_to_char(
      ch, "You receive %d gold coins, %d bonus experience points, and \tC%d artisan points\tn!\r\n",
      gold_reward, bonus_exp, artisan_points);
  send_to_char(ch, "You now have \tC%d total artisan points\tn.\r\n", GET_ARTISAN_EXP(ch));

  // Clear the supply order
  reset_supply_order(ch);

  send_to_char(ch, "You are now free to request a new supply order.\r\n");
}

int calculate_supply_order_reward(struct char_data *ch)
{
  int base_reward = SUPPLY_BASE_REWARD;
  int material_bonus = 0;
  int quantity_bonus = 0;
  int skill_bonus = 0;
  int total_reward = 0;
  int i = 0;

  // Calculate material quality bonus
  for (i = 0; i < NUM_CRAFT_GROUPS; i++)
  {
    if (GET_CRAFT(ch).materials[i][0] > CRAFT_MAT_NONE)
    {
      int mat_grade = material_grade(GET_CRAFT(ch).materials[i][0]);
      material_bonus += mat_grade * SUPPLY_MATERIAL_BONUS_MULTIPLIER;
    }
  }

  // Calculate quantity bonus
  quantity_bonus = GET_CRAFT(ch).supply_num_required * SUPPLY_QUANTITY_BONUS;

  // Calculate skill bonus
  skill_bonus =
      get_craft_skill_value(ch, get_craft_project_skill(ch)) * SUPPLY_SKILL_BONUS_MULTIPLIER;

  total_reward = base_reward + material_bonus + quantity_bonus + skill_bonus;

  // Apply quality tier bonuses
  int quality_bonus = calculate_quality_tier_bonus(ch);
  total_reward += (total_reward * quality_bonus / 100);

  // Apply bulk efficiency bonuses
  int bulk_bonus = calculate_bulk_efficiency_bonus(GET_CRAFT(ch).supply_num_required);
  total_reward += (total_reward * bulk_bonus / 100);

  return MAX(50, total_reward); // Minimum 50 gold reward
}

bool consume_supply_order_materials(struct char_data *ch)
{
  int i = 0;
  int recipe = 0;
  int variant = 0;
  int mat_type = 0;
  int num_mats = 0;

  if ((recipe = get_current_craft_project_recipe(ch)) <= CRAFT_RECIPE_NONE)
  {
    return FALSE;
  }

  if ((variant = GET_CRAFT(ch).craft_variant) == -1)
  {
    return FALSE;
  }

  /* Take nothing unless every group can pay for the item. */
  if (!validate_supply_order_materials(ch))
    return FALSE;

  // Consume materials for one item (called each time an item is completed)
  for (i = 0; i < 3; i++)
  {
    mat_type = crafting_recipes[recipe].materials[i][variant][0];
    num_mats = crafting_recipes[recipe].materials[i][variant][1];

    if (mat_type == CRAFT_GROUP_NONE || num_mats == 0)
      continue;

    // Consume the materials
    GET_CRAFT(ch).materials[mat_type][1] -= num_mats;

    if (GET_CRAFT(ch).materials[mat_type][1] <= 0)
    {
      GET_CRAFT(ch).materials[mat_type][0] = CRAFT_MAT_NONE;
      GET_CRAFT(ch).materials[mat_type][1] = 0;
    }
  }

  return TRUE;
}

bool validate_supply_order_materials(struct char_data *ch)
{
  int i = 0;
  int recipe = 0;
  int variant = 0;
  int mat_type = 0;
  int num_mats = 0;

  if ((recipe = get_current_craft_project_recipe(ch)) <= CRAFT_RECIPE_NONE)
  {
    return FALSE;
  }

  if ((variant = GET_CRAFT(ch).craft_variant) == -1)
  {
    return FALSE;
  }

  // Check if we have enough materials for ONE item (not all remaining items)
  for (i = 0; i < 3; i++)
  {
    mat_type = crafting_recipes[recipe].materials[i][variant][0];
    num_mats = crafting_recipes[recipe].materials[i][variant][1];

    if (mat_type == CRAFT_GROUP_NONE || num_mats == 0)
      continue;

    if (GET_CRAFT(ch).materials[mat_type][1] < num_mats)
    {
      send_to_char(ch, "You need %d more %s materials to complete the next item.\r\n",
                   num_mats - GET_CRAFT(ch).materials[mat_type][1],
                   crafting_material_groups[mat_type]);
      return FALSE;
    }
  }

  return TRUE;
}

static bool check_resize(struct char_data *ch, bool verbose)
{
  bool fail = FALSE;
  struct obj_data *obj = find_obj_rnum_in_inventory(ch, GET_CRAFT(ch).craft_obj_rnum);

  if (verbose)
  {
    send_to_char(ch, "\r\n");
    send_to_char(ch, "\tc");
  }
  if (!obj)
  {
    if (verbose)
    {
      send_to_char(
          ch,
          "You need to set an object to resize first. Use 'resize (object-name) (new-size)\r\n");
      send_to_char(ch, NEWCRAFT_RESIZE_SYNTAX);
    }
    fail = TRUE;
  }

  if (GET_CRAFT(ch).new_size == 0)
  {
    if (verbose)
    {
      send_to_char(ch,
                   "You need to set the new object size. Use 'resize (object-name) (new-size)\r\n");
    }
    fail = TRUE;
  }

  if (GET_CRAFT(ch).resize_mat_type == 0)
  {
    if (verbose)
    {
      send_to_char(ch, "You haven't set your resize materials. Use 'resize add'.\r\n");
    }
    fail = TRUE;
  }

  if (verbose)
  {
    send_to_char(ch, "\tn");
    send_to_char(ch, "\r\n");
  }
  return (!fail);
}

static void newcraft_resize(struct char_data *ch, const char *argument)
{
  struct obj_data *obj;
  int i, size, mat, cmat, num, mod, old_size, total;
  char arg1[200], arg2[200], buf[200];

  two_arguments(argument, arg1, sizeof(arg1), arg2, sizeof(arg2));

  if (!*arg1)
  {
    send_to_char(ch, NEWCRAFT_RESIZE_SYNTAX);
    return;
  }

  if (is_abbrev(arg1, "add"))
  {
    if (!(obj = find_obj_rnum_in_inventory(ch, GET_CRAFT(ch).craft_obj_rnum)))
    {
      send_to_char(ch, "You need to set an object to resize first.\r\n");
      send_to_char(ch, NEWCRAFT_RESIZE_SYNTAX);
      return;
    }

    mat = GET_OBJ_MATERIAL(obj);

    cmat = obj_material_to_craft_material(mat);
    old_size = GET_OBJ_SIZE(obj);
    size = GET_CRAFT(ch).new_size;
    num = MAX(1, GET_OBJ_WEIGHT(obj) / 10);
    mod = MAX(1, size - old_size);
    total = num * mod;

    if (cmat == CRAFT_MAT_NONE)
    {
      send_to_char(ch,
                   "That object is made of %s, which is not a valid resize material. Please inform "
                   "a staff member if you feel it should be added.\r\n",
                   material_name[mat]);
      return;
    }

    if (GET_CRAFT_MAT(ch, cmat) < total)
    {
      send_to_char(ch, "You need %d unit%s of %s, but only have %d.\r\n", total,
                   total > 1 ? "s" : "", crafting_materials[cmat], GET_CRAFT_MAT(ch, cmat));
      return;
    }

    send_to_char(ch, "You've added %d unit%s of %s to resize %s from %s to %s.\r\n", total,
                 total > 1 ? "s" : "", crafting_materials[cmat], obj->short_description,
                 sizes[old_size], sizes[size]);
    send_to_char(ch, "Type: resize begin to execute.\r\n");

    GET_CRAFT(ch).resize_mat_type = cmat;
    GET_CRAFT(ch).resize_mat_num = total;
    GET_CRAFT_MAT(ch, cmat) -= total;
    return;
  }
  else if (is_abbrev(arg1, "remove") || is_abbrev(arg1, "reset"))
  {
    if (!(obj = find_obj_rnum_in_inventory(ch, GET_CRAFT(ch).craft_obj_rnum)))
    {
      send_to_char(ch, "You don't have any object set to resize.\r\n");
      send_to_char(ch, NEWCRAFT_RESIZE_SYNTAX);
      return;
    }

    if (!GET_CRAFT(ch).resize_mat_type)
    {
      send_to_char(ch, "No materials have been allocated for the resizing, however your crafting "
                       "object and size have been reset\r\n");
      GET_CRAFT(ch).new_size = GET_CRAFT(ch).resize_mat_type = GET_CRAFT(ch).resize_mat_num = 0;
    }
    else if (GET_CRAFT(ch).new_size)
    {
      if (!craft_balance_add(ch, GET_CRAFT(ch).resize_mat_type, GET_CRAFT(ch).resize_mat_num))
      {
        send_to_char(ch, CRAFT_MATERIAL_REFUND_REFUSED);
        return;
      }
      send_to_char(ch, "You recover %d unit%s of %s and cancel your resizing of %s.\r\n",
                   GET_CRAFT(ch).resize_mat_num, GET_CRAFT(ch).resize_mat_num > 1 ? "s" : "",
                   crafting_materials[GET_CRAFT(ch).resize_mat_type], obj->short_description);
      GET_CRAFT(ch).new_size = GET_CRAFT(ch).resize_mat_type = GET_CRAFT(ch).resize_mat_num = 0;
    }
    else
    {
      send_to_char(ch, "There seems to be an error with recovering your resizing materials. Please "
                       "inform a staff member. We will reimburse lost materials.\r\n");
    }
    reset_crafting_obj(ch);
    return;
  }
  else if (is_abbrev(arg1, "show") || is_abbrev(arg1, "check"))
  {
    if (!(obj = find_obj_rnum_in_inventory(ch, GET_CRAFT(ch).craft_obj_rnum)))
    {
      check_resize(ch, TRUE);
    }
    else
    {
      send_to_char(ch, "\r\n");
      send_to_char(ch, "\tc");
      text_line(ch, "RESIZING", 80, '-', '-');
      send_to_char(ch, "\tn");
      send_to_char(ch, "-- Resize Object : %s\r\n", obj->short_description);
      send_to_char(ch, "-- Existing Size : %s\r\n", sizes[GET_OBJ_SIZE(obj)]);
      send_to_char(ch, "-- New Size      : %s\r\n",
                   GET_CRAFT(ch).new_size ? sizes[GET_CRAFT(ch).new_size] : "Not Set");
      send_to_char(ch, "-- Material Type : %s\r\n",
                   GET_CRAFT(ch).resize_mat_type ? crafting_materials[GET_CRAFT(ch).resize_mat_type]
                                                 : "Not Set");
      send_to_char(ch, "-- Material Amount: %d\r\n", GET_CRAFT(ch).resize_mat_num);
      send_to_char(ch, "\tc");
      draw_line(ch, 80, '-', '-');
      send_to_char(ch, "\tn");
    }
    return;
  }
  else if (is_abbrev(arg1, "start") || is_abbrev(arg1, "begin"))
  {
    /* A held supply order's marker is the method field this work would take over. */
    if (craft_project_holds_supply_order(ch))
      return;
    if (!check_resize(ch, TRUE))
    {
      send_to_char(ch, "\tRYou are not ready to resize yet.\tn\r\n");
      return;
    }
    if (!(obj = find_obj_rnum_in_inventory(ch, GET_CRAFT(ch).craft_obj_rnum)))
    {
      send_to_char(ch, "You need to set you resize object first.\r\n");
      return;
    }
    if (!start_craft_activity(ch, SCMD_NEWCRAFT_RESIZE, 10))
      return;
    send_to_char(ch, "You begin resizing %s to %s.\r\n", obj->short_description,
                 sizes[GET_CRAFT(ch).new_size]);
    return;
  }
  else
  {
    if ((obj = find_obj_rnum_in_inventory(ch, GET_CRAFT(ch).craft_obj_rnum)))
    {
      send_to_char(ch, "You have already assigned an object to resize: %s\r\n",
                   obj->short_description);
      send_to_char(ch, NEWCRAFT_RESIZE_SYNTAX);
      return;
    }

    if (!(obj = get_obj_in_list_vis(ch, arg1, 0, ch->carrying)))
    {
      send_to_char(ch, "There's no object by that name in your inventory.\r\n");
      send_to_char(ch, NEWCRAFT_RESIZE_SYNTAX);
      return;
    }

    if (!*arg2)
    {
      send_to_char(ch, "Please specify the size you would like to change %s to.\r\n",
                   obj->short_description);
      return;
    }

    for (i = 0; i < NUM_SIZES; i++)
    {
      snprintf(buf, sizeof(buf), "%s", size_names[i]);
      buf[0] = (char)tolower(buf[0]);
      if (is_abbrev(arg2, buf))
        break;
    }

    size = i;

    if (size >= NUM_SIZES)
    {
      send_to_char(ch, "That is not a valid size name. Please select one of:\r\n");
      for (i = 0; i < NUM_SIZES; i++)
      {
        snprintf(buf, sizeof(buf), "%s", size_names[i]);
        buf[0] = (char)tolower(buf[0]);
        send_to_char(ch, "-- %s\r\n", buf);
      }
      send_to_char(ch, "\r\n");
      return;
    }

    if (GET_OBJ_SIZE(obj) == size)
    {
      act("$p is already that size.", TRUE, ch, obj, 0, TO_CHAR);
      return;
    }

    GET_CRAFT(ch).craft_obj_rnum = GET_OBJ_RNUM(obj);

    send_to_char(ch, "You've set %s to be resized from %s to %s.\r\n", obj->short_description,
                 size_names[GET_OBJ_SIZE(obj)], size_names[size]);
    send_to_char(ch, "Type: resize begin to execute.\r\n");
    GET_CRAFT(ch).new_size = size;
  }
}

/* Crafting projects and supply orders share one project record, so a player holds only one. */
static bool craft_project_blocks_supply_order(struct char_data *ch)
{
  if (GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_NONE && GET_CRAFT(ch).crafting_specific == 0 &&
      GET_CRAFT(ch).craft_variant < 0)
    return FALSE;
  send_to_char(ch, "You already have a crafting project in progress. Finish it or type 'craft "
                   "reset' first.\r\n");
  return TRUE;
}

/* supplyorder reset and abandon: give up the held order; its unused materials come back. */
static void abandon_supply_order(struct char_data *ch)
{
  if (!player_has_supply_order(ch))
  {
    send_to_char(ch, "You don't have a supply order to abandon.\r\n");
    return;
  }
  reset_supply_order(ch);
  send_to_char(ch, "You have abandoned your supply order and lost its progress. You can request a "
                   "new one.\r\n");
}

void newcraft_supplyorder(struct char_data *ch, const char *argument)
{
  char arg1[MAX_INPUT_LENGTH], arg2[MAX_INPUT_LENGTH], arg3[MAX_INPUT_LENGTH];

  three_arguments(argument, arg1, sizeof(arg1), arg2, sizeof(arg2), arg3, sizeof(arg3));

  if (!*arg1)
  {
    send_to_char(ch, SUPPLY_ORDER_NOARG1);
    return;
  }

  if (is_abbrev(arg1, "list") || is_abbrev(arg1, "available"))
  {
    if (!has_quartermaster_in_room(ch))
    {
      send_to_char(ch, "You must be in a room with a quartermaster to view supply orders.\r\n");
      return;
    }
    show_available_contracts(ch);
    return;
  }

  if (is_abbrev(arg1, "select") || is_abbrev(arg1, "choose"))
  {
    int contract_id = 0;

    if (!has_quartermaster_in_room(ch))
    {
      send_to_char(ch, "You must be in a room with a quartermaster to select a supply order.\r\n");
      return;
    }

    if (!*arg2)
    {
      send_to_char(ch, "Which contract would you like to select? Give its number.\r\n");
      return;
    }

    if (!is_number(arg2))
    {
      send_to_char(ch, "Please specify a valid contract number.\r\n");
      return;
    }

    contract_id = parse_int(arg2);
    if (contract_id < 1)
    {
      send_to_char(ch, "Please specify a valid contract number.\r\n");
      return;
    }

    if (GET_CRAFT(ch).crafting_method != 0)
    {
      send_to_char(
          ch,
          "You are already working on a crafting project. Please finish or reset it first.\r\n");
      return;
    }

    if (craft_project_blocks_supply_order(ch))
      return;

    if (select_contract_by_id(ch, contract_id))
    {
      send_to_char(ch, "Contract successfully selected! Use 'supplyorder show' to see details or "
                       "'supplyorder start' to begin.\r\n");
    }
    else
    {
      send_to_char(ch, "That contract is not available.\r\n");
    }
    return;
  }

  if (is_abbrev(arg1, "request"))
  {
    request_new_supply_order(ch);
    return;
  }

  if (is_abbrev(arg1, "show") || is_abbrev(arg1, "status") || is_abbrev(arg1, "info"))
  {
    show_supply_order(ch);
    return;
  }

  if (is_abbrev(arg1, "start") || is_abbrev(arg1, "begin"))
  {
    start_supply_order(ch);
    return;
  }

  if (is_abbrev(arg1, "material") || is_abbrev(arg1, "materials"))
  {
    set_supply_order_materials(ch, arg2, arg3);
    return;
  }

  if (is_abbrev(arg1, "complete") || is_abbrev(arg1, "finish"))
  {
    complete_supply_order(ch);
    return;
  }

  if (is_abbrev(arg1, "reset") || is_abbrev(arg1, "abandon") || is_abbrev(arg1, "cancel"))
  {
    abandon_supply_order(ch);
    return;
  }

  if (is_abbrev(arg1, "cooldown") || is_abbrev(arg1, "cooldowns") || is_abbrev(arg1, "timers"))
  {
    show_supply_order_cooldowns(ch);
    return;
  }

  // Invalid command
  send_to_char(ch, SUPPLY_ORDER_NOARG1);
}


ACMD(do_newcraft)
{
  char arg[MAX_INPUT_LENGTH];

  if (IS_NPC(ch))
  {
    send_to_char(ch, "NPCs cannot craft.\r\n");
    return;
  }

  if (GET_CRAFT(ch).crafting_method != subcmd && GET_CRAFT(ch).crafting_method != 0 &&
      GET_CRAFT(ch).craft_duration > 0)
  {
    /* The method comes from the player file, so check it before naming it. */
    send_to_char(ch,
                 "You are already working on another project of type: %s. Please finish or cancel "
                 "it before continuing.\r\n",
                 GET_CRAFT(ch).crafting_method > 0 &&
                         GET_CRAFT(ch).crafting_method < NUM_CRAFTING_METHODS
                     ? crafting_methods_short[GET_CRAFT(ch).crafting_method]
                     : "unknown");
    return;
  }

  // Handle equipment/gear subcommands for the main craft command
  if (subcmd == SCMD_NEWCRAFT_CREATE)
  {
    one_argument(argument, arg, sizeof(arg));

    if (!str_cmp(arg, "equipment") || !str_cmp(arg, "gear") || !str_cmp(arg, "tools"))
    {
      newcraft_show_tools(ch, argument);
      return;
    }

    newcraft_create(ch, argument);
    return;
  }
  else if (subcmd == SCMD_NEWCRAFT_SURVEY)
  {
    newcraft_survey(ch, argument);
    return;
  }
  else if (subcmd == SCMD_NEWCRAFT_HARVEST)
  {
    newcraft_harvest(ch, argument);
    return;
  }
  else if (subcmd == SCMD_NEWCRAFT_REFINE)
  {
    newcraft_refine(ch, argument);
    return;
  }
  else if (subcmd == SCMD_NEWCRAFT_RESIZE)
  {
    newcraft_resize(ch, argument);
    return;
  }
  else if (subcmd == SCMD_NEWCRAFT_SUPPLYORDER)
  {
    newcraft_supplyorder(ch, argument);
    return;
  }
  else if (subcmd == SCMD_NEWCRAFT_EQUIPMENT)
  {
    newcraft_equipment(ch, argument);
    return;
  }
  else if (subcmd == SCMD_NEWCRAFT_GOLEM)
  {
    newcraft_golem(ch, argument);
    return;
  }
}

bool does_craft_apply_type_have_specific_value(int location)
{
  switch (location)
  {
  case APPLY_SKILL:
  case APPLY_FEAT:
  case APPLY_SPELL_CIRCLE_1:
  case APPLY_SPELL_CIRCLE_2:
  case APPLY_SPELL_CIRCLE_3:
  case APPLY_SPELL_CIRCLE_4:
  case APPLY_SPELL_CIRCLE_5:
  case APPLY_SPELL_CIRCLE_6:
  case APPLY_SPELL_CIRCLE_7:
  case APPLY_SPELL_CIRCLE_8:
  case APPLY_SPELL_CIRCLE_9:
    return 1;
  default:
    break;
  }
  return 0;
}

/**
 * Retrieves the craft material associated with the given name.
 *
 * @param ch The character data structure.
 * @param arg2 The name of the craft material.
 * @return The craft material associated with the given name, or NULL if not found.
 */
int get_craft_material_by_name(struct char_data *ch, char *arg)
{
  int i = 0;
  char buf[200];

  if (!*arg)
  {
    send_to_char(ch, "You need to specify a material type.\r\n");
    return CRAFT_MAT_NONE;
  }

  for (i = 1; i < NUM_CRAFT_MATS; i++)
  {
    snprintf(buf, sizeof(buf), "%s", crafting_materials[i]);
    buf[0] = (char)tolower(buf[0]);
    if (is_abbrev(arg, buf))
      return i;
  }
  return CRAFT_MAT_NONE;
}

/**
 * Retrieves the recipe for the current craft project of a character.
 *
 * @param ch A pointer to the character data structure.
 * @return The recipe for the current craft project, or NULL if no project is active.
 */
int get_current_craft_project_recipe(struct char_data *ch)
{
  int item_type = GET_CRAFT(ch).crafting_item_type;
  int crafting_specific = GET_CRAFT(ch).crafting_specific;
  int i = 0;

  if (GET_CRAFT(ch).crafting_recipe != CRAFT_RECIPE_NONE)
  {
    return GET_CRAFT(ch).crafting_recipe;
  }

  if (item_type == 0 || crafting_specific == 0)
  {
    return CRAFT_RECIPE_NONE;
  }

  for (i = 0; i < NUM_CRAFTING_RECIPES; i++)
  {
    if (craft_recipe_by_type(item_type) == crafting_recipes[i].object_type)
    {
      if (crafting_specific == crafting_recipes[i].object_subtype)
      {
        return i;
      }
    }
  }
  return CRAFT_RECIPE_NONE;
}

/**
 * Retrieves the number of materials required by a specific material type and craft recipe.
 *
 * @param ch The character data.
 * @param material The material type.
 * @param recipe The craft recipe.
 * @return The number of materials required.
 */
static int get_num_mats_required_by_material_type_and_craft_recipe(struct char_data *ch,
                                                                   int material, int recipe)
{
  int i = 0, j = 0;
  int num_mats = 0;
  int variant = GET_CRAFT(ch).craft_variant;
  int mat_type = CRAFT_GROUP_NONE;

  if (variant == -1)
  {
    send_to_char(ch, "You need to set the variant type first.\r\n");
    return 0;
  }

  if (material <= CRAFT_MAT_NONE || recipe <= CRAFT_RECIPE_NONE)
  {
    return 0;
  }

  if ((mat_type = craft_group_by_material(material)) <= CRAFT_GROUP_NONE)
  {
    return 0;
  }

  for (i = 0; i < NUM_CRAFTING_RECIPES; i++)
  {
    if (recipe == i)
    {
      for (j = 0; j < 3; j++)
      {
        if (crafting_recipes[i].materials[j][variant][0] == mat_type)
        {
          num_mats = crafting_recipes[i].materials[j][variant][1];
          return num_mats;
        }
      }
    }
  }
  return num_mats;
}

bool remove_supply_order_materials(struct char_data *ch)
{
  bool found = FALSE;
  int i;
  int material, num_mats;

  for (i = 1; i < NUM_CRAFT_GROUPS; i++)
  {
    if (GET_CRAFT(ch).materials[i][0] > CRAFT_MAT_NONE)
    {
      material = GET_CRAFT(ch).materials[i][0];
      num_mats = GET_CRAFT(ch).materials[i][1];
      if (!craft_balance_add(ch, material, num_mats))
      {
        send_to_char(ch, CRAFT_MATERIAL_REFUND_REFUSED);
        continue;
      }
      send_to_char(ch, "You've removed %d unit%s of %s from your supply order.\r\n", num_mats,
                   num_mats > 1 ? "s" : "", crafting_materials[material]);
      GET_CRAFT(ch).materials[i][0] = 0;
      GET_CRAFT(ch).materials[i][1] = 0;
      found = TRUE;
    }
  }
  return found;
}


/**
 * Sets the supply order materials for a character.
 *
 * This function sets the supply order materials for the specified character.
 * It takes in a character data structure, `ch`, and two string arguments, `arg` and `arg2`,
 * which represent the materials for the supply order.
 *
 * @param ch    The character for which to set the supply order materials.
 * @param arg   Whether to 'add' or 'remove' materials
 * @param arg2  The material type for the supply order. Ie. 'steel'
 */
void set_supply_order_materials(struct char_data *ch, char *arg, char *arg2)
{
  int material = 0;
  int num_mats = 0;
  int recipe = 0;
  int mat_type = 0;
  bool found = FALSE;

  if (!player_has_supply_order(ch))
  {
    send_to_char(ch, "You don't have a supply order.\r\n");
    return;
  }

  if (num_supply_order_requisitions_to_go(ch) <= 0)
  {
    send_to_char(ch, "You have already completed your supply order. Go to a supply order "
                     "requisition NPC and type 'supplyorder complete' for your reward.\r\n");
    return;
  }

  if (!*arg)
  {
    send_to_char(ch, "You need to specify whether to add or remove materials.\r\n");
    return;
  }

  if (!is_abbrev(arg, "add") && !is_abbrev(arg, "remove"))
  {
    send_to_char(ch, "You need to specify whether to add or remove materials.\r\n");
    return;
  }

  if (!*arg2 && is_abbrev(arg, "add"))
  {
    send_to_char(ch, "You need to specify a material type.\r\n");
    return;
  }

  // remove will remove all materials currently assigned.
  if (is_abbrev(arg, "remove"))
  {
    found = remove_supply_order_materials(ch);
    if (!found)
    {
      send_to_char(ch, "You don't have any materials assigned to your supply order.\r\n");
      return;
    }
    return;
  }

  if ((material = get_craft_material_by_name(ch, arg2)) <= CRAFT_MAT_NONE)
  {
    send_to_char(ch, "That is not a valid type of material. Type 'craftmaterials' for a list.\r\n");
    return;
  }

  if ((recipe = get_current_craft_project_recipe(ch)) <= CRAFT_RECIPE_NONE)
  {
    send_to_char(
        ch,
        "You need to set the supply order item type, specific type and variant type first.\r\n");
    return;
  }

  if ((num_mats = get_num_mats_required_by_material_type_and_craft_recipe(ch, material, recipe)) <=
      0)
  {
    send_to_char(ch, "That is not a valid type of material for this supply order.\r\n");
    return;
  }

  if ((mat_type = craft_group_by_material(material)) <= CRAFT_GROUP_NONE)
  {
    send_to_char(ch, "That is not a valid type of material.\r\n");
    return;
  }

  // add requires specifying which material to add, as certain materials provide higher bonuses
  if (is_abbrev(arg, "add"))
  {
    if (GET_CRAFT(ch).materials[mat_type][0] > CRAFT_GROUP_NONE)
    {
      send_to_char(ch, "You already have a material of that type assigned to your supply order. "
                       "Please remove it first.\r\n");
      return;
    }

    if (GET_CRAFT_MAT(ch, material) < num_mats)
    {
      send_to_char(ch, "You need %d unit%s of %s, but only have %d.\r\n", num_mats,
                   num_mats > 1 ? "s" : "", crafting_materials[material],
                   GET_CRAFT_MAT(ch, material));
      return;
    }

    /* A quality contract takes only materials graded above its tier. */
    if (GET_CRAFT(ch).supply_quality_tier_requirement > QUALITY_TIER_STANDARD &&
        material_grade(material) <= GET_CRAFT(ch).supply_quality_tier_requirement)
    {
      send_to_char(ch, "This contract requires materials of a higher grade than %s.\r\n",
                   crafting_materials[material]);
      return;
    }

    GET_CRAFT(ch).materials[mat_type][0] = material;
    GET_CRAFT(ch).materials[mat_type][1] = num_mats;
    GET_CRAFT_MAT(ch, material) -= num_mats;
    send_to_char(ch, "You've added %d unit%s of %s to your supply order.\r\n", num_mats,
                 num_mats > 1 ? "s" : "", crafting_materials[material]);
    return;
  }
  else
  {
    send_to_char(ch, "You need to specify whether to add or remove materials.\r\n");
    return;
  }
}

int select_random_craft_recipe(void)
{
  int type = 0;
  int choice = 0;

  /* Weapons, armor and misc only: supply orders exclude instruments and golems. */
  type = craft_recipe_by_type(dice(1, CRAFT_TYPE_MISC));

  choice = dice(1, NUM_CRAFTING_RECIPES - 1);

  while (type != crafting_recipes[choice].object_type)
  {
    choice = dice(1, NUM_CRAFTING_RECIPES - 1);
  }

  return choice;
}

static int select_random_craft_variant(int recipe)
{
  if (recipe <= CRAFT_RECIPE_NONE || recipe >= NUM_CRAFTING_RECIPES)
  {
    return -1;
  }

  // we're not ready for instruments yet
  if (crafting_recipes[recipe].object_type == ITEM_INSTRUMENT)
  {
    return -1;
  }

  int variant = 0;

  variant = dice(1, NUM_CRAFT_VARIANTS) - 1;

  while (crafting_recipes[recipe].variant_skill[variant] == 0)
  {
    variant = dice(1, NUM_CRAFT_VARIANTS) - 1;
  }

  return variant;
}

// Stable versions for supply order contracts - use seed for consistent results
static int select_stable_craft_recipe(int seed)
{
  int type = 0;
  int choice = 0;

  /* Use seed to select type consistently: weapons, armor and misc only */
  type = craft_recipe_by_type((seed % CRAFT_TYPE_MISC) + 1);

  // Use seed to select recipe within that type
  choice = (seed % (NUM_CRAFTING_RECIPES - 1)) + 1;

  int attempts = 0;
  while (type != crafting_recipes[choice].object_type && attempts < 100)
  {
    choice = ((choice + seed + attempts) % (NUM_CRAFTING_RECIPES - 1)) + 1;
    attempts++;
  }

  return choice;
}

static int select_stable_craft_variant(int recipe, int seed)
{
  if (recipe <= CRAFT_RECIPE_NONE || recipe >= NUM_CRAFTING_RECIPES)
  {
    return -1;
  }

  // we're not ready for instruments yet
  if (crafting_recipes[recipe].object_type == ITEM_INSTRUMENT)
  {
    return -1;
  }

  int variant = seed % NUM_CRAFT_VARIANTS;
  int attempts = 0;

  while (crafting_recipes[recipe].variant_skill[variant] == 0 && attempts < NUM_CRAFT_VARIANTS)
  {
    variant = (variant + 1) % NUM_CRAFT_VARIANTS;
    attempts++;
  }

  // If no valid variant found, return -1
  if (attempts >= NUM_CRAFT_VARIANTS)
    return -1;

  return variant;
}

int generate_contract_quantity(int contract_type)
{
  int base_quantity = 0;

  switch (contract_type)
  {
  case SUPPLY_CONTRACT_BASIC:
    base_quantity = dice(1, 3) + 2; // 3-5 items
    break;
  case SUPPLY_CONTRACT_RUSH:
    base_quantity = dice(1, 4) + 2; // 3-6 items
    break;
  case SUPPLY_CONTRACT_BULK:
    base_quantity = dice(1, 5) + 5; // 6-10 items
    break;
  case SUPPLY_CONTRACT_QUALITY:
    base_quantity = dice(1, 2) + 2; // 3-4 items (fewer but higher quality)
    break;
  default:
    base_quantity = NSUPPLY_ORDER_NUM_REQUIRED; // fallback to default
    break;
  }

  return URANGE(MIN_CONTRACT_QUANTITY, base_quantity, MAX_CONTRACT_QUANTITY);
}

int generate_contract_reward(int contract_type, int quantity, int difficulty)
{
  int base_reward = BASE_CONTRACT_REWARD;
  int type_multiplier = 100;

  switch (contract_type)
  {
  case SUPPLY_CONTRACT_BASIC:
    type_multiplier = 100;
    break;
  case SUPPLY_CONTRACT_RUSH:
    type_multiplier = SUPPLY_RUSH_BONUS_MULTIPLIER;
    break;
  case SUPPLY_CONTRACT_BULK:
    type_multiplier = SUPPLY_BULK_BONUS_MULTIPLIER;
    break;
  case SUPPLY_CONTRACT_QUALITY:
    type_multiplier = SUPPLY_QUALITY_BONUS_MULTIPLIER;
    break;
  default:
    break;
  }

  int final_reward = (base_reward * quantity * type_multiplier * difficulty) / 10000;

  // Cap the contract reward to prevent excessive experience rewards
  final_reward = MIN(300, final_reward);

  return final_reward;
}

bool player_has_supply_order(struct char_data *ch)
{
  if (GET_CRAFT(ch).crafting_method == SCMD_NEWCRAFT_SUPPLYORDER)
  {
    return TRUE;
  }
  return FALSE;
}

/* The name and color a supply contract type is shown with. */
static const char *supply_contract_type_name(int contract_type, const char **color)
{
  switch (contract_type)
  {
  case SUPPLY_CONTRACT_RUSH:
    *color = "\ty";
    return "Rush";
  case SUPPLY_CONTRACT_BULK:
    *color = "\tb";
    return "Bulk";
  case SUPPLY_CONTRACT_QUALITY:
    *color = "\tm";
    return "Quality";
  case SUPPLY_CONTRACT_PRESTIGE:
    *color = "\tM";
    return "Prestige";
  case SUPPLY_CONTRACT_EVENT:
    *color = "\tR";
    return "Event";
  default:
    *color = "\tc";
    return "Basic";
  }
}

/* supplyorder list: the active offers, numbered as supplyorder select takes them. It refreshes the
 * offer slots the way select does, so the numbers agree. */
void show_available_contracts(struct char_data *ch)
{
  struct supply_contract *contracts;
  const char *type_name, *type_color;
  int num_contracts = 0, i;

  contracts = generate_available_contracts(ch, &num_contracts);

  send_to_char(ch, "\r\n\tgSupply Order Offers:\tn\r\n");
  send_to_char(ch, "\tW=====================================\tn\r\n");
  if (num_contracts == 0)
    send_to_char(ch, "No offers are open. Each taken offer's slot opens again an hour later.\r\n");
  for (i = 0; i < num_contracts; i++)
  {
    type_name = supply_contract_type_name(contracts[i].contract_type, &type_color);
    send_to_char(ch, "\tW%d)\tn %s%s\tn: %s\r\n", contracts[i].contract_id, type_color, type_name,
                 contracts[i].description ? contracts[i].description : "an unnamed order");
    send_to_char(ch, "   Requires: %s\r\n",
                 contracts[i].requirements ? contracts[i].requirements : "standard materials");
    if (contracts[i].quality_tier_requirement > QUALITY_TIER_STANDARD)
      send_to_char(ch, "   Materials: grade %d or better only\r\n",
                   contracts[i].quality_tier_requirement + 1);
    if (contracts[i].time_limit > 0)
      send_to_char(ch, "   Time limit: %d hour%s\r\n", contracts[i].time_limit,
                   contracts[i].time_limit == 1 ? "" : "s");
    else
      send_to_char(ch, "   Time limit: none\r\n");
    send_to_char(ch,
                 "   Pays: %d artisan points, plus gold and bonus experience set by your "
                 "materials and skill\r\n",
                 contracts[i].quantity * 10);
    if (!supply_contract_is_orderable(&contracts[i]))
      send_to_char(ch, "   \tRThis offer cannot be taken; the next refresh replaces it.\tn\r\n");
  }
  free_contract_list(contracts, num_contracts);

  send_to_char(ch, "\r\nUse '\tCsupplyorder select <number>\tn' to take an offer, or "
                   "'\tCsupplyorder request\tn' for a random one.\r\n");
  send_to_char(ch, "You currently have \tC%d artisan points\tn.\r\n", GET_ARTISAN_EXP(ch));
  send_to_char(ch, "(Artisan points will be usable for special rewards in the future)\r\n\r\n");
}

void request_new_supply_order(struct char_data *ch)
{
  int recipe = 0;
  int variant = 0;

  if (!has_quartermaster_in_room(ch))
  {
    send_to_char(ch, "You must be in a room with a quartermaster to request a supply order.\r\n");
    return;
  }

  if (GET_CRAFT(ch).crafting_method == SCMD_NEWCRAFT_SUPPLYORDER)
  {
    send_to_char(ch, "You are already working on a supply order. Type supplyorder show to see the "
                     "details or supplyorder reset to start over.\r\n");
    return;
  }

  if (GET_CRAFT(ch).crafting_method != 0)
  {
    send_to_char(ch, "You are already working on a crafting project.\r\n");
    return;
  }

  if (craft_project_blocks_supply_order(ch))
    return;

  if ((recipe = select_random_craft_recipe()) <= CRAFT_RECIPE_NONE)
  {
    send_to_char(ch, "There seems to be an issue with your supply order. Please type supplyorder "
                     "reset to start over. This is error 1.\r\n");
    return;
  }

  if ((variant = select_random_craft_variant(recipe)) < 0)
  {
    send_to_char(ch, "There seems to be an issue with your supply order. Please type supplyorder "
                     "reset to start over. This is error 2.\r\n");
    return;
  }

  if (GET_CRAFT(ch).crafting_item_type == CRAFT_TYPE_NONE)
  {
    int quantity = dice(1, 3) + 1; // 2-4 items per supply order

    GET_CRAFT(ch).crafting_recipe = recipe;
    GET_CRAFT(ch).crafting_item_type = crafting_recipes[recipe].object_type;
    GET_CRAFT(ch).crafting_specific = crafting_recipes[recipe].object_subtype;
    GET_CRAFT(ch).craft_variant = variant;
    GET_CRAFT(ch).crafting_method = SCMD_NEWCRAFT_SUPPLYORDER;
    GET_CRAFT(ch).supply_num_required = quantity;
    GET_NSUPPLY_NUM_MADE(ch) = 0;
    send_to_char(ch, "You've requested a new supply order to make %d %ss.\r\n", quantity,
                 crafting_recipes[recipe].variant_descriptions[variant]);
    send_to_char(ch, "Complete this order to earn \tCartisan points\tn!\r\n");
  }
  else
  {
    send_to_char(ch, "There seems to be an issue with your supply order. Please type supplyorder "
                     "reset to start over. This is error 3.\r\n");
    return;
  }
}

int num_supply_order_requisitions_to_go(struct char_data *ch)
{
  int num_required = 0, num_done = 0, num_to_go = 0;

  num_required = GET_CRAFT(ch).supply_num_required;
  num_done = GET_NSUPPLY_NUM_MADE(ch);
  num_to_go = num_required - num_done;

  return num_to_go;
}

void start_supply_order(struct char_data *ch)
{
  if (!player_has_supply_order(ch))
  {
    send_to_char(ch, "You need to request a supply order first.\r\n");
  }
  else if (num_supply_order_requisitions_to_go(ch) <= 0)
  {
    send_to_char(ch, "You have already completed your supply order. Go to a supply order "
                     "requisition NPC and type 'supplyorder complete' for your reward.\r\n");
  }
  else if (!validate_supply_order_materials(ch))
  {
    send_to_char(ch, "You don't have enough materials to complete your supply order. Please add "
                     "more materials first.\r\n");
  }
  else
  {
    // Check if the player is in a room with the required crafting station
    int actual_skill = get_craft_project_skill(ch);
    if (!has_crafting_station_in_room(ch, actual_skill))
    {
      send_to_char(ch, "You need to be in a room with %s to work on this supply order.\r\n",
                   get_crafting_station_name(actual_skill));
      return;
    }

    if (!start_craft_activity(ch, SCMD_NEWCRAFT_SUPPLYORDER, NSUPPLY_ORDER_DURATION))
      return;
    send_to_char(ch, "You begin working on your supply order.\r\n");
  }
}

void show_supply_order_materials(struct char_data *ch, int recipe, int variant)
{
  int i = 0;
  int material = 0, num_mats = 0, mat_type = 0;
  for (i = 0; i < 3; i++)
  {
    mat_type = crafting_recipes[recipe].materials[i][variant][0];
    num_mats = crafting_recipes[recipe].materials[i][variant][1];
    if (mat_type == CRAFT_GROUP_NONE || num_mats == 0)
      continue;
    send_to_char(ch, "%-15s (x%d) ", crafting_material_groups[mat_type], num_mats);
    if ((material = GET_CRAFT(ch).materials[mat_type][0]) != CRAFT_MAT_NONE)
    {
      send_to_char(ch, "(%s/x%d)\r\n", crafting_materials[material], num_mats);
    }
    else
    {
      send_to_char(ch, "(unassigned)\r\n");
    }
  }
}

void show_supply_order(struct char_data *ch)
{
  int recipe = 0;
  int variant = -1;

  if (GET_CRAFT(ch).crafting_method != SCMD_NEWCRAFT_SUPPLYORDER)
  {
    send_to_char(ch, "You don't have a supply order in progress.\r\n");
    return;
  }

  if ((recipe = get_current_craft_project_recipe(ch)) == CRAFT_RECIPE_NONE)
  {
    send_to_char(ch, "You do not have a supply order project type created. Please reset the supply "
                     "order and request a new one. Error #1.\r\n");
    return;
  }

  if ((variant = GET_CRAFT(ch).craft_variant) == -1)
  {
    send_to_char(ch, "You do not have a supply order type created. Please reset the supply order "
                     "and request a new one. Error #2.\r\n");
    return;
  }

  text_line(ch, "SUPPLY ORDER DETAILS", 90, '-', '-');

  // Check for contract expiration first
  if (is_contract_expired(ch))
  {
    send_to_char(ch, "\tr*** CONTRACT EXPIRED ***\tn\r\n");
    send_to_char(ch, "Your supply order contract has expired and is no longer valid.\r\n");
    send_to_char(ch, "Type 'supplyorder reset' to clear it and request a new contract.\r\n");
    return;
  }

  // Show contract type
  const char *contract_type_str;
  const char *contract_color;
  switch (GET_CRAFT(ch).supply_contract_type)
  {
  case SUPPLY_CONTRACT_RUSH:
    contract_type_str = "Rush Order";
    contract_color = "\ty";
    break;
  case SUPPLY_CONTRACT_BULK:
    contract_type_str = "Bulk Contract";
    contract_color = "\tb";
    break;
  case SUPPLY_CONTRACT_QUALITY:
    contract_type_str = "Quality Contract";
    contract_color = "\tm";
    break;
  case SUPPLY_CONTRACT_PRESTIGE:
    contract_type_str = "Prestige Contract";
    contract_color = "\tM";
    break;
  case SUPPLY_CONTRACT_EVENT:
    contract_type_str = "Event Contract";
    contract_color = "\tR";
    break;
  default:
    contract_type_str = "Basic Contract";
    contract_color = "\tc";
    break;
  }
  send_to_char(ch, "-- Contract Type: %s%s\tn\r\n", contract_color, contract_type_str);

  // Show expiration info if applicable
  if (GET_CRAFT(ch).supply_contract_expiration > 0)
  {
    time_t now = time(0);
    time_t expires = GET_CRAFT(ch).supply_contract_expiration;
    int hours_left = (int)((expires - now) / 3600);

    if (hours_left > 0)
    {
      const char *urgency_color = (hours_left <= 6) ? "\tr" : (hours_left <= 24) ? "\ty" : "\tg";
      send_to_char(ch, "-- Time Remaining: %s%d hours\tn\r\n", urgency_color, hours_left);
    }
    else
    {
      send_to_char(ch, "-- Status: \trEXPIRED\tn\r\n");
    }
  }

  // show the type of item being created
  send_to_char(ch, "-- Item: %s\r\n", get_supply_order_item_desc(ch));

  // Show progress
  send_to_char(ch, "-- Progress: %d of %d items completed\r\n", GET_NSUPPLY_NUM_MADE(ch),
               GET_CRAFT(ch).supply_num_required);

  // the materials required
  send_to_char(ch, "-- Materials Required (per item):\r\n");
  show_supply_order_materials(ch, recipe, variant);

  // Show estimated reward
  if (num_supply_order_requisitions_to_go(ch) == 0)
  {
    send_to_char(ch, "-- Status: READY FOR COMPLETION!\r\n");
    send_to_char(ch, "-- Estimated Reward: %d gold coins\r\n", calculate_supply_order_reward(ch));
    send_to_char(
        ch,
        "-- Go to a supply order NPC and type 'supplyorder complete' to collect your reward.\r\n");
  }
  else
  {
    send_to_char(ch, "-- Status: In Progress (%d items remaining)\r\n",
                 num_supply_order_requisitions_to_go(ch));
    send_to_char(ch, "-- Estimated Reward: %d gold coins\r\n", calculate_supply_order_reward(ch));

    if (validate_supply_order_materials(ch))
    {
      send_to_char(ch, "-- Materials: SUFFICIENT - Ready to start crafting\r\n");
    }
    else
    {
      send_to_char(ch, "-- Materials: INSUFFICIENT - Add more materials before starting\r\n");
    }
  }

  text_line(ch, "", 90, '-', '-');
}

void reset_supply_order(struct char_data *ch)
{
  /* Set cooldown for abandoned slot if one was being worked on */
  if (GET_CRAFT(ch).supply_active_slot >= 0 && GET_CRAFT(ch).supply_active_slot < 5)
  {
    GET_CRAFT(ch).supply_slot_cooldowns[GET_CRAFT(ch).supply_active_slot] =
        time(NULL) + 3600; /* 1 hour cooldown */
  }

  /* Materials that no finished item used go back to storage. */
  remove_supply_order_materials(ch);

  GET_CRAFT(ch).crafting_method = 0;
  GET_CRAFT(ch).crafting_item_type = 0;
  GET_CRAFT(ch).crafting_specific = 0;
  GET_CRAFT(ch).craft_variant = -1;
  GET_CRAFT(ch).supply_num_required = 0;
  GET_CRAFT(ch).supply_active_slot = -1; /* Reset active slot tracking */
  GET_CRAFT(ch).skill_type = 0;
  GET_CRAFT(ch).supply_contract_type = 0;
  GET_CRAFT(ch).supply_quality_tier_requirement = QUALITY_TIER_STANDARD;
  GET_NSUPPLY_NUM_MADE(ch) = 0;
}


/**
 * @brief Handles the special behavior for new supply orders.
 *
 * The mobile runs the supplyorder command itself, so every subcommand works in its room.
 */
SPECIAL(new_supply_orders)
{
  if (!CMD_IS("supplyorder"))
  {
    return 0;
  }

  do_newcraft(ch, argument, cmd, SCMD_NEWCRAFT_SUPPLYORDER);
  return 1;
}

static void show_mote_bonuses(struct char_data *ch, int mote)
{
  int i, j, length = 0;
  bool found = FALSE;

  send_to_char(ch, "\r\n");

  // weapon enhancements
  send_to_char(ch, "\tcWeapon Enhancement Bonuses for:\tn\r\n");
  for (i = 1; i < NUM_WEAPON_TYPES; i++)
  {
    if (get_enhancement_mote_type(ch, CRAFT_TYPE_WEAPON, i) == mote)
    {
      send_to_char(ch, "%s", weapon_list[i].name);
      send_to_char(ch, ", ");
      length += (int)(strlen(weapon_list[i].name));
      if (length > 80)
      {
        send_to_char(ch, "\r\n");
        length = 0;
      }
      found = TRUE;
    }
  }
  if (!found)
    send_to_char(ch, "None");
  send_to_char(ch, "\r\n");
  send_to_char(ch, "\r\n");

  // armor enhancements
  found = FALSE;
  length = 0;
  send_to_char(ch, "\tcArmor Enhancement Bonuses for:\tn\r\n");
  for (i = 1; i < NUM_SPEC_ARMOR_TYPES; i++)
  {
    if (get_enhancement_mote_type(ch, CRAFT_TYPE_ARMOR, i) == mote)
    {
      send_to_char(ch, "%s", armor_list[i].name);
      send_to_char(ch, ", ");
      length += (int)(strlen(armor_list[i].name));
      if (length > 80)
      {
        send_to_char(ch, "\r\n");
        length = 0;
      }

      found = TRUE;
    }
  }
  if (!found)
    send_to_char(ch, "None");
  send_to_char(ch, "\r\n");
  send_to_char(ch, "\r\n");


  send_to_char(ch, "\tcOther Bonuses:\tn\r\n");
  length = 0;
  for (i = 0; i < NUM_APPLIES; i++)
  {
    switch (i)
    {
    case APPLY_SKILL:
      for (j = 1; j <= END_GENERAL_ABILITIES; j++)
      {
        if (crafting_mote_by_bonus_location(i, j, 0) == mote)
        {
          send_to_char(ch, "%s (%s), ", apply_types[i], ability_names[j]);
          length += (int)strlen(apply_types[i]) + (int)strlen(ability_names[j]) +
                    2; // +2 for the parentheses and comma
          if (length > 80)
          {
            send_to_char(ch, "\r\n");
            length = 0;
          }
        }
      }
      break;
    case APPLY_AC_NEW:
      if (crafting_mote_by_bonus_location(i, 0, BONUS_TYPE_DEFLECTION) == mote)
      {
        send_to_char(ch, "%s (Deflection), ", apply_types[i]);
        length += (int)strlen(apply_types[i]) + 14; // +14 for " (Deflection), "
        if (length > 80)
        {
          send_to_char(ch, "\r\n");
          length = 0;
        }
      }
      if (crafting_mote_by_bonus_location(i, 0, BONUS_TYPE_NATURALARMOR) == mote)
      {
        send_to_char(ch, "%s (Natural), ", apply_types[i]);
        length += (int)strlen(apply_types[i]) + 12; // +12 for " (Natural), "
        if (length > 80)
        {
          send_to_char(ch, "\r\n");
          length = 0;
        }
      }
      if (crafting_mote_by_bonus_location(i, 0, BONUS_TYPE_DODGE) == mote)
      {
        send_to_char(ch, "%s (Dodge), ", apply_types[i]);
        length += (int)strlen(apply_types[i]) + 8; // +8 for " (Dodge), "
        if (length > 80)
        {
          send_to_char(ch, "\r\n");
          length = 0;
        }
      }
      break;
    default:
      if (crafting_mote_by_bonus_location(i, 0, 0) == mote)
      {
        send_to_char(ch, "%s, ", apply_types[i]);
        length += (int)(strlen(apply_types[i]) + 2); // +2 for the comma
        if (length > 80)
        {
          send_to_char(ch, "\r\n");
          length = 0;
        }
      }
      break;
    }
  }
  send_to_char(ch, "\r\n");

  // crafting_mote_by_bonus_location
}

ACMDU(do_motes)
{
  int i;
  char mote[50];

  skip_spaces(&argument);

  if (!*argument)
  {
    send_to_char(ch,
                 "Please specify one of the following mote types to see associated bonuses:\r\n");
    for (i = 1; i < NUM_CRAFT_MOTES; i++)
    {
      if (i > 1)
        send_to_char(ch, ", ");
      send_to_char(ch, "%s", crafting_motes[i]);
    }
    send_to_char(ch, ".\r\n");
    return;
  }

  for (i = 1; i < NUM_CRAFT_MOTES; i++)
  {
    if (is_abbrev(argument, crafting_motes[i]))
    {
      snprintf(mote, sizeof(mote), "%s", crafting_motes[i]);
      send_to_char(ch, "\tC%ss provide the following bonuses:\tn\r\n", CAP(mote));
      show_mote_bonuses(ch, i);
      return;
    }
  }

  send_to_char(ch, "That is not a valid mote type. Please specify one of the following:\r\n");
  for (i = 1; i < NUM_CRAFT_MOTES; i++)
  {
    if (i > 1)
      send_to_char(ch, ", ");
    send_to_char(ch, "%s", crafting_motes[i]);
  }
  send_to_char(ch, ".\r\n");
}

int get_craft_wear_loc(struct char_data *ch)
{
  if (!ch)
    return ITEM_WEAR_TAKE;

  int cr_type = GET_CRAFT(ch).crafting_item_type;
  int cr_specific = GET_CRAFT(ch).crafting_specific;
  int cr_recipe = GET_CRAFT(ch).crafting_recipe;

  if (cr_type <= CRAFT_TYPE_NONE || cr_specific <= 0 || cr_recipe <= CRAFT_RECIPE_NONE)
  {
    return ITEM_WEAR_TAKE; // default to take if no crafting project is set
  }

  if (cr_type == CRAFT_TYPE_WEAPON)
  {
    return ITEM_WEAR_WIELD;
  }
  else if (cr_type == CRAFT_TYPE_ARMOR)
  {
    return get_wear_location_by_armor_type(crafting_recipes[cr_recipe].object_subtype);
  }
  else if (cr_type == ITEM_INSTRUMENT)
  {
    return ITEM_WEAR_INSTRUMENT;
  }
  else
  {
    return crafting_recipes[cr_recipe].object_subtype;
  }
  return ITEM_WEAR_TAKE;
}


// Contract generation and management functions

// Cleanup supply slots when player logs out or quits
void cleanup_supply_slots(struct char_data *ch)
{
  int i;

  if (!ch)
  {
    return;
  }

  // Free any allocated strings in slots
  for (i = 0; i < 5; i++)
  {
    struct supply_contract *contract = &GET_CRAFT(ch).supply_slots[i];

    if (contract->description)
    {
      free(contract->description);
      contract->description = NULL;
    }
    if (contract->requirements)
    {
      free(contract->requirements);
      contract->requirements = NULL;
    }

    GET_CRAFT(ch).supply_slot_active[i] = FALSE;
    memset(contract, 0, sizeof(struct supply_contract));
  }
}

/* Supply offers age by wall-clock time, including time spent offline.
 * Generate lazily on list/status access; active offers are never replaced. */
bool should_refresh_supply_slots(struct char_data *ch)
{
  time_t now = time(NULL);

  // If never refreshed (or initialized but with 0), force refresh
  if (GET_CRAFT(ch).supply_slots_last_refresh == 0)
  {
    return TRUE;
  }

  // If 1 hour has passed since last refresh
  if ((now - GET_CRAFT(ch).supply_slots_last_refresh) >= 3600)
  {
    return TRUE;
  }

  return FALSE;
}

// Initialize supply slots if not already done
void initialize_supply_slots(struct char_data *ch)
{
  int i;
  bool needs_init = FALSE;

  // Check if we need to initialize - if any data looks uninitialized
  if (GET_CRAFT(ch).supply_slots_last_refresh == 0)
  {
    needs_init = TRUE;
  }

  if (!needs_init)
  {
    return;
  }

  // Clear all slots
  for (i = 0; i < 5; i++)
  {
    GET_CRAFT(ch).supply_slot_active[i] = FALSE;
    memset(&GET_CRAFT(ch).supply_slots[i], 0, sizeof(struct supply_contract));
  }

  // Set initial refresh time to 0 to force immediate generation
  GET_CRAFT(ch).supply_slots_last_refresh =
      0; // This will trigger should_refresh_supply_slots to return TRUE
  GET_CRAFT(ch).supply_slots_next_refresh = time(NULL); // Can refresh immediately
}

/* An offer needs a recipe variant to build. Offers saved by older versions can name an instrument
 * recipe without one. */
static bool supply_contract_is_orderable(const struct supply_contract *contract)
{
  return contract->recipe > CRAFT_RECIPE_NONE && contract->recipe < NUM_CRAFTING_RECIPES &&
         contract->variant >= 0 && contract->variant < NUM_CRAFT_VARIANTS;
}

/* The instant the supply-order calendar rules read: offers stay stable for an
 * hour, and event contracts appear on Sundays. The production-linked tests pin
 * it, so the offers they generate do not change with the hour or weekday of the
 * run (issue #92). */
static time_t supply_order_calendar_now(void)
{
#ifdef LUMINARI_CUTEST
  return (time_t)1767787200; /* Wednesday 2026-01-07 12:00:00 UTC */
#else
  return time(NULL);
#endif
}

// Refresh available supply order slots
void refresh_supply_slots(struct char_data *ch)
{
  int available_types[NUM_SUPPLY_CONTRACT_TYPES];
  int num_available = 0;
  int i;
  time_t now = time(NULL);

  // Always include all contract types
  available_types[num_available++] = SUPPLY_CONTRACT_BASIC;
  available_types[num_available++] = SUPPLY_CONTRACT_RUSH;
  available_types[num_available++] = SUPPLY_CONTRACT_BULK;
  available_types[num_available++] = SUPPLY_CONTRACT_QUALITY;
  available_types[num_available++] = SUPPLY_CONTRACT_PRESTIGE;

  /* Add event contracts if available */
  if (is_special_event_active())
  {
    available_types[num_available++] = SUPPLY_CONTRACT_EVENT;
  }

  /* An offer that cannot be selected would otherwise hold its slot for good. */
  for (i = 0; i < 5; i++)
    if (GET_CRAFT(ch).supply_slot_active[i] &&
        !supply_contract_is_orderable(&GET_CRAFT(ch).supply_slots[i]))
      GET_CRAFT(ch).supply_slot_active[i] = FALSE;

  // Generate contracts for empty slots only
  int used_recipes[NUM_CRAFTING_RECIPES];
  int num_used = 0;

  // Track recipes already used in existing slots
  for (i = 0; i < 5; i++)
  {
    if (GET_CRAFT(ch).supply_slot_active[i] && GET_CRAFT(ch).supply_slots[i].recipe > 0)
    {
      used_recipes[num_used++] = GET_CRAFT(ch).supply_slots[i].recipe;
    }
  }

  // Create stable seed based on player ID and refresh time
  int player_seed = (int)GET_IDNUM(ch);
  int base_seed = (player_seed * 997 + (int)(supply_order_calendar_now() / 3600)) % 10000;

  for (i = 0; i < 5; i++)
  {
    // Skip slots that already have contracts or are on cooldown
    if (GET_CRAFT(ch).supply_slot_active[i] || (GET_CRAFT(ch).supply_slot_cooldowns[i] > 0 &&
                                                now < GET_CRAFT(ch).supply_slot_cooldowns[i]))
    {
      continue;
    }

    struct supply_contract *contract = &GET_CRAFT(ch).supply_slots[i];

    // Free any existing strings before clearing the slot
    if (contract->description)
    {
      free(contract->description);
    }
    if (contract->requirements)
    {
      free(contract->requirements);
    }

    // Clear the slot
    memset(contract, 0, sizeof(struct supply_contract));

    // Basic contract setup
    contract->contract_id = i + 1;
    contract->contract_type = available_types[i % num_available];

    // Select a unique recipe
    int attempts = 0;
    bool unique_found = FALSE;
    int contract_seed = base_seed + (i * 137);

    while (!unique_found && attempts < 100)
    {
      contract->recipe = select_stable_craft_recipe(contract_seed + attempts);

      // Check if this recipe is already used
      bool already_used = FALSE;
      int j;
      for (j = 0; j < num_used; j++)
      {
        if (used_recipes[j] == contract->recipe)
        {
          already_used = TRUE;
          break;
        }
      }

      if (!already_used && contract->recipe > 0)
      {
        used_recipes[num_used++] = contract->recipe;
        unique_found = TRUE;
      }
      attempts++;
    }

    // If we couldn't find a unique recipe, try systematic approach
    if (!unique_found)
    {
      int recipe_id;
      for (recipe_id = 1; recipe_id < NUM_CRAFTING_RECIPES && !unique_found; recipe_id++)
      {
        bool already_used = FALSE;
        int j;
        for (j = 0; j < num_used; j++)
        {
          if (used_recipes[j] == recipe_id)
          {
            already_used = TRUE;
            break;
          }
        }
        if (!already_used)
        {
          contract->recipe = recipe_id;
          used_recipes[num_used++] = recipe_id;
          unique_found = TRUE;
        }
      }
    }

    // Only activate slot if we found a valid recipe
    if (unique_found)
    {
      contract->variant = (contract->recipe > 0)
                              ? select_stable_craft_variant(contract->recipe, contract_seed + 73)
                              : 0;

      // Set quality requirements
      contract->quality_tier_requirement = (contract->contract_type == SUPPLY_CONTRACT_QUALITY ||
                                            contract->contract_type == SUPPLY_CONTRACT_PRESTIGE)
                                               ? QUALITY_TIER_SUPERIOR
                                               : QUALITY_TIER_STANDARD;

      // Generate quantity based on contract type
      contract->quantity = generate_contract_quantity(contract->contract_type);

      // Add bulk efficiency bonus for large quantities
      if (contract->quantity >= BULK_EFFICIENCY_THRESHOLD_1)
      {
        int efficiency_bonus = calculate_bulk_efficiency_bonus(contract->quantity);
        contract->quantity = contract->quantity + (contract->quantity * efficiency_bonus / 100);
      }

      // Calculate difficulty modifier based on player level and recipe
      int player_level = GET_LEVEL(ch);
      int recipe_level = MAX(1, contract->recipe);
      contract->difficulty_modifier = MAX(0, recipe_level - player_level);

      // Generate reward with advanced bonuses
      contract->reward = generate_contract_reward(contract->contract_type, contract->quantity,
                                                  contract->difficulty_modifier + recipe_level);

      // Remove time limits as requested
      contract->time_limit = 0;

      // Generate specialized contracts
      if (contract->contract_type == SUPPLY_CONTRACT_PRESTIGE)
      {
        generate_prestige_contract(contract, ch);
      }
      else if (contract->contract_type == SUPPLY_CONTRACT_EVENT)
      {
        generate_event_contract(contract, ch);
      }
      else
      {
        // Generate standard descriptions
        char desc_buf[384], req_buf[256];
        const char *item_name = "unknown item";
        if (contract->recipe > 0 && contract->variant >= 0)
        {
          item_name = crafting_recipes[contract->recipe].variant_descriptions[contract->variant];
        }

        // Helper to add plural without double 's'
        char plural_item[128]; /* Item names are typically short (~20 chars max) */
        int len = (int)strlen(item_name);
        if (contract->quantity > 1 && len > 0 && item_name[len - 1] != 's')
        {
          snprintf(plural_item, sizeof(plural_item), "%ss", item_name);
        }
        else
        {
          strlcpy(plural_item, item_name, sizeof(plural_item));
        }

        switch (contract->contract_type)
        {
        case SUPPLY_CONTRACT_BASIC:
          snprintf(desc_buf, sizeof(desc_buf), "Craft %d %s", contract->quantity,
                   (contract->quantity > 1) ? plural_item : item_name);
          snprintf(req_buf, sizeof(req_buf), "Standard materials for %s crafting", item_name);
          break;
        case SUPPLY_CONTRACT_RUSH:
          snprintf(desc_buf, sizeof(desc_buf), "Craft %d %s", contract->quantity,
                   (contract->quantity > 1) ? plural_item : item_name);
          snprintf(req_buf, sizeof(req_buf), "Standard materials + 50%% bonus experience");
          break;
        case SUPPLY_CONTRACT_BULK:
          snprintf(desc_buf, sizeof(desc_buf), "Bulk order: Craft %d %s with efficiency bonus",
                   contract->quantity, (contract->quantity > 1) ? plural_item : item_name);
          snprintf(req_buf, sizeof(req_buf), "Standard materials, %d%% bulk efficiency bonus",
                   calculate_bulk_efficiency_bonus(contract->quantity));
          break;
        case SUPPLY_CONTRACT_QUALITY:
          snprintf(desc_buf, sizeof(desc_buf), "Premium quality %d %s required", contract->quantity,
                   (contract->quantity > 1) ? plural_item : item_name);
          snprintf(req_buf, sizeof(req_buf), "Superior-grade materials + quality tier bonus");
          break;
        default:
          snprintf(desc_buf, sizeof(desc_buf), "Standard contract for %d %s", contract->quantity,
                   (contract->quantity > 1) ? plural_item : item_name);
          snprintf(req_buf, sizeof(req_buf), "Standard materials");
          break;
        }

        contract->description = strdup(desc_buf);
        contract->requirements = strdup(req_buf);
      }

      // No expiration time since we're removing timers
      contract->expiration_time = 0;

      // Mark slot as active
      GET_CRAFT(ch).supply_slot_active[i] = TRUE;
    }
  }

  // Update refresh timestamps
  GET_CRAFT(ch).supply_slots_last_refresh = now;
  GET_CRAFT(ch).supply_slots_next_refresh = now + 3600; // Next refresh in 1 hour
}

struct supply_contract *generate_available_contracts(struct char_data *ch, int *num_contracts)
{
  // Initialize slots if needed
  initialize_supply_slots(ch);

  // Check if we should refresh slots
  if (should_refresh_supply_slots(ch))
  {
    refresh_supply_slots(ch);
  }

  // Count active slots and create return array
  int active_count = 0;
  int i;
  for (i = 0; i < 5; i++)
  {
    if (GET_CRAFT(ch).supply_slot_active[i])
    {
      active_count++;
    }
  }

  *num_contracts = active_count;

  if (active_count == 0)
  {
    return NULL;
  }

  // Allocate return array
  struct supply_contract *contracts = malloc(sizeof(struct supply_contract) * active_count);
  if (!contracts)
  {
    *num_contracts = 0;
    return NULL;
  }

  // Copy active contracts to return array
  int contract_index = 0;
  for (i = 0; i < 5; i++)
  {
    if (GET_CRAFT(ch).supply_slot_active[i])
    {
      memcpy(&contracts[contract_index], &GET_CRAFT(ch).supply_slots[i],
             sizeof(struct supply_contract));
      // Update contract_id to be sequential
      contracts[contract_index].contract_id = contract_index + 1;

      // Duplicate the strings to avoid double-free issues
      if (GET_CRAFT(ch).supply_slots[i].description)
      {
        contracts[contract_index].description = strdup(GET_CRAFT(ch).supply_slots[i].description);
      }
      else
      {
        contracts[contract_index].description = NULL;
      }

      if (GET_CRAFT(ch).supply_slots[i].requirements)
      {
        contracts[contract_index].requirements = strdup(GET_CRAFT(ch).supply_slots[i].requirements);
      }
      else
      {
        contracts[contract_index].requirements = NULL;
      }

      contract_index++;
    }
  }

  return contracts;
}

void free_contract_list(struct supply_contract *contracts, int num_contracts)
{
  int i;

  if (!contracts)
    return;

  for (i = 0; i < num_contracts; i++)
  {
    if (contracts[i].description)
    {
      free(contracts[i].description);
    }
    if (contracts[i].requirements)
    {
      free(contracts[i].requirements);
    }
  }
  free(contracts);
}

int select_contract_by_id(struct char_data *ch, int contract_id)
{
  int num_contracts = 0;
  struct supply_contract *contracts = generate_available_contracts(ch, &num_contracts);

  if (!contracts || contract_id < 1 || contract_id > num_contracts)
  {
    if (contracts)
    {
      free_contract_list(contracts, num_contracts);
    }
    return 0; // Invalid contract
  }

  struct supply_contract *contract = &contracts[contract_id - 1];

  /* Refused until the next refresh replaces it. */
  if (!supply_contract_is_orderable(contract))
  {
    free_contract_list(contracts, num_contracts);
    return 0;
  }

  // Find which slot this contract corresponds to and deactivate it
  int slot_found = -1;
  int i;
  for (i = 0; i < 5; i++)
  {
    if (GET_CRAFT(ch).supply_slot_active[i] &&
        GET_CRAFT(ch).supply_slots[i].recipe == contract->recipe &&
        GET_CRAFT(ch).supply_slots[i].variant == contract->variant &&
        GET_CRAFT(ch).supply_slots[i].contract_type == contract->contract_type)
    {
      slot_found = i;
      break;
    }
  }

  if (slot_found == -1)
  {
    send_to_char(ch, "Error: Could not find the corresponding contract slot.\r\n");
    free_contract_list(contracts, num_contracts);
    return 0;
  }

  // Deactivate the slot and set cooldown
  GET_CRAFT(ch).supply_slot_active[slot_found] = FALSE;
  GET_CRAFT(ch).supply_slot_cooldowns[slot_found] = time(NULL) + 3600; /* 1 hour cooldown */
  GET_CRAFT(ch).supply_active_slot = slot_found; /* Track which slot is being worked on */

  // Set up the player's crafting project
  GET_CRAFT(ch).crafting_recipe = contract->recipe;
  GET_CRAFT(ch).crafting_item_type = crafting_recipes[contract->recipe].object_type;
  GET_CRAFT(ch).crafting_specific = crafting_recipes[contract->recipe].object_subtype;
  GET_CRAFT(ch).craft_variant = contract->variant;
  GET_CRAFT(ch).crafting_method = SCMD_NEWCRAFT_SUPPLYORDER;
  GET_CRAFT(ch).supply_num_required = contract->quantity;
  GET_NSUPPLY_NUM_MADE(ch) = 0;

  // Store contract type and advanced features
  GET_CRAFT(ch).supply_contract_type = contract->contract_type;
  GET_CRAFT(ch).supply_quality_tier_requirement = contract->quality_tier_requirement;
  // Note: No longer setting expiration time as per user request

  const char *type_color;
  const char *type_name = supply_contract_type_name(contract->contract_type, &type_color);

  send_to_char(ch, "You've accepted the %s%s\tn contract to %s.\r\n", type_color, type_name,
               contract->description);
  send_to_char(ch,
               "Reward upon completion: %d artisan points, plus gold and bonus experience set by "
               "your materials and skill.\r\n",
               contract->quantity * 10);
  send_to_char(ch, "This contract slot will refresh in 1 hour.\r\n");

  if (contract->quality_tier_requirement > QUALITY_TIER_STANDARD)
  {
    send_to_char(ch, "\tYThis contract requires superior quality materials!\tn\r\n");
  }

  // Award reputation points for accepting challenging contracts
  int rep_bonus = contract->contract_type * 2;
  add_reputation_points(ch, rep_bonus);

  free_contract_list(contracts, num_contracts);
  return 1; // Success
}

// Phase 3: Advanced Features Implementation

// Reputation system functions
int get_player_reputation_rank(struct char_data *ch)
{
  int points = get_player_reputation_points(ch);

  if (points >= REP_THRESHOLD_GRANDMASTER)
    return REP_RANK_GRANDMASTER;
  if (points >= REP_THRESHOLD_MASTER)
    return REP_RANK_MASTER;
  if (points >= REP_THRESHOLD_EXPERT)
    return REP_RANK_EXPERT;
  if (points >= REP_THRESHOLD_JOURNEYMAN)
    return REP_RANK_JOURNEYMAN;
  if (points >= REP_THRESHOLD_APPRENTICE)
    return REP_RANK_APPRENTICE;

  return REP_RANK_NOVICE;
}

int get_player_reputation_points(struct char_data *ch)
{
  return GET_CRAFT(ch).supply_reputation_points;
}

void add_reputation_points(struct char_data *ch, int points)
{
  int old_rank = get_player_reputation_rank(ch);
  GET_CRAFT(ch).supply_reputation_points += points;
  int new_rank = get_player_reputation_rank(ch);

  if (new_rank > old_rank)
  {
    send_to_char(ch, "\tgYour crafting reputation has improved!\tn\r\n");
    send_to_char(ch, "\tYYou are now a %s crafter!\tn\r\n", get_reputation_rank_name(new_rank));
  }
}

const char *get_reputation_rank_name(int rank)
{
  switch (rank)
  {
  case REP_RANK_NOVICE:
    return "Novice";
  case REP_RANK_APPRENTICE:
    return "Apprentice";
  case REP_RANK_JOURNEYMAN:
    return "Journeyman";
  case REP_RANK_EXPERT:
    return "Expert";
  case REP_RANK_MASTER:
    return "Master";
  case REP_RANK_GRANDMASTER:
    return "Grandmaster";
  default:
    return "Unknown";
  }
}

// Quality tier system
int calculate_quality_tier_bonus(struct char_data *ch)
{
  int bonus = 0;
  int i = 0;

  // Calculate bonus based on material quality
  for (i = 0; i < NUM_CRAFT_GROUPS; i++)
  {
    if (GET_CRAFT(ch).materials[i][0] > CRAFT_MAT_NONE)
    {
      int mat_grade = material_grade(GET_CRAFT(ch).materials[i][0]);
      bonus += mat_grade * 5; // 5% bonus per material grade
    }
  }

  // Cap at legendary tier (100% bonus)
  return MIN(bonus, 100);
}

// Bulk efficiency system
int calculate_bulk_efficiency_bonus(int quantity)
{
  if (quantity >= BULK_EFFICIENCY_THRESHOLD_3)
    return 30; // 30% bonus
  if (quantity >= BULK_EFFICIENCY_THRESHOLD_2)
    return 20; // 20% bonus
  if (quantity >= BULK_EFFICIENCY_THRESHOLD_1)
    return 10; // 10% bonus
  return 0;
}

// Contract expiration system
bool is_contract_expired(struct char_data *ch)
{
  if (GET_CRAFT(ch).supply_contract_expiration == 0)
    return FALSE; // No expiration set
  return (time(0) > GET_CRAFT(ch).supply_contract_expiration);
}

void update_contract_expiration(struct char_data *ch, int contract_type)
{
  time_t now = time(0);
  int hours = 0;

  switch (contract_type)
  {
  case SUPPLY_CONTRACT_BASIC:
    hours = CONTRACT_EXPIRE_BASIC;
    break;
  case SUPPLY_CONTRACT_RUSH:
    hours = CONTRACT_EXPIRE_RUSH;
    break;
  case SUPPLY_CONTRACT_BULK:
    hours = CONTRACT_EXPIRE_BULK;
    break;
  case SUPPLY_CONTRACT_QUALITY:
    hours = CONTRACT_EXPIRE_QUALITY;
    break;
  case SUPPLY_CONTRACT_PRESTIGE:
    hours = CONTRACT_EXPIRE_PRESTIGE;
    break;
  case SUPPLY_CONTRACT_EVENT:
    hours = CONTRACT_EXPIRE_EVENT;
    break;
  default:
    hours = CONTRACT_EXPIRE_BASIC;
    break;
  }

  GET_CRAFT(ch).supply_contract_expiration =
      now + ((time_t)hours * 3600); // Convert hours to seconds
}

// Special event system
int get_event_contract_availability(void)
{
  // Simple time-based event system - events every 7 days
  time_t now = supply_order_calendar_now();
  struct tm local;

  if (!localtime_r(&now, &local))
    return 0;

  // Event active on Sundays (day 0)
  return (local.tm_wday == 0) ? 1 : 0;
}

bool is_special_event_active(void)
{
  return get_event_contract_availability() > 0;
}

void generate_prestige_contract(struct supply_contract *contract,
                                struct char_data *ch __attribute__((unused)))
{
  // Prestige contracts are high-level, high-reward contracts
  contract->contract_type = SUPPLY_CONTRACT_PRESTIGE;
  contract->quantity = dice(3, 3) + 2; // 5-11 items
  contract->quality_tier_requirement = QUALITY_TIER_EXCEPTIONAL;

  // Higher base reward
  contract->reward = generate_contract_reward(SUPPLY_CONTRACT_PRESTIGE, contract->quantity,
                                              contract->difficulty_modifier + 5);

  // Enhanced descriptions
  char desc_buf[256], req_buf[256];
  const char *item_name = "masterwork item";
  if (contract->recipe > 0 && contract->variant >= 0)
  {
    item_name = crafting_recipes[contract->recipe].variant_descriptions[contract->variant];
  }

  snprintf(desc_buf, sizeof(desc_buf), "PRESTIGE: Craft %d exceptional %s%s for the royal court",
           contract->quantity, item_name, (contract->quantity > 1) ? "s" : "");
  snprintf(req_buf, sizeof(req_buf), "Master-grade materials + exceptional craftsmanship required");

  contract->description = strdup(desc_buf);
  contract->requirements = strdup(req_buf);
}

void generate_event_contract(struct supply_contract *contract,
                             struct char_data *ch __attribute__((unused)))
{
  // Event contracts are time-limited special opportunities
  contract->contract_type = SUPPLY_CONTRACT_EVENT;
  contract->quantity = dice(2, 4) + 1; // 3-9 items
  contract->quality_tier_requirement = QUALITY_TIER_SUPERIOR;

  // Bonus reward for limited time
  contract->reward = generate_contract_reward(SUPPLY_CONTRACT_EVENT, contract->quantity,
                                              contract->difficulty_modifier) *
                     2; // Double reward

  // Event-specific descriptions
  char desc_buf[256], req_buf[256];
  const char *item_name = "festival item";
  if (contract->recipe > 0 && contract->variant >= 0)
  {
    item_name = crafting_recipes[contract->recipe].variant_descriptions[contract->variant];
  }

  snprintf(desc_buf, sizeof(desc_buf), "FESTIVAL EVENT: Craft %d %s%s for the harvest celebration",
           contract->quantity, item_name, (contract->quantity > 1) ? "s" : "");
  snprintf(req_buf, sizeof(req_buf), "Superior materials + limited time offer (ends soon!)");

  contract->description = strdup(desc_buf);
  contract->requirements = strdup(req_buf);
}

void show_supply_order_cooldowns(struct char_data *ch)
{
  time_t now = time(NULL);

  /* Character validation */
  if (!ch)
  {
    return;
  }

  if (should_refresh_supply_slots(ch))
    refresh_supply_slots(ch);

  text_line(ch, "SUPPLY ORDER TIMING INFORMATION", 90, '-', '-');

  /* Active contract expiration */
  if (GET_CRAFT(ch).crafting_method == SCMD_NEWCRAFT_SUPPLYORDER &&
      GET_CRAFT(ch).supply_contract_expiration > 0)
  {
    time_t expires = GET_CRAFT(ch).supply_contract_expiration;

    if (now < expires)
    {
      int hours_left = (int)((expires - now) / 3600);
      int minutes_left = (int)(((expires - now) % 3600) / 60);

      const char *urgency_color;
      if (hours_left <= 6)
      {
        urgency_color = "\tr"; /* Red for urgent */
      }
      else if (hours_left <= 24)
      {
        urgency_color = "\ty"; /* Yellow for warning */
      }
      else
      {
        urgency_color = "\tg"; /* Green for safe */
      }

      send_to_char(ch, "Active Contract Expiration: %s%d hours, %d minutes\tn\r\n", urgency_color,
                   hours_left, minutes_left);
    }
    else
    {
      send_to_char(ch, "Active Contract Status: \trEXPIRED\tn\r\n");
    }
  }
  else if (GET_CRAFT(ch).crafting_method == SCMD_NEWCRAFT_SUPPLYORDER)
  {
    send_to_char(ch, "Active Contract: No expiration set\r\n");
  }
  else
  {
    send_to_char(ch, "Active Contract: None\r\n");
  }

  /* Contract slot refresh timing */
  if (GET_CRAFT(ch).supply_slots_next_refresh > 0)
  {
    if (now < GET_CRAFT(ch).supply_slots_next_refresh)
    {
      int refresh_hours = (int)((GET_CRAFT(ch).supply_slots_next_refresh - now) / 3600);
      int refresh_minutes = (int)(((GET_CRAFT(ch).supply_slots_next_refresh - now) % 3600) / 60);

      send_to_char(ch, "Contract Slots Refresh: \tc%d hours, %d minutes\tn\r\n", refresh_hours,
                   refresh_minutes);
    }
    else
    {
      send_to_char(ch, "Contract Slots Refresh: \tgAvailable now\tn\r\n");
    }
  }
  else
  {
    send_to_char(ch, "Contract Slots Refresh: \tgNever refreshed - available now\tn\r\n");
  }

  /* Last refresh time */
  if (GET_CRAFT(ch).supply_slots_last_refresh > 0)
  {
    int last_refresh_hours = (int)((now - GET_CRAFT(ch).supply_slots_last_refresh) / 3600);
    int last_refresh_minutes = (int)(((now - GET_CRAFT(ch).supply_slots_last_refresh) % 3600) / 60);

    send_to_char(ch, "Last Slot Refresh: %d hours, %d minutes ago\r\n", last_refresh_hours,
                 last_refresh_minutes);
  }
  else
  {
    send_to_char(ch, "Last Slot Refresh: Never\r\n");
  }

  /* Individual slot cooldowns */
  send_to_char(ch, "\r\nIndividual Slot Cooldowns:\r\n");
  int any_cooldowns = 0;
  int slot;
  for (slot = 0; slot < 5; slot++)
  {
    if (GET_CRAFT(ch).supply_slot_cooldowns[slot] > 0)
    {
      if (now < GET_CRAFT(ch).supply_slot_cooldowns[slot])
      {
        int cooldown_hours = (int)((GET_CRAFT(ch).supply_slot_cooldowns[slot] - now) / 3600);
        int cooldown_minutes =
            (int)(((GET_CRAFT(ch).supply_slot_cooldowns[slot] - now) % 3600) / 60);

        send_to_char(ch, "  Slot %d: \tr%d hours, %d minutes remaining\tn\r\n", slot + 1,
                     cooldown_hours, cooldown_minutes);
        any_cooldowns = 1;
      }
      else
      {
        send_to_char(ch, "  Slot %d: \tgCooldown expired\tn\r\n", slot + 1);
      }
    }
  }

  if (!any_cooldowns)
  {
    send_to_char(ch, "  \tgNo active cooldowns\tn\r\n");
  }

  /* Special event timing */
  if (is_special_event_active())
  {
    send_to_char(ch, "Special Event Status: \tgActive\tn (Event contracts available)\r\n");
  }
  else
  {
    send_to_char(ch, "Special Event Status: Inactive\r\n");
  }

  send_to_char(ch, "\r\n");
  send_to_char(ch,
               "Use '\tchelp supplyorder\tn' for more information on supply order commands.\r\n");
}

// Function to get the display name for each crafting tool slot
static const char *get_craft_tool_name(int wear_slot)
{
  switch (wear_slot)
  {
  case WEAR_CRAFT_SICKLE:
    return "harvesting sickle (gathering)";
  case WEAR_CRAFT_AXE:
    return "chopping axe (forestry)";
  case WEAR_CRAFT_KNIFE:
    return "skinning knife (hunting, leatherworking)";
  case WEAR_CRAFT_PICKAXE:
    return "pickaxe (mining)";
  case WEAR_CRAFT_ALCHEMY:
    return "alchemy set (alchemy)";
  case WEAR_CRAFT_ARMOR_HAMMER:
    return "armorsmith's hammer (armorsmithing)";
  case WEAR_CRAFT_JEWEL_PLIERS:
    return "jewel's pliers (jewelcraft)";
  case WEAR_CRAFT_NEEDLE:
    return "sewing needle (tailoring)";
  case WEAR_CRAFT_WEAPON_HAMMER:
    return "weaponsmith's hammer (weaponsmithing)";
  default:
    return "unknown tool";
  }
}

// Function to display equipped crafting tools
static void show_craft_equipment(struct char_data *ch)
{
  int craft_slots[] = {WEAR_CRAFT_SICKLE,       WEAR_CRAFT_AXE,     WEAR_CRAFT_KNIFE,
                       WEAR_CRAFT_PICKAXE,      WEAR_CRAFT_ALCHEMY, WEAR_CRAFT_ARMOR_HAMMER,
                       WEAR_CRAFT_JEWEL_PLIERS, WEAR_CRAFT_NEEDLE,  WEAR_CRAFT_WEAPON_HAMMER};
  int num_slots = sizeof(craft_slots) / sizeof(craft_slots[0]);
  int i;
  int has_equipment = 0;

  send_to_char(ch, "\r\n\tgYour Crafting Equipment:\tn\r\n");
  send_to_char(ch, "\tW================================\tn\r\n");

  for (i = 0; i < num_slots; i++)
  {
    int slot = craft_slots[i];
    struct obj_data *obj = GET_EQ(ch, slot);

    if (obj)
    {
      send_to_char(ch, "\tc%-35s\tn : %s\r\n", get_craft_tool_name(slot), obj->short_description);
      has_equipment = 1;
    }
    else
    {
      send_to_char(ch, "\tD%-35s\tn : \tDnothing\tn\r\n", get_craft_tool_name(slot));
    }
  }

  if (!has_equipment)
  {
    send_to_char(ch, "\r\n\tYYou have no crafting tools equipped.\tn\r\n");
    send_to_char(ch, "Use '\tcwear <tool>\tn' to equip crafting tools.\r\n");
  }

  send_to_char(ch, "\r\n");
}

// Main craft equipment command handler
void newcraft_equipment(struct char_data *ch, const char *argument __attribute__((unused)))
{
  show_craft_equipment(ch);
}

void newcraft_show_tools(struct char_data *ch, const char *argument __attribute__((unused)))
{
  struct obj_data *tool = NULL;
  int ability, found_tools = 0;

  send_to_char(ch, "\tcCrafting and Harvesting Tools Status:\tn\r\n");
  send_to_char(ch,
               "==========================================================================\r\n");
  send_to_char(ch, "%-20s %-22s %-15s %-10s\r\n", "Skill", "Equipment Slot", "Bonus",
               "Tool Equipped");
  send_to_char(ch,
               "==========================================================================\r\n");

  // Loop through all crafting and harvesting abilities
  for (ability = START_CRAFT_ABILITIES; ability <= END_HARVEST_ABILITIES; ability++)
  {
    if (!is_crafting_skill_in_game(ability))
      continue;
    char bonus_string[20];
    char where_string[50];

    tool = worn_crafting_tool(ch, ability);
    if (tool != NULL)
    {
      snprintf(bonus_string, sizeof(bonus_string), "+%d", MAX(0, GET_OBJ_VAL(tool, 1)));
      snprintf(where_string, sizeof(where_string), "%s", wear_where[crafting_tool_slot(ability)]);
      strip_colors(where_string);
      send_to_char(ch, "%-20s %-22s %3s \tc%-15s\tn\r\n", ability_names[ability], where_string,
                   bonus_string,
                   tool->short_description ? tool->short_description : "a crafting tool");
      found_tools++;
    }
    else
    {
      send_to_char(ch, "%-20s %-22s %3s \ty%-15s\tn\r\n", ability_names[ability], "---", "---",
                   "None");
    }
  }

  send_to_char(ch,
               "==========================================================================\r\n");
  if (found_tools == 0)
  {
    send_to_char(ch, "\tyNo crafting or harvesting tools currently equipped.\tn\r\n");
    send_to_char(
        ch,
        "\twEquip crafting tools to gain bonuses to your crafting and harvesting skills!\tn\r\n");
  }
  else
  {
    send_to_char(ch, "\tcTotal Tools Equipped: \ty%d\tn\r\n", found_tools);
  }
  send_to_char(ch, "\twUse 'craft help' for more crafting information.\tn\r\n");
}

bool is_crafting_skill_in_game(int skill)
{
  switch (skill)
  {
  case ABILITY_CRAFT_TAILORING:
  case ABILITY_CRAFT_LEATHERWORKING:
  case ABILITY_CRAFT_ARMORSMITHING:
  case ABILITY_CRAFT_WEAPONSMITHING:
  case ABILITY_CRAFT_JEWELCRAFTING:
  case ABILITY_CRAFT_ALCHEMY:
  case ABILITY_HARVEST_FORESTRY:
  case ABILITY_HARVEST_MINING:
  case ABILITY_HARVEST_HUNTING:
  case ABILITY_HARVEST_GATHERING:
    return true;
  default:
    break;
  }
  return false;
}

/**
 * Get base DC for creating a golem based on type and size
 * Small base DC is 15, increases by 5 for each size tier
 */
int get_golem_base_dc(int golem_type, int golem_size)
{
  int base_dc = 15; // Small golem DC
  switch (golem_type)
  {
  case GOLEM_TYPE_WOOD:
    base_dc += 0; // Wood golems are easier
    break;
  case GOLEM_TYPE_STONE:
    base_dc += 10; // Stone golems are moderate
    break;
  case GOLEM_TYPE_IRON:
    base_dc += 20; // Iron golems are hardest
    break;
  case GOLEM_TYPE_BONE:
    base_dc += 5;
    break;
  default:
    base_dc += 0; // Default to wood golem DC
    break;
  }

  // Adjust by size tier
  base_dc += (golem_size * 5);

  return base_dc;
}

/**
 * Get material requirements for a golem
 * Returns the number of material groups required
 */
int get_golem_material_requirements(int golem_type, int golem_size, int *material_types,
                                    int *material_amounts)
{
  int base_material_amount = 0;
  int secondary_material_amount = 0;
  int primary_material = 0;

  if (!material_types || !material_amounts)
    return 0;

  // Base amounts for small golem
  switch (golem_type)
  {
  case GOLEM_TYPE_WOOD:
    primary_material = CRAFT_MAT_ASH_WOOD;
    base_material_amount = 50;      // Small wood golem needs 50 units of wood
    secondary_material_amount = 10; // and 10 units of metal
    break;
  case GOLEM_TYPE_STONE:
    primary_material = CRAFT_MAT_STONE;
    base_material_amount = 50;      // Small stone golem needs 100 units of stone
    secondary_material_amount = 10; // and 20 units of metal
    break;
  case GOLEM_TYPE_IRON:
    primary_material = CRAFT_MAT_IRON;
    base_material_amount = 50; // Small iron golem needs 100 units of iron
    secondary_material_amount = 10;
    break;
  case GOLEM_TYPE_BONE:
    primary_material = CRAFT_MAT_BONE;
    base_material_amount = 20;
    break;
  default:
    return 0;
  }

  // Scale material amounts by size
  base_material_amount *= (golem_size + 1);
  secondary_material_amount *= (golem_size + 1);

  material_types[0] = primary_material;
  material_amounts[0] = base_material_amount;

  if (secondary_material_amount > 0)
  {
    // Iron or steel as secondary material depending on primary
    material_types[1] = (primary_material == CRAFT_MAT_STONE || primary_material == CRAFT_MAT_IRON)
                            ? CRAFT_MAT_STEEL
                            : CRAFT_MAT_BRONZE;
    material_amounts[1] = secondary_material_amount;
    return 2;
  }

  return 1;
}

/**
 * Get mote requirements for a golem
 * Returns number of mote types required
 */
int get_golem_mote_requirements(int golem_type, int golem_size, int *mote_types, int *mote_amounts)
{
  int base_motes = 0;
  int i = 0;
  double size_multiplier = 1.0;

  if (!mote_types || !mote_amounts)
    return 0;

  // Determine base mote amount based on golem type
  switch (golem_type)
  {
  case GOLEM_TYPE_WOOD:
  case GOLEM_TYPE_BONE:
    base_motes = 5;
    break;
  case GOLEM_TYPE_STONE:
    base_motes = 10;
    break;
  case GOLEM_TYPE_IRON:
    base_motes = 20;
    break;
  default:
    return 0;
  }

  // Calculate size multiplier: 20% more per size tier (1.0, 1.2, 1.4, 1.6)
  size_multiplier = 1.0 + (golem_size * 0.2);

  // All 9 mote types required
  for (i = 1; i <= NUM_CRAFT_MOTES - 1; i++)
  {
    mote_types[i - 1] = i;
    mote_amounts[i - 1] = (int)(base_motes * size_multiplier);
  }

  return NUM_CRAFT_MOTES - 1; // Return 9 (one of each mote type)
}

void set_golem_type(struct char_data *ch, const char *arg)
{
  if (!*arg)
  {
    send_to_char(ch, "Available golem types:\r\n");
    send_to_char(ch, "  wood  - Nimble golem made from wood and metal\r\n");
    send_to_char(ch, "  stone - Sturdy golem made from stone and metal\r\n");
    send_to_char(ch, "  iron  - Powerful golem made from iron\r\n");
    return;
  }

  if (is_abbrev(arg, "wood"))
  {
    GET_CRAFT(ch).golem_type = GOLEM_TYPE_WOOD;
    send_to_char(ch, "Golem type set to: Wood\r\n");
  }
  else if (is_abbrev(arg, "stone"))
  {
    GET_CRAFT(ch).golem_type = GOLEM_TYPE_STONE;
    send_to_char(ch, "Golem type set to: Stone\r\n");
  }
  else if (is_abbrev(arg, "iron"))
  {
    GET_CRAFT(ch).golem_type = GOLEM_TYPE_IRON;
    send_to_char(ch, "Golem type set to: Iron\r\n");
  }
  else
  {
    send_to_char(ch, "Unknown golem type. Use: wood, stone, or iron\r\n");
  }
}

void set_golem_size(struct char_data *ch, const char *arg)
{
  if (!*arg)
  {
    send_to_char(ch, "Available golem sizes:\r\n");
    send_to_char(ch, "  small  - Easier to construct, requires fewer materials\r\n");
    send_to_char(ch, "  medium - Standard size golem\r\n");
    send_to_char(ch, "  large  - Larger construction, more difficult\r\n");
    send_to_char(ch, "  huge   - Most powerful, requires large amount of materials\r\n");
    return;
  }

  if (is_abbrev(arg, "small"))
  {
    GET_CRAFT(ch).golem_size = GOLEM_SIZE_SMALL;
    send_to_char(ch, "Golem size set to: Small\r\n");
  }
  else if (is_abbrev(arg, "medium"))
  {
    GET_CRAFT(ch).golem_size = GOLEM_SIZE_MEDIUM;
    send_to_char(ch, "Golem size set to: Medium\r\n");
  }
  else if (is_abbrev(arg, "large"))
  {
    GET_CRAFT(ch).golem_size = GOLEM_SIZE_LARGE;
    send_to_char(ch, "Golem size set to: Large\r\n");
  }
  else if (is_abbrev(arg, "huge"))
  {
    GET_CRAFT(ch).golem_size = GOLEM_SIZE_HUGE;
    send_to_char(ch, "Golem size set to: Huge\r\n");
  }
  else
  {
    send_to_char(ch, "Unknown golem size. Use: small, medium, large, or huge\r\n");
  }
}

void show_current_golem_craft(struct char_data *ch)
{
  int i = 0, material_types[3] = {0}, material_amounts[3] = {0};
  int mote_types[NUM_CRAFT_MOTES] = {0}, mote_amounts[NUM_CRAFT_MOTES] = {0};
  int num_mats = 0, num_motes = 0;
  const char *golem_type_names[] = {"None", "Wood", "Stone", "Iron"};
  const char *golem_size_names[] = {"Small", "Medium", "Large", "Huge"};

  send_to_char(ch, "\tc=== Current Golem Craft Project ===\tn\r\n");
  send_to_char(ch, "Golem Type: %s\r\n", golem_type_names[GET_CRAFT(ch).golem_type]);
  send_to_char(ch, "Golem Size: %s\r\n", golem_size_names[GET_CRAFT(ch).golem_size]);

  if (GET_CRAFT(ch).golem_type != GOLEM_TYPE_NONE && GET_CRAFT(ch).golem_size != -1)
  {
    int dc = get_golem_base_dc(GET_CRAFT(ch).golem_type, GET_CRAFT(ch).golem_size);
    send_to_char(ch, "Base DC: %d (vs Arcana skill)\r\n", dc);

    num_mats = get_golem_material_requirements(GET_CRAFT(ch).golem_type, GET_CRAFT(ch).golem_size,
                                               material_types, material_amounts);
    send_to_char(ch, "\tcMaterials Required:\tn\r\n");
    for (i = 0; i < num_mats; i++)
    {
      if (material_types[i] > 0)
      {
        int owned;

        // For wood golems (primary material), must use a single wood type
        if (GET_CRAFT(ch).golem_type == GOLEM_TYPE_WOOD && i == 0)
        {
          int mat;
          int has_sufficient_wood = false;

          // Check if any single wood type has enough
          for (mat = 1; mat < NUM_CRAFT_MATS; mat++)
          {
            if (craft_group_by_material(mat) == CRAFT_GROUP_WOOD)
            {
              if (GET_CRAFT_MAT(ch, mat) >= material_amounts[i])
              {
                has_sufficient_wood = true;
                break;
              }
            }
          }

          // Show status
          owned = 0;
          for (mat = 1; mat < NUM_CRAFT_MATS; mat++)
          {
            if (craft_group_by_material(mat) == CRAFT_GROUP_WOOD)
            {
              owned += GET_CRAFT_MAT(ch, mat);
            }
          }

          send_to_char(ch,
                       "  Wood (any single type): %d units needed (you have %d total across all "
                       "types, single-type sufficient: %s) %s\r\n",
                       material_amounts[i], owned, has_sufficient_wood ? "\tGYes\tn" : "\tRNo\tn",
                       has_sufficient_wood ? "\tG+\tn" : "\tR!\tn");
        }
        else
        {
          owned = GET_CRAFT_MAT(ch, material_types[i]);
          send_to_char(ch, "  %s: %d units (owned: %d) %s\r\n",
                       crafting_materials[material_types[i]], material_amounts[i], owned,
                       owned >= material_amounts[i] ? "\tG+\tn" : "\tR!\tn");
        }
      }
    }

    num_motes = get_golem_mote_requirements(GET_CRAFT(ch).golem_type, GET_CRAFT(ch).golem_size,
                                            mote_types, mote_amounts);
    send_to_char(ch, "\tcMotes Required:\tn\r\n");
    for (i = 0; i < num_motes; i++)
    {
      if (mote_types[i] > 0)
      {
        int owned = GET_CRAFT_MOTES(ch, mote_types[i]);
        send_to_char(ch, "  %s: %d (owned: %d) %s\r\n", crafting_motes[mote_types[i]],
                     mote_amounts[i], owned, owned >= mote_amounts[i] ? "\tG+\tn" : "\tR!\tn");
      }
    }
  }
}

void reset_current_golem_craft(struct char_data *ch)
{
  GET_CRAFT(ch).golem_type = GOLEM_TYPE_NONE;
  GET_CRAFT(ch).golem_size = GOLEM_SIZE_SMALL;
  memset(GET_CRAFT(ch).golem_materials, 0, sizeof(GET_CRAFT(ch).golem_materials));
  memset(GET_CRAFT(ch).golem_motes_required, 0, sizeof(GET_CRAFT(ch).golem_motes_required));
  /* Every finished golem project ends here; a stale method would block supply orders. */
  if (GET_CRAFT(ch).crafting_method == SCMD_NEWCRAFT_GOLEM)
    GET_CRAFT(ch).crafting_method = 0;
  send_to_char(ch, "Golem crafting project reset.\r\n");
}

bool begin_golem_craft(struct char_data *ch)
{
  int i = 0, material_types[3] = {0}, material_amounts[3] = {0};
  int mote_types[NUM_CRAFT_MOTES] = {0}, mote_amounts[NUM_CRAFT_MOTES] = {0};
  int num_mats = 0, num_motes = 0;
  int seconds = 0;
  int golem_type = GET_CRAFT(ch).golem_type;

  if (craft_project_holds_supply_order(ch))
    return false;

  if (golem_type == GOLEM_TYPE_NONE)
  {
    send_to_char(
        ch, "You must set a golem type first. Use: craft create golem type (wood|stone|iron)\r\n");
    return false;
  }

  // Check for required feats based on golem type
  switch (golem_type)
  {
  case GOLEM_TYPE_WOOD:
    if (!HAS_FEAT(ch, FEAT_CONSTRUCT_WOOD_GOLEM))
    {
      send_to_char(
          ch,
          "You do not have the 'construct wood golem' feat required to create wood golems.\r\n");
      return false;
    }
    break;
  case GOLEM_TYPE_STONE:
    if (!HAS_FEAT(ch, FEAT_CONSTRUCT_STONE_GOLEM))
    {
      send_to_char(
          ch,
          "You do not have the 'construct stone golem' feat required to create stone golems.\r\n");
      return false;
    }
    break;
  case GOLEM_TYPE_IRON:
    if (!HAS_FEAT(ch, FEAT_CONSTRUCT_IRON_GOLEM))
    {
      send_to_char(
          ch,
          "You do not have the 'construct iron golem' feat required to create iron golems.\r\n");
      return false;
    }
    break;
  default:
    send_to_char(ch, "Unknown golem type. Use: craft create golem type (wood|stone|iron)\r\n");
    return false;
  }

  num_mats = get_golem_material_requirements(GET_CRAFT(ch).golem_type, GET_CRAFT(ch).golem_size,
                                             material_types, material_amounts);
  num_motes = get_golem_mote_requirements(GET_CRAFT(ch).golem_type, GET_CRAFT(ch).golem_size,
                                          mote_types, mote_amounts);

  // Check materials
  for (i = 0; i < num_mats; i++)
  {
    if (material_types[i] > 0)
    {
      // For wood golems (primary material), must use a single wood type with sufficient units
      if (GET_CRAFT(ch).golem_type == GOLEM_TYPE_WOOD && i == 0)
      {
        // Find the first wood type that has enough units
        int mat;
        int found_wood_type = -1;

        for (mat = 1; mat < NUM_CRAFT_MATS; mat++)
        {
          if (craft_group_by_material(mat) == CRAFT_GROUP_WOOD)
          {
            if (GET_CRAFT_MAT(ch, mat) >= material_amounts[i])
            {
              found_wood_type = mat;
              break; // Lowest grade wood type will be used first
            }
          }
        }

        if (found_wood_type == -1)
        {
          send_to_char(ch,
                       "You do not have a single wood type with enough materials. Need %d units of "
                       "one wood type.\r\n",
                       material_amounts[i]);
          return false;
        }

        /* Use the selected wood type; the requirements stored below keep it for completion */
        material_types[i] = found_wood_type;
      }
      else
      {
        // For non-wood materials or secondary materials, check specific type
        if (GET_CRAFT_MAT(ch, material_types[i]) < material_amounts[i])
        {
          send_to_char(ch, "You do not have enough %s. Need %d, have %d.\r\n",
                       crafting_materials[material_types[i]], material_amounts[i],
                       GET_CRAFT_MAT(ch, material_types[i]));
          return false;
        }
      }
    }
  }

  // Check motes
  for (i = 0; i < num_motes; i++)
  {
    if (mote_types[i] > 0 && GET_CRAFT_MOTES(ch, mote_types[i]) < mote_amounts[i])
    {
      send_to_char(ch, "You do not have enough %s. Need %d, have %d.\r\n",
                   crafting_motes[mote_types[i]], mote_amounts[i],
                   GET_CRAFT_MOTES(ch, mote_types[i]));
      return false;
    }
  }

  // Store requirements for later consumption
  for (i = 0; i < num_mats; i++)
  {
    GET_CRAFT(ch).golem_materials[i][0] = material_types[i];
    GET_CRAFT(ch).golem_materials[i][1] = material_amounts[i];
  }

  for (i = 0; i < num_motes; i++)
  {
    GET_CRAFT(ch).golem_motes_required[i] = mote_amounts[i];
  }

  // Calculate craft time (base 2 minutes per size tier + 1 minute base)
  seconds = CREATE_BASE_TIME + (GET_CRAFT(ch).golem_size * 60);

  if (!start_craft_activity(ch, SCMD_NEWCRAFT_GOLEM, seconds))
    return false;
  GET_CRAFT(ch).dc = get_golem_base_dc(GET_CRAFT(ch).golem_type, GET_CRAFT(ch).golem_size);
  GET_CRAFT(ch).skill_type = ABILITY_ARCANA; // Use Arcana skill for golem crafting

  const char *golem_type_names[] = {"", "wood", "stone", "iron"};
  const char *golem_size_names[] = {"small", "medium", "large", "huge"};

  send_to_char(ch,
               "You begin constructing a %s %s golem. This will take approximately %d minutes and "
               "%d seconds.\r\n",
               golem_size_names[GET_CRAFT(ch).golem_size], golem_type_names[golem_type],
               seconds / 60, seconds % 60);
  act("$n begins constructing a golem.", FALSE, ch, 0, 0, TO_ROOM);

  return true;
}

/**
 * Get the mob VNUM for a golem based on type and size
 */
static int get_golem_vnum(int golem_type, int golem_size)
{
  /* Dedicated recipe prototypes; legacy IDs remain recognized below. */
  // Each type has 4 sizes: small(0), medium(1), large(2), huge(3)

  int base_vnum = 0;

  if (golem_size < 0 || golem_size > 3)
    return NOBODY;

  switch (golem_type)
  {
  case GOLEM_TYPE_WOOD:
    base_vnum = PET_GOLEM_WOOD_SMALL;
    break;
  case GOLEM_TYPE_STONE:
    base_vnum = PET_GOLEM_STONE_SMALL;
    break;
  case GOLEM_TYPE_IRON:
    base_vnum = PET_GOLEM_IRON_SMALL;
    break;
  default:
    return NOBODY;
  }

  // Add size offset (0 for small, 1 for medium, 2 for large, 3 for huge)
  return base_vnum + golem_size;
}

/**
 * Get golem type from VNUM (reverse of get_golem_vnum)
 */
int get_golem_type_from_vnum(int vnum)
{
  if (vnum == PET_GOLEM_BONE)
    return GOLEM_TYPE_BONE;
  if ((vnum >= GOLEM_WOOD_SMALL && vnum <= GOLEM_WOOD_HUGE) ||
      (vnum >= PET_GOLEM_WOOD_SMALL && vnum <= PET_GOLEM_WOOD_HUGE))
    return GOLEM_TYPE_WOOD;
  else if ((vnum >= GOLEM_STONE_SMALL && vnum <= GOLEM_STONE_HUGE) ||
           (vnum >= PET_GOLEM_STONE_SMALL && vnum <= PET_GOLEM_STONE_HUGE))
    return GOLEM_TYPE_STONE;
  else if ((vnum >= GOLEM_IRON_SMALL && vnum <= GOLEM_IRON_HUGE) ||
           (vnum >= PET_GOLEM_IRON_SMALL && vnum <= PET_GOLEM_IRON_HUGE))
    return GOLEM_TYPE_IRON;

  return -1;
}

/**
 * Get golem size from VNUM (reverse of get_golem_vnum)
 */
int get_golem_size_from_vnum(int vnum)
{
  int golem_type = get_golem_type_from_vnum(vnum);
  int base_vnum = 0;

  if (vnum == PET_GOLEM_BONE)
    return GOLEM_SIZE_MEDIUM;

  if (golem_type < 0)
    return -1;

  switch (golem_type)
  {
  case GOLEM_TYPE_WOOD:
    base_vnum = vnum >= PET_GOLEM_WOOD_SMALL && vnum <= PET_GOLEM_WOOD_HUGE ? PET_GOLEM_WOOD_SMALL
                                                                            : GOLEM_WOOD_SMALL;
    break;
  case GOLEM_TYPE_STONE:
    base_vnum = vnum >= PET_GOLEM_STONE_SMALL && vnum <= PET_GOLEM_STONE_HUGE
                    ? PET_GOLEM_STONE_SMALL
                    : GOLEM_STONE_SMALL;
    break;
  case GOLEM_TYPE_IRON:
    base_vnum = vnum >= PET_GOLEM_IRON_SMALL && vnum <= PET_GOLEM_IRON_HUGE ? PET_GOLEM_IRON_SMALL
                                                                            : GOLEM_IRON_SMALL;
    break;
  default:
    return -1;
  }

  // Size is the offset from the base VNUM
  return vnum - base_vnum;
}

/**
 * Check if character already has a golem follower
 */
bool has_golem_follower(struct char_data *ch)
{
  struct follow_type *k;

  if (!ch->followers)
    return false;

  for (k = ch->followers; k; k = k->next)
  {
    if (IS_PET(k->follower) && MOB_FLAGGED(k->follower, MOB_GOLEM))
      return true;
  }

  return false;
}

/**
 * Recover materials from a golem when it's destroyed or dies
 * recovery_percent: percentage of original materials to recover (e.g., 50 for 50%)
 */
void recover_golem_materials(struct char_data *ch, struct char_data *golem, int recovery_percent)
{
  int golem_type, golem_size, golem_vnum;
  int material_types[3] = {0}, material_amounts[3] = {0};
  int num_mats = 0, i = 0;
  int recovered = 0;

  if (!ch || !golem || !IS_NPC(golem))
    return;

  golem_vnum = GET_MOB_VNUM(golem);
  golem_type = get_golem_type_from_vnum(golem_vnum);
  golem_size = get_golem_size_from_vnum(golem_vnum);

  if (golem_type < 0 || golem_size < 0)
    return;

  num_mats =
      get_golem_material_requirements(golem_type, golem_size, material_types, material_amounts);

  send_to_char(ch, "\tGMaterials recovered:\tn\r\n");

  for (i = 0; i < num_mats; i++)
  {
    if (material_types[i] > 0 && material_amounts[i] > 0)
    {
      recovered = (material_amounts[i] * recovery_percent) / 100;
      if (recovered > 0 && craft_balance_add(ch, material_types[i], recovered))
        send_to_char(ch, "  %d %s\r\n", recovered, crafting_materials[material_types[i]]);
      else if (recovered > 0)
        send_to_char(ch, "  %d %s (lost: your storage is full)\r\n", recovered,
                     crafting_materials[material_types[i]]);
    }
  }
}

void craft_golem_complete(struct char_data *ch)
{
  int roll, dc, skill, i = 0;
  int material_types[3] = {0}, material_amounts[3] = {0};
  int mote_types[NUM_CRAFT_MOTES] = {0}, mote_amounts[NUM_CRAFT_MOTES] = {0};
  int num_mats = 0, num_motes = 0;
  int golem_vnum = NOBODY;
  mob_rnum golem_rnum;
  int golem_type, golem_size;
  struct char_data *golem = NULL;
  struct domain_entity_handle owner, created;
  const char *golem_type_names[] = {"", "wood", "stone", "iron"};
  const char *golem_size_names[] = {"small", "medium", "large", "huge"};

  if (ch == NULL || IS_NPC(ch) || !VALID_ROOM_RNUM(IN_ROOM(ch)))
    return;
  golem_type = GET_CRAFT(ch).golem_type;
  golem_size = GET_CRAFT(ch).golem_size;
  golem_vnum = get_golem_vnum(golem_type, golem_size);
  golem_rnum = real_mobile(golem_vnum);
  if (golem_vnum == (int)NOBODY || mob_proto == NULL || golem_rnum == NOBODY ||
      GET_REAL_RACE(&mob_proto[golem_rnum]) != RACE_TYPE_CONSTRUCT ||
      !can_add_follower_by_flag(ch, MOB_GOLEM))
  {
    send_to_char(ch, "You cannot complete this golem. Your materials are retained.\r\n");
    reset_current_golem_craft(ch);
    return;
  }

  roll = d20(ch);
  dc = GET_CRAFT(ch).dc;
  skill = get_craft_roll_value(ch, ABILITY_ARCANA);

  send_to_char(ch, "You rolled %d + your Arcana skill of %d = total of %d vs. dc %d.\r\n", roll,
               skill, roll + skill, dc);

  num_mats = get_golem_material_requirements(GET_CRAFT(ch).golem_type, GET_CRAFT(ch).golem_size,
                                             material_types, material_amounts);
  num_motes = get_golem_mote_requirements(GET_CRAFT(ch).golem_type, GET_CRAFT(ch).golem_size,
                                          mote_types, mote_amounts);

  /* Recheck the selected resources at completion, including failed rituals. */
  if (GET_CRAFT(ch).golem_type == GOLEM_TYPE_WOOD)
  {
    material_types[0] = GET_CRAFT(ch).golem_materials[0][0];
    if (material_types[0] <= 0 || material_types[0] >= NUM_CRAFT_MATS ||
        craft_group_by_material(material_types[0]) != CRAFT_GROUP_WOOD)
      goto missing_resources;
  }
  for (i = 0; i < num_mats; i++)
    if (material_types[i] <= 0 || material_types[i] >= NUM_CRAFT_MATS ||
        GET_CRAFT_MAT(ch, material_types[i]) < material_amounts[i])
      goto missing_resources;
  for (i = 0; i < num_motes; i++)
    if (mote_types[i] <= 0 || mote_types[i] >= NUM_CRAFT_MOTES ||
        GET_CRAFT_MOTES(ch, mote_types[i]) < mote_amounts[i])
      goto missing_resources;

  if (roll + skill >= dc)
  {
    /* Materialize and reserve ownership before spending resources or callbacks. */
    golem = read_mobile(golem_vnum, VIRTUAL);
    if (golem == NULL)
    {
      send_to_char(ch, "The golem could not be created. Your materials are retained.\r\n");
      reset_current_golem_craft(ch);
      return;
    }
    SET_BIT_AR(AFF_FLAGS(golem), AFF_CHARM);
    SET_BIT_AR(MOB_FLAGS(golem), MOB_GOLEM);
    golem->char_specials.is_charmie = true;
    GET_REAL_RACE(golem) = RACE_TYPE_CONSTRUCT;
    if (!attach_follower(golem, ch))
    {
      extract_char(golem);
      reset_current_golem_craft(ch);
      send_to_char(ch, "The golem could not be bound. Your materials are retained.\r\n");
      return;
    }
    owner = domain_event_character_handle(ch);
    created = domain_event_character_handle(golem);
    if (!domain_entity_handle_is_valid(owner) || !domain_entity_handle_is_valid(created))
    {
      extract_char(golem);
      reset_current_golem_craft(ch);
      return;
    }
    X_LOC(golem) = world[IN_ROOM(ch)].coords[0];
    Y_LOC(golem) = world[IN_ROOM(ch)].coords[1];
    char_to_room(golem, IN_ROOM(ch));
    ch = domain_event_world_resolve_character(owner);
    golem = domain_event_world_resolve_character(created);
    if (ch == NULL || golem == NULL || golem->master != ch || MOB_FLAGGED(golem, MOB_NOTDEADYET) ||
        IN_ROOM(golem) != IN_ROOM(ch))
    {
      if (golem != NULL)
        extract_char(golem);
      if (ch != NULL)
      {
        reset_current_golem_craft(ch);
        send_to_char(ch, "The golem could not arrive. Your materials are retained.\r\n");
      }
      return;
    }

    // Consume materials and motes
    for (i = 0; i < num_mats; i++)
    {
      if (material_types[i] > 0)
      {
        GET_CRAFT_MAT(ch, material_types[i]) -= material_amounts[i];
      }
    }

    for (i = 0; i < num_motes; i++)
    {
      if (mote_types[i] > 0)
        GET_CRAFT_MOTES(ch, mote_types[i]) -= mote_amounts[i];
    }

    send_to_char(ch, "\tGSuccess!\tn You have successfully constructed a %s %s golem!\r\n",
                 golem_size_names[golem_size], golem_type_names[golem_type]);
    reset_current_golem_craft(ch);
    load_mtrigger(golem);
    ch = domain_event_world_resolve_character(owner);
    golem = domain_event_world_resolve_character(created);
    if (ch == NULL)
      return;
    if (golem != NULL && !MOB_FLAGGED(golem, MOB_NOTDEADYET) && golem->master == ch &&
        !GROUP(golem) && GROUP(ch) && GROUP_LEADER(GROUP(ch)) == ch)
      join_group(golem, GROUP(ch));
    ch = domain_event_world_resolve_character(owner);
    if (ch != NULL && !save_char_pets(ch))
      send_to_char(ch, "Your pet state could not be saved. Try 'save' again later.\r\n");
    golem = domain_event_world_resolve_character(created);
    if (ch != NULL && golem != NULL && !MOB_FLAGGED(golem, MOB_NOTDEADYET) && golem->master == ch)
      act("$n constructs $N, who springs to life and follows $m!", FALSE, ch, 0, golem, TO_ROOM);
    return;
  }
  else
  {
    send_to_char(ch, "\tRFailed!\tn The construction fails, and the materials are wasted.\r\n");

    // Consume materials even on failure for realism
    for (i = 0; i < num_mats; i++)
    {
      if (material_types[i] > 0)
        GET_CRAFT_MAT(ch, material_types[i]) -= material_amounts[i];
    }

    for (i = 0; i < num_motes; i++)
    {
      if (mote_types[i] > 0)
        GET_CRAFT_MOTES(ch, mote_types[i]) -= mote_amounts[i];
    }
  }

  reset_current_golem_craft(ch);
  return;

missing_resources:
  send_to_char(ch,
               "The selected materials or motes are no longer available. Nothing is spent.\r\n");
  reset_current_golem_craft(ch);
}

static bool has_bone_golem_resources(struct char_data *ch)
{
  int i, materials[3] = {0}, amounts[3] = {0};
  int motes[NUM_CRAFT_MOTES] = {0}, mote_amounts[NUM_CRAFT_MOTES] = {0};
  int count;

  get_golem_material_requirements(GOLEM_TYPE_BONE, GOLEM_SIZE_MEDIUM, materials, amounts);
  if (GET_CRAFT_MAT(ch, materials[0]) < amounts[0])
    return false;
  count = get_golem_mote_requirements(GOLEM_TYPE_BONE, GOLEM_SIZE_MEDIUM, motes, mote_amounts);
  for (i = 0; i < count; i++)
    if (GET_CRAFT_MOTES(ch, motes[i]) < mote_amounts[i])
      return false;
  return true;
}

static void spend_bone_golem_resources(struct char_data *ch)
{
  int i, materials[3] = {0}, amounts[3] = {0};
  int motes[NUM_CRAFT_MOTES] = {0}, mote_amounts[NUM_CRAFT_MOTES] = {0};
  int count;

  get_golem_material_requirements(GOLEM_TYPE_BONE, GOLEM_SIZE_MEDIUM, materials, amounts);
  GET_CRAFT_MAT(ch, materials[0]) -= amounts[0];
  count = get_golem_mote_requirements(GOLEM_TYPE_BONE, GOLEM_SIZE_MEDIUM, motes, mote_amounts);
  for (i = 0; i < count; i++)
    GET_CRAFT_MOTES(ch, motes[i]) -= mote_amounts[i];
  USE_STANDARD_ACTION(ch);
  USE_MOVE_ACTION(ch);
}

static void animate_bone_golem(struct char_data *ch, const char *argument)
{
  struct obj_data *corpse, *item, *next;
  struct char_data *golem;
  struct domain_entity_handle corpse_handle, owner;
  mob_rnum prototype;
  int roll, skill, dc;
  char name[MAX_INPUT_LENGTH];

  if (ch == NULL || IS_NPC(ch) || !VALID_ROOM_RNUM(IN_ROOM(ch)))
    return;
  if (!HAS_REAL_FEAT(ch, FEAT_CONSTRUCT_WOOD_GOLEM) &&
      !HAS_REAL_FEAT(ch, FEAT_SUMMON_GREATER_UNDEAD))
  {
    send_to_char(
        ch, "You need Construct Wood Golem or Summon Greater Undead to bind a bone golem.\r\n");
    return;
  }
  if (!can_act(ch) || FIGHTING(ch) || AFF_FLAGGED(ch, AFF_CHARM) || IS_CASTING(ch) ||
      ch->primary_activity != NULL || IS_HOLY(IN_ROOM(ch)) ||
      ROOM_FLAGGED(IN_ROOM(ch), ROOM_NOMAGIC) || ROOM_AFFECTED(IN_ROOM(ch), RAFF_ANTI_MAGIC))
  {
    send_to_char(ch, "You cannot perform the bone-binding ritual here or while occupied.\r\n");
    return;
  }
  if (!is_action_available(ch, atSTANDARD, true) || !is_action_available(ch, atMOVE, true))
    return;
  one_argument(argument, name, sizeof(name));
  corpse = get_obj_in_list_vis(ch, name, NULL, world[IN_ROOM(ch)].contents);
  if (!*name || !corpse_can_be_animated(corpse))
  {
    send_to_char(ch, "Select an eligible corpse here: craft create golem animate <corpse>.\r\n");
    return;
  }
  prototype = real_mobile(PET_GOLEM_BONE);
  if (mob_proto == NULL || prototype == NOBODY ||
      GET_REAL_RACE(&mob_proto[prototype]) != RACE_TYPE_CONSTRUCT ||
      !can_add_follower_by_flag(ch, MOB_GOLEM))
  {
    send_to_char(
        ch, "The construct is unavailable or your golem allowance is full. Nothing is spent.\r\n");
    return;
  }
  if (!has_bone_golem_resources(ch))
  {
    send_to_char(ch, "The ritual requires 40 bone and 6 of each mote type.\r\n");
    return;
  }
  dc = get_golem_base_dc(GOLEM_TYPE_BONE, GOLEM_SIZE_MEDIUM);
  roll = d20(ch);
  skill = get_craft_roll_value(ch, ABILITY_ARCANA);
  if (roll + skill < dc)
  {
    spend_bone_golem_resources(ch);
    send_to_char(ch,
                 "Your Arcana check (%d + %d vs %d) fails. The reagents are spent; "
                 "the corpse remains.\r\n",
                 roll, skill, dc);
    return;
  }
  golem = read_mobile(PET_GOLEM_BONE, VIRTUAL);
  if (golem == NULL)
    return;
  corpse_handle = domain_event_object_handle(corpse);
  owner = domain_event_character_handle(ch);
  SET_BIT_AR(MOB_FLAGS(golem), MOB_GOLEM);
  if (!place_pet_follower(ch, golem))
    return;
  ch = domain_event_world_resolve_character(owner);
  corpse = domain_event_world_resolve_object(corpse_handle);
  if (ch == NULL || !corpse_can_be_animated(corpse) || IN_ROOM(corpse) != IN_ROOM(ch) ||
      !has_bone_golem_resources(ch))
  {
    extract_char(golem);
    return;
  }
  spend_bone_golem_resources(ch);
  for (item = corpse->contains; item != NULL; item = next)
  {
    next = item->next_content;
    obj_from_obj(item);
    obj_to_char(item, golem);
  }
  extract_obj(corpse);
  send_to_char(ch, "You bind the corpse's bones into a loyal bone golem.\r\n");
  finish_pet_summon(ch, golem, true, true);
}

void newcraft_golem(struct char_data *ch, const char *argument)
{
  char arg1[200], arg2[MAX_INPUT_LENGTH];

  half_chop_c(argument, arg1, sizeof(arg1), arg2, sizeof(arg2));

  if (!*arg1)
  {
    send_to_char(ch, "Golem crafting commands:\r\n");
    send_to_char(ch, "  craft golem type (wood|stone|iron) - Set golem type\r\n");
    send_to_char(ch, "  craft golem size (small|medium|large|huge) - Set golem size\r\n");
    send_to_char(ch, "  craft golem show - Display current golem project\r\n");
    send_to_char(ch, "  craft golem reset - Reset golem project\r\n");
    send_to_char(ch, "  craft golem start - Begin construction\r\n");
    send_to_char(ch, "  craft create golem animate <corpse> - Bind a bone golem\r\n");
    return;
  }

  if (is_abbrev(arg1, "animate"))
  {
    animate_bone_golem(ch, arg2);
  }
  else if (is_abbrev(arg1, "type"))
  {
    set_golem_type(ch, arg2);
  }
  else if (is_abbrev(arg1, "size"))
  {
    set_golem_size(ch, arg2);
  }
  else if (is_abbrev(arg1, "show") || is_abbrev(arg1, "display"))
  {
    show_current_golem_craft(ch);
  }
  else if (is_abbrev(arg1, "reset"))
  {
    reset_current_golem_craft(ch);
  }
  else if (is_abbrev(arg1, "start") || is_abbrev(arg1, "begin"))
  {
    (void)begin_golem_craft(ch);
  }
  else
  {
    send_to_char(ch, "Unknown golem subcommand. Use 'craft golem' for help.\r\n");
  }
}

// Todo:
// greygem shards - extract motes, get feats out, store feat motes separately
// restring, reforge, other old craft commands
// ability to trade materials and motes with other players and shops
// ability to augment existing items.
// crafting feat system
// show craft object level and dc in 'show'
// supply order system
// add effects for new materials, not craft materials, but object materials (ie dragonmetal)

/**
 * Calculate repair cost in materials for a golem
 * Returns amount of primary material needed per 10% of missing HP
 */
int get_golem_repair_material_cost(int golem_type, int golem_size)
{
  int material_types[3] = {0}, material_amounts[3] = {0};
  int num_mats =
      get_golem_material_requirements(golem_type, golem_size, material_types, material_amounts);

  if (num_mats > 0 && material_amounts[0] > 0)
  {
    /* Return 10% of the primary material requirement per 10% repair */
    return material_amounts[0] / 10;
  }
  return 0;
}

/**
 * Calculate repair DC for a golem
 */
int get_golem_repair_dc(int golem_type, int golem_size)
{
  /* Same as construction DC */
  return get_golem_base_dc(golem_type, golem_size);
}

/**
 * Get the primary material type needed for golem repair
 * For wood golems, returns ASH_WOOD as a placeholder (any wood type will be accepted)
 */
int get_golem_repair_material_type(int golem_type)
{
  switch (golem_type)
  {
  case GOLEM_TYPE_WOOD:
    return CRAFT_MAT_ASH_WOOD; /* Placeholder - any wood type accepted */
  case GOLEM_TYPE_STONE:
    return CRAFT_MAT_STONE;
  case GOLEM_TYPE_IRON:
    return CRAFT_MAT_IRON;
  case GOLEM_TYPE_BONE:
    return CRAFT_MAT_BONE;
  default:
    return -1;
  }
}

/**
 * Check if a player can repair a golem
 * Returns true if player has enough materials and meets requirements
 */
bool can_repair_golem(struct char_data *ch, struct char_data *golem, int *material_needed,
                      int *material_type)
{
  int golem_vnum, golem_type, golem_size;
  int missing_hp, repair_percent;

  if (!ch || !golem || !material_needed || !material_type || !IS_PET(golem) ||
      !MOB_FLAGGED(golem, MOB_GOLEM) || MOB_FLAGGED(golem, MOB_NOTDEADYET) ||
      GET_MAX_HIT(golem) <= 0)
    return false;

  /* Must be out of combat */
  if (FIGHTING(ch) || FIGHTING(golem))
  {
    send_to_char(ch, "You cannot repair a golem while in combat!\r\n");
    return false;
  }

  /* Golem must be alive and in same room */
  if (GET_POS(golem) <= POS_DEAD || IN_ROOM(golem) != IN_ROOM(ch))
  {
    send_to_char(ch, "Your golem is not in a repairable state.\r\n");
    return false;
  }

  /* Must be master */
  if (golem->master != ch)
  {
    send_to_char(ch, "That golem doesn't belong to you!\r\n");
    return false;
  }

  golem_vnum = GET_MOB_VNUM(golem);
  golem_type = get_golem_type_from_vnum(golem_vnum);
  golem_size = get_golem_size_from_vnum(golem_vnum);

  if (golem_type < 0 || golem_size < 0)
  {
    send_to_char(ch, "That golem is invalid!\r\n");
    return false;
  }

  /* Check if golem needs repair */
  missing_hp = GET_MAX_HIT(golem) - GET_HIT(golem);
  if (missing_hp <= 0)
  {
    send_to_char(ch, "Your golem is at full health.\r\n");
    return false;
  }

  /* Calculate repair percentage and material cost */
  /* Charge each started ten-percent increment, including minor damage. */
  repair_percent = (int)((missing_hp * 100LL + GET_MAX_HIT(golem) - 1) / GET_MAX_HIT(golem));
  *material_needed =
      ((repair_percent + 9) / 10) * get_golem_repair_material_cost(golem_type, golem_size);
  *material_type = get_golem_repair_material_type(golem_type);

  /* Check if player has enough materials */
  if (golem_type == GOLEM_TYPE_WOOD)
  {
    /* For wood golems, must have a single wood type with enough units */
    int mat;
    int found_wood_type = -1;

    for (mat = 1; mat < NUM_CRAFT_MATS; mat++)
    {
      if (craft_group_by_material(mat) == CRAFT_GROUP_WOOD)
      {
        if (GET_CRAFT_MAT(ch, mat) >= *material_needed)
        {
          found_wood_type = mat;
          *material_type = mat; // Store the selected wood type
          break;                // Lowest grade wood type will be used first
        }
      }
    }

    if (found_wood_type == -1)
    {
      send_to_char(ch,
                   "You don't have a single wood type with enough materials to repair your golem. "
                   "Need: %d units of one wood type.\r\n",
                   *material_needed);
      return false;
    }
  }
  else
  {
    /* For non-wood golems, check specific material type */
    if (GET_CRAFT_MAT(ch, *material_type) < *material_needed)
    {
      send_to_char(
          ch, "You don't have enough materials to repair your golem. Need: %d %s, Have: %d\r\n",
          *material_needed, crafting_materials[*material_type], GET_CRAFT_MAT(ch, *material_type));
      return false;
    }
  }

  return true;
}

int material_type_to_crafting_skill(int material)
{
  switch (material)
  {
  case MATERIAL_COTTON:
  case MATERIAL_PAPER:
  case MATERIAL_SATIN:
  case MATERIAL_SILK:
  case MATERIAL_BURLAP:
  case MATERIAL_VELVET:
  case MATERIAL_WOOL:
  case MATERIAL_HEMP:
  case MATERIAL_LINEN:
  case MATERIAL_ZINC:
  case MATERIAL_FLAX:
    return ABILITY_CRAFT_TAILORING;

  case MATERIAL_LEATHER:
  case MATERIAL_DRAGONHIDE:
    return ABILITY_CRAFT_LEATHERWORKING;

  case MATERIAL_GLASS:
  case MATERIAL_CRYSTAL:
  case MATERIAL_CERAMIC:
  case MATERIAL_OBSIDIAN:
  case MATERIAL_ONYX:
  case MATERIAL_IVORY:
  case MATERIAL_RUBY:
  case MATERIAL_SAPPHIRE:
  case MATERIAL_EMERALD:
  case MATERIAL_GEMSTONE:
  case MATERIAL_GRANITE:
  case MATERIAL_STONE:
  case MATERIAL_DIAMOND:
  case MATERIAL_SEA_IVORY:
    return ABILITY_CRAFT_JEWELCRAFTING;

  case MATERIAL_GOLD:
  case MATERIAL_COPPER:
  case MATERIAL_PLATINUM:
  case MATERIAL_BRASS:
  case MATERIAL_PEWTER:
  case MATERIAL_SILVER:
    return ABILITY_CRAFT_METALWORKING;

  case MATERIAL_ORGANIC:
  case MATERIAL_BONE:
  case MATERIAL_ETHER:
  case MATERIAL_ENERGY:
  case MATERIAL_EARTH:
    return ABILITY_CRAFT_ALCHEMY;

  case MATERIAL_STEEL:
  case MATERIAL_ADAMANTINE:
  case MATERIAL_MITHRIL:
  case MATERIAL_IRON:
  case MATERIAL_BRONZE:
  case MATERIAL_ALCHEMAL_SILVER:
  case MATERIAL_COLD_IRON:
  case MATERIAL_DRAGONSCALE:
  case MATERIAL_DRAGONBONE:
  case MATERIAL_TIN:
  case MATERIAL_COAL:
  case MATERIAL_DRAGONMETAL:
    return ABILITY_CRAFT_ARMORSMITHING;

  case MATERIAL_WOOD:
  case MATERIAL_DARKWOOD:
  case MATERIAL_ASH:
  case MATERIAL_MAPLE:
  case MATERIAL_MAHAGONY:
  case MATERIAL_VALENWOOD:
  case MATERIAL_IRONWOOD:
    return ABILITY_CRAFT_WOODWORKING;
  default:
    break;
  }
  return 0;
}

/* Helper: case-insensitive substring replace (replace all occurrences).
 * Returns newly allocated string; caller should free original before assigning. */
char *replace_substring_ci(const char *src, const char *find, const char *repl)
{
  size_t src_len, find_len, repl_len;
  size_t count = 0, out_len, o = 0, i;

  if (!src)
    return NULL;
  if (!find || !*find)
    return strdup(src);

  src_len = strlen(src);
  find_len = strlen(find);
  repl_len = (repl) ? strlen(repl) : 0;
  if (find_len == 0)
    return strdup(src);

  /* Count matches to size the output */
  for (i = 0; i + find_len <= src_len;)
  {
    if (strncasecmp(src + i, find, find_len) == 0)
    {
      count++;
      i += find_len;
    }
    else
    {
      i++;
    }
  }
  if (count == 0)
    return strdup(src);

  out_len = src_len + count * (repl_len - find_len);
  {
    char *out = (char *)malloc(out_len + 1);
    if (!out)
      return strdup(src);

    /* Build output */
    for (i = 0; i < src_len;)
    {
      if (i + find_len <= src_len && strncasecmp(src + i, find, find_len) == 0)
      {
        if (repl_len)
        {
          memcpy(out + o, repl, repl_len);
          o += repl_len;
        }
        i += find_len;
      }
      else
      {
        out[o++] = src[i++];
      }
    }
    out[o] = '\0';
    return out;
  }
}

/* Manual wrapper without profiling to avoid crash */
static void impl_do_reforge_new_(struct char_data *ch, char *argument, int cmd, int subcmd);
void do_reforge_new(struct char_data *ch, const char *argument, int cmd, int subcmd)
{
  if (!argument)
  {
    impl_do_reforge_new_(ch, NULL, cmd, subcmd);
  }
  else
  {
    char arg_buf[MAX_INPUT_LENGTH];
    strlcpy(arg_buf, argument, sizeof(arg_buf));
    impl_do_reforge_new_(ch, arg_buf, cmd, subcmd);
  }
}
/* The reforge command: the same validation, execution, and timer as the crafting kit's
 * reforge, on an item selected from the inventory by name and its reforgeable flag. */
struct reforge_context
{
  int index;
  int cost;
  char target[MAX_INPUT_LENGTH];
};

static bool reforge_activity_recheck(struct char_data *ch, void *target, void *context)
{
  struct reforge_context *reforge = context;
  struct obj_data *obj = target;
  int index, cost;

  return ch && obj && reforge && obj->carried_by == ch && !FIGHTING(ch) &&
         GET_POS(ch) >= POS_STANDING &&
         reforge_plan(ch, obj, reforge->target, &index, &cost, false);
}

static void reforge_activity_complete(struct char_data *ch, void *target, void *context)
{
  struct reforge_context *reforge = context;
  struct obj_data *obj = target;
  int index, cost;

  if (!ch || !obj || obj->carried_by != ch ||
      !reforge_plan(ch, obj, reforge->target, &index, &cost, true))
    return;
  if (GET_GOLD(ch) < cost)
  {
    send_to_char(ch, "You need %d coins on hand for supplies to finish reforging.\r\n", cost);
    return;
  }
  reforge_apply(ch, obj, index);
  if (cost > 0)
  {
    send_to_char(ch, "It cost you %d coins to reforge this item.\r\n", cost);
    award_gold(ch, -cost);
  }
  act("You finish reforging $p.", false, ch, obj, 0, TO_CHAR);
  act("$n finishes reforging $p.", false, ch, obj, 0, TO_ROOM);
  autoquest_trigger_check(ch, NULL, NULL, 0, AQ_CRAFT_RESIZE);
  gain_craft_exp(ch, craft_operation_exp(GET_OBJ_LEVEL(obj)), reforge_skill(obj), TRUE);
  save_char(ch, 0);
  Crash_crashsave(ch);
}

static void impl_do_reforge_new_(struct char_data *ch, char *argument, int cmd, int subcmd)
{
  struct obj_data *obj = NULL, *i = NULL;
  struct primary_activity_definition definition = {0};
  struct primary_activity_snapshot snapshot;
  struct reforge_context *reforge;
  char item_arg[MAX_INPUT_LENGTH];
  char target_arg[MAX_INPUT_LENGTH];
  int index, cost, seconds;

  (void)cmd;
  (void)subcmd;
  half_chop(argument, item_arg, target_arg);
  if (!*item_arg || !*target_arg)
  {
    send_to_char(ch, "Usage: reforge <item name> <reforge into>\r\n");
    return;
  }
  for (i = ch->carrying; i; i = i->next_content)
  {
    if (isname(item_arg, i->name) && OBJ_FLAGGED(i, ITEM_REFORGEABLE))
    {
      obj = i;
      break;
    }
  }
  if (!obj)
  {
    send_to_char(ch, "You don't have an item by that description that can be reforged.\r\n"
                     "An object must be flagged as reforgeable to use this command on it.\r\n");
    return;
  }
  if (primary_activity_snapshot(ch, &snapshot))
  {
    send_to_char(ch, "You are already busy with another task.\r\n");
    return;
  }
  if (!reforge_plan(ch, obj, target_arg, &index, &cost, true))
    return;
  if (GET_GOLD(ch) < cost)
  {
    send_to_char(ch, "You need %d coins on hand for supplies to reforge this item.\r\n", cost);
    return;
  }
  seconds = cost == 0 ? 6 : craft_legacy_kit_seconds(ch, reforge_skill(obj), 10);
  CREATE(reforge, struct reforge_context, 1);
  reforge->index = index;
  reforge->cost = cost;
  snprintf(reforge->target, sizeof(reforge->target), "%s", target_arg);
  definition.type = PRIMARY_ACTIVITY_CRAFT;
  definition.display_name = "reforging";
  definition.capabilities = PRIMARY_ACTIVITY_CAP_HANDS | PRIMARY_ACTIVITY_CAP_ATTENTION;
  definition.traits = PRIMARY_ACTIVITY_TRAIT_STATIONARY | PRIMARY_ACTIVITY_TRAIT_HANDS_OCCUPIED;
  definition.progress_model = PRIMARY_ACTIVITY_PROGRESS_PROGRESSIVE;
  definition.progress_owner = PRIMARY_ACTIVITY_PROGRESS_CHARACTER;
  definition.total_steps = (uint32_t)seconds;
  definition.step_interval = PASSES_PER_SEC;
  definition.wall_clock = true;
  definition.movement_response = PRIMARY_ACTIVITY_RESPONSE_CANCEL;
  definition.damage_response = PRIMARY_ACTIVITY_RESPONSE_CANCEL;
  definition.combat_response = PRIMARY_ACTIVITY_RESPONSE_CANCEL;
  definition.target_loss_response = PRIMARY_ACTIVITY_RESPONSE_CANCEL;
  definition.command_response = PRIMARY_ACTIVITY_RESPONSE_REJECT;
  definition.recheck = reforge_activity_recheck;
  definition.complete = reforge_activity_complete;
  definition.cleanup_context = free;
  definition.context = reforge;
  if (!primary_activity_start(ch, domain_event_object_handle(obj), &definition))
  {
    free(reforge);
    send_to_char(ch, "Your reforging could not be scheduled. Please try again.\r\n");
    return;
  }
  send_to_char(
      ch, "You begin to reforge %s into %s %s. This will take %d seconds.\r\n",
      obj->short_description,
      GET_OBJ_TYPE(obj) == ITEM_WEAPON ? AN(weapon_list[index].name) : AN(armor_list[index].name),
      GET_OBJ_TYPE(obj) == ITEM_WEAPON ? weapon_list[index].name : armor_list[index].name, seconds);
  act("$n begins reforging $p.", FALSE, ch, obj, 0, TO_ROOM);
}
