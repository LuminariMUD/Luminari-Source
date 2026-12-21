#include "CuTest.h"

#include "conf.h"
#include "../../src/core/sysdep.h"
#include "../../src/core/structs.h"
#include "../../src/core/utils.h"
#include "../../src/player/account.h"
#include "../../src/act/act.h"
#include "../../src/character/race.h"
#include "../../src/core/comm.h"
#include "../../src/core/db.h"
#include "../../src/core/handler.h"
#include "../../src/core/interpreter.h"
#include "../../src/database/mysql.h"
#include "../../src/wilderness/wilderness.h"
#include "../../src/net/protocol.h"
#include "../../src/database/db_init.h"
#include "../../src/core/mudlim.h"
#include "../../src/events/mud_event.h"
#include "../../src/events/domain_event_world.h"
#include "../../src/config/pet_vnums.h"
#include "../../src/combat/spec_abilities.h"
#include "../../src/magic/spells.h"
#include "../../src/dgscript/dg_event.h"
#include "../../src/events/event_runtime.h"
#include "../../src/events/periodic_owners.h"
#include "../../src/events/point_update_periodic.h"

#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <string.h>
#include "../../src/obj/objsave.h"
#include "../../src/comms/new_mail.h"

extern int objsave_save_obj_record_db_pet(struct obj_data *obj, struct char_data *pet,
                                          struct char_data *owner, long int pet_idnum, int locate);
extern obj_save_data *objsave_parse_objects_db_sheath(char *name, long int sheath_idnum,
                                                      int sheath_slot, struct obj_data *sheath);

static int query_single_int(MYSQL *connection, const char *query, int fallback);
static char *filled_string(char letter, size_t length);

void Test_restored_pet_keeps_prototype_target_keywords(CuTest *tc)
{
  char *keywords;

  keywords = build_pet_keyword_list_for_test("Bones", "mummy undead monster summoned figure");
  CuAssertPtrNotNull(tc, keywords);
  CuAssertTrue(tc, isname("Bones", keywords));
  CuAssertTrue(tc, isname("mummy", keywords));
  CuAssertTrue(tc, isname("undead", keywords));
  free(keywords);
}

struct pet_save_fixture
{
  struct char_data owner;
  struct player_special_data owner_specials;
  struct char_data first_pet;
  struct char_data second_pet;
  struct descriptor_data descriptor;
  struct follow_type first_follower;
  struct follow_type second_follower;
  struct obj_data equipped_object;
  struct obj_data inventory_object;
  struct obj_data contained_object;
  struct affected_type timed_affect;
};

static void free_test_affects(struct char_data *ch)
{
  struct affected_type *affect;

  while (ch->affected)
  {
    affect = ch->affected;
    ch->affected = affect->next;
    free(affect);
  }
}

static MYSQL *open_test_database(void)
{
  const char *host;
  const char *user;
  const char *password;
  const char *database;
  const char *port_text;
  my_bool reconnect = 1;
  MYSQL *connection;
  unsigned int port_value;

  host = getenv("LUMINARI_TEST_MYSQL_HOST");
  user = getenv("LUMINARI_TEST_MYSQL_USER");
  password = getenv("LUMINARI_TEST_MYSQL_PASSWORD");
  database = getenv("LUMINARI_TEST_MYSQL_DATABASE");
  port_text = getenv("LUMINARI_TEST_MYSQL_PORT");
  port_value = port_text != NULL ? (unsigned int)strtoul(port_text, NULL, 10) : 3306;

  if (host == NULL || user == NULL || password == NULL || database == NULL)
    return NULL;

  connection = mysql_init(NULL);
  if (connection == NULL)
    return NULL;

  /* As the server's own connections are made. */
  mysql_options(connection, MYSQL_OPT_RECONNECT, (const char *)&reconnect);
  if (mysql_real_connect(connection, host, user, password, database, port_value, NULL, 0) == NULL)
  {
    mysql_close(connection);
    return NULL;
  }

  return connection;
}

static void check_restored_object_registries(CuTest *tc, bool database)
{
  const char records[] = "#91001\nFlag: 0 0 0 0\nVals: 0 0\n"
                         "#91002\nFlag: 0 4096 0 0\nType: 14\nVals: 0 1\n";
  struct obj_data prototypes[2];
  struct index_data indexes[2] = {0};
  struct zone_data zone = {0};
  struct zone_data *saved_zones = zone_table;
  zone_rnum saved_top_zone = top_of_zone_table;
  struct obj_data *saved_proto = obj_proto;
  struct index_data *saved_index = obj_index;
  struct obj_data *saved_objects = object_list;
  obj_rnum saved_top = top_of_objt;
  unsigned long saved_pulse = pulse;
  MYSQL *saved_conn = conn;
  MYSQL *connection = NULL;
  obj_save_data *loaded;
  obj_save_data *entry;
  FILE *fixture = NULL;
  char escaped[sizeof(records) * 2 + 1];
  char query[sizeof(escaped) + 128];
  bool removed = false;
  bool added = false;
  bool valid;
  int count = 0;
  int i;

  if (database)
  {
    connection = open_test_database();
    if (connection == NULL)
    {
      CuFail(tc, "could not connect to the explicitly configured test database");
      return;
    }
    if (mysql_query(connection, "CREATE TEMPORARY TABLE house_data (vnum INT, "
                                "serialized_obj TEXT, idnum INT, creation_date INT)") != 0)
    {
      mysql_close(connection);
      CuFail(tc, "could not create isolated house object fixture");
      return;
    }
    mysql_real_escape_string(connection, escaped, records, strlen(records));
    snprintf(query, sizeof(query), "INSERT INTO house_data VALUES (900, '%s', 1, 1)", escaped);
    if (mysql_query(connection, query) != 0)
    {
      mysql_close(connection);
      CuFail(tc, "could not seed isolated house object fixture");
      return;
    }
    conn = connection;
  }
  else
  {
    fixture = tmpfile();
    if (fixture == NULL)
    {
      CuFail(tc, "could not create saved object fixture");
      return;
    }
    fputs(records, fixture);
    CuAssertTrue(tc, rewind_stream(fixture));
  }

  event_free_all();
  periodic_owners_reset_for_test();
  autoproc_registry_reset_for_test();
  point_update_periodic_reset_for_test();
  object_list = NULL;
  for (i = 0; i < 2; i++)
  {
    clear_object(&prototypes[i]);
    prototypes[i].item_number = i;
    prototypes[i].name = CuMutableString("registry fixture");
    prototypes[i].short_description = CuMutableString("a registry fixture");
    prototypes[i].description = CuMutableString("A registry fixture is here.");
    indexes[i].vnum = 91001 + i;
  }
  SET_BIT_AR(GET_OBJ_EXTRA(&prototypes[0]), ITEM_AUTOPROC);
  GET_OBJ_TYPE(&prototypes[0]) = ITEM_MISSILE;
  GET_OBJ_VAL(&prototypes[0], 1) = 1;
  obj_proto = prototypes;
  obj_index = indexes;
  top_of_objt = 1;
  zone.number = 910;
  zone.bot = 91000;
  zone.top = 91099;
  zone_table = &zone;
  top_of_zone_table = 0;
  periodic_owners_select_for_test(true, false);
  point_update_periodic_select_for_test(true);
  event_test_select_backend(EVENT_BACKEND_GAME_SCHEDULER);
  pulse = 100U;
  event_init();
  periodic_owners_init();
  point_update_periodic_init();

  loaded = database ? objsave_parse_objects_db(NULL, 900) : objsave_parse_objects(fixture);
  for (entry = loaded; entry != NULL; entry = entry->next)
  {
    count++;
    if (GET_OBJ_VNUM(entry->obj) == indexes[0].vnum)
      removed = !entry->obj->autoproc_registered && !entry->obj->point_update_registered &&
                event_runtime_handle_is_none(entry->obj->autoproc_event_handle);
    if (GET_OBJ_VNUM(entry->obj) == indexes[1].vnum)
      added = entry->obj->autoproc_registered && entry->obj->point_update_registered &&
              !event_runtime_handle_is_none(entry->obj->autoproc_event_handle);
  }
  valid = autoproc_registry_validate() == 0 && point_update_object_registry_validate() == 0 &&
          autoproc_registry_count() == 1 && periodic_autoproc_scheduled_count() == 1 &&
          point_update_object_count() == 1;
  while (loaded != NULL)
  {
    entry = loaded;
    loaded = loaded->next;
    extract_obj(entry->obj);
    free(entry);
  }
  point_update_periodic_reset_for_test();
  periodic_owners_reset_for_test();
  event_free_all();
  obj_proto = saved_proto;
  obj_index = saved_index;
  top_of_objt = saved_top;
  zone_table = saved_zones;
  top_of_zone_table = saved_top_zone;
  object_list = saved_objects;
  pulse = saved_pulse;
  conn = saved_conn;
  if (connection != NULL)
    mysql_close(connection);
  if (fixture != NULL)
    fclose(fixture);

  CuAssertIntEquals(tc, 2, count);
  CuAssertTrue(tc, removed);
  CuAssertTrue(tc, added);
  CuAssertTrue(tc, valid);
}

void Test_file_object_restore_reconciles_scheduled_work(CuTest *tc)
{
  check_restored_object_registries(tc, false);
}

void Test_database_object_restore_reconciles_scheduled_work(CuTest *tc)
{
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");

  if (enabled != NULL && strcmp(enabled, "1") == 0)
    check_restored_object_registries(tc, true);
}

/* tokenize() answers an all-delimiter string with an empty list and grows past its first ten
 * slots, keeping the tokens in order. */
void Test_database_tokenize_handles_empty_input_and_growth(CuTest *tc)
{
  char **empty;
  char **tokens;
  char expected[32];
  bool ordered = true;
  int count;

  empty = tokenize(" ,, ", " ,");
  CuAssertPtrNotNull(tc, empty);
  CuAssertPtrEquals(tc, NULL, empty[0]);
  free_tokens(empty);

  tokens = tokenize("0 1,2 3,4 5,6 7,8 9,10 11,12 13,14 15,16 17,18 19,20 21,22 23", ",");
  CuAssertPtrNotNull(tc, tokens);
  for (count = 0; tokens[count] != NULL; count++)
  {
    snprintf(expected, sizeof(expected), "%d %d", count * 2, count * 2 + 1);
    ordered = ordered && strcmp(tokens[count], expected) == 0;
  }
  free_tokens(tokens);
  CuAssertIntEquals(tc, 12, count);
  CuAssertTrue(tc, ordered);
}

/* A random point in a region lies strictly inside the region's polygon. */
void Test_database_random_region_location_lies_inside_the_polygon(CuTest *tc)
{
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  MYSQL *saved_conn = conn;
  bool saved_available = mysql_available;
  MYSQL *connection;
  bool prepared;
  bool found;
  int x = -1;
  int y = -1;

  if (enabled == NULL || strcmp(enabled, "1") != 0)
    return;
  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }
  prepared = mysql_query(connection, "CREATE TEMPORARY TABLE region_data (vnum INT, "
                                     "region_polygon POLYGON NOT NULL)") == 0 &&
             mysql_query(connection, "CREATE TEMPORARY TABLE region_index (vnum INT, "
                                     "region_polygon POLYGON NOT NULL)") == 0 &&
             mysql_query(connection, "INSERT INTO region_data VALUES (990001, "
                                     "ST_GeomFromText('POLYGON((0 0,4 0,4 4,0 4,0 0))'))") == 0 &&
             mysql_query(connection, "INSERT INTO region_index VALUES (990001, "
                                     "ST_GeomFromText('POLYGON((0 0,4 0,4 4,0 4,0 0))'))") == 0;
  conn = connection;
  mysql_available = true;
  found = prepared && get_random_region_location(990001, &x, &y);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, prepared);
  CuAssertTrue(tc, found);
  CuAssertTrue(tc, x > 0 && x < 4 && y > 0 && y < 4);
}

static bool create_legacy_pet_temporary_schema(MYSQL *connection)
{
  const char *queries[] = {"CREATE TEMPORARY TABLE schema_migrations ("
                           "version INT NOT NULL PRIMARY KEY, description VARCHAR(255) NOT NULL, "
                           "applied_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP) ENGINE=InnoDB",
                           /* The pre-migration production shape: signed row
                            * identifier, nullable descriptions, unsigned-free
                            * object identifier. */
                           "CREATE TEMPORARY TABLE pet_data ("
                           "pet_data_id INT AUTO_INCREMENT PRIMARY KEY, "
                           "owner_name VARCHAR(50) NOT NULL, "
                           "pet_name VARCHAR(50) DEFAULT NULL, "
                           "pet_sdesc VARCHAR(255) DEFAULT NULL, "
                           "pet_ldesc TEXT DEFAULT NULL, pet_ddesc TEXT DEFAULT NULL, "
                           "vnum INT NOT NULL DEFAULT 1, level INT NOT NULL DEFAULT 1, "
                           "hp INT NOT NULL DEFAULT 1, max_hp INT NOT NULL DEFAULT 1, "
                           "str INT NOT NULL DEFAULT 10, con INT NOT NULL DEFAULT 10, "
                           "dex INT NOT NULL DEFAULT 10, ac INT NOT NULL DEFAULT 10, "
                           "intel INT DEFAULT 10, wis INT DEFAULT 10, cha INT DEFAULT 10"
                           ") ENGINE=InnoDB",
                           "CREATE TEMPORARY TABLE pet_save_objs ("
                           "idnum INT UNSIGNED AUTO_INCREMENT, owner_name VARCHAR(50) NOT NULL, "
                           "pet_idnum INT NOT NULL, serialized_obj TEXT NOT NULL, "
                           "UNIQUE KEY IDNUM (idnum)) ENGINE=InnoDB",
                           "INSERT INTO pet_data (owner_name, wis, cha) "
                           "VALUES ('LegacyOwner', NULL, 17)",
                           "INSERT INTO pet_save_objs (owner_name, pet_idnum, serialized_obj) "
                           "VALUES ('LegacyOwner', 1, '#1234'), ('LegacyOwner', 9, '#orphan'), "
                           "('LegacyOwner', 0, '#unbound')",
                           /* InnoDB refuses foreign keys on temporary tables, so
                            * the cascade migration is recorded as applied here.
                            * The validator reads the key from information_schema,
                            * which lists the permanent tables only, so the caller
                            * migrates those before it creates these.
                            * Test_pet_live_schema_cascades_objects_and_rejects_orphans
                            * checks the migration's outcome on the permanent tables. */
                           "INSERT INTO schema_migrations (version, description) "
                           "VALUES (2026091007, 'temporary fixture cannot carry a foreign key')",
                           NULL};
  int index;

  for (index = 0; queries[index] != NULL; index++)
    if (mysql_query(connection, queries[index]))
      return false;

  return true;
}

static bool create_invalid_pet_temporary_schema(MYSQL *connection)
{
  const char *queries[] = {
      "CREATE TEMPORARY TABLE schema_migrations ("
      "version INT NOT NULL PRIMARY KEY, description VARCHAR(255) NOT NULL, "
      "applied_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP) ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE pet_data ("
      "pet_data_id INT UNSIGNED AUTO_INCREMENT PRIMARY KEY, "
      "owner_name VARCHAR(50) NOT NULL, runtime_state VARCHAR(32) NOT NULL) ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE pet_save_objs ("
      "idnum INT UNSIGNED AUTO_INCREMENT PRIMARY KEY, owner_name VARCHAR(50) NOT NULL, "
      "pet_idnum INT NOT NULL, serialized_obj TEXT NOT NULL) ENGINE=InnoDB",
      "INSERT INTO schema_migrations (version, description) "
      "VALUES (2026080504, 'invalid contract test fixture')",
      NULL};
  int index;

  for (index = 0; queries[index] != NULL; index++)
    if (mysql_query(connection, queries[index]))
      return false;

  return true;
}

static bool create_pet_snapshot_temporary_schema(MYSQL *connection)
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
      "owner_name VARCHAR(50) NOT NULL, serialized_obj TEXT NOT NULL) ENGINE=InnoDB",
      NULL};
  int index;

  for (index = 0; queries[index] != NULL; index++)
    if (mysql_query(connection, queries[index]))
      return false;

  return true;
}

static bool reset_old_pet_snapshot(MYSQL *connection)
{
  const char *queries[] = {
      "DELETE FROM pet_save_objs", "DELETE FROM pet_data",
      "INSERT INTO pet_data "
      "(pet_data_id, owner_name, pet_name, pet_sdesc, pet_ldesc, pet_ddesc, vnum, level, "
      "hp, max_hp, str, con, dex, ac, intel, wis, cha, runtime_state) VALUES "
      "(700, 'SnapshotOwner', 'OldPet', 'old pet', 'old pet is here', 'old description', "
      "1, 1, 10, 10, 10, 10, 10, 10, 10, 10, 10, 'old-runtime')",
      "INSERT INTO pet_save_objs (pet_idnum, owner_name, serialized_obj) "
      "VALUES (700, 'SnapshotOwner', '#old-object')",
      NULL};
  int index;

  for (index = 0; queries[index] != NULL; index++)
    if (mysql_query(connection, queries[index]))
      return false;

  return true;
}

static void initialize_pet_save_fixture(struct pet_save_fixture *fixture)
{
  reset_pet_save_cache_for_test();
  memset(fixture, 0, sizeof(*fixture));
  clear_char(&fixture->owner);
  fixture->owner.pet_roster_load_state = PET_ROSTER_LOADED;
  clear_char(&fixture->first_pet);
  clear_char(&fixture->second_pet);
  clear_object(&fixture->equipped_object);
  clear_object(&fixture->inventory_object);
  clear_object(&fixture->contained_object);

  fixture->owner.player.name = CuMutableString("SnapshotOwner");
  fixture->owner.player_specials = &fixture->owner_specials;
  fixture->owner.desc = &fixture->descriptor;
  fixture->descriptor.character = &fixture->owner;
  STATE(&fixture->descriptor) = CON_PLAYING;
  fixture->owner.followers = &fixture->first_follower;
  fixture->first_follower.follower = &fixture->first_pet;
  fixture->first_follower.next = &fixture->second_follower;
  fixture->second_follower.follower = &fixture->second_pet;

  SET_BIT_AR(MOB_FLAGS(&fixture->first_pet), MOB_ISNPC);
  SET_BIT_AR(AFF_FLAGS(&fixture->first_pet), AFF_CHARM);
  fixture->first_pet.player.name = CuMutableString("FirstPet's marker");
  fixture->first_pet.player.short_descr = CuMutableString("the first pet's saved form");
  fixture->first_pet.player.long_descr = CuMutableString("The first pet's saved form is here.");
  fixture->first_pet.player.description = CuMutableString("A transaction pet's description.");
  GET_LEVEL(&fixture->first_pet) = 8;
  GET_HIT(&fixture->first_pet) = 71;
  GET_REAL_MAX_HIT(&fixture->first_pet) = 90;
  GET_REAL_STR(&fixture->first_pet) = 15;
  GET_REAL_CON(&fixture->first_pet) = 14;
  GET_REAL_DEX(&fixture->first_pet) = 13;
  GET_REAL_INT(&fixture->first_pet) = 5;
  GET_REAL_WIS(&fixture->first_pet) = 12;
  GET_REAL_CHA(&fixture->first_pet) = 7;
  new_affect(&fixture->timed_affect);
  fixture->timed_affect.spell = SPELL_CHARM_MONSTER;
  fixture->timed_affect.duration = 12;
  SET_BIT_AR(fixture->timed_affect.bitvector, AFF_CHARM);
  fixture->first_pet.affected = &fixture->timed_affect;

  SET_BIT_AR(MOB_FLAGS(&fixture->second_pet), MOB_ISNPC);
  SET_BIT_AR(AFF_FLAGS(&fixture->second_pet), AFF_CHARM);
  fixture->second_pet.player.name = CuMutableString("SecondPet's marker");
  fixture->second_pet.player.short_descr = CuMutableString("the second pet's saved form");
  fixture->second_pet.player.long_descr = CuMutableString("The second pet's saved form is here.");
  fixture->second_pet.player.description =
      CuMutableString("Another transaction pet's description.");
  GET_LEVEL(&fixture->second_pet) = 9;
  GET_HIT(&fixture->second_pet) = 81;
  GET_REAL_MAX_HIT(&fixture->second_pet) = 100;
  GET_REAL_STR(&fixture->second_pet) = 16;
  GET_REAL_CON(&fixture->second_pet) = 15;
  GET_REAL_DEX(&fixture->second_pet) = 14;
  GET_REAL_INT(&fixture->second_pet) = 6;
  GET_REAL_WIS(&fixture->second_pet) = 13;
  GET_REAL_CHA(&fixture->second_pet) = 8;

  fixture->equipped_object.name = CuMutableString("pet's test collar");
  fixture->equipped_object.short_description = CuMutableString("a pet's test collar");
  fixture->equipped_object.description = CuMutableString("A pet's test collar lies here.");
  fixture->first_pet.equipment[0] = &fixture->equipped_object;

  fixture->inventory_object.name = CuMutableString("pet's carried token");
  fixture->inventory_object.short_description = CuMutableString("a pet's carried token");
  fixture->inventory_object.description = CuMutableString("A pet's carried token lies here.");
  fixture->inventory_object.carried_by = &fixture->second_pet;
  fixture->second_pet.carrying = &fixture->inventory_object;

  fixture->contained_object.name = CuMutableString("pet's nested token");
  fixture->contained_object.short_description = CuMutableString("a pet's nested token");
  fixture->contained_object.description = CuMutableString("A pet's nested token lies here.");
  fixture->contained_object.in_obj = &fixture->inventory_object;
  fixture->inventory_object.contains = &fixture->contained_object;
}

static bool old_pet_snapshot_is_intact(MYSQL *connection)
{
  return query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1) == 1 &&
         query_single_int(connection, "SELECT COUNT(*) FROM pet_save_objs", -1) == 1 &&
         query_single_int(connection,
                          "SELECT COUNT(*) FROM pet_data AS pet JOIN pet_save_objs AS object "
                          "ON object.pet_idnum = pet.pet_data_id "
                          "WHERE pet.pet_data_id = 700 AND pet.owner_name = 'SnapshotOwner' "
                          "AND pet.pet_name = 'OldPet' AND pet.runtime_state = 'old-runtime' "
                          "AND object.serialized_obj = '#old-object'",
                          -1) == 1;
}

static int query_single_int(MYSQL *connection, const char *query, int fallback)
{
  MYSQL_RES *result;
  MYSQL_ROW row;
  int value;

  if (mysql_query(connection, query))
    return fallback;
  result = mysql_store_result(connection);
  if (!result)
    return fallback;
  row = mysql_fetch_row(result);
  value = row && row[0] ? parse_int(row[0]) : fallback;
  mysql_free_result(result);
  return value;
}

void Test_database_production_invalid_prepared_statement_inputs(CuTest *tc)
{
  CuAssertPtrEquals(tc, NULL, mysql_stmt_create(NULL));
  CuAssertTrue(tc, !mysql_stmt_prepare_query(NULL, "SELECT 1"));
  CuAssertTrue(tc, !mysql_stmt_bind_param_string(NULL, 0, "value"));
  CuAssertTrue(tc, !mysql_stmt_bind_param_int(NULL, 0, 1));
  CuAssertTrue(tc, !mysql_stmt_execute_prepared(NULL));
  CuAssertTrue(tc, !mysql_stmt_fetch_row(NULL));
}

void Test_database_production_prepared_statement_round_trip(CuTest *tc)
{
  const char *enabled;
  MYSQL *connection;
  MYSQL *saved_conn;
  PREPARED_STMT *insert_stmt;
  PREPARED_STMT *select_stmt;
  bool saved_available;
  bool created;
  bool inserted;
  bool selected;
  bool fetched;
  bool payload_matches;
  int stored_count;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }

  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  insert_stmt = NULL;
  select_stmt = NULL;
  created = mysql_query_safe(
                connection,
                "CREATE TEMPORARY TABLE luminari_cutest_persistence ("
                "id INT PRIMARY KEY, payload VARCHAR(128) NOT NULL, item_count INT NOT NULL)") == 0;

  if (created)
  {
    insert_stmt = mysql_stmt_create(connection);
    inserted =
        insert_stmt != NULL &&
        mysql_stmt_prepare_query(
            insert_stmt, "INSERT INTO luminari_cutest_persistence (id, payload, item_count) VALUES "
                         "(?, ?, ?)") &&
        mysql_stmt_bind_param_int(insert_stmt, 0, 17) &&
        mysql_stmt_bind_param_string(insert_stmt, 1, "O'Brien coverage payload") &&
        mysql_stmt_bind_param_int(insert_stmt, 2, 42) && mysql_stmt_execute_prepared(insert_stmt);
  }
  else
  {
    inserted = false;
  }

  if (inserted)
  {
    select_stmt = mysql_stmt_create(connection);
    selected = select_stmt != NULL &&
               mysql_stmt_prepare_query(
                   select_stmt,
                   "SELECT payload, item_count FROM luminari_cutest_persistence WHERE id = ?") &&
               mysql_stmt_bind_param_int(select_stmt, 0, 17) &&
               mysql_stmt_execute_prepared(select_stmt);
  }
  else
  {
    selected = false;
  }

  fetched = selected && mysql_stmt_fetch_row(select_stmt);
  payload_matches = fetched && mysql_stmt_get_string(select_stmt, 0) != NULL &&
                    strcmp(mysql_stmt_get_string(select_stmt, 0), "O'Brien coverage payload") == 0;
  stored_count = fetched ? mysql_stmt_get_int(select_stmt, 1) : -1;

  mysql_stmt_cleanup(select_stmt);
  mysql_stmt_cleanup(insert_stmt);
  mysql_close(connection);
  conn = saved_conn;
  mysql_available = saved_available;

  CuAssertTrue(tc, created);
  CuAssertTrue(tc, inserted);
  CuAssertTrue(tc, selected);
  CuAssertTrue(tc, fetched);
  CuAssertTrue(tc, payload_matches);
  CuAssertIntEquals(tc, 42, stored_count);
}

