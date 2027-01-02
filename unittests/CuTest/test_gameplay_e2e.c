#include <math.h>
#include "CuTest.h"
#include "test_spec_fixtures.h"

#include "conf.h"
#include "../../src/core/sysdep.h"
#include "../../src/core/structs.h"
#include "../../src/core/utils.h"
#include "../../src/act/act.h"
#include "../../src/events/actionqueues.h"
#include "../../src/events/actions.h"
#include "../../src/events/ready_action.h"
#include "../../src/combat/tactical_effects.h"
#include "../../src/combat/combat_encounters.h"
#include "../../src/events/activity_manager.h"
#include "../../src/events/active_world.h"
#include "../../src/events/character_periodic.h"
#include "../../src/events/affected_owners.h"
#include "../../src/magic/buff_sequence.h"
#include "../../src/magic/spell_prep.h"
#include "../../src/events/domain_event_runtime.h"
#include "../../src/events/domain_object_transfer.h"
#include "../../src/events/domain_event_types.h"
#include "../../src/events/domain_event_world.h"
#include "../../src/events/event_runtime.h"
#include "../../src/events/point_update_periodic.h"
#include "../../src/character/bardic_performance.h"
#include "../../src/craft/craft.h"
#include "../../src/craft/crafting_new.h"
#include "../../src/core/db.h"
#include "../../src/core/comm.h"
#include "../../src/dgscript/dg_scripts.h"
#include "../../src/combat/fight.h"
#include "../../src/combat/combat_damage.h"
#include "../../src/combat/combat_reactions.h"
#include "../../src/combat/projectiles.h"
#include "../../src/combat/assign_wpn_armor.h"
#include "../../src/olc/genwld.h"
#include "../../src/olc/oasis.h"
#include "../../src/olc/prefedit.h"
#include "../../src/olc/genobj.h"
#include "../../src/olc/genolc.h"
#include "../../src/comms/boards.h"
#include "../../src/dgscript/dg_olc.h"
#include "../../src/vessels/transport.h"
#include "../../src/vessels/transport_jobs.h"
#include "../../src/quest/staff_events.h"
#include "../../src/quest/staff_event_agenda.h"
#include "../../src/vessels/routing.h"
#include "../../src/vessels/vessels.h"
#include "../../src/core/handler.h"
#include "../../src/obj/vendor.h"
#include "../../src/obj/shop.h"
#include "../../src/obj/treasure.h"
#include "../../src/clan/clan.h"
#include "../../src/core/interpreter.h"
#include "../../src/mob/mob_act.h"
#include "../../src/mob/mob_utils.h"
#include "../../src/mob/mob_known_spells.h"
#include "../../src/mob/phenomenon_response.h"
#include "../../src/quest/missions.h"
#include "../../src/quest/quest.h"
#include "../../src/movement/movement.h"
#include "../../src/movement/asciimap.h"
#include "../../src/movement/door_state.h"
#include "../../src/wilderness/kdtree.h"
#include "../../src/wilderness/spatial_audio.h"
#include "../../src/wilderness/spatial_core.h"
#include "../../src/wilderness/wilderness.h"
#include "../../src/character/perks.h"
#include "../../src/net/protocol.h"
#include "../../src/net/reactor.h"
#include "../../src/magic/spells.h"
#include "../../src/magic/domains_schools.h"
#include "../../src/character/class.h"
#include "../../src/character/premadebuilds.h"
#include "../../src/character/feats.h"
#include "../../src/character/evolutions.h"
#include "../../src/character/backgrounds.h"
#include "../../src/combat/spec_abilities.h"
#include "../../src/spec/spec_binding.h"
#include "../../src/spec/spec_dispatch.h"
#include "../../src/spec/spec_objects.h"
#include "../../src/spec/spec_mobile_archetypes.h"
#include "../../src/spec/spec_mobiles.h"
#include "../../src/events/mud_event.h"
#include "../../src/core/mudlim.h"
#include "../../src/database/mysql.h"
#include "../../src/dgscript/dg_event.h"
#include "../../src/config/dotenv.h"

#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../../src/craft/crafting_recipes.h"
#include "../../src/wilderness/harvest.h"
#include "../../src/wilderness/resource_system.h"
#include "../../src/wilderness/resource_depletion.h"
#include "../../src/wilderness/wilderness.h"
#include "../../src/wilderness/perlin.h"
#include "../../src/config/harvest_vnums.h"
#include "test_vessel_stores.h"

/* Real player saves also write the index: keep every persistence fixture isolated. */
static void enter_player_fixture(CuTest *tc, char *temporary_directory)
{
  CuAssertPtrNotNull(tc, mkdtemp(temporary_directory));
  CuAssertIntEquals(tc, 0, chdir(temporary_directory));
  CuAssertIntEquals(tc, 0, mkdir("plrfiles", 0700));
  CuAssertIntEquals(tc, 0, mkdir("plrfiles/U-Z", 0700));
}

/** Remove the synthetic player index and return to the original working directory. */
static int leave_player_fixture(const char *directory, const char *temporary_directory)
{
  int result;

  unlink("plrfiles/index");
  rmdir("plrfiles/U-Z");
  rmdir("plrfiles");
  result = chdir(directory);
  if (result == 0)
    rmdir(temporary_directory);
  return result;
}

/** Load charge timing formats from isolated player files and check recovered cadence. */
static void verify_gameplay_charge_load(CuTest *tc, unsigned int format, int elapsed, int charisma,
                                        int interval, const char *expected)
{
  char temporary_directory[] = "/tmp/luminari-player-fixture-XXXXXX";
  struct player_index_element index[1] = {0};
  struct player_index_element *saved_table = player_table;
  int saved_top = top_of_p_table;
  struct char_data *loaded = new_char();
  struct mud_event_data *event;
  char directory[PATH_MAX];
  char filename[MAX_FILEPATH];
  char name[32];
  FILE *file;
  int result;
  bool restored = false;
  unsigned long saved_pulse = pulse;

  snprintf(name, sizeof(name), "Zzev%ld", (long)getpid());
  index[0].name = name;
  index[0].id = 4245;
  player_table = index;
  top_of_p_table = 0;
  CuAssertPtrNotNull(tc, getcwd(directory, sizeof(directory)));
  enter_player_fixture(tc, temporary_directory);
  CuAssertTrue(tc, get_filename(filename, sizeof(filename), PLR_FILE, name));
  file = fopen(filename, "w");
  CuAssertPtrNotNull(tc, file);
  fprintf(file, "Name: %s\nId  : 4245\nLevl: 7\nEvn2: %u\n%d 2 4245 1 %lld 3", name, format,
          eCHANNELENERGY, (long long)time(NULL) - elapsed);
  if (format == MUD_EVENT_DURABLE_FORMAT_VERSION)
    fprintf(file, " %d", interval);
  fprintf(file, "\n-1\nCha : %d\n", charisma);
  fclose(file);
  event_free_all();
  CuAssertIntEquals(tc, 1, event_test_select_backend(EVENT_BACKEND_GAME_SCHEDULER));
  event_init();
  result = load_char(name, loaded);
  event = char_has_mud_event(loaded, eCHANNELENERGY);
  if (event != NULL)
    restored = event->sVariables != NULL && !strcmp(event->sVariables, expected);
  unlink(filename);
  CuAssertIntEquals(tc, 0, leave_player_fixture(directory, temporary_directory));
  free_char(loaded);
  event_free_all();
  pulse = saved_pulse;
  player_table = saved_table;
  top_of_p_table = saved_top;
  CuAssertIntEquals(tc, 0, result);
  CuAssertTrue(tc, restored);
}

void Test_gameplay_load_recovers_charges_after_effective_stats(CuTest *tc)
{
  verify_gameplay_charge_load(tc, 1U, 2, 18, 0, "uses:2");
}

void Test_gameplay_load_recovers_charges_at_saved_equipped_cadence(CuTest *tc)
{
  verify_gameplay_charge_load(tc, MUD_EVENT_DURABLE_FORMAT_VERSION, SECS_PER_MUD_DAY / 8 + 2, 10,
                              (SECS_PER_MUD_DAY / 8) * PASSES_PER_SEC, "uses:1");
}

/** Preserve charge cadence across real saves without writing the development player index. */
void Test_gameplay_save_captures_charge_cadence_before_unequipping(CuTest *tc)
{
  char temporary_directory[] = "/tmp/luminari-player-fixture-XXXXXX";
  struct player_index_element index[1] = {0};
  struct player_index_element *saved_table = player_table;
  int saved_top = top_of_p_table;
  struct char_data *ch = new_char();
  struct obj_data *item;
  char directory[PATH_MAX];
  char filename[MAX_FILEPATH];
  char name[32];
  char line[MAX_INPUT_LENGTH];
  FILE *file;
  long long owner, remaining, epoch, cadence;
  long long saved_cadence = -1;
  unsigned int schema;
  int type, uses;
  int equipped_charisma;
  bool saved;
  unsigned long saved_pulse = pulse;

  snprintf(name, sizeof(name), "Zzcd%ld", (long)getpid());
  index[0].name = name;
  index[0].id = 4246;
  index[0].level = 7;
  player_table = index;
  top_of_p_table = 0;
  ch->player.name = strdup(name);
  GET_PFILEPOS(ch) = 0;
  GET_IDNUM(ch) = 4246;
  GET_LEVEL(ch) = 7;
  GET_REAL_CHA(ch) = 10;
  affect_total(ch);
  event_free_all();
  CuAssertIntEquals(tc, 1, event_test_select_backend(EVENT_BACKEND_GAME_SCHEDULER));
  event_init();
  item = create_obj();
  item->affected[0].location = APPLY_CHA;
  item->affected[0].modifier = 10;
  equip_char(ch, item, WEAR_NECK_1);
  equipped_charisma = GET_CHA(ch);
  attach_mud_event(new_mud_event(eCHANNELENERGY, ch, "uses:3"), PASSES_PER_SEC);

  CuAssertPtrNotNull(tc, getcwd(directory, sizeof(directory)));
  enter_player_fixture(tc, temporary_directory);
  CuAssertTrue(tc, get_filename(filename, sizeof(filename), PLR_FILE, name));
  saved = save_char_checked(ch, 0);
  file = fopen(filename, "r");
  if (file != NULL)
  {
    while (fgets(line, sizeof(line), file) != NULL)
      if (strict_sscanf(line, "%d %u %lld %lld %lld %d %lld", &type, &schema, &owner, &remaining,
                        &epoch, &uses, &cadence) == 7 &&
          type == eCHANNELENERGY && owner == 4246)
        saved_cadence = cadence;
    fclose(file);
  }
  unlink(filename);
  CuAssertIntEquals(tc, 0, leave_player_fixture(directory, temporary_directory));
  unequip_char(ch, WEAR_NECK_1);
  extract_obj(item);
  free_char(ch);
  event_free_all();
  pulse = saved_pulse;
  player_table = saved_table;
  top_of_p_table = saved_top;
  CuAssertTrue(tc, saved);
  CuAssertIntEquals(tc, 20, equipped_charisma);
  CuAssertTrue(tc, saved_cadence == (long long)(SECS_PER_MUD_DAY / 8) * PASSES_PER_SEC);
}

/* Copyover uses this same mode-zero pfile save and native load path. */
void Test_gameplay_pet_cooldowns_survive_character_save_and_load(CuTest *tc)
{
  const event_id types[] = {eMUMMYDUST,  eDRAGONKNIGHT, eC_ANIMAL,     eC_DRAGONMOUNT,
                            eC_FAMILIAR, eC_MOUNT,      eSUMMONSHADOW, eC_EIDOLON};
  struct player_index_element index[1] = {0};
  struct player_index_element *saved_table = player_table;
  int saved_top = top_of_p_table;
  struct char_data *ch = new_char();
  struct char_data *loaded = new_char();
  struct mud_event_data *event;
  const struct mud_event_persistence_policy *policy;
  char temporary_directory[] = "/tmp/luminari-player-fixture-XXXXXX";
  char directory[PATH_MAX], filename[MAX_FILEPATH], name[32];
  unsigned long saved_pulse = pulse;
  size_t i;
  long remaining;
  bool saved, retained = true;
  int result;

  snprintf(name, sizeof(name), "Zzpetcd%ld", (long)getpid());
  index[0].name = name;
  index[0].id = 4247;
  index[0].level = 7;
  player_table = index;
  top_of_p_table = 0;
  ch->player.name = strdup(name);
  GET_PFILEPOS(ch) = 0;
  GET_IDNUM(ch) = 4247;
  GET_LEVEL(ch) = 7;
  event_free_all();
  CuAssertIntEquals(tc, 1, event_test_select_backend(EVENT_BACKEND_GAME_SCHEDULER));
  event_init();
  for (i = 0; i < sizeof(types) / sizeof(types[0]); i++)
  {
    policy = mud_event_persistence_policy(types[i]);
    attach_mud_event(
        new_mud_event(types[i], ch,
                      policy->payload_policy == MUD_EVENT_PAYLOAD_USES ? "uses:1" : NULL),
        (long)300 * PASSES_PER_SEC);
  }
  CuAssertPtrNotNull(tc, getcwd(directory, sizeof(directory)));
  enter_player_fixture(tc, temporary_directory);
  CuAssertTrue(tc, get_filename(filename, sizeof(filename), PLR_FILE, name));
  saved = save_char_checked(ch, 0);
  free_char(ch);
  event_free_all();
  event_init();
  result = load_char(name, loaded);
  for (i = 0; i < sizeof(types) / sizeof(types[0]); i++)
  {
    event = char_has_mud_event(loaded, types[i]);
    if (event == NULL)
    {
      retained = false;
      continue;
    }
    remaining = mud_event_remaining(event);
    retained = retained && remaining > 0 && remaining <= (long)300 * PASSES_PER_SEC;
    policy = mud_event_persistence_policy(types[i]);
    if (policy->payload_policy == MUD_EVENT_PAYLOAD_USES)
      retained = retained && event->sVariables != NULL && !strcmp(event->sVariables, "uses:1");
  }
  unlink(filename);
  CuAssertIntEquals(tc, 0, leave_player_fixture(directory, temporary_directory));
  free_char(loaded);
  event_free_all();
  pulse = saved_pulse;
  player_table = saved_table;
  top_of_p_table = saved_top;
  CuAssertTrue(tc, saved);
  CuAssertIntEquals(tc, 0, result);
  CuAssertTrue(tc, retained);
}

struct gameplay_fixture
{
  struct room_data rooms[2];
  struct room_direction_data exits[2];
  struct zone_data zones[1];
  struct index_data mobile_index[1];
  struct char_data actor;
  struct char_data victim;

  struct room_data *saved_world;
  struct zone_data *saved_zone_table;
  struct index_data *saved_mob_index;
  room_rnum saved_top_of_world;
  zone_rnum saved_top_of_zone_table;
  mob_rnum saved_top_of_mobt;
};

struct set_class_field_case
{
  const char *field;
  int class_num;
};

static const struct set_class_field_case set_class_field_cases[] = {
    {"wizard", CLASS_WIZARD},
    {"cleric", CLASS_CLERIC},
    {"rogue", CLASS_ROGUE},
    {"warrior", CLASS_WARRIOR},
    {"monk", CLASS_MONK},
    {"druid", CLASS_DRUID},
    {"berserker", CLASS_BERSERKER},
    {"sorcerer", CLASS_SORCERER},
    {"paladin", CLASS_PALADIN},
    {"ranger", CLASS_RANGER},
    {"bard", CLASS_BARD},
    {"weaponmaster", CLASS_WEAPON_MASTER},
    {"arcanearcher", CLASS_ARCANE_ARCHER},
    {"stalwartdefender", CLASS_STALWART_DEFENDER},
    {"shifter", CLASS_SHIFTER},
    {"duelist", CLASS_DUELIST},
    {"mystictheurge", CLASS_MYSTIC_THEURGE},
    {"alchemist", CLASS_ALCHEMIST},
    {"arcaneshadow", CLASS_ARCANE_SHADOW},
    {"sacredfist", CLASS_SACRED_FIST},
    {"eldritchknight", CLASS_ELDRITCH_KNIGHT},
    {"psionicist", CLASS_PSIONICIST},
    {"spellsword", CLASS_SPELLSWORD},
    {"shadowdancer", CLASS_SHADOW_DANCER},
    {"blackguard", CLASS_BLACKGUARD},
    {"assassin", CLASS_ASSASSIN},
    {"inquisitor", CLASS_INQUISITOR},
    {"summoner", CLASS_SUMMONER},
    {"warlock", CLASS_WARLOCK},
    {"necromancer", CLASS_NECROMANCER},
    {"knightoftheluminousthread", CLASS_KNIGHT_OF_SOLAMNIA},
    {"knightoftheshatteredmirror", CLASS_KNIGHT_OF_THE_THORN},
    {"knightofthepalethrone", CLASS_KNIGHT_OF_THE_SKULL},
    {"knightofthehowlingmoon", CLASS_KNIGHT_OF_THE_LILY},
    {"dragonrider", CLASS_DRAGONRIDER},
    {"artificer", CLASS_ARTIFICER},
};

static const char *test_source_root(void)
{
  const char *root;

  root = getenv("LUMINARI_TEST_ROOT");
  return root != NULL && *root != '\0' ? root : ".";
}

static bool player_file_has_cooldown_checkpoint(const char *filename)
{
  FILE *file;
  char line[MAX_INPUT_LENGTH];
  long long checkpoint;
  bool found;

  file = fopen(filename, "r");
  if (file == NULL)
    return false;
  found = false;
  while (fgets(line, sizeof(line), file) != NULL)
  {
    if (strict_sscanf(line, "CkAt: %lld", &checkpoint) == 1 && checkpoint > 0)
    {
      found = true;
      break;
    }
  }
  if (fclose(file) != 0)
    return false;
  return found;
}

static bool rewrite_player_cooldown_checkpoint(const char *filename, int64_t checkpoint)
{
  FILE *input;
  FILE *output;
  char line[MAX_STRING_LENGTH];
  char temp_filename[MAX_FILEPATH + 16];
  bool saw_checkpoint;
  bool write_ok;

  if (snprintf(temp_filename, sizeof(temp_filename), "%s.cooldown", filename) >=
      (int)sizeof(temp_filename))
    return false;

  input = fopen(filename, "r");
  if (input == NULL)
    return false;
  output = fopen(temp_filename, "w");
  if (output == NULL)
  {
    fclose(input);
    return false;
  }

  saw_checkpoint = false;
  write_ok = true;
  while (fgets(line, sizeof(line), input) != NULL)
  {
    if (strncmp(line, "CkAt:", 5) == 0)
    {
      if (fprintf(output, "CkAt: %" PRId64 "\n", checkpoint) < 0)
      {
        write_ok = false;
        break;
      }
      saw_checkpoint = true;
      continue;
    }
    if (fputs(line, output) == EOF)
    {
      write_ok = false;
      break;
    }
  }

  if (ferror(input) || fflush(output) != 0)
    write_ok = false;
  if (fclose(input) != 0)
    write_ok = false;
  if (fclose(output) != 0)
    write_ok = false;
  if (write_ok && saw_checkpoint && rename(temp_filename, filename) == 0)
    return true;

  unlink(temp_filename);
  return false;
}

static bool rewrite_psychic_sundering_as_legacy(const char *filename)
{
  FILE *input;
  FILE *output;
  char line[MAX_STRING_LENGTH];
  char temp_filename[MAX_FILEPATH + 16];
  char *affect_fields;
  int affect_id;
  bool in_affects;
  bool saw_affect_version;
  bool saw_psychic_sundering;
  bool write_ok;

  if (snprintf(temp_filename, sizeof(temp_filename), "%s.legacy", filename) >=
      (int)sizeof(temp_filename))
    return false;

  input = fopen(filename, "r");
  if (input == NULL)
    return false;

  output = fopen(temp_filename, "w");
  if (output == NULL)
  {
    fclose(input);
    return false;
  }

  in_affects = false;
  saw_affect_version = false;
  saw_psychic_sundering = false;
  write_ok = true;

  while (fgets(line, sizeof(line), input) != NULL)
  {
    if (strncmp(line, "Affs:", 5) == 0)
    {
      if (fputs("Affs: 0\n", output) == EOF)
      {
        write_ok = false;
        break;
      }
      in_affects = true;
      saw_affect_version = true;
      continue;
    }

    if (in_affects && strict_sscanf(line, "%d", &affect_id) == 1)
    {
      if (affect_id == AFFECT_PSIONICIST_PSYCHIC_SUNDERING)
      {
        affect_fields = strchr(line, ' ');
        if (affect_fields == NULL ||
            fprintf(output, "%d%s", PERK_PSIONICIST_PSYCHIC_SUNDERING, affect_fields) < 0)
        {
          write_ok = false;
          break;
        }
        saw_psychic_sundering = true;
        continue;
      }
      if (affect_id == 0)
        in_affects = false;
    }

    if (fputs(line, output) == EOF)
    {
      write_ok = false;
      break;
    }
  }

  if (ferror(input) || fflush(output) != 0)
    write_ok = false;
  if (fclose(input) != 0)
    write_ok = false;
  if (fclose(output) != 0)
    write_ok = false;

  if (write_ok && saw_affect_version && saw_psychic_sundering &&
      rename(temp_filename, filename) == 0)
    return true;

  unlink(temp_filename);
  return false;
}

static bool remove_boarding_ability_version(const char *filename)
{
  FILE *input;
  FILE *output;
  char line[MAX_STRING_LENGTH];
  char temp_filename[MAX_FILEPATH + 16];
  bool saw_version;
  bool write_ok;

  if (snprintf(temp_filename, sizeof(temp_filename), "%s.legacy", filename) >=
      (int)sizeof(temp_filename))
    return false;

  input = fopen(filename, "r");
  if (input == NULL)
    return false;

  output = fopen(temp_filename, "w");
  if (output == NULL)
  {
    fclose(input);
    return false;
  }

  saw_version = false;
  write_ok = true;
  while (fgets(line, sizeof(line), input) != NULL)
  {
    if (strncmp(line, "BrdV:", 5) == 0)
    {
      saw_version = true;
      continue;
    }
    if (fputs(line, output) == EOF)
    {
      write_ok = false;
      break;
    }
  }

  if (ferror(input) || fflush(output) != 0)
    write_ok = false;
  if (fclose(input) != 0)
    write_ok = false;
  if (fclose(output) != 0)
    write_ok = false;

  if (write_ok && saw_version && rename(temp_filename, filename) == 0)
    return true;

  unlink(temp_filename);
  return false;
}

static void initialize_test_npc(struct char_data *ch, const char *name, room_rnum room)
{
  clear_char(ch);
  SET_BIT_AR(MOB_FLAGS(ch), MOB_ISNPC);
  ch->player_specials = &dummy_mob;
  ch->player.short_descr = CuMutableString(name);
  GET_LEVEL(ch) = 10;
  GET_POS(ch) = POS_STANDING;
  GET_HIT(ch) = 100;
  GET_MAX_HIT(ch) = 100;
  GET_MOVE(ch) = 100;
  GET_MAX_MOVE(ch) = 100;
  IN_ROOM(ch) = room;
}

static void begin_gameplay_fixture(struct gameplay_fixture *fixture)
{
  memset(fixture, 0, sizeof(*fixture));

  fixture->saved_world = world;
  fixture->saved_top_of_world = top_of_world;
  fixture->saved_zone_table = zone_table;
  fixture->saved_top_of_zone_table = top_of_zone_table;
  fixture->saved_mob_index = mob_index;
  fixture->saved_top_of_mobt = top_of_mobt;

  fixture->rooms[0].number = 100;
  fixture->rooms[0].zone = 0;
  fixture->rooms[0].sector_type = SECT_INSIDE;
  fixture->rooms[0].name = CuMutableString("End-to-end origin");
  fixture->rooms[0].description = CuMutableString("A production-linked test room.\r\n");
  fixture->rooms[1].number = 101;
  fixture->rooms[1].zone = 0;
  fixture->rooms[1].sector_type = SECT_INSIDE;
  fixture->rooms[1].name = CuMutableString("End-to-end destination");
  fixture->rooms[1].description = CuMutableString("A second production-linked test room.\r\n");
  fixture->exits[0].key = NOTHING;
  fixture->exits[0].to_room = 1;
  fixture->exits[1].key = NOTHING;
  fixture->exits[1].to_room = 0;
  fixture->rooms[0].dir_option[NORTH] = &fixture->exits[0];
  fixture->rooms[1].dir_option[SOUTH] = &fixture->exits[1];

  fixture->zones[0].number = 0;
  fixture->zones[0].bot = 100;
  fixture->zones[0].top = 101;
  fixture->zones[0].min_level = -1;
  fixture->zones[0].max_level = LVL_IMPL;

  fixture->mobile_index[0].vnum = 1;

  world = fixture->rooms;
  top_of_world = 1;
  zone_table = fixture->zones;
  top_of_zone_table = 0;
  mob_index = fixture->mobile_index;
  top_of_mobt = 0;
  movement_trail_registry_shutdown();

  initialize_test_npc(&fixture->actor, "fixture actor", 0);
  initialize_test_npc(&fixture->victim, "fixture victim", 0);
  fixture->rooms[0].people = &fixture->actor;
  fixture->actor.next_in_room = &fixture->victim;
}

static void end_gameplay_fixture(struct gameplay_fixture *fixture)
{
  FIGHTING(&fixture->actor) = NULL;
  FIGHTING(&fixture->victim) = NULL;
  fixture->actor.last_attacker = NULL;
  fixture->victim.last_attacker = NULL;
  fixture->actor.next_in_room = NULL;
  fixture->victim.next_in_room = NULL;
  fixture->rooms[0].people = NULL;
  fixture->rooms[1].people = NULL;
  while (fixture->actor.affected != NULL)
    affect_remove_no_total(&fixture->actor, fixture->actor.affected);
  while (fixture->victim.affected != NULL)
    affect_remove_no_total(&fixture->victim, fixture->victim.affected);
  clear_repulsion_lists(&fixture->actor);
  clear_repulsion_lists(&fixture->victim);
  movement_trail_registry_shutdown();

  world = fixture->saved_world;
  top_of_world = fixture->saved_top_of_world;
  zone_table = fixture->saved_zone_table;
  top_of_zone_table = fixture->saved_top_of_zone_table;
  mob_index = fixture->saved_mob_index;
  top_of_mobt = fixture->saved_top_of_mobt;
}


struct restoration_command_fixture
{
  struct gameplay_fixture game;
  struct player_special_data specials;
  struct descriptor_data descriptor;
  struct char_data *saved_characters;
  struct luminari_reactor *reactor;
  unsigned long saved_pulse;
  bool created_commands;
  int sockets[2];
};

static void begin_restoration_command_fixture(CuTest *tc, struct restoration_command_fixture *f,
                                              enum luminari_io_driver driver)
{
  enum luminari_reactor_status status;
  struct char_data *ch;

  memset(f, 0, sizeof(*f));
  begin_gameplay_fixture(&f->game);
  f->saved_characters = character_list;
  f->saved_pulse = pulse;
  f->created_commands = complete_cmd_info == NULL;
  domain_event_runtime_shutdown();
  event_free_all();
  pulse = 25000U;
  event_init();
  if (f->created_commands)
    create_command_list();
  if (feat_list[FEAT_LAYHANDS].name == NULL)
    assign_feats();
  ch = &f->game.actor;
  REMOVE_BIT_AR(MOB_FLAGS(ch), MOB_ISNPC);
  ch->player_specials = &f->specials;
  ch->player.name = CuMutableString("queuepaladin");
  ch->player.title = CuMutableString("");
  f->game.victim.player.name = CuMutableString("ally");
  GET_CLASS(ch) = CLASS_PALADIN;
  CLASS_LEVEL(ch, CLASS_PALADIN) = 10;
  SET_FEAT(ch, FEAT_LAYHANDS, 1);
  ch->real_abils.cha = ch->aff_abils.cha = 18;
  ch->real_abils.con = ch->aff_abils.con = 18;
  GET_MAX_HIT(ch) = GET_MAX_HIT(&f->game.victim) = 1000;
  GET_WAS_IN(ch) = NOWHERE;
  GET_QUEUE(ch) = create_action_queue();
  GET_ATTACK_QUEUE(ch) = create_attack_queue();
  ch->next = &f->game.victim;
  character_list = ch;
  f->game.rooms[0].light = 1;
  f->descriptor.output = f->descriptor.small_outbuf;
  f->descriptor.bufspace = SMALL_BUFSIZE - 1;
  f->descriptor.character = ch;
  f->descriptor.pProtocol = ProtocolCreate();
  f->descriptor.connected = CON_PLAYING;
  f->descriptor.history = (char **)calloc(HISTORY_SIZE, sizeof(*f->descriptor.history));
  ch->desc = &f->descriptor;
  CuAssertIntEquals(tc, 0, socketpair(AF_UNIX, SOCK_STREAM, 0, f->sockets));
  f->descriptor.descriptor = f->sockets[0];
  f->reactor = luminari_reactor_create(driver, &status);
  CuAssertPtrNotNull(tc, f->reactor);
  CuAssertIntEquals(tc, LUMINARI_REACTOR_OK, status);
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  comm_wait_state_advance_for_test(ch, pulse);
}

static void end_restoration_command_fixture(struct restoration_command_fixture *f)
{
  struct txt_block *block;
  int i;

  stop_fighting(&f->game.actor);
  stop_fighting(&f->game.victim);
  domain_event_runtime_shutdown();
  event_free_all();
  free_action_queue(GET_QUEUE(&f->game.actor));
  free_attack_queue(GET_ATTACK_QUEUE(&f->game.actor));
  if (f->game.actor.events != NULL)
    free_list(f->game.actor.events);
  if (f->game.victim.events != NULL)
    free_list(f->game.victim.events);
  while (f->descriptor.input.head != NULL)
  {
    block = f->descriptor.input.head;
    f->descriptor.input.head = block->next;
    free(block->text);
    free(block);
  }
  for (i = 0; i < HISTORY_SIZE; i++)
    free(f->descriptor.history[i]);
  free((void *)f->descriptor.history);
  ProtocolDestroy(f->descriptor.pProtocol);
  if (f->descriptor.large_outbuf != NULL)
  {
    free(f->descriptor.large_outbuf->text);
    free(f->descriptor.large_outbuf);
  }
  luminari_reactor_destroy(f->reactor);
  close(f->sockets[0]);
  close(f->sockets[1]);
  if (f->created_commands)
    free_command_list();
  f->game.actor.desc = NULL;
  character_list = f->saved_characters;
  pulse = f->saved_pulse;
  end_gameplay_fixture(&f->game);
}

/* Use real socket parsing; subsequent wakeups must not need another socket byte. */
static void restoration_receive_commands(CuTest *tc, struct restoration_command_fixture *f,
                                         const char *commands)
{
  CuAssertIntEquals(tc, LUMINARI_REACTOR_OK, luminari_reactor_begin_cycle(f->reactor));
  CuAssertIntEquals(tc, LUMINARI_REACTOR_OK,
                    luminari_reactor_watch(f->reactor, f->sockets[0], LUMINARI_REACTOR_READ));
  CuAssertIntEquals(tc, (int)strlen(commands),
                    (int)write(f->sockets[1], commands, strlen(commands)));
  CuAssertIntEquals(tc, LUMINARI_REACTOR_OK, luminari_reactor_wait(f->reactor, 100000));
  CuAssertTrue(tc, luminari_reactor_ready(f->reactor, f->sockets[0], LUMINARI_REACTOR_READ));
  CuAssertIntEquals(tc, 1, process_input_for_test(&f->descriptor));
}

/* Exercise both prompt boundaries on a real socket while an action waits. */
static void verify_queued_action_prompt_transcript(CuTest *tc, bool screen_reader)
{
  struct restoration_command_fixture f;
  struct char_data *ch;
  char admitted[4096] = {0}, completed[4096] = {0}, unexpected[8];
  const char ga[] = {(char)255, (char)249, 0};
  ssize_t admitted_len, completed_len, unexpected_len;
  bool queued, executed, ack_has_one_ga, reply_has_one_ga, prompt_matches_mode, waiting_quiet;

  begin_restoration_command_fixture(tc, &f, LUMINARI_IO_DRIVER_SELECT);
  ch = &f.game.actor;
  SET_BIT_AR(PRF_FLAGS(ch), PRF_DISPHP);
  if (screen_reader)
    SET_BIT_AR(PRF_FLAGS(ch), PRF_SCREEN_READER);
  f.descriptor.has_prompt = TRUE;
  start_action_cooldown(ch, atSTANDARD, 2);
  restoration_receive_commands(tc, &f, "layonhands self\n");
  comm_process_descriptor_commands_for_test(&f.descriptor);
  queued = pending_actions(ch) == 1 && strstr(f.descriptor.output, "added to the queue") != NULL;
  prompt_matches_mode = screen_reader
                            ? !strcmp(comm_make_prompt_for_test(&f.descriptor), ga)
                            : strstr(comm_make_prompt_for_test(&f.descriptor), "100/1000H") != NULL;
  process_output_for_test(&f.descriptor);
  f.descriptor.has_prompt = TRUE; /* game loop sets this after process_output */
  admitted_len = recv(f.sockets[1], admitted, sizeof(admitted) - 1, MSG_DONTWAIT);
  if (admitted_len > 0)
    admitted[admitted_len] = 0;
  ack_has_one_ga = admitted_len >= 2 && strstr(admitted, ga) == admitted + admitted_len - 2;

  comm_process_descriptor_commands_for_test(&f.descriptor);
  unexpected_len = recv(f.sockets[1], unexpected, sizeof(unexpected), MSG_DONTWAIT);
  waiting_quiet = unexpected_len < 0 && f.descriptor.has_prompt &&
                  (errno == EAGAIN
#if EWOULDBLOCK != EAGAIN
                   || errno == EWOULDBLOCK
#endif
                  );
  pulse++;
  event_test_advance();
  pulse++;
  event_test_advance();
  comm_process_descriptor_commands_for_test(&f.descriptor);
  executed = pending_actions(ch) == 0 && GET_HIT(ch) > 100;
  process_output_for_test(&f.descriptor);
  completed_len = recv(f.sockets[1], completed, sizeof(completed) - 1, MSG_DONTWAIT);
  if (completed_len > 0)
    completed[completed_len] = 0;
  reply_has_one_ga = completed_len >= 2 && strstr(completed, ga) == completed + completed_len - 2;
  end_restoration_command_fixture(&f);

  CuAssert(tc, "command must be acknowledged and queued", queued);
  CuAssert(tc, "acknowledgement must end with exactly one prompt delimiter", ack_has_one_ga);
  CuAssert(tc, "screen reader hides prompt text but keeps its delimiter", prompt_matches_mode);
  CuAssert(tc, "the game loop has no prompt to send while the action waits", waiting_quiet);
  CuAssert(tc, "queued command must execute after recovery", executed);
  CuAssert(tc, "command reply must end with exactly one prompt delimiter", reply_has_one_ga);
}

void Test_gameplay_queued_action_prompt_transcript(CuTest *tc)
{
  verify_queued_action_prompt_transcript(tc, false);
}

void Test_gameplay_queued_action_screen_reader_prompt_transcript(CuTest *tc)
{
  verify_queued_action_prompt_transcript(tc, true);
}

static void verify_restoration_queue_wakeup(CuTest *tc, enum luminari_io_driver driver)
{
  struct restoration_command_fixture f;
  struct char_data *ch;
  struct combat_encounter_stats stats;
  uint64_t ready_deadline, next_deadline, wait_deadline;
  bool admitted, blocked_dormant, before_recovery, first_healed, second_healed;
  bool input_ready, first_input, second_input, socket_idle;
  char self_command[] = "layonhands self";
  char ally_command[] = "layonhands ally";
  char first_heal_output[MAX_STRING_LENGTH];
  int tick, actor_before, ally_before;

  begin_restoration_command_fixture(tc, &f, driver);
  ch = &f.game.actor;
  FIGHTING(ch) = &f.game.victim;
  CuAssertTrue(tc, combat_encounter_join(ch, &f.game.victim, ((long)(2 RL_SEC))));
  start_action_cooldown(ch, atSTANDARD, 3);
  command_interpreter(ch, self_command);
  command_interpreter(ch, ally_command);
  admitted = pending_actions(ch) == 2 && GET_HIT(ch) == 100 && GET_HIT(&f.game.victim) == 100;
  GET_WAIT_STATE(ch) = 2;
  blocked_dormant = comm_descriptor_command_deadline_usec_for_test(&f.descriptor, 0) == UINT64_MAX;
  GET_WAIT_STATE(ch) = 0;
  for (tick = 0; tick < 2; tick++)
  {
    pulse++;
    event_test_advance();
  }
  before_recovery = !is_action_available(ch, atSTANDARD, false) &&
                    comm_descriptor_command_deadline_usec_for_test(&f.descriptor, 0) == UINT64_MAX;
  pulse++;
  event_test_advance();
  ready_deadline = comm_descriptor_command_deadline_usec_for_test(&f.descriptor, 0);
  CuAssertIntEquals(tc, LUMINARI_REACTOR_OK, luminari_reactor_begin_cycle(f.reactor));
  CuAssertIntEquals(tc, LUMINARI_REACTOR_OK,
                    luminari_reactor_watch(f.reactor, f.sockets[0], LUMINARI_REACTOR_READ));
  /* Bound the old failure's timeout; a correct ready deadline is immediate. */
  CuAssertIntEquals(
      tc, LUMINARI_REACTOR_OK,
      luminari_reactor_wait(f.reactor, ready_deadline < 10000 ? ready_deadline : 10000));
  socket_idle = !luminari_reactor_ready(f.reactor, f.sockets[0], LUMINARI_REACTOR_READ);
  actor_before = GET_HIT(ch);
  ally_before = GET_HIT(&f.game.victim);
  comm_process_descriptor_commands_for_test(&f.descriptor);
  first_healed = pending_actions(ch) == 1 && GET_HIT(ch) > actor_before &&
                 GET_HIT(&f.game.victim) == ally_before;
  snprintf(first_heal_output, sizeof(first_heal_output), "FIFO head: count=%d self=%d ally=%d: %s",
           pending_actions(ch), GET_HIT(ch), GET_HIT(&f.game.victim), f.descriptor.output);
  next_deadline = comm_descriptor_command_deadline_usec_for_test(&f.descriptor, 0);
  comm_process_descriptor_commands_for_test(&f.descriptor);
  second_healed = pending_actions(ch) == 0 && GET_HIT(&f.game.victim) > ally_before &&
                  !is_action_available(ch, atSTANDARD, false);

  restoration_receive_commands(tc, &f, "queue\nqueue\n");
  input_ready = comm_descriptor_command_deadline_usec_for_test(&f.descriptor, 0) == 0;
  comm_process_descriptor_commands_for_test(&f.descriptor);
  first_input = f.descriptor.input.head != NULL && GET_WAIT_STATE(ch) == 1;
  wait_deadline = comm_descriptor_command_deadline_usec_for_test(&f.descriptor, 0);
  pulse++;
  event_test_advance();
  comm_process_descriptor_commands_for_test(&f.descriptor);
  second_input = f.descriptor.input.head == NULL;
  wait_deadline -= (uint64_t)pulse * OPT_USEC;
  combat_encounter_get_stats(&stats);
  end_restoration_command_fixture(&f);

  CuAssert(tc, "real commands must enter FIFO without healing during admission", admitted);
  CuAssert(tc, "action-blocked head must use native recovery, not wait-state polling",
           blocked_dormant);
  CuAssertTrue(tc, before_recovery);
  CuAssert(tc, "native recovery must immediately wake a ready queue", ready_deadline == 0);
  CuAssertTrue(tc, socket_idle);
  CuAssert(tc, first_heal_output, first_healed);
  CuAssert(tc, "next eligible FIFO head must wake without a combat phase", next_deadline == 0);
  CuAssertTrue(tc, second_healed);
  CuAssertTrue(tc, input_ready);
  CuAssertTrue(tc, first_input);
  CuAssertTrue(tc, wait_deadline == 0);
  CuAssertTrue(tc, second_input);
  CuAssertIntEquals(tc, 2, (int)stats.active_participants);
  CuAssertIntEquals(tc, 0, (int)stats.encounter_callbacks);
}

void Test_combat_restoration_queue_wakeup_select(CuTest *tc)
{
  verify_restoration_queue_wakeup(tc, LUMINARI_IO_DRIVER_SELECT);
}

void Test_combat_restoration_queue_wakeup_libevent(CuTest *tc)
{
  verify_restoration_queue_wakeup(tc, LUMINARI_IO_DRIVER_LIBEVENT);
}

static void verify_restoration_queue_gates(CuTest *tc, enum luminari_io_driver driver)
{
  struct restoration_command_fixture f;
  struct char_data *ch;
  char *editor = NULL;
  char command[] = "layonhands self";
  bool editor_blocked, pager_blocked, menu_blocked, wait_blocked, input_priority, cleared;
  uint64_t deadline;
  int uses_before;

  begin_restoration_command_fixture(tc, &f, driver);
  ch = &f.game.actor;
  uses_before = daily_uses_remaining(ch, FEAT_LAYHANDS);
  start_action_cooldown(ch, atSTANDARD, 1);
  command_interpreter(ch, command);
  pulse++;
  event_test_advance();
  f.descriptor.str = &editor;
  comm_process_descriptor_commands_for_test(&f.descriptor);
  editor_blocked = pending_actions(ch) == 1 &&
                   comm_descriptor_command_deadline_usec_for_test(&f.descriptor, 0) == UINT64_MAX;
  f.descriptor.str = NULL;
  f.descriptor.showstr_count = 1;
  comm_process_descriptor_commands_for_test(&f.descriptor);
  pager_blocked = pending_actions(ch) == 1 &&
                  comm_descriptor_command_deadline_usec_for_test(&f.descriptor, 0) == UINT64_MAX;
  f.descriptor.showstr_count = 0;
  STATE(&f.descriptor) = CON_GET_NAME;
  comm_process_descriptor_commands_for_test(&f.descriptor);
  menu_blocked = pending_actions(ch) == 1 &&
                 comm_descriptor_command_deadline_usec_for_test(&f.descriptor, 0) == UINT64_MAX;
  STATE(&f.descriptor) = CON_PLAYING;
  GET_WAIT_STATE(ch) = 2;
  deadline = comm_descriptor_command_deadline_usec_for_test(&f.descriptor, 0);
  comm_process_descriptor_commands_for_test(&f.descriptor);
  wait_blocked = pending_actions(ch) == 1 && deadline == (uint64_t)(pulse + 2) * OPT_USEC;
  restoration_receive_commands(tc, &f, "queue clear\n");
  pulse++;
  event_test_advance();
  comm_process_descriptor_commands_for_test(&f.descriptor);
  input_priority = pending_actions(ch) == 1 && f.descriptor.input.head != NULL;
  pulse++;
  event_test_advance();
  comm_process_descriptor_commands_for_test(&f.descriptor);
  cleared = pending_actions(ch) == 0 && f.descriptor.input.head == NULL &&
            daily_uses_remaining(ch, FEAT_LAYHANDS) == uses_before;
  end_restoration_command_fixture(&f);

  CuAssertTrue(tc, editor_blocked);
  CuAssertTrue(tc, pager_blocked);
  CuAssertTrue(tc, menu_blocked);
  CuAssertTrue(tc, wait_blocked);
  CuAssertTrue(tc, input_priority);
  CuAssert(tc, "buffered queue clear must run before the eligible queued heal", cleared);
}

void Test_combat_restoration_queue_gates_select(CuTest *tc)
{
  verify_restoration_queue_gates(tc, LUMINARI_IO_DRIVER_SELECT);
}

void Test_combat_restoration_queue_gates_libevent(CuTest *tc)
{
  verify_restoration_queue_gates(tc, LUMINARI_IO_DRIVER_LIBEVENT);
}


void Test_combat_restoration_queue_preflight_limit_and_departed_target(CuTest *tc)
{
  struct restoration_command_fixture f;
  struct char_data *ch;
  char missing_target[] = "layonhands absent";
  char self_command[] = "layonhands self";
  char ally_command[] = "layonhands ally";
  char unsupported[] = "bandage self";
  bool bad_target_rejected, missing_feat_rejected, unsupported_rejected;
  bool bounded, target_gone, no_cost, dormant;
  int i, uses_before;

  begin_restoration_command_fixture(tc, &f, LUMINARI_IO_DRIVER_LIBEVENT);
  ch = &f.game.actor;
  uses_before = daily_uses_remaining(ch, FEAT_LAYHANDS);
  start_action_cooldown(ch, atSTANDARD, 1);
  command_interpreter(ch, missing_target);
  bad_target_rejected = pending_actions(ch) == 0;
  SET_FEAT(ch, FEAT_LAYHANDS, 0);
  command_interpreter(ch, self_command);
  missing_feat_rejected = pending_actions(ch) == 0;
  SET_FEAT(ch, FEAT_LAYHANDS, 1);
  command_interpreter(ch, unsupported);
  unsupported_rejected = pending_actions(ch) == 0;
  for (i = 0; i < MAX_QUEUE_SIZE + 1; i++)
    command_interpreter(ch, self_command);
  bounded = pending_actions(ch) == MAX_QUEUE_SIZE &&
            strstr(f.descriptor.output, "The action queue is full.") != NULL;
  clear_action_queue(GET_QUEUE(ch));
  command_interpreter(ch, ally_command);
  char_from_room(&f.game.victim);
  char_to_room(&f.game.victim, 1);
  pulse++;
  event_test_advance();
  comm_process_descriptor_commands_for_test(&f.descriptor);
  target_gone = pending_actions(ch) == 0 && IN_ROOM(&f.game.victim) == 1;
  no_cost = is_action_available(ch, atSTANDARD, false) &&
            daily_uses_remaining(ch, FEAT_LAYHANDS) == uses_before;
  dormant = comm_descriptor_command_deadline_usec_for_test(&f.descriptor, 0) == UINT64_MAX;
  end_restoration_command_fixture(&f);

  CuAssertTrue(tc, bad_target_rejected);
  CuAssertTrue(tc, missing_feat_rejected);
  CuAssertTrue(tc, unsupported_rejected);
  CuAssertTrue(tc, bounded);
  CuAssertTrue(tc, target_gone);
  CuAssertTrue(tc, no_cost);
  CuAssertTrue(tc, dormant);
}

struct restoration_attack_trace
{
  struct char_data *actor;
  unsigned int attempts;
  unsigned int while_casting;
  int kinds[128];
  unsigned long pulses[128];
};

static void restoration_capture_attack(const struct domain_event_context *context, void *data)
{
  struct restoration_attack_trace *trace = data;
  const struct domain_attack_committed *event = context->payload;

  if (domain_event_world_resolve_character(event->attacker) != trace->actor)
    return;
  if (trace->attempts < 128U)
  {
    trace->kinds[trace->attempts] = event->attack_kind;
    trace->pulses[trace->attempts] = pulse;
  }
  trace->attempts++;
  if (IS_CASTING(trace->actor))
    trace->while_casting++;
}

/* Reach casting through a mortal's command gate after real scheduled melee. */
static void verify_combat_restoration_commands(CuTest *tc, int mode, bool fighting)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct char_data *saved_characters = character_list;
  struct primary_activity_snapshot cast;
  struct combat_encounter_stats stats;
  unsigned long saved_pulse = pulse;
  int saved_mode = CONFIG_SPELLCASTING_TIME_MODE;
  int saved_arcane_prep = CONFIG_ARCANE_PREP_TIME;
  int saved_min_level;
  int tick, remaining;
  unsigned int attacks_before;
  struct restoration_attack_trace trace = {0};
  struct domain_event_subscription_config observer = {0};
  struct domain_event_subscription_handle subscription;
  bool created_commands = complete_cmd_info == NULL;
  bool entered, actions, admitted, completed, prepared, queued, consumed, continued;
  char kill_command[] = "kill opponent";
  char cast_command[] = "cast 'mage armor' me";
  char kick_command[] = "kick";
  char admission_output[MAX_STRING_LENGTH];

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  pulse = 21000U;
  event_init();
  if (created_commands)
    create_command_list();
  if (spell_info[SPELL_MAGE_ARMOR].name == NULL ||
      spell_info[SPELL_MAGE_ARMOR].name == unused_spellname)
    mag_assign_spells();
  saved_min_level = spell_info[SPELL_MAGE_ARMOR].min_level[CLASS_WIZARD];
  spell_info[SPELL_MAGE_ARMOR].min_level[CLASS_WIZARD] = 1;
  CONFIG_SPELLCASTING_TIME_MODE = (ubyte)mode;
  CONFIG_ARCANE_PREP_TIME = 1;
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.player.name = CuMutableString("phasecaster");
  f.actor.player.title = CuMutableString("");
  f.victim.player.name = CuMutableString("opponent");
  f.actor.next = &f.victim;
  character_list = &f.actor;
  f.rooms[0].light = 1;
  GET_CLASS(&f.actor) = CLASS_WIZARD;
  CLASS_LEVEL((&f.actor), CLASS_WIZARD) = 10;
  f.actor.real_abils.intel = f.actor.aff_abils.intel = 18;
  f.actor.real_abils.con = f.actor.aff_abils.con = 18;
  GET_SKILL(&f.actor, SPELL_MAGE_ARMOR) = 99;
  GET_ABILITY(&f.actor, ABILITY_CONCENTRATION) = 99;
  GET_HIT(&f.actor) = GET_MAX_HIT(&f.actor) = 100000;
  GET_HIT(&f.victim) = GET_MAX_HIT(&f.victim) = 100000;
  GET_HITROLL(&f.actor) = 100;
  GET_HITROLL(&f.victim) = -100;
  GET_ATTACK_QUEUE(&f.actor) = create_attack_queue();
  GET_ATTACK_QUEUE(&f.victim) = create_attack_queue();
  for (tick = 0; tick < MAX_CURRENT_QUESTS; tick++)
    GET_QUEST(&f.actor, tick) = NOTHING;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &f.actor;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  f.actor.desc = &descriptor;
  collection_add(&f.actor, CLASS_WIZARD, SPELL_MAGE_ARMOR, 0, 0, 0);
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  trace.actor = &f.actor;
  observer.type = DOMAIN_EVENT_ATTACK_COMMITTED;
  observer.topic = (struct domain_event_topic){DOMAIN_EVENT_TOPIC_SUBJECT,
                                               domain_event_character_handle(&f.victim)};
  observer.owner = domain_event_character_handle(&f.actor);
  observer.identity = "test.restoration.attacks";
  observer.handler = restoration_capture_attack;
  observer.handler_context = &trace;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &observer, &subscription));
  circle_srandom(1234);
  if (fighting)
    command_interpreter(&f.actor, kill_command);
  entered = !fighting || FIGHTING(&f.actor) == &f.victim;
  for (tick = 0; tick < 18 * PASSES_PER_SEC; tick++)
  {
    pulse++;
    event_test_advance();
  }
  combat_encounter_get_stats(&stats);
  actions = is_action_available(&f.actor, atSTANDARD, false) &&
            is_action_available(&f.actor, atMOVE, false) &&
            is_action_available(&f.actor, atSWIFT, false);
  command_interpreter(&f.actor, cast_command);
  admitted = IS_CASTING(&f.actor) && primary_activity_snapshot(&f.actor, &cast);
  snprintf(admission_output, sizeof(admission_output), "%s", descriptor.output);
  remaining = admitted ? CASTING_TIME(&f.actor) : 0;
  for (tick = 0; tick < 12 * PASSES_PER_SEC; tick++)
  {
    pulse++;
    event_test_advance();
  }
  completed = !IS_CASTING(&f.actor) && affected_by_spell(&f.actor, SPELL_MAGE_ARMOR);
  prepared = is_spell_in_collection(&f.actor, CLASS_WIZARD, SPELL_MAGE_ARMOR, 0);
  attacks_before = trace.attempts;
  command_interpreter(&f.actor, kick_command);
  queued = pending_attacks(&f.actor) == 1;
  for (tick = 0; tick < 12 * PASSES_PER_SEC; tick++)
  {
    pulse++;
    event_test_advance();
  }
  consumed = pending_attacks(&f.actor) == 0;
  continued = FIGHTING(&f.actor) == &f.victim && trace.attempts > attacks_before;

  stop_fighting(&f.actor);
  stop_fighting(&f.victim);
  domain_event_runtime_shutdown();
  event_free_all();
  clear_collection_by_class(&f.actor, CLASS_WIZARD);
  clear_prep_queue_by_class(&f.actor, CLASS_WIZARD);
  free_attack_queue(GET_ATTACK_QUEUE(&f.actor));
  GET_ATTACK_QUEUE(&f.actor) = NULL;
  free_attack_queue(GET_ATTACK_QUEUE(&f.victim));
  GET_ATTACK_QUEUE(&f.victim) = NULL;
  if (f.actor.events != NULL)
    free_list(f.actor.events);
  if (f.victim.events != NULL)
    free_list(f.victim.events);
  ProtocolDestroy(descriptor.pProtocol);
  if (descriptor.large_outbuf != NULL)
  {
    free(descriptor.large_outbuf->text);
    free(descriptor.large_outbuf);
  }
  f.actor.desc = NULL;
  if (created_commands)
    free_command_list();
  spell_info[SPELL_MAGE_ARMOR].min_level[CLASS_WIZARD] = saved_min_level;
  CONFIG_SPELLCASTING_TIME_MODE = (ubyte)saved_mode;
  CONFIG_ARCANE_PREP_TIME = saved_arcane_prep;
  character_list = saved_characters;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, entered);
  CuAssert(tc, admission_output, admitted);
  CuAssertTrue(tc, actions);
  CuAssertTrue(tc, remaining > 0);
  CuAssertIntEquals(tc, PASSES_PER_SEC, (int)cast.next_step_pulses);
  CuAssertTrue(tc, completed);
  CuAssertTrue(tc, !prepared);
  CuAssertIntEquals(tc, 0, (int)trace.while_casting);
  if (fighting)
  {
    CuAssertTrue(tc, stats.encounter_callbacks >= 3U);
    CuAssertTrue(tc, queued);
    CuAssertTrue(tc, consumed);
    CuAssertTrue(tc, continued);
  }
}

void Test_combat_restoration_mortal_cast_fixture_without_combat(CuTest *tc)
{
  verify_combat_restoration_commands(tc, 1, false);
}

void Test_combat_restoration_mortal_cast_and_kick_seconds_mode(CuTest *tc)
{
  verify_combat_restoration_commands(tc, 1, true);
}

void Test_combat_restoration_mortal_cast_and_kick_actions_mode(CuTest *tc)
{
  verify_combat_restoration_commands(tc, 0, true);
}

/* Exercise the actual AoO cap and resets from scheduled phases, before turn six. */
void Test_combat_restoration_opportunity_cap_resets_each_phase(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct char_data *saved_characters = character_list;
  unsigned long saved_pulse = pulse;
  unsigned long start = 24000U;
  int first, blocked, before, at, after, reflexes, index;

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  pulse = start;
  event_init();
  f.actor.player_specials = &specials;
  f.actor.next = &f.victim;
  character_list = &f.actor;
  f.rooms[0].light = 1;
  GET_HIT(&f.actor) = GET_MAX_HIT(&f.actor) = 100000;
  GET_HIT(&f.victim) = GET_MAX_HIT(&f.victim) = 100000;
  GET_ATTACK_QUEUE(&f.actor) = create_attack_queue();
  GET_ATTACK_QUEUE(&f.victim) = create_attack_queue();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  FIGHTING(&f.actor) = &f.victim;
  FIGHTING(&f.victim) = &f.actor;
  combat_encounter_join(&f.actor, &f.victim, ((long)(2 RL_SEC)));
  combat_encounter_join(&f.victim, &f.actor, ((long)(4 RL_SEC)));
  attack_of_opportunity(&f.actor, &f.victim, 0);
  first = GET_TOTAL_AOO((&f.actor));
  attack_of_opportunity(&f.actor, &f.victim, 0);
  blocked = GET_TOTAL_AOO((&f.actor));
  pulse = start + ((unsigned long)(2 RL_SEC)) - 1U;
  event_test_advance();
  before = GET_TOTAL_AOO((&f.actor));
  pulse++;
  event_test_advance();
  at = GET_TOTAL_AOO((&f.actor));
  attack_of_opportunity(&f.actor, &f.victim, 0);
  pulse++;
  event_test_advance();
  after = GET_TOTAL_AOO((&f.actor));
  pulse = start + ((unsigned long)(4 RL_SEC));
  event_test_advance();
  MOB_SET_FEAT(&f.actor, FEAT_COMBAT_REFLEXES, 1);
  f.actor.real_abils.dex = f.actor.aff_abils.dex = 18;
  for (index = 0; index < 5; index++)
    attack_of_opportunity(&f.actor, &f.victim, 0);
  reflexes = GET_TOTAL_AOO((&f.actor));

  stop_fighting(&f.actor);
  stop_fighting(&f.victim);
  domain_event_runtime_shutdown();
  event_free_all();
  free_attack_queue(GET_ATTACK_QUEUE(&f.actor));
  free_attack_queue(GET_ATTACK_QUEUE(&f.victim));
  if (f.actor.events != NULL)
    free_list(f.actor.events);
  if (f.victim.events != NULL)
    free_list(f.victim.events);
  character_list = saved_characters;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);
  CuAssertIntEquals(tc, 1, first);
  CuAssertIntEquals(tc, 1, blocked);
  CuAssertIntEquals(tc, 1, before);
  CuAssertIntEquals(tc, 0, at);
  CuAssertIntEquals(tc, 1, after);
  CuAssertIntEquals(tc, 4, reflexes);
}

void Test_combat_restoration_queued_kicks_each_replace_one_hit(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  unsigned long saved_pulse = pulse;
  bool created_commands = complete_cmd_info == NULL;
  char first_command[] = "kick";
  char second_command[] = "kick";
  int queued, after_first, after_second, first_result, second_result;

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  event_init();
  if (created_commands)
    create_command_list();
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.player.name = CuMutableString("kicker");
  GET_ATTACK_QUEUE(&f.actor) = create_attack_queue();
  GET_ATTACK_QUEUE(&f.victim) = create_attack_queue();
  GET_HIT(&f.victim) = GET_MAX_HIT(&f.victim) = 100000;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  FIGHTING(&f.actor) = &f.victim;
  command_interpreter(&f.actor, first_command);
  command_interpreter(&f.actor, second_command);
  queued = pending_attacks(&f.actor);
  circle_srandom(1234);
  first_result = hit(&f.actor, &f.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_PRIMARY);
  after_first = pending_attacks(&f.actor);
  second_result =
      hit(&f.actor, &f.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_PRIMARY);
  after_second = pending_attacks(&f.actor);

  stop_fighting(&f.actor);
  stop_fighting(&f.victim);
  domain_event_runtime_shutdown();
  event_free_all();
  free_attack_queue(GET_ATTACK_QUEUE(&f.actor));
  free_attack_queue(GET_ATTACK_QUEUE(&f.victim));
  GET_ATTACK_QUEUE(&f.actor) = GET_ATTACK_QUEUE(&f.victim) = NULL;
  if (f.actor.events != NULL)
    free_list(f.actor.events);
  if (f.victim.events != NULL)
    free_list(f.victim.events);
  if (created_commands)
    free_command_list();
  pulse = saved_pulse;
  end_gameplay_fixture(&f);

  CuAssertIntEquals(tc, 2, queued);
  CuAssertIntEquals(tc, 1, after_first);
  CuAssertIntEquals(tc, 0, after_second);
  /* hit() returns -1 for a queued action, before its normal attack routine. */
  CuAssertIntEquals(tc, -1, first_result);
  CuAssertIntEquals(tc, -1, second_result);
}


struct restoration_maneuver_trace
{
  struct char_data *actor;
  struct char_data *victim;
  int mutation;
  int packets;
  int victim_packets;
  int actor_packets;
};

static void restoration_observe_maneuver(const struct domain_event_context *context, void *data)
{
  struct restoration_maneuver_trace *trace = data;
  const struct domain_character_damaged *event = context->payload;
  struct char_data *target = domain_event_world_resolve_character(event->target);

  trace->packets++;
  if (target == trace->actor)
    trace->actor_packets++;
  if (target != trace->victim)
    return;
  trace->victim_packets++;
  if (trace->mutation == 1)
    domain_event_world_forget_character(trace->victim);
  else if (trace->mutation == 2)
  {
    char_from_room(trace->victim);
    char_to_room(trace->victim, 1);
  }
  else if (trace->mutation == 3)
    SET_BIT_AR(MOB_FLAGS(trace->victim), MOB_NOTDEADYET);
  else if (trace->mutation == 4)
  {
    char_from_room(trace->actor);
    char_to_room(trace->actor, 1);
  }
}

static void begin_restoration_maneuvers(CuTest *tc, struct restoration_command_fixture *f,
                                        struct restoration_maneuver_trace *trace)
{
  struct char_data *ch;
  struct domain_event_subscription_config observer = {0};
  struct domain_event_subscription_handle subscription;

  begin_restoration_command_fixture(tc, f, LUMINARI_IO_DRIVER_LIBEVENT);
  ch = &f->game.actor;
  ch->real_abils.str = ch->aff_abils.str = 40;
  ch->real_abils.dex = ch->aff_abils.dex = 40;
  GET_HITROLL(ch) = 100;
  GET_HIT(ch) = GET_MAX_HIT(ch) = 10000;
  GET_HIT(&f->game.victim) = GET_MAX_HIT(&f->game.victim) = 10000;
  GET_ATTACK_QUEUE(&f->game.victim) = create_attack_queue();
  SET_FEAT(ch, FEAT_IMPROVED_UNARMED_STRIKE, 1);
  FIGHTING(ch) = &f->game.victim;
  memset(trace, 0, sizeof(*trace));
  trace->actor = ch;
  trace->victim = &f->game.victim;
  observer.type = DOMAIN_EVENT_CHARACTER_DAMAGED;
  observer.topic.role = DOMAIN_EVENT_TOPIC_ANY;
  observer.owner = domain_event_character_handle(ch);
  observer.identity = "test.restoration.maneuvers";
  observer.handler = restoration_observe_maneuver;
  observer.handler_context = trace;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &observer, &subscription));
}

static void end_restoration_maneuvers(struct restoration_command_fixture *f)
{
  free_attack_queue(GET_ATTACK_QUEUE(&f->game.victim));
  GET_ATTACK_QUEUE(&f->game.victim) = NULL;
  end_restoration_command_fixture(f);
}

void Test_combat_restoration_attack_queue_mixed_maneuvers_replace_hits(CuTest *tc)
{
  struct restoration_command_fixture f;
  struct restoration_maneuver_trace trace;
  struct char_data *ch;
  char kick[] = "kick ally";
  char headbutt[] = "headbutt ally";
  int first, second, remaining, next_kind;
  bool actions;

  begin_restoration_maneuvers(tc, &f, &trace);
  ch = &f.game.actor;
  command_interpreter(ch, kick);
  command_interpreter(ch, headbutt);
  circle_srandom(1234);
  first = hit(ch, &f.game.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_PRIMARY);
  remaining = pending_attacks(ch);
  next_kind = peek_attack(GET_ATTACK_QUEUE(ch))->attack_type;
  circle_srandom(1234);
  second = hit(ch, &f.game.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_PRIMARY);
  actions = is_action_available(ch, atSTANDARD, false) && is_action_available(ch, atMOVE, false) &&
            is_action_available(ch, atSWIFT, false);
  CuAssertIntEquals(tc, 0, pending_attacks(ch));
  end_restoration_maneuvers(&f);

  CuAssertIntEquals(tc, -1, first);
  CuAssertIntEquals(tc, -1, second);
  CuAssertIntEquals(tc, 1, remaining);
  CuAssertIntEquals(tc, AA_HEADBUTT, next_kind);
  CuAssertIntEquals(tc, 2, trace.packets);
  CuAssertIntEquals(tc, 2, trace.victim_packets);
  CuAssertTrue(tc, actions);
}

void Test_combat_restoration_attack_queue_admission_list_clear_and_recheck(CuTest *tc)
{
  struct restoration_command_fixture f;
  struct restoration_maneuver_trace trace;
  struct char_data *ch;
  char kick[] = "kick";
  char headbutt[] = "headbutt";
  char heal[] = "layonhands self";
  char list[] = "attackqueue";
  char clear[] = "attackqueue clear";
  bool rejected, queued_idle, listed, independent, rechecked;
  const char *first, *second;

  begin_restoration_maneuvers(tc, &f, &trace);
  ch = &f.game.actor;
  FIGHTING(ch) = NULL;
  SET_FEAT(ch, FEAT_IMPROVED_UNARMED_STRIKE, 0);
  command_interpreter(ch, headbutt);
  rejected = pending_attacks(ch) == 0;
  command_interpreter(ch, kick);
  queued_idle = pending_attacks(ch) == 1 && FIGHTING(ch) == NULL && trace.packets == 0;
  SET_FEAT(ch, FEAT_IMPROVED_UNARMED_STRIKE, 1);
  command_interpreter(ch, headbutt);
  start_action_cooldown(ch, atSTANDARD, 3);
  command_interpreter(ch, heal);
  command_interpreter(ch, list);
  first = strstr(f.descriptor.output, "1) kick");
  second = strstr(f.descriptor.output, "2) headbutt");
  listed = first != NULL && second != NULL && first < second;
  command_interpreter(ch, clear);
  independent = pending_attacks(ch) == 0 && pending_actions(ch) == 1;
  command_interpreter(ch, headbutt);
  SET_FEAT(ch, FEAT_IMPROVED_UNARMED_STRIKE, 0);
  FIGHTING(ch) = &f.game.victim;
  (void)hit(ch, &f.game.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_PRIMARY);
  rechecked = pending_attacks(ch) == 0 && trace.packets == 0 &&
              strstr(f.descriptor.output, "You have no idea how.") != NULL;
  end_restoration_maneuvers(&f);

  CuAssertTrue(tc, rejected);
  CuAssertTrue(tc, queued_idle);
  CuAssertTrue(tc, listed);
  CuAssertTrue(tc, independent);
  CuAssertTrue(tc, rechecked);
}

void Test_combat_restoration_attack_queue_explicit_target_opens_combat(CuTest *tc)
{
  struct restoration_command_fixture f;
  struct restoration_maneuver_trace trace;
  char command[] = "kick ally";
  bool opened, consumed;

  begin_restoration_maneuvers(tc, &f, &trace);
  FIGHTING(&f.game.actor) = NULL;
  GET_POS(&f.game.victim) = POS_SLEEPING;
  circle_srandom(1234);
  command_interpreter(&f.game.actor, command);
  opened = FIGHTING(&f.game.actor) == &f.game.victim;
  consumed = pending_attacks(&f.game.actor) == 0;
  end_restoration_maneuvers(&f);

  CuAssertTrue(tc, opened);
  CuAssertTrue(tc, consumed);
  CuAssertIntEquals(tc, 1, trace.packets);
  CuAssertIntEquals(tc, 1, trace.victim_packets);
}

static void verify_restoration_maneuver_invalidation(CuTest *tc, bool headbutt, int mutation)
{
  struct restoration_command_fixture f;
  struct restoration_maneuver_trace trace;
  char command[MAX_INPUT_LENGTH];
  int returned, queued;

  begin_restoration_maneuvers(tc, &f, &trace);
  trace.mutation = mutation;
  SET_BIT_AR(AFF_FLAGS(&f.game.victim), AFF_FSHIELD);
  snprintf(command, sizeof(command), "%s ally", headbutt ? "headbutt" : "kick");
  command_interpreter(&f.game.actor, command);
  circle_srandom(1234);
  returned =
      hit(&f.game.actor, &f.game.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_PRIMARY);
  queued = pending_attacks(&f.game.actor);
  end_restoration_maneuvers(&f);

  CuAssertIntEquals(tc, -1, returned);
  CuAssertIntEquals(tc, 0, queued);
  CuAssertIntEquals(tc, 1, trace.victim_packets);
  CuAssertIntEquals(tc, mutation == 0 ? 1 : 0, trace.actor_packets);
  CuAssertIntEquals(tc, mutation == 0 ? 2 : 1, trace.packets);
}

void Test_combat_restoration_attack_queue_kick_keeps_live_retaliation(CuTest *tc)
{
  verify_restoration_maneuver_invalidation(tc, false, 0);
}

void Test_combat_restoration_attack_queue_kick_stops_after_target_forgotten(CuTest *tc)
{
  verify_restoration_maneuver_invalidation(tc, false, 1);
}

void Test_combat_restoration_attack_queue_kick_stops_after_target_moves(CuTest *tc)
{
  verify_restoration_maneuver_invalidation(tc, false, 2);
}

void Test_combat_restoration_attack_queue_headbutt_keeps_live_retaliation(CuTest *tc)
{
  verify_restoration_maneuver_invalidation(tc, true, 0);
}

void Test_combat_restoration_attack_queue_headbutt_stops_after_target_forgotten(CuTest *tc)
{
  verify_restoration_maneuver_invalidation(tc, true, 1);
}

void Test_combat_restoration_attack_queue_headbutt_stops_after_target_moves(CuTest *tc)
{
  verify_restoration_maneuver_invalidation(tc, true, 2);
}

void Test_combat_restoration_attack_queue_kick_stops_after_target_pending_extraction(CuTest *tc)
{
  verify_restoration_maneuver_invalidation(tc, false, 3);
}

void Test_combat_restoration_attack_queue_headbutt_stops_after_target_pending_extraction(CuTest *tc)
{
  verify_restoration_maneuver_invalidation(tc, true, 3);
}


void Test_combat_restoration_attack_queue_kick_stops_after_attacker_moves(CuTest *tc)
{
  verify_restoration_maneuver_invalidation(tc, false, 4);
}

void Test_combat_restoration_attack_queue_headbutt_stops_after_attacker_moves(CuTest *tc)
{
  verify_restoration_maneuver_invalidation(tc, true, 4);
}

/* Raw attack arguments are resolved at execution, including the historical
 * fallback to the current opponent when an explicit name has left the room. */
static void verify_restoration_attack_target(CuTest *tc, int mode)
{
  struct restoration_command_fixture f;
  struct restoration_maneuver_trace trace;
  struct char_data other;
  char command[] = "kick ally";
  int returned, remaining, target_hp, other_hp;
  bool no_followup;

  begin_restoration_maneuvers(tc, &f, &trace);
  initialize_test_npc(&other, "alternate", 0);
  other.player.name = CuMutableString("alternate");
  GET_HIT(&other) = GET_MAX_HIT(&other) = 10000;
  GET_ATTACK_QUEUE(&other) = create_attack_queue();
  f.game.victim.next = &other;
  f.game.victim.next_in_room = &other;
  FIGHTING(&f.game.actor) = &other;
  command_interpreter(&f.game.actor, command);
  if (mode == 1 || mode == 2)
  {
    char_from_room(&f.game.victim);
    char_to_room(&f.game.victim, 1);
  }
  if (mode == 2)
    FIGHTING(&f.game.actor) = NULL;
  if (mode == 3)
  {
    GET_POS(&f.game.victim) = POS_DEAD;
    SET_BIT_AR(MOB_FLAGS(&f.game.victim), MOB_NOTDEADYET);
  }
  circle_srandom(1234);
  returned = hit(&f.game.actor, &other, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_PRIMARY);
  remaining = pending_attacks(&f.game.actor);
  target_hp = GET_HIT(&f.game.victim);
  other_hp = GET_HIT(&other);
  no_followup = f.game.victim.char_specials.recently_kicked == 0 &&
                char_has_mud_event(&f.game.victim, eMOVEACTION) == NULL;
  stop_fighting(&other);
  while (other.affected != NULL)
    affect_remove_no_total(&other, other.affected);
  end_restoration_maneuvers(&f);
  if (other.events != NULL)
    free_list(other.events);
  free_attack_queue(GET_ATTACK_QUEUE(&other));

  CuAssertIntEquals(tc, -1, returned);
  CuAssertIntEquals(tc, 0, remaining);
  CuAssertIntEquals(tc, mode < 2 ? 1 : 0, trace.packets);
  CuAssertTrue(tc, mode == 0 ? target_hp < 10000 : target_hp == 10000);
  CuAssertTrue(tc, mode == 1 ? other_hp < 10000 : other_hp == 10000);
  if (mode == 3)
    CuAssertTrue(tc, no_followup);
}

void Test_combat_restoration_attack_queue_explicit_target_overrides_opponent(CuTest *tc)
{
  verify_restoration_attack_target(tc, 0);
}

void Test_combat_restoration_attack_queue_departed_target_uses_current_opponent(CuTest *tc)
{
  verify_restoration_attack_target(tc, 1);
}

void Test_combat_restoration_attack_queue_departed_target_without_opponent(CuTest *tc)
{
  verify_restoration_attack_target(tc, 2);
}

void Test_combat_restoration_attack_queue_dead_target_has_no_followup(CuTest *tc)
{
  verify_restoration_attack_target(tc, 3);
}

static void verify_restoration_attack_boundary(CuTest *tc, int mode)
{
  struct restoration_command_fixture f;
  struct restoration_maneuver_trace trace;
  struct obj_data bow, pouch, arrow;
  struct char_data *ch;
  char command[] = "kick ally";
  int returned, remaining, opportunities;
  bool ammo_preserved = true;

  begin_restoration_maneuvers(tc, &f, &trace);
  ch = &f.game.actor;
  if (mode == 0)
  {
    clear_object(&bow);
    clear_object(&pouch);
    clear_object(&arrow);
    GET_OBJ_TYPE(&bow) = ITEM_WEAPON;
    GET_OBJ_VAL(&bow, 0) = WEAPON_TYPE_LONG_BOW;
    GET_OBJ_TYPE(&pouch) = ITEM_AMMO_POUCH;
    GET_OBJ_VAL(&pouch, 0) = 10;
    GET_OBJ_TYPE(&arrow) = ITEM_MISSILE;
    GET_OBJ_VAL(&arrow, 0) = AMMO_TYPE_ARROW;
    bow.name = bow.short_description = CuMutableString("bow");
    GET_EQ(ch, WEAR_WIELD_2H) = &bow;
    GET_EQ(ch, WEAR_AMMO_POUCH) = &pouch;
    bow.worn_by = ch;
    bow.worn_on = WEAR_WIELD_2H;
    pouch.contains = &arrow;
    arrow.in_obj = &pouch;
    load_weapons();
    CuAssertPtrEquals(tc, &arrow, find_compatible_launcher_ammo(ch, &bow));
  }
  command_interpreter(ch, command);
  circle_srandom(1234);
  if (mode == 0)
    returned = hit(ch, &f.game.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_RANGED);
  else if (mode == 1)
    returned = attack_of_opportunity(ch, &f.game.victim, 0);
  else
    returned = combat_readied_attack(ch, &f.game.victim);
  remaining = pending_attacks(ch);
  opportunities = GET_TOTAL_AOO(ch);
  if (mode == 0)
  {
    ammo_preserved = pouch.contains == &arrow && arrow.in_obj == &pouch;
    GET_EQ(ch, WEAR_WIELD_2H) = GET_EQ(ch, WEAR_AMMO_POUCH) = NULL;
  }
  end_restoration_maneuvers(&f);

  CuAssertIntEquals(tc, mode == 2 ? 1 : 0, remaining);
  CuAssertIntEquals(tc, mode == 1 ? 1 : 0, opportunities);
  CuAssertTrue(tc, mode == 2 ? returned > 0 : returned == -1);
  CuAssertIntEquals(tc, 1, trace.packets);
  CuAssertIntEquals(tc, 1, trace.victim_packets);
  CuAssertTrue(tc, ammo_preserved);
}

void Test_combat_restoration_attack_queue_replaces_ranged_hit_without_using_ammo(CuTest *tc)
{
  verify_restoration_attack_boundary(tc, 0);
}

void Test_combat_restoration_attack_queue_replaces_opportunity_attack(CuTest *tc)
{
  verify_restoration_attack_boundary(tc, 1);
}

void Test_combat_restoration_attack_queue_is_preserved_by_readied_attack(CuTest *tc)
{
  verify_restoration_attack_boundary(tc, 2);
}

void Test_gameplay_e2e_npc_audience_requires_player_in_same_room(CuTest *tc)
{
  struct gameplay_fixture fixture;
  bool empty_of_players;
  bool player_detected;
  bool invalid_room_rejected;

  begin_gameplay_fixture(&fixture);
  empty_of_players = !npc_room_has_player(&fixture.actor);

  REMOVE_BIT_AR(MOB_FLAGS(&fixture.victim), MOB_ISNPC);
  player_detected = npc_room_has_player(&fixture.actor);

  IN_ROOM(&fixture.actor) = NOWHERE;
  invalid_room_rejected = !npc_room_has_player(&fixture.actor);
  IN_ROOM(&fixture.actor) = 0;
  end_gameplay_fixture(&fixture);

  CuAssertTrue(tc, empty_of_players);
  CuAssertTrue(tc, player_detected);
  CuAssertTrue(tc, invalid_room_rejected);
}

void Test_gameplay_e2e_harvest_uses_wilderness_only_as_fallback(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct descriptor_data descriptor;
  bool fallback_used;
  bool legacy_error_preserved;
  bool legacy_error_suppressed;

  begin_gameplay_fixture(&fixture);
  memset(&descriptor, 0, sizeof(descriptor));
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &fixture.actor;
  descriptor.pProtocol = ProtocolCreate();
  fixture.actor.desc = &descriptor;

  if (descriptor.pProtocol == NULL)
  {
    fixture.actor.desc = NULL;
    end_gameplay_fixture(&fixture);
    CuFail(tc, "could not initialize the harvest fallback fixture");
    return;
  }

  do_harvest(&fixture.actor, "not-a-resource", 0, 0);
  legacy_error_preserved =
      strstr(descriptor.output, "That doesn't seem to be present in this room.") != NULL;

  descriptor.small_outbuf[0] = '\0';
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufptr = 0;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  SET_BIT_AR(fixture.zones[0].zone_flags, ZONE_WILDERNESS);

  do_harvest(&fixture.actor, "not-a-resource", 0, 0);
  fallback_used = strstr(descriptor.output, "You cannot harvest that.") != NULL;
  legacy_error_suppressed =
      strstr(descriptor.output, "That doesn't seem to be present in this room.") == NULL;

  fixture.actor.desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  end_gameplay_fixture(&fixture);

  CuAssertTrue(tc, legacy_error_preserved);
  CuAssertTrue(tc, fallback_used);
  CuAssertTrue(tc, legacy_error_suppressed);
}

void Test_gameplay_e2e_set_supports_every_playable_class(CuTest *tc)
{
  struct char_data *staff;
  struct char_data *victim;
  size_t class_field_count;
  size_t i;
  int j;
  int result;

  class_field_count = sizeof(set_class_field_cases) / sizeof(set_class_field_cases[0]);
  CuAssertIntEquals(tc, CLASS_PLACEHOLDER_1, (int)class_field_count);

  staff = new_char();
  victim = new_char();
  CuAssertPtrNotNull(tc, staff);
  CuAssertPtrNotNull(tc, victim);

  staff->player.name = strdup("set class staff");
  victim->player.name = strdup("set class victim");
  GET_LEVEL(staff) = LVL_IMPL;
  GET_LEVEL(victim) = 1;
  GET_REAL_RACE(victim) = RACE_HUMAN;
  GET_REAL_STR(victim) = 10;
  GET_REAL_DEX(victim) = 10;
  GET_REAL_CON(victim) = 10;
  GET_REAL_INT(victim) = 10;
  GET_REAL_WIS(victim) = 10;
  GET_REAL_CHA(victim) = 10;

  for (i = 0; i < class_field_count; i++)
  {
    CuAssertIntEquals(tc, (int)i, set_class_field_cases[i].class_num);
    for (j = 0; j < NUM_CLASSES; j++)
      CLASS_LEVEL(victim, j) = 0;

    result = perform_set_class_level_for_test(staff, victim, set_class_field_cases[i].field, 7);
    CuAssertIntEquals(tc, 1, result);
    CuAssertIntEquals(tc, 7, CLASS_LEVEL(victim, set_class_field_cases[i].class_num));

    for (j = 0; j < NUM_CLASSES; j++)
    {
      if (j != set_class_field_cases[i].class_num)
        CuAssertIntEquals(tc, 0, CLASS_LEVEL(victim, j));
    }
  }

  free_char(staff);
  free_char(victim);
}

void Test_gameplay_e2e_class_list_hides_disabled_classes(CuTest *tc)
{
  struct class_table saved_class_list[NUM_CLASSES];
  struct char_data character;
  struct player_special_data player_specials;
  struct descriptor_data descriptor;
  struct account_data account;
  bool saw_wizard;
  bool saw_placeholder_1;
  bool saw_placeholder_2;
  int i;

  memcpy(saved_class_list, class_list, sizeof(saved_class_list));
  for (i = 0; i < NUM_CLASSES; i++)
  {
    memset(&class_list[i], 0, sizeof(class_list[i]));
    class_list[i].name = "disabled class";
    class_list[i].max_level = 20;
  }
  class_list[CLASS_WIZARD].name = "wizard";
  class_list[CLASS_WIZARD].in_game = true;
  class_list[CLASS_PLACEHOLDER_1].name = "placeholder 1";
  class_list[CLASS_PLACEHOLDER_2].name = "placeholder 2";

  memset(&character, 0, sizeof(character));
  memset(&player_specials, 0, sizeof(player_specials));
  memset(&descriptor, 0, sizeof(descriptor));
  memset(&account, 0, sizeof(account));
  character.player_specials = &player_specials;
  character.desc = &descriptor;
  descriptor.character = &character;
  descriptor.account = &account;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.pProtocol = ProtocolCreate();

  if (descriptor.pProtocol == NULL)
  {
    memcpy(class_list, saved_class_list, sizeof(saved_class_list));
    CuFail(tc, "could not initialize the class list descriptor");
    return;
  }

  do_class(&character, "list", 0, 0);

  saw_wizard = strstr(descriptor.output, "wizard") != NULL;
  saw_placeholder_1 = strstr(descriptor.output, "placeholder 1") != NULL;
  saw_placeholder_2 = strstr(descriptor.output, "placeholder 2") != NULL;

  ProtocolDestroy(descriptor.pProtocol);
  memcpy(class_list, saved_class_list, sizeof(saved_class_list));

  CuAssertTrue(tc, saw_wizard);
  CuAssertTrue(tc, !saw_placeholder_1);
  CuAssertTrue(tc, !saw_placeholder_2);
}

void Test_gameplay_e2e_accexp_class_hides_disabled_classes(CuTest *tc)
{
  struct class_table saved_class_list[NUM_CLASSES];
  struct char_data character;
  struct player_special_data player_specials;
  struct descriptor_data descriptor;
  struct account_data account;
  bool saw_cleric;
  bool saw_placeholder_1;
  bool saw_placeholder_2;
  int i;

  memcpy(saved_class_list, class_list, sizeof(saved_class_list));
  for (i = 0; i < NUM_CLASSES; i++)
  {
    memset(&class_list[i], 0, sizeof(class_list[i]));
    class_list[i].name = "disabled class";
    class_list[i].max_level = 20;
  }
  class_list[CLASS_CLERIC].name = "cleric";
  class_list[CLASS_CLERIC].locked_class = true;
  class_list[CLASS_CLERIC].in_game = true;
  class_list[CLASS_CLERIC].unlock_cost = 200;
  class_list[CLASS_PLACEHOLDER_1].name = "placeholder 1";
  class_list[CLASS_PLACEHOLDER_1].locked_class = true;
  class_list[CLASS_PLACEHOLDER_2].name = "placeholder 2";
  class_list[CLASS_PLACEHOLDER_2].locked_class = true;

  memset(&character, 0, sizeof(character));
  memset(&player_specials, 0, sizeof(player_specials));
  memset(&descriptor, 0, sizeof(descriptor));
  memset(&account, 0, sizeof(account));
  for (i = 0; i < MAX_UNLOCKED_CLASSES; i++)
    account.classes[i] = -1;
  character.player_specials = &player_specials;
  character.desc = &descriptor;
  descriptor.character = &character;
  descriptor.account = &account;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.pProtocol = ProtocolCreate();

  if (descriptor.pProtocol == NULL)
  {
    memcpy(class_list, saved_class_list, sizeof(saved_class_list));
    CuFail(tc, "could not initialize the account experience descriptor");
    return;
  }

  do_accexp(&character, "class", 0, 0);

  saw_cleric = strstr(descriptor.output, "cleric (200 account experience)") != NULL;
  saw_placeholder_1 = strstr(descriptor.output, "placeholder 1") != NULL;
  saw_placeholder_2 = strstr(descriptor.output, "placeholder 2") != NULL;

  ProtocolDestroy(descriptor.pProtocol);
  memcpy(class_list, saved_class_list, sizeof(saved_class_list));

  CuAssertTrue(tc, saw_cleric);
  CuAssertTrue(tc, !saw_placeholder_1);
  CuAssertTrue(tc, !saw_placeholder_2);
}

/* A knight class also answers to its order's older name, and a purchase the account cannot
 * afford names the price. */
void Test_gameplay_e2e_accexp_class_matches_a_knight_alias(CuTest *tc)
{
  struct class_table saved_class_list[NUM_CLASSES];
  struct char_data character;
  struct player_special_data player_specials;
  struct descriptor_data descriptor;
  struct account_data account;
  bool priced;
  int i;

  memcpy(saved_class_list, class_list, sizeof(saved_class_list));
  for (i = 0; i < NUM_CLASSES; i++)
  {
    memset(&class_list[i], 0, sizeof(class_list[i]));
    class_list[i].name = "disabled class";
    class_list[i].max_level = 20;
  }
  for (i = CLASS_KNIGHT_OF_SOLAMNIA; i <= CLASS_KNIGHT_OF_THE_LILY; i++)
  {
    class_list[i].locked_class = true;
    class_list[i].in_game = true;
    class_list[i].unlock_cost = 5000;
  }
  class_list[CLASS_KNIGHT_OF_THE_SKULL].name = "knight of the pale throne";
  class_list[CLASS_KNIGHT_OF_THE_SKULL].unlock_cost = 4000;

  memset(&character, 0, sizeof(character));
  memset(&player_specials, 0, sizeof(player_specials));
  memset(&descriptor, 0, sizeof(descriptor));
  memset(&account, 0, sizeof(account));
  for (i = 1; i < MAX_UNLOCKED_CLASSES; i++)
    account.classes[i] = -1;
  account.experience = 100;
  character.player_specials = &player_specials;
  character.desc = &descriptor;
  descriptor.character = &character;
  descriptor.account = &account;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.pProtocol = ProtocolCreate();

  if (descriptor.pProtocol == NULL)
  {
    memcpy(class_list, saved_class_list, sizeof(saved_class_list));
    CuFail(tc, "could not initialize the account experience descriptor");
    return;
  }

  do_accexp(&character, "class knight of the skull", 0, 0);

  priced = strstr(descriptor.output, "You need 4000 account experience") != NULL;
  ProtocolDestroy(descriptor.pProtocol);
  memcpy(class_list, saved_class_list, sizeof(saved_class_list));

  CuAssertTrue(tc, priced);
  CuAssertIntEquals(tc, 0, account.classes[0]);
  CuAssertIntEquals(tc, 100, account.experience);
}

void Test_gameplay_e2e_combat_applies_real_damage(CuTest *tc)
{
  struct gameplay_fixture fixture;
  int damage_result;
  int remaining_hit_points;

  begin_gameplay_fixture(&fixture);
  FIGHTING(&fixture.actor) = &fixture.victim;
  FIGHTING(&fixture.victim) = &fixture.actor;

  damage_result = damage(&fixture.actor, &fixture.victim, 12, TYPE_HIT, DAM_BLUDGEON, FALSE);
  remaining_hit_points = GET_HIT(&fixture.victim);

  end_gameplay_fixture(&fixture);

  CuAssertTrue(tc, damage_result > 0);
  CuAssertTrue(tc, remaining_hit_points < 100);
  CuAssertTrue(tc, remaining_hit_points > 0);
}

struct restoration_damage_trace
{
  struct char_data *actor;
  struct descriptor_data *victim_descriptor;
  unsigned int packets;
  unsigned int reflected;
  int shield_charge_at_reflection;
  bool outer_message_before_reflection;
  int mutation;
};

static void restoration_observe_damage(const struct domain_event_context *context, void *data)
{
  struct restoration_damage_trace *trace = data;
  const struct domain_character_damaged *event = context->payload;

  trace->packets++;
  if (domain_event_world_resolve_character(event->target) != trace->actor)
    return;
  trace->reflected++;
  trace->shield_charge_at_reflection = get_char_affect_modifier(trace->victim_descriptor->character,
                                                                SPELL_LIFE_SHIELD, APPLY_SPECIAL);
  if (strstr(trace->victim_descriptor->output, "You wince in pain!") != NULL)
    trace->outer_message_before_reflection = true;
  if (trace->mutation == 1)
  {
    char_from_room(trace->actor);
    char_to_room(trace->actor, 1);
  }
  else if (trace->mutation == 2)
    domain_event_world_forget_character(trace->actor);
}

/* A real reflected packet must finish before the original packet's messages
 * and continuation checks. Both entry points share one lifetime reaction cap. */
static void verify_restored_damage_continuation(CuTest *tc, int mutation, bool zero,
                                                bool retort_chain, bool weapon_hit)
{
  struct gameplay_fixture f;
  struct player_special_data actor_specials = {0}, victim_specials = {0};
  struct char_perk_data actor_perk = {0}, victim_perk = {0};
  struct descriptor_data descriptor = {0};
  struct char_data *saved_characters = character_list;
  struct affected_type shield = {0};
  struct restoration_damage_trace trace = {0};
  struct domain_event_subscription_config observer = {0};
  struct domain_event_subscription_handle subscription;
  struct combat_damage_result result = {0};
  struct domain_entity_handle attacker;
  int saved_pk = CONFIG_PK_ALLOWED, actor_hp, victim_hp, remaining, source_remaining, returned;
  bool retained, source_stale, source_preserved, outer_message;

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  event_init();
  f.actor.next = &f.victim;
  character_list = &f.actor;
  f.rooms[0].light = 1;
  f.rooms[1].light = 1;
  GET_ATTACK_QUEUE(&f.actor) = create_attack_queue();
  GET_ATTACK_QUEUE(&f.victim) = create_attack_queue();
  if (retort_chain)
  {
    REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
    REMOVE_BIT_AR(MOB_FLAGS(&f.victim), MOB_ISNPC);
    f.actor.player_specials = &actor_specials;
    f.victim.player_specials = &victim_specials;
    f.actor.player.name = CuMutableString("retorting attacker");
    f.victim.player.name = CuMutableString("retorting defender");
    f.actor.player.title = f.victim.player.title = CuMutableString("");
    actor_perk.perk_id = victim_perk.perk_id = PERK_PSIONICIST_ENERGY_RETORT_PERK;
    actor_specials.saved.perks = &actor_perk;
    victim_specials.saved.perks = &victim_perk;
    CONFIG_PK_ALLOWED = true;
    SET_BIT_AR(PRF_FLAGS(&f.actor), PRF_PVP);
    SET_BIT_AR(PRF_FLAGS(&f.victim), PRF_PVP);
    new_affect(&shield);
    shield.spell = PSIONIC_FORCE_SCREEN;
    shield.duration = 10;
    affect_to_char(&f.actor, &shield);
    affect_to_char(&f.victim, &shield);
  }
  else
  {
    GET_REAL_RACE(&f.actor) = RACE_TYPE_UNDEAD;
    GET_REAL_RACE(&f.victim) = RACE_TYPE_UNDEAD;
    new_affect(&shield);
    shield.spell = SPELL_LIFE_SHIELD;
    shield.location = APPLY_SPECIAL;
    shield.modifier = 100;
    shield.duration = 10;
    affect_to_char(&f.actor, &shield);
    affect_to_char(&f.victim, &shield);
  }
  GET_HIT(&f.actor) = GET_MAX_HIT(&f.actor) = 100000;
  GET_HIT(&f.victim) = GET_MAX_HIT(&f.victim) = 100000;
  GET_HITROLL(&f.actor) = 100;
  GET_HITROLL(&f.victim) = -100;
  GET_DAMROLL(&f.actor) = 20;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &f.victim;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  f.victim.desc = &descriptor;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  attacker = domain_event_character_handle(&f.actor);
  trace.actor = &f.actor;
  trace.victim_descriptor = &descriptor;
  trace.mutation = mutation;
  observer.type = DOMAIN_EVENT_CHARACTER_DAMAGED;
  observer.topic.role = DOMAIN_EVENT_TOPIC_ANY;
  observer.owner = domain_event_character_handle(&f.victim);
  observer.identity = "test.restoration.damage.order";
  observer.handler = restoration_observe_damage;
  observer.handler_context = &trace;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &observer, &subscription));
  FIGHTING(&f.actor) = &f.victim;
  FIGHTING(&f.victim) = &f.actor;
  circle_srandom(1234);
  if (weapon_hit)
    returned = hit(&f.actor, &f.victim, TYPE_UNDEFINED, DAM_BLUDGEON, 0, ATTACK_TYPE_PRIMARY);
  else
  {
    result = combat_damage_apply(&f.actor, &f.victim, zero ? 0 : 20, TYPE_UNDEFINED, DAM_BLUDGEON,
                                 ATTACK_TYPE_PRIMARY);
    returned = result.legacy_result;
  }
  actor_hp = GET_HIT(&f.actor);
  victim_hp = GET_HIT(&f.victim);
  retained = affected_by_spell(&f.victim, SPELL_LIFE_SHIELD);
  remaining = get_char_affect_modifier(&f.victim, SPELL_LIFE_SHIELD, APPLY_SPECIAL);
  source_remaining = get_char_affect_modifier(&f.actor, SPELL_LIFE_SHIELD, APPLY_SPECIAL);
  source_preserved = result.source.runtime_id == attacker.runtime_id &&
                     result.source.generation == attacker.generation;
  source_stale = domain_event_world_resolve_character(result.source) == NULL;
  outer_message = strstr(descriptor.output, "You wince in pain!") != NULL;

  stop_fighting(&f.actor);
  stop_fighting(&f.victim);
  domain_event_runtime_shutdown();
  event_free_all();
  free_attack_queue(GET_ATTACK_QUEUE(&f.actor));
  free_attack_queue(GET_ATTACK_QUEUE(&f.victim));
  if (f.actor.events != NULL)
    free_list(f.actor.events);
  if (f.victim.events != NULL)
    free_list(f.victim.events);
  ProtocolDestroy(descriptor.pProtocol);
  if (descriptor.large_outbuf != NULL)
  {
    free(descriptor.large_outbuf->text);
    free(descriptor.large_outbuf);
  }
  f.victim.desc = NULL;
  character_list = saved_characters;
  CONFIG_PK_ALLOWED = saved_pk;
  end_gameplay_fixture(&f);

  if (retort_chain)
  {
    CuAssertTrue(tc, returned > 0);
    CuAssertIntEquals(tc, COMBAT_REACTION_CAPACITY + 1, (int)trace.packets);
    CuAssertTrue(tc, actor_hp < 100000 && victim_hp < 100000);
  }
  else if (zero)
  {
    CuAssertIntEquals(tc, 0, returned);
    CuAssertIntEquals(tc, 100000, actor_hp);
    CuAssertIntEquals(tc, 100000, victim_hp);
    CuAssertTrue(tc, !retained);
    CuAssertIntEquals(tc, 100, source_remaining);
    CuAssertIntEquals(tc, 0, (int)trace.packets);
  }
  else
  {
    CuAssertIntEquals(tc, 20, returned);
    CuAssertIntEquals(tc, 99990, actor_hp);
    CuAssertIntEquals(tc, 99980, victim_hp);
    CuAssertIntEquals(tc, 1, (int)trace.reflected);
    CuAssertIntEquals(tc, 2, (int)trace.packets);
    CuAssertTrue(tc, retained);
    CuAssertIntEquals(tc, 10, remaining);
    CuAssertIntEquals(tc, 100, source_remaining);
    CuAssertIntEquals(tc, 100, trace.shield_charge_at_reflection);
    CuAssertTrue(tc, !trace.outer_message_before_reflection);
    CuAssertTrue(tc, outer_message == (mutation == 0));
  }
  if (!weapon_hit)
  {
    CuAssertTrue(tc, source_preserved);
    CuAssertTrue(tc, source_stale == (mutation == 2));
    CuAssertIntEquals(tc, zero ? COMBAT_DAMAGE_NO_EFFECT : COMBAT_DAMAGE_APPLIED, result.status);
  }
}

void Test_combat_restoration_damage_life_shield_precedes_outer_continuation(CuTest *tc)
{
  verify_restored_damage_continuation(tc, 0, false, false, false);
}

void Test_combat_restoration_damage_relocation_stops_outer_continuation(CuTest *tc)
{
  verify_restored_damage_continuation(tc, 1, false, false, false);
}

void Test_combat_restoration_damage_result_keeps_invalidated_source_handle(CuTest *tc)
{
  verify_restored_damage_continuation(tc, 2, false, false, false);
}

void Test_combat_restoration_damage_zero_hit_consumes_life_shield(CuTest *tc)
{
  verify_restored_damage_continuation(tc, 0, true, false, false);
}

void Test_combat_restoration_damage_retort_chain_keeps_lifetime_bound(CuTest *tc)
{
  verify_restored_damage_continuation(tc, 0, false, true, false);
}

void Test_combat_restoration_damage_melee_uses_same_reaction_bound(CuTest *tc)
{
  verify_restored_damage_continuation(tc, 0, false, true, true);
}


struct restoration_reflection_trace
{
  struct char_data *actor;
  struct char_data *bearer;
  int spell;
  int mutation;
  int reflections;
  int first_damage;
  int damage_types[8];
  bool present_during_reflection;
};

static void restoration_observe_reflection(const struct domain_event_context *context, void *data)
{
  struct restoration_reflection_trace *trace = data;
  const struct domain_character_damaged *event = context->payload;

  if (domain_event_world_resolve_character(event->target) != trace->actor)
    return;
  if (trace->reflections < 8)
    trace->damage_types[trace->reflections] = event->damage_type;
  trace->reflections++;
  if (trace->reflections == 1)
    trace->first_damage = event->amount;
  trace->present_during_reflection = affected_by_spell(trace->bearer, trace->spell);
  if (trace->reflections != 1)
    return;
  if (trace->mutation == 1)
    domain_event_world_forget_character(trace->bearer);
  else if (trace->mutation == 2)
    domain_event_world_forget_character(trace->actor);
  else if (trace->mutation == 3)
  {
    char_from_room(trace->bearer);
    char_to_room(trace->bearer, 1);
  }
  else if (trace->mutation == 4)
  {
    char_from_room(trace->actor);
    char_to_room(trace->actor, 1);
  }
  else if (trace->mutation == 5)
  {
    if (IS_NPC(trace->bearer))
      SET_BIT_AR(MOB_FLAGS(trace->bearer), MOB_NOTDEADYET);
    else
      SET_BIT_AR(PLR_FLAGS(trace->bearer), PLR_NOTDEADYET);
  }
  else if (trace->mutation == 6)
  {
    if (IS_NPC(trace->actor))
      SET_BIT_AR(MOB_FLAGS(trace->actor), MOB_NOTDEADYET);
    else
      SET_BIT_AR(PLR_FLAGS(trace->actor), PLR_NOTDEADYET);
  }
}

/* Real spell affects and weapon hits must preserve ordinary post-reflection
 * removal and Greater's approved three-charge behavior. Invalidating a
 * participant during reflection must prevent the hit's later stun rider. */
static void verify_restored_juxtaposition(CuTest *tc, int spell, int mutation)
{
  struct gameplay_fixture f;
  struct char_data *saved_characters = character_list;
  struct restoration_reflection_trace trace = {0};
  struct domain_event_subscription_config observer = {0};
  struct domain_event_subscription_handle subscription;
  int charges[4], actor_loss[4], victim_loss[4], results[4];
  int i, actor_before, victim_before, initial_charges, remaining_reflections;
  int expected_reflections = spell == SPELL_HOSTILE_JUXTAPOSITION ? 1 : 3;
  int hits = mutation == 0 ? expected_reflections + 1 : 1;
  char observation[200];
  bool expired, stun_pending, bearer_stale;
  struct domain_entity_handle bearer_handle;

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  event_init();
  if (spell_info[spell].name == NULL || spell_info[spell].name == unused_spellname)
    mag_assign_spells();
  f.actor.next = &f.victim;
  character_list = &f.actor;
  f.rooms[0].light = 1;
  GET_ATTACK_QUEUE(&f.actor) = create_attack_queue();
  GET_ATTACK_QUEUE(&f.victim) = create_attack_queue();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  mag_affects(20, &f.victim, &f.victim, NULL, spell, SAVING_WILL, CAST_SPELL, 0);
  initial_charges = get_char_affect_modifier(&f.victim, spell, APPLY_SPECIAL);
  bearer_handle = domain_event_character_handle(&f.victim);
  trace.actor = &f.actor;
  trace.bearer = &f.victim;
  trace.spell = spell;
  trace.mutation = mutation;
  observer.type = DOMAIN_EVENT_CHARACTER_DAMAGED;
  observer.topic.role = DOMAIN_EVENT_TOPIC_ANY;
  observer.owner = bearer_handle;
  observer.identity = "test.restoration.juxtaposition";
  observer.handler = restoration_observe_reflection;
  observer.handler_context = &trace;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &observer, &subscription));
  GET_HIT(&f.actor) = GET_MAX_HIT(&f.actor) = 100000;
  GET_HIT(&f.victim) = GET_MAX_HIT(&f.victim) = 100000;
  GET_HITROLL(&f.actor) = 100;
  GET_DAMNODICE(&f.actor) = 10;
  GET_DAMSIZEDICE(&f.actor) = 6;
  FIGHTING(&f.actor) = &f.victim;
  FIGHTING(&f.victim) = &f.actor;
  for (i = 0; i < hits; i++)
  {
    actor_before = GET_HIT(&f.actor);
    victim_before = GET_HIT(&f.victim);
    SET_BIT_AR(AFF_FLAGS(&f.actor), AFF_NEXTATTACK_STUN);
    circle_srandom(1234);
    results[i] = hit(&f.actor, &f.victim, TYPE_UNDEFINED, DAM_BLUDGEON, 0, ATTACK_TYPE_PRIMARY);
    charges[i] = get_char_affect_modifier(&f.victim, spell, APPLY_SPECIAL);
    actor_loss[i] = actor_before - GET_HIT(&f.actor);
    victim_loss[i] = victim_before - GET_HIT(&f.victim);
  }
  expired = !affected_by_spell(&f.victim, spell);
  stun_pending = AFF_FLAGGED(&f.actor, AFF_NEXTATTACK_STUN);
  bearer_stale = domain_event_world_resolve_character(bearer_handle) == NULL;
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_NOTDEADYET);
  REMOVE_BIT_AR(MOB_FLAGS(&f.victim), MOB_NOTDEADYET);
  stop_fighting(&f.actor);
  stop_fighting(&f.victim);
  domain_event_runtime_shutdown();
  event_free_all();
  free_attack_queue(GET_ATTACK_QUEUE(&f.actor));
  free_attack_queue(GET_ATTACK_QUEUE(&f.victim));
  if (f.actor.events != NULL)
    free_list(f.actor.events);
  if (f.victim.events != NULL)
    free_list(f.victim.events);
  character_list = saved_characters;
  end_gameplay_fixture(&f);

  if (spell == SPELL_GREATER_HOSTILE_JUXTAPOSITION)
    CuAssertIntEquals(tc, 3, initial_charges);
  remaining_reflections = mutation == 0 ? expected_reflections : 1;
  CuAssertIntEquals(tc, remaining_reflections, trace.reflections);
  for (i = 0; i < remaining_reflections; i++)
  {
    if (spell == SPELL_GREATER_HOSTILE_JUXTAPOSITION)
      CuAssertIntEquals(tc, 2 - i, charges[i]);
    snprintf(observation, sizeof(observation),
             "hit %d: charges=%d actor loss=%d victim loss=%d result=%d", i + 1, charges[i],
             actor_loss[i], victim_loss[i], results[i]);
    CuAssert(tc, observation, actor_loss[i] > 0);
    CuAssertTrue(tc, victim_loss[i] > 0);
    /* Reflected damage retains the ordinary NPC spell-damage multiplier. */
    CuAssertIntEquals(tc, victim_loss[i] * 3 / 4, actor_loss[i]);
    CuAssertIntEquals(tc, 0, results[i]);
  }
  CuAssertTrue(tc, stun_pending == (mutation != 0));
  CuAssertTrue(tc, bearer_stale == (mutation == 1));
  if (spell == SPELL_HOSTILE_JUXTAPOSITION)
  {
    CuAssertTrue(tc, trace.present_during_reflection);
    CuAssertTrue(tc, expired == (mutation != 1));
  }
  if (mutation == 0)
  {
    CuAssertTrue(tc, expired);
    CuAssertIntEquals(tc, 0, actor_loss[expected_reflections]);
    CuAssertTrue(tc, victim_loss[expected_reflections] > 0);
    CuAssertTrue(tc, results[expected_reflections] > 0);
  }
}

void Test_combat_restoration_greater_juxtaposition_reflects_three_hits(CuTest *tc)
{
  verify_restored_juxtaposition(tc, SPELL_GREATER_HOSTILE_JUXTAPOSITION, 0);
}

void Test_combat_restoration_ordinary_juxtaposition_expires_after_reflection(CuTest *tc)
{
  verify_restored_juxtaposition(tc, SPELL_HOSTILE_JUXTAPOSITION, 0);
}

void Test_combat_restoration_ordinary_juxtaposition_forgotten_bearer(CuTest *tc)
{
  verify_restored_juxtaposition(tc, SPELL_HOSTILE_JUXTAPOSITION, 1);
}

void Test_combat_restoration_ordinary_juxtaposition_forgotten_attacker(CuTest *tc)
{
  verify_restored_juxtaposition(tc, SPELL_HOSTILE_JUXTAPOSITION, 2);
}

void Test_combat_restoration_ordinary_juxtaposition_relocated_bearer(CuTest *tc)
{
  verify_restored_juxtaposition(tc, SPELL_HOSTILE_JUXTAPOSITION, 3);
}

void Test_combat_restoration_ordinary_juxtaposition_relocated_attacker(CuTest *tc)
{
  verify_restored_juxtaposition(tc, SPELL_HOSTILE_JUXTAPOSITION, 4);
}

void Test_combat_restoration_ordinary_juxtaposition_pending_bearer_extraction(CuTest *tc)
{
  verify_restored_juxtaposition(tc, SPELL_HOSTILE_JUXTAPOSITION, 5);
}

void Test_combat_restoration_ordinary_juxtaposition_pending_attacker_extraction(CuTest *tc)
{
  verify_restored_juxtaposition(tc, SPELL_HOSTILE_JUXTAPOSITION, 6);
}

void Test_combat_restoration_greater_juxtaposition_forgotten_bearer(CuTest *tc)
{
  verify_restored_juxtaposition(tc, SPELL_GREATER_HOSTILE_JUXTAPOSITION, 1);
}

void Test_combat_restoration_greater_juxtaposition_relocated_attacker(CuTest *tc)
{
  verify_restored_juxtaposition(tc, SPELL_GREATER_HOSTILE_JUXTAPOSITION, 4);
}

void Test_combat_restoration_greater_juxtaposition_pending_attacker_extraction(CuTest *tc)
{
  verify_restored_juxtaposition(tc, SPELL_GREATER_HOSTILE_JUXTAPOSITION, 6);
}

static void verify_restored_damage_shields(CuTest *tc, int first_spell, int mutation)
{
  struct gameplay_fixture f;
  struct char_data *saved_characters = character_list;
  struct restoration_reflection_trace trace = {0};
  struct domain_event_subscription_config observer = {0};
  struct domain_event_subscription_handle subscription;
  struct domain_entity_handle actor_handle, bearer_handle;
  int actor_loss, victim_loss, returned;
  bool stun_pending, juxtaposition_present, retort_used, actor_stale, bearer_stale;
  bool caustic_rider_present;

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  event_init();
  if (spell_info[SPELL_FIRE_SHIELD].name == NULL ||
      spell_info[SPELL_FIRE_SHIELD].name == unused_spellname)
    mag_assign_spells();
  f.actor.next = &f.victim;
  character_list = &f.actor;
  f.rooms[0].light = 1;
  GET_ATTACK_QUEUE(&f.actor) = create_attack_queue();
  GET_ATTACK_QUEUE(&f.victim) = create_attack_queue();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  if (first_spell == SPELL_FIRE_SHIELD || first_spell == SPELL_CAUSTIC_BLOOD)
    mag_affects(20, &f.victim, &f.victim, NULL, first_spell, SAVING_WILL, CAST_SPELL, 0);
  if (first_spell != PSIONIC_ENERGY_RETORT)
    mag_affects(20, &f.victim, &f.victim, NULL, PSIONIC_EMPATHIC_FEEDBACK, SAVING_WILL, CAST_SPELL,
                0);
  mag_affects(20, &f.victim, &f.victim, NULL, PSIONIC_ENERGY_RETORT, SAVING_WILL, CAST_SPELL, 0);
  mag_affects(20, &f.victim, &f.victim, NULL, SPELL_HOSTILE_JUXTAPOSITION, SAVING_WILL, CAST_SPELL,
              0);
  actor_handle = domain_event_character_handle(&f.actor);
  bearer_handle = domain_event_character_handle(&f.victim);
  trace.actor = &f.actor;
  trace.bearer = &f.victim;
  trace.spell = first_spell;
  trace.mutation = mutation;
  observer.type = DOMAIN_EVENT_CHARACTER_DAMAGED;
  observer.topic.role = DOMAIN_EVENT_TOPIC_ANY;
  observer.owner = bearer_handle;
  observer.identity = "test.restoration.damage-shields";
  observer.handler = restoration_observe_reflection;
  observer.handler_context = &trace;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &observer, &subscription));
  GET_HIT(&f.actor) = GET_MAX_HIT(&f.actor) = 100000;
  GET_HIT(&f.victim) = GET_MAX_HIT(&f.victim) = 100000;
  GET_HITROLL(&f.actor) = 100;
  GET_DAMNODICE(&f.actor) = 10;
  GET_DAMSIZEDICE(&f.actor) = 6;
  GET_DC_BONUS(&f.actor) = GET_DC_BONUS(&f.victim) = 100;
  FIGHTING(&f.actor) = &f.victim;
  FIGHTING(&f.victim) = &f.actor;
  SET_BIT_AR(AFF_FLAGS(&f.actor), AFF_NEXTATTACK_STUN);
  circle_srandom(1234);
  returned = hit(&f.actor, &f.victim, TYPE_UNDEFINED, DAM_PUNCTURE, 0, ATTACK_TYPE_PRIMARY);
  actor_loss = 100000 - GET_HIT(&f.actor);
  victim_loss = 100000 - GET_HIT(&f.victim);
  stun_pending = AFF_FLAGGED(&f.actor, AFF_NEXTATTACK_STUN);
  juxtaposition_present = affected_by_spell(&f.victim, SPELL_HOSTILE_JUXTAPOSITION);
  retort_used = f.victim.char_specials.energy_retort_used;
  caustic_rider_present = affected_by_spell(&f.actor, AFFECT_CAUSTIC_BLOOD_DAMAGE);
  actor_stale = domain_event_world_resolve_character(actor_handle) == NULL;
  bearer_stale = domain_event_world_resolve_character(bearer_handle) == NULL;
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_NOTDEADYET);
  REMOVE_BIT_AR(MOB_FLAGS(&f.victim), MOB_NOTDEADYET);
  stop_fighting(&f.actor);
  stop_fighting(&f.victim);
  domain_event_runtime_shutdown();
  event_free_all();
  free_attack_queue(GET_ATTACK_QUEUE(&f.actor));
  free_attack_queue(GET_ATTACK_QUEUE(&f.victim));
  if (f.actor.events != NULL)
    free_list(f.actor.events);
  if (f.victim.events != NULL)
    free_list(f.victim.events);
  character_list = saved_characters;
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, victim_loss > 0);
  CuAssertTrue(tc, trace.first_damage > 0);
  CuAssertIntEquals(tc, 0, returned);
  CuAssertTrue(tc, stun_pending == (mutation != 0));
  CuAssertTrue(tc, juxtaposition_present == (mutation != 0));
  CuAssertTrue(tc, actor_stale == (mutation == 2));
  CuAssertTrue(tc, bearer_stale == (mutation == 1));
  if (mutation != 0)
  {
    CuAssertIntEquals(tc, 1, trace.reflections);
    CuAssertIntEquals(tc, trace.first_damage, actor_loss);
    CuAssertTrue(tc, retort_used == (first_spell == PSIONIC_ENERGY_RETORT));
    CuAssertTrue(tc, !caustic_rider_present);
  }
  else
  {
    CuAssertTrue(tc, retort_used);
    if (first_spell == SPELL_FIRE_SHIELD || first_spell == SPELL_CAUSTIC_BLOOD)
    {
      CuAssertIntEquals(tc, 4, trace.reflections);
      CuAssertIntEquals(tc, first_spell == SPELL_FIRE_SHIELD ? DAM_FIRE : DAM_ACID,
                        trace.damage_types[0]);
      CuAssertIntEquals(tc, DAM_MENTAL, trace.damage_types[1]);
      CuAssertIntEquals(tc, DAM_ELECTRIC, trace.damage_types[2]);
      CuAssertIntEquals(tc, DAM_PUNCTURE, trace.damage_types[3]);
    }
    if (first_spell == SPELL_CAUSTIC_BLOOD)
      CuAssertTrue(tc, caustic_rider_present);
  }
}

void Test_combat_restoration_shields_preserve_stacked_damage_order(CuTest *tc)
{
  verify_restored_damage_shields(tc, SPELL_FIRE_SHIELD, 0);
}

void Test_combat_restoration_shields_forgotten_bearer_stops_chain(CuTest *tc)
{
  verify_restored_damage_shields(tc, SPELL_FIRE_SHIELD, 1);
}

void Test_combat_restoration_shields_forgotten_attacker_stops_chain(CuTest *tc)
{
  verify_restored_damage_shields(tc, SPELL_FIRE_SHIELD, 2);
}

void Test_combat_restoration_shields_relocated_bearer_stops_chain(CuTest *tc)
{
  verify_restored_damage_shields(tc, SPELL_FIRE_SHIELD, 3);
}

void Test_combat_restoration_shields_relocated_attacker_stops_chain(CuTest *tc)
{
  verify_restored_damage_shields(tc, SPELL_FIRE_SHIELD, 4);
}

void Test_combat_restoration_shields_pending_bearer_stops_chain(CuTest *tc)
{
  verify_restored_damage_shields(tc, SPELL_FIRE_SHIELD, 5);
}

void Test_combat_restoration_shields_pending_attacker_stops_chain(CuTest *tc)
{
  verify_restored_damage_shields(tc, SPELL_FIRE_SHIELD, 6);
}

void Test_combat_restoration_shields_empathic_callback_stops_retort(CuTest *tc)
{
  verify_restored_damage_shields(tc, PSIONIC_EMPATHIC_FEEDBACK, 4);
}

void Test_combat_restoration_shields_retort_callback_stops_hit_riders(CuTest *tc)
{
  verify_restored_damage_shields(tc, PSIONIC_ENERGY_RETORT, 4);
}

void Test_combat_restoration_shields_caustic_preserves_live_rider_and_chain(CuTest *tc)
{
  verify_restored_damage_shields(tc, SPELL_CAUSTIC_BLOOD, 0);
}

void Test_combat_restoration_shields_caustic_forgotten_bearer(CuTest *tc)
{
  verify_restored_damage_shields(tc, SPELL_CAUSTIC_BLOOD, 1);
}

void Test_combat_restoration_shields_caustic_forgotten_attacker(CuTest *tc)
{
  verify_restored_damage_shields(tc, SPELL_CAUSTIC_BLOOD, 2);
}

void Test_combat_restoration_shields_caustic_relocated_bearer(CuTest *tc)
{
  verify_restored_damage_shields(tc, SPELL_CAUSTIC_BLOOD, 3);
}

void Test_combat_restoration_shields_caustic_relocated_attacker(CuTest *tc)
{
  verify_restored_damage_shields(tc, SPELL_CAUSTIC_BLOOD, 4);
}

void Test_combat_restoration_shields_caustic_pending_bearer(CuTest *tc)
{
  verify_restored_damage_shields(tc, SPELL_CAUSTIC_BLOOD, 5);
}

void Test_combat_restoration_shields_caustic_pending_attacker(CuTest *tc)
{
  verify_restored_damage_shields(tc, SPELL_CAUSTIC_BLOOD, 6);
}

static void verify_restored_spell_damage_continuation(CuTest *tc, int mutation, bool remote)
{
  struct restoration_command_fixture f;
  struct restoration_reflection_trace trace = {0};
  struct domain_event_subscription_config observer = {0};
  struct domain_event_subscription_handle subscription;
  int returned, remaining_hp;
  bool burning;

  begin_restoration_command_fixture(tc, &f, LUMINARI_IO_DRIVER_LIBEVENT);
  if (spell_info[SPELL_LAVA_BURST].name == NULL ||
      spell_info[SPELL_LAVA_BURST].name == unused_spellname)
    mag_assign_spells();
  trace.actor = &f.game.actor;
  trace.bearer = &f.game.victim;
  trace.spell = SPELL_LAVA_BURST;
  trace.mutation = mutation;
  observer.type = DOMAIN_EVENT_CHARACTER_DAMAGED;
  observer.topic.role = DOMAIN_EVENT_TOPIC_ANY;
  observer.owner = domain_event_character_handle(&f.game.victim);
  observer.identity = "test.restoration.spell-damage";
  observer.handler = restoration_observe_reflection;
  observer.handler_context = &trace;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &observer, &subscription));
  GET_HIT(&f.game.actor) = GET_MAX_HIT(&f.game.actor) = 100000;
  GET_HIT(&f.game.victim) = GET_MAX_HIT(&f.game.victim) = 100000;
  if (remote)
  {
    char_from_room(&f.game.actor);
    char_to_room(&f.game.actor, 1);
  }
  circle_srandom(1234);
  returned = mag_damage(20, &f.game.victim, &f.game.actor, NULL, SPELL_LAVA_BURST, 0, SAVING_REFL,
                        CAST_SPELL);
  remaining_hp = GET_HIT(&f.game.actor);
  burning = AFF_FLAGGED(&f.game.actor, AFF_ON_FIRE);
  REMOVE_BIT_AR(MOB_FLAGS(&f.game.victim), MOB_NOTDEADYET);
  REMOVE_BIT_AR(PLR_FLAGS(&f.game.actor), PLR_NOTDEADYET);
  end_restoration_command_fixture(&f);

  CuAssertTrue(tc, returned > 0);
  CuAssertIntEquals(tc, 100000 - returned, remaining_hp);
  CuAssertIntEquals(tc, 1, trace.reflections);
  CuAssertTrue(tc, burning == (mutation == 0));
}

void Test_combat_restoration_spell_damage_preserves_live_lava_rider(CuTest *tc)
{
  verify_restored_spell_damage_continuation(tc, 0, false);
}

void Test_combat_restoration_spell_damage_preserves_remote_lava_rider(CuTest *tc)
{
  verify_restored_spell_damage_continuation(tc, 0, true);
}

void Test_combat_restoration_spell_damage_forgotten_caster_stops_lava_rider(CuTest *tc)
{
  verify_restored_spell_damage_continuation(tc, 1, false);
}

void Test_combat_restoration_spell_damage_relocated_target_stops_lava_rider(CuTest *tc)
{
  verify_restored_spell_damage_continuation(tc, 4, false);
}

void Test_combat_restoration_spell_damage_pending_target_stops_lava_rider(CuTest *tc)
{
  verify_restored_spell_damage_continuation(tc, 6, false);
}

void Test_gameplay_e2e_staff_all_feats_melee_rotation_executes(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct char_data *staff;
  int expected_attacks;
  int compatibility_attempts;
  int semantic_attempts;
  int remaining_hit_points;
  int i;

  begin_gameplay_fixture(&fixture);
  staff = new_char();
  staff->player.name = strdup("staff rotation fixture");
  GET_QUEUE(staff) = create_action_queue();
  GET_ATTACK_QUEUE(staff) = create_attack_queue();
  GET_IDNUM(staff) = 4243;
  GET_LEVEL(staff) = LVL_IMPL;
  GET_CLASS(staff) = CLASS_WARRIOR;
  GET_REAL_RACE(staff) = RACE_HUMAN;
  GET_POS(staff) = POS_FIGHTING;
  GET_HIT(staff) = 100000;
  GET_MAX_HIT(staff) = 100000;
  GET_MOVE(staff) = 100000;
  GET_MAX_MOVE(staff) = 100000;
  GET_REAL_STR(staff) = 39;
  staff->aff_abils.str = 39;
  GET_REAL_DEX(staff) = 25;
  staff->aff_abils.dex = 25;
  GET_REAL_CON(staff) = 25;
  staff->aff_abils.con = 25;
  GET_REAL_INT(staff) = 25;
  GET_INT(staff) = 25;
  GET_REAL_WIS(staff) = 25;
  GET_WIS(staff) = 25;
  GET_REAL_CHA(staff) = 25;
  GET_CHA(staff) = 25;
  IN_ROOM(staff) = 0;

  for (i = 0; i < MAX_CLASSES; i++)
    CLASS_LEVEL(staff, i) = 30;
  for (i = 1; i < FEAT_LAST_FEAT; i++)
    SET_FEAT(staff, i, 1);

  GET_HIT(&fixture.victim) = 100000;
  GET_MAX_HIT(&fixture.victim) = 100000;
  GET_LEVEL(&fixture.victim) = LVL_IMPL;
  GET_REAL_RACE(&fixture.victim) = RACE_TYPE_UNDEAD;
  fixture.rooms[0].people = staff;
  staff->next_in_room = &fixture.victim;
  fixture.victim.next_in_room = NULL;
  FIGHTING(staff) = &fixture.victim;
  FIGHTING(&fixture.victim) = staff;

#define RETURN_NUM_ATTACKS 1
  expected_attacks = perform_attacks(staff, RETURN_NUM_ATTACKS, 0);
#undef RETURN_NUM_ATTACKS
  SET_BIT_AR(PRF_FLAGS(staff), PRF_CONDENSED);
  init_condensed_combat_data(staff);
#define NORMAL_ATTACK_ROUTINE 0
  perform_attacks(staff, NORMAL_ATTACK_ROUTINE, 0);
  semantic_attempts = CNDNSD(staff)->num_times_attacking;
  init_condensed_combat_data(staff);
  GET_HIT(&fixture.victim) = 100000;
  perform_attacks(staff, NORMAL_ATTACK_ROUTINE, 1);
  perform_attacks(staff, NORMAL_ATTACK_ROUTINE, 2);
  perform_attacks(staff, NORMAL_ATTACK_ROUTINE, 3);
#undef NORMAL_ATTACK_ROUTINE
  compatibility_attempts = CNDNSD(staff)->num_times_attacking;
  remaining_hit_points = GET_HIT(&fixture.victim);

  FIGHTING(staff) = NULL;
  FIGHTING(&fixture.victim) = NULL;
  staff->next_in_room = NULL;
  fixture.rooms[0].people = &fixture.actor;
  fixture.actor.next_in_room = &fixture.victim;
  fixture.victim.next_in_room = NULL;
  free_char(staff);
  end_gameplay_fixture(&fixture);

  CuAssertTrue(tc, expected_attacks > 0);
  CuAssertIntEquals(tc, expected_attacks, semantic_attempts);
  CuAssertIntEquals(tc, expected_attacks, compatibility_attempts);
  CuAssertTrue(tc, remaining_hit_points < 100000);
}

void Test_gameplay_e2e_repulsion_tracks_and_allows_melee_attackers(CuTest *tc)
{
  struct gameplay_fixture fixture;
  bool attacker_tracked;
  int blocked_hit_points;
  int remaining_hit_points;

  begin_gameplay_fixture(&fixture);
  GET_ATTACK_QUEUE(&fixture.actor) = create_attack_queue();
  GET_HIT(&fixture.victim) = 100000;
  GET_MAX_HIT(&fixture.victim) = 100000;
  GET_POS(&fixture.victim) = POS_SLEEPING;
  FIGHTING(&fixture.actor) = &fixture.victim;
  FIGHTING(&fixture.victim) = &fixture.actor;
  SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_REPULSION);

  hit(&fixture.actor, &fixture.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_PRIMARY);

  CuAssertPtrNotNull(tc, fixture.victim.char_specials.repulse_blacklist);
  CuAssertPtrNotNull(tc, fixture.victim.char_specials.repulse_whitelist);
  attacker_tracked =
      find_in_list(&fixture.actor, fixture.victim.char_specials.repulse_blacklist) != NULL ||
      find_in_list(&fixture.actor, fixture.victim.char_specials.repulse_whitelist) != NULL;

  if (find_in_list(&fixture.actor, fixture.victim.char_specials.repulse_blacklist) != NULL)
    remove_from_list(&fixture.actor, fixture.victim.char_specials.repulse_blacklist);
  if (find_in_list(&fixture.actor, fixture.victim.char_specials.repulse_whitelist) != NULL)
    remove_from_list(&fixture.actor, fixture.victim.char_specials.repulse_whitelist);
  add_to_list(&fixture.actor, fixture.victim.char_specials.repulse_blacklist);

  GET_HIT(&fixture.victim) = 100000;
  GET_POS(&fixture.victim) = POS_SLEEPING;
  hit(&fixture.actor, &fixture.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_PRIMARY);
  blocked_hit_points = GET_HIT(&fixture.victim);

  remove_from_list(&fixture.actor, fixture.victim.char_specials.repulse_blacklist);
  add_to_list(&fixture.actor, fixture.victim.char_specials.repulse_whitelist);

  GET_HIT(&fixture.victim) = 100000;
  GET_POS(&fixture.victim) = POS_SLEEPING;
  hit(&fixture.actor, &fixture.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_PRIMARY);
  remaining_hit_points = GET_HIT(&fixture.victim);

  clear_repulsion_lists(&fixture.victim);
  REMOVE_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_REPULSION);
  free_attack_queue(GET_ATTACK_QUEUE(&fixture.actor));
  GET_ATTACK_QUEUE(&fixture.actor) = NULL;
  end_gameplay_fixture(&fixture);

  CuAssertTrue(tc, attacker_tracked);
  CuAssertIntEquals(tc, 100000, blocked_hit_points);
  CuAssertTrue(tc, remaining_hit_points < 100000);
}

void Test_gameplay_e2e_repulsion_initializes_and_cleans_target_state(CuTest *tc)
{
  struct gameplay_fixture fixture;
  bool target_affected;
  bool caster_lists_untouched;
  bool target_lists_initialized;
  bool target_state_cleared;

  begin_gameplay_fixture(&fixture);
  mag_affects(10, &fixture.actor, &fixture.victim, NULL, SPELL_REPULSION, SAVING_WILL, CAST_SPELL,
              0);

  target_affected = AFF_FLAGGED(&fixture.victim, AFF_REPULSION);
  caster_lists_untouched = fixture.actor.char_specials.repulse_blacklist == NULL &&
                           fixture.actor.char_specials.repulse_whitelist == NULL;
  target_lists_initialized = fixture.victim.char_specials.repulse_blacklist != NULL &&
                             fixture.victim.char_specials.repulse_whitelist != NULL;

  affect_remove(&fixture.victim, fixture.victim.affected);
  target_state_cleared = !AFF_FLAGGED(&fixture.victim, AFF_REPULSION) &&
                         fixture.victim.char_specials.repulse_blacklist == NULL &&
                         fixture.victim.char_specials.repulse_whitelist == NULL;
  end_gameplay_fixture(&fixture);

  CuAssertTrue(tc, target_affected);
  CuAssertTrue(tc, caster_lists_untouched);
  CuAssertTrue(tc, target_lists_initialized);
  CuAssertTrue(tc, target_state_cleared);
}

void Test_gameplay_e2e_casting_dispatches_magic_missile(CuTest *tc)
{
  struct gameplay_fixture fixture;
  int cast_result;
  int remaining_hit_points;

  begin_gameplay_fixture(&fixture);
  FIGHTING(&fixture.actor) = &fixture.victim;
  FIGHTING(&fixture.victim) = &fixture.actor;
  SET_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_UNLIMITED_SPELL_SLOTS);
  if (spell_info[SPELL_ARMOR].name == NULL || spell_info[SPELL_ARMOR].name == unused_spellname)
    mag_assign_spells();

  cast_result =
      call_magic(&fixture.actor, &fixture.victim, NULL, SPELL_MAGIC_MISSILE, 0, 10, CAST_INNATE);
  remaining_hit_points = GET_HIT(&fixture.victim);

  end_gameplay_fixture(&fixture);

  CuAssertIntEquals(tc, 1, cast_result);
  CuAssertTrue(tc, remaining_hit_points < 100);
  CuAssertTrue(tc, remaining_hit_points > 0);
}

void Test_gameplay_e2e_movement_changes_room(CuTest *tc)
{
  struct gameplay_fixture fixture;
  int move_result;
  room_rnum destination;

  begin_gameplay_fixture(&fixture);

  move_result = perform_move(&fixture.actor, NORTH, FALSE);
  destination = IN_ROOM(&fixture.actor);

  end_gameplay_fixture(&fixture);

  CuAssertIntEquals(tc, 1, move_result);
  CuAssertIntEquals(tc, 1, destination);
}

void Test_gameplay_pet_wait_holds_position_until_explicit_recall(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct follow_type link = {0};
  struct char_data *saved_characters = character_list;
  bool waited, automatic, recalled, followed;

  begin_gameplay_fixture(&fixture);
  fixture.actor.player.name = CuMutableString("owner");
  fixture.victim.player.name = CuMutableString("companion");
  fixture.victim.master = &fixture.actor;
  SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
  link.follower = &fixture.victim;
  fixture.actor.followers = &link;
  character_list = &fixture.victim;

  do_pets(&fixture.actor, "companion wait", 0, 0);
  waited = perform_move(&fixture.actor, NORTH, FALSE) == 1 && IN_ROOM(&fixture.victim) == 0;
  automatic = !char_pets_to_char_loc(&fixture.actor, false) && IN_ROOM(&fixture.victim) == 0;
  recalled = char_pets_to_char_loc(&fixture.actor, true) && IN_ROOM(&fixture.victim) == 1;
  do_pets(&fixture.actor, "followers passive", 0, 0);
  followed = perform_move(&fixture.actor, SOUTH, FALSE) == 1 && IN_ROOM(&fixture.victim) == 0 &&
             !pet_assists_automatically(&fixture.victim, &fixture.actor);

  fixture.actor.followers = NULL;
  fixture.victim.master = NULL;
  character_list = saved_characters;
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, waited);
  CuAssertTrue(tc, automatic);
  CuAssertTrue(tc, recalled);
  CuAssertTrue(tc, followed);
}

void Test_gameplay_dg_single_target_teleport_moves_the_targets_pets(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct char_data pet;
  struct char_data *saved_characters = character_list;
  bool moved;

  begin_gameplay_fixture(&fixture);
  initialize_test_npc(&pet, "target companion", 0);
  fixture.actor.player.name = CuMutableString("teleporter");
  fixture.victim.player.name = CuMutableString("target");
  pet.player.name = CuMutableString("companion");
  pet.master = &fixture.victim;
  SET_BIT_AR(AFF_FLAGS(&pet), AFF_CHARM);
  fixture.victim.next_in_room = &pet;
  fixture.actor.next = &fixture.victim;
  fixture.victim.next = &pet;
  character_list = &fixture.actor;

  do_mteleport(&fixture.actor, "target 101", 0, 0);
  moved = IN_ROOM(&fixture.victim) == 1 && IN_ROOM(&pet) == 1 && IN_ROOM(&fixture.actor) == 0;

  pet.master = NULL;
  fixture.actor.next = NULL;
  fixture.victim.next = NULL;
  character_list = saved_characters;
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  domain_event_world_forget_character(&pet);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, moved);
}

void Test_gameplay_pet_ids_select_identical_names_without_bypassing_range_or_ownership(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct char_data other;
  bool selected, denied;
  char target[96];
  const char *invalid[] = {"#",   "#0",      "#-2",
                           "#+2", "#22tail", "#99999999999999999999999999999999999999"};
  size_t i;

  begin_gameplay_fixture(&fixture);
  initialize_test_npc(&other, "other companion", 0);
  other.player.name = fixture.victim.player.name = CuMutableString("companion");
  fixture.victim.next_in_room = &other;
  fixture.victim.master = other.master = &fixture.actor;
  fixture.victim.pet_data_id = 21;
  other.pet_data_id = 22;
  SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
  SET_BIT_AR(AFF_FLAGS(&other), AFF_CHARM);
  do_pets(&fixture.actor, "#22 wait", 0, 0);
  selected =
      other.pet_behavior == PET_BEHAVIOR_WAIT && fixture.victim.pet_behavior == PET_BEHAVIOR_FOLLOW;
  snprintf(target, sizeof(target), "#21");
  selected = selected && get_pet_command_target(&fixture.actor, target) == &fixture.victim;
  denied = true;
  for (i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++)
  {
    snprintf(target, sizeof(target), "%s", invalid[i]);
    denied = denied && get_pet_command_target(&fixture.actor, target) == NULL;
  }
  snprintf(target, sizeof(target), "#22");
  other.master = &fixture.victim;
  denied = denied && get_pet_command_target(&fixture.actor, target) == NULL;
  other.master = &fixture.actor;
  IN_ROOM(&other) = 1;
  denied = denied && get_pet_command_target(&fixture.actor, target) == NULL;
  IN_ROOM(&other) = 0;
  SET_BIT_AR(MOB_FLAGS(&other), MOB_NOTDEADYET);
  denied = denied && get_pet_command_target(&fixture.actor, target) == NULL;
  REMOVE_BIT_AR(MOB_FLAGS(&other), MOB_NOTDEADYET);
  REMOVE_BIT_AR(AFF_FLAGS(&other), AFF_CHARM);
  do_pets(&fixture.actor, "#22 guard", 0, 0);
  denied = denied && other.pet_behavior == PET_BEHAVIOR_WAIT;
  fixture.victim.master = other.master = NULL;
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  domain_event_world_forget_character(&other);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, selected);
  CuAssertTrue(tc, denied);
}

void Test_gameplay_pet_behavior_selection_preserves_ownership_and_control(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct char_data other;
  bool numbered, group, denied, assist;

  begin_gameplay_fixture(&fixture);
  initialize_test_npc(&other, "other companion", 0);
  other.player.name = CuMutableString("companion");
  fixture.victim.player.name = CuMutableString("companion");
  fixture.victim.next_in_room = &other;
  fixture.victim.master = &fixture.actor;
  other.master = &fixture.actor;
  SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
  SET_BIT_AR(AFF_FLAGS(&other), AFF_CHARM);

  do_pets(&fixture.actor, "2.companion wait", 0, 0);
  numbered =
      other.pet_behavior == PET_BEHAVIOR_WAIT && fixture.victim.pet_behavior == PET_BEHAVIOR_FOLLOW;
  do_pets(&fixture.actor, "followers assist", 0, 0);
  group = other.pet_behavior == PET_BEHAVIOR_ASSIST &&
          fixture.victim.pet_behavior == PET_BEHAVIOR_ASSIST;
  assist = pet_assists_automatically(&other, &fixture.actor) &&
           !pet_assists_automatically(&other, &fixture.victim);
  other.master = &fixture.victim;
  do_pets(&fixture.actor, "2.companion guard", 0, 0);
  denied = other.pet_behavior == PET_BEHAVIOR_ASSIST;
  SET_BIT_AR(AFF_FLAGS(&fixture.actor), AFF_CHARM);
  do_pets(&fixture.actor, "followers passive", 0, 0);
  denied = denied && fixture.victim.pet_behavior == PET_BEHAVIOR_ASSIST;

  fixture.victim.master = NULL;
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  domain_event_world_forget_character(&other);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, numbered);
  CuAssertTrue(tc, group);
  CuAssertTrue(tc, denied);
  CuAssertTrue(tc, assist);
}

void Test_gameplay_pet_guard_obeys_rescue_preference_and_owner_boundary(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct char_data pet;
  struct player_special_data specials = {0};
  unsigned long rescue_seed;
  bool allowed, disabled, wrong_owner, passive, pending, elemental_policy;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  initialize_test_npc(&pet, "guard", 0);
  pet.master = &fixture.actor;
  SET_BIT_AR(AFF_FLAGS(&pet), AFF_CHARM);
  pet.pet_behavior = PET_BEHAVIOR_GUARD;
  allowed = pet_guards_owner(&pet, &fixture.actor, &fixture.victim);
  SET_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_NO_CHARMIE_RESCUE);
  disabled = !pet_guards_owner(&pet, &fixture.actor, &fixture.victim);
  REMOVE_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_NO_CHARMIE_RESCUE);
  wrong_owner = !pet_guards_owner(&pet, &fixture.victim, &fixture.actor);
  pet.pet_behavior = PET_BEHAVIOR_PASSIVE;
  passive = !npc_rescue(&pet) && !pet_guards_owner(&pet, &fixture.actor, &fixture.victim);
  FIGHTING(&fixture.victim) = &fixture.actor;
  for (rescue_seed = 1; rescue_seed < 100; rescue_seed++)
  {
    circle_srandom(rescue_seed);
    if (rand_number(0, 1) == 0)
      break;
  }
  circle_srandom(rescue_seed);
  elemental_policy = !solid_elemental(&pet, NULL, 0, "");
  pet.pet_behavior = PET_BEHAVIOR_WAIT;
  circle_srandom(rescue_seed);
  elemental_policy = elemental_policy && !wraith_elemental(&pet, NULL, 0, "");
  FIGHTING(&fixture.victim) = NULL;
  pet.pet_behavior = PET_BEHAVIOR_GUARD;
  SET_BIT_AR(MOB_FLAGS(&pet), MOB_NOTDEADYET);
  pending = !pet_guards_owner(&pet, &fixture.actor, &fixture.victim);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, allowed);
  CuAssertTrue(tc, disabled);
  CuAssertTrue(tc, wrong_owner);
  CuAssertTrue(tc, passive);
  CuAssertTrue(tc, elemental_policy);
  CuAssertTrue(tc, pending);
}

static void verify_golem_completion_resources(CuTest *tc, int mode)
{
  struct gameplay_fixture fixture;
  struct char_data *ch = &fixture.actor;
  struct player_special_data specials = {0};
  struct follow_type existing = {0};
  struct char_data prototype, *golem;
  struct char_data *saved_prototypes = mob_proto;
  struct char_data *saved_characters = character_list;
  int i, wood, bronze, mote;
  bool created, reset;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player.name = CuMutableString("constructor");
  fixture.actor.player_specials = &specials;
  fixture.actor.pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(&fixture.actor) = -1;
  GET_CRAFT(ch).golem_type = GOLEM_TYPE_WOOD;
  GET_CRAFT(ch).golem_size = GOLEM_SIZE_SMALL;
  GET_CRAFT(ch).golem_materials[0][0] = CRAFT_MAT_MAPLE_WOOD;
  GET_CRAFT(ch).dc = mode == 1 || mode == 5 || mode == 6 || mode == 8 ? 10000 : -10000;
  GET_CRAFT_MAT(ch, CRAFT_MAT_MAPLE_WOOD) = 100;
  GET_CRAFT_MAT(ch, CRAFT_MAT_BRONZE) = 100;
  for (i = 1; i < NUM_CRAFT_MOTES; i++)
    GET_CRAFT_MOTES(ch, i) = 100;
  if (mode == 3)
    GET_CRAFT_MOTES(ch, 1) = 0;
  initialize_test_npc(&prototype, "wood golem", NOWHERE);
  GET_REAL_RACE(&prototype) = mode == 7 || mode == 8 ? RACE_TYPE_ANIMAL : RACE_TYPE_CONSTRUCT;
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  prototype.player.name = CuMutableString("golem");
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = GET_REAL_MAX_HIT(&prototype) = 100;
  GET_REAL_MAX_MOVE(&prototype) = 100;
  fixture.mobile_index[0].vnum = PET_GOLEM_WOOD_SMALL;
  mob_proto = mode == 2 || mode == 5 ? NULL : &prototype;
  if (mode == 6)
    fixture.mobile_index[0].vnum = PET_GOLEM_WOOD_SMALL + GOLEM_SIZE_LARGE;
  /* A golem has its own allowance even when the general slot is occupied. */
  existing.follower = &fixture.victim;
  fixture.actor.followers = &existing;
  fixture.victim.master = &fixture.actor;
  SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
  GET_MOB_RNUM(&fixture.victim) = 0;
  if (mode == 4)
    SET_BIT_AR(MOB_FLAGS(&fixture.victim), MOB_GOLEM);

  craft_golem_complete(&fixture.actor);
  golem = fixture.actor.followers != NULL ? fixture.actor.followers->follower : NULL;
  if (golem == &fixture.victim)
    golem = NULL;
  created = golem != NULL && MOB_FLAGGED(golem, MOB_GOLEM) && IS_PET(golem) &&
            golem->char_specials.is_charmie && GET_REAL_RACE(golem) == RACE_TYPE_CONSTRUCT &&
            IN_ROOM(golem) == 0;
  wood = GET_CRAFT_MAT(ch, CRAFT_MAT_MAPLE_WOOD);
  bronze = GET_CRAFT_MAT(ch, CRAFT_MAT_BRONZE);
  mote = GET_CRAFT_MOTES(ch, 1);
  reset = GET_CRAFT(ch).golem_type == GOLEM_TYPE_NONE;
  if (golem != NULL)
  {
    extract_char(golem);
    extract_pending_chars();
  }
  character_list = saved_characters;
  fixture.actor.followers = NULL;
  fixture.victim.master = NULL;
  mob_proto = saved_prototypes;
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  end_gameplay_fixture(&fixture);

  CuAssertIntEquals(tc, mode == 0, created);
  CuAssertIntEquals(tc, mode <= 1 ? 50 : 100, wood);
  CuAssertIntEquals(tc, mode <= 1 ? 90 : 100, bronze);
  CuAssertTrue(tc, mode == 3 ? mote == 0 : mode <= 1 ? mote < 100 : mote == 100);
  CuAssertTrue(tc, reset);
}

void Test_gameplay_golem_completion_consumes_selected_resources_after_creation(CuTest *tc)
{
  verify_golem_completion_resources(tc, 0);
}

void Test_gameplay_failed_golem_ritual_consumes_selected_wood(CuTest *tc)
{
  verify_golem_completion_resources(tc, 1);
}

void Test_gameplay_missing_golem_prototype_retains_resources(CuTest *tc)
{
  verify_golem_completion_resources(tc, 2);
  verify_golem_completion_resources(tc, 5);
  verify_golem_completion_resources(tc, 6);
  verify_golem_completion_resources(tc, 7);
  verify_golem_completion_resources(tc, 8);
}

void Test_gameplay_golem_completion_rechecks_motes_before_consumption(CuTest *tc)
{
  verify_golem_completion_resources(tc, 3);
}

void Test_gameplay_existing_golem_denies_completion_without_spending(CuTest *tc)
{
  verify_golem_completion_resources(tc, 4);
}

void Test_gameplay_craft_c_abbreviates_check_not_create(CuTest *tc)
{
  struct char_data crafter;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};

  clear_char(&crafter);
  crafter.player_specials = &specials;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &crafter;
  descriptor.pProtocol = ProtocolCreate();
  crafter.desc = &descriptor;
  newcraft_create(&crafter, "c");
  CuAssertPtrNotNull(tc, strstr(descriptor.output, "This craft is not yet ready to begin"));
  CuAssertPtrEquals(tc, NULL, strstr(descriptor.output, "See HELP CRAFTING"));
  ProtocolDestroy(descriptor.pProtocol);
}

static bool verify_authored_constructs(const char *sandbox, char *error, size_t error_size)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct char_data *ch = &fixture.actor, *pet;
  struct obj_data *corpse, *loot;
  struct domain_entity_handle corpse_handle;
  struct follow_type occupied = {0};
  struct descriptor_data feedback = {0};
  FILE *file;
  char path[PATH_MAX], line[256];
  int i, type, size, vnum, mode, needed, material;
  bool bone_refund_reported;

  (void)sandbox;
  snprintf(path, sizeof(path), "%s/data/pet-constructs/196.mob", test_source_root());
  file = fopen(path, "r");
  if (file == NULL)
    return false;
  begin_gameplay_fixture(&fixture);
  mob_proto = calloc(19, sizeof(*mob_proto));
  mob_index = calloc(19, sizeof(*mob_index));
  if (mob_proto == NULL || mob_index == NULL)
  {
    fclose(file);
    return false;
  }
  for (i = 0; i < 13; i++)
  {
    if (!get_line(file, line) || strict_sscanf(line, "#%d", &vnum) != 1 ||
        vnum != PET_GOLEM_WOOD_SMALL + i)
    {
      fclose(file);
      return false;
    }
    parse_mobile(file, vnum);
  }
  fclose(file);
  snprintf(path, sizeof(path), "%s/data/pet-planar-allies/197.mob", test_source_root());
  file = fopen(path, "r");
  if (file == NULL)
    return false;
  for (i = 0; i < 3; i++)
  {
    if (!get_line(file, line) || strict_sscanf(line, "#%d", &vnum) != 1 ||
        vnum != PET_CELESTIAL_GUARDIAN + i)
    {
      fclose(file);
      return false;
    }
    parse_mobile(file, vnum);
  }
  fclose(file);
  if (GET_MOB_VNUM(&mob_proto[15]) != PET_XVIM_NIGHTMARE ||
      !isname("nightmare", mob_proto[15].player.name) ||
      GET_REAL_RACE(&mob_proto[15]) != RACE_TYPE_OUTSIDER || GET_SIZE(&mob_proto[15]) != SIZE_LARGE)
    return false;
  snprintf(path, sizeof(path), "%s/data/pet-undead/198.mob", test_source_root());
  file = fopen(path, "r");
  if (file == NULL)
    return false;
  for (i = 0; i < 2; i++)
  {
    if (!get_line(file, line) || strict_sscanf(line, "#%d", &vnum) != 1 ||
        vnum != PET_SKELETAL_MAGE + i)
    {
      fclose(file);
      return false;
    }
    parse_mobile(file, vnum);
  }
  fclose(file);
  snprintf(path, sizeof(path), "%s/data/pet-illusions/199.mob", test_source_root());
  file = fopen(path, "r");
  if (file == NULL)
    return false;
  if (!get_line(file, line) || strict_sscanf(line, "#%d", &vnum) != 1 || vnum != PET_MISLEAD_DECOY)
  {
    fclose(file);
    return false;
  }
  parse_mobile(file, vnum);
  fclose(file);
  REMOVE_BIT_AR(MOB_FLAGS(ch), MOB_ISNPC);
  ch->player_specials = &specials;
  ch->pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(ch) = -1;
  for (type = GOLEM_TYPE_WOOD; type <= GOLEM_TYPE_IRON; type++)
  {
    for (size = GOLEM_SIZE_SMALL; size <= GOLEM_SIZE_HUGE; size++)
    {
      GET_CRAFT(ch).golem_type = type;
      GET_CRAFT(ch).golem_size = size;
      GET_CRAFT(ch).golem_materials[0][0] = CRAFT_MAT_MAPLE_WOOD;
      GET_CRAFT(ch).dc = -10000;
      for (i = 1; i < NUM_CRAFT_MATS; i++)
        GET_CRAFT_MAT(ch, i) = 10000;
      for (i = 1; i < NUM_CRAFT_MOTES; i++)
        GET_CRAFT_MOTES(ch, i) = 10000;
      craft_golem_complete(ch);
      pet = ch->followers != NULL ? ch->followers->follower : NULL;
      if (pet == NULL || !IS_PET(pet) || GET_REAL_RACE(pet) != RACE_TYPE_CONSTRUCT ||
          GET_SIZE(pet) != SIZE_SMALL + size || GET_GOLD(pet) != 0 ||
          get_golem_type_from_vnum(GET_MOB_VNUM(pet)) != type ||
          get_golem_size_from_vnum(GET_MOB_VNUM(pet)) != size ||
          GET_CRAFT_MAT(ch, type == GOLEM_TYPE_WOOD    ? CRAFT_MAT_MAPLE_WOOD
                            : type == GOLEM_TYPE_STONE ? CRAFT_MAT_STONE
                                                       : CRAFT_MAT_IRON) >= 10000)
      {
        snprintf(error, error_size, "authored golem acquisition failed for type %d size %d", type,
                 size);
        return false;
      }
      if (GET_DR_MOD(pet) != (type == GOLEM_TYPE_WOOD ? 0 : type == GOLEM_TYPE_STONE ? 5 : 8))
        return false;
      extract_char(pet);
      extract_pending_chars();
    }
  }
  snprintf(error, error_size, "corpse construct acquisition/resource/lifecycle contract failed");
  event_free_all();
  event_init();
  corpse = create_obj();
  corpse->name = strdup("corpse");
  corpse->short_description = strdup("a corpse");
  GET_OBJ_TYPE(corpse) = ITEM_CONTAINER;
  GET_OBJ_VAL(corpse, 3) = 1;
  obj_to_room(corpse, 0);
  corpse_handle = domain_event_object_handle(corpse);
  loot = create_obj();
  obj_to_obj(loot, corpse);
  occupied.follower = &fixture.victim;
  SET_BIT_AR(MOB_FLAGS(&fixture.victim), MOB_GOLEM);
  SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
  fixture.victim.master = ch;
  for (mode = 0; mode < 7; mode++)
  {
    SET_FEAT(ch, FEAT_CONSTRUCT_WOOD_GOLEM, mode == 0 ? 0 : 1);
    GET_OBJ_VAL(corpse, 4) = mode == 1 ? 123 : 0;
    CORPSE_ANIMATION_BLOCKED(corpse) = mode == 2;
    ch->followers = mode == 3 ? &occupied : NULL;
    top_of_mobt = mode == 4 ? 11 : 12;
    GET_CRAFT_MAT(ch, CRAFT_MAT_BONE) = mode == 5 ? 0 : 100;
    for (i = 1; i < NUM_CRAFT_MOTES; i++)
      GET_CRAFT_MOTES(ch, i) = mode == 6 ? 0 : 100;
    newcraft_create(ch, "golem animate corpse");
    if (ch->followers != (mode == 3 ? &occupied : NULL) ||
        domain_event_world_resolve_object(corpse_handle) != corpse || corpse->contains != loot ||
        GET_CRAFT_MAT(ch, CRAFT_MAT_BONE) != (mode == 5 ? 0 : 100) ||
        !is_action_available(ch, atSTANDARD, false))
      return false;
  }
  ch->followers = NULL;
  fixture.victim.master = NULL;
  top_of_mobt = 12;
  GET_CRAFT_MAT(ch, CRAFT_MAT_BONE) = 100;
  for (i = 1; i < NUM_CRAFT_MOTES; i++)
    GET_CRAFT_MOTES(ch, i) = 100;
  SET_ABILITY(ch, ABILITY_ARCANA, 0);
  newcraft_create(ch, "create golem animate corpse");
  if (ch->followers != NULL || GET_CRAFT_MAT(ch, CRAFT_MAT_BONE) != 60 ||
      GET_CRAFT_MOTES(ch, 1) != 94 || corpse->contains != loot ||
      is_action_available(ch, atSTANDARD, false))
    return false;
  clear_char_event_list(ch);
  SET_ABILITY(ch, ABILITY_ARCANA, 100);
  SET_FEAT(ch, FEAT_CONSTRUCT_WOOD_GOLEM, 0);
  SET_FEAT(ch, FEAT_SUMMON_GREATER_UNDEAD, 1);
  GET_CRAFT_MAT(ch, CRAFT_MAT_BONE) = 100;
  for (i = 1; i < NUM_CRAFT_MOTES; i++)
    GET_CRAFT_MOTES(ch, i) = 100;
  newcraft_create(ch, "golem animate corpse");
  pet = ch->followers != NULL ? ch->followers->follower : NULL;
  if (pet == NULL || !IS_PET(pet) || GET_MOB_VNUM(pet) != PET_GOLEM_BONE ||
      GET_REAL_RACE(pet) != RACE_TYPE_CONSTRUCT || GET_DR_MOD(pet) != 3 || pet->carrying != loot ||
      domain_event_world_resolve_object(corpse_handle) != NULL ||
      GET_CRAFT_MAT(ch, CRAFT_MAT_BONE) != 60 || GET_CRAFT_MOTES(ch, 1) != 94)
    return false;
  GET_HIT(pet)--;
  if (!can_repair_golem(ch, pet, &needed, &material) || needed != 4 || material != CRAFT_MAT_BONE)
    return false;
  do_destroygolem(ch, "bone", 0, 0);
  if (MOB_FLAGGED(pet, MOB_NOTDEADYET) || pet->carrying != loot ||
      GET_CRAFT_MAT(ch, CRAFT_MAT_BONE) != 60)
    return false;
  obj_from_char(loot);
  obj_to_room(loot, 0);
  feedback.output = feedback.small_outbuf;
  feedback.bufspace = SMALL_BUFSIZE - 1;
  feedback.character = ch;
  feedback.pProtocol = ProtocolCreate();
  ch->desc = &feedback;
  do_destroygolem(ch, "bone", 0, 0);
  bone_refund_reported = strstr(feedback.output, "20 bone") != NULL;
  ch->desc = NULL;
  ProtocolDestroy(feedback.pProtocol);
  do_destroygolem(ch, "bone", 0, 0);
  if (!bone_refund_reported || GET_CRAFT_MAT(ch, CRAFT_MAT_BONE) != 80 ||
      GET_CRAFT_MOTES(ch, 1) != 94)
    return false;
  extract_pending_chars();
  top_of_mobt = 14;
  CONFIG_SUMMON_LEVEL_11_20_HP = 100;
  for (i = 0; i < 2; i++)
  {
    set_pet_summon_choice(ch, SPELL_PLANAR_ALLY, i == 0 ? "guardian" : "healer");
    mag_summons(15, ch, NULL, SPELL_PLANAR_ALLY, 0, CAST_SPELL);
    pet = ch->followers != NULL ? ch->followers->follower : NULL;
    if (pet == NULL || !IS_PET(pet) || !MOB_FLAGGED(pet, MOB_PLANAR_ALLY) ||
        GET_MOB_VNUM(pet) != (mob_vnum)(PET_CELESTIAL_GUARDIAN + i) ||
        GET_REAL_RACE(pet) != RACE_TYPE_OUTSIDER || GET_GOLD(pet) != 0 ||
        (i == 0 && GET_DR_MOD(pet) != 5) ||
        (i == 1 && (!MOB_KNOWS_SPELL(pet, SPELL_CURE_CRITIC) ||
                    !MOB_KNOWS_SPELL(pet, SPELL_REMOVE_PARALYSIS))))
    {
      snprintf(error, error_size, "authored planar ally %d failed acquisition or role checks", i);
      return false;
    }
    mag_summons(15, ch, NULL, SPELL_PLANAR_ALLY, 0, CAST_SPELL);
    if (ch->followers->follower != pet || ch->followers->next != NULL)
      return false;
    if (cast_spell(ch, NULL, NULL, SPELL_PLANAR_ALLY, 0) != 0)
      return false;
    if (i == 1)
    {
      int cast_index;
      struct descriptor_data inner_feedback = {0};

      ch->player.name = CuMutableString("petcaller");
      inner_feedback.output = inner_feedback.small_outbuf;
      inner_feedback.bufspace = SMALL_BUFSIZE - 1;
      inner_feedback.character = ch;
      inner_feedback.pProtocol = ProtocolCreate();
      ch->desc = &inner_feedback;
      GET_MAX_HIT(ch) = GET_REAL_MAX_HIT(ch) = 200;
      if (complete_cmd_info == NULL)
        create_command_list();
      if (spell_info[SPELL_CURE_CRITIC].name == NULL ||
          spell_info[SPELL_CURE_CRITIC].name == unused_spellname)
        mag_assign_spells();
      if (!npc_can_cast(pet, SPELL_CURE_CRITIC) || npc_can_cast(pet, SPELL_MAGIC_MISSILE))
        return false;
      clear_char_event_list(ch);
      do_order(ch, "healer cast 'cure critic' absent", 0, 0);
      if (pet->mob_specials.known_spell_slots[SPELL_CURE_CRITIC] != 2 ||
          !is_action_available(pet, atSTANDARD, false) ||
          strstr(inner_feedback.output, "find the target") == NULL)
        return false;
      for (cast_index = 0; cast_index < 3; cast_index++)
      {
        clear_char_event_list(ch);
        clear_char_event_list(pet);
        GET_HIT(ch) = 20;
        do_order(ch, "healer cast 'cure critic' petcaller", 0, 0);
        if ((cast_index < 2 && GET_HIT(ch) <= 20) || (cast_index == 2 && GET_HIT(ch) != 20) ||
            pet->mob_specials.known_spell_slots[SPELL_CURE_CRITIC] != MAX(0, 1 - cast_index))
        {
          snprintf(error, error_size, "ordered healer cast %d failed: hp=%d slots=%d: %.300s",
                   cast_index, GET_HIT(ch), pet->mob_specials.known_spell_slots[SPELL_CURE_CRITIC],
                   inner_feedback.output);
          return false;
        }
        if (cast_index < 2 && is_action_available(pet, atSTANDARD, false))
          return false;
      }
      if (npc_can_cast(pet, SPELL_CURE_CRITIC) ||
          strstr(inner_feedback.output, "Your pet cannot cast that spell") == NULL)
        return false;
      clear_char_event_list(ch);
      ch->desc = NULL;
      ProtocolDestroy(inner_feedback.pProtocol);
    }
    extract_char(pet);
    extract_pending_chars();
  }
  top_of_mobt = 17;
  SET_FEAT(ch, FEAT_ANIMATE_DEAD, 3);
  GET_LEVEL(ch) = 9;
  do_animatedead(ch, "mage", 0, 0);
  do_animatedead(ch, "lich", 0, 0);
  if (ch->followers != NULL || daily_uses_remaining(ch, FEAT_ANIMATE_DEAD) != 3)
    return false;
  GET_LEVEL(ch) = 31;
  top_of_mobt = 15;
  do_animatedead(ch, "mage", 0, 0);
  do_animatedead(ch, "lich", 0, 0);
  if (ch->followers != NULL || daily_uses_remaining(ch, FEAT_ANIMATE_DEAD) != 3)
    return false;
  top_of_mobt = 17;
  for (i = 0; i < 2; i++)
  {
    do_animatedead(ch, i == 0 ? "mage" : "lich", 0, 0);
    pet = ch->followers != NULL ? ch->followers->follower : NULL;
    if (pet == NULL || !IS_PET(pet) || !MOB_FLAGGED(pet, MOB_ANIMATED_DEAD) ||
        GET_MOB_VNUM(pet) != (mob_vnum)(PET_SKELETAL_MAGE + i) ||
        GET_REAL_RACE(pet) != RACE_TYPE_UNDEAD || IS_INCORPOREAL(pet) ||
        !MOB_KNOWS_SPELL(pet, SPELL_MAGIC_MISSILE) ||
        !MOB_KNOWS_SPELL(pet, i == 0 ? SPELL_RAY_OF_ENFEEBLEMENT : SPELL_HASTE) ||
        daily_uses_remaining(ch, FEAT_ANIMATE_DEAD) != 2 - i)
    {
      snprintf(error, error_size, "undead spellcaster %d acquisition or role failure", i);
      return false;
    }
    /* A lich cannot fit beside a lesser caster; two liches cannot fit either. */
    do_animatedead(ch, "lich", 0, 0);
    if (ch->followers->follower != pet || ch->followers->next != NULL ||
        daily_uses_remaining(ch, FEAT_ANIMATE_DEAD) != 2 - i)
      return false;
    consume_known_spell_slot(pet, SPELL_MAGIC_MISSILE);
    consume_known_spell_slot(pet, SPELL_MAGIC_MISSILE);
    if (has_known_spell_slot(pet, SPELL_MAGIC_MISSILE))
      return false;
    extract_char(pet);
    extract_pending_chars();
    clear_char_event_list(ch);
    /* Restore only the consumed daily-use count after clearing fixture action events. */
    SET_FEAT(ch, FEAT_ANIMATE_DEAD, 2 - i);
  }
  top_of_mobt = 18;
  mag_summons(15, ch, NULL, SPELL_MISLEAD, 0, CAST_SPELL);
  pet = ch->followers != NULL ? ch->followers->follower : NULL;
  if (pet == NULL || !IS_PET(pet) || !is_illusory_pet(pet) || !IS_INCORPOREAL(pet) ||
      pet_order_check(ch, pet) || pet->pet_behavior != PET_BEHAVIOR_ASSIST ||
      char_has_mud_event(pet, ePURGEMOB) == NULL)
  {
    snprintf(error, error_size, "mislead decoy ownership, orderability, or expiry setup failed");
    return false;
  }
  mag_summons(15, ch, NULL, SPELL_MISLEAD, 0, CAST_SPELL);
  if (ch->followers->follower != pet || ch->followers->next != NULL ||
      cast_spell(ch, ch, NULL, SPELL_MISLEAD, 0) != 0)
    return false;
  pulse += (unsigned long)120 * PASSES_PER_SEC;
  event_test_advance();
  extract_pending_chars();
  if (ch->followers != NULL)
  {
    snprintf(error, error_size, "mislead decoy did not expire");
    return false;
  }
  return true;
}

void Test_gameplay_authored_construct_prototypes_load_and_complete_all_recipes(CuTest *tc)
{
  char error[512] = {0};
  const int legacy[] = {GOLEM_WOOD_SMALL, GOLEM_STONE_SMALL, GOLEM_IRON_SMALL};
  int type, size;
  struct class_spell_assign *assignment;
  int cleric_level = 0, summoner_level = 0;

  if (feat_list[FEAT_ANIMATE_DEAD].name == NULL)
    assign_feats();
  if (class_list[CLASS_CLERIC].name == NULL)
    load_class_list();
  for (assignment = class_list[CLASS_CLERIC].spellassign_list; assignment != NULL;
       assignment = assignment->next)
    if (assignment->spell_num == SPELL_PLANAR_ALLY)
      cleric_level = assignment->level;
  for (assignment = class_list[CLASS_SUMMONER].spellassign_list; assignment != NULL;
       assignment = assignment->next)
    if (assignment->spell_num == SPELL_PLANAR_ALLY)
      summoner_level = assignment->level;
  CuAssertIntEquals(tc, 11, cleric_level);
  CuAssertIntEquals(tc, 16, summoner_level);
  CuAssertIntEquals(tc, MOB_PLANAR_ALLY, summoned_follower_flag(SPELL_PLANAR_ALLY));
  for (type = 0; type < 3; type++)
    for (size = 0; size < 4; size++)
    {
      CuAssertIntEquals(tc, type + 1, get_golem_type_from_vnum(legacy[type] + size));
      CuAssertIntEquals(tc, size, get_golem_size_from_vnum(legacy[type] + size));
    }
  CuAssert(tc, error, spec_test_run_isolated(verify_authored_constructs, error, sizeof(error)));
}

void Test_gameplay_golem_minor_repairs_cost_materials_and_pending_destruction_cannot_pay(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct char_data *ch = &fixture.actor, *golem = &fixture.victim;
  int needed = 0, material = 0, unit_cost;
  bool empty_denied, small_repair, next_increment, pending_denied, no_reward;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(ch), MOB_ISNPC);
  ch->player_specials = &specials;
  golem->master = ch;
  SET_BIT_AR(AFF_FLAGS(golem), AFF_CHARM);
  SET_BIT_AR(MOB_FLAGS(golem), MOB_GOLEM);
  GET_MOB_RNUM(golem) = 0;
  fixture.mobile_index[0].vnum = PET_GOLEM_WOOD_SMALL;
  GET_REAL_MAX_HIT(golem) = 100;
  GET_HIT(golem) = GET_MAX_HIT(golem) - 1;
  unit_cost = get_golem_repair_material_cost(GOLEM_TYPE_WOOD, GOLEM_SIZE_SMALL);
  empty_denied = !can_repair_golem(ch, golem, &needed, &material);
  GET_CRAFT_MAT(ch, CRAFT_MAT_MAPLE_WOOD) = 100;
  small_repair = can_repair_golem(ch, golem, &needed, &material) && needed == unit_cost &&
                 material == CRAFT_MAT_MAPLE_WOOD;
  GET_HIT(golem) = GET_MAX_HIT(golem) * 89 / 100;
  next_increment = can_repair_golem(ch, golem, &needed, &material) && needed == 2 * unit_cost;
  SET_BIT_AR(MOB_FLAGS(golem), MOB_NOTDEADYET);
  pending_denied = !can_repair_golem(ch, golem, &needed, &material);
  do_destroygolem(ch, "victim", 0, 0);
  do_destroygolem(ch, "victim", 0, 0);
  no_reward =
      GET_CRAFT_MAT(ch, CRAFT_MAT_MAPLE_WOOD) == 100 && GET_CRAFT_MAT(ch, CRAFT_MAT_BRONZE) == 0;
  REMOVE_BIT_AR(MOB_FLAGS(golem), MOB_NOTDEADYET);
  golem->master = NULL;
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, empty_denied);
  CuAssertTrue(tc, small_repair);
  CuAssertTrue(tc, next_increment);
  CuAssertTrue(tc, pending_denied);
  CuAssertTrue(tc, no_reward);
}

void Test_gameplay_bonded_recall_preserves_existing_pet_state(CuTest *tc)
{
  const int roles[] = {MOB_C_ANIMAL, MOB_C_FAMILIAR, MOB_C_MOUNT,
                       MOB_C_DRAGON, MOB_SHADOW,     MOB_EIDOLON};
  const int classes[] = {CLASS_DRUID,       CLASS_WIZARD,        CLASS_PALADIN,
                         CLASS_DRAGONRIDER, CLASS_SHADOW_DANCER, CLASS_SUMMONER};
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct follow_type link = {0};
  struct char_data rider;
  struct obj_data *gear;
  struct char_data *pet;
  bool preserved = true, loyal = true, controlled = true, denied_respec, wrong_owner;
  size_t i;

  begin_gameplay_fixture(&f);
  pet = &f.victim;
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  GET_LEVEL(&f.actor) = 10;
  GET_PFILEPOS(&f.actor) = -1;
  GET_PREMADE_BUILD_CLASS(&f.actor) = CLASS_UNDEFINED;
  initialize_test_npc(&rider, "left behind rider", 1);
  GET_MOB_RNUM(pet) = 0;
  pet->master = &f.actor;
  SET_BIT_AR(AFF_FLAGS(pet), AFF_CHARM);
  link.follower = pet;
  f.actor.followers = &link;
  GET_LEVEL(pet) = 7;
  GET_HIT(pet) = 17;
  GET_MOVE(pet) = 19;
  GET_PSP(pet) = 11;
  GET_REAL_MAX_HIT(pet) = 100;
  pet->pet_data_id = 42;
  gear = create_obj();
  obj_to_char(gear, pet);
  for (i = 0; i < sizeof(roles) / sizeof(roles[0]); i++)
  {
    SET_BIT_AR(MOB_FLAGS(pet), roles[i]);
    GET_CLASS(&f.actor) = classes[i];
    GET_LEVEL(&f.actor) = 11;
    CLASS_LEVEL((&f.actor), classes[i]) = 6;
    advance_level(&f.actor, classes[i]);
    char_from_room(pet);
    char_to_room(pet, 1);
    mount_char(&rider, pet);
    SET_FEAT(&f.actor, FEAT_BOON_COMPANION, 1);
    perform_call(&f.actor, roles[i], 30);
    perform_call(&f.actor, roles[i], 30);
    do_unfollow(pet, "", 0, 0);
    do_follow(pet, "self", 0, 0);
    loyal = loyal && pet->master == &f.actor && f.actor.followers == &link &&
            AFF_FLAGGED(pet, AFF_CHARM);
    controlled = controlled && pet_order_check(&f.actor, pet) && !pet_order_check(&rider, pet);
    REMOVE_BIT_AR(AFF_FLAGS(pet), AFF_CHARM);
    controlled = controlled && !pet_order_check(&f.actor, pet);
    SET_BIT_AR(AFF_FLAGS(pet), AFF_CHARM);
    preserved = preserved && IN_ROOM(pet) == 0 && pet->master == &f.actor &&
                f.actor.followers == &link && link.next == NULL && GET_LEVEL(pet) == 7 &&
                GET_HIT(pet) == 17 && GET_MOVE(pet) == 19 && GET_PSP(pet) == 11 &&
                GET_REAL_MAX_HIT(pet) == 100 && pet->pet_data_id == 42 && gear->carried_by == pet &&
                RIDING(&rider) == NULL && RIDDEN_BY(pet) == NULL;
    REMOVE_BIT_AR(MOB_FLAGS(pet), roles[i]);
    CLASS_LEVEL((&f.actor), classes[i]) = 0;
  }
  f.actor.desc = &descriptor;
  descriptor.character = &f.actor;
  do_respec(&f.actor, "wizard", 0, 0);
  denied_respec = GET_LEVEL(&f.actor) == 11 && f.actor.followers == &link &&
                  pet->master == &f.actor && GET_HIT(pet) == 17 && gear->carried_by == pet;
  f.actor.desc = NULL;
  SET_BIT_AR(MOB_FLAGS(pet), MOB_C_FAMILIAR);
  char_from_room(pet);
  char_to_room(pet, 1);
  pet->master = &rider;
  perform_call(&f.actor, MOB_C_FAMILIAR, 30);
  wrong_owner = IN_ROOM(pet) == 1 && pet->master == &rider;
  f.actor.followers = NULL;
  pet->master = NULL;
  extract_obj(gear);
  domain_event_world_forget_character(&f.actor);
  domain_event_world_forget_character(pet);
  end_gameplay_fixture(&f);
  CuAssertTrue(tc, preserved);
  CuAssertTrue(tc, loyal);
  CuAssertTrue(tc, controlled);
  CuAssertTrue(tc, denied_respec);
  CuAssertTrue(tc, wrong_owner);
}

void Test_gameplay_pet_damage_feedback_honors_owner_preferences_and_presence(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct char_data owner;
  struct char_data *pet;
  bool correct = true;
  int illusion, mode;

  begin_gameplay_fixture(&f);
  initialize_test_npc(&owner, "pet owner", NOWHERE);
  REMOVE_BIT_AR(MOB_FLAGS(&owner), MOB_ISNPC);
  owner.player_specials = &specials;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &owner;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  owner.desc = &descriptor;
  char_to_room(&owner, 0);
  pet = &f.actor;
  pet->master = &owner;
  SET_BIT_AR(AFF_FLAGS(pet), AFF_CHARM);
  for (illusion = 0; illusion < 2; illusion++)
  {
    pet->pet_source_spell = illusion ? SPELL_MISLEAD : 0;
    for (mode = 0; mode < 4; mode++)
    {
      char_from_room(&owner);
      char_to_room(&owner, mode == 2 ? 1 : 0);
      GET_POS(&owner) = mode == 3 ? POS_SLEEPING : POS_STANDING;
      if (mode == 0)
        REMOVE_BIT_AR(PRF_FLAGS(&owner), PRF_CHARMIE_COMBATROLL);
      else
        SET_BIT_AR(PRF_FLAGS(&owner), PRF_CHARMIE_COMBATROLL);
      descriptor.output[0] = '\0';
      descriptor.bufptr = 0;
      descriptor.bufspace = SMALL_BUFSIZE - 1;
      GET_HIT(&f.victim) = GET_MAX_HIT(&f.victim) = 1000;
      damage(pet, &f.victim, 7, TYPE_HIT, DAM_FORCE, FALSE);
      correct = correct && GET_HIT(&f.victim) == 993 &&
                ((strstr(descriptor.output, "[7]") != NULL) == (mode == 1));
    }
  }
  pet->master = NULL;
  char_from_room(&owner);
  owner.desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  clear_char_event_list(&f.actor);
  clear_char_event_list(&f.victim);
  domain_event_world_forget_character(&owner);
  end_gameplay_fixture(&f);
  CuAssertTrue(tc, correct);
}

void Test_gameplay_natural_pet_attacks_bypass_only_eligible_damage_reduction(CuTest *tc)
{
  struct gameplay_fixture f;
  struct damage_reduction_type magic = {0}, material = {0}, physical = {0};
  struct char_data *pet, *target;
  struct obj_data *weapon;
  int ordinary, enchanted, evolved, mixed_first, mixed_last, unavoidable;
  int matching_physical, mismatched_physical, saved_damage_types;

  begin_gameplay_fixture(&f);
  pet = &f.actor;
  target = &f.victim;
  magic.amount = 8;
  magic.max_damage = -1;
  magic.bypass_cat[0] = DR_BYPASS_CAT_MAGIC;
  magic.bypass_cat[1] = DR_BYPASS_CAT_UNUSED;
  material.amount = 5;
  material.max_damage = -1;
  material.bypass_cat[0] = DR_BYPASS_CAT_MATERIAL;
  material.bypass_val[0] = MATERIAL_SILVER;
  material.bypass_cat[1] = DR_BYPASS_CAT_UNUSED;
  GET_DR(target) = &magic;
  ordinary = apply_damage_reduction(pet, target, NULL, 20, false);
  SET_BIT_AR(AFF2_FLAGS(pet), AFF2_MAGIC_ATTACKS);
  enchanted = apply_damage_reduction(pet, target, NULL, 20, false);
  REMOVE_BIT_AR(AFF2_FLAGS(pet), AFF2_MAGIC_ATTACKS);
  HAS_REAL_EVOLUTION(pet, EVOLUTION_MAGIC_ATTACKS) = 1;
  evolved = apply_damage_reduction(pet, target, NULL, 20, false);
  magic.next = &material;
  mixed_first = apply_damage_reduction(pet, target, NULL, 20, false);
  magic.next = NULL;
  material.next = &magic;
  GET_DR(target) = &material;
  mixed_last = apply_damage_reduction(pet, target, NULL, 20, false);
  material.bypass_cat[0] = DR_BYPASS_CAT_NONE;
  unavoidable = apply_damage_reduction(pet, target, NULL, 20, false);
  weapon = create_obj();
  GET_OBJ_TYPE(weapon) = ITEM_WEAPON;
  GET_OBJ_VAL(weapon, 0) = 0;
  saved_damage_types = weapon_list[0].damageTypes;
  weapon_list[0].damageTypes = DAMAGE_TYPE_BLUDGEONING;
  physical.amount = 6;
  physical.max_damage = -1;
  physical.bypass_cat[0] = DR_BYPASS_CAT_DAMTYPE;
  physical.bypass_cat[1] = DR_BYPASS_CAT_UNUSED;
  physical.bypass_val[0] = DR_DAMTYPE_BLUDGEONING;
  GET_DR(target) = &physical;
  matching_physical = apply_damage_reduction(pet, target, weapon, 20, false);
  physical.bypass_val[0] = DR_DAMTYPE_SLASHING;
  mismatched_physical = apply_damage_reduction(pet, target, weapon, 20, false);
  weapon_list[0].damageTypes = (ush_int)saved_damage_types;
  extract_obj(weapon);
  GET_DR(target) = NULL;
  end_gameplay_fixture(&f);
  CuAssertIntEquals(tc, 12, ordinary);
  CuAssertIntEquals(tc, 20, enchanted);
  CuAssertIntEquals(tc, 20, evolved);
  CuAssertIntEquals(tc, 15, mixed_first);
  CuAssertIntEquals(tc, 15, mixed_last);
  CuAssertIntEquals(tc, 15, unavoidable);
  CuAssertIntEquals(tc, 20, matching_physical);
  CuAssertIntEquals(tc, 14, mismatched_physical);
}

static void interrupt_juggernaut_arrival(const struct domain_event_context *context, void *data)
{
  const struct domain_character_moved *event = context->payload;
  struct char_data *pet = domain_event_world_resolve_character(event->character);
  bool *interrupted = data;

  if (pet != NULL && pet->pet_source_spell == PSIONIC_ECTOPLASMIC_SHAMBLER)
  {
    *interrupted = true;
    extract_char(pet);
  }
}

void Test_gameplay_juggernaut_failed_publication_retains_daily_use(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct char_data prototype, *pet, *extra, *owner;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  struct domain_event_subscription_config observer = {0};
  struct domain_event_subscription_handle subscription;
  bool interrupted = false, retained, spent, denied;
  int boosted[4] = {0}, ordinary[4] = {0};

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  event_init();
  owner = &f.actor;
  REMOVE_BIT_AR(MOB_FLAGS(owner), MOB_ISNPC);
  owner->player_specials = &specials;
  owner->pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(owner) = -1;
  CLASS_LEVEL(owner, CLASS_PSIONICIST) = 20;
  GET_CHA(owner) = 10; /* one general slot beyond the dedicated summon slot */
  add_char_perk(owner, PERK_PSIONICIST_ASTRAL_JUGGERNAUT, CLASS_PSIONICIST);
  add_char_perk(owner, PERK_PSIONICIST_HARDENED_CONSTRUCTS_I, CLASS_PSIONICIST);
  add_char_perk(owner, PERK_PSIONICIST_HARDENED_CONSTRUCTS_II, CLASS_PSIONICIST);
  f.mobile_index[0].vnum = MOB_ECTOPLASMIC_SHAMBLER;
  initialize_test_npc(&prototype, "shambler", NOWHERE);
  prototype.player.name = CuMutableString("shambler");
  GET_MOB_RNUM(&prototype) = 0;
  GET_REAL_MAX_HIT(&prototype) = GET_REAL_MAX_MOVE(&prototype) = GET_PSP(&prototype) = 100;
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  mob_proto = &prototype;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  observer.type = DOMAIN_EVENT_CHARACTER_MOVED;
  observer.topic.role = DOMAIN_EVENT_TOPIC_DESTINATION;
  observer.topic.entity = domain_event_room_handle(0);
  observer.owner = domain_event_character_handle(owner);
  observer.identity = "test.juggernaut.interrupted-arrival";
  observer.handler = interrupt_juggernaut_arrival;
  observer.handler_context = &interrupted;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &observer, &subscription));
  circle_srandom(421);
  mag_summons(20, owner, NULL, PSIONIC_ECTOPLASMIC_SHAMBLER, 0, CAST_SPELL);
  extract_pending_chars();
  retained = interrupted && owner->followers == NULL && can_use_astral_juggernaut(owner);
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_unsubscribe(domain_event_runtime_bus(), subscription));
  circle_srandom(421);
  mag_summons(20, owner, NULL, PSIONIC_ECTOPLASMIC_SHAMBLER, 0, CAST_SPELL);
  pet = owner->followers != NULL ? owner->followers->follower : NULL;
  spent = pet != NULL && GET_SIZE(pet) == SIZE_LARGE &&
          char_has_mud_event(owner, eASTRAL_JUGGERNAUT_USED) != NULL;
  /* A second ordinary summon takes the general slot; the third is refused. */
  circle_srandom(421);
  mag_summons(20, owner, NULL, PSIONIC_ECTOPLASMIC_SHAMBLER, 0, CAST_SPELL);
  extra = owner->followers != NULL ? owner->followers->follower : NULL;
  denied = pet != NULL && extra != NULL && extra != pet && owner->followers->next != NULL &&
           owner->followers->next->follower == pet && owner->followers->next->next == NULL;
  circle_srandom(421);
  mag_summons(20, owner, NULL, PSIONIC_ECTOPLASMIC_SHAMBLER, 0, CAST_SPELL);
  denied = denied && owner->followers->follower == extra && owner->followers->next->next == NULL;
  if (extra != NULL)
  {
    extract_char(extra);
    extract_pending_chars();
  }
  if (pet != NULL)
  {
    boosted[0] = GET_HITROLL(pet);
    boosted[1] = GET_DAMROLL(pet);
    boosted[2] = GET_AC(pet);
    boosted[3] = GET_MAX_HIT(pet);
    CuAssertIntEquals(tc, 20, GET_HIT(pet) - GET_MAX_HIT(pet));
    CuAssertTrue(tc, AFF2_FLAGGED(pet, AFF2_MAGIC_ATTACKS));
    CuAssertPtrNotNull(tc, GET_DR(pet));
    CuAssertIntEquals(tc, 2, GET_DR(pet)->amount);
    GET_HIT(pet) = 1;
    affect_total(pet);
    affect_total(pet);
    CuAssertIntEquals(tc, boosted[0], GET_HITROLL(pet));
    CuAssertIntEquals(tc, boosted[1], GET_DAMROLL(pet));
    CuAssertIntEquals(tc, boosted[2], GET_AC(pet));
    CuAssertIntEquals(tc, boosted[3], GET_MAX_HIT(pet));
    CuAssertIntEquals(tc, SIZE_LARGE, GET_SIZE(pet));
    CuAssertIntEquals(tc, 1, GET_HIT(pet));
    extract_char(pet);
  }
  extract_pending_chars();
  circle_srandom(421);
  mag_summons(20, owner, NULL, PSIONIC_ECTOPLASMIC_SHAMBLER, 0, CAST_SPELL);
  pet = owner->followers != NULL ? owner->followers->follower : NULL;
  CuAssertPtrNotNull(tc, pet);
  if (pet == NULL)
    return;
  ordinary[0] = GET_HITROLL(pet);
  ordinary[1] = GET_DAMROLL(pet);
  ordinary[2] = GET_AC(pet);
  ordinary[3] = GET_MAX_HIT(pet);
  CuAssertIntEquals(tc, 20, GET_HIT(pet) - GET_MAX_HIT(pet));
  extract_char(pet);
  extract_pending_chars();
  remove_all_perks(owner);
  circle_srandom(421);
  mag_summons(20, owner, NULL, PSIONIC_ECTOPLASMIC_SHAMBLER, 0, CAST_SPELL);
  pet = owner->followers != NULL ? owner->followers->follower : NULL;
  CuAssertPtrNotNull(tc, pet);
  if (pet == NULL)
    return;
  CuAssertIntEquals(tc, GET_AC(pet) + 30, ordinary[2]);
  CuAssertIntEquals(tc, GET_MAX_HIT(pet), GET_HIT(pet));
  extract_char(pet);
  extract_pending_chars();
  clear_char_event_list(owner);
  if (owner->events != NULL)
    free_list(owner->events);
  remove_all_perks(owner);
  domain_event_world_forget_character(owner);
  domain_event_runtime_shutdown();
  event_free_all();
  mob_proto = saved_proto;
  character_list = saved_characters;
  end_gameplay_fixture(&f);
  CuAssertTrue(tc, retained);
  CuAssertTrue(tc, spent);
  CuAssertTrue(tc, denied);
  CuAssertIntEquals(tc, ordinary[0] + 4, boosted[0]);
  CuAssertIntEquals(tc, ordinary[1] + 4, boosted[1]);
  CuAssertIntEquals(tc, ordinary[2] + 40, boosted[2]);
  CuAssertIntEquals(tc, ordinary[3] + 40, boosted[3]);
}

static void verify_nature_summon_scaling(CuTest *tc, int mob_level, int scaling)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct char_data prototype, *pet;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  int base[3], improved[3], recalculated[3];
  int mode, i;
  int saved_scaling[] = {CONFIG_SUMMON_LEVEL_1_10_HIT_DAM,  CONFIG_SUMMON_LEVEL_11_20_HIT_DAM,
                         CONFIG_SUMMON_LEVEL_21_30_HIT_DAM, CONFIG_SUMMON_LEVEL_1_10_AC,
                         CONFIG_SUMMON_LEVEL_11_20_AC,      CONFIG_SUMMON_LEVEL_21_30_AC};

  begin_gameplay_fixture(&f);
  CONFIG_SUMMON_LEVEL_1_10_HIT_DAM = CONFIG_SUMMON_LEVEL_11_20_HIT_DAM =
      CONFIG_SUMMON_LEVEL_21_30_HIT_DAM = scaling;
  CONFIG_SUMMON_LEVEL_1_10_AC = CONFIG_SUMMON_LEVEL_11_20_AC = CONFIG_SUMMON_LEVEL_21_30_AC =
      scaling;
  event_free_all();
  event_init();
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(&f.actor) = -1;
  f.mobile_index[0].vnum = MOB_DIRE_BADGER;
  initialize_test_npc(&prototype, "badger", NOWHERE);
  prototype.player.name = CuMutableString("badger");
  GET_LEVEL(&prototype) = mob_level;
  GET_REAL_HITROLL(&prototype) = GET_HITROLL(&prototype) = 4;
  GET_REAL_DAMROLL(&prototype) = GET_DAMROLL(&prototype) = 6;
  GET_REAL_AC(&prototype) = prototype.points.armor = 100;
  GET_MOB_RNUM(&prototype) = 0;
  GET_REAL_MAX_HIT(&prototype) = GET_REAL_MAX_MOVE(&prototype) = GET_PSP(&prototype) = 100;
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  mob_proto = &prototype;
  for (mode = 0; mode < 2; mode++)
  {
    if (mode == 1)
      add_char_perk(&f.actor, PERK_RANGER_SPELL_FOCUS_CONJURATION_I, CLASS_RANGER);
    circle_srandom(421);
    mag_summons(10, &f.actor, NULL, SPELL_SUMMON_NATURES_ALLY_1, 0, CAST_SPELL);
    pet = f.actor.followers != NULL ? f.actor.followers->follower : NULL;
    CuAssertPtrNotNull(tc, pet);
    if (pet == NULL)
      return;
    if (mode == 0)
    {
      affect_total(pet);
      base[0] = GET_HITROLL(pet);
      base[1] = GET_DAMROLL(pet);
      base[2] = GET_REAL_AC(pet);
    }
    else
    {
      improved[0] = GET_HITROLL(pet);
      improved[1] = GET_DAMROLL(pet);
      improved[2] = GET_REAL_AC(pet);
      GET_HIT(pet) = 1;
      affect_total(pet);
      affect_total(pet);
      recalculated[0] = GET_HITROLL(pet);
      recalculated[1] = GET_DAMROLL(pet);
      recalculated[2] = GET_REAL_AC(pet);
      CuAssertIntEquals(tc, 1, GET_HIT(pet));
    }
    extract_char(pet);
    extract_pending_chars();
    clear_char_event_list(&f.actor);
  }
  remove_all_perks(&f.actor);
  event_free_all();
  domain_event_world_forget_character(&f.actor);
  mob_proto = saved_proto;
  character_list = saved_characters;
  end_gameplay_fixture(&f);
  CONFIG_SUMMON_LEVEL_1_10_HIT_DAM = saved_scaling[0];
  CONFIG_SUMMON_LEVEL_11_20_HIT_DAM = saved_scaling[1];
  CONFIG_SUMMON_LEVEL_21_30_HIT_DAM = saved_scaling[2];
  CONFIG_SUMMON_LEVEL_1_10_AC = saved_scaling[3];
  CONFIG_SUMMON_LEVEL_11_20_AC = saved_scaling[4];
  CONFIG_SUMMON_LEVEL_21_30_AC = saved_scaling[5];
  for (i = 0; i < 3; i++)
  {
    CuAssertIntEquals(tc, base[i] + scaling / 100, improved[i]);
    CuAssertIntEquals(tc, improved[i], recalculated[i]);
  }
}

void Test_gameplay_nature_summon_combat_bonuses_survive_recalculation_without_stacking(CuTest *tc)
{
  int level;

  for (level = 5; level <= 25; level += 10)
  {
    verify_nature_summon_scaling(tc, level, 100);
    verify_nature_summon_scaling(tc, level, 200);
  }
}

void Test_gameplay_alpha_bond_saves_survive_recalculation_without_stacking(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct char_data prototype, *pet;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  int base[3], improved[3], recalculated[3], recalled[3];
  const int saves[] = {SAVING_FORT, SAVING_REFL, SAVING_WILL};
  int mode, i;

  begin_gameplay_fixture(&f);
  event_free_all();
  event_init();
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(&f.actor) = -1;
  GET_ANIMAL_COMPANION(&f.actor) = MOB_DIRE_BADGER;
  f.mobile_index[0].vnum = MOB_DIRE_BADGER;
  initialize_test_npc(&prototype, "badger", NOWHERE);
  prototype.player.name = CuMutableString("badger");
  GET_MOB_RNUM(&prototype) = 0;
  GET_REAL_MAX_HIT(&prototype) = GET_REAL_MAX_MOVE(&prototype) = GET_PSP(&prototype) = 100;
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  mob_proto = &prototype;
  for (mode = 0; mode < 2; mode++)
  {
    if (mode == 1)
      add_char_perk(&f.actor, PERK_RANGER_ALPHA_BOND, CLASS_RANGER);
    circle_srandom(421);
    perform_call(&f.actor, MOB_C_ANIMAL, 10);
    pet = f.actor.followers != NULL ? f.actor.followers->follower : NULL;
    CuAssertPtrNotNull(tc, pet);
    if (pet == NULL)
      return;
    for (i = 0; i < 3; i++)
      if (mode == 0)
        base[i] = GET_SAVE(pet, saves[i]);
      else
        improved[i] = GET_SAVE(pet, saves[i]);
    if (mode == 1)
    {
      affect_total(pet);
      affect_total(pet);
      for (i = 0; i < 3; i++)
        recalculated[i] = GET_SAVE(pet, saves[i]);
      char_from_room(pet);
      char_to_room(pet, 1);
      perform_call(&f.actor, MOB_C_ANIMAL, 20);
      for (i = 0; i < 3; i++)
        recalled[i] = GET_SAVE(pet, saves[i]);
    }
    extract_char(pet);
    extract_pending_chars();
    clear_char_event_list(&f.actor);
  }
  remove_all_perks(&f.actor);
  event_free_all();
  domain_event_world_forget_character(&f.actor);
  mob_proto = saved_proto;
  character_list = saved_characters;
  end_gameplay_fixture(&f);
  for (i = 0; i < 3; i++)
  {
    CuAssertIntEquals(tc, base[i] + 3, improved[i]);
    CuAssertIntEquals(tc, improved[i], recalculated[i]);
    CuAssertIntEquals(tc, improved[i], recalled[i]);
  }
}

static bool verify_authored_lycanthropes(const char *sandbox, char *error, size_t error_size)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct char_data *owner = &fixture.actor, *pet;
  struct obj_data *wand;
  FILE *file;
  char path[PATH_MAX], line[256];
  int i, vnum;

  (void)sandbox;
  begin_gameplay_fixture(&fixture);
  event_free_all();
  event_init();
  mob_proto = calloc(2, sizeof(*mob_proto));
  mob_index = calloc(2, sizeof(*mob_index));
  if (mob_proto == NULL || mob_index == NULL)
    return false;
  snprintf(path, sizeof(path), "%s/data/pet-lycanthropes/195.mob", test_source_root());
  file = fopen(path, "r");
  if (file == NULL)
    return false;
  for (i = 0; i < 2; i++)
  {
    if (!get_line(file, line) || strict_sscanf(line, "#%d", &vnum) != 1 ||
        vnum != PET_LYCAN_WEREWOLF + i)
      return false;
    parse_mobile(file, vnum);
    if (!MOB_FLAGGED(&mob_proto[i], MOB_ROL_LYCANTHROPE_SUMMON))
      return false;
  }
  fclose(file);
  top_of_mobt = 1;
  REMOVE_BIT_AR(MOB_FLAGS(owner), MOB_ISNPC);
  owner->player_specials = &specials;
  owner->pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(owner) = -1;
  GET_LEVEL(owner) = 20;
  SET_ABILITY(owner, ABILITY_USE_MAGIC_DEVICE, 40);
  if (spell_info[SPELL_CALL_LYCANTHROPE].name == NULL ||
      spell_info[SPELL_CALL_LYCANTHROPE].name == unused_spellname)
    mag_assign_spells();
  obj_proto = calloc(1, sizeof(*obj_proto));
  obj_index = calloc(1, sizeof(*obj_index));
  if (obj_proto == NULL || obj_index == NULL)
    return false;
  snprintf(path, sizeof(path), "%s/data/pet-lycanthropes/195.obj", test_source_root());
  file = fopen(path, "r");
  if (file == NULL || !get_line(file, line) || strict_sscanf(line, "#%d", &vnum) != 1 ||
      vnum != PET_LYCAN_CALL_WAND)
    return false;
  parse_object(file, vnum);
  fclose(file);
  top_of_objt = 0;
  wand = read_object(PET_LYCAN_CALL_WAND, VIRTUAL);
  if (wand == NULL || GET_OBJ_TYPE(wand) != ITEM_WAND ||
      GET_OBJ_VAL(wand, 3) != SPELL_CALL_LYCANTHROPE || GET_OBJ_VAL(wand, 2) != 1)
    return false;
  equip_char(owner, wand, WEAR_HOLD_1);
  for (i = 0; i < 2; i++)
    REMOVE_BIT_AR(MOB_FLAGS(&mob_proto[i]), MOB_ROL_LYCANTHROPE_SUMMON);
  do_use(owner, "mooncall self", 0, SCMD_USE);
  if (GET_OBJ_VAL(wand, 2) != 1 || owner->followers != NULL)
    return false;
  for (i = 0; i < 2; i++)
  {
    REMOVE_BIT_AR(MOB_FLAGS(&mob_proto[1 - i]), MOB_ROL_LYCANTHROPE_SUMMON);
    SET_BIT_AR(MOB_FLAGS(&mob_proto[i]), MOB_ROL_LYCANTHROPE_SUMMON);
    GET_OBJ_VAL(wand, 2) = 1;
    do_use(owner, "mooncall self", 0, SCMD_USE);
    pet = owner->followers != NULL ? owner->followers->follower : NULL;
    if (GET_OBJ_VAL(wand, 2) != 0 || pet == NULL || !IS_PET(pet) ||
        GET_MOB_VNUM(pet) != (mob_vnum)(PET_LYCAN_WEREWOLF + i) ||
        GET_RACE(pet) != RACE_TYPE_LYCANTHROPE || !pet_order_check(owner, pet) ||
        pet->pet_source_spell != SPELL_CALL_LYCANTHROPE || GET_GOLD(pet) != 0 ||
        char_has_mud_event(pet, eROL_CALL_LYCANTHROPE_CHARM) == NULL)
    {
      snprintf(error, error_size, "authored lycanthrope %d acquisition failed", i);
      return false;
    }
    GET_OBJ_VAL(wand, 2) = 1;
    do_use(owner, "mooncall self", 0, SCMD_USE);
    if (GET_OBJ_VAL(wand, 2) != 1 || owner->followers->follower != pet ||
        owner->followers->next != NULL)
      return false;
    pulse += (unsigned long)30 * PASSES_PER_SEC;
    event_test_advance();
    extract_pending_chars();
    if (owner->followers != NULL)
      return false;
  }
  return true;
}

void Test_gameplay_authored_lycanthropes_acquire_and_expire(CuTest *tc)
{
  char error[512] = {0};

  CuAssert(tc, error, spec_test_run_isolated(verify_authored_lycanthropes, error, sizeof(error)));
}

void Test_gameplay_lycanthrope_admission_expiry_and_control_break(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct char_data prototype, *pet, *owner;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  struct domain_entity_handle pet_handle;
  unsigned long saved_pulse = pulse;
  bool missing, charmed, owned, denied, resolved;
  int mode;
  unsigned long seed;

  for (mode = 0; mode < 4; mode++)
  {
    begin_gameplay_fixture(&fixture);
    event_free_all();
    event_init();
    owner = &fixture.actor;
    initialize_test_npc(&prototype, "summoned lycanthrope", NOWHERE);
    SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
    GET_MOB_RNUM(&prototype) = 0;
    GET_PSP(&prototype) = GET_REAL_MAX_HIT(&prototype) = GET_REAL_MAX_MOVE(&prototype) = 100;
    mob_proto = &prototype;
    spell_call_lycanthrope(20, owner, NULL, NULL, 0);
    missing = owner->followers == NULL && !can_call_lycanthrope(owner) &&
              cast_spell(owner, owner, NULL, SPELL_CALL_LYCANTHROPE, 0) == 0 &&
              !IS_CASTING(owner) && owner->primary_activity == NULL;
    SET_BIT_AR(MOB_FLAGS(&prototype), MOB_ROL_LYCANTHROPE_SUMMON);
    SET_BIT_AR(AFF_FLAGS(owner), AFF_CHARM);
    spell_call_lycanthrope(20, owner, NULL, NULL, 0);
    charmed = owner->followers == NULL && !can_call_lycanthrope(owner) &&
              cast_spell(owner, owner, NULL, SPELL_CALL_LYCANTHROPE, 0) == 0 &&
              !IS_CASTING(owner) && owner->primary_activity == NULL;
    REMOVE_BIT_AR(AFF_FLAGS(owner), AFF_CHARM);
    spell_call_lycanthrope(20, owner, NULL, NULL, 0);
    pet = owner->followers != NULL ? owner->followers->follower : NULL;
    owned = pet != NULL && IS_PET(pet) && pet->char_specials.is_charmie &&
            pet->pet_source_spell == SPELL_CALL_LYCANTHROPE &&
            char_has_mud_event(pet, eROL_CALL_LYCANTHROPE_CHARM) != NULL;
    spell_call_lycanthrope(20, owner, NULL, NULL, 0);
    denied = pet != NULL && owner->followers->follower == pet && owner->followers->next == NULL &&
             cast_spell(owner, owner, NULL, SPELL_CALL_LYCANTHROPE, 0) == 0 && !IS_CASTING(owner) &&
             owner->primary_activity == NULL;
    resolved = false;
    if (pet != NULL)
    {
      pet_handle = domain_event_character_handle(pet);
      if (mode != 0)
      {
        if (mode == 1)
        {
          char_from_room(pet);
          char_to_room(pet, 1);
        }
        FIGHTING(pet) = &fixture.victim;
        GET_CHA(owner) = mode == 3 ? 30 : 1;
        GET_HIT(owner) = GET_MAX_HIT(owner) = GET_REAL_MAX_HIT(owner) = 10000;
        for (seed = 1; seed < 1000; seed++)
        {
          circle_srandom(seed);
          if (rand_number(1, 20) < 20)
            break;
        }
        circle_srandom(seed);
      }
      pulse += (unsigned long)30 * PASSES_PER_SEC;
      event_test_advance();
      extract_pending_chars();
      pet = domain_event_world_resolve_character(pet_handle);
      if (mode == 0)
        resolved = pet == NULL && owner->followers == NULL;
      else if (mode == 1)
        resolved = pet != NULL && pet->master == NULL && !AFF_FLAGGED(pet, AFF_CHARM) &&
                   owner->followers == NULL && FIGHTING(pet) == NULL &&
                   pet->char_specials.is_charmie && IN_ROOM(pet) == 1;
      else if (mode == 2)
        resolved = pet != NULL && pet->master == NULL && !AFF_FLAGGED(pet, AFF_CHARM) &&
                   owner->followers == NULL && FIGHTING(pet) == owner &&
                   char_has_mud_event(pet, eROL_CALL_LYCANTHROPE_CHARM) == NULL;
      else
        resolved = pet != NULL && pet->master == owner && AFF_FLAGGED(pet, AFF_CHARM) &&
                   FIGHTING(pet) == &fixture.victim &&
                   char_has_mud_event(pet, eROL_CALL_LYCANTHROPE_CHARM) != NULL;
      if (pet != NULL)
        extract_char(pet);
      extract_pending_chars();
    }
    domain_event_world_forget_character(owner);
    event_free_all();
    mob_proto = saved_proto;
    character_list = saved_characters;
    pulse = saved_pulse;
    end_gameplay_fixture(&fixture);
    CuAssertTrue(tc, missing);
    CuAssertTrue(tc, charmed);
    CuAssertTrue(tc, owned);
    CuAssertTrue(tc, denied);
    CuAssertTrue(tc, resolved);
  }
}

void Test_gameplay_mercenary_recruited_hit_points_survive_recalculation(CuTest *tc)
{
  const int classes[] = {CLASS_WARRIOR, CLASS_ROGUE, CLASS_WIZARD};
  const int expected[] = {90, 60, 40};
  struct gameplay_fixture fixture;
  struct char_data *pet;
  int i, pass;

  for (i = 0; i < 3; i++)
  {
    begin_gameplay_fixture(&fixture);
    pet = &fixture.actor;
    pet->master = &fixture.victim;
    SET_BIT_AR(AFF_FLAGS(pet), AFF_CHARM);
    GET_CLASS(pet) = classes[i];
    GET_REAL_CON(pet) = pet->aff_abils.con = 10;
    GET_REAL_MAX_HIT(pet) = GET_MAX_HIT(pet) = 100;
    GET_HIT(pet) = 17;
    CuAssertIntEquals(tc, TRUE, mercenary(pet, pet, 0, ""));
    for (pass = 0; pass < 2; pass++)
    {
      affect_total(pet);
      CuAssertIntEquals(tc, expected[i], GET_REAL_MAX_HIT(pet));
      CuAssertIntEquals(tc, expected[i], GET_MAX_HIT(pet));
      CuAssertIntEquals(tc, 17, GET_HIT(pet));
      CuAssertIntEquals(tc, FALSE, mercenary(pet, pet, 0, ""));
    }
    pet->master = NULL;
    end_gameplay_fixture(&fixture);
  }
}

void Test_gameplay_eidolon_appearance_protects_defender_from_poison_and_disease(CuTest *tc)
{
  const int appearances[] = {EVOLUTION_UNDEAD_APPEARANCE, EVOLUTION_CELESTIAL_APPEARANCE};
  const int levels[] = {1, 6, 7, 11, 12, 20};
  struct gameplay_fixture fixture;
  struct char_data *attacker, *pet;
  int appearance, index, baseline, expected;

  for (appearance = 0; appearance < 2; appearance++)
  {
    for (index = 0; index < 6; index++)
    {
      begin_gameplay_fixture(&fixture);
      attacker = &fixture.actor;
      pet = &fixture.victim;
      GET_REAL_RACE(pet) = RACE_TYPE_OUTSIDER;
      GET_LEVEL(pet) = levels[index];
      baseline = get_poison_save_mod(attacker, pet);
      HAS_REAL_EVOLUTION(pet, appearances[appearance]) = 1;
      expected = levels[index] >= 12 ? 100 : levels[index] >= 7 ? 4 : 2;
      CuAssertIntEquals(tc, baseline + expected, get_poison_save_mod(attacker, pet));
      CuAssertIntEquals(tc, levels[index] < 12, can_poison(pet));
      CuAssertIntEquals(tc, levels[index] < 12, can_disease(pet));
      HAS_REAL_EVOLUTION(pet, appearances[appearance]) = 0;
      HAS_REAL_EVOLUTION(attacker, appearances[appearance]) = 1;
      CuAssertIntEquals(tc, baseline, get_poison_save_mod(attacker, pet));
      CuAssertTrue(tc, can_poison(pet));
      CuAssertTrue(tc, can_disease(pet));
      GET_REAL_RACE(pet) = RACE_TYPE_UNDEAD;
      HAS_REAL_EVOLUTION(pet, appearances[appearance]) = 1;
      CuAssertTrue(tc, !can_poison(pet));
      CuAssertTrue(tc, !can_disease(pet));
      end_gameplay_fixture(&fixture);
    }
  }
}

void Test_gameplay_eidolon_progression_bonuses_survive_recalculation(CuTest *tc)
{
  const int forms[] = {EIDOLON_BASE_FORM_AVIAN, EIDOLON_BASE_FORM_BIPED,
                       EIDOLON_BASE_FORM_QUADRUPED, EIDOLON_BASE_FORM_SERPENTINE,
                       EIDOLON_BASE_FORM_TAURIC};
  const int strength[] = {4, 6, 6, 4, 4};
  const int dexterity[] = {6, 4, 6, 6, 2};
  const int constitution[] = {4, 4, 4, 4, 6};
  struct gameplay_fixture fixture;
  struct player_special_data player_specials;
  struct char_data *owner, *pet;
  int selection, bonus, pass, form;

  for (selection = 0; selection < 20; selection++)
  {
    form = selection / 4;
    begin_gameplay_fixture(&fixture);
    memset(&player_specials, 0, sizeof(player_specials));
    owner = &fixture.actor;
    pet = &fixture.victim;
    REMOVE_BIT_AR(MOB_FLAGS(owner), MOB_ISNPC);
    owner->player_specials = &player_specials;
    GET_EIDOLON_BASE_FORM(owner) = forms[form];
    SET_FEAT(owner, FEAT_GRAND_EIDOLON, (selection & 1) != 0);
    SET_FEAT(owner, FEAT_EPIC_EIDOLON, (selection & 2) != 0);
    bonus = ((selection & 1) ? 2 : 0) + ((selection & 2) ? 4 : 0);
    GET_REAL_INT(pet) = GET_REAL_WIS(pet) = GET_REAL_CHA(pet) = 10;
    GET_REAL_STR(pet) = GET_REAL_DEX(pet) = GET_REAL_CON(pet) = 10;
    GET_HIT(pet) = 17;
    GET_MOVE(pet) = 19;

    assign_eidolon_evolutions(owner, pet, false);
    for (pass = 0; pass < 2; pass++)
    {
      affect_total(pet);
      CuAssertIntEquals(tc, 10 + bonus, GET_INT(pet));
      CuAssertIntEquals(tc, 10 + bonus, GET_WIS(pet));
      CuAssertIntEquals(tc, 10 + bonus, GET_CHA(pet));
      CuAssertIntEquals(tc, 10 + strength[form] + bonus, GET_STR(pet));
      CuAssertIntEquals(tc, 10 + dexterity[form] + bonus, GET_DEX(pet));
      CuAssertIntEquals(tc, 10 + constitution[form] + bonus, GET_CON(pet));
      CuAssertIntEquals(tc, form != 2, HAS_REAL_FEAT(pet, FEAT_IRON_WILL));
      CuAssertIntEquals(tc, form == 1 || form == 2 || form == 4,
                        HAS_REAL_FEAT(pet, FEAT_GREAT_FORTITUDE));
      CuAssertIntEquals(tc, form != 1 && form != 4, HAS_REAL_FEAT(pet, FEAT_LIGHTNING_REFLEXES));
      CuAssertIntEquals(tc, 17, GET_HIT(pet));
      CuAssertIntEquals(tc, 19, GET_MOVE(pet));
    }
    end_gameplay_fixture(&fixture);
  }
}

void Test_gameplay_necromancer_calls_and_recalls_undead_cohort(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct char_data prototype, *owner, *pet;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  MYSQL *saved_connection = conn;
  bool denied, acquired, recalled = false;

  begin_gameplay_fixture(&fixture);
  event_free_all();
  event_init();
  conn = NULL;
  owner = &fixture.actor;
  REMOVE_BIT_AR(MOB_FLAGS(owner), MOB_ISNPC);
  owner->player_specials = &specials;
  owner->player.name = CuMutableString("cohortcaller");
  owner->pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(owner) = -1;
  GET_CLASS(owner) = CLASS_NECROMANCER;
  GET_LEVEL(owner) = CLASS_LEVEL(owner, CLASS_NECROMANCER) = 1;
  do_call(owner, "cohort", 0, 0);
  denied = owner->followers == NULL && char_has_mud_event(owner, eC_EIDOLON) == NULL;
  if (class_list[CLASS_NECROMANCER].name == NULL)
    load_class_list();
  process_class_level_feats(owner, CLASS_NECROMANCER);
  GET_LEVEL(owner) = CLASS_LEVEL(owner, CLASS_NECROMANCER) = 12;
  KNOWS_EVOLUTION(owner, EVOLUTION_UNDEAD_APPEARANCE) = 1;
  GET_EIDOLON_BASE_FORM(owner) = EIDOLON_BASE_FORM_BIPED;
  initialize_test_npc(&prototype, "cohort", NOWHERE);
  prototype.player.name = CuMutableString("cohort");
  GET_MOB_RNUM(&prototype) = 0;
  GET_REAL_RACE(&prototype) = RACE_TYPE_OUTSIDER;
  GET_REAL_MAX_HIT(&prototype) = GET_REAL_MAX_MOVE(&prototype) = GET_PSP(&prototype) = 100;
  fixture.mobile_index[0].vnum = MOB_NUM_EIDOLON;
  mob_proto = &prototype;
  do_call(owner, "cohort", 0, 0);
  pet = owner->followers != NULL ? owner->followers->follower : NULL;
  acquired = pet != NULL && IS_PET(pet) && MOB_FLAGGED(pet, MOB_EIDOLON) && GET_LEVEL(pet) == 12 &&
             HAS_EVOLUTION(pet, EVOLUTION_UNDEAD_APPEARANCE) && !can_poison(pet) &&
             !can_disease(pet) && char_has_mud_event(owner, eC_EIDOLON) != NULL;
  if (pet != NULL)
  {
    GET_HIT(pet) = 17;
    GET_MOVE(pet) = 19;
    char_from_room(pet);
    char_to_room(pet, 1);
    do_call(owner, "cohort", 0, 0);
    do_call(owner, "cohort", 0, 0);
    recalled = owner->followers->follower == pet && owner->followers->next == NULL &&
               IN_ROOM(pet) == IN_ROOM(owner) && GET_HIT(pet) == 17 && GET_MOVE(pet) == 19;
    extract_char(pet);
    extract_pending_chars();
  }
  clear_char_event_list(owner);
  if (owner->events != NULL)
    free_list(owner->events);
  owner->events = NULL;
  domain_event_world_forget_character(owner);
  event_free_all();
  mob_proto = saved_proto;
  character_list = saved_characters;
  conn = saved_connection;
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, denied);
  CuAssertTrue(tc, acquired);
  CuAssertTrue(tc, recalled);
}

void Test_gameplay_dragonrider_calls_every_authored_mount_and_recalls_without_refresh(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials;
  struct char_data prototype, *owner, *pet;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  MYSQL *saved_connection = conn;
  int type;
  bool denied = true, acquired = true, recalled = true;

  if (class_list[CLASS_DRAGONRIDER].name == NULL)
    load_class_list();
  for (type = 1; type < NUM_DRAGON_TYPES; type++)
  {
    memset(&specials, 0, sizeof(specials));
    begin_gameplay_fixture(&fixture);
    event_free_all();
    event_init();
    conn = NULL;
    owner = &fixture.actor;
    REMOVE_BIT_AR(MOB_FLAGS(owner), MOB_ISNPC);
    owner->player_specials = &specials;
    owner->player.name = CuMutableString("dragoncaller");
    owner->pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
    GET_PFILEPOS(owner) = -1;
    GET_CLASS(owner) = CLASS_DRAGONRIDER;
    GET_LEVEL(owner) = CLASS_LEVEL(owner, CLASS_DRAGONRIDER) = 1;
    process_class_level_feats(owner, CLASS_DRAGONRIDER);
    GET_LEVEL(owner) = 10;
    GET_DRAGON_RIDER_DRAGON_TYPE(owner) = type;
    fixture.mobile_index[0].vnum = PET_DRAGON_MOUNT_FIRST + type - 1;
    mob_proto = NULL;
    do_call(owner, "dragon", 0, 0);
    denied =
        denied && owner->followers == NULL && char_has_mud_event(owner, eC_DRAGONMOUNT) == NULL;
    initialize_test_npc(&prototype, "dragon", NOWHERE);
    prototype.player.name = CuMutableString("dragon");
    GET_MOB_RNUM(&prototype) = 0;
    GET_REAL_MAX_HIT(&prototype) = GET_REAL_MAX_MOVE(&prototype) = GET_PSP(&prototype) = 100;
    mob_proto = &prototype;
    do_call(owner, "dragon", 0, 0);
    pet = owner->followers != NULL ? owner->followers->follower : NULL;
    acquired = acquired && pet != NULL && IS_PET(pet) && MOB_FLAGGED(pet, MOB_C_DRAGON) &&
               GET_LEVEL(pet) == 10 &&
               GET_MOB_VNUM(pet) == (mob_vnum)(PET_DRAGON_MOUNT_FIRST + type - 1) &&
               char_has_mud_event(owner, eC_DRAGONMOUNT) != NULL;
    if (pet != NULL)
    {
      GET_HIT(pet) = 17;
      GET_MOVE(pet) = 19;
      GET_PSP(pet) = 11;
      GET_LEVEL(owner) = 20;
      char_from_room(pet);
      char_to_room(pet, 1);
      do_call(owner, "dragon", 0, 0);
      do_call(owner, "dragon", 0, 0);
      recalled = recalled && owner->followers->follower == pet && owner->followers->next == NULL &&
                 IN_ROOM(pet) == IN_ROOM(owner) && GET_LEVEL(pet) == 10 && GET_HIT(pet) == 17 &&
                 GET_MOVE(pet) == 19 && GET_PSP(pet) == 11;
      extract_char(pet);
      extract_pending_chars();
    }
    clear_char_event_list(owner);
    if (owner->events != NULL)
      free_list(owner->events);
    owner->events = NULL;
    domain_event_world_forget_character(owner);
    event_free_all();
    mob_proto = saved_proto;
    character_list = saved_characters;
    conn = saved_connection;
    end_gameplay_fixture(&fixture);
  }
  CuAssertTrue(tc, denied);
  CuAssertTrue(tc, acquired);
  CuAssertTrue(tc, recalled);
}

void Test_gameplay_companion_creation_sets_bond_and_preserves_failed_call_cooldown(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct char_data prototype, *pet;
  struct char_data *saved_prototypes = mob_proto;
  struct char_data *saved_characters = character_list;
  bool failed, bonded, recalled, blocked_corpse = false;
  struct obj_data *corpse;

  begin_gameplay_fixture(&fixture);
  event_free_all();
  event_init();
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player.name = CuMutableString("caller");
  fixture.actor.player_specials = &specials;
  fixture.actor.pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(&fixture.actor) = -1;
  GET_FAMILIAR(&fixture.actor) = MOB_DIRE_BADGER;
  fixture.mobile_index[0].vnum = MOB_DIRE_BADGER;
  mob_proto = NULL;
  perform_call(&fixture.actor, MOB_C_FAMILIAR, 10);
  failed =
      fixture.actor.followers == NULL && char_has_mud_event(&fixture.actor, eC_FAMILIAR) == NULL;
  initialize_test_npc(&prototype, "familiar", NOWHERE);
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  prototype.player.name = CuMutableString("familiar");
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = GET_REAL_MAX_HIT(&prototype) = 100;
  GET_REAL_MAX_MOVE(&prototype) = 100;
  mob_proto = &prototype;
  perform_call(&fixture.actor, MOB_C_FAMILIAR, 10);
  pet = fixture.actor.followers != NULL ? fixture.actor.followers->follower : NULL;
  bonded = pet != NULL && MOB_FLAGGED(pet, MOB_C_FAMILIAR) && IS_PET(pet) && GET_HIT(pet) > 0 &&
           GET_HIT(pet) == GET_MAX_HIT(pet) &&
           char_has_mud_event(&fixture.actor, eC_FAMILIAR) != NULL;
  recalled = false;
  if (pet != NULL)
  {
    char_from_room(pet);
    char_to_room(pet, 1);
    perform_call(&fixture.actor, MOB_C_FAMILIAR, 10);
    recalled = IN_ROOM(pet) == 0 && fixture.actor.followers->next == NULL;
    /* Failed saving must not allow a released called pet to supply another summon. */
    stop_follower(pet);
    raw_kill(pet, &fixture.victim);
    extract_pending_chars();
    corpse = fixture.rooms[0].contents;
    blocked_corpse = corpse != NULL && IS_CORPSE(corpse) && !corpse_can_be_animated(corpse);
    if (corpse != NULL)
      extract_obj(corpse);
  }
  clear_char_event_list(&fixture.actor);
  if (fixture.actor.events != NULL)
    free_list(fixture.actor.events);
  fixture.actor.events = NULL;
  event_free_all();
  character_list = saved_characters;
  mob_proto = saved_prototypes;
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, failed);
  CuAssertTrue(tc, bonded);
  CuAssertTrue(tc, recalled);
  CuAssertTrue(tc, blocked_corpse);
}

void Test_gameplay_familiar_recall_reports_injuries_without_changing_health(CuTest *tc)
{
  const int health[] = {101, 17, 0, -8};
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct follow_type follower = {0};
  struct char_data *owner = &fixture.actor, *pet = &fixture.victim;
  struct char_data *saved_characters = character_list;
  bool preserved = true, reported = true;
  int command;
  byte position;
  size_t i;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(owner), MOB_ISNPC);
  owner->player_specials = &specials;
  descriptor.output = descriptor.small_outbuf;
  descriptor.character = owner;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  owner->desc = &descriptor;
  owner->next = pet;
  pet->next = NULL;
  character_list = owner;
  follower.follower = pet;
  owner->followers = &follower;
  pet->master = owner;
  SET_BIT_AR(AFF_FLAGS(pet), AFF_CHARM);
  SET_BIT_AR(MOB_FLAGS(pet), MOB_C_FAMILIAR);
  GET_REAL_MAX_HIT(pet) = GET_MAX_HIT(pet) = 101;
  for (command = 0; command < 3; command++)
  {
    for (i = 0; i < sizeof(health) / sizeof(health[0]); i++)
    {
      GET_HIT(pet) = health[i];
      GET_POS(pet) = POS_STANDING;
      update_pos(pet);
      position = GET_POS(pet);
      char_from_room(pet);
      char_to_room(pet, 1);
      descriptor.output[0] = '\0';
      descriptor.bufptr = 0;
      descriptor.bufspace = SMALL_BUFSIZE - 1;
      GET_MOVE(owner) = GET_MAX_MOVE(owner) = 1000;
      if (command == 0)
        do_summon(owner, "", 0, 0);
      else if (command == 1)
        perform_call(owner, MOB_C_FAMILIAR, 9);
      else
        char_pets_to_char_loc(owner, false);
      preserved = preserved && IN_ROOM(pet) == IN_ROOM(owner) && GET_HIT(pet) == health[i] &&
                  GET_MAX_HIT(pet) == 101 && GET_POS(pet) == position && pet->master == owner &&
                  owner->followers == &follower && follower.next == NULL;
      reported = reported && ((strstr(descriptor.output, "needs healing") != NULL) ==
                              (command < 2 && health[i] < 101));
      if (command < 2 && health[i] == -8)
        reported = reported && strstr(descriptor.output, "critically wounded (-8/101") != NULL;
      if (command < 2 && health[i] == 17)
        reported = reported && strstr(descriptor.output, "injured (17/101") != NULL;
    }
  }
  owner->followers = NULL;
  pet->master = NULL;
  owner->desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  domain_event_world_forget_character(owner);
  domain_event_world_forget_character(pet);
  character_list = saved_characters;
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, preserved);
  CuAssertTrue(tc, reported);
}

static void verify_item_pet_acquisition(CuTest *tc, bool horn)
{
  struct gameplay_fixture fixture;
  struct char_data prototype, *pet;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  struct obj_data *item;
  struct obj_special_ability ability = {0};
  int kind = horn ? ITEM_SPECAB_HORN_OF_SUMMONING : ITEM_SPECAB_ITEM_SUMMON;
  int failed_uses, acquired_uses, repeated_uses;
  bool acquired;

  begin_gameplay_fixture(&fixture);
  event_free_all();
  event_init();
  initialize_special_abilities();
  item = create_obj();
  ability.value[0] = RETAINER_MOB_VNUM;
  fixture.mobile_index[0].vnum = RETAINER_MOB_VNUM;
  mob_proto = NULL;
  if (horn)
    item_specab_horn_of_summoning(&ability, item, &fixture.actor, NULL, ACTMTD_USE);
  else
    item_specab_item_summon(&ability, item, &fixture.actor, NULL, ACTMTD_USE);
  failed_uses = daily_item_specab_uses_remaining(item, kind);

  initialize_test_npc(&prototype, "summoned follower", NOWHERE);
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  prototype.player.name = CuMutableString("follower");
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = GET_REAL_MAX_HIT(&prototype) = 100;
  GET_REAL_MAX_MOVE(&prototype) = 100;
  mob_proto = &prototype;
  if (horn)
    item_specab_horn_of_summoning(&ability, item, &fixture.actor, NULL, ACTMTD_USE);
  else
    item_specab_item_summon(&ability, item, &fixture.actor, NULL, ACTMTD_USE);
  pet = fixture.actor.followers != NULL ? fixture.actor.followers->follower : NULL;
  acquired = pet != NULL && IS_PET(pet) && IN_ROOM(pet) == 0;
  acquired_uses = daily_item_specab_uses_remaining(item, kind);
  if (horn)
    item_specab_horn_of_summoning(&ability, item, &fixture.actor, NULL, ACTMTD_USE);
  else
    item_specab_item_summon(&ability, item, &fixture.actor, NULL, ACTMTD_USE);
  repeated_uses = daily_item_specab_uses_remaining(item, kind);
  if (pet != NULL)
  {
    extract_char(pet);
    extract_pending_chars();
  }
  extract_obj(item);
  event_free_all();
  mob_proto = saved_proto;
  character_list = saved_characters;
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, acquired);
  CuAssertIntEquals(tc, 2, failed_uses);
  CuAssertIntEquals(tc, 1, acquired_uses);
  CuAssertIntEquals(tc, 1, repeated_uses);
}

void Test_gameplay_summoning_horn_accepts_room_zero_and_charges_only_success(CuTest *tc)
{
  verify_item_pet_acquisition(tc, true);
}

void Test_gameplay_summoning_item_accepts_room_zero_and_charges_only_success(CuTest *tc)
{
  verify_item_pet_acquisition(tc, false);
}

/* An ability can answer to a command word and have none set, as a prototype's
 * or a saved object's seven-number record leaves it. An uttered word passes
 * over it, on a wielded weapon and on worn armor. */
void Test_gameplay_utter_passes_over_an_ability_with_no_command_word(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct obj_special_ability weapon_ability = {0}, armor_ability = {0};
  struct obj_data weapon, armor;
  int activated;

  begin_gameplay_fixture(&fixture);
  initialize_special_abilities();
  clear_object(&weapon);
  clear_object(&armor);
  weapon_ability.ability = WEAPON_SPECAB_VAMPIRIC;
  weapon_ability.activation_method = ACTMTD_COMMAND_WORD;
  weapon.special_abilities = &weapon_ability;
  armor_ability.ability = ARMOR_SPECAB_BLINDING;
  armor_ability.activation_method = ACTMTD_COMMAND_WORD;
  armor.special_abilities = &armor_ability;
  GET_EQ(&fixture.actor, WEAR_WIELD_1) = &weapon;
  GET_EQ(&fixture.actor, WEAR_BODY) = &armor;

  do_utter(&fixture.actor, "drain", 0, 0);
  activated =
      process_weapon_abilities(&weapon, &fixture.actor, NULL, ACTMTD_COMMAND_WORD, "drain") +
      process_armor_abilities(&fixture.actor, NULL, ACTMTD_COMMAND_WORD, "drain");

  GET_EQ(&fixture.actor, WEAR_WIELD_1) = NULL;
  GET_EQ(&fixture.actor, WEAR_BODY) = NULL;
  end_gameplay_fixture(&fixture);
  CuAssertIntEquals(tc, 0, activated);
}

/* A mobile has no bag storage. The bag commands, and put and get into a bag,
 * tell it so and leave what it carries where it is. */
void Test_gameplay_bag_commands_refuse_a_character_without_bags(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct descriptor_data descriptor = {0};
  char output[MAX_STRING_LENGTH] = {'\0'};
  struct obj_data *gem;
  const char *told;
  int refusals = 0;
  bool carried;

  begin_gameplay_fixture(&fixture);
  gem = create_obj();
  gem->name = strdup("gem");
  gem->short_description = strdup("a gem");
  obj_to_char(gem, &fixture.actor);
  descriptor.character = &fixture.actor;
  descriptor.connected = CON_PLAYING;
  descriptor.output = output;
  descriptor.bufspace = sizeof(output) - 1;
  descriptor.pProtocol = ProtocolCreate();
  fixture.actor.desc = &descriptor;

  do_sort(&fixture.actor, "gem bag1", 0, SCMD_SORTTO);
  do_sort(&fixture.actor, "gem bag1", 0, SCMD_SORTFROM);
  do_sort(&fixture.actor, "all bag1", 0, SCMD_SORTFROM);
  do_put(&fixture.actor, "gem bag1", 0, 0);
  do_get(&fixture.actor, "gem bag1", 0, 0);
  do_get(&fixture.actor, "all bag1", 0, 0);
  do_bags(&fixture.actor, "", 0, 0);
  do_bags(&fixture.actor, "1", 0, 0);
  carried = gem->carried_by == &fixture.actor && fixture.actor.carrying == gem;
  for (told = strstr(output, "You have no bags."); told != NULL;
       told = strstr(told + 1, "You have no bags."))
    refusals++;

  fixture.actor.desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  extract_obj(gem);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, carried);
  CuAssertIntEquals(tc, 8, refusals);
}

/* Offline stat must leave neither a room occupant nor a pending extraction,
 * whether the staff member may view the player or is denied. */
void Test_gameplay_stat_file_cleans_up_offline_player(CuTest *tc)
{
  char temporary_directory[] = "/tmp/luminari-stat-fixture-XXXXXX";
  char directory[PATH_MAX], filename[MAX_FILEPATH], name[32], argument[64];
  char output[MAX_STRING_LENGTH] = {'\0'};
  struct gameplay_fixture fixture;
  struct player_index_element index[1] = {0};
  struct player_index_element *saved_table = player_table;
  struct char_data *saved_characters = character_list;
  struct descriptor_data descriptor = {0};
  int saved_top = top_of_p_table, pending_before = pending_extractions_count();
  bool allowed_cleanup, denied_cleanup, shown, denied;
  FILE *file;

  snprintf(name, sizeof(name), "Zzstat%ld", (long)getpid());
  snprintf(argument, sizeof(argument), "file %s", name);
  index[0].name = name;
  index[0].id = 4248;
  index[0].level = 7;
  player_table = index;
  top_of_p_table = 0;
  character_list = NULL;
  CuAssertPtrNotNull(tc, getcwd(directory, sizeof(directory)));
  enter_player_fixture(tc, temporary_directory);
  CuAssertTrue(tc, get_filename(filename, sizeof(filename), PLR_FILE, name));
  file = fopen(filename, "w");
  CuAssertPtrNotNull(tc, file);
  fprintf(file, "Name: %s\nId  : 4248\nLevl: 7\n", name);
  fclose(file);

  begin_gameplay_fixture(&fixture);
  descriptor.character = &fixture.actor;
  descriptor.connected = CON_PLAYING;
  descriptor.output = output;
  descriptor.bufspace = sizeof(output) - 1;
  descriptor.pProtocol = ProtocolCreate();
  fixture.actor.desc = &descriptor;
  GET_LEVEL(&fixture.actor) = LVL_IMPL;
  do_stat(&fixture.actor, argument, 0, 0);
  shown = strstr(output, name) != NULL;
  allowed_cleanup =
      fixture.rooms[0].people == &fixture.actor && pending_extractions_count() == pending_before;

  output[0] = '\0';
  descriptor.bufptr = 0;
  descriptor.bufspace = sizeof(output) - 1;
  GET_LEVEL(&fixture.actor) = 1;
  do_stat(&fixture.actor, argument, 0, 0);
  denied = strstr(output, "Sorry, you can't do that.") != NULL;
  denied_cleanup =
      fixture.rooms[0].people == &fixture.actor && pending_extractions_count() == pending_before;

  fixture.actor.desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  end_gameplay_fixture(&fixture);
  unlink(filename);
  CuAssertIntEquals(tc, 0, leave_player_fixture(directory, temporary_directory));
  player_table = saved_table;
  top_of_p_table = saved_top;
  character_list = saved_characters;
  CuAssertTrue(tc, shown);
  CuAssertTrue(tc, allowed_cleanup);
  CuAssertTrue(tc, denied);
  CuAssertTrue(tc, denied_cleanup);
}

/* A player body built for a staff command, as stat file builds one for a
 * player who is not online, has no bag storage. Extracting it drops nothing
 * and leaves the room as it was. */
void Test_gameplay_extraction_of_a_player_body_without_bags(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct char_data *body;
  struct char_data *saved_characters = character_list;

  begin_gameplay_fixture(&fixture);
  character_list = &fixture.actor;
  fixture.actor.next = &fixture.victim;
  CREATE(body, struct char_data, 1);
  clear_char(body);
  CREATE(body->player_specials, struct player_special_data, 1);
  new_mobile_data(body);
  body->player.name = strdup("Bodiless");
  GET_LEVEL(body) = 10;
  char_to_room(body, 0);
  CuAssertPtrEquals(tc, body, fixture.rooms[0].people);
  CuAssertPtrEquals(tc, NULL, get_char_bag(body, 1));

  extract_char_final(body);

  character_list = saved_characters;
  fixture.actor.next = NULL;
  CuAssertPtrEquals(tc, &fixture.actor, fixture.rooms[0].people);
  CuAssertPtrEquals(tc, NULL, fixture.rooms[0].contents);
  end_gameplay_fixture(&fixture);
}

void Test_gameplay_retainer_call_preserves_cooldown_and_rejects_remote_duplicate(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct char_data prototype, *pet, *ch = &fixture.actor;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  bool failed, acquired, duplicate;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(ch), MOB_ISNPC);
  ch->player_specials = &specials;
  ch->player.name = CuMutableString("squire");
  ch->pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(ch) = -1;
  GET_CHA(ch) = 18;
  SET_FEAT(ch, FEAT_BG_SQUIRE, 1);
  fixture.mobile_index[0].vnum = RETAINER_MOB_VNUM;
  mob_proto = NULL;
  do_retainer(ch, "call", 0, 0);
  failed = ch->followers == NULL && GET_RETAINER_COOLDOWN(ch) == 0;
  initialize_test_npc(&prototype, "retainer", NOWHERE);
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  prototype.player.name = CuMutableString("retainer");
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = GET_REAL_MAX_HIT(&prototype) = 100;
  GET_REAL_MAX_MOVE(&prototype) = 100;
  mob_proto = &prototype;
  do_retainer(ch, "call", 0, 0);
  pet = ch->followers != NULL ? ch->followers->follower : NULL;
  acquired = pet != NULL && IS_PET(pet) && GET_RETAINER_COOLDOWN(ch) == 100;
  duplicate = false;
  if (pet != NULL)
  {
    char_from_room(pet);
    char_to_room(pet, 1);
    GET_RETAINER_COOLDOWN(ch) = 0;
    do_retainer(ch, "call", 0, 0);
    duplicate = ch->followers->follower == pet && ch->followers->next == NULL &&
                GET_RETAINER_COOLDOWN(ch) == 0;
    extract_char(pet);
    extract_pending_chars();
  }
  mob_proto = saved_proto;
  character_list = saved_characters;
  domain_event_world_forget_character(ch);
  domain_event_world_forget_character(&fixture.victim);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, failed);
  CuAssertTrue(tc, acquired);
  CuAssertTrue(tc, duplicate);
}

void Test_gameplay_innate_animation_sets_source_flag_and_retains_failed_use(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct char_data prototype, *pet, *ch = &fixture.actor;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  struct follow_type lesser = {0};
  bool failed, partial_capacity, acquired, duplicate, rejected_choices, lesser_choice;

  begin_gameplay_fixture(&fixture);
  event_free_all();
  event_init();
  if (feat_list[FEAT_ANIMATE_DEAD].name == NULL)
    assign_feats();
  REMOVE_BIT_AR(MOB_FLAGS(ch), MOB_ISNPC);
  ch->player_specials = &specials;
  ch->player.name = CuMutableString("animator");
  ch->pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(ch) = -1;
  GET_LEVEL(ch) = 31;
  SET_FEAT(ch, FEAT_ANIMATE_DEAD, 2);
  fixture.mobile_index[0].vnum = MOB_MUMMY;
  mob_proto = NULL;
  do_animatedead(ch, "", 0, 0);
  failed = ch->followers == NULL && char_has_mud_event(ch, eANIMATEDEAD) == NULL;
  initialize_test_npc(&prototype, "animated mummy", NOWHERE);
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  prototype.player.name = CuMutableString("mummy");
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = GET_REAL_MAX_HIT(&prototype) = 100;
  GET_REAL_MAX_MOVE(&prototype) = 100;
  mob_proto = &prototype;
  /* A mummy needs two points; the one remaining point must not spend a daily use. */
  SET_BIT_AR(MOB_FLAGS(&fixture.victim), MOB_ANIMATED_DEAD);
  SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
  fixture.victim.master = ch;
  lesser.follower = &fixture.victim;
  ch->followers = &lesser;
  do_animatedead(ch, "", 0, 0);
  partial_capacity = ch->followers == &lesser && daily_uses_remaining(ch, FEAT_ANIMATE_DEAD) == 2;
  ch->followers = NULL;
  fixture.victim.master = NULL;
  do_animatedead(ch, "", 0, 0);
  pet = ch->followers != NULL ? ch->followers->follower : NULL;
  acquired = pet != NULL && MOB_FLAGGED(pet, MOB_ANIMATED_DEAD) &&
             daily_uses_remaining(ch, FEAT_ANIMATE_DEAD) == 1;
  do_animatedead(ch, "", 0, 0);
  duplicate = pet != NULL && ch->followers->next == NULL &&
              daily_uses_remaining(ch, FEAT_ANIMATE_DEAD) == 1;
  if (pet != NULL)
  {
    extract_char(pet);
    extract_pending_chars();
  }
  do_animatedead(ch, "dragon", 0, 0);
  do_animatedead(ch, "zombie extra", 0, 0);
  do_animatedead(ch, "ghoul", 0, 0); /* Missing selected prototype. */
  GET_LEVEL(ch) = 9;
  do_animatedead(ch, "mummy", 0, 0);
  rejected_choices = ch->followers == NULL && daily_uses_remaining(ch, FEAT_ANIMATE_DEAD) == 1;
  GET_LEVEL(ch) = 31;
  fixture.mobile_index[0].vnum = MOB_GHOUL;
  ch->followers = &lesser;
  fixture.victim.master = ch;
  do_animatedead(ch, "ghoul", 0, 0);
  pet = ch->followers != &lesser ? ch->followers->follower : NULL;
  lesser_choice = pet != NULL && GET_MOB_VNUM(pet) == MOB_GHOUL && IS_PET(pet) &&
                  pet->char_specials.is_charmie && daily_uses_remaining(ch, FEAT_ANIMATE_DEAD) == 0;
  if (pet != NULL)
  {
    extract_char(pet);
    extract_pending_chars();
  }
  ch->followers = NULL;
  fixture.victim.master = NULL;
  clear_char_event_list(ch);
  if (ch->events != NULL)
    free_list(ch->events);
  ch->events = NULL;
  event_free_all();
  mob_proto = saved_proto;
  character_list = saved_characters;
  domain_event_world_forget_character(ch);
  domain_event_world_forget_character(&fixture.victim);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, failed);
  CuAssertTrue(tc, partial_capacity);
  CuAssertTrue(tc, acquired);
  CuAssertTrue(tc, duplicate);
  CuAssertTrue(tc, rejected_choices);
  CuAssertTrue(tc, lesser_choice);
}

void Test_gameplay_e2e_movement_trail_statistics_follow_live_world(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data player_specials;
  size_t initial_trails;
  size_t final_trails;
  int move_result;

  begin_gameplay_fixture(&fixture);
  memset(&player_specials, 0, sizeof(player_specials));
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &player_specials;
  fixture.actor.player.name = CuMutableString("fixture player");

  initial_trails = count_live_movement_trails();
  move_result = perform_move(&fixture.actor, NORTH, FALSE);
  final_trails = count_live_movement_trails();

  end_gameplay_fixture(&fixture);

  CuAssertIntEquals(tc, 0, (int)initial_trails);
  CuAssertIntEquals(tc, 1, move_result);
  CuAssertIntEquals(tc, 1, (int)final_trails);
}

void Test_gameplay_e2e_npc_movement_does_not_retain_trails(CuTest *tc)
{
  struct gameplay_fixture fixture;
  size_t initial_trails;
  size_t final_trails;
  int move_result;

  begin_gameplay_fixture(&fixture);

  initial_trails = count_live_movement_trails();
  move_result = perform_move(&fixture.actor, NORTH, FALSE);
  final_trails = count_live_movement_trails();

  end_gameplay_fixture(&fixture);

  CuAssertIntEquals(tc, 0, (int)initial_trails);
  CuAssertIntEquals(tc, 1, move_result);
  CuAssertIntEquals(tc, 0, (int)final_trails);
}

void Test_gameplay_e2e_movement_trails_refresh_and_remain_bounded(CuTest *tc)
{
  struct gameplay_fixture fixture;
  const struct trail_data_list *trails;
  struct trail_data *trail;
  char name[32];
  size_t trail_count;
  int i;

  begin_gameplay_fixture(&fixture);

  movement_trail_record_at_room(&fixture.rooms[0], "repeat walker", "human", DIR_NONE, NORTH, 100);
  movement_trail_record_at_room(&fixture.rooms[0], "repeat walker", "human", DIR_NONE, NORTH, 200);
  trails = movement_trails_at_room(&fixture.rooms[0]);
  trail_count = count_live_movement_trails();
  CuAssertIntEquals(tc, 1, (int)trail_count);
  CuAssertPtrNotNull(tc, trails);
  CuAssertIntEquals(tc, 200, (int)trails->head->age);

  for (i = 0; i < TRAIL_MAX_PER_ROOM + 5; i++)
  {
    snprintf(name, sizeof(name), "walker %d", i);
    movement_trail_record_at_room(&fixture.rooms[0], name, "human", DIR_NONE, NORTH, 300 + i);
  }
  trails = movement_trails_at_room(&fixture.rooms[0]);
  trail_count = count_live_movement_trails();
  trail = trails->head;

  CuAssertIntEquals(tc, TRAIL_MAX_PER_ROOM, (int)trail_count);
  CuAssertTrue(tc, trail != NULL);
  CuAssertIntEquals(tc, 300 + TRAIL_MAX_PER_ROOM + 4, (int)trail->age);
  CuAssertTrue(tc, trails->tail != NULL);

  end_gameplay_fixture(&fixture);
}

void Test_gameplay_e2e_command_dispatch_reaches_movement(CuTest *tc)
{
  struct gameplay_fixture fixture;
  bool created_command_list;
  room_rnum destination;
  char command[] = "north";

  begin_gameplay_fixture(&fixture);
  created_command_list = false;
  if (complete_cmd_info == NULL)
  {
    create_command_list();
    created_command_list = true;
  }

  command_interpreter(&fixture.actor, command);
  destination = IN_ROOM(&fixture.actor);

  if (created_command_list)
    free_command_list();
  end_gameplay_fixture(&fixture);

  CuAssertIntEquals(tc, 1, destination);
}

static struct char_data *pet_order_test_owner;
static struct char_data *pet_order_test_other;
static struct char_data *pet_order_test_last;
static int pet_order_test_mode;
static int pet_order_test_dispatches;

/* Exercise callbacks through the real command table and interpreter. */
ACMD_DECL(pet_order_test_command);

ACMD(pet_order_test_command)
{
  pet_order_test_last = ch;
  pet_order_test_dispatches++;
  if (pet_order_test_dispatches != 1)
    return;
  if (pet_order_test_mode == 1)
  {
    extract_char(pet_order_test_other);
    extract_pending_chars();
    pet_order_test_other = NULL;
  }
  else if (pet_order_test_mode == 2)
  {
    char_from_room(pet_order_test_owner);
    char_to_room(pet_order_test_owner, 1);
  }
  else if (pet_order_test_mode == 3)
    REMOVE_BIT_AR(AFF_FLAGS(pet_order_test_other), AFF_CHARM);
}

static void verify_pet_group_orders(CuTest *tc, int mode, int expected)
{
  struct gameplay_fixture fixture;
  struct char_data *saved_characters = character_list;
  struct char_data *saved_prototypes = mob_proto;
  struct char_data prototype;
  struct command_info saved_command;
  bool created_command_list, charged_once, selection = true;
  int command, dispatched, repeated;

  begin_gameplay_fixture(&fixture);
  event_free_all();
  event_init();
  created_command_list = complete_cmd_info == NULL;
  if (created_command_list)
    create_command_list();
  command = find_command("say");
  saved_command = complete_cmd_info[command];
  complete_cmd_info[command].command_pointer = pet_order_test_command;

  fixture.actor.player.name = CuMutableString("owner");
  fixture.victim.player.name = CuMutableString("companion");
  SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
  fixture.victim.master = &fixture.actor;
  pet_order_test_owner = &fixture.actor;
  initialize_test_npc(&prototype, "another companion", NOWHERE);
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  prototype.player.name = CuMutableString("companion");
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = 100; /* Native prototype HP upper bound. */
  GET_REAL_MAX_HIT(&prototype) = 100;
  GET_REAL_MAX_MOVE(&prototype) = 100;
  mob_proto = &prototype;
  pet_order_test_other = read_mobile(0, REAL);
  char_to_room(pet_order_test_other, 0);
  add_follower(pet_order_test_other, &fixture.actor);
  SET_BIT_AR(AFF_FLAGS(pet_order_test_other), AFF_CHARM);
  /* The first pet's command changes a later candidate. */
  fixture.rooms[0].people = &fixture.actor;
  fixture.actor.next_in_room = &fixture.victim;
  fixture.victim.next_in_room = pet_order_test_other;
  pet_order_test_other->next_in_room = NULL;
  pet_order_test_dispatches = 0;
  pet_order_test_mode = mode;

  do_order(&fixture.actor, "followers say ready", 0, 0);
  dispatched = pet_order_test_dispatches;
  charged_once = !is_action_available(&fixture.actor, atSWIFT, FALSE) &&
                 complete_cmd_info[find_command("order")].actions_required == ACTION_SWIFT;
  do_order(&fixture.actor, "followers say again", 0, 0);
  repeated = pet_order_test_dispatches;

  if (mode == 4 || mode == 5)
  {
    pet_order_test_other->pet_data_id = 902;
    clear_char_event_list(&fixture.actor);
    do_order(&fixture.actor, mode == 5 ? "#902 say selected" : "2.companion say selected", 0, 0);
    selection =
        pet_order_test_dispatches == expected + 1 && pet_order_test_last == pet_order_test_other;
    clear_char_event_list(&fixture.actor);
    REMOVE_BIT_AR(AFF_FLAGS(pet_order_test_other), AFF_CHARM);
    do_order(&fixture.actor, mode == 5 ? "#902 say denied" : "2.companion say denied", 0, 0);
    selection = selection && pet_order_test_dispatches == expected + 1 &&
                is_action_available(&fixture.actor, atSWIFT, FALSE);
  }

  if (pet_order_test_other != NULL)
  {
    extract_char(pet_order_test_other);
    extract_pending_chars();
  }
  character_list = saved_characters;
  pet_order_test_other = NULL;
  pet_order_test_last = NULL;
  pet_order_test_owner = NULL;
  fixture.victim.master = NULL;
  clear_char_event_list(&fixture.actor);
  if (fixture.actor.events != NULL)
  {
    free_list(fixture.actor.events);
    fixture.actor.events = NULL;
  }
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  complete_cmd_info[command] = saved_command;
  if (created_command_list)
    free_command_list();
  event_free_all();
  end_gameplay_fixture(&fixture);
  mob_proto = saved_prototypes;

  CuAssertIntEquals(tc, expected, dispatched);
  CuAssertIntEquals(tc, expected, repeated);
  CuAssertTrue(tc, charged_once);
  CuAssertTrue(tc, selection);
}

void Test_gameplay_pet_group_order_uses_one_owner_action(CuTest *tc)
{
  verify_pet_group_orders(tc, 0, 2);
}

void Test_gameplay_pet_shop_unavailable_stock_preserves_payment(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct char_data prototype;
  struct char_data *saved_proto = mob_proto;
  bool created_commands, handled, invalid_index;
  int remaining_gold;

  begin_gameplay_fixture(&fixture);
  created_commands = complete_cmd_info == NULL;
  if (created_commands)
    create_command_list();
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  GET_GOLD(&fixture.actor) = 10000;
  GET_CHA(&fixture.actor) = 10;
  fixture.actor.next_in_room = NULL;
  fixture.rooms[1].people = &fixture.victim;
  IN_ROOM(&fixture.victim) = 1;
  fixture.victim.player.name = CuMutableString("puppy");
  GET_MOB_RNUM(&fixture.victim) = NOBODY;
  initialize_test_npc(&prototype, "puppy", NOWHERE);
  GET_MOB_RNUM(&prototype) = 0;
  mob_proto = &prototype;
  handled = pet_shops(&fixture.actor, NULL, find_command("buy"), "puppy");
  remaining_gold = GET_GOLD(&fixture.actor);
  invalid_index = read_mobile(NOBODY, REAL) == NULL && read_mobile((mob_vnum)-2, REAL) == NULL &&
                  fixture.mobile_index[0].number == 0;
  if (created_commands)
    free_command_list();
  end_gameplay_fixture(&fixture);
  mob_proto = saved_proto;
  CuAssertTrue(tc, handled);
  CuAssertTrue(tc, invalid_index);
  CuAssertIntEquals(tc, 10000, remaining_gold);
}

void Test_gameplay_pet_token_admission_checks_carrier(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct char_data prototype;
  struct char_data *saved_proto = mob_proto;
  struct obj_data token = {0};
  struct index_data object_index = {0};
  struct index_data *saved_obj_index = obj_index;
  obj_rnum saved_top = top_of_objt;
  struct follow_type link = {0};
  bool retained;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  GET_CHA(&fixture.actor) = 10;
  SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
  fixture.victim.master = &fixture.actor;
  link.follower = &fixture.victim;
  fixture.actor.followers = &link;
  initialize_test_npc(&prototype, "puppy", NOWHERE);
  GET_MOB_RNUM(&prototype) = 0;
  mob_proto = &prototype;
  object_index.vnum = fixture.mobile_index[0].vnum;
  obj_index = &object_index;
  top_of_objt = 0;
  GET_OBJ_RNUM(&token) = 0;
  token.carried_by = &fixture.actor;
  /* A callback actor can have capacity while the actual token carrier does not. */
  retained = !bought_pet(&fixture.victim, &token, 0, "") && token.carried_by == &fixture.actor &&
             fixture.mobile_index[0].number == 0;
  fixture.actor.followers = NULL;
  fixture.victim.master = NULL;
  obj_index = saved_obj_index;
  top_of_objt = saved_top;
  mob_proto = saved_proto;
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, retained);
}

static void interrupt_purchased_pet_arrival(const struct domain_event_context *context, void *data)
{
  const struct domain_character_moved *event = context->payload;
  struct char_data *pet = domain_event_world_resolve_character(event->character);
  bool *controlled_arrival = data;

  if (pet != NULL && IS_NPC(pet))
  {
    *controlled_arrival = IS_PET(pet) && pet->char_specials.is_charmie;
    extract_char(pet);
  }
}

static void verify_pet_shop_payment_and_recovery(CuTest *tc, int currency, bool producing)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct account_data account = {0};
  struct char_data prototype, *pet;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  struct index_data object_index = {0}, *saved_obj_index = obj_index;
  obj_rnum saved_top = top_of_objt;
  struct obj_data *token, *stock_token;
  struct obj_data object_prototype = {0}, *saved_object_proto = obj_proto;
  struct domain_entity_handle token_handle;
  struct domain_event_subscription_config observer = {0};
  struct domain_event_subscription_handle subscription;
  bool purchased, owned, retained, controlled_arrival = false;
  struct shop_data shop = {0}, *saved_shops = shop_index;
  int saved_top_shop = top_shop;
  obj_vnum products[] = {NOTHING, NOTHING};
  room_vnum shop_rooms[] = {100, NOWHERE};
  struct follow_type occupied = {0};
  char buy_argument[] = "token";
  int buy_command, paid_balance;
  bool missing_denied, capacity_denied, stock_preserved;

  begin_gameplay_fixture(&fixture);
  domain_event_runtime_shutdown();
  event_free_all();
  event_init();
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  descriptor.character = &fixture.actor;
  descriptor.account = &account;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  fixture.actor.desc = &descriptor;
  account.experience = currency == ITEM_ACCOUNT_EXP ? 10000 : 0;
  fixture.actor.pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(&fixture.actor) = -1;
  GET_CHA(&fixture.actor) = 10;
  GET_REAL_STR(&fixture.actor) = fixture.actor.aff_abils.str = 18;
  GET_REAL_DEX(&fixture.actor) = fixture.actor.aff_abils.dex = 18;
  fixture.actor.player.name = CuMutableString("petbuyer");
  GET_GOLD(&fixture.actor) = currency == 0 ? 10000 : 0;
  GET_QUESTPOINTS(&fixture.actor) = currency == ITEM_QUEST ? 10000 : 0;
  initialize_test_npc(&prototype, "purchased companion", NOWHERE);
  GET_MOB_RNUM(&prototype) = 0;
  GET_REAL_MAX_HIT(&prototype) = GET_REAL_MAX_MOVE(&prototype) = GET_PSP(&prototype) = 100;
  mob_proto = &prototype;
  object_index.vnum = fixture.mobile_index[0].vnum;
  object_index.number = 1;
  object_index.func = bought_pet;
  obj_proto = &object_prototype;
  obj_index = &object_index;
  top_of_objt = 0;
  token = create_obj();
  GET_OBJ_RNUM(token) = 0;
  token->name = strdup("token");
  token->short_description = strdup("a companion token");
  GET_OBJ_TYPE(token) = ITEM_PET;
  GET_OBJ_COST(token) = 1000;
  if (currency == ITEM_QUEST)
    SET_BIT_AR(GET_OBJ_EXTRA(token), ITEM_QUEST);
  else if (currency == ITEM_ACCOUNT_EXP)
    SET_BIT_AR(GET_OBJ_EXTRA(token), ITEM_ACCOUNT_EXP);
  clear_object(&object_prototype);
  GET_OBJ_RNUM(&object_prototype) = 0;
  object_prototype.name = token->name;
  object_prototype.short_description = token->short_description;
  object_prototype.obj_flags = token->obj_flags;
  if (producing)
    products[0] = 0;
  stock_token = token;
  obj_to_char(token, &fixture.victim);
  GET_MOB_RNUM(&fixture.victim) = 0;
  shop.keeper = 0;
  shop.in_room = shop_rooms;
  shop.producing = products;
  shop.profit_buy = 1.0;
  shop.close1 = 24;
  shop.lastsort = 1;
  shop_index = &shop;
  top_shop = 0;
  if (complete_cmd_info == NULL)
    create_command_list();
  buy_command = find_command("buy");
  mob_proto = NULL;
  shop_keeper(&fixture.actor, &fixture.victim, buy_command, buy_argument);
  missing_denied = GET_GOLD(&fixture.actor) == (currency == 0 ? 10000 : 0) &&
                   GET_QUESTPOINTS(&fixture.actor) == (currency == ITEM_QUEST ? 10000 : 0) &&
                   account.experience == (currency == ITEM_ACCOUNT_EXP ? 10000 : 0) &&
                   token->carried_by == &fixture.victim;
  mob_proto = &prototype;
  fixture.victim.master = &fixture.actor;
  SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
  occupied.follower = &fixture.victim;
  fixture.actor.followers = &occupied;
  shop_keeper(&fixture.actor, &fixture.victim, buy_command, buy_argument);
  capacity_denied = GET_GOLD(&fixture.actor) == (currency == 0 ? 10000 : 0) &&
                    GET_QUESTPOINTS(&fixture.actor) == (currency == ITEM_QUEST ? 10000 : 0) &&
                    account.experience == (currency == ITEM_ACCOUNT_EXP ? 10000 : 0) &&
                    token->carried_by == &fixture.victim;
  fixture.actor.followers = NULL;
  fixture.victim.master = NULL;
  REMOVE_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
  token_handle = domain_event_object_handle(token);
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  observer.type = DOMAIN_EVENT_CHARACTER_MOVED;
  observer.topic.role = DOMAIN_EVENT_TOPIC_DESTINATION;
  observer.topic.entity = domain_event_room_handle(0);
  observer.owner = domain_event_character_handle(&fixture.actor);
  observer.identity = "test.pet-purchase.interrupted-arrival";
  observer.handler = interrupt_purchased_pet_arrival;
  observer.handler_context = &controlled_arrival;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &observer, &subscription));
  shop_keeper(&fixture.actor, &fixture.victim, buy_command, buy_argument);
  if (producing)
  {
    token = fixture.actor.carrying;
    token_handle = domain_event_object_handle(token);
  }
  paid_balance = currency == ITEM_ACCOUNT_EXP ? account.experience
                 : currency == ITEM_QUEST     ? GET_QUESTPOINTS(&fixture.actor)
                                              : GET_GOLD(&fixture.actor);
  retained = paid_balance > 0 && paid_balance < 10000;
  extract_pending_chars();
  retained = retained && controlled_arrival && fixture.actor.followers == NULL &&
             domain_event_world_resolve_object(token_handle) == token && token != NULL &&
             token->carried_by == &fixture.actor;
  stock_preserved = !producing || (token != stock_token && fixture.victim.carrying == stock_token &&
                                   stock_token->carried_by == &fixture.victim &&
                                   stock_token->next_content == NULL && object_index.number == 2);
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_unsubscribe(domain_event_runtime_bus(), subscription));
  spec_gateway_object_automatic_activity(token);
  purchased = fixture.actor.followers != NULL &&
              GET_GOLD(&fixture.actor) == (currency == 0 ? paid_balance : 0) &&
              GET_QUESTPOINTS(&fixture.actor) == (currency == ITEM_QUEST ? paid_balance : 0) &&
              account.experience == (currency == ITEM_ACCOUNT_EXP ? paid_balance : 0);
  pet = fixture.actor.followers != NULL ? fixture.actor.followers->follower : NULL;
  owned = pet != NULL && pet->master == &fixture.actor && IS_PET(pet) &&
          pet->char_specials.is_charmie && IN_ROOM(pet) == IN_ROOM(&fixture.actor) &&
          domain_event_world_resolve_object(token_handle) == NULL;
  stock_preserved = stock_preserved && object_index.number == (producing ? 1 : 0) &&
                    (producing || fixture.victim.carrying == NULL);
  if (producing)
    extract_obj(stock_token);
  free(object_prototype.name);
  free(object_prototype.short_description);
  if (pet != NULL)
    extract_char(pet);
  extract_pending_chars();
  domain_event_world_forget_character(&fixture.actor);
  domain_event_runtime_shutdown();
  event_free_all();
  obj_index = saved_obj_index;
  obj_proto = saved_object_proto;
  top_of_objt = saved_top;
  mob_proto = saved_proto;
  character_list = saved_characters;
  shop_index = saved_shops;
  top_shop = saved_top_shop;
  ProtocolDestroy(descriptor.pProtocol);
  fixture.actor.desc = NULL;
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, stock_preserved);
  CuAssertTrue(tc, purchased);
  CuAssertTrue(tc, owned);
  CuAssertTrue(tc, retained);
  CuAssertTrue(tc, missing_denied);
  CuAssertTrue(tc, capacity_denied);
}

void Test_gameplay_pet_purchase_commits_token_and_establishes_summon_ownership(CuTest *tc)
{
  verify_pet_shop_payment_and_recovery(tc, 0, false);
  verify_pet_shop_payment_and_recovery(tc, 0, true);
  verify_pet_shop_payment_and_recovery(tc, ITEM_QUEST, false);
  verify_pet_shop_payment_and_recovery(tc, ITEM_QUEST, true);
  verify_pet_shop_payment_and_recovery(tc, ITEM_ACCOUNT_EXP, false);
  verify_pet_shop_payment_and_recovery(tc, ITEM_ACCOUNT_EXP, true);
}

static void verify_native_summon_batch(CuTest *tc, int spell, int expected, bool selected)
{
  struct gameplay_fixture fixture;
  struct descriptor_data feedback = {0};
  struct char_data prototypes[4], *pet;
  struct index_data indexes[4] = {0};
  struct char_data *saved_proto = mob_proto;
  struct char_data *saved_characters = character_list;
  unsigned long seed;
  int first_count, repeated_count, i, rolled;
  bool staged_cleaned, correct_form = true, full_denied, missing_denied;

  begin_gameplay_fixture(&fixture);
  event_free_all();
  event_init();
  for (i = 0; i < 4; i++)
  {
    initialize_test_npc(&prototypes[i], "summoned creature", NOWHERE);
    prototypes[i].player.name = CuMutableString("summoned creature");
    SET_BIT_AR(MOB_FLAGS(&prototypes[i]), MOB_CUSTOM_MOB_STATS);
    GET_MOB_RNUM(&prototypes[i]) = i;
    GET_PSP(&prototypes[i]) = GET_REAL_MAX_HIT(&prototypes[i]) = GET_REAL_MAX_MOVE(&prototypes[i]) =
        100;
    /* Native spell prototypes: swarm elementals 9412-9415, shambler 9499. */
    indexes[i].vnum = spell == SPELL_ELEMENTAL_SWARM ? PET_SWARM_AIR + i
                      : spell == SPELL_SHAMBLER      ? PET_SHAMBLER + i
                                                     : MOB_FIRE_ELEMENTAL + i;
  }
  mob_proto = prototypes;
  mob_index = indexes;
  top_of_mobt = 3;
  if (selected)
    set_pet_summon_choice(&fixture.actor, spell, "water");
  /* Find a seed yielding the authored maximum after the fail-message roll. */
  for (seed = 1; seed < 1000; seed++)
  {
    circle_srandom(seed);
    (void)rand_number(2, 6);
    if (spell == SPELL_ELEMENTAL_SWARM && !selected)
      (void)rand_number(0, 3);
    rolled = spell == SPELL_ELEMENTAL_SWARM ? dice(2, 4)
             : spell == SPELL_SHAMBLER      ? dice(1, 4) + 2
                                            : rand_number(0, 101) >= 10;
    if (rolled == expected)
      break;
  }
  circle_srandom(seed);
  mag_summons(20, &fixture.actor, NULL, spell, 0, 0);
  first_count = check_npc_followers(&fixture.actor, NPC_MODE_COUNT, 0);
  feedback.output = feedback.small_outbuf;
  feedback.bufspace = SMALL_BUFSIZE - 1;
  feedback.character = &fixture.actor;
  feedback.pProtocol = ProtocolCreate();
  fixture.actor.desc = &feedback;
  full_denied = cast_spell(&fixture.actor, NULL, NULL, spell, 0) == 0 &&
                fixture.actor.primary_activity == NULL &&
                strstr(feedback.output, "control allowance is full") != NULL;
  mag_summons(20, &fixture.actor, NULL, spell, 0, 0);
  repeated_count = check_npc_followers(&fixture.actor, NPC_MODE_COUNT, 0);
  while (fixture.actor.followers != NULL)
  {
    if (selected)
      correct_form = correct_form &&
                     GET_MOB_VNUM(fixture.actor.followers->follower) ==
                         (spell == SPELL_ELEMENTAL_SWARM ? PET_SWARM_WATER : MOB_WATER_ELEMENTAL);
    extract_char(fixture.actor.followers->follower);
    extract_pending_chars();
  }
  top_of_mobt = -1;
  feedback.small_outbuf[0] = '\0';
  feedback.bufptr = 0;
  feedback.bufspace = SMALL_BUFSIZE - 1;
  missing_denied = cast_spell(&fixture.actor, NULL, NULL, spell, 0) == 0 &&
                   fixture.actor.primary_activity == NULL &&
                   strstr(feedback.output, "chosen summon is unavailable") != NULL;
  top_of_mobt = 3;
  fixture.actor.desc = NULL;
  ProtocolDestroy(feedback.pProtocol);
  pet = read_mobile(0, REAL);
  staged_cleaned = pet != NULL && IN_ROOM(pet) == NOWHERE && attach_follower(pet, &fixture.actor);
  if (pet != NULL)
  {
    SET_BIT_AR(AFF_FLAGS(pet), AFF_CHARM);
    extract_char(pet);
    extract_pending_chars();
  }
  staged_cleaned =
      staged_cleaned && fixture.actor.followers == NULL && character_list == saved_characters;
  for (i = 0; i < 4; i++)
    staged_cleaned = staged_cleaned && indexes[i].number == 0;
  domain_event_world_forget_character(&fixture.actor);
  event_free_all();
  end_gameplay_fixture(&fixture);
  mob_proto = saved_proto;
  CuAssertIntEquals(tc, expected, first_count);
  CuAssertIntEquals(tc, expected, repeated_count);
  CuAssertTrue(tc, staged_cleaned);
  CuAssertTrue(tc, correct_form);
  CuAssertTrue(tc, full_denied);
  CuAssertTrue(tc, missing_denied);
}

void Test_gameplay_shambler_cast_preserves_full_batch_and_staged_cleanup(CuTest *tc)
{
  verify_native_summon_batch(tc, SPELL_SHAMBLER, 6, false);
}

void Test_gameplay_elemental_swarm_preserves_full_batch_and_staged_cleanup(CuTest *tc)
{
  verify_native_summon_batch(tc, SPELL_ELEMENTAL_SWARM, 8, false);
  verify_native_summon_batch(tc, SPELL_ELEMENTAL_SWARM, 8, true);
}

void Test_gameplay_geniekind_denials_preserve_existing_benefits(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct affected_type previous;
  struct char_data prototype;
  struct char_data *saved_proto = mob_proto;
  struct follow_type link = {0};
  bool missing_retained, full_retained, missing_cast_denied, full_cast_denied;

  begin_gameplay_fixture(&f);
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.desc = &descriptor;
  descriptor.character = &f.actor;
  initialize_test_npc(&prototype, "genie", NOWHERE);
  mob_proto = &prototype;
  f.mobile_index[0].vnum = MOB_DJINNI_KIND;
  new_affect(&previous);
  previous.spell = SPELL_DJINNI_KIND;
  previous.location = APPLY_SPECIAL;
  previous.duration = 17;
  affect_to_char(&f.actor, &previous);
  set_pet_summon_choice(&f.actor, SPELL_GENIEKIND, "marid");
  missing_cast_denied = cast_spell(&f.actor, NULL, NULL, SPELL_GENIEKIND, 0) == 0;
  spell_geniekind(20, &f.actor, NULL, NULL, CAST_SPELL);
  missing_retained = affected_by_spell(&f.actor, SPELL_DJINNI_KIND) &&
                     !affected_by_spell(&f.actor, SPELL_MARID_KIND) &&
                     f.actor.affected->duration == 17 && f.actor.followers == NULL;
  set_pet_summon_choice(&f.actor, SPELL_GENIEKIND, "djinni");
  link.follower = &f.victim;
  f.actor.followers = &link;
  f.victim.master = &f.actor;
  SET_BIT_AR(AFF_FLAGS(&f.victim), AFF_CHARM);
  SET_BIT_AR(MOB_FLAGS(&f.victim), MOB_GENIEKIND);
  full_cast_denied = cast_spell(&f.actor, NULL, NULL, SPELL_GENIEKIND, 0) == 0;
  spell_geniekind(20, &f.actor, NULL, NULL, CAST_SPELL);
  full_retained = f.actor.affected->duration == 17 && f.actor.followers == &link;
  f.actor.followers = NULL;
  f.victim.master = NULL;
  affect_from_char(&f.actor, SPELL_DJINNI_KIND);
  f.actor.desc = NULL;
  domain_event_world_forget_character(&f.actor);
  end_gameplay_fixture(&f);
  mob_proto = saved_proto;
  CuAssertTrue(tc, missing_cast_denied);
  CuAssertTrue(tc, missing_retained);
  CuAssertTrue(tc, full_cast_denied);
  CuAssertTrue(tc, full_retained);
}

void Test_gameplay_elemental_choices_are_owned_by_each_cast_and_preserve_limits(CuTest *tc)
{
  struct char_data first = {0}, second = {0};
  struct player_special_data specials = {0};
  const int spells_value[] = {SPELL_SUMMON_CREATURE_7,     SPELL_SUMMON_CREATURE_8,
                              SPELL_SUMMON_CREATURE_9,     SPELL_SUMMON_NATURES_ALLY_7,
                              SPELL_SUMMON_NATURES_ALLY_8, SPELL_SUMMON_NATURES_ALLY_9};
  size_t i;

  first.player_specials = &specials;
  for (i = 0; i < sizeof(spells_value) / sizeof(spells_value[0]); i++)
  {
    CuAssertTrue(tc, set_pet_summon_choice(&first, spells_value[i], "air"));
    CuAssertTrue(tc, set_pet_summon_choice(&second, spells_value[i], "earth"));
    CuAssertIntEquals(tc, MOB_AIR_ELEMENTAL, pet_summon_choice_mob(&first, spells_value[i]));
    CuAssertIntEquals(tc, MOB_EARTH_ELEMENTAL, pet_summon_choice_mob(&second, spells_value[i]));
    verify_native_summon_batch(tc, spells_value[i], 1, true);
  }
  CuAssertTrue(tc, set_pet_summon_choice(&first, SPELL_GENIEKIND, "marid"));
  CuAssertTrue(tc, set_pet_summon_choice(&second, SPELL_GENIEKIND, "efreeti"));
  CuAssertIntEquals(tc, MOB_MARID_KIND, pet_summon_choice_mob(&first, SPELL_GENIEKIND));
  CuAssertIntEquals(tc, MOB_EFREETI_KIND, pet_summon_choice_mob(&second, SPELL_GENIEKIND));
  CuAssertTrue(tc, !set_pet_summon_choice(&first, SPELL_GENIEKIND, "not-a-genie"));
  CuAssertIntEquals(tc, NOBODY, pet_summon_choice_mob(&first, SPELL_GENIEKIND));
  set_pet_summon_choice(&first, SPELL_GENIEKIND, "djinni");
  resetCastingData(&first);
  CuAssertIntEquals(tc, NOBODY, pet_summon_choice_mob(&first, SPELL_GENIEKIND));
  CuAssertIntEquals(tc, NOBODY, pet_summon_choice_mob(&second, SPELL_ELEMENTAL_SWARM));
}

void Test_gameplay_dismiss_refuses_gear_and_preserves_pets_after_save_failure(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct obj_data gear = {0};
  struct follow_type link = {0};
  bool gear_retained, failed_save_retained;

  begin_gameplay_fixture(&fixture);
  fixture.victim.player.name = CuMutableString("companion");
  fixture.victim.master = &fixture.actor;
  SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
  fixture.victim.carrying = &gear;
  gear.carried_by = &fixture.victim;
  link.follower = &fixture.victim;
  fixture.actor.followers = &link;
  do_dismiss(&fixture.actor, "companion", 0, 0);
  gear_retained = !MOB_FLAGGED(&fixture.victim, MOB_NOTDEADYET) && fixture.victim.carrying == &gear;
  fixture.victim.carrying = NULL;
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player.name = CuMutableString("owner");
  fixture.actor.player_specials = &specials;
  fixture.actor.pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  fixture.victim.pet_data_id = 901;
  do_dismiss(&fixture.actor, "#901", 0, 0);
  failed_save_retained = !MOB_FLAGGED(&fixture.victim, MOB_NOTDEADYET) &&
                         AFF_FLAGGED(&fixture.victim, AFF_CHARM) &&
                         fixture.victim.master == &fixture.actor;
  fixture.actor.followers = NULL;
  fixture.victim.master = NULL;
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, gear_retained);
  CuAssertTrue(tc, failed_save_retained);
}

static void verify_expiring_pet_assets(CuTest *tc, int mode)
{
  struct gameplay_fixture fixture;
  struct char_data prototype;
  struct char_data *charmie;
  struct char_data *saved_prototypes = mob_proto;
  struct char_data *saved_characters = character_list;
  struct obj_data *carried;
  struct obj_data *equipped, *nested, *object;
  struct domain_entity_handle pet_handle;
  unsigned long saved_pulse = pulse;
  int dropped_count = 0;
  bool assets_dropped;

  begin_gameplay_fixture(&fixture);
  event_free_all();
  event_init();
  initialize_test_npc(&prototype, "dismissed charmie", NOWHERE);
  prototype.player.name = CuMutableString("charmie");
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = 100;
  GET_REAL_MAX_HIT(&prototype) = 100;
  GET_REAL_MAX_MOVE(&prototype) = 100;
  mob_proto = &prototype;
  charmie = read_mobile(0, REAL);
  CuAssertPtrNotNull(tc, charmie);
  char_to_room(charmie, 0);
  pet_handle = domain_event_character_handle(charmie);
  charmie->char_specials.is_charmie = true;
  carried = create_obj();
  equipped = create_obj();
  GET_OBJ_TYPE(carried) = ITEM_CONTAINER;
  nested = create_obj();
  obj_to_obj(nested, carried);
  obj_to_char(carried, charmie);
  equip_char(charmie, equipped, WEAR_NECK_1);

  if (mode == 0)
    extract_char(charmie);
  else
  {
    SET_BIT_AR(MOB_FLAGS(charmie), MOB_C_ANIMAL);
    SET_BIT_AR(AFF_FLAGS(charmie), AFF_CHARM);
    CuAssertTrue(tc, attach_follower(charmie, &fixture.actor));
    char_from_room(&fixture.actor);
    char_to_room(&fixture.actor, 1);
    if (mode == 1)
      attach_mud_event(new_mud_event(ePURGEMOB, charmie, NULL), (long)12 * PASSES_PER_SEC);
    else
      stop_follower(charmie);
    pulse += (unsigned long)12 * PASSES_PER_SEC;
    event_test_advance();
  }
  extract_pending_chars();
  assets_dropped = IN_ROOM(carried) == 0 && carried->carried_by == NULL && IN_ROOM(equipped) == 0 &&
                   equipped->worn_by == NULL && nested->in_obj == carried &&
                   carried->contains == nested && fixture.actor.followers == NULL &&
                   domain_event_world_resolve_character(pet_handle) == NULL;
  for (object = fixture.rooms[0].contents; object != NULL; object = object->next_content)
    dropped_count++;

  extract_obj(carried);
  extract_obj(equipped);
  domain_event_world_forget_character(&fixture.actor);
  event_free_all();
  pulse = saved_pulse;
  character_list = saved_characters;
  mob_proto = saved_prototypes;
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, assets_dropped);
  CuAssertIntEquals(tc, 2, dropped_count);
}

void Test_gameplay_extracting_a_present_charmie_drops_its_assets(CuTest *tc)
{
  int mode;

  for (mode = 0; mode < 3; mode++)
    verify_expiring_pet_assets(tc, mode);
}

void Test_gameplay_pet_group_order_survives_target_extraction(CuTest *tc)
{
  verify_pet_group_orders(tc, 1, 1);
}

void Test_gameplay_pet_group_order_rechecks_owner_location(CuTest *tc)
{
  verify_pet_group_orders(tc, 2, 1);
}

void Test_gameplay_pet_group_order_rechecks_control(CuTest *tc)
{
  verify_pet_group_orders(tc, 3, 1);
}

void Test_gameplay_pet_id_orders_require_a_loyal_target(CuTest *tc)
{
  verify_pet_group_orders(tc, 5, 2);
}

void Test_gameplay_pet_numbered_orders_require_a_loyal_target(CuTest *tc)
{
  verify_pet_group_orders(tc, 4, 2);
}

void Test_gameplay_e2e_cexchange_preserves_hidden_sneaking(CuTest *tc)
{
  struct gameplay_fixture fixture;
  bool created_command_list;
  bool remained_hidden;
  bool remained_sneaking;
  char command[] = "cexchange";

  begin_gameplay_fixture(&fixture);
  created_command_list = false;
  if (complete_cmd_info == NULL)
  {
    create_command_list();
    created_command_list = true;
  }
  SET_BIT_AR(AFF_FLAGS(&fixture.actor), AFF_HIDE);
  SET_BIT_AR(AFF_FLAGS(&fixture.actor), AFF_SNEAK);

  command_interpreter(&fixture.actor, command);
  remained_hidden = AFF_FLAGGED(&fixture.actor, AFF_HIDE);
  remained_sneaking = AFF_FLAGGED(&fixture.actor, AFF_SNEAK);

  if (created_command_list)
    free_command_list();
  end_gameplay_fixture(&fixture);

  CuAssertTrue(tc, remained_hidden);
  CuAssertTrue(tc, remained_sneaking);
}

void Test_gameplay_e2e_winters_war_march_failed_save_slow_expires(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct affected_type forced_failure;
  struct affected_type *effect;
  struct char_data *bard;
  struct char_data *saved_character_list;
  int slow_duration;
  int update;
  bool immunity_absent;
  bool slow_removed;

  begin_gameplay_fixture(&fixture);
  bard = new_char();
  bard->player.name = strdup("winter war march test bard");
  GET_CLASS(bard) = CLASS_BARD;
  CLASS_LEVEL(bard, CLASS_BARD) = 20;
  GET_LEVEL(bard) = 20;
  GET_POS(bard) = POS_STANDING;
  GET_HIT(bard) = 100;
  GET_MAX_HIT(bard) = 100;
  GET_MOVE(bard) = 100;
  GET_MAX_MOVE(bard) = 100;
  IN_ROOM(bard) = 0;
  IS_PERFORMING(bard) = 1;
  GET_ATTACK_QUEUE(bard) = create_attack_queue();
  add_char_perk(bard, PERK_BARD_WINTERS_WAR_MARCH, CLASS_BARD);

  fixture.rooms[0].people = bard;
  bard->next_in_room = &fixture.victim;
  fixture.actor.next_in_room = NULL;
  fixture.victim.next_in_room = NULL;
  GET_HIT(&fixture.victim) = 100000;
  GET_MAX_HIT(&fixture.victim) = 100000;
  GET_POS(&fixture.victim) = POS_SLEEPING;
  FIGHTING(bard) = &fixture.victim;
  FIGHTING(&fixture.victim) = bard;

  new_affect(&forced_failure);
  forced_failure.spell = AFFECT_WIZARD_IRRESISTIBLE_MAGIC;
  forced_failure.duration = 1;
  affect_to_char(bard, &forced_failure);

  test_apply_bard_winters_war_march_verse(bard);

  slow_duration = -1;
  for (effect = fixture.victim.affected; effect; effect = effect->next)
  {
    if (effect->spell == AFFECT_BARD_WINTERS_WAR_MARCH)
      slow_duration = effect->duration;
  }
  immunity_absent = !affected_by_spell(&fixture.victim, AFFECT_BARD_WINTERS_WAR_MARCH_IMMUNITY);

  saved_character_list = character_list;
  fixture.victim.next = NULL;
  character_list = &fixture.victim;
  affected_registry_attach(&fixture.victim);
  for (update = 0; update < 4; update++)
    affect_update_character_one(&fixture.victim);
  slow_removed = !affected_by_spell(&fixture.victim, AFFECT_BARD_WINTERS_WAR_MARCH);
  affected_registry_detach(&fixture.victim);
  character_list = saved_character_list;

  FIGHTING(bard) = NULL;
  FIGHTING(&fixture.victim) = NULL;
  bard->next_in_room = NULL;
  IN_ROOM(bard) = NOWHERE;
  fixture.rooms[0].people = &fixture.actor;
  fixture.actor.next_in_room = &fixture.victim;
  free_attack_queue(GET_ATTACK_QUEUE(bard));
  GET_ATTACK_QUEUE(bard) = NULL;
  free_char(bard);
  end_gameplay_fixture(&fixture);

  CuAssertIntEquals(tc, 3, slow_duration);
  CuAssertTrue(tc, immunity_absent);
  CuAssertTrue(tc, slow_removed);
}

void Test_gameplay_e2e_player_file_round_trip(CuTest *tc)
{
  struct player_index_element fixture_index[1];
  struct player_index_element *saved_player_table;
  struct char_data *source;
  struct char_data *loaded;
  struct char_data *legacy_loaded;
  struct affected_type af;
  int saved_top_of_p_table;
  int load_result;
  int loaded_level;
  int loaded_gold;
  int loaded_mission_cooldown;
  int loaded_race;
  int loaded_boarding;
  int legacy_loaded_boarding;
  int restore_result;
  long loaded_faction_one;
  long loaded_faction_two;
  long loaded_faction_three;
  unsigned long long loaded_merchant_consequence;
  bool loaded_name_matches;
  bool loaded_ambush_preserved;
  bool loaded_supremacy_migrated;
  bool loaded_stones_endurance_preserved;
  bool filename_ready;
  bool legacy_file_ready;
  bool cooldown_checkpoint_written;
  bool cooldown_checkpoint_backdated;
  char temporary_directory[] = "/tmp/luminari-player-fixture-XXXXXX";
  char original_directory[PATH_MAX];
  char filename[MAX_FILEPATH];
  char player_name[32];

  memset(fixture_index, 0, sizeof(fixture_index));
  memset(filename, 0, sizeof(filename));
  CuAssertPtrNotNull(tc, getcwd(original_directory, sizeof(original_directory)));
  enter_player_fixture(tc, temporary_directory);
  source = new_char();
  loaded = new_char();
  legacy_loaded = new_char();
  snprintf(player_name, sizeof(player_name), "Zzct%ld", (long)getpid());

  fixture_index[0].name = player_name;
  fixture_index[0].id = 4242;
  fixture_index[0].level = 7;
  fixture_index[0].last = 0;

  saved_player_table = player_table;
  saved_top_of_p_table = top_of_p_table;
  player_table = fixture_index;
  top_of_p_table = 0;

  source->player.name = strdup(player_name);
  GET_PFILEPOS(source) = 0;
  GET_IDNUM(source) = 4242;
  GET_LEVEL(source) = 7;
  GET_REAL_RACE(source) = RACE_YUAN_TI;
  GET_GOLD(source) = 12345;
  GET_MISSION_COOLDOWN(source) = 10;
  SET_ABILITY(source, ABILITY_BOARDING, 9);
  GET_FACTION_STANDING(source, 1) = 111;
  GET_FACTION_STANDING(source, 2) = -222;
  GET_FACTION_STANDING(source, 3) = 333;
  GET_VESSEL_MERCHANT_CONSEQUENCE(source) = 987654321ULL;
  source->player.time.logon = 0;

  new_affect(&af);
  af.spell = PERK_INQUISITOR_SUPREMACY;
  af.duration = -1;
  af.location = APPLY_WIS;
  af.modifier = 2;
  af.bonus_type = BONUS_TYPE_UNIVERSAL;
  affect_to_char(source, &af);

  new_affect(&af);
  af.spell = ABILITY_AFFECT_STONES_ENDURANCE;
  af.duration = 5;
  affect_to_char(source, &af);

  new_affect(&af);
  af.spell = AFFECT_INQUISITOR_AMBUSH_USED;
  af.duration = 7;
  affect_to_char(source, &af);

  load_result = -1;
  loaded_level = -1;
  loaded_gold = -1;
  loaded_mission_cooldown = -1;
  loaded_race = RACE_UNDEFINED;
  loaded_boarding = -1;
  legacy_loaded_boarding = -1;
  loaded_faction_one = 0;
  loaded_faction_two = 0;
  loaded_faction_three = 0;
  loaded_merchant_consequence = 0;
  loaded_name_matches = false;
  loaded_ambush_preserved = false;
  loaded_supremacy_migrated = false;
  loaded_stones_endurance_preserved = false;
  legacy_file_ready = false;
  cooldown_checkpoint_written = false;
  cooldown_checkpoint_backdated = false;

  filename_ready = get_filename(filename, sizeof(filename), PLR_FILE, player_name);
  if (filename_ready)
  {
    save_char(source, TRUE);
    cooldown_checkpoint_written = player_file_has_cooldown_checkpoint(filename);
    cooldown_checkpoint_backdated =
        rewrite_player_cooldown_checkpoint(filename, (int64_t)time(NULL) - 120);
    if (cooldown_checkpoint_backdated)
      load_result = load_char(player_name, loaded);
    if (load_result >= 0)
    {
      loaded_level = GET_LEVEL(loaded);
      loaded_gold = GET_GOLD(loaded);
      loaded_mission_cooldown = GET_MISSION_COOLDOWN(loaded);
      loaded_race = GET_REAL_RACE(loaded);
      loaded_boarding = GET_ABILITY(loaded, ABILITY_BOARDING);
      loaded_faction_one = GET_FACTION_STANDING(loaded, 1);
      loaded_faction_two = GET_FACTION_STANDING(loaded, 2);
      loaded_faction_three = GET_FACTION_STANDING(loaded, 3);
      loaded_merchant_consequence = GET_VESSEL_MERCHANT_CONSEQUENCE(loaded);
      loaded_name_matches = GET_NAME(loaded) != NULL && strcmp(GET_NAME(loaded), player_name) == 0;
      loaded_ambush_preserved = affected_by_spell(loaded, AFFECT_INQUISITOR_AMBUSH_USED) &&
                                !affected_by_spell(loaded, AFFECT_PSIONICIST_PSYCHIC_SUNDERING);
      loaded_supremacy_migrated = affected_by_spell(loaded, AFFECT_INQUISITOR_SUPREMACY) &&
                                  !affected_by_spell(loaded, PERK_INQUISITOR_SUPREMACY);
      loaded_stones_endurance_preserved =
          affected_by_spell(loaded, ABILITY_AFFECT_STONES_ENDURANCE) &&
          !affected_by_spell(loaded, AFFECT_ALCHEMIST_DISCOVERY_EXTRACTION);
    }
    legacy_file_ready = remove_boarding_ability_version(filename);
    if (legacy_file_ready && load_char(player_name, legacy_loaded) >= 0)
      legacy_loaded_boarding = GET_ABILITY(legacy_loaded, ABILITY_BOARDING);
    unlink(filename);
  }

  restore_result = leave_player_fixture(original_directory, temporary_directory);

  free_char(loaded);
  free_char(legacy_loaded);
  free_char(source);
  player_table = saved_player_table;
  top_of_p_table = saved_top_of_p_table;

  CuAssertIntEquals(tc, 0, restore_result);
  CuAssertTrue(tc, filename_ready);
  CuAssertTrue(tc, cooldown_checkpoint_written);
  CuAssertTrue(tc, cooldown_checkpoint_backdated);
  CuAssertTrue(tc, load_result >= 0);
  CuAssertTrue(tc, loaded_name_matches);
  CuAssertIntEquals(tc, 7, loaded_level);
  CuAssertIntEquals(tc, 12345, loaded_gold);
  CuAssertIntEquals(tc, 0, loaded_mission_cooldown);
  CuAssertIntEquals(tc, RACE_YUAN_TI, loaded_race);
  CuAssertIntEquals(tc, 9, loaded_boarding);
  CuAssertTrue(tc, legacy_file_ready);
  CuAssertIntEquals(tc, 0, legacy_loaded_boarding);
  CuAssertTrue(tc, loaded_faction_one == 111);
  CuAssertTrue(tc, loaded_faction_two == -222);
  CuAssertTrue(tc, loaded_faction_three == 333);
  CuAssertTrue(tc, loaded_merchant_consequence == 987654321ULL);
  CuAssertTrue(tc, loaded_ambush_preserved);
  CuAssertTrue(tc, loaded_supremacy_migrated);
  CuAssertTrue(tc, loaded_stones_endurance_preserved);
}

void Test_gameplay_e2e_late_psychic_sundering_migrates_from_legacy_affects(CuTest *tc)
{
  struct player_index_element fixture_index[1];
  struct player_index_element *saved_player_table;
  struct affected_type af;
  struct affected_type *loaded_affect;
  struct char_data *loaded;
  struct char_data *source;
  int load_result;
  int loaded_duration;
  int loaded_reduction;
  int restore_result;
  int saved_top_of_p_table;
  bool filename_ready;
  bool legacy_file_ready;
  bool migrated;
  bool save_result;
  char temporary_directory[] = "/tmp/luminari-player-fixture-XXXXXX";
  char filename[MAX_FILEPATH];
  char original_directory[PATH_MAX];
  char player_name[32];

  memset(fixture_index, 0, sizeof(fixture_index));
  memset(filename, 0, sizeof(filename));
  CuAssertPtrNotNull(tc, getcwd(original_directory, sizeof(original_directory)));
  enter_player_fixture(tc, temporary_directory);
  source = new_char();
  loaded = new_char();
  snprintf(player_name, sizeof(player_name), "Zzps%ld", (long)getpid());

  fixture_index[0].name = player_name;
  fixture_index[0].id = 4243;
  fixture_index[0].level = 7;
  fixture_index[0].last = 0;

  saved_player_table = player_table;
  saved_top_of_p_table = top_of_p_table;
  player_table = fixture_index;
  top_of_p_table = 0;

  source->player.name = strdup(player_name);
  GET_PFILEPOS(source) = 0;
  GET_IDNUM(source) = 4243;
  GET_LEVEL(source) = 7;
  source->player.time.logon = 0;

  new_affect(&af);
  af.spell = AFFECT_PSIONICIST_PSYCHIC_SUNDERING;
  af.location = APPLY_NONE;
  af.modifier = 0;
  af.duration = 5;
  affect_to_char(source, &af);

  legacy_file_ready = false;
  save_result = false;
  load_result = -1;
  loaded_duration = -1;
  loaded_reduction = 0;
  migrated = false;

  filename_ready = get_filename(filename, sizeof(filename), PLR_FILE, player_name);
  if (filename_ready)
  {
    save_result = save_char_checked(source, TRUE);
    if (save_result)
      legacy_file_ready = rewrite_psychic_sundering_as_legacy(filename);
    if (legacy_file_ready)
    {
      load_result = load_char(player_name, loaded);
      if (load_result >= 0)
      {
        migrated = affected_by_spell(loaded, AFFECT_PSIONICIST_PSYCHIC_SUNDERING) &&
                   !affected_by_spell(loaded, AFFECT_INQUISITOR_AMBUSH_USED);
        for (loaded_affect = loaded->affected; loaded_affect; loaded_affect = loaded_affect->next)
        {
          if (loaded_affect->spell == AFFECT_PSIONICIST_PSYCHIC_SUNDERING)
          {
            loaded_duration = loaded_affect->duration;
            break;
          }
        }
        loaded_reduction =
            compute_damtype_reduction(loaded, DAM_RESERVED_DBC, NULL, TYPE_UNDEFINED);
      }
    }
    unlink(filename);
  }

  restore_result = leave_player_fixture(original_directory, temporary_directory);

  free_char(loaded);
  free_char(source);
  player_table = saved_player_table;
  top_of_p_table = saved_top_of_p_table;

  CuAssertIntEquals(tc, 0, restore_result);
  CuAssertTrue(tc, filename_ready);
  CuAssertTrue(tc, save_result);
  CuAssertTrue(tc, legacy_file_ready);
  CuAssertTrue(tc, load_result >= 0);
  CuAssertTrue(tc, migrated);
  CuAssertIntEquals(tc, 5, loaded_duration);
  CuAssertIntEquals(tc, -10, loaded_reduction);
}

void Test_gameplay_e2e_dg_trigger_parse_and_execute(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct index_data **saved_trig_index;
  struct trig_data *saved_trigger_list;
  struct index_data *prototype_index;
  struct cmdlist_element *commands;
  struct cmdlist_element *next_command;
  struct trig_var_data *variable;
  int saved_top_of_trigt;
  int trigger_result;
  bool parsed;
  bool result_matches;
  FILE *trigger_file;

  begin_gameplay_fixture(&fixture);
  saved_trig_index = trig_index;
  saved_top_of_trigt = top_of_trigt;
  saved_trigger_list = trigger_list;
  trig_index = (struct index_data **)calloc(1, sizeof(*trig_index));
  top_of_trigt = 0;
  trigger_file = tmpfile();
  parsed = false;
  result_matches = false;
  trigger_result = 0;

  if (trig_index != NULL && trigger_file != NULL)
  {
    fprintf(trigger_file, "End-to-end command trigger~\n");
    fprintf(trigger_file, "2 c 100\n");
    fprintf(trigger_file, "probe~\n");
    fprintf(trigger_file, "set result 42\n");
    fprintf(trigger_file, "global result\n");
    fprintf(trigger_file, "~\n");
    CuAssertTrue(tc, rewind_stream(trigger_file));

    parse_trigger(trigger_file, 9000);
    parsed = top_of_trigt == 1 && trig_index[0] != NULL;
    if (parsed)
    {
      fixture.rooms[0].script = calloc(1, sizeof(*fixture.rooms[0].script));
      if (fixture.rooms[0].script != NULL)
      {
        add_trigger(fixture.rooms[0].script, read_trigger(0), -1);
        trigger_result =
            command_wtrigger(&fixture.actor, CuMutableString("probe"), CuMutableString(""));
        for (variable = fixture.rooms[0].script->global_vars; variable != NULL;
             variable = variable->next)
        {
          if (strcmp(variable->name, "result") == 0 && strcmp(variable->value, "42") == 0)
          {
            result_matches = true;
            break;
          }
        }
        extract_script(&fixture.rooms[0].script);
      }
    }
  }

  if (trigger_file != NULL)
    fclose(trigger_file);

  prototype_index = parsed ? trig_index[0] : NULL;
  if (prototype_index != NULL)
  {
    commands = ((struct trig_data *)prototype_index->proto)->cmdlist;
    free_trigger((struct trig_data *)prototype_index->proto);
    while (commands != NULL)
    {
      next_command = commands->next;
      free(commands->cmd);
      free(commands);
      commands = next_command;
    }
    free(prototype_index);
  }
  free((void *)trig_index);
  trig_index = saved_trig_index;
  top_of_trigt = saved_top_of_trigt;
  trigger_list = saved_trigger_list;
  end_gameplay_fixture(&fixture);

  CuAssertTrue(tc, parsed);
  CuAssertIntEquals(tc, 1, trigger_result);
  CuAssertTrue(tc, result_matches);
}

void Test_gameplay_e2e_mob_path_handles_already_at_destination(CuTest *tc)
{
  struct gameplay_fixture fixture;
  bool moved_on_path;

  begin_gameplay_fixture(&fixture);
  PATH_SIZE(&fixture.actor) = 1;
  PATH_INDEX(&fixture.actor) = 0;
  PATH_DELAY(&fixture.actor) = 0;
  PATH_RESET(&fixture.actor) = 0;
  GET_PATH(&fixture.actor, 0) = fixture.rooms[0].number;

  moved_on_path = move_on_path(&fixture.actor);

  CuAssertTrue(tc, moved_on_path);
  CuAssertIntEquals(tc, 1, PATH_INDEX(&fixture.actor));
  CuAssertIntEquals(tc, 0, IN_ROOM(&fixture.actor));
  end_gameplay_fixture(&fixture);
}

void Test_gameplay_e2e_damage_trigger_overrides_damage(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct index_data **saved_trig_index;
  struct trig_data *saved_trigger_list;
  struct index_data *prototype_index;
  struct cmdlist_element *commands;
  struct cmdlist_element *next_command;
  int saved_top_of_trigt;
  int damage_result;
  int remaining_hit_points;
  bool parsed;
  bool attachment_found;
  char line[MAX_INPUT_LENGTH];
  char mobile_path[PATH_MAX];
  char trigger_path[PATH_MAX];
  FILE *mobile_file;
  FILE *trigger_file;

  begin_gameplay_fixture(&fixture);
  saved_trig_index = trig_index;
  saved_top_of_trigt = top_of_trigt;
  saved_trigger_list = trigger_list;
  trig_index = (struct index_data **)calloc(1, sizeof(*trig_index));
  top_of_trigt = 0;
  trigger_file = NULL;
  mobile_file = NULL;
  parsed = false;
  attachment_found = false;
  damage_result = -1;
  remaining_hit_points = GET_HIT(&fixture.victim);

  if (trig_index != NULL &&
      snprintf(trigger_path, sizeof(trigger_path), "%s/lib/world/minimal/0.trg",
               test_source_root()) < (int)sizeof(trigger_path) &&
      snprintf(mobile_path, sizeof(mobile_path), "%s/lib/world/minimal/0.mob", test_source_root()) <
          (int)sizeof(mobile_path))
  {
    trigger_file = fopen(trigger_path, "r");
    mobile_file = fopen(mobile_path, "r");
    if (trigger_file != NULL && get_line(trigger_file, line) && strcmp(line, "#1") == 0)
    {
      parse_trigger(trigger_file, 1);
      parsed = top_of_trigt == 1 && trig_index[0] != NULL &&
               IS_SET(GET_TRIG_TYPE((struct trig_data *)trig_index[0]->proto), MTRIG_DAMAGE);
    }
    while (mobile_file != NULL && get_line(mobile_file, line))
      if (strcmp(line, "T 1") == 0)
        attachment_found = true;

    if (parsed)
    {
      fixture.victim.script = calloc(1, sizeof(*fixture.victim.script));
      if (fixture.victim.script != NULL)
      {
        add_trigger(fixture.victim.script, read_trigger(0), -1);
        FIGHTING(&fixture.actor) = &fixture.victim;
        FIGHTING(&fixture.victim) = &fixture.actor;
        damage_result = damage(&fixture.actor, &fixture.victim, 40, TYPE_HIT, DAM_BLUDGEON, FALSE);
        remaining_hit_points = GET_HIT(&fixture.victim);
        extract_script(&fixture.victim.script);
      }
    }
  }

  if (GET_ID(&fixture.actor) != 0)
    remove_from_lookup_table(GET_ID(&fixture.actor));
  if (GET_ID(&fixture.victim) != 0)
    remove_from_lookup_table(GET_ID(&fixture.victim));
  if (trigger_file != NULL)
    fclose(trigger_file);
  if (mobile_file != NULL)
    fclose(mobile_file);

  prototype_index = parsed ? trig_index[0] : NULL;
  if (prototype_index != NULL)
  {
    commands = ((struct trig_data *)prototype_index->proto)->cmdlist;
    free_trigger((struct trig_data *)prototype_index->proto);
    while (commands != NULL)
    {
      next_command = commands->next;
      free(commands->cmd);
      free(commands);
      commands = next_command;
    }
    free(prototype_index);
  }
  free((void *)trig_index);
  trig_index = saved_trig_index;
  top_of_trigt = saved_top_of_trigt;
  trigger_list = saved_trigger_list;
  end_gameplay_fixture(&fixture);

  CuAssertTrue(tc, parsed);
  CuAssertTrue(tc, attachment_found);
  CuAssertIntEquals(tc, 25, damage_result);
  CuAssertIntEquals(tc, 75, remaining_hit_points);
}

void Test_gameplay_e2e_actual_minimal_world_parse(CuTest *tc)
{
  struct room_data *saved_world;
  struct zone_data *saved_zone_table;
  struct room_data *parsed_world;
  struct zone_data *parsed_zone;
  room_rnum saved_top_of_world;
  zone_rnum saved_top_of_zone_table;
  int room_count;
  int i;
  bool file_opened;
  bool rooms_match;
  bool exits_match;
  char world_path[PATH_MAX];
  FILE *world_file;

  saved_world = world;
  saved_top_of_world = top_of_world;
  saved_zone_table = zone_table;
  saved_top_of_zone_table = top_of_zone_table;
  parsed_world = calloc(4, sizeof(*parsed_world));
  parsed_zone = calloc(1, sizeof(*parsed_zone));
  world_file = NULL;
  file_opened = false;
  rooms_match = false;
  exits_match = false;
  room_count = 0;

  if (parsed_world != NULL && parsed_zone != NULL &&
      snprintf(world_path, sizeof(world_path), "%s/lib/world/minimal/0.wld", test_source_root()) <
          (int)sizeof(world_path))
  {
    parsed_zone[0].number = 0;
    parsed_zone[0].bot = 0;
    parsed_zone[0].top = 3099;
    world = parsed_world;
    top_of_world = 0;
    zone_table = parsed_zone;
    top_of_zone_table = 0;
    world_file = fopen(world_path, "r");
    file_opened = world_file != NULL;
    if (file_opened)
    {
      discrete_load(world_file, DB_BOOT_WLD, world_path);
      fclose(world_file);
      world_file = NULL;
      renum_world();
      room_count = top_of_world + 1;
      rooms_match = top_of_world == 3 && world[0].number == 0 && world[1].number == 3000 &&
                    world[2].number == 3001 && world[3].number == 3002 &&
                    strcmp(world[1].name, "Arrival Platform") == 0 &&
                    strstr(world[2].description, "Starlight spills") != NULL;
      exits_match = world[1].dir_option[EAST] != NULL && world[1].dir_option[EAST]->to_room == 2 &&
                    world[2].dir_option[WEST] != NULL && world[2].dir_option[WEST]->to_room == 1 &&
                    world[2].dir_option[EAST] != NULL && world[2].dir_option[EAST]->to_room == 3;
    }
  }

  if (world_file != NULL)
    fclose(world_file);
  if (parsed_world != NULL)
  {
    for (i = 0; i < room_count; i++)
    {
      if (parsed_world[i].script != NULL)
        extract_script(&parsed_world[i].script);
      free_proto_script(&parsed_world[i].proto_script);
      spec_binding_free(&parsed_world[i].spec_binding);
      free_room_strings(&parsed_world[i]);
    }
  }
  free(parsed_world);
  free(parsed_zone);
  world = saved_world;
  top_of_world = saved_top_of_world;
  zone_table = saved_zone_table;
  top_of_zone_table = saved_top_of_zone_table;

  CuAssertTrue(tc, file_opened);
  CuAssertIntEquals(tc, 4, room_count);
  CuAssertTrue(tc, rooms_match);
  CuAssertTrue(tc, exits_match);
}

struct ready_combat_trace
{
  int hits;
  int lost;
};

static void ready_combat_damage(const struct domain_event_context *context, void *data)
{
  struct ready_combat_trace *trace = data;
  const struct domain_character_damaged *damage = context->payload;

  if (damage->amount > 0)
  {
    trace->hits++;
    trace->lost += damage->amount;
  }
}

static void verify_readied_cast_outcome(CuTest *tc, int outcome)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct char_data *saved_characters = character_list;
  struct spell_info_type saved_spell = spell_info[SPELL_CURE_LIGHT];
  int saved_mode = CONFIG_SPELLCASTING_TIME_MODE;
  unsigned long saved_pulse = pulse;
  struct domain_event_subscription_config config = {0};
  struct domain_event_subscription_handle subscription;
  struct ready_combat_trace trace = {0};
  struct attack_action_data *queued;
  struct ready_action_latency latency;
  unsigned int tick;
  struct primary_activity_snapshot cast;

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  event_init();
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.player.name = CuMutableString("watcher");
  f.victim.player.name = CuMutableString("caster");
  f.actor.next = &f.victim;
  character_list = &f.actor;
  f.rooms[0].light = 1;
  GET_HITROLL(&f.actor) = outcome == 2 ? -100 : 100;
  GET_DAMROLL(&f.actor) = outcome == 1 ? 20 : 100;
  if (outcome == 1)
    GET_LEVEL(&f.victim) = 100;
  GET_CLASS(&f.actor) = CLASS_WARRIOR;
  CLASS_LEVEL((&f.actor), CLASS_WARRIOR) = 10;
  GET_CLASS(&f.victim) = CLASS_CLERIC;
  GET_HIT(&f.victim) = GET_MAX_HIT(&f.victim) = 100000;
  GET_ATTACK_QUEUE(&f.actor) = create_attack_queue();
  CONFIG_SPELLCASTING_TIME_MODE = 1;
  memset(&spell_info[SPELL_CURE_LIGHT], 0, sizeof(spell_info[SPELL_CURE_LIGHT]));
  spell_info[SPELL_CURE_LIGHT].name = "cure light";
  spell_info[SPELL_CURE_LIGHT].min_position = POS_FIGHTING;
  spell_info[SPELL_CURE_LIGHT].targets = TAR_CHAR_ROOM;
  spell_info[SPELL_CURE_LIGHT].routines = MAG_POINTS;
  spell_info[SPELL_CURE_LIGHT].time = 1;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  config.type = DOMAIN_EVENT_CHARACTER_DAMAGED;
  config.topic.role = DOMAIN_EVENT_TOPIC_SUBJECT;
  config.topic.entity = domain_event_character_handle(&f.victim);
  config.owner = domain_event_character_handle(&f.actor);
  config.identity = "test.ready.damage";
  config.handler = ready_combat_damage;
  config.handler_context = &trace;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &config, &subscription));
  if (outcome == 6)
  {
    f.exits[0].exit_info = EX_ISDOOR | EX_CLOSED;
    do_ready(&f.actor, "attack caster on door open north", 0, 0);
  }
  else
    do_ready(&f.actor, outcome == 5 ? "attack caster on entry" : "attack caster on casting", 0, 0);
  CuAssertPtrNotNull(tc, f.actor.ready_action);
  if (outcome == 5)
    domain_event_runtime_character_moved(&f.victim, 1, 0, SOUTH);
  CuAssertIntEquals(tc, 1, cast_spell(&f.victim, &f.victim, NULL, SPELL_CURE_LIGHT, 0));
  CuAssertTrue(tc, IS_CASTING(&f.victim));
  if (outcome == 6)
    door_state_update(0, NORTH, EX_CLOSED, 0, false, DOMAIN_DOOR_GAMEPLAY);
  if (outcome == 4)
    SET_BIT_AR(AFF_FLAGS(&f.actor), AFF_BLIND);
  queued = calloc(1U, sizeof(*queued));
  queued->attack_type = AA_KICK;
  queued->argument = strdup("caster");
  enqueue_attack(GET_ATTACK_QUEUE(&f.actor), queued);
  circle_srandom(1234);
  pulse += outcome == 3 ? 2 * PASSES_PER_SEC : 1;
  event_test_advance();
  CuAssertPtrEquals(tc, NULL, f.actor.ready_action);
  CuAssertIntEquals(tc, outcome == 2 || outcome == 4 ? 0 : 1, trace.hits);
  CuAssertIntEquals(tc, 1, pending_attacks(&f.actor));
  if (outcome == 0 || outcome == 3 || outcome == 5 || outcome == 6)
  {
    CuAssertTrue(tc, trace.lost >= 80);
    CuAssertTrue(tc, !IS_CASTING(&f.victim));
  }
  else
    CuAssertTrue(tc, IS_CASTING(&f.victim));
  CuAssertTrue(tc, !is_action_available(&f.actor, atSTANDARD, false));
  ready_action_latency_read(&latency);
  CuAssertTrue(tc, latency.callbacks == 1U);
  stop_fighting(&f.actor);
  stop_fighting(&f.victim);
  for (tick = 0; tick < 3 * PASSES_PER_SEC; tick++)
  {
    pulse++;
    event_test_advance();
  }
  CuAssertTrue(tc, !primary_activity_snapshot(&f.victim, &cast));
  CuAssertTrue(tc, !IS_CASTING(&f.victim));
  domain_event_runtime_shutdown();
  event_free_all();
  free_attack_queue(GET_ATTACK_QUEUE(&f.actor));
  GET_ATTACK_QUEUE(&f.actor) = NULL;
  if (f.actor.events != NULL)
    free_list(f.actor.events);
  if (f.victim.events != NULL)
    free_list(f.victim.events);
  CONFIG_SPELLCASTING_TIME_MODE = (ubyte)saved_mode;
  spell_info[SPELL_CURE_LIGHT] = saved_spell;
  character_list = saved_characters;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);
}

void Test_gameplay_readied_strike_damage_interrupts_real_timed_cast(CuTest *tc)
{
  verify_readied_cast_outcome(tc, 0);
}

void Test_gameplay_readied_strike_successful_concentration_preserves_cast(CuTest *tc)
{
  verify_readied_cast_outcome(tc, 1);
}

void Test_gameplay_readied_strike_miss_preserves_cast(CuTest *tc)
{
  verify_readied_cast_outcome(tc, 2);
}

void Test_gameplay_readied_strike_precedes_cast_when_both_deadlines_are_overdue(CuTest *tc)
{
  verify_readied_cast_outcome(tc, 3);
}

void Test_gameplay_readied_strike_rechecks_visibility_at_execution(CuTest *tc)
{
  verify_readied_cast_outcome(tc, 4);
}

void Test_gameplay_readied_entry_strike_uses_single_reserved_attack(CuTest *tc)
{
  verify_readied_cast_outcome(tc, 5);
}

void Test_gameplay_readied_door_strike_uses_single_reserved_attack(CuTest *tc)
{
  verify_readied_cast_outcome(tc, 6);
}

struct gameplay_move_trace
{
  int count;
  struct domain_character_moved event;
};

static void gameplay_capture_move(const struct domain_event_context *context, void *data)
{
  struct gameplay_move_trace *trace = data;

  trace->count++;
  trace->event = *(const struct domain_character_moved *)context->payload;
}

void Test_gameplay_movement_fact_waits_for_entry_script_acceptance(CuTest *tc)
{
  struct gameplay_fixture f;
  struct script_data script = {0};
  struct trig_data trigger = {0};
  struct cmdlist_element command = {0};
  struct domain_event_subscription_config config = {0};
  struct domain_event_subscription_handle subscription;
  struct gameplay_move_trace trace = {0};
  int rejected, accepted, rejected_count, accepted_count, direction, cause;
  room_rnum rejected_room, accepted_room;

  begin_gameplay_fixture(&f);
  event_free_all();
  event_test_select_backend(EVENT_BACKEND_GAME_SCHEDULER);
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  config.type = DOMAIN_EVENT_CHARACTER_MOVED;
  config.topic.role = DOMAIN_EVENT_TOPIC_SUBJECT;
  config.topic.entity = domain_event_character_handle(&f.actor);
  config.owner = domain_event_character_handle(&f.victim);
  config.identity = "test.actual-move";
  config.handler = gameplay_capture_move;
  config.handler_context = &trace;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &config, &subscription));
  script.types = WTRIG_ENTER;
  script.trig_list = &trigger;
  trigger.trigger_type = WTRIG_ENTER;
  trigger.narg = 100;
  trigger.name = CuMutableString("entry veto");
  trigger.nr = NOTHING;
  trigger.cmdlist = &command;
  command.cmd = CuMutableString("return 0");
  SCRIPT(&f.rooms[1]) = &script;

  rejected = perform_move(&f.actor, NORTH, FALSE);
  rejected_room = IN_ROOM(&f.actor);
  rejected_count = trace.count;
  SCRIPT(&f.rooms[1]) = NULL;
  free_varlist(trigger.var_list);
  accepted = perform_move(&f.actor, NORTH, FALSE);
  accepted_room = IN_ROOM(&f.actor);
  accepted_count = trace.count;
  direction = trace.event.direction;
  cause = trace.event.cause;

  domain_event_runtime_shutdown();
  event_free_all();
  domain_event_world_shutdown();
  end_gameplay_fixture(&f);
  CuAssertIntEquals(tc, 0, rejected);
  CuAssertIntEquals(tc, 0, rejected_room);
  CuAssertIntEquals(tc, 0, rejected_count);
  CuAssertIntEquals(tc, 1, accepted);
  CuAssertIntEquals(tc, 1, accepted_room);
  CuAssertIntEquals(tc, 1, accepted_count);
  CuAssertIntEquals(tc, NORTH, direction);
  CuAssertIntEquals(tc, DOMAIN_RELOCATION_WALK, cause);
}

struct gameplay_transfer_trace
{
  int count;
  struct domain_object_moved events[16];
};

static void gameplay_capture_transfer(const struct domain_event_context *context, void *data)
{
  struct gameplay_transfer_trace *trace = data;

  if (trace->count < 16)
    trace->events[trace->count] = *(const struct domain_object_moved *)context->payload;
  trace->count++;
}

void Test_gameplay_object_transfer_has_one_complete_holder_fact(CuTest *tc)
{
  struct gameplay_fixture f;
  struct obj_data *item, *container;
  struct domain_event_subscription_config config = {0};
  struct domain_event_subscription_handle subscription;
  struct gameplay_transfer_trace trace = {0};
  struct domain_object_transfer_operation operation;
  bool gave, repeated;
  int count;

  begin_gameplay_fixture(&f);
  event_free_all();
  event_test_select_backend(EVENT_BACKEND_GAME_SCHEDULER);
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  item = create_obj();
  container = create_obj();
  item->name = strdup("parcel");
  item->short_description = strdup("a parcel");
  obj_to_room(item, 0);
  config.type = DOMAIN_EVENT_OBJECT_MOVED;
  config.topic.role = DOMAIN_EVENT_TOPIC_SUBJECT;
  config.topic.entity = domain_event_object_handle(item);
  config.owner = domain_event_character_handle(&f.actor);
  config.identity = "test.transfer";
  config.handler = gameplay_capture_transfer;
  config.handler_context = &trace;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &config, &subscription));
  obj_from_room(item);
  CuAssertIntEquals(tc, 0, trace.count);
  obj_to_char(item, &f.actor);
  gave = perform_give(&f.actor, &f.victim, item);
  repeated = perform_give(&f.actor, &f.victim, item);
  obj_from_char(item);
  obj_to_obj(item, container);
  obj_from_obj(item);
  obj_to_room(item, 1);
  /* A rollback of provisional mutations has no committed transfer. */
  domain_object_transfer_begin(&operation, item, &f.actor, DOMAIN_TRANSFER_COMMAND);
  obj_from_room(item);
  obj_to_char(item, &f.actor);
  obj_from_char(item);
  obj_to_room(item, 1);
  domain_object_transfer_finish(&operation);
  domain_object_transfer_finish(&operation);
  count = trace.count;
  extract_obj(item);
  extract_obj(container);
  domain_event_runtime_shutdown();
  event_free_all();
  domain_event_world_shutdown();
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, gave);
  CuAssertTrue(tc, !repeated);
  CuAssertIntEquals(tc, 4, count);
  CuAssertIntEquals(tc, 5, trace.count);
  CuAssertIntEquals(tc, DOMAIN_HOLDER_ROOM, trace.events[0].source.kind);
  CuAssertIntEquals(tc, DOMAIN_HOLDER_INVENTORY, trace.events[0].destination.kind);
  CuAssertIntEquals(tc, DOMAIN_HOLDER_INVENTORY, trace.events[1].source.kind);
  CuAssertIntEquals(tc, DOMAIN_HOLDER_INVENTORY, trace.events[1].destination.kind);
  CuAssertIntEquals(tc, DOMAIN_TRANSFER_COMMAND, trace.events[1].cause);
  CuAssertIntEquals(tc, DOMAIN_HOLDER_CONTAINER, trace.events[2].destination.kind);
  CuAssertIntEquals(tc, DOMAIN_HOLDER_CONTAINER, trace.events[3].source.kind);
  CuAssertIntEquals(tc, DOMAIN_HOLDER_ROOM, trace.events[3].destination.kind);
  CuAssertIntEquals(tc, DOMAIN_TRANSFER_EXTRACT, trace.events[4].cause);
  CuAssertIntEquals(tc, DOMAIN_HOLDER_NONE, trace.events[4].destination.kind);
  CuAssertTrue(tc, trace.events[0].transfer_id < trace.events[1].transfer_id);
}

void Test_gameplay_nested_transfer_and_scoped_extraction(CuTest *tc)
{
  struct gameplay_fixture f;
  struct obj_data *item;
  struct bag_data bags = {0};
  struct domain_event_subscription_config config = {0};
  struct domain_event_subscription_handle subscription;
  struct gameplay_transfer_trace trace = {0};
  struct domain_object_transfer_operation outer, inner;
  struct domain_entity_handle item_handle;
  int before_disposal;

  begin_gameplay_fixture(&f);
  f.actor.bags = &bags;
  event_free_all();
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  item = create_obj();
  obj_to_room(item, 0);
  item_handle = domain_event_object_handle(item);
  config.type = DOMAIN_EVENT_OBJECT_MOVED;
  config.topic.role = DOMAIN_EVENT_TOPIC_SUBJECT;
  config.topic.entity = item_handle;
  config.owner = domain_event_character_handle(&f.victim);
  config.identity = "test.nested-transfer";
  config.handler = gameplay_capture_transfer;
  config.handler_context = &trace;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &config, &subscription));
  domain_object_transfer_begin(&outer, item, &f.actor, DOMAIN_TRANSFER_COMMAND);
  obj_from_room(item);
  obj_to_char(item, &f.actor);
  domain_object_transfer_begin(&inner, item, &f.victim, DOMAIN_TRANSFER_SCRIPT);
  obj_from_char(item);
  obj_to_bag(&f.actor, item, 2);
  obj_to_bag(&f.actor, item, 2);
  domain_object_transfer_finish(&inner);
  CuAssertIntEquals(tc, 0, trace.count);
  domain_object_transfer_finish(&outer);
  CuAssertIntEquals(tc, 1, trace.count);
  CuAssertIntEquals(tc, 1, IS_CARRYING_N(&f.actor));
  CuAssertTrue(tc, item->next_content == NULL);
  obj_from_bag(&f.actor, item, 2);
  obj_to_room(item, 1);
  domain_object_transfer_begin(&outer, item, &f.actor, DOMAIN_TRANSFER_COMMAND);
  extract_obj(item);
  before_disposal = trace.count;
  domain_object_transfer_finish(&outer);
  domain_object_transfer_finish(&outer);
  CuAssertPtrEquals(tc, NULL, domain_event_world_resolve_object(item_handle));
  domain_event_runtime_shutdown();
  event_free_all();
  end_gameplay_fixture(&f);

  CuAssertIntEquals(tc, DOMAIN_HOLDER_ROOM, trace.events[0].source.kind);
  CuAssertIntEquals(tc, DOMAIN_HOLDER_BAG, trace.events[0].destination.kind);
  CuAssertIntEquals(tc, 2, trace.events[0].destination.slot);
  CuAssertIntEquals(tc, DOMAIN_TRANSFER_SCRIPT, trace.events[0].cause);
  CuAssertIntEquals(tc, 2, before_disposal);
  CuAssertIntEquals(tc, 3, trace.count);
  CuAssertIntEquals(tc, DOMAIN_TRANSFER_EXTRACT, trace.events[2].cause);
}

void Test_gameplay_quest_delivery_consumes_one_committed_item_once(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct aq_data quest = {0}, *saved_quests = aquest_table;
  qst_rnum saved_count = total_quests;
  struct index_data prototype = {0}, *saved_index = obj_index;
  obj_rnum saved_top = top_of_objt;
  struct obj_data object_prototype = {0}, *saved_proto = obj_proto;
  struct obj_data *item;
  struct domain_entity_handle item_handle;
  int i, remaining;
  bool gave, pending;

  begin_gameplay_fixture(&f);
  event_free_all();
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.player.name = CuMutableString("delivery fixture");
  for (i = 0; i < MAX_CURRENT_QUESTS; i++)
    GET_QUEST(&f.actor, i) = NOTHING;
  aquest_table = &quest;
  total_quests = 1;
  quest.vnum = 700;
  quest.type = AQ_OBJ_RETURN;
  quest.target = 900;
  quest.value[5] = 1;
  quest.value[6] = 1;
  prototype.vnum = 900;
  prototype.number = 1;
  obj_proto = &object_prototype;
  obj_index = &prototype;
  top_of_objt = 0;
  f.victim.nr = 0;
  GET_QUEST(&f.actor, 0) = 700;
  GET_QUEST_COUNTER(&f.actor, 0) = 1;
  item = create_obj();
  GET_OBJ_RNUM(item) = 0;
  item->name = strdup("parcel");
  item->short_description = strdup("a quest parcel");
  obj_to_char(item, &f.actor);
  item_handle = domain_event_object_handle(item);
  gave = perform_give(&f.actor, &f.victim, item);
  remaining = GET_QUEST_COUNTER(&f.actor, 0);
  pending = char_has_mud_event(&f.actor, eQUEST_COMPLETE) != NULL;
  CuAssertPtrEquals(tc, NULL, domain_event_world_resolve_object(item_handle));
  domain_event_runtime_shutdown();
  event_free_all();
  aquest_table = saved_quests;
  total_quests = saved_count;
  obj_index = saved_index;
  obj_proto = saved_proto;
  top_of_objt = saved_top;
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, gave);
  CuAssertIntEquals(tc, 0, remaining);
  CuAssertTrue(tc, pending);
}

void Test_gameplay_quest_resolution_skill_and_witness_use_committed_facts(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct aq_data quests[4] = {0}, *saved_quests = aquest_table;
  qst_rnum saved_count = total_quests;
  struct domain_world_phenomenon phenomenon = {0};
  struct char_data *saved_character_list = character_list;
  struct kdtree *saved_wilderness_rooms = kd_wilderness_rooms;
  bool saved_spatial_system_enabled = spatial_system_enabled;
  room_rnum indexed_room = 0;
  double indexed_location[2] = {0.0, 0.0};
  int i;

  begin_gameplay_fixture(&f);
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.player.name = CuMutableString("objective fixture");
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &f.actor;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  f.actor.desc = &descriptor;
  for (i = 0; i < MAX_CURRENT_QUESTS; i++)
    GET_QUEST(&f.actor, i) = NOTHING;
  aquest_table = quests;
  total_quests = 4;
  quests[0].vnum = 710;
  quests[0].type = AQ_MOB_RESOLVE;
  quests[0].target = 1;
  quests[0].value[6] = 1;
  quests[1].vnum = 711;
  quests[1].type = AQ_SKILL_SUCCESS;
  quests[1].target = ABILITY_PERCEPTION;
  quests[1].value[6] = 1;
  quests[2].vnum = 712;
  quests[2].type = AQ_WITNESS_PHENOMENON;
  quests[2].target = DOMAIN_PHENOMENON_FIRE;
  quests[2].value[6] = 1;
  quests[3].vnum = 713;
  quests[3].type = AQ_DIALOGUE;
  quests[3].target = 1;
  quests[3].value[6] = 1;
  f.victim.nr = 0;
  for (i = 0; i < 3; i++)
  {
    GET_QUEST(&f.actor, i) = quests[i].vnum;
    GET_QUEST_COUNTER(&f.actor, i) = 1;
  }
  f.actor.next = &f.victim;
  f.victim.next = NULL;
  character_list = &f.actor;

  event_free_all();
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_runtime_character_resolved(
                        &f.actor, &f.victim, DOMAIN_CHARACTER_RESOLUTION_RESCUED, SKILL_RESCUE));
  CuAssertIntEquals(tc, 0, GET_QUEST_COUNTER(&f.actor, 0));
  GET_QUEST(&f.actor, 0) = quests[3].vnum;
  GET_QUEST_COUNTER(&f.actor, 0) = 1;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_runtime_character_resolved(&f.actor, &f.victim,
                                                            DOMAIN_CHARACTER_RESOLUTION_NEGOTIATED,
                                                            ABILITY_DIPLOMACY));
  CuAssertIntEquals(tc, 0, GET_QUEST_COUNTER(&f.actor, 0));
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_runtime_skill_resolved(&f.actor, domain_event_room_handle(0),
                                                        ABILITY_PERCEPTION, 1, 0, 20, false));
  CuAssertIntEquals(tc, 1, GET_QUEST_COUNTER(&f.actor, 1));
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_runtime_skill_resolved(&f.actor, domain_event_room_handle(0),
                                                        ABILITY_PERCEPTION, 20, 5, 20, true));
  CuAssertIntEquals(tc, 0, GET_QUEST_COUNTER(&f.actor, 1));
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_runtime_skill_resolved(&f.actor, domain_event_room_handle(0),
                                                        ABILITY_PERCEPTION, 20, 5, 20, true));
  CuAssertIntEquals(tc, 0, GET_QUEST_COUNTER(&f.actor, 1));

  phenomenon.phenomenon_id = 714U;
  phenomenon.source = domain_event_character_handle(&f.victim);
  phenomenon.source_room = domain_event_room_handle(0);
  phenomenon.kind = DOMAIN_PHENOMENON_FIRE;
  phenomenon.intensity = 1.0;
  phenomenon.channels = DOMAIN_WORLD_PHENOMENON_VISUAL;
  phenomenon.propagation = DOMAIN_WORLD_PROPAGATE_ROOMS;
  phenomenon.visual_range = 0;
  phenomenon.minimum_range = 0;
  phenomenon.visual_description = "A controlled flame flares nearby.";
  SET_BIT_AR(AFF_FLAGS(&f.actor), AFF_BLIND);
  CuAssertIntEquals(
      tc, DOMAIN_EVENT_OK,
      DOMAIN_EVENT_PUBLISH(domain_event_runtime_bus(), DOMAIN_EVENT_WORLD_PHENOMENON, &phenomenon));
  CuAssertIntEquals(tc, 1, GET_QUEST_COUNTER(&f.actor, 2));
  REMOVE_BIT_AR(AFF_FLAGS(&f.actor), AFF_BLIND);
  f.rooms[0].wilderness_coordinates_set = true;
  f.rooms[0].coords[X_COORD] = 0;
  f.rooms[0].coords[Y_COORD] = 0;
  kd_wilderness_rooms = kd_create(2);
  CuAssertPtrNotNull(tc, kd_wilderness_rooms);
  CuAssertIntEquals(tc, 0, kd_insert(kd_wilderness_rooms, indexed_location, &indexed_room));
  spatial_system_enabled = true;
  phenomenon.propagation = DOMAIN_WORLD_PROPAGATE_COORDINATES;
  phenomenon.source_x = 0;
  phenomenon.source_y = 0;
  phenomenon.source_z = 0;
  phenomenon.phenomenon_id++;
  CuAssertIntEquals(
      tc, DOMAIN_EVENT_OK,
      DOMAIN_EVENT_PUBLISH(domain_event_runtime_bus(), DOMAIN_EVENT_WORLD_PHENOMENON, &phenomenon));
  CuAssertIntEquals(tc, 0, GET_QUEST_COUNTER(&f.actor, 2));

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_shutdown());
  event_free_all();
  kd_free(kd_wilderness_rooms);
  kd_wilderness_rooms = saved_wilderness_rooms;
  spatial_system_enabled = saved_spatial_system_enabled;
  aquest_table = saved_quests;
  total_quests = saved_count;
  character_list = saved_character_list;
  f.actor.next = NULL;
  f.actor.desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  end_gameplay_fixture(&f);
}

void Test_gameplay_supply_refresh_is_lazy_and_preserves_existing_offers(CuTest *tc)
{
  struct char_data ch;
  struct player_special_data specials = {0};
  struct supply_contract *offers;
  time_t now = time(NULL), refreshed;
  int i, count;
  bool offline_due, fresh_due, unchanged = true;

  clear_char(&ch);
  ch.player_specials = &specials;
  GET_CRAFT((&ch)).supply_slots_last_refresh = now - 3601;
  for (i = 0; i < 5; i++)
  {
    /* A refresh replaces offers without a recipe variant, so these name one. */
    GET_CRAFT((&ch)).supply_slot_active[i] = true;
    GET_CRAFT((&ch)).supply_slots[i].recipe = CRAFT_RECIPE_WEAPON_LONG_SWORD;
    GET_CRAFT((&ch)).supply_slots[i].variant = 0;
    GET_CRAFT((&ch)).supply_slots[i].quantity = 10 + i;
  }
  /* No descriptor and no global pulse are required to refresh aged offers. */
  offline_due = should_refresh_supply_slots(&ch);
  offers = generate_available_contracts(&ch, &count);
  refreshed = GET_CRAFT((&ch)).supply_slots_last_refresh;
  fresh_due = should_refresh_supply_slots(&ch);
  if (offers == NULL || count != 5)
    unchanged = false;
  else
    for (i = 0; i < count; i++)
      if (offers[i].quantity != 10 + i)
        unchanged = false;
  free_contract_list(offers, count);

  CuAssertTrue(tc, offline_due);
  CuAssertTrue(tc, !fresh_due);
  CuAssertTrue(tc, refreshed >= now);
  CuAssertTrue(tc, unchanged);
  CuAssertTrue(tc, GET_CRAFT((&ch)).supply_slots_next_refresh == refreshed + 3600);
}

static void verify_owned_craft_lifecycle(CuTest *tc, bool move_instead)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct primary_activity_snapshot snapshot;
  unsigned long saved_pulse = pulse;
  bool admitted, active_after, completed;
  int remaining, paused_remaining, i;

  begin_gameplay_fixture(&f);
  event_free_all();
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.player.name = CuMutableString("craft fixture");
  for (i = 0; i < MAX_CURRENT_QUESTS; i++)
    GET_QUEST(&f.actor, i) = NOTHING;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &f.actor;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  f.actor.desc = &descriptor;
  /* This descriptor is deliberately absent from descriptor_list. */
  GET_CRAFT((&f.actor)).crafting_method = SCMD_NEWCRAFT_SURVEY;
  GET_CRAFT((&f.actor)).craft_duration = 3;
  resume_craft_activity(&f.actor);
  admitted =
      primary_activity_snapshot(&f.actor, &snapshot) && snapshot.type == PRIMARY_ACTIVITY_CRAFT;
  pulse += PASSES_PER_SEC;
  event_test_advance();
  remaining = GET_CRAFT((&f.actor)).craft_duration;
  if (move_instead)
  {
    char_from_room(&f.actor);
    char_to_room_cause(&f.actor, 1, NULL, DOMAIN_RELOCATION_SCRIPT, -1);
  }
  else
    f.actor.desc = NULL;
  pulse += PASSES_PER_SEC;
  event_test_advance();
  active_after = primary_activity_snapshot(&f.actor, &snapshot);
  paused_remaining = GET_CRAFT((&f.actor)).craft_duration;
  f.actor.desc = &descriptor;
  if (!move_instead)
  {
    /* Offline time does not advance CrDu, and login reconstructs an owned timer. */
    pulse += (unsigned long)20 * PASSES_PER_SEC;
    event_test_advance();
    resume_craft_activity(&f.actor);
    pulse += PASSES_PER_SEC;
    event_test_advance();
    pulse += PASSES_PER_SEC;
    event_test_advance();
  }
  completed = specials.surveyed_room && GET_CRAFT((&f.actor)).craft_duration == 0 &&
              !primary_activity_snapshot(&f.actor, &snapshot);
  domain_event_runtime_shutdown();
  event_free_all();
  ProtocolDestroy(descriptor.pProtocol);
  f.actor.desc = NULL;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, admitted);
  CuAssertIntEquals(tc, 2, remaining);
  CuAssertTrue(tc, !active_after);
  CuAssertIntEquals(tc, move_instead ? 0 : 2, paused_remaining);
  CuAssertIntEquals(tc, !move_instead, completed);
}

void Test_gameplay_owned_craft_pauses_offline_and_resumes_without_descriptor_scan(CuTest *tc)
{
  verify_owned_craft_lifecycle(tc, false);
}

void Test_gameplay_owned_craft_cancels_on_committed_relocation(CuTest *tc)
{
  verify_owned_craft_lifecycle(tc, true);
}

void Test_gameplay_object_editor_copy_preserves_live_transfer_state(CuTest *tc)
{
  struct obj_data source, live;

  clear_object(&source);
  clear_object(&live);
  live.transfer_pending = true;
  live.transfer_source.kind = DOMAIN_HOLDER_ROOM;
  live.transfer_bag.kind = DOMAIN_HOLDER_BAG;
  live.transfer_bag.slot = 2;
  source.transfer_disposed = true;
  source.transfer_extracting = true;
  source.transfer_bag.kind = DOMAIN_HOLDER_BAG;
  source.transfer_bag.slot = 9;
  copy_object(&live, &source);

  CuAssertTrue(tc, live.transfer_pending);
  CuAssertIntEquals(tc, DOMAIN_HOLDER_ROOM, live.transfer_source.kind);
  CuAssertIntEquals(tc, DOMAIN_HOLDER_BAG, live.transfer_bag.kind);
  CuAssertIntEquals(tc, 2, live.transfer_bag.slot);
  CuAssertTrue(tc, !live.transfer_disposed && !live.transfer_extracting);
}

/* The editor copy frees what the live object held. An object with no
 * prototype owns every string it has, and no prototype entry is read for it:
 * here there is no prototype table at all. A corpse's description of the
 * fallen is a string of each object's own, like the rest. */
void Test_gameplay_object_editor_copy_frees_an_object_with_no_prototype(CuTest *tc)
{
  struct obj_data *saved_proto = obj_proto;
  struct obj_data source, live;

  clear_object(&source);
  clear_object(&live);
  source.name = strdup("edited blade");
  source.char_sdesc = strdup("the fallen");
  live.name = strdup("live blade");
  live.char_sdesc = strdup("the forgotten");
  live.arcane_mark = strdup("Maker's mark");
  obj_proto = NULL;
  copy_object(&live, &source);
  obj_proto = saved_proto;

  CuAssertStrEquals(tc, "edited blade", live.name);
  CuAssertStrEquals(tc, "the fallen", live.char_sdesc);
  CuAssertTrue(tc, live.char_sdesc != source.char_sdesc);
  CuAssertPtrEquals(tc, NULL, live.arcane_mark);
  free(live.name);
  free(live.char_sdesc);
  free(source.name);
  free(source.char_sdesc);
}

/* An edit copy takes an object's definition, not its place in the world, and
 * the commit leaves the live object the links it has by then: here its hash
 * chain moved on and its sheath was emptied while the edit was open. A
 * corpse's description of the fallen is a string of each object's own. */
void Test_gameplay_object_editor_copy_leaves_each_object_its_own_links(CuTest *tc)
{
  struct obj_data live, edit, neighbour, weapon;
  bool edit_is_apart, live_kept_its_links;

  clear_object(&live);
  clear_object(&edit);
  clear_object(&neighbour);
  clear_object(&weapon);
  live.name = strdup("corpse fallen");
  live.char_sdesc = strdup("the fallen");
  live.next_in_hash = &neighbour;
  live.sheath_primary = &weapon;
  live.carried_by = (struct char_data *)&weapon;

  copy_object(&edit, &live);
  edit_is_apart = edit.next_in_hash == NULL && edit.sheath_primary == NULL &&
                  edit.carried_by == NULL && edit.char_sdesc != NULL &&
                  edit.char_sdesc != live.char_sdesc && !strcmp(edit.char_sdesc, "the fallen");

  live.next_in_hash = NULL;
  live.prev_in_hash = &neighbour;
  live.sheath_primary = NULL;
  GET_OBJ_COST(&edit) = 77;
  copy_object(&live, &edit);
  live_kept_its_links =
      live.next_in_hash == NULL && live.prev_in_hash == &neighbour && live.sheath_primary == NULL &&
      live.carried_by == (struct char_data *)&weapon && GET_OBJ_COST(&live) == 77 &&
      live.char_sdesc != NULL && live.char_sdesc != edit.char_sdesc &&
      !strcmp(live.char_sdesc, "the fallen");

  free_object_strings(&edit);
  free_object_strings(&live);
  CuAssertTrue(tc, edit_is_apart);
  CuAssertTrue(tc, live_kept_its_links);
}

/* A new prototype goes into the slot insert_object() opened, which holds a
 * prototype that moved up or nothing yet. The new prototype takes none of it. */
void Test_gameplay_object_new_prototype_takes_nothing_from_its_slot(CuTest *tc)
{
  struct obj_data slot, *edit;
  struct index_data index = {0};
  struct obj_data *saved_proto = obj_proto;
  struct index_data *saved_index = obj_index;
  obj_rnum saved_top = top_of_objt;
  bool clean;

  memset(&slot, 0xA5, sizeof(slot));
  CREATE(edit, struct obj_data, 1);
  clear_object(edit);
  edit->name = strdup("unfinished object");
  obj_proto = &slot;
  obj_index = &index;
  top_of_objt = 0;

  clean = index_object(edit, 91001, 0) == 0 && GET_OBJ_RNUM(&slot) == 0 &&
          IN_ROOM(&slot) == NOWHERE && slot.next == NULL && slot.next_in_hash == NULL &&
          slot.contains == NULL && slot.sheath_primary == NULL && slot.trap == NULL &&
          slot.events == NULL && !slot.object_list_member && !slot.autoproc_registered &&
          !slot.point_update_registered && slot.name != NULL && slot.name != edit->name &&
          !strcmp(slot.name, "unfinished object");

  if (clean)
    free_object_strings(&slot);
  free_object_strings(edit);
  free(edit);
  obj_proto = saved_proto;
  obj_index = saved_index;
  top_of_objt = saved_top;
  CuAssertTrue(tc, clean);
}

/* An OLC save of a prototype gives each live object of it the new definition.
 * The object stays where it is and keeps what the running game gave it and
 * what it made its own, here a restring and an arcane mark, and the lists
 * free_obj() frees with it are copies of its own: extracting one live object
 * leaves the prototype and the other object whole. Here the builder adds an
 * ability and a spellbook page. */
void Test_gameplay_object_prototype_save_leaves_live_objects_whole(CuTest *tc)
{
  struct obj_data prototype, weapon;
  struct obj_data *edit, *first, *second;
  struct index_data index = {.vnum = 91001};
  struct zone_data zone = {.number = 910, .bot = 91000, .top = 91099};
  struct obj_data *saved_proto = obj_proto;
  struct index_data *saved_index = obj_index;
  obj_rnum saved_top = top_of_objt;
  struct zone_data *saved_zones = zone_table;
  zone_rnum saved_top_zone = top_of_zone_table;
  bool own_lists, kept_links, took_definition, prototype_whole = false;

  clear_object(&weapon);
  clear_object(&prototype);
  prototype.item_number = 0;
  prototype.name = strdup("longsword black");
  prototype.short_description = strdup("a black longsword");
  prototype.description = strdup("A black longsword lies here.");
  prototype.arcane_mark = strdup("Forge mark");
  prototype.restring_identifier = strdup("forge");
  obj_proto = &prototype;
  obj_index = &index;
  top_of_objt = 0;
  zone_table = &zone;
  top_of_zone_table = 0;

  /* The first object is restrung and marked, and has a weapon in its sheath. */
  first = read_object(index.vnum, VIRTUAL);
  second = read_object(index.vnum, VIRTUAL);
  first->name = strdup("blade restrung");
  free(first->arcane_mark);
  first->arcane_mark = strdup("Maker's mark");
  first->sheath_primary = &weapon;
  first->limb_restore_slot = 3;

  /* The builder's edit copy, as oedit_setup_existing() makes it. */
  CREATE(edit, struct obj_data, 1);
  clear_object(edit);
  copy_object(edit, &prototype);
  GET_OBJ_COST(edit) = 77;
  CREATE(edit->special_abilities, struct obj_special_ability, 1);
  edit->special_abilities->ability = WEAPON_SPECAB_FLAMING_BURST;
  edit->special_abilities->command_word = strdup("ignitus");
  CREATE(edit->sbinfo, struct obj_spellbook_spell, SPELLBOOK_SIZE);
  edit->sbinfo[0].spellname = SPELL_MAGIC_MISSILE;
  edit->sbinfo[0].pages = 1;

  took_definition = add_object(edit, index.vnum) == 0 && GET_OBJ_COST(&prototype) == 77 &&
                    GET_OBJ_COST(first) == 77 && GET_OBJ_COST(second) == 77 &&
                    !strcmp(first->name, "blade restrung") &&
                    !strcmp(first->arcane_mark, "Maker's mark") && second->name == prototype.name &&
                    second->arcane_mark != prototype.arcane_mark &&
                    !strcmp(second->arcane_mark, "Forge mark");
  own_lists = prototype.special_abilities != NULL && first->special_abilities != NULL &&
              second->special_abilities != NULL &&
              first->special_abilities != prototype.special_abilities &&
              second->special_abilities != prototype.special_abilities &&
              first->special_abilities != second->special_abilities &&
              first->special_abilities->ability == WEAPON_SPECAB_FLAMING_BURST &&
              first->special_abilities->command_word != NULL &&
              first->special_abilities->command_word != prototype.special_abilities->command_word &&
              !strcmp(first->special_abilities->command_word, "ignitus") &&
              prototype.sbinfo != NULL && first->sbinfo != NULL && second->sbinfo != NULL &&
              first->sbinfo != prototype.sbinfo && second->sbinfo != prototype.sbinfo &&
              first->sbinfo != second->sbinfo &&
              first->sbinfo[0].spellname == SPELL_MAGIC_MISSILE &&
              first->arcane_mark != prototype.arcane_mark && first->restring_identifier != NULL &&
              first->restring_identifier != prototype.restring_identifier;
  kept_links = second->next_in_hash == first && first->prev_in_hash == second &&
               get_obj_num(0) == second && first->sheath_primary == &weapon &&
               first->limb_restore_slot == 3 && first->object_list_member &&
               second->next == first && object_list == second;

  /* Lists shared with the prototype would be freed here, under it. */
  first->sheath_primary = NULL;
  if (own_lists)
  {
    extract_obj(first);
    prototype_whole = prototype.special_abilities->ability == WEAPON_SPECAB_FLAMING_BURST &&
                      !strcmp(prototype.special_abilities->command_word, "ignitus") &&
                      prototype.sbinfo[0].spellname == SPELL_MAGIC_MISSILE &&
                      second->special_abilities->ability == WEAPON_SPECAB_FLAMING_BURST &&
                      get_obj_num(0) == second;
    extract_obj(second);
  }

  /* The prototype took the edit copy's lists, as it does in the editor. */
  remove_from_save_list(zone.number, SL_OBJ);
  free_object_strings(edit);
  free(edit);
  free_object_strings(&prototype);
  free_obj_special_abilities(prototype.special_abilities);
  free(prototype.sbinfo);
  obj_proto = saved_proto;
  obj_index = saved_index;
  top_of_objt = saved_top;
  zone_table = saved_zones;
  top_of_zone_table = saved_top_zone;
  CuAssertTrue(tc, took_definition);
  CuAssertTrue(tc, own_lists);
  CuAssertTrue(tc, kept_links);
  CuAssertTrue(tc, prototype_whole);
}

/* A prototype table of the test's own, vnums 91001 and up four apart, in a
 * zone with no reset commands. OLC can grow and shrink it. */
struct object_table_fixture
{
  struct zone_data zone;
  struct reset_com zone_end;
  struct obj_data *saved_proto;
  struct index_data *saved_index;
  obj_rnum saved_top;
  struct zone_data *saved_zones;
  zone_rnum saved_top_zone;
};

static void begin_object_table(struct object_table_fixture *f, int count)
{
  int i;

  memset(f, 0, sizeof(*f));
  f->saved_proto = obj_proto;
  f->saved_index = obj_index;
  f->saved_top = top_of_objt;
  f->saved_zones = zone_table;
  f->saved_top_zone = top_of_zone_table;
  f->zone.number = 910;
  f->zone.bot = 91000;
  f->zone.top = 91099;
  f->zone_end.command = 'S';
  f->zone.cmd = &f->zone_end;
  CREATE(obj_proto, struct obj_data, count);
  CREATE(obj_index, struct index_data, count);
  for (i = 0; i < count; i++)
  {
    clear_object(&obj_proto[i]);
    obj_proto[i].item_number = i;
    obj_index[i].vnum = 91001 + 4 * i;
  }
  top_of_objt = count - 1;
  zone_table = &f->zone;
  top_of_zone_table = 0;
}

static void end_object_table(struct object_table_fixture *f)
{
  obj_rnum i;

  for (i = 0; i <= top_of_objt; i++)
  {
    free_object_strings(&obj_proto[i]);
    free_obj_special_abilities(obj_proto[i].special_abilities);
    free(obj_proto[i].sbinfo);
    free_proto_script(&obj_proto[i].proto_script);
  }
  free(obj_proto);
  free(obj_index);
  if (in_save_list(f->zone.number, SL_OBJ))
    remove_from_save_list(f->zone.number, SL_OBJ);
  obj_proto = f->saved_proto;
  obj_index = f->saved_index;
  top_of_objt = f->saved_top;
  zone_table = f->saved_zones;
  top_of_zone_table = f->saved_top_zone;
}

/* A builder's edit copy of a prototype, as oedit_setup_existing() makes it. */
static struct obj_data *object_edit_copy(obj_rnum rnum)
{
  struct obj_data *edit;

  CREATE(edit, struct obj_data, 1);
  clear_object(edit);
  copy_object(edit, &obj_proto[rnum]);
  return edit;
}

/* The edit copy handed its lists to the prototype; its strings are its own. */
static void free_object_edit_copy(struct obj_data *edit)
{
  free_object_strings(edit);
  free(edit);
}

void Test_gameplay_relay_note_has_no_prototype_and_round_trips(CuTest *tc)
{
  struct gameplay_fixture game;
  struct object_table_fixture objects;
  struct player_special_data sender_specials = {0}, recipient_specials = {0};
  struct char_data *saved_characters = character_list;
  struct obj_data *letter, *prototype_object, *added;
  obj_save_data *loaded;
  FILE *file;
  bool created, round_tripped, renumbered, count_kept;
  char command[] = "recipient A secret message";

  begin_gameplay_fixture(&game);
  begin_object_table(&objects, 2);
  objects.zone.city = 1;
  game.rooms[0].light = 1;
  REMOVE_BIT_AR(MOB_FLAGS(&game.actor), MOB_ISNPC);
  REMOVE_BIT_AR(MOB_FLAGS(&game.victim), MOB_ISNPC);
  game.actor.player_specials = &sender_specials;
  game.victim.player_specials = &recipient_specials;
  game.actor.player.name = CuMutableString("sender");
  game.victim.player.name = CuMutableString("recipient");
  SET_FEAT(&game.actor, FEAT_BG_CRIMINAL, 1);
  character_list = &game.actor;
  game.actor.next = &game.victim;
  prototype_object = read_object(1, REAL);
  do_relay(&game.actor, command, 0, 0);
  letter = game.victim.carrying;
  created = letter != NULL && GET_OBJ_RNUM(letter) == NOTHING &&
            GET_OBJ_TYPE(letter) == ITEM_NOTE && letter->action_description != NULL &&
            strstr(letter->action_description, "A secret message") != NULL &&
            obj_index[1].number == 1 && get_obj_num(1) == prototype_object;
  file = tmpfile();
  round_tripped = false;
  if (letter != NULL && file != NULL && test_objsave_save_obj_record(letter, &game.victim, file, 0))
  {
    CuAssertIntEquals(tc, 0, fseek(file, 0, SEEK_SET));
    loaded = objsave_parse_objects(file);
    if (loaded != NULL)
    {
      round_tripped = loaded->next == NULL && GET_OBJ_RNUM(loaded->obj) == NOTHING &&
                      GET_OBJ_TYPE(loaded->obj) == ITEM_NOTE &&
                      loaded->obj->action_description != NULL &&
                      strstr(loaded->obj->action_description, "A secret message") != NULL;
      extract_obj(loaded->obj);
      free(loaded);
    }
  }
  if (file != NULL)
    fclose(file);
  CREATE(added, struct obj_data, 1);
  clear_object(added);
  added->name = strdup("new prototype");
  renumbered = add_object(added, 91000) == 0 && letter != NULL && GET_OBJ_RNUM(letter) == NOTHING &&
               GET_OBJ_RNUM(prototype_object) == 2 && get_obj_num(2) == prototype_object;
  if (letter != NULL)
    extract_obj(letter);
  count_kept = obj_index[2].number == 1 && get_obj_num(2) == prototype_object;
  extract_obj(prototype_object);
  free_object_edit_copy(added);
  remove_from_save_list(objects.zone.number, SL_ZON);
  character_list = saved_characters;
  game.actor.next = NULL;
  end_object_table(&objects);
  end_gameplay_fixture(&game);
  CuAssertTrue(tc, created);
  CuAssertTrue(tc, round_tripped);
  CuAssertTrue(tc, renumbered);
  CuAssertTrue(tc, count_kept);
}

void Test_gameplay_retainer_note_has_no_prototype(CuTest *tc)
{
  struct gameplay_fixture game;
  struct object_table_fixture objects;
  struct player_special_data sender_specials = {0}, recipient_specials = {0};
  struct char_data prototype, *pet, *saved_proto = mob_proto;
  struct char_data *saved_characters = character_list;
  struct obj_data *letter, *prototype_object;
  char *mail_recipient;
  bool delivered = false, count_kept;
  char message[] = "mail Another secret";

  begin_gameplay_fixture(&game);
  begin_object_table(&objects, 2);
  objects.zone.faction = -1;
  game.rooms[0].light = 1;
  REMOVE_BIT_AR(MOB_FLAGS(&game.actor), MOB_ISNPC);
  REMOVE_BIT_AR(MOB_FLAGS(&game.victim), MOB_ISNPC);
  game.actor.player_specials = &sender_specials;
  game.victim.player_specials = &recipient_specials;
  game.actor.player.name = CuMutableString("sender");
  game.victim.player.name = CuMutableString("recipient");
  game.actor.pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(&game.actor) = -1;
  GET_CHA(&game.actor) = 18;
  SET_FEAT(&game.actor, FEAT_BG_SQUIRE, 1);
  character_list = &game.actor;
  game.actor.next = &game.victim;
  game.mobile_index[0].vnum = RETAINER_MOB_VNUM;
  initialize_test_npc(&prototype, "retainer", NOWHERE);
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_RETAINER);
  prototype.player.name = CuMutableString("retainer");
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = GET_REAL_MAX_HIT(&prototype) = 100;
  GET_REAL_MAX_MOVE(&prototype) = 100;
  mob_proto = &prototype;
  prototype_object = read_object(1, REAL);
  do_retainer(&game.actor, "call", 0, 0);
  pet = game.actor.followers != NULL ? game.actor.followers->follower : NULL;
  mail_recipient = strdup("recipient");
  sender_specials.retainer_mail_recipient = mail_recipient;
  if (pet != NULL)
    do_retainer(&game.actor, message, 0, 0);
  letter = game.victim.carrying;
  if (letter != NULL)
  {
    delivered = GET_OBJ_RNUM(letter) == NOTHING && GET_OBJ_TYPE(letter) == ITEM_NOTE &&
                letter->action_description != NULL &&
                strstr(letter->action_description, "Another secret") != NULL;
    extract_obj(letter);
  }
  count_kept = obj_index[1].number == 1 && get_obj_num(1) == prototype_object;
  extract_obj(prototype_object);
  if (pet != NULL)
  {
    if (!MOB_FLAGGED(pet, MOB_NOTDEADYET))
      extract_char(pet);
    extract_pending_chars();
  }
  free(mail_recipient);
  mob_proto = saved_proto;
  character_list = saved_characters;
  game.actor.next = NULL;
  domain_event_world_forget_character(&game.actor);
  domain_event_world_forget_character(&game.victim);
  end_object_table(&objects);
  end_gameplay_fixture(&game);
  CuAssertTrue(tc, delivered);
  CuAssertTrue(tc, count_kept);
}

void Test_gameplay_downgrade_preview_and_confirmation_keep_owned_data(CuTest *tc)
{
  struct gameplay_fixture game;
  struct object_table_fixture objects;
  struct player_special_data specials = {0};
  struct char_data *ch = &game.actor;
  struct obj_data *weapon, *head;
  struct obj_special_ability *abilities;
  struct obj_spellbook_spell *spellbook;
  struct player_index_element *saved_players = player_table;
  int saved_player_top = top_of_p_table;
  bool preview_kept, refused, confirmed;
  char preview[] = "sword 5", invalid[] = "sword 5 wrong-code", confirm[100];

  begin_gameplay_fixture(&game);
  begin_object_table(&objects, 2);
  player_table = NULL;
  top_of_p_table = -1;
  REMOVE_BIT_AR(MOB_FLAGS(ch), MOB_ISNPC);
  ch->player_specials = &specials;
  ch->player.name = CuMutableString("downgrader");
  GET_LEVEL(ch) = 20;
  GET_GOLD(ch) = 1000;
  obj_proto[1].name = strdup("sword");
  obj_proto[1].short_description = strdup("a sword");
  GET_OBJ_TYPE(&obj_proto[1]) = ITEM_WEAPON;
  GET_OBJ_LEVEL(&obj_proto[1]) = 10;
  GET_OBJ_VAL(&obj_proto[1], 0) = WEAPON_TYPE_LONG_SWORD;
  SET_BIT_AR(GET_OBJ_EXTRA(&obj_proto[1]), ITEM_IDENTIFIED);
  obj_proto[1].wpn_spells[1] = (struct weapon_spells){SPELL_MAGIC_MISSILE, 5, 1, 1, 0};
  weapon = read_object(1, REAL);
  CREATE(weapon->special_abilities, struct obj_special_ability, 1);
  weapon->special_abilities->ability = WEAPON_SPECAB_FLAMING;
  weapon->special_abilities->command_word = strdup("blaze");
  CREATE(weapon->sbinfo, struct obj_spellbook_spell, SPELLBOOK_SIZE);
  weapon->sbinfo[0].spellname = SPELL_MAGIC_MISSILE;
  weapon->sbinfo[0].pages = 1;
  obj_to_char(weapon, ch);
  abilities = weapon->special_abilities;
  spellbook = weapon->sbinfo;
  head = object_list;

  do_downgrade(ch, preview, 0, 0);
  preview_kept = specials.downgrade_confirm != NULL && object_list == head &&
                 obj_index[1].number == 1 && GET_OBJ_LEVEL(weapon) == 10 &&
                 weapon->special_abilities == abilities &&
                 !strcmp(abilities->command_word, "blaze") && weapon->sbinfo == spellbook &&
                 spellbook[0].spellname == SPELL_MAGIC_MISSILE && GET_GOLD(ch) == 1000 &&
                 obj_has_gear_spells(weapon);
  do_downgrade(ch, invalid, 0, 0);
  refused = specials.downgrade_confirm != NULL && GET_OBJ_LEVEL(weapon) == 10 &&
            weapon->special_abilities == abilities && GET_GOLD(ch) == 1000 &&
            !OBJ_FLAGGED(weapon, ITEM_DOWNGRADED);
  if (specials.downgrade_confirm != NULL)
  {
    snprintf(confirm, sizeof(confirm), "sword 5 %s", specials.downgrade_confirm);
    do_downgrade(ch, confirm, 0, 0);
  }
  confirmed = specials.downgrade_confirm == NULL && GET_OBJ_LEVEL(weapon) == 5 &&
              weapon->special_abilities == NULL && weapon->sbinfo == spellbook &&
              spellbook[0].spellname == SPELL_MAGIC_MISSILE && GET_GOLD(ch) == 500 &&
              OBJ_FLAGGED(weapon, ITEM_DOWNGRADED) && object_list == head &&
              !obj_has_gear_spells(weapon) && weapon->gear_spell_source == GEAR_SPELL_OVERRIDE &&
              obj_has_gear_spells(&obj_proto[1]);
  free(specials.downgrade_confirm);
  specials.downgrade_confirm = NULL;
  extract_obj(weapon);
  player_table = saved_players;
  top_of_p_table = saved_player_top;
  end_object_table(&objects);
  end_gameplay_fixture(&game);
  CuAssertTrue(tc, preview_kept);
  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, confirmed);
}

void Test_gameplay_applyoil_replaces_placeholder_abilities(CuTest *tc)
{
  struct gameplay_fixture game;
  struct object_table_fixture objects;
  struct player_special_data specials = {0};
  struct char_data *ch = &game.actor;
  struct obj_data *weapon, *oil;
  bool applied, refused;
  char argument[] = "sword oil";

  begin_gameplay_fixture(&game);
  begin_object_table(&objects, 2);
  REMOVE_BIT_AR(MOB_FLAGS(ch), MOB_ISNPC);
  ch->player_specials = &specials;
  ch->player.name = CuMutableString("alchemist");
  obj_proto[1].name = strdup("sword");
  obj_proto[1].short_description = strdup("a sword");
  GET_OBJ_TYPE(&obj_proto[1]) = ITEM_WEAPON;
  GET_OBJ_VAL(&obj_proto[1], 0) = WEAPON_TYPE_LONG_SWORD;
  obj_proto[1].wpn_spells[1] = (struct weapon_spells){SPELL_MAGIC_MISSILE, 5, 1, 1, 0};
  weapon = read_object(1, REAL);
  CREATE(weapon->special_abilities, struct obj_special_ability, 1);
  weapon->special_abilities->command_word = strdup("first placeholder");
  CREATE(weapon->special_abilities->next, struct obj_special_ability, 1);
  weapon->special_abilities->next->command_word = strdup("second placeholder");
  oil = create_obj();
  oil->name = strdup("oil");
  oil->short_description = strdup("weapon oil");
  GET_OBJ_TYPE(oil) = ITEM_WEAPON_OIL;
  GET_OBJ_VAL(oil, 0) = WEAPON_SPECAB_FLAMING;
  obj_to_char(weapon, ch);
  obj_to_char(oil, ch);
  do_applyoil(ch, argument, 0, 0);
  refused = ch->carrying == oil && GET_WEAPON_SPELL(weapon, 1) == SPELL_MAGIC_MISSILE;
  weapon->wpn_spells[1] = (struct weapon_spells){0};
  do_applyoil(ch, argument, 0, 0);
  applied = ch->carrying == weapon && weapon->special_abilities != NULL &&
            weapon->special_abilities->ability == WEAPON_SPECAB_FLAMING &&
            weapon->special_abilities->next == NULL &&
            weapon->special_abilities->command_word != NULL &&
            !strcmp(weapon->special_abilities->command_word, "blaze");
  while (ch->carrying != NULL)
    extract_obj(ch->carrying);
  end_object_table(&objects);
  end_gameplay_fixture(&game);
  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, applied);
}

/* An OLC save leaves a live object what it made its own and gives it the rest
 * of the new definition: a generated item keeps its name, dice, level, bonus,
 * abilities and restring, an essence its level, a spellbook the page written
 * into it, and each takes the new cost. An extra description of its own keeps
 * its place in front of the prototype's. Strings, abilities and pages that
 * still matched the old prototype become the new one's. */
void Test_gameplay_object_prototype_save_keeps_what_each_object_made_its_own(CuTest *tc)
{
  struct object_table_fixture f;
  struct obj_data *proto, *edit, *plain, *generated, *essence, *scribed;
  struct obj_special_ability *added, *own_ability, *given_up[3];
  struct obj_spellbook_spell *given_up_pages[3];
  struct extra_descr_data *own_desc;
  bool plain_follows, generated_kept, essence_kept, scribed_kept;
  int i;

  begin_object_table(&f, 1);
  proto = &obj_proto[0];
  proto->name = strdup("sword plain");
  proto->short_description = strdup("a plain sword");
  CREATE(proto->ex_description, struct extra_descr_data, 1);
  proto->ex_description->keyword = strdup("sword");
  proto->ex_description->description = strdup("A plain sword.\n");
  GET_OBJ_TYPE(proto) = ITEM_WEAPON;
  GET_OBJ_VAL(proto, 1) = 1;
  GET_OBJ_VAL(proto, 2) = 6;
  GET_OBJ_LEVEL(proto) = 5;
  GET_OBJ_COST(proto) = 100;
  GET_OBJ_WEIGHT(proto) = 4;
  CREATE(proto->special_abilities, struct obj_special_ability, 1);
  proto->special_abilities->ability = WEAPON_SPECAB_KEEN;
  CREATE(proto->sbinfo, struct obj_spellbook_spell, SPELLBOOK_SIZE);
  proto->sbinfo[0].spellname = SPELL_MAGIC_MISSILE;
  proto->sbinfo[0].pages = 1;

  plain = read_object(0, REAL);
  essence = read_object(0, REAL);
  GET_OBJ_LEVEL(essence) = 12;
  scribed = read_object(0, REAL);
  scribed->sbinfo[1].spellname = SPELL_SHIELD;
  scribed->sbinfo[1].pages = 1;

  /* Made from the prototype as a carrier, as treasure and crafting do. */
  generated = read_object(0, REAL);
  generated->name = strdup("sword flaming");
  generated->gear_spell_source = GEAR_SPELL_CRAFTED;
  generated->wpn_spells[0] = (struct weapon_spells){SPELL_MAGIC_MISSILE, 5, 1, 1, 0};
  generated->short_description = strdup("a flaming sword");
  GET_OBJ_VAL(generated, 1) = 2;
  GET_OBJ_VAL(generated, 2) = 8;
  GET_OBJ_LEVEL(generated) = 20;
  generated->affected[0].location = APPLY_STR;
  generated->affected[0].modifier = 2;
  generated->restring_identifier = strdup("flaming");
  free_obj_special_abilities(generated->special_abilities);
  CREATE(own_ability, struct obj_special_ability, 1);
  own_ability->ability = WEAPON_SPECAB_FLAMING;
  generated->special_abilities = own_ability;
  CREATE(own_desc, struct extra_descr_data, 1);
  own_desc->keyword = strdup("flaming");
  own_desc->description = strdup("Flames lick the blade.\n");
  own_desc->next = generated->ex_description;
  generated->ex_description = own_desc;

  edit = object_edit_copy(0);
  free(edit->name);
  edit->name = strdup("sword steel");
  free(edit->ex_description->description);
  edit->ex_description->description = strdup("A steel sword.\n");
  GET_OBJ_VAL(edit, 2) = 8;
  GET_OBJ_LEVEL(edit) = 6;
  GET_OBJ_COST(edit) = 150;
  GET_OBJ_WEIGHT(edit) = 5;
  edit->wpn_spells[0] = (struct weapon_spells){SPELL_BARKSKIN, 5, 1, 0, 0};
  CREATE(added, struct obj_special_ability, 1);
  added->ability = WEAPON_SPECAB_FLAMING_BURST;
  added->next = edit->special_abilities;
  edit->special_abilities = added;

  /* An ability list or spellbook that still matched the old prototype's is
   * replaced by a copy of the new one's and given up, not freed:
   * follow_prototype(). */
  given_up[0] = plain->special_abilities;
  given_up[1] = essence->special_abilities;
  given_up[2] = scribed->special_abilities;
  given_up_pages[0] = plain->sbinfo;
  given_up_pages[1] = essence->sbinfo;
  given_up_pages[2] = generated->sbinfo;
  CuAssertIntEquals(tc, 0, (int)add_object(edit, 91001));
  plain_follows =
      plain->wpn_spells[0].spellnum == SPELL_BARKSKIN && plain->name == proto->name &&
      !strcmp(plain->name, "sword steel") && plain->ex_description == proto->ex_description &&
      GET_OBJ_VAL(plain, 2) == 8 && GET_OBJ_LEVEL(plain) == 6 && GET_OBJ_COST(plain) == 150 &&
      GET_OBJ_WEIGHT(plain) == 5 && plain->special_abilities != proto->special_abilities &&
      plain->special_abilities != NULL && plain->special_abilities->next != NULL &&
      plain->sbinfo != NULL && plain->sbinfo != given_up_pages[0] &&
      plain->sbinfo != proto->sbinfo && plain->sbinfo[0].spellname == SPELL_MAGIC_MISSILE;
  generated_kept = generated->gear_spell_source == GEAR_SPELL_CRAFTED &&
                   generated->wpn_spells[0].spellnum == SPELL_MAGIC_MISSILE &&
                   !strcmp(generated->name, "sword flaming") &&
                   !strcmp(generated->short_description, "a flaming sword") &&
                   GET_OBJ_VAL(generated, 1) == 2 && GET_OBJ_VAL(generated, 2) == 8 &&
                   GET_OBJ_LEVEL(generated) == 20 && generated->affected[0].modifier == 2 &&
                   generated->special_abilities == own_ability && own_ability->next == NULL &&
                   !strcmp(generated->restring_identifier, "flaming") &&
                   GET_OBJ_COST(generated) == 150 && generated->ex_description == own_desc &&
                   own_desc->next == proto->ex_description;
  essence_kept =
      GET_OBJ_LEVEL(essence) == 12 && essence->name == proto->name && GET_OBJ_COST(essence) == 150;
  scribed_kept = scribed->sbinfo != NULL && scribed->sbinfo != proto->sbinfo &&
                 scribed->sbinfo[1].spellname == SPELL_SHIELD && scribed->name == proto->name &&
                 GET_OBJ_COST(scribed) == 150;

  extract_obj(plain);
  extract_obj(generated);
  extract_obj(essence);
  extract_obj(scribed);
  for (i = 0; i < 3; i++)
  {
    free_obj_special_abilities(given_up[i]);
    free(given_up_pages[i]);
  }
  free_object_edit_copy(edit);
  end_object_table(&f);
  CuAssertTrue(tc, plain_follows);
  CuAssertTrue(tc, generated_kept);
  CuAssertTrue(tc, essence_kept);
  CuAssertTrue(tc, scribed_kept);
}

/* A container's weight counts what it holds, and so does its carrier's. An
 * OLC save or an editor commit that changes a weight or a capacity carries
 * the change to them, as obj_to_obj() would, and takes nothing back that the
 * container no longer holds. */
void Test_gameplay_object_overwrite_keeps_weight_totals(CuTest *tc)
{
  struct object_table_fixture f;
  struct char_data carrier;
  struct obj_data *bag, *item, *edit;
  int weights[12], n = 0;

  begin_object_table(&f, 2);
  GET_OBJ_TYPE(&obj_proto[0]) = ITEM_CONTAINER;
  GET_OBJ_VAL(&obj_proto[0], 0) = 50;
  GET_OBJ_WEIGHT(&obj_proto[0]) = 2;
  GET_OBJ_WEIGHT(&obj_proto[1]) = 5;
  memset(&carrier, 0, sizeof(carrier));
  bag = read_object(0, REAL);
  bag->carried_by = &carrier;
  carrier.carrying = bag;
  IS_CARRYING_W(&carrier) = GET_OBJ_WEIGHT(bag);
  item = read_object(1, REAL);
  obj_to_obj(item, bag);

  /* The item gets heavier, then the bag. */
  edit = object_edit_copy(1);
  GET_OBJ_WEIGHT(edit) = 8;
  add_object(edit, 91005);
  free_object_edit_copy(edit);
  weights[n++] = GET_OBJ_WEIGHT(bag);
  weights[n++] = IS_CARRYING_W(&carrier);
  edit = object_edit_copy(0);
  GET_OBJ_WEIGHT(edit) = 3;
  add_object(edit, 91001);
  free_object_edit_copy(edit);
  weights[n++] = GET_OBJ_WEIGHT(bag);
  weights[n++] = IS_CARRYING_W(&carrier);

  /* The bag is emptied while an editor holds a copy of it. */
  edit = object_edit_copy(0);
  copy_object(edit, bag);
  obj_from_obj(item);
  GET_OBJ_COST(edit) = 9;
  copy_object(bag, edit);
  free_object_edit_copy(edit);
  weights[n++] = GET_OBJ_WEIGHT(bag);
  weights[n++] = IS_CARRYING_W(&carrier);

  /* Its capacity becomes unlimited, which counts nothing it holds. */
  obj_to_obj(item, bag);
  edit = object_edit_copy(0);
  GET_OBJ_VAL(edit, 0) = 0;
  add_object(edit, 91001);
  free_object_edit_copy(edit);
  weights[n++] = GET_OBJ_WEIGHT(bag);
  weights[n++] = IS_CARRYING_W(&carrier);
  edit = object_edit_copy(1);
  GET_OBJ_WEIGHT(edit) = 6;
  add_object(edit, 91005);
  free_object_edit_copy(edit);
  obj_from_obj(item);
  weights[n++] = GET_OBJ_WEIGHT(bag);
  weights[n++] = IS_CARRYING_W(&carrier);

  extract_obj(item);
  bag->carried_by = NULL;
  carrier.carrying = NULL;
  extract_obj(bag);
  end_object_table(&f);
  CuAssertIntEquals(tc, 10, weights[0]);
  CuAssertIntEquals(tc, 10, weights[1]);
  CuAssertIntEquals(tc, 11, weights[2]);
  CuAssertIntEquals(tc, 11, weights[3]);
  CuAssertIntEquals(tc, 3, weights[4]);
  CuAssertIntEquals(tc, 3, weights[5]);
  CuAssertIntEquals(tc, 3, weights[6]);
  CuAssertIntEquals(tc, 3, weights[7]);
  CuAssertIntEquals(tc, 3, weights[8]);
  CuAssertIntEquals(tc, 3, weights[9]);
}

void Test_gameplay_gear_spells_apply_one_defensive_effect_per_pulse(CuTest *tc)
{
  struct gameplay_fixture f;
  struct obj_data cloak = {0};
  bool blocked, first, both;

  begin_gameplay_fixture(&f);
  if (spell_info[SPELL_BARKSKIN].name == NULL)
    mag_assign_spells();
  clear_object(&cloak);
  cloak.short_description = CuMutableString("a mystical elven cloak");
  cloak.wpn_spells[0] = (struct weapon_spells){SPELL_DEATH_WARD, 30, 100, 0, 0};
  cloak.wpn_spells[1] = (struct weapon_spells){SPELL_BARKSKIN, 30, 100, 0, 0};
  GET_EQ(&f.actor, WEAR_ABOUT) = &cloak;

  SET_BIT_AR(ROOM_FLAGS(0), ROOM_NOMAGIC);
  idle_weapon_spells(&f.actor);
  blocked = f.actor.affected == NULL;
  REMOVE_BIT_AR(ROOM_FLAGS(0), ROOM_NOMAGIC);

  idle_weapon_spells(&f.actor);
  first =
      affected_by_spell(&f.actor, SPELL_DEATH_WARD) && !affected_by_spell(&f.actor, SPELL_BARKSKIN);
  idle_weapon_spells(&f.actor);
  both =
      affected_by_spell(&f.actor, SPELL_DEATH_WARD) && affected_by_spell(&f.actor, SPELL_BARKSKIN);
  GET_EQ(&f.actor, WEAR_ABOUT) = NULL;
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, blocked);
  CuAssertTrue(tc, first);
  CuAssertTrue(tc, both);
}

void Test_gameplay_oedit_gear_spells_reschedule_a_worn_prototype(CuTest *tc)
{
  struct gameplay_fixture f;
  struct object_table_fixture objects;
  struct descriptor_data descriptor = {0};
  struct oasis_olc_data olc = {0};
  struct obj_data *worn;
  unsigned long saved_pulse = pulse;
  size_t baseline, added, cleared;

  begin_gameplay_fixture(&f);
  begin_object_table(&objects, 1);
  obj_proto[0].name = strdup("cloak");
  obj_proto[0].short_description = strdup("a cloak");
  SET_BIT_AR(GET_OBJ_WEAR(&obj_proto[0]), ITEM_WEAR_ABOUT);
  event_free_all();
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  worn = read_object(0, REAL);
  equip_char(&f.actor, worn, WEAR_ABOUT);
  GET_HIT(&f.actor) = GET_MAX_HIT(&f.actor);
  GET_MOVE(&f.actor) = GET_MAX_MOVE(&f.actor);
  GET_PSP(&f.actor) = GET_MAX_PSP(&f.actor);
  character_periodic_sync(&f.actor);
  baseline = character_periodic_owner_count();

  descriptor.olc = &olc;
  OLC_NUM(&descriptor) = obj_index[0].vnum;
  oedit_setup_existing(&descriptor, 0, 0);
  OLC_OBJ(&descriptor)->wpn_spells[1] = (struct weapon_spells){SPELL_BARKSKIN, 5, 1, 0, 0};
  oedit_save_internally(&descriptor);
  added = character_periodic_owner_count();
  OLC_OBJ(&descriptor)->wpn_spells[1] = (struct weapon_spells){0};
  oedit_save_internally(&descriptor);
  cleared = character_periodic_owner_count();

  free_object_edit_copy(OLC_OBJ(&descriptor));
  extract_obj(worn);
  character_periodic_forget(&f.actor);
  domain_event_runtime_shutdown();
  event_free_all();
  end_object_table(&objects);
  end_gameplay_fixture(&f);
  pulse = saved_pulse;

  CuAssertIntEquals(tc, (int)baseline + 1, (int)added);
  CuAssertIntEquals(tc, (int)baseline, (int)cleared);
}

void Test_gameplay_gear_spells_crafted_armor_uses_its_actual_slot(CuTest *tc)
{
  struct gameplay_fixture f;
  struct obj_data armor = {0};
  bool excluded_slot, missing_wear_flag, lower_arms;

  begin_gameplay_fixture(&f);
  if (spell_info[SPELL_BARKSKIN].name == NULL)
    mag_assign_spells();
  clear_object(&armor);
  armor.short_description = CuMutableString("a magic vambrace");
  armor.gear_spell_source = GEAR_SPELL_CRAFTED;
  armor.wpn_spells[0] = (struct weapon_spells){SPELL_BARKSKIN, 5, 100, 0, 0};
  SET_BIT_AR(GET_OBJ_WEAR(&armor), ITEM_WEAR_ARMS);
  SET_BIT_AR(GET_OBJ_WEAR(&armor), ITEM_WEAR_ABOUT);

  GET_EQ(&f.actor, WEAR_ABOUT) = &armor;
  idle_weapon_spells(&f.actor);
  excluded_slot = f.actor.affected == NULL;
  GET_EQ(&f.actor, WEAR_ABOUT) = NULL;
  GET_EQ(&f.actor, WEAR_ARMS_2) = &armor;

  REMOVE_BIT_AR(GET_OBJ_WEAR(&armor), ITEM_WEAR_ARMS);
  idle_weapon_spells(&f.actor);
  missing_wear_flag = f.actor.affected == NULL;

  SET_BIT_AR(GET_OBJ_WEAR(&armor), ITEM_WEAR_ARMS);
  idle_weapon_spells(&f.actor);
  lower_arms = affected_by_spell(&f.actor, SPELL_BARKSKIN);
  GET_EQ(&f.actor, WEAR_ARMS_2) = NULL;
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, excluded_slot);
  CuAssertTrue(tc, missing_wear_flag);
  CuAssertTrue(tc, lower_arms);
}

void Test_gameplay_gear_spells_use_the_launcher_and_stay_in_the_room(CuTest *tc)
{
  struct gameplay_fixture f;
  struct obj_data bow, pouch;
  struct char_data *saved_characters = character_list;
  struct obj_data *arrow, *javelin;
  struct domain_entity_handle thrown;
  struct domain_entity_handle fired[2];
  bool bow_cast, arrow_ignored, distant_hit, distant_no_cast, thrown_cast;

  begin_gameplay_fixture(&f);
  if (spell_info[SPELL_TRUE_STRIKE].name == NULL)
    mag_assign_spells();
  load_weapons();
  f.actor.next = &f.victim;
  character_list = &f.actor;
  GET_ATTACK_QUEUE(&f.actor) = create_attack_queue();
  GET_ATTACK_QUEUE(&f.victim) = create_attack_queue();
  f.rooms[0].light = f.rooms[1].light = 1;
  /* True Strike and its removal recalculate maximum HP from the base points. */
  GET_REAL_MAX_HIT(&f.victim) = 100000;
  GET_HIT(&f.victim) = GET_MAX_HIT(&f.victim) = GET_REAL_MAX_HIT(&f.victim);
  clear_object(&bow);
  bow.short_description = CuMutableString("a test bow");
  set_weapon_object(&bow, WEAPON_TYPE_LONG_BOW);
  GET_OBJ_TYPE(&bow) = ITEM_WEAPON;
  SET_BIT_AR(GET_OBJ_WEAR(&bow), ITEM_WEAR_WIELD);
  bow.gear_spell_source = GEAR_SPELL_CRAFTED;
  bow.wpn_spells[0] = (struct weapon_spells){SPELL_TRUE_STRIKE, 5, 100, 1, 0};
  clear_object(&pouch);
  GET_OBJ_TYPE(&pouch) = ITEM_AMMO_POUCH;
  GET_EQ(&f.actor, WEAR_AMMO_POUCH) = &pouch;
  GET_EQ(&f.actor, WEAR_WIELD_2H) = &bow;

  for (size_t i = 0; i < sizeof(fired) / sizeof(fired[0]); i++)
  {
    arrow = create_obj();
    arrow->short_description = strdup("a test arrow");
    GET_OBJ_TYPE(arrow) = ITEM_MISSILE;
    GET_OBJ_VAL(arrow, 0) = AMMO_TYPE_ARROW;
    arrow->wpn_spells[0] = (struct weapon_spells){SPELL_RESISTANCE, 5, 100, 1, 0};
    obj_to_obj(arrow, &pouch);
    fired[i] = domain_event_object_handle(arrow);
  }
  /* A sleeping target guarantees the hit this spell-dispatch test needs. */
  GET_POS(&f.victim) = POS_SLEEPING;
  hit(&f.actor, &f.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_RANGED);
  bow_cast = affected_by_spell(&f.victim, SPELL_TRUE_STRIKE);
  arrow_ignored = !affected_by_spell(&f.victim, SPELL_RESISTANCE);
  affect_from_char(&f.victim, SPELL_TRUE_STRIKE);

  f.actor.next_in_room = NULL;
  f.rooms[1].people = &f.victim;
  IN_ROOM(&f.victim) = 1;
  GET_HIT(&f.victim) = GET_MAX_HIT(&f.victim);
  GET_POS(&f.victim) = POS_SLEEPING;
  hit(&f.actor, &f.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_RANGED);
  distant_hit = GET_HIT(&f.victim) < GET_MAX_HIT(&f.victim);
  distant_no_cast = !affected_by_spell(&f.victim, SPELL_TRUE_STRIKE);

  for (size_t i = 0; i < sizeof(fired) / sizeof(fired[0]); i++)
  {
    arrow = domain_event_world_resolve_object(fired[i]);
    if (arrow != NULL)
      extract_obj(arrow);
  }
  GET_EQ(&f.actor, WEAR_AMMO_POUCH) = NULL;
  GET_EQ(&f.actor, WEAR_WIELD_2H) = NULL;
  IN_ROOM(&f.victim) = 0;
  f.actor.next_in_room = &f.victim;
  f.rooms[1].people = NULL;
  javelin = create_obj();
  javelin->short_description = strdup("a test javelin");
  set_weapon_object(javelin, WEAPON_TYPE_JAVELIN);
  javelin->gear_spell_source = GEAR_SPELL_CRAFTED;
  javelin->wpn_spells[0] = bow.wpn_spells[0];
  equip_char(&f.actor, javelin, WEAR_WIELD_1);
  thrown = domain_event_object_handle(javelin);
  GET_POS(&f.victim) = POS_SLEEPING;
  if (set_thrown_projectile_mode(&f.actor, NOTHING, WEAR_WIELD_1))
    hit(&f.actor, &f.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_THROWN);
  thrown_cast = affected_by_spell(&f.victim, SPELL_TRUE_STRIKE);
  javelin = domain_event_world_resolve_object(thrown);
  if (javelin != NULL)
    extract_obj(javelin);
  clear_char_event_list(&f.actor);
  clear_char_event_list(&f.victim);
  free_attack_queue(GET_ATTACK_QUEUE(&f.actor));
  free_attack_queue(GET_ATTACK_QUEUE(&f.victim));
  character_list = saved_characters;
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, bow_cast);
  CuAssertTrue(tc, arrow_ignored);
  CuAssertTrue(tc, distant_hit);
  CuAssertTrue(tc, distant_no_cast);
  CuAssertTrue(tc, thrown_cast);
}

void Test_gameplay_oedit_gear_spells_commit_a_whole_row(CuTest *tc)
{
  struct descriptor_data descriptor = {0};
  struct oasis_olc_data olc = {0};
  struct char_data builder = {0};
  struct player_special_data specials = {0};
  struct obj_data item = {0};
  char spell_id[16];

  if (spell_info[SPELL_BARKSKIN].name == NULL)
    mag_assign_spells();
  clear_char(&builder);
  clear_object(&item);
  builder.player_specials = &specials;
  descriptor.character = &builder;
  descriptor.olc = &olc;
  OLC_OBJ(&descriptor) = &item;
  OLC_MODE(&descriptor) = OEDIT_MAIN_MENU;
  item.wpn_spells[0] = (struct weapon_spells){SPELL_DEATH_WARD, 30, 3, 0, 0};
  item.wpn_spells[1] = (struct weapon_spells){SPELL_BARKSKIN, 30, 3, 0, 0};
  item.wpn_spells[2] = (struct weapon_spells){SPELL_MAGIC_MISSILE, 10, 5, 1, 0};
  snprintf(spell_id, sizeof(spell_id), "%d", SPELL_BARKSKIN);

  oedit_parse(&descriptor, CuMutableString("F"));
  oedit_parse(&descriptor, CuMutableString("1"));
  oedit_parse(&descriptor, CuMutableString("99999999999999999"));
  CuAssertIntEquals(tc, OEDIT_WEAPON_SPELLS, OLC_MODE(&descriptor));
  oedit_parse(&descriptor, spell_id);
  oedit_parse(&descriptor, CuMutableString("5"));
  oedit_parse(&descriptor, CuMutableString("1"));
  oedit_parse(&descriptor, CuMutableString("0 junk"));
  CuAssertIntEquals(tc, OEDIT_WEAPON_SPELL_INCOMBAT, OLC_MODE(&descriptor));
  oedit_parse(&descriptor, CuMutableString("Q"));
  CuAssertIntEquals(tc, 0, OLC_VAL(&descriptor));
  CuAssertIntEquals(tc, SPELL_DEATH_WARD, item.wpn_spells[0].spellnum);
  CuAssertIntEquals(tc, 30, item.wpn_spells[0].level);

  for (int slot = 0; slot < MAX_WEAPON_SPELLS; slot++)
  {
    char choice[] = {(char)('1' + slot), '\0'};
    oedit_parse(&descriptor, choice);
    oedit_parse(&descriptor, CuMutableString("-1"));
    CuAssertIntEquals(tc, 0, item.wpn_spells[slot].spellnum);
    CuAssertIntEquals(tc, slot < MAX_WEAPON_SPELLS - 1, obj_has_gear_spells(&item));
  }

  oedit_parse(&descriptor, CuMutableString("2"));
  oedit_parse(&descriptor, spell_id);
  oedit_parse(&descriptor, CuMutableString("5"));
  oedit_parse(&descriptor, CuMutableString("1"));
  oedit_parse(&descriptor, CuMutableString("0"));
  CuAssertIntEquals(tc, SPELL_BARKSKIN, item.wpn_spells[1].spellnum);
  CuAssertIntEquals(tc, 5, item.wpn_spells[1].level);
  CuAssertIntEquals(tc, 1, item.wpn_spells[1].percent);
  CuAssertIntEquals(tc, 0, item.wpn_spells[1].inCombat);
  CuAssertIntEquals(tc, 1, OLC_VAL(&descriptor));
}

/* An OLC save replaces the triggers of each live object: oedit_save_internally()
 * extracts the script the object runs, which leaves the random-trigger
 * registry, and frees the trigger lists of the object and the old prototype.
 * Here the builder removed the prototype's triggers. */
void Test_gameplay_object_prototype_save_extracts_live_scripts(CuTest *tc)
{
  struct object_table_fixture f;
  struct descriptor_data descriptor;
  struct oasis_olc_data olc;
  struct obj_data *live;
  struct script_data *script;
  size_t registered;

  begin_object_table(&f, 1);
  obj_proto[0].name = strdup("lantern brass");
  CREATE(obj_proto[0].proto_script, struct trig_proto_list, 1);
  obj_proto[0].proto_script->vnum = 91099;
  dg_random_registry_reset_for_test();
  live = read_object(0, REAL);
  CREATE(script, struct script_data, 1);
  script->types = OTRIG_RANDOM;
  SCRIPT(live) = script;
  dg_script_bind_owner(script, live, OBJ_TRIGGER);
  registered = dg_random_registry_count(OBJ_TRIGGER);

  memset(&descriptor, 0, sizeof(descriptor));
  memset(&olc, 0, sizeof(olc));
  descriptor.olc = &olc;
  OLC_NUM(&descriptor) = 91001;
  oedit_setup_existing(&descriptor, 0, 0);
  free_proto_script(&OLC_SCRIPT(&descriptor));
  GET_OBJ_COST(OLC_OBJ(&descriptor)) = 12;
  oedit_save_internally(&descriptor);

  CuAssertIntEquals(tc, 1, (int)registered);
  CuAssertIntEquals(tc, 0, (int)dg_random_registry_count(OBJ_TRIGGER));
  CuAssertPtrEquals(tc, NULL, SCRIPT(live));
  CuAssertPtrEquals(tc, NULL, live->proto_script);
  CuAssertIntEquals(tc, 12, GET_OBJ_COST(live));
  extract_obj(live);
  free_object_edit_copy(OLC_OBJ(&descriptor));
  end_object_table(&f);
  dg_random_registry_reset_for_test();
}

/* A copy written over a live object leaves it the rnum its hash chain and
 * object count go by, and the script it runs. Here a preview copy is a
 * carrier's instance, and an editor commits a copy taken before a new
 * prototype moved the rnums up. */
void Test_gameplay_object_copy_keeps_a_live_targets_rnum(CuTest *tc)
{
  struct object_table_fixture f;
  struct obj_data *player, *preview, *again, *edit, *added;
  struct script_data preview_script = {0}, player_script = {0};
  bool preview_kept, carrier_whole, commit_kept;

  begin_object_table(&f, 2);
  obj_proto[0].name = strdup("carrier");
  obj_proto[1].name = strdup("cloak grey");
  player = read_object(1, REAL);
  preview = read_object(0, REAL);
  SCRIPT(player) = &player_script;
  SCRIPT(preview) = &preview_script;
  copy_object(preview, player);
  preview_kept = GET_OBJ_RNUM(preview) == 0 && obj_index[0].number == 1 &&
                 obj_index[1].number == 1 && !strcmp(preview->name, "cloak grey") &&
                 SCRIPT(preview) == &preview_script;
  SCRIPT(player) = NULL;
  SCRIPT(preview) = NULL;
  extract_obj(preview);
  again = read_object(0, REAL);
  carrier_whole = get_obj_num(1) == player && get_obj_num(0) == again && obj_index[0].number == 1;

  edit = object_edit_copy(1);
  copy_object(edit, player);
  CREATE(added, struct obj_data, 1);
  clear_object(added);
  added->name = strdup("sash red");
  add_object(added, 91000);
  GET_OBJ_COST(edit) = 40;
  copy_object(player, edit);
  commit_kept = GET_OBJ_RNUM(player) == 2 && GET_OBJ_VNUM(player) == 91005 &&
                get_obj_num(2) == player && GET_OBJ_COST(player) == 40;

  extract_obj(player);
  extract_obj(again);
  free_object_edit_copy(edit);
  free_object_edit_copy(added);
  end_object_table(&f);
  CuAssertTrue(tc, preview_kept);
  CuAssertTrue(tc, carrier_whole);
  CuAssertTrue(tc, commit_kept);
}

/* A new prototype below others moves their live objects up an rnum, and a
 * deleted one moves them back down. Each moves to the hash chain of its new
 * rnum, and an object with no prototype keeps NOTHING. So does a notice
 * board with no object, and a letter numbered without read_object(), which
 * is on no chain, leaves the chain it was counted on alone. */
void Test_gameplay_object_renumber_keeps_the_hash_and_unnumbered_objects(CuTest *tc)
{
  struct object_table_fixture f;
  struct obj_data *first, *second, *loose, *letter, *added, *reloaded;
  obj_rnum boards[NUM_OF_BOARDS];
  bool inserted, deleted, boards_kept = true;
  int i;

  for (i = 0; i < NUM_OF_BOARDS; i++)
  {
    boards[i] = BOARD_RNUM(i);
    BOARD_RNUM(i) = NOTHING;
  }
  begin_object_table(&f, 2);
  /* The letter comes after the others in object_list, so it is renumbered
   * after the first object has moved onto the chain of rnum 1. */
  letter = create_obj();
  letter->item_number = 1;
  first = read_object(0, REAL);
  second = read_object(1, REAL);
  loose = create_obj();

  CREATE(added, struct obj_data, 1);
  clear_object(added);
  added->name = strdup("sash red");
  inserted = add_object(added, 91000) == 0 && GET_OBJ_RNUM(first) == 1 &&
             GET_OBJ_RNUM(second) == 2 && get_obj_num(1) == first && GET_OBJ_RNUM(letter) == 2 &&
             GET_OBJ_RNUM(loose) == NOTHING;
  deleted = delete_object(0) == 0 && GET_OBJ_RNUM(first) == 0 && GET_OBJ_RNUM(second) == 1 &&
            get_obj_num(0) == first && GET_OBJ_RNUM(letter) == 1 && GET_OBJ_RNUM(loose) == NOTHING;
  for (i = 0; i < NUM_OF_BOARDS; i++)
  {
    boards_kept = boards_kept && BOARD_RNUM(i) == NOTHING;
    BOARD_RNUM(i) = boards[i];
  }

  /* Freed objects left at the head of a chain would be written to here. */
  extract_obj(first);
  extract_obj(letter);
  reloaded = read_object(0, REAL);
  extract_obj(reloaded);
  extract_obj(second);
  reloaded = read_object(1, REAL);
  extract_obj(reloaded);
  extract_obj(loose);
  free_object_edit_copy(added);
  remove_from_save_list(f.zone.number, SL_ZON);
  end_object_table(&f);
  CuAssertTrue(tc, inserted);
  CuAssertTrue(tc, deleted);
  CuAssertTrue(tc, boards_kept);
}

static void verify_native_transport(CuTest *tc, int mode)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct primary_activity_definition activity = {0};
  unsigned long saved_pulse = pulse;
  game_event_type_id_t type;
  size_t live = 99;
  bool admitted, duplicate_rejected, primary_allowed, paused = true;
  int i, remaining, destination;

  begin_gameplay_fixture(&f);
  f.rooms[1].number = 66700;
  event_free_all();
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.player.name = CuMutableString("transport fixture");
  for (i = 0; i < MAX_CURRENT_QUESTS; i++)
    GET_QUEST(&f.actor, i) = NOTHING;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &f.actor;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  f.actor.desc = &descriptor;
  admitted = transport_job_start(&f.actor, 1, 0, 3, TRAVEL_CARRIAGE, 0);
  duplicate_rejected = !transport_job_start(&f.actor, 1, 0, 100, TRAVEL_CARRIAGE, 0);
  char_from_room(&f.actor);
  char_to_room_cause(&f.actor, 1, &f.actor, DOMAIN_RELOCATION_TRANSPORT, -1);
  activity.type = PRIMARY_ACTIVITY_TEST;
  activity.display_name = "passenger activity";
  activity.total_steps = 100;
  activity.step_interval = (long)100 * PASSES_PER_SEC;
  primary_allowed = primary_activity_start(&f.actor, domain_event_room_handle(1), &activity);
  pulse += PASSES_PER_SEC;
  event_test_advance();
  remaining = transport_remaining_seconds(&f.actor);
  if (mode == 1)
  {
    transport_job_cancel(&f.actor, true);
    f.actor.desc = NULL;
    pulse += (unsigned long)20 * PASSES_PER_SEC;
    event_test_advance();
    paused = transport_remaining_seconds(&f.actor) == 2 && IN_ROOM(&f.actor) == 1;
    f.actor.desc = &descriptor;
    transport_job_resume(&f.actor);
  }
  else if (mode == 2)
  {
    char_from_room(&f.actor);
    char_to_room_cause(&f.actor, 0, NULL, DOMAIN_RELOCATION_SCRIPT, -1);
  }
  else if (mode == 3)
    f.rooms[0].event_owner_generation++;
  pulse += (unsigned long)2 * PASSES_PER_SEC;
  event_test_advance();
  destination = IN_ROOM(&f.actor);
  event_runtime_find_type("transport.arrival", &type);
  event_runtime_type_live_count(type, &live);
  domain_event_runtime_shutdown();
  event_free_all();
  ProtocolDestroy(descriptor.pProtocol);
  f.actor.desc = NULL;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, admitted && duplicate_rejected);
  CuAssertTrue(tc, primary_allowed);
  CuAssertIntEquals(tc, 2, remaining);
  CuAssertTrue(tc, paused);
  CuAssertIntEquals(tc, mode == 3 ? 1 : 0, destination);
  CuAssertIntEquals(tc, 0, (int)live);
  CuAssertPtrEquals(tc, NULL, specials.transport_job);
  if (mode != 3)
    CuAssertIntEquals(tc, 0, specials.travel_type);
}

void Test_gameplay_transport_is_an_owned_deadline_not_a_primary_activity(CuTest *tc)
{
  verify_native_transport(tc, 0);
}

void Test_gameplay_transport_pauses_offline_and_reconstructs_its_deadline(CuTest *tc)
{
  verify_native_transport(tc, 1);
}

void Test_gameplay_transport_cancels_after_scripted_relocation(CuTest *tc)
{
  verify_native_transport(tc, 2);
}

void Test_gameplay_transport_rejects_a_recycled_destination(CuTest *tc)
{
  verify_native_transport(tc, 3);
}

/** Round-trip stable transport destinations using an isolated player and index fixture. */
void Test_gameplay_transport_loads_a_versioned_stable_destination(CuTest *tc)
{
  char temporary_directory[] = "/tmp/luminari-player-fixture-XXXXXX";
  struct player_index_element index[1] = {0};
  struct player_index_element *saved_table = player_table;
  int saved_top = top_of_p_table;
  struct char_data *loaded = new_char();
  char directory[PATH_MAX], filename[MAX_FILEPATH], name[32];
  FILE *file;
  int result, destination, remaining, type, locale, directory_restored;
  bool unscheduled, saved = false;
  char line[256];

  snprintf(name, sizeof(name), "Zztr%ld", (long)getpid());
  index[0].name = name;
  index[0].id = 4247;
  player_table = index;
  top_of_p_table = 0;
  CuAssertPtrNotNull(tc, getcwd(directory, sizeof(directory)));
  enter_player_fixture(tc, temporary_directory);
  CuAssertTrue(tc, get_filename(filename, sizeof(filename), PLR_FILE, name));
  file = fopen(filename, "w");
  CuAssertPtrNotNull(tc, file);
  fprintf(file, "Name: %s\nId  : 4247\nLevl: 7\nTrv1: 103000 17 1 0\n", name);
  fclose(file);
  result = load_char(name, loaded);
  destination = loaded->player_specials->destination;
  remaining = transport_remaining_seconds(loaded);
  type = loaded->player_specials->travel_type;
  locale = loaded->player_specials->travel_locale;
  unscheduled = loaded->player_specials->transport_job == NULL;
  save_char(loaded, 0);
  file = fopen(filename, "r");
  if (file != NULL)
  {
    while (fgets(line, sizeof(line), file) != NULL)
      if (strcmp(line, "Trv1: 103000 17 1 0\n") == 0)
        saved = true;
    fclose(file);
  }
  unlink(filename);
  directory_restored = leave_player_fixture(directory, temporary_directory);
  free_char(loaded);
  player_table = saved_table;
  top_of_p_table = saved_top;

  CuAssertIntEquals(tc, 0, result);
  CuAssertIntEquals(tc, 103000, destination);
  CuAssertIntEquals(tc, 17, remaining);
  CuAssertIntEquals(tc, TRAVEL_CARRIAGE, type);
  CuAssertIntEquals(tc, 0, locale);
  CuAssertTrue(tc, unscheduled && saved);
  CuAssertIntEquals(tc, 0, directory_restored);
}

void Test_gameplay_transport_group_admission_precedes_fare_and_departure(CuTest *tc)
{
  struct gameplay_fixture f;
  struct room_data rooms[3] = {0};
  struct player_special_data actor_specials = {0}, companion_specials = {0};
  struct descriptor_data descriptors[2] = {0};
  struct group_data group = {0};
  struct follow_type follower = {0};
  struct char_data *passenger;
  game_event_type_id_t type;
  size_t live = 0;
  bool rolled_back;
  int i, j, fare, actor_room, companion_room, remaining_gold;

  begin_gameplay_fixture(&f);
  rooms[0].number = 66700;
  rooms[0].zone = 0;
  rooms[0].sector_type = SECT_INSIDE;
  rooms[0].name = strdup("Private transit");
  rooms[0].description = strdup("A private transport fixture.\r\n");
  rooms[1] = f.rooms[0];
  rooms[1].number = 103000;
  rooms[2] = f.rooms[1];
  rooms[2].number = 145387;
  world = rooms;
  top_of_world = 2;
  event_free_all();
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  for (i = 0; i < 2; i++)
  {
    passenger = i == 0 ? &f.actor : &f.victim;
    REMOVE_BIT_AR(MOB_FLAGS(passenger), MOB_ISNPC);
    passenger->player_specials = i == 0 ? &actor_specials : &companion_specials;
    passenger->player.name = CuMutableString(i == 0 ? "transport leader" : "transport companion");
    passenger->player.title = CuMutableString("");
    IN_ROOM(passenger) = 1;
    for (j = 0; j < MAX_CURRENT_QUESTS; j++)
      GET_QUEST(passenger, j) = NOTHING;
    descriptors[i].output = descriptors[i].small_outbuf;
    descriptors[i].bufspace = SMALL_BUFSIZE - 1;
    descriptors[i].character = passenger;
    descriptors[i].pProtocol = ProtocolCreate();
    descriptors[i].connected = CON_PLAYING;
    passenger->desc = &descriptors[i];
    passenger->group = &group;
  }
  follower.follower = &f.victim;
  f.actor.followers = &follower;
  f.victim.master = &f.actor;
  GET_GOLD(&f.actor) = 100;
  fare = get_carriage_locale_cost(1);
  /* A busy leader makes the second admission fail after the follower was admitted. */
  transport_job_start(&f.actor, 0, 2, 50, TRAVEL_CARRIAGE, 1);
  do_carriage(&f.actor, "mosswood village", 0, 0);
  rolled_back = companion_specials.transport_job == NULL && actor_specials.transport_job != NULL &&
                GET_GOLD(&f.actor) == 100 && IN_ROOM(&f.actor) == 1 && IN_ROOM(&f.victim) == 1;
  transport_job_cancel(&f.actor, false);
  do_carriage(&f.actor, "mosswood village", 0, 0);
  remaining_gold = GET_GOLD(&f.actor);
  actor_room = IN_ROOM(&f.actor);
  companion_room = IN_ROOM(&f.victim);
  event_runtime_find_type("transport.arrival", &type);
  event_runtime_type_live_count(type, &live);
  domain_event_runtime_shutdown();
  event_free_all();
  for (i = 0; i < 2; i++)
    ProtocolDestroy(descriptors[i].pProtocol);
  f.actor.desc = f.victim.desc = NULL;
  f.actor.group = f.victim.group = NULL;
  f.actor.followers = NULL;
  f.victim.master = NULL;
  free(rooms[0].name);
  free(rooms[0].description);
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, rolled_back);
  CuAssertIntEquals(tc, 100 - fare, remaining_gold);
  CuAssertIntEquals(tc, 0, actor_room);
  CuAssertIntEquals(tc, 0, companion_room);
  CuAssertIntEquals(tc, 2, (int)live);
}

static void verify_buff_sequence_lifecycle(CuTest *tc, int mode)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct primary_activity_definition activity = {0};
  game_event_type_id_t type;
  unsigned long saved_pulse = pulse;
  size_t pending = 0;
  bool admitted, stopped, retained;
  int i;

  begin_gameplay_fixture(&f);
  event_free_all();
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.player.name = CuMutableString("buff fixture");
  for (i = 0; i < MAX_CURRENT_QUESTS; i++)
    GET_QUEST((&f.actor), i) = NOTHING;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &f.actor;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  f.actor.desc = &descriptor;
  if (spell_info[SPELL_ARMOR].name == NULL || spell_info[SPELL_ARMOR].name == unused_spellname)
    mag_assign_spells();
  GET_BUFF((&f.actor), MAX_BUFFS - 1, 0) = SPELL_ARMOR;
  if (mode == 1)
    GET_BUFF_TARGET((&f.actor)) = &f.victim;
  if (mode == 2)
  {
    activity.type = PRIMARY_ACTIVITY_TEST;
    activity.display_name = "existing work";
    activity.total_steps = 100;
    activity.step_interval = PASSES_PER_SEC;
    primary_activity_start(&f.actor, domain_event_character_handle(&f.actor), &activity);
  }
  admitted = buff_sequence_start(&f.actor);
  if (mode == 1)
  {
    char_from_room(&f.victim);
    char_to_room_cause(&f.victim, 1, &f.actor, DOMAIN_RELOCATION_SCRIPT, -1);
  }
  if (mode == 3)
    f.actor.desc = NULL;
  /* No descriptor_list membership: the native deadline alone drives continuation. */
  for (i = 0; i < 10 * PASSES_PER_SEC; i++)
  {
    pulse++;
    event_test_advance();
  }
  stopped = !IS_BUFFING((&f.actor)) && specials.buff_sequence == NULL;
  retained = GET_BUFF((&f.actor), MAX_BUFFS - 1, 0) == SPELL_ARMOR;
  event_runtime_find_type("buff.sequence.next-cast", &type);
  event_runtime_type_live_count(type, &pending);
  domain_event_runtime_shutdown();
  event_free_all();
  ProtocolDestroy(descriptor.pProtocol);
  f.actor.desc = NULL;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);

  CuAssertIntEquals(tc, mode != 2, admitted);
  CuAssertTrue(tc, stopped && retained);
  CuAssertIntEquals(tc, 0, (int)pending);
}

void Test_gameplay_buff_sequence_handles_sparse_final_slot_without_polling(CuTest *tc)
{
  verify_buff_sequence_lifecycle(tc, 0);
}

void Test_gameplay_buff_sequence_stops_on_selected_target_relocation(CuTest *tc)
{
  verify_buff_sequence_lifecycle(tc, 1);
}

void Test_gameplay_buff_sequence_rejects_admission_during_primary_work(CuTest *tc)
{
  verify_buff_sequence_lifecycle(tc, 2);
}

void Test_gameplay_buff_sequence_stops_offline_but_keeps_saved_list(CuTest *tc)
{
  verify_buff_sequence_lifecycle(tc, 3);
}

static void verify_buff_sequence_casting(CuTest *tc, int mode)
{
  struct gameplay_fixture f;
  struct char_data *actor;
  struct char_data decoy;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct primary_activity_snapshot snapshot;
  unsigned long saved_pulse = pulse;
  int saved_mode = CONFIG_SPELLCASTING_TIME_MODE;
  int saved_divine_prep = CONFIG_DIVINE_PREP_TIME;
  int saved_min_level;
  int i, hit_points;
  bool admitted, casting, pending_spell, stopped;
  bool interrupt = mode == 1;
  size_t waiting_events = 99;
  game_event_type_id_t type;

  begin_gameplay_fixture(&f);
  event_free_all();
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  actor = &f.actor;
  REMOVE_BIT_AR(MOB_FLAGS(actor), MOB_ISNPC);
  actor->player_specials = &specials;
  actor->player.name = CuMutableString("buffcaster");
  actor->player.title = CuMutableString("");
  CLASS_LEVEL(actor, CLASS_CLERIC) = 10;
  actor->real_abils.wis = actor->aff_abils.wis = 18;
  GET_SKILL(actor, SPELL_CURE_LIGHT) = 99;
  GET_HIT(actor) = 10;
  GET_MAX_HIT(actor) = 100;
  if (mode == 2)
  {
    initialize_test_npc(&decoy, "a guard", 0);
    decoy.player.name = CuMutableString("guard");
    decoy.next_in_room = &f.victim;
    actor->next_in_room = &decoy;
    f.victim.player.name = CuMutableString("guard");
    f.victim.player.short_descr = CuMutableString("a guard");
    GET_BUFF_TARGET(actor) = &f.victim;
    GET_HIT(&f.victim) = 10;
    GET_MAX_HIT(&f.victim) = 100;
  }
  CONFIG_SPELLCASTING_TIME_MODE = 1;
  CONFIG_DIVINE_PREP_TIME = 1;
  for (i = 0; i < MAX_CURRENT_QUESTS; i++)
    GET_QUEST(actor, i) = NOTHING;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = actor;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  actor->desc = &descriptor;
  if (spell_info[SPELL_ARMOR].name == NULL || spell_info[SPELL_ARMOR].name == unused_spellname)
    mag_assign_spells();
  saved_min_level = spell_info[SPELL_CURE_LIGHT].min_level[CLASS_CLERIC];
  spell_info[SPELL_CURE_LIGHT].min_level[CLASS_CLERIC] = 1;
  collection_add(actor, CLASS_CLERIC, SPELL_CURE_LIGHT, 0, 0, 0);
  collection_add(actor, CLASS_CLERIC, SPELL_CURE_LIGHT, 0, 0, 0);
  GET_BUFF(actor, 0, 0) = SPELL_CURE_LIGHT;
  GET_BUFF(actor, 1, 0) = SPELL_CURE_LIGHT;
  admitted = buff_sequence_start(actor);
  for (i = 0; i < PASSES_PER_SEC; i++)
  {
    pulse++;
    event_test_advance();
  }
  casting =
      primary_activity_snapshot(actor, &snapshot) && snapshot.type == PRIMARY_ACTIVITY_CASTING;
  event_runtime_find_type("buff.sequence.next-cast", &type);
  event_runtime_type_live_count(type, &waiting_events);
  if (interrupt)
    primary_activity_cancel(actor, PRIMARY_ACTIVITY_END_PLAYER_CANCELLED, false);
  for (i = 0; i < 30 * PASSES_PER_SEC; i++)
  {
    pulse++;
    event_test_advance();
  }
  hit_points = mode == 2 ? GET_HIT(&f.victim) : GET_HIT(actor);
  pending_spell = is_spell_in_collection(actor, CLASS_CLERIC, SPELL_CURE_LIGHT, 0);
  stopped = !IS_BUFFING(actor) && actor->player_specials->buff_sequence == NULL;
  domain_event_runtime_shutdown();
  event_free_all();
  clear_collection_by_class(actor, CLASS_CLERIC);
  clear_prep_queue_by_class(actor, CLASS_CLERIC);
  ProtocolDestroy(descriptor.pProtocol);
  actor->desc = NULL;
  actor->next_in_room = &f.victim;
  CONFIG_SPELLCASTING_TIME_MODE = (ubyte)saved_mode;
  CONFIG_DIVINE_PREP_TIME = saved_divine_prep;
  spell_info[SPELL_CURE_LIGHT].min_level[CLASS_CLERIC] = saved_min_level;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, admitted && casting);
  CuAssertIntEquals(tc, 0, (int)waiting_events);
  CuAssertTrue(tc, stopped);
  CuAssertIntEquals(tc, interrupt, pending_spell);
  if (interrupt)
    CuAssertIntEquals(tc, 10, hit_points);
  else
    CuAssertTrue(tc, hit_points > 10);
}

void Test_gameplay_buff_sequence_waits_for_casting_and_spends_each_preparation_once(CuTest *tc)
{
  verify_buff_sequence_casting(tc, 0);
}

void Test_gameplay_buff_sequence_interrupted_cast_preserves_later_preparation(CuTest *tc)
{
  verify_buff_sequence_casting(tc, 1);
}

void Test_gameplay_buff_sequence_resolves_selected_target_among_identical_names(CuTest *tc)
{
  verify_buff_sequence_casting(tc, 2);
}

static void verify_staff_agenda_lifecycle(CuTest *tc, int mode)
{
  struct gameplay_fixture f;
  struct staffevent_struct saved_staff = staffevent_data;
  struct char_data *saved_characters = character_list;
  unsigned long saved_pulse = pulse;
  game_event_type_id_t type;
  size_t live = 99;
  bool active, expired, delayed, cleared;
  int duration_ticks;
  int i;

  begin_gameplay_fixture(&f);
  character_list = NULL;
  staffevent_data.event_num = UNDEFINED_EVENT;
  staffevent_data.ticks_left = staffevent_data.delay = 0;
  event_free_all();
  pulse = (unsigned long)10 * PASSES_PER_SEC;
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  duration_ticks = (2 * SECS_PER_MUD_HOUR - 10) * PASSES_PER_SEC;
  CuAssertTrue(tc, set_event_state(THE_PRISONER_EVENT, duration_ticks));
  active = is_event_active() && get_event_time_remaining() == duration_ticks &&
           staff_event_agenda_seconds() == 2 * SECS_PER_MUD_HOUR - 10;
  if (mode == 1)
  {
    CuAssertIntEquals(tc, EVENT_ERROR_NO_ACTIVE_EVENT, end_staff_event(JACKALOPE_HUNT));
    CuAssertTrue(tc, is_event_active());
    CuAssertIntEquals(tc, EVENT_SUCCESS, end_staff_event(THE_PRISONER_EVENT));
    CuAssertIntEquals(tc, EVENT_ERROR_DELAY_ACTIVE, start_staff_event(JACKALOPE_HUNT));
    CuAssertTrue(tc, set_event_delay(0));
    CuAssertTrue(tc,
                 set_event_state(THE_PRISONER_EVENT, duration_ticks + STAFF_EVENT_MUD_HOUR_TICKS));
  }
  for (i = 0; i < (2 * SECS_PER_MUD_HOUR - 10) * PASSES_PER_SEC; i++)
  {
    pulse++;
    event_test_advance();
  }
  expired = mode == 1
                ? is_event_active() && get_event_time_remaining() == STAFF_EVENT_MUD_HOUR_TICKS
                : !is_event_active();
  if (mode == 1)
    end_staff_event(THE_PRISONER_EVENT);
  delayed = get_event_delay() == STAFF_EVENT_DELAY_CNST;
  for (i = 0; i < STAFF_EVENT_DELAY_CNST; i++)
  {
    pulse++;
    event_test_advance();
  }
  cleared = get_event_delay() == 0;
  event_runtime_find_type("staff-event.prisoner-presence", &type);
  event_runtime_type_live_count(type, &live);
  domain_event_runtime_shutdown();
  event_free_all();
  staffevent_data = saved_staff;
  character_list = saved_characters;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, active && expired && delayed && cleared);
  CuAssertIntEquals(tc, 0, (int)live);
}

void Test_gameplay_staff_agenda_preserves_hour_phase_and_expires_before_maintenance(CuTest *tc)
{
  verify_staff_agenda_lifecycle(tc, 0);
}

void Test_gameplay_staff_agenda_old_expiry_cannot_end_replacement(CuTest *tc)
{
  verify_staff_agenda_lifecycle(tc, 1);
}

void Test_gameplay_staff_agenda_rejects_start_before_announcement_when_unavailable(CuTest *tc)
{
  struct gameplay_fixture f;
  struct staffevent_struct saved_staff = staffevent_data;
  struct descriptor_data descriptor = {0};
  struct descriptor_data *saved_descriptors = descriptor_list;
  struct char_data *saved_characters = character_list;
  event_result_t result;
  bool silent, inactive;

  begin_gameplay_fixture(&f);
  event_free_all();
  event_init();
  staffevent_data.event_num = UNDEFINED_EVENT;
  staffevent_data.ticks_left = staffevent_data.delay = 0;
  character_list = NULL;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &f.actor;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  descriptor_list = &descriptor;
  f.actor.desc = &descriptor;
  staff_event_agenda_shutdown();
  result = start_staff_event(JACKALOPE_HUNT);
  silent = descriptor.small_outbuf[0] == '\0';
  inactive = !is_event_active() && character_list == NULL;
  domain_event_runtime_shutdown();
  event_free_all();
  f.actor.desc = NULL;
  descriptor_list = saved_descriptors;
  character_list = saved_characters;
  staffevent_data = saved_staff;
  ProtocolDestroy(descriptor.pProtocol);
  end_gameplay_fixture(&f);
  CuAssertIntEquals(tc, EVENT_ERROR_SCHEDULER, result);
  CuAssertTrue(tc, silent && inactive);
}

void Test_gameplay_staff_agenda_shutdown_discards_active_event_and_boot_delay_expires(CuTest *tc)
{
  struct gameplay_fixture f;
  struct staffevent_struct saved_staff = staffevent_data;
  unsigned long saved_pulse = pulse;
  bool admitted, forgotten, delayed, cleared;
  int i;

  begin_gameplay_fixture(&f);
  event_free_all();
  pulse = 0;
  event_init();
  staffevent_data.event_num = UNDEFINED_EVENT;
  staffevent_data.ticks_left = 0;
  staffevent_data.delay = 3;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  delayed = get_event_delay() == 3;
  for (i = 0; i < 3 * SECS_PER_MUD_HOUR * PASSES_PER_SEC; i++)
  {
    pulse++;
    event_test_advance();
  }
  cleared = get_event_delay() == 0;
  admitted = set_event_state(THE_PRISONER_EVENT, 10);
  domain_event_runtime_shutdown();
  forgotten = !is_event_active();
  event_free_all();
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  forgotten = forgotten && !is_event_active() && get_event_time_remaining() == 0;
  domain_event_runtime_shutdown();
  event_free_all();
  staffevent_data = saved_staff;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);
  CuAssertTrue(tc, delayed && cleared && admitted && forgotten);
}


static void capture_terminal_cast(const struct domain_event_context *context, void *data)
{
  const struct domain_activity_transitioned *event = context->payload;

  if (event->activity_type == PRIMARY_ACTIVITY_CASTING &&
      (event->current_state == PRIMARY_ACTIVITY_STATE_CANCELLED ||
       event->current_state == PRIMARY_ACTIVITY_STATE_COMPLETED))
    *(struct domain_activity_transitioned *)data = *event;
}

/* Production command, cast admission, resource debit and native reaction dispatch. */
static void verify_counterspell_reaction(CuTest *tc, int scenario)
{
  struct gameplay_fixture f;
  struct char_data competitor;
  struct player_special_data competitor_specials = {0};
  bool competing = scenario == 11 || scenario == 12;
  struct player_special_data specials = {0};
  struct player_special_data caster_specials = {0};
  struct char_data *saved_characters = character_list;
  struct spell_info_type saved_spell = spell_info[SPELL_CURE_LIGHT];
  int saved_mode = CONFIG_SPELLCASTING_TIME_MODE;
  int saved_prep = CONFIG_DIVINE_PREP_TIME;
  int saved_pk = CONFIG_PK_ALLOWED;
  unsigned long saved_pulse = pulse;
  struct primary_activity_snapshot original;
  struct domain_activity_transitioned terminal = {0};
  struct domain_event_subscription_config observer = {0};
  struct domain_event_subscription_handle subscription;
  struct primary_activity_snapshot replacement;
  struct domain_event_bus_stats before_admission;
  struct domain_event_bus_stats after_admission;
  bool retained;
  int metamagic = METAMAGIC_NONE;

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  event_init();
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.player.name = CuMutableString("watcher");
  f.victim.player.name = CuMutableString("caster");
  f.actor.next = &f.victim;
  character_list = &f.actor;
  f.rooms[0].light = 1;
  GET_CLASS(&f.actor) = CLASS_CLERIC;
  CLASS_LEVEL((&f.actor), CLASS_CLERIC) = 10;
  GET_ABILITY(&f.actor, ABILITY_SPELLCRAFT) = 100;
  f.actor.real_abils.wis = f.actor.aff_abils.wis = 18;
  GET_CLASS(&f.victim) = CLASS_CLERIC;
  GET_HIT(&f.victim) = 10;
  GET_MAX_HIT(&f.victim) = 100;
  CONFIG_SPELLCASTING_TIME_MODE = 1;
  CONFIG_DIVINE_PREP_TIME = 1;
  memset(&spell_info[SPELL_CURE_LIGHT], 0, sizeof(spell_info[SPELL_CURE_LIGHT]));
  spell_info[SPELL_CURE_LIGHT].name = "cure light";
  spell_info[SPELL_CURE_LIGHT].min_position = POS_FIGHTING;
  spell_info[SPELL_CURE_LIGHT].min_level[CLASS_CLERIC] = 1;
  spell_info[SPELL_CURE_LIGHT].targets = TAR_CHAR_ROOM;
  spell_info[SPELL_CURE_LIGHT].routines = MAG_POINTS;
  spell_info[SPELL_CURE_LIGHT].time = scenario == 6 ? 0 : 1;
  if (scenario == 6)
  {
    REMOVE_BIT_AR(MOB_FLAGS(&f.victim), MOB_ISNPC);
    f.victim.player_specials = &caster_specials;
    CLASS_LEVEL((&f.victim), CLASS_CLERIC) = 10;
    f.victim.real_abils.wis = f.victim.aff_abils.wis = 18;
    GET_SKILL(&f.victim, SPELL_CURE_LIGHT) = 99;
    CONFIG_PK_ALLOWED = TRUE;
    SET_BIT_AR(PRF_FLAGS(&f.actor), PRF_PVP);
    SET_BIT_AR(PRF_FLAGS(&f.victim), PRF_PVP);
    collection_add(&f.victim, CLASS_CLERIC, SPELL_CURE_LIGHT, 0, 0, 0);
  }
  if (scenario != 4)
    collection_add(&f.actor, CLASS_CLERIC, SPELL_CURE_LIGHT, 0, 0, 0);
  if (competing)
  {
    initialize_test_npc(&competitor, "the other counterer", 0);
    REMOVE_BIT_AR(MOB_FLAGS(&competitor), MOB_ISNPC);
    competitor.player_specials = &competitor_specials;
    competitor.player.name = CuMutableString("counterer");
    GET_CLASS(&competitor) = CLASS_CLERIC;
    CLASS_LEVEL((&competitor), CLASS_CLERIC) = 10;
    GET_ABILITY(&competitor, ABILITY_SPELLCRAFT) = 100;
    competitor.real_abils.wis = competitor.aff_abils.wis = 18;
    f.victim.next = &competitor;
    f.victim.next_in_room = &competitor;
    collection_add(&competitor, CLASS_CLERIC, SPELL_CURE_LIGHT, 0, 0, 0);
  }
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  observer.type = DOMAIN_EVENT_ACTIVITY_TRANSITIONED;
  observer.topic = (struct domain_event_topic){DOMAIN_EVENT_TOPIC_SUBJECT,
                                               domain_event_character_handle(&f.victim)};
  observer.owner = domain_event_character_handle(&f.actor);
  observer.identity = "test.counterspell.terminal";
  observer.handler = capture_terminal_cast;
  observer.handler_context = &terminal;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &observer, &subscription));
  if (scenario == 7 || scenario == 8)
    SET_BIT_AR(AFF_FLAGS(&f.actor), AFF_DEAF);
  if (scenario == 5)
    metamagic = METAMAGIC_SILENT | METAMAGIC_STILL;
  else if (scenario == 7 || scenario == 9 || scenario == 10)
    metamagic = METAMAGIC_STILL;
  else if (scenario == 8)
    metamagic = METAMAGIC_SILENT;
  if (scenario == 13)
  {
    domain_event_bus_get_stats(domain_event_runtime_bus(), &before_admission);
    ready_action_runtime_shutdown();
  }
  if (scenario == 12)
    do_ready(&competitor, "counterspell caster on casting", 0, 0);
  do_ready(&f.actor, "counterspell caster on casting", 0, 0);
  if (scenario == 11)
    do_ready(&competitor, "counterspell caster on casting", 0, 0);
  if (competing)
  {
    CuAssertPtrNotNull(tc, competitor.ready_action);
    CuAssertTrue(tc, !is_action_available(&competitor, atSTANDARD, false));
  }
  if (scenario == 13)
  {
    domain_event_bus_get_stats(domain_event_runtime_bus(), &after_admission);
    CuAssertPtrEquals(tc, NULL, f.actor.ready_action);
    CuAssertTrue(tc, is_action_available(&f.actor, atSTANDARD, false));
    CuAssertTrue(tc, is_spell_in_collection(&f.actor, CLASS_CLERIC, SPELL_CURE_LIGHT, 0));
    CuAssertPtrEquals(tc, NULL, SPELL_PREP_QUEUE(&f.actor, CLASS_CLERIC));
    CuAssertTrue(tc, before_admission.live_subscription_count ==
                         after_admission.live_subscription_count);
    goto counterspell_cleanup;
  }
  CuAssertPtrNotNull(tc, f.actor.ready_action);
  CuAssertTrue(tc, !is_action_available(&f.actor, atSTANDARD, false));
  if (scenario == 14)
    ready_action_runtime_shutdown();
  CuAssertIntEquals(tc, 1, cast_spell(&f.victim, &f.victim, NULL, SPELL_CURE_LIGHT, metamagic));
  if (scenario != 6)
    CuAssertTrue(tc, primary_activity_snapshot(&f.victim, &original));
  else
    CuAssertTrue(tc, !primary_activity_snapshot(&f.victim, &original));
  if (scenario == 1)
    SET_BIT_AR(AFF_FLAGS(&f.actor), AFF_BLIND);
  if (scenario == 9)
    SET_BIT_AR(AFF_FLAGS(&f.actor), AFF_DEAF);
  if (scenario == 2)
  {
    CuAssertTrue(tc, primary_activity_cancel_id(&f.victim, original.id,
                                                PRIMARY_ACTIVITY_END_PLAYER_CANCELLED, false));
    CuAssertIntEquals(tc, 1, cast_spell(&f.victim, &f.victim, NULL, SPELL_CURE_LIGHT, 0));
    CuAssertTrue(tc, primary_activity_snapshot(&f.victim, &replacement));
    CuAssertTrue(tc, replacement.id != original.id);
    CuAssertTrue(tc, !primary_activity_cancel_id(&f.victim, original.id,
                                                 PRIMARY_ACTIVITY_END_COUNTERED, false));
  }
  if (scenario == 3 || scenario == 12)
    pulse += (unsigned long)(CASTING_TIME(&f.victim) + 1U) * PASSES_PER_SEC;
  else
    pulse++;
  event_test_advance();
  retained = is_spell_in_collection(&f.actor, CLASS_CLERIC, SPELL_CURE_LIGHT, 0);
  if (scenario == 0 || scenario == 3 || scenario == 8 || scenario == 10 || competing)
  {
    CuAssertTrue(tc, !IS_CASTING(&f.victim));
    CuAssertTrue(tc, terminal.activity_id == original.id);
    CuAssertIntEquals(tc, PRIMARY_ACTIVITY_STATE_CANCELLED, terminal.current_state);
    CuAssertIntEquals(tc, PRIMARY_ACTIVITY_END_COUNTERED, terminal.end_reason);
    if (competing)
    {
      CuAssertIntEquals(
          tc, 1, retained + is_spell_in_collection(&competitor, CLASS_CLERIC, SPELL_CURE_LIGHT, 0));
      CuAssertIntEquals(tc, 1,
                        (SPELL_PREP_QUEUE(&f.actor, CLASS_CLERIC) != NULL) +
                            (SPELL_PREP_QUEUE(&competitor, CLASS_CLERIC) != NULL));
      CuAssertPtrEquals(tc, NULL, competitor.ready_action);
      CuAssertTrue(tc, !is_action_available(&competitor, atSTANDARD, false));
    }
    else
    {
      CuAssertTrue(tc, !retained);
      CuAssertPtrNotNull(tc, SPELL_PREP_QUEUE(&f.actor, CLASS_CLERIC));
    }
  }
  else
  {
    CuAssertTrue(tc, IS_CASTING(&f.victim) == (scenario != 6));
    CuAssertTrue(tc, retained == (scenario != 4));
    CuAssertPtrEquals(tc, NULL, SPELL_PREP_QUEUE(&f.actor, CLASS_CLERIC));
  }
  if (scenario == 5 || scenario == 6 || scenario == 7)
  {
    CuAssertPtrNotNull(tc, f.actor.ready_action);
    ready_action_cancel(&f.actor, false);
  }
  else
    CuAssertPtrEquals(tc, NULL, f.actor.ready_action);
  CuAssertTrue(tc, !is_action_available(&f.actor, atSTANDARD, false));
counterspell_cleanup:
  domain_event_runtime_shutdown();
  event_free_all();
  if (scenario == 6)
  {
    clear_collection_by_class(&f.victim, CLASS_CLERIC);
    clear_prep_queue_by_class(&f.victim, CLASS_CLERIC);
  }
  if (competing)
  {
    clear_collection_by_class(&competitor, CLASS_CLERIC);
    clear_prep_queue_by_class(&competitor, CLASS_CLERIC);
    if (competitor.events != NULL)
      free_list(competitor.events);
    f.victim.next = NULL;
  }
  clear_collection_by_class(&f.actor, CLASS_CLERIC);
  clear_prep_queue_by_class(&f.actor, CLASS_CLERIC);
  if (f.actor.events != NULL)
    free_list(f.actor.events);
  if (f.victim.events != NULL)
    free_list(f.victim.events);
  CONFIG_SPELLCASTING_TIME_MODE = (ubyte)saved_mode;
  CONFIG_DIVINE_PREP_TIME = saved_prep;
  CONFIG_PK_ALLOWED = saved_pk;
  spell_info[SPELL_CURE_LIGHT] = saved_spell;
  character_list = saved_characters;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);
}

void Test_gameplay_counterspell_consumes_one_preparation_and_cancels_real_cast(CuTest *tc)
{
  verify_counterspell_reaction(tc, 0);
}

void Test_gameplay_counterspell_rechecks_visibility_without_spending_spell(CuTest *tc)
{
  verify_counterspell_reaction(tc, 1);
}

void Test_gameplay_counterspell_never_cancels_a_replacement_cast(CuTest *tc)
{
  verify_counterspell_reaction(tc, 2);
}

void Test_gameplay_counterspell_precedes_later_overdue_cast_completion(CuTest *tc)
{
  verify_counterspell_reaction(tc, 3);
}

void Test_gameplay_counterspell_requires_matching_resource(CuTest *tc)
{
  verify_counterspell_reaction(tc, 4);
}


void Test_gameplay_counterspell_cannot_observe_silent_still_cast(CuTest *tc)
{
  verify_counterspell_reaction(tc, 5);
}

void Test_gameplay_counterspell_does_not_delay_or_react_to_instant_cast(CuTest *tc)
{
  verify_counterspell_reaction(tc, 6);
}


struct committed_attack_trace
{
  unsigned int count;
  uint64_t first_attempt_id;
  struct domain_attack_committed last;
  struct char_data *forget_attacker;
};

static void capture_committed_attack(const struct domain_event_context *context, void *data)
{
  struct committed_attack_trace *trace = data;

  if (trace->count == 0U)
    trace->first_attempt_id =
        ((const struct domain_attack_committed *)context->payload)->attempt_id;
  trace->count++;
  trace->last = *(const struct domain_attack_committed *)context->payload;
  if (trace->forget_attacker != NULL)
    domain_event_world_forget_character(trace->forget_attacker);
}

static struct obj_data *attack_test_object(const char *name, int type, int subtype)
{
  struct obj_data *object = create_obj();

  object->name = strdup(name);
  object->short_description = strdup(name);
  object->description = strdup(name);
  GET_OBJ_TYPE(object) = type;
  GET_OBJ_VAL(object, 0) = subtype;
  GET_OBJ_BOUND_ID(object) = NOBODY;
  return object;
}

/* P/O are the original hands; T/F are Four Arms' lower hands. Each | separates
 * the actual two-second phase deadlines. Expectations come from the pinned
 * historical clauses, including the unusual bonus-offhand phase-1 allocation. */
static void verify_restored_melee_phases(CuTest *tc, int level, bool hasted, bool four_arms,
                                         bool staggered, int spent_action, const char *expected)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct char_data *saved_characters = character_list;
  struct restoration_attack_trace trace = {0};
  struct domain_event_subscription_config observer = {0};
  struct domain_event_subscription_handle subscription;
  unsigned long saved_pulse = pulse, start = 27000U;
  unsigned int index, cursor = 0;
  int tick, phase, slot, bab;
  bool joined, deadlines = true, actions;
  char actual[132] = {0};

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  pulse = start;
  event_init();
  if (class_list[CLASS_WARRIOR].name == NULL)
    load_class_list();
  if (spell_info[SPELL_MAGE_ARMOR].name == NULL ||
      spell_info[SPELL_MAGE_ARMOR].name == unused_spellname)
    mag_assign_spells();
  load_weapons();
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.player.name = CuMutableString("dualwielder");
  f.actor.player.title = CuMutableString("");
  f.actor.next = &f.victim;
  character_list = &f.actor;
  f.rooms[0].light = 1;
  GET_LEVEL(&f.actor) = level;
  GET_CLASS(&f.actor) = CLASS_WARRIOR;
  CLASS_LEVEL((&f.actor), CLASS_WARRIOR) = level;
  f.actor.real_abils.str = f.actor.aff_abils.str = 18;
  f.actor.real_abils.dex = f.actor.aff_abils.dex = 18;
  f.actor.real_abils.con = f.actor.aff_abils.con = 18;
  SET_FEAT(&f.actor, FEAT_TWO_WEAPON_FIGHTING, 1);
  SET_FEAT(&f.actor, FEAT_IMPROVED_TWO_WEAPON_FIGHTING, 1);
  SET_FEAT(&f.actor, FEAT_GREATER_TWO_WEAPON_FIGHTING, 1);
  SET_FEAT(&f.actor, FEAT_PERFECT_TWO_WEAPON_FIGHTING, 1);
  if (four_arms)
    SET_FEAT(&f.actor, FEAT_FOUR_ARMS, 1);
  equip_char(&f.actor, attack_test_object("first dagger", ITEM_WEAPON, WEAPON_TYPE_DAGGER),
             WEAR_WIELD_1);
  equip_char(&f.actor, attack_test_object("second dagger", ITEM_WEAPON, WEAPON_TYPE_DAGGER),
             WEAR_WIELD_OFFHAND);
  if (four_arms)
  {
    equip_char(&f.actor, attack_test_object("third dagger", ITEM_WEAPON, WEAPON_TYPE_DAGGER),
               WEAR_WIELD_3);
    equip_char(&f.actor, attack_test_object("fourth dagger", ITEM_WEAPON, WEAPON_TYPE_DAGGER),
               WEAR_WIELD_4);
  }
  if (hasted)
    SET_BIT_AR(AFF_FLAGS(&f.actor), AFF_HASTE);
  if (staggered)
    SET_BIT_AR(AFF_FLAGS(&f.actor), AFF_STAGGERED);
  GET_HIT(&f.actor) = GET_MAX_HIT(&f.actor) = 100000;
  GET_HIT(&f.victim) = GET_MAX_HIT(&f.victim) = 100000;
  GET_HITROLL(&f.actor) = 100;
  GET_HITROLL(&f.victim) = -100;
  GET_ATTACK_QUEUE(&f.actor) = create_attack_queue();
  GET_ATTACK_QUEUE(&f.victim) = create_attack_queue();
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &f.actor;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  f.actor.desc = &descriptor;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  trace.actor = &f.actor;
  observer.type = DOMAIN_EVENT_ATTACK_COMMITTED;
  observer.topic = (struct domain_event_topic){DOMAIN_EVENT_TOPIC_SUBJECT,
                                               domain_event_character_handle(&f.victim)};
  observer.owner = domain_event_character_handle(&f.actor);
  observer.identity = "test.restoration.melee.phases";
  observer.handler = restoration_capture_attack;
  observer.handler_context = &trace;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &observer, &subscription));
  FIGHTING(&f.actor) = &f.victim;
  FIGHTING(&f.victim) = &f.actor;
  joined = combat_encounter_join(&f.actor, &f.victim, ((long)(2 RL_SEC)));
  joined = combat_encounter_join(&f.victim, &f.actor, ((long)(4 RL_SEC))) && joined;
  if (spent_action >= 0)
    start_action_cooldown(&f.actor, (action_type)spent_action, 8 RL_SEC);
  bab = NUM_ATTACKS_BAB(&f.actor);
  circle_srandom(1234);
  for (tick = 0; tick <= 6 * PASSES_PER_SEC; tick++)
  {
    pulse++;
    event_test_advance();
  }
  actions = is_action_available(&f.actor, atSTANDARD, false) == (spent_action != atSTANDARD) &&
            is_action_available(&f.actor, atMOVE, false) == (spent_action != atMOVE) &&
            is_action_available(&f.actor, atSWIFT, false);
  for (index = 0; index < trace.attempts && index < 128U; index++)
    if (trace.pulses[index] != start + ((unsigned long)(2 RL_SEC)) &&
        trace.pulses[index] != start + ((unsigned long)(4 RL_SEC)) &&
        trace.pulses[index] != start + ((unsigned long)(6 RL_SEC)))
      deadlines = false;
  for (phase = 1; phase <= 3; phase++)
  {
    if (phase > 1)
      actual[cursor++] = '|';
    for (index = 0; index < trace.attempts && index < 128U; index++)
    {
      if (trace.pulses[index] != start + phase * ((unsigned long)(2 RL_SEC)))
        continue;
      switch (trace.kinds[index])
      {
      case ATTACK_TYPE_PRIMARY:
        actual[cursor++] = 'P';
        break;
      case ATTACK_TYPE_OFFHAND:
        actual[cursor++] = 'O';
        break;
      case ATTACK_TYPE_THIRD:
        actual[cursor++] = 'T';
        break;
      case ATTACK_TYPE_FOURTH:
        actual[cursor++] = 'F';
        break;
      default:
        actual[cursor++] = '?';
        break;
      }
    }
  }

  stop_fighting(&f.actor);
  stop_fighting(&f.victim);
  for (slot = 0; slot < NUM_WEARS; slot++)
    if (GET_EQ(&f.actor, slot) != NULL)
      extract_obj(unequip_char(&f.actor, slot));
  domain_event_runtime_shutdown();
  event_free_all();
  free_attack_queue(GET_ATTACK_QUEUE(&f.actor));
  free_attack_queue(GET_ATTACK_QUEUE(&f.victim));
  if (f.actor.events != NULL)
    free_list(f.actor.events);
  if (f.victim.events != NULL)
    free_list(f.victim.events);
  ProtocolDestroy(descriptor.pProtocol);
  if (descriptor.large_outbuf != NULL)
  {
    free(descriptor.large_outbuf->text);
    free(descriptor.large_outbuf);
  }
  f.actor.desc = NULL;
  character_list = saved_characters;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, joined);
  CuAssertIntEquals(tc, level, bab);
  CuAssertTrue(tc, deadlines);
  CuAssertTrue(tc, actions);
  CuAssertTrue(tc, trace.attempts < 128U);
  CuAssertStrEquals(tc, expected, actual);
}

void Test_combat_restoration_melee_low_bab_offhand_order(CuTest *tc)
{
  verify_restored_melee_phases(tc, 1, false, false, false, -1, "POO|OO|");
}

void Test_combat_restoration_melee_high_bab_offhand_order(CuTest *tc)
{
  verify_restored_melee_phases(tc, 16, false, false, false, -1, "PPOO|OPO|P");
}

void Test_combat_restoration_melee_haste_order(CuTest *tc)
{
  verify_restored_melee_phases(tc, 16, true, false, false, -1, "PPOO|OPO|PP");
}

void Test_combat_restoration_melee_four_arms_keeps_lower_hand_phases(CuTest *tc)
{
  verify_restored_melee_phases(tc, 16, false, true, false, -1, "PPOOFTF|OPOTF|PTTF");
}

void Test_combat_restoration_melee_staggered_keeps_all_phases(CuTest *tc)
{
  verify_restored_melee_phases(tc, 16, false, false, true, -1, "PPOO|OPO|P");
}

void Test_combat_restoration_melee_spent_move_suppresses_later_phases(CuTest *tc)
{
  verify_restored_melee_phases(tc, 16, false, false, false, atMOVE, "PPOO||");
}

void Test_combat_restoration_melee_spent_standard_suppresses_all_phases(CuTest *tc)
{
  verify_restored_melee_phases(tc, 16, false, false, false, atSTANDARD, "||");
}

/* Run a PC against an NPC wizard for six attack rotations and return the first
 * pulse at which the NPC visibly used its class behavior (started a timed cast
 * or damaged the PC, whose melee it cannot hit). Zero means it never did. */
static unsigned long first_npc_combat_behavior_pulse(CuTest *tc, int npc_level, bool classless)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct char_data *saved_characters = character_list;
  unsigned long saved_pulse = pulse, start = 31000U, observed = 0U;
  int tick;
  bool joined;

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  pulse = start;
  event_init();
  if (class_list[CLASS_WARRIOR].name == NULL)
    load_class_list();
  if (spell_info[SPELL_MAGE_ARMOR].name == NULL ||
      spell_info[SPELL_MAGE_ARMOR].name == unused_spellname)
    mag_assign_spells();
  if (spell_info[SPELL_MAGIC_MISSILE].min_level[CLASS_WIZARD] >= LVL_IMMORT)
    init_spell_levels();
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.player.name = CuMutableString("spelltarget");
  f.actor.player.title = CuMutableString("");
  f.actor.next = &f.victim;
  character_list = &f.actor;
  f.rooms[0].light = 1;
  GET_LEVEL(&f.actor) = 10;
  GET_CLASS(&f.actor) = CLASS_WARRIOR;
  CLASS_LEVEL((&f.actor), CLASS_WARRIOR) = 10;
  GET_LEVEL(&f.victim) = npc_level;
  GET_CLASS(&f.victim) = CLASS_WIZARD;
  if (classless)
    SET_BIT_AR(MOB_FLAGS(&f.victim), MOB_NOCLASS);
  /* Below a quarter of max hit points the wizard never tries to call a familiar. */
  GET_HIT(&f.actor) = GET_MAX_HIT(&f.actor) = 100000;
  GET_MAX_HIT(&f.victim) = 100000;
  GET_HIT(&f.victim) = 20000;
  GET_HITROLL(&f.actor) = -100;
  GET_HITROLL(&f.victim) = -100;
  GET_ATTACK_QUEUE(&f.actor) = create_attack_queue();
  GET_ATTACK_QUEUE(&f.victim) = create_attack_queue();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  FIGHTING(&f.actor) = &f.victim;
  FIGHTING(&f.victim) = &f.actor;
  joined = combat_encounter_join(&f.actor, &f.victim, ((long)(2 RL_SEC)));
  joined = combat_encounter_join(&f.victim, &f.actor, ((long)(4 RL_SEC))) && joined;
  circle_srandom(4321);
  for (tick = 0; tick <= 40 * PASSES_PER_SEC; tick++)
  {
    pulse++;
    event_test_advance();
    if (observed == 0U && (IS_CASTING(&f.victim) || GET_HIT(&f.actor) < 100000))
      observed = pulse;
  }

  stop_fighting(&f.actor);
  stop_fighting(&f.victim);
  domain_event_runtime_shutdown();
  event_free_all();
  free_attack_queue(GET_ATTACK_QUEUE(&f.actor));
  free_attack_queue(GET_ATTACK_QUEUE(&f.victim));
  if (f.actor.events != NULL)
    free_list(f.actor.events);
  if (f.victim.events != NULL)
    free_list(f.victim.events);
  character_list = saved_characters;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, joined);
  return observed == 0U ? 0U : observed - start;
}

void Test_combat_restoration_npc_wizard_acts_once_per_rotation(CuTest *tc)
{
  unsigned long observed = first_npc_combat_behavior_pulse(tc, 10, false);

  /* The NPC's phase 1 falls four seconds after joining and every six after. */
  CuAssertTrue(tc, observed != 0U);
  CuAssertIntEquals(tc, (int)observed,
                    (int)(4 RL_SEC) + (int)(6 RL_SEC) * (int)(((int)observed - (int)(4 RL_SEC)) /
                                                              (int)(6 RL_SEC)));
}

void Test_noclass_skips_default_wizard_in_combat(CuTest *tc)
{
  CuAssertIntEquals(tc, 0, (int)first_npc_combat_behavior_pulse(tc, 10, true));
}

void Test_noclass_skips_prebuff_work_but_keeps_aggression(CuTest *tc)
{
  struct gameplay_fixture f;
  struct char_data *mob = &f.victim;

  begin_gameplay_fixture(&f);
  GET_MOB_RNUM(mob) = 0;
  GET_CLASS(mob) = CLASS_WIZARD;
  CuAssertIntEquals(tc, MOBILE_WORK_ROOM_REACTION, mobile_activity_room_reaction_reasons(mob));
  SET_BIT_AR(MOB_FLAGS(mob), MOB_NOCLASS);
  CuAssertIntEquals(tc, MOBILE_WORK_NONE, mobile_activity_room_reaction_reasons(mob));
  GET_CLASS(mob) = CLASS_SORCERER;
  MOB_KNOWS_SPELL(mob, SPELL_FIREBALL) = true;
  CuAssertIntEquals(tc, MOBILE_WORK_NONE, mobile_activity_room_reaction_reasons(mob));
  SET_BIT_AR(MOB_FLAGS(mob), MOB_AGGRESSIVE);
  CuAssertIntEquals(tc, MOBILE_WORK_ROOM_REACTION, mobile_activity_room_reaction_reasons(mob));
  end_gameplay_fixture(&f);
}

void Test_combat_restoration_npc_below_newbie_level_only_melees(CuTest *tc)
{
  CuAssertIntEquals(tc, 0, (int)first_npc_combat_behavior_pulse(tc, NEWBIE_LEVEL, false));
}

static void verify_committed_attack_boundary(CuTest *tc, int scenario)
{
  struct gameplay_fixture f;
  struct script_data script = {0};
  struct trig_data trigger = {0};
  struct cmdlist_element command = {0};
  struct player_special_data defender_specials = {0};
  struct obj_data *weapon = NULL;
  struct domain_entity_handle weapon_handle = {0};
  struct domain_entity_handle pouch_handle = {0};
  struct domain_entity_handle projectile_handle = {0};
  struct domain_event_subscription_handle nested_subscription;
  struct char_data *saved_characters = character_list;
  struct domain_event_subscription_config config = {0};
  struct domain_event_subscription_handle subscription;
  struct committed_attack_trace trace = {0};
  struct domain_entity_handle attacker;
  struct domain_entity_handle defender;
  int result;

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  event_init();
  GET_ATTACK_QUEUE(&f.actor) = create_attack_queue();
  GET_ATTACK_QUEUE(&f.victim) = create_attack_queue();
  f.actor.next = &f.victim;
  character_list = &f.actor;
  f.rooms[0].light = 1;
  f.actor.player.name = CuMutableString("attacker");
  f.victim.player.name = CuMutableString("target");
  GET_HIT(&f.victim) = GET_MAX_HIT(&f.victim) = 100000;
  if (scenario == 2)
    SET_BIT_AR(ROOM_FLAGS(0), ROOM_PEACEFUL);
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  attacker = domain_event_character_handle(&f.actor);
  defender = domain_event_character_handle(&f.victim);
  config.type = DOMAIN_EVENT_ATTACK_COMMITTED;
  config.topic = (struct domain_event_topic){DOMAIN_EVENT_TOPIC_SUBJECT, defender};
  config.owner = defender;
  config.identity = "test.attack.committed";
  config.handler = capture_committed_attack;
  config.handler_context = &trace;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &config, &subscription));
  if (scenario == 4)
    trace.forget_attacker = &f.actor;
  if (scenario == 9 || scenario == 10)
  {
    struct obj_data *pouch;
    struct obj_data *projectile;

    load_weapons();
    weapon = attack_test_object("bow", ITEM_WEAPON, WEAPON_TYPE_LONG_BOW);
    pouch = attack_test_object("pouch", ITEM_AMMO_POUCH, 10);
    projectile = attack_test_object("arrow", ITEM_MISSILE, AMMO_TYPE_ARROW);
    equip_char(&f.actor, weapon, WEAR_WIELD_1);
    equip_char(&f.actor, pouch, WEAR_AMMO_POUCH);
    obj_to_obj(projectile, pouch);
    weapon_handle = domain_event_object_handle(weapon);
    pouch_handle = domain_event_object_handle(pouch);
    projectile_handle = domain_event_object_handle(projectile);
    if (scenario == 9)
    {
      IN_ROOM(&f.victim) = 1;
      f.actor.next_in_room = NULL;
      f.rooms[1].people = &f.victim;
    }
  }
  if ((scenario >= 5 && scenario <= 7) || scenario == 10)
  {
    script.types = MTRIG_FIGHT;
    script.trig_list = &trigger;
    trigger.trigger_type = MTRIG_FIGHT;
    trigger.narg = 100;
    trigger.name = CuMutableString("attack entry mutation");
    trigger.nr = NOTHING;
    trigger.cmdlist = &command;
    command.cmd = CuMutableString(scenario == 5    ? "mteleport target 101"
                                  : scenario == 6  ? "mgoto 101"
                                  : scenario == 10 ? "mjunk all.pouch"
                                                   : "mjunk all.sword");
    SCRIPT(&f.actor) = &script;
    FIGHTING(&f.actor) = &f.victim;
    if (scenario == 7)
    {
      load_weapons();
      weapon = attack_test_object("sword", ITEM_WEAPON, WEAPON_TYPE_LONG_SWORD);
      equip_char(&f.actor, weapon, WEAR_WIELD_1);
      weapon_handle = domain_event_object_handle(weapon);
    }
  }
  if (scenario == 8)
  {
    REMOVE_BIT_AR(MOB_FLAGS(&f.victim), MOB_ISNPC);
    f.victim.player_specials = &defender_specials;
    CLASS_LEVEL((&f.victim), CLASS_WARRIOR) = 10;
    GET_ABILITY(&f.victim, ABILITY_TOTAL_DEFENSE) = 100;
    GET_HITROLL(&f.victim) = 100;
    GET_HIT(&f.actor) = GET_MAX_HIT(&f.actor) = 100000;
    TOTAL_DEFENSE(&f.victim) = 1;
    SET_BIT_AR(AFF_FLAGS(&f.victim), AFF_TOTAL_DEFENSE);
    config.topic = (struct domain_event_topic){DOMAIN_EVENT_TOPIC_SUBJECT, attacker};
    config.identity = "test.attack.riposte";
    CuAssertIntEquals(
        tc, DOMAIN_EVENT_OK,
        domain_event_subscribe(domain_event_runtime_bus(), &config, &nested_subscription));
  }
  /* Equipment setup recalculates hitroll; select the outcome afterward. */
  GET_HITROLL(&f.actor) = scenario == 0 || scenario == 8 || scenario == 9 ? -100 : 100;
  circle_srandom(1234);
  result = hit(&f.actor, &f.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0,
               scenario == 3 || scenario == 9 || scenario == 10 ? ATTACK_TYPE_RANGED
                                                                : ATTACK_TYPE_PRIMARY);
  CuAssertIntEquals(
      tc,
      scenario == 2 || scenario == 3 || (scenario >= 5 && scenario <= 7) || scenario == 10 ? 0
      : scenario == 8                                                                      ? 2
                                                                                           : 1,
      trace.count);
  if (trace.count != 0U)
  {
    CuAssertTrue(tc, trace.last.attempt_id != 0U);
    CuAssertTrue(
        tc, domain_entity_handle_equal(scenario == 8 ? defender : attacker, trace.last.attacker));
    CuAssertTrue(
        tc, domain_entity_handle_equal(scenario == 8 ? attacker : defender, trace.last.defender));
    if (scenario == 8)
      CuAssertTrue(tc, trace.last.attempt_id > trace.first_attempt_id);
    CuAssertTrue(tc,
                 domain_entity_handle_equal(domain_event_room_handle(0), trace.last.origin_room));
  }
  if (scenario != 1)
  {
    CuAssertIntEquals(tc, 0, result);
    CuAssertIntEquals(tc, 100000, GET_HIT(&f.victim));
  }
  else
    CuAssertTrue(tc, result > 0 && GET_HIT(&f.victim) < 100000);
  if (scenario == 5)
    CuAssertIntEquals(tc, 1, IN_ROOM(&f.victim));
  if (scenario == 6)
    CuAssertIntEquals(tc, 1, IN_ROOM(&f.actor));
  if (scenario == 7)
  {
    CuAssertPtrEquals(tc, NULL, GET_EQ(&f.actor, WEAR_WIELD_1));
    CuAssertPtrEquals(
        tc, NULL,
        domain_event_resolve(domain_event_runtime_bus(), weapon_handle, DOMAIN_ENTITY_OBJECT));
  }
  if (scenario == 9 || scenario == 10)
  {
    struct obj_data *live_projectile =
        domain_event_resolve(domain_event_runtime_bus(), projectile_handle, DOMAIN_ENTITY_OBJECT);
    struct obj_data *live_pouch =
        domain_event_resolve(domain_event_runtime_bus(), pouch_handle, DOMAIN_ENTITY_OBJECT);
    if (scenario == 9)
    {
      CuAssertTrue(tc, live_projectile == NULL || IN_ROOM(live_projectile) == 1);
      CuAssertPtrNotNull(tc, live_pouch);
      CuAssertPtrEquals(tc, NULL, live_pouch->contains);
    }
    else
    {
      CuAssertPtrEquals(tc, NULL, live_projectile);
      CuAssertPtrEquals(tc, NULL, live_pouch);
      CuAssertPtrEquals(tc, NULL, GET_EQ(&f.actor, WEAR_AMMO_POUCH));
    }
    if (live_projectile != NULL)
      extract_obj(live_projectile);
    if (live_pouch != NULL)
      extract_obj(live_pouch);
    extract_obj(weapon);
  }
  SCRIPT(&f.actor) = NULL;
  free_varlist(trigger.var_list);
  domain_event_runtime_shutdown();
  event_free_all();
  if (f.actor.events != NULL)
    free_list(f.actor.events);
  if (f.victim.events != NULL)
    free_list(f.victim.events);
  free_attack_queue(GET_ATTACK_QUEUE(&f.actor));
  free_attack_queue(GET_ATTACK_QUEUE(&f.victim));
  GET_ATTACK_QUEUE(&f.actor) = GET_ATTACK_QUEUE(&f.victim) = NULL;
  character_list = saved_characters;
  end_gameplay_fixture(&f);
}

void Test_gameplay_committed_attack_includes_a_real_miss(CuTest *tc)
{
  verify_committed_attack_boundary(tc, 0);
}

void Test_gameplay_committed_attack_precedes_a_real_hit(CuTest *tc)
{
  verify_committed_attack_boundary(tc, 1);
}

void Test_gameplay_peaceful_rejection_does_not_commit_attack(CuTest *tc)
{
  verify_committed_attack_boundary(tc, 2);
}

void Test_gameplay_missing_projectile_does_not_commit_attack(CuTest *tc)
{
  verify_committed_attack_boundary(tc, 3);
}

void Test_gameplay_committed_attack_observer_retirement_aborts_borrowed_context(CuTest *tc)
{
  verify_committed_attack_boundary(tc, 4);
}


static void verify_ally_readiness(CuTest *tc, int scenario)
{
  struct gameplay_fixture f;
  struct char_data foe;
  struct player_special_data specials = {0};
  struct char_data *saved_characters = character_list;
  unsigned long saved_pulse = pulse;
  struct domain_event_subscription_config config = {0};
  struct domain_event_subscription_handle subscription;
  struct committed_attack_trace retaliation = {0};
  struct attack_action_data *queued;

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  event_init();
  initialize_test_npc(&foe, "the attacker", 0);
  foe.player.name = CuMutableString("foe");
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.player.name = CuMutableString("protector");
  f.victim.player.name = CuMutableString("ally");
  f.victim.master = scenario == 6 ? NULL : &f.actor;
  f.actor.next = &f.victim;
  f.victim.next = &foe;
  character_list = &f.actor;
  f.victim.next_in_room = &foe;
  f.rooms[0].light = 1;
  GET_CLASS(&f.actor) = CLASS_WARRIOR;
  CLASS_LEVEL((&f.actor), CLASS_WARRIOR) = 10;
  GET_HITROLL(&f.actor) = 100;
  GET_DAMROLL(&f.actor) = 20;
  GET_HITROLL(&foe) = scenario == 1 ? 100 : -100;
  GET_HIT(&foe) = GET_MAX_HIT(&foe) = 100000;
  GET_HIT(&f.victim) = GET_MAX_HIT(&f.victim) = 100000;
  GET_ATTACK_QUEUE(&f.actor) = create_attack_queue();
  GET_ATTACK_QUEUE(&f.victim) = create_attack_queue();
  GET_ATTACK_QUEUE(&foe) = create_attack_queue();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  config.type = DOMAIN_EVENT_ATTACK_COMMITTED;
  config.topic =
      (struct domain_event_topic){DOMAIN_EVENT_TOPIC_SUBJECT, domain_event_character_handle(&foe)};
  config.owner = domain_event_character_handle(&f.actor);
  config.identity = "test.ally.retaliation";
  config.handler = capture_committed_attack;
  config.handler_context = &retaliation;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &config, &subscription));
  do_ready(&f.actor, "attack on ally ally attacked", 0, 0);
  if (scenario == 6)
  {
    CuAssertPtrEquals(tc, NULL, f.actor.ready_action);
    CuAssertTrue(tc, is_action_available(&f.actor, atSTANDARD, false));
  }
  else
  {
    CuAssertPtrNotNull(tc, f.actor.ready_action);
    CuAssertTrue(tc, !is_action_available(&f.actor, atSTANDARD, false));
    if (scenario == 5)
      f.victim.master = NULL;
    if (scenario == 7)
      SET_BIT_AR(AFF_FLAGS(&f.actor), AFF_BLIND);
    if (scenario == 10)
    {
      domain_event_runtime_character_died(&f.victim, &foe);
      CuAssertPtrEquals(tc, NULL, f.actor.ready_action);
    }
    circle_srandom(1234);
    (void)hit(&foe, &f.victim, TYPE_UNDEFINED, DAM_RESERVED_DBC, 0, ATTACK_TYPE_PRIMARY);
    CuAssertIntEquals(tc, 100000, GET_HIT(&foe));
    if (scenario == 1)
      CuAssertTrue(tc, GET_HIT(&f.victim) < 100000);
    else
      CuAssertIntEquals(tc, 100000, GET_HIT(&f.victim));
    if (scenario == 2)
      domain_event_runtime_character_moved(&foe, 0, 1, NORTH);
    if (scenario == 8)
      domain_event_runtime_character_died(&foe, NULL);
    if (scenario == 9)
      domain_event_runtime_character_extracted(&foe, 0U);
    if (scenario == 3)
    {
      domain_event_runtime_character_died(&f.victim, &foe);
      domain_event_world_forget_character(&f.victim);
      CuAssertPtrNotNull(tc, f.actor.ready_action);
    }
    if (scenario == 4)
    {
      domain_event_runtime_attack_committed(&foe, &f.victim, ATTACK_TYPE_PRIMARY);
      domain_event_runtime_attack_committed(&f.actor, &f.victim, ATTACK_TYPE_PRIMARY);
    }
    queued = calloc(1U, sizeof(*queued));
    queued->attack_type = AA_KICK;
    queued->argument = strdup("foe");
    enqueue_attack(GET_ATTACK_QUEUE(&f.actor), queued);
    circle_srandom(1234);
    pulse++;
    event_test_advance();
    CuAssertIntEquals(tc, scenario == 2 || scenario == 5 || scenario == 7 || scenario >= 8 ? 0 : 1,
                      retaliation.count);
    CuAssertIntEquals(tc, 1, pending_attacks(&f.actor));
    if (retaliation.count != 0U)
    {
      CuAssertTrue(tc, GET_HIT(&foe) < 100000);
      CuAssertPtrEquals(tc, NULL, f.actor.ready_action);
    }
    else
      CuAssertIntEquals(tc, 100000, GET_HIT(&foe));
  }
  ready_action_cancel(&f.actor, false);
  domain_event_runtime_shutdown();
  event_free_all();
  free_attack_queue(GET_ATTACK_QUEUE(&f.actor));
  free_attack_queue(GET_ATTACK_QUEUE(&f.victim));
  free_attack_queue(GET_ATTACK_QUEUE(&foe));
  GET_ATTACK_QUEUE(&f.actor) = GET_ATTACK_QUEUE(&f.victim) = GET_ATTACK_QUEUE(&foe) = NULL;
  if (f.actor.events != NULL)
    free_list(f.actor.events);
  if (f.victim.events != NULL)
    free_list(f.victim.events);
  if (foe.events != NULL)
    free_list(foe.events);
  f.victim.master = NULL;
  f.victim.next = NULL;
  character_list = saved_characters;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);
}

void Test_gameplay_ally_readiness_reacts_to_miss_with_one_reserved_strike(CuTest *tc)
{
  verify_ally_readiness(tc, 0);
}

void Test_gameplay_ally_readiness_reacts_after_the_triggering_damage(CuTest *tc)
{
  verify_ally_readiness(tc, 1);
}

void Test_gameplay_ally_readiness_cancels_when_bound_attacker_leaves(CuTest *tc)
{
  verify_ally_readiness(tc, 2);
}

void Test_gameplay_ally_readiness_survives_ally_death_after_claim(CuTest *tc)
{
  verify_ally_readiness(tc, 3);
}

void Test_gameplay_ally_readiness_claims_once_without_dispatching_queued_attack(CuTest *tc)
{
  verify_ally_readiness(tc, 4);
}

void Test_gameplay_ally_readiness_rechecks_relationship(CuTest *tc)
{
  verify_ally_readiness(tc, 5);
}

void Test_gameplay_ally_readiness_rejects_nonally_before_action_cost(CuTest *tc)
{
  verify_ally_readiness(tc, 6);
}

void Test_gameplay_ally_readiness_requires_visible_attempt(CuTest *tc)
{
  verify_ally_readiness(tc, 7);
}


void Test_gameplay_ally_readiness_cancels_on_bound_attacker_death(CuTest *tc)
{
  verify_ally_readiness(tc, 8);
}

void Test_gameplay_ally_readiness_cancels_on_bound_attacker_extraction(CuTest *tc)
{
  verify_ally_readiness(tc, 9);
}

void Test_gameplay_ally_readiness_cancels_on_ally_death_before_claim(CuTest *tc)
{
  verify_ally_readiness(tc, 10);
}


void Test_gameplay_counterspell_deaf_observer_cannot_identify_verbal_only_cast(CuTest *tc)
{
  verify_counterspell_reaction(tc, 7);
}

void Test_gameplay_counterspell_deaf_observer_can_identify_visible_gestures(CuTest *tc)
{
  verify_counterspell_reaction(tc, 8);
}

void Test_gameplay_counterspell_rechecks_hearing_before_resource_debit(CuTest *tc)
{
  verify_counterspell_reaction(tc, 9);
}

void Test_gameplay_counterspell_hearing_observer_can_identify_verbal_only_cast(CuTest *tc)
{
  verify_counterspell_reaction(tc, 10);
}


void Test_gameplay_competing_counterspells_share_deadline_and_spend_one_resource(CuTest *tc)
{
  verify_counterspell_reaction(tc, 11);
}

void Test_gameplay_competing_counterspells_reverse_admission_with_overdue_cast(CuTest *tc)
{
  verify_counterspell_reaction(tc, 12);
}


void Test_gameplay_counterspell_failed_native_admission_preserves_action_and_resource(CuTest *tc)
{
  verify_counterspell_reaction(tc, 13);
}

void Test_gameplay_counterspell_failed_trigger_preserves_resource_without_action_refund(CuTest *tc)
{
  verify_counterspell_reaction(tc, 14);
}


void Test_gameplay_dg_fight_target_teleport_aborts_before_attack_commitment(CuTest *tc)
{
  verify_committed_attack_boundary(tc, 5);
}

void Test_gameplay_dg_fight_attacker_teleport_aborts_before_attack_commitment(CuTest *tc)
{
  verify_committed_attack_boundary(tc, 6);
}

void Test_gameplay_dg_fight_weapon_extraction_aborts_before_attack_commitment(CuTest *tc)
{
  verify_committed_attack_boundary(tc, 7);
}

void Test_gameplay_nested_riposte_has_distinct_committed_attack_identity(CuTest *tc)
{
  verify_committed_attack_boundary(tc, 8);
}


void Test_gameplay_ranged_miss_commits_once_and_releases_projectile(CuTest *tc)
{
  verify_committed_attack_boundary(tc, 9);
}

void Test_gameplay_dg_fight_ammunition_extraction_aborts_before_attack_commitment(CuTest *tc)
{
  verify_committed_attack_boundary(tc, 10);
}

struct defense_turn_trace
{
  struct char_data *subject;
  bool expired_before_action;
};

static bool observe_defense_turn(struct char_data *ch, unsigned int phase, void *context)
{
  struct defense_turn_trace *trace = context;

  (void)phase;
  if (ch == trace->subject)
    trace->expired_before_action = !has_defensive_casting_active(ch);
  return true;
}

static void verify_tactical_defense_clock(CuTest *tc, int scenario)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct char_data *saved_characters = character_list;
  struct defense_turn_trace trace = {0};
  unsigned long saved_pulse = pulse;
  unsigned long tick;

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  pulse = 24000U;
  event_init();
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.next = &f.victim;
  character_list = &f.actor;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  trace.subject = &f.actor;
  combat_encounter_test_set_phase_callback(observe_defense_turn, &trace);
  if (scenario == 1 || scenario == 2 || scenario == 6 || scenario == 7)
  {
    FIGHTING(&f.actor) = &f.victim;
    FIGHTING(&f.victim) = &f.actor;
    CuAssertTrue(tc, combat_encounter_join(&f.actor, &f.victim, ((long)(2 RL_SEC))));
    CuAssertTrue(tc, combat_encounter_join(&f.victim, &f.actor, ((long)(2 RL_SEC))));
  }
  CuAssertTrue(tc, tactical_defense_start(&f.actor));
  CuAssertIntEquals(tc, 4, get_defensive_casting_ac_bonus(&f.actor));
  proc_d20_round_one(&f.actor);
  CuAssertTrue(tc, has_defensive_casting_active(&f.actor));
  if (scenario == 1)
  {
    for (tick = 0U; tick < ((unsigned long)(3 RL_SEC)); tick++)
    {
      pulse++;
      event_test_advance();
    }
  }
  else
    pulse += ((unsigned long)(3 RL_SEC));
  CuAssertIntEquals(tc, 3 RL_SEC, tactical_defense_remaining(&f.actor));
  if (scenario == 0)
  {
    tactical_defense_pause(&f.actor);
    pulse += ((unsigned long)(40 RL_SEC));
    CuAssertIntEquals(tc, 3 RL_SEC, tactical_defense_remaining(&f.actor));
    tactical_defense_resume(&f.actor);
  }
  else if (scenario == 2 || scenario == 6)
  {
    combat_encounter_leave(&f.actor, COMBAT_ENCOUNTER_DEPARTURE_MOVED);
    combat_encounter_leave(&f.victim, COMBAT_ENCOUNTER_DEPARTURE_STOPPED);
    FIGHTING(&f.actor) = FIGHTING(&f.victim) = NULL;
    CuAssertIntEquals(tc, 3 RL_SEC, tactical_defense_remaining(&f.actor));
    CuAssertIntEquals(tc, 0, (int)f.actor.defensive_casting_turn);
    if (scenario == 6)
    {
      FIGHTING(&f.actor) = &f.victim;
      FIGHTING(&f.victim) = &f.actor;
      CuAssertTrue(tc, combat_encounter_join(&f.actor, &f.victim, ((long)(2 RL_SEC))));
      CuAssertTrue(tc, combat_encounter_join(&f.victim, &f.actor, ((long)(2 RL_SEC))));
      CuAssertIntEquals(tc, 3 RL_SEC, tactical_defense_remaining(&f.actor));
    }
  }
  else if (scenario == 4)
  {
    CuAssertTrue(tc, tactical_defense_start(&f.actor));
    pulse += ((unsigned long)(3 RL_SEC));
    event_test_advance();
    CuAssertTrue(tc, has_defensive_casting_active(&f.actor));
    CuAssertIntEquals(tc, 3 RL_SEC, tactical_defense_remaining(&f.actor));
  }
  else if (scenario == 5)
  {
    FIGHTING(&f.actor) = &f.victim;
    FIGHTING(&f.victim) = &f.actor;
    CuAssertTrue(tc, combat_encounter_join(&f.actor, &f.victim, ((long)(2 RL_SEC))));
    CuAssertTrue(tc, combat_encounter_join(&f.victim, &f.actor, ((long)(2 RL_SEC))));
    CuAssertIntEquals(tc, 3 RL_SEC, tactical_defense_remaining(&f.actor));
  }
  else if (scenario == 7)
  {
    combat_encounter_runtime_shutdown();
    pulse += ((unsigned long)(40 RL_SEC));
    CuAssertIntEquals(tc, 3 RL_SEC, tactical_defense_remaining(&f.actor));
    tactical_defense_resume(&f.actor);
  }
  if (scenario == 1)
  {
    for (tick = 0U; tick < (3 RL_SEC) - 1U; tick++)
    {
      pulse++;
      event_test_advance();
    }
  }
  else
  {
    pulse += (3 RL_SEC) - 1;
    event_test_advance();
  }
  CuAssertTrue(tc, has_defensive_casting_active(&f.actor));
  pulse++;
  event_test_advance();
  CuAssertTrue(tc, !has_defensive_casting_active(&f.actor));
  if (scenario == 1)
    CuAssertTrue(tc, trace.expired_before_action);
  CuAssertIntEquals(tc, 0, tactical_defense_remaining(&f.actor));
  tactical_defense_pause(&f.actor);
  domain_event_runtime_shutdown();
  event_free_all();
  if (f.actor.events != NULL)
    free_list(f.actor.events);
  if (f.victim.events != NULL)
    free_list(f.victim.events);
  character_list = saved_characters;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);
}

void Test_gameplay_defensive_casting_preserves_paused_native_interval(CuTest *tc)
{
  verify_tactical_defense_clock(tc, 0);
}

void Test_gameplay_defensive_casting_expires_before_semantic_action(CuTest *tc)
{
  verify_tactical_defense_clock(tc, 1);
}

void Test_gameplay_defensive_casting_combat_departure_preserves_residual_interval(CuTest *tc)
{
  verify_tactical_defense_clock(tc, 2);
}

/** Round-trip tactical clocks in isolated player files for active, expired, and legacy cases. */
static void verify_tactical_clock_persistence(CuTest *tc, int format, bool bleeding)
{
  char temporary_directory[] = "/tmp/luminari-player-fixture-XXXXXX";
  struct player_index_element index[1] = {0};
  struct player_index_element *saved_table = player_table;
  int saved_top = top_of_p_table;
  struct char_data *source = new_char();
  struct char_data *loaded = new_char();
  char directory[PATH_MAX], filename[MAX_FILEPATH], name[32];
  FILE *file;
  int result, remaining, timer;
  int source_remaining;
  struct affected_type af;

  snprintf(name, sizeof(name), "Zzdf%ld", (long)getpid());
  index[0].name = name;
  index[0].id = 4250;
  index[0].level = 7;
  player_table = index;
  top_of_p_table = 0;
  source->player.name = strdup(name);
  GET_PFILEPOS(source) = 0;
  GET_IDNUM(source) = 4250;
  GET_LEVEL(source) = 7;
  if (bleeding)
  {
    new_affect(&af);
    af.spell = ABILITY_BLEEDING_CRITICAL;
    af.duration = 2;
    af.modifier = 5;
    SET_BIT_AR(af.bitvector, AFF_BLEED);
    affect_to_char(source, &af);
    source->bleeding_critical_pulses = 17;
  }
  else
  {
    GET_DEFENSIVE_CASTING_TIMER(source) = 1;
    source->player_specials->saved.defensive_casting_pulses = 17;
  }
  CuAssertPtrNotNull(tc, getcwd(directory, sizeof(directory)));
  enter_player_fixture(tc, temporary_directory);
  CuAssertTrue(tc, get_filename(filename, sizeof(filename), PLR_FILE, name));
  if (format == 1)
    CuAssertTrue(tc, save_char_checked(source, 0));
  else
  {
    file = fopen(filename, "w");
    CuAssertPtrNotNull(tc, file);
    fprintf(file, "Name: %s\nId  : 4250\nLevl: 7\nPDCt: %s\n", name, format == 0 ? "1" : "1 0");
    fclose(file);
  }
  result = load_char(name, loaded);
  remaining = bleeding ? tactical_bleeding_remaining(loaded) : tactical_defense_remaining(loaded);
  source_remaining =
      bleeding ? tactical_bleeding_remaining(source) : tactical_defense_remaining(source);
  timer = bleeding ? (loaded->affected != NULL ? loaded->affected->duration : 0)
                   : GET_DEFENSIVE_CASTING_TIMER(loaded);
  unlink(filename);
  CuAssertIntEquals(tc, 0, leave_player_fixture(directory, temporary_directory));
  free_char(source);
  free_char(loaded);
  player_table = saved_table;
  top_of_p_table = saved_top;
  CuAssertIntEquals(tc, 0, result);
  CuAssertIntEquals(tc, format == 0 ? 6 RL_SEC : format == 1 ? 17 : 0, remaining);
  CuAssertIntEquals(tc, bleeding ? 2 : format == 2 ? 0 : 1, timer);
  if (format == 1)
    CuAssertIntEquals(tc, 17, source_remaining);
}

void Test_gameplay_defensive_casting_loads_legacy_round_timer(CuTest *tc)
{
  verify_tactical_clock_persistence(tc, 0, false);
}

void Test_gameplay_defensive_casting_round_trips_residual_pulses(CuTest *tc)
{
  verify_tactical_clock_persistence(tc, 1, false);
}

void Test_gameplay_defensive_casting_does_not_restore_expired_saved_interval(CuTest *tc)
{
  verify_tactical_clock_persistence(tc, 2, false);
}

void Test_gameplay_defensive_casting_live_character_without_descriptor_keeps_expiring(CuTest *tc)
{
  verify_tactical_defense_clock(tc, 3);
}

void Test_gameplay_defensive_casting_refresh_replaces_original_expiry(CuTest *tc)
{
  verify_tactical_defense_clock(tc, 4);
}

void Test_gameplay_defensive_casting_combat_entry_does_not_extend_elapsed_interval(CuTest *tc)
{
  verify_tactical_defense_clock(tc, 5);
}

void Test_gameplay_defensive_casting_combat_reentry_does_not_restart_interval(CuTest *tc)
{
  verify_tactical_defense_clock(tc, 6);
}

void Test_gameplay_defensive_casting_shutdown_captures_semantic_residual(CuTest *tc)
{
  verify_tactical_defense_clock(tc, 7);
}

struct bleeding_clock_trace
{
  struct char_data *subject;
  unsigned int count;
  unsigned int count_before_action;
  int last_amount;
  int mutation;
  bool leave_on_action;
};

static void observe_bleeding_damage(const struct domain_event_context *context, void *data)
{
  struct bleeding_clock_trace *trace = data;
  const struct domain_character_damaged *event = context->payload;
  struct affected_type replacement;

  if (event->damage_type != DAM_BLEEDING)
    return;
  trace->count++;
  trace->last_amount = event->amount;
  if (trace->count != 1U || trace->mutation == 0)
    return;
  affect_from_char(trace->subject, ABILITY_BLEEDING_CRITICAL);
  if (trace->mutation == 2)
  {
    new_affect(&replacement);
    replacement.spell = ABILITY_BLEEDING_CRITICAL;
    replacement.duration = 1;
    replacement.modifier = 7;
    SET_BIT_AR(replacement.bitvector, AFF_BLEED);
    affect_to_char(trace->subject, &replacement);
  }
}

static bool observe_bleeding_turn(struct char_data *ch, unsigned int phase, void *data)
{
  struct bleeding_clock_trace *trace = data;

  (void)phase;
  if (ch == trace->subject)
  {
    trace->count_before_action = trace->count;
    if (trace->leave_on_action)
    {
      struct char_data *opponent = FIGHTING(ch);

      trace->leave_on_action = false;
      combat_encounter_leave(ch, COMBAT_ENCOUNTER_DEPARTURE_STOPPED);
      combat_encounter_leave(opponent, COMBAT_ENCOUNTER_DEPARTURE_STOPPED);
      FIGHTING(ch) = FIGHTING(opponent) = NULL;
    }
  }
  return true;
}

static void verify_bleeding_clock(CuTest *tc, int scenario)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct char_data *saved_characters = character_list;
  struct bleeding_clock_trace trace = {0};
  struct domain_event_subscription_config config = {0};
  struct domain_event_subscription_handle subscription;
  struct affected_type af;
  unsigned long saved_pulse = pulse;

  begin_gameplay_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  pulse = 28000U;
  event_init();
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.next = &f.victim;
  character_list = &f.actor;
  GET_HIT(&f.actor) = GET_MAX_HIT(&f.actor) = 100000;
  affected_registry_attach(&f.actor);
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  trace.subject = &f.actor;
  trace.leave_on_action = scenario == 9;
  trace.mutation = scenario == 3 ? 1 : scenario == 4 ? 2 : 0;
  config.type = DOMAIN_EVENT_CHARACTER_DAMAGED;
  config.owner = domain_event_character_handle(&f.actor);
  config.topic = (struct domain_event_topic){DOMAIN_EVENT_TOPIC_SUBJECT, config.owner};
  config.identity = "test.bleeding.clock";
  config.handler = observe_bleeding_damage;
  config.handler_context = &trace;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &config, &subscription));
  combat_encounter_test_set_phase_callback(observe_bleeding_turn, &trace);
  if (scenario == 1 || scenario == 2 || scenario == 8 || scenario == 9)
  {
    FIGHTING(&f.actor) = &f.victim;
    FIGHTING(&f.victim) = &f.actor;
    CuAssertTrue(tc, combat_encounter_join(&f.actor, &f.victim, 1));
    CuAssertTrue(tc, combat_encounter_join(&f.victim, &f.actor, 1));
  }
  new_affect(&af);
  af.spell = ABILITY_BLEEDING_CRITICAL;
  af.duration = 2;
  af.modifier = 5;
  SET_BIT_AR(af.bitvector, AFF_BLEED);
  if (scenario == 8)
    f.actor.bleeding_critical_pulses = 6 RL_SEC;
  affect_to_char(&f.actor, &af);
  affect_update_character_one(&f.actor);
  update_damage_and_effects_over_time_one(&f.actor);
  CuAssertIntEquals(tc, 0, trace.count);
  CuAssertIntEquals(tc, 2, f.actor.affected->duration);
  if (scenario == 7)
  {
    FIGHTING(&f.actor) = &f.victim;
    FIGHTING(&f.victim) = &f.actor;
    CuAssertTrue(tc, combat_encounter_join(&f.actor, &f.victim, 1));
    CuAssertTrue(tc, combat_encounter_join(&f.victim, &f.actor, 1));
  }
  pulse += ((unsigned long)(3 RL_SEC));
  if (scenario == 6)
  {
    af.duration = 1;
    af.modifier = 7;
    affect_join(&f.actor, &af, false, false, true, false);
    CuAssertIntEquals(tc, 3 RL_SEC, tactical_bleeding_remaining(&f.actor));
  }
  if (scenario == 2)
  {
    combat_encounter_leave(&f.actor, COMBAT_ENCOUNTER_DEPARTURE_MOVED);
    combat_encounter_leave(&f.victim, COMBAT_ENCOUNTER_DEPARTURE_STOPPED);
    FIGHTING(&f.actor) = FIGHTING(&f.victim) = NULL;
    CuAssertIntEquals(tc, 3 RL_SEC, tactical_bleeding_remaining(&f.actor));
  }
  if (scenario == 5)
  {
    affected_registry_detach(&f.actor);
    pulse += ((unsigned long)(40 RL_SEC));
    event_test_advance();
    CuAssertIntEquals(tc, 0, trace.count);
    CuAssertIntEquals(tc, 3 RL_SEC, tactical_bleeding_remaining(&f.actor));
    affected_registry_attach(&f.actor);
  }
  pulse += ((unsigned long)(3 RL_SEC));
  event_test_advance();
  if (scenario == 9)
  {
    CuAssertIntEquals(tc, 0, trace.count);
    CuAssertIntEquals(tc, 1, tactical_bleeding_remaining(&f.actor));
    pulse++;
    event_test_advance();
  }
  CuAssertIntEquals(tc, 1, trace.count);
  CuAssertIntEquals(tc, scenario == 6 ? 12 : 5, trace.last_amount);
  if (scenario == 1)
    CuAssertIntEquals(tc, 0, trace.count_before_action);
  pulse += ((unsigned long)(6 RL_SEC));
  event_test_advance();
  CuAssertIntEquals(tc, scenario == 3 || scenario == 6 ? 1 : 2, trace.count);
  if (scenario == 4)
    CuAssertIntEquals(tc, 7, trace.last_amount);
  if (scenario == 1)
    CuAssertIntEquals(tc, 1, trace.count_before_action);
  CuAssertTrue(tc, !affected_by_spell(&f.actor, ABILITY_BLEEDING_CRITICAL));
  affected_registry_detach(&f.actor);
  domain_event_runtime_shutdown();
  event_free_all();
  if (f.actor.events != NULL)
    free_list(f.actor.events);
  if (f.victim.events != NULL)
    free_list(f.victim.events);
  character_list = saved_characters;
  pulse = saved_pulse;
  end_gameplay_fixture(&f);
}

void Test_gameplay_bleeding_critical_owns_native_damage_and_duration(CuTest *tc)
{
  verify_bleeding_clock(tc, 0);
}

void Test_gameplay_bleeding_critical_runs_after_subject_actions(CuTest *tc)
{
  verify_bleeding_clock(tc, 1);
}

void Test_gameplay_bleeding_critical_preserves_combat_departure_interval(CuTest *tc)
{
  verify_bleeding_clock(tc, 2);
}

void Test_gameplay_bleeding_critical_cure_during_damage_stops_next_tick(CuTest *tc)
{
  verify_bleeding_clock(tc, 3);
}

void Test_gameplay_bleeding_critical_replacement_during_damage_keeps_new_clock(CuTest *tc)
{
  verify_bleeding_clock(tc, 4);
}

void Test_gameplay_bleeding_critical_removal_preserves_residual_interval(CuTest *tc)
{
  verify_bleeding_clock(tc, 5);
}

void Test_gameplay_bleeding_critical_save_preserves_live_and_loaded_residual(CuTest *tc)
{
  verify_tactical_clock_persistence(tc, 1, true);
}

void Test_gameplay_bleeding_critical_stacking_preserves_the_pending_tick(CuTest *tc)
{
  verify_bleeding_clock(tc, 6);
}

struct hazard_exposure_trace
{
  struct char_data *subject;
  unsigned int count;
  uint64_t source_identity;
};

static bool observe_hazard_exposure(struct raff_node *source, struct char_data *subject,
                                    void *context)
{
  struct hazard_exposure_trace *trace = context;

  if (subject != trace->subject)
    return false;
  trace->count++;
  trace->source_identity = source->source_identity;
  return true;
}

static bool skip_hazard_test_actions(struct char_data *subject, unsigned int phase, void *context)
{
  (void)subject;
  (void)phase;
  (void)context;
  return true;
}

static struct raff_node *create_test_billowing_source(CuTest *tc, struct gameplay_fixture *fixture)
{
  struct raff_node *source;

  CREATE(source, struct raff_node, 1);
  source->room = 1;
  source->timer = 15;
  source->affection = RAFF_BILLOWING;
  source->spell = SPELL_BILLOWING_CLOUD;
  CuAssertTrue(tc, tactical_room_hazard_prepare_source(source, 10));
  source->next = raff_list;
  raff_list = source;
  affected_room_owner_add(source);
  SET_BIT(fixture->rooms[1].room_affections, RAFF_BILLOWING);
  tactical_room_hazard_source_created(source);
  return source;
}

static void verify_billowing_cloud_exposure(CuTest *tc, int scenario)
{
  struct gameplay_fixture fixture;
  struct char_data *saved_characters = character_list;
  struct raff_node *saved_raff_list = raff_list;
  struct raff_node *source;
  struct raff_node *second_source = NULL;
  struct hazard_exposure_trace trace = {0};
  uint64_t rejected_before;
  unsigned long saved_pulse = pulse;
  unsigned long tick;

  begin_gameplay_fixture(&fixture);
  domain_event_runtime_shutdown();
  event_free_all();
  raff_list = NULL;
  pulse = 32000U;
  fixture.actor.next = &fixture.victim;
  character_list = &fixture.actor;
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  trace.subject = &fixture.actor;
  tactical_effects_set_hazard_test_callback(observe_hazard_exposure, &trace);
  rejected_before = tactical_room_hazard_exposure_rejections();
  if (scenario == 3)
    tactical_effects_set_hazard_exposure_limit_for_test(0U);
  source = create_test_billowing_source(tc, &fixture);
  if (scenario == 4)
    source->timer = 1;
  if (scenario == 5)
    second_source = create_test_billowing_source(tc, &fixture);
  if (scenario == 6)
    GET_LEVEL(&fixture.actor) = 13;

  char_from_room(&fixture.actor);
  char_to_room_cause(&fixture.actor, 1, &fixture.victim, DOMAIN_RELOCATION_FORCED, NORTH);
  if (scenario == 3 || scenario == 6)
  {
    CuAssertIntEquals(tc, 0, trace.count);
    CuAssertIntEquals(tc, 0, (int)tactical_room_hazard_exposures());
    CuAssertTrue(tc, tactical_room_hazard_exposure_rejections() ==
                         rejected_before + (scenario == 3 ? 1U : 0U));
  }
  else
  {
    CuAssertIntEquals(tc, scenario == 5 ? 2 : 1, trace.count);
    CuAssertTrue(tc, trace.source_identity == source->source_identity);
    CuAssertIntEquals(tc, scenario == 5 ? 2 : 1, (int)tactical_room_hazard_exposures());
  }

  if (scenario == 0)
  {
    char_from_room(&fixture.actor);
    char_to_room_cause(&fixture.actor, 0, &fixture.victim, DOMAIN_RELOCATION_FORCED, SOUTH);
    char_from_room(&fixture.actor);
    char_to_room_cause(&fixture.actor, 1, &fixture.victim, DOMAIN_RELOCATION_FORCED, NORTH);
    CuAssertIntEquals(tc, 1, trace.count);
    pulse += ((unsigned long)(6 RL_SEC));
    event_test_advance();
    CuAssertIntEquals(tc, 2, trace.count);
    CuAssertTrue(tc, !is_action_available(&fixture.actor, atMOVE, false));
  }
  else if (scenario == 1)
  {
    char_from_room(&fixture.victim);
    char_to_room_cause(&fixture.victim, 1, NULL, DOMAIN_RELOCATION_WALK, NORTH);
    FIGHTING(&fixture.actor) = &fixture.victim;
    FIGHTING(&fixture.victim) = &fixture.actor;
    combat_encounter_test_set_phase_callback(skip_hazard_test_actions, NULL);
    CuAssertTrue(tc, combat_encounter_join(&fixture.actor, &fixture.victim, 1));
    CuAssertTrue(tc, combat_encounter_join(&fixture.victim, &fixture.actor, 1));
    for (tick = 0U; tick < (6 RL_SEC) - 1U; tick++)
    {
      pulse++;
      event_test_advance();
    }
    CuAssertIntEquals(tc, 1, trace.count);
    pulse++;
    event_test_advance();
    CuAssertIntEquals(tc, 2, trace.count);
    CuAssertTrue(tc, !is_action_available(&fixture.actor, atMOVE, false));
    CuAssertTrue(tc, is_action_available(&fixture.actor, atSTANDARD, false));
    combat_encounter_leave(&fixture.actor, COMBAT_ENCOUNTER_DEPARTURE_STOPPED);
    combat_encounter_leave(&fixture.victim, COMBAT_ENCOUNTER_DEPARTURE_STOPPED);
    FIGHTING(&fixture.actor) = FIGHTING(&fixture.victim) = NULL;
    pulse += ((unsigned long)(6 RL_SEC));
    event_test_advance();
    CuAssertIntEquals(tc, 3, trace.count);
  }
  else if (scenario == 2)
  {
    rem_room_aff(source);
    source = NULL;
    CuAssertIntEquals(tc, 0, (int)tactical_room_hazard_exposures());
    pulse += ((unsigned long)(6 RL_SEC));
    event_test_advance();
    CuAssertIntEquals(tc, 1, trace.count);
  }
  else if (scenario == 4)
  {
    pulse += ((unsigned long)(6 RL_SEC));
    event_test_advance();
    CuAssertIntEquals(tc, 1, trace.count);
    CuAssertPtrEquals(tc, NULL, raff_list);
    CuAssertIntEquals(tc, 0, (int)tactical_room_hazard_exposures());
    source = NULL;
  }
  else if (scenario == 5)
  {
    CuAssertTrue(tc, source->source_identity != second_source->source_identity);
    char_from_room(&fixture.actor);
    char_to_room_cause(&fixture.actor, 0, NULL, DOMAIN_RELOCATION_WALK, SOUTH);
    char_from_room(&fixture.actor);
    char_to_room_cause(&fixture.actor, 1, NULL, DOMAIN_RELOCATION_WALK, NORTH);
    CuAssertIntEquals(tc, 2, trace.count);
  }
  else if (scenario == 7)
  {
    char_from_room(&fixture.victim);
    char_to_room_cause(&fixture.victim, 1, NULL, DOMAIN_RELOCATION_WALK, NORTH);
    FIGHTING(&fixture.actor) = &fixture.victim;
    FIGHTING(&fixture.victim) = &fixture.actor;
    CuAssertTrue(tc, combat_encounter_join(&fixture.actor, &fixture.victim, 1));
    CuAssertTrue(tc, combat_encounter_join(&fixture.victim, &fixture.actor, 1));
    CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_shutdown());
    CuAssertIntEquals(tc, 0, (int)tactical_room_hazard_exposures());
    event_free_all();
    event_init();
    CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
    CuAssertIntEquals(tc, 2, (int)tactical_room_hazard_exposures());
    pulse += ((unsigned long)(6 RL_SEC));
    event_test_advance();
    CuAssertIntEquals(tc, 2, trace.count);
    FIGHTING(&fixture.actor) = FIGHTING(&fixture.victim) = NULL;
  }

  if (second_source != NULL)
    rem_room_aff(second_source);
  if (source != NULL)
    rem_room_aff(source);
  tactical_effects_set_hazard_test_callback(NULL, NULL);
  tactical_effects_set_hazard_exposure_limit_for_test(1024U);
  domain_event_runtime_shutdown();
  event_free_all();
  if (fixture.actor.events != NULL)
    free_list(fixture.actor.events);
  if (fixture.victim.events != NULL)
    free_list(fixture.victim.events);
  character_list = saved_characters;
  raff_list = saved_raff_list;
  pulse = saved_pulse;
  end_gameplay_fixture(&fixture);
}

void Test_gameplay_billowing_cloud_deduplicates_forced_reentry_and_native_tick(CuTest *tc)
{
  verify_billowing_cloud_exposure(tc, 0);
}

void Test_gameplay_billowing_cloud_moves_native_exposure_to_subject_turn_end(CuTest *tc)
{
  verify_billowing_cloud_exposure(tc, 1);
}

void Test_gameplay_billowing_cloud_vanished_source_cancels_future_exposure(CuTest *tc)
{
  verify_billowing_cloud_exposure(tc, 2);
}

void Test_gameplay_billowing_cloud_rejects_untracked_exposure_at_capacity(CuTest *tc)
{
  verify_billowing_cloud_exposure(tc, 3);
}

void Test_gameplay_billowing_cloud_expiry_wins_at_shared_deadline(CuTest *tc)
{
  verify_billowing_cloud_exposure(tc, 4);
}

void Test_gameplay_billowing_cloud_distinct_sources_keep_distinct_budgets(CuTest *tc)
{
  verify_billowing_cloud_exposure(tc, 5);
}

void Test_gameplay_billowing_cloud_preserves_level_thirteen_immunity(CuTest *tc)
{
  verify_billowing_cloud_exposure(tc, 6);
}

void Test_gameplay_billowing_cloud_rebuilds_after_event_runtime_restart(CuTest *tc)
{
  verify_billowing_cloud_exposure(tc, 7);
}

struct wall_crossing_trace
{
  struct char_data *subject;
  struct obj_data *extract_after_first;
  struct domain_entity_handle sources[4];
  int count;
};

static bool observe_wall_crossing(struct domain_entity_handle source, struct char_data *subject,
                                  void *context)
{
  struct wall_crossing_trace *trace = context;

  if (subject != trace->subject)
    return false;
  if (trace->count < 4)
    trace->sources[trace->count] = source;
  trace->count++;
  if (trace->count == 1 && trace->extract_after_first != NULL)
  {
    extract_obj(trace->extract_after_first);
    trace->extract_after_first = NULL;
  }
  return true;
}

static struct obj_data *create_test_wall(room_rnum room, int dir, int type)
{
  struct obj_data *wall = create_obj();

  GET_OBJ_TYPE(wall) = ITEM_WALL;
  GET_OBJ_VAL(wall, WALL_TYPE) = type;
  GET_OBJ_VAL(wall, WALL_DIR) = dir;
  GET_OBJ_VAL(wall, WALL_LEVEL) = 10;
  GET_OBJ_VAL(wall, WALL_IDNUM) = 999999;
  wall->name = strdup("test wall");
  wall->short_description = strdup("a test wall");
  wall->description = strdup("A test wall crosses the way.");
  obj_to_room(wall, room);
  return wall;
}

void Test_gameplay_wall_crossing_uses_one_committed_fact_per_source(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct wall_crossing_trace trace = {0};
  struct obj_data *origin_wall;
  struct obj_data *destination_wall;

  begin_gameplay_fixture(&fixture);
  event_free_all();
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  trace.subject = &fixture.actor;
  wall_crossing_set_test_callback(observe_wall_crossing, &trace);
  origin_wall = create_test_wall(0, NORTH, WALL_TYPE_FIRE);
  destination_wall = create_test_wall(1, SOUTH, WALL_TYPE_THORNS);

  CuAssertIntEquals(tc, 1, perform_move(&fixture.actor, NORTH, FALSE));
  CuAssertIntEquals(tc, 1, IN_ROOM(&fixture.actor));
  CuAssertIntEquals(tc, 2, trace.count);
  CuAssertTrue(
      tc, domain_entity_handle_equal(domain_event_object_handle(origin_wall), trace.sources[0]));
  CuAssertTrue(tc, domain_entity_handle_equal(domain_event_object_handle(destination_wall),
                                              trace.sources[1]));

  wall_crossing_set_test_callback(NULL, NULL);
  extract_obj(origin_wall);
  extract_obj(destination_wall);
  domain_event_runtime_shutdown();
  event_free_all();
  end_gameplay_fixture(&fixture);
}

void Test_gameplay_blocking_destination_wall_vetoes_before_relocation(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct wall_crossing_trace trace = {0};
  struct obj_data *wall;

  begin_gameplay_fixture(&fixture);
  event_free_all();
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  trace.subject = &fixture.actor;
  wall_crossing_set_test_callback(observe_wall_crossing, &trace);
  wall = create_test_wall(1, SOUTH, WALL_TYPE_FORCE);

  CuAssertIntEquals(tc, 0, perform_move(&fixture.actor, NORTH, FALSE));
  CuAssertIntEquals(tc, 0, IN_ROOM(&fixture.actor));
  CuAssertIntEquals(tc, 0, trace.count);

  wall_crossing_set_test_callback(NULL, NULL);
  extract_obj(wall);
  domain_event_runtime_shutdown();
  event_free_all();
  end_gameplay_fixture(&fixture);
}

void Test_gameplay_forced_wall_crossing_honors_vanished_sources(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct wall_crossing_trace trace = {0};
  struct obj_data *wall;

  begin_gameplay_fixture(&fixture);
  event_free_all();
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  trace.subject = &fixture.actor;
  wall_crossing_set_test_callback(observe_wall_crossing, &trace);
  wall = create_test_wall(0, NORTH, WALL_TYPE_FORCE);
  extract_obj(wall);

  char_from_room(&fixture.actor);
  char_to_room_cause(&fixture.actor, 1, &fixture.victim, DOMAIN_RELOCATION_FORCED, NORTH);
  CuAssertIntEquals(tc, 0, trace.count);
  char_from_room(&fixture.actor);
  char_to_room_cause(&fixture.actor, 0, &fixture.victim, DOMAIN_RELOCATION_FORCED, SOUTH);
  wall = create_test_wall(0, NORTH, WALL_TYPE_FORCE);

  char_from_room(&fixture.actor);
  char_to_room_cause(&fixture.actor, 1, &fixture.victim, DOMAIN_RELOCATION_FORCED, NORTH);
  CuAssertIntEquals(tc, 1, trace.count);
  CuAssertTrue(tc, domain_entity_handle_equal(domain_event_object_handle(wall), trace.sources[0]));

  wall_crossing_set_test_callback(NULL, NULL);
  extract_obj(wall);
  domain_event_runtime_shutdown();
  event_free_all();
  end_gameplay_fixture(&fixture);
}

void Test_gameplay_wall_crossing_does_not_dereference_an_extracted_successor(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct wall_crossing_trace trace = {0};
  struct obj_data *first_wall;

  begin_gameplay_fixture(&fixture);
  event_free_all();
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  trace.subject = &fixture.actor;
  trace.extract_after_first = create_test_wall(0, NORTH, WALL_TYPE_THORNS);
  first_wall = create_test_wall(0, NORTH, WALL_TYPE_FIRE);
  wall_crossing_set_test_callback(observe_wall_crossing, &trace);

  CuAssertIntEquals(tc, 1, perform_move(&fixture.actor, NORTH, FALSE));
  CuAssertIntEquals(tc, 1, trace.count);
  CuAssertTrue(
      tc, domain_entity_handle_equal(domain_event_object_handle(first_wall), trace.sources[0]));

  wall_crossing_set_test_callback(NULL, NULL);
  extract_obj(first_wall);
  domain_event_runtime_shutdown();
  event_free_all();
  end_gameplay_fixture(&fixture);
}

void Test_gameplay_bleeding_critical_native_tick_and_combat_turn_share_one_interval(CuTest *tc)
{
  verify_bleeding_clock(tc, 7);
}

void Test_gameplay_bleeding_critical_combat_turn_before_native_tick_shares_interval(CuTest *tc)
{
  verify_bleeding_clock(tc, 8);
}

void Test_gameplay_bleeding_critical_leaving_during_action_preserves_due_end_tick(CuTest *tc)
{
  verify_bleeding_clock(tc, 9);
}

struct phenomenon_response_trace
{
  int started;
  int cleared;
};

static void capture_phenomenon_response(struct char_data *observer, bool responding, void *data)
{
  struct phenomenon_response_trace *trace = data;

  (void)observer;
  if (responding)
    trace->started++;
  else
    trace->cleared++;
}

void Test_gameplay_npc_phenomenon_interest_replaces_expires_and_investigates(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct char_data *saved_characters = character_list;
  struct domain_phenomenon_perceived perceived = {0};
  struct phenomenon_response_trace trace = {0};
  struct event_runtime_handle first_interest;
  unsigned long saved_pulse = pulse;
  unsigned long count;

  begin_gameplay_fixture(&fixture);
  char_from_room(&fixture.victim);
  char_to_room(&fixture.victim, 1);
  fixture.actor.next = &fixture.victim;
  character_list = &fixture.actor;
  SET_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_GUARD);
  SET_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_SENTINEL);

  event_free_all();
  active_world_reset_for_test();
  active_world_select_for_test(false);
  character_periodic_reset_for_test();
  character_periodic_select_for_test(false);
  point_update_periodic_reset_for_test();
  point_update_periodic_select_for_test(false);
  CuAssertIntEquals(tc, 1, event_test_select_backend(EVENT_BACKEND_GAME_SCHEDULER));
  pulse = 100U;
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  phenomenon_response_set_test_callback(capture_phenomenon_response, &trace);

  perceived.phenomenon_id = 7001U;
  perceived.observer = domain_event_character_handle(&fixture.actor);
  perceived.phenomenon_source = domain_event_character_handle(&fixture.victim);
  perceived.source_room = domain_event_room_handle(1);
  perceived.kind = DOMAIN_PHENOMENON_MAGIC_IMPACT;
  perceived.senses = DOMAIN_WORLD_PHENOMENON_AUDIBLE;
  perceived.distance = 1U;
  perceived.intensity = 1.0;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    DOMAIN_EVENT_PUBLISH(domain_event_runtime_bus(),
                                         DOMAIN_EVENT_PHENOMENON_PERCEIVED, &perceived));
  first_interest = fixture.actor.phenomenon_interest_event;
  CuAssertTrue(tc, !event_runtime_handle_is_none(first_interest));
  pulse++;
  event_test_advance();
  CuAssertIntEquals(tc, 1, trace.started);
  CuAssertTrue(tc, AFF_FLAGGED(&fixture.actor, AFF_TOTAL_DEFENSE));

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    DOMAIN_EVENT_PUBLISH(domain_event_runtime_bus(),
                                         DOMAIN_EVENT_PHENOMENON_PERCEIVED, &perceived));
  CuAssertTrue(
      tc, event_runtime_handles_equal(first_interest, fixture.actor.phenomenon_interest_event));
  perceived.phenomenon_id++;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    DOMAIN_EVENT_PUBLISH(domain_event_runtime_bus(),
                                         DOMAIN_EVENT_PHENOMENON_PERCEIVED, &perceived));
  CuAssertIntEquals(tc, 1, trace.cleared);
  CuAssertTrue(tc, !AFF_FLAGGED(&fixture.actor, AFF_TOTAL_DEFENSE));
  CuAssertTrue(
      tc, !event_runtime_handles_equal(first_interest, fixture.actor.phenomenon_interest_event));
  pulse++;
  event_test_advance();
  CuAssertIntEquals(tc, 2, trace.started);
  CuAssertTrue(tc, AFF_FLAGGED(&fixture.actor, AFF_TOTAL_DEFENSE));
  for (count = 0U; count < (unsigned long)30U * PASSES_PER_SEC; count++)
  {
    pulse++;
    event_test_advance();
  }
  CuAssertIntEquals(tc, 2, trace.cleared);
  CuAssertTrue(tc, event_runtime_handle_is_none(fixture.actor.phenomenon_interest_event));
  CuAssertTrue(tc, !AFF_FLAGGED(&fixture.actor, AFF_TOTAL_DEFENSE));

  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_GUARD);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_SENTINEL);
  SET_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_LISTEN);
  perceived.phenomenon_id++;
  perceived.kind = DOMAIN_PHENOMENON_ALARM;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    DOMAIN_EVENT_PUBLISH(domain_event_runtime_bus(),
                                         DOMAIN_EVENT_PHENOMENON_PERCEIVED, &perceived));
  pulse++;
  event_test_advance();
  CuAssertIntEquals(tc, 1, IN_ROOM(&fixture.actor));
  CuAssertIntEquals(tc, 3, trace.started);

  phenomenon_response_set_test_callback(NULL, NULL);
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_shutdown());
  event_free_all();
  active_world_reset_for_test();
  character_periodic_reset_for_test();
  point_update_periodic_reset_for_test();
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  character_list = saved_characters;
  pulse = saved_pulse;
  end_gameplay_fixture(&fixture);
}

void Test_gameplay_search_commits_after_owned_work_and_cancels_on_movement(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct primary_activity_snapshot snapshot;
  struct char_data *saved_characters = character_list;
  unsigned long saved_pulse = pulse;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  fixture.actor.player.name = CuMutableString("search fixture");
  GET_LEVEL(&fixture.actor) = LVL_IMPL;
  GET_ABILITY(&fixture.actor, ABILITY_PERCEPTION) = 100;
  fixture.rooms[0].light = 1;
  SET_BIT(fixture.exits[0].exit_info, EX_HIDDEN | EX_HIDDEN_EASY);
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &fixture.actor;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  fixture.actor.desc = &descriptor;
  fixture.actor.next = &fixture.victim;
  character_list = &fixture.actor;

  event_free_all();
  active_world_reset_for_test();
  active_world_select_for_test(false);
  character_periodic_reset_for_test();
  character_periodic_select_for_test(false);
  point_update_periodic_reset_for_test();
  point_update_periodic_select_for_test(false);
  CuAssertIntEquals(tc, 1, event_test_select_backend(EVENT_BACKEND_GAME_SCHEDULER));
  pulse = 200U;
  event_init();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());

  do_search(&fixture.actor, "", 0, 0);
  CuAssertTrue(tc, primary_activity_snapshot(&fixture.actor, &snapshot));
  CuAssertIntEquals(tc, PRIMARY_ACTIVITY_SEARCH, snapshot.type);
  CuAssertTrue(tc, EXIT_FLAGGED(&fixture.exits[0], EX_HIDDEN));
  char_from_room(&fixture.actor);
  char_to_room_cause(&fixture.actor, 1, NULL, DOMAIN_RELOCATION_WALK, NORTH);
  CuAssertTrue(tc, !primary_activity_snapshot(&fixture.actor, &snapshot));
  CuAssertTrue(tc, EXIT_FLAGGED(&fixture.exits[0], EX_HIDDEN));

  char_from_room(&fixture.actor);
  char_to_room_cause(&fixture.actor, 0, NULL, DOMAIN_RELOCATION_WALK, SOUTH);
  do_search(&fixture.actor, "", 0, 0);
  CuAssertTrue(tc, primary_activity_snapshot(&fixture.actor, &snapshot));
  pulse += (unsigned long)PULSE_VIOLENCE;
  event_test_advance();
  CuAssertTrue(tc, !primary_activity_snapshot(&fixture.actor, &snapshot));
  CuAssertTrue(tc, !EXIT_FLAGGED(&fixture.exits[0], EX_HIDDEN));

  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_shutdown());
  event_free_all();
  active_world_reset_for_test();
  character_periodic_reset_for_test();
  point_update_periodic_reset_for_test();
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  ProtocolDestroy(descriptor.pProtocol);
  fixture.actor.desc = NULL;
  fixture.actor.next = NULL;
  character_list = saved_characters;
  pulse = saved_pulse;
  end_gameplay_fixture(&fixture);
}

/* Keeper storage round trip: store a live pet, keep it out of ordinary active
 * snapshots, then reclaim the same pet with its saved identity intact. */
static MYSQL *open_keeper_test_database(void)
{
  const char *host = getenv("LUMINARI_TEST_MYSQL_HOST");
  const char *user = getenv("LUMINARI_TEST_MYSQL_USER");
  const char *password = getenv("LUMINARI_TEST_MYSQL_PASSWORD");
  const char *database = getenv("LUMINARI_TEST_MYSQL_DATABASE");
  const char *port_text = getenv("LUMINARI_TEST_MYSQL_PORT");
  MYSQL *connection;

  if (host == NULL || user == NULL || password == NULL || database == NULL)
    return NULL;
  connection = mysql_init(NULL);
  if (connection == NULL)
    return NULL;
  if (mysql_real_connect(connection, host, user, password, database,
                         port_text ? (unsigned int)strtoul(port_text, NULL, 10) : 3306, NULL,
                         0) == NULL)
  {
    mysql_close(connection);
    return NULL;
  }
  return connection;
}

static bool create_keeper_temporary_schema(MYSQL *connection)
{
  const char *queries[] = {
      "CREATE TEMPORARY TABLE pet_data ("
      "pet_data_id INT UNSIGNED AUTO_INCREMENT PRIMARY KEY, "
      "owner_name VARCHAR(50) NOT NULL, pet_name VARCHAR(50), pet_sdesc VARCHAR(255), "
      "pet_ldesc TEXT, pet_ddesc TEXT, vnum INT NOT NULL, level INT NOT NULL, "
      "hp INT NOT NULL, max_hp INT NOT NULL, str INT NOT NULL, con INT NOT NULL, "
      "dex INT NOT NULL, ac INT NOT NULL, intel INT NOT NULL, wis INT NOT NULL, "
      "cha INT NOT NULL, runtime_state LONGTEXT, owner_id INT UNSIGNED NOT NULL DEFAULT 0, "
      "owner_created BIGINT NOT NULL DEFAULT 0, pet_state TINYINT NOT NULL DEFAULT 0"
      ") ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE pet_save_objs ("
      "idnum INT UNSIGNED AUTO_INCREMENT PRIMARY KEY, pet_idnum BIGINT NOT NULL, "
      "owner_name VARCHAR(50) NOT NULL, serialized_obj TEXT NOT NULL, "
      "creation_date TIMESTAMP DEFAULT CURRENT_TIMESTAMP) ENGINE=InnoDB",
      NULL};
  int index;

  for (index = 0; queries[index] != NULL; index++)
    if (mysql_query(connection, queries[index]))
      return false;
  return true;
}

static int keeper_query_int(MYSQL *connection, const char *query)
{
  MYSQL_RES *result;
  MYSQL_ROW row;
  int value = -1;

  if (mysql_query(connection, query))
    return -1;
  result = mysql_store_result(connection);
  if (result == NULL)
    return -1;
  row = mysql_fetch_row(result);
  if (row && row[0])
    value = parse_int(row[0]);
  mysql_free_result(result);
  return value;
}

void Test_copyover_pet_preflight_retains_linkdead_pets_on_failure_and_retries(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct char_data prototype, connected, linkdead, menu;
  struct player_special_data connected_specials = {0}, linkdead_specials = {0}, menu_specials = {0};
  struct descriptor_data descriptor = {0};
  struct char_data *pet;
  struct obj_data *item;
  struct char_data *saved_prototypes = mob_proto;
  struct char_data *saved_characters = character_list;
  MYSQL *saved_conn = conn;
  bool saved_available = mysql_available;
  MYSQL *connection;
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  bool initial, failed, retained, retried, restore_blocked;
  long int pet_id;

  if (enabled == NULL || strcmp(enabled, "1") != 0)
    return;
  connection = open_keeper_test_database();
  CuAssertPtrNotNull(tc, connection);
  CuAssertTrue(tc, create_keeper_temporary_schema(connection));
  conn = connection;
  mysql_available = true;
  begin_gameplay_fixture(&fixture);
  initialize_test_npc(&prototype, "a copyover companion", NOWHERE);
  prototype.player.name = CuMutableString("companion");
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = GET_REAL_MAX_HIT(&prototype) = GET_REAL_MAX_MOVE(&prototype) = 100;
  mob_proto = &prototype;
  clear_char(&connected);
  clear_char(&linkdead);
  clear_char(&menu);
  menu.player_specials = &menu_specials;
  connected.player_specials = &connected_specials;
  linkdead.player_specials = &linkdead_specials;
  connected.player.name = CuMutableString("CopyoverConnected");
  linkdead.player.name = CuMutableString("CopyoverLinkdead");
  GET_IDNUM(&connected) = 5301;
  GET_IDNUM(&linkdead) = 5302;
  connected.player.time.birth = linkdead.player.time.birth = (time_t)1234;
  connected.pet_roster_load_state = linkdead.pet_roster_load_state = PET_ROSTER_LOADED;
  connected.desc = &descriptor;
  descriptor.character = &connected;
  STATE(&descriptor) = CON_PLAYING;
  char_to_room(&connected, 0);
  char_to_room(&linkdead, 0);
  /* A roomless, unloaded menu character must not prevent copyover. */
  connected.next = &linkdead;
  linkdead.next = &menu;
  character_list = &connected;
  pet = read_mobile(0, REAL);
  char_to_room(pet, 0);
  add_follower(pet, &linkdead);
  SET_BIT_AR(AFF_FLAGS(pet), AFF_CHARM);
  GET_HIT(pet) = 71;
  item = create_obj();
  GET_OBJ_RNUM(item) = NOTHING;
  item->name = strdup("keepsake");
  item->short_description = strdup("a keepsake");
  item->description = strdup("A keepsake lies here.");
  obj_to_char(item, pet);

  initial = save_player_pets();
  pet_id = pet->pet_data_id;
  GET_HIT(pet) = 63;
  /* The unchanged connected owner's cache is hit; the changed linkdead
   * owner's SQL transaction fails. Its previous complete snapshot survives. */
  mysql_test_fail_nth_query(1);
  failed = !save_player_pets();
  mysql_test_clear_query_failure();
  retained = pet_id > 0 && pet->pet_data_id == pet_id && pet->master == &linkdead &&
             pet->carrying == item && IN_ROOM(pet) == 0 && !MOB_FLAGGED(pet, MOB_NOTDEADYET) &&
             connected.desc == &descriptor && STATE(&descriptor) == CON_PLAYING &&
             keeper_query_int(connection, "SELECT hp FROM pet_data") == 71 &&
             keeper_query_int(connection, "SELECT COUNT(*) FROM pet_save_objs") == 1;
  retried = save_player_pets() && pet->pet_data_id == pet_id &&
            keeper_query_int(connection, "SELECT hp FROM pet_data") == 63 &&
            keeper_query_int(connection, "SELECT COUNT(*) FROM pet_save_objs") == 1;
  linkdead.pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  restore_blocked = !save_player_pets() && pet->master == &linkdead && pet->carrying == item;
  linkdead.pet_roster_load_state = PET_ROSTER_LOADED;

  extract_obj(item);
  extract_char(pet);
  extract_pending_chars();
  char_from_room(&connected);
  char_from_room(&linkdead);
  domain_event_world_forget_character(&connected);
  domain_event_world_forget_character(&linkdead);
  character_list = saved_characters;
  mob_proto = saved_prototypes;
  end_gameplay_fixture(&fixture);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);
  CuAssertTrue(tc, initial);
  CuAssertTrue(tc, failed);
  CuAssertTrue(tc, retained);
  CuAssertTrue(tc, retried);
  CuAssertTrue(tc, restore_blocked);
}

struct keeper_publication_trace
{
  long int pet_id;
  int arrivals;
  bool published_with_gear;
  bool reject_arrival;
};

static void keeper_observe_publication(const struct domain_event_context *context, void *data)
{
  struct keeper_publication_trace *trace = data;
  const struct domain_character_moved *event = context->payload;
  struct char_data *pet = domain_event_world_resolve_character(event->character);

  if (!pet || pet->pet_data_id != trace->pet_id)
    return;
  trace->arrivals++;
  trace->published_with_gear = pet->carrying != NULL && GET_EQ(pet, WEAR_NECK_1) != NULL;
  if (trace->reject_arrival)
    extract_char(pet);
}

static void verify_named_pet_keeper_round_trip(CuTest *tc, bool eidolon)
{
  struct gameplay_fixture fixture;
  struct char_data prototype;
  struct char_data owner;
  struct char_data keeper;
  struct player_special_data owner_specials = {0};
  struct descriptor_data descriptor = {0};
  struct account_data account = {0};
  struct char_data *pet;
  struct char_data *reclaimed;
  struct char_data *saved_prototypes;
  struct char_data *saved_characters;
  struct index_data object_index = {0};
  struct obj_data object_prototype;
  struct index_data *saved_obj_index;
  struct obj_data *saved_obj_proto;
  struct obj_data *item;
  struct obj_data *keepsake;
  struct obj_data *necklace;
  struct affected_type charm_affect;
  obj_rnum saved_top_objt;
  const char *enabled;
  const char *reason;
  MYSQL *connection;
  MYSQL *saved_conn;
  bool saved_available;
  bool schema_created;
  bool gear_left_with_pet;
  bool retry_kept_one_copy;
  bool listed_id_matches;
  bool stored;
  bool owns_event_bus = domain_event_runtime_bus() == NULL;
  bool activation_failures_retained = true;
  bool publication_failure_retained;
  int failure_query, baseline_mobiles;
  struct keeper_publication_trace trace = {0};
  struct domain_event_subscription_config observer = {0};
  struct domain_event_subscription_handle subscription;
  bool named, name_denials, failed_name_retained;
  bool stable_failure_message;
  bool created_command_list;
  const char *invalid_names[] = {"",          "Ab",        "A-name-that-is-far-too-long",
                                 "two names", "Bad;name",  "Bad\nname",
                                 "Bad\tname", "Bad$Name",  "-Name",
                                 "Name-",     "followers", "restore",
                                 "self",      "all",       "The",
                                 "from",      "with",      "room",
                                 "someone"};
  size_t name_index;
  char name_command[96], respec_error[256], dismissal_error[512] = {0};
  bool snapshot_kept_storage, respec_preserved_storage;
  int owner_class = eidolon ? CLASS_SUMMONER : CLASS_WIZARD;
  bool reclaimed_identity;
  bool repeat_denied;
  bool foreign_owner_denied;
  bool dismissed_and_reacquired = !eidolon;
  long int pet_id;
  int stable_command, stored_count;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }
  connection = open_keeper_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  saved_characters = character_list;
  conn = connection;
  mysql_available = true;
  schema_created = create_keeper_temporary_schema(connection);
  if (eidolon)
  {
    schema_created =
        schema_created &&
        mysql_query(connection,
                    "CREATE TEMPORARY TABLE player_eidolons (idnum INT, "
                    "owner VARCHAR(50), short_desc VARCHAR(120), long_desc VARCHAR(120))") == 0 &&
        mysql_query(connection,
                    "INSERT INTO player_eidolons VALUES "
                    "(1, 'KeeperOwner', 'an unnamed eidolon', 'An unnamed eidolon waits.')") == 0;
  }

  begin_gameplay_fixture(&fixture);
  if (owns_event_bus)
  {
    event_free_all();
    event_init();
    CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
  }
  saved_prototypes = mob_proto;
  initialize_test_npc(&prototype, "a stabled companion", NOWHERE);
  prototype.player.name = CuMutableString("companion");
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = 100;
  GET_REAL_MAX_HIT(&prototype) = 100;
  GET_REAL_MAX_MOVE(&prototype) = 100;
  if (eidolon)
  {
    SET_BIT_AR(MOB_FLAGS(&prototype), MOB_EIDOLON);
    fixture.mobile_index[0].vnum = MOB_NUM_EIDOLON;
  }
  mob_proto = &prototype;

  clear_char(&owner);
  owner.player_specials = &owner_specials;
  owner.player.name = CuMutableString("KeeperOwner");
  GET_LEVEL(&owner) = 20;
  GET_PFILEPOS(&owner) = -1;
  GET_REAL_RACE(&owner) = RACE_HUMAN;
  GET_CLASS(&owner) = owner_class;
  CLASS_LEVEL((&owner), owner_class) = 20;
  GET_EXP(&owner) = 12345;
  if (class_list[owner_class].name == NULL)
    load_class_list();
  GET_POS(&owner) = POS_STANDING;
  GET_IDNUM(&owner) = eidolon ? 5002 : 5001;
  owner.player.time.birth = (time_t)1234;
  owner.pet_roster_load_state = PET_ROSTER_LOADED;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &owner;
  descriptor.account = &account;
  descriptor.connected = CON_PLAYING;
  descriptor.pProtocol = ProtocolCreate();
  CuAssertPtrNotNull(tc, descriptor.pProtocol);
  owner.desc = &descriptor;
  char_to_room(&owner, 0);
  initialize_test_npc(&keeper, "stable keeper", 0);
  created_command_list = complete_cmd_info == NULL;
  if (created_command_list)
    create_command_list();
  stable_command = find_command("stable");

  saved_obj_index = obj_index;
  saved_obj_proto = obj_proto;
  saved_top_objt = top_of_objt;
  clear_object(&object_prototype);
  object_prototype.name = CuMutableString("token");
  object_prototype.short_description = CuMutableString("a keeper token");
  object_prototype.description = CuMutableString("A keeper token lies here.");
  object_index.vnum = 900;
  object_index.number = 0;
  obj_proto = &object_prototype;
  obj_index = &object_index;
  top_of_objt = 0;

  pet = read_mobile(0, REAL);
  char_to_room(pet, 0);
  add_follower(pet, &owner);
  SET_BIT_AR(AFF_FLAGS(pet), AFF_CHARM);
  pet->player.short_descr = strdup("the stabled companion");
  GET_LEVEL(pet) = 12;
  new_affect(&charm_affect);
  charm_affect.spell = SPELL_CHARM_MONSTER;
  charm_affect.duration = 12;
  SET_BIT_AR(charm_affect.bitvector, AFF_CHARM);
  affect_to_char(pet, &charm_affect);
  item = create_obj();
  /* A prototype-less item serializes in full, as restrung pet gear does. */
  GET_OBJ_RNUM(item) = NOTHING;
  item->name = strdup("token");
  item->short_description = strdup("a keeper token");
  item->description = strdup("A keeper token lies here.");
  GET_OBJ_TYPE(item) = ITEM_CONTAINER;
  GET_OBJ_VAL(item, 0) = 100;
  GET_OBJ_WEIGHT(item) = 3;
  GET_OBJ_BOUND_ID(item) = 424242;
  keepsake = create_obj();
  GET_OBJ_RNUM(keepsake) = NOTHING;
  GET_OBJ_WEIGHT(keepsake) = 7;
  keepsake->name = strdup("keepsake");
  keepsake->short_description = strdup("a keeper keepsake");
  keepsake->description = strdup("A keeper keepsake lies here.");
  obj_to_obj(keepsake, item);
  obj_to_char(item, pet);
  necklace = create_obj();
  GET_OBJ_RNUM(necklace) = NOTHING;
  GET_OBJ_TYPE(necklace) = ITEM_WORN;
  SET_BIT_AR(GET_OBJ_WEAR(necklace), ITEM_WEAR_NECK);
  necklace->name = strdup("necklace");
  necklace->short_description = strdup("a keeper necklace");
  necklace->description = strdup("A keeper necklace lies here.");
  equip_char(pet, necklace, WEAR_NECK_1);

  GET_REAL_MAX_HIT(pet) = GET_MAX_HIT(pet) = 100;
  GET_HIT(pet) = 70;
  GET_MOVE(pet) = 19;
  GET_PSP(pet) = 11;
  do_pets(&owner, "companion name Alder", 0, 0);
  named = !strcmp(GET_NAME(pet), "Alder") && !strcmp(pet->player.name, "Alder companion");
  snprintf(name_command, sizeof(name_command), "#%ld name O'Rowan", pet->pet_data_id);
  do_pets(&owner, name_command, 0, 0);
  named = named && !strcmp(GET_NAME(pet), "O'Rowan") &&
          !strcmp(pet->player.name, "O'Rowan companion") &&
          !strcmp(pet->player.long_descr, "O'Rowan is here.\r\n");
  name_denials = true;
  for (name_index = 0; name_index < sizeof(invalid_names) / sizeof(invalid_names[0]); name_index++)
    name_denials = !pet_set_custom_name(&owner, pet, invalid_names[name_index], &reason) &&
                   reason != NULL && name_denials;
  pet->master = NULL;
  name_denials = !pet_set_custom_name(&owner, pet, "Wrong", &reason) && name_denials;
  pet->master = &owner;
  mysql_test_fail_nth_query(1);
  failed_name_retained = !pet_set_custom_name(&owner, pet, "Unsaved", &reason);
  mysql_test_clear_query_failure();
  failed_name_retained = failed_name_retained && !strcmp(GET_NAME(pet), "O'Rowan") &&
                         !strcmp(pet->player.name, "O'Rowan companion") &&
                         !strcmp(pet->player.long_descr, "O'Rowan is here.\r\n");

  owner.pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  pet_keeper(&owner, &keeper, stable_command, "store companion");
  stable_failure_message = strstr(descriptor.output, "stays at your side") != NULL &&
                           strstr(descriptor.output, "is led away to the stables") == NULL;
  owner.pet_roster_load_state = PET_ROSTER_LOADED;
  descriptor.output[0] = '\0';
  descriptor.bufptr = 0;
  descriptor.bufspace = SMALL_BUFSIZE - 1;

  stored = schema_created && pet_store_pet(&owner, pet);
  pet_id = pet->pet_data_id;
  /* A stored pet leaves play as part of the commit. */
  extract_pending_chars();
  stored_count = pet_stored_count(&owner);
  /* Stored gear travels with the pet; extraction must not drop a second copy. */
  gear_left_with_pet = stored && world[0].contents == NULL &&
                       keeper_query_int(connection, "SELECT COUNT(*) FROM pet_save_objs") == 3;

  /* An ordinary active snapshot must not remove or duplicate stored rows. */
  snapshot_kept_storage =
      stored && save_char_pets(&owner) &&
      keeper_query_int(connection, "SELECT COUNT(*) FROM pet_data WHERE pet_state = 1") == 1 &&
      keeper_query_int(connection, "SELECT COUNT(*) FROM pet_data WHERE pet_state = 0") == 0;

  /* Respec changes the owner while the stored pet keeps its own state. */
  do_respec(&owner, eidolon ? "summoner" : "wizard", 0, 0);
  respec_preserved_storage =
      GET_LEVEL(&owner) == 1 && GET_CLASS(&owner) == owner_class &&
      CLASS_LEVEL((&owner), owner_class) == 1 && GET_EXP(&owner) == 12345 &&
      HAS_FEAT(&owner, eidolon ? FEAT_EIDOLON : FEAT_SUMMON_FAMILIAR) && owner.followers == NULL &&
      pet_stored_id_at(&owner, 1) == pet_id &&
      keeper_query_int(connection, "SELECT COUNT(*) FROM pet_data WHERE pet_state = 1") == 1 &&
      keeper_query_int(connection, "SELECT COUNT(*) FROM pet_save_objs") == 3;

  snprintf(respec_error, sizeof(respec_error),
           "respec class=%d level=%d ranks=%d xp=%ld feat=%d followers=%d stored=%ld: %.100s",
           GET_CLASS(&owner), GET_LEVEL(&owner), CLASS_LEVEL((&owner), owner_class),
           GET_EXP(&owner), HAS_FEAT(&owner, eidolon ? FEAT_EIDOLON : FEAT_SUMMON_FAMILIAR),
           owner.followers != NULL, pet_stored_id_at(&owner, 1), descriptor.output);

  /* The listed position resolves to the same stable ID a player would quote. */
  listed_id_matches = pet_stored_id_at(&owner, 1) == pet_id && pet_stored_id_at(&owner, 2) == 0;
  trace.pet_id = pet_id;
  observer.type = DOMAIN_EVENT_CHARACTER_MOVED;
  observer.topic.role = DOMAIN_EVENT_TOPIC_DESTINATION;
  observer.topic.entity = domain_event_room_handle(0);
  observer.owner = domain_event_character_handle(&owner);
  observer.identity = "test.keeper.committed-arrival";
  observer.handler = keeper_observe_publication;
  observer.handler_context = &trace;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_subscribe(domain_event_runtime_bus(), &observer, &subscription));
  baseline_mobiles = mob_index[0].number;
  /* The last two queries activate the row and commit. Eidolons read owner
   * descriptions once as well. Fail each after the inventory has decoded. */
  for (failure_query = eidolon ? 5 : 4; failure_query <= (eidolon ? 6 : 5); failure_query++)
  {
    mysql_test_fail_nth_query(failure_query);
    reclaimed = pet_retrieve_stored(&owner, pet_id, &reason);
    mysql_test_clear_query_failure();
    activation_failures_retained = !reclaimed && reason != NULL && activation_failures_retained;
    extract_pending_chars();
    activation_failures_retained =
        activation_failures_retained && owner.followers == NULL && world[0].contents == NULL &&
        trace.arrivals == 0 && mob_index[0].number == baseline_mobiles &&
        keeper_query_int(connection, "SELECT COUNT(*) FROM pet_data WHERE pet_state = 1") == 1 &&
        keeper_query_int(connection, "SELECT COUNT(*) FROM pet_save_objs") == 3;
  }
  trace.reject_arrival = true;
  reason = NULL;
  reclaimed = pet_retrieve_stored(&owner, pet_id, &reason);
  extract_pending_chars();
  publication_failure_retained =
      reclaimed == NULL && reason != NULL && owner.followers == NULL && world[0].contents == NULL &&
      mob_index[0].number == baseline_mobiles &&
      keeper_query_int(connection, "SELECT COUNT(*) FROM pet_data WHERE pet_state = 1") == 1 &&
      keeper_query_int(connection, "SELECT COUNT(*) FROM pet_data WHERE pet_state = 0") == 0 &&
      keeper_query_int(connection, "SELECT COUNT(*) FROM pet_save_objs") == 3 &&
      save_char_pets(&owner) &&
      keeper_query_int(connection, "SELECT COUNT(*) FROM pet_data WHERE pet_state = 1") == 1;
  trace.reject_arrival = false;
  trace.arrivals = 0;
  reason = NULL;
  reclaimed = stored ? pet_retrieve_stored(&owner, pet_id, &reason) : NULL;
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                    domain_event_unsubscribe(domain_event_runtime_bus(), subscription));
  reclaimed_identity =
      reclaimed != NULL && reclaimed->master == &owner && reclaimed->pet_data_id == pet_id &&
      GET_LEVEL(reclaimed) == 12 && GET_HIT(reclaimed) == 70 && GET_MOVE(reclaimed) == 19 &&
      GET_PSP(reclaimed) == 11 && reclaimed->player.short_descr != NULL &&
      !strcmp(reclaimed->player.short_descr, "O'Rowan") &&
      !strcmp(reclaimed->player.name, "O'Rowan companion") &&
      !strcmp(reclaimed->player.long_descr, "O'Rowan is here.\r\n") &&
      keeper_query_int(connection, "SELECT COUNT(*) FROM pet_data WHERE pet_state = 0") == 1 &&
      reclaimed->carrying != NULL && reclaimed->carrying->name != NULL &&
      !strcmp(reclaimed->carrying->name, "token") && GET_OBJ_WEIGHT(reclaimed->carrying) == 10 &&
      GET_OBJ_BOUND_ID(reclaimed->carrying) == 424242 && reclaimed->carrying->contains != NULL &&
      reclaimed->carrying->contains->name != NULL &&
      !strcmp(reclaimed->carrying->contains->name, "keepsake") && reclaimed->affected != NULL &&
      reclaimed->affected->duration == 12 && GET_EQ(reclaimed, WEAR_NECK_1) != NULL &&
      !strcmp(GET_EQ(reclaimed, WEAR_NECK_1)->name, "necklace");

  /* A retry after a failed restore must not publish a live pet a second time. */
  owner.pet_roster_load_state = PET_ROSTER_UNLOADED;
  load_char_pets(&owner);
  retry_kept_one_copy = owner.followers != NULL && owner.followers->next == NULL &&
                        owner.pet_roster_load_state == PET_ROSTER_LOADED;
  owner.pet_roster_load_state = PET_ROSTER_LOADED;

  /* The same row cannot be reclaimed twice, and another owner cannot claim it. */
  reason = NULL;
  repeat_denied = pet_retrieve_stored(&owner, pet_id, &reason) == NULL && reason != NULL;
  mysql_query(connection, "UPDATE pet_data SET pet_state = 1");
  owner.player.time.birth = (time_t)9999;
  reason = NULL;
  foreign_owner_denied = pet_retrieve_stored(&owner, pet_id, &reason) == NULL && reason != NULL;

  if (reclaimed != NULL)
  {
    while (reclaimed->carrying)
      extract_obj(reclaimed->carrying);
    if (GET_EQ(reclaimed, WEAR_NECK_1))
      extract_obj(unequip_char(reclaimed, WEAR_NECK_1));
    if (eidolon)
    {
      owner.player.time.birth = (time_t)1234;
      mysql_query(connection, "UPDATE pet_data SET pet_state = 0");
      do_dismiss(&owner, "companion", 0, 0);
      extract_pending_chars();
      dismissed_and_reacquired = owner.followers == NULL &&
                                 keeper_query_int(connection, "SELECT COUNT(*) FROM pet_data") == 0;
      do_call(&owner, "eidolon", 0, 0);
      reclaimed = owner.followers != NULL ? owner.followers->follower : NULL;
      dismissed_and_reacquired =
          dismissed_and_reacquired && reclaimed != NULL && reclaimed->master == &owner &&
          IS_PET(reclaimed) && MOB_FLAGGED(reclaimed, MOB_EIDOLON) && GET_LEVEL(reclaimed) == 1 &&
          reclaimed->pet_data_id > 0 && reclaimed->pet_data_id != pet_id &&
          char_has_mud_event(&owner, eC_EIDOLON) != NULL &&
          keeper_query_int(connection, "SELECT COUNT(*) FROM pet_data WHERE pet_state = 0") == 1;
      do_call(&owner, "eidolon", 0, 0);
      dismissed_and_reacquired = dismissed_and_reacquired && owner.followers != NULL &&
                                 owner.followers->follower == reclaimed &&
                                 owner.followers->next == NULL;
      snprintf(dismissal_error, sizeof(dismissal_error),
               "fresh eidolon: present=%d level=%d id=%ld old=%ld cooldown=%d: %.300s",
               reclaimed != NULL, reclaimed ? GET_LEVEL(reclaimed) : -1,
               reclaimed ? reclaimed->pet_data_id : 0, pet_id,
               char_has_mud_event(&owner, eC_EIDOLON) != NULL, descriptor.output);
    }
    if (reclaimed != NULL)
      extract_char(reclaimed);
    extract_pending_chars();
  }
  clear_char_event_list(&owner);
  if (owner.events != NULL)
  {
    free_list(owner.events);
    owner.events = NULL;
  }
  while (owner.affected != NULL)
    affect_remove_no_total(&owner, owner.affected);
  remove_all_perks(&owner);
  free(GET_TITLE(&owner));
  free(GET_IMM_TITLE(&owner));
  domain_event_world_forget_character(&owner);
  owner.desc = NULL;
  if (owns_event_bus)
  {
    domain_event_runtime_shutdown();
    event_free_all();
  }
  mob_proto = saved_prototypes;
  obj_index = saved_obj_index;
  obj_proto = saved_obj_proto;
  top_of_objt = saved_top_objt;
  character_list = saved_characters;
  if (created_command_list)
    free_command_list();
  end_gameplay_fixture(&fixture);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);
  ProtocolDestroy(descriptor.pProtocol);
  if (descriptor.large_outbuf != NULL)
  {
    free(descriptor.large_outbuf->text);
    free(descriptor.large_outbuf);
  }
  free(GET_EIDOLON_SHORT_DESCRIPTION((&owner)));
  free(GET_EIDOLON_LONG_DESCRIPTION((&owner)));

  CuAssert(tc, dismissal_error, dismissed_and_reacquired);
  CuAssert(tc, respec_error, respec_preserved_storage);
  CuAssertTrue(tc, activation_failures_retained);
  CuAssertTrue(tc, publication_failure_retained);
  CuAssertIntEquals(tc, 1, trace.arrivals);
  CuAssertTrue(tc, trace.published_with_gear);
  CuAssertTrue(tc, named);
  CuAssertTrue(tc, name_denials);
  CuAssertTrue(tc, failed_name_retained);
  CuAssertTrue(tc, stable_failure_message);
  CuAssertTrue(tc, schema_created);
  CuAssertTrue(tc, stored);
  CuAssertTrue(tc, gear_left_with_pet);
  CuAssertIntEquals(tc, 1, stored_count);
  CuAssertTrue(tc, snapshot_kept_storage);
  CuAssertTrue(tc, reclaimed_identity);
  CuAssertTrue(tc, listed_id_matches);
  CuAssertTrue(tc, retry_kept_one_copy);
  CuAssertTrue(tc, repeat_denied);
  CuAssertTrue(tc, foreign_owner_denied);
}

void Test_pet_keeper_stores_and_reclaims_the_same_pet(CuTest *tc)
{
  verify_named_pet_keeper_round_trip(tc, false);
}

void Test_named_eidolon_keeper_restore_preserves_saved_identity(CuTest *tc)
{
  verify_named_pet_keeper_round_trip(tc, true);
}

/* Owner death ends following, but eligible pets stay owned and reclaimable. */
void Test_owner_death_stores_surviving_pets_within_capacity(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct char_data prototype;
  struct char_data owner;
  struct player_special_data owner_specials = {0};
  struct char_data *first;
  struct char_data *second;
  struct char_data *overflow;
  struct char_data *saved_prototypes;
  struct char_data *saved_characters;
  const char *enabled;
  MYSQL *connection;
  MYSQL *saved_conn;
  bool saved_available;
  bool schema_created;
  bool overflow_retained;
  int stored;
  int stored_rows;
  int overflow_stored;
  int index;
  const char *filler_insert =
      "INSERT INTO pet_data (owner_name, pet_name, pet_sdesc, pet_ldesc, pet_ddesc, vnum, "
      "level, hp, max_hp, str, con, dex, ac, intel, wis, cha, owner_id, owner_created, "
      "pet_state) VALUES ('DyingOwner', 'filler', 'filler', 'filler', 'filler', 1, 1, 1, 1, "
      "1, 1, 1, 1, 1, 1, 1, 6001, 4321, 1)";

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }
  connection = open_keeper_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  saved_characters = character_list;
  conn = connection;
  mysql_available = true;
  schema_created = create_keeper_temporary_schema(connection);

  begin_gameplay_fixture(&fixture);
  saved_prototypes = mob_proto;
  initialize_test_npc(&prototype, "a surviving companion", NOWHERE);
  prototype.player.name = CuMutableString("companion");
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = 100;
  GET_REAL_MAX_HIT(&prototype) = 100;
  GET_REAL_MAX_MOVE(&prototype) = 100;
  mob_proto = &prototype;

  clear_char(&owner);
  owner.player_specials = &owner_specials;
  owner.player.name = CuMutableString("DyingOwner");
  GET_LEVEL(&owner) = 20;
  GET_POS(&owner) = POS_STANDING;
  GET_IDNUM(&owner) = 6001;
  owner.player.time.birth = (time_t)4321;
  owner.pet_roster_load_state = PET_ROSTER_LOADED;
  char_to_room(&owner, 0);

  first = read_mobile(0, REAL);
  char_to_room(first, 0);
  add_follower(first, &owner);
  SET_BIT_AR(AFF_FLAGS(first), AFF_CHARM);
  second = read_mobile(0, REAL);
  char_to_room(second, 0);
  add_follower(second, &owner);
  SET_BIT_AR(AFF_FLAGS(second), AFF_CHARM);

  stored = schema_created ? pet_store_surviving_followers(&owner) : -1;
  extract_pending_chars();
  stored_rows = keeper_query_int(connection, "SELECT COUNT(*) FROM pet_data WHERE pet_state = 1");

  /* A full keeper releases the remaining pets exactly as before. */
  for (index = stored_rows; index >= 0 && index < PET_KEEPER_CAPACITY; index++)
  {
    if (mysql_query(connection, filler_insert))
      break;
  }
  overflow = read_mobile(0, REAL);
  char_to_room(overflow, 0);
  add_follower(overflow, &owner);
  SET_BIT_AR(AFF_FLAGS(overflow), AFF_CHARM);
  overflow_stored = pet_store_surviving_followers(&owner);
  overflow_retained = overflow_stored == 0 && !MOB_FLAGGED(overflow, MOB_NOTDEADYET);
  extract_char(overflow);
  extract_pending_chars();

  mob_proto = saved_prototypes;
  character_list = saved_characters;
  end_gameplay_fixture(&fixture);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, schema_created);
  CuAssertIntEquals(tc, 2, stored);
  CuAssertIntEquals(tc, 2, stored_rows);
  CuAssertTrue(tc, overflow_retained);
}

/* The unseen servant is a utility conjuration: it handles items for its caster
 * without fighting, and it does nothing at all without the spell. */
void Test_unseen_servant_handles_items_only_while_conjured(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct affected_type servant_affect;
  struct obj_data *crate;
  struct obj_data *chest;
  bool denied_without_servant;
  bool fetched_past_item_count;
  bool denied_in_combat;
  bool stowed_in_container;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  fixture.actor.player.name = CuMutableString("servant caster");
  GET_LEVEL(&fixture.actor) = 10;

  crate = create_obj();
  GET_OBJ_RNUM(crate) = NOTHING;
  crate->name = strdup("crate");
  crate->short_description = strdup("a small crate");
  crate->description = strdup("A small crate rests here.");
  SET_BIT_AR(GET_OBJ_WEAR(crate), ITEM_WEAR_TAKE);
  GET_OBJ_WEIGHT(crate) = 5;
  obj_to_room(crate, 0);

  do_servant(&fixture.actor, "get crate", 0, 0);
  denied_without_servant = world[0].contents == crate;

  new_affect(&servant_affect);
  servant_affect.spell = SPELL_UNSEEN_SERVANT;
  servant_affect.location = APPLY_SPECIAL;
  servant_affect.modifier = 100;
  servant_affect.duration = 10;
  affect_to_char(&fixture.actor, &servant_affect);

  /* A full pair of hands does not stop the servant from fetching. */
  IS_CARRYING_N(&fixture.actor) = CAN_CARRY_N(&fixture.actor);
  do_servant(&fixture.actor, "get crate", 0, 0);
  fetched_past_item_count = fixture.actor.carrying == crate && world[0].contents == NULL;

  chest = create_obj();
  GET_OBJ_RNUM(chest) = NOTHING;
  chest->name = strdup("chest");
  chest->short_description = strdup("a stout chest");
  chest->description = strdup("A stout chest rests here.");
  GET_OBJ_TYPE(chest) = ITEM_CONTAINER;
  GET_OBJ_VAL(chest, 0) = 100;
  SET_BIT_AR(GET_OBJ_WEAR(chest), ITEM_WEAR_TAKE);
  obj_to_char(chest, &fixture.actor);

  FIGHTING(&fixture.actor) = &fixture.victim;
  do_servant(&fixture.actor, "put crate chest", 0, 0);
  denied_in_combat = chest->contains == NULL;
  FIGHTING(&fixture.actor) = NULL;

  do_servant(&fixture.actor, "put crate chest", 0, 0);
  stowed_in_container = chest->contains == crate;

  while (fixture.actor.carrying != NULL)
    extract_obj(fixture.actor.carrying);
  while (world[0].contents != NULL)
    extract_obj(world[0].contents);
  while (fixture.actor.affected != NULL)
    affect_remove(&fixture.actor, fixture.actor.affected);
  end_gameplay_fixture(&fixture);

  CuAssertTrue(tc, denied_without_servant);
  CuAssertTrue(tc, fetched_past_item_count);
  CuAssertTrue(tc, denied_in_combat);
  CuAssertTrue(tc, stowed_in_container);
}

/** Both presses of D and the saved player file must agree on all preference flags. */
static bool restore_defaults_twice(struct char_data *source, bool staff)
{
  struct descriptor_data *d = source->desc;
  struct char_data *loaded = new_char();
  int first[PR_ARRAY_MAX];
  bool correct, repeated, saved;

  REMOVE_BIT_AR(PRF_FLAGS(source), PRF_AUTOMAP);
  REMOVE_BIT_AR(PRF_FLAGS(source), PRF_AUTOKEY);
  REMOVE_BIT_AR(PRF_FLAGS(source), PRF_AUTODOOR);
  SET_BIT_AR(PRF_FLAGS(source), PRF_SOUND);
  do_oasis_prefedit(source, "", 0, 0);
  prefedit_parse(d, CuMutableString("d"));
  memcpy(first, PREFEDIT_GET_FLAGS, sizeof(first));
  correct = IS_SET_AR(first, PRF_AUTOMAP) && IS_SET_AR(first, PRF_AUTOKEY) &&
            IS_SET_AR(first, PRF_AUTODOOR) && !!IS_SET_AR(first, PRF_NOHASSLE) == staff &&
            !!IS_SET_AR(first, PRF_HOLYLIGHT) == staff &&
            !!IS_SET_AR(first, PRF_SHOWVNUMS) == staff && IS_SET_AR(first, PRF_SCREEN_READER) &&
            !IS_SET_AR(first, PRF_SOUND);
  prefedit_parse(d, CuMutableString("d"));
  repeated = memcmp(first, PREFEDIT_GET_FLAGS, sizeof(first)) == 0;
  prefedit_parse(d, CuMutableString("q"));
  prefedit_parse(d, CuMutableString("y"));
  saved = d->olc == NULL && load_char(GET_NAME(source), loaded) == 0 &&
          memcmp(first, PRF_FLAGS(source), sizeof(first)) == 0 &&
          memcmp(first, PRF_FLAGS(loaded), sizeof(first)) == 0;
  free_char(loaded);
  return correct && repeated && saved;
}

/** Round-trip output choices, persist muted defaults, and retain choices on failed saves. */
void Test_gameplay_output_preferences_persist_and_failed_changes_roll_back(CuTest *tc)
{
  char temporary_directory[] = "/tmp/luminari-player-fixture-XXXXXX";
  struct player_index_element index[1] = {0};
  struct player_index_element *saved_table = player_table;
  int saved_top = top_of_p_table;
  struct char_data *source = new_char();
  struct char_data *loaded = new_char();
  struct descriptor_data descriptor = {0};
  char directory[PATH_MAX], filename[MAX_FILEPATH], name[32];
  char failure_directory[] = "/tmp/luminari-output-save-XXXXXX";
  char on[] = "on", off[] = "off";
  int result, legacy_result, failure_start;
  FILE *legacy_file;
  unsigned char *before, *after;
  size_t before_size, after_size;
  bool unchanged, rolled_back, shifted;
  bool restored_reader, restored_sound, retained_map, failure_restored, legacy_defaults;
  bool player_defaults, staff_defaults, defaults_muted, prefedit_restored_prompt;

  snprintf(name, sizeof(name), "Zzaccess%ld", (long)getpid());
  index[0].name = name;
  index[0].id = 4251;
  index[0].level = 7;
  player_table = index;
  top_of_p_table = 0;
  source->player.name = strdup(name);
  GET_PFILEPOS(source) = 0;
  GET_IDNUM(source) = 4251;
  GET_LEVEL(source) = 7;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.character = source;
  STATE(&descriptor) = CON_PLAYING;
  source->desc = &descriptor;
  SET_BIT_AR(PRF_FLAGS(source), PRF_AUTOMAP);
  SET_BIT_AR(PRF_FLAGS(source), PRF_DISPHP);
  CuAssertPtrNotNull(tc, getcwd(directory, sizeof(directory)));
  enter_player_fixture(tc, temporary_directory);
  CuAssertTrue(tc, get_filename(filename, sizeof(filename), PLR_FILE, name));
  do_screenreader(source, on, 0, 0);
  do_sound(source, on, 0, 0);

  /* Losing the entry or reusing its name must not replace the saved file. */
  CuAssertIntEquals(tc, DURABLE_FILE_READ,
                    read_durable_file(filename, MAX_STRING_LENGTH, &before, &before_size));
  top_of_p_table = -1;
  do_screenreader(source, off, 0, 0);
  top_of_p_table = 0;
  index[0].id++;
  do_sound(source, off, 0, 0);
  index[0].id--;
  rolled_back = PRF_FLAGGED(source, PRF_SCREEN_READER) && PRF_FLAGGED(source, PRF_SOUND) &&
                strstr(descriptor.output, "Unable to save screen-reader mode") &&
                strstr(descriptor.output, "Unable to save sound");
  unchanged = read_durable_file(filename, before_size, &after, &after_size) == DURABLE_FILE_READ &&
              before_size == after_size && memcmp(before, after, before_size) == 0;
  free(before);
  free(after);
  result = load_char(name, loaded);
  restored_reader = PRF_FLAGGED(loaded, PRF_SCREEN_READER);
  restored_sound = PRF_FLAGGED(loaded, PRF_SOUND);
  retained_map = PRF_FLAGGED(loaded, PRF_AUTOMAP) && PRF_FLAGGED(loaded, PRF_DISPHP);
  free_char(loaded);

  /* Removing an earlier character shifts this player's index while they are online. */
  GET_PFILEPOS(source) = 1;
  shifted = save_char_checked(source, 0) && GET_PFILEPOS(source) == 0;

  /* Staff start with the three staff flags clear. A mortal reset must remove them. */
  descriptor.pProtocol->bMSP = true;
  GET_LEVEL(source) = LVL_IMPL;
  staff_defaults = restore_defaults_twice(source, true);
  GET_LEVEL(source) = 7;
  player_defaults = restore_defaults_twice(source, false);
  defaults_muted = descriptor.pProtocol->bMSP && !SoundEnabled(&descriptor) &&
                   !strcmp(ProtocolOutput(&descriptor, "\t!SOUND(luminari-test.wav)", NULL), "");
  loaded = new_char();

  /* The menu that shows the prompt settings can also stop reader mode from hiding them. */
  do_oasis_prefedit(source, "", 0, 0);
  prefedit_parse(&descriptor, CuMutableString("r"));
  prefedit_parse(&descriptor, CuMutableString("q"));
  prefedit_parse(&descriptor, CuMutableString("y"));
  CuAssertIntEquals(tc, 0, load_char(name, loaded));
  prefedit_restored_prompt = !PRF_FLAGGED(loaded, PRF_SCREEN_READER) && !is_prompt_empty(source) &&
                             !is_prompt_empty(loaded);
  SET_BIT_AR(PRF_FLAGS(source), PRF_SCREEN_READER);
  free_char(loaded);
  loaded = new_char();

  legacy_file = fopen(filename, "w");
  CuAssertPtrNotNull(tc, legacy_file);
  fprintf(legacy_file, "Name: %s\nId  : 4251\nLevl: 7\n", name);
  fclose(legacy_file);
  legacy_result = load_char(name, loaded);
  legacy_defaults = !PRF_FLAGGED(loaded, PRF_SCREEN_READER) && !PRF_FLAGGED(loaded, PRF_SOUND);
  unlink(filename);
  CuAssertIntEquals(tc, 0, leave_player_fixture(directory, temporary_directory));

  /* Exercise the actual checked-save failure without touching another player. */
  SET_BIT_AR(PRF_FLAGS(source), PRF_SOUND);
  CuAssertPtrNotNull(tc, mkdtemp(failure_directory));
  CuAssertIntEquals(tc, 0, chdir(failure_directory));
  failure_start = descriptor.bufptr;
  do_screenreader(source, off, 0, 0);
  do_sound(source, off, 0, 0);
  failure_restored = PRF_FLAGGED(source, PRF_SCREEN_READER) && PRF_FLAGGED(source, PRF_SOUND) &&
                     strstr(descriptor.output + failure_start, "previous setting remains") != NULL;
  CuAssertIntEquals(tc, 0, chdir(directory));
  rmdir(failure_directory);
  source->desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  if (descriptor.large_outbuf != NULL)
  {
    free(descriptor.large_outbuf->text);
    free(descriptor.large_outbuf);
  }
  free_char(source);
  free_char(loaded);
  player_table = saved_table;
  top_of_p_table = saved_top;
  CuAssertIntEquals(tc, 0, result);
  CuAssertTrue(tc, unchanged);
  CuAssertTrue(tc, rolled_back);
  CuAssertTrue(tc, shifted);
  CuAssertTrue(tc, restored_reader);
  CuAssertTrue(tc, restored_sound);
  CuAssertTrue(tc, retained_map);
  CuAssertTrue(tc, player_defaults);
  CuAssertTrue(tc, staff_defaults);
  CuAssertTrue(tc, defaults_muted);
  CuAssertTrue(tc, prefedit_restored_prompt);
  CuAssertTrue(tc, failure_restored);
  CuAssertIntEquals(tc, 0, legacy_result);
  CuAssertTrue(tc, legacy_defaults);
}

/* Both full-prompt aliases restore the fields cleared by their off aliases. */
void Test_gameplay_prompt_all_restores_gold_and_time_after_none(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  const char *enable[] = {"all", "on"};
  const char *disable[] = {"none", "off"};
  bool restored = true, cleared = true;
  size_t i;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  for (i = 0; i < sizeof(enable) / sizeof(enable[0]); i++)
  {
    do_display(&fixture.actor, disable[i], 0, 0);
    cleared = cleared && is_prompt_empty(&fixture.actor) &&
              !PRF_FLAGGED(&fixture.actor, PRF_DISPGOLD) &&
              !PRF_FLAGGED(&fixture.actor, PRF_DISPTIME);
    do_display(&fixture.actor, enable[i], 0, 0);
    restored = restored && !is_prompt_empty(&fixture.actor) &&
               PRF_FLAGGED(&fixture.actor, PRF_DISPGOLD) &&
               PRF_FLAGGED(&fixture.actor, PRF_DISPTIME);
  }
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, cleared);
  CuAssertTrue(tc, restored);
}

/* A mistyped prompt command used to clear every field before it reported the mistake. */
void Test_gameplay_prompt_mistake_keeps_the_current_prompt(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  const char *mistakes[] = {"", "default", "hz", "z"};
  bool kept = true, letters_set;
  size_t i;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  SET_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_DISPMOVE);
  SET_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_DISPGOLD);
  for (i = 0; i < sizeof(mistakes) / sizeof(mistakes[0]); i++)
  {
    do_display(&fixture.actor, mistakes[i], 0, 0);
    kept = kept && PRF_FLAGGED(&fixture.actor, PRF_DISPMOVE) &&
           PRF_FLAGGED(&fixture.actor, PRF_DISPGOLD) && !PRF_FLAGGED(&fixture.actor, PRF_DISPHP);
  }
  /* The help file has always listed M, so it picks PSP just as P does. */
  do_display(&fixture.actor, "Hm", 0, 0);
  letters_set =
      PRF_FLAGGED(&fixture.actor, PRF_DISPHP) && PRF_FLAGGED(&fixture.actor, PRF_DISPPSP) &&
      !PRF_FLAGGED(&fixture.actor, PRF_DISPMOVE) && !PRF_FLAGGED(&fixture.actor, PRF_DISPGOLD);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, kept);
  CuAssertTrue(tc, letters_set);
}

/** Suppress gameplay prompts while preserving telnet delimiters and pager/editor instructions. */
void Test_gameplay_screen_reader_hides_actual_prompts_but_keeps_input_instructions(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct descriptor_data descriptor = {0};
  struct player_special_data specials = {0};
  char *editor_text = NULL;
  const char telnet_go_ahead[] = {(char)255, (char)249, '\0'};
  const char *prompt;
  bool normal_visible, idle_hidden, combat_hidden, pager_visible, editor_visible;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  fixture.actor.player.name = CuMutableString("Accessibility fixture");
  fixture.actor.desc = &descriptor;
  descriptor.character = &fixture.actor;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.pProtocol = ProtocolCreate();
  STATE(&descriptor) = CON_PLAYING;
  SET_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_DISPHP);
  SET_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_AFK);
  prompt = comm_make_prompt_for_test(&descriptor);
  normal_visible = strstr(prompt, "100") != NULL && strstr(prompt, "AFK") != NULL;
  SET_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_SCREEN_READER);
  idle_hidden = !strcmp(comm_make_prompt_for_test(&descriptor), telnet_go_ahead);
  FIGHTING(&fixture.actor) = &fixture.victim;
  FIGHTING(&fixture.victim) = &fixture.actor;
  combat_hidden = !strcmp(comm_make_prompt_for_test(&descriptor), telnet_go_ahead);
  descriptor.showstr_count = 2;
  pager_visible = strstr(comm_make_prompt_for_test(&descriptor), "Return to continue") != NULL;
  descriptor.showstr_count = 0;
  descriptor.str = &editor_text;
  editor_visible = strstr(comm_make_prompt_for_test(&descriptor), "]") != NULL;
  descriptor.str = NULL;
  fixture.actor.desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, normal_visible);
  CuAssertTrue(tc, idle_hidden);
  CuAssertTrue(tc, combat_hidden);
  CuAssertTrue(tc, pager_visible);
  CuAssertTrue(tc, editor_visible);
}

/* The exits prompt lists the room's exits, and fog or blindness leaves it listing none. */
void Test_gameplay_prompt_exits_hide_in_fog_and_blindness(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct descriptor_data descriptor = {0};
  struct player_special_data specials = {0};
  const char *prompt;
  bool clear_shows_north, fog_hides, blind_hides;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  fixture.actor.player.name = CuMutableString("Exit prompt fixture");
  fixture.actor.desc = &descriptor;
  descriptor.character = &fixture.actor;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.pProtocol = ProtocolCreate();
  STATE(&descriptor) = CON_PLAYING;
  SET_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_DISPEXITS);
  prompt = comm_make_prompt_for_test(&descriptor);
  clear_shows_north = strstr(prompt, "EX:N") != NULL && strstr(prompt, "None!") == NULL;
  SET_BIT(ROOM_AFFECTIONS(0), RAFF_FOG);
  fog_hides = strstr(comm_make_prompt_for_test(&descriptor), "EX:None! ") != NULL;
  REMOVE_BIT(ROOM_AFFECTIONS(0), RAFF_FOG);
  SET_BIT_AR(AFF_FLAGS(&fixture.actor), AFF_BLIND);
  blind_hides = strstr(comm_make_prompt_for_test(&descriptor), "EX:None! ") != NULL;
  fixture.actor.desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, clear_shows_north);
  CuAssertTrue(tc, fog_hides);
  CuAssertTrue(tc, blind_hides);
}

/* True when the protocol report's field for label shows answer before the next field. */
static bool protocol_report_shows(const char *report, const char *label, const char *answer)
{
  const char *field = strstr(report, label);
  const char *end;

  if (field == NULL)
    return false;
  end = strpbrk(field, "|\r");
  field = strstr(field, answer);
  return field != NULL && (end == NULL || field < end);
}

/* After negotiation the connection reports each protocol the client agreed to and moves on to
 * the account name prompt. */
void Test_gameplay_protocol_report_moves_on_to_the_account_name(CuTest *tc)
{
  struct descriptor_data descriptor = {0};
  struct mud_event_data event = {0};
  long result;
  bool reported;

  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.pProtocol = ProtocolCreate();
  CuAssertPtrNotNull(tc, descriptor.pProtocol);
  descriptor.pProtocol->bMSDP = true;
  descriptor.pProtocol->bGMCP = true;
  event.pStruct = &descriptor;

  result = get_protocols(&event);

  reported = protocol_report_shows(descriptor.output, "MXP", "No") &&
             protocol_report_shows(descriptor.output, "MSDP", "Yes") &&
             protocol_report_shows(descriptor.output, "GMCP", "Yes");
  if (descriptor.large_outbuf != NULL)
  {
    free(descriptor.large_outbuf->text);
    free(descriptor.large_outbuf);
  }
  ProtocolDestroy(descriptor.pProtocol);
  CuAssertIntEquals(tc, 0, (int)result);
  CuAssertTrue(tc, reported);
  CuAssertIntEquals(tc, CON_ACCOUNT_NAME, STATE(&descriptor));
  CuAssertIntEquals(tc, 0, (int)get_protocols(NULL));
}

/** Compare reader-mode room output with mapless output using the real room renderer. */
static void verify_screen_reader_room_text(CuTest *tc, bool wilderness)
{
  struct gameplay_fixture fixture;
  struct descriptor_data descriptor = {0};
  struct player_special_data specials = {0};
  char *without_map;
  bool same_text, useful_text;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  fixture.actor.player.name = CuMutableString("Accessibility fixture");
  fixture.actor.desc = &descriptor;
  fixture.rooms[0].light = 1;
  fixture.rooms[0].people = NULL;
  if (wilderness)
  {
    SET_BIT_AR(ZONE_FLAGS(0), ZONE_WILDERNESS);
    fixture.rooms[0].sector_type = SECT_FIELD;
  }
  descriptor.character = &fixture.actor;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.pProtocol = ProtocolCreate();
  STATE(&descriptor) = CON_PLAYING;
  look_at_room(&fixture.actor, TRUE);
  without_map = strdup(descriptor.output);
  useful_text = wilderness ? strlen(without_map) > strlen(fixture.rooms[0].name) + 20
                           : strstr(without_map, "A production-linked test room.") != NULL;
  descriptor.output[0] = '\0';
  descriptor.bufptr = 0;
  descriptor.bufspace = descriptor.large_outbuf ? LARGE_BUFSIZE - 1 : SMALL_BUFSIZE - 1;
  SET_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_AUTOMAP);
  SET_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_SCREEN_READER);
  look_at_room(&fixture.actor, TRUE);
  same_text = !strcmp(without_map, descriptor.output);
  free(without_map);
  fixture.actor.desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  if (descriptor.large_outbuf != NULL)
  {
    free(descriptor.large_outbuf->text);
    free(descriptor.large_outbuf);
  }
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, useful_text);
  CuAssertTrue(tc, same_text);
}

/** Keep ordinary room descriptions identical to explicit mapless output in reader mode. */
void Test_gameplay_screen_reader_room_output_matches_mapless_description(CuTest *tc)
{
  verify_screen_reader_room_text(tc, false);
}

/** Keep wilderness descriptions identical to explicit mapless output in reader mode. */
void Test_gameplay_screen_reader_wilderness_output_matches_mapless_description(CuTest *tc)
{
  verify_screen_reader_room_text(tc, true);
}

/** Edit consent independently of MSP and restore live preferences after a failed save. */
void Test_gameplay_prefedit_sound_keeps_capability_and_rolls_back_failed_save(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct descriptor_data descriptor = {0};
  struct player_special_data specials = {0};
  char directory[PATH_MAX];
  char failure_directory[] = "/tmp/luminari-prefedit-save-XXXXXX";
  bool copied, capability_retained, rolled_back, no_success;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  fixture.actor.player.name = CuMutableString("Accessibility fixture");
  fixture.actor.desc = &descriptor;
  descriptor.character = &fixture.actor;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.pProtocol = ProtocolCreate();
  STATE(&descriptor) = CON_PLAYING;
  SET_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_SCREEN_READER);
  SET_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_SOUND);
  do_oasis_prefedit(&fixture.actor, "", 0, 0);
  copied = IS_SET_AR(OLC_PREFS(&descriptor)->edited.pref_flags, PRF_SCREEN_READER) &&
           IS_SET_AR(OLC_PREFS(&descriptor)->edited.pref_flags, PRF_SOUND);
  prefedit_parse(&descriptor, CuMutableString("t"));
  prefedit_parse(&descriptor, CuMutableString("o"));
  prefedit_parse(&descriptor, CuMutableString("r"));
  capability_retained = descriptor.pProtocol->bGMCP && !descriptor.pProtocol->bMSP &&
                        strstr(descriptor.output, "Your client") != NULL &&
                        !IS_SET_AR(OLC_PREFS(&descriptor)->edited.pref_flags, PRF_SOUND);
  OLC_MODE(&descriptor) = PREFEDIT_CONFIRM_SAVE;
  CuAssertPtrNotNull(tc, getcwd(directory, sizeof(directory)));
  CuAssertPtrNotNull(tc, mkdtemp(failure_directory));
  CuAssertIntEquals(tc, 0, chdir(failure_directory));
  prefedit_parse(&descriptor, CuMutableString("y"));
  CuAssertIntEquals(tc, 0, chdir(directory));
  rmdir(failure_directory);
  rolled_back = PRF_FLAGGED(&fixture.actor, PRF_SCREEN_READER) &&
                PRF_FLAGGED(&fixture.actor, PRF_SOUND) && descriptor.olc != NULL &&
                OLC_MODE(&descriptor) == PREFEDIT_CONFIRM_SAVE;
  no_success = strstr(descriptor.output, "Preferences saved.") == NULL;
  prefedit_parse(&descriptor, CuMutableString("n"));
  domain_event_world_forget_character(&fixture.actor);
  fixture.actor.desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  if (descriptor.large_outbuf != NULL)
  {
    free(descriptor.large_outbuf->text);
    free(descriptor.large_outbuf);
  }
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, copied);
  CuAssertTrue(tc, capability_retained);
  CuAssertTrue(tc, rolled_back);
  CuAssertTrue(tc, no_success);
}

static void verify_artifact_pet_acquisition(CuTest *tc, int mode, int artifact)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct char_data prototype, *pet;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  struct obj_data sword = {0};
  struct index_data sword_index = {0};
  struct index_data *saved_obj_index = obj_index;
  struct follow_type existing = {0};
  bool created_commands, handled, created, repeat_denied;
  int owner_hp, cooldown;
  mob_vnum pet_vnum = artifact == 0 ? PET_XVIM_NIGHTMARE : artifact == 1 ? 101225 : 132131;
  obj_vnum sword_vnum = artifact == 0 ? 100501 : artifact == 1 ? 109802 : 132118;
  const char *word = artifact == 0 ? "nightmare" : "wind";
  SPECIAL_DECL(*summon) = artifact == 0   ? xvim_artifact
                          : artifact == 1 ? whisperwind
                                          : ancient_moonblade;

  begin_gameplay_fixture(&fixture);
  created_commands = complete_cmd_info == NULL;
  if (created_commands)
    create_command_list();
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player.name = CuMutableString("nightmareowner");
  fixture.actor.player_specials = &specials;
  fixture.actor.pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(&fixture.actor) = -1;
  GET_LEVEL(&fixture.actor) = 10;
  GET_CHA(&fixture.actor) = 10;
  GET_HIT(&fixture.actor) = 17;
  sword_index.vnum = sword_vnum;
  obj_index = &sword_index;
  GET_OBJ_RNUM(&sword) = 0;
  GET_EQ(&fixture.actor, WEAR_WIELD_1) = &sword;
  initialize_test_npc(&prototype, "nightmare", NOWHERE);
  prototype.player.name = CuMutableString("nightmare");
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = GET_REAL_MAX_HIT(&prototype) = 100;
  GET_REAL_MAX_MOVE(&prototype) = 100;
  mob_proto = &prototype;
  fixture.mobile_index[0].vnum = mode == 1 ? 1 : pet_vnum;
  if (mode == 2)
  {
    existing.follower = &fixture.victim;
    fixture.actor.followers = &existing;
    fixture.victim.master = &fixture.actor;
    GET_MOB_RNUM(&fixture.victim) = 0;
    SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
  }
  handled = summon(&fixture.actor, &sword, find_command("whisper"), word);
  owner_hp = GET_HIT(&fixture.actor);
  pet = fixture.actor.followers != NULL ? fixture.actor.followers->follower : NULL;
  if (pet == &fixture.victim)
    pet = NULL;
  created = pet != NULL && IS_PET(pet) && IN_ROOM(pet) == 0 && GET_HIT(pet) == GET_MAX_HIT(pet) &&
            (artifact == 0 ? GET_HIT(pet) >= 110 && GET_HIT(pet) <= 160
                           : GET_HIT(pet) == GET_MAX_HIT(&fixture.actor));
  cooldown = GET_OBJ_SPECTIMER(&sword, 1);
  summon(&fixture.actor, &sword, find_command("whisper"), word);
  repeat_denied = fixture.mobile_index[0].number == (mode == 0 ? 1 : 0);
  if (pet != NULL)
    extract_char(pet);
  extract_pending_chars();
  fixture.actor.followers = NULL;
  GET_EQ(&fixture.actor, WEAR_WIELD_1) = NULL;
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  character_list = saved_characters;
  mob_proto = saved_proto;
  point_update_object_forget(&sword);
  obj_index = saved_obj_index;
  if (created_commands)
    free_command_list();
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, handled);
  CuAssertIntEquals(tc, 17, owner_hp);
  CuAssertIntEquals(tc, mode == 0, created);
  CuAssertTrue(tc, repeat_denied);
  CuAssertIntEquals(tc, mode == 0 && artifact != 0 ? 72 : 0, cooldown);
}

void Test_gameplay_xvim_nightmare_preserves_owner_hp_and_enforces_admission(CuTest *tc)
{
  verify_artifact_pet_acquisition(tc, 0, 0);
  verify_artifact_pet_acquisition(tc, 1, 0);
  verify_artifact_pet_acquisition(tc, 2, 0);
}

void Test_gameplay_moonblade_pets_commit_cooldown_only_after_admission(CuTest *tc)
{
  int artifact, mode;

  for (artifact = 1; artifact <= 2; artifact++)
    for (mode = 0; mode <= 2; mode++)
      verify_artifact_pet_acquisition(tc, mode, artifact);
}

static void interrupt_quest_follower_arrival(const struct domain_event_context *context, void *data)
{
  const struct domain_character_moved *event = context->payload;
  struct char_data *pet = domain_event_world_resolve_character(event->character);
  bool *interrupted = data;

  if (pet != NULL && GET_MOB_VNUM(pet) == RETAINER_MOB_VNUM)
  {
    *interrupted = true;
    extract_char(pet);
  }
}

static void verify_quest_pet_reward_admission(CuTest *tc, int mode)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct aq_data quest = {0}, *saved_quests = aquest_table;
  qst_rnum saved_count = total_quests;
  struct char_data prototype, *pet;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  struct follow_type existing = {0};
  struct descriptor_data descriptor = {0};
  struct domain_event_subscription_config observer = {0};
  struct domain_event_subscription_handle subscription;
  bool retained, completed, duplicate_denied, waited_message;
  bool interrupted = false, subscription_active = false;
  bool owns_event_bus = false;
  int gold, points, saved_move_gain;
  int class_num = mode == 5 ? CLASS_WARRIOR : CLASS_WIZARD;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player.name = CuMutableString("questpetowner");
  fixture.actor.player_specials = &specials;
  fixture.actor.pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(&fixture.actor) = -1;
  GET_CHA(&fixture.actor) = 10;
  GET_LEVEL(&fixture.actor) = 30;
  GET_EXP(&fixture.actor) = 1;
  saved_move_gain = class_list[class_num].move_gain;
  class_list[class_num].move_gain = 1;
  GET_GOLD(&fixture.actor) = 0;
  aquest_table = &quest;
  total_quests = 1;
  quest.vnum = 700;
  quest.done = CuMutableString("Your service is complete.");
  quest.follower_reward = RETAINER_MOB_VNUM;
  quest.obj_reward = NOTHING;
  quest.race_reward = mode == 4 ? RACE_LICH : mode == 5 ? RACE_VAMPIRE : RACE_UNDEFINED;
  quest.next_quest = NOTHING;
  quest.gold_reward = 100;
  quest.value[0] = 10;
  GET_QUEST(&fixture.actor, 0) = quest.vnum;
  GET_QUEST_COUNTER(&fixture.actor, 0) = 0;
  initialize_test_npc(&prototype, "quest follower", NOWHERE);
  prototype.player.name = CuMutableString("follower");
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = GET_REAL_MAX_HIT(&prototype) = 100;
  GET_REAL_MAX_MOVE(&prototype) = 100;
  mob_proto = &prototype;
  fixture.mobile_index[0].vnum = mode == 2 ? 1 : RETAINER_MOB_VNUM;
  if (mode == 1)
  {
    existing.follower = &fixture.victim;
    fixture.actor.followers = &existing;
    fixture.victim.master = &fixture.actor;
    SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
  }
  if (mode == 3)
    IN_ROOM(&fixture.actor) = NOWHERE;
  if (mode == 6)
  {
    descriptor.output = descriptor.small_outbuf;
    descriptor.bufspace = SMALL_BUFSIZE - 1;
    descriptor.character = &fixture.actor;
    descriptor.pProtocol = ProtocolCreate();
    fixture.actor.desc = &descriptor;
    if (domain_event_runtime_bus() == NULL)
    {
      event_free_all();
      event_init();
      owns_event_bus = true;
      CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());
    }
    observer.type = DOMAIN_EVENT_CHARACTER_MOVED;
    observer.topic.role = DOMAIN_EVENT_TOPIC_DESTINATION;
    observer.topic.entity = domain_event_room_handle(0);
    observer.owner = domain_event_character_handle(&fixture.actor);
    observer.identity = "test.quest-follower.interrupted-arrival";
    observer.handler = interrupt_quest_follower_arrival;
    observer.handler_context = &interrupted;
    subscription_active = domain_event_subscribe(domain_event_runtime_bus(), &observer,
                                                 &subscription) == DOMAIN_EVENT_OK;
    CuAssertTrue(tc, subscription_active);
  }

  complete_quest(&fixture.actor, 0);
  if (mode == 6)
    extract_pending_chars();
  waited_message =
      mode != 6 || (interrupted && strstr(descriptor.output, "quest reward must wait") != NULL);
  retained = mode == 0 || (mode >= 4 && mode <= 5) ||
             (GET_QUEST(&fixture.actor, 0) == (int)quest.vnum &&
              GET_NUM_QUESTS(&fixture.actor) == 0 && GET_GOLD(&fixture.actor) == 0 &&
              GET_QUESTPOINTS(&fixture.actor) == 0 && fixture.mobile_index[0].number == 0);
  if (subscription_active)
  {
    CuAssertIntEquals(tc, DOMAIN_EVENT_OK,
                      domain_event_unsubscribe(domain_event_runtime_bus(), subscription));
  }
  if ((mode > 0 && mode < 4) || mode == 6)
  {
    fixture.actor.followers = NULL;
    fixture.victim.master = NULL;
    fixture.mobile_index[0].vnum = RETAINER_MOB_VNUM;
    IN_ROOM(&fixture.actor) = 0;
    complete_quest(&fixture.actor, 0);
  }
  pet = fixture.actor.followers != NULL ? fixture.actor.followers->follower : NULL;
  completed = pet != NULL && IS_PET(pet) && IN_ROOM(pet) == 0 &&
              GET_QUEST(&fixture.actor, 0) == (int)NOTHING &&
              is_complete(&fixture.actor, quest.vnum) && GET_NUM_QUESTS(&fixture.actor) == 1;
  if (mode >= 4 && mode <= 5)
    completed = completed && GET_REAL_RACE(&fixture.actor) == quest.race_reward &&
                CLASS_LEVEL((&fixture.actor), class_num) == 1;
  gold = GET_GOLD(&fixture.actor);
  points = GET_QUESTPOINTS(&fixture.actor);
  complete_quest(&fixture.actor, 0);
  duplicate_denied = fixture.mobile_index[0].number == 1 && GET_GOLD(&fixture.actor) == gold &&
                     GET_QUESTPOINTS(&fixture.actor) == points;
  if (pet != NULL)
    extract_char(pet);
  extract_pending_chars();
  fixture.actor.followers = NULL;
  free(specials.saved.completed_quests);
  fixture.actor.desc = NULL;
  if (descriptor.pProtocol)
    ProtocolDestroy(descriptor.pProtocol);
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  if (owns_event_bus)
  {
    domain_event_runtime_shutdown();
    event_free_all();
  }
  character_list = saved_characters;
  mob_proto = saved_proto;
  aquest_table = saved_quests;
  total_quests = saved_count;
  end_gameplay_fixture(&fixture);
  class_list[class_num].move_gain = saved_move_gain;
  if (mode >= 4 && mode <= 5)
    free(GET_TITLE(&fixture.actor));
  CuAssertTrue(tc, retained);
  CuAssertTrue(tc, waited_message);
  CuAssertTrue(tc, completed);
  CuAssertTrue(tc, gold >= 100 && points >= 10);
  CuAssertTrue(tc, duplicate_denied);
}

void Test_gameplay_quest_pet_rewards_wait_for_admission_and_retry_once(CuTest *tc)
{
  int mode;

  for (mode = 0; mode <= 6; mode++)
    verify_quest_pet_reward_admission(tc, mode);
}

void Test_gameplay_incorporeal_pets_reject_physical_objects(CuTest *tc)
{
  struct gameplay_fixture f;
  struct obj_data *item, *bag;
  bool denied_give, denied_get, denied_container, denied_wear, physical_give;
  char get_item[] = "parcel", get_bag_item[] = "parcel bag";

  begin_gameplay_fixture(&f);
  f.victim.master = &f.actor;
  SET_BIT_AR(AFF_FLAGS(&f.victim), AFF_CHARM);
  SET_BIT_AR(AFF_FLAGS(&f.victim), AFF_IMMATERIAL);
  item = create_obj();
  item->name = strdup("parcel");
  item->short_description = strdup("a parcel");
  GET_OBJ_TYPE(item) = ITEM_ARMOR;
  SET_BIT_AR(GET_OBJ_WEAR(item), ITEM_WEAR_TAKE);
  SET_BIT_AR(GET_OBJ_WEAR(item), ITEM_WEAR_HEAD);
  obj_to_char(item, &f.actor);
  denied_give = !perform_give(&f.actor, &f.victim, item) && item->carried_by == &f.actor;
  obj_from_char(item);
  obj_to_room(item, 0);
  do_get(&f.victim, get_item, 0, 0);
  denied_get = item->in_room == 0;
  obj_from_room(item);
  bag = create_obj();
  bag->name = strdup("bag");
  bag->short_description = strdup("a bag");
  GET_OBJ_TYPE(bag) = ITEM_CONTAINER;
  obj_to_char(bag, &f.victim);
  obj_to_obj(item, bag);
  do_get(&f.victim, get_bag_item, 0, 0);
  denied_container = item->in_obj == bag;
  obj_from_obj(item);
  obj_to_char(item, &f.victim);
  perform_wear(&f.victim, item, WEAR_HEAD);
  denied_wear = item->carried_by == &f.victim && GET_EQ(&f.victim, WEAR_HEAD) == NULL;
  obj_from_char(item);
  obj_to_char(item, &f.actor);
  REMOVE_BIT_AR(AFF_FLAGS(&f.victim), AFF_IMMATERIAL);
  physical_give = perform_give(&f.actor, &f.victim, item) && item->carried_by == &f.victim;
  extract_obj(item);
  extract_obj(bag);
  f.victim.master = NULL;
  domain_event_world_forget_character(&f.actor);
  domain_event_world_forget_character(&f.victim);
  end_gameplay_fixture(&f);
  CuAssertTrue(tc, denied_give);
  CuAssertTrue(tc, denied_get);
  CuAssertTrue(tc, denied_container);
  CuAssertTrue(tc, denied_wear);
  CuAssertTrue(tc, physical_give);
}

/* Read the log text written since the capture file was installed, then close it. */
static void read_log_capture(FILE *capture, char *captured, size_t size)
{
  size_t length = 0;

  if (fseek(capture, 0, SEEK_SET) == 0)
    length = fread(captured, 1, size - 1, capture);
  captured[length] = '\0';
  fclose(capture);
}

/* A mob taking from a container never reads the clan fields only players own. */
void Test_gameplay_npc_container_get_does_not_read_player_clan_data(CuTest *tc)
{
  struct gameplay_fixture f;
  struct obj_data *item, *bag;
  FILE *saved_log = logfile;
  FILE *capture = tmpfile();
  char captured[MAX_STRING_LENGTH];
  char get_bag_item[] = "parcel bag";
  bool taken;

  CuAssertPtrNotNull(tc, capture);
  begin_gameplay_fixture(&f);
  item = create_obj();
  item->name = strdup("parcel");
  item->short_description = strdup("a parcel");
  GET_OBJ_TYPE(item) = ITEM_OTHER;
  SET_BIT_AR(GET_OBJ_WEAR(item), ITEM_WEAR_TAKE);
  bag = create_obj();
  bag->name = strdup("bag");
  bag->short_description = strdup("a bag");
  GET_OBJ_TYPE(bag) = ITEM_CONTAINER;
  obj_to_char(bag, &f.victim);
  obj_to_obj(item, bag);

  logfile = capture;
  do_get(&f.victim, get_bag_item, 0, 0);
  logfile = saved_log;
  taken = item->carried_by == &f.victim;

  extract_obj(item);
  extract_obj(bag);
  domain_event_world_forget_character(&f.actor);
  domain_event_world_forget_character(&f.victim);
  end_gameplay_fixture(&f);
  read_log_capture(capture, captured, sizeof(captured));
  CuAssertTrue(tc, taken);
  CuAssertTrue(tc, strstr(captured, "Mob using") == NULL);
}

/* The combat GUI wrappers skip mobs that can hear the room, such as a switched mob. */
void Test_gameplay_combat_gui_wrappers_skip_npc_observers(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct descriptor_data observer;
  FILE *saved_log = logfile;
  FILE *capture = tmpfile();
  char captured[MAX_STRING_LENGTH];

  CuAssertPtrNotNull(tc, capture);
  begin_gameplay_fixture(&f);
  memset(&observer, 0, sizeof(observer));
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.victim.desc = &observer;

  logfile = capture;
  gui_combat_wrap_notvict_open(&f.actor, NULL);
  gui_combat_wrap_notvict_close(&f.actor, NULL);
  logfile = saved_log;

  f.victim.desc = NULL;
  end_gameplay_fixture(&f);
  read_log_capture(capture, captured, sizeof(captured));
  CuAssertTrue(tc, strstr(captured, "Mob using") == NULL);
}

void Test_gameplay_dragon_rider_recognizes_only_its_controlled_bonded_mount(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct char_data other;
  bool bonded, unrelated, separated, unlinked, uncontrolled, wrong_owner, pending;
  int rider_base, mount_base, rider_bonus, mount_bonus;

  begin_gameplay_fixture(&f);
  initialize_test_npc(&other, "other owner", 0);
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  GET_MOB_RNUM(&f.victim) = 0;
  SET_BIT_AR(MOB_FLAGS(&f.victim), MOB_C_DRAGON);
  SET_BIT_AR(AFF_FLAGS(&f.victim), AFF_CHARM);
  f.victim.master = &f.actor;
  mount_char(&f.actor, &f.victim);
  bonded = is_dragon_rider_mount(&f.victim) && is_riding_dragon_mount(&f.actor);
  GET_DAMROLL(&f.actor) = GET_DAMROLL(&f.victim) = 10;
  rider_base = compute_damage_bonus(&f.actor, NULL, NULL, TYPE_HIT, 0, 0, ATTACK_TYPE_PRIMARY);
  mount_base = compute_damage_bonus(&f.victim, NULL, NULL, TYPE_HIT, 0, 0, ATTACK_TYPE_PRIMARY);
  SET_FEAT(&f.actor, FEAT_UNITED_WE_STAND, 1);
  rider_bonus = compute_damage_bonus(&f.actor, NULL, NULL, TYPE_HIT, 0, 0, ATTACK_TYPE_PRIMARY);
  mount_bonus = compute_damage_bonus(&f.victim, NULL, NULL, TYPE_HIT, 0, 0, ATTACK_TYPE_PRIMARY);

  REMOVE_BIT_AR(MOB_FLAGS(&f.victim), MOB_C_DRAGON);
  unrelated = !is_dragon_rider_mount(&f.victim) && !is_riding_dragon_mount(&f.actor);
  SET_BIT_AR(MOB_FLAGS(&f.victim), MOB_C_DRAGON);
  IN_ROOM(&f.victim) = 1;
  separated = !is_riding_dragon_mount(&f.actor);
  IN_ROOM(&f.victim) = 0;
  RIDDEN_BY(&f.victim) = NULL;
  unlinked = !is_riding_dragon_mount(&f.actor);
  RIDDEN_BY(&f.victim) = &f.actor;
  REMOVE_BIT_AR(AFF_FLAGS(&f.victim), AFF_CHARM);
  uncontrolled = !is_riding_dragon_mount(&f.actor);
  SET_BIT_AR(AFF_FLAGS(&f.victim), AFF_CHARM);
  f.victim.master = &other;
  wrong_owner = !is_riding_dragon_mount(&f.actor);
  f.victim.master = &f.actor;
  SET_BIT_AR(MOB_FLAGS(&f.victim), MOB_NOTDEADYET);
  pending = !is_riding_dragon_mount(&f.actor);
  REMOVE_BIT_AR(MOB_FLAGS(&f.victim), MOB_NOTDEADYET);
  dismount_char(&f.actor);
  f.victim.master = NULL;
  end_gameplay_fixture(&f);
  CuAssertTrue(tc, bonded);
  CuAssertIntEquals(tc, 4, rider_bonus - rider_base);
  CuAssertIntEquals(tc, 4, mount_bonus - mount_base);
  CuAssertTrue(tc, unrelated);
  CuAssertTrue(tc, separated);
  CuAssertTrue(tc, unlinked);
  CuAssertTrue(tc, uncontrolled);
  CuAssertTrue(tc, wrong_owner);
  CuAssertTrue(tc, pending);
}

static void verify_mounted_charge_damage(CuTest *tc, bool lance, bool spirited)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct char_data mount;
  struct obj_data *weapon = NULL;
  int ordinary, mounted, on_foot;
  bool stale_cleared;

  begin_gameplay_fixture(&f);
  event_free_all();
  event_init();
  initialize_test_npc(&mount, "charge mount", 0);
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.victim.player.name = CuMutableString("victim");
  GET_REAL_DAMROLL(&f.actor) = GET_DAMROLL(&f.actor) = 20;
  SET_FEAT(&f.actor, FEAT_SPIRITED_CHARGE, spirited);
  if (lance)
  {
    if (weapon_list[WEAPON_TYPE_LANCE].name == NULL)
      load_weapons();
    weapon = create_obj();
    GET_OBJ_TYPE(weapon) = ITEM_WEAPON;
    GET_OBJ_VAL(weapon, 0) = WEAPON_TYPE_LANCE;
    equip_char(&f.actor, weapon, WEAR_WIELD_1);
  }
  FIGHTING(&f.actor) = &f.victim;
  mount_char(&f.actor, &mount);
  circle_srandom(421);
  ordinary = compute_hit_damage(&f.actor, &f.victim, TYPE_HIT, 10, MODE_NORMAL_HIT, false,
                                ATTACK_TYPE_PRIMARY, DAM_BLUDGEON);
  do_charge(&f.actor, "victim", 0, 0);
  circle_srandom(421);
  mounted = compute_hit_damage(&f.actor, &f.victim, TYPE_HIT, 10, MODE_NORMAL_HIT, false,
                               ATTACK_TYPE_PRIMARY, DAM_BLUDGEON);
  dismount_char(&f.actor);
  circle_srandom(421);
  on_foot = compute_hit_damage(&f.actor, &f.victim, TYPE_HIT, 10, MODE_NORMAL_HIT, false,
                               ATTACK_TYPE_PRIMARY, DAM_BLUDGEON);
  mount_char(&f.actor, &mount);
  IN_ROOM(&mount) = 1;
  affect_from_char(&f.actor, SKILL_CHARGE);
  do_charge(&f.actor, "victim", 0, 0);
  stale_cleared = RIDING(&f.actor) == NULL && RIDDEN_BY(&mount) == NULL;
  if (weapon != NULL)
    extract_obj(weapon);
  clear_char_event_list(&f.actor);
  event_free_all();
  domain_event_world_forget_character(&f.actor);
  domain_event_world_forget_character(&f.victim);
  end_gameplay_fixture(&f);
  CuAssertTrue(tc, ordinary > 0);
  CuAssertIntEquals(tc, ordinary * (lance && spirited ? 3 : 2), mounted);
  CuAssertIntEquals(tc, ordinary, on_foot);
  CuAssertTrue(tc, stale_cleared);
}

void Test_gameplay_spirited_charge_requires_a_current_mount(CuTest *tc)
{
  verify_mounted_charge_damage(tc, false, true);
  verify_mounted_charge_damage(tc, true, false);
  verify_mounted_charge_damage(tc, true, true);
}

void Test_gameplay_mounted_combat_negates_one_hit_only_while_riding(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct char_data mount;
  bool blocked, spent, dismounted;

  begin_gameplay_fixture(&f);
  event_free_all();
  event_init();
  initialize_test_npc(&mount, "combat mount", 0);
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  GET_HIT(&f.actor) = GET_MAX_HIT(&f.actor) = GET_REAL_MAX_HIT(&f.actor) = 100000;
  GET_HITROLL(&f.victim) = 20;
  GET_DAMROLL(&f.victim) = 20;
  FIGHTING(&f.actor) = &f.victim;
  FIGHTING(&f.victim) = &f.actor;
  SET_ABILITY(&f.actor, ABILITY_RIDE, 100);
  SET_FEAT(&f.actor, FEAT_MOUNTED_COMBAT, 1);
  mount_char(&f.actor, &mount);
  MOUNTED_BLOCKS_LEFT(&f.actor) = 1;
  circle_srandom(421);
  combat_readied_attack(&f.victim, &f.actor);
  blocked = GET_HIT(&f.actor) == 100000 && MOUNTED_BLOCKS_LEFT(&f.actor) == 0;
  circle_srandom(421);
  combat_readied_attack(&f.victim, &f.actor);
  spent = GET_HIT(&f.actor) < 100000 && MOUNTED_BLOCKS_LEFT(&f.actor) == 0;
  GET_HIT(&f.actor) = 100000;
  MOUNTED_BLOCKS_LEFT(&f.actor) = 1;
  dismount_char(&f.actor);
  circle_srandom(421);
  combat_readied_attack(&f.victim, &f.actor);
  dismounted = GET_HIT(&f.actor) < 100000 && MOUNTED_BLOCKS_LEFT(&f.actor) == 1;
  clear_char_event_list(&f.actor);
  clear_char_event_list(&f.victim);
  event_free_all();
  domain_event_world_forget_character(&f.actor);
  domain_event_world_forget_character(&f.victim);
  end_gameplay_fixture(&f);
  CuAssertTrue(tc, blocked);
  CuAssertTrue(tc, spent);
  CuAssertTrue(tc, dismounted);
}

void Test_gameplay_mounted_combat_blocks_reset_without_accumulating(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct char_data mount;
  int ordinary, legendary, repeated, missing_base, repeated_missing_base, separated;

  begin_gameplay_fixture(&f);
  event_free_all();
  event_init();
  initialize_test_npc(&mount, "combat mount", 0);
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  GET_ATTACK_QUEUE(&f.actor) = create_attack_queue();
  GET_HIT(&f.actor) = GET_MAX_HIT(&f.actor) = 100000;
  GET_HIT(&f.victim) = GET_MAX_HIT(&f.victim) = 100000;
  FIGHTING(&f.actor) = &f.victim;
  mount_char(&f.actor, &mount);
  SET_FEAT(&f.actor, FEAT_MOUNTED_COMBAT, 1);
  MOUNTED_BLOCKS_LEFT(&f.actor) = 9;
  perform_violence(&f.actor, 1);
  ordinary = MOUNTED_BLOCKS_LEFT(&f.actor);
  SET_FEAT(&f.actor, FEAT_LEGENDARY_RIDER, 1);
  perform_violence(&f.actor, 1);
  legendary = MOUNTED_BLOCKS_LEFT(&f.actor);
  perform_violence(&f.actor, 1);
  repeated = MOUNTED_BLOCKS_LEFT(&f.actor);
  SET_FEAT(&f.actor, FEAT_MOUNTED_COMBAT, 0);
  perform_violence(&f.actor, 1);
  missing_base = MOUNTED_BLOCKS_LEFT(&f.actor);
  perform_violence(&f.actor, 1);
  repeated_missing_base = MOUNTED_BLOCKS_LEFT(&f.actor);
  IN_ROOM(&mount) = 1;
  perform_violence(&f.actor, 1);
  separated = MOUNTED_BLOCKS_LEFT(&f.actor);
  dismount_char(&f.actor);
  free_attack_queue(GET_ATTACK_QUEUE(&f.actor));
  GET_ATTACK_QUEUE(&f.actor) = NULL;
  clear_char_event_list(&f.actor);
  clear_char_event_list(&f.victim);
  event_free_all();
  domain_event_world_forget_character(&f.actor);
  domain_event_world_forget_character(&f.victim);
  end_gameplay_fixture(&f);
  CuAssertIntEquals(tc, 1, ordinary);
  CuAssertIntEquals(tc, 2, legendary);
  CuAssertIntEquals(tc, 2, repeated);
  CuAssertIntEquals(tc, 1, missing_base);
  CuAssertIntEquals(tc, 1, repeated_missing_base);
  CuAssertIntEquals(tc, 0, separated);
}

void Test_gameplay_mounted_travel_and_recall_clear_only_separated_riding(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  room_rnum saved_start = r_mortal_start_room;
  bool traveled, returned, recalled, retained_owner, stale_cleared;

  begin_gameplay_fixture(&f);
  event_free_all();
  event_init();
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  SET_FEAT(&f.actor, FEAT_MOUNTED_COMBAT, 1);
  mount_char(&f.actor, &f.victim);
  traveled = perform_move(&f.actor, NORTH, false) == 1 && IN_ROOM(&f.actor) == 1 &&
             IN_ROOM(&f.victim) == 1 && RIDING(&f.actor) == &f.victim &&
             RIDDEN_BY(&f.victim) == &f.actor;
  returned = perform_move(&f.actor, SOUTH, false) == 1 && IN_ROOM(&f.actor) == 0 &&
             IN_ROOM(&f.victim) == 0 && RIDING(&f.actor) == &f.victim;
  f.victim.master = &f.actor;
  SET_BIT_AR(AFF_FLAGS(&f.victim), AFF_CHARM);
  r_mortal_start_room = 1;
  spell_recall(10, &f.actor, &f.actor, NULL, CAST_SPELL);
  recalled = IN_ROOM(&f.actor) == 1 && IN_ROOM(&f.victim) == 0 && RIDING(&f.actor) == NULL &&
             RIDDEN_BY(&f.victim) == NULL;
  retained_owner = f.victim.master == &f.actor && AFF_FLAGGED(&f.victim, AFF_CHARM);
  /* A stale link from any other separation must not affect the next movement. */
  mount_char(&f.actor, &f.victim);
  stale_cleared = perform_move(&f.actor, SOUTH, false) == 1 && RIDING(&f.actor) == NULL &&
                  RIDDEN_BY(&f.victim) == NULL;
  r_mortal_start_room = saved_start;
  f.victim.master = NULL;
  dismount_char(&f.actor);
  clear_char_event_list(&f.actor);
  clear_char_event_list(&f.victim);
  event_free_all();
  domain_event_world_forget_character(&f.actor);
  domain_event_world_forget_character(&f.victim);
  end_gameplay_fixture(&f);
  CuAssertTrue(tc, traveled);
  CuAssertTrue(tc, returned);
  CuAssertTrue(tc, recalled);
  CuAssertTrue(tc, retained_owner);
  CuAssertTrue(tc, stale_cleared);
}

void Test_gameplay_mount_cleanup_preserves_unrelated_reciprocal_links(CuTest *tc)
{
  struct gameplay_fixture f;
  struct char_data other;
  bool valid, separated, stale_rider, stale_mount;

  begin_gameplay_fixture(&f);
  initialize_test_npc(&other, "other rider", 0);
  mount_char(&f.actor, &f.victim);
  mount_cleanup(&f.actor);
  valid = RIDING(&f.actor) == &f.victim && RIDDEN_BY(&f.victim) == &f.actor &&
          f.actor.master == NULL && f.victim.master == NULL;
  IN_ROOM(&f.victim) = 1;
  mount_cleanup(&f.actor);
  separated = RIDING(&f.actor) == NULL && RIDDEN_BY(&f.victim) == NULL;
  IN_ROOM(&f.victim) = 0;
  mount_char(&other, &f.victim);
  RIDING(&f.actor) = &f.victim;
  mount_cleanup(&f.actor);
  stale_rider =
      RIDING(&f.actor) == NULL && RIDING(&other) == &f.victim && RIDDEN_BY(&f.victim) == &other;
  dismount_char(&other);
  mount_char(&f.actor, &other);
  RIDDEN_BY(&f.victim) = &f.actor;
  mount_cleanup(&f.victim);
  stale_mount =
      RIDDEN_BY(&f.victim) == NULL && RIDING(&f.actor) == &other && RIDDEN_BY(&other) == &f.actor;
  dismount_char(&f.actor);
  dismount_char(NULL);
  mount_cleanup(NULL);
  end_gameplay_fixture(&f);
  CuAssertTrue(tc, valid);
  CuAssertTrue(tc, separated);
  CuAssertTrue(tc, stale_rider);
  CuAssertTrue(tc, stale_mount);
}

void Test_gameplay_mount_restrictions_and_riding_do_not_grant_ownership(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data specials = {0};
  struct char_data owner;
  bool denied = true, mounted, dismounted;
  int mode;

  begin_gameplay_fixture(&f);
  event_free_all();
  event_init();
  initialize_test_npc(&owner, "horse owner", 0);
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  f.actor.points.size = GET_REAL_SIZE(&f.actor) = SIZE_MEDIUM;
  SET_ABILITY(&f.actor, ABILITY_RIDE, 100);
  f.victim.points.size = GET_REAL_SIZE(&f.victim) = SIZE_LARGE;
  GET_LEVEL(&f.victim) = 1;
  f.victim.player.name = CuMutableString("horse");
  SET_BIT_AR(MOB_FLAGS(&f.victim), MOB_MOUNTABLE);
  SET_BIT_AR(AFF_FLAGS(&f.victim), AFF_TAMED);
  for (mode = 0; mode < 5; mode++)
  {
    if (mode == 0)
      SET_BIT_AR(AFF_FLAGS(&f.victim), AFF_IMMATERIAL);
    if (mode == 1)
    {
      f.victim.master = &owner;
      SET_BIT_AR(AFF_FLAGS(&f.victim), AFF_CHARM);
    }
    if (mode == 2)
      GET_POS(&f.victim) = POS_SLEEPING;
    if (mode == 3)
      SET_BIT_AR(MOB_FLAGS(&f.victim), MOB_NOTDEADYET);
    if (mode == 4)
      f.victim.points.size = GET_REAL_SIZE(&f.victim) = SIZE_MEDIUM;
    do_mount(&f.actor, "horse", 0, 0);
    denied = denied && RIDING(&f.actor) == NULL && RIDDEN_BY(&f.victim) == NULL &&
             is_action_available(&f.actor, atMOVE, false);
    REMOVE_BIT_AR(AFF_FLAGS(&f.victim), AFF_IMMATERIAL);
    REMOVE_BIT_AR(AFF_FLAGS(&f.victim), AFF_CHARM);
    REMOVE_BIT_AR(MOB_FLAGS(&f.victim), MOB_NOTDEADYET);
    f.victim.master = NULL;
    GET_POS(&f.victim) = POS_STANDING;
    f.victim.points.size = GET_REAL_SIZE(&f.victim) = SIZE_LARGE;
  }
  do_mount(&f.actor, "horse", 0, 0);
  mounted = RIDING(&f.actor) == &f.victim && RIDDEN_BY(&f.victim) == &f.actor &&
            f.victim.master == NULL && !pet_order_check(&f.actor, &f.victim);
  do_dismount(&f.actor, "", 0, 0);
  dismounted = RIDING(&f.actor) == NULL && RIDDEN_BY(&f.victim) == NULL;
  clear_char_event_list(&f.actor);
  event_free_all();
  end_gameplay_fixture(&f);
  CuAssertTrue(tc, denied);
  CuAssertTrue(tc, mounted);
  CuAssertTrue(tc, dismounted);
}

static void verify_corpse_animation_eligibility(CuTest *tc, int mode, bool charged, int *stats)
{
  struct gameplay_fixture fixture;
  struct player_special_data player_specials;
  struct char_data *owner;
  struct char_data prototype, *pet;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  struct obj_data *corpse, *loot;
  struct domain_entity_handle corpse_handle;
  unsigned long seed;
  bool created, retained, loot_retained, charge_retained, immaterial = FALSE;
  int spellnum = mode >= 5 ? SPELL_GREATER_ANIMATION : SPELL_ANIMATE_DEAD;
  int level = mode >= 5 ? 15 + (mode - 5) * 5 : 1;

  begin_gameplay_fixture(&fixture);
  memset(&player_specials, 0, sizeof(player_specials));
  owner = &fixture.actor;
  REMOVE_BIT_AR(MOB_FLAGS(owner), MOB_ISNPC);
  owner->player_specials = &player_specials;
  GET_PFILEPOS(owner) = -1;
  owner->pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  owner->char_specials.deathless_touch = charged;
  event_free_all();
  event_init();
  initialize_test_npc(&prototype, "animated zombie", NOWHERE);
  prototype.player.name = CuMutableString("zombie");
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = GET_REAL_MAX_HIT(&prototype) = GET_REAL_MAX_MOVE(&prototype) = 100;
  fixture.mobile_index[0].vnum = animated_dead_summon_mob(spellnum, level);
  mob_proto = &prototype;
  corpse = create_obj();
  corpse->name = strdup(mode == 2 ? "pcorpse victim" : "corpse");
  corpse->short_description = strdup("a corpse");
  GET_OBJ_TYPE(corpse) = ITEM_CONTAINER;
  GET_OBJ_VAL(corpse, 3) = 1;
  GET_OBJ_VAL(corpse, 4) = mode == 1 ? 123 : 0;
  CORPSE_ANIMATION_BLOCKED(corpse) = mode == 3;
  if (mode == 4)
    GET_OBJ_TYPE(corpse) = ITEM_TRASH;
  obj_to_room(corpse, 0);
  loot = create_obj();
  obj_to_obj(loot, corpse);
  corpse_handle = domain_event_object_handle(corpse);
  for (seed = 1; seed < 1000; seed++)
  {
    circle_srandom(seed);
    (void)rand_number(2, 6);
    if (mode >= 5)
      (void)summon_spell_mob_level(spellnum, level);
    if (rand_number(0, 101) >= 10)
      break;
  }
  circle_srandom(seed);
  mag_summons(level, &fixture.actor, corpse, spellnum, 0, CAST_SPELL);
  pet = fixture.actor.followers != NULL ? fixture.actor.followers->follower : NULL;
  created = pet != NULL && IS_PET(pet) && MOB_FLAGGED(pet, MOB_ANIMATED_DEAD);
  charge_retained = owner->char_specials.deathless_touch;
  if (pet != NULL && stats != NULL)
  {
    affect_total(pet);
    affect_total(pet);
    stats[0] = GET_STR(pet);
    stats[1] = GET_DEX(pet);
    stats[2] = GET_CON(pet);
    stats[3] = GET_REAL_AC(pet);
    stats[4] = GET_MAX_HIT(pet);
    stats[5] = GET_LEVEL(pet);
  }
  corpse = domain_event_world_resolve_object(corpse_handle);
  retained = corpse != NULL;
  if (pet != NULL)
    immaterial = IS_INCORPOREAL(pet);
  if (mode >= 5 && mode <= 7)
    loot_retained = loot->in_room == 0 && loot->carried_by == NULL;
  else
    loot_retained = mode == 0 || mode == 8 ? loot->carried_by == pet : loot->in_obj == corpse;
  if (corpse != NULL)
    extract_obj(corpse);
  if (pet != NULL)
    extract_char(pet);
  extract_pending_chars();
  if (mode == 0 || mode >= 5)
    extract_obj(loot);
  domain_event_world_forget_character(&fixture.actor);
  event_free_all();
  mob_proto = saved_proto;
  character_list = saved_characters;
  end_gameplay_fixture(&fixture);
  CuAssertIntEquals(tc, mode == 0 || mode >= 5, created);
  CuAssertIntEquals(tc, mode > 0 && mode < 5, retained);
  CuAssertIntEquals(tc, mode >= 5 && mode <= 7, immaterial);
  CuAssertTrue(tc, loot_retained);
  CuAssertIntEquals(tc, charged && mode > 0 && mode < 5, charge_retained);
}

void Test_gameplay_animation_rejects_player_and_blocked_corpses_without_taking_loot(CuTest *tc)
{
  int mode, i;
  int ordinary[6] = {0}, empowered[6] = {0};

  for (mode = 0; mode <= 8; mode++)
    verify_corpse_animation_eligibility(tc, mode, true, NULL);
  for (mode = 0; mode <= 5; mode += 5)
  {
    verify_corpse_animation_eligibility(tc, mode, false, ordinary);
    verify_corpse_animation_eligibility(tc, mode, true, empowered);
    for (i = 0; i < 3; i++)
      CuAssertIntEquals(tc, ordinary[i] + 2, empowered[i]);
    CuAssertIntEquals(tc, ordinary[3] + 20, empowered[3]);
    CuAssertIntEquals(tc, ordinary[4] + ordinary[5], empowered[4]);
    CuAssertIntEquals(tc, ordinary[5], empowered[5]);
  }
}

void Test_gameplay_pet_death_preserves_corpse_loot_but_blocks_reanimation(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct char_data prototype, *pet;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  struct obj_data *loot, *corpse;
  bool blocked, retained, dismounted;

  begin_gameplay_fixture(&fixture);
  event_free_all();
  event_init();
  initialize_test_npc(&prototype, "summoned beast", NOWHERE);
  prototype.player.name = CuMutableString("beast");
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = GET_REAL_MAX_HIT(&prototype) = GET_REAL_MAX_MOVE(&prototype) = 100;
  mob_proto = &prototype;
  pet = read_mobile(0, REAL);
  CuAssertTrue(tc, place_pet_follower(&fixture.actor, pet));
  loot = create_obj();
  obj_to_char(loot, pet);
  /* A control break must not make a summoned pet eligible for raising. */
  stop_follower(pet);
  mount_char(&fixture.actor, pet);
  raw_kill(pet, &fixture.victim);
  extract_pending_chars();
  dismounted = RIDING(&fixture.actor) == NULL;
  corpse = fixture.rooms[0].contents;
  blocked = corpse != NULL && IS_CORPSE(corpse) && !corpse_can_be_animated(corpse);
  retained = corpse != NULL && loot->in_obj == corpse;
  if (corpse != NULL)
    extract_obj(corpse);
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  event_free_all();
  mob_proto = saved_proto;
  character_list = saved_characters;
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, blocked);
  CuAssertTrue(tc, retained);
  CuAssertTrue(tc, dismounted);
}

static void verify_auto_raise_admission(CuTest *tc, int mode)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct char_data prototypes[2], *pet;
  struct index_data indexes[2] = {0};
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  struct spell_info_type saved_spell = spell_info[SPELL_ANIMATE_DEAD];
  struct follow_type full_roster[2] = {0};
  struct char_data existing[2];
  struct obj_data *corpse;
  struct domain_entity_handle corpse_handle;
  unsigned long seed;
  bool attempted, created, retained, charged;
  int i;

  begin_gameplay_fixture(&fixture);
  event_free_all();
  event_init();
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player.name = CuMutableString("autoraiseowner");
  fixture.actor.player_specials = &specials;
  fixture.actor.pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(&fixture.actor) = -1;
  CLASS_LEVEL((&fixture.actor), CLASS_NECROMANCER) = 2;
  SET_FEAT(&fixture.actor, FEAT_SUMMON_UNDEAD, mode == 2 ? 0 : 1);
  if (mode != 1)
    SET_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_AUTORAISE);
  GET_LEVEL(&fixture.actor) = 2;
  for (i = 0; i < 2; i++)
  {
    initialize_test_npc(&prototypes[i], "animated undead", NOWHERE);
    prototypes[i].player.name = CuMutableString("undead");
    SET_BIT_AR(MOB_FLAGS(&prototypes[i]), MOB_CUSTOM_MOB_STATS);
    GET_MOB_RNUM(&prototypes[i]) = i;
    GET_PSP(&prototypes[i]) = GET_REAL_MAX_HIT(&prototypes[i]) = GET_REAL_MAX_MOVE(&prototypes[i]) =
        100;
    indexes[i].vnum = i == 0 ? (mode == 8 ? 1 : MOB_ZOMBIE) : MOB_MUMMY;
  }
  mob_proto = prototypes;
  mob_index = indexes;
  top_of_mobt = 1;
  memset(&spell_info[SPELL_ANIMATE_DEAD], 0, sizeof(spell_info[SPELL_ANIMATE_DEAD]));
  spell_info[SPELL_ANIMATE_DEAD].name = "animate dead";
  spell_info[SPELL_ANIMATE_DEAD].routines = MAG_SUMMONS;
  spell_info[SPELL_ANIMATE_DEAD].schoolOfMagic = NECROMANCY;
  corpse = create_obj();
  corpse->name = strdup("corpse");
  corpse->short_description = strdup("a corpse");
  GET_OBJ_TYPE(corpse) = ITEM_CONTAINER;
  GET_OBJ_VAL(corpse, 3) = 1;
  GET_OBJ_VAL(corpse, 4) = mode == 3 ? 123 : 0;
  CORPSE_ANIMATION_BLOCKED(corpse) = mode == 4;
  obj_to_room(corpse, 0);
  corpse_handle = domain_event_object_handle(corpse);
  if (mode == 5)
  {
    /* Two elite undead use all four Necromancer control points. */
    for (i = 0; i < 2; i++)
    {
      initialize_test_npc(&existing[i], "mummy", 0);
      GET_MOB_RNUM(&existing[i]) = 1;
      SET_BIT_AR(MOB_FLAGS(&existing[i]), MOB_ANIMATED_DEAD);
      SET_BIT_AR(AFF_FLAGS(&existing[i]), AFF_CHARM);
      existing[i].master = &fixture.actor;
      full_roster[i].follower = &existing[i];
      full_roster[i].next = i == 0 ? &full_roster[1] : NULL;
    }
    fixture.actor.followers = &full_roster[0];
  }
  if (mode == 6)
    USE_SWIFT_ACTION(&fixture.actor);
  for (seed = 1; seed < 1000; seed++)
  {
    circle_srandom(seed);
    (void)rand_number(2, 6);
    if ((rand_number(0, 101) < 10) == (mode == 7))
      break;
  }
  circle_srandom(seed);
  attempted = try_auto_raise_corpse(&fixture.actor, corpse);
  charged = !is_action_available(&fixture.actor, atSWIFT, FALSE);
  pet = fixture.actor.followers != NULL && fixture.actor.followers != &full_roster[0]
            ? fixture.actor.followers->follower
            : NULL;
  created = pet != NULL && IS_PET(pet);
  corpse = domain_event_world_resolve_object(corpse_handle);
  retained = corpse != NULL;
  if (corpse != NULL)
    extract_obj(corpse);
  if (pet != NULL)
    extract_char(pet);
  extract_pending_chars();
  fixture.actor.followers = NULL;
  clear_char_event_list(&fixture.actor);
  if (fixture.actor.events != NULL)
    free_list(fixture.actor.events);
  fixture.actor.events = NULL;
  domain_event_world_forget_character(&fixture.actor);
  event_free_all();
  spell_info[SPELL_ANIMATE_DEAD] = saved_spell;
  mob_proto = saved_proto;
  character_list = saved_characters;
  end_gameplay_fixture(&fixture);
  CuAssertIntEquals(tc, mode == 0 || mode == 7, attempted);
  CuAssertIntEquals(tc, mode == 0, created);
  CuAssertIntEquals(tc, mode != 0, retained);
  CuAssertIntEquals(tc, mode == 0 || mode == 6 || mode == 7, charged);
}

void Test_gameplay_auto_raise_requires_opt_in_eligible_corpse_and_control_capacity(CuTest *tc)
{
  int mode;

  for (mode = 0; mode <= 8; mode++)
    verify_auto_raise_admission(tc, mode);
}

static void verify_auto_raise_direct_kill(CuTest *tc, int mode)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct char_data prototype, *victim, *pet;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  struct spell_info_type saved_spell = spell_info[SPELL_ANIMATE_DEAD];
  struct obj_data *older, *obj;
  struct domain_entity_handle older_handle;
  bool charged, older_retained, deathless_raised = true, illusion_credit = true;
  int saved_max_gain = CONFIG_MAX_EXP_GAIN;
  int saved_exp_multiplier = CONFIG_EXPERIENCE_MULTIPLIER;
  char credit_error[160];

  begin_gameplay_fixture(&fixture);
  snprintf(credit_error, sizeof(credit_error), "illusion credit mode %d", mode);
  event_free_all();
  event_init();
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player.name = CuMutableString("killraiser");
  fixture.actor.player_specials = &specials;
  fixture.actor.pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(&fixture.actor) = -1;
  GET_LEVEL(&fixture.actor) = 2;
  CLASS_LEVEL((&fixture.actor), CLASS_NECROMANCER) = 2;
  SET_FEAT(&fixture.actor, FEAT_SUMMON_UNDEAD, 1);
  SET_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_AUTORAISE);
  initialize_test_npc(&prototype, "a beast", NOWHERE);
  prototype.player.name = CuMutableString("beast");
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  GET_MOB_RNUM(&prototype) = 0;
  GET_LEVEL(&prototype) = 1;
  GET_EXP(&prototype) = 0;
  GET_PSP(&prototype) = GET_REAL_MAX_HIT(&prototype) = GET_REAL_MAX_MOVE(&prototype) = 100;
  fixture.mobile_index[0].vnum = MOB_ZOMBIE;
  mob_proto = &prototype;
  memset(&spell_info[SPELL_ANIMATE_DEAD], 0, sizeof(spell_info[SPELL_ANIMATE_DEAD]));
  spell_info[SPELL_ANIMATE_DEAD].name = "animate dead";
  spell_info[SPELL_ANIMATE_DEAD].routines = MAG_SUMMONS;
  spell_info[SPELL_ANIMATE_DEAD].schoolOfMagic = NECROMANCY;
  older = create_obj();
  older->name = strdup("corpse");
  older->short_description = strdup("an older corpse");
  GET_OBJ_TYPE(older) = ITEM_CONTAINER;
  GET_OBJ_VAL(older, 3) = 1;
  obj_to_room(older, 0);
  older_handle = domain_event_object_handle(older);
  victim = read_mobile(0, REAL);
  char_to_room(victim, 0);
  if (mode == 1)
    GET_REAL_RACE(victim) = RACE_TYPE_UNDEAD;
  if (mode == 2)
    victim->pet_source_spell = SPELL_SUMMON_CREATURE_1;
  if (mode == 3)
  {
    fixture.victim.master = &fixture.actor;
    SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
  }
  if (mode == 4)
    SET_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_AUTOSAC);
  if (mode >= 6)
  {
    CONFIG_MAX_EXP_GAIN = 1000;
    CONFIG_EXPERIENCE_MULTIPLIER = 100;
    GET_CLASS(&fixture.actor) = CLASS_NECROMANCER;
    GET_EXP(&fixture.actor) = 0;
    GET_EXP(victim) = 3000;
    fixture.victim.master = &fixture.actor;
    fixture.victim.pet_source_spell = SPELL_MISLEAD;
    SET_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
    if (mode == 7)
    {
      char_from_room(&fixture.actor);
      char_to_room(&fixture.actor, 1);
    }
    if (mode == 8)
      REMOVE_BIT_AR(AFF_FLAGS(&fixture.victim), AFF_CHARM);
    illusion_credit = !pet_order_check(&fixture.actor, &fixture.victim);
  }
  circle_srandom(1);
  if (mode == 5)
  {
    REMOVE_BIT_AR(PRF_FLAGS(&fixture.actor), PRF_AUTORAISE);
    damage(&fixture.actor, victim, 10000, ABILITY_DEATHLESS_TOUCH, DAM_FORCE, FALSE);
  }
  else if (mode >= 6)
  {
    damage(&fixture.victim, victim, 10000, TYPE_HIT, DAM_FORCE, FALSE);
    snprintf(credit_error, sizeof(credit_error),
             "illusion mode %d: owner xp %ld, target hp %d, dead %d", mode, GET_EXP(&fixture.actor),
             GET_HIT(victim), !!MOB_FLAGGED(victim, MOB_NOTDEADYET));
    illusion_credit = illusion_credit && ((GET_EXP(&fixture.actor) > 0) == (mode == 6)) &&
                      MOB_FLAGGED(victim, MOB_NOTDEADYET);
  }
  else
    dam_killed_vict(mode == 3 ? &fixture.victim : &fixture.actor, victim);
  extract_pending_chars();
  if (mode == 5)
  {
    deathless_raised = fixture.actor.char_specials.deathless_touch;
    for (obj = fixture.rooms[0].contents; obj != NULL; obj = obj->next_content)
      if (obj != older && corpse_can_be_animated(obj))
        break;
    if (obj == NULL)
      deathless_raised = false;
    else
    {
      circle_srandom(1);
      mag_summons(1, &fixture.actor, obj, SPELL_ANIMATE_DEAD, 0, CAST_SPELL);
      pet = fixture.actor.followers != NULL ? fixture.actor.followers->follower : NULL;
      deathless_raised = deathless_raised && pet != NULL && IS_PET(pet) &&
                         MOB_FLAGGED(pet, MOB_ANIMATED_DEAD) &&
                         !fixture.actor.char_specials.deathless_touch;
    }
  }
  charged = !is_action_available(&fixture.actor, atSWIFT, FALSE);
  older_retained = domain_event_world_resolve_object(older_handle) != NULL;
  while (fixture.actor.followers != NULL)
  {
    pet = fixture.actor.followers->follower;
    extract_char(pet);
    extract_pending_chars();
  }
  while ((obj = fixture.rooms[0].contents) != NULL)
    extract_obj(obj);
  clear_char_event_list(&fixture.actor);
  if (fixture.actor.events != NULL)
    free_list(fixture.actor.events);
  fixture.actor.events = NULL;
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  event_free_all();
  spell_info[SPELL_ANIMATE_DEAD] = saved_spell;
  mob_proto = saved_proto;
  character_list = saved_characters;
  CONFIG_MAX_EXP_GAIN = saved_max_gain;
  CONFIG_EXPERIENCE_MULTIPLIER = saved_exp_multiplier;
  end_gameplay_fixture(&fixture);
  CuAssertIntEquals(tc, mode == 0, charged);
  CuAssertTrue(tc, older_retained);
  CuAssertTrue(tc, deathless_raised);
  CuAssert(tc, credit_error, illusion_credit);
}

void Test_gameplay_auto_raise_uses_only_the_direct_kills_new_corpse(CuTest *tc)
{
  int mode;

  for (mode = 0; mode <= 8; mode++)
    verify_auto_raise_direct_kill(tc, mode);
}

void Test_gameplay_autoraise_toggle_requires_the_native_class_ability(CuTest *tc)
{
  struct char_data owner;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};

  clear_char(&owner);
  owner.player_specials = &specials;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &owner;
  descriptor.pProtocol = ProtocolCreate();
  owner.desc = &descriptor;
  do_gen_tog(&owner, "", 0, SCMD_AUTORAISE);
  CuAssertTrue(tc, !PRF_FLAGGED(&owner, PRF_AUTORAISE));
  CuAssertPtrNotNull(tc, strstr(descriptor.output, "Summon Undead ability"));
  SET_FEAT(&owner, FEAT_SUMMON_UNDEAD, 1);
  do_gen_tog(&owner, "", 0, SCMD_AUTORAISE);
  CuAssertTrue(tc, PRF_FLAGGED(&owner, PRF_AUTORAISE));
  descriptor.output[0] = '\0';
  descriptor.bufptr = 0;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  SET_FEAT(&owner, FEAT_SUMMON_UNDEAD, 0);
  do_gen_tog(&owner, "", 0, SCMD_AUTORAISE);
  CuAssertTrue(tc, !PRF_FLAGGED(&owner, PRF_AUTORAISE));
  CuAssertPtrNotNull(tc, strstr(descriptor.output, "Summon Undead ability"));
  ProtocolDestroy(descriptor.pProtocol);
}


/* Quest rewards report the amounts actually applied at a balance limit, happy hour boosts quest
 * experience once, inside award_experience(), and a quit penalty reports what was taken. */
void Test_gameplay_quest_rewards_report_applied_amounts_with_one_happy_hour_bonus(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct aq_data quest = {0}, *saved_quests = aquest_table;
  qst_rnum saved_count = total_quests;
  struct happyhour saved_happy = happy_data;
  int saved_max_exp_gain = CONFIG_MAX_EXP_GAIN;
  int saved_experience_multiplier = CONFIG_EXPERIENCE_MULTIPLIER;
  long experience_before, experience_gained;
  bool balances_capped, applied_reported, penalty_reported;
  char quit_argument[MAX_STRING_LENGTH] = "0";

  begin_gameplay_fixture(&fixture);
  CONFIG_MAX_EXP_GAIN = 100000;
  CONFIG_EXPERIENCE_MULTIPLIER = 100;
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player.name = CuMutableString("questrewardee");
  fixture.actor.player_specials = &specials;
  specials.saved.stage_info.current_stage = 1;
  GET_PFILEPOS(&fixture.actor) = -1;
  GET_LEVEL(&fixture.actor) = 20;
  GET_EXP(&fixture.actor) = level_exp(&fixture.actor, 20);
  GET_GOLD(&fixture.actor) = MAX_GOLD - 70;
  GET_QUESTPOINTS(&fixture.actor) = MAX_QUEST_POINTS - 3;
  descriptor.character = &fixture.actor;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  fixture.actor.desc = &descriptor;
  aquest_table = &quest;
  total_quests = 1;
  quest.vnum = 701;
  quest.done = CuMutableString("Your service is complete.");
  quest.follower_reward = NOBODY;
  quest.obj_reward = NOTHING;
  quest.race_reward = RACE_UNDEFINED;
  quest.next_quest = NOTHING;
  quest.gold_reward = 100;
  quest.exp_reward = 20;
  quest.value[0] = 10;
  quest.value[1] = 10;
  quest.prev_quest = NOTHING;
  GET_QUEST(&fixture.actor, 0) = quest.vnum;
  GET_QUEST_COUNTER(&fixture.actor, 0) = 0;
  memset(&happy_data, 0, sizeof(happy_data));
  HAPPY_EXP = 100;
  HAPPY_TIME = 5;

  experience_before = GET_EXP(&fixture.actor);
  complete_quest(&fixture.actor, 0);
  experience_gained = GET_EXP(&fixture.actor) - experience_before;
  balances_capped =
      GET_GOLD(&fixture.actor) == MAX_GOLD && GET_QUESTPOINTS(&fixture.actor) == MAX_QUEST_POINTS;
  applied_reported = strstr(descriptor.output, "awarded 3 ") != NULL &&
                     strstr(descriptor.output, "awarded 70 ") != NULL &&
                     strstr(descriptor.output, "awarded 40 ") != NULL;

  GET_QUEST(&fixture.actor, 0) = quest.vnum;
  GET_QUESTPOINTS(&fixture.actor) = 3;
  descriptor.small_outbuf[0] = '\0';
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufptr = 0;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  quest_quit(&fixture.actor, quit_argument);
  penalty_reported = GET_QUESTPOINTS(&fixture.actor) == 0 &&
                     GET_QUEST(&fixture.actor, 0) == (int)NOTHING &&
                     strstr(descriptor.output, "You have lost 3 quest points") != NULL;

  happy_data = saved_happy;
  CONFIG_MAX_EXP_GAIN = saved_max_exp_gain;
  CONFIG_EXPERIENCE_MULTIPLIER = saved_experience_multiplier;
  free(specials.saved.completed_quests);
  fixture.actor.desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  aquest_table = saved_quests;
  total_quests = saved_count;
  end_gameplay_fixture(&fixture);

  CuAssertIntEquals(tc, 40, (int)experience_gained);
  CuAssertTrue(tc, balances_capped);
  CuAssertTrue(tc, applied_reported);
  CuAssertTrue(tc, penalty_reported);
}

/* Drive the command parser as staff with a visible, separate player. */
void Test_gameplay_quest_assign_completes_the_active_slot_and_saves_the_next_step(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data staff_data = {0};
  struct char_data *staff = &f.actor, *player = new_char(), *loaded = new_char();
  struct char_data *saved_characters = character_list;
  struct aq_data quests[2] = {0}, *saved_quests = aquest_table;
  qst_rnum saved_count = total_quests;
  struct player_index_element entry = {0}, *saved_table = player_table;
  int saved_top = top_of_p_table;
  char temporary_directory[] = "/tmp/luminari-quest-assign-XXXXXX";
  char directory[PATH_MAX], filename[MAX_FILEPATH];
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  struct object_table_fixture objects;
  MYSQL *database = NULL, *saved_conn = conn;
  bool saved_available = mysql_available;
  bool refused, advanced, persisted, once, item_saved = true;

  begin_gameplay_fixture(&f);
  REMOVE_BIT_AR(MOB_FLAGS(staff), MOB_ISNPC);
  staff->player_specials = &staff_data;
  staff->player.name = CuMutableString("Queststaff");
  f.rooms[0].light = 1;
  character_list = player;
  player->player.name = strdup("Zquest");
  IN_ROOM(player) = 0;
  GET_LEVEL(player) = 10;
  GET_PFILEPOS(player) = 0;
  GET_IDNUM(player) = 4248;
  entry.name = player->player.name;
  entry.id = GET_IDNUM(player);
  entry.level = GET_LEVEL(player);
  player_table = &entry;
  top_of_p_table = 0;
  aquest_table = quests;
  total_quests = 2;
  quests[0].vnum = 701;
  quests[0].type = AQ_AUTOCRAFT;
  quests[0].done = CuMutableString("Delivered.");
  quests[0].follower_reward = NOBODY;
  quests[0].race_reward = RACE_UNDEFINED;
  quests[0].obj_reward = NOTHING;
  quests[0].next_quest = 702;
  QST_POINTS(0) = 17;
  QST_QUANTITY(0) = 3;
  quests[1].vnum = 702;
  quests[1].info = CuMutableString("Next step.");
  QST_QUANTITY(1) = 2;
  /* Older chains could insert a second copy of an already active stage. */
  clear_quest(player, 0);
  set_quest(player, 0, 1);
  set_quest(player, 0, 2);

  CuAssertPtrNotNull(tc, getcwd(directory, sizeof(directory)));
  enter_player_fixture(tc, temporary_directory);
  CuAssertTrue(tc, get_filename(filename, sizeof(filename), PLR_FILE, entry.name));
  do_quest(staff, "assign Zquest 701", 0, 0);
  GET_LEVEL(staff) = LVL_IMMORT;
  SET_BIT_AR(MOB_FLAGS(staff), MOB_ISNPC);
  do_quest(staff, "assign Zquest 701", 0, 0);
  REMOVE_BIT_AR(MOB_FLAGS(staff), MOB_ISNPC);
  do_quest(staff, "view Zquest 701", 0, 0);
  do_quest(staff, "assign Zquest 4294967997", 0, 0);
  do_quest(staff, "assign Zquest 701junk", 0, 0);
  do_quest(staff, "assign Zquest 701 702", 0, 0);
  refused = GET_QUEST_COUNTER(player, 1) == 3 && GET_QUEST_COUNTER(player, 2) == 3 &&
            GET_NUM_QUESTS(player) == 0;

  /* The quest history lives in the player file, but an item reward has its own save. */
  if (enabled != NULL && !strcmp(enabled, "1"))
  {
    database = open_keeper_test_database();
    CuAssertPtrNotNull(tc, database);
    CuAssertIntEquals(tc, 0,
                      mysql_query(database, "CREATE TEMPORARY TABLE player_data "
                                            "(name VARCHAR(30), obj_save_header TEXT)"));
    CuAssertIntEquals(tc, 0,
                      mysql_query(database, "INSERT INTO player_data VALUES ('Zquest', '')"));
    CuAssertIntEquals(tc, 0,
                      mysql_query(database, "CREATE TEMPORARY TABLE player_save_objs ("
                                            "idnum INT AUTO_INCREMENT PRIMARY KEY, "
                                            "name VARCHAR(30), serialized_obj TEXT, "
                                            "creation_date TIMESTAMP DEFAULT CURRENT_TIMESTAMP)"));
    CuAssertIntEquals(tc, 0, mkdir("plrobjs", 0700));
    CuAssertIntEquals(tc, 0, mkdir("plrobjs/U-Z", 0700));
    conn = database;
    mysql_available = true;
    begin_object_table(&objects, 1);
    obj_proto[0].name = strdup("token");
    obj_proto[0].short_description = strdup("a reward token");
    quests[0].obj_reward = obj_index[0].vnum;
  }

  do_quest(staff, "assign Zquest 701", 0, 0);
  advanced = GET_QUEST(player, 0) == (int)NOTHING && GET_QUEST(player, 1) == 702 &&
             GET_QUEST_COUNTER(player, 1) == 2 && GET_QUEST(player, 2) == (int)NOTHING;
  do_quest(staff, "assign Zquest 701", 0, 0);
  once = GET_QUESTPOINTS(player) == 17 && GET_NUM_QUESTS(player) == 1 && is_complete(player, 701);
  persisted = load_char(entry.name, loaded) == 0 && GET_QUESTPOINTS(loaded) == 17 &&
              is_complete(loaded, 701) && GET_QUEST(loaded, 1) == 702 &&
              GET_QUEST_COUNTER(loaded, 1) == 2 && GET_QUEST(loaded, 2) == (int)NOTHING;
  unlink(filename);
  if (database != NULL)
  {
    /* Reload from MariaDB alone, before any periodic inventory save. */
    CuAssertTrue(tc, get_filename(filename, sizeof(filename), CRASH_FILE, entry.name));
    unlink(filename);
    Crash_load(loaded);
    item_saved = loaded->carrying != NULL &&
                 GET_OBJ_VNUM(loaded->carrying) == quests[0].obj_reward &&
                 loaded->carrying->next_content == NULL;
    while (player->carrying != NULL)
      extract_obj(player->carrying);
    while (loaded->carrying != NULL)
      extract_obj(loaded->carrying);
    end_object_table(&objects);
    conn = saved_conn;
    mysql_available = saved_available;
    mysql_close(database);
    rmdir("plrobjs/U-Z");
    rmdir("plrobjs");
  }
  CuAssertIntEquals(tc, 0, leave_player_fixture(directory, temporary_directory));
  player_table = saved_table;
  top_of_p_table = saved_top;
  character_list = saved_characters;
  free_char(loaded);
  free_char(player);
  aquest_table = saved_quests;
  total_quests = saved_count;
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, advanced);
  CuAssertTrue(tc, once);
  CuAssertTrue(tc, persisted);
  CuAssertTrue(tc, item_saved);
}

void Test_gameplay_quest_assign_respects_reward_gates_and_full_logs(CuTest *tc)
{
  struct gameplay_fixture f;
  struct player_special_data staff_data = {0}, player_data = {0};
  struct descriptor_data descriptor = {0};
  struct char_data *staff = &f.actor, *player = &f.victim, *saved_characters = character_list;
  struct aq_data quests[3] = {0}, *saved_quests = aquest_table;
  qst_rnum saved_count = total_quests;
  bool refused, full, completed, granted, pending;
  int i;

  begin_gameplay_fixture(&f);
  REMOVE_BIT_AR(MOB_FLAGS(staff), MOB_ISNPC);
  REMOVE_BIT_AR(MOB_FLAGS(player), MOB_ISNPC);
  staff->player_specials = &staff_data;
  staff->player.name = CuMutableString("Queststaff");
  GET_LEVEL(staff) = LVL_IMMORT;
  descriptor.character = staff;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  staff->desc = &descriptor;
  player->player_specials = &player_data;
  player->player.name = CuMutableString("Crafter");
  GET_PFILEPOS(player) = -1;
  character_list = player;
  f.rooms[0].light = 1;
  aquest_table = quests;
  total_quests = 3;
  quests[0].vnum = 701;
  quests[0].done = CuMutableString("Delivered.");
  quests[0].follower_reward = NOBODY;
  quests[0].obj_reward = quests[0].next_quest = NOTHING;
  quests[0].race_reward = RACE_LICH;
  QST_QUANTITY(0) = 3;
  QST_TIME(0) = 7;
  QST_POINTS(0) = 17;
  quests[1] = quests[0];
  quests[1].vnum = 702;
  quests[1].race_reward = RACE_UNDEFINED;
  quests[1].next_quest = 703;
  quests[2] = quests[1];
  quests[2].vnum = 703;
  quests[2].next_quest = NOTHING;
  quests[2].info = CuMutableString("Already active.");
  QST_QUANTITY(2) = 4;
  for (i = 0; i < MAX_CURRENT_QUESTS; i++)
    clear_quest(player, i);

  /* A level ten player cannot take this transformation, with or without an active slot. */
  do_quest(staff, "assign Crafter 701", 0, 0);
  refused = GET_QUEST(player, 0) == (int)NOTHING;
  set_quest(player, 0, 0);
  do_quest(staff, "assign Crafter 701", 0, 0);
  refused = refused && GET_QUEST_COUNTER(player, 0) == 3 && GET_QUEST_TIME(player, 0) == 7 &&
            GET_NUM_QUESTS(player) == 0 && GET_QUESTPOINTS(player) == 0 &&
            strstr(descriptor.output, "could not be completed") != NULL;

  set_quest(player, 2, 1);
  GET_QUEST_COUNTER(player, 1) = 2;
  GET_QUEST(player, 2) = 704;
  do_quest(staff, "assign Crafter 702", 0, 0);
  full = GET_NUM_QUESTS(player) == 0 && GET_QUEST(player, 0) == 701 &&
         GET_QUEST(player, 1) == 703 && GET_QUEST(player, 2) == 704;
  quests[0].race_reward = RACE_UNDEFINED;
  do_quest(staff, "assign Crafter 701", 0, 0);
  completed = GET_QUEST(player, 0) == (int)NOTHING && is_complete(player, 701);
  /* Completing an unaccepted quest must not duplicate or reset an active next step. */
  do_quest(staff, "assign Crafter 702", 0, 0);
  granted = GET_QUEST(player, 0) == (int)NOTHING && GET_QUEST(player, 1) == 703 &&
            GET_QUEST_COUNTER(player, 1) == 2 && GET_QUEST(player, 2) == 704 &&
            is_complete(player, 702) && GET_QUESTPOINTS(player) == 34 &&
            strstr(descriptor.output, "save failed") != NULL;

  /* Let an earned completion already in the event queue finish on its own. */
  event_free_all();
  event_init();
  GET_QUEST_COUNTER(player, 1) = 1;
  generic_complete_quest(player, 1);
  do_quest(staff, "assign Crafter 703", 0, 0);
  pending = char_has_mud_event(player, eQUEST_COMPLETE) != NULL && !is_complete(player, 703) &&
            strstr(descriptor.output, "already being completed") != NULL;
  clear_char_event_list(player);
  event_free_all();

  free(player_data.saved.completed_quests);
  staff->desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  character_list = saved_characters;
  aquest_table = saved_quests;
  total_quests = saved_count;
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, full);
  CuAssertTrue(tc, completed);
  CuAssertTrue(tc, granted);
  CuAssertTrue(tc, pending);
}

/* A retainer sells nothing until the whole bank note fits in the purse, so the items are
 * never given away for less than they fetch. */
void Test_gameplay_retainer_sale_waits_for_room_in_the_purse(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct char_data prototype, *pet, *ch = &fixture.actor;
  struct char_data *saved_proto = mob_proto, *saved_characters = character_list;
  struct obj_data *item;
  bool refused = false, sold = false;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(ch), MOB_ISNPC);
  ch->player_specials = &specials;
  ch->player.name = CuMutableString("squire");
  ch->pet_roster_load_state = PET_ROSTER_LOAD_FAILED;
  GET_PFILEPOS(ch) = -1;
  GET_CHA(ch) = 18;
  SET_FEAT(ch, FEAT_BG_SQUIRE, 1);
  fixture.mobile_index[0].vnum = RETAINER_MOB_VNUM;
  initialize_test_npc(&prototype, "retainer", NOWHERE);
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_CUSTOM_MOB_STATS);
  SET_BIT_AR(MOB_FLAGS(&prototype), MOB_RETAINER);
  prototype.player.name = CuMutableString("retainer");
  GET_MOB_RNUM(&prototype) = 0;
  GET_PSP(&prototype) = GET_REAL_MAX_HIT(&prototype) = 100;
  GET_REAL_MAX_MOVE(&prototype) = 100;
  mob_proto = &prototype;
  do_retainer(ch, "call", 0, 0);
  pet = ch->followers != NULL ? ch->followers->follower : NULL;
  if (pet != NULL && get_retainer_from_room(ch) == pet)
  {
    item = create_obj();
    item->name = strdup("trinket");
    item->short_description = strdup("a trinket");
    GET_OBJ_TYPE(item) = ITEM_TREASURE;
    GET_OBJ_COST(item) = 1000;
    obj_to_char(item, pet);
    GET_GOLD(ch) = MAX_GOLD - 100;
    do_retainer(ch, "sell", 0, 0);
    refused = GET_GOLD(ch) == MAX_GOLD - 100 && pet->carrying == item && ch->followers != NULL &&
              ch->followers->follower == pet;
    GET_GOLD(ch) = 0;
    do_retainer(ch, "sell", 0, 0);
    extract_pending_chars();
    sold = GET_GOLD(ch) == 150 && ch->followers == NULL;
  }
  mob_proto = saved_proto;
  character_list = saved_characters;
  domain_event_world_forget_character(ch);
  domain_event_world_forget_character(&fixture.victim);
  end_gameplay_fixture(&fixture);
  CuAssertTrue(tc, pet != NULL);
  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, sold);
}

/* A shopkeeper with an empty purse pays a seller from the shop bank without creating gold,
 * and a seller whose purse cannot hold the price keeps the item. */
void Test_gameplay_shop_sales_conserve_gold_within_the_purse_limit(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct shop_data shop = {0}, *saved_shops = shop_index;
  int saved_top_shop = top_shop;
  obj_vnum products[] = {NOTHING};
  room_vnum shop_rooms[] = {100, NOWHERE};
  struct shop_buy_data buy_types[] = {{ITEM_TREASURE, NULL}, {(int)NOTHING, NULL}};
  struct obj_data *item;
  char sell_argument[] = "trinket";
  bool created_command_list = false;
  bool sold, conserved, refused;
  int sell_command, index, seller_gain;
  long funds_before, funds_after;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  fixture.actor.player.name = CuMutableString("seller");
  GET_PFILEPOS(&fixture.actor) = -1;
  GET_CLAN(&fixture.actor) = NO_CLAN;
  for (index = 0; index < 2; index++)
  {
    item = create_obj();
    item->name = strdup("trinket");
    item->short_description = strdup("a trinket");
    GET_OBJ_TYPE(item) = ITEM_TREASURE;
    GET_OBJ_COST(item) = 1000;
    SET_BIT_AR(GET_OBJ_WEAR(item), ITEM_WEAR_TAKE);
    obj_to_char(item, &fixture.actor);
  }
  GET_MOB_RNUM(&fixture.victim) = 0;
  GET_GOLD(&fixture.victim) = 0;
  shop.keeper = 0;
  shop.in_room = shop_rooms;
  shop.producing = products;
  shop.type = buy_types;
  shop.profit_buy = 1.0;
  shop.profit_sell = 1.0;
  shop.close1 = 24;
  shop.bankAccount = 100000;
  shop_index = &shop;
  top_shop = 0;
  if (complete_cmd_info == NULL)
  {
    create_command_list();
    created_command_list = true;
  }
  sell_command = find_command("sell");

  funds_before = GET_GOLD(&fixture.victim) + SHOP_BANK(0);
  shop_keeper(&fixture.actor, &fixture.victim, sell_command, sell_argument);
  seller_gain = GET_GOLD(&fixture.actor);
  funds_after = GET_GOLD(&fixture.victim) + SHOP_BANK(0);
  sold = seller_gain > 1 && fixture.victim.carrying != NULL && fixture.actor.carrying != NULL &&
         fixture.actor.carrying->next_content == NULL;
  conserved = funds_before - funds_after == seller_gain;

  GET_GOLD(&fixture.actor) = MAX_GOLD - 1;
  shop_keeper(&fixture.actor, &fixture.victim, sell_command, sell_argument);
  refused = GET_GOLD(&fixture.actor) == MAX_GOLD - 1 && fixture.actor.carrying != NULL &&
            GET_GOLD(&fixture.victim) + SHOP_BANK(0) == funds_after;

  while (fixture.actor.carrying != NULL)
    extract_obj(fixture.actor.carrying);
  while (fixture.victim.carrying != NULL)
    extract_obj(fixture.victim.carrying);
  if (created_command_list)
    free_command_list();
  shop_index = saved_shops;
  top_shop = saved_top_shop;
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  end_gameplay_fixture(&fixture);

  CuAssertTrue(tc, sold);
  CuAssertTrue(tc, conserved);
  CuAssertTrue(tc, refused);
}

void Test_gameplay_producing_shop_sells_back_the_imbued_copy(CuTest *tc)
{
  struct gameplay_fixture f;
  struct object_table_fixture table;
  struct player_special_data specials = {0};
  struct shop_data shop = {0}, *saved_shops = shop_index;
  room_vnum rooms[] = {100, NOWHERE};
  obj_vnum products[] = {0, NOTHING};
  struct shop_buy_data types[] = {{ITEM_WEAPON, NULL}, {(int)NOTHING, NULL}};
  struct obj_data *item, *prototype;
  int saved_top = top_shop;
  bool created_commands = complete_cmd_info == NULL;
  bool retained, bought;

  begin_gameplay_fixture(&f);
  begin_object_table(&table, 1);
  prototype = &obj_proto[0];
  prototype->name = strdup("imbued-sword");
  prototype->short_description = strdup("a sword");
  GET_OBJ_TYPE(prototype) = ITEM_WEAPON;
  GET_OBJ_COST(prototype) = 100;
  REMOVE_BIT_AR(MOB_FLAGS(&f.actor), MOB_ISNPC);
  f.actor.player_specials = &specials;
  GET_PFILEPOS(&f.actor) = -1;
  GET_CLAN(&f.actor) = NO_CLAN;
  GET_GOLD(&f.actor) = 10000;
  GET_GOLD(&f.victim) = 10000;
  GET_MOB_RNUM(&f.victim) = 0;

  item = read_object(0, REAL);
  item->gear_spell_source = GEAR_SPELL_CRAFTED;
  item->wpn_spells[0] = (struct weapon_spells){SPELL_TRUE_STRIKE, 5, 1, 1, 0};
  obj_to_char(item, &f.actor);
  shop.keeper = 0;
  shop.in_room = rooms;
  shop.producing = products;
  shop.type = types;
  shop.profit_buy = shop.profit_sell = 1.0;
  shop.close1 = 24;
  shop_index = &shop;
  top_shop = 0;
  if (created_commands)
    create_command_list();

  shop_keeper(&f.actor, &f.victim, find_command("sell"), CuMutableString("imbued-sword"));
  retained = f.victim.carrying == item && f.actor.carrying == NULL;
  shop_keeper(&f.actor, &f.victim, find_command("buy"), CuMutableString("imbued-sword"));
  bought = retained && f.actor.carrying == item &&
           item->wpn_spells[0].spellnum == SPELL_TRUE_STRIKE && !obj_has_gear_spells(prototype);

  while (f.actor.carrying != NULL)
    extract_obj(f.actor.carrying);
  while (f.victim.carrying != NULL)
    extract_obj(f.victim.carrying);
  if (created_commands)
    free_command_list();
  shop_index = saved_shops;
  top_shop = saved_top;
  domain_event_world_forget_character(&f.actor);
  domain_event_world_forget_character(&f.victim);
  end_object_table(&table);
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, retained);
  CuAssertTrue(tc, bought);
}

extern struct greyhawk_ship_data greyhawk_ships[GREYHAWK_MAXSHIPS];

static bool run_vessel_test_queries(MYSQL *connection, const char *const *queries)
{
  int index;

  for (index = 0; queries[index] != NULL; index++)
    if (mysql_query(connection, queries[index]))
      return false;
  return true;
}

/* Settled vessel insurance credits nothing and stays pending while the purse cannot hold the
 * whole settlement, then pays every claim once it fits. */
void Test_gameplay_vessel_insurance_waits_until_the_settlement_fits(CuTest *tc)
{
  const char *const schema[] = {
      "CREATE TEMPORARY TABLE vessel_insurance_claims ("
      "claim_id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY, ship_id INT NOT NULL, "
      "owner VARCHAR(64) NOT NULL, ship_name VARCHAR(128) NOT NULL, amount INT NOT NULL, "
      "status VARCHAR(16) NOT NULL DEFAULT 'pending', "
      "created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP, paid_at TIMESTAMP NULL DEFAULT NULL"
      ") ENGINE=InnoDB",
      NULL};
  char temporary_directory[] = "/tmp/luminari-player-fixture-XXXXXX";
  struct player_index_element index[1] = {0};
  struct player_index_element *saved_table = player_table;
  int saved_top = top_of_p_table;
  MYSQL *saved_conn = conn;
  bool saved_available = mysql_available;
  unsigned long saved_pulse = pulse;
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  char directory[PATH_MAX], filename[MAX_FILEPATH], name[32], query[MAX_STRING_LENGTH];
  struct char_data *ch;
  MYSQL *connection;
  int refused_credits, refused_gold, refused_pending;
  int paid_credits, paid_gold, paid_rows;
  unsigned long long refused_claim, paid_claim;

  if (enabled == NULL || strcmp(enabled, "1") != 0)
    return;
  connection = open_keeper_test_database();
  CuAssertPtrNotNull(tc, connection);
  CuAssertTrue(tc, run_vessel_test_queries(connection, schema));
  snprintf(name, sizeof(name), "Zzins%ld", (long)getpid());
  snprintf(query, sizeof(query),
           "INSERT INTO vessel_insurance_claims (ship_id, owner, ship_name, amount) "
           "VALUES (1, '%s', 'lost hull', 300), (2, '%s', 'lost hull', 200)",
           name, name);
  CuAssertIntEquals(tc, 0, mysql_query(connection, query));
  conn = connection;
  mysql_available = true;
  index[0].name = name;
  index[0].id = 4248;
  index[0].level = 7;
  player_table = index;
  top_of_p_table = 0;
  ch = new_char();
  ch->player.name = strdup(name);
  GET_PFILEPOS(ch) = 0;
  GET_IDNUM(ch) = 4248;
  GET_LEVEL(ch) = 7;
  event_free_all();
  CuAssertIntEquals(tc, 1, event_test_select_backend(EVENT_BACKEND_GAME_SCHEDULER));
  event_init();
  CuAssertPtrNotNull(tc, getcwd(directory, sizeof(directory)));
  enter_player_fixture(tc, temporary_directory);
  CuAssertTrue(tc, get_filename(filename, sizeof(filename), PLR_FILE, name));

  GET_GOLD(ch) = MAX_GOLD - 100;
  refused_credits = vessel_deliver_pending_insurance(ch);
  refused_gold = GET_GOLD(ch);
  refused_claim = GET_VESSEL_INSURANCE_CLAIM(ch);
  snprintf(query, sizeof(query),
           "SELECT COUNT(*) FROM vessel_insurance_claims WHERE owner = '%s' AND status = 'pending'",
           name);
  refused_pending = keeper_query_int(connection, query);

  GET_GOLD(ch) = 0;
  paid_credits = vessel_deliver_pending_insurance(ch);
  paid_gold = GET_GOLD(ch);
  paid_claim = GET_VESSEL_INSURANCE_CLAIM(ch);
  snprintf(query, sizeof(query),
           "SELECT COUNT(*) FROM vessel_insurance_claims WHERE owner = '%s' AND status = 'paid'",
           name);
  paid_rows = keeper_query_int(connection, query);

  unlink(filename);
  CuAssertIntEquals(tc, 0, leave_player_fixture(directory, temporary_directory));
  free_char(ch);
  event_free_all();
  pulse = saved_pulse;
  player_table = saved_table;
  top_of_p_table = saved_top;
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertIntEquals(tc, 0, refused_credits);
  CuAssertIntEquals(tc, MAX_GOLD - 100, refused_gold);
  CuAssertTrue(tc, refused_claim == 0);
  CuAssertIntEquals(tc, 2, refused_pending);
  CuAssertIntEquals(tc, 2, paid_credits);
  CuAssertIntEquals(tc, 500, paid_gold);
  CuAssertTrue(tc, paid_claim > 0);
  CuAssertIntEquals(tc, 2, paid_rows);
}

/* Freight delivery refuses, before unloading cargo or closing the contract, a payment the
 * purse cannot hold, then completes once it fits. */
void Test_gameplay_freight_delivery_waits_until_the_payment_fits(CuTest *tc)
{
  const char *const schema[] = {
      "CREATE TEMPORARY TABLE freight_contracts ("
      "contract_id INT AUTO_INCREMENT PRIMARY KEY, origin_vnum INT NOT NULL, "
      "destination_vnum INT NOT NULL, commodity_id INT NOT NULL, quantity INT NOT NULL, "
      "payout INT NOT NULL, status INT NOT NULL DEFAULT 0, "
      "taken_by VARCHAR(64) NOT NULL DEFAULT '') ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE ship_cargo_manifest ("
      "ship_id INT NOT NULL, cargo_room INT NOT NULL, item_vnum INT NOT NULL, "
      "item_name VARCHAR(128) NOT NULL, item_count INT NOT NULL, item_weight INT NOT NULL"
      ") ENGINE=InnoDB",
      NULL};
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct greyhawk_ship_data saved_ship;
  struct greyhawk_ship_data *ship = &greyhawk_ships[GREYHAWK_MAXSHIPS - 1];
  struct vessel_test_stores stores = {0};
  struct obj_data *hull;
  MYSQL *saved_conn = conn;
  bool saved_available = mysql_available;
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  char command[16], query[MAX_STRING_LENGTH];
  MYSQL *connection;
  int contract_id;
  bool refused, refusal_reported, delivered;

  if (enabled == NULL || strcmp(enabled, "1") != 0)
    return;
  connection = open_keeper_test_database();
  CuAssertPtrNotNull(tc, connection);
  CuAssertTrue(tc, run_vessel_test_queries(connection, schema));
  snprintf(query, sizeof(query),
           "INSERT INTO freight_contracts (origin_vnum, destination_vnum, commodity_id, quantity, "
           "payout, status, taken_by) VALUES (100, 101, 7, 5, 900, %d, 'freighter')",
           CONTRACT_STATUS_TAKEN);
  CuAssertIntEquals(tc, 0, mysql_query(connection, query));
  contract_id = (int)mysql_insert_id(connection);
  conn = connection;
  mysql_available = true;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player.name = CuMutableString("freighter");
  fixture.actor.player_specials = &specials;
  GET_LEVEL(&fixture.actor) = 10;
  descriptor.character = &fixture.actor;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  fixture.actor.desc = &descriptor;
  memcpy(&saved_ship, ship, sizeof(saved_ship));
  memset(ship, 0, sizeof(*ship));
  ship->shipnum = GREYHAWK_MAXSHIPS - 1;
  ship->active = TRUE;
  ship->cargo[0].commodity_id = 7;
  ship->cargo[0].quantity = 5;
  fixture.rooms[0].ship = ship;
  fixture.rooms[1].sector_type = SECT_SEAPORT;
  hull = create_obj();
  obj_to_room(hull, 1);
  ship->shipobj = hull;
  snprintf(command, sizeof(command), "%d", contract_id);
  snprintf(query, sizeof(query), "SELECT status FROM freight_contracts WHERE contract_id = %d",
           contract_id);

  /* The payout is saved with the captain. */
  vessel_test_pfile_begin(tc, &stores, &fixture.actor);
  GET_GOLD(&fixture.actor) = MAX_GOLD - 899;
  do_contractdeliver(&fixture.actor, command, 0, 0);
  refused = GET_GOLD(&fixture.actor) == MAX_GOLD - 899 && ship->cargo[0].quantity == 5 &&
            keeper_query_int(connection, query) == CONTRACT_STATUS_TAKEN;
  refusal_reported = strstr(descriptor.output, "carrying limit") != NULL;

  GET_GOLD(&fixture.actor) = 0;
  do_contractdeliver(&fixture.actor, command, 0, 0);
  delivered = GET_GOLD(&fixture.actor) == 900 && ship->cargo[0].quantity == 0 &&
              keeper_query_int(connection, query) == CONTRACT_STATUS_DONE;
  vessel_test_pfile_end(tc, &stores);

  fixture.rooms[0].ship = NULL;
  extract_obj(hull);
  memcpy(ship, &saved_ship, sizeof(*ship));
  fixture.actor.desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  end_gameplay_fixture(&fixture);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, refusal_reported);
  CuAssertTrue(tc, delivered);
}

/* Issue #145: exercise the production command, activity, and payout paths. */
static void reset_harvest_fixture_output(struct descriptor_data *descriptor, MYSQL *database)
{
  if (database)
  {
    mysql_query(database, "DELETE FROM resource_depletion");
    mysql_query(database, "DELETE FROM player_conservation");
  }
  descriptor->output[0] = '\0';
  descriptor->bufptr = 0;
  descriptor->bufspace = descriptor->large_outbuf ? LARGE_BUFSIZE - 1 : SMALL_BUFSIZE - 1;
}

void Test_wilderness_cache_refreshes_an_expired_tile_in_place(CuTest *tc)
{
  struct gameplay_fixture f;
  struct resource_cache_node *entry;
  double levels[NUM_RESOURCE_TYPES] = {0};
  bool missed, refreshed = true;
  int i, total, expired;

  begin_gameplay_fixture(&f);
  cache_clear_all();
  cache_store_resource_values(0, 0, levels);
  entry = resource_cache_tree;
  entry->cache_time -= RESOURCE_CACHE_LIFETIME + 1;
  missed = cache_find_resource_values(0, 0) == NULL;
  for (i = 0; i < 5; i++)
  {
    double value = calculate_current_resource_level(RESOURCE_CRYSTAL, 0, 0);

    refreshed = refreshed && value > 0.0 && cache_find_resource_values(0, 0) == entry;
  }
  cache_get_stats(&total, &expired);
  cache_clear_all();
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, missed);
  CuAssertTrue(tc, refreshed);
  CuAssertIntEquals(tc, 1, total);
  CuAssertIntEquals(tc, 0, expired);
}

void Test_wilderness_cache_cleanup_keeps_live_descendants_searchable(CuTest *tc)
{
  static const int tiles[][2] = {{-20, 10}, {20, 10}, {-10, -10}, {-30, 20}, {10, 30}};
  double levels[NUM_RESOURCE_TYPES] = {0};
  int total, expired;
  size_t i;

  cache_clear_all();
  cache_store_resource_values(0, 0, levels);
  for (i = 0; i < sizeof(tiles) / sizeof(tiles[0]); i++)
  {
    levels[RESOURCE_WOOD] = (double)(i + 1) / 10.0;
    cache_store_resource_values(tiles[i][0], tiles[i][1], levels);
  }
  resource_cache_tree->cache_time -= RESOURCE_CACHE_LIFETIME + 1;
  cache_cleanup_expired();

  cache_get_stats(&total, &expired);
  CuAssertIntEquals(tc, 5, total);
  CuAssertIntEquals(tc, total, resource_cache_count);
  CuAssertIntEquals(tc, 0, expired);
  CuAssertPtrEquals(tc, NULL, cache_find_resource_values(0, 0));
  for (i = 0; i < sizeof(tiles) / sizeof(tiles[0]); i++)
  {
    struct resource_cache_node *entry = cache_find_resource_values(tiles[i][0], tiles[i][1]);

    CuAssertPtrNotNull(tc, entry);
    CuAssertDblEquals(tc, (double)(i + 1) / 10.0, entry->cached_values[RESOURCE_WOOD], 0.0);
  }
  cache_clear_all();
}

void Test_wilderness_cache_makes_room_at_capacity(CuTest *tc)
{
  double levels[NUM_RESOURCE_TYPES] = {0};
  int i, total, expired;

  cache_clear_all();
  for (i = 0; i < RESOURCE_CACHE_MAX_NODES; i++)
    cache_store_resource_values(i % 32, i / 32, levels);
  CuAssertIntEquals(tc, RESOURCE_CACHE_MAX_NODES, resource_cache_count);

  resource_cache_tree->cache_time -= RESOURCE_CACHE_LIFETIME + 1;
  cache_store_resource_values(-1, 0, levels);
  CuAssertIntEquals(tc, RESOURCE_CACHE_MAX_NODES, resource_cache_count);
  CuAssertPtrEquals(tc, NULL, cache_find_resource_values(0, 0));
  CuAssertPtrNotNull(tc, cache_find_resource_values(-1, 0));

  cache_store_resource_values(0, 0, levels);
  cache_get_stats(&total, &expired);
  CuAssertTrue(tc, total <= RESOURCE_CACHE_MAX_NODES);
  CuAssertIntEquals(tc, total, resource_cache_count);
  CuAssertPtrNotNull(tc, cache_find_resource_values(0, 0));
  cache_clear_all();
}

void Test_wilderness_cache_preserves_crystal_availability_in_either_query_order(CuTest *tc)
{
  struct gameplay_fixture f;
  double low_first, high_second, high_first, low_second;

  begin_gameplay_fixture(&f);
  f.zones[0].number = WILD_ZONE_VNUM;
  SET_BIT_AR(f.zones[0].zone_flags, ZONE_WILDERNESS);
  init_perlin(NOISE_MATERIAL_PLANE_ELEV, NOISE_MATERIAL_PLANE_ELEV_SEED);
  init_perlin(NOISE_MATERIAL_PLANE_ELEV_DIST, NOISE_MATERIAL_PLANE_ELEV_DIST_SEED);
  init_perlin(NOISE_MATERIAL_PLANE_MOISTURE, NOISE_MATERIAL_PLANE_MOISTURE_SEED);
  init_perlin(NOISE_CRYSTAL, NOISE_CRYSTAL_SEED);

  /* Two mineable terrains in the same former cache cell straddle the harvest floor. */
  cache_clear_all();
  low_first = calculate_current_resource_level(RESOURCE_CRYSTAL, -189, -589);
  high_second = calculate_current_resource_level(RESOURCE_CRYSTAL, -181, -584);
  cache_clear_all();
  high_first = calculate_current_resource_level(RESOURCE_CRYSTAL, -181, -584);
  low_second = calculate_current_resource_level(RESOURCE_CRYSTAL, -189, -589);
  cache_clear_all();
  end_gameplay_fixture(&f);

  CuAssertTrue(tc, low_first < 0.1 && high_first >= 0.1);
  CuAssertDblEquals(tc, low_first, low_second, 0.0);
  CuAssertDblEquals(tc, high_first, high_second, 0.0);
}

/* Use production noise and the real command path. A synthetic abundant cache entry would
 * hide both an unreachable harvest floor and a subtype locked behind a higher level. */
void Test_wilderness_crystal_deposits_yield_every_advertised_mote(CuTest *tc)
{
  static const int motes[NUM_CRYSTAL_SUBTYPES] = {
      CRAFTING_MOTE_AIR,   CRAFTING_MOTE_DARK, CRAFTING_MOTE_FIRE, CRAFTING_MOTE_DARK,
      CRAFTING_MOTE_LIGHT, CRAFTING_MOTE_FIRE, CRAFTING_MOTE_ICE,  CRAFTING_MOTE_LIGHTNING};
  struct restoration_command_fixture f;
  struct char_data *ch;
  struct primary_activity_snapshot snapshot;
  bool saved_mysql = mysql_available, seen[NUM_CRYSTAL_SUBTYPES] = {false};
  bool listed = true, delivered = true;
  int x, y, subtype, before, found = 0;
  double level;

  begin_restoration_command_fixture(tc, &f, LUMINARI_IO_DRIVER_SELECT);
  ch = &f.game.actor;
  mysql_available = false;
  SET_BIT_AR(f.game.zones[0].zone_flags, ZONE_WILDERNESS);
  init_perlin(NOISE_MATERIAL_PLANE_ELEV, NOISE_MATERIAL_PLANE_ELEV_SEED);
  init_perlin(NOISE_MATERIAL_PLANE_ELEV_DIST, NOISE_MATERIAL_PLANE_ELEV_DIST_SEED);
  init_perlin(NOISE_MATERIAL_PLANE_MOISTURE, NOISE_MATERIAL_PLANE_MOISTURE_SEED);
  init_perlin(NOISE_CRYSTAL, NOISE_CRYSTAL_SEED);
  cache_clear_all();

  for (x = -800; x <= 800 && found < NUM_CRYSTAL_SUBTYPES; x += 31)
  {
    for (y = -800; y <= 800 && found < NUM_CRYSTAL_SUBTYPES; y += 31)
    {
      char survey[] = "survey resources", mine[] = "mine crystal";

      f.game.rooms[0].coords[0] = x;
      f.game.rooms[0].coords[1] = y;
      if (!wilderness_harvest_available(ch, RESOURCE_CRYSTAL, false))
        continue;
      level = calculate_current_resource_level(RESOURCE_CRYSTAL, x, y);
      subtype = determine_harvested_material_subtype(RESOURCE_CRYSTAL, x, y, level);
      if (subtype < 0 || subtype >= NUM_CRYSTAL_SUBTYPES || seen[subtype])
        continue;
      seen[subtype] = true;
      found++;
      reset_harvest_fixture_output(&f.descriptor, NULL);
      command_interpreter(ch, survey);
      listed = listed && strstr(f.descriptor.output, "crystal") != NULL;
      reset_harvest_fixture_output(&f.descriptor, NULL);
      do_harvest(ch, "", 0, 0);
      listed = listed && strstr(f.descriptor.output, "harvest crystal") != NULL;
      reset_harvest_fixture_output(&f.descriptor, NULL);
      before = GET_CRAFT_MOTES(ch, motes[subtype]);
      command_interpreter(ch, mine);
      delivered = delivered && primary_activity_snapshot(ch, &snapshot) &&
                  GET_CRAFT_MOTES(ch, motes[subtype]) == before;
      circle_srandom(14); /* First d100 is 99, enough to pass even on a very scarce spot. */
      pulse += (unsigned long)PULSE_VIOLENCE;
      event_test_advance();
      delivered =
          delivered && !primary_activity_snapshot(ch, &snapshot) &&
          GET_CRAFT_MOTES(ch, motes[subtype]) > before &&
          strstr(f.descriptor.output, get_material_subtype_name(RESOURCE_CRYSTAL, subtype)) != NULL;
    }
  }

  cache_clear_all();
  mysql_available = saved_mysql;
  end_restoration_command_fixture(&f);
  CuAssertIntEquals(tc, NUM_CRYSTAL_SUBTYPES, found);
  CuAssert(tc, "survey and harvest must both list crystal", listed);
  CuAssert(tc, "mine crystal must pay the matching mote after one round", delivered);
}

void Test_wilderness_crystal_survey_respects_terrain_and_harvest_floor(CuTest *tc)
{
  static const struct
  {
    bool suitable;
    double level;
    bool expected;
  } cases[] = {{true, 0.099, false}, {true, 0.1, true}, {false, 0.45, false}};
  struct restoration_command_fixture f;
  struct char_data *ch;
  double levels[NUM_RESOURCE_TYPES] = {0};
  bool saved_mysql = mysql_available, matches = true, blank_map;
  int x, y;
  size_t i;

  begin_restoration_command_fixture(tc, &f, LUMINARI_IO_DRIVER_SELECT);
  ch = &f.game.actor;
  mysql_available = false;
  SET_BIT_AR(f.game.zones[0].zone_flags, ZONE_WILDERNESS);
  init_perlin(NOISE_MATERIAL_PLANE_ELEV, NOISE_MATERIAL_PLANE_ELEV_SEED);
  init_perlin(NOISE_MATERIAL_PLANE_ELEV_DIST, NOISE_MATERIAL_PLANE_ELEV_DIST_SEED);
  init_perlin(NOISE_MATERIAL_PLANE_MOISTURE, NOISE_MATERIAL_PLANE_MOISTURE_SEED);
  cache_clear_all();

  /* Seed every tile in the survey. Only the player marker should remain. */
  levels[RESOURCE_CRYSTAL] = 0.099;
  for (x = -3; x <= 3; x++)
    for (y = -3; y <= 3; y++)
      cache_store_resource_values(x, y, levels);
  do_survey(ch, "map crystal 3", 0, 0);
  blank_map = strstr(f.descriptor.output, "        \r\n") != NULL &&
              strstr(f.descriptor.output, "You cannot harvest crystal here.") != NULL;

  for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
  {
    bool expected = cases[i].expected;

    for (x = -800; x <= 800; x += 10)
    {
      int sector = get_modified_sector_type(0, x, 0);
      if ((can_harvest_resource_in_terrain(RESOURCE_CRYSTAL, sector) != 0) == cases[i].suitable)
        break;
    }
    f.game.rooms[0].coords[0] = x;
    levels[RESOURCE_CRYSTAL] = cases[i].level;
    cache_store_resource_values(x, 0, levels);
    matches = matches && x <= 800 &&
              wilderness_harvest_available(ch, RESOURCE_CRYSTAL, false) == expected;
    reset_harvest_fixture_output(&f.descriptor, NULL);
    do_survey(ch, "resources", 0, 0);
    matches = matches && (strstr(f.descriptor.output, "crystal") != NULL) == expected;
    reset_harvest_fixture_output(&f.descriptor, NULL);
    do_harvest(ch, "", 0, 0);
    matches = matches && (strstr(f.descriptor.output, "harvest crystal") != NULL) == expected;
    reset_harvest_fixture_output(&f.descriptor, NULL);
    do_survey(ch, "detail crystal", 0, 0);
    matches = matches && strstr(f.descriptor.output,
                                expected ? "Harvestable: yes" : "Harvestable: no") != NULL;
  }
  cache_clear_all();
  mysql_available = saved_mysql;
  end_restoration_command_fixture(&f);
  CuAssert(tc, "the map must hide sub-threshold traces", blank_map);
  CuAssert(tc, "survey must match harvest on unsuitable terrain and either side of 10%", matches);
  CuAssertStrEquals(tc, "traces", get_abundance_description(0.099));
  CuAssertStrEquals(tc, "depleted", get_abundance_description(0.0));
}

/* Players choose a spot by the terrain its room shows, so harvesting must classify it alike. */
void Test_wilderness_crystal_harvest_uses_the_terrain_the_room_shows(CuTest *tc)
{
  struct restoration_command_fixture f;
  struct char_data *ch;
  char *saved_name, *saved_description;
  bool saved_mysql = mysql_available, shown, surveyed, available;
  int x, y, mismatches = 0;

  begin_restoration_command_fixture(tc, &f, LUMINARI_IO_DRIVER_SELECT);
  ch = &f.game.actor;
  mysql_available = false;
  SET_BIT_AR(f.game.zones[0].zone_flags, ZONE_WILDERNESS);
  init_perlin(NOISE_MATERIAL_PLANE_ELEV, NOISE_MATERIAL_PLANE_ELEV_SEED);
  init_perlin(NOISE_MATERIAL_PLANE_ELEV_DIST, NOISE_MATERIAL_PLANE_ELEV_DIST_SEED);
  init_perlin(NOISE_MATERIAL_PLANE_MOISTURE, NOISE_MATERIAL_PLANE_MOISTURE_SEED);
  init_perlin(NOISE_CRYSTAL, NOISE_CRYSTAL_SEED);
  cache_clear_all();
  /* Room assignment frees the previous strings, which the fixture does not own. */
  saved_name = f.game.rooms[0].name;
  saved_description = f.game.rooms[0].description;
  f.game.rooms[0].name = f.game.rooms[0].description = NULL;

  for (x = -1000; x <= 1000; x += 20)
  {
    for (y = -1000; y <= 1000; y += 20)
    {
      assign_wilderness_room(0, x, y);
      if (f.game.rooms[0].sector_type != get_modified_sector_type(0, x, y))
        mismatches++;
    }
  }

  /* A dry lowland desert with a natural crystal deposit. */
  assign_wilderness_room(0, -80, -60);
  reset_harvest_fixture_output(&f.descriptor, NULL);
  do_survey(ch, "", 0, 0);
  shown = strstr(f.descriptor.output, "Terrain Type: Desert") != NULL;
  reset_harvest_fixture_output(&f.descriptor, NULL);
  do_survey(ch, "resources", 0, 0);
  surveyed = strstr(f.descriptor.output, "Terrain: Desert") != NULL &&
             strstr(f.descriptor.output, "crystal") != NULL;
  available = wilderness_harvest_available(ch, RESOURCE_CRYSTAL, false);

  f.game.rooms[0].name = saved_name;
  f.game.rooms[0].description = saved_description;
  cache_clear_all();
  mysql_available = saved_mysql;
  end_restoration_command_fixture(&f);
  CuAssertIntEquals(tc, 0, mismatches);
  CuAssert(tc, "the room must show desert", shown);
  CuAssert(tc, "the resource survey must agree and list the deposit", surveyed);
  CuAssert(tc, "crystal must be harvestable in the desert the room shows", available);
}

void Test_wilderness_harvest_quality_maps_to_usable_rewards_without_duplicate_storage(CuTest *tc)
{
  struct char_data actor = {0};
  struct player_special_data specials = {0};
  int category, subtype, quality, material, mote, before;
  bool valid = true, overflow = true;

  actor.player_specials = &specials;
  for (category = 0; category < NUM_RESOURCE_TYPES; category++)
    for (subtype = 0; subtype < get_max_subtypes_for_category(category); subtype++)
      for (quality = MATERIAL_QUALITY_POOR; quality <= MATERIAL_QUALITY_LEGENDARY; quality++)
      {
        material = wilderness_harvest_material(category, subtype, quality);
        mote = wilderness_harvest_mote(category, subtype);
        if (material)
        {
          valid = valid && material_grade(material) >= quality && !mote;
          before = GET_CRAFT_MAT((&actor), material);
          valid = valid && award_wilderness_harvest(&actor, category, subtype, quality, 3) == 3;
          valid = valid && GET_CRAFT_MAT((&actor), material) == before + 3;
          GET_CRAFT_MAT((&actor), material) = INT_MAX - 1;
          overflow =
              overflow && award_wilderness_harvest(&actor, category, subtype, quality, 3) == 0;
          overflow = overflow && GET_CRAFT_MAT((&actor), material) == INT_MAX - 1;
          GET_CRAFT_MAT((&actor), material) = 0;
        }
        else
        {
          valid = valid && mote > 0 && mote < NUM_CRAFT_MOTES;
          if (mote <= 0 || mote >= NUM_CRAFT_MOTES)
            continue;
          before = GET_CRAFT_MOTES((&actor), mote);
          valid = valid && award_wilderness_harvest(&actor, category, subtype, quality, 3) == 3;
          valid = valid && GET_CRAFT_MOTES((&actor), mote) == before + 3 * quality;
          GET_CRAFT_MOTES((&actor), mote) = INT_MAX - 1;
          overflow =
              overflow && award_wilderness_harvest(&actor, category, subtype, quality, 3) == 0;
          overflow = overflow && GET_CRAFT_MOTES((&actor), mote) == INT_MAX - 1;
          GET_CRAFT_MOTES((&actor), mote) = 0;
        }
      }
  CuAssertTrue(tc, valid);
  CuAssertTrue(tc, overflow);
  CuAssertIntEquals(tc, 0, specials.saved.stored_material_count);
  CuAssertIntEquals(tc, 0, award_wilderness_harvest(&actor, -1, 0, 1, 1));
  CuAssertIntEquals(tc, 0, award_wilderness_harvest(&actor, RESOURCE_WOOD, -1, 1, 1));
  CuAssertIntEquals(tc, 0, award_wilderness_harvest(&actor, RESOURCE_WOOD, 0, 6, 1));
  CuAssertIntEquals(tc, 0, award_wilderness_harvest(&actor, RESOURCE_WOOD, 0, 1, -1));
}

void Test_wilderness_harvest_tools_use_vnum_and_best_inventory_or_equipment_tier(CuTest *tc)
{
  struct char_data actor = {0};
  struct obj_data tools[6] = {{0}};
  struct index_data indexes[6] = {{0}};
  struct index_data *saved_index = obj_index;
  obj_rnum saved_top = top_of_objt;
  int tier;
  bool inventory = true, equipment = true, highest;

  obj_index = indexes;
  top_of_objt = 5;
  for (tier = 1; tier <= 5; tier++)
  {
    tools[tier].item_number = tier;
    indexes[tier].vnum = HARVEST_TOOL_FIRST + tier - 1;
    actor.carrying = &tools[tier];
    inventory = inventory && wilderness_harvest_tool_quality(&actor) == tier;
    actor.carrying = NULL;
    GET_EQ(&actor, WEAR_HOLD_1) = &tools[tier];
    equipment = equipment && wilderness_harvest_tool_quality(&actor) == tier;
    GET_EQ(&actor, WEAR_HOLD_1) = NULL;
  }
  tools[0].name = CuMutableString("legendary harvest tool");
  indexes[0].vnum = HARVEST_TOOL_LAST + 1;
  actor.carrying = &tools[0];
  highest = wilderness_harvest_tool_quality(&actor) == 0;
  tools[0].next_content = &tools[2];
  tools[2].next_content = &tools[5];
  GET_EQ(&actor, WEAR_HOLD_1) = &tools[3];
  highest = highest && wilderness_harvest_tool_quality(&actor) == 5;
  obj_index = saved_index;
  top_of_objt = saved_top;
  CuAssertTrue(tc, inventory);
  CuAssertTrue(tc, equipment);
  CuAssertTrue(tc, highest);
}

/** @brief The configuration cache probe the retired harvest toggle used to be. */
static bool env_probe_enabled(void)
{
  return get_env_bool("WILDERNESS_HARVEST_CRAFTING", TRUE);
}

/** @brief Write a synthetic environment file without touching development configuration. */
static bool write_env_fixture(const char *path, const char *contents)
{
  FILE *fp = fopen(path, "w");
  bool written;

  if (!fp)
    return false;
  written = fputs(contents, fp) != EOF;
  return fclose(fp) == 0 && written;
}

/** @brief Cached configuration must preserve parsing, live edits, and environment precedence. */
void Test_environment_cache_observes_edits_replacements_and_path_changes(CuTest *tc)
{
  const char *enabled = "WILDERNESS_HARVEST_CRAFTING=TRUE \nNUMBER=24\n";
  const char *disabled = "WILDERNESS_HARVEST_CRAFTING=FALSE\nNUMBER=42\n";
  char directory[PATH_MAX], temporary[] = "/tmp/luminari-env-XXXXXX", message[80];
  struct stat status = {0};
  struct timespec times[2];
  bool result[9] = {false};
  int i;

  CuAssertPtrNotNull(tc, getcwd(directory, sizeof(directory)));
  CuAssertPtrNotNull(tc, mkdtemp(temporary));
  CuAssertIntEquals(tc, 0, chdir(temporary));
  result[0] =
      env_probe_enabled() && get_env_int("NUMBER", 17) == 17 && !get_env_bool("ABSENT", false);

  result[1] =
      mkdir("lib", 0700) == 0 &&
      write_env_fixture("lib/.env", " # comment\nWILDERNESS_HARVEST_CRAFTING = \"yes\" \n"
                                    "NUMBER = 13\nNUMBER=99\nTEXT=\"two words\"\nEMPTY=\n") &&
      env_probe_enabled() && get_env_int("NUMBER", 0) == 13 &&
      strcmp(get_env_value("TEXT"), "two words") == 0 && get_env_bool("EMPTY", true) &&
      !get_env_bool("EMPTY", false);
  result[2] =
      write_env_fixture(".env", disabled) && !env_probe_enabled() && get_env_int("NUMBER", 0) == 42;
  for (i = 0; i < 20; i++)
    result[2] = result[2] && !env_probe_enabled() && get_env_int("NUMBER", 0) == 42;

  /* A same-size edit with restored mtime still changes ctime and must refresh. */
  result[3] = stat(".env", &status) == 0;
  times[0] = status.st_atim;
  times[1] = status.st_mtim;
  result[3] = write_env_fixture(".env", enabled) && utimensat(AT_FDCWD, ".env", times, 0) == 0 &&
              result[3] && env_probe_enabled() && get_env_int("NUMBER", 0) == 24;

  /* Editors may replace the inode while retaining the old size and mtime. */
  result[4] = write_env_fixture(".env.next", disabled) &&
              utimensat(AT_FDCWD, ".env.next", times, 0) == 0 && rename(".env.next", ".env") == 0 &&
              !env_probe_enabled() && get_env_int("NUMBER", 0) == 42;
  result[5] = true;
  if (geteuid() != 0)
  {
    result[5] = chmod(".env", 0000) == 0 && env_probe_enabled() && get_env_int("NUMBER", 0) == 13;
    result[5] = chmod(".env", 0600) == 0 && result[5] && !env_probe_enabled();
  }
  result[6] = unlink(".env") == 0 && env_probe_enabled() && get_env_int("NUMBER", 0) == 13 &&
              write_env_fixture("lib/.env", disabled) && !env_probe_enabled() &&
              get_env_int("NUMBER", 0) == 42 && strcmp(get_env_value("TEXT"), "") == 0;

  result[7] = mkdir("other", 0700) == 0 && write_env_fixture("other/.env", enabled);
  if (chdir("other") == 0)
  {
    result[7] = result[7] && env_probe_enabled() && get_env_int("NUMBER", 0) == 24;
    result[7] = chdir(temporary) == 0 && result[7] && !env_probe_enabled() &&
                get_env_int("NUMBER", 0) == 42;
  }
  else
    result[7] = false;
  result[8] = chdir(temporary) == 0;
  unlink(".env");
  unlink(".env.next");
  unlink("lib/.env");
  unlink("other/.env");
  result[8] = result[8] && env_probe_enabled() && get_env_int("NUMBER", 17) == 17;
  rmdir("lib");
  rmdir("other");
  result[8] = chdir(directory) == 0 && result[8];
  rmdir(temporary);
  for (i = 0; i < 9; i++)
  {
    snprintf(message, sizeof(message), "Environment cache scenario %d failed", i);
    CuAssert(tc, message, result[i]);
  }
}

/** @brief Each file identity field alone must mark a cached environment file as changed.
 * Which field first differs after an edit depends on file clock ticks, so the scenarios above
 * cannot choose it; checking each field here keeps coverage the same on every run. */
void Test_environment_cache_detects_a_change_in_each_identity_field(CuTest *tc)
{
  struct stat cached = {0};
  struct stat current;

  cached.st_dev = 1;
  cached.st_ino = 2;
  cached.st_size = 44;
  cached.st_mtim.tv_sec = 100;
  cached.st_mtim.tv_nsec = 3;
  cached.st_ctim.tv_sec = 100;
  cached.st_ctim.tv_nsec = 5;

  current = cached;
  CuAssertTrue(tc, dotenv_same_file_for_test(&current, &cached));
  current = cached;
  current.st_dev = 9;
  CuAssertTrue(tc, !dotenv_same_file_for_test(&current, &cached));
  current = cached;
  current.st_ino = 9;
  CuAssertTrue(tc, !dotenv_same_file_for_test(&current, &cached));
  current = cached;
  current.st_size = 45;
  CuAssertTrue(tc, !dotenv_same_file_for_test(&current, &cached));
  current = cached;
  current.st_mtim.tv_sec = 101;
  CuAssertTrue(tc, !dotenv_same_file_for_test(&current, &cached));
  current = cached;
  current.st_mtim.tv_nsec = 4;
  CuAssertTrue(tc, !dotenv_same_file_for_test(&current, &cached));
  current = cached;
  current.st_ctim.tv_sec = 101;
  CuAssertTrue(tc, !dotenv_same_file_for_test(&current, &cached));
  current = cached;
  current.st_ctim.tv_nsec = 6;
  CuAssertTrue(tc, !dotenv_same_file_for_test(&current, &cached));
}

void Test_wilderness_harvest_command_delays_rewards_rechecks_tools_and_preserves_rollback(
    CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct primary_activity_snapshot snapshot;
  struct obj_data tool = {0}, node = {0};
  struct index_data index = {0};
  struct index_data *saved_index = obj_index;
  obj_rnum saved_top = top_of_objt;
  struct char_data *saved_characters = character_list;
  unsigned long saved_pulse = pulse, seed, poor_seed = 0, legendary_seed = 0, failure_seed = 0;
  unsigned long strong_poor_seed = 0;
  bool saved_mysql = mysql_available;
  MYSQL *saved_connection = conn, *database = NULL;
  MYSQL_RES *sql_result;
  MYSQL_ROW row;
  char query[512];
  char directory[PATH_MAX], temporary[] = "/tmp/luminari-harvest-XXXXXX";
  double levels[NUM_RESOURCE_TYPES];
  int i, x, y, mining_x, mining_y, roll, quality, before, result[20] = {0};
  char command[] = "harvest satin";
  static const int cloth_by_grade[] = {
      0, CRAFT_MAT_HEMP, CRAFT_MAT_FLAX, CRAFT_MAT_WOOL, CRAFT_MAT_COTTON, CRAFT_MAT_SATIN};
  char gather_command[64];

  CuAssertPtrNotNull(tc, getcwd(directory, sizeof(directory)));
  CuAssertPtrNotNull(tc, mkdtemp(temporary));
  CuAssertIntEquals(tc, 0, chdir(temporary));
  result[0] = true;
  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  fixture.actor.player.name = CuMutableString("harvest fixture");
  fixture.actor.desc = &descriptor;
  GET_LEVEL(&fixture.actor) = 10;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &fixture.actor;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  character_list = &fixture.actor;
  mysql_available = false;
  result[10] = result[11] = result[12] = result[13] = true;
  if (getenv("LUMINARI_TEST_MYSQL_ENABLE") && !strcmp(getenv("LUMINARI_TEST_MYSQL_ENABLE"), "1"))
  {
    database = open_keeper_test_database();
    result[10] = database != NULL;
    if (database)
    {
      result[10] =
          mysql_query(database,
                      "CREATE TEMPORARY TABLE resource_depletion ("
                      "zone_vnum INT, x_coord INT, y_coord INT, resource_type INT, "
                      "depletion_level FLOAT DEFAULT 1.0, total_harvested INT DEFAULT 0, "
                      "last_harvest TIMESTAMP DEFAULT CURRENT_TIMESTAMP, cascade_effects TEXT, "
                      "UNIQUE KEY location (zone_vnum,x_coord,y_coord,resource_type))") == 0;
      result[10] =
          result[10] &&
          mysql_query(database,
                      "CREATE TEMPORARY TABLE player_conservation ("
                      "player_id BIGINT PRIMARY KEY, conservation_score FLOAT DEFAULT 0.5, "
                      "total_harvests INT DEFAULT 0, sustainable_harvests INT DEFAULT 0, "
                      "unsustainable_harvests INT DEFAULT 0, last_updated TIMESTAMP DEFAULT "
                      "CURRENT_TIMESTAMP)") == 0;
      conn = database;
      mysql_available = true;
    }
  }
  SET_BIT_AR(fixture.zones[0].zone_flags, ZONE_WILDERNESS);
  fixture.rooms[0].light = fixture.rooms[1].light = 1;
  fixture.rooms[0].harvest_material = CRAFT_MAT_MITHRIL;
  fixture.rooms[0].harvest_material_amount = 17;
  init_perlin(NOISE_MATERIAL_PLANE_ELEV, NOISE_MATERIAL_PLANE_ELEV_SEED);
  init_perlin(NOISE_MATERIAL_PLANE_MOISTURE, NOISE_MATERIAL_PLANE_MOISTURE_SEED);
  init_perlin(NOISE_MATERIAL_PLANE_ELEV_DIST, NOISE_MATERIAL_PLANE_ELEV_DIST_SEED);
  /* A moderate spot: richness tier 2, so tools and skill decide the higher grades. */
  for (i = 0; i < NUM_RESOURCE_TYPES; i++)
    levels[i] = 0.45;
  for (x = -100; x <= 100; x += 10)
  {
    y = x / 2;
    if (can_harvest_resource_in_terrain(RESOURCE_VEGETATION, get_modified_sector_type(0, x, y)))
      break;
  }
  fixture.rooms[0].coords[0] = x;
  fixture.rooms[0].coords[1] = y;
  cache_clear_all();
  cache_store_resource_values(x, y, levels);
  obj_index = &index;
  top_of_objt = 0;
  index.vnum = HARVEST_TOOL_LAST;
  tool.item_number = 0;
  fixture.actor.carrying = &tool;
  /* Seed selection uses real quality rolls, independent of the payout implementation. */
  for (seed = 1;
       seed < 100000 && (!poor_seed || !legendary_seed || !failure_seed || !strong_poor_seed);
       seed++)
  {
    circle_srandom(seed);
    roll = dice(1, 100);
    quality = calculate_harvest_quality(&fixture.actor, RESOURCE_VEGETATION, roll, 0);
    /* A roll of 61 or more passes the hardest difficulty below (satin or copper, 60); 90 or
     * more passes mithril on a scarce spot with only the tool supplying the tier. */
    if (roll >= 61 && quality == MATERIAL_QUALITY_POOR)
      poor_seed = seed;
    if (roll >= 90 && quality == MATERIAL_QUALITY_POOR)
      strong_poor_seed = seed;
    if (roll >= 61 && quality == MATERIAL_QUALITY_LEGENDARY)
      legendary_seed = seed;
    if (roll <= 5)
      failure_seed = seed;
  }
  event_free_all();
  active_world_reset_for_test();
  active_world_select_for_test(false);
  character_periodic_reset_for_test();
  character_periodic_select_for_test(false);
  point_update_periodic_reset_for_test();
  point_update_periodic_select_for_test(false);
  event_test_select_backend(EVENT_BACKEND_GAME_SCHEDULER);
  pulse = 200U;
  event_init();
  domain_event_runtime_init();
  if (!complete_cmd_info)
    create_command_list();

  /* A visible legacy node still reaches its original inventory-capacity rule.
   * The category route succeeds with the same full physical inventory. */
  node.item_number = 0;
  node.name = CuMutableString("vein");
  fixture.rooms[0].contents = &node;
  index.vnum = HARVESTING_NODE;
  IS_CARRYING_N(&fixture.actor) = CAN_CARRY_N(&fixture.actor);
  do_harvest(&fixture.actor, "vein", 0, 0);
  result[15] = strstr(descriptor.output, "must drop something") != NULL &&
               !primary_activity_snapshot(&fixture.actor, &snapshot);
  fixture.rooms[0].contents = NULL;
  index.vnum = HARVEST_TOOL_LAST;
  reset_harvest_fixture_output(&descriptor, database);

  command_interpreter(&fixture.actor, command);
  result[1] = primary_activity_snapshot(&fixture.actor, &snapshot) &&
              snapshot.type == PRIMARY_ACTIVITY_HARVEST &&
              GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN) == 0;
  command_interpreter(&fixture.actor, command);
  circle_srandom(poor_seed);
  pulse += PULSE_VIOLENCE - 1;
  event_test_advance();
  result[1] = result[1] && GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN) == 0;
  pulse++;
  event_test_advance();
  result[2] = !primary_activity_snapshot(&fixture.actor, &snapshot) &&
              GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN) >= 2 &&
              GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_HEMP) == 0 &&
              GET_CRAFT_SKILL_EXP((&fixture.actor), ABILITY_HARVEST_GATHERING) > 0;
  if (database)
  {
    snprintf(query, sizeof(query),
             "SELECT total_harvested FROM resource_depletion WHERE resource_type=%d",
             RESOURCE_VEGETATION);
    result[10] = result[10] && mysql_query(database, query) == 0;
    sql_result = mysql_store_result(database);
    row = sql_result ? mysql_fetch_row(sql_result) : NULL;
    result[10] =
        result[10] && row && parse_int(row[0]) == GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN);
    if (sql_result)
      mysql_free_result(sql_result);
    result[10] = result[10] && get_resource_depletion_level(0, RESOURCE_HERBS) < 1.0;
  }
  reset_harvest_fixture_output(&descriptor, database);

  IS_CARRYING_N(&fixture.actor) = 0;

  /* Removing the tool during the round removes its guarantee: satin (grade 5) is beyond a
   * poor roll on a moderate spot, and nothing is credited or depleted. */
  before = GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN);
  do_harvest(&fixture.actor, "satin", 0, 0);
  fixture.actor.carrying = NULL;
  circle_srandom(poor_seed);
  pulse += (unsigned long)PULSE_VIOLENCE;
  event_test_advance();
  result[3] = GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN) == before &&
              strstr(descriptor.output, "beyond your reach") != NULL;
  reset_harvest_fixture_output(&descriptor, database);

  /* All five floors apply at completion: each tool tier pulls the cloth of its grade on a
   * poor roll; a lower tool never caps a natural legendary roll. */
  result[4] = true;
  for (i = 1; i <= 5; i++)
  {
    index.vnum = HARVEST_TOOL_FIRST + i - 1;
    GET_EQ(&fixture.actor, WEAR_HOLD_1) = &tool;
    before = GET_CRAFT_MAT((&fixture.actor), cloth_by_grade[i]);
    snprintf(gather_command, sizeof(gather_command), "%s", crafting_materials[cloth_by_grade[i]]);
    do_wilderness_gather(&fixture.actor, gather_command, 0, 0);
    circle_srandom(poor_seed);
    pulse += (unsigned long)PULSE_VIOLENCE;
    event_test_advance();
    result[4] = result[4] && GET_CRAFT_MAT((&fixture.actor), cloth_by_grade[i]) > before;
    GET_CRAFT_SKILL_EXP((&fixture.actor), ABILITY_HARVEST_GATHERING) = 0;
    reset_harvest_fixture_output(&descriptor, database);
  }
  index.vnum = HARVEST_TOOL_FIRST;
  before = GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN);
  do_harvest(&fixture.actor, "satin", 0, 0);
  circle_srandom(legendary_seed);
  pulse += (unsigned long)PULSE_VIOLENCE;
  event_test_advance();
  result[4] = result[4] && GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN) > before;
  reset_harvest_fixture_output(&descriptor, database);

  /* A category name lists its pool and starts nothing; a material outside the pool and an
   * empty argument start nothing either. */
  do_harvest(&fixture.actor, "vegetation", 0, 0);
  result[17] = !primary_activity_snapshot(&fixture.actor, &snapshot) &&
               strstr(descriptor.output, "satin[5]") != NULL &&
               strstr(descriptor.output, "hemp[1]") != NULL;
  reset_harvest_fixture_output(&descriptor, database);
  do_harvest(&fixture.actor, "brass", 0, 0);
  result[17] = result[17] && !primary_activity_snapshot(&fixture.actor, &snapshot) &&
               strstr(descriptor.output, "cannot harvest") != NULL;
  reset_harvest_fixture_output(&descriptor, database);
  do_harvest(&fixture.actor, "", 0, 0);
  result[17] = result[17] && !primary_activity_snapshot(&fixture.actor, &snapshot) &&
               strstr(descriptor.output, "vegetation") != NULL &&
               strstr(descriptor.output, "hemp[1]") != NULL;
  reset_harvest_fixture_output(&descriptor, database);

  /* Failed attempts still fail with a legendary tool. */
  index.vnum = HARVEST_TOOL_LAST;
  before = GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN);
  do_harvest(&fixture.actor, "satin", 0, 0);
  circle_srandom(failure_seed);
  pulse += (unsigned long)PULSE_VIOLENCE;
  event_test_advance();
  result[5] = GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN) == before &&
              strstr(descriptor.output, "fail to harvest") != NULL;
  if (database)
  {
    snprintf(query, sizeof(query),
             "SELECT total_harvested FROM resource_depletion WHERE resource_type=%d",
             RESOURCE_VEGETATION);
    result[10] = result[10] && mysql_query(database, query) == 0;
    sql_result = mysql_store_result(database);
    row = sql_result ? mysql_fetch_row(sql_result) : NULL;
    result[10] = result[10] && row && parse_int(row[0]) == 1;
    if (sql_result)
      mysql_free_result(sql_result);
  }
  reset_harvest_fixture_output(&descriptor, database);

  do_harvest(&fixture.actor, "satin", 0, 0);
  char_from_room(&fixture.actor);
  X_LOC(&fixture.actor) = fixture.rooms[1].coords[0];
  Y_LOC(&fixture.actor) = fixture.rooms[1].coords[1];
  char_to_room_cause(&fixture.actor, 1, NULL, DOMAIN_RELOCATION_WALK, NORTH);
  pulse += (unsigned long)PULSE_VIOLENCE;
  event_test_advance();
  result[6] = !primary_activity_snapshot(&fixture.actor, &snapshot) &&
              GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN) == before;
  char_from_room(&fixture.actor);
  X_LOC(&fixture.actor) = x;
  Y_LOC(&fixture.actor) = y;
  char_to_room_cause(&fixture.actor, 0, NULL, DOMAIN_RELOCATION_WALK, SOUTH);
  do_harvest(&fixture.actor, "satin", 0, 0);
  levels[RESOURCE_VEGETATION] = 0.0;
  cache_store_resource_values(x, y, levels);
  pulse += (unsigned long)PULSE_VIOLENCE;
  event_test_advance();
  result[6] = result[6] && !primary_activity_snapshot(&fixture.actor, &snapshot) &&
              GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN) == before;
  reset_harvest_fixture_output(&descriptor, database);
  do_harvest(&fixture.actor, "satin", 0, 0);
  do_harvest(&fixture.actor, "unknown", 0, 0);
  result[7] = !primary_activity_snapshot(&fixture.actor, &snapshot);
  levels[RESOURCE_VEGETATION] = 0.45;
  cache_store_resource_values(x, y, levels);

  /* Capacity failure must not deplete resources or award progression. */
  before = GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN);
  GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN) = INT_MAX;
  GET_CRAFT_SKILL_EXP((&fixture.actor), ABILITY_HARVEST_GATHERING) = 0;
  do_harvest(&fixture.actor, "satin", 0, 0);
  circle_srandom(poor_seed);
  pulse += (unsigned long)PULSE_VIOLENCE;
  event_test_advance();
  result[11] = GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN) == INT_MAX &&
               GET_CRAFT_SKILL_EXP((&fixture.actor), ABILITY_HARVEST_GATHERING) == 0 &&
               strstr(descriptor.output, "cannot hold") != NULL;
  if (database)
    result[11] =
        result[11] && fabs(get_resource_depletion_level(0, RESOURCE_VEGETATION) - 1.0) < 0.0001;
  GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN) = before;
  reset_harvest_fixture_output(&descriptor, database);

  /* Damage, combat and explicit cancellation use the production event hooks. */
  for (i = 0; i < 3; i++)
  {
    do_harvest(&fixture.actor, "satin", 0, 0);
    result[12] = result[12] && primary_activity_snapshot(&fixture.actor, &snapshot);
    if (i == 0)
      domain_event_runtime_character_damaged(&fixture.actor, &fixture.victim, 1, TYPE_HIT);
    else if (i == 1)
      domain_event_runtime_combat_state_changed(&fixture.actor, &fixture.victim, true);
    else
      primary_activity_cancel(&fixture.actor, PRIMARY_ACTIVITY_END_PLAYER_CANCELLED, false);
    pulse += (unsigned long)PULSE_VIOLENCE;
    event_test_advance();
    result[12] = result[12] && !primary_activity_snapshot(&fixture.actor, &snapshot) &&
                 GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN) == before;
    reset_harvest_fixture_output(&descriptor, database);
  }

  /* Database depletion changing during the round also cancels delivery. */
  if (database)
  {
    do_harvest(&fixture.actor, "satin", 0, 0);
    snprintf(query, sizeof(query),
             "INSERT INTO resource_depletion (zone_vnum,x_coord,y_coord,resource_type,"
             "depletion_level) VALUES (0,%d,%d,%d,0)",
             x, y, RESOURCE_VEGETATION);
    result[13] = mysql_query(database, query) == 0;
    pulse += (unsigned long)PULSE_VIOLENCE;
    event_test_advance();
    result[13] = result[13] && !primary_activity_snapshot(&fixture.actor, &snapshot) &&
                 GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN) == before;
    reset_harvest_fixture_output(&descriptor, database);
  }

  /* The mining alias refuses cloth, and on a mountain 'harvest copper' credits copper after
   * the round while 'stone' names the material rather than the earth-mote category. */
  result[14] = true;
  do_wilderness_mine(&fixture.actor, "satin", 0, 0);
  result[14] = !primary_activity_snapshot(&fixture.actor, &snapshot);
  mining_y = 0;
  for (mining_x = -2000; mining_x <= 2000; mining_x += 100)
  {
    for (mining_y = -2000; mining_y <= 2000; mining_y += 100)
      if (can_harvest_resource_in_terrain(RESOURCE_MINERALS,
                                          get_modified_sector_type(0, mining_x, mining_y)))
        break;
    if (mining_y <= 2000)
      break;
  }
  fixture.rooms[0].coords[0] = mining_x;
  fixture.rooms[0].coords[1] = mining_y;
  cache_store_resource_values(mining_x, mining_y, levels);
  before = GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_COPPER);
  do_harvest(&fixture.actor, "copper", 0, 0);
  result[18] = primary_activity_snapshot(&fixture.actor, &snapshot) &&
               GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_COPPER) == before;
  circle_srandom(poor_seed);
  pulse += (unsigned long)PULSE_VIOLENCE;
  event_test_advance();
  result[18] = result[18] && !primary_activity_snapshot(&fixture.actor, &snapshot) &&
               GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_COPPER) >= before + 2 &&
               GET_CRAFT_SKILL_EXP((&fixture.actor), ABILITY_HARVEST_MINING) > 0;
  reset_harvest_fixture_output(&descriptor, database);
  quality = GET_CRAFT_MOTES((&fixture.actor), CRAFTING_MOTE_EARTH);
  before = GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_STONE);
  do_wilderness_mine(&fixture.actor, "stone", 0, 0);
  result[14] = result[14] && primary_activity_snapshot(&fixture.actor, &snapshot);
  circle_srandom(poor_seed);
  pulse += (unsigned long)PULSE_VIOLENCE;
  event_test_advance();
  result[14] = result[14] && !primary_activity_snapshot(&fixture.actor, &snapshot) &&
               GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_STONE) > before &&
               GET_CRAFT_MOTES((&fixture.actor), CRAFTING_MOTE_EARTH) == quality;
  reset_harvest_fixture_output(&descriptor, database);
  /* A legendary tool on a poor spot still pulls grade 5 (the tool alone reaches tier 5);
   * without it the same spot and roll cannot reach it. */
  levels[RESOURCE_MINERALS] = 0.15;
  cache_store_resource_values(mining_x, mining_y, levels);
  index.vnum = HARVEST_TOOL_LAST;
  before = GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_MITHRIL);
  do_harvest(&fixture.actor, "mithril", 0, 0);
  circle_srandom(strong_poor_seed);
  pulse += (unsigned long)PULSE_VIOLENCE;
  event_test_advance();
  result[19] = GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_MITHRIL) > before;
  reset_harvest_fixture_output(&descriptor, database);
  index.vnum = HARVEST_TOOL_FIRST;
  before = GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_MITHRIL);
  do_harvest(&fixture.actor, "mithril", 0, 0);
  circle_srandom(strong_poor_seed);
  pulse += (unsigned long)PULSE_VIOLENCE;
  event_test_advance();
  result[19] = result[19] && GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_MITHRIL) == before &&
               strstr(descriptor.output, "beyond your reach") != NULL;
  levels[RESOURCE_MINERALS] = 0.45;
  index.vnum = HARVEST_TOOL_LAST;
  fixture.rooms[0].coords[0] = x;
  fixture.rooms[0].coords[1] = y;
  before = GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN);
  reset_harvest_fixture_output(&descriptor, database);

  /* The routing toggle and the separate wilderness store are retired: harvesting always
   * credits the balances, and the old store is never written. */
  do_harvest(&fixture.actor, "satin", 0, 0);
  result[16] = primary_activity_snapshot(&fixture.actor, &snapshot);
  primary_activity_cancel(&fixture.actor, PRIMARY_ACTIVITY_END_PLAYER_CANCELLED, false);
  result[8] = specials.saved.stored_material_count == 0 &&
              GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_SATIN) == before;
  reset_harvest_fixture_output(&descriptor, database);
  result[9] = fixture.rooms[0].harvest_material == CRAFT_MAT_MITHRIL &&
              fixture.rooms[0].harvest_material_amount == 17;

  domain_event_runtime_shutdown();
  event_free_all();
  active_world_reset_for_test();
  character_periodic_reset_for_test();
  point_update_periodic_reset_for_test();
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  cache_clear_all();
  fixture.actor.carrying = NULL;
  GET_EQ(&fixture.actor, WEAR_HOLD_1) = NULL;
  fixture.actor.desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  if (descriptor.large_outbuf)
  {
    free(descriptor.large_outbuf->text);
    free(descriptor.large_outbuf);
  }
  character_list = saved_characters;
  conn = saved_connection;
  mysql_available = saved_mysql;
  if (database)
    mysql_close(database);
  obj_index = saved_index;
  top_of_objt = saved_top;
  pulse = saved_pulse;
  end_gameplay_fixture(&fixture);
  unlink(".env");
  result[0] = (chdir(directory) == 0) && result[0];
  rmdir(temporary);
  CuAssertTrue(tc, poor_seed && legendary_seed && failure_seed && strong_poor_seed);
  for (i = 0; i < 20; i++)
  {
    char message[80];
    snprintf(message, sizeof(message), "Wilderness harvest scenario %d failed", i);
    CuAssert(tc, message, result[i]);
  }
}

void Test_wilderness_harvest_rewards_are_consumed_by_existing_crafting(CuTest *tc)
{
  struct char_data actor = {0};
  struct player_special_data specials = {0};
  struct char_data *ch = &actor;
  int saved_requirement = crafting_recipes[CRAFT_RECIPE_NONE].materials[0][0][1];
  bool consumed;

  ch->player_specials = &specials;
  award_wilderness_harvest(ch, RESOURCE_WOOD, WOOD_IRONWOOD, MATERIAL_QUALITY_LEGENDARY, 3);
  crafting_recipes[CRAFT_RECIPE_NONE].materials[0][0][1] = 2;
  process_crafting_materials(ch, CRAFT_GROUP_WOOD, CRAFT_MAT_IRONWOOD, 2, 0);
  consumed = GET_CRAFT_MAT(ch, CRAFT_MAT_IRONWOOD) == 1 &&
             GET_CRAFT(ch).materials[CRAFT_GROUP_WOOD][0] == CRAFT_MAT_IRONWOOD &&
             GET_CRAFT(ch).materials[CRAFT_GROUP_WOOD][1] == 2;
  crafting_recipes[CRAFT_RECIPE_NONE].materials[0][0][1] = saved_requirement;

  award_wilderness_harvest(ch, RESOURCE_WATER, WATER_SPRING, MATERIAL_QUALITY_RARE, 2);
  GET_CRAFT(ch).crafting_item_type = CRAFT_TYPE_INSTRUMENT;
  GET_CRAFT(ch).instrument_effectiveness = 3;
  set_crafting_motes(ch, "add effectiveness");
  consumed = consumed && GET_CRAFT_MOTES(ch, CRAFTING_MOTE_WATER) == 5 &&
             GET_CRAFT(ch).instrument_motes[2] == 3;
  CuAssertTrue(tc, consumed);
  CuAssertIntEquals(tc, 0, specials.saved.stored_material_count);
}

/** @brief Object nodes on the activity manager (consolidation Phase 3b): nothing is credited at
 * admission; completion, one round later, credits one balance unit or delivers an object, then
 * spends the charge and awards the harvest ability; every cancellation and every refused reward
 * leaves the charge and the experience alone; the last charge pays exactly once. */
void Test_node_harvest_credits_at_completion_and_never_pays_for_cancelling(CuTest *tc)
{
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0}, other_specials = {0};
  struct descriptor_data descriptor = {0}, other_descriptor = {0};
  struct primary_activity_snapshot snapshot;
  struct obj_data protos[6];
  struct index_data indexes[6];
  struct index_data *saved_index = obj_index;
  struct obj_data *saved_proto = obj_proto;
  obj_rnum saved_top = top_of_objt;
  struct obj_data *saved_objects = object_list;
  struct char_data *saved_characters = character_list;
  unsigned long saved_pulse = pulse, seed, balance_seed = 0, gem_seed = 0;
  struct obj_data *node;
  int i, roll, before_mining, result[12] = {0}, balance_total, saved_mining_nodes = mining_nodes;
  const obj_vnum vnums[6] = {HARVESTING_NODE, STEEL_MATERIAL, BRONZE_MATERIAL,
                             IRON_MATERIAL,   ONYX_MATERIAL,  OBSIDIAN_MATERIAL};
  const int materials[6] = {MATERIAL_STEEL, MATERIAL_STEEL, MATERIAL_BRONZE,
                            MATERIAL_IRON,  MATERIAL_ONYX,  MATERIAL_OBSIDIAN};

#define NODE_BALANCE_TOTAL()                                                                       \
  (GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_BRONZE) +                                             \
   GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_IRON) +                                               \
   GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_STEEL))
#define NODE_ADVANCE(steps)                                                                        \
  do                                                                                               \
  {                                                                                                \
    for (i = 0; i < (steps); i++)                                                                  \
    {                                                                                              \
      pulse += (unsigned long)PULSE_VIOLENCE;                                                      \
      event_test_advance();                                                                        \
    }                                                                                              \
  } while (0)

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.victim), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  fixture.victim.player_specials = &other_specials;
  fixture.actor.player.name = CuMutableString("node harvester");
  fixture.victim.player.name = CuMutableString("node rival");
  fixture.actor.desc = &descriptor;
  fixture.victim.desc = &other_descriptor;
  GET_LEVEL(&fixture.actor) = GET_LEVEL(&fixture.victim) = 10;
  GET_POS(&fixture.actor) = GET_POS(&fixture.victim) = POS_STANDING;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &fixture.actor;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  other_descriptor.output = other_descriptor.small_outbuf;
  other_descriptor.bufspace = SMALL_BUFSIZE - 1;
  other_descriptor.character = &fixture.victim;
  other_descriptor.pProtocol = ProtocolCreate();
  other_descriptor.connected = CON_PLAYING;
  character_list = &fixture.actor;
  fixture.actor.next = &fixture.victim;
  fixture.rooms[0].light = 1;

  memset(protos, 0, sizeof(protos));
  memset(indexes, 0, sizeof(indexes));
  for (i = 0; i < 6; i++)
  {
    clear_object(&protos[i]);
    protos[i].item_number = i;
    indexes[i].vnum = vnums[i];
    GET_OBJ_TYPE(&protos[i]) = i == 0 ? ITEM_OTHER : ITEM_MATERIAL;
    GET_OBJ_MATERIAL(&protos[i]) = materials[i];
    GET_OBJ_VAL(&protos[i], 0) = i == 0 ? 2 : 1;
    if (i > 0)
      SET_BIT_AR(GET_OBJ_WEAR(&protos[i]), ITEM_WEAR_TAKE);
    protos[i].name = CuMutableString(i == 0 ? "vein node" : "material bar");
    protos[i].short_description = CuMutableString(i == 0 ? "a dull vein" : "a material bar");
    protos[i].description = CuMutableString("Something lies here.");
  }
  obj_index = indexes;
  obj_proto = protos;
  top_of_objt = 5;
  object_list = NULL;

  /* The drop roll is the first draw of completion: 96 or less is a balance, more a gem. */
  for (seed = 1; seed < 10000 && (!balance_seed || !gem_seed); seed++)
  {
    circle_srandom(seed);
    roll = dice(1, 100);
    if (roll <= 96 && !balance_seed)
      balance_seed = seed;
    if (roll > 96 && !gem_seed)
      gem_seed = seed;
  }

  event_free_all();
  active_world_reset_for_test();
  active_world_select_for_test(false);
  character_periodic_reset_for_test();
  character_periodic_select_for_test(false);
  point_update_periodic_reset_for_test();
  point_update_periodic_select_for_test(false);
  event_test_select_backend(EVENT_BACKEND_GAME_SCHEDULER);
  pulse = 200U;
  event_init();
  domain_event_runtime_init();

  node = read_object(HARVESTING_NODE, VIRTUAL);
  CuAssertPtrNotNull(tc, node);
  obj_to_room(node, 0);

  /* Nothing at admission; one balance unit after one round, the pace of a wilderness harvest
   * (issue 223). */
  do_harvest(&fixture.actor, "vein", 0, 0);
  result[0] = primary_activity_snapshot(&fixture.actor, &snapshot) && NODE_BALANCE_TOTAL() == 0 &&
              GET_OBJ_VAL(node, 0) == 2 &&
              GET_CRAFT_SKILL_EXP((&fixture.actor), ABILITY_HARVEST_MINING) == 0;
  circle_srandom(balance_seed);
  NODE_ADVANCE(1);
  result[1] = !primary_activity_snapshot(&fixture.actor, &snapshot) && NODE_BALANCE_TOTAL() == 1 &&
              GET_OBJ_VAL(node, 0) == 1 && fixture.actor.carrying == NULL &&
              GET_CRAFT_SKILL_EXP((&fixture.actor), ABILITY_HARVEST_MINING) > 0;
  reset_harvest_fixture_output(&descriptor, NULL);

  /* A gem arrives as an object and spends a charge too. */
  GET_OBJ_VAL(node, 0) = 2;
  before_mining = GET_CRAFT_SKILL_EXP((&fixture.actor), ABILITY_HARVEST_MINING);
  do_harvest(&fixture.actor, "vein", 0, 0);
  circle_srandom(gem_seed);
  NODE_ADVANCE((int)NODE_HARVEST_STEPS);
  result[2] = fixture.actor.carrying != NULL && fixture.actor.carrying->next_content == NULL &&
              NODE_BALANCE_TOTAL() == 1 && GET_OBJ_VAL(node, 0) == 1 &&
              GET_CRAFT_SKILL_EXP((&fixture.actor), ABILITY_HARVEST_MINING) > before_mining;
  if (fixture.actor.carrying)
    extract_obj(fixture.actor.carrying);
  reset_harvest_fixture_output(&descriptor, NULL);

  /* Movement, combat, and the node leaving the room cancel without any reward. */
  GET_OBJ_VAL(node, 0) = 2;
  before_mining = GET_CRAFT_SKILL_EXP((&fixture.actor), ABILITY_HARVEST_MINING);
  do_harvest(&fixture.actor, "vein", 0, 0);
  result[3] = primary_activity_snapshot(&fixture.actor, &snapshot);
  char_from_room(&fixture.actor);
  char_to_room_cause(&fixture.actor, 1, NULL, DOMAIN_RELOCATION_WALK, NORTH);
  circle_srandom(balance_seed);
  NODE_ADVANCE((int)NODE_HARVEST_STEPS);
  result[3] = result[3] && !primary_activity_snapshot(&fixture.actor, &snapshot) &&
              NODE_BALANCE_TOTAL() == 1 && GET_OBJ_VAL(node, 0) == 2;
  char_from_room(&fixture.actor);
  char_to_room_cause(&fixture.actor, 0, NULL, DOMAIN_RELOCATION_WALK, SOUTH);
  do_harvest(&fixture.actor, "vein", 0, 0);
  result[4] = primary_activity_snapshot(&fixture.actor, &snapshot);
  domain_event_runtime_combat_state_changed(&fixture.actor, &fixture.victim, true);
  circle_srandom(balance_seed);
  NODE_ADVANCE((int)NODE_HARVEST_STEPS);
  result[4] = result[4] && !primary_activity_snapshot(&fixture.actor, &snapshot) &&
              NODE_BALANCE_TOTAL() == 1 && GET_OBJ_VAL(node, 0) == 2;
  FIGHTING(&fixture.actor) = NULL;
  do_harvest(&fixture.actor, "vein", 0, 0);
  result[5] = primary_activity_snapshot(&fixture.actor, &snapshot);
  obj_from_room(node);
  extract_obj(node);
  circle_srandom(balance_seed);
  NODE_ADVANCE((int)NODE_HARVEST_STEPS);
  result[5] = result[5] && !primary_activity_snapshot(&fixture.actor, &snapshot) &&
              NODE_BALANCE_TOTAL() == 1 &&
              GET_CRAFT_SKILL_EXP((&fixture.actor), ABILITY_HARVEST_MINING) == before_mining;
  reset_harvest_fixture_output(&descriptor, NULL);
  node = read_object(HARVESTING_NODE, VIRTUAL);
  CuAssertPtrNotNull(tc, node);
  obj_to_room(node, 0);

  /* A full balance or a full inventory refuses the reward and keeps the charge. */
  GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_BRONZE) = INT_MAX;
  GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_IRON) = INT_MAX;
  GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_STEEL) = INT_MAX;
  do_harvest(&fixture.actor, "vein", 0, 0);
  circle_srandom(balance_seed);
  NODE_ADVANCE((int)NODE_HARVEST_STEPS);
  result[6] = GET_OBJ_VAL(node, 0) == 2 && strstr(descriptor.output, "cannot hold") != NULL &&
              GET_CRAFT_SKILL_EXP((&fixture.actor), ABILITY_HARVEST_MINING) == before_mining;
  GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_BRONZE) = 0;
  GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_IRON) = 0;
  GET_CRAFT_MAT((&fixture.actor), CRAFT_MAT_STEEL) = 0;
  reset_harvest_fixture_output(&descriptor, NULL);
  do_harvest(&fixture.actor, "vein", 0, 0);
  IS_CARRYING_N(&fixture.actor) = CAN_CARRY_N(&fixture.actor);
  circle_srandom(gem_seed);
  NODE_ADVANCE((int)NODE_HARVEST_STEPS);
  result[7] = GET_OBJ_VAL(node, 0) == 2 && fixture.actor.carrying == NULL &&
              strstr(descriptor.output, "must drop") != NULL;
  IS_CARRYING_N(&fixture.actor) = 0;
  reset_harvest_fixture_output(&descriptor, NULL);

  /* Two harvesters on the last charge: exactly one reward, the node gone, the counter down one. */
  GET_OBJ_VAL(node, 0) = 1;
  mining_nodes = 5;
  do_harvest(&fixture.actor, "vein", 0, 0);
  do_harvest(&fixture.victim, "vein", 0, 0);
  result[8] = primary_activity_snapshot(&fixture.actor, &snapshot) &&
              primary_activity_snapshot(&fixture.victim, &snapshot);
  circle_srandom(balance_seed);
  NODE_ADVANCE((int)NODE_HARVEST_STEPS);
  balance_total = NODE_BALANCE_TOTAL() + GET_CRAFT_MAT((&fixture.victim), CRAFT_MAT_BRONZE) +
                  GET_CRAFT_MAT((&fixture.victim), CRAFT_MAT_IRON) +
                  GET_CRAFT_MAT((&fixture.victim), CRAFT_MAT_STEEL) +
                  (fixture.actor.carrying != NULL) + (fixture.victim.carrying != NULL);
  result[8] = result[8] && balance_total == 1 && fixture.rooms[0].contents == NULL &&
              mining_nodes == 4 && !primary_activity_snapshot(&fixture.actor, &snapshot) &&
              !primary_activity_snapshot(&fixture.victim, &snapshot);

  /* A depleted node refuses admission. */
  node = read_object(HARVESTING_NODE, VIRTUAL);
  CuAssertPtrNotNull(tc, node);
  GET_OBJ_VAL(node, 0) = 0;
  obj_to_room(node, 0);
  reset_harvest_fixture_output(&descriptor, NULL);
  do_harvest(&fixture.actor, "vein", 0, 0);
  result[9] = !primary_activity_snapshot(&fixture.actor, &snapshot) &&
              strstr(descriptor.output, "depleted") != NULL;
  obj_from_room(node);
  extract_obj(node);

  domain_event_runtime_shutdown();
  event_free_all();
  active_world_reset_for_test();
  character_periodic_reset_for_test();
  point_update_periodic_reset_for_test();
  domain_event_world_forget_character(&fixture.actor);
  domain_event_world_forget_character(&fixture.victim);
  while (fixture.actor.carrying)
    extract_obj(fixture.actor.carrying);
  while (fixture.victim.carrying)
    extract_obj(fixture.victim.carrying);
  fixture.actor.desc = NULL;
  fixture.victim.desc = NULL;
  fixture.actor.next = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  ProtocolDestroy(other_descriptor.pProtocol);
  if (descriptor.large_outbuf)
  {
    free(descriptor.large_outbuf->text);
    free(descriptor.large_outbuf);
  }
  if (other_descriptor.large_outbuf)
  {
    free(other_descriptor.large_outbuf->text);
    free(other_descriptor.large_outbuf);
  }
  character_list = saved_characters;
  object_list = saved_objects;
  obj_index = saved_index;
  obj_proto = saved_proto;
  top_of_objt = saved_top;
  pulse = saved_pulse;
  mining_nodes = saved_mining_nodes;
  end_gameplay_fixture(&fixture);
#undef NODE_BALANCE_TOTAL
#undef NODE_ADVANCE

  CuAssertTrue(tc, balance_seed && gem_seed);
  for (i = 0; i < 10; i++)
  {
    char message[64];
    snprintf(message, sizeof(message), "Node harvest scenario %d failed", i);
    CuAssert(tc, message, result[i]);
  }
}

/** One node drop to check: the node's material, the range of the first d10 (none when the table
 * rolls only a d100), the d100 roll, and the prototype that roll yields (0: the d2 after a d100
 * above 96 picks a diamond or an emerald). */
struct node_drop_case
{
  int material;
  int d10_low, d10_high;
  int roll;
  obj_vnum expected;
};

/** @brief The drop tables whose repeated buckets issue 228 merged still yield what the original
 * buckets did, at each boundary roll, through a whole node harvest: mithril, silver's d10 9-10
 * table, and both gold tables. */
void Test_node_harvest_merged_drop_buckets_keep_their_materials(CuTest *tc)
{
  static const struct node_drop_case cases[] = {
      {MATERIAL_MITHRIL, 0, 0, 48, MITHRIL_MATERIAL},
      {MATERIAL_MITHRIL, 0, 0, 49, MITHRIL_MATERIAL},
      {MATERIAL_MITHRIL, 0, 0, 96, MITHRIL_MATERIAL},
      {MATERIAL_MITHRIL, 0, 0, 97, RUBY_MATERIAL},
      {MATERIAL_MITHRIL, 0, 0, 99, SAPPHIRE_MATERIAL},
      {MATERIAL_SILVER, 9, 10, 48, SILVER_MATERIAL},
      {MATERIAL_SILVER, 9, 10, 49, ONYX_MATERIAL},
      {MATERIAL_SILVER, 9, 10, 52, ONYX_MATERIAL},
      {MATERIAL_SILVER, 9, 10, 53, SILVER_MATERIAL},
      {MATERIAL_GOLD, 1, 8, 48, GOLD_MATERIAL},
      {MATERIAL_GOLD, 1, 8, 49, GOLD_MATERIAL},
      {MATERIAL_GOLD, 1, 8, 96, GOLD_MATERIAL},
      {MATERIAL_GOLD, 1, 8, 97, RUBY_MATERIAL},
      {MATERIAL_GOLD, 9, 10, 4, PLATINUM_MATERIAL},
      {MATERIAL_GOLD, 9, 10, 5, PLATINUM_MATERIAL},
      {MATERIAL_GOLD, 9, 10, 96, PLATINUM_MATERIAL},
      {MATERIAL_GOLD, 9, 10, 97, 0},
  };
  /* Sorted by vnum for real_object(). */
  static const obj_vnum vnums[] = {
      HARVESTING_NODE, SILVER_MATERIAL,   GOLD_MATERIAL,     ONYX_MATERIAL,    MITHRIL_MATERIAL,
      RUBY_MATERIAL,   SAPPHIRE_MATERIAL, PLATINUM_MATERIAL, DIAMOND_MATERIAL, EMERALD_MATERIAL};
  const size_t num_protos = sizeof(vnums) / sizeof(vnums[0]);
  const size_t num_cases = sizeof(cases) / sizeof(cases[0]);
  struct gameplay_fixture fixture;
  struct player_special_data specials = {0};
  struct descriptor_data descriptor = {0};
  struct obj_data protos[sizeof(vnums) / sizeof(vnums[0])];
  struct index_data indexes[sizeof(vnums) / sizeof(vnums[0])];
  struct index_data *saved_index = obj_index;
  struct obj_data *saved_proto = obj_proto;
  obj_rnum saved_top = top_of_objt;
  struct obj_data *saved_objects = object_list;
  struct char_data *saved_characters = character_list;
  unsigned long saved_pulse = pulse, seed;
  struct obj_data *node;
  obj_vnum expected, delivered[sizeof(cases) / sizeof(cases[0])];
  obj_vnum wanted[sizeof(cases) / sizeof(cases[0])];
  size_t c;
  int i, step;
  bool seeded;

  begin_gameplay_fixture(&fixture);
  REMOVE_BIT_AR(MOB_FLAGS(&fixture.actor), MOB_ISNPC);
  fixture.actor.player_specials = &specials;
  fixture.actor.player.name = CuMutableString("node harvester");
  fixture.actor.desc = &descriptor;
  GET_LEVEL(&fixture.actor) = 10;
  GET_POS(&fixture.actor) = POS_STANDING;
  /* Mithril nodes need 48 legacy units: rank 10 reads as 50. */
  SET_ABILITY(&fixture.actor, ABILITY_HARVEST_MINING, 10);
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = &fixture.actor;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  character_list = &fixture.actor;
  fixture.actor.next = NULL;
  fixture.rooms[0].light = 1;

  /* Every drop has no crafting material, so each arrives as an object with its own vnum. */
  memset(protos, 0, sizeof(protos));
  memset(indexes, 0, sizeof(indexes));
  for (c = 0; c < num_protos; c++)
  {
    clear_object(&protos[c]);
    protos[c].item_number = (obj_rnum)c;
    indexes[c].vnum = vnums[c];
    GET_OBJ_TYPE(&protos[c]) = c == 0 ? ITEM_OTHER : ITEM_MATERIAL;
    GET_OBJ_VAL(&protos[c], 0) = c == 0 ? 100 : 1;
    if (c > 0)
      SET_BIT_AR(GET_OBJ_WEAR(&protos[c]), ITEM_WEAR_TAKE);
    protos[c].name = CuMutableString(c == 0 ? "vein node" : "material");
    protos[c].short_description = CuMutableString(c == 0 ? "a dull vein" : "some material");
    protos[c].description = CuMutableString("Something lies here.");
  }
  obj_index = indexes;
  obj_proto = protos;
  top_of_objt = (obj_rnum)(num_protos - 1);
  object_list = NULL;

  event_free_all();
  active_world_reset_for_test();
  active_world_select_for_test(false);
  character_periodic_reset_for_test();
  character_periodic_select_for_test(false);
  point_update_periodic_reset_for_test();
  point_update_periodic_select_for_test(false);
  event_test_select_backend(EVENT_BACKEND_GAME_SCHEDULER);
  pulse = 200U;
  event_init();
  domain_event_runtime_init();

  node = read_object(HARVESTING_NODE, VIRTUAL);
  CuAssertPtrNotNull(tc, node);
  obj_to_room(node, 0);

  for (c = 0; c < num_cases; c++)
  {
    const struct node_drop_case *drop = &cases[c];

    /* The drop is the first draw of completion: find a seed whose draws are this case's. */
    seeded = false;
    expected = drop->expected;
    for (seed = 1; seed < 1000000 && !seeded; seed++)
    {
      circle_srandom(seed);
      if (drop->d10_high > 0)
      {
        int d10 = dice(1, 10);

        if (d10 < drop->d10_low || d10 > drop->d10_high)
          continue;
      }
      if (dice(1, 100) != drop->roll)
        continue;
      if (expected == 0)
        expected = dice(1, 2) % 2 == 0 ? DIAMOND_MATERIAL : EMERALD_MATERIAL;
      seeded = true;
    }
    seed--;
    wanted[c] = expected;
    delivered[c] = NOTHING;
    if (!seeded)
      continue;

    GET_OBJ_MATERIAL(node) = drop->material;
    do_harvest(&fixture.actor, "vein", 0, 0);
    for (step = 0; step < (int)NODE_HARVEST_STEPS; step++)
    {
      if (step == (int)NODE_HARVEST_STEPS - 1)
        circle_srandom(seed);
      pulse += (unsigned long)PULSE_VIOLENCE;
      event_test_advance();
    }
    if (fixture.actor.carrying != NULL)
    {
      delivered[c] = GET_OBJ_VNUM(fixture.actor.carrying);
      while (fixture.actor.carrying)
        extract_obj(fixture.actor.carrying);
    }
  }

  obj_from_room(node);
  extract_obj(node);
  domain_event_runtime_shutdown();
  event_free_all();
  active_world_reset_for_test();
  character_periodic_reset_for_test();
  point_update_periodic_reset_for_test();
  domain_event_world_forget_character(&fixture.actor);
  fixture.actor.desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  if (descriptor.large_outbuf)
  {
    free(descriptor.large_outbuf->text);
    free(descriptor.large_outbuf);
  }
  character_list = saved_characters;
  object_list = saved_objects;
  obj_index = saved_index;
  obj_proto = saved_proto;
  top_of_objt = saved_top;
  pulse = saved_pulse;
  end_gameplay_fixture(&fixture);

  for (i = 0; i < (int)num_cases; i++)
  {
    char message[96];

    snprintf(message, sizeof(message), "Drop case %d (material %d, roll %d)", i, cases[i].material,
             cases[i].roll);
    CuAssertIntEquals_Msg(tc, message, (int)wanted[i], (int)delivered[i]);
  }
}

/* Issue 228: gameplay defects found beside the branch-clone and dead-store findings. */

/** The gameplay fixture with a player actor that sees what is sent to it, and the class, feat, and
 * spell tables the commands read. */
struct defect_fixture
{
  struct gameplay_fixture game;
  struct player_special_data specials;
  struct descriptor_data descriptor;
};

static void begin_defect_fixture(struct defect_fixture *f)
{
  struct char_data *ch;

  if (class_list[CLASS_WARRIOR].name == NULL)
    load_class_list();
  if (feat_list[FEAT_LAYHANDS].name == NULL)
    assign_feats();
  if (spell_info[SPELL_MAGE_ARMOR].name == NULL ||
      spell_info[SPELL_MAGE_ARMOR].name == unused_spellname)
    mag_assign_spells();
  memset(f, 0, sizeof(*f));
  begin_gameplay_fixture(&f->game);
  ch = &f->game.actor;
  REMOVE_BIT_AR(MOB_FLAGS(ch), MOB_ISNPC);
  ch->player_specials = &f->specials;
  ch->player.name = CuMutableString("defectplayer");
  GET_PFILEPOS(ch) = -1;
  GET_IDNUM(ch) = 4228;
  GET_CLASS(ch) = CLASS_WARRIOR;
  CLASS_LEVEL(ch, CLASS_WARRIOR) = 10;
  f->descriptor.output = f->descriptor.small_outbuf;
  f->descriptor.bufspace = SMALL_BUFSIZE - 1;
  f->descriptor.character = ch;
  f->descriptor.pProtocol = ProtocolCreate();
  f->descriptor.connected = CON_PLAYING;
  ch->desc = &f->descriptor;
}

static void reset_defect_output(struct defect_fixture *f)
{
  if (f->descriptor.large_outbuf != NULL)
  {
    free(f->descriptor.large_outbuf->text);
    free(f->descriptor.large_outbuf);
    f->descriptor.large_outbuf = NULL;
    if (buf_largecount > 0)
      buf_largecount--;
  }
  f->descriptor.small_outbuf[0] = '\0';
  f->descriptor.output = f->descriptor.small_outbuf;
  f->descriptor.bufptr = 0;
  f->descriptor.bufspace = SMALL_BUFSIZE - 1;
}

static bool defect_output_has(struct defect_fixture *f, const char *text)
{
  return strstr(f->descriptor.output, text) != NULL;
}

static void end_defect_fixture(struct defect_fixture *f)
{
  reset_defect_output(f);
  ProtocolDestroy(f->descriptor.pProtocol);
  f->game.actor.desc = NULL;
  end_gameplay_fixture(&f->game);
}

/* Exercise both combat menus and confirm any changes the editor accepted. */
static void edit_combat_preferences(struct descriptor_data *d, char *name)
{
  do_oasis_prefedit(d->character, name, 0, 0);
  prefedit_parse(d, CuMutableString("t"));
  prefedit_parse(d, CuMutableString("+"));
  prefedit_parse(d, CuMutableString("q"));
  prefedit_parse(d, CuMutableString("m"));
  prefedit_parse(d, CuMutableString("i"));
  prefedit_parse(d, CuMutableString("q"));
  prefedit_parse(d, CuMutableString("q"));
  if (d->olc)
    prefedit_parse(d, CuMutableString("y"));
}

static bool saved_combat_preferences_match(char *name, bool enabled)
{
  struct char_data *loaded = new_char();
  bool matches = load_char(name, loaded) == 0 &&
                 !!PRF_FLAGGED(loaded, PRF_SWEEPING_STRIKE) == enabled &&
                 !!PRF_FLAGGED(loaded, PRF_AUTOBLAST) == enabled && !!BLASTING(loaded) == enabled;

  free_char(loaded);
  return matches;
}

/* Leave the implementor at the actual save prompt for another player. */
static void edit_player_page_length(struct defect_fixture *staff, char *name)
{
  struct descriptor_data *d = &staff->descriptor;

  reset_defect_output(staff);
  do_oasis_prefedit(d->character, name, 0, 0);
  prefedit_parse(d, CuMutableString("l"));
  prefedit_parse(d, CuMutableString("55"));
  prefedit_parse(d, CuMutableString("q"));
}

static void edit_player_pvp(struct defect_fixture *staff, char *name)
{
  struct descriptor_data *d = &staff->descriptor;

  reset_defect_output(staff);
  do_oasis_prefedit(d->character, name, 0, 0);
  prefedit_parse(d, CuMutableString("m"));
  prefedit_parse(d, CuMutableString("k"));
  prefedit_parse(d, CuMutableString("q"));
  prefedit_parse(d, CuMutableString("q"));
}

static bool saved_player_preferences_match(char *name, int page_length)
{
  struct char_data *loaded = new_char();
  bool matches = load_char(name, loaded) == 0 && GET_PAGE_LENGTH(loaded) == page_length &&
                 !PRF_FLAGGED(loaded, PRF_SCREEN_READER) && !PRF_FLAGGED(loaded, PRF_SOUND);

  free_char(loaded);
  return matches;
}

static bool client_protocols_match(const protocol_t *client, bool enabled)
{
  return client->bGMCP == enabled && client->bMSDP == enabled && client->bCHARSET == enabled &&
         client->bMSP == enabled && client->pVariables[eMSDP_256_COLORS]->ValueInt == enabled &&
         client->pVariables[eMSDP_ANSI_COLORS]->ValueInt == enabled &&
         client->pVariables[eMSDP_MXP]->ValueInt == enabled &&
         client->pVariables[eMSDP_UTF_8]->ValueInt == enabled;
}

/** Staff may change the character's sound preference, never either client's protocols. */
static bool staff_protocol_settings_stay_local(struct defect_fixture *staff,
                                               struct char_data *player)
{
  struct descriptor_data *d = &staff->descriptor, reconnect = {0};
  protocol_t *editor = d->pProtocol, *target = player->desc->pProtocol;
  struct char_data *loaded = new_char();
  bool unchanged = true, restored;
  int save, i;

  editor->pVariables[eMSDP_ANSI_COLORS]->ValueInt = 0;
  target->bGMCP = target->bMSDP = target->bCHARSET = target->bMSP = true;
  target->pVariables[eMSDP_256_COLORS]->ValueInt = 1;
  target->pVariables[eMSDP_MXP]->ValueInt = 1;
  target->pVariables[eMSDP_UTF_8]->ValueInt = 1;
  for (save = 0; save <= 1; save++)
  {
    reset_defect_output(staff);
    do_oasis_prefedit(d->character, GET_NAME(player), 0, 0);
    prefedit_parse(d, CuMutableString("t"));
    unchanged = unchanged && !defect_output_has(staff, "256 Color") &&
                !defect_output_has(staff, "MSP client capability") &&
                defect_output_has(staff, "Sound");
    for (i = 0; i < 7; i++)
    {
      char key[] = {(char)((save ? 'J' : 'j') + i), '\0'};

      prefedit_parse(d, key);
    }
    unchanged = unchanged && !OLC_VAL(d) && defect_output_has(staff, "your own preferences") &&
                client_protocols_match(editor, false) && client_protocols_match(target, true);
    prefedit_parse(d, CuMutableString("r"));
    prefedit_parse(d, CuMutableString("q"));
    prefedit_parse(d, CuMutableString("q"));
    prefedit_parse(d, CuMutableString(save ? "y" : "n"));
    unchanged = unchanged && !d->olc && !!PRF_FLAGGED(player, PRF_SOUND) == save &&
                client_protocols_match(editor, false) && client_protocols_match(target, true);
  }

  reconnect.pProtocol = ProtocolCreate();
  loaded->desc = &reconnect;
  restored = load_char(GET_NAME(player), loaded) == 0 && PRF_FLAGGED(loaded, PRF_SOUND) &&
             !reconnect.pProtocol->bMSP && reconnect.pProtocol->bGMCP &&
             reconnect.pProtocol->pVariables[eMSDP_256_COLORS]->ValueInt == 1 &&
             reconnect.pProtocol->pVariables[eMSDP_UTF_8]->ValueInt;
  loaded->desc = NULL;
  ProtocolDestroy(reconnect.pProtocol);
  free_char(loaded);
  return unchanged && restored;
}

/** Direct commands must survive a staff save, cancellation and a failed write. */
void Test_gameplay_prefedit_staff_cannot_overwrite_newer_player_preferences(CuTest *tc)
{
  struct defect_fixture staff;
  bool protocols_local;
  struct descriptor_data *editor = &staff.descriptor, target = {0};
  struct descriptor_data *saved_descriptors = descriptor_list;
  struct char_data *player = new_char(), *saved_characters = character_list;
  struct player_index_element index[1] = {0}, *saved_table = player_table;
  int saved_top = top_of_p_table, saved_pk = CONFIG_PK_ALLOWED;
  char temporary_directory[] = "/tmp/luminari-player-fixture-XXXXXX";
  char directory[PATH_MAX], filename[MAX_FILEPATH], name[32];
  bool protected_flags, protected_length, cancelled, rolled_back, retried, departed;
  bool retained_blast, pk_disabled, pvp_rollback, pvp_locked, target_demoted, editor_demoted;
  bool combat_refused, combat_saved, combat_self;
  char perk_notice[100], feat_notice[100];
  struct char_data *loaded;
  time_t confirmed;

  CuAssertPtrNotNull(tc, getcwd(directory, sizeof(directory)));
  enter_player_fixture(tc, temporary_directory);
  snprintf(name, sizeof(name), "Zzpref%ld", (long)getpid());
  CuAssertTrue(tc, get_filename(filename, sizeof(filename), PLR_FILE, name));
  begin_defect_fixture(&staff);
  GET_LEVEL(editor->character) = LVL_IMPL;
  player_table = index;
  top_of_p_table = 0;
  index[0].name = name;
  index[0].id = GET_IDNUM(player) = 4252;
  index[0].level = GET_LEVEL(player) = 7;
  GET_PFILEPOS(player) = 0;
  player->player.name = strdup(name);
  character_list = player;
  target.output = target.small_outbuf;
  target.bufspace = SMALL_BUFSIZE - 1;
  target.pProtocol = ProtocolCreate();
  target.character = player;
  STATE(&target) = CON_PLAYING;
  player->desc = &target;
  editor->next = &target;
  descriptor_list = editor;
  GET_PAGE_LENGTH(player) = 22;
  SET_BIT_AR(PRF_FLAGS(player), PRF_SCREEN_READER);
  protocols_local = staff_protocol_settings_stay_local(&staff, player);

  edit_player_page_length(&staff, name);
  do_screenreader(player, "off", 0, 0);
  do_sound(player, "off", 0, 0);
  prefedit_parse(editor, CuMutableString("y"));
  protected_flags = editor->olc == NULL && defect_output_has(&staff, "changed") &&
                    !defect_output_has(&staff, "Preferences saved.") &&
                    !PRF_FLAGGED(player, PRF_SCREEN_READER) && !PRF_FLAGGED(player, PRF_SOUND) &&
                    GET_PAGE_LENGTH(player) == 22 && saved_player_preferences_match(name, 22);

  /* This command changes only the live number, with no flag or disk change. */
  edit_player_page_length(&staff, name);
  do_toggle(player, "pagelength 33", 0, 0);
  prefedit_parse(editor, CuMutableString("y"));
  protected_length = editor->olc == NULL && defect_output_has(&staff, "changed") &&
                     GET_PAGE_LENGTH(player) == 33 && saved_player_preferences_match(name, 22);

  /* A draft can be undone without starting the live PvP cooldown. */
  CONFIG_PK_ALLOWED = 1;
  reset_defect_output(&staff);
  do_oasis_prefedit(editor->character, name, 0, 0);
  prefedit_parse(editor, CuMutableString("m"));
  prefedit_parse(editor, CuMutableString("k"));
  prefedit_parse(editor, CuMutableString("k"));
  cancelled = !IS_SET_AR(OLC_PREFS(editor)->edited.pref_flags, PRF_PVP);
  prefedit_parse(editor, CuMutableString("k"));
  prefedit_parse(editor, CuMutableString("q"));
  prefedit_parse(editor, CuMutableString("q"));
  cancelled = cancelled && IS_SET_AR(OLC_PREFS(editor)->edited.pref_flags, PRF_PVP) &&
              GET_PVP_TIMER(player) == 0;
  prefedit_parse(editor, CuMutableString("n"));
  CONFIG_PK_ALLOWED = saved_pk;
  cancelled = cancelled && editor->olc == NULL && !PRF_FLAGGED(player, PRF_PVP) &&
              GET_PVP_TIMER(player) == 0 && GET_PAGE_LENGTH(player) == 33 &&
              saved_player_preferences_match(name, 22);

  /* A missing player directory forces the checked save to fail. Retry in the real fixture. */
  edit_player_page_length(&staff, name);
  BLASTING(player) = true;
  CuAssertIntEquals(tc, 0, chdir("plrfiles"));
  prefedit_parse(editor, CuMutableString("y"));
  CuAssertIntEquals(tc, 0, chdir(".."));
  rolled_back = editor->olc && OLC_MODE(editor) == PREFEDIT_CONFIRM_SAVE &&
                defect_output_has(&staff, "Unable to save") && BLASTING(player) &&
                GET_PAGE_LENGTH(player) == 33 && saved_player_preferences_match(name, 22);
  if (editor->olc)
    prefedit_parse(editor, CuMutableString("y"));
  retried = editor->olc == NULL && defect_output_has(&staff, "Preferences saved.") &&
            GET_PAGE_LENGTH(player) == 55 && saved_player_preferences_match(name, 55);

  /* A blast can start independently of autoblast while staff edit the page length. */
  loaded = new_char();
  retained_blast = BLASTING(player) && load_char(name, loaded) == 0 && BLASTING(loaded) &&
                   !PRF_FLAGGED(loaded, PRF_AUTOBLAST);
  free_char(loaded);

  /* CEDIT can disable PvP while a draft is open. */
  CONFIG_PK_ALLOWED = 1;
  edit_player_pvp(&staff, name);
  CONFIG_PK_ALLOWED = 0;
  prefedit_parse(editor, CuMutableString("y"));
  pk_disabled = editor->olc == NULL && defect_output_has(&staff, "Nothing saved") &&
                !PRF_FLAGGED(player, PRF_PVP) && GET_PVP_TIMER(player) == 0;

  /* Only a successful save starts the cooldown. Check the command and persisted timestamp. */
  CONFIG_PK_ALLOWED = 1;
  edit_player_pvp(&staff, name);
  CuAssertIntEquals(tc, 0, chdir("plrfiles"));
  prefedit_parse(editor, CuMutableString("y"));
  CuAssertIntEquals(tc, 0, chdir(".."));
  pvp_rollback = editor->olc && OLC_MODE(editor) == PREFEDIT_CONFIRM_SAVE &&
                 !PRF_FLAGGED(player, PRF_PVP) && GET_PVP_TIMER(player) == 0;
  confirmed = time(NULL);
  if (editor->olc)
    prefedit_parse(editor, CuMutableString("y"));
  do_gen_tog(player, "", 0, SCMD_PVP);
  loaded = new_char();
  pvp_locked = PRF_FLAGGED(player, PRF_PVP) && GET_PVP_TIMER(player) >= confirmed &&
               load_char(name, loaded) == 0 && PRF_FLAGGED(loaded, PRF_PVP) &&
               GET_PVP_TIMER(loaded) == GET_PVP_TIMER(player);
  free_char(loaded);
  CONFIG_PK_ALLOWED = saved_pk;

  /* A level change need not change any preference words. */
  GET_LEVEL(player) = LVL_IMMORT;
  reset_defect_output(&staff);
  do_oasis_prefedit(editor->character, name, 0, 0);
  prefedit_parse(editor, CuMutableString("7"));
  prefedit_parse(editor, CuMutableString("q"));
  GET_LEVEL(player) = 7;
  prefedit_parse(editor, CuMutableString("y"));
  target_demoted = editor->olc == NULL && !PRF_FLAGGED(player, PRF_HOLYLIGHT) &&
                   defect_output_has(&staff, "Nothing saved");

  edit_player_page_length(&staff, name);
  GET_LEVEL(editor->character) = LVL_IMMORT;
  prefedit_parse(editor, CuMutableString("y"));
  editor_demoted = editor->olc == NULL && defect_output_has(&staff, "Nothing saved");
  GET_LEVEL(editor->character) = LVL_IMPL;

  /* A qualified editor cannot grant either option to a player who lacks it. */
  BLASTING(player) = false;
  add_char_perk(editor->character, PERK_MONK_SWEEPING_STRIKE, CLASS_MONK);
  SET_FEAT(editor->character, FEAT_ELDRITCH_BLAST, 1);
  reset_defect_output(&staff);
  edit_combat_preferences(editor, name);
  snprintf(perk_notice, sizeof(perk_notice), "%s must have the Sweeping Strike perk", name);
  snprintf(feat_notice, sizeof(feat_notice), "%s must have the Eldritch Blast feat", name);
  combat_refused = defect_output_has(&staff, perk_notice) &&
                   defect_output_has(&staff, feat_notice) &&
                   !defect_output_has(&staff, "Do you wish to save") &&
                   !PRF_FLAGGED(player, PRF_SWEEPING_STRIKE) && !PRF_FLAGGED(player, PRF_AUTOBLAST);

  /* Reverse the qualifications. The player can still turn both options off after losing them. */
  remove_all_perks(editor->character);
  SET_FEAT(editor->character, FEAT_ELDRITCH_BLAST, 0);
  add_char_perk(player, PERK_MONK_SWEEPING_STRIKE, CLASS_MONK);
  SET_FEAT(player, FEAT_ELDRITCH_BLAST, 1);
  reset_defect_output(&staff);
  edit_combat_preferences(editor, name);
  combat_saved = PRF_FLAGGED(player, PRF_SWEEPING_STRIKE) && PRF_FLAGGED(player, PRF_AUTOBLAST) &&
                 BLASTING(player) && !PRF_FLAGGED(editor->character, PRF_SWEEPING_STRIKE) &&
                 !PRF_FLAGGED(editor->character, PRF_AUTOBLAST) &&
                 saved_combat_preferences_match(name, true);
  remove_all_perks(player);
  SET_FEAT(player, FEAT_ELDRITCH_BLAST, 0);
  char_to_room(player, 1);
  edit_combat_preferences(&target, CuMutableString(""));
  char_from_room(player);
  combat_self = !PRF_FLAGGED(player, PRF_SWEEPING_STRIKE) && !PRF_FLAGGED(player, PRF_AUTOBLAST) &&
                !BLASTING(player) && saved_combat_preferences_match(name, false);

  /* The player can leave before the implementor confirms the edit. */
  edit_player_page_length(&staff, name);
  editor->next = NULL;
  character_list = saved_characters;
  free_char(player);
  prefedit_parse(editor, CuMutableString("y"));
  departed = editor->olc == NULL && defect_output_has(&staff, "no longer available") &&
             saved_player_preferences_match(name, 55);

  descriptor_list = saved_descriptors;
  player_table = saved_table;
  top_of_p_table = saved_top;
  if (target.large_outbuf)
  {
    free(target.large_outbuf->text);
    free(target.large_outbuf);
    buf_largecount--;
  }
  ProtocolDestroy(target.pProtocol);
  end_defect_fixture(&staff);
  unlink(filename);
  CuAssertIntEquals(tc, 0, leave_player_fixture(directory, temporary_directory));
  CuAssertTrue(tc, protocols_local);
  CuAssertTrue(tc, protected_flags);
  CuAssertTrue(tc, protected_length);
  CuAssertTrue(tc, cancelled);
  CuAssertTrue(tc, rolled_back);
  CuAssertTrue(tc, retried);
  CuAssertTrue(tc, retained_blast);
  CuAssertTrue(tc, pk_disabled);
  CuAssertTrue(tc, pvp_rollback);
  CuAssertTrue(tc, pvp_locked);
  CuAssertTrue(tc, target_demoted);
  CuAssertTrue(tc, editor_demoted);
  CuAssertTrue(tc, combat_refused);
  CuAssertTrue(tc, combat_saved);
  CuAssertTrue(tc, combat_self);
  CuAssertTrue(tc, departed);
}

/* Both automap commands and prompt choices must describe the settings that will apply. */
void Test_gameplay_screen_reader_mode_is_named_when_it_hides_the_prompt(CuTest *tc)
{
  struct defect_fixture f;
  struct char_data *ch = &f.game.actor;
  const char *commands[] = {"prompt",  "prompt all", "prompt auto", "toggle", "toggle automap on",
                            "automap", "prompt none"};
  bool created_commands = complete_cmd_info == NULL;
  bool notices = true, maps = true, disabled = true;
  int saved_map = CONFIG_MAP;
  size_t i, mode;

  begin_defect_fixture(&f);
  if (created_commands)
    create_command_list();
  CONFIG_MAP = MAP_ON;
  for (mode = 0; mode < 2; mode++)
  {
    if (mode)
      SET_BIT_AR(PRF_FLAGS(ch), PRF_SCREEN_READER);
    for (i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
    {
      reset_defect_output(&f);
      command_interpreter(ch, CuMutableString(commands[i]));
      if (mode)
        notices = notices && defect_output_has(&f, "screenreader off") &&
                  defect_output_has(&f, "settings");
      else
        notices = notices && !defect_output_has(&f, "screenreader off");
      if (!strcmp(commands[i], "toggle automap on"))
        maps = maps && defect_output_has(&f, "Automap enabled") && PRF_FLAGGED(ch, PRF_AUTOMAP) &&
               should_show_automap(ch) == !mode;
    }
    REMOVE_BIT_AR(PRF_FLAGS(ch), PRF_SCREEN_READER);
    disabled = disabled && !should_show_automap(ch) && is_prompt_empty(ch);
  }
  CONFIG_MAP = saved_map;
  if (created_commands)
    free_command_list();
  end_defect_fixture(&f);
  CuAssertTrue(tc, notices);
  CuAssertTrue(tc, maps);
  CuAssertTrue(tc, disabled);
}

/** A strdup'd object that extract_obj() can free. */
static struct obj_data *defect_object(const char *name, int type)
{
  struct obj_data *obj = create_obj();

  obj->name = strdup(name);
  obj->short_description = strdup(name);
  obj->description = strdup(name);
  GET_OBJ_TYPE(obj) = type;
  GET_OBJ_BOUND_ID(obj) = NOBODY;
  return obj;
}

/* An activated item cast its spell at level 0; it casts at the level set in OLC. */
void Test_activate_casts_at_the_item_spell_level(CuTest *tc)
{
  struct defect_fixture f;
  struct obj_data *amulet;
  struct affected_type *af;
  int duration = -1;

  begin_defect_fixture(&f);
  amulet = defect_object("amulet", ITEM_WORN);
  amulet->activate_spell[ACT_SPELL_LEVEL] = 10;
  amulet->activate_spell[ACT_SPELL_SPELLNUM] = SPELL_SENSE_LIFE;
  amulet->activate_spell[ACT_SPELL_MAX_USES] = 2;
  amulet->activate_spell[ACT_SPELL_CURRENT_USES] = 2;
  equip_char(&f.game.actor, amulet, WEAR_NECK_1);
  do_activate(&f.game.actor, " 'sense life'", 0, 0);
  for (af = f.game.actor.affected; af != NULL; af = af->next)
    if (af->spell == SPELL_SENSE_LIFE)
      duration = af->duration;
  extract_obj(unequip_char(&f.game.actor, WEAR_NECK_1));
  end_defect_fixture(&f);

  /* Sense life lasts 25 per caster level. */
  CuAssertIntEquals(tc, 250, duration);
}

/* skill_check() returns 0 on a failure, never a negative number, so the Use Magic Device and
 * Spellcraft gates in do_use never failed. A warrior with no ranks and a caster's weak charisma
 * cannot use a wizard's wand or read a wizard's scroll; ranks in Use Magic Device work the wand, and
 * a wizard reads the scroll. */
void Test_use_checks_magic_device_before_class_magic(CuTest *tc)
{
  struct defect_fixture f;
  struct char_data *ch;
  struct obj_data *wand, *scroll;
  bool wand_refused, wand_used_with_ranks, scroll_refused, scroll_read_by_wizard;

  begin_defect_fixture(&f);
  ch = &f.game.actor;
  ch->real_abils.cha = ch->aff_abils.cha = 1;
  ch->real_abils.intel = ch->aff_abils.intel = 1;
  wand = defect_object("wand", ITEM_WAND);
  GET_OBJ_VAL(wand, 0) = 5;
  GET_OBJ_VAL(wand, 1) = 5;
  GET_OBJ_VAL(wand, 2) = 5;
  GET_OBJ_VAL(wand, 3) = SPELL_MAGE_ARMOR;
  equip_char(ch, wand, WEAR_HOLD_1);
  scroll = defect_object("scroll", ITEM_SCROLL);
  GET_OBJ_VAL(scroll, 0) = 5;
  GET_OBJ_VAL(scroll, 1) = SPELL_MAGE_ARMOR;
  GET_OBJ_VAL(scroll, 2) = -1;
  GET_OBJ_VAL(scroll, 3) = -1;
  obj_to_char(scroll, ch);

  do_use(ch, "wand", 0, SCMD_USE);
  wand_refused = defect_output_has(&f, "You must be able to use arcane magic to use this wand.");
  reset_defect_output(&f);
  do_use(ch, "scroll", 0, SCMD_RECITE);
  scroll_refused = defect_output_has(&f, "You are unable to decipher the magical writings!");

  reset_defect_output(&f);
  SET_ABILITY(ch, ABILITY_USE_MAGIC_DEVICE, 40);
  do_use(ch, "wand", 0, SCMD_USE);
  wand_used_with_ranks = !defect_output_has(&f, "You must be able to use arcane magic");
  SET_ABILITY(ch, ABILITY_USE_MAGIC_DEVICE, 0);
  reset_defect_output(&f);
  CLASS_LEVEL(ch, CLASS_WIZARD) = 10;
  do_use(ch, "scroll", 0, SCMD_RECITE);
  scroll_read_by_wizard = !defect_output_has(&f, "unable to decipher");

  if (GET_EQ(ch, WEAR_HOLD_1) != NULL)
    extract_obj(unequip_char(ch, WEAR_HOLD_1));
  while (ch->carrying != NULL)
    extract_obj(ch->carrying);
  end_defect_fixture(&f);

  CuAssertTrue(tc, wand_refused);
  CuAssertTrue(tc, scroll_refused);
  CuAssertTrue(tc, wand_used_with_ranks);
  CuAssertTrue(tc, scroll_read_by_wizard);
}

/* Handle animal set a DC past any roll for an animal at or above the handler's level and then
 * overwrote it, so any animal could be tamed. */
void Test_handle_animal_fails_for_an_animal_at_the_handler_level(CuTest *tc)
{
  struct defect_fixture f;
  struct char_data *ch, *animal;
  bool refused, charmed;

  begin_defect_fixture(&f);
  domain_event_runtime_shutdown();
  event_free_all();
  event_init();
  ch = &f.game.actor;
  animal = &f.game.victim;
  GET_LEVEL(ch) = 10;
  SET_ABILITY(ch, ABILITY_HANDLE_ANIMAL, 60);
  GET_HIT(ch) = GET_MAX_HIT(ch) = 100000;
  GET_REAL_RACE(animal) = RACE_TYPE_ANIMAL;
  GET_LEVEL(animal) = 10;
  animal->player.name = CuMutableString("wolf");
  GET_ATTACK_QUEUE(ch) = create_attack_queue();
  GET_ATTACK_QUEUE(animal) = create_attack_queue();
  CuAssertIntEquals(tc, DOMAIN_EVENT_OK, domain_event_runtime_init());

  do_handleanimal(ch, "wolf", 0, 0);
  refused = defect_output_has(&f, "You failed to properly train the animal");
  charmed = AFF_FLAGGED(animal, AFF_CHARM) || animal->master == ch;

  stop_fighting(ch);
  stop_fighting(animal);
  domain_event_runtime_shutdown();
  event_free_all();
  free_attack_queue(GET_ATTACK_QUEUE(ch));
  free_attack_queue(GET_ATTACK_QUEUE(animal));
  GET_ATTACK_QUEUE(ch) = GET_ATTACK_QUEUE(animal) = NULL;
  if (ch->events != NULL)
    free_list(ch->events);
  if (animal->events != NULL)
    free_list(animal->events);
  ch->events = animal->events = NULL;
  end_defect_fixture(&f);

  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, !charmed);
}

/* Curse of despair built its lesser -1 to hit for a successful save and returned before applying
 * it. The victim here saves on anything but a natural 1. */
void Test_curse_of_despair_applies_its_lesser_curse_on_a_save(CuTest *tc)
{
  struct defect_fixture f;
  struct char_data *victim;
  struct affected_type *af;
  bool lesser = FALSE;
  int attempt;

  begin_defect_fixture(&f);
  victim = &f.game.victim;
  GET_REAL_SAVE(victim, SAVING_WILL) = 200;
  affect_total(victim);
  for (attempt = 0; attempt < 20 && !lesser; attempt++)
  {
    mag_affects(10, &f.game.actor, victim, NULL, WARLOCK_CURSE_OF_DESPAIR, SAVING_WILL, CAST_INNATE,
                0);
    for (af = victim->affected; af != NULL; af = af->next)
      if (af->spell == WARLOCK_CURSE_OF_DESPAIR && af->location == APPLY_HITROLL &&
          af->modifier == -1)
        lesser = TRUE;
  }
  end_defect_fixture(&f);

  CuAssertTrue(tc, lesser);
}

/* Cockatrice poison and weird always printed their stun messages, even on a victim that cannot be
 * stunned. */
void Test_weird_and_cockatrice_poison_name_a_stun_only_when_they_stun(CuTest *tc)
{
  struct defect_fixture f;
  struct char_data *victim;
  bool weird_withers, weird_stun_named, poison_sickens, poison_stun_named, stunned;

  begin_defect_fixture(&f);
  victim = &f.game.victim;
  SET_BIT_AR(MOB_FLAGS(victim), MOB_NOPARALYZE);
  GET_REAL_SAVE(victim, SAVING_FORT) = -200;
  affect_total(victim);

  mag_affects(10, &f.game.actor, victim, NULL, SPELL_WEIRD, SAVING_WILL, CAST_SPELL, 0);
  weird_withers = defect_output_has(&f, "strength is withered");
  weird_stun_named = defect_output_has(&f, "stunned by a terrible WEIRD");
  reset_defect_output(&f);
  mag_affects(10, &f.game.actor, victim, NULL, POISON_TYPE_COCKATRICE, SAVING_FORT, CAST_SPELL, 0);
  poison_sickens = defect_output_has(&f, "gets violently ill");
  poison_stun_named = defect_output_has(&f, "looks stunned");
  stunned = AFF_FLAGGED(victim, AFF_STUN);
  end_defect_fixture(&f);

  CuAssertTrue(tc, weird_withers);
  CuAssertTrue(tc, !weird_stun_named);
  CuAssertTrue(tc, poison_sickens);
  CuAssertTrue(tc, !poison_stun_named);
  CuAssertTrue(tc, !stunned);
}

/* A mob confused by a player kept the experience for its kill, the same as any mob; it goes to the
 * player who confused it when that player is in the room. */
void Test_confused_mob_kill_credits_the_player_who_confused_it(CuTest *tc)
{
  struct defect_fixture f;
  struct char_data *player, *confused, prey;
  int saved_max_exp_gain = CONFIG_MAX_EXP_GAIN, saved_multiplier = CONFIG_EXPERIENCE_MULTIPLIER;
  long start;
  bool credited, reported;

  begin_defect_fixture(&f);
  player = &f.game.actor;
  confused = &f.game.victim;
  GET_LEVEL(player) = 12;
  player->player_specials->saved.stage_info.current_stage = 1;
  initialize_test_npc(&prey, "confused prey", 0);
  GET_LEVEL(&prey) = 12;
  GET_EXP(&prey) = 60;
  confused->next_in_room = &prey;
  confused->confuser_idnum = GET_IDNUM(player);
  CONFIG_MAX_EXP_GAIN = 100000;
  CONFIG_EXPERIENCE_MULTIPLIER = 100;
  start = level_exp(player, GET_LEVEL(player));
  GET_EXP(player) = start;

  test_gain_kill_experience(confused, &prey);
  credited = GET_EXP(player) > start;
  reported = defect_output_has(&f, "You receive");

  CONFIG_MAX_EXP_GAIN = saved_max_exp_gain;
  CONFIG_EXPERIENCE_MULTIPLIER = saved_multiplier;
  confused->next_in_room = NULL;
  end_defect_fixture(&f);

  CuAssertTrue(tc, credited);
  CuAssertTrue(tc, reported);
}

/* The affects display showed the viewer's concussive onslaught rounds for the target's event. */
void Test_affects_show_the_target_concussive_onslaught_rounds(CuTest *tc)
{
  struct defect_fixture f;
  struct char_data *target;
  int saved_rounds = dummy_mob.concussive_onslaught_duration;
  bool shown;

  begin_defect_fixture(&f);
  event_free_all();
  CuAssertIntEquals(tc, 1, event_test_select_backend(EVENT_BACKEND_GAME_SCHEDULER));
  event_init();
  target = &f.game.victim;
  target->player_specials->concussive_onslaught_duration = 7;
  attach_mud_event(new_mud_event(eCONCUSSIVEONSLAUGHT, target, NULL), 60);

  perform_affects(&f.game.actor, target);
  shown = defect_output_has(&f, "Duration: 7 rounds");

  event_free_all();
  if (target->events != NULL)
    free_list(target->events);
  target->events = NULL;
  dummy_mob.concussive_onslaught_duration = saved_rounds;
  end_defect_fixture(&f);

  CuAssertTrue(tc, shown);
}

static struct char_data *begin_ki_strike_fixture(struct defect_fixture *f)
{
  struct char_data *ch = &f->game.actor;

  begin_defect_fixture(f);
  if (!IS_SET(weapon_list[WEAPON_TYPE_LONG_BOW].weaponFlags, WEAPON_FLAG_RANGED))
    load_weapons();
  GET_CLASS(ch) = CLASS_MONK;
  CLASS_LEVEL(ch, CLASS_WARRIOR) = 0;
  CLASS_LEVEL(ch, CLASS_MONK) = 10;
  return ch;
}

/* Compare the same attack with and without three ranks, so weapon, hand and
 * ability modifiers cannot mask one side of the Ki Strike bonus. */
static void check_ki_strike(CuTest *tc, struct defect_fixture *f, int attack_type, int expected)
{
  struct char_data *ch = &f->game.actor, *victim = &f->game.victim;
  int attack, damage;

  SET_FEAT(ch, FEAT_KI_STRIKE, 0);
  attack = compute_attack_bonus(ch, victim, attack_type);
  damage = compute_damage_bonus(ch, victim, NULL, TYPE_HIT, 0, MODE_NORMAL_HIT, attack_type);
  SET_FEAT(ch, FEAT_KI_STRIKE, 3);
  CuAssertIntEquals_Msg(tc, "attack", attack + expected,
                        compute_attack_bonus(ch, victim, attack_type));
  CuAssertIntEquals_Msg(
      tc, "damage", damage + expected,
      compute_damage_bonus(ch, victim, NULL, TYPE_HIT, 0, MODE_NORMAL_HIT, attack_type));
}

void Test_ki_strike_uses_only_the_attacking_hand(CuTest *tc)
{
  struct defect_fixture f;
  struct char_data *ch;
  struct obj_data kama = {0}, sword = {0};
  struct obj_special_ability focus = {.ability = WEAPON_SPECAB_KI_FOCUS};

  ch = begin_ki_strike_fixture(&f);
  GET_OBJ_TYPE(&kama) = GET_OBJ_TYPE(&sword) = ITEM_WEAPON;
  GET_OBJ_VAL(&kama, 0) = WEAPON_TYPE_KAMA;
  GET_OBJ_VAL(&sword, 0) = WEAPON_TYPE_LONG_SWORD;

  check_ki_strike(tc, &f, ATTACK_TYPE_PRIMARY, 3);
  GET_EQ(ch, WEAR_WIELD_1) = &kama;
  GET_EQ(ch, WEAR_WIELD_OFFHAND) = &sword;
  check_ki_strike(tc, &f, ATTACK_TYPE_PRIMARY, 0);
  check_ki_strike(tc, &f, ATTACK_TYPE_OFFHAND, 0);
  check_ki_strike(tc, &f, ATTACK_TYPE_UNARMED, 3);

  SET_BIT_AR(GET_OBJ_EXTRA(&sword), ITEM_KI_FOCUS);
  check_ki_strike(tc, &f, ATTACK_TYPE_OFFHAND, 3);
  check_ki_strike(tc, &f, ATTACK_TYPE_OFFHAND_SNEAK, 3);
  check_ki_strike(tc, &f, ATTACK_TYPE_PRIMARY, 0);
  check_ki_strike(tc, &f, ATTACK_TYPE_THIRD, 3);
  kama.special_abilities = &focus;
  check_ki_strike(tc, &f, ATTACK_TYPE_PRIMARY, 3);
  SET_BIT_AR(GET_OBJ_EXTRA(&kama), ITEM_KI_FOCUS);
  check_ki_strike(tc, &f, ATTACK_TYPE_PRIMARY, 3);

  GET_EQ(ch, WEAR_WIELD_1) = GET_EQ(ch, WEAR_WIELD_OFFHAND) = NULL;
  end_defect_fixture(&f);
}

void Test_ki_strike_excludes_other_attack_types(CuTest *tc)
{
  struct defect_fixture f;
  struct char_data *ch;
  struct obj_data dagger = {0}, bow = {0}, shield = {0};

  ch = begin_ki_strike_fixture(&f);
  check_ki_strike(tc, &f, ATTACK_TYPE_BOMB_TOSS, 0);
  check_ki_strike(tc, &f, ATTACK_TYPE_PSIONICS, 0);
  check_ki_strike(tc, &f, ATTACK_TYPE_ELDRITCH_BLAST, 0);
  check_ki_strike(tc, &f, ATTACK_TYPE_PRIMARY_EVO_BITE, 0);
  GET_EQ(ch, WEAR_SHIELD) = &shield;
  check_ki_strike(tc, &f, ATTACK_TYPE_OFFHAND, 0);
  GET_EQ(ch, WEAR_SHIELD) = NULL;

  GET_OBJ_TYPE(&dagger) = ITEM_WEAPON;
  GET_OBJ_BOUND_ID(&dagger) = NOBODY;
  GET_OBJ_VAL(&dagger, 0) = WEAPON_TYPE_DAGGER;
  SET_BIT_AR(GET_OBJ_EXTRA(&dagger), ITEM_KI_FOCUS);
  GET_EQ(ch, WEAR_WIELD_1) = &dagger;
  check_ki_strike(tc, &f, ATTACK_TYPE_PRIMARY, 3);
  CuAssertPtrEquals(tc, &dagger, get_wielded(ch, ATTACK_TYPE_THROWN));
  check_ki_strike(tc, &f, ATTACK_TYPE_THROWN, 0);
  GET_EQ(ch, WEAR_WIELD_1) = NULL;

  GET_OBJ_TYPE(&bow) = ITEM_WEAPON;
  GET_OBJ_VAL(&bow, 0) = WEAPON_TYPE_LONG_BOW;
  SET_BIT_AR(GET_OBJ_EXTRA(&bow), ITEM_KI_FOCUS);
  GET_EQ(ch, WEAR_WIELD_2H) = &bow;
  check_ki_strike(tc, &f, ATTACK_TYPE_RANGED, 0);
  check_ki_strike(tc, &f, ATTACK_TYPE_PRIMARY, 0);
  GET_EQ(ch, WEAR_WIELD_2H) = NULL;
  end_defect_fixture(&f);
}

/* Real hits use unarmed roll modifiers for a bite. A two-hander in the
 * equipment list must not turn the bite into a weapon strike either. */
void Test_ki_strike_distinguishes_bites_and_touches_from_strikes(CuTest *tc)
{
  struct defect_fixture f;
  struct char_data *ch, *victim = &f.game.victim;
  struct obj_data staff = {0};
  int bite_roll, bite_damage, touch_roll;

  ch = begin_ki_strike_fixture(&f);
  GET_OBJ_TYPE(&staff) = ITEM_WEAPON;
  GET_OBJ_VAL(&staff, 0) = WEAPON_TYPE_QUARTERSTAFF;
  GET_EQ(ch, WEAR_WIELD_2H) = &staff;
  check_ki_strike(tc, &f, ATTACK_TYPE_TWOHAND, 0);
  SET_BIT_AR(GET_OBJ_EXTRA(&staff), ITEM_KI_FOCUS);
  check_ki_strike(tc, &f, ATTACK_TYPE_TWOHAND, 3);

  SET_FEAT(ch, FEAT_KI_STRIKE, 0);
  ch->char_specials.perfect_kill_active = TRUE;
  bite_roll =
      test_compute_projectile_attack_bonus(ch, victim, NULL, NULL, ATTACK_TYPE_PRIMARY_EVO_BITE);
  bite_damage = compute_hit_damage(ch, victim, TYPE_BITE, 10, MODE_NORMAL_HIT, FALSE,
                                   ATTACK_TYPE_PRIMARY_EVO_BITE, DAM_PUNCTURE);
  circle_srandom(1234);
  touch_roll = attack_roll(ch, victim, ATTACK_TYPE_PRIMARY, TRUE, 1);
  SET_FEAT(ch, FEAT_KI_STRIKE, 3);
  CuAssertIntEquals(
      tc, bite_roll,
      test_compute_projectile_attack_bonus(ch, victim, NULL, NULL, ATTACK_TYPE_PRIMARY_EVO_BITE));
  CuAssertIntEquals(tc, bite_damage,
                    compute_hit_damage(ch, victim, TYPE_BITE, 10, MODE_NORMAL_HIT, FALSE,
                                       ATTACK_TYPE_PRIMARY_EVO_BITE, DAM_PUNCTURE));
  circle_srandom(1234);
  CuAssertIntEquals(tc, touch_roll, attack_roll(ch, victim, ATTACK_TYPE_PRIMARY, TRUE, 1));
  GET_EQ(ch, WEAR_WIELD_2H) = NULL;
  end_defect_fixture(&f);
}

void Test_ki_strike_breakdowns_show_the_applied_rank(CuTest *tc)
{
  struct defect_fixture f;
  struct char_data *ch;
  struct obj_data kama = {0};
  bool attack, damage, excluded;

  ch = begin_ki_strike_fixture(&f);
  SET_FEAT(ch, FEAT_KI_STRIKE, 3);
  do_attacks(ch, CuMutableString("primary"), 0, 0);
  attack = defect_output_has(&f, "3: Ki Strike");
  reset_defect_output(&f);
  do_damage(ch, CuMutableString("primary"), 0, 0);
  damage = defect_output_has(&f, "Ki Strike bonus: 3");
  reset_defect_output(&f);
  GET_OBJ_TYPE(&kama) = ITEM_WEAPON;
  GET_OBJ_VAL(&kama, 0) = WEAPON_TYPE_KAMA;
  GET_EQ(ch, WEAR_WIELD_1) = &kama;
  do_attacks(ch, CuMutableString("primary"), 0, 0);
  do_damage(ch, CuMutableString("primary"), 0, 0);
  excluded = !defect_output_has(&f, "Ki Strike");
  GET_EQ(ch, WEAR_WIELD_1) = NULL;
  end_defect_fixture(&f);

  CuAssertTrue(tc, attack);
  CuAssertTrue(tc, damage);
  CuAssertTrue(tc, excluded);
}

/* The favored enemy damage display showed ranger level / 5 + 2 and 4 for the epic feat, while the
 * damage adds ranger level / 3 + 2 and 6. */
void Test_favored_enemy_display_matches_its_damage(CuTest *tc)
{
  struct defect_fixture f;
  struct char_data *ranger, *enemy;
  bool level_bonus, epic_bonus;

  begin_defect_fixture(&f);
  ranger = &f.game.actor;
  enemy = &f.game.victim;
  CLASS_LEVEL(ranger, CLASS_RANGER) = 15;
  SET_FEAT(ranger, FEAT_EPIC_FAVORED_ENEMY, 1);
  GET_REAL_RACE(enemy) = RACE_TYPE_ANIMAL;
  GET_FAVORED_ENEMY(ranger, 0) = RACE_TYPE_ANIMAL;

  compute_damage_bonus(ranger, enemy, NULL, -1, 0, MODE_DISPLAY_PRIMARY, ATTACK_TYPE_PRIMARY);
  level_bonus = defect_output_has(&f, "Favored enemy bonus: 7");
  epic_bonus = defect_output_has(&f, "Epic favored enemy bonus: 6");
  end_defect_fixture(&f);

  CuAssertTrue(tc, level_bonus);
  CuAssertTrue(tc, epic_bonus);
}

/* increase_skill() raised a skill without its own case silently. */
void Test_increase_skill_announces_every_skill(CuTest *tc)
{
  struct defect_fixture f;
  int tries;
  bool raised = FALSE, announced;

  begin_defect_fixture(&f);
  SET_SKILL(&f.game.actor, SKILL_HEADBUTT, 50);
  for (tries = 0; tries < 10000 && !raised; tries++)
  {
    increase_skill(&f.game.actor, SKILL_HEADBUTT);
    raised = GET_SKILL(&f.game.actor, SKILL_HEADBUTT) != 50;
  }
  announced = defect_output_has(&f, "improve!");
  end_defect_fixture(&f);

  CuAssertTrue(tc, raised);
  CuAssertTrue(tc, announced);
}

/* A script's ? object token found an object only if it lay in the room and in the actor's
 * equipment, and then took the inventory match; it takes the first match of the room, the
 * equipment, and the inventory. */
void Test_script_object_token_names_a_carried_object(CuTest *tc)
{
  struct defect_fixture f;
  struct obj_data *gem;
  char text[] = "?gem glows.";
  bool named;

  begin_defect_fixture(&f);
  gem = defect_object("gem", ITEM_TREASURE);
  free(gem->short_description);
  gem->short_description = strdup("a violet gem");
  obj_to_char(gem, &f.game.actor);

  sub_write(text, &f.game.actor, FALSE, TO_CHAR);
  named = defect_output_has(&f, "violet gem glows.");

  extract_obj(gem);
  end_defect_fixture(&f);

  CuAssertTrue(tc, named);
}

/* The distant audio message read the same as the clear one, and the closest distance tier the same
 * as the next. */
void Test_spatial_audio_words_distant_and_immediate_sounds(CuTest *tc)
{
  struct spatial_context context;
  char clear[MAX_STRING_LENGTH], distant[MAX_STRING_LENGTH];

  memset(&context, 0, sizeof(context));
  context.source_description = "a wolf howling";
  context.direction = SPATIAL_DIR_NORTH;
  context.distance = 5.0;
  context.final_intensity = 0.9;
  CuAssertIntEquals(tc, SPATIAL_SUCCESS,
                    audio_system.stimulus->generate_base_message(&context, clear, sizeof(clear)));
  context.final_intensity = 0.6;
  CuAssertIntEquals(
      tc, SPATIAL_SUCCESS,
      audio_system.stimulus->generate_base_message(&context, distant, sizeof(distant)));

  CuAssertStrEquals(tc, "You hear a wolf howling from the distant north.", clear);
  CuAssertStrEquals(tc, "You hear a wolf howling in the distance, from the distant north.",
                    distant);
  CuAssertStrEquals(tc, "the immediate north", spatial_direction_to_string(SPATIAL_DIR_NORTH, 0.5));
  CuAssertStrEquals(tc, "the north", spatial_direction_to_string(SPATIAL_DIR_NORTH, 2.0));
}

/* A sheathed weapon can be extracted on its own: a deleted prototype or a
 * timer takes it while only the sheath's slot points at it. It leaves the
 * slot, so the sheath's extraction does not follow it into freed memory.
 * Before, the slot kept the address. */
void Test_gameplay_sheathed_weapon_extracted_alone_leaves_its_slot(CuTest *tc)
{
  struct gameplay_fixture f;
  struct obj_data *saved_objects = object_list;
  struct obj_data *sheath, *blade, *shield;
  bool sheathed, left;

  begin_gameplay_fixture(&f);
  sheath = attack_test_object("a sheath", ITEM_ARMOR, 0);
  SET_BIT_AR(GET_OBJ_WEAR(sheath), ITEM_WEAR_SHEATH);
  blade = attack_test_object("a blade", ITEM_WEAPON, WEAPON_TYPE_LONG_SWORD);
  shield = attack_test_object("a shield", ITEM_ARMOR, 0);
  SET_BIT_AR(GET_OBJ_WEAR(shield), ITEM_WEAR_SHIELD);
  equip_char(&f.actor, sheath, WEAR_SHEATH);
  equip_char(&f.actor, blade, WEAR_WIELD_1);
  equip_char(&f.actor, shield, WEAR_SHIELD);
  do_sheath(&f.actor, "", 0, 0);
  sheathed = sheath->sheath_primary == blade && sheath->sheath_secondary == shield &&
             GET_EQ(&f.actor, WEAR_WIELD_1) == NULL && GET_EQ(&f.actor, WEAR_SHIELD) == NULL;

  extract_obj(blade);
  left = sheath->sheath_primary == NULL && sheath->sheath_secondary == shield;

  /* The sheath's extraction takes the shield. */
  extract_obj(unequip_char(&f.actor, WEAR_SHEATH));
  end_gameplay_fixture(&f);
  CuAssertTrue(tc, sheathed);
  CuAssertTrue(tc, left);
  CuAssertPtrEquals(tc, saved_objects, object_list);
}

/* Deleting a sheath's prototype hands its weapons to the wearer, as it hands
 * a container's contents over, and the walk over the instances does not
 * resume on a weapon the sheath took with it. Before, the weapons were
 * destroyed with the sheath, and the walk read the freed weapon created just
 * before the sheath, its next in object_list. */
void Test_gameplay_object_delete_hands_a_sheaths_weapons_to_its_wearer(CuTest *tc)
{
  struct gameplay_fixture f;
  struct object_table_fixture t;
  struct obj_data *saved_objects = object_list;
  struct obj_data *sheath, *blade, *off, *obj;
  bool sheathed, deleted, handed, renumbered;
  int carried = 0;

  begin_gameplay_fixture(&f);
  begin_object_table(&t, 2);
  obj_proto[0].short_description = strdup("a sheath");
  SET_BIT_AR(GET_OBJ_WEAR(&obj_proto[0]), ITEM_WEAR_SHEATH);
  obj_proto[1].short_description = strdup("a dagger");
  GET_OBJ_TYPE(&obj_proto[1]) = ITEM_WEAPON;
  GET_OBJ_VAL(&obj_proto[1], 0) = WEAPON_TYPE_DAGGER;

  /* The weapons come before the sheath: object_list is prepended, so the
   * sheath's next is the off-hand dagger. */
  blade = read_object(1, REAL);
  off = read_object(1, REAL);
  sheath = read_object(0, REAL);
  equip_char(&f.actor, sheath, WEAR_SHEATH);
  equip_char(&f.actor, blade, WEAR_WIELD_1);
  equip_char(&f.actor, off, WEAR_WIELD_OFFHAND);
  do_sheath(&f.actor, "", 0, 0);
  sheathed = sheath->next == off && sheath->sheath_primary == blade &&
             sheath->sheath_secondary == off && f.actor.carrying == NULL;

  deleted = delete_object(0) == 0;
  for (obj = f.actor.carrying; obj != NULL; obj = obj->next_content)
    carried++;
  handed = carried == 2 && blade->carried_by == &f.actor && off->carried_by == &f.actor &&
           blade->sheathed_in == NULL && off->sheathed_in == NULL &&
           GET_EQ(&f.actor, WEAR_SHEATH) == NULL;
  renumbered = GET_OBJ_RNUM(blade) == 0 && GET_OBJ_RNUM(off) == 0 && obj_index[0].number == 2 &&
               (get_obj_num(0) == blade || get_obj_num(0) == off);

  while (f.actor.carrying != NULL)
    extract_obj(f.actor.carrying);
  end_object_table(&t);
  end_gameplay_fixture(&f);
  CuAssertTrue(tc, sheathed);
  CuAssertTrue(tc, deleted);
  CuAssertTrue(tc, handed);
  CuAssertTrue(tc, renumbered);
  CuAssertPtrEquals(tc, saved_objects, object_list);
}

void Test_gameplay_heal_mount_dragonrider_and_paladin(CuTest *tc)
{
  struct restoration_command_fixture f;
  struct char_data *ch, *mount, other;
  struct mud_event_data *recovery;
  int i, healed, remaining, paladin_healed;
  bool rejected, last_point, recovery_scheduled, recovered;

  begin_restoration_command_fixture(tc, &f, LUMINARI_IO_DRIVER_SELECT);
  if (spell_info[SPELL_ARMOR].name == NULL || spell_info[SPELL_ARMOR].name == unused_spellname)
    mag_assign_spells();
  if (class_list[CLASS_DRAGONRIDER].name == NULL)
    load_class_list();
  ch = &f.game.actor;
  mount = &f.game.victim;
  GET_MOB_RNUM(mount) = 0;
  SET_BIT_AR(AFF_FLAGS(mount), AFF_CHARM);
  mount->master = ch;
  f.game.mobile_index[0].vnum = MOB_PALADIN_MOUNT;
  call_magic(ch, mount, NULL, SPELL_HEAL_MOUNT, 0, 10, CAST_SPELL);
  paladin_healed = GET_HIT(mount) - 100;
  rejected = char_has_mud_event(ch, eDRAGOONPOINTS) == NULL;
  mount->master = NULL;
  rejected &= !call_magic(ch, mount, NULL, SPELL_HEAL_MOUNT, 0, 10, CAST_SPELL);

  GET_CLASS(ch) = CLASS_DRAGONRIDER;
  CLASS_LEVEL(ch, CLASS_PALADIN) = 0;
  CLASS_LEVEL(ch, CLASS_DRAGONRIDER) = 7;
  SET_FEAT(ch, FEAT_DRAGOON_POINTS, 1);
  f.game.mobile_index[0].vnum = PET_DRAGON_MOUNT_FIRST;
  GET_HIT(mount) = 100;
  mount->master = ch;
  SET_BIT_AR(MOB_FLAGS(mount), MOB_C_DRAGON);
  rejected &= !call_magic(ch, mount, NULL, SPELL_HEAL_MOUNT, 0, 10, CAST_SPELL);
  SET_FEAT(ch, FEAT_SKILLED_RIDER, 1);
  initialize_test_npc(&other, "other owner", 0);
  mount->master = &other;
  rejected &= !call_magic(ch, mount, NULL, SPELL_HEAL_MOUNT, 0, 10, CAST_SPELL);
  mount->master = ch;
  REMOVE_BIT_AR(AFF_FLAGS(mount), AFF_CHARM);
  rejected &= !call_magic(ch, mount, NULL, SPELL_HEAL_MOUNT, 0, 10, CAST_SPELL);
  SET_BIT_AR(AFF_FLAGS(mount), AFF_CHARM);
  REMOVE_BIT_AR(MOB_FLAGS(mount), MOB_C_DRAGON);
  rejected &= !call_magic(ch, mount, NULL, SPELL_HEAL_MOUNT, 0, 10, CAST_SPELL);
  SET_BIT_AR(MOB_FLAGS(mount), MOB_C_DRAGON);
  SET_BIT_AR(MOB_FLAGS(mount), MOB_NOTDEADYET);
  rejected &= !call_magic(ch, mount, NULL, SPELL_HEAL_MOUNT, 0, 10, CAST_SPELL);
  REMOVE_BIT_AR(MOB_FLAGS(mount), MOB_NOTDEADYET);
  IN_ROOM(mount) = 1;
  rejected &= !call_magic(ch, mount, NULL, SPELL_HEAL_MOUNT, 0, 10, CAST_SPELL);
  IN_ROOM(mount) = 0;
  rejected &= !call_magic(ch, mount, NULL, SPELL_HEAL_MOUNT, 0, 10, CAST_WAND);
  rejected &= GET_HIT(mount) == 100 && daily_uses_remaining(ch, FEAT_DRAGOON_POINTS) == 7;

  mount->player.name = CuMutableString("dragon");
  do_gen_cast(ch, " 'heal mount' dragon", 0, SCMD_CAST_SPELL);
  for (i = 0; i < 20 * PASSES_PER_SEC && GET_HIT(mount) == 100; i++)
  {
    pulse++;
    event_test_advance();
  }
  healed = GET_HIT(mount) - 100;
  remaining = daily_uses_remaining(ch, FEAT_DRAGOON_POINTS);
  recovery = char_has_mud_event(ch, eDRAGOONPOINTS);
  recovery_scheduled = recovery && mud_event_remaining(recovery) == 257L * PASSES_PER_SEC;
  pulse++;
  event_test_advance();
  for (i = 0; i < 5; i++)
    start_daily_use_cooldown(ch, FEAT_DRAGOON_POINTS);
  mount_char(ch, mount);
  GET_HIT(mount) = 100;
  last_point = call_magic(ch, mount, NULL, SPELL_HEAL_MOUNT, 0, 10, CAST_SPELL) &&
               GET_HIT(mount) == 190 && daily_uses_remaining(ch, FEAT_DRAGOON_POINTS) == 0;
  rejected &= !call_magic(ch, mount, NULL, SPELL_HEAL_MOUNT, 0, 10, CAST_SPELL);
  rejected &= GET_HIT(mount) == 190;
  dismount_char(ch);
  for (i = 1; i < 257 * PASSES_PER_SEC; i++)
  {
    pulse++;
    event_test_advance();
  }
  recovered = daily_uses_remaining(ch, FEAT_DRAGOON_POINTS) == 1;
  mount->master = NULL;
  end_restoration_command_fixture(&f);

  CuAssertTrue(tc, paladin_healed > 0);
  CuAssertIntEquals(tc, 90, healed);
  CuAssertIntEquals(tc, 6, remaining);
  CuAssertTrue(tc, recovery_scheduled);
  CuAssertTrue(tc, recovered);
  CuAssertTrue(tc, last_point);
  CuAssertTrue(tc, rejected);
}

void Test_gameplay_self_only_spells_cast_on_the_caster(CuTest *tc)
{
  static const struct
  {
    int spellnum;
    int class_num;
  } cases[] = {{SPELL_NATURES_BLESSING, CLASS_RANGER},
               {SPELL_DARK_WRATH, CLASS_BLACKGUARD},
               {SPELL_UNHOLY_AURA, CLASS_BLACKGUARD},
               {SPELL_CAMOUFLAGE, CLASS_WIZARD}};
  static const char *const targets[] = {"", " self", " ally"};
  struct restoration_command_fixture f;
  struct char_data *ch = &f.game.actor;
  char command[MAX_INPUT_LENGTH], output[MAX_STRING_LENGTH];
  int saved_arcane_prep = CONFIG_ARCANE_PREP_TIME, saved_divine_prep = CONFIG_DIVINE_PREP_TIME;
  int spellnum, tick;
  size_t i, j;
  bool affected, prepared, on_self;

  for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
  {
    for (j = 0; j < sizeof(targets) / sizeof(targets[0]); j++)
    {
      begin_restoration_command_fixture(tc, &f, LUMINARI_IO_DRIVER_SELECT);
      if (spell_info[SPELL_ARMOR].name == NULL || spell_info[SPELL_ARMOR].name == unused_spellname)
        mag_assign_spells();
      if (class_list[CLASS_WIZARD].name == NULL)
        load_class_list();
      spellnum = cases[i].spellnum;
      if (spell_info[spellnum].min_level[cases[i].class_num] >= LVL_IMMORT)
        init_spell_levels();
      on_self = strcmp(targets[j], " ally") != 0;
      CONFIG_ARCANE_PREP_TIME = CONFIG_DIVINE_PREP_TIME = 1;
      GET_LEVEL(ch) = 20;
      GET_CLASS(ch) = cases[i].class_num;
      CLASS_LEVEL(ch, CLASS_PALADIN) = 0;
      CLASS_LEVEL(ch, cases[i].class_num) = 20;
      ch->real_abils.intel = ch->aff_abils.intel = 25;
      ch->real_abils.wis = ch->aff_abils.wis = 25;
      ch->real_abils.cha = ch->aff_abils.cha = 25;
      SET_SKILL(ch, spellnum, 99);
      collection_add(ch, cases[i].class_num, spellnum, METAMAGIC_NONE, 0, 0);

      snprintf(command, sizeof(command), "cast '%s'%s", spell_info[spellnum].name, targets[j]);
      command_interpreter(ch, command);
      for (tick = 0; tick < 20 * PASSES_PER_SEC && IS_CASTING(ch); tick++)
      {
        pulse++;
        event_test_advance();
      }
      affected = affected_by_spell(ch, spellnum);
      prepared = is_spell_in_collection(ch, cases[i].class_num, spellnum, METAMAGIC_NONE);
      snprintf(output, sizeof(output), "%s: %s", spell_info[spellnum].name, f.descriptor.output);

      while (ch->affected != NULL)
        affect_remove(ch, ch->affected);
      clear_collection_by_class(ch, cases[i].class_num);
      clear_prep_queue_by_class(ch, cases[i].class_num);
      CONFIG_ARCANE_PREP_TIME = saved_arcane_prep;
      CONFIG_DIVINE_PREP_TIME = saved_divine_prep;
      end_restoration_command_fixture(&f);

      CuAssert(tc, output, affected == on_self);
      CuAssert(tc, output, prepared == !on_self);
      if (!on_self)
        CuAssert(tc, output, strstr(output, "You can only cast this spell upon yourself!") != NULL);
    }
  }
}
