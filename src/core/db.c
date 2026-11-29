/**************************************************************************
 *  File: db.c                                         Part of LuminariMUD *
 *  Usage: Loading/saving chars, booting/resetting world, internal funcs.  *
 *                                                                         *
 *  All rights reserved.  See license for complete information.            *
 *                                                                         *
 *  Copyright (C) 1993, 94 by the Trustees of the Johns Hopkins University *
 *  CircleMUD is based on DikuMUD, Copyright (C) 1990, 1991.               *
 **************************************************************************/

#define __DB_C__

#include "conf.h"
#include "sysdep.h"
#include "structs.h"
#include "magic/buff_sequence.h"
#include "vessels/transport_jobs.h"
#include "movement/door_state.h"
#include "utils.h"
#include "db.h"
#include "comm.h"
#include "handler.h"
#include "magic/spells.h"
#include "magic/spell_lists.h"
#include "comms/mail.h"
#include "interpreter.h"
#include "obj/house.h"
#include "constants.h"
#include "olc/oasis.h"
#include "dgscript/dg_scripts.h"
#include "dgscript/dg_event.h"
#include "events/domain_event_runtime.h"
#include "events/domain_event_world.h"
#include "events/domain_object_transfer.h"
#include "events/activity_manager.h"
#include "events/active_world.h"
#include "events/periodic_owners.h"
#include "act/act.h"
#include "player/ban.h"
#include "obj/treasure.h"
#include "spec/spec_binding.h"
#include "spec/spec_assign.h"
#include "spec/spec_effective_binding.h"
#include "spec/spec_registry.h"
#include "olc/genzon.h"
#include "olc/genolc.h"
#include "olc/genobj.h" /* for free_object_strings */
#include "olc/genwld.h"
#include "config/config.h" /* for the default config values. */
#include "combat/fight.h"
#include "combat/projectiles.h"
#include "combat/traps.h"
#include "modify.h"
#include "obj/shop.h"
#include "quest/quest.h"
#include "comms/ibt.h"
#include "obj/spec_artifacts.h"
#include "events/mud_event.h"
#include "ai/ai_service.h"
#include "character/class.h"
#include "clan/clan.h"
#include "clan/clan_economy.h"
#include "olc/msgedit.h"
#include "craft/craft.h"
#include "quest/hlquest.h"
#include "mudlim.h"
#include "character/perks.h"
#include "combat/spec_abilities.h"
#include "help.h"
#include "wilderness/spatial_core.h"
#include "wilderness/spatial_visual.h"
#include "wilderness/spatial_audio.h"
#include "wilderness/resource_system.h"
#include "wilderness/resource_depletion.h"
#include "mob/mob_autoroll.h"
#include "wilderness/perlin.h"
#include "wilderness/wilderness.h"
#include "wilderness/resource_system.h"
#include "database/mysql.h"
#include "comms/mysql_boards.h" /* MySQL board system */
#include "database/db_init.h"
#include "character/feats.h"
#include "events/actionqueues.h"
#include "magic/domains_schools.h"
#include "character/talents.h"
#include "combat/grapple.h"
#include "character/race.h"
#include "vessels/vessels.h"
#include "vessels/vessel_periodic.h"
#include "events/character_periodic.h"
#include "events/point_update_periodic.h"
#include "vessels/vessels_moving_rooms.h"
#include "magic/spell_prep.h"
#include "craft/crafts.h" /* NewCraft */
#include <sys/stat.h>
#include "movement/movement_tracks.h" /* includes trail data structures */
#include "character/premadebuilds.h"
#include "combat/encounters.h"
#include "quest/hunts.h"
#include "character/evolutions.h"
#include "obj/treasure.h"
#include "combat/assign_wpn_armor.h"
#include "character/backgrounds.h"
#include "craft/crafting_new.h"
#include "craft/crafting_recipes.h"
#include "mob/mob_spellslots.h"
#include "mob/mob_known_spells.h"
#include "magic/moon_bonus_spells.h" /* For moon-based bonus spell slots */
#include "character/bardic_performance.h"
#include "perfmon.h"

/*  declarations of most of the 'global' variables */
struct config_data config_info; /* Game configuration list.	 */

struct room_data *world = NULL; /* array of rooms		 */
room_rnum top_of_world = 0;     /* ref to top element of world	 */

struct raff_node *raff_list = NULL; // list of room affections

struct char_data *character_list = NULL; /* global linked list of chars	*/
struct index_data *mob_index = NULL;     /* index table for mobile file	 */
struct char_data *mob_proto = NULL;      /* prototypes for mobs		 */
mob_rnum top_of_mobt = 0;                /* top of mobile index table	 */

struct obj_data *object_list = NULL; /* global linked list of objs	*/
struct index_data *obj_index = NULL; /* index table for object file	 */
struct obj_data *obj_proto = NULL;   /* prototypes for objs		 */
obj_rnum top_of_objt = 0;            /* top of object index table	 */

static struct obj_data *autoproc_object_list = NULL;
static struct obj_data *autoproc_iteration_next = NULL;
static size_t autoproc_object_count = 0;
static bool autoproc_iteration_active = false;

/* Object rnum hash table for fast lookups */
struct obj_rnum_hash_bucket obj_rnum_hash[OBJ_RNUM_HASH_SIZE];

struct zone_data *zone_table = NULL; /* zone table      */
zone_rnum top_of_zone_table = 0;     /* top element of zone tab   */

struct region_data *region_table = NULL; /* Region table */
region_rnum top_of_region_table = -1;    /* top element of region tab */

struct path_data *path_table = NULL;   /* Path table */
path_rnum top_of_path_table = NOWHERE; /* top element of path tab */

/* begin previously located in players.c */
struct player_index_element *player_table = NULL; /* index to plr file   */
int top_of_p_table = 0;                           /* ref to top of table     */
int top_of_p_file = 0;                            /* ref of size of p file   */
long top_idnum = 0;                               /* highest idnum in use    */
/* end previously located in players.c */

struct message_list fight_messages[MAX_MESSAGES]; /* fighting messages	 */

struct index_data **trig_index = NULL; /* index table for triggers      */
struct trig_data *trigger_list = NULL; /* all attached triggers */
int top_of_trigt = 0;                  /* top of trigger index table    */
long max_mob_id = MOB_ID_BASE;         /* for unique mob id's           */
long max_obj_id = OBJ_ID_BASE;         /* for unique obj id's           */
int dg_owner_purged = 0;               /* For control of scripts        */

struct aq_data *aquest_table = NULL; /* Autoquests table              */
qst_rnum total_quests = 0;           /* top of autoquest table        */

struct shop_data *shop_index = NULL; /* index table for shops         */
int top_shop = -1;                   /* top of shop table             */

int no_mail = 0;                   /* mail disabled?		 */
int mini_mud = 0;                  /* mini-mud mode?		 */
int no_rent_check = 0;             /* skip rent check on boot?	 */
time_t boot_time = 0;              /* time of mud boot		 */
int circle_restrict = 0;           /* level of game restriction	 */
room_rnum r_mortal_start_room = 0; /* rnum of mortal start room	 */
room_rnum r_immort_start_room = 0; /* rnum of immort start room	 */
room_rnum r_frozen_start_room = 0; /* rnum of frozen start room	 */


char *credits = NULL;    /* game credits			 */
char *news = NULL;       /* mud news			 */
char *motd = NULL;       /* message of the day - mortals  */
char *imotd = NULL;      /* message of the day - immorts  */
char *GREETINGS = NULL;  /* opening credits screen        */
char *help = NULL;       /* help screen			 */
char *ihelp = NULL;      /* help screen (immortals)       */
char *info = NULL;       /* info page			 */
char *wizlist = NULL;    /* list of higher gods		 */
char *immlist = NULL;    /* list of peon gods		 */
char *background = NULL; /* background story		 */
char *handbook = NULL;   /* handbook for new immortals	 */
char *policies = NULL;   /* policies page		 */
char *bugs = NULL;       /* bugs file                     */
char *typos = NULL;      /* typos file                    */
char *ideas = NULL;      /* ideas file                    */

/* Legacy help system globals - retained for compatibility but no longer used */
int top_of_helpt = 0;
struct help_index_element *help_table = NULL;

struct social_messg *soc_mess_list = NULL; /* list of socials */
int top_of_socialt = -1;                   /* number of socials */

time_t newsmod = 0; /* Time news file was last modified. */
time_t motdmod = 0; /* Time motd file was last modified. */

struct time_info_data time_info;      /* the infomation about the time    */
struct weather_data weather_info;     /* the infomation about the weather */
struct player_special_data dummy_mob; /* dummy spec area for mobs	*/
struct reset_q_type reset_q;          /* queue of zones to be reset	 */

struct staffevent_struct staffevent_data = {
    -1, 0,
    3 * SECS_PER_MUD_HOUR *PASSES_PER_SEC}; /* first value is event index which starts with 0,
                                               -1 means no event */
struct happyhour happy_data = {0, 0, 0, 0, 0};

/* declaration of local (file scope) variables */
static int converting = FALSE;

int weighted_object_bonuses[NUM_ITEM_WEARS][NUM_APPLIES];

/* Local (file scope) utility functions */
static int check_bitvector_names(bitvector_t bits, size_t namecount, const char *whatami,
                                 const char *whatbits);
static int check_object_spell_number(struct obj_data *obj, int val);
static int check_object_level(struct obj_data *obj, int val);
static int check_object(struct obj_data *);
static void load_zones(FILE *fl, char *zonename);
static int file_to_string_alloc(const char *name, char **buf);
static int count_alias_records(FILE *fl);
static void parse_simple_mob(FILE *mob_f, int i, int nr);
static void interpret_espec(const char *keyword, const char *value, int i, int nr);
static void parse_espec(char *buf, int i, int nr);
static void parse_enhanced_mob(FILE *mob_f, int i, int nr);
static void get_one_line(FILE *fl, char *buf);
static void check_start_rooms(void);
static void renum_zone_table(void);
static void log_zone_error(zone_rnum zone, int cmd_no, const char *message);
static bool rol_reset_calendar_matches(int hour, int day, int weekday, int month);
static bool rol_reset_follow(int mode, room_rnum room, mob_rnum leader_num, mob_rnum follower_num);
static bool rol_reset_remove_mobile(room_rnum room, mob_rnum mob_num, bool combat_guard);
static void rol_reset_legacy_door(room_rnum room, int direction, int state);
static void reset_time(void);
static char fread_letter(FILE *fp);
static void free_followers(struct follow_type *k);
static void load_default_config(void);
static void free_extra_descriptions(struct extra_descr_data *edesc);
static bitvector_t asciiflag_conv_aff(char *flag);
static int help_sort(const void *a, const void *b);
void assign_deities(void);

/* Ils: Global result_q needed for init_result_q, push_result & test_result */
struct
{
  int tail, size;
  bool q[RQ_MAXSIZE];
} result_q;

/* init_result_q
 * note: just prepares the result_q for usage */
static void init_result_q(void)
{
  result_q.size = 0;
  result_q.tail = 0;
}

/* push_result
 * Note: will push result into the result_q at head of queue.
 * Queue will be treated as a fixed sized circular list, of 127 entries,
 * new entries will overwrite the oldest entries after 127 results have
 * been enqueued.
 * note: result_q.tail is kept 1 ahead of valid results so that
 *       result_q.tail - 1 = previous result */
static void push_result(byte result)
{
  result_q.q[result_q.tail] = result;
  result_q.size++;
  if (result_q.size > RQ_MAXSIZE)
    result_q.size = RQ_MAXSIZE;
  result_q.tail = (result_q.tail + 1) % RQ_MAXSIZE;
}

/* test_result
 * returns - if offset is positive
 *             TRUE if result stored at tail - abs(offset) is TRUE
 *             FALSE if result stored at tail - abs(offset) is FALSE
 *         - if offset is negative
 *             FALSE if result stored at tail - abs(offset) is TRUE
 *             TRUE if result stored at tail - abs(offset) is FALSE
 *         - if offset is zero return TRUE
 * note: a zero offset indicates the command does not depend on previous results
 *       so it always returns TRUE.
 * note: does not remove the value from the queue
 * using a fixed sized queue as a way to make a circular list
 * usage: TRUE should mean execute the command
 *        FALSE should mean don't execute the command
 * NOTE: Uses the ZONE_ERROR macro defined for reset_zone */
static sbyte test_result(sbyte offset, zone_rnum zone, int cmd_no)
{
  if (abs(offset) > result_q.size)
  {
    log("ZONE ERROR: Zone #%" PRI_IDX
        ", Line %d, Command #%d ('%c'): if_flag %d references command #%d "
        "back, but only %d commands have executed so far.",
        zone_table[zone].number, zone_table[zone].cmd[cmd_no].line, cmd_no + 1,
        zone_table[zone].cmd[cmd_no].command, offset, abs(offset), result_q.size);
    log("ZONE FIX: Change the if_flag from %d to 0 (always execute) or to a smaller value (1-%d) "
        "that references an existing previous command.",
        offset, result_q.size > 0 ? result_q.size : 1);
    if (cmd_no == 0)
    {
      log("ZONE FIX: This is the FIRST command in the zone - it cannot depend on previous "
          "commands! Set if_flag to 0.");
    }
    return FALSE;
  }

  if (offset == 0)
    return TRUE;

  else if (offset > 0)
    return (result_q.q[((RQ_MAXSIZE - (abs(offset) - result_q.tail)) % RQ_MAXSIZE)]);
  else
    /* NOLINTNEXTLINE(bugprone-narrowing-conversions) -- ! yields 0 or 1, which sbyte holds */
    return !(result_q.q[((RQ_MAXSIZE - (abs(offset) - result_q.tail)) % RQ_MAXSIZE)]);
}

/* routines for booting the system */
char *fread_action(FILE *fl, int nr)
{
  char buf[MAX_STRING_LENGTH] = {'\0'};
  int i = 0;

  if (!fgets(buf, MAX_STRING_LENGTH, fl))
  {
    if (feof(fl))
      log("SYSERR: fread_action: unexpected EOF near action #%d", nr);
    else
      log("SYSERR: fread_action: read error near action #%d: %s", nr, strerror(errno));
    /* SYSERR_DESC: fread_action() will fail if it discovers an end of file
     * marker before it is able to read in the expected string.  This can be
     * caused by a truncated socials file. */
    exit(1);
  }
  if (*buf == '#')
    return (NULL);

  parse_at(buf);

  /* Some clients interpret '\r' the same as { '\r' '\n' }, so the original way of just
     replacing '\n' with '\0' would appear as 2 new lines following the action */
  for (i = 0; buf[i] != '\0'; i++)
    if (buf[i] == '\r' || buf[i] == '\n')
    {
      buf[i] = '\0';
      break;
    }

  return (strdup(buf));
}

static void boot_social_messages(void)
{
  FILE *fl;
  int nr = 0, hide, min_char_pos, min_pos, min_lvl, curr_soc = -1;
  char next_soc[MAX_STRING_LENGTH] = {'\0'}, sorted[MAX_INPUT_LENGTH] = {'\0'};

  if (CONFIG_NEW_SOCIALS == TRUE)
  {
    /* open social file */
    if (!(fl = fopen(SOCMESS_FILE_NEW, "r")))
    {
      log("SYSERR: can't open socials file '%s': %s", SOCMESS_FILE_NEW, strerror(errno));
      /* SYSERR_DESC: This error, from boot_social_messages(), occurs when the
       * server fails to open the file containing the social messages.  The
       * error at the end will indicate the reason why. */
      exit(1);
    }
    /* count socials */
    *next_soc = '\0';
    while (!feof(fl))
    {
      if (!fgets(next_soc, MAX_STRING_LENGTH, fl))
        break;
      if (*next_soc == '~')
        top_of_socialt++;
    }
  }
  else
  { /* old style */

    /* open social file */
    if (!(fl = fopen(SOCMESS_FILE, "r")))
    {
      log("SYSERR: can't open socials file '%s': %s", SOCMESS_FILE, strerror(errno));
      /* SYSERR_DESC: This error, from boot_social_messages(), occurs when the
       * server fails to open the file containing the social messages.  The
       * error at the end will indicate the reason why. */
      exit(1);
    }
    /* count socials */
    while (!feof(fl))
    {
      if (!fgets(next_soc, MAX_STRING_LENGTH, fl))
        break;
      if (*next_soc == '\n' || *next_soc == '\r')
        top_of_socialt++; /* all socials are followed by a blank line */
    }
  }

  log("Social table contains %d socials.", top_of_socialt);
  if (!rewind_stream(fl))
    exit(1);

  CREATE(soc_mess_list, struct social_messg, top_of_socialt + 1);

  /* now read 'em */
  for (;;)
  {
    if (fscanf(fl, " %s ", next_soc) != 1)
    {
      log("SYSERR: Failed to read social command");
      break;
    }
    if (*next_soc == '$')
      break;
    if (CONFIG_NEW_SOCIALS == TRUE)
    {
      if (strict_fscanf(fl, " %s %d %d %d %d \n", sorted, &hide, &min_char_pos, &min_pos,
                        &min_lvl) != 5)
      {
        log("SYSERR: format error in social file near social '%s'", next_soc);
        /* SYSERR_DESC: From boot_social_messages(), this error is output when
         * the server is expecting to find the remainder of the first line of the
         * social ('hide' and 'minimum position').  These must follow the name of
         * the social with a single space such as: 'accuse 0 5\n'. This error
         * often occurs when one of the numbers is missing or the social name has
         * a space in it (i.e., 'bend over'). */
        exit(1);
      }
      curr_soc++;
      soc_mess_list[curr_soc].command = strdup(next_soc + 1);
      soc_mess_list[curr_soc].sort_as = strdup(sorted);
      soc_mess_list[curr_soc].hide = hide;
      soc_mess_list[curr_soc].min_char_position = min_char_pos;
      soc_mess_list[curr_soc].min_victim_position = min_pos;
      soc_mess_list[curr_soc].min_level_char = min_lvl;
    }
    else
    { /* old style */
      if (strict_fscanf(fl, " %d %d \n", &hide, &min_pos) != 2)
      {
        log("SYSERR: format error in social file near social '%s'", next_soc);
        /* SYSERR_DESC: From boot_social_messages(), this error is output when the
         * server is expecting to find the remainder of the first line of the
         * social ('hide' and 'minimum position').  These must follow the name of
         * the social with a single space such as: 'accuse 0 5\n'. This error
         * often occurs when one of the numbers is missing or the social name has
         * a space in it (i.e., 'bend over'). */
        exit(1);
      }
      curr_soc++;
      soc_mess_list[curr_soc].command = strdup(next_soc);
      soc_mess_list[curr_soc].sort_as = strdup(next_soc);
      soc_mess_list[curr_soc].hide = hide;
      soc_mess_list[curr_soc].min_char_position = POS_RESTING;
      soc_mess_list[curr_soc].min_victim_position = min_pos;
      soc_mess_list[curr_soc].min_level_char = 0;
    }

#ifdef CIRCLE_ACORN
    if (fgetc(fl) != '\n')
      log("SYSERR: Acorn bug workaround failed.");
      /* SYSERR_DESC: The only time that this error should ever arise is if you
       * are running your MUD on the Acorn platform.  The error arises when the
       * server cannot properly read a '\n' out of the file at the end of the
       * first line of the social (that with 'hide' and 'min position').  This
       * is in boot_social_messages(). */
#endif

    soc_mess_list[curr_soc].char_no_arg = fread_action(fl, nr);
    soc_mess_list[curr_soc].others_no_arg = fread_action(fl, nr);
    soc_mess_list[curr_soc].char_found = fread_action(fl, nr);

    /* if no char_found, the rest is to be ignored */
    if (CONFIG_NEW_SOCIALS == FALSE && !soc_mess_list[curr_soc].char_found)
      continue;

    soc_mess_list[curr_soc].others_found = fread_action(fl, nr);
    soc_mess_list[curr_soc].vict_found = fread_action(fl, nr);
    soc_mess_list[curr_soc].not_found = fread_action(fl, nr);
    soc_mess_list[curr_soc].char_auto = fread_action(fl, nr);
    soc_mess_list[curr_soc].others_auto = fread_action(fl, nr);

    if (CONFIG_NEW_SOCIALS == FALSE)
      continue;

    soc_mess_list[curr_soc].char_body_found = fread_action(fl, nr);
    soc_mess_list[curr_soc].others_body_found = fread_action(fl, nr);
    soc_mess_list[curr_soc].vict_body_found = fread_action(fl, nr);
    soc_mess_list[curr_soc].char_obj_found = fread_action(fl, nr);
    soc_mess_list[curr_soc].others_obj_found = fread_action(fl, nr);
  }

  /* close file & set top */
  fclose(fl);
  assert(curr_soc <= top_of_socialt);
  top_of_socialt = curr_soc;
}

/* this is necessary for the autowiz system */
void reboot_wizlists(void)
{
  file_to_string_alloc(WIZLIST_FILE, &wizlist);
  file_to_string_alloc(IMMLIST_FILE, &immlist);
}

/* Wipe out all the loaded text files, for shutting down. */
void free_text_files(void)
{
  char **textfiles[] = {&wizlist,   &immlist, &news,  &credits,  &motd,     &imotd,
                        &help,      &ihelp,   &info,  &policies, &handbook, &background,
                        &GREETINGS, &bugs,    &typos, &ideas,    NULL};
  int rf;

  for (rf = 0; textfiles[rf]; rf++)
    if (*textfiles[rf])
    {
      free(*textfiles[rf]);
      *textfiles[rf] = NULL;
    }
}

/* Too bad it doesn't check the return values to let the user know about -1
 * values.  This will result in an 'Okay.' to a 'reload' command even when the
 * string was not replaced. To fix later. */
ACMD(do_reboot)
{
  char arg[MAX_INPUT_LENGTH] = {'\0'};

  one_argument(argument, arg, sizeof(arg));

  if (!str_cmp(arg, "all") || *arg == '*')
  {
    if (file_to_string_alloc(GREETINGS_FILE, &GREETINGS) == 0)
      prune_crlf(GREETINGS);
    if (file_to_string_alloc(WIZLIST_FILE, &wizlist) < 0)
      send_to_char(ch, "Cannot read wizlist\r\n");
    if (file_to_string_alloc(IMMLIST_FILE, &immlist) < 0)
      send_to_char(ch, "Cannot read immlist\r\n");
    if (file_to_string_alloc(NEWS_FILE, &news) < 0)
      send_to_char(ch, "Cannot read news\r\n");
    if (file_to_string_alloc(CREDITS_FILE, &credits) < 0)
      send_to_char(ch, "Cannot read credits\r\n");
    if (file_to_string_alloc(MOTD_FILE, &motd) < 0)
      send_to_char(ch, "Cannot read motd\r\n");
    if (file_to_string_alloc(IMOTD_FILE, &imotd) < 0)
      send_to_char(ch, "Cannot read imotd\r\n");
    if (file_to_string_alloc(HELP_PAGE_FILE, &help) < 0)
      send_to_char(ch, "Cannot read help front page\r\n");
    if (file_to_string_alloc(IHELP_PAGE_FILE, &ihelp) < 0)
      send_to_char(ch, "Cannot read help front page\r\n");
    if (file_to_string_alloc(INFO_FILE, &info) < 0)
      send_to_char(ch, "Cannot read info file\r\n");
    if (file_to_string_alloc(POLICIES_FILE, &policies) < 0)
      send_to_char(ch, "Cannot read policies\r\n");
    if (file_to_string_alloc(HANDBOOK_FILE, &handbook) < 0)
      send_to_char(ch, "Cannot read handbook\r\n");
    if (file_to_string_alloc(BACKGROUND_FILE, &background) < 0)
      send_to_char(ch, "Cannot read background\r\n");
    if (help_table)
      free_help_table();
    index_boot(DB_BOOT_HLP);
    clear_help_cache();
  }
  else if (!str_cmp(arg, "wizlist"))
  {
    if (file_to_string_alloc(WIZLIST_FILE, &wizlist) < 0)
      send_to_char(ch, "Cannot read wizlist\r\n");
  }
  else if (!str_cmp(arg, "immlist"))
  {
    if (file_to_string_alloc(IMMLIST_FILE, &immlist) < 0)
      send_to_char(ch, "Cannot read immlist\r\n");
  }
  else if (!str_cmp(arg, "news"))
  {
    if (file_to_string_alloc(NEWS_FILE, &news) < 0)
      send_to_char(ch, "Cannot read news\r\n");
  }
  else if (!str_cmp(arg, "credits"))
  {
    if (file_to_string_alloc(CREDITS_FILE, &credits) < 0)
      send_to_char(ch, "Cannot read credits\r\n");
  }
  else if (!str_cmp(arg, "motd"))
  {
    if (file_to_string_alloc(MOTD_FILE, &motd) < 0)
      send_to_char(ch, "Cannot read motd\r\n");
  }
  else if (!str_cmp(arg, "imotd"))
  {
    if (file_to_string_alloc(IMOTD_FILE, &imotd) < 0)
      send_to_char(ch, "Cannot read imotd\r\n");
  }
  else if (!str_cmp(arg, "help"))
  {
    if (file_to_string_alloc(HELP_PAGE_FILE, &help) < 0)
      send_to_char(ch, "Cannot read help front page\r\n");
  }
  else if (!str_cmp(arg, "ihelp"))
  {
    if (file_to_string_alloc(IHELP_PAGE_FILE, &ihelp) < 0)
      send_to_char(ch, "Cannot read help front page\r\n");
  }
  else if (!str_cmp(arg, "info"))
  {
    if (file_to_string_alloc(INFO_FILE, &info) < 0)
      send_to_char(ch, "Cannot read info\r\n");
  }
  else if (!str_cmp(arg, "policy"))
  {
    if (file_to_string_alloc(POLICIES_FILE, &policies) < 0)
      send_to_char(ch, "Cannot read policy\r\n");
  }
  else if (!str_cmp(arg, "handbook"))
  {
    if (file_to_string_alloc(HANDBOOK_FILE, &handbook) < 0)
      send_to_char(ch, "Cannot read handbook\r\n");
  }
  else if (!str_cmp(arg, "background"))
  {
    if (file_to_string_alloc(BACKGROUND_FILE, &background) < 0)
      send_to_char(ch, "Cannot read background\r\n");
  }
  else if (!str_cmp(arg, "greetings"))
  {
    if (file_to_string_alloc(GREETINGS_FILE, &GREETINGS) == 0)
      prune_crlf(GREETINGS);
    else
      send_to_char(ch, "Cannot read greetings.\r\n");
  }
  else if (!str_cmp(arg, "xhelp"))
  {
    if (help_table)
      free_help_table();
    index_boot(DB_BOOT_HLP);
    clear_help_cache();
  }
  else if (!str_cmp(arg, "regions"))
  {
    /* Reload wilderness regions */
    load_regions();
    vessel_piracy_reload_laws();
  }
  else if (!str_cmp(arg, "paths"))
  {
    /* Reload wilderness paths */
    load_paths();
  }
  else
  {
    if (*arg)
      send_to_char(ch, "Unknown reload option: %s\r\n", arg);

    send_to_char(ch, "Usage: reload <option>\r\n");
    send_to_char(ch, "\r\nAvailable options:\r\n");
    send_to_char(ch, "  all/*       - Reload all text files and help\r\n");
    send_to_char(ch, "  background  - Reload background story file\r\n");
    send_to_char(ch, "  credits     - Reload credits file\r\n");
    send_to_char(ch, "  greetings   - Reload login greetings screen\r\n");
    send_to_char(ch, "  handbook    - Reload player handbook\r\n");
    send_to_char(ch, "  help        - Reload help front page\r\n");
    send_to_char(ch, "  ihelp       - Reload immortal help front page\r\n");
    send_to_char(ch, "  immlist     - Reload immortal list\r\n");
    send_to_char(ch, "  imotd       - Reload immortal MOTD\r\n");
    send_to_char(ch, "  info        - Reload info file\r\n");
    send_to_char(ch, "  motd        - Reload message of the day\r\n");
    send_to_char(ch, "  news        - Reload news file\r\n");
    send_to_char(ch, "  paths       - Reload wilderness paths (MySQL)\r\n");
    send_to_char(ch, "  policy      - Reload policies file\r\n");
    send_to_char(ch, "  regions     - Reload wilderness regions (MySQL)\r\n");
    send_to_char(ch, "  wizlist     - Reload wizard list\r\n");
    send_to_char(ch, "  xhelp       - Reload help table index\r\n");
    return;
  }

  send_to_char(ch, "%s", CONFIG_OK);
}

/* loads up: zone table, triggers, wilderness, regions, region-paths, renum_world(), start rooms,
     mobs, objects, renumbers zone table, auto quests, hlquests, class list, assign/sort feats,
     extended races, armor/weapon lists, domains and deities */
void boot_world(void)
{
  log("Initializing MySQL database connection.");
  connect_to_mysql();

  log("Initializing database tables and procedures.");
  if (!startup_database_init())
  {
    log("SYSERR: Required database initialization failed; refusing to boot world");
    exit(1);
  }

  log("Loading zone table.");
  index_boot(DB_BOOT_ZON);

  log("Loading triggers and generating index.");
  index_boot(DB_BOOT_TRG);

  log("Loading rooms.");
  index_boot(DB_BOOT_WLD);

  log("Loading regions. (MySQL)");
  load_regions();

  log("Loading wilderness paths and roads (MySQL)");
  load_paths();

  log("Renumbering rooms.");
  renum_world();

  log("Checking start rooms.");
  check_start_rooms();

  log("Loading mobs and generating index.");
  index_boot(DB_BOOT_MOB);

  log("Loading objs and generating index.");
  index_boot(DB_BOOT_OBJ);

  log("Renumbering zone table.");
  renum_zone_table();

  if (converting)
  {
    log("Saving 128bit world files to disk.");
    save_all();
  }

  if (!no_specials)
  {
    log("Loading shops.");
    index_boot(DB_BOOT_SHP);

    int x = 0;
    log("Placing Harvesting Nodes");
    for (x = 0; x < NUM_HARVEST_NODE_RESETS; x++)
      reset_harvesting_rooms();
  }

  /* The materials-and-motes crafting system reads these static tables. */
  log("Populating crafting recipes.");
  populate_crafting_recipes();
  log("Sorting crafting materials.");
  sort_materials();


  log("Loading quests.");
  index_boot(DB_BOOT_QST);

  log("Loading Homeland quests.");
  index_boot(DB_BOOT_HLQST);

  log("Loading Deities.");
  assign_deities();

  log("Loading Domains.");
  assign_domains();

  log("Loading Weapons.");
  load_weapons();

  log("Loading Armor.");
  load_armor();

  log("Loading Extended Races.");
  assign_races();

  log("Loading feats.");
  assign_feats();
  log("Sorting feats.");
  sort_feats();

  log("Initializing crafting talents.");
  init_talents();

  log("Loading Class List (requires feats to be loaded first).");
  load_class_list();

  log("Loading evolutions.");
  assign_evolutions();

  log("Sorting races alphabetically.");
  sort_races();

  log("Loading character backgrounds.");
  assign_backgrounds();
  log("Sorting backgrounds.");
  sort_backgrounds();

  log("Calculating weighted object bonuses for treasure generation.");
  assign_weighted_bonuses();

  log("Initializing perlin noise generators (elevation, moisture, distance, weather, resources).");
  init_perlin(NOISE_MATERIAL_PLANE_ELEV, NOISE_MATERIAL_PLANE_ELEV_SEED);
  init_perlin(NOISE_MATERIAL_PLANE_MOISTURE, NOISE_MATERIAL_PLANE_MOISTURE_SEED);
  init_perlin(NOISE_MATERIAL_PLANE_ELEV_DIST, NOISE_MATERIAL_PLANE_ELEV_DIST_SEED);
  init_perlin(NOISE_WEATHER, NOISE_WEATHER_SEED);
  /* Initialize resource system noise layers */
  init_perlin(NOISE_VEGETATION, NOISE_VEGETATION_SEED);
  init_perlin(NOISE_MINERALS, NOISE_MINERALS_SEED);
  init_perlin(NOISE_WATER_RESOURCE, NOISE_WATER_RESOURCE_SEED);
  init_perlin(NOISE_HERBS, NOISE_HERBS_SEED);
  init_perlin(NOISE_GAME, NOISE_GAME_SEED);
  init_perlin(NOISE_WOOD, NOISE_WOOD_SEED);
  init_perlin(NOISE_STONE, NOISE_STONE_SEED);
  init_perlin(NOISE_CRYSTAL, NOISE_CRYSTAL_SEED);

  log("Indexing wilderness rooms.");
  initialize_wilderness_lists();

  log("Initializing resource depletion database (Phase 6).");
  init_resource_depletion_database();

  log("Initializing resource system.");
  init_resource_system();

  log("Writing wilderness map image.");
  // save_map_to_file("luminari_wilderness.png", WILD_X_SIZE, WILD_Y_SIZE);

  // save_noise_to_file(NOISE_MATERIAL_PLANE_ELEV, "luminari_wild_noise_elev_zoom.png", WILD_X_SIZE, WILD_Y_SIZE, 0);
  // save_noise_to_file(NOISE_MATERIAL_PLANE_ELEV, "luminari_wild_noise_elev_zoom.png", WILD_X_SIZE, WILD_Y_SIZE, 1);
}

static void free_extra_descriptions(struct extra_descr_data *edesc)
{
  struct extra_descr_data *enext;

  for (; edesc; edesc = enext)
  {
    enext = edesc->next;

    free(edesc->keyword);
    free(edesc->description);
    free(edesc);
  }
}

static spec_legacy_handler load_world_spec_binding(struct spec_binding **target,
                                                   struct spec_effective_binding **effective_target,
                                                   spec_owner_mask owner,
                                                   unsigned int prototype_vnum,
                                                   const char *requested_name,
                                                   const char *source_location)
{
  const struct spec_definition *definition;
  struct spec_effective_contribution_input contribution;
  spec_legacy_handler handler;
  char diagnostic[MAX_STRING_LENGTH];
  char error[256];

  if (!spec_binding_replace(target, owner, prototype_vnum, requested_name,
                            SPEC_BINDING_SOURCE_WORLD, source_location, error, sizeof(error)))
  {
    log("SYSERR: Unable to retain authored special-procedure binding: %s", error);
    exit(1);
  }

  if (spec_binding_format_diagnostic(*target, diagnostic, sizeof(diagnostic)))
    log("WARNING: Special-procedure %s.", diagnostic);

  handler = spec_binding_callback(*target);
  definition = handler != NULL ? (*target)->definition : NULL;
  contribution.source = SPEC_BINDING_SOURCE_WORLD;
  contribution.requested_name = requested_name;
  contribution.handler_name = definition != NULL ? definition->canonical_name : NULL;
  contribution.source_location = source_location;
  contribution.handler = handler;
  contribution.wrapper = false;
  contribution.secondary_handler = NULL;
  contribution.secondary_name = NULL;
  if (!spec_effective_binding_contribute(effective_target, owner, prototype_vnum, &contribution,
                                         error, sizeof(error)))
    log("SYSERR: Unable to record effective world special-procedure binding: %s", error);

  return handler;
}

static void report_effective_spec_bindings(void)
{
  size_t collisions;
  size_t contributions;
  size_t prototypes;
  mob_rnum mobile;
  obj_rnum object;
  room_rnum room;

  collisions = 0;
  contributions = 0;
  prototypes = 0;

  /* Keep boot logging concise; staff can inspect each recorded chain with specbind. */

  for (mobile = 0; mobile <= top_of_mobt; mobile++)
  {
    if (mob_index[mobile].effective_binding == NULL)
      continue;
    prototypes++;
    contributions += mob_index[mobile].effective_binding->contribution_count;
    collisions += mob_index[mobile].effective_binding->collision_count;
  }
  for (object = 0; object <= top_of_objt; object++)
  {
    if (obj_index[object].effective_binding == NULL)
      continue;
    prototypes++;
    contributions += obj_index[object].effective_binding->contribution_count;
    collisions += obj_index[object].effective_binding->collision_count;
  }
  for (room = 0; room <= top_of_world; room++)
  {
    if (world[room].effective_binding == NULL)
      continue;
    prototypes++;
    contributions += world[room].effective_binding->contribution_count;
    collisions += world[room].effective_binding->collision_count;
  }

  for (object = 0; object <= top_of_objt; object++)
  {
    if (OBJ_FLAGGED(&obj_proto[object], ITEM_AUTOPROC))
    {
      if (obj_index[object].func == NULL)
      {
        log("SYSERR: Object prototype #%" PRI_IDX
            " has ITEM_AUTOPROC flag but no special procedure "
            "assigned.",
            obj_index[object].vnum);
      }
      else
      {
        const struct spec_definition *def = spec_registry_find_by_handler(obj_index[object].func);
        if (def != NULL && def->typed_handler != NULL &&
            !spec_definition_supports_event(def, SPEC_OWNER_OBJECT, SPEC_EVENT_OBJECT_AUTOMATIC))
        {
          log("SYSERR: Object prototype #%" PRI_IDX
              " has ITEM_AUTOPROC flag but special procedure '%s' does "
              "not support automatic activity.",
              obj_index[object].vnum, def->canonical_name);
        }
      }
    }
  }

  log("SPEC_BIND_SUMMARY mode=%s status=complete prototypes=%zu contributions=%zu collisions=%zu",
      no_specials ? "no_specials" : "normal", prototypes, contributions, collisions);
}

/* Free the world, in a memory allocation sense. */
void destroy_db(void)
{
  ssize_t cnt = 0, itr = 0;
  struct char_data *chtmp = NULL;
  struct obj_data *objtmp = NULL;
  enum domain_event_status domain_status;

  /* Persist sub-threshold XP and other pending registry changes. */
  artifact_save_if_dirty();
  artifact_shutdown();
  vessel_piracy_clear_laws();

  /* Mud events detach themselves from character, object, room, and region
   * owner lists while being freed. Their owners must remain alive until the
   * global event queue has been drained. */
  runtime_services_shutdown();
  domain_status = domain_event_runtime_shutdown();
  if (domain_status != DOMAIN_EVENT_OK)
    log("SYSERR: Unable to shut down the typed domain-event runtime: %s.",
        domain_event_status_name(domain_status));
  event_free_all();

  /* Active Mobiles & Players */
  vessel_navigation_shutdown();

  /* First pass: Clear all follower relationships without messages */
  for (chtmp = character_list; chtmp; chtmp = chtmp->next)
  {
    struct follow_type *k, *k_next;

    /* Clear this character's master pointer */
    if (chtmp->master)
    {
      /* Don't use stop_follower() as it sends messages */
      chtmp->master = NULL;
      REMOVE_BIT_AR(AFF_FLAGS(chtmp), AFF_CHARM);
    }

    /* Clear all followers of this character */
    for (k = chtmp->followers; k; k = k_next)
    {
      k_next = k->next;
      if (k->follower)
      {
        k->follower->master = NULL;
        REMOVE_BIT_AR(AFF_FLAGS(k->follower), AFF_CHARM);
      }
      free(k);
    }
    chtmp->followers = NULL;
  }

  /* Second pass: Now free all characters */
  while (character_list)
  {
    chtmp = character_list;
    character_list = character_list->next;
    free_char(chtmp);
  }

  /* Active Objects */
  while (object_list)
  {
    objtmp = object_list;
    object_list = object_list->next;
    free_obj(objtmp);
  }

  /* The trail registry owns stable-location nodes independently of room storage. */
  movement_trail_registry_shutdown();

  /* Rooms */
  for (cnt = 0; cnt <= top_of_world; cnt++)
  {
    spec_binding_free(&world[cnt].spec_binding);
    spec_effective_binding_free(&world[cnt].effective_binding);

    /* Skip freeing names/descriptions for wilderness rooms as they use static strings
     * Wilderness rooms are identified by their vnum range */
    if (IS_WILDERNESS_VNUM(world[cnt].number))
    {
      free_wilderness_room_strings(&world[cnt]);
    }
    else
    {
      if (world[cnt].name)
        free(world[cnt].name);
      if (world[cnt].description)
        free(world[cnt].description);
    }
    free_extra_descriptions(world[cnt].ex_description);

    if (world[cnt].traps != NULL)
    {
      free_trap_list(world[cnt].traps);
      world[cnt].traps = NULL;
    }

    /* freeing room events */
    clear_room_event_list(&world[cnt]);

    /* free any assigned scripts */
    if (SCRIPT(&world[cnt]))
      extract_script(&world[cnt].script);
    /* free script proto list */
    free_proto_script(&world[cnt].proto_script);

    for (itr = 0; itr < NUM_OF_DIRS; itr++)
    { /* NUM_OF_DIRS here, not DIR_COUNT */
      if (!world[cnt].dir_option[itr])
        continue;

      if (world[cnt].dir_option[itr]->general_description)
        free(world[cnt].dir_option[itr]->general_description);
      if (world[cnt].dir_option[itr]->keyword)
        free(world[cnt].dir_option[itr]->keyword);
      free(world[cnt].dir_option[itr]);
    }
  }
  free(world);
  top_of_world = 0;

  /* Objects */
  for (cnt = 0; cnt <= top_of_objt; cnt++)
  {
    spec_binding_free(&obj_index[cnt].spec_binding);
    spec_effective_binding_free(&obj_index[cnt].effective_binding);

    if (obj_proto[cnt].name)
      free(obj_proto[cnt].name);
    if (obj_proto[cnt].description)
      free(obj_proto[cnt].description);
    if (obj_proto[cnt].short_description)
      free(obj_proto[cnt].short_description);
    if (obj_proto[cnt].action_description)
      free(obj_proto[cnt].action_description);
    free_extra_descriptions(obj_proto[cnt].ex_description);

    /* free special abilities list */
    if (obj_proto[cnt].special_abilities)
      free_obj_special_abilities(obj_proto[cnt].special_abilities);

    /* CRITICAL FIX: free spellbook info to prevent memory leak */
    if (obj_proto[cnt].sbinfo)
      free(obj_proto[cnt].sbinfo);

    /* free script proto list */
    free_proto_script(&obj_proto[cnt].proto_script);
  }
  free(obj_proto);
  free(obj_index);

  /* Mobiles */
  for (cnt = 0; cnt <= top_of_mobt; cnt++)
  {
    spec_binding_free(&mob_index[cnt].spec_binding);
    spec_effective_binding_free(&mob_index[cnt].effective_binding);

    if (mob_proto[cnt].player.name)
      free(mob_proto[cnt].player.name);
    if (mob_proto[cnt].player.title)
      free(mob_proto[cnt].player.title);
    if (mob_proto[cnt].player.short_descr)
      free(mob_proto[cnt].player.short_descr);
    if (mob_proto[cnt].player.long_descr)
      free(mob_proto[cnt].player.long_descr);
    if (mob_proto[cnt].player.description)
      free(mob_proto[cnt].player.description);
    if (mob_proto[cnt].player.walkin)
      free(mob_proto[cnt].player.walkin);
    if (mob_proto[cnt].player.walkout)
      free(mob_proto[cnt].player.walkout);

    /* free script proto list */
    free_proto_script(&mob_proto[cnt].proto_script);

    while (mob_proto[cnt].affected)
      affect_remove(&mob_proto[cnt], mob_proto[cnt].affected);

    /* free echo entries */
    if (ECHO_COUNT(&mob_proto[cnt]) > 0 && ECHO_ENTRIES(&mob_proto[cnt]))
    {
      int j;
      for (j = 0; j < ECHO_COUNT(&mob_proto[cnt]); j++)
        if (ECHO_ENTRIES(&mob_proto[cnt])[j])
          free(ECHO_ENTRIES(&mob_proto[cnt])[j]);
      free((void *)ECHO_ENTRIES(&mob_proto[cnt]));
    }

    /* free quest data */
    free_hlquest(&mob_proto[cnt]);
  }
  free(mob_proto);
  free(mob_index);

  /* Shops */
  destroy_shops();

  /* Quests */
  destroy_quests();

  /* Zones */
#define THIS_CMD zone_table[cnt].cmd[itr]

  for (cnt = 0; cnt <= top_of_zone_table; cnt++)
  {
    if (zone_table[cnt].name)
      free(zone_table[cnt].name);
    if (zone_table[cnt].builders)
      free(zone_table[cnt].builders);
    if (zone_table[cnt].cmd)
    {
      /* first see if any vars were defined in this zone */
      for (itr = 0; THIS_CMD.command != 'S'; itr++)
        if (THIS_CMD.command == 'V')
        {
          if (THIS_CMD.sarg1)
            free(THIS_CMD.sarg1);
          if (THIS_CMD.sarg2)
            free(THIS_CMD.sarg2);
        }
      /* then free the command list */
      free(zone_table[cnt].cmd);
    }
  }
  free(zone_table);

#undef THIS_CMD

  /* zone table reset queue */
  if (reset_q.head)
  {
    struct reset_q_element *ftemp = reset_q.head, *temp;
    while (ftemp)
    {
      temp = ftemp->next;
      free(ftemp);
      ftemp = temp;
    }
  }

  /* Triggers */
  for (cnt = 0; cnt < top_of_trigt; cnt++)
  {
    if (trig_index[cnt]->proto)
    {
      /* make sure to nuke the command list (memory leak) */
      /* free_trigger() doesn't free the command list */
      if (trig_index[cnt]->proto->cmdlist)
      {
        struct cmdlist_element *i, *j;
        i = trig_index[cnt]->proto->cmdlist;
        while (i)
        {
          j = i->next;
          if (i->cmd)
            free(i->cmd);
          free(i);
          i = j;
        }
      }
      free_trigger(trig_index[cnt]->proto);
    }
    free(trig_index[cnt]);
  }
  free((void *)trig_index);

  /* Craft Cleanup */
  /* Clear craft list - must be done safely without using simple_list during removal */
  if (global_craft_list != NULL && global_craft_list->iSize > 0)
  {
    struct craft_data *craft;
    struct iterator_data iter;

    /* Reset simple_list state before manual iteration */
    simple_list(NULL);

    /* Use iterator directly to avoid corruption */
    craft = (struct craft_data *)merge_iterator(&iter, global_craft_list);
    while (craft != NULL)
    {
      struct craft_data *next_craft = (struct craft_data *)next_in_list(&iter);
      remove_from_list(craft, global_craft_list);
      free_craft(craft);
      craft = next_craft;
    }
    remove_iterator(&iter);
  }
  if (global_craft_list != NULL)
  {
    free_list(global_craft_list);
    global_craft_list = NULL;
  }

  destroy_perks();
  cleanup_region_path_tables();

  /* Clan economy system */
  shutdown_clan_economy();
}

/* body of the booting system */
void boot_db(void)
{
  zone_rnum i = 0;
  char buf1[MAX_INPUT_LENGTH] = {'\0'}; /* strip color off zone names */

  log("Boot db -- Starting.");

  log("Resetting the game time:");
  reset_time();

  log("Initialize Global / Group Lists");
  global_lists = create_list();
  group_list = create_list();
  global_craft_list = create_list(); /* NewCraft */

  log("Initializing Events");
  init_events();

  log("Reading news, credits, help, ihelp, bground, info & motds.");
  file_to_string_alloc(NEWS_FILE, &news);
  file_to_string_alloc(CREDITS_FILE, &credits);
  file_to_string_alloc(MOTD_FILE, &motd);
  file_to_string_alloc(IMOTD_FILE, &imotd);
  file_to_string_alloc(HELP_PAGE_FILE, &help);
  file_to_string_alloc(IHELP_PAGE_FILE, &ihelp);
  file_to_string_alloc(INFO_FILE, &info);
  file_to_string_alloc(WIZLIST_FILE, &wizlist);
  file_to_string_alloc(IMMLIST_FILE, &immlist);
  file_to_string_alloc(POLICIES_FILE, &policies);
  file_to_string_alloc(HANDBOOK_FILE, &handbook);
  file_to_string_alloc(BACKGROUND_FILE, &background);
  if (file_to_string_alloc(GREETINGS_FILE, &GREETINGS) == 0)
    prune_crlf(GREETINGS);

  log("Loading spell definitions.");
  mag_assign_spells();

  log("Loading weapon and armor special ability definitions.");
  initialize_special_abilities();

  log("Initializing object rnum hash table.");
  init_obj_rnum_hash();

  log("Validating special-procedure definitions.");
  spec_registry_boot_validate();
  spec_assign_table_boot_validate();

  boot_world();

  log("Loading help entries.");
  index_boot(DB_BOOT_HLP);

  /* Initialize help handler chain for refactored help system */
  log("Initializing help handler chain.");
  init_help_handlers();

  log("Generating player index.");
  build_player_index();

  if (auto_pwipe)
  {
    log("Cleaning out inactive pfiles.");
    clean_pfiles();
  }

  log("Loading fight messages.");
  load_messages();

  log("Loading social messages.");
  boot_social_messages();

  log("Building command list.");
  create_command_list(); /* aedit patch -- M. Scott */

  log("Assigning function pointers:");

  if (!no_specials)
  {
    log("   Mobiles.");
    assign_mobiles();
    log("   Shopkeepers.");
    assign_the_shopkeepers();
    log("   Objects.");
    assign_objects();
    log("   Rooms.");
    assign_rooms();
    log("   Questmasters.");
    assign_the_quests();
  }

  report_effective_spec_bindings();

  /* this MUST come after boot_world because the class_list where we have
     all the data for assigning min. level for spells needs to be initialized
     first */
  log("Assigning spell and skill levels.");
  init_spell_levels();

  log("Initializing perks system.");
  init_perks();

  log("Sorting command list...");
  sort_commands();

  log("Sorting spells/skills...");
  sort_spells();

  log("Booting mail system.");
  if (!scan_file())
  {
    log("    Mail boot failed -- Mail system disabled");
    no_mail = 1;
  }

  log("Initializing MySQL board system.");
  if (mysql_board_init())
  {
    log("   MySQL board system initialized successfully.");
    log("   Board configurations synchronized with database.");
  }
  else
  {
    log("   MySQL board system initialization failed!");
  }

  log("Reading banned site and invalid-name list.");
  load_banned();
  read_invalid_list();

  log("Loading Ideas.");
  load_ibt_file(SCMD_IDEA);

  log("Loading Bugs.");
  load_ibt_file(SCMD_BUG);

  log("Loading Typos.");
  load_ibt_file(SCMD_TYPO);

  log("Loading random encounter tables.");
  populate_encounter_table();

  log("Loading hunts table.");
  load_hunts();
  log("Spawning hunts for the first time this boot.");
  create_hunts();

  log("Initializing Greyhawk ship systems...");
  greyhawk_initialize_ships();

  log("Loading ship room templates from database...");
  load_ship_room_templates_from_db();
  vessel_ownership_ensure_schema();
  vessel_prototype_ensure_schema();
  vessel_trade_ensure_schema();
  vessel_contracts_ensure_schema();
  vessel_piracy_ensure_schema();
  vessel_hazard_ensure_schema();
  vessel_hunter_ensure_schema();
  vessel_encounter_reload_config();
  vessel_merchant_ensure_schema();
  vessel_event_ensure_schema();

  log("Loading vessel waypoints and routes from database...");
  load_all_waypoints();
  load_all_routes();

  log("Loading ship interiors from database...");
  load_all_ship_interiors();
  vessel_hunter_boot();
  vessel_merchant_boot();
  vessel_event_boot();
  vessel_periodic_rebuild();

  log("Loading vehicles from database...");
  vehicle_load_all();

  if (!no_rent_check)
  {
    log("Deleting timed-out crash and rent files:");
    update_obj_file();
    log("   Done.");
  }

  /* Moved here so the object limit code works. -gg 6/24/98 */
  if (!mini_mud)
  {
    /* moved house code down below zreset because it would affect what items load at boot */

    /* NewCraft */
    log("Booting crafts.");
    load_crafts();

    log("Booting clans.");
    load_clans();

    log("Initializing clan economy system.");
    init_clan_economy();
    load_clan_investments();

    log("Loading clan zone claim info.");
    load_claims();
  }

  log("Initializing spatial system.");
  spatial_init_system();

  log("Initializing spatial visual system.");
  spatial_visual_init();

  log("Initializing spatial audio system.");
  spatial_audio_init();

#if 1
  {
    obj_rnum j;

    for (j = 0; j <= top_of_objt; j++)
    {
      if ((uintptr_t)obj_proto[j].script == (uintptr_t)&shop_keeper)
      {
        log("Item %" PRI_IDX " (%s) had shopkeeper trouble.", obj_index[j].vnum,
            obj_proto[j].short_description);
        obj_proto[j].script = NULL;
      }
    }
  }
#endif

  log("Initializing artifact system.");
  artifact_boot();

  for (i = 0; i <= top_of_zone_table; i++)
  {
    strncpy(buf1, zone_table[i].name, sizeof(buf1) - 1);
    buf1[sizeof(buf1) - 1] = '\0';
    strip_colors(buf1);
    log("Resetting #%" PRI_IDX ": %s (rooms %" PRI_IDX "-%" PRI_IDX ").", zone_table[i].number,
        buf1, zone_table[i].bot, zone_table[i].top);
    reset_zone(i);
  }

  reset_q.head = reset_q.tail = NULL;

  if (!boot_time)
    boot_time = time(0);

  /* moved house code below zreset (here) because it would affect what items load at boot */
  if (!mini_mud)
  {
    log("Booting houses.");
    House_boot();
  }

  /* A clean up on bootup was implemented due to the fact that the world was not being set up correctly.
     Current theory is race conditions AND it may be that this issue has been resolved over time and this is
        technically just an artifact... that being said it's here.
  */
  log("Cleaning up orphaned objects.");

  struct obj_data *j = NULL, *next_thing;
  for (j = object_list; j; j = next_thing)
  {
    next_thing = j->next; /* Next in object list */

    if (!j)
      continue;

    /* CRITICAL FIX: Only remove objects that are truly orphaned.
     * Objects with in_room == NOWHERE are NOT necessarily orphaned!
     * They could be:
     * - Carried by a character (shopkeeper inventory!)
     * - Inside a container
     * - Worn/equipped by a character
     * Only extract if the object is not attached to anything. */
    if (j->in_room == NOWHERE && j->carried_by == NULL && j->worn_by == NULL && j->in_obj == NULL)
    {
      log("SYSERR: Cleaning up orphaned object %u [%s] during boot", GET_OBJ_VNUM(j),
          j->short_description ? j->short_description : "UNKNOWN");
      extract_obj(j);
      continue;
    }
  }

  for (i = 0; i <= top_of_zone_table; i++)
  {
    reset_zone(i);
  }

  log("Relinking vessel hull objects after zone resets.");
  vessel_relink_world_objects();

  log("Cleaning up orphaned objects - DONE.");

  /* Initialize AI service for NPC dialogue */
  log("Initializing AI service...");
  init_ai_service();

  log("Boot db -- DONE.");
}

/* reset the time in the game from file */
static void reset_time(void)
{
  time_t beginning_of_time = 0;
  FILE *bgtime;

  if ((bgtime = fopen(TIME_FILE, "r")) == NULL)
    log("No time file '%s' starting from the beginning.", TIME_FILE);
  else
  {
    if (strict_fscanf(bgtime, "%ld\n", (long *)&beginning_of_time) != 1)
    {
      log("SYSERR: Failed to read time from time file");
      beginning_of_time = 0;
    }
    fclose(bgtime);
  }

  if (beginning_of_time == 0)
    beginning_of_time = 650336715;

  time_info = *mud_time_passed(time(0), beginning_of_time);

  if (time_info.hours <= 4)
    /* NOLINTNEXTLINE(bugprone-branch-clone) -- day order: dark before sunrise and after sunset */
    weather_info.sunlight = SUN_DARK;
  else if (time_info.hours == 5)
    weather_info.sunlight = SUN_RISE;
  else if (time_info.hours <= 20)
    weather_info.sunlight = SUN_LIGHT;
  else if (time_info.hours == 21)
    weather_info.sunlight = SUN_SET;
  else
    weather_info.sunlight = SUN_DARK;

  log("   Current Gametime: %dH %dD %dM %dY.", time_info.hours, time_info.day, time_info.month,
      time_info.year);

  weather_info.pressure = 960;
  if ((time_info.month >= 7) && (time_info.month <= 12))
    weather_info.pressure += dice(1, 50);
  else
    weather_info.pressure += dice(1, 80);

  weather_info.change = 0;

  if (weather_info.pressure <= 980)
    weather_info.sky = SKY_LIGHTNING;
  else if (weather_info.pressure <= 1000)
    weather_info.sky = SKY_RAINING;
  else if (weather_info.pressure <= 1020)
    weather_info.sky = SKY_CLOUDY;
  else
    weather_info.sky = SKY_CLOUDLESS;

  /* Reset Moon Phases */
  switch (rand_number(1, 8))
  {
  case 1:
    weather_info.moons.solinari_phase = 8;
    break;
  case 2:
    weather_info.moons.solinari_phase = 6;
    break;
  case 3:
    weather_info.moons.solinari_phase = 4;
    break;
  case 4:
    weather_info.moons.solinari_phase = 2;
    break;
  case 5:
    weather_info.moons.solinari_phase = 34;
    break;
  case 6:
    weather_info.moons.solinari_phase = 32;
    break;
  case 7:
    weather_info.moons.solinari_phase = 30;
    break;
  case 8:
    weather_info.moons.solinari_phase = 28;
    break;
  default:
    weather_info.moons.solinari_phase = 1;
    break;
  }
  switch (rand_number(1, 8))
  {
  case 1:
    weather_info.moons.lunitari_phase = 2;
    break;
  case 2:
    weather_info.moons.lunitari_phase = 1;
    break;
  case 3:
    weather_info.moons.lunitari_phase = 8;
    break;
  case 4:
    weather_info.moons.lunitari_phase = 7;
    break;
  case 5:
    weather_info.moons.lunitari_phase = 6;
    break;
  case 6:
    weather_info.moons.lunitari_phase = 5;
    break;
  case 7:
    weather_info.moons.lunitari_phase = 4;
    break;
  case 8:
    weather_info.moons.lunitari_phase = 3;
    break;
  default:
    weather_info.moons.lunitari_phase = 1;
    break;
  }
  switch (rand_number(1, 8))
  {
  case 1:
    weather_info.moons.nuitari_phase = 18;
    break;
  case 2:
    weather_info.moons.nuitari_phase = 15;
    break;
  case 3:
    weather_info.moons.nuitari_phase = 11;
    break;
  case 4:
    weather_info.moons.nuitari_phase = 8;
    break;
  case 5:
    weather_info.moons.nuitari_phase = 4;
    break;
  case 6:
    weather_info.moons.nuitari_phase = 1;
    break;
  case 7:
    weather_info.moons.nuitari_phase = 25;
    break;
  case 8:
    weather_info.moons.nuitari_phase = 22;
    break;
  default:
    weather_info.moons.nuitari_phase = 1;
    break;
  }
  calc_moon_bonus();
}

/* Write the time in 'when' to the MUD-time file. */
void save_mud_time(struct time_info_data *when)
{
  FILE *bgtime;

  if ((bgtime = fopen_restricted(TIME_FILE, "w")) == NULL)
    log("SYSERR: Can't write to '%s' time file.", TIME_FILE);
  else
  {
    fprintf(bgtime, "%ld\n", (long)mud_time_to_secs(when));
    fclose(bgtime);
  }
}

/* Thanks to Andrey (andrey@alex-ua.com) for this bit of code, although I did
 * add the 'goto' and changed some "while()" into "do { } while()". -gg */
static int count_alias_records(FILE *fl)
{
  char key[READ_SIZE], next_key[READ_SIZE];
  char line[READ_SIZE], *scan;
  int total_keywords = 0;

  /* get the first keyword line */
  get_one_line(fl, key);

  while (*key != '$')
  {
    /* skip the text */
    do
    {
      get_one_line(fl, line);
      if (feof(fl))
        goto ackeof;
    } while (*line != '#');

    /* now count keywords */
    scan = key;
    do
    {
      scan = one_word(scan, next_key);
      if (*next_key)
        ++total_keywords;
    } while (*next_key);

    /* get next keyword line (or $) */
    get_one_line(fl, key);

    if (feof(fl))
      goto ackeof;
  }

  return (total_keywords);

  /* No, they are not evil. -gg 6/24/98 */
ackeof:
  log("SYSERR: Unexpected end of help file.");
  exit(1); /* Some day we hope to handle these things better... */
}

/* function to count how many hash-mark delimited records exist in a file */
int count_hash_records(FILE *fl)
{
  char buf[128];
  int count = 0;

  while (fgets(buf, 128, fl))
    if (*buf == '#')
      count++;

  return (count);
}

void index_boot(int mode)
{
  const char *index_filename, *prefix = NULL; /* NULL or egcs 1.1 complains */
  FILE *db_index, *db_file;
  int rec_count = 0;
  size_t size[2] = {0, 0};
  bool optional_index;
  char buf2[MAX_FILEPATH] = {'\0'};
  char buf1[MAX_FILEPATH] = {'\0'};

  switch (mode)
  {
  case DB_BOOT_WLD:
    prefix = WLD_PREFIX;
    break;
  case DB_BOOT_MOB:
    prefix = MOB_PREFIX;
    break;
  case DB_BOOT_OBJ:
    prefix = OBJ_PREFIX;
    break;
  case DB_BOOT_ZON:
    prefix = ZON_PREFIX;
    break;
  case DB_BOOT_SHP:
    prefix = SHP_PREFIX;
    break;
  case DB_BOOT_HLP:
    prefix = HLP_PREFIX;
    break;
  case DB_BOOT_TRG:
    prefix = TRG_PREFIX;
    break;
  case DB_BOOT_QST:
    prefix = QST_PREFIX;
    break;
  case DB_BOOT_HLQST:
    prefix = HLQST_PREFIX;
    break;
  default:
    log("SYSERR: Unknown subcommand %d to index_boot!", mode);
    exit(1);
  }

  if (mini_mud)
    index_filename = MINDEX_FILE;
  else
    index_filename = INDEX_FILE;

  optional_index = mode == DB_BOOT_SHP || mode == DB_BOOT_QST || mode == DB_BOOT_HLQST ||
                   mode == DB_BOOT_TRG || mode == DB_BOOT_HLP;

  strlcpy(buf2, prefix, sizeof(buf2));
  if (strlcat(buf2, index_filename, sizeof(buf2)) >= sizeof(buf2))
  {
    log("SYSERR: Index path is too long: %s%s", prefix, index_filename);
    exit(1);
  }
  if (!(db_index = fopen(buf2, "r")))
  {
    if ((mini_mud && optional_index) || mode == DB_BOOT_HLP)
    {
      log("Info: Optional index file '%s' is unavailable; continuing without it.", buf2);
      return;
    }
    log("SYSERR: opening index file '%s': %s", buf2, strerror(errno));
    exit(1);
  }

  /* first, count the number of records in the file so we can malloc */
  if (fscanf(db_index, "%255s\n", buf1) != 1)
  {
    log("SYSERR: Failed to read from index file '%s'", buf2);
    fclose(db_index);
    exit(1);
  }
  while (*buf1 != '$')
  {
    if (!build_safe_path(buf2, sizeof(buf2), prefix, buf1, SAFE_PATH_FILENAME))
    {
      log("SYSERR: Unsafe or overlong data filename '%s' in index '%s%s'.", buf1, prefix,
          index_filename);
      exit(1);
    }
    if (!(db_file = fopen(buf2, "r")))
    {
      /* For help files, this is normal - we use database-only mode */
      if (mode == DB_BOOT_HLP)
      {
        log("Help file '%s' not found - using database-only help system", buf2);
      }
      else
      {
        log("SYSERR: File '%s' listed in '%s/%s': %s", buf2, prefix, index_filename,
            strerror(errno));
      }
      if (fscanf(db_index, "%255s\n", buf1) != 1)
        break;
      continue;
    }
    else
    {
      if (mode == DB_BOOT_ZON)
        rec_count++;
      else if (mode == DB_BOOT_HLP)
        rec_count += count_alias_records(db_file);
      else
        rec_count += count_hash_records(db_file);
    }

    fclose(db_file);
    if (fscanf(db_index, "%255s\n", buf1) != 1)
      break;
  }

  /* Exit if 0 records, unless this is shops, quests, triggers, or help */
  if (!rec_count)
  {
    if (optional_index)
    {
      if (mode == DB_BOOT_HLP)
      {
        log("No help.hlp file found - using database-only help system.");
      }
      fclose(db_index);
      return;
    }
    log("SYSERR: boot error - 0 records counted in %s/%s.", prefix, index_filename);
    exit(1);
  }

  /* "bytes" does _not_ include strings or other later malloc'd things. */
  switch (mode)
  {
  case DB_BOOT_TRG:
    CREATE(trig_index, struct index_data *, rec_count);
    break;
  case DB_BOOT_WLD:
    CREATE(world, struct room_data, rec_count);
    size[0] = sizeof(struct room_data) * rec_count;
    log("   %d rooms, %zu bytes.", rec_count, size[0]);
    break;
  case DB_BOOT_MOB:
    CREATE(mob_proto, struct char_data, rec_count);
    CREATE(mob_index, struct index_data, rec_count);
    size[0] = sizeof(struct index_data) * rec_count;
    size[1] = sizeof(struct char_data) * rec_count;
    log("   %d mobs, %zu bytes in index, %zu bytes in prototypes.", rec_count, size[0], size[1]);
    break;
  case DB_BOOT_OBJ:
    CREATE(obj_proto, struct obj_data, rec_count);
    CREATE(obj_index, struct index_data, rec_count);
    size[0] = sizeof(struct index_data) * rec_count;
    size[1] = sizeof(struct obj_data) * rec_count;
    log("   %d objs, %zu bytes in index, %zu bytes in prototypes.", rec_count, size[0], size[1]);
    break;
  case DB_BOOT_ZON:
    CREATE(zone_table, struct zone_data, rec_count);
    size[0] = sizeof(struct zone_data) * rec_count;
    log("   %d zones, %zu bytes.", rec_count, size[0]);
    break;
  case DB_BOOT_HLP:
    /* Allocate help table for file-based help entries
     * System operates in dual mode: file + database */
    CREATE(help_table, struct help_index_element, rec_count);
    size[0] = sizeof(struct help_index_element) * rec_count;
    log("   %d help entries, %zu bytes (dual mode: file + database).", rec_count, size[0]);
    break;
  case DB_BOOT_QST:
    CREATE(aquest_table, struct aq_data, rec_count);
    size[0] = sizeof(struct aq_data) * rec_count;
    log("   %d entries, %zu bytes.", rec_count, size[0]);
    break;
  default:
    break;
  }

  if (!rewind_stream(db_index) || fscanf(db_index, "%255s\n", buf1) != 1)
  {
    log("SYSERR: Failed to reread from index file");
    fclose(db_index);
    return;
  }
  while (*buf1 != '$')
  {
    if (!build_safe_path(buf2, sizeof(buf2), prefix, buf1, SAFE_PATH_FILENAME))
    {
      log("SYSERR: Unsafe or overlong data filename '%s' in index '%s%s'.", buf1, prefix,
          index_filename);
      exit(1);
    }
    if (!(db_file = fopen(buf2, "r")))
    {
      log("SYSERR: %s: %s", buf2, strerror(errno));
      exit(1);
    }
    switch (mode)
    {
    case DB_BOOT_WLD:
    case DB_BOOT_OBJ:
    case DB_BOOT_MOB:
    case DB_BOOT_TRG:
    case DB_BOOT_QST:
      discrete_load(db_file, mode, buf2);
      break;
    case DB_BOOT_ZON:
      load_zones(db_file, buf2);
      break;
    case DB_BOOT_HLP:
      load_help(db_file, buf2);
      break;
    case DB_BOOT_SHP:
      boot_the_shops(db_file, buf2, rec_count);
      break;
    case DB_BOOT_HLQST:
      boot_the_quests(db_file, buf2, rec_count);
      break;
    default:
      break;
    }

    fclose(db_file);
    if (fscanf(db_index, "%255s\n", buf1) != 1)
      break;
  }
  fclose(db_index);

  /* Sort the help index for file-based help entries */
  if (mode == DB_BOOT_HLP && help_table && top_of_helpt > 0)
  {
    qsort(help_table, top_of_helpt, sizeof(struct help_index_element), help_sort);
    log("   Sorted %d help entries from file.", top_of_helpt);
  }
}

#ifdef LUMINARI_CUTEST
/* The record parsers keep their next slot in function-local statics because a
 * boot loads every file once. A harness that feeds one file per call must
 * restart those slots without re-running the whole boot, so each parser
 * compares its own generation with this one on entry. */
static unsigned int world_loader_generation = 0;

void world_loader_reset_for_test(void)
{
  world_loader_generation++;
  top_of_world = 0;
  top_of_mobt = 0;
  top_of_objt = 0;
  top_of_zone_table = 0;
  top_of_trigt = 0;
}

#define WORLD_LOADER_RESTART(statement)                                                            \
  do                                                                                               \
  {                                                                                                \
    static unsigned int seen_generation = 0;                                                       \
    if (seen_generation != world_loader_generation)                                                \
    {                                                                                              \
      seen_generation = world_loader_generation;                                                   \
      statement;                                                                                   \
    }                                                                                              \
  } while (0)
#else
#define WORLD_LOADER_RESTART(statement)                                                            \
  do                                                                                               \
  {                                                                                                \
  } while (0)
#endif

void discrete_load(FILE *fl, int mode, char *filename)
{
  int nr = -1, last = 0;
  IDXTYPE vnum = 0;
  char line[READ_SIZE] = {'\0'};

  const char *modes[] = {"world", "mob", "obj", "ZON", "SHP", "HLP", "trg", "qst", "hlq"};
  /* modes positions correspond to DB_BOOT_xxx in db.h */

  for (;;)
  {
    /* We have to do special processing with the obj files because they have no
     * end-of-record marker. */
    if (mode != DB_BOOT_OBJ || nr < 0)
      if (!get_line(fl, line))
      {
        if (nr == -1)
        {
          log("SYSERR: %s file %s is empty!", modes[mode], filename);
        }
        else
        {
          log("SYSERR: Format error in %s after %s #%d\n"
              "...expecting a new %s, but file ended!\n"
              "(maybe the file is not terminated with '$'?)",
              filename, modes[mode], nr, modes[mode]);
        }
        exit(1);
      }
    if (*line == '$')
      return;

    if (*line == '#')
    {
      last = nr;
      /* The writers print vnums with PRI_IDX; the parsers take them as an int. */
      if (strict_sscanf(line, "#%" SCN_IDX, &vnum) != 1)
      {
        log("SYSERR: Format error after %s #%d", modes[mode], last);
        exit(1);
      }
      nr = (int)vnum;
      switch (mode)
      {
      case DB_BOOT_WLD:
        parse_room(fl, nr, filename);
        break;
      case DB_BOOT_MOB:
        parse_mobile(fl, nr);
        break;
      case DB_BOOT_TRG:
        parse_trigger(fl, nr);
        break;
      case DB_BOOT_OBJ:
        strlcpy(line, parse_object(fl, nr), sizeof(line));
        break;
      case DB_BOOT_QST:
        parse_quest(fl, nr);
        break;
      case DB_BOOT_HLQST:
        /* nothing is done here right now */
      default:
        break;
      }
    }
    else
    {
      log("SYSERR: Format error in %s file %s near %s #%d", modes[mode], filename, modes[mode], nr);
      log("SYSERR: ... offending line: '%s'", line);
      exit(1);
    }
  }
}

static char fread_letter(FILE *fp)
{
  char c;
  do
  {
    c = (char)getc(fp);
  } while (isspace(c));
  return c;
}

bitvector_t asciiflag_conv(const char *flag)
{
  bitvector_t flags = 0;
  int is_num = TRUE;
  const char *p;

  for (p = flag; *p; p++)
  {
    if (islower(*p))
      flags |= (bitvector_t)1 << (*p - 'a');
    else if (isupper(*p))
      flags |= (bitvector_t)1 << (26 + (*p - 'A'));

    /* Allow the first character to be a minus sign */
    if (!isdigit(*p) && (*p != '-' || p != flag))
      is_num = FALSE;
  }

  if (is_num)
    flags = parse_long(flag);

  return (flags);
}

static bitvector_t asciiflag_conv_aff(char *flag)
{
  bitvector_t flags = 0;
  int is_num = TRUE;
  char *p;

  for (p = flag; *p; p++)
  {
    if (islower(*p))
      flags |= (bitvector_t)1 << (*p - 'a' + 1);
    else if (isupper(*p))
      flags |= (bitvector_t)1 << (26 + (*p - 'A' + 1));

    /* Allow the first character to be a minus sign */
    if (!isdigit(*p) && (*p != '-' || p != flag))
      is_num = FALSE;
  }

  if (is_num)
    flags = parse_long(flag);

  return (flags);
}

/* Extra descriptions are formatted by editors that expect a trailing line
 * ending.  Empty descriptions are valid and need no adjustment. */
static void ensure_newline_terminated(struct extra_descr_data *new_descr)
{
  char *with_terminator;
  size_t length;

  if (!new_descr || !new_descr->description)
    return;

  length = strlen(new_descr->description);
  if (length > 0 && new_descr->description[length - 1] != '\n')
  {
    CREATE(with_terminator, char, length + 3);
    snprintf(with_terminator, length + 3, "%s\r\n", new_descr->description);
    free(new_descr->description);
    new_descr->description = with_terminator;
  }
}

/* load the rooms */
void parse_room(FILE *fl, int virtual_nr, const char *filename)
{
  static room_rnum room_nr = 0;
  static zone_rnum zone = 0;
  int t[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  int i = 0, retval = 0;
  char line[READ_SIZE] = {'\0'};
  char flags[128] = {'\0'};
  char flags2[128] = {'\0'};
  char flags3[128] = {'\0'};
  char flags4[128] = {'\0'};
  char buf[128] = {'\0'};
  char buf2[MAX_STRING_LENGTH] = {'\0'};
  struct extra_descr_data *new_descr = NULL;
  struct trap_data *trap = NULL;
  char letter = '\0';
  bool level_range_seen = false;

  WORLD_LOADER_RESTART((room_nr = 0, zone = 0));

  /* This really had better fit or there are other problems. */
  snprintf(buf2, sizeof(buf2), "room #%d", virtual_nr);

  if (virtual_nr < 0 || (room_vnum)virtual_nr < zone_table[zone].bot)
  {
    log("SYSERR: (parse_room) Room #%d in file '%s' is below zone %" PRI_IDX
        "'s range (expected: %" PRI_IDX "-%" PRI_IDX ", "
        "got: %d).\n"
        "       This room number must be between %" PRI_IDX " and %" PRI_IDX
        " to belong to zone %" PRI_IDX ".\n"
        "       Please renumber the room or move it to the correct zone file.",
        virtual_nr, filename ? filename : "unknown", zone_table[zone].number, zone_table[zone].bot,
        zone_table[zone].top, virtual_nr, zone_table[zone].bot, zone_table[zone].top,
        zone_table[zone].number);
    exit(1);
  }
  while ((room_vnum)virtual_nr > zone_table[zone].top)
    if (++zone > top_of_zone_table)
    {
      log("SYSERR: Room #%d in file '%s' is outside of any zone's range.\n"
          "       The highest zone (%" PRI_IDX ") has range %" PRI_IDX "-%" PRI_IDX ".\n"
          "       Either create a new zone for this room or renumber it to fit an existing zone.",
          virtual_nr, filename ? filename : "unknown", zone_table[top_of_zone_table].number,
          zone_table[top_of_zone_table].bot, zone_table[top_of_zone_table].top);
      exit(1);
    }
  world[room_nr].zone = zone;
  world[room_nr].number = (room_vnum)virtual_nr;
  world[room_nr].name = fread_string(fl, buf2);
  world[room_nr].description = fread_string(fl, buf2);

  if (!get_line(fl, line))
  {
    log("SYSERR: Expecting roomflags/sector type of room #%d but file ended!", virtual_nr);
    /* CRITICAL FIX: Free allocated memory before exit to prevent memory leak */
    if (world[room_nr].name)
      free(world[room_nr].name);
    if (world[room_nr].description)
      free(world[room_nr].description);
    exit(1);
  }

  if (((retval = strict_sscanf(line, " %d %127s %127s %127s %127s %d ", t, flags, flags2, flags3,
                               flags4, t + 2)) == 3) &&
      (bitwarning == TRUE))
  {
    log("WARNING: Conventional world files detected. See config.c.");
    /* CRITICAL FIX: Free allocated memory before exit to prevent memory leak */
    if (world[room_nr].name)
      free(world[room_nr].name);
    if (world[room_nr].description)
      free(world[room_nr].description);
    exit(1);
  }
  else if ((retval == 3) && (bitwarning == FALSE))
  {
    /* Looks like the implementor is ready, so let's load the world files. We
     * load the extra three flags as 0, since they won't be anything anyway. We
     * will save the entire world later on, when every room, mobile, and object
     * is converted. */
    log("Converting room #%d to 128bits..", virtual_nr);
    world[room_nr].room_flags[0] = (int)asciiflag_conv(flags);
    world[room_nr].room_flags[1] = 0;
    world[room_nr].room_flags[2] = 0;
    world[room_nr].room_flags[3] = 0;

    /* In the old-style files, the 3rd item was the sector-type */
    world[room_nr].sector_type = parse_int(flags2);

    snprintf(flags, sizeof(flags), "room #%d",
             virtual_nr); /* sprintf: OK (until 399-bit integers) */

    /* No need to scan the other three sections; they're 0 anyway. */
    check_bitvector_names(world[room_nr].room_flags[0], room_bits_count, flags, "room");

    if (bitsavetodisk)
    { /* Maybe the implementor just wants to look at the 128bit files */
      zone_rnum save_zone = real_zone_by_thing(virtual_nr);

      if (save_zone != NOWHERE)
        add_to_save_list(zone_table[save_zone].number, 3);
      converting = TRUE;
    }

    log("   done.");
  }
  else if (retval == 6)
  {
    int taeller;

    world[room_nr].room_flags[0] = (int)asciiflag_conv(flags);
    world[room_nr].room_flags[1] = (int)asciiflag_conv(flags2);
    world[room_nr].room_flags[2] = (int)asciiflag_conv(flags3);
    world[room_nr].room_flags[3] = (int)asciiflag_conv(flags4);

    snprintf(flags, sizeof(flags), "room #%d",
             virtual_nr); /* sprintf: OK (until 399-bit integers) */
    for (taeller = 0; taeller < AF_ARRAY_MAX; taeller++)
      check_bitvector_names(world[room_nr].room_flags[taeller], room_bits_count, flags, "room");

    /* Added Sanity check */
    if (t[2] > NUM_ROOM_SECTORS)
      t[2] = SECT_INSIDE;

    world[room_nr].sector_type = t[2];
  }
  else
  {
    log("SYSERR: Format error in roomflags/sector type of room #%d", virtual_nr);
    /* CRITICAL FIX: Free allocated memory before exit to prevent memory leak */
    if (world[room_nr].name)
      free(world[room_nr].name);
    if (world[room_nr].description)
      free(world[room_nr].description);
    exit(1);
  }

  // REMOVE_BIT_AR(world[room_nr].room_flags, ROOM_MAGICDARK);

  world[room_nr].func = NULL;
  world[room_nr].spec_binding = NULL;
  world[room_nr].effective_binding = NULL;
  world[room_nr].contents = NULL;
  world[room_nr].people = NULL;
  world[room_nr].traps = NULL;
  world[room_nr].light = 0; /* Zero light sources */
  world[room_nr].globe = 0; /* Zero darkness sources */
  world[room_nr].minimum_level = -1;
  world[room_nr].maximum_level = -1;

  for (i = 0; i < NUM_OF_DIRS; i++) /* NUM_OF_DIRS here, not DIR_COUNT */
    world[room_nr].dir_option[i] = NULL;

  world[room_nr].ex_description = NULL;

  snprintf(buf, sizeof(buf), "SYSERR: Format error in room #%d (expecting D/E/S)", virtual_nr);

  for (;;)
  {
    if (!get_line(fl, line))
    {
      log("%s", buf);
      /* CRITICAL FIX: Free allocated memory before exit to prevent memory leak */
      if (world[room_nr].name)
        free(world[room_nr].name);
      if (world[room_nr].description)
        free(world[room_nr].description);
      /* Also free any extra descriptions allocated in this loop */
      free_extra_descriptions(world[room_nr].ex_description);
      exit(1);
    }
    switch (*line)
    {
    case 'C': /* Coordinates. */
      get_line(fl, line);
      if (strict_sscanf(line, "%d %d", world[room_nr].coords, world[room_nr].coords + 1) == 2)
        world[room_nr].wilderness_coordinates_set = true;
      else
        log("SYSERR: Invalid coordinates in room #%d: '%s'", virtual_nr, line);
      break;
    case 'D':
      setup_dir(fl, room_nr, parse_int(line + 1));
      break;
    case 'M':
      if (world[room_nr].spec_binding != NULL)
      {
        log("SYSERR: Room #%d cannot load moving-room M data after named Z binding '%s'.",
            virtual_nr, world[room_nr].spec_binding->requested_name);
        exit(1);
      }
      setup_moving_room(fl, room_nr, virtual_nr, (line + 1));
      world[room_nr].func = &moving_rooms;
      {
        struct spec_effective_contribution_input contribution;
        char effective_error[256];
        char source_location[READ_SIZE];

        snprintf(source_location, sizeof(source_location), "%s room M field",
                 filename ? filename : "unknown world file");
        contribution.source = SPEC_BINDING_SOURCE_PARSER_HOOK;
        contribution.requested_name = "moving_rooms";
        contribution.handler_name = "moving_rooms";
        contribution.source_location = source_location;
        contribution.handler = &moving_rooms;
        contribution.wrapper = false;
        contribution.secondary_handler = NULL;
        contribution.secondary_name = NULL;
        if (!spec_effective_binding_contribute(&world[room_nr].effective_binding, SPEC_OWNER_ROOM,
                                               (unsigned int)virtual_nr, &contribution,
                                               effective_error, sizeof(effective_error)))
          log("SYSERR: Unable to record moving-room parser-hook binding: %s", effective_error);
      }
      break;
    case 'R': /* Optional room entry level range. */
    {
      int minimum_level;
      int maximum_level;
      char trailing;

      if (level_range_seen)
      {
        log("SYSERR: Room #%d has more than one level-range R record.", virtual_nr);
        exit(1);
      }
      if (strict_sscanf(line + 1, " %d %d %c", &minimum_level, &maximum_level, &trailing) != 2)
      {
        log("SYSERR: Room #%d level-range R record requires exactly two integers.", virtual_nr);
        exit(1);
      }
      if ((minimum_level != -1 && (minimum_level < 1 || minimum_level > LVL_IMPL)) ||
          (maximum_level != -1 && (maximum_level < 1 || maximum_level > LVL_IMPL)) ||
          (minimum_level > 0 && maximum_level > 0 && minimum_level > maximum_level))
      {
        log("SYSERR: Room #%d has invalid level range %d..%d (valid bound: -1 or 1..%d).",
            virtual_nr, minimum_level, maximum_level, LVL_IMPL);
        exit(1);
      }
      world[room_nr].minimum_level = minimum_level;
      world[room_nr].maximum_level = maximum_level;
      level_range_seen = true;
      break;
    }
    case 'Y': /* Persisted converted Realms of Luminari exit trap. */
    {
      int direction, state, trap_type_value, minimum_damage, maximum_damage;
      int area_effect, hardness, load_percent;
      char trailing;

      if (strict_sscanf(line + 1, " %d %d %d %d %d %d %d %d %c", &direction, &state,
                        &trap_type_value, &minimum_damage, &maximum_damage, &area_effect, &hardness,
                        &load_percent, &trailing) != 8 ||
          !rol_exit_trap_values_are_valid(direction, state, trap_type_value, minimum_damage,
                                          maximum_damage, area_effect, hardness, load_percent))
      {
        log("SYSERR: Room #%d has invalid RoL exit-trap Y record: %s", virtual_nr, line);
        exit(1);
      }
      for (trap = world[room_nr].traps; trap; trap = trap->next)
      {
        if (IS_SET(trap->flags, TRAP_FLAG_ROL_EXIT) && trap->trigger_direction == direction)
        {
          log("SYSERR: Room #%d has duplicate RoL exit trap for direction %d.", virtual_nr,
              direction);
          exit(1);
        }
      }
      trap = create_rol_exit_trap(direction, state, trap_type_value, minimum_damage, maximum_damage,
                                  area_effect, hardness, load_percent);
      if (!trap)
      {
        log("SYSERR: Unable to create RoL exit trap in room #%d.", virtual_nr);
        exit(1);
      }
      trap->next = world[room_nr].traps;
      world[room_nr].traps = trap;
      SET_BIT_AR(ROOM_FLAGS(room_nr), ROOM_HASTRAP);
      break;
    }
    case 'Z': /* SpecProc name for room */
    {
      char source_location[READ_SIZE];

      if (!get_line(fl, line))
      {
        log("SYSERR: Format error in 'Z' field for room #%d: missing spec name", virtual_nr);
        exit(1);
      }
      if (world[room_nr].mover != NULL)
      {
        log("SYSERR: Room #%d cannot load named Z binding '%s' after moving-room M data.",
            virtual_nr, line);
        exit(1);
      }
      snprintf(source_location, sizeof(source_location), "%s room Z field",
               filename ? filename : "unknown world file");
      world[room_nr].func =
          load_world_spec_binding(&world[room_nr].spec_binding, &world[room_nr].effective_binding,
                                  SPEC_OWNER_ROOM, (unsigned int)virtual_nr, line, source_location);
      break;
    }
    case 'E':
      CREATE(new_descr, struct extra_descr_data, 1);
      new_descr->keyword = fread_string(fl, buf2);
      new_descr->description = fread_string(fl, buf2);
      ensure_newline_terminated(new_descr);
      new_descr->next = world[room_nr].ex_description;
      world[room_nr].ex_description = new_descr;
      break;
    case 'S': /* end of room */
      /* DG triggers -- script is defined after the end of the room */
      letter = fread_letter(fl);
      ungetc(letter, fl);
      while (letter == 'T')
      {
        dg_read_trigger(fl, &world[room_nr], WLD_TRIGGER, virtual_nr);
        letter = fread_letter(fl);
        ungetc(letter, fl);
      }
      top_of_world = room_nr++;
      return;
    default:
      log("%s", buf);
      /* CRITICAL FIX: Free allocated memory before exit to prevent memory leak */
      if (world[room_nr].name)
        free(world[room_nr].name);
      if (world[room_nr].description)
        free(world[room_nr].description);
      /* Also free any extra descriptions allocated in this loop */
      free_extra_descriptions(world[room_nr].ex_description);
      exit(1);
    }
  }
}

/* read direction data */
void setup_dir(FILE *fl, room_rnum room, int dir)
{
  int t[5], serialized_flag;
  char line[READ_SIZE], buf2[128];

  snprintf(buf2, sizeof(buf2), "room #%" PRI_IDX ", direction D%d", world[room].number, dir);

  /* The direction indexes dir_option[]; a file may name one the array lacks. */
  if (dir < 0 || dir >= NUM_OF_DIRS)
  {
    log("SYSERR: Format error, %s: direction must be between 0 and %d", buf2, NUM_OF_DIRS - 1);
    exit(1);
  }

  if (!CONFIG_DIAGONAL_DIRS && IS_DIAGONAL(dir))
  {
    log("Warning: Diagonal direction disabled: %s", buf2);
    return;
  }

  CREATE(world[room].dir_option[dir], struct room_direction_data, 1);
  world[room].dir_option[dir]->general_description = fread_string(fl, buf2);
  world[room].dir_option[dir]->keyword = fread_string(fl, buf2);

  if (!get_line(fl, line))
  {
    log("SYSERR: Format error, %s", buf2);
    exit(1);
  }
  if (strict_sscanf(line, " %d %d %d ", t, t + 1, t + 2) != 3)
  {
    log("SYSERR: Format error, %s", buf2);
    exit(1);
  }
  serialized_flag = t[0];
  if (serialized_flag >= 5 && serialized_flag <= 8)
    t[0] -= 4;
  if (t[0] == 1)
    world[room].dir_option[dir]->exit_info = EX_ISDOOR;
  else if (t[0] == 2)
    world[room].dir_option[dir]->exit_info = EX_ISDOOR | EX_PICKPROOF;
  else if (t[0] == 3)
    world[room].dir_option[dir]->exit_info = EX_ISDOOR | EX_HIDDEN;
  else if (t[0] == 4)
    world[room].dir_option[dir]->exit_info = EX_ISDOOR | EX_PICKPROOF | EX_HIDDEN;
  else
    world[room].dir_option[dir]->exit_info = 0;

  if (serialized_flag >= 5 && serialized_flag <= 8)
    SET_BIT(world[room].dir_option[dir]->exit_info, EX_BLOCKED);

  world[room].dir_option[dir]->key = ((t[1] == -1 || t[1] == 65535) ? NOTHING : (obj_vnum)t[1]);
  world[room].dir_option[dir]->to_room =
      ((t[2] == -1 || t[2] == 0 || t[2] == 65535) ? NOWHERE : (room_rnum)t[2]);
}

/* make sure the start rooms exist & resolve their vnums to rnums */
static void check_start_rooms(void)
{
  if ((r_mortal_start_room = real_room(CONFIG_MORTAL_START)) == NOWHERE)
  {
    if (mini_mud)
    {
      room_rnum room;

      r_mortal_start_room = real_room(mortal_start_room);
      if (r_mortal_start_room == NOWHERE)
      {
        for (room = 0; room <= top_of_world; room++)
        {
          if (world[room].number > 1 && !ROOM_FLAGGED(room, ROOM_DEATH))
          {
            r_mortal_start_room = room;
            break;
          }
        }
      }
      if (r_mortal_start_room == NOWHERE && world != NULL)
        r_mortal_start_room = 0;
      if (r_mortal_start_room != NOWHERE)
      {
        log("Info: Mini-mud start room %" PRI_IDX " is unavailable; using room %u.",
            CONFIG_MORTAL_START, GET_ROOM_VNUM(r_mortal_start_room));
      }
      else
      {
        log("SYSERR: Mini-mud contains no usable mortal start room.");
        exit(1);
      }
    }
    else
    {
      log("SYSERR:  Mortal start room does not exist.  Change in config.c.");
      exit(1);
    }
  }
  if ((r_immort_start_room = real_room(CONFIG_IMMORTAL_START)) == NOWHERE)
  {
    if (!mini_mud)
      log("SYSERR:  Warning: Immort start room does not exist.  Change in config.c.");
    r_immort_start_room = r_mortal_start_room;
  }
  if ((r_frozen_start_room = real_room(CONFIG_FROZEN_START)) == NOWHERE)
  {
    if (!mini_mud)
      log("SYSERR:  Warning: Frozen start room does not exist.  Change in config.c.");
    r_frozen_start_room = r_mortal_start_room;
  }
}

/** Resolve exit vnums once at boot and report destinations replaced with NOWHERE. */
void renum_world(void)
{
  room_rnum room;
  room_vnum destination;
  int door;

  for (room = 0; room <= top_of_world; room++)
    for (door = 0; door < NUM_OF_DIRS; door++)
      if (world[room].dir_option[door])
        if (world[room].dir_option[door]->to_room != NOWHERE)
        {
          destination = world[room].dir_option[door]->to_room;
          world[room].dir_option[door]->to_room = real_room(destination);
          if (world[room].dir_option[door]->to_room == NOWHERE)
            log("SYSERR: Room #%" PRI_IDX ", exit %s (%d): destination #%" PRI_IDX
                " does not exist; exit set to NOWHERE.",
                world[room].number, dirs[door], door, destination);
        }
}

/** This is not the same ZCMD as used elsewhere. GRUMBLE... namespace conflict
 * @todo refactor this particular ZCMD and remove this redefine. */
#ifdef ZCMD
#undef ZCMD
#endif
#define ZCMD zone_table[zone].cmd[cmd_no]

/** Resolve vnums into rnums in the zone reset tables. In English: Once all of
 * the zone reset tables have been loaded, we resolve the virtual numbers into
 * real numbers all at once so we don't have to do it repeatedly while the game
 * is running.  This does make adding any room, mobile, or object a little more
 * difficult while the game is running. Assumes NOWHERE == NOBODY == NOTHING.
 * Assumes sizeof(room_rnum) >= (sizeof(mob_rnum) and sizeof(obj_rnum)) */
static void renum_zone_table(void)
{
  int cmd_no, prior_cmd;
  room_rnum a, b, c, olda, oldb, oldc;
  zone_rnum zone;
  char buf[128];

  for (zone = 0; zone <= top_of_zone_table; zone++)
    for (cmd_no = 0; ZCMD.command != 'S'; cmd_no++)
    {
      a = b = c = 0;
      olda = ZCMD.arg1;
      oldb = ZCMD.arg2;
      oldc = ZCMD.arg3;
      switch (ZCMD.command)
      {
      case 'M':
        a = ZCMD.arg1 = real_mobile(ZCMD.arg1);
        c = ZCMD.arg3 = real_room(ZCMD.arg3);
        break;
      case 'O':
        a = real_object(ZCMD.arg1);
        /* CRITICAL: Validate object vnum at parse time */
        if (a == NOTHING)
        {
          log("ZONE ERROR: Zone #%" PRI_IDX ", Line %d: Object vnum #%" PRI_IDX " does not exist",
              zone_table[zone].number, ZCMD.line, olda);
          log("ZONE FIX: Create object #%" PRI_IDX " with 'oedit %" PRI_IDX
              "' OR remove this O command from 'zedit "
              "%" PRI_IDX "'",
              olda, olda, zone_table[zone].number);
          /* Keep the original vnum for error tracking but mark as invalid */
          ZCMD.arg1 = NOTHING;
        }
        else
        {
          ZCMD.arg1 = a;
        }
        if (ZCMD.arg3 != (int)NOWHERE)
          c = ZCMD.arg3 = real_room(ZCMD.arg3);
        break;
      case 'G':
        a = real_object(ZCMD.arg1);
        /* CRITICAL: Validate object vnum at parse time */
        if (a == NOTHING)
        {
          log("ZONE ERROR: Zone #%" PRI_IDX ", Line %d: Object vnum #%" PRI_IDX
              " does not exist (G = Give to mob)",
              zone_table[zone].number, ZCMD.line, olda);
          log("ZONE FIX: Create object #%" PRI_IDX " with 'oedit %" PRI_IDX
              "' OR remove this G command from 'zedit "
              "%" PRI_IDX "'",
              olda, olda, zone_table[zone].number);
          /* Keep the original vnum for error tracking but mark as invalid */
          ZCMD.arg1 = NOTHING;
        }
        else
        {
          ZCMD.arg1 = a;
        }
        break;
      case 'E':
        a = real_object(ZCMD.arg1);
        /* CRITICAL: Validate object vnum at parse time */
        if (a == NOTHING)
        {
          log("ZONE ERROR: Zone #%" PRI_IDX ", Line %d: Object vnum #%" PRI_IDX
              " does not exist (E = Equip on mob)",
              zone_table[zone].number, ZCMD.line, olda);
          log("ZONE FIX: Create object #%" PRI_IDX " with 'oedit %" PRI_IDX
              "' OR remove this E command from 'zedit "
              "%" PRI_IDX "'",
              olda, olda, zone_table[zone].number);
          /* Keep the original vnum for error tracking but mark as invalid */
          ZCMD.arg1 = NOTHING;
        }
        else
        {
          ZCMD.arg1 = a;
        }
        break;
      case 'P':
        a = real_object(ZCMD.arg1);
        /* CRITICAL: Validate object vnum at parse time */
        if (a == NOTHING)
        {
          log("ZONE ERROR: Zone #%" PRI_IDX ", Line %d: Object vnum #%" PRI_IDX
              " does not exist (P = Put in "
              "container)",
              zone_table[zone].number, ZCMD.line, olda);
          log("ZONE FIX: Create object #%" PRI_IDX " with 'oedit %" PRI_IDX
              "' OR remove this P command from 'zedit "
              "%" PRI_IDX "'",
              olda, olda, zone_table[zone].number);
          /* Keep the original vnum for error tracking but mark as invalid */
          ZCMD.arg1 = NOTHING;
        }
        else
        {
          ZCMD.arg1 = a;
        }
        c = real_object(ZCMD.arg3);
        if (c == NOTHING)
        {
          log("ZONE ERROR: Zone #%" PRI_IDX ", Line %d: Container vnum #%" PRI_IDX
              " does not exist (P = target "
              "container)",
              zone_table[zone].number, ZCMD.line, oldc);
          log("ZONE FIX: Create container #%" PRI_IDX " with 'oedit %" PRI_IDX
              "' OR change/remove this P command in "
              "'zedit %" PRI_IDX "'",
              oldc, oldc, zone_table[zone].number);
          /* Keep the original vnum for error tracking but mark as invalid */
          ZCMD.arg3 = NOTHING;
        }
        else
        {
          ZCMD.arg3 = c;
        }
        break;
      case 'D':
        a = ZCMD.arg1 = real_room(ZCMD.arg1);
        break;
      case 'R': /* rem obj from room */
        a = ZCMD.arg1 = real_room(ZCMD.arg1);
        b = real_object(ZCMD.arg2);
        /* CRITICAL: Validate object vnum at parse time */
        if (b == NOTHING)
        {
          log("ZONE ERROR: Zone #%" PRI_IDX ", Line %d: Object vnum #%" PRI_IDX
              " does not exist (R = Remove from "
              "room)",
              zone_table[zone].number, ZCMD.line, oldb);
          log("ZONE FIX: Create object #%" PRI_IDX " with 'oedit %" PRI_IDX
              "' OR remove this R command from 'zedit "
              "%" PRI_IDX "'",
              oldb, oldb, zone_table[zone].number);
          /* Keep the original vnum for error tracking but mark as invalid */
          ZCMD.arg2 = NOTHING;
        }
        else
        {
          ZCMD.arg2 = b;
        }
        break;
      case 'F':
        a = ZCMD.arg1 = real_room(ZCMD.arg1);
        b = ZCMD.arg2 = real_mobile(ZCMD.arg2);
        c = ZCMD.arg3 = real_mobile(ZCMD.arg3);
        break;
      case 'K':
        a = ZCMD.arg1 = real_room(ZCMD.arg1);
        break;
      case 'X':
        if (ZCMD.arg1 != -1)
          a = ZCMD.arg1 = real_room(ZCMD.arg1);
        b = ZCMD.arg2 = real_mobile(ZCMD.arg2);
        break;
      case 'C':
        break;
      case 'T': /* a trigger */
        b = ZCMD.arg2 = real_trigger(ZCMD.arg2);
        c = ZCMD.arg3 = real_room(ZCMD.arg3);
        if (ZCMD.arg1 == WLD_TRIGGER && b != NOTHING && c != NOWHERE)
        {
          struct trig_proto_list *proto_trigger;

          for (proto_trigger = world[c].proto_script; proto_trigger != NULL;
               proto_trigger = proto_trigger->next)
          {
            if (proto_trigger->vnum == (int)oldb)
            {
              log("ZONE WARNING: Zone #%" PRI_IDX ", Line %d: Room #%" PRI_IDX
                  " and its zone reset both attach "
                  "trigger #%" PRI_IDX "; reset attachment will be idempotent.",
                  zone_table[zone].number, ZCMD.line, world[c].number, oldb);
              break;
            }
          }

          for (prior_cmd = 0; prior_cmd < cmd_no; prior_cmd++)
          {
            if (zone_table[zone].cmd[prior_cmd].command == 'T' &&
                zone_table[zone].cmd[prior_cmd].arg1 == WLD_TRIGGER &&
                zone_table[zone].cmd[prior_cmd].arg2 == (int)b &&
                zone_table[zone].cmd[prior_cmd].arg3 == (int)c)
            {
              log("ZONE WARNING: Zone #%" PRI_IDX
                  ", Line %d: duplicate reset attachment of trigger #%" PRI_IDX " "
                  "to room #%" PRI_IDX " will be idempotent.",
                  zone_table[zone].number, ZCMD.line, oldb, world[c].number);
              break;
            }
          }
        }
        break;
      case 'V': /* trigger variable assignment */
        b = ZCMD.arg3 = real_room(ZCMD.arg3);
        break;
      default:
        break;
      }
      if (a == NOWHERE || b == NOWHERE || c == NOWHERE)
      {
        if (!mini_mud)
        {
          int bad_vnum = a == NOWHERE ? olda : b == NOWHERE ? oldb : oldc;
          const char *vnum_type = a == NOWHERE   ? "mob/room"
                                  : b == NOWHERE ? "mob/obj/trigger"
                                                 : "room/obj";

          snprintf(buf, sizeof(buf), "Vnum #%d (%s) does not exist - command disabled", bad_vnum,
                   vnum_type);
          log_zone_error(zone, cmd_no, buf);
          mudlog(CMP, LVL_STAFF, TRUE,
                 "ZONE HELP: Create the missing %s using appropriate editor "
                 "(medit/oedit/redit/trigedit)",
                 vnum_type);
        }
        ZCMD.command = '*';
      }
    }
}

/* basic vitals when loading a mobile */
static void parse_simple_mob(FILE *mob_f, int i, int nr)
{
  int j, t[10];
  char line[READ_SIZE];

  GET_REAL_CON(mob_proto + i) = 11;
  GET_REAL_STR(mob_proto + i) = 11;
  GET_REAL_DEX(mob_proto + i) = 11;
  GET_REAL_INT(mob_proto + i) = 11;
  GET_REAL_CHA(mob_proto + i) = 11;
  GET_REAL_WIS(mob_proto + i) = 11;

  if (!get_line(mob_f, line))
  {
    log("SYSERR: Format error in mob #%d, file ended after S flag!", nr);
    exit(1);
  }

  if (strict_sscanf(line, " %d %d %d %dd%d+%d %dd%d+%d ", t, t + 1, t + 2, t + 3, t + 4, t + 5,
                    t + 6, t + 7, t + 8) != 9)
  {
    log("SYSERR: Format error in mob #%d, first line after S flag\n"
        "...expecting line of form '# # # #d#+# #d#+#'",
        nr);
    exit(1);
  }

  GET_LEVEL(mob_proto + i) = t[0];
  GET_REAL_HITROLL(mob_proto + i) = 20 - t[1];

  /* hack to convert old school dnd AC to d20
     the AC is saved to file as a factor of 10 of the old school system
     we have to convert to d20, then multiply the factor back in
   * this is the opposite of what is done in genmob.c's write_mobile_record */
  /* GET_REAL_AC(mob_proto + i) = 10 * (t[2]); */
  GET_REAL_AC(mob_proto + i) = 10 * (20 - t[2]);

  /* max hit = 0 is a flag that H, M, V is xdy+z */
  //  GET_REAL_MAX_HIT(mob_proto + i) = 0;
  GET_MAX_HIT(mob_proto + i) = 0;
  GET_HIT(mob_proto + i) = t[3];
  GET_PSP(mob_proto + i) = t[4];
  GET_MOVE(mob_proto + i) = t[5];

  GET_REAL_MAX_PSP(mob_proto + i) = 10;
  GET_REAL_MAX_MOVE(mob_proto + i) = 1000;

  GET_REAL_SPELL_RES(mob_proto + i) = 0;

  mob_proto[i].mob_specials.damnodice = (byte)t[6];
  mob_proto[i].mob_specials.damsizedice = (byte)t[7];
  GET_REAL_DAMROLL(mob_proto + i) = t[8];

  if (!get_line(mob_f, line))
  {
    log("SYSERR: Format error in mob #%d, second line after S flag\n"
        "...expecting line of form '# #', but file ended!",
        nr);
    exit(1);
  }

  if (strict_sscanf(line, " %d %d ", t, t + 1) != 2)
  {
    log("SYSERR: Format error in mob #%d, second line after S flag\n"
        "...expecting line of form '# #'",
        nr);
    exit(1);
  }

  if (!MOB_FLAGGED(mob_proto + i, MOB_CUSTOM_GOLD))
    GET_GOLD(mob_proto + i) = 40 + dice(GET_LEVEL(mob_proto + i) * 2, 3);
  else
    GET_GOLD(mob_proto + i) = t[0];
  GET_EXP(mob_proto + i) = t[1];

  if (!get_line(mob_f, line))
  {
    log("SYSERR: Format error in last line of mob #%d\n"
        "...expecting line of form '# # #', but file ended!",
        nr);
    exit(1);
  }

  if (strict_sscanf(line, " %d %d %d ", t, t + 1, t + 2) != 3)
  {
    log("SYSERR: Format error in last line of mob #%d\n"
        "...expecting line of form '# # #'",
        nr);
    exit(1);
  }

  GET_DEFAULT_POS(mob_proto + i) = (byte)t[1];
  if (GET_DEFAULT_POS(mob_proto + i) == POS_FIGHTING)
    GET_DEFAULT_POS(mob_proto + i) = POS_STANDING;
  GET_POS(mob_proto + i) = (byte)t[0];
  if (GET_POS(mob_proto + i) == POS_FIGHTING)
    GET_POS(mob_proto + i) = POS_STANDING;

  GET_SEX(mob_proto + i) = t[2];

  GET_SUBRACE(mob_proto + i, 0) = 0;
  GET_SUBRACE(mob_proto + i, 1) = 0;
  GET_SUBRACE(mob_proto + i, 2) = 0;
  GET_MOB_TIER(mob_proto + i) = MOB_TIER_UNSPECIFIED;
  GET_REAL_RACE(mob_proto + i) = 0;
  GET_CLASS(mob_proto + i) = 0;
  GET_REAL_SIZE(mob_proto + i) = SIZE_MEDIUM;
  GET_WEIGHT(mob_proto + i) = 200;
  GET_HEIGHT(mob_proto + i) = 198;
  (mob_proto + i)->points.armor = GET_REAL_AC(mob_proto + i);

  /* These are now save applies; base save numbers for MOBs are now from the
   * warrior save table. */
  for (j = 0; j < NUM_OF_SAVING_THROWS; j++)
    GET_REAL_SAVE(mob_proto + i, j) = 0;

  for (j = 0; j < NUM_DAM_TYPES; j++)
    GET_REAL_RESISTANCES(mob_proto + i, j) = 0;

  // be sure to initialize any numeric echo stuff too
  ECHO_IS_ZONE(mob_proto + i) = FALSE;
  ECHO_FREQ(mob_proto + i) = 0;
  ECHO_COUNT(mob_proto + i) = 0;
  ECHO_SEQUENTIAL(mob_proto + i) = 0;
  CURRENT_ECHO(mob_proto + i) = 0;
  // ECHO_ENTRIES(mob_proto + i) = "";
}

/* interpret_espec is the function that takes espec keywords and values and
 * assigns the correct value to the mob as appropriate.  Adding new e-specs is
 * absurdly easy -- just add a new CASE statement to this function! No other
 * changes need to be made anywhere in the code.
 * CASE		: Requires a parameter through 'value'.
 * BOOL_CASE	: Being specified at all is its value. */
#define CASE(test) if (value && !matched && !str_cmp(keyword, test) && (matched = TRUE))
#define BOOL_CASE(test) if (!value && !matched && !str_cmp(keyword, test) && (matched = TRUE))
#define RANGE(low, high) (num_arg = MAX((low), MIN((high), (num_arg))))
static void interpret_espec(const char *keyword, const char *value, int i, int nr)
{
  int num_arg = 0, matched = FALSE;
  int num, num2, num3, num4;
  char *endptr;
  long tier;

  /* If there isn't a colon, there is no value.  While Boolean options are
   * possible, we don't actually have any.  Feel free to make some. */
  if (value)
    num_arg = parse_int(value);

  CASE("BareHandAttack")
  {
    RANGE(0, NUM_ATTACK_TYPES - 1);
    mob_proto[i].mob_specials.attack_type = (byte)num_arg;
  }

  CASE("Str")
  {
    RANGE(3, 50);
    GET_REAL_STR(mob_proto + i) = num_arg;
  }

  CASE("StrAdd")
  {
    RANGE(0, 100);
    mob_proto[i].real_abils.str_add = num_arg;
  }

  CASE("Int")
  {
    RANGE(3, 50);
    GET_REAL_INT(mob_proto + i) = num_arg;
  }

  CASE("Wis")
  {
    RANGE(3, 50);
    GET_REAL_WIS(mob_proto + i) = num_arg;
  }

  CASE("Dex")
  {
    RANGE(3, 50);
    GET_REAL_DEX(mob_proto + i) = num_arg;
  }

  CASE("Con")
  {
    RANGE(3, 50);
    GET_REAL_CON(mob_proto + i) = num_arg;
  }

  CASE("Cha")
  {
    RANGE(3, 50);
    GET_REAL_CHA(mob_proto + i) = num_arg;
  }

  CASE("SpellRes")
  {
    RANGE(0, 100);
    GET_REAL_SPELL_RES(mob_proto + i) = num_arg;
  }

  /* leaving old saves for ease-of-conversion cases -zusuk */
  CASE("SavingPara")
  {
    RANGE(0, 100);
    GET_REAL_SAVE(mob_proto + i, SAVING_FORT) = num_arg;
  }

  CASE("SavingFort")
  {
    RANGE(0, 100);
    GET_REAL_SAVE(mob_proto + i, SAVING_FORT) = num_arg;
  }

  CASE("SavingRod")
  {
    RANGE(0, 100);
    GET_REAL_SAVE(mob_proto + i, SAVING_REFL) = num_arg;
  }

  CASE("SavingRefl")
  {
    RANGE(0, 100);
    GET_REAL_SAVE(mob_proto + i, SAVING_REFL) = num_arg;
  }

  CASE("SavingPetri")
  {
    RANGE(0, 100);
    GET_REAL_SAVE(mob_proto + i, SAVING_WILL) = num_arg;
  }

  CASE("SavingWill")
  {
    RANGE(0, 100);
    GET_REAL_SAVE(mob_proto + i, SAVING_WILL) = num_arg;
  }

  CASE("SavingBreath")
  {
    RANGE(0, 100);
    GET_REAL_SAVE(mob_proto + i, SAVING_POISON) = num_arg;
  }

  CASE("SavingPoison")
  {
    RANGE(0, 100);
    GET_REAL_SAVE(mob_proto + i, SAVING_POISON) = num_arg;
  }

  CASE("SavingSpell")
  {
    RANGE(0, 100);
    GET_REAL_SAVE(mob_proto + i, SAVING_DEATH) = num_arg;
  }

  CASE("SavingDeath")
  {
    RANGE(0, 100);
    GET_REAL_SAVE(mob_proto + i, SAVING_DEATH) = num_arg;
  }

  CASE("MFeat")
  {
    if (strict_sscanf(value, "%d %d", &num, &num2) != 2 || num < 0 || num >= NUM_FEATS)
    {
      log("SYSERR: Mob #%d has invalid MFeat data: %s", nr, value);
      return;
    }
    MOB_SET_FEAT(mob_proto + i, num, num2);
  }

  CASE("Aff2")
  {
    if (strict_sscanf(value, "%d %d %d %d", &num, &num2, &num3, &num4) != 4)
    {
      log("SYSERR: Mob #%d has invalid Aff2 data: %s", nr, value);
      return;
    }
    AFF2_FLAGS(mob_proto + i)[0] = num;
    AFF2_FLAGS(mob_proto + i)[1] = num2;
    AFF2_FLAGS(mob_proto + i)[2] = num3;
    AFF2_FLAGS(mob_proto + i)[3] = num4;
  }

  CASE("DR_MOD")
  {
    RANGE(0, 100);
    GET_DR_MOD(mob_proto + i) = num_arg;
  }

  CASE("KnownSpell")
  {
    RANGE(1, NUM_SPELLS);
    MOB_KNOWS_SPELL((mob_proto + i), num_arg) = TRUE;
  }

  /* Persisted SpecProc name -> assign function pointer */
  CASE("SpecProc")
  {
    if (value && *value)
      mob_index[i].func = load_world_spec_binding(
          &mob_index[i].spec_binding, &mob_index[i].effective_binding, SPEC_OWNER_MOBILE,
          (unsigned int)nr, value, "mobile SpecProc field");
  }

  /* end saving throws */

  /* damtype resistances */
  CASE("ResFire")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_FIRE) = num_arg;
  }

  CASE("ResCold")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_COLD) = num_arg;
  }

  CASE("ResAir")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_AIR) = num_arg;
  }

  CASE("ResEarth")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_EARTH) = num_arg;
  }

  CASE("ResAcid")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_ACID) = num_arg;
  }

  CASE("ResHoly")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_HOLY) = num_arg;
  }

  CASE("ResElectric")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_ELECTRIC) = num_arg;
  }

  CASE("ResUnholy")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_UNHOLY) = num_arg;
  }

  CASE("ResSlice")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_SLICE) = num_arg;
  }

  CASE("ResPuncture")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_PUNCTURE) = num_arg;
  }

  CASE("ResForce")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_FORCE) = num_arg;
  }

  CASE("ResSound")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_SOUND) = num_arg;
  }

  CASE("ResPoison")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_POISON) = num_arg;
    GET_REAL_RESISTANCES(mob_proto + i, DAM_CELESTIAL_POISON) = num_arg;
  }

  CASE("ResDisease")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_DISEASE) = num_arg;
  }

  CASE("ResNegative")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_NEGATIVE) = num_arg;
  }

  CASE("ResIllusion")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_ILLUSION) = num_arg;
  }

  CASE("ResMental")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_MENTAL) = num_arg;
  }

  CASE("ResLight")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_LIGHT) = num_arg;
  }

  CASE("ResEnergy")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_ENERGY) = num_arg;
  }

  CASE("ResWater")
  {
    RANGE(-100, 100);
    GET_REAL_RESISTANCES(mob_proto + i, DAM_WATER) = num_arg;
  }

  /* end damtype resisatnces */

  CASE("Race")
  {
    RANGE(0, NUM_RACE_TYPES);
    GET_REAL_RACE(mob_proto + i) = num_arg;
  }

  CASE("SubRace 1")
  {
    RANGE(0, NUM_SUB_RACES);
    GET_SUBRACE(mob_proto + i, 0) = (byte)num_arg;
  }

  CASE("SubRace 2")
  {
    RANGE(0, NUM_SUB_RACES);
    GET_SUBRACE(mob_proto + i, 1) = (byte)num_arg;
  }

  CASE("SubRace 3")
  {
    RANGE(0, NUM_SUB_RACES);
    GET_SUBRACE(mob_proto + i, 2) = (byte)num_arg;
  }

  CASE("Class")
  {
    RANGE(0, NUM_CLASSES);
    GET_CLASS(mob_proto + i) = num_arg;
  }

  CASE("Feat")
  {
    if (strict_sscanf(value, "%d %d", &num, &num2) != 2 || num < 0 || num >= NUM_FEATS)
    {
      log("SYSERR: Mob #%d has invalid Feat data: %s", nr, value);
      return;
    }
    SET_FEAT(mob_proto + i, num, num2);
  }

  CASE("Size")
  {
    RANGE(0, NUM_SIZES - 1);
    GET_REAL_SIZE(mob_proto + i) = num_arg;
  }

  CASE("Tier")
  {
    endptr = NULL;
    tier = strtol(value, &endptr, 10);
    while (endptr && isspace_ignoretabs(*endptr))
      endptr++;
    if (!*value || !endptr || *endptr || tier < MOB_TIER_STANDARD || tier > MOB_TIER_WORLD_BOSS)
    {
      log("SYSERR: Mob #%d has invalid Tier data: %s", nr, value);
      exit(1);
    }
    GET_MOB_TIER(mob_proto + i) = (sbyte)tier;
  }

  CASE("Walkin")
  {
    mob_proto[i].player.walkin = strdup(value);
  }

  CASE("Walkout")
  {
    mob_proto[i].player.walkout = strdup(value);
  }

  CASE("EchoZone")
  {
    RANGE(0, 1);
    ECHO_IS_ZONE(mob_proto + i) = (byte)num_arg;
  }

  CASE("EchoFreq")
  {
    RANGE(0, 100);
    ECHO_FREQ(mob_proto + i) = (byte)num_arg;
  }

  CASE("EchoCount")
  {
    RANGE(0, MAX_MOB_ECHOES);
    if (num_arg > 0)
      CREATE(ECHO_ENTRIES(mob_proto + i), char *, MAX_MOB_ECHOES);
  }

  CASE("EchoSequential")
  {
    RANGE(0, 1);
    ECHO_SEQUENTIAL(mob_proto + i) = (byte)num_arg;
  }

  CASE("Echo")
  {
    if (ECHO_ENTRIES(mob_proto + i) && ECHO_COUNT(mob_proto + i) < MAX_MOB_ECHOES)
    {
      ECHO_ENTRIES(mob_proto + i)[ECHO_COUNT(mob_proto + i)] = strdup(value);
      ECHO_COUNT(mob_proto + i)++;
    }
    else
    {
      log("SYSERR: Mob #%d has more than %d echo entries.", nr, MAX_MOB_ECHOES);
    }
  }

  CASE("Path")
  {
    const char *temp = value;

    /* i'm commenting this out, it just creates spam in the log file -zusuk */
    // log("Path encountered in ESpec.");
    PATH_SIZE(&mob_proto[i]) = 0;
    PATH_RESET(&mob_proto[i]) = num_arg;
    PATH_DELAY(&mob_proto[i]) = PATH_RESET(&mob_proto[i]);
    // parse rest to add paths...
    while (*temp != ':' && *temp != 0)
      temp++;

    if (*temp == ':') // else we get a 0 at start...
      temp++;
    while (*temp != 0)
    {
      room_vnum room = parse_int(temp);
      if (room && PATH_SIZE(&mob_proto[i]) >= MAX_PATH)
      {
        log("SYSERR: Mob #%d has more than %d path rooms; extra rooms ignored.", nr, MAX_PATH);
        break;
      }
      if (room)
      {
        /* too much spam in log file -zusuk */
        // log("Path Index = %d  (Current Size %d)", room, PATH_SIZE(&mob_proto[i]));
        GET_PATH(&mob_proto[i], PATH_SIZE(&mob_proto[i])++) = room;
      }
      temp++;
      while (*temp != ' ' && *temp != 0)
        temp++;
    }
  }

  if (!matched)
  {
    log("SYSERR: Warning: unrecognized espec keyword %s in mob #%d", keyword, nr);
  }
}

#ifdef LUMINARI_CUTEST
void test_interpret_mobile_espec(const char *keyword, const char *value, int i, int nr)
{
  interpret_espec(keyword, value, i, nr);
}

bitvector_t test_asciiflag_conv_aff(char *flag)
{
  return asciiflag_conv_aff(flag);
}
#endif

#undef CASE
#undef BOOL_CASE
#undef RANGE

static void parse_espec(char *buf, int i, int nr)
{
  char *ptr;

  if ((ptr = strchr(buf, ':')) != NULL)
  {
    *(ptr++) = '\0';
    while (isspace_ignoretabs(*ptr))
      ptr++;
  }
  interpret_espec(buf, ptr, i, nr);
}

/* these are the enhanced (espec) mobiles */
static void parse_enhanced_mob(FILE *mob_f, int i, int nr)
{
  char line[READ_SIZE];

  parse_simple_mob(mob_f, i, nr);

  while (get_line(mob_f, line))
  {
    if (!strcmp(line, "E")) /* end of the enhanced section */
      return;
    else if (*line == '#')
    { /* we've hit the next mob, maybe? */
      log("SYSERR: Unterminated E section in mob #%d", nr);
      exit(1);
    }
    else
      parse_espec(line, i, nr);
  }

  log("SYSERR: Unexpected end of file reached after mob #%d", nr);
  exit(1);
}

/* this will read from file the mobile info and overlay it on prototypes */
void parse_mobile(FILE *mob_f, int nr)
{
  static int i = 0;
  int j, t[10] = {0}, retval, counter;
  char line[READ_SIZE], *tmpptr, letter = '\0';
  char f1[128] = {'\0'}, f2[128] = {'\0'}, f3[128] = {'\0'}, f4[128] = {'\0'};
  char f5[128] = {'\0'}, f6[128] = {'\0'}, f7[128] = {'\0'}, f8[128] = {'\0'};
  char buf2[128] = {'\0'};
  //  char walk[MAX_STRING_LENGTH] = {'\0'};
  //  char *message;

  WORLD_LOADER_RESTART(i = 0);

  mob_index[i].vnum = nr;
  mob_index[i].number = 0;
  mob_index[i].func = NULL;
  mob_index[i].spec_binding = NULL;
  mob_index[i].effective_binding = NULL;

  clear_char(mob_proto + i);

  /* Mobiles should NEVER use anything in the 'player_specials' structure.
   * The only reason we have every mob in the game share this copy of the
   * structure is to save newbie coders from themselves. -gg */
  mob_proto[i].player_specials = &dummy_mob;
  snprintf(buf2, sizeof(buf2), "mob vnum %d", nr); /* sprintf: OK (for 'buf2 >= 19') */

  /* String data */
  mob_proto[i].player.name = fread_string(mob_f, buf2);
  tmpptr = mob_proto[i].player.short_descr = fread_string(mob_f, buf2);
  if (tmpptr && *tmpptr)
    if (!str_cmp(fname(tmpptr), "a") || !str_cmp(fname(tmpptr), "an") ||
        !str_cmp(fname(tmpptr), "the"))
      *tmpptr = LOWER(*tmpptr);
  mob_proto[i].player.long_descr = fread_string(mob_f, buf2);
  mob_proto[i].player.description = fread_string(mob_f, buf2);
  GET_TITLE(mob_proto + i) = NULL;

  /* Numeric data */
  if (!get_line(mob_f, line))
  {
    log("SYSERR: Format error after string section of mob #%d\n"
        "...expecting line of form '# # # {S | E}', but file ended!",
        nr);
    exit(1);
  }

  if (((retval = strict_sscanf(line, "%127s %127s %127s %127s %127s %127s %127s %127s %d %c", f1,
                               f2, f3, f4, f5, f6, f7, f8, t + 2, &letter)) != 10) &&
      (bitwarning == TRUE))
  {
    /* Let's make the implementor read some, before converting his world files. */
    log("WARNING: Conventional mobile files detected. See config.c.");
    exit(1);
  }
  else if ((retval == 4) && (bitwarning == FALSE))
  {
    log("Converting mobile #%d to 128bits..", nr);
    MOB_FLAGS(mob_proto + i)
    [0] = (int)asciiflag_conv(f1);
    MOB_FLAGS(mob_proto + i)
    [1] = 0;
    MOB_FLAGS(mob_proto + i)
    [2] = 0;
    MOB_FLAGS(mob_proto + i)
    [3] = 0;
    check_bitvector_names(MOB_FLAGS(mob_proto + i)[0], action_bits_count, buf2, "mobile");

    AFF_FLAGS(mob_proto + i)
    [0] = (int)asciiflag_conv_aff(f2);
    AFF_FLAGS(mob_proto + i)
    [1] = 0;
    AFF_FLAGS(mob_proto + i)
    [2] = 0;
    AFF_FLAGS(mob_proto + i)
    [3] = 0;

    GET_ALIGNMENT(mob_proto + i) = parse_int(f3);

    /* Make some basic checks. */
    REMOVE_BIT_AR(AFF_FLAGS(mob_proto + i), AFF_CHARM);
    REMOVE_BIT_AR(AFF_FLAGS(mob_proto + i), AFF_POISON);
    REMOVE_BIT_AR(AFF_FLAGS(mob_proto + i), AFF_ACID_COAT);
    REMOVE_BIT_AR(AFF_FLAGS(mob_proto + i), AFF_SLEEP);
    if (MOB_FLAGGED(mob_proto + i, MOB_AGGRESSIVE) && MOB_FLAGGED(mob_proto + i, MOB_AGGR_GOOD))
      REMOVE_BIT_AR(MOB_FLAGS(mob_proto + i), MOB_AGGR_GOOD);
    if (MOB_FLAGGED(mob_proto + i, MOB_AGGRESSIVE) && MOB_FLAGGED(mob_proto + i, MOB_AGGR_NEUTRAL))
      REMOVE_BIT_AR(MOB_FLAGS(mob_proto + i), MOB_AGGR_NEUTRAL);
    if (MOB_FLAGGED(mob_proto + i, MOB_AGGRESSIVE) && MOB_FLAGGED(mob_proto + i, MOB_AGGR_EVIL))
      REMOVE_BIT_AR(MOB_FLAGS(mob_proto + i), MOB_AGGR_EVIL);

    check_bitvector_names(AFF_FLAGS(mob_proto + i)[0], affected_bits_count, buf2, "mobile affect");

    /* This is necessary, since if we have conventional world files, &letter is
     * loaded into f4 instead of the letter characters. So what we do, is copy
     * f4 into letter. Disadvantage is that &letter cannot be longer then 128
     * characters, but this shouldn't occur anyway. */
    letter = *f4;

    if (bitsavetodisk)
    {
      zone_rnum save_zone = real_zone_by_thing(nr);

      /* A record outside every zone has no file to schedule for saving. */
      if (save_zone != NOWHERE)
        add_to_save_list(zone_table[save_zone].number, 0);
      converting = TRUE;
    }

    log("   done.");
  }
  else if (retval == 10)
  {
    int taeller;

    MOB_FLAGS(mob_proto + i)
    [0] = (int)asciiflag_conv(f1);
    MOB_FLAGS(mob_proto + i)
    [1] = (int)asciiflag_conv(f2);
    MOB_FLAGS(mob_proto + i)
    [2] = (int)asciiflag_conv(f3);
    MOB_FLAGS(mob_proto + i)
    [3] = (int)asciiflag_conv(f4);
    for (taeller = 0; taeller < AF_ARRAY_MAX; taeller++)
      check_bitvector_names(MOB_FLAGS(mob_proto + i)[taeller], action_bits_count, buf2, "mobile");

    AFF_FLAGS(mob_proto + i)
    [0] = (int)asciiflag_conv(f5);
    AFF_FLAGS(mob_proto + i)
    [1] = (int)asciiflag_conv(f6);
    AFF_FLAGS(mob_proto + i)
    [2] = (int)asciiflag_conv(f7);
    AFF_FLAGS(mob_proto + i)
    [3] = (int)asciiflag_conv(f8);

    GET_ALIGNMENT(mob_proto + i) = t[2];

    for (taeller = 0; taeller < AF_ARRAY_MAX; taeller++)
      check_bitvector_names(AFF_FLAGS(mob_proto + i)[taeller], affected_bits_count, buf2,
                            "mobile affect");
  }
  else
  {
    log("SYSERR: Format error after string section of mob #%d\n ...expecting line of form '# # # "
        "{S | E}'",
        nr);
    exit(1);
  }

  SET_BIT_AR(MOB_FLAGS(mob_proto + i), MOB_ISNPC);
  if (MOB_FLAGGED(mob_proto + i, MOB_NOTDEADYET))
  {
    /* Rather bad to load mobiles with this bit already set. */
    log("SYSERR: Mob #%d has reserved bit MOB_NOTDEADYET set.", nr);
    REMOVE_BIT_AR(MOB_FLAGS(mob_proto + i), MOB_NOTDEADYET);
  }

  for (counter = 0; counter < NUM_FEATS; counter++)
    MOB_SET_FEAT((mob_proto + i), counter, 0);

  switch (UPPER(letter))
  {
  case 'S': /* Simple monsters */
    parse_simple_mob(mob_f, i, nr);
    break;
  case 'E': /* Circle3 Enhanced monsters */
    parse_enhanced_mob(mob_f, i, nr);
    break;
    /* add new mob types here.. */
  default:
    log("SYSERR: Unsupported mob type '%c' in mob #%d", letter, nr);
    exit(1);
  }

  /* E-specs only assign base values. Compute derived stats once the complete
   * prototype is available, for both simple and enhanced mobiles. */
  affect_total(mob_proto + i);

  /* DG triggers -- script info follows mob S/E section */
  letter = fread_letter(mob_f);
  ungetc(letter, mob_f);
  while (letter == 'T')
  {
    dg_read_trigger(mob_f, &mob_proto[i], MOB_TRIGGER, nr);
    letter = fread_letter(mob_f);
    ungetc(letter, mob_f);
  }

  mob_proto[i].aff_abils = mob_proto[i].real_abils;

  for (j = 0; j < NUM_WEARS; j++)
    mob_proto[i].equipment[j] = NULL;

  mob_proto[i].nr = i;
  mob_proto[i].desc = NULL;

  top_of_mobt = i++;
}

/* read all objects from obj file; generate index and prototypes */
const char *parse_object(FILE *obj_f, int nr)
{
  static int i = 0;
  static char line[READ_SIZE];
  int t[16], j, retval, wsplnum, sbnum;
  char *tmpptr, buf2[128], f1[READ_SIZE], f2[READ_SIZE], f3[READ_SIZE], f4[READ_SIZE];
  char f5[READ_SIZE], f6[READ_SIZE], f7[READ_SIZE], f8[READ_SIZE];
  char f9[READ_SIZE], f10[READ_SIZE], f11[READ_SIZE], f12[READ_SIZE];
  char f13[READ_SIZE], f14[READ_SIZE], f15[READ_SIZE], f16[READ_SIZE];
  struct extra_descr_data *new_descr;
  struct obj_special_ability *new_specab;

  WORLD_LOADER_RESTART(i = 0);

  obj_index[i].vnum = nr;
  obj_index[i].number = 0;
  obj_index[i].func = NULL;
  obj_index[i].spec_binding = NULL;
  obj_index[i].effective_binding = NULL;

  clear_object(obj_proto + i);
  obj_proto[i].item_number = i;

  snprintf(buf2, sizeof(buf2), "object #%d", nr); /* sprintf: OK (for 'buf2 >= 19') */

  /* string data */
  if ((obj_proto[i].name = fread_string(obj_f, buf2)) == NULL)
  {
    log("SYSERR: Null obj name or format error at or near %s", buf2);
    exit(1);
  }
  tmpptr = obj_proto[i].short_description = fread_string(obj_f, buf2);
  if (tmpptr && *tmpptr)
    if (!str_cmp(fname(tmpptr), "a") || !str_cmp(fname(tmpptr), "an") ||
        !str_cmp(fname(tmpptr), "the"))
      *tmpptr = LOWER(*tmpptr);

  tmpptr = obj_proto[i].description = fread_string(obj_f, buf2);
  if (tmpptr && *tmpptr)
    CAP(tmpptr);
  obj_proto[i].action_description = fread_string(obj_f, buf2);

  /* numeric data */
  if (!get_line(obj_f, line))
  {
    log("SYSERR: Expecting first numeric line of %s, but file ended!", buf2);
    exit(1);
  }

  if (((retval = strict_sscanf(
            line,
            " %d %511s %511s %511s %511s %511s %511s %511s %511s %511s %511s %511s "
            "%511s %511s %511s %511s %511s",
            t, f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12, f13, f14, f15, f16)) == 4) &&
      (bitwarning == TRUE))
  {
    /* Let's make the implementor read some, before converting his world files. */
    log("WARNING: Conventional object files detected. Please see config.c.");
    exit(1);
  }
  else if (((retval == 4) || (retval == 3)) && (bitwarning == FALSE))
  {
    if (retval == 3)
      t[3] = 0;
    else if (retval == 4)
      t[3] = (int)asciiflag_conv_aff(f3);

    log("Converting object #%d to 128bits..", nr);
    GET_OBJ_EXTRA(obj_proto + i)
    [0] = (int)asciiflag_conv(f1);
    GET_OBJ_EXTRA(obj_proto + i)
    [1] = 0;
    GET_OBJ_EXTRA(obj_proto + i)
    [2] = 0;
    GET_OBJ_EXTRA(obj_proto + i)
    [3] = 0;
    GET_OBJ_WEAR(obj_proto + i)
    [0] = (int)asciiflag_conv(f2);
    GET_OBJ_WEAR(obj_proto + i)
    [1] = 0;
    GET_OBJ_WEAR(obj_proto + i)
    [2] = 0;
    GET_OBJ_WEAR(obj_proto + i)
    [3] = 0;
    GET_OBJ_AFFECT(obj_proto + i)
    [0] = (int)asciiflag_conv_aff(f3);
    GET_OBJ_AFFECT(obj_proto + i)
    [1] = 0;
    GET_OBJ_AFFECT(obj_proto + i)
    [2] = 0;
    GET_OBJ_AFFECT(obj_proto + i)
    [3] = 0;


    if (bitsavetodisk)
    {
      zone_rnum save_zone = real_zone_by_thing(nr);

      if (save_zone != NOWHERE)
        add_to_save_list(zone_table[save_zone].number, 1);
      converting = TRUE;
    }

    log("   done.");
  }
  else if (retval == 13)
  {
    GET_OBJ_EXTRA(obj_proto + i)
    [0] = (int)asciiflag_conv(f1);
    GET_OBJ_EXTRA(obj_proto + i)
    [1] = (int)asciiflag_conv(f2);
    GET_OBJ_EXTRA(obj_proto + i)
    [2] = (int)asciiflag_conv(f3);
    GET_OBJ_EXTRA(obj_proto + i)
    [3] = (int)asciiflag_conv(f4);
    GET_OBJ_WEAR(obj_proto + i)
    [0] = (int)asciiflag_conv(f5);
    GET_OBJ_WEAR(obj_proto + i)
    [1] = (int)asciiflag_conv(f6);
    GET_OBJ_WEAR(obj_proto + i)
    [2] = (int)asciiflag_conv(f7);
    GET_OBJ_WEAR(obj_proto + i)
    [3] = (int)asciiflag_conv(f8);
    GET_OBJ_AFFECT(obj_proto + i)
    [0] = (int)asciiflag_conv(f9);
    GET_OBJ_AFFECT(obj_proto + i)
    [1] = (int)asciiflag_conv(f10);
    GET_OBJ_AFFECT(obj_proto + i)
    [2] = (int)asciiflag_conv(f11);
    GET_OBJ_AFFECT(obj_proto + i)
    [3] = (int)asciiflag_conv(f12);
  }
  else if (retval == 17)
  {
    GET_OBJ_EXTRA(obj_proto + i)
    [0] = (int)asciiflag_conv(f1);
    GET_OBJ_EXTRA(obj_proto + i)
    [1] = (int)asciiflag_conv(f2);
    GET_OBJ_EXTRA(obj_proto + i)
    [2] = (int)asciiflag_conv(f3);
    GET_OBJ_EXTRA(obj_proto + i)
    [3] = (int)asciiflag_conv(f4);
    GET_OBJ_WEAR(obj_proto + i)
    [0] = (int)asciiflag_conv(f5);
    GET_OBJ_WEAR(obj_proto + i)
    [1] = (int)asciiflag_conv(f6);
    GET_OBJ_WEAR(obj_proto + i)
    [2] = (int)asciiflag_conv(f7);
    GET_OBJ_WEAR(obj_proto + i)
    [3] = (int)asciiflag_conv(f8);
    GET_OBJ_AFFECT(obj_proto + i)
    [0] = (int)asciiflag_conv(f9);
    GET_OBJ_AFFECT(obj_proto + i)
    [1] = (int)asciiflag_conv(f10);
    GET_OBJ_AFFECT(obj_proto + i)
    [2] = (int)asciiflag_conv(f11);
    GET_OBJ_AFFECT(obj_proto + i)
    [3] = (int)asciiflag_conv(f12);
    GET_OBJ2_PERM(obj_proto + i)
    [0] = (int)asciiflag_conv(f13);
    GET_OBJ2_PERM(obj_proto + i)
    [1] = (int)asciiflag_conv(f14);
    GET_OBJ2_PERM(obj_proto + i)
    [2] = (int)asciiflag_conv(f15);
    GET_OBJ2_PERM(obj_proto + i)
    [3] = (int)asciiflag_conv(f16);
  }
  else
  {
    log("SYSERR: Format error in first numeric line (expecting 13 or 17 args, got %d), %s", retval,
        buf2);
    exit(1);
  }

  /* Set 'bound' value as NOBODY regardless, as object prototypes should NEVER
   * bind to a player.  This is done in rent files only!  - Jamdog - 8/21/07 */
  GET_OBJ_BOUND_ID(obj_proto + i) = NOBODY;

  /* Object flags checked in check_object(). */
  GET_OBJ_TYPE(obj_proto + i) = t[0];

  // Weapons must be wielded. Cannot use the hold command on them.
  // We'll remove any hold wear flags to ensure this isn't possible
  if (GET_OBJ_TYPE(obj_proto + i) == ITEM_WEAPON)
  {
    REMOVE_BIT_AR(GET_OBJ_WEAR(obj_proto + i), ITEM_WEAR_HOLD);
  }

  if (!get_line(obj_f, line))
  {
    log("SYSERR: Expecting second numeric line of %s, but file ended!", buf2);
    exit(1);
  }

  /* Initialize the t array. */
  for (j = 0; j < NUM_OBJ_VAL_POSITIONS; j++)
    t[j] = 0;

  if ((retval = strict_sscanf(line, "%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d", &t[0], &t[1],
                              &t[2], &t[3], &t[4], &t[5], &t[6], &t[7], &t[8], &t[9], &t[10],
                              &t[11], &t[12], &t[13], &t[14], &t[15])) != 4)
  {
    if (retval != 16)
    {
      log("SYSERR: Format error in second numeric line (expecting 4 or 16 args, got %d), %s",
          retval, buf2);
      exit(1);
    }
    /* this is just creating tons of spam -zusuk */
    // log("Info: Loaded old file version, converting from 4 to 16 object values.");
  }

  GET_OBJ_VAL(obj_proto + i, 0) = t[0];
  GET_OBJ_VAL(obj_proto + i, 1) = t[1];
  GET_OBJ_VAL(obj_proto + i, 2) = t[2];
  GET_OBJ_VAL(obj_proto + i, 3) = t[3];
  GET_OBJ_VAL(obj_proto + i, 4) = t[4];
  GET_OBJ_VAL(obj_proto + i, 5) = t[5];
  GET_OBJ_VAL(obj_proto + i, 6) = t[6];
  GET_OBJ_VAL(obj_proto + i, 7) = t[7];
  GET_OBJ_VAL(obj_proto + i, 8) = t[8];
  GET_OBJ_VAL(obj_proto + i, 9) = t[9];
  GET_OBJ_VAL(obj_proto + i, 10) = t[10];
  GET_OBJ_VAL(obj_proto + i, 11) = t[11];
  GET_OBJ_VAL(obj_proto + i, 12) = t[12];
  GET_OBJ_VAL(obj_proto + i, 13) = t[13];
  GET_OBJ_VAL(obj_proto + i, 14) = t[14];
  GET_OBJ_VAL(obj_proto + i, 15) = t[15];

  if (!get_line(obj_f, line))
  {
    log("SYSERR: Expecting third numeric line of %s, but file ended!", buf2);
    exit(1);
  }
  if ((retval = strict_sscanf(line, "%d %d %d %d %d", t, t + 1, t + 2, t + 3, t + 4)) != 5)
  {
    if (retval == 3)
    {
      t[3] = 0;
      t[4] = 0;
    }
    else if (retval == 4)
      t[4] = 0;
    else
    {
      log("SYSERR: Format error in third numeric line (expecting 5 args, got %d), %s", retval,
          buf2);
      exit(1);
    }
  }

  GET_OBJ_WEIGHT(obj_proto + i) = t[0];
  GET_OBJ_COST(obj_proto + i) = t[1];
  GET_OBJ_RENT(obj_proto + i) = t[2];
  GET_OBJ_LEVEL(obj_proto + i) = t[3];
  GET_OBJ_TIMER(obj_proto + i) = t[4];

  if (GET_OBJ_LEVEL(obj_proto + i) < 1)
    GET_OBJ_LEVEL(obj_proto + i) = 1;
  if (GET_OBJ_LEVEL(obj_proto + i) > 30)
    GET_OBJ_LEVEL(obj_proto + i) = 30;

  obj_proto[i].sitting_here = NULL;

  /* check to make sure that weight of containers exceeds curr. quantity */
  if (GET_OBJ_TYPE(obj_proto + i) == ITEM_DRINKCON || GET_OBJ_TYPE(obj_proto + i) == ITEM_FOUNTAIN)
  {
    if (GET_OBJ_WEIGHT(obj_proto + i) < GET_OBJ_VAL(obj_proto + i, 1) &&
        CAN_WEAR(obj_proto + i, ITEM_WEAR_TAKE))
      GET_OBJ_WEIGHT(obj_proto + i) = GET_OBJ_VAL(obj_proto + i, 1) + 5;
  }

  /* extra descriptions and affect fields */
  for (j = 0; j < MAX_OBJ_AFFECT; j++)
  {
    obj_proto[i].affected[j].location = APPLY_NONE;
    obj_proto[i].affected[j].modifier = 0;
  }

  strlcat(buf2,
          ", after numeric constants\n" /* strcat: OK (for 'buf2 >= 87') */
          "...expecting 'E', 'A', '$', or next object number",
          sizeof(buf2));
  j = 0;
  wsplnum = 0;
  sbnum = 0;

  for (;;)
  {
    if (!get_line(obj_f, line))
    {
      log("SYSERR: Format error in %s", buf2);
      exit(1);
    }
    switch (*line)
    {
    case 'A':
      if (j >= MAX_OBJ_AFFECT)
      {
        log("SYSERR: Too many A fields (%d max), %s", MAX_OBJ_AFFECT, buf2);
        exit(1);
      }
      if (!get_line(obj_f, line))
      {
        log("SYSERR: Format error in 'A' field, %s\n"
            "...expecting 2 numeric constants but file ended!",
            buf2);
        exit(1);
      }

      if ((retval = strict_sscanf(line, " %d %d %d %d", t, t + 1, t + 2, t + 3)) != 4)
      {
        if (retval == 3)
        {
          /* Older object version, no specific field. sscanf() left t[3] holding
           * whatever the previous record put there, so clear it explicitly
           * rather than storing stale parser data. */
          t[3] = 0;
        }
        else if (retval == 2)
        {
          /* Old object verison, no bonus type.*/
          t[2] = BONUS_TYPE_UNDEFINED;
          t[3] = 0;
        }
        else
        {
          log("SYSERR: Format error in 'A' field, %s\n"
              "...expecting 2 or 3 numeric arguments, got %d\n"
              "...offending line: '%s'",
              buf2, retval, line);
          exit(1);
        }
      }
      obj_proto[i].affected[j].location = t[0];
      obj_proto[i].affected[j].modifier = t[1];
      obj_proto[i].affected[j].bonus_type = t[2];
      obj_proto[i].affected[j].specific = t[3];
      j++;
      break;
    case 'B':
      if (sbnum >= SPELLBOOK_SIZE)
      {
        log("SYSERR: Unknown spellbook slot in S field, %s", buf2);
        exit(1);
      }

      if (!get_line(obj_f, line))
      {
        log("SYSERR: Format error in 'S' field, %s\n"
            "...expecting 2 numeric constants but file ended!",
            buf2);
        exit(1);
      }

      if ((retval = strict_sscanf(line, " %d %d ", t, t + 1)) != 2)
      {
        log("SYSERR: Format error in 'B' field, %s\n"
            "...expecting 2 numeric arguments, got %d\n"
            "...offending line: '%s'",
            buf2, retval, line);
        exit(1);
      }

      if (!obj_proto[i].sbinfo)
      {
        CREATE(obj_proto[i].sbinfo, struct obj_spellbook_spell, SPELLBOOK_SIZE);
        memset((char *)obj_proto[i].sbinfo, 0, SPELLBOOK_SIZE * sizeof(struct obj_spellbook_spell));
      }

      obj_proto[i].sbinfo[sbnum].spellname = (ush_int)t[0];
      obj_proto[i].sbinfo[sbnum].pages = (ubyte)t[1];
      sbnum++;
      break;
    case 'C': /* Special abilities */
      CREATE(new_specab, struct obj_special_ability, 1);

      if (!get_line(obj_f, line))
      {
        log("SYSERR: Format error in 'C' field, %s\n"
            "...expecting 7 numeric constants but file ended!",
            buf2);
        exit(1);
      }
      if ((retval = strict_sscanf(line, "%d %d %d %d %d %d %d %511s", t, t + 1, t + 2, t + 3, t + 4,
                                  t + 5, t + 6, f1)) < 7)
      {
        log("SYSERR: Format error in 'C' field, %s\n"
            "...expecting 7 numeric arguments, got %d\n"
            "...offending line: '%s'",
            buf2, retval, line);
        exit(1);
      }

      new_specab->ability = t[0];
      new_specab->level = t[1];
      new_specab->activation_method = t[2];
      new_specab->value[0] = t[3];
      new_specab->value[1] = t[4];
      new_specab->value[2] = t[5];
      new_specab->value[3] = t[6];
      new_specab->command_word = (retval == 8 ? strdup(f1) : NULL);

      new_specab->next = obj_proto[i].special_abilities;
      obj_proto[i].special_abilities = new_specab;
      break;
    case 'E':
      CREATE(new_descr, struct extra_descr_data, 1);
      new_descr->keyword = fread_string(obj_f, buf2);
      new_descr->description = fread_string(obj_f, buf2);
      new_descr->next = obj_proto[i].ex_description;
      obj_proto[i].ex_description = new_descr;
      break;
    case 'G':
      if (!get_line(obj_f, line))
      {
        log("SYSERR: Format error in 'G' field, %s\n"
            "...expecting numeric constant but file ended!",
            buf2);
        exit(1);
      }
      if (strict_sscanf(line, "%d", t) != 1)
      {
        log("SYSERR: Format error in 'G' field, %s\n"
            "...expecting numeric argument\n"
            "...offending line: '%s'",
            buf2, line);
        exit(1);
      }
      GET_OBJ_PROF(obj_proto + i) = t[0];
      break;
    case 'H':
      if (!get_line(obj_f, line))
      {
        log("SYSERR: Format error in 'H' field, %s\n"
            "...expecting numeric constant but file ended!",
            buf2);
        exit(1);
      }
      if (strict_sscanf(line, "%d", t) != 1)
      {
        log("SYSERR: Format error in 'H' field, %s\n"
            "...expecting numeric argument\n"
            "...offending line: '%s'",
            buf2, line);
        exit(1);
      }
      GET_OBJ_MATERIAL(obj_proto + i) = t[0];
      break;
    case 'I':
      if (!get_line(obj_f, line))
      {
        log("SYSERR: Format error in 'I' field, %s\n"
            "...expecting numeric constant but file ended!",
            buf2);
        exit(1);
      }
      if (strict_sscanf(line, "%d", t) != 1)
      {
        log("SYSERR: Format error in 'I' field, %s\n"
            "...expecting numeric argument\n"
            "...offending line: '%s'",
            buf2, line);
        exit(1);
      }
      GET_OBJ_SIZE(obj_proto + i) = t[0];
      if (GET_OBJ_SIZE(obj_proto + i) == 0) // cheesy conversion -zusuk
        GET_OBJ_SIZE(obj_proto + i) = SIZE_MEDIUM;
      break;
    case 'J':
      if (!get_line(obj_f, line))
      {
        log("SYSERR: Format error in 'J' field, %s\n"
            "...expecting numeric constant but file ended!",
            buf2);
        exit(1);
      }
      if (strict_sscanf(line, "%d", t) != 1)
      {
        log("SYSERR: Format error in 'J' field, %s\n"
            "...expecting numeric argument\n"
            "...offending line: '%s'",
            buf2, line);
        exit(1);
      }
      (obj_proto + i)->mob_recepient = t[0];
      break;
    case 'R': /* restring identifier */
      if (!get_line(obj_f, line))
      {
        log("SYSERR: Format error in 'R' field, %s\n"
            "...expecting restring identifier but file ended!",
            buf2);
        exit(1);
      }
      (obj_proto + i)->restring_identifier = strdup(line);
      break;
    case 'K': // object activated spells
      if (!get_line(obj_f, line))
      {
        log("SYSERR: Format error in 'K' field, %s.  Expecting numeric constants, but file ended!",
            buf2);
        exit(1);
      }
      if ((retval = strict_sscanf(line, " %d %d %d %d %d ", t, t + 1, t + 2, t + 3, t + 4)) != 5)
      {
        log("SYSERR: Format error in 'K' field, %s  expecting 5 numeric args, got %d.  line: '%s'",
            buf2, retval, line);
        exit(1);
      }
      obj_proto[i].activate_spell[ACT_SPELL_LEVEL] = t[0];
      obj_proto[i].activate_spell[ACT_SPELL_SPELLNUM] = t[1];
      obj_proto[i].activate_spell[ACT_SPELL_CURRENT_USES] = t[2];
      obj_proto[i].activate_spell[ACT_SPELL_MAX_USES] = t[3];
      obj_proto[i].activate_spell[ACT_SPELL_COOLDOWN] = t[4];
      break;
    case 'P': // AFF2 flags

      break;
    case 'S': // weapon spells
      /* wpn_spells[] holds MAX_WEAPON_SPELLS entries. Without this bound a
       * prototype carrying extra S blocks writes past the end of the array. */
      if (wsplnum >= MAX_WEAPON_SPELLS)
      {
        log("SYSERR: Too many S fields (%d max), %s", MAX_WEAPON_SPELLS, buf2);
        exit(1);
      }
      if (!get_line(obj_f, line))
      {
        log("SYSERR: Gear spell slot %d, %s: missing S row", wsplnum + 1, buf2);
        exit(1);
      }
      if ((retval = strict_sscanf(line, " %d %d %d %d ", t, t + 1, t + 2, t + 3)) != 4)
      {
        log("SYSERR: Gear spell slot %d, %s: expected four integers: '%s'", wsplnum + 1, buf2,
            line);
        exit(1);
      }
      if (t[0] < 0 || t[0] > TOP_SPELL_DEFINE || t[1] < 0 || t[2] < 0 || t[2] > 100 ||
          (t[3] != 0 && t[3] != 1))
      {
        log("SYSERR: Gear spell slot %d, %s: invalid S row: '%s'", wsplnum + 1, buf2, line);
        exit(1);
      }
      if (t[0] && spell_info[t[0]].name == unused_spellname)
        log("SYSERR: Gear spell slot %d, %s: legacy unregistered spell ID %d", wsplnum + 1, buf2,
            t[0]);
      obj_proto[i].wpn_spells[wsplnum].spellnum = t[0];
      obj_proto[i].wpn_spells[wsplnum].level = t[1];
      obj_proto[i].wpn_spells[wsplnum].percent = t[2];
      obj_proto[i].wpn_spells[wsplnum].inCombat = t[3];
      wsplnum++;
      break;
    case 'T': /* DG triggers */
      dg_obj_trigger(line, &obj_proto[i], nr);
      break;
    case 'Z': /* SpecProc name for object */
      if (!get_line(obj_f, line))
      {
        log("SYSERR: Format error in 'Z' field, %s\n"
            "...expecting specproc name but file ended!",
            buf2);
        exit(1);
      }
      obj_index[i].func =
          load_world_spec_binding(&obj_index[i].spec_binding, &obj_index[i].effective_binding,
                                  SPEC_OWNER_OBJECT, (unsigned int)nr, line, "object Z field");
      break;
    case '$':
    case '#':
      top_of_objt = i;
      check_object(obj_proto + i);
      i++;
      return (line);
    default:
      log("SYSERR: Format error in (%c): %s", *line, buf2);
      exit(1);
    }
  }
}

/** Supported header forms are 4, 10, 11 and 14 fields. Keep legacy defaults,
 * but report any suffix that the selected form cannot consume. */
static bool parse_zone_header(struct zone_data *zone, char *line, const char *name, int line_num)
{
  char flags[ZN_ARRAY_MAX][READ_SIZE];
  char *remainder;
  int fields, used, end4 = 0, end10 = 0, end11 = 0, end14 = 0;
  int i;

  fields = strict_sscanf(line,
                         " %" SCN_IDX " %" SCN_IDX " %d %d%n %511s %511s %511s %511s %d %d%n"
                         " %d%n %d %d %d%n",
                         &zone->bot, &zone->top, &zone->lifespan, &zone->reset_mode, &end4,
                         flags[0], flags[1], flags[2], flags[3], &zone->min_level, &zone->max_level,
                         &end10, &zone->show_weather, &end11, &zone->region, &zone->faction,
                         &zone->city, &end14);
  if (fields < 4)
    return false;

  used = fields >= 14 ? 14 : fields >= 11 ? 11 : fields >= 10 ? 10 : 4;
  remainder = line + (used == 14 ? end14 : used == 11 ? end11 : used == 10 ? end10 : end4);
  while (isspace((unsigned char)*remainder))
    remainder++;
  if (*remainder)
    log("ZONE WARNING: Zone #%" PRI_IDX ", %s, line %d: numeric header uses %d fields; "
        "ignoring trailing data: '%s'",
        zone->number, name, line_num, used, remainder);

  for (i = 0; i < ZN_ARRAY_MAX; i++)
    zone->zone_flags[i] = used >= 10 ? (int)asciiflag_conv(flags[i]) : 0;
  if (used < 10)
  {
    zone->min_level = -1;
    zone->max_level = -1;
  }
  if (used < 11)
    zone->show_weather = 1;
  if (used < 14)
    zone->region = zone->faction = zone->city = 0;
  return true;
}

#define Z zone_table[zone]

/** Load one zone and advance the boot-time zone index; malformed input is fatal. */
static void load_zones(FILE *fl, char *zonename)
{
  static zone_rnum zone = 0;
  int cmd_no, num_of_cmds = 0, line_num = 0, tmp, error, arg_count = 0;
  const char *commands = "MOPGERDTVJIFKXC";
  char *ptr, buf[READ_SIZE], zname[READ_SIZE];
  int zone_fix = FALSE;
  char t1[80], t2[80];

  WORLD_LOADER_RESTART(zone = 0);
  strlcpy(zname, zonename, sizeof(zname));

  /* Skip first 3 lines lest we mistake the zone name for a command. */
  for (tmp = 0; tmp < 3; tmp++)
    get_line(fl, buf);

  /* Use the same command starts and terminators as the parsing pass. */
  while (get_line(fl, buf))
  {
    ptr = buf;
    while (isspace((unsigned char)*ptr))
      ptr++;
    if (*ptr == 'S' || *ptr == '$')
    {
      num_of_cmds++;
      break;
    }
    if (*ptr && strchr(commands, *ptr))
      num_of_cmds++;
  }

  if (!rewind_stream(fl))
    exit(1);

  if (num_of_cmds == 0)
  {
    log("SYSERR: %s is empty!", zname);
    exit(1);
  }
  else
    CREATE(Z.cmd, struct reset_com, num_of_cmds);

  line_num += get_line(fl, buf);
  /* vnum expansion */
  //  if (sscanf(buf, "#%hd", &Z.number) != 1) {
  if (strict_sscanf(buf, "#%" SCN_IDX, &Z.number) != 1)
  {
    log("SYSERR: Format error in %s, line %d", zname, line_num);
    exit(1);
  }

  line_num += get_line(fl, buf);
  if ((ptr = strchr(buf, '~')) != NULL) /* take off the '~' if it's there */
    *ptr = '\0';
  Z.builders = strdup(buf);

  line_num += get_line(fl, buf);
  if ((ptr = strchr(buf, '~')) != NULL) /* take off the '~' if it's there */
    *ptr = '\0';
  Z.name = strdup(buf);
  parse_at(Z.name);

  line_num += get_line(fl, buf);
  if (!parse_zone_header(&Z, buf, zname, line_num))
  {
    /* Legacy zones may omit the builder line, shifting the numeric header. */
    log("SYSERR: Format error in numeric constant line of %s, attempting to fix.", zname);
    if (!parse_zone_header(&Z, Z.name, zname, line_num - 1))
    {
      log("SYSERR: Could not fix previous error, aborting game.");
      exit(1);
    }
    free(Z.name);
    Z.name = strdup(Z.builders);
    free(Z.builders);
    Z.builders = strdup("None.");
    zone_fix = TRUE;
  }

  if (Z.bot > Z.top)
  {
    log("SYSERR: Zone %" PRI_IDX " bottom (%" PRI_IDX ") > top (%" PRI_IDX ").", Z.number, Z.bot,
        Z.top);
    exit(1);
  }

  cmd_no = 0;

  for (;;)
  {
    /* skip reading one line if we fixed above (line is correct already) */
    if (zone_fix != TRUE)
    {
      if ((tmp = get_line(fl, buf)) == 0)
      {
        log("SYSERR: Format error in %s - premature end of file", zname);
        exit(1);
      }
    }
    else
    {
      zone_fix = FALSE;
      tmp = 0;
    }

    line_num += tmp;
    ptr = buf;
    while (isspace((unsigned char)*ptr))
      ptr++;
    if (!*ptr || *ptr == '*')
      continue;
    if (*ptr != 'S' && *ptr != '$' && !strchr(commands, *ptr))
    {
      log("SYSERR: Unknown zone reset command '%c' in %s, line %d: '%s'", *ptr, zname, line_num,
          buf);
      exit(1);
    }
    if (cmd_no >= num_of_cmds)
    {
      log("SYSERR: Zone command count mismatch for %s, line %d: '%s'", zname, line_num, buf);
      exit(1);
    }
    ZCMD.command = *ptr++;

    if (ZCMD.command == 'S' || ZCMD.command == '$')
    {
      ZCMD.command = 'S';
      break;
    }
    error = 0;
    if (ZCMD.command == 'V')
    { /* a string-arg command */
      if (strict_sscanf(ptr, " %d %d %d %d %79s %79[^\f\n\r\t\v]", &tmp, &ZCMD.arg1, &ZCMD.arg2,
                        &ZCMD.arg3, t1, t2) != 6)
        error = 1;
      else
      {
        ZCMD.sarg1 = strdup(t1);
        ZCMD.sarg2 = strdup(t2);
      }
    }
    else
    {
      switch (ZCMD.command)
      {
      case 'I': /* Load random treasure on mobile */
        arg_count = strict_sscanf(ptr, " %d %d ", &tmp, &ZCMD.arg1);
        if (arg_count != 2)
          error = 1;
        break;
      case 'J':
        arg_count = strict_sscanf(ptr, " %d %d %d ", &tmp, &ZCMD.arg1, &ZCMD.arg2);
        if (arg_count == 2)
          ZCMD.arg2 = 100; /* defaults to 100%, always loads */
        else if (arg_count != 3)
          error = 1;
        break;
      case 'M':
      case 'O':
      case 'E':
      case 'P':
        arg_count = strict_sscanf(ptr, " %d %d %d %d %d ", &tmp, &ZCMD.arg1, &ZCMD.arg2, &ZCMD.arg3,
                                  &ZCMD.arg4);
        if (arg_count == 4 || ZCMD.arg4 < 0)
          ZCMD.arg4 = 100;
        else if (arg_count != 5)
          error = 1;
        break;
      case 'G':
        arg_count = strict_sscanf(ptr, " %d %d %d %d ", &tmp, &ZCMD.arg1, &ZCMD.arg2, &ZCMD.arg3);
        if (arg_count == 3 || ZCMD.arg3 < 0)
          ZCMD.arg3 = 100;
        else if (arg_count != 4)
          error = 1;
        break;
      case 'D':
      case 'T':
        if (strict_sscanf(ptr, " %d %d %d %d ", &tmp, &ZCMD.arg1, &ZCMD.arg2, &ZCMD.arg3) != 4)
          error = 1;
        break;
      case 'R':
        arg_count = strict_sscanf(ptr, " %d %d %d %d ", &tmp, &ZCMD.arg1, &ZCMD.arg2, &ZCMD.arg3);
        if (arg_count == 3 || ZCMD.arg3 < 0)
        {
          ZCMD.arg3 = 100;
          ZCMD.arg4 = 0;
        }
        else if (arg_count == 4)
          ZCMD.arg4 = 1;
        else if (arg_count != 4)
          error = 1;
        break;
      case 'F':
        arg_count = strict_sscanf(ptr, " %d %d %d %d %d ", &tmp, &ZCMD.arg1, &ZCMD.arg2, &ZCMD.arg3,
                                  &ZCMD.arg4);
        if (arg_count == 4 || ZCMD.arg4 < 0)
          ZCMD.arg4 = 100;
        else if (arg_count != 5)
          error = 1;
        break;
      case 'K':
      case 'X':
      case 'C':
        if (strict_sscanf(ptr, " %d %d %d %d %d ", &tmp, &ZCMD.arg1, &ZCMD.arg2, &ZCMD.arg3,
                          &ZCMD.arg4) != 5)
          error = 1;
        break;
      default:
        error = 1;
        break;
      }
    }

    ZCMD.if_flag = (signed char)tmp;

    if (error)
    {
      log("SYSERR: Format error in %s, line %d: '%s'", zname, line_num, buf);
      exit(1);
    }
    ZCMD.line = line_num;
    cmd_no++;
  }

  if (num_of_cmds != cmd_no + 1)
  {
    log("SYSERR: Zone command count mismatch for %s. Estimated: %d, Actual: %d", zname, num_of_cmds,
        cmd_no + 1);
    exit(1);
  }

  top_of_zone_table = zone++;
}
#undef Z

#ifdef LUMINARI_CUTEST
/** Exercise the production loader, including its fatal errors and retained index. */
void test_load_zones(FILE *fl, char *zonename)
{
  load_zones(fl, zonename);
}
#endif

static void get_one_line(FILE *fl, char *buf)
{
  if (fgets(buf, READ_SIZE, fl) == NULL)
  {
    log("SYSERR: error reading help file: not terminated with $?");
    exit(1);
  }

  buf[strlen(buf) - 1] = '\0'; /* take off the trailing \n */
}

/* Legacy file-based help system removed - all help is now managed via MySQL database.
 * The help_entries and help_keywords tables provide all help functionality.
 * Help entries are managed through the hedit OLC command.
 * This change improves security, performance, and maintainability. */

void free_help_table(void)
{
  int i;

  if (help_table == NULL)
    return;

  for (i = 0; i < top_of_helpt; i++)
  {
    free(help_table[i].keywords);
    if (help_table[i].duplicate == 0)
      free(help_table[i].entry);
  }

  free(help_table);
  help_table = NULL;
  top_of_helpt = 0;
}

void load_help(FILE *fl, char *name)
{
  char key[READ_SIZE + 1], next_key[READ_SIZE + 1], entry[32384];
  size_t entrylen;
  char line[READ_SIZE + 1], hname[READ_SIZE + 1], *scan;
  struct help_index_element el;

  /* IMPORTANT: This function loads help from file (help.hlp) into memory.
   * The help system currently operates in DUAL MODE:
   * 1. File-based help loaded here at boot time (for backward compatibility)
   * 2. Database-based help accessed via search_help() in help.c
   *
   * TODO: Future migration task - import all help.hlp content to database
   * and then disable this file loading. See HELP_TODO.md for details.
   */

  strlcpy(hname, name, sizeof(hname));

  get_one_line(fl, key);
  while (*key != '$')
  {
    strlcat(key, "\r\n", sizeof(key)); /* strcat: OK (READ_SIZE - "\n"  "\r\n" == READ_SIZE  1) */
    entrylen = strlcpy(entry, key, sizeof(entry));

    /* Read in the corresponding help entry. */
    get_one_line(fl, line);
    while (*line != '#' && entrylen < sizeof(entry) - 1)
    {
      entrylen += strlcpy(entry + entrylen, line, sizeof(entry) - entrylen);

      if (entrylen + 2 < sizeof(entry) - 1)
      {
        strlcpy(entry + entrylen, "\r\n", sizeof(entry) - entrylen);
        entrylen += 2;
      }
      get_one_line(fl, line);
    }

    if (entrylen >= sizeof(entry) - 1)
    {
      int keysize;
      const char *truncmsg = "\r\n*TRUNCATED*\r\n";
      size_t tail = sizeof(entry) - strlen(truncmsg) - 1;

      strlcpy(entry + tail, truncmsg, sizeof(entry) - tail);

      keysize = (int)(strlen(key) - 2);
      log("SYSERR: Help entry exceeded buffer space: %.*s", keysize, key);

      /* If we ran out of buffer space, eat the rest of the entry. */
      while (*line != '#')
        get_one_line(fl, line);
    }

    if (*line == '#')
    {
      if (strict_sscanf(line, "#%d", &el.min_level) != 1)
      {
        log("SYSERR: Help entry does not have a min level. %s", key);
        el.min_level = 0;
      }
    }

    el.duplicate = 0;
    el.entry = strdup(entry);
    parse_at(el.entry);
    scan = one_word(key, next_key);

    while (*next_key)
    {
      el.keywords = strdup(next_key);
      help_table[top_of_helpt++] = el;
      el.duplicate++;
      scan = one_word(scan, next_key);
    }
    get_one_line(fl, key);
  }
}

/* Help sorting function for file-based help entries
 * Still needed while we support dual-mode (file + database) help system
 */
static int help_sort(const void *a, const void *b)
{
  const struct help_index_element *a1, *b1;

  a1 = (const struct help_index_element *)a;
  b1 = (const struct help_index_element *)b;

  return (str_cmp(a1->keywords, b1->keywords));
}

int vnum_mobile(char *searchname, struct char_data *ch)
{
  mob_rnum nr;
  int found = 0;

  for (nr = 0; nr <= top_of_mobt; nr++)
    if (isname(searchname, mob_proto[nr].player.name))
      send_to_char(ch, "%3d. [%5" PRI_IDX "] %-40s %s\r\n", ++found, mob_index[nr].vnum,
                   mob_proto[nr].player.short_descr, mob_proto[nr].proto_script ? "[TRIG]" : "");

  return (found);
}

int vnum_object(char *searchname, struct char_data *ch)
{
  obj_rnum nr;
  int found = 0;

  for (nr = 0; nr <= top_of_objt; nr++)
    if (isname(searchname, obj_proto[nr].name))
      send_to_char(ch, "%3d. [%5" PRI_IDX "] %-40s %s\r\n", ++found, obj_index[nr].vnum,
                   obj_proto[nr].short_description, obj_proto[nr].proto_script ? "[TRIG]" : "");

  return (found);
}

int vnum_room(char *searchname, struct char_data *ch)
{
  room_rnum nr;
  int found = 0;

  for (nr = 0; nr <= top_of_world; nr++)
    if (isname(searchname, world[nr].name))
      send_to_char(ch, "%3d. [%5" PRI_IDX "] %-40s %s\r\n", ++found, world[nr].number,
                   world[nr].name, world[nr].proto_script ? "[TRIG]" : "");
  return (found);
}

int vnum_trig(char *searchname, struct char_data *ch)
{
  int nr, found = 0;
  for (nr = 0; nr < top_of_trigt; nr++)
    if (isname(searchname, trig_index[nr]->proto->name))
      send_to_char(ch, "%3d. [%5" PRI_IDX "] %-40s\r\n", ++found, trig_index[nr]->vnum,
                   trig_index[nr]->proto->name);
  return (found);
}

/* create a character, and add it to the char list */
struct char_data *create_char(void)
{
  struct char_data *ch;

  CREATE(ch, struct char_data, 1);
  clear_char(ch);

  new_mobile_data(ch);
  /* Allocate mobile event list */
  // ch->events = create_list();

  ch->next = character_list;
  character_list = ch;
  affected_registry_attach(ch);
  point_update_character_sync(ch);

  GET_ID(ch) = 0;

  return (ch);
}

void new_mobile_data(struct char_data *ch)
{
  ch->events = NULL;
  ch->group = NULL;

  /* Set up the action queues. */
  GET_QUEUE(ch) = create_action_queue();
  GET_ATTACK_QUEUE(ch) = create_attack_queue();
}

/* create a new mobile from a prototype */
struct char_data *read_mobile(mob_vnum nr, int type) /* and mob_rnum */
{
  mob_rnum i;
  struct char_data *mob;
  zone_rnum origin_zone;
  enum perf_entity_reason reason;
  bool invalid_index;

  if (mob_proto == NULL || mob_index == NULL || top_of_mobt == NOBODY)
  {
    log("SYSERR: Cannot create a mobile before prototypes are available");
    return NULL;
  }
  if (type == VIRTUAL)
  {
    if ((i = real_mobile(nr)) == NOBODY)
    {
      log("MOB ERROR: Mobile vnum #%" PRI_IDX " doesn't exist in the world files!", nr);
      log("MOB FIX: Create this mobile with 'medit %" PRI_IDX
          "', OR remove references to it from zone "
          "commands",
          nr);
      log("MOB NOTE: Use 'vnum mob <keyword>' to search for existing mobs, 'mlist' to see zone "
          "mobs");
      return (NULL);
    }
  }
  else
    i = nr;

  invalid_index = i == NOBODY || i > top_of_mobt;
#if !CIRCLE_UNSIGNED_INDEX
  invalid_index = invalid_index || i < 0;
#endif
  if (invalid_index)
  {
    log("SYSERR: Cannot create mobile with invalid real index %" PRI_IDX, i);
    return NULL;
  }
  CREATE(mob, struct char_data, 1);
  clear_char(mob);

  *mob = mob_proto[i];
  mob->pet_data_id = 0;
  mob->combat_turn_serial = 0U;
  mob->bleeding_critical_event = EVENT_RUNTIME_HANDLE_NONE;
  mob->phenomenon_interest_event = EVENT_RUNTIME_HANDLE_NONE;
  mob->phenomenon_interest_id = 0U;
  mob->bleeding_critical_due = 0U;
  mob->bleeding_critical_turn = 0U;
  mob->bleeding_critical_version = 0U;
  mob->bleeding_critical_pulses = 0;
  mob->defensive_casting_event = EVENT_RUNTIME_HANDLE_NONE;
  mob->defensive_casting_due = 0U;
  mob->defensive_casting_turn = 0U;
  mob->next = character_list;
  character_list = mob;
  affected_registry_attach(mob);
  point_update_character_sync(mob);

  new_mobile_data(mob);
  /* Allocate mobile event list */
  // mob->events = create_list();

  /* the very old, and really should be replaced system is as such for max-hp of mobiles:
    max-hp = <mobile hp> dice <mobile psp> + <mobile moves>
    AKA:  xDy + z
      this is triggered by when you see the current max-hit is zero (0) -zusuk  */
  if (!GET_MAX_HIT(mob))
  {
    GET_MAX_HIT(mob) = dice(GET_HIT(mob), GET_PSP(mob)) + GET_MOVE(mob);
  }
  else
    GET_MAX_HIT(mob) = rand_number(GET_HIT(mob), GET_PSP(mob));

  /* powerful being bump! -zusuk */
  if (IS_POWERFUL_BEING(mob))
  {
    GET_MAX_HIT(mob) += 500;

    if (GET_LEVEL(mob) > 30)
      GET_MAX_HIT(mob) = (int)(GET_MAX_HIT(mob) + GET_MAX_HIT(mob) * 0.1);
    if (GET_LEVEL(mob) > 31)
      GET_MAX_HIT(mob) = (int)(GET_MAX_HIT(mob) + GET_MAX_HIT(mob) * 0.1);
    if (GET_LEVEL(mob) > 32)
      GET_MAX_HIT(mob) = (int)(GET_MAX_HIT(mob) + GET_MAX_HIT(mob) * 0.1);
    if (GET_LEVEL(mob) > 33)
      GET_MAX_HIT(mob) = (int)(GET_MAX_HIT(mob) + GET_MAX_HIT(mob) * 0.1);
  }

  GET_REAL_MAX_HIT(mob) = GET_MAX_HIT(mob);

  if (GET_SPELL_RES(mob) < 0)
    GET_SPELL_RES(mob) = 0;

  GET_HIT(mob) = GET_MAX_HIT(mob);
  GET_PSP(mob) = GET_REAL_MAX_PSP(mob) = GET_MAX_PSP(mob);
  GET_MOVE(mob) = GET_REAL_MAX_MOVE(mob) = GET_MAX_MOVE(mob);

  /* pos_fighting is deprecated */
  if (GET_DEFAULT_POS(mob) == POS_FIGHTING)
    GET_DEFAULT_POS(mob) = POS_STANDING;
  if (GET_POS(mob) == POS_FIGHTING)
    GET_POS(mob) = POS_STANDING;

  mob->player.time.birth = time(0);
  mob->player.time.played = 0;
  mob->player.time.logon = time(0);

  mob_index[i].number++;

  GET_ID(mob) = 0;

  copy_proto_script(mob_proto[i].proto_script, &mob->proto_script);
  assign_mob_triggers(mob);

  if (GET_RACE(mob) < 0 || GET_RACE(mob) >= NUM_RACE_TYPES)
    GET_REAL_RACE(mob) = 0;

  if (GET_CLASS(mob) < 0 || GET_CLASS(mob) >= NUM_CLASSES)
    GET_CLASS(mob) = CLASS_WARRIOR;

  if (GET_SIZE(mob) < 0 || GET_SIZE(mob) >= NUM_SIZES)
    GET_REAL_SIZE(mob) = SIZE_MEDIUM;

  //  this line of code can be used to randomize the classes of the world
  //  for testing purposes - zusuk
  //  GET_CLASS(mob) = rand_number(0, NUM_CLASSES - 1);


  if (MOB_FLAGGED(mob, MOB_MOUNTABLE))
    GET_REAL_MAX_MOVE(mob) = 2000 + (GET_LEVEL(mob) * 200);

  /* Apply mob stat modifiers based on class category */
  apply_mob_stat_modifiers(mob);

  /* Initialize spell slots for mobs using spell slot system */
  init_mob_spell_slots(mob);

  /* Initialize known spell slots for mobs */
  init_known_spell_slots(mob);

  reason = PERF_entity_current_reason();
  origin_zone = real_zone_by_thing(GET_MOB_VNUM(mob));
  mob->perf_origin_zone_vnum = origin_zone != NOWHERE ? zone_table[origin_zone].number : NOWHERE;
  mob->perf_create_reason = (unsigned char)reason;
  PERF_note_mobile_created(GET_MOB_VNUM(mob), mob->perf_origin_zone_vnum, reason);

  return (mob);
}

struct char_data *read_mobile_reason(mob_vnum nr, int type, enum perf_entity_reason reason)
{
  enum perf_entity_reason previous_reason;
  struct char_data *mob;

  previous_reason = PERF_entity_scope_set(reason);
  mob = read_mobile(nr, type);
  PERF_entity_scope_restore(previous_reason);
  return mob;
}

/* create an object, and add it to the object list */
struct obj_data *create_obj(void)
{
  struct obj_data *obj;
  enum perf_entity_reason reason;

  CREATE(obj, struct obj_data, 1);
  clear_object(obj);
  obj->next = object_list;
  object_list = obj;
  obj->object_list_member = true;

  obj->events = NULL;
  obj->special_abilities = NULL; /* Ornir 19/08/2013 */

  GET_ID(obj) = 0;

  reason = PERF_entity_current_reason();
  obj->perf_origin_zone_vnum = NOWHERE;
  obj->perf_create_reason = (unsigned char)reason;
  PERF_note_object_created(NOTHING, NOWHERE, reason);

  return (obj);
}

void autoproc_registry_sync(struct obj_data *obj)
{
  bool eligible;

  if (obj == NULL)
    return;
  eligible = OBJ_FLAGGED(obj, ITEM_AUTOPROC);
  if (eligible && !obj->autoproc_registered)
  {
    obj->autoproc_prev = NULL;
    obj->autoproc_next = autoproc_object_list;
    if (autoproc_object_list != NULL)
      autoproc_object_list->autoproc_prev = obj;
    autoproc_object_list = obj;
    obj->autoproc_registered = true;
    autoproc_object_count++;
    periodic_autoproc_sync(obj);
  }
  else if (eligible)
    periodic_autoproc_sync(obj);
  else if (!eligible && obj->autoproc_registered)
  {
    autoproc_registry_remove(obj);
  }
}

void autoproc_registry_remove(struct obj_data *obj)
{
  periodic_autoproc_forget(obj);
  if (obj == NULL || !obj->autoproc_registered)
    return;

  if (autoproc_iteration_active && autoproc_iteration_next == obj)
    autoproc_iteration_next = obj->autoproc_next;
  if (obj->autoproc_prev != NULL)
    obj->autoproc_prev->autoproc_next = obj->autoproc_next;
  else
    autoproc_object_list = obj->autoproc_next;
  if (obj->autoproc_next != NULL)
    obj->autoproc_next->autoproc_prev = obj->autoproc_prev;
  obj->autoproc_next = NULL;
  obj->autoproc_prev = NULL;
  obj->autoproc_registered = false;
  if (autoproc_object_count > 0)
    autoproc_object_count--;
}

struct obj_data *autoproc_registry_iteration_begin(void)
{
  if (autoproc_iteration_active)
  {
    log("SYSERR: Nested ITEM_AUTOPROC registry iteration rejected.");
    return NULL;
  }
  autoproc_iteration_active = true;
  autoproc_iteration_next = autoproc_object_list;
  return autoproc_registry_iteration_next();
}

struct obj_data *autoproc_registry_iteration_next(void)
{
  struct obj_data *obj;

  if (!autoproc_iteration_active)
    return NULL;
  obj = autoproc_iteration_next;
  if (obj != NULL)
    autoproc_iteration_next = obj->autoproc_next;
  return obj;
}

void autoproc_registry_iteration_end(void)
{
  autoproc_iteration_next = NULL;
  autoproc_iteration_active = false;
}

size_t autoproc_registry_count(void)
{
  return autoproc_object_count;
}

size_t autoproc_registry_validate(void)
{
  struct obj_data *obj;
  size_t expected;
  size_t actual;

  expected = 0;
  for (obj = object_list; obj != NULL; obj = obj->next)
    if (OBJ_FLAGGED(obj, ITEM_AUTOPROC))
      expected++;
  actual = 0;
  for (obj = autoproc_object_list; obj != NULL; obj = obj->autoproc_next)
    actual++;
  if (expected == actual && actual == autoproc_object_count)
    return 0;
  return expected > actual ? expected - actual : actual - expected;
}

#ifdef LUMINARI_CUTEST
void autoproc_registry_reset_for_test(void)
{
  struct obj_data *obj;
  struct obj_data *next;

  for (obj = autoproc_object_list; obj != NULL; obj = next)
  {
    next = obj->autoproc_next;
    periodic_autoproc_forget(obj);
    obj->autoproc_next = NULL;
    obj->autoproc_prev = NULL;
    obj->autoproc_registered = false;
  }
  autoproc_object_list = NULL;
  autoproc_iteration_next = NULL;
  autoproc_object_count = 0;
  autoproc_iteration_active = false;
}
#endif

/* Hash table functions for fast object rnum lookups */

/* Initialize the object rnum hash table */
void init_obj_rnum_hash(void)
{
  int i;

  for (i = 0; i < OBJ_RNUM_HASH_SIZE; i++)
  {
    obj_rnum_hash[i].objs = NULL;
  }
}

/* Get hash bucket for an object rnum */
static int obj_rnum_hash_key(obj_rnum rnum)
{
  /* Simple modulo hash function */
  if (rnum == NOTHING)
    return 0;
  return (rnum % OBJ_RNUM_HASH_SIZE);
}

/* Add an object to the rnum hash table */
void add_obj_to_rnum_hash(struct obj_data *obj)
{
  int hash_key;

  if (!obj || obj->item_number == NOTHING)
    return;

  hash_key = obj_rnum_hash_key(obj->item_number);

  /* Add to the front of the linked list in this bucket */
  obj->next_in_hash = obj_rnum_hash[hash_key].objs;
  obj->prev_in_hash = NULL;

  if (obj_rnum_hash[hash_key].objs)
    obj_rnum_hash[hash_key].objs->prev_in_hash = obj;

  obj_rnum_hash[hash_key].objs = obj;
}

/* Remove an object from the rnum hash table */
void remove_obj_from_rnum_hash(struct obj_data *obj)
{
  int hash_key;

  if (!obj || obj->item_number == NOTHING)
    return;

  hash_key = obj_rnum_hash_key(obj->item_number);

  /* Update the linked list pointers. An object given an rnum without
   * read_object() is on no chain, and a chain it does not head stays. */
  if (obj->prev_in_hash)
    obj->prev_in_hash->next_in_hash = obj->next_in_hash;
  else if (obj_rnum_hash[hash_key].objs == obj)
    obj_rnum_hash[hash_key].objs = obj->next_in_hash;

  if (obj->next_in_hash)
    obj->next_in_hash->prev_in_hash = obj->prev_in_hash;

  obj->next_in_hash = NULL;
  obj->prev_in_hash = NULL;
}

/* An object written from its prototype shares the prototype's arcane mark,
 * restring identifier, spellbook and special abilities. Give it copies of its
 * own: free_obj() frees each with the object. */
void give_obj_own_copies(struct obj_data *obj, const struct obj_data *proto)
{
  struct obj_special_ability *proto_specab, *specab_list;
  int j;

  if (proto->arcane_mark)
    obj->arcane_mark = strdup(proto->arcane_mark);

  if (proto->restring_identifier)
    obj->restring_identifier = strdup(proto->restring_identifier);

  /* Copy the spellbook information - Uses pointer math to access and array...*/
  if (proto->sbinfo)
  {
    CREATE(obj->sbinfo, struct obj_spellbook_spell, SPELLBOOK_SIZE);
    memset((char *)obj->sbinfo, 0, SPELLBOOK_SIZE * sizeof(struct obj_spellbook_spell));
    for (j = 0; j < SPELLBOOK_SIZE; j++)
    {
      obj->sbinfo[j].spellname = proto->sbinfo[j].spellname;
      obj->sbinfo[j].pages = proto->sbinfo[j].pages;
    }
  }

  obj->special_abilities = NULL;

  /* Copy the special ability information. */
  for (proto_specab = proto->special_abilities; proto_specab != NULL;
       proto_specab = proto_specab->next)
  {
    CREATE(specab_list, struct obj_special_ability, 1);
    /* Populate the node. */
    *specab_list = *proto_specab;

    /* Copy the command word (pointer, not copied above. */
    if (proto_specab->command_word != NULL)
      specab_list->command_word = strdup(proto_specab->command_word);

    /* Put the new node on the list. */
    specab_list->next = obj->special_abilities;
    obj->special_abilities = specab_list;
  }
}

/* create a new object from a prototype */
struct obj_data *read_object(obj_vnum nr, int type) /* and obj_rnum */
{
  struct obj_data *obj;
  int j;
  obj_rnum i = type == VIRTUAL ? real_object(nr) : nr;
  zone_rnum origin_zone;
  enum perf_entity_reason reason;

  if (i == NOTHING || i > top_of_objt)
  {
    log("OBJECT ERROR: Object vnum #%" PRI_IDX " doesn't exist or isn't loaded!", nr);
    log("OBJECT CONTEXT: During boot this can mean: wrong VIRTUAL/REAL flag, disabled zone, or "
        "loading order issue");
    log("OBJECT FIX: Create this object with 'oedit %" PRI_IDX
        "', OR fix the code calling read_object()",
        nr);
    log("OBJECT NOTE: Common sources: weighted bonuses calc, treasure tables, zone commands, mob "
        "equipment, special procs");
    log("OBJECT HELP: Use 'vnum obj <keyword>' to search, 'olist' for zone objects, check zone "
        "index files");
    return (NULL);
  }

  CREATE(obj, struct obj_data, 1);
  clear_object(obj);
  *obj = obj_proto[i];
  obj->next = object_list;
  object_list = obj;
  obj->object_list_member = true;

  obj->events = NULL;

  /* Add object to rnum hash table for fast lookups */
  add_obj_to_rnum_hash(obj);

  obj_index[i].number++;

  GET_ID(obj) = 0;

  give_obj_own_copies(obj, &obj_proto[i]);

  /* going to put some caps here -zusuk */
  /* weapons, max_weapon_x is defined in oasis.h */
  if (GET_OBJ_TYPE(obj) == ITEM_WEAPON)
  {
    GET_OBJ_VAL(obj, 1) = MIN(MAX_WEAPON_NDICE, GET_OBJ_VAL(obj, 1));
    GET_OBJ_VAL(obj, 2) = MIN(MAX_WEAPON_SDICE, GET_OBJ_VAL(obj, 2));
  }
  /* no longer allowing untyped gear affection -zusuk */
  for (j = 0; j < MAX_OBJ_AFFECT; j++)
  {
    if (obj->affected[j].modifier)
    {
      if (obj->affected[j].bonus_type == BONUS_TYPE_UNDEFINED)
      {
        obj->affected[j].bonus_type = BONUS_TYPE_ENHANCEMENT;
      }
    }
  }
  /* item cost cap */
  // GET_OBJ_COST(obj) = MIN(MAX(GET_OBJ_LEVEL(obj), 1) * 100, GET_OBJ_COST(obj));

  /* conversion for instrument system for bards */
  if (GET_OBJ_TYPE(obj) == ITEM_INSTRUMENT)
  {
    SET_BIT_AR(GET_OBJ_WEAR(obj), ITEM_WEAR_INSTRUMENT);
  }

  copy_proto_script(obj_proto[i].proto_script, &obj->proto_script);
  assign_obj_triggers(obj);

  if (OBJ_FLAGGED(obj, ITEM_SET_STATS_AT_LOAD))
  {
    int cost = GET_OBJ_COST(obj);
    int enhancement_bonus = GET_ENHANCEMENT_BONUS(obj);
    if (GET_OBJ_TYPE(obj) == ITEM_WEAPON)
    {
      set_weapon_object(obj, GET_OBJ_VAL(obj, 0));
      GET_OBJ_COST(obj) = cost;
    }
    else if (GET_OBJ_TYPE(obj) == ITEM_ARMOR)
    {
      set_armor_object(obj, GET_OBJ_VAL(obj, 1));
      GET_OBJ_COST(obj) = cost;
    }
    GET_OBJ_VAL(obj, 4) = enhancement_bonus;
    if (cost <= 100)
    {
      GET_OBJ_VAL(obj, 4) = 0;
    }

    if (GET_OBJ_LEVEL(obj) < 1)
      GET_OBJ_LEVEL(obj) = 1;
    if (GET_OBJ_LEVEL(obj) > 30)
      GET_OBJ_LEVEL(obj) = 30;

    // if (obj->activate_spell[ACT_SPELL_SPELLNUM] > 0)
    // {
    //   obj->activate_spell[ACT_SPELL_CURRENT_USES] = obj->activate_spell[ACT_SPELL_MAX_USES];
    // }

    // REMOVE_BIT_AR(GET_OBJ_EXTRA(obj), ITEM_SET_STATS_AT_LOAD);
  }

  reason = PERF_entity_current_reason();
  origin_zone = real_zone_by_thing(GET_OBJ_VNUM(obj));
  obj->perf_origin_zone_vnum = origin_zone != NOWHERE ? zone_table[origin_zone].number : NOWHERE;
  obj->perf_create_reason = (unsigned char)reason;
  PERF_note_object_created(GET_OBJ_VNUM(obj), obj->perf_origin_zone_vnum, reason);
  autoproc_registry_sync(obj);
  point_update_object_sync(obj);

  return (obj);
}

struct obj_data *read_object_reason(obj_vnum nr, int type, enum perf_entity_reason reason)
{
  enum perf_entity_reason previous_reason;
  struct obj_data *obj;

  previous_reason = PERF_entity_scope_set(reason);
  obj = read_object(nr, type);
  PERF_entity_scope_restore(previous_reason);
  return obj;
}

#define ZO_DEAD 999

/* update zone ages, queue for reset if necessary, and dequeue when possible */
void zone_update(void)
{
  zone_rnum i;
  struct reset_q_element *update_u, *temp;
  static int timer = 0;

  /* jelson 10/22/92 */
  if (((++timer * PULSE_ZONE) / PASSES_PER_SEC) >= 60)
  {
    /* one minute has passed NOT accurate unless PULSE_ZONE is a multiple of
     * PASSES_PER_SEC or a factor of 60 */

    timer = 0;

    /* since one minute has passed, increment zone ages */
    for (i = 0; i <= top_of_zone_table; i++)
    {
      if (zone_table[i].age < zone_table[i].lifespan && zone_table[i].reset_mode)
        (zone_table[i].age)++;

      if (zone_table[i].age >= zone_table[i].lifespan && zone_table[i].age < ZO_DEAD &&
          zone_table[i].reset_mode)
      {
        /* enqueue zone */

        CREATE(update_u, struct reset_q_element, 1);

        update_u->zone_to_reset = i;
        update_u->next = 0;

        if (!reset_q.head)
          reset_q.head = reset_q.tail = update_u;
        else
        {
          reset_q.tail->next = update_u;
          reset_q.tail = update_u;
        }

        zone_table[i].age = ZO_DEAD;
      }
    }
  } /* end - one minute has passed */

  /* Dequeue zones (if possible) and reset. This code is executed every x
   * seconds (i.e. PULSE_ZONE). */
  for (update_u = reset_q.head; update_u; update_u = update_u->next)
    if (zone_table[update_u->zone_to_reset].reset_mode == 2 || is_empty(update_u->zone_to_reset))
    {
      reset_zone(update_u->zone_to_reset);
      mudlog(CMP, LVL_IMPL, FALSE, "\tnAuto zone reset: %s (Zone %" PRI_IDX ")",
             zone_table[update_u->zone_to_reset].name, zone_table[update_u->zone_to_reset].number);
      /* dequeue */
      if (update_u == reset_q.head)
        reset_q.head = reset_q.head->next;
      else
      {
        for (temp = reset_q.head; temp->next != update_u; temp = temp->next)
          ;

        if (!update_u->next)
          reset_q.tail = temp;

        temp->next = update_u->next;
      }

      free(update_u);
      break;
    }
}

static int check_max_existing(mob_rnum mob_num, int max, room_rnum room)
{
  struct char_data *temp_mob = NULL;
  char buf[MAX_STRING_LENGTH] = {'\0'};
  int count = 0;

  *buf = '\0';
  if ((room == NOWHERE) && (max < 0))
  {
    log("Illegal room for check_max_existing() in room.");
    return FALSE;
  }

  if (max == 0 && boot_time <= 1 && mob_index[mob_num].number == 0)
    return TRUE;

  if (max > 0)
  {
    if (mob_index[mob_num].number < max)
      return TRUE;
  }
  else
  {
    for (temp_mob = world[room].people; temp_mob; temp_mob = temp_mob->next_in_room)
      if (GET_MOB_RNUM(temp_mob) == mob_num)
        count++;

    if (count < abs(max))
      return TRUE;
  }

  // if we got here, then return FALSE
  return FALSE;
}

bool rol_reset_calendar_matches_at(int hour, int day, int weekday, int month, int current_hour,
                                   int current_day, int current_month)
{
  int current_weekday;

  current_weekday = ((35 * current_month) + current_day + 1) % 7;
  if (hour > -1 && current_hour != hour)
    return FALSE;
  if (day && current_day + 1 != day)
    return FALSE;
  if (weekday && current_weekday + 1 != weekday)
    return FALSE;
  if (month && current_month + 1 != month)
    return FALSE;
  return TRUE;
}

bitvector_t rol_reset_legacy_door_flags(bitvector_t flags, int state)
{
  REMOVE_BIT(flags, EX_CLOSED | EX_LOCKED | EX_LOCKED_EASY | EX_LOCKED_MEDIUM | EX_LOCKED_HARD |
                        EX_HIDDEN | EX_HIDDEN_EASY | EX_HIDDEN_MEDIUM | EX_HIDDEN_HARD |
                        EX_BLOCKED);
  switch (state & 0x03)
  {
  case 0:
    break;
  case 1:
    SET_BIT(flags, EX_CLOSED);
    break;
  case 2:
  case 3:
    SET_BIT(flags, EX_CLOSED | EX_LOCKED_EASY);
    break;
  default:
    break;
  }
  if (state & 0x04)
    SET_BIT(flags, EX_HIDDEN | EX_HIDDEN_EASY);
  if (state & 0x08)
    SET_BIT(flags, EX_BLOCKED);
  return flags;
}

bool rol_reset_command_ready(bool source_compat, char command, bool dependency_result,
                             bool last_mob_load)
{
  if (source_compat && (command == 'E' || command == 'G'))
    return last_mob_load;
  return dependency_result;
}

static bool rol_reset_calendar_matches(int hour, int day, int weekday, int month)
{
  return rol_reset_calendar_matches_at(hour, day, weekday, month, time_info.hours, time_info.day,
                                       time_info.month);
}

static bool rol_reset_follow(int mode, room_rnum room, mob_rnum leader_num, mob_rnum follower_num)
{
  struct char_data *current, *leader = NULL, *follower = NULL;
  bool changed = FALSE;

  if (room == NOWHERE || room > top_of_world || leader_num == NOBODY || follower_num == NOBODY)
    return FALSE;

  if (mode == 0)
  {
    for (current = world[room].people; current; current = current->next_in_room)
    {
      if (!leader && IS_NPC(current) && GET_MOB_RNUM(current) == leader_num)
        leader = current;
      if (!follower && IS_NPC(current) && GET_MOB_RNUM(current) == follower_num &&
          current != leader && !current->master)
        follower = current;
    }
  }
  else if (mode == 1 || mode == 3)
  {
    for (current = world[room].people; current; current = current->next_in_room)
    {
      if (!leader && IS_NPC(current) && GET_MOB_RNUM(current) == leader_num &&
          !current->followers && !current->master)
        leader = current;
      if (!follower && IS_NPC(current) && GET_MOB_RNUM(current) == follower_num &&
          current != leader && !current->followers && !current->master)
        follower = current;
    }
  }
  else if (mode == 2)
  {
    for (current = world[room].people; current; current = current->next_in_room)
    {
      if (!IS_NPC(current) || GET_MOB_RNUM(current) != leader_num)
        continue;
      if (!leader || (!leader->followers && current->followers))
        leader = current;
    }
    if (!leader)
      return FALSE;
    for (current = world[room].people; current; current = current->next_in_room)
    {
      if (current == leader || !IS_NPC(current) || GET_MOB_RNUM(current) != follower_num ||
          current->master)
        continue;
      add_follower(current, leader);
      changed = TRUE;
    }
    return changed;
  }
  else
    return FALSE;

  if (!leader || !follower)
    return FALSE;
  add_follower(follower, leader);
  if (mode == 3 && !RIDING(leader) && !RIDDEN_BY(follower))
    mount_char(leader, follower);
  return TRUE;
}

static bool rol_reset_remove_mobile(room_rnum room, mob_rnum mob_num, bool combat_guard)
{
  struct char_data *mobile, *next_mobile;
  int remaining;
  bool removed = FALSE;

  if (mob_num == NOBODY || mob_num > top_of_mobt)
    return FALSE;
  if (room == NOWHERE)
  {
    /* A global removal still succeeds when its prototype has no live instances. */
    remaining = mob_index[mob_num].number;
    if (remaining == 0)
      return TRUE;
    for (mobile = character_list; mobile; mobile = next_mobile)
    {
      next_mobile = mobile->next;
      if (!IS_NPC(mobile) || GET_MOB_RNUM(mobile) != mob_num)
        continue;
      if (!MOB_FLAGGED(mobile, MOB_NOTDEADYET) && !(combat_guard && FIGHTING(mobile)))
        extract_char(mobile);
      /* Pending and combat-guarded instances still contribute to the prototype count.
       * Once all are visited, no later character can match this removal. */
      if (--remaining == 0)
        break;
    }
    /* The source global-removal command succeeds even when no instance exists. */
    return TRUE;
  }
  if (room > top_of_world)
    return FALSE;
  for (mobile = world[room].people; mobile; mobile = mobile->next_in_room)
  {
    if (!IS_NPC(mobile) || MOB_FLAGGED(mobile, MOB_NOTDEADYET) || GET_MOB_RNUM(mobile) != mob_num ||
        (combat_guard && FIGHTING(mobile)))
      continue;
    extract_char(mobile);
    removed = TRUE;
    break;
  }
  return removed;
}

#ifdef LUMINARI_CUTEST
bool test_rol_reset_remove_mobile(room_rnum room, mob_rnum mob_num, bool combat_guard)
{
  return rol_reset_remove_mobile(room, mob_num, combat_guard);
}
#endif

static void rol_reset_legacy_door(room_rnum room, int direction, int state)
{
  struct door_state_operation operation;

  if (room == NOWHERE || room > top_of_world || direction < 0 || direction >= DIR_COUNT ||
      !world[room].dir_option[direction])
    return;
  door_state_begin(&operation, room, direction, false, DOMAIN_DOOR_RESET);
  door_state_apply(
      &operation, ~0,
      (int)rol_reset_legacy_door_flags(world[room].dir_option[direction]->exit_info, state));
  if (state & 0x10)
    rol_exit_trap_rearm(room, direction);
  door_state_finish(&operation);
}

static void log_zone_error(zone_rnum zone, int cmd_no, const char *message)
{
  char cmd_explain[256];

  /* Explain what each command type does */
  switch (ZCMD.command)
  {
  case 'M':
    snprintf(cmd_explain, sizeof(cmd_explain), "M = Load Mobile/NPC");
    break;
  case 'O':
    snprintf(cmd_explain, sizeof(cmd_explain), "O = Load Object in room");
    break;
  case 'P':
    snprintf(cmd_explain, sizeof(cmd_explain), "P = Put object inside container");
    break;
  case 'G':
    snprintf(cmd_explain, sizeof(cmd_explain), "G = Give object to mobile");
    break;
  case 'E':
    snprintf(cmd_explain, sizeof(cmd_explain), "E = Equip object on mobile");
    break;
  case 'D':
    snprintf(cmd_explain, sizeof(cmd_explain), "D = Set door state");
    break;
  case 'K':
    snprintf(cmd_explain, sizeof(cmd_explain), "K = Set legacy door bitmask");
    break;
  case 'F':
    snprintf(cmd_explain, sizeof(cmd_explain), "F = Establish mobile followers");
    break;
  case 'X':
    snprintf(cmd_explain, sizeof(cmd_explain), "X = Remove mobile instances");
    break;
  case 'C':
    snprintf(cmd_explain, sizeof(cmd_explain), "C = Test calendar predicate");
    break;
  case 'T':
    snprintf(cmd_explain, sizeof(cmd_explain), "T = Attach trigger");
    break;
  case 'V':
    snprintf(cmd_explain, sizeof(cmd_explain), "V = Set variable");
    break;
  case 'L':
    snprintf(cmd_explain, sizeof(cmd_explain), "L = Load treasure in container");
    break;
  default:
    snprintf(cmd_explain, sizeof(cmd_explain), "%c = Unknown command", ZCMD.command);
    break;
  }

  mudlog(CMP, LVL_STAFF, TRUE, "ZONE ERROR: Zone #%" PRI_IDX ", Line %d: %s",
         zone_table[zone].number, ZCMD.line, message);
  mudlog(CMP, LVL_STAFF, TRUE, "ZONE INFO: Command '%c' (%s) at position #%d in zone file",
         ZCMD.command, cmd_explain, cmd_no);
  mudlog(CMP, LVL_STAFF, TRUE,
         "ZONE FIX: Edit the zone file with 'zedit %" PRI_IDX "' and check line %d",
         zone_table[zone].number, ZCMD.line);
}

/*
#define ZONE_ERROR(message) \
     { log_zone_error(zone, cmd_no, message); last_cmd = 0; }
 */
#define ZONE_ERROR(message)                                                                        \
  {                                                                                                \
    log_zone_error(zone, cmd_no, message);                                                         \
    push_result(0);                                                                                \
  }

/* execute the reset command table of a given zone */
static void reset_zone_transfer_impl(zone_rnum zone);

void reset_zone(zone_rnum zone)
{
  struct domain_transfer_context context;

  domain_transfer_context_begin(&context, NULL, DOMAIN_TRANSFER_RESET);
  reset_zone_transfer_impl(zone);
  domain_transfer_context_finish(&context);
}

/** Execute resolved resets within the caller's transfer context and update zone state. */
static void reset_zone_transfer_impl(zone_rnum zone)
{
  int cmd_no = 0, jump = 0, total_rooms = 0, num_chests = 0, max_chests = 0;
  bool has_random_chests = false, has_random_traps = false, rol_last_mob_load = false;
  bool rol_reset_compat = ZONE_FLAGGED(zone, ZONE_ROL_RESET_COMPAT);
  struct char_data *mob = NULL;
  struct obj_data *obj = NULL, *obj_to = NULL;
  room_vnum rvnum = 0;
  room_rnum rrnum = 0;
  struct char_data *tmob = NULL; /* for trigger assignment */
  struct obj_data *tobj = NULL;  /* for trigger assignment */
  enum perf_entity_reason previous_entity_reason;
  uint64_t reset_start_usec;
  uint64_t reset_end_usec;
  uint64_t mob_created_before;
  uint64_t mob_extracted_before;
  uint64_t obj_created_before;
  uint64_t obj_extracted_before;
  uint64_t mob_created_after;
  uint64_t mob_extracted_after;
  uint64_t obj_created_after;
  uint64_t obj_extracted_after;

  /* CRITICAL: Set zone reset state to prevent race conditions */
  if (zone_table[zone].reset_state == ZONE_RESET_ACTIVE)
  {
    log("SYSERR: Zone %" PRI_IDX " already resetting - possible race condition detected!",
        zone_table[zone].number);
    return;
  }

  reset_start_usec = PERF_monotonic_usec();
  PERF_entity_totals(&mob_created_before, &mob_extracted_before, &obj_created_before,
                     &obj_extracted_before);
  previous_entity_reason = PERF_entity_scope_set(PERF_ENTITY_ZONE_RESET);

  zone_table[zone].reset_state = ZONE_RESET_ACTIVE;
  zone_table[zone].reset_start = time(0);

  init_result_q();

  for (cmd_no = 0; ZCMD.command != 'S'; cmd_no++)
  {
    bool dependency_result = true;

    if (jump > 0)
    {
      jump--;
      push_result(0);
      continue;
    }

    /* RoL E/G commands ignore if-flags and use the latest M result instead. */
    if (ZCMD.command != 'F' && (!rol_reset_compat || (ZCMD.command != 'E' && ZCMD.command != 'G')))
      dependency_result = test_result(ZCMD.if_flag, zone, cmd_no);

    if (!rol_reset_command_ready(rol_reset_compat, ZCMD.command, dependency_result,
                                 rol_last_mob_load))
    {
      if (rol_reset_compat && ZCMD.command != 'E' && ZCMD.command != 'G')
        rol_last_mob_load = false;
      push_result(0);
      continue;
    }

    /* This is the list of actual zone commands. If any new zone commands are
     * added to the game, be certain to update the list of commands in load_zone
     * () so that the counting will still be correct. - ae. */
    switch (ZCMD.command)
    {
    case '*': /* ignore command */
      push_result(0);
      break;

    case 'J': /* jump over lines (with percentage chance) */
      if (rand_number(1, 100) <= ZCMD.arg2)
      {
        jump = ZCMD.arg1;
        push_result(1);
      }
      else
        push_result(0);
      break;

    case 'M': /* read a mobile (with percentage loads) */
      if ((check_max_existing(ZCMD.arg1, ZCMD.arg2, ZCMD.arg3) ||
           (ZCMD.arg2 == 0 && boot_time <= 1)) &&
          rand_number(1, 100) <= ZCMD.arg4)
      {
        mob = read_mobile(ZCMD.arg1, REAL);
        if (!mob)
        {
          push_result(0);
          rol_last_mob_load = false;
          tobj = NULL;
          break;
        }

        if (ZONE_FLAGGED(GET_ROOM_ZONE(ZCMD.arg3), ZONE_WILDERNESS))
        {
          X_LOC(mob) = world[ZCMD.arg3].coords[0];
          Y_LOC(mob) = world[ZCMD.arg3].coords[1];
        }

        char_to_room_cause(mob, ZCMD.arg3, NULL, DOMAIN_RELOCATION_SPAWN, -1);
        load_mtrigger(mob);
        set_mob_grouping(mob); // attempts to group AFF_GROUP mobs (utils.c)
        tmob = mob;
        GET_MOB_LOADROOM(mob) = IN_ROOM(mob);

        push_result(1);
        rol_last_mob_load = true;
      }
      else
      {
        push_result(0);
        mob = NULL; /* Clear mob pointer when load fails */
        rol_last_mob_load = false;
      }
      tobj = NULL;
      break;

    case 'O': /* read an object (with percentage loads) */
      /* CRITICAL FIX: Validate array bounds BEFORE accessing obj_index */
      if (ZCMD.arg1 < 0 || (obj_rnum)ZCMD.arg1 > top_of_objt)
      {
        log("SYSERR: Zone %" PRI_IDX " cmd %d: Invalid object rnum %d in 'O' command",
            zone_table[zone].number, cmd_no, ZCMD.arg1);
        push_result(0);
        break;
      }

      /* artifact single-instance guard: never respawn an artifact that is
       * already owned or already has an instance in play */
      if (artifact_block_zone_load(ZCMD.arg1))
      {
        push_result(0);
        break;
      }

      /* Check max existing and percentage */
      if ((obj_index[ZCMD.arg1].number < ZCMD.arg2 || (ZCMD.arg2 == 0 && boot_time <= 1)) &&
          rand_number(1, 100) <= ZCMD.arg4)
      {
        if (ZCMD.arg3 != (int)NOWHERE)
        {
          obj = read_object(ZCMD.arg1, REAL);
          /* CRITICAL FIX: Check for NULL object before use */
          if (!obj)
          {
            log("SYSERR: Zone %" PRI_IDX " cmd %d: Failed to create object vnum %" PRI_IDX,
                zone_table[zone].number, cmd_no, obj_index[ZCMD.arg1].vnum);
            push_result(0);
            break;
          }
          obj_to_room(obj, ZCMD.arg3);
          push_result(1);
          load_otrigger(obj);
          tobj = obj;
        }
        else
        {
          /* CRITICAL FIX: Don't create objects with NOWHERE room unless needed for triggers/vars */
          /* Check if next commands will use this object */
          bool obj_will_be_used = false;
          int check_cmd;

          for (check_cmd = cmd_no + 1; zone_table[zone].cmd[check_cmd].command != 'S'; check_cmd++)
          {
            if (zone_table[zone].cmd[check_cmd].if_flag && result_q.size == 0)
            {
              /* Next command depends on this one but we haven't pushed success yet */
              break;
            }
            /* Check if next command uses the current object (T or V with arg1 == 1) */
            if ((zone_table[zone].cmd[check_cmd].command == 'T' ||
                 zone_table[zone].cmd[check_cmd].command == 'V') &&
                zone_table[zone].cmd[check_cmd].arg1 == OBJ_TRIGGER)
            {
              obj_will_be_used = true;
              break;
            }
            /* Stop checking if we hit a command that resets tobj */
            if (zone_table[zone].cmd[check_cmd].command == 'O' ||
                zone_table[zone].cmd[check_cmd].command == 'P' ||
                zone_table[zone].cmd[check_cmd].command == 'G' ||
                zone_table[zone].cmd[check_cmd].command == 'E' ||
                zone_table[zone].cmd[check_cmd].command == 'R')
            {
              break;
            }
          }

          if (!obj_will_be_used)
          {
            /* Don't create the object if it won't be used */
            log("SYSERR: Zone %" PRI_IDX " cmd %d: Skipping orphaned object %" PRI_IDX
                " with NOWHERE room",
                zone_table[zone].number, cmd_no, obj_index[ZCMD.arg1].vnum);
            push_result(0);
            tobj = NULL;
          }
          else
          {
            obj = read_object(ZCMD.arg1, REAL);
            /* CRITICAL FIX: Check for NULL object before use */
            if (!obj)
            {
              log("SYSERR: Zone %" PRI_IDX " cmd %d: Failed to create object vnum %" PRI_IDX
                  " (no room)",
                  zone_table[zone].number, cmd_no, obj_index[ZCMD.arg1].vnum);
              push_result(0);
              break;
            }
            IN_ROOM(obj) = NOWHERE;
            push_result(1);
            tobj = obj;
          }
        }
      }
      else
      {
        /* Every reset command must contribute one dependency result. */
        push_result(0);
        tobj = NULL;
      }
      tmob = NULL;
      break;

    case 'P': /* object to object (with percentage loads) */
      /* CRITICAL FIX: Validate array bounds BEFORE accessing obj_index */
      if (ZCMD.arg1 < 0 || (obj_rnum)ZCMD.arg1 > top_of_objt)
      {
        log("SYSERR: Zone %" PRI_IDX " cmd %d: Invalid object rnum %d in 'P' command",
            zone_table[zone].number, cmd_no, ZCMD.arg1);
        push_result(0);
        break;
      }

      /* artifact single-instance guard: never respawn an artifact that is
       * already owned or already has an instance in play */
      if (artifact_block_zone_load(ZCMD.arg1))
      {
        push_result(0);
        break;
      }

      if ((obj_index[ZCMD.arg1].number < ZCMD.arg2 || (ZCMD.arg2 == 0 && boot_time <= 1)) &&
          rand_number(1, 100) <= ZCMD.arg4)
      {
        obj = read_object(ZCMD.arg1, REAL);
        /* CRITICAL FIX: Check for NULL object before use */
        if (!obj)
        {
          log("SYSERR: Zone %" PRI_IDX " cmd %d: Failed to create object vnum %" PRI_IDX
              " for 'P' command",
              zone_table[zone].number, cmd_no, obj_index[ZCMD.arg1].vnum);
          push_result(0);
          break;
        }

        if (!(obj_to = get_obj_num(ZCMD.arg3)))
        {
          /* CRITICAL FIX: Free the created object to prevent memory leak */
          extract_obj(obj);

          if (ZCMD.if_flag == 0)
          {
            ZONE_ERROR("target obj not found");
            // ZCMD.command = '*';
          }
          else
          {
            push_result(0);
          }
          break;
        }
        obj_to_obj(obj, obj_to);
        push_result(1);
        load_otrigger(obj);
        tobj = obj;
      }
      else
      {
        /* Add logging for debugging */
        if (obj_index[ZCMD.arg1].number > ZCMD.arg2 && ZCMD.arg2 > 0)
        /* NOLINTNEXTLINE(bugprone-branch-clone) -- each arm keeps its own disabled log call */
        {
          /* log("ZONE: Zone %d cmd %d: Object vnum %d at max count (%d/%d) for 'P' command",
              zone_table[zone].number, cmd_no, obj_index[ZCMD.arg1].vnum,
              obj_index[ZCMD.arg1].number, ZCMD.arg2); */
        }
        else if (rand_number(1, 100) > ZCMD.arg4)
        {
          /* log("ZONE: Zone %d cmd %d: Object vnum %d failed percentage check (%d%%) for 'P' command",
              zone_table[zone].number, cmd_no, obj_index[ZCMD.arg1].vnum, ZCMD.arg4); */
        }
        push_result(0);
      }
      tmob = NULL;
      break;

    case 'G': /* obj_to_char (with percentage loads) */
      /* CRITICAL FIX: Validate array bounds BEFORE accessing obj_index */
      if (ZCMD.arg1 < 0 || (obj_rnum)ZCMD.arg1 > top_of_objt)
      {
        log("SYSERR: Zone %" PRI_IDX " cmd %d: Invalid object rnum %d in 'G' command",
            zone_table[zone].number, cmd_no, ZCMD.arg1);
        push_result(0);
        break;
      }

      /* artifact single-instance guard: never respawn an artifact that is
       * already owned or already has an instance in play */
      if (artifact_block_zone_load(ZCMD.arg1))
      {
        push_result(0);
        break;
      }

      if (!mob)
      {
        if (ZCMD.if_flag == 0)
        {
          char error[MAX_INPUT_LENGTH] = {'\0'};
          snprintf(error, sizeof(error), "attempt to give obj #%" PRI_IDX " to non-existant mob",
                   obj_index[ZCMD.arg1].vnum);
          ZONE_ERROR(error);
          // ZCMD.command = '*';
        }
        else
          push_result(0);
        break;
      }
      if (obj_index[ZCMD.arg1].number < ZCMD.arg2 && (rand_number(1, 100) <= ZCMD.arg3))
      {
        obj = read_object(ZCMD.arg1, REAL);
        /* CRITICAL FIX: Check for NULL object before use */
        if (!obj)
        {
          log("SYSERR: Zone %" PRI_IDX " cmd %d: Failed to create object vnum %" PRI_IDX
              " for 'G' command",
              zone_table[zone].number, cmd_no, obj_index[ZCMD.arg1].vnum);
          push_result(0);
          break;
        }
        obj_to_char(obj, mob);
        load_otrigger(obj);
        tobj = obj;
        push_result(1);
      }
      else if ((ZCMD.arg2 == 0 && boot_time <= 1) && (rand_number(1, 100) <= ZCMD.arg3))
      {
        obj = read_object(ZCMD.arg1, REAL);
        /* CRITICAL FIX: Check for NULL object before use */
        if (!obj)
        {
          log("SYSERR: Zone %" PRI_IDX " cmd %d: Failed to create object vnum %" PRI_IDX
              " for 'G' command (boot)",
              zone_table[zone].number, cmd_no, obj_index[ZCMD.arg1].vnum);
          push_result(0);
          break;
        }
        obj_to_char(obj, mob);
        load_otrigger(obj);
        tobj = obj;
        push_result(1);
      }
      else
      {
        /* Add logging for debugging */
        if (obj_index[ZCMD.arg1].number > ZCMD.arg2 && ZCMD.arg2 > 0)
        /* NOLINTNEXTLINE(bugprone-branch-clone) -- each arm keeps its own disabled log call */
        {
          /* log("ZONE: Zone %d cmd %d: Object vnum %d at max count (%d/%d) for 'G' command",
              zone_table[zone].number, cmd_no, obj_index[ZCMD.arg1].vnum,
              obj_index[ZCMD.arg1].number, ZCMD.arg2); */
        }
        else if (rand_number(1, 100) > ZCMD.arg3)
        {
          /* log("ZONE: Zone %d cmd %d: Object vnum %d failed percentage check (%d%%) for 'G' command",
              zone_table[zone].number, cmd_no, obj_index[ZCMD.arg1].vnum, ZCMD.arg3); */
        }
        push_result(0);
      }
      tmob = NULL;
      break;

    case 'I': /* random treasure to mobile (with percentage loads) */
      if (!mob)
      {
        char error[MAX_INPUT_LENGTH] = {'\0'};
        snprintf(error, sizeof(error), "attempt to give random treasure to non-existant mob");
        ZONE_ERROR(error);
        // ZCMD.command = '*';
        break;
      }
      if (rand_number(1, 100) <= ZCMD.arg1)
        load_treasure(mob);
      break;

    case 'E': /* object to equipment list (with percentage loads) */
      /* CRITICAL FIX: Validate array bounds BEFORE accessing obj_index */
      if (ZCMD.arg1 < 0 || (obj_rnum)ZCMD.arg1 > top_of_objt)
      {
        log("SYSERR: Zone %" PRI_IDX " cmd %d: Invalid object rnum %d in 'E' command",
            zone_table[zone].number, cmd_no, ZCMD.arg1);
        push_result(0);
        break;
      }

      /* artifact single-instance guard: never respawn an artifact that is
       * already owned or already has an instance in play */
      if (artifact_block_zone_load(ZCMD.arg1))
      {
        push_result(0);
        break;
      }

      if (!mob)
      {
        if (ZCMD.if_flag == 0)
        {
          char error[MAX_INPUT_LENGTH] = {'\0'};
          snprintf(error, sizeof(error),
                   "trying to equip non-existant mob with "
                   "obj #%" PRI_IDX,
                   obj_index[ZCMD.arg1].vnum);
          ZONE_ERROR(error);
          // ZCMD.command = '*';
        }
        else
          push_result(0);
        break;
      }
      /* Check if equipment slot is already occupied - prevent duplicates on zone reset */
      if (ZCMD.arg3 >= 0 && ZCMD.arg3 < NUM_WEARS && GET_EQ(mob, ZCMD.arg3))
      {
        /* Slot already occupied, skip this equip command */
        push_result(0);
        break;
      }
      /* we have a mob */
      if (obj_index[ZCMD.arg1].number < ZCMD.arg2 && (rand_number(1, 100) <= ZCMD.arg4))
      {
        if (ZCMD.arg3 < 0 || ZCMD.arg3 >= NUM_WEARS)
        {
          char error[MAX_INPUT_LENGTH] = {'\0'};
          /* FIX: arg2 should be arg1 for object vnum */
          snprintf(error, sizeof(error),
                   "invalid equipment pos number (mob %s, "
                   "obj %" PRI_IDX ", pos %d)",
                   GET_NAME(mob), obj_index[ZCMD.arg1].vnum, ZCMD.arg3);
          ZONE_ERROR(error);
          // ZCMD.command = '*';
        }
        else
        {
          obj = read_object(ZCMD.arg1, REAL);
          /* CRITICAL FIX: Check for NULL object before use */
          if (!obj)
          {
            log("SYSERR: Zone %" PRI_IDX " cmd %d: Failed to create object vnum %" PRI_IDX
                " for 'E' command",
                zone_table[zone].number, cmd_no, obj_index[ZCMD.arg1].vnum);
            push_result(0);
            break;
          }
          IN_ROOM(obj) = IN_ROOM(mob);
          load_otrigger(obj);
          if (wear_otrigger(obj, mob, ZCMD.arg3))
          {
            IN_ROOM(obj) = NOWHERE;
            equip_char(mob, obj, ZCMD.arg3);
          }
          else
            obj_to_char(obj, mob);
          tobj = obj;
          push_result(1);
        }
      }
      else if ((ZCMD.arg2 == 0 && boot_time <= 1) && (rand_number(1, 100) <= ZCMD.arg4))
      {
        if (ZCMD.arg3 < 0 || ZCMD.arg3 >= NUM_WEARS)
        {
          char error[MAX_INPUT_LENGTH] = {'\0'};
          /* FIX: arg2 should be arg1 for object vnum */
          snprintf(error, sizeof(error),
                   "invalid equipment pos number (mob %s, "
                   "obj %" PRI_IDX ", pos %d)",
                   GET_NAME(mob), obj_index[ZCMD.arg1].vnum, ZCMD.arg3);
          ZONE_ERROR(error);
          // ZCMD.command = '*';
        }
        else
        {
          obj = read_object(ZCMD.arg1, REAL);
          /* CRITICAL FIX: Check for NULL object before use */
          if (!obj)
          {
            log("SYSERR: Zone %" PRI_IDX " cmd %d: Failed to create object vnum %" PRI_IDX
                " for 'E' command (boot)",
                zone_table[zone].number, cmd_no, obj_index[ZCMD.arg1].vnum);
            push_result(0);
            break;
          }
          IN_ROOM(obj) = IN_ROOM(mob);
          load_otrigger(obj);
          if (wear_otrigger(obj, mob, ZCMD.arg3))
          {
            IN_ROOM(obj) = NOWHERE;
            equip_char(mob, obj, ZCMD.arg3);
          }
          else
            obj_to_char(obj, mob);
          tobj = obj;
          push_result(1);
        }
      }
      else
      {
        /* Add logging for debugging */
        if (obj_index[ZCMD.arg1].number > ZCMD.arg2 && ZCMD.arg2 > 0)
        /* NOLINTNEXTLINE(bugprone-branch-clone) -- each arm keeps its own disabled log call */
        {
          /* log("ZONE: Zone %d cmd %d: Object vnum %d at max count (%d/%d) for 'E' command",
              zone_table[zone].number, cmd_no, obj_index[ZCMD.arg1].vnum,
              obj_index[ZCMD.arg1].number, ZCMD.arg2); */
        }
        else if (rand_number(1, 100) > ZCMD.arg4)
        {
          /* log("ZONE: Zone %d cmd %d: Object vnum %d failed percentage check (%d%%) for 'E' command",
              zone_table[zone].number, cmd_no, obj_index[ZCMD.arg1].vnum, ZCMD.arg4); */
        }
        push_result(0);
      }

      tmob = NULL;
      break;

    case 'R': /* rem obj from room */
      if (ZCMD.arg4)
      {
        if (rand_number(1, 100) > ZCMD.arg3)
        {
          push_result(0);
          break;
        }
        if ((obj = get_obj_in_list_num(ZCMD.arg2, world[ZCMD.arg1].contents)) != NULL)
        {
          if (!vessel_hull_is_managed(obj))
          {
            extract_obj(obj);
            push_result(1);
          }
          else
            push_result(0);
        }
        else
          push_result(0);
        tmob = NULL;
        tobj = NULL;
        break;
      }
      if ((obj = get_obj_in_list_num(ZCMD.arg2, world[ZCMD.arg1].contents)) != NULL)
      {
        if (!vessel_hull_is_managed(obj))
          extract_obj(obj);
      }
      push_result(1);
      tmob = NULL;
      tobj = NULL;
      break;

    case 'K': /* legacy door bitmask with probability */
      if (ZCMD.arg1 == (int)NOWHERE || (room_rnum)ZCMD.arg1 > top_of_world || ZCMD.arg2 < 0 ||
          ZCMD.arg2 >= DIR_COUNT || !world[ZCMD.arg1].dir_option[ZCMD.arg2])
      {
        ZONE_ERROR("legacy door does not exist");
        break;
      }
      if (rand_number(1, 100) <= ZCMD.arg4)
      {
        rol_reset_legacy_door(ZCMD.arg1, ZCMD.arg2, ZCMD.arg3);
        push_result(1);
      }
      else
        push_result(0);
      tmob = NULL;
      tobj = NULL;
      break;

    case 'F': /* source-compatible follow/group/mount command */
      rol_reset_follow(ZCMD.if_flag, ZCMD.arg1, ZCMD.arg2, ZCMD.arg3);
      /* Source F does not change the conditional result chain. */
      break;

    case 'X': /* source-compatible mobile removal */
      if (rand_number(1, 100) <= ZCMD.arg4)
        push_result(rol_reset_remove_mobile(ZCMD.arg1, ZCMD.arg2, ZCMD.arg3 != 0));
      else
        push_result(0);
      tmob = NULL;
      tobj = NULL;
      break;

    case 'C': /* source calendar predicate; target T remains DG attachment */
      push_result(rol_reset_calendar_matches(ZCMD.arg1, ZCMD.arg2, ZCMD.arg3, ZCMD.arg4));
      tmob = NULL;
      tobj = NULL;
      break;

    case 'D': /* set state of door */
    {
      int flags;
      if (ZCMD.arg2 < 0 || ZCMD.arg2 >= DIR_COUNT ||
          (world[ZCMD.arg1].dir_option[ZCMD.arg2] == NULL))
      {
        char error[MAX_INPUT_LENGTH] = {'\0'};
        snprintf(error, sizeof(error), "door does not exist in room %" PRI_IDX " - dir %d",
                 world[ZCMD.arg1].number, ZCMD.arg2);
        ZONE_ERROR(error);
        // ZCMD.command = '*';
      }
      else
      {
        flags = world[ZCMD.arg1].dir_option[ZCMD.arg2]->exit_info;
        switch (ZCMD.arg3)
        {
        case 0:
          REMOVE_BIT(flags, EX_LOCKED);
          REMOVE_BIT(flags, EX_CLOSED);
          break;
        case 1:
          SET_BIT(flags, EX_CLOSED);
          REMOVE_BIT(flags, EX_LOCKED_EASY);
          break;
        case 2:
          SET_BIT(flags, EX_LOCKED_EASY);
          SET_BIT(flags, EX_CLOSED);
          break;
        case 3:
          SET_BIT(flags, EX_CLOSED);
          SET_BIT(flags, EX_LOCKED_EASY);
          SET_BIT(flags, EX_HIDDEN_EASY);
          break;
        case 4:
          SET_BIT(flags, EX_CLOSED);
          SET_BIT(flags, EX_LOCKED_EASY);
          SET_BIT(flags, EX_HIDDEN_MEDIUM);
          break;
        case 5:
          SET_BIT(flags, EX_CLOSED);
          SET_BIT(flags, EX_LOCKED_EASY);
          SET_BIT(flags, EX_HIDDEN_HARD);
          break;
        case 6:
          SET_BIT(flags, EX_CLOSED);
          SET_BIT(flags, EX_HIDDEN_EASY);
          break;
        case 7:
          SET_BIT(flags, EX_CLOSED);
          SET_BIT(flags, EX_HIDDEN_MEDIUM);
          break;
        case 8:
          SET_BIT(flags, EX_CLOSED);
          SET_BIT(flags, EX_HIDDEN_HARD);
          break;
        case 9:
          SET_BIT(flags, EX_CLOSED);
          SET_BIT(flags, EX_LOCKED_MEDIUM);
          SET_BIT(flags, EX_HIDDEN_EASY);
          break;
        case 10:
          SET_BIT(flags, EX_CLOSED);
          SET_BIT(flags, EX_LOCKED_MEDIUM);
          SET_BIT(flags, EX_HIDDEN_MEDIUM);
          break;
        case 11:
          SET_BIT(flags, EX_CLOSED);
          SET_BIT(flags, EX_LOCKED_MEDIUM);
          SET_BIT(flags, EX_HIDDEN_HARD);
          break;
        case 12:
          SET_BIT(flags, EX_LOCKED_MEDIUM);
          SET_BIT(flags, EX_CLOSED);
          break;
        case 13:
          SET_BIT(flags, EX_CLOSED);
          SET_BIT(flags, EX_LOCKED_HARD);
          SET_BIT(flags, EX_HIDDEN_EASY);
          break;
        case 14:
          SET_BIT(flags, EX_CLOSED);
          SET_BIT(flags, EX_LOCKED_HARD);
          SET_BIT(flags, EX_HIDDEN_MEDIUM);
          break;
        case 15:
          SET_BIT(flags, EX_CLOSED);
          SET_BIT(flags, EX_LOCKED_HARD);
          SET_BIT(flags, EX_HIDDEN_HARD);
          break;
        case 16:
          SET_BIT(flags, EX_LOCKED_HARD);
          SET_BIT(flags, EX_CLOSED);
          break;
        default:
          break;
        }

        door_state_replace(ZCMD.arg1, ZCMD.arg2, flags, DOMAIN_DOOR_RESET);
      }
      push_result(1);
      tmob = NULL;
      tobj = NULL;
      break;
    }

    case 'T': /* trigger command */
      if (ZCMD.arg1 == MOB_TRIGGER && tmob)
      {
        if (!SCRIPT(tmob))
          CREATE(SCRIPT(tmob), struct script_data, 1);
        dg_script_bind_owner(SCRIPT(tmob), tmob, MOB_TRIGGER);
        add_trigger(SCRIPT(tmob), read_trigger(ZCMD.arg2), -1);
        push_result(1);
      }
      else if (ZCMD.arg1 == OBJ_TRIGGER && tobj)
      {
        if (!SCRIPT(tobj))
          CREATE(SCRIPT(tobj), struct script_data, 1);
        dg_script_bind_owner(SCRIPT(tobj), tobj, OBJ_TRIGGER);
        add_trigger(SCRIPT(tobj), read_trigger(ZCMD.arg2), -1);
        push_result(1);
      }
      else if (ZCMD.arg1 == WLD_TRIGGER)
      {
        if (ZCMD.arg3 < 0 || (room_rnum)ZCMD.arg3 > top_of_world)
        {
          ZONE_ERROR("Invalid room number in trigger assignment");
          break;
        }
        if (!dg_script_has_trigger_rnum(world[ZCMD.arg3].script, ZCMD.arg2))
        {
          if (!world[ZCMD.arg3].script)
            CREATE(world[ZCMD.arg3].script, struct script_data, 1);
          dg_script_bind_owner(world[ZCMD.arg3].script, &world[ZCMD.arg3], WLD_TRIGGER);
          add_trigger(world[ZCMD.arg3].script, read_trigger(ZCMD.arg2), -1);
        }
        push_result(1);
      }

      break;

    case 'V':
      if (ZCMD.arg1 == MOB_TRIGGER && tmob)
      {
        if (!SCRIPT(tmob))
        {
          ZONE_ERROR("Attempt to give variable to scriptless mobile");
          // ZCMD.command = '*';
        }
        else
          add_var(&(SCRIPT(tmob)->global_vars), ZCMD.sarg1, ZCMD.sarg2, ZCMD.arg3);
        push_result(1);
      }
      else if (ZCMD.arg1 == OBJ_TRIGGER && tobj)
      {
        if (!SCRIPT(tobj))
        {
          ZONE_ERROR("Attempt to give variable to scriptless object");
          // ZCMD.command = '*';
        }
        else
          add_var(&(SCRIPT(tobj)->global_vars), ZCMD.sarg1, ZCMD.sarg2, ZCMD.arg3);
        push_result(1);
      }
      else if (ZCMD.arg1 == WLD_TRIGGER)
      {
        if (ZCMD.arg3 < 0 || (room_rnum)ZCMD.arg3 > top_of_world)
        {
          ZONE_ERROR("Invalid room number in variable assignment");
          // ZCMD.command = '*';
        }
        else
        {
          if (!(world[ZCMD.arg3].script))
          {
            ZONE_ERROR("Attempt to give variable to scriptless object");
            // ZCMD.command = '*';
          }
          else
            add_var(&(world[ZCMD.arg3].script->global_vars), ZCMD.sarg1, ZCMD.sarg2, ZCMD.arg2);
          push_result(1);
        }
      }
      break;

    default:
      ZONE_ERROR("unknown cmd in reset table; cmd disabled");
      ZCMD.command = '*';
      break;
    } /* end zone command switch */
  } /* end zone command list loop */

  zone_table[zone].age = 0;

  /* handle reset_wtrigger's */
  rvnum = zone_table[zone].bot;
  while (rvnum <= zone_table[zone].top)
  {
    rrnum = real_room(rvnum);
    if (rrnum != NOWHERE)
    {
      total_rooms++;
      assign_room_triggers(&world[rrnum]);
      reset_wtrigger(&world[rrnum]);
      if (has_random_chests == false &&
          (ROOM_FLAGGED(rrnum, ROOM_RANDOM_CHEST) || ZONE_FLAGGED(zone, ZONE_RANDOM_CHESTS)))
        has_random_chests = true;
      if (has_random_traps == false &&
          (ROOM_FLAGGED(rrnum, ROOM_RANDOM_TRAP) || ZONE_FLAGGED(zone, ZONE_RANDOM_TRAPS)))
        has_random_traps = true;
      // we're not counting flagged rooms because the num_chests amount is only for calculating
      // how many chests a zone can have if it's flagged for random chests.  rooms flagged such
      // should always load a random chest, as long as there already isn't one in there, which
      // we'll check for elsewhere
      if (is_random_chest_in_room(rrnum) && !ROOM_FLAGGED(rrnum, ROOM_RANDOM_CHEST))
        num_chests++;
    }
    rvnum++;
  }

  max_chests = number_of_chests_per_zone(total_rooms);
  int num_loops = 0;

  // we'll place some random chests or traps
  if (has_random_chests || has_random_traps)
  {
    // Build list of eligible rooms to avoid repeated eligibility checks
    room_rnum *eligible_rooms = NULL;
    int eligible_count = 0;
    int eligible_capacity = 0;

    // Collect all eligible rooms once
    rvnum = zone_table[zone].bot;
    while (rvnum <= zone_table[zone].top)
    {
      rrnum = real_room(rvnum);
      if (rrnum != NOWHERE)
      {
        // Note: We check initial eligibility only - num_chests may change during placement
        if (can_place_random_chest_in_room(rrnum, total_rooms, num_chests))
        {
          // Grow array if needed
          if (eligible_count >= eligible_capacity)
          {
            eligible_capacity = eligible_capacity ? eligible_capacity * 2 : 64;
            RECREATE(eligible_rooms, room_rnum, eligible_capacity);
          }
          eligible_rooms[eligible_count++] = rrnum;
        }
      }
      rvnum++;
    }

    // Replicate original algorithm behavior but using cached eligible rooms
    while (max_chests > num_chests && num_loops < NUM_OF_ZONE_ROOMS_PER_RANDOM_CHEST)
    {
      int i;
      // Check each eligible room with the same 1/33 probability
      for (i = 0; i < eligible_count && max_chests > num_chests; i++)
      {
        // Re-check eligibility as num_chests has changed
        if (can_place_random_chest_in_room(eligible_rooms[i], total_rooms, num_chests) &&
            (dice(1, NUM_OF_ZONE_ROOMS_PER_RANDOM_CHEST) == 1))
        {
          place_random_chest(eligible_rooms[i], zone_table[zone].max_level, -1, -1, 25);
          num_chests++;
        }
      }
      num_loops++;
    }

    // Clean up
    if (eligible_rooms)
      free(eligible_rooms);
  }

  /* CRITICAL: Clear zone reset state */
  zone_table[zone].reset_state = ZONE_RESET_NORMAL;
  zone_table[zone].reset_start = 0;

  /* CRITICAL FIX: Clean up any orphaned objects created with NOWHERE room
   * that were never attached to anything via T or V commands */
  if (tobj && IN_ROOM(tobj) == NOWHERE && tobj->in_obj == NULL && tobj->carried_by == NULL &&
      tobj->worn_by == NULL)
  {
    /* Object was created but never used - extract it to prevent memory leak */
    log("SYSERR: Zone %" PRI_IDX ": Cleaning up orphaned object %u [%s] that was never attached",
        zone_table[zone].number, GET_OBJ_VNUM(tobj), tobj->short_description);
    extract_obj(tobj);
  }

  PERF_entity_scope_restore(previous_entity_reason);
  reset_end_usec = PERF_monotonic_usec();
  PERF_entity_totals(&mob_created_after, &mob_extracted_after, &obj_created_after,
                     &obj_extracted_after);
  PERF_note_zone_reset(
      zone_table[zone].number,
      reset_end_usec >= reset_start_usec ? reset_end_usec - reset_start_usec : 0,
      mob_created_after - mob_created_before, mob_extracted_after - mob_extracted_before,
      obj_created_after - obj_created_before, obj_extracted_after - obj_extracted_before);
}

/* for use in reset_zone; return TRUE if zone 'nr' is free of PC's  */
int is_empty(zone_rnum zone_nr)
{
  struct descriptor_data *i;

  for (i = descriptor_list; i; i = i->next)
  {
    if (STATE(i) != CON_PLAYING)
      continue;
    if (IN_ROOM(i->character) == NOWHERE)
      continue;
    if (world[IN_ROOM(i->character)].zone != zone_nr)
      continue;
    /* If an immortal has nohassle off, he counts as present. Added for testing
     * zone reset triggers -Welcor */
    if ((!IS_NPC(i->character)) && (GET_LEVEL(i->character) >= LVL_IMMORT) &&
        (PRF_FLAGGED(i->character, PRF_NOHASSLE)))
      continue;

    return (0);
  }

  return (1);
}

/* Functions of a general utility nature. */

/* Normalize a line read by the tilde-terminated string readers. */
static size_t normalize_fread_line(char *line, size_t line_size, bool *done)
{
  size_t length;

  length = strlen(line);
  while (length > 0 && (line[length - 1] == '\r' || line[length - 1] == '\n'))
    length--;

  if (length > 0 && line[length - 1] == '~')
  {
    line[--length] = '\0';
    *done = TRUE;
    return length;
  }

  if (length + 2 >= line_size)
  {
    log("SYSERR: normalize_fread_line: input line too large");
    exit(1);
  }

  line[length++] = '\r';
  line[length++] = '\n';
  line[length] = '\0';
  return length;
}

/* read and allocate space for a '~'-terminated string from a given file
 * This function reads multi-line text from a file until it finds a '~' character.
 * The '~' acts as an end-of-text marker in Luminari data files. A file that ends first, or a
 * string too long for the buffer, stops the game when failed is NULL (world files are corrupt);
 * otherwise it sets *failed and returns NULL. */
static char *fread_tilde_string(FILE *fl, const char *error, bool *failed)
{
  /* buf will store our complete final string (up to MAX_STRING_LENGTH)
   * tmp is a smaller buffer with room to append CRLF and a null terminator. */
  char buf[MAX_STRING_LENGTH], tmp[514] = {'\0'};
  bool done = FALSE;
  size_t length = 0;
  size_t templength = 0;

  /* Every append below copies its terminator, so only the first byte needs
   * clearing; zeroing the whole buffer per string dominated world loading. */
  buf[0] = '\0';

  /* Keep reading lines from the file until we find our '~' terminator */
  do
  {
    /* Clear the temporary buffer to all zeros - ensures clean slate for each line */
    memset(tmp, '\0', sizeof(tmp));

    /* Read up to 512 characters (one line) from the file into tmp buffer
     * fgets() stops at newline or after 512 chars, whichever comes first */
    if (!fgets(tmp, 512, fl))
    {
      long file_pos = ftell(fl);
      int saved_errno = errno;

      log("SYSERR: fread_string: format error while reading %s (file position %ld, errno=%d '%s'). "
          "Partial buffer so far: '%s'",
          error, file_pos, saved_errno, (saved_errno ? strerror(saved_errno) : "none"), buf);
      if (failed != NULL)
      {
        *failed = TRUE;
        return NULL;
      }
      exit(1); /* Kill the whole MUD - data files are corrupted */
    }

    templength = normalize_fread_line(tmp, sizeof(tmp), &done);

    /* Safety check: make sure we don't overflow our main buffer */
    if (length + templength >= sizeof(buf))
    {
      /* String is too long - fatal error to prevent buffer overflow */
      log("SYSERR: fread_string: string too large (db.c)");
      log("%s", error);
      if (failed != NULL)
      {
        *failed = TRUE;
        return NULL;
      }
      exit(1); /* Kill the MUD rather than risk memory corruption */
    }
    else
    {
      /* Append this line to our main buffer
       * buf + length points to where we left off in the main buffer
       * strcat adds tmp starting at that position */
      memcpy(buf + length, tmp, templength + 1);
      length += templength;
    }
  } while (!done); /* Keep looping until we find the '~' terminator */

  /* parse_at() converts @ symbols in the text:
   * - Single @ becomes a tab character (\t)
   * - Double @@ stays escaped until ProtocolOutput() displays a single @
   * This is MUD-specific formatting */
  parse_at(buf);

  /* allocate space for the new string and copy it
   * strlen(buf) checks if we have any content
   * strdup() allocates new memory and copies the string there
   * Returns NULL if the string is empty, otherwise returns pointer to new string */
  return (strlen(buf) ? strdup(buf) : NULL);
}

char *fread_string(FILE *fl, const char *error)
{
  return fread_tilde_string(fl, error, NULL);
}

/* fread_string() for player files, into *result. A string without its '~' runs to the end of the
 * file or past the buffer; that returns false instead of stopping the game for every connection,
 * and the caller must not use the rest of the file. */
bool fread_player_string(FILE *fl, const char *error, char **result)
{
  bool failed = FALSE;

  *result = fread_tilde_string(fl, error, &failed);
  return !failed;
}

/* fread_clean_string is the same as fread_string, but skips preceding spaces */
char *fread_clean_string(FILE *fl, const char *error)
{
  char buf[MAX_STRING_LENGTH] = {'\0'}, tmp[514] = {'\0'};
  char c = '\0';
  bool done = FALSE;
  size_t length = 0, templength = 0;

  *buf = '\0';
  *tmp = '\0';

  do
  {
    if (feof(fl))
    {
      log("%s", "fread_clean_string: EOF encountered on read.");
      return 0;
    }
    c = (char)getc(fl);
  } while (isspace(c));
  ungetc(c, fl);

  do
  {
    if (!fgets(tmp, 512, fl))
    {
      log("SYSERR: fread_clean_string: format error at or near %s", error);
      exit(1);
    }
    templength = normalize_fread_line(tmp, sizeof(tmp), &done);

    if (length + templength >= sizeof(buf))
    {
      log("SYSERR: fread_clean_string: string too large (db.c)");
      log("%s", error);
      exit(1);
    }
    else
    {
      memcpy(buf + length, tmp, templength + 1);
      length += templength;
    }
  } while (!done);

  parse_at(buf);

  /* allocate space for the new string and copy it */
  return (strlen(buf) ? strdup(buf) : NULL);
}

/* Read a numerical value from a given file */
int fread_number(FILE *fp)
{
  int number;
  bool sign;
  char c;

  do
  {
    if (feof(fp))
    {
      log("%s", "fread_number: EOF encountered on read.");
      return 0;
    }
    c = (char)getc(fp);
  } while (isspace(c));

  number = 0;

  sign = FALSE;
  if (c == '+')
    c = (char)getc(fp);
  else if (c == '-')
  {
    sign = TRUE;
    c = (char)getc(fp);
  }

  if (!isdigit(c))
  {
    log("fread_number: bad format. (%c)", c);
    return 0;
  }

  while (isdigit(c))
  {
    if (feof(fp))
    {
      log("%s", "fread_number: EOF encountered on read.");
      return number;
    }
    number = number * 10 + c - '0';
    c = (char)getc(fp);
  }

  if (sign)
    number = 0 - number;

  if (c == '|')
    number += fread_number(fp);
  else if (c != ' ')
    ungetc(c, fp);

  return number;
}

/* Read to end of line from a given file into a static buffer */
char *fread_line(FILE *fp)
{
  static char line[MAX_STRING_LENGTH] = {'\0'};
  char *pline;
  char c;
  int ln;

  pline = line;
  line[0] = '\0';
  ln = 0;

  /* Skip blanks.     */
  /* Read first char. */
  do
  {
    if (feof(fp))
    {
      log("fread_line: EOF encountered on read.");
      *pline = '\0';
      return (line);
    }
    c = (char)getc(fp);
  } while (isspace(c));

  /* Un-Read first char */
  ungetc(c, fp);

  do
  {
    if (feof(fp))
    {
      log("fread_line: EOF encountered on read.");
      *pline = '\0';
      return (line);
    }
    c = (char)getc(fp);
    *pline++ = c;
    ln++;
    if (ln >= (MAX_STRING_LENGTH - 1))
    {
      log("fread_line: line too long");
      break;
    }
  } while ((c != '\n') && (c != '\r'));

  do
  {
    c = (char)getc(fp);
  } while (c == '\n' || c == '\r');

  ungetc(c, fp);
  pline--;
  *pline = '\0';

  /* Since tildes generally aren't found at the end of lines, this seems workable. Will enable reading old configs. */
  if (*line && line[strlen(line) - 1] == '~')
    line[strlen(line) - 1] = '\0';

  return (line);
}

/* Read to end of line from a given file and convert to flag values, then return number of ints */
int fread_flags(FILE *fp, int *fg, int fg_size)
{
  char line[MAX_STRING_LENGTH] = {'\0'};
  char *pline, val_txt[MAX_INPUT_LENGTH] = {'\0'};
  const char *tmp_txt;
  char c;
  int ln, i;

  pline = line;
  line[0] = '\0';
  ln = 0;

  /* Skip blanks.     */
  /* Read first char. */
  do
  {
    if (feof(fp))
    {
      log("fread_flags: EOF encountered on read.");
      *pline = '\0';
      return (0);
    }
    c = (char)getc(fp);
  } while (isspace(c));

  /* Un-Read first char */
  ungetc(c, fp);

  do
  {
    if (feof(fp))
    {
      log("fread_flags: EOF encountered on read.");
      *pline = '\0';
      return (0);
    }
    c = (char)getc(fp);
    *pline++ = c;
    ln++;
    if (ln >= (MAX_STRING_LENGTH - 1))
    {
      log("fread_flags: line too long");
      break;
    }
  } while ((c != '\n') && (c != '\r'));

  do
  {
    c = (char)getc(fp);
  } while (c == '\n' || c == '\r');

  ungetc(c, fp);
  pline--;
  *pline = '\0';

  /* Since tildes generally aren't found at the end of lines, this seems workable. Will enable reading old configs. */
  if (*line && line[strlen(line) - 1] == '~')
    line[strlen(line) - 1] = '\0';

  /* We now have a line of text with all the flags on it - let's convert it */
  for (i = 0, tmp_txt = line; tmp_txt && *tmp_txt && i < fg_size; i++)
  {
    tmp_txt = one_argument(tmp_txt, val_txt, sizeof(val_txt)); /* Grab a number  */
    fg[i] = parse_int(val_txt);                                /* Convert to int */
  }

  return (i);
}

/* Read one word from a given file (into static buffer). */
char *fread_word(FILE *fp)
{
  static char word[MAX_STRING_LENGTH] = {'\0'};
  char *pword;
  char cEnd;

  do
  {
    if (feof(fp))
    {
      log("fread_word: EOF encountered on read.");
      word[0] = '\0';
      return word;
    }
    cEnd = (char)getc(fp);
  } while (isspace(cEnd));

  if (cEnd == '\'' || cEnd == '"')
  {
    pword = word;
  }
  else
  {
    word[0] = cEnd;
    pword = word + 1;
    cEnd = ' ';
  }

  for (; pword < word + MAX_STRING_LENGTH; pword++)
  {
    if (feof(fp))
    {
      log("fread_word: EOF encountered on read.");
      *pword = '\0';
      return word;
    }
    *pword = (char)getc(fp);
    if (cEnd == ' ' ? isspace(*pword) : *pword == cEnd)
    {
      if (cEnd == ' ')
        ungetc(*pword, fp);
      *pword = '\0';
      return word;
    }
  }
  log("fread_word: word too long");
  return NULL;
}

/* Read to end of line in a given file (for comments) */
void fread_to_eol(FILE *fp)
{
  char c;

  do
  {
    if (feof(fp))
    {
      log("%s", "fread_to_eol: EOF encountered on read.");
      return;
    }
    c = (char)getc(fp);
  } while (c != '\n' && c != '\r');

  do
  {
    c = (char)getc(fp);
  } while (c == '\n' || c == '\r');

  ungetc(c, fp);
}

/* Called to free all allocated follow_type structs */
static void free_followers(struct follow_type *k)
{
  if (!k)
    return;

  if (k->next)
    free_followers(k->next);

  k->follower = NULL;
  free(k);
}

/* release memory allocated for a char struct */
void free_char(struct char_data *ch)
{
  int i = 0;
  struct alias_data *a = NULL;

  active_world_forget_character(ch);
  buff_sequence_cancel(ch);
  transport_job_cancel(ch, true);
  primary_activity_forget_character(ch);
  objsave_forget_pending_imbue(ch);
  character_periodic_forget(ch);
  point_update_character_forget(ch);
  affected_registry_detach(ch);

  /* Free the action queues for ALL characters, not just those with player_specials */
  if (GET_QUEUE(ch))
    free_action_queue(GET_QUEUE(ch));
  if (GET_ATTACK_QUEUE(ch))
    free_attack_queue(GET_ATTACK_QUEUE(ch));

  if (ch->player_specials != NULL && ch->player_specials != &dummy_mob)
  {
    while ((a = GET_ALIASES(ch)) != NULL)
    {
      GET_ALIASES(ch) = (GET_ALIASES(ch))->next;
      free_alias(a);
    }

    if (ch->player_specials->poofin)
      free(ch->player_specials->poofin);
    if (ch->player_specials->craft_settlement_note)
      free(ch->player_specials->craft_settlement_note);
    if (ch->player_specials->poofout)
      free(ch->player_specials->poofout);
    if (ch->player_specials->saved.account_name)
      free(ch->player_specials->saved.account_name);
    if (ch->player_specials->saved.completed_quests)
      free(ch->player_specials->saved.completed_quests);
    if (ch->player_specials->saved.autocquest_desc)
      free(ch->player_specials->saved.autocquest_desc);
    if (GET_ARCANE_MARK(ch))
    {
      free(GET_ARCANE_MARK(ch));
      GET_ARCANE_MARK(ch) = NULL;
    }
    if (ch->player.background)
      free(ch->player.background);
    if (ch->player.goals)
      free(ch->player.goals);
    if (GET_HOST(ch))
      free(GET_HOST(ch));

    /* CRITICAL FIX: Free bag names to prevent memory leaks */
    for (i = 0; i <= MAX_BAGS; i++)
    {
      if (ch->player_specials->saved.bag_names[i])
      {
        free(ch->player_specials->saved.bag_names[i]);
        ch->player_specials->saved.bag_names[i] = NULL;
      }
    }

    /* Free introduction list names */
    for (i = 0; i < MAX_INTROS; i++)
    {
      if (ch->player_specials->saved.intro_list[i])
      {
        free(ch->player_specials->saved.intro_list[i]);
        ch->player_specials->saved.intro_list[i] = NULL;
      }
    }

    /* Free device destroy confirmation code */
    if (ch->player_specials->device_destroy_confirm)
    {
      free(ch->player_specials->device_destroy_confirm);
      ch->player_specials->device_destroy_confirm = NULL;
    }

    if (IS_NPC(ch))
      log("SYSERR: Mob %s (#%u) had player_specials allocated!", GET_NAME(ch), GET_MOB_VNUM(ch));
  }

  if (!IS_NPC(ch) || (IS_NPC(ch) && GET_MOB_RNUM(ch) == NOBODY))
  {
    /* if this is a player, or a non-prototyped non-player, free all.  Not
     * GET_NAME(): for an NPC that is short_descr, which is freed below. */
    if (ch->player.name)
      free(ch->player.name);
    if (ch->player.title)
      free(ch->player.title);
    if (ch->player.short_descr)
      free(ch->player.short_descr);
    if (ch->player.long_descr)
      free(ch->player.long_descr);
    if (ch->player.description)
      free(ch->player.description);
    if (ch->player.walkin)
      free(ch->player.walkin);
    if (ch->player.walkout)
      free(ch->player.walkout);
    if (ch->player.imm_title)
      free(ch->player.imm_title);
    if (ch->player.eidolon_shortdescription)
      free(ch->player.eidolon_shortdescription);
    if (ch->player.eidolon_longdescription)
      free(ch->player.eidolon_longdescription);
    if (ch->player.eidolon_detaildescription)
      free(ch->player.eidolon_detaildescription);

    if (ch->player_specials != NULL)
      for (i = 0; i < NUM_HIST; i++)
        if (GET_HISTORY(ch, i))
          free_history(ch, i);

    /* free todo list - must be done before freeing player_specials */
    if (ch && ch->player_specials && GET_TODO(ch))
    {
      struct txt_block *tmp = GET_TODO(ch), *ftmp;
      while ((ftmp = tmp))
      {
        tmp = tmp->next;
        if (ftmp->text)
          free(ftmp->text);
        free(ftmp);
      }
      GET_TODO(ch) = NULL;
    }

    /* spell prep system - must be done before freeing player_specials */
    if (ch && ch->player_specials)
    {
      destroy_spell_prep_queue(ch);
      destroy_innate_magic_queue(ch);
      destroy_spell_collection(ch);
      destroy_known_spells(ch);

      /* Purchased perks are owned by the saved player-specials record. */
      if (!IS_NPC(ch))
        remove_all_perks(ch);

      /* free craft data strings */
      if (GET_CRAFT(ch).keywords)
        free(GET_CRAFT(ch).keywords);
      if (GET_CRAFT(ch).short_description)
        free(GET_CRAFT(ch).short_description);
      if (GET_CRAFT(ch).room_description)
        free(GET_CRAFT(ch).room_description);
      if (GET_CRAFT(ch).ex_description)
        free(GET_CRAFT(ch).ex_description);
      cleanup_supply_slots(ch);
    }

    if (ch->player_specials)
    {
      free(ch->player_specials);
      ch->player_specials = NULL;
    }

    if (ch->bags)
      free(ch->bags);

    /* free script proto list */
    free_proto_script(&ch->proto_script);
  }
  else if ((i = GET_MOB_RNUM(ch)) != (int)NOBODY)
  {
    /* otherwise, free strings only if the string is not pointing at proto */
    if (ch->player.name && ch->player.name != mob_proto[i].player.name)
      free(ch->player.name);
    if (ch->player.title && ch->player.title != mob_proto[i].player.title)
      free(ch->player.title);
    if (ch->player.short_descr && ch->player.short_descr != mob_proto[i].player.short_descr)
      free(ch->player.short_descr);
    if (ch->player.long_descr && ch->player.long_descr != mob_proto[i].player.long_descr)
      free(ch->player.long_descr);
    if (ch->player.description && ch->player.description != mob_proto[i].player.description)
      free(ch->player.description);
    if (ch->player.walkin && ch->player.walkin != mob_proto[i].player.walkin)
      free(ch->player.walkin);
    if (ch->player.walkout && ch->player.walkout != mob_proto[i].player.walkout)
      free(ch->player.walkout);
    /* free script proto list if it's not the prototype */
    if (ch->proto_script && ch->proto_script != mob_proto[i].proto_script)
      free_proto_script(&ch->proto_script);
    if (ch == &mob_proto[i])
    {
      free_hlquest(ch);
      int j;
      for (j = 0; j < ECHO_COUNT(ch); j++)
        free(ECHO_ENTRIES(ch)[j]);
      free((void *)ECHO_ENTRIES(ch));
    }
  }

  while (ch->affected)
    affect_remove_no_total(ch, ch->affected);

  /* CRITICAL FIX: Free mob memory records to prevent memory leaks
   * NPCs (mobs) can have memory of who attacked them via the remember() function.
   * This memory is stored as a linked list of memory_rec structures.
   *
   * The clearMemory() function properly frees all memory records in the list.
   * This fix ensures that NPCs freed via free_char() have their memory cleared,
   * not just those going through extract_char_final().
   *
   * Without this fix, when NPCs are freed during player/clan loading operations
   * (via free_char), their memory records would be leaked, causing a 16-byte
   * leak per memory record as reported by valgrind at mobact.c:635.
   *
   * Note: We only call clearMemory for NPCs because PCs should never have
   * memory records (the remember() function returns early for non-NPCs).
   */
  if (IS_NPC(ch))
  {
    /* clearMemory() is defined in mobact.c and frees the entire memory list */
    clearMemory(ch);
  }

  /* free any assigned scripts */
  if (SCRIPT(ch))
    extract_script(&ch->script);

  /* Mud Events */
  if (ch->events != NULL)
  {
    if (ch->events->iSize > 0)
    {
      clear_char_event_list(ch);
    }
    if (ch->events)
      free_list(ch->events);
  }

  /* DR */
  if (GET_DR(ch) != NULL)
  {
    struct damage_reduction_type *dr, *tmp;
    dr = GET_DR(ch);
    while (dr != NULL)
    {
      tmp = dr;
      dr = dr->next;
      free(tmp);
    }
  }

  /* gonna clear the condensed combat data if it exists */
  if (CNDNSD(ch))
    free(CNDNSD(ch));
  CNDNSD(ch) = NULL;

  clear_repulsion_lists(ch);

  /* new version of free_followers take the followers pointer as arg */
  free_followers(ch->followers);

  if (ch->desc)
    ch->desc->character = NULL;

  /* find_char helper, when free_char is called with a blank character struct,
   * ID is set to 0, and has not yet been added to the lookup table. */
  if (GET_ID(ch) != 0)
    remove_from_lookup_table(GET_ID(ch));

  /* Affect cleanup can reschedule descriptor-owned periodic work after the
   * early teardown pass.  Detach again at the final release boundary. */
  character_periodic_forget(ch);
  domain_event_world_forget_character(ch);
  free(ch);
}

/* release memory allocated for an obj struct */
/* Free the special abilities linked list */
void free_obj_special_abilities(struct obj_special_ability *list)
{
  struct obj_special_ability *next;

  while (list)
  {
    next = list->next;
    if (list->command_word)
      free(list->command_word);
    free(list);
    list = next;
  }
}

void free_obj(struct obj_data *obj)
{
  obj->transfer_extracting = true;
  domain_object_disposed(obj);
  domain_event_world_forget_object(obj);
  point_update_object_forget(obj);
  autoproc_registry_remove(obj);

  if (GET_OBJ_RNUM(obj) == NOWHERE)
  {
    free_object_strings(obj);
    /* free script proto list */
    free_proto_script(&obj->proto_script);
  }
  else
  {
    free_object_strings_proto(obj);
    if (obj->proto_script != obj_proto[GET_OBJ_RNUM(obj)].proto_script)
      free_proto_script(&obj->proto_script);
  }

  /* free any assigned scripts */
  if (SCRIPT(obj))
    extract_script(&obj->script);

  /* free special abilities list */
  if (obj->special_abilities)
    free_obj_special_abilities(obj->special_abilities);

  if (obj->trap != NULL)
  {
    free_trap(obj->trap);
    obj->trap = NULL;
  }

  /* free spellbook info */
  if (obj->sbinfo)
  {
    free(obj->sbinfo);
    obj->sbinfo = NULL;
  }

  /* Objects that were never referenced by a script have no lookup entry. */
  if (GET_ID(obj) != 0)
    remove_from_lookup_table(GET_ID(obj));

  free(obj);
}

/* Cap text file loads to guard against runaway allocations */
static const size_t MAX_TEXT_FILE_SIZE = (size_t)512 * 1024;

/* Steps: 1: Read contents of a text file. 2: Make sure no one is using the
 * pointer in paging. 3: Allocate space. 4: Point 'buf' to it. */
static int file_to_string_alloc(const char *name, char **buf)
{
  int temppage;
  char tmp[READ_SIZE + 3];
  struct descriptor_data *in_use;
  FILE *fl = NULL;
  struct stat statbuf;
  size_t capacity = 0;
  size_t length = 0;
  char *temp = NULL;

  for (in_use = descriptor_list; in_use; in_use = in_use->next)
    if (in_use->showstr_vector && *in_use->showstr_vector == *buf)
      return (-1);

  if (!(fl = fopen(name, "r")))
  {
    log("SYSERR: reading %s: %s", name, strerror(errno));
    return (-1);
  }

  memset(&statbuf, 0, sizeof(statbuf));
  if (!fstat(fileno(fl), &statbuf) && statbuf.st_size > 0)
  {
    capacity = (size_t)statbuf.st_size + READ_SIZE + 1;
    if (capacity > MAX_TEXT_FILE_SIZE)
    {
      log("SYSERR: %s: string too big (%zu max)", name, MAX_TEXT_FILE_SIZE);
      fclose(fl);
      return (-1);
    }
  }
  else
    capacity = 8192;

  temp = (char *)calloc(capacity, 1);
  if (!temp)
  {
    log("SYSERR: allocating memory for %s", name);
    fclose(fl);
    return (-1);
  }

  if (!strcmp(name, NEWS_FILE))
    newsmod = statbuf.st_mtime ? statbuf.st_mtime : newsmod;
  else if (!strcmp(name, MOTD_FILE))
    motdmod = statbuf.st_mtime ? statbuf.st_mtime : motdmod;

  while (fgets(tmp, READ_SIZE, fl))
  {
    size_t addlen;

    addlen = strlen(tmp);
    if (addlen && tmp[addlen - 1] == '\n')
    {
      tmp[addlen - 1] = '\0';
      addlen--;
    }

    strlcat(tmp, "\r\n", sizeof(tmp));
    addlen = strlen(tmp);

    if (length + addlen + 1 > capacity)
    {
      size_t newcap = capacity;
      while (length + addlen + 1 > newcap && newcap < MAX_TEXT_FILE_SIZE)
      {
        newcap *= 2;
        if (newcap > MAX_TEXT_FILE_SIZE)
          newcap = MAX_TEXT_FILE_SIZE;
      }

      if (newcap == capacity || length + addlen + 1 > newcap)
      {
        log("SYSERR: %s: string too big (%zu max)", name, MAX_TEXT_FILE_SIZE);
        free(temp);
        fclose(fl);
        return (-1);
      }

      char *grown = (char *)realloc(temp, newcap);
      if (!grown)
      {
        log("SYSERR: reallocating memory for %s", name);
        free(temp);
        fclose(fl);
        return (-1);
      }

      temp = grown;
      memset(temp + capacity, 0, newcap - capacity);
      capacity = newcap;
    }

    memcpy(temp + length, tmp, addlen);
    length += addlen;
    temp[length] = '\0';
  }

  fclose(fl);

  for (in_use = descriptor_list; in_use; in_use = in_use->next)
  {
    if (!in_use->showstr_count || !in_use->showstr_vector || *in_use->showstr_vector != *buf)
      continue;

    temppage = in_use->showstr_page;
    paginate_string((in_use->showstr_head = strdup(*in_use->showstr_vector)), in_use);
    in_use->showstr_page = temppage;
  }

  if (*buf)
    free(*buf);

  parse_at(temp);

  *buf = temp;
  return (0);
}

/* clear some of the the working variables of a char */
void reset_char(struct char_data *ch)
{
  int i;

  for (i = 0; i < NUM_WEARS; i++)
    GET_EQ(ch, i) = NULL;

  ch->followers = NULL;
  ch->master = NULL;
  IN_ROOM(ch) = NOWHERE;
  ch->carrying = NULL;
  // ch->bags->bag1 = NULL;
  // ch->bags->bag2 = NULL;
  // ch->bags->bag3 = NULL;
  // ch->bags->bag4 = NULL;
  // ch->bags->bag5 = NULL;
  // ch->bags->bag6 = NULL;
  // ch->bags->bag7 = NULL;
  // ch->bags->bag8 = NULL;
  // ch->bags->bag9 = NULL;
  // ch->bags->bag10 = NULL;
  ch->next = NULL;
  ch->next_fighting = NULL;
  ch->next_in_room = NULL;
  FIGHTING(ch) = NULL;
  GRAPPLE_TARGET(ch) = NULL;
  GRAPPLE_ATTACKER(ch) = NULL;
  HUNTING(ch) = NULL;
  char_from_furniture(ch);
  resetCastingData(ch);
  ch->char_specials.position = POS_STANDING;
  ch->mob_specials.default_pos = POS_STANDING;
  ch->char_specials.carry_weight = 0;
  ch->char_specials.carry_items = 0;
  ch->char_specials.totalDefense = 0;
  ch->char_specials.mounted_blocks_left = 0;
  ch->char_specials.deflect_arrows_left = 0;
  ch->char_specials.riding = NULL;
  ch->char_specials.ridden_by = NULL;
  ch->char_specials.blasting = 0;
  for (i = 0; i < NUM_CASTERS; i++)
    ch->char_specials.is_preparing[i] = 0;

  CLOUDKILL(ch) = 0;
  DOOM(ch) = 0;
  INCENDIARY(ch) = 0;
  TENACIOUS_PLAGUE(ch) = 0;

  if (GET_HIT(ch) <= 0)
    GET_HIT(ch) = 1;
  if (GET_MOVE(ch) <= 0)
    GET_MOVE(ch) = 1;
  if (GET_PSP(ch) <= 0)
    GET_PSP(ch) = 1;

  GET_LAST_TELL(ch) = NOBODY;
}

/* clear ALL the working variables of a char; do NOT free any space alloc'ed */
void clear_char(struct char_data *ch)
{
  int i = 0;
  memset((char *)ch, 0, sizeof(struct char_data));

  IN_ROOM(ch) = NOWHERE;
  GET_PFILEPOS(ch) = -1;
  GET_MOB_RNUM(ch) = NOBODY;
  GET_WAS_IN(ch) = NOWHERE;
  memset(&ch->domain_previous_room, 0, sizeof(ch->domain_previous_room));
  GET_POS(ch) = POS_STANDING;
  ch->mob_specials.default_pos = POS_STANDING;
  ch->events = NULL;
  initialize_bardic_performance_state(ch);
  clear_projectile_mode(ch);

  /* worried about mobiles having junk-data for wards */
  for (i = 0; i < MAX_WARDING; i++)
    GET_WARDING(ch, i) = 0;

  if (IS_NPC(ch))
    PROC_FIRED(ch) = 0;

  GET_REAL_AC(ch) = 100; /* Basic Armor of 10 */
  if (GET_REAL_MAX_PSP(ch) < 100)
    GET_REAL_MAX_PSP(ch) = 100;
  //  ch->points.damage_reduction = NULL;
}

void clear_object(struct obj_data *obj)
{
  memset((char *)obj, 0, sizeof(struct obj_data));

  obj->item_number = NOTHING;
  IN_ROOM(obj) = NOWHERE;
  obj->worn_on = -1;
  GET_OBJ_SIZE(obj) = SIZE_MEDIUM;
  MISSILE_ID(obj) = 0;
  obj->special_abilities = NULL;
}

/* Called during character creation after picking character class (and then
 * never again for that character). */
void init_char(struct char_data *ch)
{
  int i, index = 0;

  /* create a player_special structure */
  if (ch->player_specials == NULL)
    CREATE(ch->player_specials, struct player_special_data, 1);

  /* Initialize inquisitor perk tracking */
  ch->player_specials->saved.inq_favored_terrain = -1;
  ch->player_specials->saved.inq_favored_terrain_reset = 0;

  /* Initialize favored terrains array */
  for (i = 0; i < MAX_ENEMIES; i++)
    ch->player_specials->saved.favored_terrains[i] = -1;
  ch->player_specials->inq_studied_target = NULL;

  if (ch->bags == NULL)
    CREATE(ch->bags, struct bag_data, 1);

  /* Initialize introduction list to NULL */
  for (i = 0; i < MAX_INTROS; i++)
    ch->player_specials->saved.intro_list[i] = NULL;

  /* Initialize score section order to default */
  for (i = 0; i < 8; i++)
  {
    ch->player_specials->saved.score_section_order[i] = (byte)i;
  }

  /* If this is our first player make him IMPL. */
  if (top_of_p_table == 0)
  {
    GET_LEVEL(ch) = LVL_IMPL;
    GET_EXP(ch) = 7000000;

    /* The implementor never goes through do_start(). */
    GET_REAL_MAX_HIT(ch) = 500;
    GET_REAL_MAX_PSP(ch) = 100;
    GET_REAL_MAX_MOVE(ch) = 82;
    GET_HIT(ch) = GET_REAL_MAX_HIT(ch);
    GET_PSP(ch) = GET_REAL_MAX_PSP(ch);
    GET_MOVE(ch) = GET_REAL_MAX_MOVE(ch);
    newbieEquipment(ch);
  }
  set_title(ch, NULL);
  ch->player.short_descr = NULL;
  ch->player.long_descr = NULL;
  ch->player.description = NULL;
  ch->player.walkin = NULL;
  ch->player.walkout = NULL;

  GET_NUM_QUESTS(ch) = 0;

  ch->player_specials->saved.completed_quests = NULL;

  for (index = 0; index < MAX_CURRENT_QUESTS; index++)
  { /* loop through all the character's quest slots */
    GET_QUEST(ch, index) = NOTHING;
  }

  /* Create the action queues */
  GET_QUEUE(ch) = create_action_queue();
  GET_ATTACK_QUEUE(ch) = create_attack_queue();

  /* create the preparation / collection lists */
  /*
  for (i = 0; i < NUM_CASTERS; i++) {
    SPELL_PREP_QUEUE(ch, i) = create_prep_collection_list(i);
    SPELL_COLLECTION(ch, i) = create_prep_collection_list(i);
  }
   */

  ch->player.time.birth = time(0);
  ch->player.time.logon = time(0);
  ch->player.time.played = 0;

  GET_REAL_AC(ch) = 100; /* basic armor of 10 */
  GET_REAL_SPELL_RES(ch) = 0;

  /* Bias the height and weight of the character depending on what gender
   * they have chosen. While it is possible to have a tall, heavy female it's
   * not as likely as a male. Height is in centimeters. Weight is in pounds.
   * The only place they're ever printed (in stock code) is SPELL_IDENTIFY. */
  if (GET_SEX(ch) == SEX_MALE)
  {
    GET_WEIGHT(ch) = rand_number(120, 180);
    GET_HEIGHT(ch) = rand_number(160, 200); /* 5'4" - 6'8" */
  }
  else
  {
    GET_WEIGHT(ch) = rand_number(100, 160);
    GET_HEIGHT(ch) = rand_number(150, 180); /* 5'0" - 6'0" */
  }

  GET_REAL_SIZE(ch) = SIZE_MEDIUM;

  if (GET_RACE(ch) != RACE_UNDEFINED && !race_is_creation_eligible(GET_RACE(ch)))
    GET_REAL_RACE(ch) = RACE_UNDEFINED;

  if ((i = (int)get_ptable_by_name(GET_NAME(ch))) != -1)
    player_table[i].id = GET_IDNUM(ch) = ++top_idnum;
  else
    log("SYSERR: init_char: Character '%s' not found in player table.", GET_NAME(ch));

  for (i = 1; i <= MAX_SKILLS; i++)
  {
    if (GET_LEVEL(ch) < LVL_IMPL)
      SET_SKILL(ch, i, 0);
    else
      SET_SKILL(ch, i, 100);
  }

  for (i = 1; i <= MAX_ABILITIES; i++)
  {
    if (GET_LEVEL(ch) < LVL_IMPL)
      SET_ABILITY(ch, i, 0);
    else
      SET_ABILITY(ch, i, 40);
  }

  for (i = 0; i < AF_ARRAY_MAX; i++)
    AFF_FLAGS(ch)
  [i] = 0;

  for (i = 0; i < NUM_OF_SAVING_THROWS; i++)
    GET_REAL_SAVE(ch, i) = 0;

  for (i = 0; i < NUM_DAM_TYPES; i++)
    GET_REAL_RESISTANCES(ch, i) = 0;

  ch->real_abils.str_add = 0;
  GET_REAL_STR(ch) = 3;
  GET_REAL_CON(ch) = 3;
  GET_REAL_DEX(ch) = 3;
  GET_REAL_INT(ch) = 3;
  GET_REAL_CHA(ch) = 3;
  GET_REAL_WIS(ch) = 3;

  for (i = 0; i < 3; i++)
    /* NOLINTNEXTLINE(bugprone-narrowing-conversions) -- -1 and 24 fit in sbyte */
    GET_COND(ch, i) = (GET_LEVEL(ch) == LVL_IMPL ? -1 : 24);

  GET_LOADROOM(ch) = NOWHERE;
  GET_SCREEN_WIDTH(ch) = PAGE_WIDTH;

  /* Set Beginning Toggles Here */
  SET_BIT_AR(PRF_FLAGS(ch), PRF_AUTOEXIT);
  if (ch->desc)
    if (ch->desc->pProtocol->pVariables[eMSDP_ANSI_COLORS] ||
        ch->desc->pProtocol->pVariables[eMSDP_256_COLORS])
    {
      SET_BIT_AR(PRF_FLAGS(ch), PRF_COLOR_1);
      SET_BIT_AR(PRF_FLAGS(ch), PRF_COLOR_2);
    }
  SET_BIT_AR(PRF_FLAGS(ch), PRF_DISPHP);
  SET_BIT_AR(PRF_FLAGS(ch), PRF_DISPMOVE);
  SET_BIT_AR(PRF_FLAGS(ch), PRF_DISPACTIONS);

  // automap toggled on -zusuk
  SET_BIT_AR(PRF_FLAGS(ch), PRF_AUTOMAP);

  // fresh start on casting data
  resetCastingData(ch);

  // fresh start on auto-crafting data
  reset_acraft(ch);

  // fresh start on mem data
  destroy_spell_prep_queue(ch);
  destroy_innate_magic_queue(ch);
  destroy_spell_collection(ch);
  destroy_known_spells(ch);

  // make sure no cloudkills, incendiary
  CLOUDKILL(ch) = 0;
  DOOM(ch) = 0;
  INCENDIARY(ch) = 0;
  TENACIOUS_PLAGUE(ch) = 0;

  /* more inits */
  FIGHTING(ch) = NULL;
  GRAPPLE_TARGET(ch) = NULL;
  GRAPPLE_ATTACKER(ch) = NULL;
  SITTING(ch) = NULL;
  NEXT_SITTING(ch) = NULL;
  RIDING(ch) = NULL;
  RIDDEN_BY(ch) = NULL;
  POOFIN(ch) = NULL;
  POOFOUT(ch) = NULL;
  IS_CARRYING_W(ch) = 0;
  IS_CARRYING_N(ch) = 0;
  TIMER(ch) = 0;
  TOTAL_DEFENSE(ch) = 0;
  MOUNTED_BLOCKS_LEFT(ch) = 0;
  DEFLECT_ARROWS_LEFT(ch) = 0;
  GET_WIMP_LEV(ch) = 0;
  GET_FREEZE_LEV(ch) = 0;
  GET_INVIS_LEV(ch) = 0;
  GET_BAD_PWS(ch) = 0;
  for (i = 0; i < MAX_CLASSES; i++)
    GET_SPEC_ABIL(ch, i) = 0;
  for (i = 0; i < MAX_ENEMIES; i++)
    GET_FAVORED_ENEMY(ch, i) = 0;
  GUARDING(ch) = NULL;
  SHADOWING(ch) = NULL;
  ACCOMPANYING(ch) = NULL;
  GET_TOTAL_AOO(ch) = 0;

  /* A new character has nothing to convert. */
  GET_CRAFT_MIGRATION(ch) = CRAFT_MIGRATION_CURRENT;

  /* Initialize stage data for stage-based leveling (Step 3) */
  init_stage_data(ch);

  /* Initialize perk points array */
  for (i = 0; i < NUM_CLASSES; i++)
  {
    ch->player_specials->saved.perk_points[i] = 0;
  }

  /* Initialize moon bonus spells for arcane casters */
  init_moon_bonus_spells(ch);
}

/* returns the real number of the room with given virtual number */
room_rnum real_room(room_vnum vnum)
{
  room_rnum bot, top, mid;

  bot = 0;
  top = top_of_world;

  if (world[bot].number > vnum || world[top].number < vnum)
    return (NOWHERE);

  /* perform binary search on world-table */
  while (bot <= top)
  {
    mid = (bot + top) / 2;

    // if ((world + mid)->number == vnum)
    if ((world[mid]).number == vnum)
      return (mid);
    // if ((world + mid)->number > vnum)
    if ((world[mid]).number > vnum)
      top = mid - 1;
    else
      bot = mid + 1;
  }
  return (NOWHERE);
}

/* returns the real number of the monster with given virtual number */
mob_rnum real_mobile(mob_vnum vnum)
{
  mob_rnum bot, top, mid;

  bot = 0;
  top = top_of_mobt;

  /* quickly reject out-of-range vnums */
  if (mob_index[bot].vnum > vnum || mob_index[top].vnum < vnum)
    return (NOBODY);

  /* perform binary search on mob-table */
  while (bot <= top)
  {
    mid = (bot + top) / 2;

    if ((mob_index + mid)->vnum == vnum)
      return (mid);
    if ((mob_index + mid)->vnum > vnum)
      top = mid - 1;
    else
      bot = mid + 1;
  }
  return (NOBODY);
}

/* returns the real number of the object with given virtual number */
obj_rnum real_object(obj_vnum vnum)
{
  obj_rnum bot, top, mid;

  bot = 0;
  top = top_of_objt;

  /* quickly reject out-of-range vnums */
  if (obj_index[bot].vnum > vnum || obj_index[top].vnum < vnum)
    return (NOTHING);

  /* perform binary search on obj-table */
  while (bot <= top)
  {
    mid = (bot + top) / 2;

    if ((obj_index + mid)->vnum == vnum)
      return (mid);
    if ((obj_index + mid)->vnum > vnum)
      top = mid - 1;
    else
      bot = mid + 1;
  }

  return (NOTHING);
}

/* returns the real number of the zone with given virtual number */
zone_rnum real_zone(zone_vnum vnum)
{
  zone_rnum bot, top, mid;

  bot = 0;
  top = top_of_zone_table;

  if (zone_table[bot].number > vnum || zone_table[top].number < vnum)
    return (NOWHERE);

  /* perform binary search on zone-table */
  while (bot <= top)
  {
    mid = (bot + top) / 2;

    if ((zone_table + mid)->number == vnum)
      return (mid);
    if ((zone_table + mid)->number > vnum)
      top = mid - 1;
    else
      bot = mid + 1;
  }
  return (NOWHERE);
}

/* returns the real number of the region with given virtual number */
region_rnum real_region(region_vnum vnum)
{
  region_rnum bot, top, mid;

  /* Check if region_table is NULL or empty */
  if (!region_table || top_of_region_table == NOWHERE)
    return (NOWHERE);

  bot = 0;
  top = top_of_region_table;

  if (region_table[bot].vnum > vnum || region_table[top].vnum < vnum)
    return (NOWHERE);

  /* perform binary search on zone-table */
  while (bot <= top)
  {
    mid = (bot + top) / 2;
    if ((region_table + mid)->vnum == vnum)
      return (mid);
    if ((region_table + mid)->vnum > vnum)
      top = mid - 1;
    else
      bot = mid + 1;
  }
  return (NOWHERE);
}

path_rnum real_path(path_vnum vnum)
{
  region_rnum bot, top, mid;

  if (path_table == NULL || top_of_path_table == NOWHERE)
    return (NOWHERE);

  bot = 0;
  top = top_of_path_table;

  if (path_table[bot].vnum > vnum || path_table[top].vnum < vnum)
    return (NOWHERE);

  /* perform binary search on zone-table */
  while (bot <= top)
  {
    mid = (bot + top) / 2;
    if ((path_table + mid)->vnum == vnum)
      return (mid);
    if ((path_table + mid)->vnum > vnum)
      top = mid - 1;
    else
      bot = mid + 1;
  }
  return (NOWHERE);
}

/* Extend later to include more checks and add checks for unknown bitvectors. */
static int check_object(struct obj_data *obj)
{
  char objname[MAX_INPUT_LENGTH + 32];
  int error = FALSE, y;
  char buf1[MAX_INPUT_LENGTH] = {'\0'};

  /* stripping colors for SYSLOG -zusuk; an empty short description reads back
   * as NULL, and the diagnostics below must still name the object. */
  strncpy(buf1, obj->short_description ? obj->short_description : "<no short description>",
          sizeof(buf1) - 1);
  buf1[sizeof(buf1) - 1] = '\0';
  strip_colors(buf1);

  if (GET_OBJ_WEIGHT(obj) < 0 && (error = TRUE))
    log("SYSERR: Object #%u (%s) has negative weight (%d).", GET_OBJ_VNUM(obj), buf1,
        GET_OBJ_WEIGHT(obj));

  if (GET_OBJ_RENT(obj) < 0 && (error = TRUE))
    log("SYSERR: Object #%u (%s) has negative cost/day (%d).", GET_OBJ_VNUM(obj), buf1,
        GET_OBJ_RENT(obj));

  snprintf(objname, sizeof(objname), "Object #%u (%s)", GET_OBJ_VNUM(obj), buf1);
  for (y = 0; y < TW_ARRAY_MAX; y++)
  {
    error |= check_bitvector_names(GET_OBJ_WEAR(obj)[y], wear_bits_count, objname, "object wear");
    error |=
        check_bitvector_names(GET_OBJ_EXTRA(obj)[y], extra_bits_count, objname, "object extra");
    error |= check_bitvector_names(GET_OBJ_AFFECT(obj)[y], affected_bits_count, objname,
                                   "object affect");
  }

  if (OBJ_FLAGGED(obj, ITEM_TRAPPED) && !rol_object_trap_values_are_valid(obj))
  {
    error = TRUE;
    log("SYSERR: Object #%u (%s) has an invalid ITEM_TRAPPED payload in values 10..15.",
        GET_OBJ_VNUM(obj), buf1);
  }

  switch (GET_OBJ_TYPE(obj))
  {
  case ITEM_DRINKCON:
  {
    char onealias[MAX_INPUT_LENGTH] = {'\0'}, *space = strrchr(obj->name, ' ');

    strlcpy(onealias, space ? space + 1 : obj->name, sizeof(onealias));

    /* i don't see why this is an issue, I turned off the reporting since
       it fills our logs with errors -zusuk */
    if (search_block(onealias, drinknames, TRUE) < 0 && (error = TRUE))
    {
      /*
        log("SYSERR: Object #%d (%s) doesn't have drink type as last keyword. (%s)",
              GET_OBJ_VNUM(obj), buf1, obj->name);
         */
    }
  }
    [[fallthrough]];
  case ITEM_FOUNTAIN:
    if ((GET_OBJ_VAL(obj, 0) > 0) && (GET_OBJ_VAL(obj, 1) > GET_OBJ_VAL(obj, 0) && (error = TRUE)))
    {
      /* commented out to reduce spam -zusuk */
      /*
        log("SYSERR: Object #%d (%s) contains (%d) more than maximum (%d).",
              GET_OBJ_VNUM(obj), buf1,
              GET_OBJ_VAL(obj, 1), GET_OBJ_VAL(obj, 0));
         */
    }
    break;
  case ITEM_SCROLL:
  case ITEM_POTION:
    error |= check_object_level(obj, 0);
    error |= check_object_spell_number(obj, 1);
    error |= check_object_spell_number(obj, 2);
    error |= check_object_spell_number(obj, 3);
    break;
  case ITEM_WAND:
  case ITEM_STAFF:
    error |= check_object_level(obj, 0);
    error |= check_object_spell_number(obj, 3);
    if (GET_OBJ_VAL(obj, 2) > GET_OBJ_VAL(obj, 1) && (error = TRUE))
      log("SYSERR: Object #%u (%s) has more charges (%d) than maximum (%d).", GET_OBJ_VNUM(obj),
          buf1, GET_OBJ_VAL(obj, 2), GET_OBJ_VAL(obj, 1));
    break;
  case ITEM_NOTE:
    if (obj->ex_description)
    {
      char onealias[MAX_INPUT_LENGTH] = {'\0'}, *next_name;
      next_name = any_one_arg(obj->name, onealias);
      do
      {
        if (find_exdesc(onealias, obj->ex_description) && (error = TRUE))
        {
          /* I am not sure why this is a problem, removed to reduce log spam -Zusuk */
          /*
            log("SYSERR: Object #%d (%s) is type NOTE and has extra description with same name. (%s)",
                    GET_OBJ_VNUM(obj), buf1, obj->name);
             */
        }
        next_name = any_one_arg(next_name, onealias);
      } while (*onealias);
    }
    break;
  case ITEM_FURNITURE:
    if (GET_OBJ_VAL(obj, 1) > GET_OBJ_VAL(obj, 0) && (error = TRUE))
      log("SYSERR: Object #%u (%s) contains (%d) more than maximum (%d).", GET_OBJ_VNUM(obj), buf1,
          GET_OBJ_VAL(obj, 1), GET_OBJ_VAL(obj, 0));
    break;
  default:
    break;
  }

  return (error);
}

static int check_object_spell_number(struct obj_data *obj, int val)
{
  int error = FALSE;
  const char *spellname;

  if (GET_OBJ_VAL(obj, val) == -1 || GET_OBJ_VAL(obj, val) == 0) /* no spell */
    return (error);

  /* Check for negative spells, spells beyond the top define, and any spell
   * which is actually a skill. */
  if (GET_OBJ_VAL(obj, val) < 0)
    error = TRUE;
  if (GET_OBJ_VAL(obj, val) > TOP_SKILL_DEFINE)
    error = TRUE;
  if (GET_OBJ_VAL(obj, val) > MAX_SPELLS && GET_OBJ_VAL(obj, val) < TOP_SKILL_DEFINE)
    error = TRUE;
  if (error)
    log("SYSERR: Object #%u (%s) has out of range spell #%d.", GET_OBJ_VNUM(obj),
        obj->short_description, GET_OBJ_VAL(obj, val));

  if (scheck) /* Spell names don't exist in syntax check mode. */
    return (error);

  /* Now check for unnamed spells. */
  spellname = spell_name(GET_OBJ_VAL(obj, val));

  if ((spellname == unused_spellname || !str_cmp("UNDEFINED", spellname)) && (error = TRUE))
    log("SYSERR: Object #%u (%s) uses '%s' spell #%d.", GET_OBJ_VNUM(obj), obj->short_description,
        spellname, GET_OBJ_VAL(obj, val));

  return (error);
}

static int check_object_level(struct obj_data *obj, int val)
{
  int error = FALSE;

  if ((GET_OBJ_VAL(obj, val) < 0 || GET_OBJ_VAL(obj, val) > LVL_IMPL) && (error = TRUE))
    log("SYSERR: Object #%u (%s) has out of range level #%d.", GET_OBJ_VNUM(obj),
        obj->short_description, GET_OBJ_VAL(obj, val));

  return (error);
}

static int check_bitvector_names(bitvector_t bits, size_t namecount, const char *whatami,
                                 const char *whatbits)
{
  const size_t bit_count = sizeof(bitvector_t) * CHAR_BIT;
  unsigned int flagnum;
  bool error = FALSE;

  /* Flag arrays store each serialized chunk as int.  Normalize a promoted bit
   * 31 before checking so its sign extension is not mistaken for bits 32-63. */
  bits = (bitvector_t)(unsigned int)bits;

  /* See if any bits are set above the ones we know about. */
  if (namecount >= bit_count || (bits >> namecount) == 0)
    return (FALSE);

  for (flagnum = (unsigned int)namecount; (size_t)flagnum < bit_count; flagnum++)
    if (((bitvector_t)1 << flagnum) & bits)
    {
      log("SYSERR: %s has unknown %s flag, bit %u (0 through %d known).", whatami, whatbits,
          flagnum, (int)namecount - 1);
      error = TRUE;
    }

  return (error);
}

static void load_default_config(void)
{
  /* This function is called only once, at boot-time. We assume config_info is
   * empty. -Welcor */
  /* Game play options. */
  CONFIG_PK_ALLOWED = pk_allowed;
  CONFIG_PT_ALLOWED = pt_allowed;
  CONFIG_LEVEL_CAN_SHOUT = level_can_shout;
  CONFIG_HOLLER_MOVE_COST = holler_move_cost;
  CONFIG_TUNNEL_SIZE = tunnel_size;
  CONFIG_MAX_EXP_GAIN = max_exp_gain;
  CONFIG_MAX_EXP_LOSS = max_exp_loss;
  CONFIG_EXP_LEVEL_DIFFERENCE = exp_level_difference;
  CONFIG_EXPERIENCE_MULTIPLIER = experience_multiplier;
  CONFIG_MAX_NPC_CORPSE_TIME = max_npc_corpse_time;
  CONFIG_MAX_PC_CORPSE_TIME = max_pc_corpse_time;
  CONFIG_IDLE_VOID = idle_void;
  CONFIG_IDLE_RENT_TIME = idle_rent_time;
  CONFIG_IDLE_MAX_LEVEL = idle_max_level;
  CONFIG_DTS_ARE_DUMPS = dts_are_dumps;
  CONFIG_LOAD_INVENTORY = load_into_inventory;
  free(CONFIG_OK);
  CONFIG_OK = strdup(OK);
  free(CONFIG_HUH);
  CONFIG_HUH = strdup(HUH);
  free(CONFIG_NOPERSON);
  CONFIG_NOPERSON = strdup(NOPERSON);
  free(CONFIG_NOEFFECT);
  CONFIG_NOEFFECT = strdup(NOEFFECT);
  CONFIG_TRACK_T_DOORS = track_through_doors;
  CONFIG_NO_MORT_TO_IMMORT = no_mort_to_immort;
  CONFIG_DISP_CLOSED_DOORS = display_closed_doors;
  CONFIG_PROTOCOL_NEGOTIATION = protocol_negotiation;
  CONFIG_SPECIAL_IN_COMM = special_in_comm;
  CONFIG_DIAGONAL_DIRS = diagonal_dirs;
  CONFIG_MAP = map_option;
  CONFIG_MAP_SIZE = default_map_size;
  CONFIG_MINIMAP_SIZE = default_minimap_size;
  CONFIG_SCRIPT_PLAYERS = script_players;
  CONFIG_MIN_POP_TO_CLAIM = min_pop_to_claim;
  CONFIG_USE_INTRO_SYSTEM = use_introduction_system;
  CONFIG_PERK_SYSTEM = perk_system;
  CONFIG_DEBUG_MODE = debug_mode;

  /* Rent / crashsave options. */
  CONFIG_FREE_RENT = free_rent;
  CONFIG_MAX_OBJ_SAVE = max_obj_save;
  CONFIG_MIN_RENT_COST = min_rent_cost;
  CONFIG_AUTO_SAVE = auto_save;
  CONFIG_AUTOSAVE_TIME = autosave_time;
  CONFIG_CRASH_TIMEOUT = crash_file_timeout;
  CONFIG_RENT_TIMEOUT = rent_file_timeout;

  /* Room numbers. */
  CONFIG_MORTAL_START = mortal_start_room;
  CONFIG_IMMORTAL_START = immort_start_room;
  CONFIG_FROZEN_START = frozen_start_room;
  CONFIG_DON_ROOM_1 = donation_room_1;
  CONFIG_DON_ROOM_2 = donation_room_2;
  CONFIG_DON_ROOM_3 = donation_room_3;

  /* Game operation options. */
  CONFIG_DFLT_PORT = DFLT_PORT;

  /* The defaults may be loaded again (a reload, or a harness); release the
   * strings of the previous call instead of abandoning them. */
  free(CONFIG_DFLT_IP);
  if (DFLT_IP)
    CONFIG_DFLT_IP = strdup(DFLT_IP);
  else
    CONFIG_DFLT_IP = NULL;

  free(CONFIG_DFLT_DIR);
  CONFIG_DFLT_DIR = strdup(DFLT_DIR);

  free(CONFIG_LOGNAME);
  if (LOGNAME)
    CONFIG_LOGNAME = strdup(LOGNAME);
  else
    CONFIG_LOGNAME = NULL;

  CONFIG_MAX_PLAYING = max_playing;
  CONFIG_MAX_FILESIZE = max_filesize;
  CONFIG_MAX_BAD_PWS = max_bad_pws;
  CONFIG_SITEOK_ALL = siteok_everyone;
  CONFIG_NS_IS_SLOW = nameserver_is_slow;
  CONFIG_NEW_SOCIALS = use_new_socials;
  CONFIG_OLC_SAVE = auto_save_olc;
  free(CONFIG_MENU);
  CONFIG_MENU = strdup(MENU);
  free(CONFIG_WELC_MESSG);
  CONFIG_WELC_MESSG = strdup(WELC_MESSG);
  free(CONFIG_START_MESSG);
  CONFIG_START_MESSG = strdup(START_MESSG);
  CONFIG_MEDIT_ADVANCED = medit_advanced_stats;
  CONFIG_IBT_AUTOSAVE = ibt_autosave;
  /* Autowiz options. */
  CONFIG_USE_AUTOWIZ = use_autowiz;
  CONFIG_MIN_WIZLIST_LEV = min_wizlist_lev;

  /* Happy hour stuff */
  CONFIG_HAPPY_HOUR_CHANCE = happy_hour_chance;
  CONFIG_HAPPY_HOUR_EXP = happy_hour_exp_bonus;
  CONFIG_HAPPY_HOUR_QP = happy_hour_qp_bonus;
  CONFIG_HAPPY_HOUR_GOLD = happy_hour_gold_bonus;
  CONFIG_HAPPY_HOUR_TREASURE = happy_hour_treasure_bonus;

  /* Mob Stats - Initialize to 100% (normal) */
  CONFIG_MOB_WARRIORS_HP = 100;
  CONFIG_MOB_WARRIORS_AC = 100;
  CONFIG_MOB_WARRIORS_AB = 100;
  CONFIG_MOB_WARRIORS_DB = 100;
  CONFIG_MOB_WARRIORS_ST = 100;
  CONFIG_MOB_WARRIORS_AS = 100;
  CONFIG_MOB_WARRIORS_GOLD = 100;

  CONFIG_MOB_ARCANE_HP = 100;
  CONFIG_MOB_ARCANE_AC = 100;
  CONFIG_MOB_ARCANE_AB = 100;
  CONFIG_MOB_ARCANE_DB = 100;
  CONFIG_MOB_ARCANE_ST = 100;
  CONFIG_MOB_ARCANE_AS = 100;
  CONFIG_MOB_ARCANE_GOLD = 100;

  CONFIG_MOB_DIVINE_HP = 100;
  CONFIG_MOB_DIVINE_AC = 100;
  CONFIG_MOB_DIVINE_AB = 100;
  CONFIG_MOB_DIVINE_DB = 100;
  CONFIG_MOB_DIVINE_ST = 100;
  CONFIG_MOB_DIVINE_AS = 100;
  CONFIG_MOB_DIVINE_GOLD = 100;

  CONFIG_MOB_ROGUES_HP = 100;
  CONFIG_MOB_ROGUES_AC = 100;
  CONFIG_MOB_ROGUES_AB = 100;
  CONFIG_MOB_ROGUES_DB = 100;
  CONFIG_MOB_ROGUES_ST = 100;
  CONFIG_MOB_ROGUES_AS = 100;
  CONFIG_MOB_ROGUES_GOLD = 100;

  /* Extra game options - defaults to 0 (Full for exp options) */
  CONFIG_BAG_SYSTEM = 0;
  CONFIG_LANDMARK_SYSTEM = 0;
  CONFIG_NEW_PLAYER_GEAR = 0;
  CONFIG_ALLOW_CEXCHANGE = 0;
  CONFIG_WILDERNESS_SYSTEM = 0;
  CONFIG_VESSEL_SYSTEM = 0;
  CONFIG_VESSEL_OWNER_CAP = VESSEL_OWNER_CAP_DEFAULT;
  CONFIG_MELEE_EXP_OPTION = 0;       /* 0 = Full */
  CONFIG_SPELL_CAST_EXP_OPTION = 0;  /* 0 = Full */
  CONFIG_SPELLCASTING_TIME_MODE = 0; /* 0 = Standard action */
  CONFIG_ARCANE_MOON_PHASES = 0;     /* 0 = OFF, 1 = ON */
  CONFIG_AUTO_DL_MUDLET_PACKAGE = 0; /* 0 = No, 1 = Yes */
}

void load_config(void)
{
  FILE *fl;
  char buf[MAX_INPUT_LENGTH] = {'\0'};

  /* The defaults are not loaded yet, so the fallback directory is the built-in
   * default that they would name. */
  snprintf(buf, sizeof(buf), "%s/%s", DFLT_DIR, CONFIG_CONFFILE);
  if (!(fl = fopen(CONFIG_CONFFILE, "r")) && !(fl = fopen(buf, "r")))
  {
    load_default_config();
    snprintf(buf, sizeof(buf), "No %s file, using defaults", CONFIG_CONFFILE);
    perror(buf);
    return;
  }

  load_config_stream(fl);
  fclose(fl);
}

/* Load the defaults, then the settings the open stream holds over them. */
void load_config_stream(FILE *fl)
{
  char line[MAX_STRING_LENGTH] = {'\0'};
  char tag[MAX_INPUT_LENGTH] = {'\0'};
  int num = 0;
  double fl_num = 0.0;
  char buf[MAX_INPUT_LENGTH] = {'\0'};

  load_default_config();

  /* Load the game configuration file. */
  while (get_line(fl, line))
  {
    split_argument(line, tag);
    num = parse_int(line);
    strict_sscanf(line, "%lf", &fl_num); /*grab a float number */

    switch (LOWER(*tag))
    {
    case 'a':
      if (!str_cmp(tag, "auto_save"))
        CONFIG_AUTO_SAVE = num;
      else if (!str_cmp(tag, "autosave_time"))
        CONFIG_AUTOSAVE_TIME = num;
      else if (!str_cmp(tag, "auto_save_olc"))
        CONFIG_OLC_SAVE = num;
      else if (!str_cmp(tag, "arcane_spell_damage"))
        CONFIG_ARCANE_DAMAGE = num;
      else if (!str_cmp(tag, "ac_cap"))
        CONFIG_PLAYER_AC_CAP = num;
      else if (!str_cmp(tag, "arcane_mem_times"))
        CONFIG_ARCANE_PREP_TIME = num;
      else if (!str_cmp(tag, "alchemy_mem_times"))
        CONFIG_ALCHEMY_PREP_TIME = num;
      else if (!str_cmp(tag, "allow_cexchange"))
        CONFIG_ALLOW_CEXCHANGE = (ubyte)num;
      else if (!str_cmp(tag, "arcane_moon_phases"))
        CONFIG_ARCANE_MOON_PHASES = (ubyte)num;
      else if (!str_cmp(tag, "auto_dl_mudlet_package"))
        CONFIG_AUTO_DL_MUDLET_PACKAGE = (ubyte)num;
      break;

    case 'b':
      if (!str_cmp(tag, "bag_system"))
        CONFIG_BAG_SYSTEM = (ubyte)num;
      break;

    case 'c':
      if (!str_cmp(tag, "crash_file_timeout"))
        CONFIG_CRASH_TIMEOUT = num;
      break;

    case 'd':
      if (!str_cmp(tag, "debug_mode"))
        CONFIG_DEBUG_MODE = num;
      else if (!str_cmp(tag, "display_closed_doors"))
        CONFIG_DISP_CLOSED_DOORS = num;
      else if (!str_cmp(tag, "diagonal_dirs"))
        CONFIG_DIAGONAL_DIRS = num;
      else if (!str_cmp(tag, "dts_are_dumps"))
        CONFIG_DTS_ARE_DUMPS = num;
      else if (!str_cmp(tag, "divine_mem_times"))
        CONFIG_DIVINE_PREP_TIME = num;
      else if (!str_cmp(tag, "death_exp_loss_penalty"))
        CONFIG_DEATH_EXP_LOSS = num;
      else if (!str_cmp(tag, "donation_room_1"))
        if (num == -1)
          CONFIG_DON_ROOM_1 = NOWHERE;
        else
          CONFIG_DON_ROOM_1 = num;
      else if (!str_cmp(tag, "donation_room_2"))
        if (num == -1)
          CONFIG_DON_ROOM_2 = NOWHERE;
        else
          CONFIG_DON_ROOM_2 = num;
      else if (!str_cmp(tag, "donation_room_3"))
        if (num == -1)
          CONFIG_DON_ROOM_3 = NOWHERE;
        else
          CONFIG_DON_ROOM_3 = num;
      else if (!str_cmp(tag, "dflt_dir"))
      {
        if (CONFIG_DFLT_DIR)
          free(CONFIG_DFLT_DIR);
        if (*line)
          CONFIG_DFLT_DIR = strdup(line);
        else
          CONFIG_DFLT_DIR = strdup(DFLT_DIR);
      }
      else if (!str_cmp(tag, "dflt_ip"))
      {
        if (CONFIG_DFLT_IP)
          free(CONFIG_DFLT_IP);
        if (*line)
          CONFIG_DFLT_IP = strdup(line);
        else
          CONFIG_DFLT_IP = NULL;
      }
      else if (!str_cmp(tag, "dflt_port"))
        CONFIG_DFLT_PORT = (ush_int)num;
      else if (!str_cmp(tag, "default_map_size"))
        CONFIG_MAP_SIZE = num;
      else if (!str_cmp(tag, "default_minimap_size"))
        CONFIG_MINIMAP_SIZE = num;
      else if (!str_cmp(tag, "divine_spell_damage"))
        CONFIG_DIVINE_DAMAGE = num;
      break;

    case 'e':
      if (!str_cmp(tag, "extra_level_hp"))
        CONFIG_EXTRA_PLAYER_HP_PER_LEVEL = num;
      else if (!str_cmp(tag, "extra_level_mv"))
        CONFIG_EXTRA_PLAYER_MV_PER_LEVEL = num;
      else if (!str_cmp(tag, "exp_level_difference"))
        CONFIG_EXP_LEVEL_DIFFERENCE = num;
      else if (!str_cmp(tag, "experience_multiplier"))
        CONFIG_EXPERIENCE_MULTIPLIER = num;
      break;

    case 'f':
      if (!str_cmp(tag, "free_rent"))
        CONFIG_FREE_RENT = num;
      else if (!str_cmp(tag, "frozen_start_room"))
        CONFIG_FROZEN_START = num;
      break;

    case 'h':
      if (!str_cmp(tag, "holler_move_cost"))
        CONFIG_HOLLER_MOVE_COST = num;
      else if (!str_cmp(tag, "huh"))
      {
        char *replacement = NULL;
        size_t len = strlen(line);

        CREATE(replacement, char, len + 3);
        snprintf(replacement, len + 3, "%s\r\n", line);
        free(CONFIG_HUH);
        CONFIG_HUH = replacement;
      }
      else if (!str_cmp(tag, "happy_hour_chance"))
        CONFIG_HAPPY_HOUR_CHANCE = num;
      else if (!str_cmp(tag, "happy_hour_exp_bonus"))
        CONFIG_HAPPY_HOUR_EXP = num;
      else if (!str_cmp(tag, "happy_hour_qp_bonus"))
        CONFIG_HAPPY_HOUR_QP = num;
      else if (!str_cmp(tag, "happy_hour_gold_bonus"))
        CONFIG_HAPPY_HOUR_GOLD = num;
      else if (!str_cmp(tag, "happy_hour_treasure_bonus"))
        CONFIG_HAPPY_HOUR_TREASURE = num;
      break;

    case 'i':
      if (!str_cmp(tag, "idle_void"))
        CONFIG_IDLE_VOID = num;
      else if (!str_cmp(tag, "idle_rent_time"))
        CONFIG_IDLE_RENT_TIME = num;
      else if (!str_cmp(tag, "idle_max_level"))
        CONFIG_IDLE_MAX_LEVEL = num;
      else if (!str_cmp(tag, "immort_start_room"))
        CONFIG_IMMORTAL_START = num;
      else if (!str_cmp(tag, "ibt_autosave"))
        CONFIG_IBT_AUTOSAVE = num;
      break;

    case 'l':
      if (!str_cmp(tag, "landmark_system"))
        CONFIG_LANDMARK_SYSTEM = (ubyte)num;
      if (!str_cmp(tag, "level_can_shout"))
        CONFIG_LEVEL_CAN_SHOUT = num;
      else if (!str_cmp(tag, "load_into_inventory"))
        CONFIG_LOAD_INVENTORY = num;
      else if (!str_cmp(tag, "logname"))
      {
        if (CONFIG_LOGNAME)
          free(CONFIG_LOGNAME);
        if (*line)
          CONFIG_LOGNAME = strdup(line);
        else
          CONFIG_LOGNAME = NULL;
      }
      break;

    case 'm':
      if (!str_cmp(tag, "max_bad_pws"))
        CONFIG_MAX_BAD_PWS = num;
      else if (!str_cmp(tag, "max_exp_gain"))
        CONFIG_MAX_EXP_GAIN = num;
      else if (!str_cmp(tag, "max_exp_loss"))
        CONFIG_MAX_EXP_LOSS = num;
      else if (!str_cmp(tag, "max_filesize"))
        CONFIG_MAX_FILESIZE = num;
      else if (!str_cmp(tag, "max_npc_corpse_time"))
        CONFIG_MAX_NPC_CORPSE_TIME = num;
      else if (!str_cmp(tag, "max_obj_save"))
        CONFIG_MAX_OBJ_SAVE = num;
      else if (!str_cmp(tag, "max_pc_corpse_time"))
        CONFIG_MAX_PC_CORPSE_TIME = num;
      else if (!str_cmp(tag, "max_playing"))
        CONFIG_MAX_PLAYING = num;
      else if (!str_cmp(tag, "menu"))
      {
        /* fread_string() ends the boot on a malformed string; never leave the
         * freed pointer behind for a later default reload to free again. */
        free(CONFIG_MENU);
        CONFIG_MENU = NULL;
        strncpy(buf, "Reading menu in load_config()", sizeof(buf));
        CONFIG_MENU = fread_string(fl, buf);
        parse_at(CONFIG_MENU);
      }
      else if (!str_cmp(tag, "min_rent_cost"))
        CONFIG_MIN_RENT_COST = num;
      else if (!str_cmp(tag, "min_wizlist_lev"))
        CONFIG_MIN_WIZLIST_LEV = num;
      else if (!str_cmp(tag, "mortal_start_room"))
        CONFIG_MORTAL_START = num;
      else if (!str_cmp(tag, "map_option"))
        CONFIG_MAP = num;
      else if (!str_cmp(tag, "medit_advanced_stats"))
        CONFIG_MEDIT_ADVANCED = num;
      else if (!str_cmp(tag, "min_pop_to_claim"))
        CONFIG_MIN_POP_TO_CLAIM = fl_num;
      else if (!str_cmp(tag, "mob_warriors_hp"))
        CONFIG_MOB_WARRIORS_HP = num;
      else if (!str_cmp(tag, "mob_warriors_ac"))
        CONFIG_MOB_WARRIORS_AC = num;
      else if (!str_cmp(tag, "mob_warriors_ab"))
        CONFIG_MOB_WARRIORS_AB = num;
      else if (!str_cmp(tag, "mob_warriors_db"))
        CONFIG_MOB_WARRIORS_DB = num;
      else if (!str_cmp(tag, "mob_warriors_st"))
        CONFIG_MOB_WARRIORS_ST = num;
      else if (!str_cmp(tag, "mob_warriors_as"))
        CONFIG_MOB_WARRIORS_AS = num;
      else if (!str_cmp(tag, "mob_warriors_gold"))
        CONFIG_MOB_WARRIORS_GOLD = num;
      else if (!str_cmp(tag, "mob_arcane_hp"))
        CONFIG_MOB_ARCANE_HP = num;
      else if (!str_cmp(tag, "mob_arcane_ac"))
        CONFIG_MOB_ARCANE_AC = num;
      else if (!str_cmp(tag, "mob_arcane_ab"))
        CONFIG_MOB_ARCANE_AB = num;
      else if (!str_cmp(tag, "mob_arcane_db"))
        CONFIG_MOB_ARCANE_DB = num;
      else if (!str_cmp(tag, "mob_arcane_st"))
        CONFIG_MOB_ARCANE_ST = num;
      else if (!str_cmp(tag, "mob_arcane_as"))
        CONFIG_MOB_ARCANE_AS = num;
      else if (!str_cmp(tag, "mob_arcane_gold"))
        CONFIG_MOB_ARCANE_GOLD = num;
      else if (!str_cmp(tag, "mob_divine_hp"))
        CONFIG_MOB_DIVINE_HP = num;
      else if (!str_cmp(tag, "mob_divine_ac"))
        CONFIG_MOB_DIVINE_AC = num;
      else if (!str_cmp(tag, "mob_divine_ab"))
        CONFIG_MOB_DIVINE_AB = num;
      else if (!str_cmp(tag, "mob_divine_db"))
        CONFIG_MOB_DIVINE_DB = num;
      else if (!str_cmp(tag, "mob_divine_st"))
        CONFIG_MOB_DIVINE_ST = num;
      else if (!str_cmp(tag, "mob_divine_as"))
        CONFIG_MOB_DIVINE_AS = num;
      else if (!str_cmp(tag, "mob_divine_gold"))
        CONFIG_MOB_DIVINE_GOLD = num;
      else if (!str_cmp(tag, "mob_rogues_hp"))
        CONFIG_MOB_ROGUES_HP = num;
      else if (!str_cmp(tag, "mob_rogues_ac"))
        CONFIG_MOB_ROGUES_AC = num;
      else if (!str_cmp(tag, "mob_rogues_ab"))
        CONFIG_MOB_ROGUES_AB = num;
      else if (!str_cmp(tag, "mob_rogues_db"))
        CONFIG_MOB_ROGUES_DB = num;
      else if (!str_cmp(tag, "mob_rogues_st"))
        CONFIG_MOB_ROGUES_ST = num;
      else if (!str_cmp(tag, "mob_rogues_as"))
        CONFIG_MOB_ROGUES_AS = num;
      else if (!str_cmp(tag, "mob_rogues_gold"))
        CONFIG_MOB_ROGUES_GOLD = num;
      else if (!str_cmp(tag, "melee_exp_option"))
        CONFIG_MELEE_EXP_OPTION = (ubyte)num;
      break;

    case 'n':
      if (!str_cmp(tag, "nameserver_is_slow"))
        CONFIG_NS_IS_SLOW = num;
      if (!str_cmp(tag, "new_player_gear"))
        CONFIG_NEW_PLAYER_GEAR = (ubyte)num;
      else if (!str_cmp(tag, "no_mort_to_immort"))
        CONFIG_NO_MORT_TO_IMMORT = num;
      else if (!str_cmp(tag, "noperson"))
      {
        char *replacement = NULL;
        size_t len = strlen(line);

        CREATE(replacement, char, len + 3);
        snprintf(replacement, len + 3, "%s\r\n", line);
        free(CONFIG_NOPERSON);
        CONFIG_NOPERSON = replacement;
      }
      else if (!str_cmp(tag, "noeffect"))
      {
        char *replacement = NULL;
        size_t len = strlen(line);

        CREATE(replacement, char, len + 3);
        snprintf(replacement, len + 3, "%s\r\n", line);
        free(CONFIG_NOEFFECT);
        CONFIG_NOEFFECT = replacement;
      }
      break;

    case 'o':
      if (!str_cmp(tag, "ok"))
      {
        char *replacement = NULL;
        size_t len = strlen(line);

        CREATE(replacement, char, len + 3);
        snprintf(replacement, len + 3, "%s\r\n", line);
        free(CONFIG_OK);
        CONFIG_OK = replacement;
      }
      break;

    case 'p':
      if (!str_cmp(tag, "pk_allowed"))
        CONFIG_PK_ALLOWED = num;
      else if (!str_cmp(tag, "protocol_negotiation"))
        CONFIG_PROTOCOL_NEGOTIATION = num;
      else if (!str_cmp(tag, "pt_allowed"))
        CONFIG_PT_ALLOWED = num;
      else if (!str_cmp(tag, "perk_system"))
        CONFIG_PERK_SYSTEM = num;
      else if (!str_cmp(tag, "psionic_power_damage"))
        CONFIG_PSIONIC_DAMAGE = num;
      else if (!str_cmp(tag, "psionic_mem_times"))
        CONFIG_PSIONIC_PREP_TIME = num;
      break;

    case 'r':
      if (!str_cmp(tag, "rent_file_timeout"))
        CONFIG_RENT_TIMEOUT = num;
      break;

    case 's':
      if (!str_cmp(tag, "siteok_everyone"))
        CONFIG_SITEOK_ALL = num;
      else if (!str_cmp(tag, "script_players"))
        CONFIG_SCRIPT_PLAYERS = num;
      else if (!str_cmp(tag, "special_in_comm"))
        CONFIG_SPECIAL_IN_COMM = num;
      else if (!str_cmp(tag, "start_messg"))
      {
        strncpy(buf, "Reading start message in load_config()", sizeof(buf));
        /* fread_string() ends the boot on a malformed string; never leave the
         * freed pointer behind for a later default reload to free again. */
        free(CONFIG_START_MESSG);
        CONFIG_START_MESSG = NULL;
        CONFIG_START_MESSG = fread_string(fl, buf);
        parse_at(CONFIG_START_MESSG);
      }
      else if (!str_cmp(tag, "summon_1_10_hp"))
        CONFIG_SUMMON_LEVEL_1_10_HP = num;
      else if (!str_cmp(tag, "summon_1_10_hit_dam"))
        CONFIG_SUMMON_LEVEL_1_10_HIT_DAM = num;
      else if (!str_cmp(tag, "summon_1_10_ac"))
        CONFIG_SUMMON_LEVEL_1_10_AC = num;
      else if (!str_cmp(tag, "summon_11_20_hp"))
        CONFIG_SUMMON_LEVEL_11_20_HP = num;
      else if (!str_cmp(tag, "summon_11_20_hit_dam"))
        CONFIG_SUMMON_LEVEL_11_20_HIT_DAM = num;
      else if (!str_cmp(tag, "summon_11_20_ac"))
        CONFIG_SUMMON_LEVEL_11_20_AC = num;
      else if (!str_cmp(tag, "summon_21_30_hp"))
        CONFIG_SUMMON_LEVEL_21_30_HP = num;
      else if (!str_cmp(tag, "summon_21_30_hit_dam"))
        CONFIG_SUMMON_LEVEL_21_30_HIT_DAM = num;
      else if (!str_cmp(tag, "summon_21_30_ac"))
        CONFIG_SUMMON_LEVEL_21_30_AC = num;
      else if (!str_cmp(tag, "spell_cast_exp_option"))
        CONFIG_SPELL_CAST_EXP_OPTION = (ubyte)num;
      else if (!str_cmp(tag, "spellcasting_time_mode"))
        CONFIG_SPELLCASTING_TIME_MODE = (ubyte)num;
      break;

    case 't':
      if (!str_cmp(tag, "tunnel_size"))
        CONFIG_TUNNEL_SIZE = num;
      else if (!str_cmp(tag, "track_through_doors"))
        CONFIG_TRACK_T_DOORS = num;
      break;

    case 'u':
      if (!str_cmp(tag, "use_autowiz"))
        CONFIG_USE_AUTOWIZ = num;
      else if (!str_cmp(tag, "use_new_socials"))
        CONFIG_NEW_SOCIALS = num;
      else if (!str_cmp(tag, "use_introduction_system"))
        CONFIG_USE_INTRO_SYSTEM = num;
      break;

    case 'v':
      if (!str_cmp(tag, "vessel_system"))
        CONFIG_VESSEL_SYSTEM = (ubyte)num;
      else if (!str_cmp(tag, "vessel_owner_cap"))
        CONFIG_VESSEL_OWNER_CAP = (ubyte)MAX(VESSEL_OWNER_CAP_MIN, MIN(VESSEL_OWNER_CAP_MAX, num));
      break;

    case 'w':
      if (!str_cmp(tag, "welc_messg"))
      {
        strncpy(buf, "Reading welcome message in load_config()", sizeof(buf));
        /* fread_string() ends the boot on a malformed string; never leave the
         * freed pointer behind for a later default reload to free again. */
        free(CONFIG_WELC_MESSG);
        CONFIG_WELC_MESSG = NULL;
        CONFIG_WELC_MESSG = fread_string(fl, buf);
      }
      else if (!str_cmp(tag, "wilderness_system"))
        CONFIG_WILDERNESS_SYSTEM = (ubyte)num;
      break;

    default:
      break;
    }
  }
}

/* Centralized character creation - Jamdog - 31st December 2007 */

/* If you need a new blank char_data struct, call this          */
struct char_data *new_char()
{
  struct char_data *ch;
  CREATE(ch, struct char_data, 1);
  clear_char(ch);
  CREATE(ch->player_specials, struct player_special_data, 1);
  CREATE(ch->bags, struct bag_data, 1);

  /* Set all required NULL pointers and variables */
  ch->player_specials->saved.completed_quests = NULL;
  ch->player_specials->saved.num_completed_quests = 0;

  /* Initialize score section order to default */
  int i;
  for (i = 0; i < 8; i++)
  {
    ch->player_specials->saved.score_section_order[i] = (byte)i;
  }

  return ch;
}

// status 0 is no happy hour
// status 1 is happy hour started
// status 2 is happy hour ended
void set_db_happy_hour(int status)
{
  if (CONFIG_DFLT_PORT != 4100)
    return;

  char query[LONG_STRING] = {'\0'};

  /* Ensure database connection is active before happy hour operations */
  if (!MYSQL_PING_CONN(conn))
  {
    log("SYSERR: %s: Database connection failed", __func__);
    return;
  }

  snprintf(query, sizeof(query), "DELETE FROM happy_hour_info");

  if (mysql_query(conn, query))
  {
    log("SYSERR: Unable to DELETE from happy_hour_info: %s", mysql_error(conn));
  }

  snprintf(query, sizeof(query), "INSERT INTO happy_hour_info (happy_hour_status) VALUES('%s')",
           status == 0 ? "none" : (status == 1 ? "started" : "ended"));

  if (mysql_query(conn, query))
  {
    log("SYSERR: Unable to INSERT INTO happy_hour_info: %s", mysql_error(conn));
  }
}

void save_objects_to_database(struct char_data *ch __attribute__((unused)))
{
  obj_rnum j;
  int i;
  int zone_num = 0;
  int obj_idnum = 0;
  struct obj_data *obj = NULL;
  struct obj_special_ability *specab;

  char query[MAX_STRING_LENGTH] = {'\0'};
  char temp[255] = {'\0'};
  char bonus[255] = {'\0'};
  char object_name[255] = {'\0'};
  char specific_type[255] = {'\0'};
  char weapon_spell_1[255] = {'\0'};
  char weapon_spell_2[255] = {'\0'};
  char weapon_spell_3[255] = {'\0'};
  char weapon_special_ability[255] = {'\0'};
  char notes[LONG_STRING] = {'\0'};
  char zone_name[255] = {'\0'};

  /* Ensure database connection is active before object database operations */
  if (!MYSQL_PING_CONN(conn))
  {
    log("SYSERR: %s: Database connection failed", __func__);
    return;
  }

  snprintf(query, sizeof(query), "TRUNCATE TABLE object_database_items");
  if (mysql_query(conn, query))
    log("SYSERR: Unable to TRUNCATE TABLE object_database_items: %s", mysql_error(conn));
  snprintf(query, sizeof(query), "TRUNCATE TABLE object_database_bonuses");
  if (mysql_query(conn, query))
    log("SYSERR: Unable to TRUNCATE TABLE object_database_bonuses: %s", mysql_error(conn));
  snprintf(query, sizeof(query), "TRUNCATE TABLE object_database_wear_slots");
  if (mysql_query(conn, query))
    log("SYSERR: Unable to TRUNCATE TABLE object_database_wear_slots: %s", mysql_error(conn));
  snprintf(query, sizeof(query), "TRUNCATE TABLE object_database_obj_flags");
  if (mysql_query(conn, query))
    log("SYSERR: Unable to TRUNCATE TABLE object_database_obj_flags: %s", mysql_error(conn));
  snprintf(query, sizeof(query), "TRUNCATE TABLE object_database_perm_affects");
  if (mysql_query(conn, query))
    log("SYSERR: Unable to TRUNCATE TABLE object_database_perm_affects: %s", mysql_error(conn));

  // We have to do this loop in multiple stages to prevent the MUD from crashing

  for (j = 0; j <= top_of_objt; j++)
  {
    // we have issues with obj vnums above this number.
    // all zones that are made should be below these vnums anyway.
    if (obj_index[j].vnum >= 60000)
      continue;

    obj = read_object(obj_index[j].vnum, VIRTUAL);

    if (!obj)
      continue;

    specific_type[0] = '\0';
    switch (GET_OBJ_TYPE(obj))
    {
    case ITEM_WEAPON:
      snprintf(specific_type, sizeof(specific_type), "%s", weapon_list[GET_OBJ_VAL(obj, 0)].name);
      break;
    case ITEM_ARMOR:
      snprintf(specific_type, sizeof(specific_type), "%s", armor_list[GET_OBJ_VAL(obj, 1)].name);
      break;
    default:
      break;
    }

    weapon_spell_1[0] = '\0';
    if (GET_WEAPON_SPELL(obj, 0))
    {
      snprintf(weapon_spell_1, sizeof(weapon_spell_1),
               "Spell: %s, Level: %d, Percent: %d, Procs in combat?: %s\r\n",
               spell_info[GET_WEAPON_SPELL(obj, 0)].name, GET_WEAPON_SPELL_LVL(obj, 0),
               GET_WEAPON_SPELL_PCT(obj, 0), GET_WEAPON_SPELL_AGG(obj, 0) ? "Yes" : "No");
    }
    weapon_spell_2[0] = '\0';
    if (GET_WEAPON_SPELL(obj, 1))
    {
      snprintf(weapon_spell_2, sizeof(weapon_spell_2),
               "Spell: %s, Level: %d, Percent: %d, Procs in combat?: %s\r\n",
               spell_info[GET_WEAPON_SPELL(obj, 1)].name, GET_WEAPON_SPELL_LVL(obj, 1),
               GET_WEAPON_SPELL_PCT(obj, 1), GET_WEAPON_SPELL_AGG(obj, 1) ? "Yes" : "No");
    }
    weapon_spell_3[0] = '\0';
    if (GET_WEAPON_SPELL(obj, 2))
    {
      snprintf(weapon_spell_3, sizeof(weapon_spell_3),
               "Spell: %s, Level: %d, Percent: %d, Procs in combat?: %s\r\n",
               spell_info[GET_WEAPON_SPELL(obj, 2)].name, GET_WEAPON_SPELL_LVL(obj, 2),
               GET_WEAPON_SPELL_PCT(obj, 2), GET_WEAPON_SPELL_AGG(obj, 2) ? "Yes" : "No");
    }
    weapon_special_ability[0] = '\0';
    if ((specab = obj->special_abilities) != NULL)
    {
      if (specab->ability == WEAPON_SPECAB_BANE)
      {
        if (specab->value[1])
        {
          snprintf(weapon_special_ability, sizeof(weapon_special_ability),
                   "Ability: %s Bane Race: %s Bane Subrace: %s ",
                   special_ability_info[specab->ability].name, race_family_types[specab->value[0]],
                   npc_subrace_types[specab->value[1]]);
        }
        else
        {
          snprintf(weapon_special_ability, sizeof(weapon_special_ability),
                   "Ability: %s Bane Race: %s", special_ability_info[specab->ability].name,
                   race_family_types[specab->value[0]]);
        }
      }
      else
      {
        snprintf(weapon_special_ability, sizeof(weapon_special_ability), "Ability: %s ",
                 special_ability_info[specab->ability].name);
      }
    }
    snprintf(notes, sizeof(notes), " ");
    snprintf(temp, sizeof(temp), "%s", obj_proto[j].short_description);
    snprintf(zone_name, sizeof(zone_name), "%s",
             zone_table[real_zone_by_thing(obj_index[j].vnum)].name);
    mysql_real_escape_string(conn, object_name, temp, strlen(temp));
    strip_colors(object_name);
    zone_num = zone_table[real_zone_by_thing(obj_index[j].vnum)].number;

    snprintf(
        query, sizeof(query),
        "INSERT INTO object_database_items (`idnum`, `object_vnum`, `object_name`, `object_type`, "
        "`material`, `weight`, `object_size`, `cost`, `specific_type`, `weapon_spell_1`, "
        "`weapon_spell_2`, `weapon_spell_3`, "
        "`weapon_special_ability`, `minimum_level`, `zone_num`, `zone_name`, `notes`, "
        "`enhancement_bonus`) VALUES (NULL,"
        "%" PRI_IDX "," // A object_vnum
        "\"%s\","       // B object_name
        "\"%s\","       // C object_type
        "\"%s\","       // D material
        "%d,"           // E weight
        "\"%s\","       // F object_size
        "%d,"           // G cost
        "\"%s\","       // H specific_type
        "\"%s\","       // I weapon_spell_1
        "\"%s\","       // J weapon_spell_2
        "\"%s\","       // K weapon_spell_3
        "\"%s\","       // L weapon_special_ability
        "%d,"           // M minimum_level
        "%d,"           // N zone_num
        "\"%s\","       // O zone_name
        "\"%s\","       // P notes
        "%d"            // Q enhancement
        ")",
        obj_index[j].vnum,                              // A
        object_name,                                    // B
        item_types[obj_proto[j].obj_flags.type_flag],   // C
        material_name[obj_proto[j].obj_flags.material], // D
        obj_proto[j].obj_flags.weight,                  // E
        sizes[obj_proto[j].obj_flags.size],             // F
        obj_proto[j].obj_flags.cost,                    // G
        specific_type,                                  // H
        weapon_spell_1,                                 // I
        weapon_spell_2,                                 // J
        weapon_spell_3,                                 // K
        weapon_special_ability,                         // L
        obj_proto[j].obj_flags.level,                   // M
        zone_num,                                       // N
        zone_name,                                      // O
        notes,                                          // P
        GET_ENHANCEMENT_BONUS(obj)                      // Q
    );
    if (mysql_query(conn, query))
    {
      log("SYSERR: Unable to INSERT into object_database_items: %s\nQUERY: %s", mysql_error(conn),
          query);
    }
    else
    {
      obj_idnum = (int)mysql_insert_id(conn);

      for (i = 0; i < NUM_ITEM_WEARS; i++)
      {
        if (i == ITEM_WEAR_TAKE)
          continue;
        if (CAN_WEAR(obj, i))
        {
          snprintf(query, sizeof(query),
                   "INSERT INTO object_database_wear_slots (idnum,object_idnum,worn_slot) "
                   "VALUES(NULL,%d,\"%s\")",
                   obj_idnum, wear_bits[i]);
          if (mysql_query(conn, query))
          {
            log("SYSERR: Unable to INSERT into object_database_wear_slots: %s\nQUERY: %s",
                mysql_error(conn), query);
          }
        }
      }
      for (i = 0; i < NUM_ITEM_FLAGS; i++)
      {
        if (OBJ_FLAGGED(obj, i))
        {
          snprintf(query, sizeof(query),
                   "INSERT INTO object_database_obj_flags (idnum,object_idnum,obj_flag) "
                   "VALUES(NULL,%d,\"%s\")",
                   obj_idnum, extra_bits[i]);
          if (mysql_query(conn, query))
          {
            log("SYSERR: Unable to INSERT into object_database_obj_flags: %s\nQUERY: %s",
                mysql_error(conn), query);
          }
        }
      }
      for (i = 0; i < NUM_ITEM_FLAGS; i++)
      {
        if (OBJAFF_FLAGGED(obj, i))
        {
          snprintf(query, sizeof(query),
                   "INSERT INTO object_database_perm_affects (idnum,object_idnum,perm_affect) "
                   "VALUES(NULL,%d,\"%s\")",
                   obj_idnum, affected_bits[i]);
          if (mysql_query(conn, query))
          {
            log("SYSERR: Unable to INSERT into object_database_perm_affects: %s\nQUERY: %s",
                mysql_error(conn), query);
          }
        }
      }
      for (i = 0; i < 6; i++)
      {
        if (obj->affected[i].location != APPLY_NONE && obj->affected[i].modifier != 0)
        {
          switch (obj->affected[i].location)
          {
          case APPLY_FEAT:
            if (obj->affected[i].modifier >= 0 && obj->affected[i].modifier < FEAT_LAST_FEAT)
              snprintf(bonus, sizeof(bonus), "%s", feat_list[obj->affected[i].modifier].name);
            break;
          case APPLY_SKILL:
            if (obj->affected[i].modifier >= 0 &&
                obj->affected[i].modifier <= (NUM_ABILITIES - START_GENERAL_ABILITIES + 3))
              snprintf(bonus, sizeof(bonus), "%s", ability_names[obj->affected[i].specific]);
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
            if (obj->affected[i].modifier >= 0 && obj->affected[i].modifier < NUM_CLASSES)
              snprintf(bonus, sizeof(bonus), "%s", class_names[obj->affected[i].specific]);
            break;
          default:
            bonus[0] = '\0';
            break;
          }
          snprintf(query, sizeof(query),
                   "INSERT INTO object_database_bonuses "
                   "(idnum,object_idnum,bonus_location,bonus_type,bonus_modifier,bonus_specific) "
                   "VALUES(NULL,%d,\"%s\",\"%s\",%d,\"%s\")",
                   obj_idnum, apply_types[obj->affected[i].location],
                   bonus_types[obj->affected[i].bonus_type], obj->affected[i].modifier, bonus);
          if (mysql_query(conn, query))
          {
            log("SYSERR: Unable to INSERT into object_database_bonuses: %s\nQUERY: %s",
                mysql_error(conn), query);
          }
        }
      }
    }
  }
}

/* EOF */