void Test_race_equivalence_account_unlock_database_round_trip(CuTest *tc)
{
  const int races[] = {RACE_WEMIC, RACE_HALF_OGRE, RACE_HALF_ILLITHID, RACE_YUAN_TI, RACE_MYCONID};
  const char *race_names[] = {"Wemic", "Half-Ogre", "Half-Illithid", "Yuan-Ti", "Myconid"};
  const char *queries[] = {
      "CREATE TEMPORARY TABLE account_data ("
      "id INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(64) NOT NULL, "
      "password VARCHAR(255) NOT NULL, experience INT NOT NULL, email VARCHAR(255) NULL, "
      "quit_survey_completed BOOLEAN NOT NULL) ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE unlocked_races ("
      "account_id INT NOT NULL, race_id INT NOT NULL, "
      "UNIQUE KEY unique_account_race (account_id, race_id)) ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE unlocked_classes ("
      "account_id INT NOT NULL, class_id INT NOT NULL, "
      "UNIQUE KEY unique_account_class (account_id, class_id)) ENGINE=InnoDB",
      NULL};
  const char *enabled;
  MYSQL *connection;
  MYSQL *saved_conn;
  struct char_data ch;
  struct player_special_data specials;
  struct descriptor_data descriptor;
  struct account_data saved_account;
  struct account_data loaded_account;
  bool saved_available;
  bool schema_created = true;
  bool saved = false;
  bool found = false;
  bool protocol_created = false;
  char command[MAX_INPUT_LENGTH];
  char count_query[256];
  int stored_count = -1;
  int query_index = 0;
  int race_index = 0;
  int slot = 0;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }

  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  memset(&ch, 0, sizeof(ch));
  memset(&specials, 0, sizeof(specials));
  memset(&descriptor, 0, sizeof(descriptor));
  memset(&saved_account, 0, sizeof(saved_account));
  memset(&loaded_account, 0, sizeof(loaded_account));
  ch.player_specials = &specials;
  ch.desc = &descriptor;
  descriptor.character = &ch;
  descriptor.account = &saved_account;
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.pProtocol = ProtocolCreate();
  protocol_created = descriptor.pProtocol != NULL;
  if (race_list[RACE_WEMIC].type == NULL)
    assign_races();

  for (query_index = 0; queries[query_index] != NULL; query_index++)
    if (mysql_query(connection, queries[query_index]))
    {
      schema_created = false;
      break;
    }

  if (schema_created && protocol_created)
  {
    saved_account.name = CuMutableString("RaceEquivalenceAccount");
    strlcpy(saved_account.password, "test-password", sizeof(saved_account.password));
    saved_account.experience = 63000;
    for (race_index = 0; race_index < (int)(sizeof(races) / sizeof(races[0])); race_index++)
    {
      snprintf(command, sizeof(command), "race %s", race_names[race_index]);
      do_accexp(&ch, command, 0, 0);
    }
    saved = saved_account.id > 0 && saved_account.experience == 0;
  }

  if (saved)
  {
    loaded_account.id = saved_account.id;
    load_account_unlocks(&loaded_account);
    snprintf(count_query, sizeof(count_query),
             "SELECT COUNT(*) FROM unlocked_races WHERE account_id = %d", saved_account.id);
    stored_count = query_single_int(connection, count_query, -1);
  }

  if (descriptor.pProtocol != NULL)
  {
    ProtocolDestroy(descriptor.pProtocol);
    descriptor.pProtocol = NULL;
  }
  if (descriptor.large_outbuf != NULL)
  {
    free(descriptor.large_outbuf->text);
    free(descriptor.large_outbuf);
  }
  mysql_close(connection);
  conn = saved_conn;
  mysql_available = saved_available;

  CuAssertTrue(tc, schema_created);
  CuAssertTrue(tc, protocol_created);
  CuAssertTrue(tc, saved);
  CuAssertTrue(tc, saved_account.id > 0);
  CuAssertIntEquals(tc, (int)(sizeof(races) / sizeof(races[0])), stored_count);
  for (race_index = 0; race_index < (int)(sizeof(races) / sizeof(races[0])); race_index++)
  {
    found = false;
    for (slot = 0; slot < MAX_UNLOCKED_RACES; slot++)
      if (loaded_account.races[slot] == races[race_index])
      {
        found = true;
        break;
      }
    CuAssertTrue(tc, found);
  }
}

void Test_pet_persistence_legacy_schema_migration_is_idempotent(CuTest *tc)
{
  const char *enabled;
  MYSQL *connection;
  MYSQL *saved_conn;
  bool saved_available;
  bool live_tables_migrated;
  bool fixture_created;
  bool first_migration;
  bool first_verification;
  bool second_migration;
  bool second_verification;
  int first_migration_count;
  int second_migration_count;
  int pet_rows;
  int object_rows;
  int linked_rows;
  int runtime_state_null_rows;
  int max_owner_id_rows;
  int filled_description_rows;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }

  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  live_tables_migrated = run_pet_persistence_migrations();
  fixture_created = live_tables_migrated && create_legacy_pet_temporary_schema(connection);
  first_migration = fixture_created && run_pet_persistence_migrations();
  first_verification = first_migration && verify_pet_persistence_schema();
  first_migration_count =
      query_single_int(connection,
                       "SELECT COUNT(*) FROM schema_migrations WHERE version BETWEEN 2026080501 "
                       "AND 2026091007",
                       -1);
  /* Without the fixture this name is the permanent table, which the test must not write. */
  max_owner_id_rows =
      fixture_created && mysql_query(connection, "UPDATE pet_data SET owner_id = 4294967295") == 0
          ? query_single_int(connection,
                             "SELECT COUNT(*) FROM pet_data WHERE owner_id = 4294967295", -1)
          : -1;
  pet_rows = query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1);
  filled_description_rows =
      query_single_int(connection,
                       "SELECT COUNT(*) FROM pet_data WHERE pet_name = '' AND pet_sdesc = '' "
                       "AND pet_ldesc = '' AND pet_ddesc = '' AND wis = 10 AND cha = 17",
                       -1);
  /* The orphan and unbound object rows were purged ahead of the constraint. */
  object_rows = query_single_int(connection, "SELECT COUNT(*) FROM pet_save_objs", -1);
  linked_rows =
      query_single_int(connection,
                       "SELECT COUNT(*) FROM pet_data AS pet JOIN pet_save_objs AS object "
                       "ON object.pet_idnum = pet.pet_data_id "
                       "WHERE pet.owner_name = 'LegacyOwner' AND object.owner_name = 'LegacyOwner'",
                       -1);
  runtime_state_null_rows =
      query_single_int(connection, "SELECT COUNT(*) FROM pet_data WHERE runtime_state IS NULL", -1);
  second_migration = first_migration && run_pet_persistence_migrations();
  second_verification = second_migration && verify_pet_persistence_schema();
  second_migration_count =
      query_single_int(connection,
                       "SELECT COUNT(*) FROM schema_migrations WHERE version BETWEEN 2026080501 "
                       "AND 2026091007",
                       -1);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, live_tables_migrated);
  CuAssertTrue(tc, fixture_created);
  CuAssertTrue(tc, first_migration);
  CuAssertTrue(tc, first_verification);
  CuAssertIntEquals(tc, 15, first_migration_count);
  CuAssertIntEquals(tc, 1, max_owner_id_rows);
  CuAssertIntEquals(tc, 1, pet_rows);
  CuAssertIntEquals(tc, 1, filled_description_rows);
  CuAssertIntEquals(tc, 1, object_rows);
  CuAssertIntEquals(tc, 1, linked_rows);
  CuAssertIntEquals(tc, 1, runtime_state_null_rows);
  CuAssertTrue(tc, second_migration);
  CuAssertTrue(tc, second_verification);
  CuAssertIntEquals(tc, 15, second_migration_count);
}

/* The live tables carry the constraint that temporary fixtures cannot: the
 * migration runner and validator accept the booted schema unchanged, deleting a
 * pet row removes its saved objects, and an object row cannot point at a pet
 * that does not exist.  Every write happens inside a transaction that is rolled
 * back, so the configured database is left as it was found. */
void Test_pet_live_schema_cascades_objects_and_rejects_orphans(CuTest *tc)
{
  const char *enabled;
  MYSQL *connection;
  MYSQL *saved_conn;
  bool saved_available;
  bool live_tables;
  bool migrations_idempotent;
  bool schema_verified;
  bool seeded;
  bool cascaded;
  bool orphan_rejected;
  unsigned int orphan_errno;
  int pet_id;
  int object_rows;
  char query[512];

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }

  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  live_tables = query_single_int(connection,
                                 "SELECT COUNT(*) FROM information_schema.TABLES "
                                 "WHERE TABLE_SCHEMA = DATABASE() "
                                 "AND TABLE_NAME IN ('pet_data', 'pet_save_objs')",
                                 -1) == 2;
  if (!live_tables)
  {
    mysql_close(connection);
    CuFail(tc, "the test database must hold the live pet tables from sql/master_schema.sql");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  migrations_idempotent = run_pet_persistence_migrations();
  schema_verified = migrations_idempotent && verify_pet_persistence_schema();
  conn = saved_conn;
  mysql_available = saved_available;

  seeded = mysql_query(connection, "START TRANSACTION") == 0 &&
           mysql_query(connection,
                       "INSERT INTO pet_data (owner_name, vnum, hp, max_hp, str, con, dex, level, "
                       "ac, pet_name, pet_sdesc, pet_ldesc, pet_ddesc) VALUES "
                       "('CutestCascadeOwner', 1, 10, 10, 10, 10, 10, 1, 10, 'cascade pet', "
                       "'a cascade pet', 'A cascade pet stands here.', 'Test fixture.')") == 0;
  pet_id = seeded ? (int)mysql_insert_id(connection) : 0;
  snprintf(query, sizeof(query),
           "INSERT INTO pet_save_objs (pet_idnum, owner_name, serialized_obj) VALUES "
           "(%d, 'CutestCascadeOwner', '#-1'), (%d, 'CutestCascadeOwner', '#-1')",
           pet_id, pet_id);
  seeded = seeded && pet_id > 0 && mysql_query(connection, query) == 0;
  snprintf(query, sizeof(query), "SELECT COUNT(*) FROM pet_save_objs WHERE pet_idnum = %d", pet_id);
  object_rows = seeded ? query_single_int(connection, query, -1) : -1;

  snprintf(query, sizeof(query), "DELETE FROM pet_data WHERE pet_data_id = %d", pet_id);
  cascaded = seeded && mysql_query(connection, query) == 0;
  snprintf(query, sizeof(query), "SELECT COUNT(*) FROM pet_save_objs WHERE pet_idnum = %d", pet_id);
  cascaded = cascaded && query_single_int(connection, query, -1) == 0;

  snprintf(query, sizeof(query),
           "INSERT INTO pet_save_objs (pet_idnum, owner_name, serialized_obj) VALUES "
           "(%d, 'CutestCascadeOwner', '#-1')",
           pet_id);
  orphan_rejected = seeded && mysql_query(connection, query) != 0;
  orphan_errno = mysql_errno(connection);

  mysql_query(connection, "ROLLBACK");
  mysql_close(connection);

  CuAssertTrue(tc, migrations_idempotent);
  CuAssertTrue(tc, schema_verified);
  CuAssertTrue(tc, seeded);
  CuAssertIntEquals(tc, 2, object_rows);
  CuAssertTrue(tc, cascaded);
  CuAssertTrue(tc, orphan_rejected);
  /* ER_NO_REFERENCED_ROW_2: the foreign key refused the orphan row. */
  CuAssertIntEquals(tc, 1452, (int)orphan_errno);
}

void Test_pet_persistence_schema_rejects_incompatible_contract(CuTest *tc)
{
  const char *enabled;
  MYSQL *connection;
  MYSQL *saved_conn;
  bool saved_available;
  bool fixture_created;
  bool verified;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }

  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  fixture_created = create_invalid_pet_temporary_schema(connection);
  verified = fixture_created && verify_pet_persistence_schema();
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, fixture_created);
  CuAssertTrue(tc, !verified);
}

/* The shapes these tables still have on long-running installs: no wind speed,
 * no owner-name index, and a region-keyed usage log that rejects the rows
 * log_hint_usage() writes. */
static bool create_legacy_table_temporary_schema(MYSQL *connection)
{
  const char *queries[] = {
      "CREATE TEMPORARY TABLE schema_migrations ("
      "version INT NOT NULL PRIMARY KEY, description VARCHAR(255) NOT NULL, "
      "applied_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP) ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE weather_cache ("
      "id INT AUTO_INCREMENT PRIMARY KEY, zone_vnum INT NOT NULL, "
      "x_coord INT NOT NULL, y_coord INT NOT NULL, weather_type INT NOT NULL, "
      "weather_value INT NOT NULL, "
      "cached_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP, "
      "expires_at TIMESTAMP NULL) ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE player_save_objs ("
      "name VARCHAR(30) NOT NULL, serialized_obj BLOB NOT NULL, "
      "creation_date TIMESTAMP(6) NOT NULL DEFAULT CURRENT_TIMESTAMP(6), "
      "idnum INT UNSIGNED DEFAULT 0, INDEX idx_idnum (idnum)) ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE hint_usage_log ("
      "id INT AUTO_INCREMENT PRIMARY KEY, region_vnum INT NOT NULL, "
      "hint_id INT NOT NULL, used_at TIMESTAMP NULL DEFAULT CURRENT_TIMESTAMP, "
      "context VARCHAR(255) DEFAULT NULL) ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE ship_waypoints ("
      "waypoint_id INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(64) DEFAULT '', "
      "x FLOAT NOT NULL, y FLOAT NOT NULL, z FLOAT NOT NULL DEFAULT 0, "
      "tolerance FLOAT NOT NULL DEFAULT 5.0, wait_time INT NOT NULL DEFAULT 0, "
      "flags INT NOT NULL DEFAULT 0) ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE house_data ("
      "id INT AUTO_INCREMENT PRIMARY KEY, vnum INT NOT NULL, serialized_obj LONGTEXT, "
      "UNIQUE KEY vnum (vnum)) ENGINE=InnoDB",
      "INSERT INTO house_data (vnum, serialized_obj) VALUES (900, 'a chair')",
      "INSERT INTO ship_waypoints (name, x, y, tolerance) "
      "VALUES ('player_port', 1, 2, 5.0), ('wide_buoy', 3, 4, 2.0)",
      "INSERT INTO weather_cache "
      "(zone_vnum, x_coord, y_coord, weather_type, weather_value) "
      "VALUES (30, 1, 2, 1, 40)",
      "INSERT INTO hint_usage_log (region_vnum, hint_id) VALUES (7, 3)",
      NULL};
  int index;

  for (index = 0; queries[index] != NULL; index++)
    if (mysql_query(connection, queries[index]))
      return false;

  return true;
}

void Test_legacy_table_migrations_repair_old_shapes_idempotently(CuTest *tc)
{
  const char *enabled;
  MYSQL *connection;
  MYSQL *saved_conn;
  bool saved_available;
  bool fixture_created;
  bool first_migration;
  bool second_migration;
  bool hint_rejected_before;
  bool hint_inserted;
  bool second_object_rejected_before;
  bool second_object_inserted;
  int house_index_columns;
  int wind_speed;
  int name_index_columns;
  int hint_rows;
  int legacy_tolerance_rows;
  int wide_tolerance_rows;
  int migration_count;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }

  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  fixture_created = create_legacy_table_temporary_schema(connection);
  hint_rejected_before =
      fixture_created && mysql_query(connection, "INSERT INTO hint_usage_log (hint_id, room_vnum, "
                                                 "player_id, weather_condition, season, "
                                                 "time_of_day) VALUES (3, 1000, 0, 'clear', "
                                                 "'spring', 'day')") != 0;
  /* A house made from the old create statements keeps one object. */
  second_object_rejected_before =
      fixture_created && mysql_query(connection, "INSERT INTO house_data (vnum, serialized_obj) "
                                                 "VALUES (900, 'a table')") != 0;
  first_migration = fixture_created && run_legacy_table_migrations();
  second_object_inserted =
      first_migration && mysql_query(connection, "INSERT INTO house_data (vnum, serialized_obj) "
                                                 "VALUES (900, 'a table')") == 0;
  /* The same statement log_hint_usage() issues now lands. */
  hint_inserted =
      first_migration && mysql_query(connection, "INSERT INTO hint_usage_log (hint_id, room_vnum, "
                                                 "player_id, weather_condition, season, "
                                                 "time_of_day) VALUES (3, 1000, 0, 'clear', "
                                                 "'spring', 'day')") == 0;
  second_migration = first_migration && run_legacy_table_migrations();
  wind_speed =
      query_single_int(connection, "SELECT wind_speed FROM weather_cache WHERE zone_vnum = 30", -1);
  name_index_columns = -1;
  if (mysql_query(connection, "SHOW INDEX FROM player_save_objs WHERE Key_name = 'idx_name' "
                              "AND Column_name = 'name'") == 0)
  {
    MYSQL_RES *result = mysql_store_result(connection);

    if (result != NULL)
    {
      name_index_columns = (int)mysql_num_rows(result);
      mysql_free_result(result);
    }
  }
  hint_rows = query_single_int(connection, "SELECT COUNT(*) FROM hint_usage_log", -1);
  legacy_tolerance_rows =
      query_single_int(connection,
                       "SELECT COUNT(*) FROM ship_waypoints WHERE name = 'player_port' "
                       "AND tolerance = 0.5",
                       -1);
  wide_tolerance_rows =
      query_single_int(connection,
                       "SELECT COUNT(*) FROM ship_waypoints WHERE name = 'wide_buoy' "
                       "AND tolerance = 2.0",
                       -1);
  house_index_columns = -1;
  if (mysql_query(connection, "SHOW INDEX FROM house_data WHERE Column_name = 'vnum'") == 0)
  {
    MYSQL_RES *result = mysql_store_result(connection);

    if (result != NULL)
    {
      house_index_columns = (int)mysql_num_rows(result);
      mysql_free_result(result);
    }
  }
  migration_count =
      query_single_int(connection,
                       "SELECT COUNT(*) FROM schema_migrations WHERE version IN (2026092701, "
                       "2026092702, 2026092703, 2026092901, 2026100401)",
                       -1);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, fixture_created);
  CuAssertTrue(tc, hint_rejected_before);
  CuAssertTrue(tc, first_migration);
  CuAssertTrue(tc, hint_inserted);
  CuAssertTrue(tc, second_migration);
  CuAssertIntEquals(tc, 5, wind_speed);
  CuAssertIntEquals(tc, 1, name_index_columns);
  CuAssertIntEquals(tc, 2, hint_rows);
  CuAssertIntEquals(tc, 1, legacy_tolerance_rows);
  CuAssertIntEquals(tc, 1, wide_tolerance_rows);
  CuAssertTrue(tc, second_object_rejected_before);
  CuAssertTrue(tc, second_object_inserted);
  CuAssertIntEquals(tc, 1, house_index_columns);
  CuAssertIntEquals(tc, 5, migration_count);
}

void Test_pet_restore_failure_blocks_snapshot_replacement(CuTest *tc)
{
  struct pet_save_fixture fixture;
  MYSQL *connection, *saved_conn = conn;
  bool saved_available = mysql_available;
  bool blocked, retained, empty, failed, malformed, loaded, discarded, runtime_rejected;
  struct obj_data *saved_objects;
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");

  if (enabled == NULL || strcmp(enabled, "1") != 0)
    return;
  connection = open_test_database();
  CuAssertPtrNotNull(tc, connection);
  initialize_pet_save_fixture(&fixture);
  conn = connection;
  mysql_available = true;
  retained = create_pet_snapshot_temporary_schema(connection) && reset_old_pet_snapshot(connection);
  fixture.owner.pet_roster_load_state = PET_ROSTER_UNLOADED;
  mysql_query_counter_reset();
  blocked = !save_char_pets(&fixture.owner) && mysql_query_counter_value() == 0;
  IN_ROOM(&fixture.owner) = 0;
  mysql_test_fail_nth_query(1);
  load_char_pets(&fixture.owner);
  mysql_test_clear_query_failure();
  mysql_query_counter_reset();
  blocked = blocked && fixture.owner.pet_roster_load_state == PET_ROSTER_LOAD_FAILED &&
            !save_char_pets(&fixture.owner) && mysql_query_counter_value() == 0;
  retained = retained && old_pet_snapshot_is_intact(connection);
  mysql_query_counter_reset();
  load_char_pets(&fixture.owner);
  blocked = blocked && mysql_query_counter_value() == 0;
  retained =
      retained &&
      mysql_query(connection, "UPDATE pet_data SET runtime_state='invalid-versioned-record'") == 0;
  fixture.owner.pet_roster_load_state = PET_ROSTER_UNLOADED;
  load_char_pets(&fixture.owner);
  runtime_rejected = fixture.owner.pet_roster_load_state == PET_ROSTER_LOAD_FAILED &&
                     fixture.owner.followers == &fixture.first_follower;
  /* The save fixture uses stack-owned inventory; restore needs an empty actor. */
  fixture.second_pet.carrying = NULL;
  retained =
      retained &&
      mysql_query(
          connection,
          "ALTER TABLE pet_save_objs ADD creation_date TIMESTAMP DEFAULT CURRENT_TIMESTAMP") == 0;
  /* Saved objects are addressed by pet row, so the owner name plays no part in
   * the lookup: a pet row without objects is empty whatever the owner is called. */
  fixture.owner.player.name = CuMutableString("No Pet's Owner");
  empty = pet_load_objs(&fixture.second_pet, &fixture.owner, 699) == PET_OBJECT_LOAD_EMPTY;
  mysql_test_fail_nth_query(1);
  failed = pet_load_objs(&fixture.second_pet, &fixture.owner, 699) == PET_OBJECT_LOAD_FAILED;
  mysql_test_clear_query_failure();
  retained =
      retained &&
      mysql_query(connection, "INSERT INTO pet_save_objs (pet_idnum,owner_name,serialized_obj) "
                              "VALUES (701,'SnapshotOwner','')") == 0;
  fixture.owner.player.name = CuMutableString("SnapshotOwner");
  malformed = pet_load_objs(&fixture.second_pet, &fixture.owner, 701) == PET_OBJECT_LOAD_FAILED;
  retained = retained &&
             mysql_query(connection,
                         "UPDATE pet_save_objs SET serialized_obj='#-1\\nName: restored token\\n' "
                         "WHERE pet_idnum=701") == 0;
  loaded = pet_load_objs(&fixture.second_pet, &fixture.owner, 701) == PET_OBJECT_LOAD_OK &&
           fixture.second_pet.carrying != NULL;
  while (fixture.second_pet.carrying != NULL)
    extract_obj(fixture.second_pet.carrying);
  retained =
      retained &&
      mysql_query(connection,
                  "INSERT INTO pet_save_objs (pet_idnum,owner_name,serialized_obj,creation_date) "
                  "VALUES (702,'SnapshotOwner','#-1\\nName: staged token\\n','2000-01-01'),"
                  "(702,'SnapshotOwner','','2000-01-02')") == 0;
  saved_objects = object_list;
  discarded = pet_load_objs(&fixture.second_pet, &fixture.owner, 702) == PET_OBJECT_LOAD_FAILED &&
              fixture.second_pet.carrying == NULL && object_list == saved_objects &&
              query_single_int(connection, "SELECT COUNT(*) FROM pet_save_objs WHERE pet_idnum=702",
                               -1) == 2;
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);
  CuAssertTrue(tc, blocked);
  CuAssertTrue(tc, retained);
  CuAssertTrue(tc, empty);
  CuAssertTrue(tc, failed);
  CuAssertTrue(tc, malformed);
  CuAssertTrue(tc, loaded);
  CuAssertTrue(tc, discarded);
  CuAssertTrue(tc, runtime_rejected);
}

static bool pet_test_payload(MYSQL *connection, const char *payload)
{
  char *escaped, *query;
  size_t size;
  bool success;

  if (mysql_query(connection, "DELETE FROM pet_save_objs") != 0)
    return false;
  escaped = mysql_escape_string_alloc(connection, payload);
  if (escaped == NULL)
    return false;
  size = strlen(escaped) + 160;
  query = malloc(size);
  if (query == NULL)
  {
    free(escaped);
    return false;
  }
  snprintf(query, size,
           "INSERT INTO pet_save_objs (pet_idnum,owner_name,serialized_obj) "
           "VALUES (701,'CodecOwner','%s')",
           escaped);
  success = mysql_query(connection, query) == 0;
  free(query);
  free(escaped);
  return success;
}

void Test_pet_object_decoder_validates_fields_and_preserves_text(CuTest *tc)
{
  const char *invalid[] = {"#-1\nx\n",
                           "#999999999999999999999999999999999999\n",
                           "#-1\nAff : -1 1 2 3 4\n",
                           "#-1\nAff : 2147483648 1 2 3 4\n",
                           "#-1\nAff : 0 1\n",
                           "#-1\nADes:\n",
                           "#-1\nEDes:\nkey~\n",
                           "#-1\nActv: 1 2\n",
                           "#-1\nFlag: 1 2 3\n",
                           ("#-1\nFlag: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa 0 0 0\n"),
                           "#-1\nVals: not-a-number\n",
                           "#-1\nSpbk: 1\n",
                           "#-1\nSpAb: 61 30 48 0 0 0\n",
                           "#-1\nSpCt: -1\n",
                           "#-1\nSpCt: invalid\n",
                           "#-1\nSpCt: 1\n",
                           "#-1\nSpCt: 0\nSpAb: 1 2 3 4 5 6 7\n",
                           "#-1\nSpCt: 1\nSpAb: 1 2 3 4 5 6\n",
                           "#-1\nSpCt: 0\nSpCt: 0\n",
                           "#-1\nSpCt: 1\n#-1\n",
                           "#-1\nType: 999\n",
                           "#-1\nLoc : -2147483648\n",
                           "#-1\nLoc : 999999\n",
                           "#-1\nLoc : -1\n",
                           "#-1\nLoc : -2\n#-1\nType: 15\n",
                           "#-1\nLoc : -1\n#-1\n",
                           "#-1\nLoc : 1\n#-1\nLoc : 1\n"};
  const char *valid = "#-1\nName: old token\nName: final token\n"
                      "ADes:\nfirst line\n\nlast line~\n"
                      "EDes:\nfirst key~\nfirst description\n\nend~\n"
                      "EDes:\nsecond key~\nsecond description~\n"
                      "Aff : 0 1 2 3 4\nVals: 1 2\nFlag: 0 0 0 0\n";
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  MYSQL *connection, *saved_conn = conn;
  struct char_data owner, pet;
  struct obj_data *saved_objects, *obj;
  bool rejected = true, text_preserved = true, graph_preserved;
  size_t index;
  int pass;
  char container_payload[256];

  if (enabled == NULL || strcmp(enabled, "1") != 0)
    return;
  connection = open_test_database();
  CuAssertPtrNotNull(tc, connection);
  clear_char(&owner);
  clear_char(&pet);
  owner.player.name = CuMutableString("CodecOwner");
  SET_BIT_AR(MOB_FLAGS(&pet), MOB_ISNPC);
  conn = connection;
  rejected = create_pet_snapshot_temporary_schema(connection) &&
             mysql_query(connection, "ALTER TABLE pet_save_objs "
                                     "ADD creation_date TIMESTAMP DEFAULT CURRENT_TIMESTAMP") == 0;
  for (index = 0; index < sizeof(invalid) / sizeof(invalid[0]); index++)
  {
    saved_objects = object_list;
    if (!pet_test_payload(connection, invalid[index]) ||
        pet_load_objs(&pet, &owner, 701) != PET_OBJECT_LOAD_FAILED || pet.carrying != NULL ||
        object_list != saved_objects ||
        query_single_int(connection, "SELECT COUNT(*) FROM pet_save_objs", -1) != 1)
      rejected = false;
    while (pet.carrying != NULL)
      extract_obj(pet.carrying);
  }
  text_preserved = pet_test_payload(connection, valid);
  for (pass = 0; pass < 2; pass++)
  {
    if (pet_load_objs(&pet, &owner, 701) != PET_OBJECT_LOAD_OK || (obj = pet.carrying) == NULL)
    {
      text_preserved = false;
      break;
    }
    text_preserved = text_preserved && !strcmp(obj->name, "final token") &&
                     obj->action_description != NULL &&
                     !strcmp(obj->action_description, "first line\n\nlast line") &&
                     obj->ex_description != NULL && obj->ex_description->next != NULL &&
                     !strcmp(obj->ex_description->keyword, "first key") &&
                     !strcmp(obj->ex_description->description, "first description\n\nend") &&
                     !strcmp(obj->ex_description->next->keyword, "second key");
    if (pass == 0)
      text_preserved = text_preserved &&
                       mysql_query(connection, "DELETE FROM pet_save_objs") == 0 &&
                       objsave_save_obj_record_db_pet(obj, &pet, &owner, 701, 0) == 1;
    while (pet.carrying != NULL)
      extract_obj(pet.carrying);
  }
  /* An incompatible worn container falls back to inventory with its contents. */
  snprintf(container_payload, sizeof(container_payload),
           "#-1\nName: child\nLoc : -1\n#-1\nName: bag\nType: %d\nLoc : %d\n", ITEM_CONTAINER,
           WEAR_HEAD + 1);
  graph_preserved = pet_test_payload(connection, container_payload) &&
                    pet_load_objs(&pet, &owner, 701) == PET_OBJECT_LOAD_OK &&
                    pet.carrying != NULL && pet.carrying->contains != NULL &&
                    !strcmp(pet.carrying->contains->name, "child");
  /* The recursive writer's row order remains authoritative if timestamps tie
   * or the wall clock moves backwards during a snapshot. */
  graph_preserved =
      graph_preserved && mysql_query(connection, "DELETE FROM pet_save_objs") == 0 &&
      pet_save_objs(&pet, &owner, 701) &&
      query_single_int(connection, "SELECT COUNT(*) FROM pet_save_objs", -1) == 2 &&
      mysql_query(connection, "UPDATE pet_save_objs SET creation_date="
                              "TIMESTAMP('2026-09-08 12:00:00') - INTERVAL idnum SECOND") == 0;
  while (pet.carrying != NULL)
    extract_obj(pet.carrying);
  graph_preserved = graph_preserved && pet_load_objs(&pet, &owner, 701) == PET_OBJECT_LOAD_OK &&
                    pet.carrying != NULL && pet.carrying->contains != NULL &&
                    !strcmp(pet.carrying->name, "bag") &&
                    !strcmp(pet.carrying->contains->name, "child");
  while (pet.carrying != NULL)
    extract_obj(pet.carrying);
  conn = saved_conn;
  mysql_close(connection);
  CuAssertTrue(tc, rejected);
  CuAssertTrue(tc, text_preserved);
  CuAssertTrue(tc, graph_preserved);
}

/* A reused character name must not hand an earlier character's saved pets to
 * the new owner: the pfile identity and its creation time bind each row. */
void Test_pet_snapshot_binds_saved_rows_to_the_pfile_owner(CuTest *tc)
{
  struct pet_save_fixture original;
  struct pet_save_fixture successor;
  const char *enabled;
  MYSQL *connection;
  MYSQL *saved_conn;
  bool saved_available;
  bool schema_created;
  bool saved_original;
  bool saved_successor;
  bool foreign_rows_skipped;
  int bound_rows;
  int retained_rows;
  int successor_rows;
  int retained_objects;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }

  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  schema_created = create_pet_snapshot_temporary_schema(connection);

  initialize_pet_save_fixture(&original);
  GET_IDNUM(&original.owner) = 4001;
  original.owner.player.time.birth = (time_t)1000;
  saved_original = schema_created && save_char_pets(&original.owner);
  bound_rows = query_single_int(
      connection, "SELECT COUNT(*) FROM pet_data WHERE owner_id = 4001 AND owner_created = 1000",
      -1);

  /* The same name and reused pfile number, created later: a different owner. */
  initialize_pet_save_fixture(&successor);
  GET_IDNUM(&successor.owner) = 4001;
  successor.owner.player.time.birth = (time_t)2000;
  saved_successor = save_char_pets(&successor.owner);
  retained_rows = query_single_int(
      connection, "SELECT COUNT(*) FROM pet_data WHERE owner_id = 4001 AND owner_created = 1000",
      -1);
  successor_rows = query_single_int(
      connection, "SELECT COUNT(*) FROM pet_data WHERE owner_id = 4001 AND owner_created = 2000",
      -1);
  retained_objects =
      query_single_int(connection,
                       "SELECT COUNT(*) FROM pet_data AS pet JOIN pet_save_objs AS object "
                       "ON object.pet_idnum = pet.pet_data_id "
                       "WHERE pet.owner_created = 1000",
                       -1);

  /* Only the earlier owner's rows remain, and restore must not adopt them. */
  foreign_rows_skipped =
      mysql_query(connection, "DELETE FROM pet_data WHERE owner_created = 2000") == 0;
  successor.owner.pet_roster_load_state = PET_ROSTER_UNLOADED;
  successor.owner.followers = NULL;
  IN_ROOM(&successor.owner) = 0;
  load_char_pets(&successor.owner);
  foreign_rows_skipped = foreign_rows_skipped &&
                         successor.owner.pet_roster_load_state == PET_ROSTER_LOADED &&
                         successor.owner.followers == NULL &&
                         query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1) == 2;

  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, schema_created);
  CuAssertTrue(tc, saved_original);
  CuAssertIntEquals(tc, 2, bound_rows);
  CuAssertTrue(tc, saved_successor);
  CuAssertIntEquals(tc, 2, retained_rows);
  CuAssertIntEquals(tc, 2, successor_rows);
  CuAssertIntEquals(tc, 3, retained_objects);
  CuAssertTrue(tc, foreign_rows_skipped);
}

/* A rename moves only the owner name; the pfile binding still identifies the
 * pets, and a new character taking the freed name inherits nothing. */
void Test_pet_rows_follow_a_renamed_owner_and_ignore_the_freed_name(CuTest *tc)
{
  struct pet_save_fixture renamed;
  struct pet_save_fixture newcomer;
  const char *enabled;
  MYSQL *connection;
  MYSQL *saved_conn;
  bool saved_available;
  bool schema_created;
  bool saved_before_rename;
  bool saved_after_rename;
  bool newcomer_saved;
  int renamed_rows;
  int surviving_rows;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }

  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  schema_created = create_pet_snapshot_temporary_schema(connection);

  initialize_pet_save_fixture(&renamed);
  renamed.owner.player.name = CuMutableString("OldName");
  GET_IDNUM(&renamed.owner) = 7001;
  renamed.owner.player.time.birth = (time_t)500;
  saved_before_rename = schema_created && save_char_pets(&renamed.owner);

  /* This is exactly what src/player/player_rename.c rewrites for the pet tables. */
  saved_after_rename =
      mysql_query(connection, "UPDATE pet_data SET owner_name = 'NewName'") == 0 &&
      mysql_query(connection, "UPDATE pet_save_objs SET owner_name = 'NewName'") == 0;
  renamed.owner.player.name = CuMutableString("NewName");
  renamed.timed_affect.duration = 30;
  saved_after_rename = saved_after_rename && save_char_pets(&renamed.owner);
  renamed_rows = query_single_int(
      connection, "SELECT COUNT(*) FROM pet_data WHERE owner_name = 'NewName' AND owner_id = 7001",
      -1);

  /* A different character created with the freed name owns none of them. */
  initialize_pet_save_fixture(&newcomer);
  newcomer.owner.player.name = CuMutableString("OldName");
  newcomer.owner.followers = NULL;
  GET_IDNUM(&newcomer.owner) = 7002;
  newcomer.owner.player.time.birth = (time_t)600;
  newcomer_saved = save_char_pets(&newcomer.owner);
  surviving_rows = query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1);

  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, schema_created);
  CuAssertTrue(tc, saved_before_rename);
  CuAssertTrue(tc, saved_after_rename);
  CuAssertIntEquals(tc, 2, renamed_rows);
  CuAssertTrue(tc, newcomer_saved);
  CuAssertIntEquals(tc, 2, surviving_rows);
}

void Test_pet_snapshot_save_commits_whole_owner_and_rolls_back_every_query_failure(CuTest *tc)
{
  struct pet_save_fixture fixture;
  const char *enabled;
  const char *loop_count_text;
  MYSQL *connection;
  MYSQL *saved_conn;
  struct descriptor_data *saved_descriptor_list;
  struct char_data *saved_characters = character_list;
  bool saved_available;
  bool schema_created;
  bool seeded;
  bool snapshot_saved;
  bool rollback_coverage_passed;
  bool overflow_rollback_passed;
  bool repeated_saves_passed;
  bool forced_save_result;
  bool stable_ids_passed;
  long first_pet_id;
  long second_pet_id;
  char *oversized_object_name;
  int save_query_count;
  int pet_rows;
  int object_rows;
  int linked_rows;
  int quoted_pet_rows;
  int runtime_rows;
  int quoted_payload_rows;
  int old_rows;
  int failure_query;
  int repeat_count;
  int repeat_index;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }

  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  initialize_pet_save_fixture(&fixture);
  character_list = &fixture.owner;
  IN_ROOM(&fixture.owner) = 0;
  schema_created = create_pet_snapshot_temporary_schema(connection);
  seeded = schema_created && reset_old_pet_snapshot(connection);
  saved_descriptor_list = descriptor_list;
  descriptor_list = &fixture.descriptor;
  mysql_query_counter_reset();
  snapshot_saved = seeded && save_player_pets();
  save_query_count = (int)mysql_query_counter_value();
  first_pet_id = fixture.first_pet.pet_data_id;
  second_pet_id = fixture.second_pet.pet_data_id;
  stable_ids_passed = first_pet_id > 0 && second_pet_id > 0 && first_pet_id != second_pet_id;
  descriptor_list = saved_descriptor_list;
  pet_rows = query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1);
  object_rows = query_single_int(connection, "SELECT COUNT(*) FROM pet_save_objs", -1);
  linked_rows =
      query_single_int(connection,
                       "SELECT COUNT(*) FROM pet_data AS pet JOIN pet_save_objs AS object "
                       "ON object.pet_idnum = pet.pet_data_id "
                       "WHERE pet.owner_name = 'SnapshotOwner' "
                       "AND object.owner_name = 'SnapshotOwner'",
                       -1);
  runtime_rows =
      query_single_int(connection,
                       "SELECT COUNT(*) FROM pet_data WHERE owner_name = 'SnapshotOwner' "
                       "AND runtime_state IS NOT NULL AND runtime_state <> ''",
                       -1);
  quoted_pet_rows =
      query_single_int(connection,
                       "SELECT COUNT(*) FROM pet_data WHERE LOCATE(CHAR(39), pet_name) > 0 "
                       "AND LOCATE(CHAR(39), pet_sdesc) > 0 AND LOCATE(CHAR(39), pet_ldesc) > 0 "
                       "AND LOCATE(CHAR(39), pet_ddesc) > 0",
                       -1);
  quoted_payload_rows = query_single_int(
      connection, "SELECT COUNT(*) FROM pet_save_objs WHERE LOCATE(CHAR(39), serialized_obj) > 0",
      -1);
  old_rows = query_single_int(
      connection, "SELECT COUNT(*) FROM pet_data WHERE pet_data_id = 700 OR pet_name = 'OldPet'",
      -1);

  rollback_coverage_passed = snapshot_saved && save_query_count == 9;
  for (failure_query = 1; rollback_coverage_passed && failure_query <= save_query_count;
       failure_query++)
  {
    fixture.timed_affect.duration = 12 + failure_query;
    if (!reset_old_pet_snapshot(connection))
    {
      rollback_coverage_passed = false;
      break;
    }
    mysql_query_counter_reset();
    mysql_test_fail_nth_query((unsigned int)failure_query);
    forced_save_result = save_char_pets(&fixture.owner);
    mysql_test_clear_query_failure();
    stable_ids_passed = stable_ids_passed && fixture.first_pet.pet_data_id == first_pet_id &&
                        fixture.second_pet.pet_data_id == second_pet_id;
    if (forced_save_result || !old_pet_snapshot_is_intact(connection))
      rollback_coverage_passed = false;
  }

  oversized_object_name = malloc(40000);
  overflow_rollback_passed = oversized_object_name != NULL;
  if (overflow_rollback_passed)
  {
    memset(oversized_object_name, 'x', 39999);
    oversized_object_name[39999] = '\0';
    overflow_rollback_passed = reset_old_pet_snapshot(connection);
    fixture.equipped_object.name = oversized_object_name;
    forced_save_result = save_char_pets(&fixture.owner);
    overflow_rollback_passed =
        overflow_rollback_passed && !forced_save_result && old_pet_snapshot_is_intact(connection);
    fixture.equipped_object.name = CuMutableString("pet's test collar");
    free(oversized_object_name);
  }

  loop_count_text = getenv("LUMINARI_TEST_PET_SAVE_LOOPS");
  repeat_count = loop_count_text ? parse_int(loop_count_text) : 3;
  if (repeat_count < 1)
    repeat_count = 1;
  if (repeat_count > 10000)
    repeat_count = 10000;
  repeated_saves_passed = true;
  for (repeat_index = 0; repeated_saves_passed && repeat_index < repeat_count; repeat_index++)
  {
    fixture.timed_affect.duration = 120 - (repeat_index % 100);
    repeated_saves_passed = save_char_pets(&fixture.owner);
    stable_ids_passed = stable_ids_passed && fixture.first_pet.pet_data_id == first_pet_id &&
                        fixture.second_pet.pet_data_id == second_pet_id;
  }
  repeated_saves_passed =
      repeated_saves_passed &&
      query_single_int(connection,
                       "SELECT COUNT(*) FROM pet_data AS pet JOIN pet_save_objs AS object "
                       "ON object.pet_idnum = pet.pet_data_id "
                       "WHERE pet.owner_name = 'SnapshotOwner' "
                       "AND object.owner_name = 'SnapshotOwner'",
                       -1) == 3;

  mysql_test_clear_query_failure();
  character_list = saved_characters;
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, schema_created);
  CuAssertTrue(tc, seeded);
  CuAssertTrue(tc, snapshot_saved);
  CuAssertIntEquals(tc, 9, save_query_count);
  CuAssertIntEquals(tc, 2, pet_rows);
  CuAssertIntEquals(tc, 3, object_rows);
  CuAssertIntEquals(tc, 3, linked_rows);
  CuAssertIntEquals(tc, 2, runtime_rows);
  CuAssertIntEquals(tc, 2, quoted_pet_rows);
  CuAssertIntEquals(tc, 3, quoted_payload_rows);
  CuAssertIntEquals(tc, 0, old_rows);
  CuAssertTrue(tc, rollback_coverage_passed);
  CuAssertTrue(tc, overflow_rollback_passed);
  CuAssertTrue(tc, repeated_saves_passed);
  CuAssertTrue(tc, stable_ids_passed);
}

void Test_pet_snapshot_lifecycle_handles_disconnect_and_follower_removal(CuTest *tc)
{
  struct pet_save_fixture fixture;
  const char *enabled;
  MYSQL *connection;
  MYSQL *saved_conn;
  struct descriptor_data *saved_descriptor_list;
  struct char_data *saved_characters = character_list;
  bool saved_available;
  bool schema_created;
  bool initial_saved;
  bool disconnected_saved;
  bool detached_saved;
  bool queued_extraction_saved;
  bool followers_removed;
  int initial_save_queries;
  int disconnected_save_queries;
  int detached_save_queries;
  int removal_save_queries;
  int initial_pet_rows;
  int initial_object_rows;
  int final_pet_rows;
  int final_object_rows;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }

  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  saved_descriptor_list = descriptor_list;
  conn = connection;
  mysql_available = true;
  initialize_pet_save_fixture(&fixture);
  character_list = &fixture.owner;
  IN_ROOM(&fixture.owner) = 0;
  descriptor_list = &fixture.descriptor;

  schema_created = create_pet_snapshot_temporary_schema(connection);
  mysql_query_counter_reset();
  initial_saved = schema_created && save_player_pets();
  initial_save_queries = (int)mysql_query_counter_value();
  initial_pet_rows = query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1);
  initial_object_rows = query_single_int(connection, "SELECT COUNT(*) FROM pet_save_objs", -1);

  STATE(&fixture.descriptor) = CON_DISCONNECT;
  fixture.timed_affect.duration--;
  mysql_query_counter_reset();
  disconnected_saved = save_player_pets();
  disconnected_save_queries = (int)mysql_query_counter_value();
  disconnected_saved = disconnected_saved && disconnected_save_queries == 9 &&
                       query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1) == 2 &&
                       query_single_int(connection, "SELECT COUNT(*) FROM pet_save_objs", -1) == 3;

  fixture.owner.desc = NULL;
  fixture.descriptor.character = NULL;
  mysql_query_counter_reset();
  detached_saved = save_char_pets(&fixture.owner);
  detached_save_queries = (int)mysql_query_counter_value();
  detached_saved = detached_saved && detached_save_queries == 0 &&
                   query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1) == 2 &&
                   query_single_int(connection, "SELECT COUNT(*) FROM pet_save_objs", -1) == 3;

  SET_BIT_AR(MOB_FLAGS(&fixture.first_pet), MOB_NOTDEADYET);
  queued_extraction_saved = save_char_pets(&fixture.owner) &&
                            query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1) == 1;
  fixture.owner.followers = NULL;
  mysql_query_counter_reset();
  followers_removed = save_char_pets(&fixture.owner);
  removal_save_queries = (int)mysql_query_counter_value();
  final_pet_rows = query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1);
  final_object_rows = query_single_int(connection, "SELECT COUNT(*) FROM pet_save_objs", -1);

  mysql_test_clear_query_failure();
  descriptor_list = saved_descriptor_list;
  character_list = saved_characters;
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, schema_created);
  CuAssertTrue(tc, initial_saved);
  CuAssertIntEquals(tc, 9, initial_save_queries);
  CuAssertIntEquals(tc, 2, initial_pet_rows);
  CuAssertIntEquals(tc, 3, initial_object_rows);
  CuAssertTrue(tc, disconnected_saved);
  CuAssertIntEquals(tc, 9, disconnected_save_queries);
  CuAssertTrue(tc, detached_saved);
  CuAssertTrue(tc, queued_extraction_saved);
  CuAssertIntEquals(tc, 0, detached_save_queries);
  CuAssertTrue(tc, followers_removed);
  CuAssertIntEquals(tc, 4, removal_save_queries);
  CuAssertIntEquals(tc, 0, final_pet_rows);
  CuAssertIntEquals(tc, 0, final_object_rows);
}

/* Real prototypes, one room, and the database: the deadline round trip,
 * expired active and stored rows, session summons, and keeper refusal all run
 * through save_char_pets(), load_char_pets(), pet_store_pet(), and
 * pet_retrieve_stored(), the same path disconnect, reboot, and copyover use. */
struct pet_lifetime_world
{
  struct char_data prototypes[2];
  struct index_data indexes[2];
  struct room_data room;
  struct zone_data zone;
  struct char_data *saved_proto;
  struct index_data *saved_index;
  struct room_data *saved_world;
  struct zone_data *saved_zones;
  mob_rnum saved_top;
  room_rnum saved_top_of_world;
  zone_rnum saved_top_of_zone;
};

static void begin_pet_lifetime_world(struct pet_lifetime_world *w)
{
  int i;

  memset(w, 0, sizeof(*w));
  w->saved_proto = mob_proto;
  w->saved_index = mob_index;
  w->saved_world = world;
  w->saved_zones = zone_table;
  w->saved_top = top_of_mobt;
  w->saved_top_of_world = top_of_world;
  w->saved_top_of_zone = top_of_zone_table;
  if (!event_runtime_is_initialized())
    event_init();
  /* real_mobile() searches a sorted index; the decoy vnum is the larger one. */
  w->indexes[0].vnum = 1;
  w->indexes[1].vnum = PET_MISLEAD_DECOY;
  for (i = 0; i < 2; i++)
  {
    clear_char(&w->prototypes[i]);
    SET_BIT_AR(MOB_FLAGS(&w->prototypes[i]), MOB_ISNPC);
    GET_MOB_RNUM(&w->prototypes[i]) = i;
    w->prototypes[i].player.name = CuMutableString(i == 0 ? "lifetime hound" : "lifetime decoy");
    w->prototypes[i].player.short_descr = CuMutableString(i == 0 ? "a lifetime hound" : "a decoy");
    w->prototypes[i].player.long_descr = CuMutableString("A lifetime fixture stands here.");
    GET_LEVEL(&w->prototypes[i]) = 5;
    GET_HIT(&w->prototypes[i]) = 10;
    GET_PSP(&w->prototypes[i]) = 10;
    GET_MAX_HIT(&w->prototypes[i]) = 10;
    GET_POS(&w->prototypes[i]) = POS_STANDING;
  }
  w->room.number = 100;
  w->room.zone = 0;
  w->room.sector_type = SECT_INSIDE;
  w->room.name = CuMutableString("Lifetime room");
  w->room.description = CuMutableString("A lifetime fixture room.\r\n");
  w->zone.number = 0;
  w->zone.bot = 0;
  w->zone.top = 30000;
  mob_proto = w->prototypes;
  mob_index = w->indexes;
  top_of_mobt = 1;
  world = &w->room;
  top_of_world = 0;
  zone_table = &w->zone;
  top_of_zone_table = 0;
}

static void end_pet_lifetime_world(struct pet_lifetime_world *w)
{
  mob_proto = w->saved_proto;
  mob_index = w->saved_index;
  top_of_mobt = w->saved_top;
  world = w->saved_world;
  top_of_world = w->saved_top_of_world;
  zone_table = w->saved_zones;
  top_of_zone_table = w->saved_top_of_zone;
}

static int count_followers(struct char_data *owner)
{
  struct follow_type *f;
  int count = 0;

  for (f = owner->followers; f; f = f->next)
    count++;
  return count;
}

static void extract_all_followers(struct char_data *owner)
{
  struct follow_type *f;
  struct follow_type *next;

  for (f = owner->followers; f; f = next)
  {
    next = f->next;
    if (f->follower)
      extract_char(f->follower);
  }
  extract_pending_chars();
}

void Test_pet_familiar_restore_reports_critical_injury_without_healing(CuTest *tc)
{
  struct pet_save_fixture fixture;
  struct pet_lifetime_world w;
  struct char_data *pet;
  struct char_data *saved_characters = character_list;
  MYSQL *connection, *saved_conn = conn;
  bool saved_available = mysql_available;
  bool saved, restored, reported;
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");

  if (enabled == NULL || strcmp(enabled, "1") != 0)
    return;
  connection = open_test_database();
  CuAssertPtrNotNull(tc, connection);
  conn = connection;
  mysql_available = true;
  begin_pet_lifetime_world(&w);
  initialize_pet_save_fixture(&fixture);
  fixture.owner.followers = &fixture.first_follower;
  fixture.first_follower.next = NULL;
  fixture.first_pet.equipment[0] = NULL;
  fixture.first_pet.affected = NULL;
  fixture.first_pet.master = &fixture.owner;
  SET_BIT_AR(MOB_FLAGS(&fixture.first_pet), MOB_C_FAMILIAR);
  GET_MOB_RNUM(&fixture.first_pet) = 0;
  GET_HIT(&fixture.first_pet) = -8;
  GET_REAL_MAX_HIT(&fixture.first_pet) = GET_MAX_HIT(&fixture.first_pet) = 101;
  GET_POS(&fixture.owner) = POS_STANDING;
  IN_ROOM(&fixture.owner) = 0;
  w.room.people = &fixture.owner;
  fixture.descriptor.output = fixture.descriptor.small_outbuf;
  fixture.descriptor.bufspace = SMALL_BUFSIZE - 1;
  fixture.descriptor.pProtocol = ProtocolCreate();
  saved = create_pet_snapshot_temporary_schema(connection) && save_char_pets(&fixture.owner);
  fixture.owner.followers = NULL;
  fixture.owner.pet_roster_load_state = PET_ROSTER_UNLOADED;
  load_char_pets(&fixture.owner);
  pet = fixture.owner.followers != NULL ? fixture.owner.followers->follower : NULL;
  restored = fixture.owner.pet_roster_load_state == PET_ROSTER_LOADED && pet != NULL &&
             GET_HIT(pet) == -8 && GET_MAX_HIT(pet) == 101 && GET_POS(pet) == POS_MORTALLYW &&
             MOB_FLAGGED(pet, MOB_C_FAMILIAR) && pet->master == &fixture.owner;
  reported = strstr(fixture.descriptor.output, "critically wounded (-8/101") != NULL &&
             strstr(fixture.descriptor.output, "needs healing") != NULL;
  extract_all_followers(&fixture.owner);
  domain_event_world_forget_character(&fixture.owner);
  ProtocolDestroy(fixture.descriptor.pProtocol);
  character_list = saved_characters;
  end_pet_lifetime_world(&w);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);
  CuAssertTrue(tc, saved);
  CuAssertTrue(tc, restored);
  CuAssertTrue(tc, reported);
}

void Test_pet_lifetime_survives_snapshot_restore_and_keeper_release(CuTest *tc)
{
  struct pet_save_fixture fixture;
  struct pet_lifetime_world w;
  struct char_data session_pet;
  struct follow_type session_follower;
  struct char_data *saved_characters = character_list;
  struct char_data *pet;
  struct char_data *reclaimed;
  struct follow_type *f;
  struct mud_event_data *event;
  MYSQL *connection;
  MYSQL *saved_conn;
  const char *enabled;
  const char *reason;
  char query[512];
  long long now;
  long remaining = -1;
  int restored_control_duration = -1;
  bool saved_available;
  bool schema_created;
  bool initial_saved;
  bool session_not_saved;
  bool deadline_saved;
  bool restored_pair;
  bool expired_marked;
  bool expired_dropped;
  bool expired_row_removed;
  bool keeper_refuses_deadline;
  bool keeper_refuses_session;
  bool stable_rows_seeded;
  bool spent_stored_released;
  bool live_stored_reclaimed;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }
  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  begin_pet_lifetime_world(&w);
  initialize_pet_save_fixture(&fixture);
  /* Restore creates real objects; keep this roster gear-free. */
  fixture.first_pet.equipment[0] = NULL;
  fixture.second_pet.carrying = NULL;
  fixture.inventory_object.carried_by = NULL;
  fixture.owner.desc = NULL;
  fixture.descriptor.character = NULL;
  IN_ROOM(&fixture.owner) = 0;
  w.room.people = &fixture.owner;
  GET_MOB_RNUM(&fixture.first_pet) = 0;
  GET_MOB_RNUM(&fixture.second_pet) = 0;
  /* Login restore is bounded by admission; two general followers need Charisma. */
  GET_CHA(&fixture.owner) = 14;
  /* first_pet: timed control (charm affect).  second_pet: 90 second deadline.
   * session_pet: an ordinary summon with neither. */
  attach_mud_event(new_mud_event(ePURGEMOB, &fixture.second_pet, NULL), (long)90 * PASSES_PER_SEC);
  clear_char(&session_pet);
  SET_BIT_AR(MOB_FLAGS(&session_pet), MOB_ISNPC);
  SET_BIT_AR(AFF_FLAGS(&session_pet), AFF_CHARM);
  GET_MOB_RNUM(&session_pet) = 0;
  session_pet.player.name = CuMutableString("session summon");
  session_pet.pet_source_spell = SPELL_SUMMON_CREATURE_1;
  memset(&session_follower, 0, sizeof(session_follower));
  session_follower.follower = &session_pet;
  fixture.second_follower.next = &session_follower;
  now = (long long)time(NULL);

  schema_created = create_pet_snapshot_temporary_schema(connection);
  initial_saved = schema_created && save_char_pets(&fixture.owner);
  session_not_saved = query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1) == 2;
  /* Exactly one row carries a deadline, and it is the absolute real time. */
  snprintf(query, sizeof(query),
           "SELECT COUNT(*) FROM pet_data WHERE CAST(SUBSTRING(REGEXP_SUBSTR(runtime_state, "
           "'T 1 [0-9]+'), 5) AS SIGNED) BETWEEN %lld AND %lld",
           now + 89, now + 92);
  deadline_saved = query_single_int(connection, query, -1) == 1;

  /* Relog: the deadline follower returns with a fresh event, control intact. */
  fixture.owner.followers = NULL;
  fixture.owner.pet_roster_load_state = PET_ROSTER_UNLOADED;
  load_char_pets(&fixture.owner);
  restored_pair = fixture.owner.pet_roster_load_state == PET_ROSTER_LOADED &&
                  count_followers(&fixture.owner) == 2;
  for (f = fixture.owner.followers; f; f = f->next)
  {
    pet = f->follower;
    event = char_has_mud_event(pet, ePURGEMOB);
    if (mud_event_is_live(event))
      remaining = mud_event_remaining(event);
    else if (pet->affected && IS_SET_AR(pet->affected->bitvector, AFF_CHARM))
      restored_control_duration = pet->affected->duration;
  }
  extract_all_followers(&fixture.owner);

  /* The deadline passes offline: the row is refused and the next snapshot
   * drops it while the roster is still considered fully restored. */
  snprintf(query, sizeof(query),
           "UPDATE pet_data SET runtime_state = REGEXP_REPLACE(runtime_state, 'T 1 [0-9]+', "
           "'T 1 %lld') WHERE pet_state = %d",
           now - 5, PET_STATE_ACTIVE);
  expired_marked = mysql_query(connection, query) == 0 && mysql_affected_rows(connection) == 1;
  fixture.owner.followers = NULL;
  fixture.owner.pet_roster_load_state = PET_ROSTER_UNLOADED;
  load_char_pets(&fixture.owner);
  expired_dropped = fixture.owner.pet_roster_load_state == PET_ROSTER_LOADED &&
                    count_followers(&fixture.owner) == 1 &&
                    query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1) == 2;
  expired_row_removed = save_char_pets(&fixture.owner) &&
                        query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1) == 1;
  extract_all_followers(&fixture.owner);
  fixture.owner.followers = NULL;

  /* The keeper boards neither a deadline follower nor a session summon. */
  keeper_refuses_deadline = !pet_store_pet(&fixture.owner, &fixture.second_pet);
  keeper_refuses_session = !pet_store_pet(&fixture.owner, &session_pet);
  keeper_refuses_session = keeper_refuses_session &&
                           query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1) == 1;

  /* A decoy stabled before the policy existed is spent: reclaiming it releases
   * the slot.  A durable stored follower still comes back. */
  snprintf(query, sizeof(query),
           "INSERT INTO pet_data (pet_data_id, owner_name, vnum, level, hp, max_hp, str, con, "
           "dex, ac, intel, wis, cha, pet_state) VALUES "
           "(900, 'SnapshotOwner', %d, 1, 10, 10, 10, 10, 10, 10, 10, 10, 10, %d), "
           "(901, 'SnapshotOwner', 1, 1, 10, 10, 10, 10, 10, 10, 10, 10, 10, %d)",
           PET_MISLEAD_DECOY, PET_STATE_STORED, PET_STATE_STORED);
  stable_rows_seeded = mysql_query(connection, query) == 0;
  reason = NULL;
  reclaimed = pet_retrieve_stored(&fixture.owner, 900, &reason);
  spent_stored_released =
      reclaimed == NULL && reason != NULL && strstr(reason, "released") != NULL &&
      query_single_int(connection, "SELECT COUNT(*) FROM pet_data WHERE pet_data_id = 900", -1) ==
          0;
  reason = NULL;
  reclaimed = pet_retrieve_stored(&fixture.owner, 901, &reason);
  snprintf(query, sizeof(query),
           "SELECT COUNT(*) FROM pet_data WHERE pet_data_id = 901 AND pet_state = %d",
           PET_STATE_ACTIVE);
  live_stored_reclaimed = reclaimed != NULL && reason == NULL &&
                          reclaimed->master == &fixture.owner && IN_ROOM(reclaimed) == 0 &&
                          query_single_int(connection, query, -1) == 1;
  extract_all_followers(&fixture.owner);
  fixture.owner.followers = NULL;

  clear_char_event_list(&fixture.second_pet);
  domain_event_world_forget_character(&fixture.owner);
  w.room.people = NULL;
  character_list = saved_characters;
  end_pet_lifetime_world(&w);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, schema_created);
  CuAssertTrue(tc, initial_saved);
  CuAssertTrue(tc, session_not_saved);
  CuAssertTrue(tc, deadline_saved);
  CuAssertTrue(tc, restored_pair);
  CuAssertTrue(tc, remaining >= 85L * PASSES_PER_SEC && remaining <= 92L * PASSES_PER_SEC);
  CuAssertIntEquals(tc, 12, restored_control_duration);
  CuAssertTrue(tc, expired_marked);
  CuAssertTrue(tc, expired_dropped);
  CuAssertTrue(tc, expired_row_removed);
  CuAssertTrue(tc, keeper_refuses_deadline);
  CuAssertTrue(tc, keeper_refuses_session);
  CuAssertTrue(tc, stable_rows_seeded);
  CuAssertTrue(tc, spent_stored_released);
  CuAssertTrue(tc, live_stored_reclaimed);
}

/* The rows of the test owner in the real pet tables, for the tests that
 * really lose their connection: a TEMPORARY table goes with its session. */
static void remove_real_pet_rows(MYSQL *connection)
{
  mysql_query(connection, "DELETE FROM pet_save_objs WHERE owner_name = 'SnapshotOwner'");
  mysql_query(connection, "DELETE FROM pet_data WHERE owner_name = 'SnapshotOwner'");
}

static int real_pet_state(MYSQL *connection, long int pet_id)
{
  char query[128];

  snprintf(query, sizeof(query),
           "SELECT pet_state FROM pet_data WHERE pet_data_id = %ld LOCK IN SHARE MODE", pet_id);
  return query_single_int(connection, query, -1);
}

/* A pet save whose connection drops among its rows is lost whole: the rows
 * after the drop are not written on their own beside the last snapshot. */
void Test_pet_snapshot_save_is_lost_whole_with_its_connection(CuTest *tc)
{
  struct pet_save_fixture fixture;
  MYSQL *connection;
  MYSQL *observer;
  MYSQL *saved_conn;
  const char *enabled;
  bool saved_available;
  bool first_saved;
  bool dropped_save_failed;
  bool retry_saved;
  int rows_before;
  int objects_before;
  int rows_after_drop;
  int objects_after_drop;
  int rows_after_retry;
  int objects_after_retry;
  int saved_hit;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }
  connection = open_test_database();
  observer = open_test_database();
  if (connection == NULL || observer == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  initialize_pet_save_fixture(&fixture);
  remove_real_pet_rows(connection);

  first_saved = save_char_pets(&fixture.owner);
  rows_before = query_single_int(
      observer, "SELECT COUNT(*) FROM pet_data WHERE owner_name = 'SnapshotOwner'", -1);
  objects_before = query_single_int(
      observer, "SELECT COUNT(*) FROM pet_save_objs WHERE owner_name = 'SnapshotOwner'", -1);

  /* The roster changed; the connection goes at the second of its three
   * object rows. */
  GET_HIT(&fixture.first_pet) = 33;
  mysql_test_drop_connection_at("INSERT INTO pet_save_objs", 2, FALSE);
  dropped_save_failed = !save_char_pets(&fixture.owner);
  mysql_test_drop_connection_at(NULL, 0, FALSE);
  rows_after_drop = query_single_int(observer,
                                     "SELECT COUNT(*) FROM pet_data WHERE owner_name = "
                                     "'SnapshotOwner' LOCK IN SHARE MODE",
                                     -1);
  objects_after_drop = query_single_int(observer,
                                        "SELECT COUNT(*) FROM pet_save_objs WHERE owner_name = "
                                        "'SnapshotOwner' LOCK IN SHARE MODE",
                                        -1);

  retry_saved = save_char_pets(&fixture.owner);
  rows_after_retry = query_single_int(
      observer, "SELECT COUNT(*) FROM pet_data WHERE owner_name = 'SnapshotOwner'", -1);
  objects_after_retry = query_single_int(
      observer, "SELECT COUNT(*) FROM pet_save_objs WHERE owner_name = 'SnapshotOwner'", -1);
  saved_hit = query_single_int(
      observer, "SELECT MIN(hp) FROM pet_data WHERE owner_name = 'SnapshotOwner'", -1);

  remove_real_pet_rows(connection);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(observer);
  mysql_close(connection);

  CuAssertTrue(tc, first_saved);
  CuAssertIntEquals(tc, 2, rows_before);
  CuAssertIntEquals(tc, 3, objects_before);
  CuAssertTrue(tc, dropped_save_failed);
  CuAssertIntEquals(tc, 2, rows_after_drop);
  CuAssertIntEquals(tc, 3, objects_after_drop);
  CuAssertTrue(tc, retry_saved);
  CuAssertIntEquals(tc, 2, rows_after_retry);
  CuAssertIntEquals(tc, 3, objects_after_retry);
  CuAssertIntEquals(tc, 33, saved_hit);
}

/* A pet's object keeps its record when an extra description does not fit
 * it: the description is left out, as it is for a player's object, and the
 * pet save goes through. */
void Test_pet_object_record_leaves_out_an_extra_description_that_does_not_fit(CuTest *tc)
{
  struct pet_save_fixture fixture;
  struct extra_descr_data extra = {0};
  MYSQL *connection;
  MYSQL *saved_conn;
  const char *enabled;
  bool saved_available;
  bool schema_created;
  bool saved;
  int object_rows;
  int collar_rows;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }
  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  initialize_pet_save_fixture(&fixture);
  extra.keyword = filled_string('k', 40000);
  extra.description = CuMutableString("A description.");
  fixture.equipped_object.ex_description = &extra;
  fixture.equipped_object.gear_spell_source = GEAR_SPELL_CRAFTED;
  fixture.equipped_object.wpn_spells[0] = (struct weapon_spells){SPELL_BARKSKIN, 5, 1, 0, 0};

  schema_created = create_pet_snapshot_temporary_schema(connection);
  saved = schema_created && save_char_pets(&fixture.owner);
  object_rows = query_single_int(connection, "SELECT COUNT(*) FROM pet_save_objs", -1);
  collar_rows = query_single_int(connection,
                                 "SELECT COUNT(*) FROM pet_save_objs WHERE serialized_obj LIKE "
                                 "'%test collar%' AND serialized_obj NOT LIKE '%EDes:%' "
                                 "AND serialized_obj LIKE '%GSpL: 2 1 1 %'",
                                 -1);

  fixture.equipped_object.ex_description = NULL;
  free(extra.keyword);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, schema_created);
  CuAssertTrue(tc, saved);
  CuAssertIntEquals(tc, 3, object_rows);
  CuAssertIntEquals(tc, 1, collar_rows);
}

/* An object with no prototype, told apart by its description. */
static struct obj_data *described_object(const char *short_description)
{
  struct obj_data *obj = create_obj();

  obj->short_description = strdup(short_description);
  return obj;
}

/* How many objects of that description the character carries. */
static int carried_count(const struct char_data *ch, const char *short_description)
{
  const struct obj_data *obj;
  int count = 0;

  for (obj = ch->carrying; obj != NULL; obj = obj->next_content)
    if (obj->short_description != NULL && strcmp(obj->short_description, short_description) == 0)
      count++;
  return count;
}

/* A sheath's weapons are stored under their owner's name, and a pet has no
 * rows there. A pet save writes them as the pet's own objects beside the
 * sheath, as a house save does; a worn sheath's go to the inventory, since the
 * loader refuses two records on one wear position. The restored pet carries
 * the weapons and an empty sheath. Before, the sheath came back empty and the
 * weapons were in no row. */
void Test_pet_save_stores_a_sheaths_weapons_as_its_own(CuTest *tc)
{
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  struct char_data owner, pet, restored;
  struct player_special_data specials = {0};
  struct obj_data *worn, *carried, *obj;
  MYSQL *connection, *saved_conn = conn;
  bool saved_available = mysql_available;
  bool saved, refused, loaded, worn_back, carried_back;
  int rows, worn_rows, total = 0;
  unsigned int query;

  if (enabled == NULL || strcmp(enabled, "1") != 0)
    return;
  connection = open_test_database();
  CuAssertPtrNotNull(tc, connection);
  conn = connection;
  mysql_available = true;
  clear_char(&owner);
  owner.player_specials = &specials;
  owner.player.name = CuMutableString("SheathOwner");
  clear_char(&pet);
  SET_BIT_AR(MOB_FLAGS(&pet), MOB_ISNPC);
  clear_char(&restored);
  SET_BIT_AR(MOB_FLAGS(&restored), MOB_ISNPC);

  /* A worn sheath with a blade and a shield, a carried one with a dagger. */
  worn = described_object("a worn sheath");
  SET_BIT_AR(GET_OBJ_WEAR(worn), ITEM_WEAR_SHEATH);
  obj_to_sheath(described_object("a sheathed blade"), worn, 1);
  obj_to_sheath(described_object("a slung shield"), worn, 2);
  equip_char(&pet, worn, WEAR_SHEATH);
  carried = described_object("a carried sheath");
  SET_BIT_AR(GET_OBJ_WEAR(carried), ITEM_WEAR_SHEATH);
  obj_to_sheath(described_object("a sheathed dagger"), carried, 1);
  obj_to_char(carried, &pet);

  saved = GET_EQ(&pet, WEAR_SHEATH) == worn && create_pet_snapshot_temporary_schema(connection);

  /* A weapon's row the database refuses fails the save, as any row does: the
   * blade's is the second record written, the shield's the third. */
  refused = saved;
  for (query = 2; query <= 3 && refused; query++)
  {
    mysql_test_fail_nth_query(query);
    refused = !pet_save_objs(&pet, &owner, 703);
    mysql_test_clear_query_failure();
    refused =
        refused &&
        query_single_int(connection, "SELECT COUNT(*) FROM pet_save_objs", -1) == (int)query - 1 &&
        mysql_query(connection, "DELETE FROM pet_save_objs") == 0;
  }

  saved = saved && pet_save_objs(&pet, &owner, 703);
  rows = query_single_int(connection, "SELECT COUNT(*) FROM pet_save_objs", -1);
  /* Only the worn sheath keeps a wear position: its weapons are inventory records. */
  worn_rows = query_single_int(
      connection, "SELECT COUNT(*) FROM pet_save_objs WHERE serialized_obj LIKE '%Loc : %'", -1);

  loaded = pet_load_objs(&restored, &owner, 703) == PET_OBJECT_LOAD_OK;
  obj = GET_EQ(&restored, WEAR_SHEATH);
  worn_back = obj != NULL && obj->short_description != NULL &&
              strcmp(obj->short_description, "a worn sheath") == 0 && obj->sheath_primary == NULL &&
              obj->sheath_secondary == NULL;
  for (obj = restored.carrying; obj != NULL; obj = obj->next_content)
    total++;
  carried_back = total == 4 && carried_count(&restored, "a carried sheath") == 1 &&
                 carried_count(&restored, "a sheathed blade") == 1 &&
                 carried_count(&restored, "a slung shield") == 1 &&
                 carried_count(&restored, "a sheathed dagger") == 1;
  for (obj = restored.carrying; obj != NULL; obj = obj->next_content)
    if (obj->sheath_primary != NULL || obj->sheath_secondary != NULL)
      carried_back = false;

  /* A sheath's extraction takes its weapons. */
  extract_obj(worn);
  while (pet.carrying != NULL)
    extract_obj(pet.carrying);
  if (GET_EQ(&restored, WEAR_SHEATH) != NULL)
    extract_obj(GET_EQ(&restored, WEAR_SHEATH));
  while (restored.carrying != NULL)
    extract_obj(restored.carrying);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, refused);
  CuAssertTrue(tc, saved);
  CuAssertIntEquals(tc, 5, rows);
  CuAssertIntEquals(tc, 1, worn_rows);
  CuAssertTrue(tc, loaded);
  CuAssertTrue(tc, worn_back);
  CuAssertTrue(tc, carried_back);
}

/* The keeper's COMMIT can go unanswered. The pet's row is read back before
 * the pet leaves play or enters it, so a follower is never both stabled and
 * following, or neither. */
void Test_pet_keeper_reads_back_a_commit_without_a_reply(CuTest *tc)
{
  struct pet_save_fixture fixture;
  struct pet_lifetime_world w;
  struct char_data *saved_characters = character_list;
  struct char_data *pet;
  MYSQL *connection;
  MYSQL *saved_conn;
  const char *enabled;
  const char *reason;
  char query[512];
  bool saved_available;
  bool seeded;
  bool reclaimed_after_lost_reply;
  bool stored_after_lost_reply;
  bool refused_after_rollback;
  bool kept_after_rollback;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }
  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  begin_pet_lifetime_world(&w);
  initialize_pet_save_fixture(&fixture);
  fixture.owner.followers = NULL;
  fixture.owner.desc = NULL;
  fixture.descriptor.character = NULL;
  IN_ROOM(&fixture.owner) = 0;
  w.room.people = &fixture.owner;
  GET_CHA(&fixture.owner) = 14;
  remove_real_pet_rows(connection);
  snprintf(query, sizeof(query),
           "INSERT INTO pet_data (pet_data_id, owner_name, vnum, level, hp, max_hp, str, con, "
           "dex, ac, intel, wis, cha, pet_name, pet_sdesc, pet_ldesc, pet_ddesc, pet_state) VALUES "
           "(913001, 'SnapshotOwner', 1, 1, 10, 10, 10, 10, 10, 10, 10, 10, 10, '', '', '', '', "
           "%d)",
           PET_STATE_STORED);
  seeded = mysql_query(connection, query) == 0;

  /* Reclaimed: the COMMIT landed and its reply was lost. The follower comes
   * out, and its row is active. */
  reason = NULL;
  mysql_test_drop_connection_at("COMMIT", 1, TRUE);
  pet = pet_retrieve_stored(&fixture.owner, 913001, &reason);
  reclaimed_after_lost_reply = pet != NULL && pet->master == &fixture.owner &&
                               count_followers(&fixture.owner) == 1 &&
                               real_pet_state(connection, 913001) == PET_STATE_ACTIVE;

  /* Stabled: the same, the other way. The follower leaves play. */
  mysql_test_drop_connection_at("COMMIT", 1, TRUE);
  stored_after_lost_reply = pet != NULL && pet_store_pet(&fixture.owner, pet);
  extract_pending_chars();
  stored_after_lost_reply = stored_after_lost_reply && count_followers(&fixture.owner) == 0 &&
                            real_pet_state(connection, 913001) == PET_STATE_STORED;

  /* The COMMIT never arrived, so the server rolled back: the follower stays
   * with the keeper. */
  reason = NULL;
  mysql_test_drop_connection_at("COMMIT", 1, FALSE);
  pet = pet_retrieve_stored(&fixture.owner, 913001, &reason);
  extract_pending_chars();
  refused_after_rollback = pet == NULL && count_followers(&fixture.owner) == 0 &&
                           real_pet_state(connection, 913001) == PET_STATE_STORED;

  /* And it stays in play when its stabling was rolled back. */
  reason = NULL;
  pet = pet_retrieve_stored(&fixture.owner, 913001, &reason);
  mysql_test_drop_connection_at("COMMIT", 1, FALSE);
  kept_after_rollback = pet != NULL && !pet_store_pet(&fixture.owner, pet) &&
                        count_followers(&fixture.owner) == 1 &&
                        real_pet_state(connection, 913001) == PET_STATE_ACTIVE;
  mysql_test_drop_connection_at(NULL, 0, FALSE);

  extract_all_followers(&fixture.owner);
  fixture.owner.followers = NULL;
  remove_real_pet_rows(connection);
  domain_event_world_forget_character(&fixture.owner);
  w.room.people = NULL;
  character_list = saved_characters;
  end_pet_lifetime_world(&w);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, seeded);
  CuAssertTrue(tc, reclaimed_after_lost_reply);
  CuAssertTrue(tc, stored_after_lost_reply);
  CuAssertTrue(tc, refused_after_rollback);
  CuAssertTrue(tc, kept_after_rollback);
}

/* When the row cannot be read back either, the keeper chooses no state. The
 * roster waits as after a failed restore, with every row kept and the keeper
 * closed, and 'pets restore' settles the follower by its row. */
void Test_pet_keeper_waits_for_a_row_it_cannot_read_back(CuTest *tc)
{
  static char no_socket[] = "/nonexistent/s13.sock";
  struct pet_save_fixture fixture;
  struct pet_lifetime_world w;
  struct char_data *saved_characters = character_list;
  struct char_data *pet;
  MYSQL *connection;
  MYSQL *saved_conn;
  const char *enabled;
  const char *reason;
  char query[512];
  char *unix_socket;
  unsigned int tcp_port;
  bool saved_available;
  bool seeded;
  bool reclaim_waits;
  bool reclaim_settled;
  bool stabling_waits;
  bool stabling_settled;
  bool rolled_back_waits;
  bool rolled_back_settled;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }
  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  begin_pet_lifetime_world(&w);
  initialize_pet_save_fixture(&fixture);
  fixture.owner.followers = NULL;
  fixture.owner.desc = NULL;
  fixture.descriptor.character = NULL;
  IN_ROOM(&fixture.owner) = 0;
  w.room.people = &fixture.owner;
  GET_CHA(&fixture.owner) = 14;
  remove_real_pet_rows(connection);
  snprintf(query, sizeof(query),
           "INSERT INTO pet_data (pet_data_id, owner_name, vnum, level, hp, max_hp, str, con, "
           "dex, ac, intel, wis, cha, pet_name, pet_sdesc, pet_ldesc, pet_ddesc, pet_state) VALUES "
           "(913001, 'SnapshotOwner', 1, 1, 10, 10, 10, 10, 10, 10, 10, 10, 10, '', '', '', '', "
           "%d)",
           PET_STATE_STORED);
  seeded = mysql_query(connection, query) == 0;
  tcp_port = connection->port;
  unix_socket = connection->unix_socket;

  /* Reclaimed, the reply lost, and the database away for the read-back: no
   * follower comes out, no snapshot may replace the rows, and the keeper is
   * closed. */
  reason = NULL;
  mysql_test_drop_connection_at("COMMIT", 1, TRUE);
  connection->port = 1;
  connection->unix_socket = no_socket;
  pet = pet_retrieve_stored(&fixture.owner, 913001, &reason);
  connection->port = tcp_port;
  connection->unix_socket = unix_socket;
  extract_pending_chars();
  reclaim_waits = pet == NULL && count_followers(&fixture.owner) == 0 &&
                  fixture.owner.pet_roster_load_state == PET_ROSTER_LOAD_FAILED &&
                  !save_char_pets(&fixture.owner) &&
                  pet_retrieve_stored(&fixture.owner, 913001, &reason) == NULL &&
                  real_pet_state(connection, 913001) == PET_STATE_ACTIVE;

  /* 'pets restore': the row says active, so the follower is published. */
  fixture.owner.pet_roster_load_state = PET_ROSTER_UNLOADED;
  load_char_pets(&fixture.owner);
  reclaim_settled = fixture.owner.pet_roster_load_state == PET_ROSTER_LOADED &&
                    count_followers(&fixture.owner) == 1;
  pet = fixture.owner.followers != NULL ? fixture.owner.followers->follower : NULL;

  /* Stabled, the same way: the follower stays in play for now. */
  mysql_test_drop_connection_at("COMMIT", 1, TRUE);
  connection->port = 1;
  connection->unix_socket = no_socket;
  stabling_waits = pet != NULL && !pet_store_pet(&fixture.owner, pet);
  connection->port = tcp_port;
  connection->unix_socket = unix_socket;
  extract_pending_chars();
  stabling_waits = stabling_waits && count_followers(&fixture.owner) == 1 &&
                   fixture.owner.pet_roster_load_state == PET_ROSTER_LOAD_FAILED &&
                   real_pet_state(connection, 913001) == PET_STATE_STORED;

  /* 'pets restore': the row says stored, so the follower leaves play. */
  fixture.owner.pet_roster_load_state = PET_ROSTER_UNLOADED;
  load_char_pets(&fixture.owner);
  extract_pending_chars();
  stabling_settled = fixture.owner.pet_roster_load_state == PET_ROSTER_LOADED &&
                     count_followers(&fixture.owner) == 0 &&
                     real_pet_state(connection, 913001) == PET_STATE_STORED;

  /* A stabling whose COMMIT never arrived, read back with the database away:
   * the follower stays, and the restore finds its row active and keeps it. */
  reason = NULL;
  pet = pet_retrieve_stored(&fixture.owner, 913001, &reason);
  mysql_test_drop_connection_at("COMMIT", 1, FALSE);
  connection->port = 1;
  connection->unix_socket = no_socket;
  rolled_back_waits = pet != NULL && !pet_store_pet(&fixture.owner, pet);
  connection->port = tcp_port;
  connection->unix_socket = unix_socket;
  rolled_back_waits = rolled_back_waits &&
                      fixture.owner.pet_roster_load_state == PET_ROSTER_LOAD_FAILED &&
                      real_pet_state(connection, 913001) == PET_STATE_ACTIVE;
  fixture.owner.pet_roster_load_state = PET_ROSTER_UNLOADED;
  load_char_pets(&fixture.owner);
  extract_pending_chars();
  rolled_back_settled = fixture.owner.pet_roster_load_state == PET_ROSTER_LOADED &&
                        count_followers(&fixture.owner) == 1;
  mysql_test_drop_connection_at(NULL, 0, FALSE);

  extract_all_followers(&fixture.owner);
  fixture.owner.followers = NULL;
  remove_real_pet_rows(connection);
  domain_event_world_forget_character(&fixture.owner);
  w.room.people = NULL;
  character_list = saved_characters;
  end_pet_lifetime_world(&w);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, seeded);
  CuAssertTrue(tc, reclaim_waits);
  CuAssertTrue(tc, reclaim_settled);
  CuAssertTrue(tc, stabling_waits);
  CuAssertTrue(tc, stabling_settled);
  CuAssertTrue(tc, rolled_back_waits);
  CuAssertTrue(tc, rolled_back_settled);
}

void Test_follower_runtime_state_round_trip(CuTest *tc)
{
  struct affected_type charm;
  struct affected_type *restored_affect;
  struct char_data source;
  struct char_data restored;
  char *serialized;
  bool restored_ok;
  bool found_charm;
  int restored_charm_duration;
  int restored_charm_specific;

  clear_char(&source);
  clear_char(&restored);
  SET_BIT_AR(MOB_FLAGS(&source), MOB_ISNPC);
  SET_BIT_AR(MOB_FLAGS(&source), MOB_GOLEM);
  SET_BIT_AR(MOB_FLAGS(&source), MOB_MERCENARY);
  SET_BIT_AR(AFF_FLAGS(&source), AFF_WATERWALK);
  SET_BIT_AR(AFF_FLAGS(&source), AFF_FLYING);
  GET_REAL_RACE(&source) = RACE_TYPE_CONSTRUCT;
  GET_REAL_SIZE(&source) = SIZE_LARGE;
  GET_MOVE(&source) = 321;
  GET_REAL_MAX_MOVE(&source) = 654;
  GET_PSP(&source) = 45;
  GET_REAL_MAX_PSP(&source) = 80;
  GET_REAL_HITROLL(&source) = 7;
  GET_REAL_DAMROLL(&source) = 9;
  source.mob_specials.damnodice = 3;
  source.mob_specials.damsizedice = 8;
  GET_EXP(&source) = 9876;
  GET_ALIGNMENT(&source) = -420;
  source.pet_source_spell = SPELL_SHAMBLER;
  source.pet_behavior = PET_BEHAVIOR_GUARD;
  GET_REAL_SAVE(&source, SAVING_WILL) = 11;
  source.mob_specials.spell_slots[3] = 2;
  source.mob_specials.max_spell_slots[3] = 4;
  MOB_SET_FEAT(&source, FEAT_IRON_WILL, 1);
  PROC_FIRED(&source) = TRUE;

  new_affect(&charm);
  charm.spell = SPELL_CHARM_MONSTER;
  charm.duration = 9;
  charm.specific = 17;
  SET_BIT_AR(charm.bitvector, AFF_CHARM);
  affect_to_char(&source, &charm);

  serialized = serialize_pet_runtime_state_for_test(&source);
  if (!serialized)
  {
    free_test_affects(&source);
    CuFail(tc, "could not serialize follower runtime state");
    return;
  }

  SET_BIT_AR(MOB_FLAGS(&restored), MOB_ISNPC);
  SET_BIT_AR(MOB_FLAGS(&restored), MOB_SENTINEL);
  GET_REAL_RACE(&restored) = RACE_TYPE_ANIMAL;
  GET_REAL_SIZE(&restored) = SIZE_MEDIUM;
  restored_ok = restore_pet_runtime_state_for_test(&restored, serialized);
  found_charm = false;
  restored_charm_duration = -1;
  restored_charm_specific = -1;
  for (restored_affect = restored.affected; restored_affect;
       restored_affect = restored_affect->next)
  {
    if (restored_affect->spell == SPELL_CHARM_MONSTER)
    {
      found_charm = true;
      restored_charm_duration = restored_affect->duration;
      restored_charm_specific = restored_affect->specific;
      break;
    }
  }

  free(serialized);
  free_test_affects(&source);
  free_test_affects(&restored);

  CuAssertTrue(tc, restored_ok);
  CuAssertTrue(tc, found_charm);
  CuAssertIntEquals(tc, 9, restored_charm_duration);
  CuAssertIntEquals(tc, 17, restored_charm_specific);
  CuAssertTrue(tc, AFF_FLAGGED(&restored, AFF_CHARM));
  CuAssertTrue(tc, AFF_FLAGGED(&restored, AFF_WATERWALK));
  CuAssertTrue(tc, AFF_FLAGGED(&restored, AFF_FLYING));
  CuAssertTrue(tc, MOB_FLAGGED(&restored, MOB_SENTINEL));
  CuAssertTrue(tc, MOB_FLAGGED(&restored, MOB_GOLEM));
  CuAssertTrue(tc, MOB_FLAGGED(&restored, MOB_MERCENARY));
  CuAssertTrue(tc, PROC_FIRED(&restored));
  CuAssertIntEquals(tc, RACE_TYPE_CONSTRUCT, GET_REAL_RACE(&restored));
  CuAssertIntEquals(tc, SIZE_LARGE, GET_REAL_SIZE(&restored));
  CuAssertIntEquals(tc, 321, GET_MOVE(&restored));
  CuAssertIntEquals(tc, 654, GET_REAL_MAX_MOVE(&restored));
  CuAssertIntEquals(tc, 45, GET_PSP(&restored));
  CuAssertIntEquals(tc, 80, GET_REAL_MAX_PSP(&restored));
  CuAssertIntEquals(tc, 7, GET_REAL_HITROLL(&restored));
  CuAssertIntEquals(tc, 9, GET_REAL_DAMROLL(&restored));
  CuAssertIntEquals(tc, 3, restored.mob_specials.damnodice);
  CuAssertIntEquals(tc, 8, restored.mob_specials.damsizedice);
  CuAssertIntEquals(tc, 0, (int)GET_EXP(&restored));
  CuAssertIntEquals(tc, -420, GET_ALIGNMENT(&restored));
  CuAssertIntEquals(tc, SPELL_SHAMBLER, restored.pet_source_spell);
  CuAssertIntEquals(tc, PET_BEHAVIOR_GUARD, restored.pet_behavior);
  CuAssertIntEquals(tc, 11, GET_REAL_SAVE(&restored, SAVING_WILL));
  CuAssertIntEquals(tc, 2, restored.mob_specials.spell_slots[3]);
  CuAssertIntEquals(tc, 4, restored.mob_specials.max_spell_slots[3]);
  CuAssertIntEquals(tc, 1, MOB_HAS_FEAT(&restored, FEAT_IRON_WILL));
}

void Test_follower_runtime_state_rejects_incomplete_data(CuTest *tc)
{
  struct char_data follower;
  bool restored;

  clear_char(&follower);
  SET_BIT_AR(MOB_FLAGS(&follower), MOB_ISNPC);
  SET_BIT_AR(MOB_FLAGS(&follower), MOB_SENTINEL);

  restored = restore_pet_runtime_state_for_test(&follower, "V 1\nB 0 0 0 0 0 0 0 0\nE\n");

  CuAssertTrue(tc, !restored);
  CuAssertTrue(tc, MOB_FLAGGED(&follower, MOB_SENTINEL));
  CuAssertTrue(tc, !AFF_FLAGGED(&follower, AFF_CHARM));
  CuAssertPtrEquals(tc, NULL, follower.affected);
}

void Test_follower_runtime_source_supports_legacy_and_rejects_invalid_source(CuTest *tc)
{
  struct char_data source, restored;
  char *serialized, *line, *next;
  bool legacy, previous, invalid, invalid_behavior, missing_behavior;

  clear_char(&source);
  clear_char(&restored);
  SET_BIT_AR(MOB_FLAGS(&source), MOB_ISNPC);
  SET_BIT_AR(MOB_FLAGS(&restored), MOB_ISNPC);
  /* A kept family: an ordinary spell summon would be rejected as session-bound. */
  SET_BIT_AR(MOB_FLAGS(&source), MOB_ANIMATED_DEAD);
  source.pet_source_spell = SPELL_ANIMATE_DEAD;
  serialized = serialize_pet_runtime_state_for_test(&source);
  if (serialized == NULL)
  {
    CuFail(tc, "could not serialize source marker fixture");
    return;
  }
  line = strstr(serialized, "\nH ");
  if (line == NULL)
  {
    free(serialized);
    CuFail(tc, "missing behavior marker");
    return;
  }
  line[3] = '9';
  invalid_behavior = !restore_pet_runtime_state_for_test(&restored, serialized);
  next = strchr(line + 1, '\n');
  memmove(line, next, strlen(next) + 1);
  missing_behavior = !restore_pet_runtime_state_for_test(&restored, serialized);
  /* Version 2 records predate the lifetime marker; drop it before downgrading. */
  line = strstr(serialized, "\nT ");
  if (line == NULL)
  {
    free(serialized);
    CuFail(tc, "missing lifetime marker");
    return;
  }
  next = strchr(line + 1, '\n');
  memmove(line, next, strlen(next) + 1);
  serialized[2] = '2';
  restored.pet_behavior = PET_BEHAVIOR_WAIT;
  previous = restore_pet_runtime_state_for_test(&restored, serialized) &&
             restored.pet_source_spell == SPELL_ANIMATE_DEAD &&
             restored.pet_behavior == PET_BEHAVIOR_FOLLOW;
  line = strstr(serialized, "\nP ");
  if (line == NULL)
  {
    free(serialized);
    CuFail(tc, "missing source marker");
    return;
  }
  line[3] = '-';
  invalid = !restore_pet_runtime_state_for_test(&restored, serialized);
  /* Reconstruct a complete V1 record by removing the new source record. */
  next = strchr(line + 1, '\n');
  memmove(line, next, strlen(next) + 1);
  serialized[2] = '1';
  legacy =
      restore_pet_runtime_state_for_test(&restored, serialized) && restored.pet_source_spell == 0;
  free(serialized);
  free_test_affects(&source);
  free_test_affects(&restored);
  CuAssertTrue(tc, invalid);
  CuAssertTrue(tc, invalid_behavior);
  CuAssertTrue(tc, missing_behavior);
  CuAssertTrue(tc, previous);
  CuAssertTrue(tc, legacy);
}

void Test_crash_save_single_and_incremental(CuTest *tc)
{
  struct descriptor_data desc;
  struct char_data ch;
  struct player_special_data specials;
  int saved;

  clear_char(&ch);
  memset(&specials, 0, sizeof(specials));
  ch.player_specials = &specials;
  GET_PFILEPOS(&ch) = -1; /* Don't overwrite actual disk file in unit test */
  ch.player.name = strdup("Testsaver");

  /* Test Crash_save_single with NPC/NULL */
  CuAssertIntEquals(tc, 0, Crash_save_single(NULL, NULL, NULL));
  SET_BIT_AR(MOB_FLAGS(&ch), MOB_ISNPC);
  CuAssertIntEquals(tc, 0, Crash_save_single(&ch, NULL, NULL));
  REMOVE_BIT_AR(MOB_FLAGS(&ch), MOB_ISNPC);

  /* Set PLR_CRASH */
  SET_BIT_AR(PLR_FLAGS(&ch), PLR_CRASH);
  CuAssertTrue(tc, PLR_FLAGGED(&ch, PLR_CRASH));

  memset(&desc, 0, sizeof(desc));
  desc.connected = CON_PLAYING;
  desc.character = &ch;
  ch.desc = &desc;

  /* Insert in descriptor list for testing incremental save */
  desc.next = descriptor_list;
  descriptor_list = &desc;

  saved = Crash_save_incremental(1);
  CuAssertIntEquals(tc, PERSISTENCE_STEP_FAILURE, saved);
  CuAssertTrue(tc, PLR_FLAGGED(&ch, PLR_CRASH));

  /* Remove descriptor from descriptor_list */
  descriptor_list = desc.next;
  saved = Crash_save_incremental(1);
  CuAssertIntEquals(tc, PERSISTENCE_STEP_COMPLETE, saved);

  free(ch.player.name);
}

/* The newest saved record of an object table, copied into a 64 KiB buffer. */
static bool newest_object_record(MYSQL *connection, const char *table, char *record)
{
  char query[128];
  MYSQL_RES *result;
  MYSQL_ROW row;
  bool found = false;

  snprintf(query, sizeof(query), "SELECT serialized_obj FROM %s ORDER BY %s DESC LIMIT 1", table,
           strcmp(table, "player_save_objs_sheathed") == 0 ? "id" : "idnum");
  if (mysql_query(connection, query) != 0)
    return false;
  result = mysql_store_result(connection);
  row = result != NULL ? mysql_fetch_row(result) : NULL;
  if (row != NULL && row[0] != NULL)
  {
    strlcpy(record, row[0], 65536);
    found = true;
  }
  if (result != NULL)
    mysql_free_result(result);
  return found;
}

static int count_occurrences(const char *text, const char *part)
{
  int count = 0;

  for (text = strstr(text, part); text != NULL; text = strstr(text + 1, part))
    count++;
  return count;
}

static char *filled_string(char letter, size_t length)
{
  char *text;

  /* NOLINTNEXTLINE(clang-analyzer-optin.portability.UnixAPI) -- at least the terminator */
  CREATE(text, char, length + 1);
  memset(text, letter, length);
  return text;
}

void Test_object_saves_bind_player_house_and_serialized_text(CuTest *tc)
{
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  const char *owner_name = "Owner' OR '1'='1";
  const char *modes[] = {"SET SESSION sql_mode = ''",
                         "SET SESSION sql_mode = 'NO_BACKSLASH_ESCAPES'"};
  struct char_data ch;
  struct player_special_data specials = {0};
  struct obj_data *obj;
  struct extra_descr_data *extra;
  MYSQL *connection;
  MYSQL *saved_conn;
  MYSQL_RES *result;
  MYSQL_ROW row;
  const char *record_tables[] = {"player_save_objs", "house_data", "player_save_objs_sheathed"};
  struct obj_data *full;
  FILE *fixture;
  static char record[65536];
  char serialized[8192];
  size_t length;
  size_t mode;
  int kept;
  bool saved_available;
  bool matched = true;

  if (enabled == NULL || strcmp(enabled, "1") != 0)
    return;
  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }
  fixture = tmpfile();
  if (fixture == NULL)
  {
    mysql_close(connection);
    CuFail(tc, "could not create object-save fixture");
    return;
  }
  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  clear_char(&ch);
  ch.player_specials = &specials;
  ch.player.name = CuMutableString(owner_name);
  obj = create_obj();
  obj->name = strdup("blade'); DROP TABLE player_save_objs; --");
  obj->short_description = strdup("a 'quoted' blade\\edge");
  obj->description = strdup("A blade with a \\ mark is here.");
  obj->action_description = strdup("First 'line'\nSecond \\ line\n");
  obj->arcane_mark = strdup("Maker's mark");
  obj->restring_identifier = strdup("Owner's identifier");
  CREATE(extra, struct extra_descr_data, 1);
  extra->keyword = strdup("blade's edge");
  extra->description = strdup("A 'quoted' description with \\ and a newline.\n");
  obj->ex_description = extra;

  matched =
      mysql_query(connection, "CREATE TEMPORARY TABLE player_save_objs ("
                              "idnum INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(100), "
                              "serialized_obj TEXT)") == 0 &&
      mysql_query(connection,
                  "CREATE TEMPORARY TABLE house_data ("
                  "idnum INT AUTO_INCREMENT PRIMARY KEY, vnum INT, serialized_obj TEXT)") == 0 &&
      mysql_query(connection, "CREATE TEMPORARY TABLE player_save_objs_sheathed ("
                              "id INT AUTO_INCREMENT PRIMARY KEY, sheath_obj_id BIGINT, "
                              "sheathed_position INT, owner_name VARCHAR(100), "
                              "serialized_obj TEXT)") == 0;
  for (mode = 0; matched && mode < sizeof(modes) / sizeof(modes[0]); mode++)
  {
    matched = mysql_query(connection, modes[mode]) == 0 &&
              mysql_query(connection, "DELETE FROM player_save_objs") == 0 &&
              mysql_query(connection, "DELETE FROM house_data") == 0;
    matched = matched && fflush(fixture) == 0 && ftruncate(fileno(fixture), 0) == 0;
    CuAssertTrue(tc, rewind_stream(fixture));
    objsave_save_obj_record_db(obj, &ch, NOWHERE, fixture, 3);
    fflush(fixture);
    CuAssertTrue(tc, rewind_stream(fixture));
    length = fread(serialized, 1, sizeof(serialized) - 1, fixture);
    /* The file has a final blank line separating objects; the database does not. */
    if (length == 0 || serialized[length - 1] != '\n')
      matched = false;
    else
      serialized[length - 1] = '\0';
    if (mysql_query(connection, "SELECT name, serialized_obj FROM player_save_objs") != 0)
      matched = false;
    result = mysql_store_result(connection);
    row = result != NULL ? mysql_fetch_row(result) : NULL;
    matched = matched && row != NULL && mysql_num_rows(result) == 1 && row[0] != NULL &&
              row[1] != NULL && strcmp(row[0], owner_name) == 0 && strcmp(row[1], serialized) == 0;
    if (result != NULL)
      mysql_free_result(result);

    objsave_save_obj_record_db(obj, NULL, NOWHERE, fixture, 3);
    if (mysql_query(connection, "SELECT vnum, serialized_obj FROM house_data") != 0)
      matched = false;
    result = mysql_store_result(connection);
    row = result != NULL ? mysql_fetch_row(result) : NULL;
    matched = matched && row != NULL && mysql_num_rows(result) == 1 && row[0] != NULL &&
              row[1] != NULL && parse_int(row[0]) == (int)NOWHERE &&
              strcmp(row[1], serialized) == 0;
    if (result != NULL)
      mysql_free_result(result);

    /* A sheathed object keeps its quoted text under the sheath row and slot. */
    matched = matched && mysql_query(connection, "DELETE FROM player_save_objs_sheathed") == 0;
    objsave_save_obj_record_db_sheath(obj, &ch, 77, 2);
    if (mysql_query(connection, "SELECT sheath_obj_id, sheathed_position, owner_name, "
                                "serialized_obj FROM player_save_objs_sheathed") != 0)
      matched = false;
    result = mysql_store_result(connection);
    row = result != NULL ? mysql_fetch_row(result) : NULL;
    matched = matched && row != NULL && mysql_num_rows(result) == 1 && row[0] != NULL &&
              row[1] != NULL && row[2] != NULL && row[3] != NULL && parse_int(row[0]) == 77 &&
              parse_int(row[1]) == 2 && strcmp(row[2], owner_name) == 0 &&
              strncmp(row[3], "#-1\n", 4) == 0 &&
              strstr(row[3], "\nName: blade'); DROP TABLE player_save_objs; --\n") != NULL &&
              strstr(row[3], "\nShrt: a 'quoted' blade\\edge\n") != NULL &&
              strstr(row[3], "\nEDes:\nblade's edge~\n"
                             "A 'quoted' description with \\ and a newline.\n~\n") != NULL;
    if (result != NULL)
      mysql_free_result(result);
  }

  /* An extra description too long for the record is left out, and the
   * object is saved without it. */
  free(extra->keyword);
  CREATE(extra->keyword, char, 100001U);
  memset(extra->keyword, 'k', 100000U);
  extra->keyword[100000] = '\0';
  matched = matched && objsave_save_obj_record_db(obj, &ch, NOWHERE, fixture, 3) &&
            objsave_save_obj_record_db(obj, NULL, NOWHERE, fixture, 3) &&
            objsave_save_obj_record_db_sheath(obj, &ch, 77, 2);
  matched = matched &&
            query_single_int(connection, "SELECT COUNT(*) FROM player_save_objs", -1) == 2 &&
            query_single_int(connection, "SELECT COUNT(*) FROM house_data", -1) == 2 &&
            query_single_int(connection, "SELECT COUNT(*) FROM player_save_objs_sheathed", -1) == 2;
  for (mode = 0; mode < 3U; mode++)
    matched = matched && newest_object_record(connection, record_tables[mode], record) &&
              strstr(record, "\nShrt: a 'quoted' blade\\edge\n") != NULL &&
              strstr(record, "EDes:") == NULL;

  /* Delimiters still terminate both fields, even with an oversized suffix. */
  extra->keyword[4] = '~';
  free(extra->description);
  extra->description = strdup("visible~discarded");
  objsave_save_obj_record_db(obj, &ch, NOWHERE, fixture, 3);
  matched = matched && newest_object_record(connection, "player_save_objs", record) &&
            strstr(record, "EDes:\nkkkk~\nvisible~\n") != NULL &&
            strstr(record, "discarded") == NULL &&
            query_single_int(connection, "SELECT COUNT(*) FROM player_save_objs", -1) == 3;
  matched = matched && mysql_query(connection,
                                   "DELETE FROM player_save_objs ORDER BY idnum DESC LIMIT 1") == 0;

  /* Of more extra descriptions than the record holds, those that fit are
   * saved whole and the rest left out, a short one after a long one too. */
  for (mode = 0; mode < 10U; mode++)
  {
    CREATE(extra, struct extra_descr_data, 1);
    extra->keyword = strdup("overflow");
    CREATE(extra->description, char, 4001U);
    memset(extra->description, 'x', 4000U);
    extra->description[4000] = '\0';
    extra->next = obj->ex_description;
    obj->ex_description = extra;
  }
  matched = matched && objsave_save_obj_record_db(obj, &ch, NOWHERE, fixture, 3) &&
            objsave_save_obj_record_db(obj, NULL, NOWHERE, fixture, 3) &&
            objsave_save_obj_record_db_sheath(obj, &ch, 77, 2);
  matched = matched &&
            query_single_int(connection, "SELECT COUNT(*) FROM player_save_objs", -1) == 3 &&
            query_single_int(connection, "SELECT COUNT(*) FROM house_data", -1) == 3 &&
            query_single_int(connection, "SELECT COUNT(*) FROM player_save_objs_sheathed", -1) == 3;
  for (mode = 0; mode < 3U; mode++)
  {
    matched = matched && newest_object_record(connection, record_tables[mode], record);
    length = strlen(record);
    kept = count_occurrences(record, "EDes:\noverflow~\n");
    matched = matched && kept >= 1 && kept <= 9 && length >= strlen("SpCt: 0\n") &&
              strcmp(record + length - strlen("SpCt: 0\n"), "SpCt: 0\n") == 0 &&
              strstr(record, "EDes:\nkkkk~\nvisible~\n") != NULL;
  }

  /* The longest record there can be still has its last lines: five strings
   * and the action description at a full line each, a full spellbook, a
   * special ability and an activation. An extra description that would crowd
   * them out is the part left out. */
  full = create_obj();
  full->name = filled_string('n', 4088);
  full->arcane_mark = filled_string('m', 4088);
  full->restring_identifier = filled_string('r', 4088);
  full->short_description = filled_string('s', 4088);
  full->description = filled_string('d', 4088);
  full->action_description = filled_string('a', 4095);
  CREATE(full->sbinfo, struct obj_spellbook_spell, SPELLBOOK_SIZE);
  for (mode = 0; mode < SPELLBOOK_SIZE; mode++)
  {
    full->sbinfo[mode].spellname = 65535;
    full->sbinfo[mode].pages = 255;
  }
  CREATE(full->special_abilities, struct obj_special_ability, 1);
  full->special_abilities->command_word = filled_string('c', 4000);
  full->activate_spell[ACT_SPELL_SPELLNUM] = 1;
  CREATE(extra, struct extra_descr_data, 1);
  extra->keyword = strdup("large");
  extra->description = filled_string('x', 2000);
  full->ex_description = extra;
  CREATE(extra, struct extra_descr_data, 1);
  extra->keyword = strdup("small");
  extra->description = filled_string('y', 500);
  full->ex_description->next = extra;
  matched = matched && objsave_save_obj_record_db(full, &ch, NOWHERE, fixture, 3) &&
            newest_object_record(connection, "player_save_objs", record) &&
            strstr(record, "\nName: nnnn") != NULL && strstr(record, "\nDesc: dddd") != NULL &&
            count_occurrences(record, "\nSpbk: 65535 255") == SPELLBOOK_SIZE &&
            strstr(record, "\nSpAb: 0 0 0 0 0 0 0 cccc") != NULL &&
            strstr(record, "\nActv: ") != NULL && strstr(record, "EDes:\nlarge~") == NULL &&
            strstr(record, "EDes:\nsmall~\nyyyy") != NULL;
  extract_obj(full);
  extract_obj(obj);
  fclose(fixture);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);
  CuAssertTrue(tc, matched);
}

/* The loaded object has every ability of the saved one and no other, in any
 * order. */
static bool same_special_abilities(const struct obj_data *saved, const struct obj_data *loaded)
{
  const struct obj_special_ability *expected, *ability;
  int unmatched = 0;

  if (loaded == NULL)
    return false;
  for (ability = loaded->special_abilities; ability != NULL; ability = ability->next)
    unmatched++;
  for (expected = saved->special_abilities; expected != NULL; expected = expected->next)
  {
    for (ability = loaded->special_abilities; ability != NULL; ability = ability->next)
      if (ability->ability == expected->ability && ability->level == expected->level &&
          ability->activation_method == expected->activation_method &&
          memcmp(ability->value, expected->value, sizeof(ability->value)) == 0 &&
          (expected->command_word == NULL
               ? ability->command_word == NULL
               : ability->command_word != NULL &&
                     strcmp(ability->command_word, expected->command_word) == 0))
        break;
    if (ability == NULL)
      return false;
    unmatched--;
  }

  return unmatched == 0;
}

static void extract_loaded_objects(obj_save_data *loaded)
{
  obj_save_data *entry;

  while (loaded != NULL)
  {
    entry = loaded;
    loaded = loaded->next;
    extract_obj(entry->obj);
    free(entry);
  }
}

/* An object with no prototype owns its arcane mark. The file loader gives the
 * loaded object a mark of its own, and each mark goes with its object: the
 * sanitizer and memory-check jobs fail on one that is left behind. */
void Test_object_without_a_prototype_frees_its_arcane_mark(CuTest *tc)
{
  struct char_data owner;
  struct player_special_data specials = {0};
  struct obj_data *obj;
  obj_save_data *loaded;
  FILE *fixture;
  bool marked;

  fixture = tmpfile();
  CuAssertPtrNotNull(tc, fixture);
  clear_char(&owner);
  owner.player_specials = &specials;
  owner.player.name = CuMutableString("MarkOwner");
  obj = create_obj();
  obj->arcane_mark = strdup("Maker's mark");

  marked = test_objsave_save_obj_record(obj, &owner, fixture, 0) && rewind_stream(fixture);
  loaded = marked ? objsave_parse_objects(fixture) : NULL;
  marked = loaded != NULL && loaded->next == NULL && GET_OBJ_RNUM(loaded->obj) == NOTHING &&
           loaded->obj->arcane_mark != NULL && loaded->obj->arcane_mark != obj->arcane_mark &&
           strcmp(loaded->obj->arcane_mark, obj->arcane_mark) == 0;
  extract_loaded_objects(loaded);
  extract_obj(obj);
  fclose(fixture);
  CuAssertTrue(tc, marked);
}

/* A sheath's weapons hang off the sheath and nothing else holds them: the
 * extraction of a loaded sheath takes them with it. Before, it freed the
 * sheath alone and left the weapons in object_list with no holder. */
void Test_object_extraction_takes_a_sheaths_weapons(CuTest *tc)
{
  struct obj_data *saved_objects = object_list;
  struct obj_data *sheath;

  sheath = create_obj();
  obj_to_sheath(create_obj(), sheath, 1);
  obj_to_sheath(create_obj(), sheath, 2);
  CuAssertTrue(tc, object_list != saved_objects);

  extract_obj(sheath);
  CuAssertPtrEquals(tc, saved_objects, object_list);
}

/* An ability with no command word is saved as seven numbers and an empty
 * word: the record production rejected was a vampiric weapon's, level 30, on
 * hit and on critical hit. The file, player and pet loaders all read it back. */
void Test_object_special_ability_without_a_command_word_survives_save_and_load(CuTest *tc)
{
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  struct char_data owner, pet;
  struct player_special_data specials = {0};
  struct index_data index = {.vnum = 91001};
  struct index_data *saved_index = obj_index;
  obj_rnum saved_top = top_of_objt;
  struct obj_data *obj;
  obj_save_data *loaded;
  MYSQL *connection;
  MYSQL *saved_conn = conn;
  FILE *fixture;
  bool saved_available = mysql_available;
  bool from_file, from_player_rows = true, from_pet_rows = true;

  fixture = tmpfile();
  CuAssertPtrNotNull(tc, fixture);
  clear_char(&owner);
  owner.player_specials = &specials;
  owner.player.name = CuMutableString("SpabOwner");
  clear_char(&pet);
  SET_BIT_AR(MOB_FLAGS(&pet), MOB_ISNPC);
  obj = create_obj();
  CREATE(obj->special_abilities, struct obj_special_ability, 1);
  obj->special_abilities->ability = WEAPON_SPECAB_VAMPIRIC;
  obj->special_abilities->level = 30;
  obj->special_abilities->activation_method = ACTMTD_ON_HIT | ACTMTD_ON_CRIT;
  obj->special_abilities->value[0] = 1;
  obj->special_abilities->value[1] = 2;
  obj->special_abilities->value[2] = 3;
  obj->special_abilities->value[3] = 4;

  from_file = test_objsave_save_obj_record(obj, &owner, fixture, 0) && rewind_stream(fixture);
  loaded = from_file ? objsave_parse_objects(fixture) : NULL;
  from_file = loaded != NULL && loaded->next == NULL && same_special_abilities(obj, loaded->obj);
  extract_loaded_objects(loaded);

  if (enabled != NULL && strcmp(enabled, "1") == 0)
  {
    connection = open_test_database();
    CuAssertPtrNotNull(tc, connection);
    conn = connection;
    mysql_available = true;
    /* The player loader looks every vnum up, an unnumbered object's too. */
    obj_index = &index;
    top_of_objt = 0;

    from_player_rows =
        mysql_query(connection, "CREATE TEMPORARY TABLE player_save_objs ("
                                "idnum INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(100), "
                                "serialized_obj TEXT, "
                                "creation_date TIMESTAMP DEFAULT CURRENT_TIMESTAMP)") == 0 &&
        objsave_save_obj_record_db(obj, &owner, NOWHERE, fixture, 0);
    loaded = from_player_rows ? objsave_parse_objects_db(GET_NAME(&owner), NOWHERE) : NULL;
    from_player_rows =
        loaded != NULL && loaded->next == NULL && same_special_abilities(obj, loaded->obj);
    extract_loaded_objects(loaded);

    from_pet_rows = create_pet_snapshot_temporary_schema(connection) &&
                    objsave_save_obj_record_db_pet(obj, &pet, &owner, 701, 0) == 1 &&
                    pet_load_objs(&pet, &owner, 701) == PET_OBJECT_LOAD_OK &&
                    same_special_abilities(obj, pet.carrying);
    while (pet.carrying != NULL)
      extract_obj(pet.carrying);

    obj_index = saved_index;
    top_of_objt = saved_top;
    conn = saved_conn;
    mysql_available = saved_available;
    mysql_close(connection);
  }

  extract_obj(obj);
  fclose(fixture);
  CuAssertTrue(tc, from_file);
  CuAssertTrue(tc, from_player_rows);
  CuAssertTrue(tc, from_pet_rows);
}

/* The file holds one record, and it loads with the saved object's abilities. */
static bool file_loads_with_special_abilities(FILE *fixture, const struct obj_data *saved)
{
  obj_save_data *loaded = rewind_stream(fixture) ? objsave_parse_objects(fixture) : NULL;
  bool same = loaded != NULL && loaded->next == NULL && same_special_abilities(saved, loaded->obj);

  extract_loaded_objects(loaded);
  return same;
}

/* The writers store an object's first ability only, so loading the record
 * must leave the rest of the list the prototype gave the object. This is
 * black longsword #1213: Bane with no command word, Flaming Burst on
 * `ignitus`. */
void Test_object_special_ability_record_keeps_the_rest_of_the_prototype_list(CuTest *tc)
{
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  struct obj_special_ability bane = {.ability = WEAPON_SPECAB_BANE,
                                     .level = 8,
                                     .activation_method = ACTMTD_ON_HIT | ACTMTD_ON_CRIT,
                                     .value = {4}};
  struct obj_special_ability burst = {.ability = WEAPON_SPECAB_FLAMING_BURST,
                                      .level = 12,
                                      .activation_method =
                                          ACTMTD_COMMAND_WORD | ACTMTD_ON_HIT | ACTMTD_ON_CRIT,
                                      .command_word = CuMutableString("ignitus"),
                                      .next = &bane};
  struct char_data owner;
  struct player_special_data specials = {0};
  struct obj_data prototype;
  struct index_data index = {.vnum = 91001};
  struct zone_data zone = {.number = 910, .bot = 91000, .top = 91099};
  struct obj_data *saved_proto = obj_proto;
  struct index_data *saved_index = obj_index;
  obj_rnum saved_top = top_of_objt;
  struct zone_data *saved_zones = zone_table;
  zone_rnum saved_top_zone = top_of_zone_table;
  struct obj_data *bane_first, *burst_first;
  obj_save_data *loaded;
  MYSQL *connection = NULL;
  MYSQL *saved_conn = conn;
  FILE *bane_file, *burst_file;
  bool saved_available = mysql_available;
  bool from_file, by_kind, word_first, upgraded, from_player_rows = true;

  bane_file = tmpfile();
  burst_file = tmpfile();
  CuAssertPtrNotNull(tc, bane_file);
  CuAssertPtrNotNull(tc, burst_file);
  if (enabled != NULL && strcmp(enabled, "1") == 0)
  {
    connection = open_test_database();
    CuAssertPtrNotNull(tc, connection);
  }
  clear_char(&owner);
  owner.player_specials = &specials;
  owner.player.name = CuMutableString("SpabOwner");
  clear_object(&prototype);
  prototype.item_number = 0;
  prototype.name = CuMutableString("longsword black");
  prototype.short_description = CuMutableString("a black longsword");
  prototype.description = CuMutableString("A black longsword lies here.");
  /* parse_object() leaves the last record first, and read_object() turns the
   * list round again. */
  prototype.special_abilities = &burst;
  obj_proto = &prototype;
  obj_index = &index;
  top_of_objt = 0;
  zone_table = &zone;
  top_of_zone_table = 0;

  /* The record is read, not passed over: it carries this sword's own bane
   * race. */
  bane_first = read_object(index.vnum, VIRTUAL);
  bane_first->special_abilities->value[0] = 7;
  from_file = bane_first->special_abilities->ability == WEAPON_SPECAB_BANE &&
              test_objsave_save_obj_record(bane_first, &owner, bane_file, 0) &&
              file_loads_with_special_abilities(bane_file, bane_first);

  /* An OLC save of the zone writes the list in order, so the next boot has the
   * abilities the other way round. The record still lands on its own kind. */
  prototype.special_abilities = &bane;
  bane.next = &burst;
  burst.next = NULL;
  by_kind = file_loads_with_special_abilities(bane_file, bane_first);

  /* A first ability that has a command word keeps the rest too. */
  burst_first = read_object(index.vnum, VIRTUAL);
  word_first = burst_first->special_abilities->ability == WEAPON_SPECAB_FLAMING_BURST &&
               test_objsave_save_obj_record(burst_first, &owner, burst_file, 0) &&
               file_loads_with_special_abilities(burst_file, burst_first);

  if (connection != NULL)
  {
    conn = connection;
    mysql_available = true;

    from_player_rows =
        mysql_query(connection, "CREATE TEMPORARY TABLE player_save_objs ("
                                "idnum INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(100), "
                                "serialized_obj TEXT, "
                                "creation_date TIMESTAMP DEFAULT CURRENT_TIMESTAMP)") == 0 &&
        objsave_save_obj_record_db(bane_first, &owner, NOWHERE, bane_file, 0);
    loaded = from_player_rows ? objsave_parse_objects_db(GET_NAME(&owner), NOWHERE) : NULL;
    from_player_rows =
        loaded != NULL && loaded->next == NULL && same_special_abilities(bane_first, loaded->obj);
    extract_loaded_objects(loaded);

    conn = saved_conn;
    mysql_available = saved_available;
    mysql_close(connection);
  }

  /* An ability of no kind the prototype has takes the first one's place: a
   * weapon oil made this object's Flaming a Flaming Burst. */
  burst.ability = WEAPON_SPECAB_FLAMING;
  upgraded = file_loads_with_special_abilities(burst_file, burst_first);

  extract_obj(bane_first);
  extract_obj(burst_first);
  obj_proto = saved_proto;
  obj_index = saved_index;
  top_of_objt = saved_top;
  zone_table = saved_zones;
  top_of_zone_table = saved_top_zone;
  fclose(bane_file);
  fclose(burst_file);
  CuAssertTrue(tc, from_file);
  CuAssertTrue(tc, by_kind);
  CuAssertTrue(tc, word_first);
  CuAssertTrue(tc, from_player_rows);
  CuAssertTrue(tc, upgraded);
}

/* Ability order matters: oil and other callers choose the first eligible one. */
static bool same_special_ability_order(const struct obj_data *saved, const struct obj_data *loaded)
{
  const struct obj_special_ability *a, *b;

  if (loaded == NULL)
    return false;
  a = saved->special_abilities;
  b = loaded->special_abilities;
  while (a != NULL && b != NULL)
  {
    if (a->ability != b->ability || a->level != b->level ||
        a->activation_method != b->activation_method ||
        memcmp(a->value, b->value, sizeof(a->value)) != 0 ||
        ((a->command_word == NULL) != (b->command_word == NULL)) ||
        (a->command_word != NULL && strcmp(a->command_word, b->command_word) != 0))
      return false;
    a = a->next;
    b = b->next;
  }
  return a == NULL && b == NULL;
}

static bool same_gear_spell_override(const struct obj_data *expected, const struct obj_data *loaded)
{
  return expected->gear_spell_source == loaded->gear_spell_source &&
         memcmp(expected->wpn_spells, loaded->wpn_spells, sizeof(expected->wpn_spells)) == 0;
}

static bool saved_descriptions_match(const struct obj_data *obj)
{
  const struct extra_descr_data *extra = obj->ex_description;

  return obj->action_description &&
         !strcmp(obj->action_description, "First line\n\nType: 99\nLast ~ line") && extra &&
         extra->keyword && !strcmp(extra->keyword, "engraving") && extra->description &&
         !strcmp(extra->description, "Top\n\nBottom\n");
}

void Test_object_ability_and_gear_spells_round_trip_across_save_paths(CuTest *tc)
{
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  struct obj_special_ability bane = {.ability = WEAPON_SPECAB_BANE, .level = 8};
  struct obj_special_ability burst = {.ability = WEAPON_SPECAB_FLAMING_BURST,
                                      .level = 12,
                                      .command_word = CuMutableString("ignitus"),
                                      .next = &bane};
  struct char_data owner, pet;
  struct player_special_data specials = {0};
  struct obj_data prototype;
  struct index_data index = {.vnum = 91001};
  struct zone_data zone = {.number = 910, .bot = 91000, .top = 91099};
  struct obj_data *saved_proto = obj_proto, *objects[4], *oversized;
  struct obj_special_ability *ability;
  struct index_data *saved_index = obj_index;
  struct zone_data *saved_zones = zone_table;
  obj_rnum saved_top = top_of_objt;
  zone_rnum saved_top_zone = top_of_zone_table;
  MYSQL *connection = NULL, *saved_conn = conn;
  bool saved_available = mysql_available;
  bool file_ok = true, player_ok = true, house_ok = true, sheath_ok = true, pet_ok = true;
  bool overflow_ok = true;
  obj_save_data *loaded;
  FILE *fixture;
  int i;

  if (spell_info[SPELL_BARKSKIN].name == NULL)
    mag_assign_spells();
  clear_char(&owner);
  owner.player_specials = &specials;
  owner.player.name = CuMutableString("FullAbilityOwner");
  clear_char(&pet);
  SET_BIT_AR(MOB_FLAGS(&pet), MOB_ISNPC);
  clear_object(&prototype);
  prototype.item_number = 0;
  prototype.name = CuMutableString("sword");
  prototype.short_description = CuMutableString("a sword");
  prototype.description = CuMutableString("A sword lies here.");
  prototype.special_abilities = &burst;
  prototype.wpn_spells[0] = (struct weapon_spells){SPELL_DEATH_WARD, 30, 3, 0, 0};
  obj_proto = &prototype;
  obj_index = &index;
  top_of_objt = 0;
  zone_table = &zone;
  top_of_zone_table = 0;

  objects[0] = create_obj();
  CREATE(objects[0]->special_abilities, struct obj_special_ability, 1);
  objects[0]->special_abilities->ability = WEAPON_SPECAB_BANE;
  objects[0]->special_abilities->level = 7;
  CREATE(objects[0]->special_abilities->next, struct obj_special_ability, 1);
  objects[0]->special_abilities->next->ability = WEAPON_SPECAB_FLAMING_BURST;
  objects[0]->special_abilities->next->level = 20;
  objects[0]->special_abilities->next->command_word = filled_string('x', 490);
  objects[0]->special_abilities->next->command_word[0] = ' ';
  objects[0]->special_abilities->next->command_word[200] = ' ';
  objects[0]->special_abilities->next->command_word[489] = ' ';
  CREATE(objects[0]->special_abilities->next->next, struct obj_special_ability, 1);
  objects[0]->special_abilities->next->next->ability = WEAPON_SPECAB_BANE;
  objects[0]->special_abilities->next->next->level = 3;
  objects[1] = read_object(index.vnum, VIRTUAL);
  objects[1]->special_abilities->next->level = 20;
  free(objects[1]->special_abilities->next->command_word);
  objects[1]->special_abilities->next->command_word = strdup("red  flame");
  objects[2] = read_object(index.vnum, VIRTUAL);
  free_obj_special_abilities(objects[2]->special_abilities);
  objects[2]->special_abilities = NULL;

  objects[0]->gear_spell_source = GEAR_SPELL_OVERRIDE;
  objects[0]->wpn_spells[0] = (struct weapon_spells){SPELL_BARKSKIN, 0, 3, 0, 0};
  objects[0]->wpn_spells[2] = (struct weapon_spells){SPELL_MAGIC_MISSILE, 12, 5, 1, 0};
  objects[1]->gear_spell_source = GEAR_SPELL_CRAFTED;
  objects[1]->wpn_spells[0] = (struct weapon_spells){SPELL_BARKSKIN, 5, 1, 0, 0};
  objects[2]->gear_spell_source = GEAR_SPELL_OVERRIDE;
  memset(objects[2]->wpn_spells, 0, sizeof(objects[2]->wpn_spells));
  objects[3] = read_object(index.vnum, VIRTUAL); /* Old record without an override tag. */

  objects[0]->action_description = strdup("First line\n\nType: 99\nLast ~ line");
  CREATE(objects[0]->ex_description, struct extra_descr_data, 1);
  objects[0]->ex_description->keyword = strdup("engraving");
  objects[0]->ex_description->description = strdup("Top\n\nBottom\n");

  if (enabled != NULL && strcmp(enabled, "1") == 0)
  {
    connection = open_test_database();
    CuAssertPtrNotNull(tc, connection);
    conn = connection;
    mysql_available = true;
    player_ok = mysql_query(connection, "CREATE TEMPORARY TABLE player_save_objs ("
                                        "idnum INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(100), "
                                        "serialized_obj TEXT, "
                                        "creation_date TIMESTAMP DEFAULT CURRENT_TIMESTAMP)") == 0;
    house_ok = mysql_query(connection, "CREATE TEMPORARY TABLE house_data ("
                                       "idnum INT AUTO_INCREMENT PRIMARY KEY, vnum INT, "
                                       "serialized_obj TEXT, "
                                       "creation_date TIMESTAMP DEFAULT CURRENT_TIMESTAMP)") == 0;
    sheath_ok = mysql_query(connection, "CREATE TEMPORARY TABLE player_save_objs_sheathed ("
                                        "sheath_obj_id BIGINT, sheathed_position INT, "
                                        "owner_name VARCHAR(100), serialized_obj TEXT)") == 0;
    pet_ok = create_pet_snapshot_temporary_schema(connection);
  }

  for (i = 0; i < 4; i++)
  {
    fixture = tmpfile();
    CuAssertPtrNotNull(tc, fixture);
    if (!test_objsave_save_obj_record(objects[i], &owner, fixture, 0) || !rewind_stream(fixture))
      file_ok = false;
    else
    {
      loaded = objsave_parse_objects(fixture);
      file_ok = file_ok && loaded != NULL && loaded->next == NULL &&
                same_special_ability_order(objects[i], loaded->obj) &&
                same_gear_spell_override(objects[i], loaded->obj);
      extract_loaded_objects(loaded);
    }
    if (connection != NULL)
    {
      if (mysql_query(connection, "DELETE FROM player_save_objs") ||
          !objsave_save_obj_record_db(objects[i], &owner, NOWHERE, fixture, 0))
        player_ok = false;
      else
      {
        loaded = objsave_parse_objects_db(GET_NAME(&owner), NOWHERE);
        player_ok = player_ok && loaded != NULL && loaded->next == NULL &&
                    same_special_ability_order(objects[i], loaded->obj) &&
                    same_gear_spell_override(objects[i], loaded->obj) &&
                    (i != 0 || saved_descriptions_match(loaded->obj));
        extract_loaded_objects(loaded);
      }
      if (mysql_query(connection, "DELETE FROM house_data") ||
          !objsave_save_obj_record_db(objects[i], NULL, 900, fixture, 0))
        house_ok = false;
      else
      {
        loaded = objsave_parse_objects_db(NULL, 900);
        house_ok = house_ok && loaded != NULL && loaded->next == NULL &&
                   same_special_ability_order(objects[i], loaded->obj) &&
                   same_gear_spell_override(objects[i], loaded->obj) &&
                   (i != 0 || saved_descriptions_match(loaded->obj));
        extract_loaded_objects(loaded);
      }
      if (mysql_query(connection, "DELETE FROM player_save_objs_sheathed") ||
          !objsave_save_obj_record_db_sheath(objects[i], &owner, 77, 1))
        sheath_ok = false;
      else
      {
        loaded = objsave_parse_objects_db_sheath(GET_NAME(&owner), 77, 1, NULL);
        sheath_ok = sheath_ok && loaded != NULL && loaded->next == NULL &&
                    same_special_ability_order(objects[i], loaded->obj) &&
                    same_gear_spell_override(objects[i], loaded->obj) &&
                    (i != 0 || saved_descriptions_match(loaded->obj));
        extract_loaded_objects(loaded);
      }
      if (mysql_query(connection, "DELETE FROM pet_save_objs") ||
          !objsave_save_obj_record_db_pet(objects[i], &pet, &owner, 701, 0) ||
          pet_load_objs(&pet, &owner, 701) != PET_OBJECT_LOAD_OK)
        pet_ok = false;
      else
        pet_ok = pet_ok && pet.carrying != NULL &&
                 same_special_ability_order(objects[i], pet.carrying) &&
                 same_gear_spell_override(objects[i], pet.carrying) &&
                 (i != 0 || saved_descriptions_match(pet.carrying));
      while (pet.carrying != NULL)
        extract_obj(pet.carrying);
    }
    fclose(fixture);
  }

  /* An unterminated description must not turn its body into another object. */
  if (connection != NULL)
  {
    player_ok =
        player_ok &&
        mysql_query(connection, "INSERT INTO player_save_objs (name, serialized_obj) VALUES "
                                "('BrokenText', '#-1\nADes:\nunfinished\n#-1\nType: 1\n'),"
                                "('BrokenText', '#-1\nEDes:\nkey~\n')") == 0;
    loaded = objsave_parse_objects_db(CuMutableString("BrokenText"), NOWHERE);
    player_ok = player_ok && loaded == NULL;
    extract_loaded_objects(loaded);
  }

  fixture = tmpfile();
  CuAssertPtrNotNull(tc, fixture);
  fprintf(fixture,
          "#%u\nGSpL: 1 4\n"
          "#%u\nGSpL: 1 1 1 %d 5 1 0\n"
          "#%u\nGSpL: 2 1 1 %d 5 1\n"
          "#%u\n",
          index.vnum, index.vnum, TOP_SPELL_DEFINE + 1, index.vnum, SPELL_BARKSKIN, index.vnum);
  CuAssertTrue(tc, rewind_stream(fixture));
  loaded = objsave_parse_objects(fixture);
  file_ok = file_ok && loaded != NULL && loaded->next == NULL &&
            same_gear_spell_override(&prototype, loaded->obj);
  extract_loaded_objects(loaded);
  fclose(fixture);

  /* The database record has a finite limit. No writer may store a partial
   * ability list when the complete list will not fit. */
  if (connection != NULL)
  {
    oversized = create_obj();
    for (i = 0; i < 11; i++)
    {
      CREATE(ability, struct obj_special_ability, 1);
      ability->command_word = filled_string('z', 4000);
      ability->next = oversized->special_abilities;
      oversized->special_abilities = ability;
    }
    fixture = tmpfile();
    CuAssertPtrNotNull(tc, fixture);
    overflow_ok =
        mysql_query(connection, "DELETE FROM player_save_objs") == 0 &&
        mysql_query(connection, "DELETE FROM player_save_objs_sheathed") == 0 &&
        mysql_query(connection, "DELETE FROM pet_save_objs") == 0 &&
        !objsave_save_obj_record_db(oversized, &owner, NOWHERE, fixture, 0) &&
        !objsave_save_obj_record_db_sheath(oversized, &owner, 77, 1) &&
        !objsave_save_obj_record_db_pet(oversized, &pet, &owner, 701, 0) &&
        query_single_int(connection, "SELECT COUNT(*) FROM player_save_objs", -1) == 0 &&
        query_single_int(connection, "SELECT COUNT(*) FROM player_save_objs_sheathed", -1) == 0 &&
        query_single_int(connection, "SELECT COUNT(*) FROM pet_save_objs", -1) == 0;
    fclose(fixture);
    extract_obj(oversized);
  }

  for (i = 0; i < 4; i++)
    extract_obj(objects[i]);
  obj_proto = saved_proto;
  obj_index = saved_index;
  top_of_objt = saved_top;
  zone_table = saved_zones;
  top_of_zone_table = saved_top_zone;
  conn = saved_conn;
  mysql_available = saved_available;
  if (connection != NULL)
    mysql_close(connection);
  CuAssertTrue(tc, file_ok);
  CuAssertTrue(tc, player_ok);
  CuAssertTrue(tc, house_ok);
  CuAssertTrue(tc, sheath_ok);
  CuAssertTrue(tc, pet_ok);
  CuAssertTrue(tc, overflow_ok);
}

void Test_gear_imbue_save_rolls_back_and_reconciles_lost_commit(CuTest *tc)
{
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  const struct weapon_spells spell = {SPELL_RESISTANCE, 5, 1, 0, 0};
  struct char_data ch;
  struct descriptor_data descriptor = {0};
  struct room_data room = {.number = 900};
  struct room_data *saved_world = world;
  room_rnum saved_top_room = top_of_world;
  struct player_index_element player = {0}, *saved_players = player_table;
  int saved_top_player = top_of_p_table;
  struct player_special_data specials = {0};
  struct bag_data bags = {0};
  struct index_data index = {.vnum = 91001};
  struct index_data *saved_index = obj_index;
  obj_rnum saved_top = top_of_objt;
  struct obj_data *item, *essence, *surplus, *second;
  struct domain_entity_handle paid;
  MYSQL *connection, *saved_conn = conn;
  bool saved_available = mysql_available;
  char sandbox[] = "/tmp/luminari-imbue-save-XXXXXX";
  char name[30], path[MAX_INPUT_LENGTH], player_path[MAX_FILEPATH], query[512];
  char output[MAX_STRING_LENGTH] = {0};
  int cwd;
  bool row_refused, commit_refused, commit_confirmed, saved_pair, mirror_has_spell;
  bool held_for_extraction, dropped_recovered, emptied_save, rent_preserved;
  FILE *mirror;
  obj_save_data *loaded;

  if (enabled == NULL || strcmp(enabled, "1") != 0)
    return;
  connection = open_test_database();
  CuAssertPtrNotNull(tc, connection);
  conn = connection;
  mysql_available = true;

  if (!spell_info[SPELL_RESISTANCE].name)
    mag_assign_spells();
  cwd = open(".", O_RDONLY | O_DIRECTORY);
  CuAssertTrue(tc, cwd >= 0);
  CuAssertPtrNotNull(tc, mkdtemp(sandbox));
  CuAssertIntEquals(tc, 0, chdir(sandbox));
  CuAssertIntEquals(tc, 0, mkdir("plrobjs", 0700));
  CuAssertIntEquals(tc, 0, mkdir("plrobjs/F-J", 0700));
  CuAssertIntEquals(tc, 0, mkdir("plrfiles", 0700));
  CuAssertIntEquals(tc, 0, mkdir("plrfiles/F-J", 0700));

  snprintf(name, sizeof(name), "Gearimbuetest%ld", (long)getpid());
  snprintf(query, sizeof(query), "INSERT INTO player_data (name) VALUES ('%s')", name);
  CuAssertIntEquals(tc, 0, mysql_query(connection, query));
  clear_char(&ch);
  ch.player_specials = &specials;
  ch.player.name = name;
  ch.bags = &bags;
  item = described_object("a test helm");
  essence = described_object("an imbue essence");
  surplus = described_object("a spare essence");
  obj_to_char(item, &ch);
  obj_to_char(essence, &ch);
  obj_to_char(surplus, &ch);
  paid = domain_event_object_handle(essence);

  CuAssertIntEquals(tc, 0,
                    mysql_query(connection, "CREATE TEMPORARY TABLE player_save_objs ("
                                            "idnum INT AUTO_INCREMENT PRIMARY KEY, "
                                            "name VARCHAR(30), serialized_obj TEXT "
                                            "CHECK (serialized_obj NOT LIKE '%GSpL:%')) "
                                            "ENGINE=InnoDB"));
  CuAssertTrue(tc, Crash_crashsave(&ch));
  objsave_imbue_gear(&ch, item, essence, &spell);
  row_refused = !obj_has_gear_spells(item) && item->carried_by == &ch &&
                essence->carried_by == &ch && surplus->carried_by == &ch &&
                query_single_int(connection, "SELECT COUNT(*) FROM player_save_objs", -1) == 3;
  CuAssertIntEquals(tc, 0, mysql_query(connection, "DROP TEMPORARY TABLE player_save_objs"));

  CuAssertTrue(tc, Crash_crashsave(&ch));
  mysql_test_drop_connection_at("COMMIT", 1, false);
  objsave_imbue_gear(&ch, item, essence, &spell);
  mysql_test_drop_connection_at(NULL, 0, false);
  commit_refused =
      !obj_has_gear_spells(item) && essence->carried_by == &ch && ch.pending_gear_imbue == NULL;

  mysql_test_drop_connection_at("COMMIT", 1, true);
  objsave_imbue_gear(&ch, item, essence, &spell);
  mysql_test_drop_connection_at(NULL, 0, false);
  commit_confirmed = item->wpn_spells[0].spellnum == SPELL_RESISTANCE &&
                     item->gear_spell_source == GEAR_SPELL_CRAFTED &&
                     domain_event_world_resolve_object(paid) == NULL &&
                     surplus->carried_by == &ch && ch.pending_gear_imbue == NULL;
  obj_index = &index;
  top_of_objt = 0;
  loaded = objsave_parse_objects_db(name, NOWHERE);
  obj_index = saved_index;
  top_of_objt = saved_top;
  saved_pair = loaded != NULL && loaded->next != NULL && loaded->next->next == NULL;
  if (saved_pair)
  {
    struct obj_data *saved_item =
        obj_has_gear_spells(loaded->obj) ? loaded->obj : loaded->next->obj;
    saved_pair = same_gear_spell_override(item, saved_item);
  }
  extract_loaded_objects(loaded);
  CuAssertTrue(tc, get_filename(path, sizeof(path), CRASH_FILE, name));
  mirror = fopen(path, "r");
  mirror_has_spell = false;
  if (mirror != NULL)
  {
    char line[256];

    while (fgets(line, sizeof(line), mirror))
      if (strncmp(line, "GSpL: 2 1 ", 10) == 0)
        mirror_has_spell = true;
    fclose(mirror);
    unlink(path);
  }

  /* Recover a still-pending imbue during extraction, before dropping any assets. */
  world = &room;
  top_of_world = 0;
  room.people = &ch;
  IN_ROOM(&ch) = 0;
  GET_PFILEPOS(&ch) = 0;
  player.name = name;
  player.level = GET_LEVEL(&ch);
  player.last = ch.player.time.logon;
  player_table = &player;
  top_of_p_table = 0;
  descriptor.character = &ch;
  descriptor.connected = CON_PLAYING;
  descriptor.output = output;
  descriptor.bufspace = sizeof(output) - 1;
  descriptor.pProtocol = ProtocolCreate();
  ch.desc = &descriptor;
  second = described_object("a second helm");
  obj_to_char(second, &ch);
  test_objsave_hold_imbue_receipt(true);
  mysql_test_drop_connection_at("COMMIT", 1, true);
  objsave_imbue_gear(&ch, second, surplus, &spell);
  mysql_test_drop_connection_at(NULL, 0, false);
  test_objsave_hold_imbue_receipt(false);
  held_for_extraction =
      ch.pending_gear_imbue != NULL && second->carried_by == NULL && item->carried_by == &ch;
  extract_char_final(&ch);
  dropped_recovered = ch.pending_gear_imbue == NULL && ch.carrying == NULL && IN_ROOM(item) == 0 &&
                      IN_ROOM(second) == 0;
  snprintf(query, sizeof(query), "SELECT COUNT(*) FROM player_save_objs WHERE name = '%s'", name);
  emptied_save = query_single_int(connection, query, -1) == 0;
  while (room.contents != NULL)
    extract_obj(room.contents);
  while (ch.carrying != NULL)
    extract_obj(ch.carrying);

  /* The receipt returns after both rent-save attempts have already failed. */
  room.people = &ch;
  IN_ROOM(&ch) = 0;
  descriptor.connected = CON_PLAYING;
  item = described_object("a rented note");
  GET_OBJ_TYPE(item) = ITEM_NOTE; /* Unique notes can survive rent. */
  second = described_object("a rented helm");
  surplus = described_object("a second essence");
  obj_to_char(item, &ch);
  obj_to_char(second, &ch);
  obj_to_char(surplus, &ch);
  test_objsave_hold_imbue_receipt(true);
  mysql_test_drop_connection_at("COMMIT", 1, true);
  objsave_imbue_gear(&ch, second, surplus, &spell);
  mysql_test_drop_connection_at(NULL, 0, false);
  held_for_extraction = held_for_extraction && ch.pending_gear_imbue != NULL;
  Crash_rentsave(&ch, 0);
  test_objsave_hold_imbue_receipt(false);
  extract_char_final(&ch);
  rent_preserved = ch.pending_gear_imbue == NULL && ch.carrying == NULL && room.contents == NULL &&
                   query_single_int(connection, query, -1) == 2;
  while (room.contents != NULL)
    extract_obj(room.contents);
  world = saved_world;
  top_of_world = saved_top_room;
  player_table = saved_players;
  top_of_p_table = saved_top_player;
  ProtocolDestroy(descriptor.pProtocol);
  ch.desc = NULL;
  if (get_filename(player_path, sizeof(player_path), PLR_FILE, name))
    unlink(player_path);
  unlink(path);

  snprintf(query, sizeof(query), "DELETE FROM player_save_objs WHERE name = '%s'", name);
  CuAssertIntEquals(tc, 0, mysql_query(connection, query));
  snprintf(query, sizeof(query), "DELETE FROM player_data WHERE name = '%s'", name);
  CuAssertIntEquals(tc, 0, mysql_query(connection, query));
  objsave_forget_pending_imbue(&ch);
  while (ch.carrying != NULL)
    extract_obj(ch.carrying);
  rmdir("plrobjs/F-J");
  rmdir("plrobjs");
  rmdir("plrfiles/F-J");
  rmdir("plrfiles");
  CuAssertIntEquals(tc, 0, fchdir(cwd));
  close(cwd);
  rmdir(sandbox);
  mysql_close(connection);
  conn = saved_conn;
  mysql_available = saved_available;

  CuAssertTrue(tc, row_refused);
  CuAssertTrue(tc, commit_refused);
  CuAssertTrue(tc, commit_confirmed);
  CuAssertTrue(tc, saved_pair);
  CuAssertTrue(tc, mirror_has_spell);
  CuAssertTrue(tc, held_for_extraction);
  CuAssertTrue(tc, dropped_recovered);
  CuAssertTrue(tc, emptied_save);
  CuAssertTrue(tc, rent_preserved);
}

/* Rows from the old format replace a matching prototype ability and retain
 * the others; no complete-list marker is present. */
void Test_object_legacy_single_ability_record_preserves_prototype(CuTest *tc)
{
  struct obj_special_ability bane = {.ability = WEAPON_SPECAB_BANE, .level = 8};
  struct obj_special_ability burst = {.ability = WEAPON_SPECAB_FLAMING_BURST,
                                      .level = 12,
                                      .command_word = CuMutableString("ignitus"),
                                      .next = &bane};
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  struct char_data owner, pet;
  struct player_special_data specials = {0};
  struct obj_data prototype, *expected;
  struct index_data index = {.vnum = 91001};
  struct zone_data zone = {.number = 910, .bot = 91000, .top = 91099};
  struct obj_data *saved_proto = obj_proto;
  struct index_data *saved_index = obj_index;
  struct zone_data *saved_zones = zone_table;
  obj_rnum saved_top = top_of_objt;
  zone_rnum saved_top_zone = top_of_zone_table;
  obj_save_data *loaded;
  MYSQL *connection = NULL, *saved_conn = conn;
  FILE *fixture;
  char payload[256], escaped[512], query[1024];
  bool saved_available = mysql_available;
  bool valid, player_ok = true, house_ok = true, sheath_ok = true, pet_ok = true;

  clear_object(&prototype);
  prototype.item_number = 0;
  prototype.name = CuMutableString("sword");
  prototype.short_description = CuMutableString("a sword");
  prototype.description = CuMutableString("A sword lies here.");
  prototype.special_abilities = &burst;
  obj_proto = &prototype;
  obj_index = &index;
  top_of_objt = 0;
  zone_table = &zone;
  top_of_zone_table = 0;
  expected = read_object(index.vnum, VIRTUAL);
  expected->special_abilities->level = 20;
  free(expected->special_abilities->command_word);
  expected->special_abilities->command_word = strdup("legacy");
  fixture = tmpfile();
  CuAssertPtrNotNull(tc, fixture);
  snprintf(payload, sizeof(payload), "#91001\nSpAb: %d 20 0 0 0 0 0 legacy extra\n",
           expected->special_abilities->ability);
  fputs(payload, fixture);
  CuAssertIntEquals(tc, 0, fseek(fixture, 0, SEEK_SET));
  loaded = objsave_parse_objects(fixture);
  valid =
      loaded != NULL && loaded->next == NULL && same_special_ability_order(expected, loaded->obj);
  extract_loaded_objects(loaded);
  if (enabled != NULL && strcmp(enabled, "1") == 0)
  {
    connection = open_test_database();
    CuAssertPtrNotNull(tc, connection);
    conn = connection;
    mysql_available = true;
    clear_char(&owner);
    owner.player_specials = &specials;
    owner.player.name = CuMutableString("LegacyAbilityOwner");
    clear_char(&pet);
    SET_BIT_AR(MOB_FLAGS(&pet), MOB_ISNPC);
    mysql_real_escape_string(connection, escaped, payload, (unsigned long)strlen(payload));
    player_ok = mysql_query(connection, "CREATE TEMPORARY TABLE player_save_objs ("
                                        "idnum INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(100), "
                                        "serialized_obj TEXT, "
                                        "creation_date TIMESTAMP DEFAULT CURRENT_TIMESTAMP)") == 0;
    snprintf(query, sizeof(query),
             "INSERT INTO player_save_objs (name, serialized_obj) "
             "VALUES ('LegacyAbilityOwner', '%s')",
             escaped);
    player_ok = player_ok && mysql_query(connection, query) == 0;
    loaded = player_ok ? objsave_parse_objects_db(GET_NAME(&owner), NOWHERE) : NULL;
    player_ok =
        loaded != NULL && loaded->next == NULL && same_special_ability_order(expected, loaded->obj);
    extract_loaded_objects(loaded);
    house_ok = mysql_query(connection, "CREATE TEMPORARY TABLE house_data ("
                                       "idnum INT AUTO_INCREMENT PRIMARY KEY, vnum INT, "
                                       "serialized_obj TEXT, "
                                       "creation_date TIMESTAMP DEFAULT CURRENT_TIMESTAMP)") == 0;
    snprintf(query, sizeof(query),
             "INSERT INTO house_data (vnum, serialized_obj) VALUES (900, '%s')", escaped);
    house_ok = house_ok && mysql_query(connection, query) == 0;
    loaded = house_ok ? objsave_parse_objects_db(NULL, 900) : NULL;
    house_ok =
        loaded != NULL && loaded->next == NULL && same_special_ability_order(expected, loaded->obj);
    extract_loaded_objects(loaded);
    sheath_ok = mysql_query(connection, "CREATE TEMPORARY TABLE player_save_objs_sheathed ("
                                        "sheath_obj_id BIGINT, sheathed_position INT, "
                                        "owner_name VARCHAR(100), serialized_obj TEXT)") == 0;
    snprintf(query, sizeof(query),
             "INSERT INTO player_save_objs_sheathed VALUES "
             "(77, 1, 'LegacyAbilityOwner', '%s')",
             escaped);
    sheath_ok = sheath_ok && mysql_query(connection, query) == 0;
    loaded = sheath_ok ? objsave_parse_objects_db_sheath(GET_NAME(&owner), 77, 1, NULL) : NULL;
    sheath_ok =
        loaded != NULL && loaded->next == NULL && same_special_ability_order(expected, loaded->obj);
    extract_loaded_objects(loaded);
    pet_ok = create_pet_snapshot_temporary_schema(connection) &&
             pet_test_payload(connection, payload) &&
             pet_load_objs(&pet, &owner, 701) == PET_OBJECT_LOAD_OK && pet.carrying != NULL &&
             same_special_ability_order(expected, pet.carrying);
    while (pet.carrying != NULL)
      extract_obj(pet.carrying);
    conn = saved_conn;
    mysql_available = saved_available;
    mysql_close(connection);
  }
  extract_obj(expected);
  fclose(fixture);
  obj_proto = saved_proto;
  obj_index = saved_index;
  top_of_objt = saved_top;
  zone_table = saved_zones;
  top_of_zone_table = saved_top_zone;
  CuAssertTrue(tc, valid);
  CuAssertTrue(tc, player_ok);
  CuAssertTrue(tc, house_ok);
  CuAssertTrue(tc, sheath_ok);
  CuAssertTrue(tc, pet_ok);
}

/* Bounded restore: when capacity is short the durable follower wins, a spent
 * timed one is dropped, a rejected durable one waits with the keeper, a retry
 * cannot duplicate anything, and one bad row keeps the whole roster unpublished. */
void Test_pet_bounded_restore_selects_capacity_and_stables_the_rest(CuTest *tc)
{
  struct pet_save_fixture fixture;
  struct pet_lifetime_world w;
  struct char_data *saved_characters = character_list;
  struct char_data *reclaimed;
  MYSQL *connection;
  MYSQL *saved_conn;
  const char *enabled;
  const char *reason;
  char query[256];
  long stored_id;
  bool saved_available;
  bool timed_saved, durable_wins, timed_row_dropped;
  bool pair_saved, one_admitted, retry_inert, stored_survives_save;
  bool reclaim_denied, reclaim_allowed, partial_refused;

  enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }
  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;
  begin_pet_lifetime_world(&w);
  initialize_pet_save_fixture(&fixture);
  fixture.first_pet.equipment[0] = NULL;
  fixture.second_pet.carrying = NULL;
  fixture.inventory_object.carried_by = NULL;
  fixture.owner.desc = NULL;
  fixture.descriptor.character = NULL;
  IN_ROOM(&fixture.owner) = 0;
  w.room.people = &fixture.owner;
  GET_MOB_RNUM(&fixture.first_pet) = 0;
  GET_MOB_RNUM(&fixture.second_pet) = 0;
  /* Charisma 10 allows exactly one general follower. */
  GET_CHA(&fixture.owner) = 10;

  /* first_pet: timed control, keeper-eligible.  second_pet: real-time deadline. */
  attach_mud_event(new_mud_event(ePURGEMOB, &fixture.second_pet, NULL), (long)900 * PASSES_PER_SEC);
  timed_saved = create_pet_snapshot_temporary_schema(connection) &&
                save_char_pets(&fixture.owner) &&
                query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1) == 2;
  fixture.owner.followers = NULL;
  fixture.owner.pet_roster_load_state = PET_ROSTER_UNLOADED;
  load_char_pets(&fixture.owner);
  durable_wins =
      fixture.owner.pet_roster_load_state == PET_ROSTER_LOADED &&
      count_followers(&fixture.owner) == 1 && fixture.owner.followers->follower &&
      fixture.owner.followers->follower->affected != NULL &&
      !mud_event_is_live(char_has_mud_event(fixture.owner.followers->follower, ePURGEMOB));
  snprintf(query, sizeof(query), "SELECT COUNT(*) FROM pet_data WHERE pet_state = %d",
           PET_STATE_STORED);
  timed_row_dropped = query_single_int(connection, query, -1) == 0 &&
                      query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1) == 2 &&
                      save_char_pets(&fixture.owner) &&
                      query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1) == 1;
  extract_all_followers(&fixture.owner);
  clear_char_event_list(&fixture.second_pet);

  /* Two durable followers: the older identity is restored, the other waits. */
  fixture.owner.followers = &fixture.first_follower;
  fixture.owner.pet_roster_load_state = PET_ROSTER_LOADED;
  reset_pet_save_cache_for_test();
  pair_saved = mysql_query(connection, "DELETE FROM pet_data") == 0 &&
               save_char_pets(&fixture.owner) &&
               query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1) == 2;
  fixture.owner.followers = NULL;
  fixture.owner.pet_roster_load_state = PET_ROSTER_UNLOADED;
  load_char_pets(&fixture.owner);
  snprintf(query, sizeof(query), "SELECT MIN(pet_data_id) FROM pet_data WHERE pet_state = %d",
           PET_STATE_ACTIVE);
  one_admitted =
      fixture.owner.pet_roster_load_state == PET_ROSTER_LOADED &&
      count_followers(&fixture.owner) == 1 && fixture.owner.followers->follower &&
      fixture.owner.followers->follower->pet_data_id == query_single_int(connection, query, -1);
  snprintf(query, sizeof(query), "SELECT MAX(pet_data_id) FROM pet_data WHERE pet_state = %d",
           PET_STATE_STORED);
  stored_id = query_single_int(connection, query, -1);
  one_admitted =
      one_admitted && stored_id > 0 && stored_id > fixture.owner.followers->follower->pet_data_id;
  mysql_query_counter_reset();
  load_char_pets(&fixture.owner);
  retry_inert = mysql_query_counter_value() == 0 && count_followers(&fixture.owner) == 1;
  reset_pet_save_cache_for_test();
  snprintf(query, sizeof(query), "SELECT COUNT(*) FROM pet_data WHERE pet_state = %d",
           PET_STATE_STORED);
  stored_survives_save = save_char_pets(&fixture.owner) &&
                         query_single_int(connection, query, -1) == 1 &&
                         query_single_int(connection, "SELECT COUNT(*) FROM pet_data", -1) == 2;

  reason = NULL;
  reclaimed = pet_retrieve_stored(&fixture.owner, stored_id, &reason);
  reclaim_denied = reclaimed == NULL && reason != NULL && strstr(reason, "General") != NULL &&
                   count_followers(&fixture.owner) == 1 &&
                   query_single_int(connection, query, -1) == 1;
  GET_CHA(&fixture.owner) = 14;
  reason = NULL;
  reclaimed = pet_retrieve_stored(&fixture.owner, stored_id, &reason);
  reclaim_allowed = reclaimed != NULL && reason == NULL && reclaimed->pet_data_id == stored_id &&
                    count_followers(&fixture.owner) == 2 &&
                    query_single_int(connection, query, -1) == 0;
  extract_all_followers(&fixture.owner);
  fixture.owner.followers = NULL;

  /* One undecodable row: nothing is published and every row is retained. */
  snprintf(query, sizeof(query),
           "UPDATE pet_data SET runtime_state = 'invalid-versioned-record' "
           "WHERE pet_data_id = %ld",
           stored_id);
  partial_refused = mysql_query(connection, query) == 0;
  fixture.owner.pet_roster_load_state = PET_ROSTER_UNLOADED;
  load_char_pets(&fixture.owner);
  snprintf(query, sizeof(query), "SELECT COUNT(*) FROM pet_data WHERE pet_state = %d",
           PET_STATE_ACTIVE);
  partial_refused =
      partial_refused && fixture.owner.pet_roster_load_state == PET_ROSTER_LOAD_FAILED &&
      count_followers(&fixture.owner) == 0 && query_single_int(connection, query, -1) == 2;
  extract_pending_chars();

  domain_event_world_forget_character(&fixture.owner);
  w.room.people = NULL;
  character_list = saved_characters;
  end_pet_lifetime_world(&w);
  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);

  CuAssertTrue(tc, timed_saved);
  CuAssertTrue(tc, durable_wins);
  CuAssertTrue(tc, timed_row_dropped);
  CuAssertTrue(tc, pair_saved);
  CuAssertTrue(tc, one_admitted);
  CuAssertTrue(tc, retry_inert);
  CuAssertTrue(tc, stored_survives_save);
  CuAssertTrue(tc, reclaim_denied);
  CuAssertTrue(tc, reclaim_allowed);
  CuAssertTrue(tc, partial_refused);
}

/*
 * The account tier binds every data value through prepared statements. Names,
 * passwords, and emails carrying quotes, backslashes, multibyte text, and
 * SQL-looking fragments must round-trip byte for byte, and the result must not
 * depend on the session's escaping mode.
 */
#define ACCOUNT_CHECK(condition, label)                                                            \
  do                                                                                               \
  {                                                                                                \
    if (!(condition))                                                                              \
      return (label);                                                                              \
  } while (0)

/* Returns NULL on success or a label naming the first failed check. The helper
 * never asserts: a CuTest assertion longjmps past the caller's cleanup, which
 * would leave the test connection installed in the globals. */
static const char *check_account_tier_binds_values(MYSQL *connection, const char *sql_mode,
                                                   const char *account_name,
                                                   const char *lookup_name)
{
  const char *queries[] = {
      "DROP TEMPORARY TABLE IF EXISTS account_data, player_data, unlocked_races, unlocked_classes",
      "CREATE TEMPORARY TABLE account_data ("
      "id INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(64) NOT NULL UNIQUE, "
      "password VARCHAR(255) NOT NULL, experience INT NOT NULL DEFAULT 0, "
      "email VARCHAR(255) NULL, "
      "quit_survey_completed TINYINT(1) NULL) ENGINE=InnoDB",
      /* No primary key: duplicate-name cleanup needs duplicate rows to exist. */
      "CREATE TEMPORARY TABLE player_data ("
      "name VARCHAR(64) NOT NULL, account_id INT NULL, last_online DATETIME NULL) ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE unlocked_races ("
      "account_id INT NOT NULL, race_id INT NOT NULL, "
      "UNIQUE KEY unique_account_race (account_id, race_id)) ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE unlocked_classes ("
      "account_id INT NOT NULL, class_id INT NOT NULL, "
      "UNIQUE KEY unique_account_class (account_id, class_id)) ENGINE=InnoDB",
      NULL};
  const char *password = "$y$j9T$salt'ss\\\"; DROP TABLE account_data; --";
  const char *email = "o'mall\\ey@example.test";
  const char *character_name = "Bob'; DELETE FROM player_data; --";
  struct account_data account;
  struct account_data loaded;
  struct char_data ch;
  struct player_special_data specials;
  char count_query[512];
  char *escaped_name;
  char *owner_name;
  bool schema_created = true;
  int query_index;
  int slot;
  bool race_found = false;
  bool class_found = false;

  memset(&account, 0, sizeof(account));
  memset(&loaded, 0, sizeof(loaded));
  memset(&ch, 0, sizeof(ch));
  memset(&specials, 0, sizeof(specials));
  ch.player_specials = &specials;
  ch.player.name = CuMutableString(character_name);

  ACCOUNT_CHECK((0) == (mysql_query(connection, sql_mode)),
                "(0) == (mysql_query(connection, sql_mode))");
  for (query_index = 0; queries[query_index] != NULL; query_index++)
    if (mysql_query(connection, queries[query_index]))
      schema_created = false;
  ACCOUNT_CHECK(schema_created, "schema_created");

  /* Core row with every string carrying hostile characters, plus unlock sets. */
  account.name = CuMutableString(account_name);
  strlcpy(account.password, password, sizeof(account.password));
  account.email = CuMutableString(email);
  account.experience = 1234;
  account.quit_survey_completed = true;
  account.races[0] = 3;
  account.races[1] = 7;
  account.classes[0] = 2;
  ACCOUNT_CHECK(save_account_checked(&account), "save_account_checked(&account)");
  ACCOUNT_CHECK(account.id > 0, "account.id > 0");

  ACCOUNT_CHECK((0) == (load_account(CuMutableString(lookup_name), &loaded)),
                "(0) == (load_account(CuMutableString(lookup_name), &loaded))");
  ACCOUNT_CHECK((loaded.name) != NULL && strcmp(account_name, loaded.name) == 0,
                "(loaded.name) != NULL && strcmp(account_name, loaded.name) == 0");
  ACCOUNT_CHECK((loaded.password) != NULL && strcmp(password, loaded.password) == 0,
                "(loaded.password) != NULL && strcmp(password, loaded.password) == 0");
  ACCOUNT_CHECK((loaded.email) != NULL && strcmp(email, loaded.email) == 0,
                "(loaded.email) != NULL && strcmp(email, loaded.email) == 0");
  ACCOUNT_CHECK((1234) == (loaded.experience), "(1234) == (loaded.experience)");
  ACCOUNT_CHECK(loaded.quit_survey_completed, "loaded.quit_survey_completed");
  ACCOUNT_CHECK((account.id) == (loaded.id), "(account.id) == (loaded.id)");
  for (slot = 0; slot < MAX_UNLOCKED_RACES; slot++)
    if (loaded.races[slot] == 7)
      race_found = true;
  for (slot = 0; slot < MAX_UNLOCKED_CLASSES; slot++)
    if (loaded.classes[slot] == 2)
      class_found = true;
  ACCOUNT_CHECK(race_found, "race_found");
  ACCOUNT_CHECK(class_found, "class_found");
  ACCOUNT_CHECK((void *)(NULL) == (void *)(loaded.character_names[0]),
                "(void *)(NULL) == (void *)(loaded.character_names[0])");
  free(loaded.name);
  free(loaded.email);
  memset(&loaded, 0, sizeof(loaded));

  /* A missing email binds as SQL NULL rather than the text "NULL". */
  account.email = NULL;
  account.experience = 99;
  account.quit_survey_completed = false;
  ACCOUNT_CHECK(save_account_checked(&account), "save_account_checked(&account)");
  ACCOUNT_CHECK((0) == (load_account(CuMutableString(account_name), &loaded)),
                "(0) == (load_account(CuMutableString(account_name), &loaded))");
  ACCOUNT_CHECK((void *)(NULL) == (void *)(loaded.email),
                "(void *)(NULL) == (void *)(loaded.email)");
  ACCOUNT_CHECK((99) == (loaded.experience), "(99) == (loaded.experience)");
  ACCOUNT_CHECK(!loaded.quit_survey_completed, "!loaded.quit_survey_completed");
  free(loaded.name);
  memset(&loaded, 0, sizeof(loaded));

  /* Character links: create, list, resolve owner, batch relink, dedupe, remove. */
  ACCOUNT_CHECK(link_character_to_account_checked(&ch, &account),
                "link_character_to_account_checked(&ch, &account)");
  load_account_characters(&account);
  ACCOUNT_CHECK((account.character_names[0]) != NULL, "(account.character_names[0]) != NULL");
  ACCOUNT_CHECK((account.character_names[0]) != NULL &&
                    strcmp(character_name, account.character_names[0]) == 0,
                "(account.character_names[0]) != NULL && strcmp(character_name, "
                "account.character_names[0]) == 0");
  ACCOUNT_CHECK((void *)(NULL) == (void *)(account.character_names[1]),
                "(void *)(NULL) == (void *)(account.character_names[1])");
  owner_name = get_char_account_name(character_name);
  ACCOUNT_CHECK((owner_name) != NULL, "(owner_name) != NULL");
  ACCOUNT_CHECK((owner_name) != NULL && strcmp(account_name, owner_name) == 0,
                "(owner_name) != NULL && strcmp(account_name, owner_name) == 0");
  free(owner_name);

  /* The dirty character set drives the placeholder IN (...) relink. */
  ACCOUNT_CHECK(save_account_checked(&account), "save_account_checked(&account)");
  escaped_name = mysql_escape_string_alloc(connection, character_name);
  ACCOUNT_CHECK((escaped_name) != NULL, "(escaped_name) != NULL");
  snprintf(count_query, sizeof(count_query),
           "SELECT COUNT(*) FROM player_data WHERE account_id = %d", account.id);
  ACCOUNT_CHECK((1) == (query_single_int(connection, count_query, -1)),
                "(1) == (query_single_int(connection, count_query, -1))");

  snprintf(count_query, sizeof(count_query),
           "INSERT INTO player_data (name, account_id) VALUES ('%s', %d)", escaped_name,
           account.id);
  ACCOUNT_CHECK((0) == (mysql_query(connection, count_query)),
                "(0) == (mysql_query(connection, count_query))");
  snprintf(count_query, sizeof(count_query),
           "SELECT COUNT(*) FROM player_data WHERE account_id = %d", account.id);
  ACCOUNT_CHECK((2) == (query_single_int(connection, count_query, -1)),
                "(2) == (query_single_int(connection, count_query, -1))");
  load_account_characters(&account);
  ACCOUNT_CHECK((1) == (query_single_int(connection, count_query, -1)),
                "(1) == (query_single_int(connection, count_query, -1))");
  ACCOUNT_CHECK((account.character_names[0]) != NULL &&
                    strcmp(character_name, account.character_names[0]) == 0,
                "(account.character_names[0]) != NULL && strcmp(character_name, "
                "account.character_names[0]) == 0");
  ACCOUNT_CHECK((void *)(NULL) == (void *)(account.character_names[1]),
                "(void *)(NULL) == (void *)(account.character_names[1])");

  remove_char_from_account(&ch, &account);
  ACCOUNT_CHECK((0) == (query_single_int(connection, count_query, -1)),
                "(0) == (query_single_int(connection, count_query, -1))");
  ACCOUNT_CHECK((void *)(NULL) == (void *)(account.character_names[0]),
                "(void *)(NULL) == (void *)(account.character_names[0])");
  ACCOUNT_CHECK((void *)(NULL) == (void *)(get_char_account_name(character_name)),
                "(void *)(NULL) == (void *)(get_char_account_name(character_name))");
  free(escaped_name);

  for (slot = 0; slot < MAX_CHARS_PER_ACCOUNT; slot++)
    free(account.character_names[slot]);
  return NULL;
}

#undef ACCOUNT_CHECK

void Test_account_tier_binds_hostile_values_in_every_sql_mode(CuTest *tc)
{
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  const char *account_name = "Ol'R\xc3\xa9\\ille\"); DROP TABLE account_data; --";
  const char *lookup_name = "oL'r\xc3\xa9\\ILLE\"); drop TABLE account_data; --";
  MYSQL *connection;
  MYSQL *saved_conn;
  const char *default_mode_failure;
  const char *no_backslash_failure;
  bool saved_available;

  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }

  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }
  mysql_set_character_set(connection, "utf8mb4");

  saved_conn = conn;
  saved_available = mysql_available;
  conn = connection;
  mysql_available = true;

  default_mode_failure = check_account_tier_binds_values(connection, "SET SESSION sql_mode = ''",
                                                         account_name, lookup_name);
  no_backslash_failure = check_account_tier_binds_values(
      connection, "SET SESSION sql_mode = 'NO_BACKSLASH_ESCAPES'", account_name, lookup_name);

  /* Restore the globals before any assertion can longjmp out of this test. */
  mysql_close(connection);
  conn = saved_conn;
  mysql_available = saved_available;

  CuAssert(tc, default_mode_failure != NULL ? default_mode_failure : "default sql_mode",
           default_mode_failure == NULL);
  CuAssert(tc, no_backslash_failure != NULL ? no_backslash_failure : "NO_BACKSLASH_ESCAPES",
           no_backslash_failure == NULL);
}

static bool account_names_include(const struct account_data *account, const char *name)
{
  int slot;

  for (slot = 0; slot < MAX_CHARS_PER_ACCOUNT; slot++)
    if (account->character_names[slot] != NULL && !str_cmp(account->character_names[slot], name))
      return true;
  return false;
}

static int account_link_count(MYSQL *connection, int account_id)
{
  char query[128];

  snprintf(query, sizeof(query), "SELECT COUNT(*) FROM player_data WHERE account_id = %d",
           account_id);
  return query_single_int(connection, query, -1);
}

/* Deleting a character unlinks it from its account in a transaction that the
 * deletion flow in character_creation.c either rolls back or commits. A commit
 * must also refresh every other connected view of the account, or a later save
 * from that view would link the deleted character again. */
void Test_account_character_removal_commits_or_rolls_back_the_link(CuTest *tc)
{
  const char *queries[] = {
      "CREATE TEMPORARY TABLE account_data ("
      "id INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(64) NOT NULL, "
      "password VARCHAR(255) NOT NULL, experience INT NOT NULL, email VARCHAR(255) NULL, "
      "quit_survey_completed BOOLEAN NOT NULL) ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE player_data (name VARCHAR(30) NOT NULL PRIMARY KEY, "
      "account_id INT DEFAULT NULL, last_online DATETIME DEFAULT NULL) ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE unlocked_races (account_id INT NOT NULL, race_id INT NOT NULL, "
      "UNIQUE KEY unique_account_race (account_id, race_id)) ENGINE=InnoDB",
      "CREATE TEMPORARY TABLE unlocked_classes (account_id INT NOT NULL, class_id INT NOT NULL, "
      "UNIQUE KEY unique_account_class (account_id, class_id)) ENGINE=InnoDB",
      NULL};
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  struct descriptor_data *saved_descriptors;
  struct descriptor_data viewer;
  struct account_data account;
  struct account_data other_view;
  struct char_data first;
  struct char_data second;
  MYSQL *connection;
  MYSQL *saved_conn;
  bool saved_available;
  bool schema_created = true;
  bool account_saved = false;
  bool linked = false;
  bool view_had_first = false;
  bool refused_incomplete = false;
  bool rolled_back_stage = false;
  bool committed = false;
  bool view_has_first = true;
  bool view_has_second = false;
  bool refused_null_commit = false;
  int after_link = -1;
  int after_rollback = -1;
  int after_commit = -1;
  int query_index;
  int slot;

  if (enabled == NULL || strcmp(enabled, "1") != 0)
  {
    CuAssertTrue(tc, 1);
    return;
  }

  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }

  saved_conn = conn;
  saved_available = mysql_available;
  saved_descriptors = descriptor_list;
  conn = connection;
  mysql_available = true;
  memset(&viewer, 0, sizeof(viewer));
  memset(&account, 0, sizeof(account));
  memset(&other_view, 0, sizeof(other_view));
  memset(&first, 0, sizeof(first));
  memset(&second, 0, sizeof(second));
  first.player.name = CuMutableString("Removalfirst");
  second.player.name = CuMutableString("Removalsecond");
  /* A second connection logged in to the same account, at its menu. */
  STATE(&viewer) = CON_ACCOUNT_MENU;
  viewer.account = &other_view;
  descriptor_list = &viewer;

  for (query_index = 0; queries[query_index] != NULL; query_index++)
    if (mysql_query(connection, queries[query_index]))
    {
      schema_created = false;
      break;
    }

  if (schema_created)
  {
    account.name = CuMutableString("RemovalAccount");
    strlcpy(account.password, "test-password", sizeof(account.password));
    account_saved = save_account_checked(&account) && account.id > 0;
  }
  if (account_saved)
  {
    linked = link_character_to_account_checked(&first, &account) &&
             link_character_to_account_checked(&second, &account);
    after_link = account_link_count(connection, account.id);
    other_view.id = account.id;
    load_account_characters(&other_view);
    view_had_first = account_names_include(&other_view, "Removalfirst");

    refused_incomplete = !begin_account_character_removal(NULL, &account) &&
                         !begin_account_character_removal(&first, NULL);
    rolled_back_stage = begin_account_character_removal(&first, &account);
    rollback_account_character_removal();
    after_rollback = account_link_count(connection, account.id);

    committed = begin_account_character_removal(&first, &account) &&
                commit_account_character_removal(&account);
    after_commit = account_link_count(connection, account.id);
    view_has_first = account_names_include(&other_view, "Removalfirst");
    view_has_second = account_names_include(&other_view, "Removalsecond");
    refused_null_commit = !commit_account_character_removal(NULL);
  }

  /* Restore the globals before any assertion can longjmp out of this test. */
  for (slot = 0; slot < MAX_CHARS_PER_ACCOUNT; slot++)
  {
    free(account.character_names[slot]);
    free(other_view.character_names[slot]);
  }
  descriptor_list = saved_descriptors;
  mysql_close(connection);
  conn = saved_conn;
  mysql_available = saved_available;

  CuAssertTrue(tc, schema_created);
  CuAssertTrue(tc, account_saved);
  CuAssertTrue(tc, linked);
  CuAssertIntEquals(tc, 2, after_link);
  CuAssertTrue(tc, view_had_first);
  CuAssertTrue(tc, refused_incomplete);
  CuAssertTrue(tc, rolled_back_stage);
  CuAssertIntEquals(tc, 2, after_rollback);
  CuAssertTrue(tc, committed);
  CuAssertIntEquals(tc, 1, after_commit);
  CuAssertTrue(tc, !view_has_first);
  CuAssertTrue(tc, view_has_second);
  CuAssertTrue(tc, refused_null_commit);
}

void Test_load_wilderness_reads_the_zone_row(CuTest *tc)
{
  MYSQL *connection;
  MYSQL *saved_conn = conn;
  bool saved_available = mysql_available;
  struct wilderness_data *wild;
  struct zone_data *saved_zone_table = zone_table;
  zone_rnum saved_top = top_of_zone_table;
  struct zone_data only_zone;
  static const char *const setup[] = {
      "CREATE TEMPORARY TABLE wilderness_data (id INT, zone_vnum INT, nav_vnum INT, "
      "dynamic_vnum_pool_start INT, dynamic_vnum_pool_end INT, x_size INT, y_size INT, "
      "elevation_seed INT, distortion_seed INT, moisture_seed INT, min_temp INT, max_temp INT)",
      "INSERT INTO wilderness_data VALUES (7, 999001, 1000001, 1000100, 1000900, 2048, 1024, "
      "11, 13, 17, -30, 45)",
  };
  size_t i;
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");

  if (enabled == NULL || strcmp(enabled, "1") != 0)
    return;
  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }
  for (i = 0; i < sizeof(setup) / sizeof(setup[0]); i++)
  {
    if (mysql_query(connection, setup[i]) != 0)
    {
      mysql_close(connection);
      CuFail(tc, "could not stage the wilderness_data fixture");
      return;
    }
  }

  /* real_zone() needs a table to search; the zone is not loaded, so it resolves to NOWHERE. */
  memset(&only_zone, 0, sizeof(only_zone));
  only_zone.number = 1;
  zone_table = &only_zone;
  top_of_zone_table = 0;
  conn = connection;
  mysql_available = true;
  wild = load_wilderness(999001);
  conn = saved_conn;
  mysql_available = saved_available;
  zone_table = saved_zone_table;
  top_of_zone_table = saved_top;
  mysql_query(connection, "DROP TEMPORARY TABLE wilderness_data");
  mysql_close(connection);

  CuAssertPtrNotNull(tc, wild);
  CuAssertIntEquals(tc, 7, wild->id);
  CuAssertIntEquals(tc, NOWHERE, wild->zone);
  CuAssertIntEquals(tc, 1000001, wild->nav_vnum);
  CuAssertIntEquals(tc, 1000100, wild->dynamic_vnum_pool_start);
  CuAssertIntEquals(tc, 1000900, wild->dynamic_vnum_pool_end);
  CuAssertIntEquals(tc, 2048, wild->x_size);
  CuAssertIntEquals(tc, 1024, wild->y_size);
  CuAssertIntEquals(tc, 11, wild->elevation_seed);
  CuAssertIntEquals(tc, 13, wild->distortion_seed);
  CuAssertIntEquals(tc, 17, wild->moisture_seed);
  CuAssertIntEquals(tc, -30, wild->min_temp);
  CuAssertIntEquals(tc, 45, wild->max_temp);
  free(wild);
}

/* load_account() refuses a missing name or destination without touching either. */
void Test_load_account_rejects_null_name_or_account(CuTest *tc)
{
  struct account_data account;
  char name[] = "Nobody";

  memset(&account, 0, sizeof(account));
  CuAssertIntEquals(tc, -1, load_account(NULL, &account));
  CuAssertIntEquals(tc, -1, load_account(name, NULL));
  CuAssertPtrEquals(tc, NULL, account.name);
}

/* Mail delete checked whether the player could see any mail at all, not the mail it named (issue
 * 228), so a player with one letter could mark any mail id deleted for themselves. */
void Test_database_mail_delete_needs_access_to_the_named_mail(CuTest *tc)
{
  const char *enabled = getenv("LUMINARI_TEST_MYSQL_ENABLE");
  MYSQL *saved_conn = conn;
  bool saved_available = mysql_available;
  MYSQL *connection;
  struct char_data *ch;
  struct descriptor_data descriptor;
  bool prepared, refused, deleted;
  int foreign_rows, own_rows;

  if (enabled == NULL || strcmp(enabled, "1") != 0)
    return;
  connection = open_test_database();
  if (connection == NULL)
  {
    CuFail(tc, "could not connect to the explicitly configured test database");
    return;
  }
  prepared =
      mysql_query(connection, "CREATE TEMPORARY TABLE player_mail (mail_id INT UNSIGNED "
                              "AUTO_INCREMENT PRIMARY KEY, sender VARCHAR(255) NOT NULL, receiver "
                              "VARCHAR(255) NOT NULL, subject VARCHAR(255) NOT NULL, message TEXT "
                              "NOT NULL, date_sent DATE DEFAULT NULL)") == 0 &&
      mysql_query(connection, "CREATE TEMPORARY TABLE player_mail_read (player_name VARCHAR(255) "
                              "NOT NULL, mail_id INT NOT NULL, PRIMARY KEY (player_name, "
                              "mail_id))") == 0 &&
      mysql_query(connection, "CREATE TEMPORARY TABLE player_mail_deleted (player_name "
                              "VARCHAR(255) NOT NULL, mail_id INT NOT NULL, PRIMARY KEY "
                              "(player_name, mail_id))") == 0 &&
      mysql_query(connection, "INSERT INTO player_mail (mail_id, sender, receiver, subject, "
                              "message) VALUES (1, 'Zzsender', 'Zzmailer', 'mine', 'hello'), (2, "
                              "'Zzsender', 'Zzother', 'theirs', 'secret')") == 0;

  ch = new_char();
  ch->player.name = strdup("Zzmailer");
  memset(&descriptor, 0, sizeof(descriptor));
  descriptor.output = descriptor.small_outbuf;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  descriptor.character = ch;
  descriptor.pProtocol = ProtocolCreate();
  descriptor.connected = CON_PLAYING;
  ch->desc = &descriptor;
  conn = connection;
  mysql_available = true;

  do_new_mail(ch, "delete 2", 0, 0);
  refused = strstr(descriptor.output, "That mail is not accessible to you.") != NULL;
  foreign_rows = query_single_int(connection,
                                  "SELECT COUNT(*) FROM player_mail_deleted WHERE mail_id = 2", -1);
  descriptor.small_outbuf[0] = '\0';
  descriptor.bufptr = 0;
  descriptor.bufspace = SMALL_BUFSIZE - 1;
  do_new_mail(ch, "delete 1", 0, 0);
  deleted = strstr(descriptor.output, "You have successfully deleted that mail.") != NULL;
  own_rows = query_single_int(connection,
                              "SELECT COUNT(*) FROM player_mail_deleted WHERE mail_id = 1 AND "
                              "player_name = 'Zzmailer'",
                              -1);

  conn = saved_conn;
  mysql_available = saved_available;
  mysql_close(connection);
  ch->desc = NULL;
  ProtocolDestroy(descriptor.pProtocol);
  free_char(ch);

  CuAssertTrue(tc, prepared);
  CuAssertTrue(tc, refused);
  CuAssertIntEquals(tc, 0, foreign_rows);
  CuAssertTrue(tc, deleted);
  CuAssertIntEquals(tc, 1, own_rows);
}
